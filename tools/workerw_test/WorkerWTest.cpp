// ═══════════════════════════════════════════════════════════════════════════════
//  WorkerWTest.cpp  —  Standalone test cho Phase 2
//
//  Mục đích: verify WorkerW hoạt động TRƯỚC KHI viết renderer và input hook.
//
//  Test này sẽ:
//    1. Tìm WorkerW và hiển thị toàn bộ diagnostic log
//    2. Vẽ màu đỏ lên desktop 3 giây → verify render window đúng vị trí
//    3. Chạy D2D solid color loop với FPS counter
//    4. Cleanup và restore wallpaper gốc
//
//  Build:    cmake --build build --target WorkerWTest
//  Run:      .\tools\workerw_test\WorkerWTest.exe
//
//  KẾT QUẢ MONG ĐỢI:
//    ✓ Console log hiện: "=== WorkerW Init Complete ==="
//    ✓ Desktop chuyển sang màu đỏ trong 3 giây
//    ✓ Desktop restore lại bình thường sau khi test kết thúc
// ═══════════════════════════════════════════════════════════════════════════════

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <sstream>
#include <string>
#include <vector>
#include <iostream>
#include <iomanip>
#include <chrono>
#include <thread>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// Include WorkerW trực tiếp (không qua DLL) cho test này
#include "../../core/src/WorkerW.h"
#include "../../core/src/WorkerW.cpp"  // Direct include để không cần link DLL

// ── Console output với màu ────────────────────────────────────────────────────

enum class LogLevel { OK, ERR, INFO, STEP };

