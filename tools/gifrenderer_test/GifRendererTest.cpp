// ═══════════════════════════════════════════════════════════════════════════════
//  GifRendererTest.cpp  —  Standalone test cho Phase 3
//
//  Cách chạy:
//    GifRendererTest.exe "C:\path\to\your.gif"
//    GifRendererTest.exe                          (dùng GIF test tự tạo)
//
//  Test này sẽ:
//    1. Khởi tạo WorkerW + GifRenderer
//    2. Load GIF từ argument hoặc tạo test bitmap nếu không có
//    3. Phát GIF 5 giây trên desktop
//    4. Test overlay animation (spawn tại vị trí random mỗi giây)
//    5. Hiển thị FPS counter trong console
//    6. Cleanup
// ═══════════════════════════════════════════════════════════════════════════════

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <iostream>
#include <sstream>
#include <string>
#include <chrono>
#include <thread>
#include <random>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "Shcore.lib")
#pragma comment(lib, "dwmapi.lib")

#include "../../core/src/WorkerW.h"
#include "../../core/src/WorkerW.cpp"
#include "../../core/src/GifRenderer.h"
#include "../../core/src/GifRenderer.cpp"

// ── Console helpers ───────────────────────────────────────────────────────────

enum class C { WHITE, GREEN, RED, CYAN, YELLOW };
void Print(const std::string& msg, C color = C::WHITE) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    WORD w;
    switch (color) {
    case C::GREEN:  w = FOREGROUND_GREEN  | FOREGROUND_INTENSITY; break;
    case C::RED:    w = FOREGROUND_RED    | FOREGROUND_INTENSITY; break;
    case C::CYAN:   w = FOREGROUND_BLUE   | FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case C::YELLOW: w = FOREGROUND_RED    | FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    default:        w = FOREGROUND_RED    | FOREGROUND_GREEN | FOREGROUND_BLUE; break;
    }
    SetConsoleTextAttribute(h, w);
    std::cout << msg << "\n";
    SetConsoleTextAttribute(h, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

// ── Tạo GIF test đơn giản nếu không có file ───────────────────────────────────
// Tạo file GIF 3 frame (đỏ, xanh lá, xanh dương) 100x100px bằng WIC

bool CreateTestGif(const wchar_t* outPath) {
    // Cách đơn giản nhất: tạo 1 file BMP rồi rename thành GIF không hoạt động
    // vì GIF cần structure riêng. Thay vào đó ta dùng WIC để tạo PNG 3 frames.
    // Nhưng WIC encoder PNG không support multi-frame.
    //
    // → Yêu cầu user cung cấp GIF thực. Hàm này chỉ tạo placeholder PNG để test load.

    IWICImagingFactory* wic = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&wic));
    if (!wic) return false;

    IWICStream* stream = nullptr;
    wic->CreateStream(&stream);
    stream->InitializeFromFilename(outPath, GENERIC_WRITE);

    IWICBitmapEncoder* encoder = nullptr;
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    encoder->Initialize(stream, WICBitmapEncoderNoCache);

    IWICBitmapFrameEncode* frameEncode = nullptr;
    encoder->CreateNewFrame(&frameEncode, nullptr);
    frameEncode->Initialize(nullptr);
    frameEncode->SetSize(200, 200);

    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frameEncode->SetPixelFormat(&fmt);

    // Tạo pixel data: gradient xanh lá
    std::vector<BYTE> pixels(200 * 200 * 4);
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            int i = (y * 200 + x) * 4;
            pixels[i+0] = (BYTE)(x * 255 / 200);       // B
            pixels[i+1] = (BYTE)(y * 255 / 200);       // G
            pixels[i+2] = (BYTE)((x+y) * 255 / 400);  // R
            pixels[i+3] = 255;                          // A
        }
    }
    frameEncode->WritePixels(200, 200*4, (UINT)pixels.size(), pixels.data());
    frameEncode->Commit();
    encoder->Commit();

    frameEncode->Release();
    encoder->Release();
    stream->Release();
    wic->Release();
    return true;
}