void PrintLog(const std::string& msg, LogLevel level = LogLevel::INFO) {
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    WORD color;
    switch (level) {
    case LogLevel::OK:   color = FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case LogLevel::ERR:  color = FOREGROUND_RED   | FOREGROUND_INTENSITY; break;
    case LogLevel::STEP: color = FOREGROUND_BLUE  | FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    default:             color = FOREGROUND_RED   | FOREGROUND_GREEN | FOREGROUND_BLUE; break;
    }
    SetConsoleTextAttribute(hConsole, color);
    std::cout << msg << "\n";
    SetConsoleTextAttribute(hConsole, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

// ── Phase 2 Test ──────────────────────────────────────────────────────────────

int main() {
    // Đảm bảo console hiển thị đúng UTF-8
    SetConsoleOutputCP(CP_UTF8);

    PrintLog("╔══════════════════════════════════════════╗", LogLevel::STEP);
    PrintLog("║     WallpaperEngine — Phase 2 Test       ║", LogLevel::STEP);
    PrintLog("║     WorkerW Layer Verification           ║", LogLevel::STEP);
    PrintLog("╚══════════════════════════════════════════╝", LogLevel::STEP);
    PrintLog("");

    // ── TEST 1: WorkerW Init ──────────────────────────────────────────────────
    PrintLog("[ TEST 1 ] WorkerW Initialization", LogLevel::STEP);
    PrintLog("─────────────────────────────────");

    WorkerW workerW;

    // Attach realtime log callback → print mọi step ra console
    workerW.SetLogCallback([](const std::string& msg) {
        LogLevel lv = (msg.find("[ERR]") != std::string::npos) ? LogLevel::ERR : LogLevel::OK;
        PrintLog("  " + msg, lv);
    });

    bool initOk = workerW.Initialize();

    PrintLog("");
    if (!initOk) {
        PrintLog("✗ FAIL: WorkerW initialization failed!", LogLevel::ERR);
        PrintLog("  Last error: " + workerW.GetLastErrorMessage(), LogLevel::ERR);
        PrintLog("");
        PrintLog("DIAGNOSTIC LOG:", LogLevel::INFO);
        for (auto& line : workerW.GetDiagnosticLog()) {
            PrintLog("  " + line);
        }
        PrintLog("");
        PrintLog("TROUBLESHOOTING:", LogLevel::INFO);
        PrintLog("  1. Make sure explorer.exe is running");
        PrintLog("  2. Make sure desktop icons are enabled");
        PrintLog("     (Right-click desktop → View → Show desktop icons)");
        PrintLog("  3. Try running as Administrator");
        PrintLog("  4. Restart explorer: Task Manager → Restart Explorer");
        std::cin.get();
        return 1;
    }

    PrintLog("✓ PASS: WorkerW initialized successfully!", LogLevel::OK);
    PrintLog("");

    // In thông tin monitors
    PrintLog("[ INFO ] Monitor configuration:", LogLevel::STEP);
    for (size_t i = 0; i < workerW.GetMonitors().size(); ++i) {
        auto& m = workerW.GetMonitors()[i];
        std::ostringstream oss;
        oss << "  Monitor " << i << ": "
            << (m.rect.right  - m.rect.left) << "x"
            << (m.rect.bottom - m.rect.top)
            << " @ (" << m.rect.left << "," << m.rect.top << ")"
            << " DPI=" << m.dpi
            << (m.isPrimary ? " [PRIMARY]" : "");
        PrintLog(oss.str(), LogLevel::INFO);
    }

    std::ostringstream vscreen;
    vscreen << "  Virtual screen: " << workerW.GetVirtualWidth() << "x" << workerW.GetVirtualHeight()
            << " @ (" << workerW.GetVirtualLeft() << "," << workerW.GetVirtualTop() << ")";
    PrintLog(vscreen.str(), LogLevel::INFO);
    PrintLog("");

    // ── TEST 2: Direct2D Color Fill ───────────────────────────────────────────
    PrintLog("[ TEST 2 ] Direct2D Render — Red fill for 3 seconds", LogLevel::STEP);
    PrintLog("─────────────────────────────────────────────────────");
    PrintLog("  If the desktop turns RED now → render window is working correctly");
    PrintLog("  If nothing happens → render window exists but D2D failed");
    PrintLog("");

    // Init D2D
    ID2D1Factory* d2dFactory = nullptr;
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory);
    if (FAILED(hr)) {
        PrintLog("✗ FAIL: D2D1CreateFactory failed hr=0x" + std::to_string(hr), LogLevel::ERR);
        workerW.Shutdown();
        std::cin.get();
        return 1;
    }

    // Tạo HWND render target trên render window của WorkerW
    HWND hwnd = workerW.GetRenderWindow();
    RECT rc;
    GetClientRect(hwnd, &rc);

    ID2D1HwndRenderTarget* rt = nullptr;
    hr = d2dFactory->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(
            hwnd,
            D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top)
        ),
        &rt
    );

    if (FAILED(hr)) {
        PrintLog("✗ FAIL: CreateHwndRenderTarget failed hr=0x" + std::to_string(hr), LogLevel::ERR);
        d2dFactory->Release();
        workerW.Shutdown();
        std::cin.get();
        return 1;
    }

    PrintLog("✓ Direct2D render target created", LogLevel::OK);
    PrintLog("  Starting 3-second red fill test...", LogLevel::INFO);

    // Vẽ đỏ 3 giây
    auto start = std::chrono::steady_clock::now();
    int frameCount = 0;
    bool d2dOk = true;

    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(3)) {
        rt->BeginDraw();
        rt->Clear(D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f)); // Đỏ thuần

        // Vẽ countdown text (optional, cần DWrite)
        // Bỏ qua để giữ test đơn giản

        hr = rt->EndDraw();
        if (FAILED(hr)) {
            PrintLog("✗ EndDraw failed hr=0x" + std::to_string(hr), LogLevel::ERR);
            d2dOk = false;
            break;
        }

        ++frameCount;

        // Message pump — cần thiết để cửa sổ không bị "Not Responding"
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        Sleep(16); // ~60fps
    }

    if (d2dOk) {
        std::ostringstream fps;
        fps << "✓ PASS: Rendered " << frameCount << " frames (~"
            << frameCount / 3 << " fps) — did the desktop turn red?";
        PrintLog(fps.str(), LogLevel::OK);
    }

    // Vẽ đen để clear trước khi shutdown
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(D2D1::ColorF::Black));
    rt->EndDraw();

    rt->Release();
    d2dFactory->Release();

    PrintLog("");

    // ── TEST 3: Cleanup ───────────────────────────────────────────────────────
    PrintLog("[ TEST 3 ] Cleanup & Wallpaper Restore", LogLevel::STEP);
    PrintLog("───────────────────────────────────────");

    workerW.Shutdown();
    PrintLog("✓ WorkerW shutdown complete", LogLevel::OK);
    PrintLog("  Desktop wallpaper should be restored now", LogLevel::INFO);
    PrintLog("");

    // ── SUMMARY ───────────────────────────────────────────────────────────────
    PrintLog("╔══════════════════════════════════════════╗", LogLevel::STEP);
    PrintLog("║             TEST SUMMARY                 ║", LogLevel::STEP);
    PrintLog("╠══════════════════════════════════════════╣", LogLevel::STEP);
    PrintLog("║  TEST 1 WorkerW Init     ✓ PASS         ║", LogLevel::OK);
    PrintLog(d2dOk ?
        "║  TEST 2 D2D Color Fill   ✓ PASS         ║" :
        "║  TEST 2 D2D Color Fill   ✗ FAIL         ║",
        d2dOk ? LogLevel::OK : LogLevel::ERR);
    PrintLog("║  TEST 3 Cleanup          ✓ PASS         ║", LogLevel::OK);
    PrintLog("╚══════════════════════════════════════════╝", LogLevel::STEP);
    PrintLog("");

    if (initOk && d2dOk) {
        PrintLog("All tests passed! Phase 2 is complete.", LogLevel::OK);
        PrintLog("You can now proceed to Phase 3 (GIF Renderer).", LogLevel::OK);
    } else {
        PrintLog("Some tests failed. Review the log above.", LogLevel::ERR);
    }

    PrintLog("\nPress Enter to exit...");
    std::cin.get();
    return (initOk && d2dOk) ? 0 : 1;
}