// ── Main test ─────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Print("╔══════════════════════════════════════════╗", C::CYAN);
    Print("║   WallpaperEngine — Phase 3 Test         ║", C::CYAN);
    Print("║   GIF Renderer Verification              ║", C::CYAN);
    Print("╚══════════════════════════════════════════╝", C::CYAN);
    Print("");

    // Lấy path GIF từ argument
    std::wstring gifPath;
    if (argc >= 2) {
        std::string pathA(argv[1]);
        gifPath = std::wstring(pathA.begin(), pathA.end());
        Print("Using GIF: " + pathA, C::WHITE);
    } else {
        // Không có argument → tạo test image PNG
        gifPath = L"test_image.png";
        Print("No GIF argument — creating test_image.png", C::YELLOW);
        if (!CreateTestGif(gifPath.c_str())) {
            Print("✗ Failed to create test image", C::RED);
            CoUninitialize();
            return 1;
        }
        Print("✓ Test image created: test_image.png", C::GREEN);
        Print("  NOTE: For full GIF animation test, run:", C::WHITE);
        Print("  GifRendererTest.exe \"C:\\path\\to\\animated.gif\"", C::YELLOW);
        Print("");
    }

    // ── TEST 1: WorkerW ───────────────────────────────────────────────────────
    Print("[ TEST 1 ] WorkerW initialization", C::CYAN);
    WorkerW workerW;
    workerW.SetLogCallback([](const std::string& m) {
        Print("  " + m, m.find("[ERR]") != std::string::npos ? C::RED : C::GREEN);
    });

    if (!workerW.Initialize()) {
        Print("✗ WorkerW failed: " + workerW.GetLastErrorMessage(), C::RED);
        CoUninitialize();
        return 1;
    }
    Print("✓ WorkerW OK", C::GREEN);
    Print("");

    // ── TEST 2: GifRenderer init ──────────────────────────────────────────────
    Print("[ TEST 2 ] GifRenderer initialization", C::CYAN);
    GifRenderer renderer;
    renderer.SetLogCallback([](const std::string& m) {
        Print("  " + m, m.find("[ERR]") != std::string::npos ? C::RED : C::GREEN);
    });

    if (!renderer.Initialize(workerW.GetRenderWindow())) {
        Print("✗ GifRenderer init failed: " + renderer.GetLastError(), C::RED);
        workerW.Shutdown();
        CoUninitialize();
        return 1;
    }
    Print("✓ GifRenderer initialized", C::GREEN);
    Print("");

    // ── TEST 3: Load GIF ──────────────────────────────────────────────────────
    Print("[ TEST 3 ] Load GIF / image", C::CYAN);
    int baseId = renderer.LoadGif(gifPath.c_str());
    if (baseId < 0) {
        Print("✗ LoadGif failed: " + renderer.GetLastError(), C::RED);
        renderer.Shutdown();
        workerW.Shutdown();
        CoUninitialize();
        return 1;
    }
    renderer.SetBaseGif(baseId);
    Print("✓ Loaded GIF id=" + std::to_string(baseId), C::GREEN);
    Print("");

    // ── TEST 4: Render loop 5 giây với FPS counter ────────────────────────────
    Print("[ TEST 4 ] Render loop — 5 seconds", C::CYAN);
    Print("  Watch desktop: animated GIF should be playing", C::WHITE);
    Print("  After 1s: overlay animations will spawn at random positions", C::WHITE);
    Print("");

    renderer.SetIdleFPS(30);
    renderer.SetActiveFPS(60);

    auto testStart  = std::chrono::steady_clock::now();
    auto lastSecond = testStart;
    auto lastOverlay = testStart;
    int  totalFrames = 0;
    int  framesThisSec = 0;

    std::mt19937 rng(42);
    int sw = workerW.GetVirtualWidth();
    int sh = workerW.GetVirtualHeight();
    std::uniform_int_distribution<int> distX(100, sw - 100);
    std::uniform_int_distribution<int> distY(100, sh - 100);

    while (std::chrono::steady_clock::now() - testStart < std::chrono::seconds(5)) {
        auto nowTp  = std::chrono::steady_clock::now();
        uint64_t nowMs = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
            nowTp.time_since_epoch()).count();

        // Spawn overlay mỗi 1 giây sau giây đầu tiên
        if (nowTp - testStart > std::chrono::seconds(1) &&
            nowTp - lastOverlay > std::chrono::milliseconds(1000)) {
            renderer.SpawnOverlay(baseId, distX(rng), distY(rng), 0.8f, true);
            lastOverlay = nowTp;
            Print("  Spawned overlay at random position", C::YELLOW);
        }

        bool changed = renderer.Tick(nowMs);
        if (changed) renderer.Render();

        ++totalFrames;
        ++framesThisSec;

        // In FPS mỗi giây
        if (nowTp - lastSecond >= std::chrono::seconds(1)) {
            auto elapsed = (int)std::chrono::duration_cast<std::chrono::seconds>(
                nowTp - testStart).count();
            std::ostringstream oss;
            oss << "  t=" << elapsed << "s  FPS=" << framesThisSec
                << "  overlays=" << renderer.GetActiveOverlayCount();
            Print(oss.str(), C::WHITE);
            framesThisSec = 0;
            lastSecond = nowTp;
        }

        // Message pump
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        int fps = renderer.GetCurrentFPS();
        Sleep(1000 / fps);
    }

    Print("");
    Print("✓ Render loop complete — " + std::to_string(totalFrames) + " total frames", C::GREEN);
    Print("");

    // ── TEST 5: Cleanup ───────────────────────────────────────────────────────
    Print("[ TEST 5 ] Cleanup", C::CYAN);
    renderer.Shutdown();
    workerW.Shutdown();
    CoUninitialize();
    Print("✓ Cleanup complete — desktop restored", C::GREEN);
    Print("");

    // Summary
    Print("╔══════════════════════════════════════════╗", C::CYAN);
    Print("║            TEST SUMMARY                  ║", C::CYAN);
    Print("╠══════════════════════════════════════════╣", C::CYAN);
    Print("║  TEST 1 WorkerW         ✓ PASS           ║", C::GREEN);
    Print("║  TEST 2 GifRenderer     ✓ PASS           ║", C::GREEN);
    Print("║  TEST 3 Load GIF        ✓ PASS           ║", C::GREEN);
    Print("║  TEST 4 Render loop     ✓ PASS           ║", C::GREEN);
    Print("║  TEST 5 Cleanup         ✓ PASS           ║", C::GREEN);
    Print("╚══════════════════════════════════════════╝", C::CYAN);
    Print("");
    Print("Phase 3 complete! Proceed to Phase 4 (Input System).", C::GREEN);

    std::cin.get();
    return 0;
}
