// ═══════════════════════════════════════════════════════════════════════════════
//  InputHookTest.cpp  —  Standalone test cho Phase 4
//
//  Cách chạy:
//    InputHookTest.exe
//    InputHookTest.exe "C:\path\to\click_anim.gif"  (test với GIF thực)
//
//  Test này sẽ:
//    1. Khởi tạo WorkerW + GifRenderer + InputHook
//    2. Load GIF (hoặc test image)
//    3. Lắng nghe input 15 giây:
//       - Click chuột lên desktop → log + (nếu có GIF) spawn overlay
//       - Drag chuột → log drag start/move/end + velocity
//       - Ctrl+Shift+W → log hotkey event
//    4. Hiển thị event statistics
//    5. Cleanup
//
//  CÁCH TEST:
//    - Click vào vùng desktop trống → phải thấy "CLICK at (x,y)"
//    - Click lên Notepad/browser → KHÔNG thấy event (filtered)
//    - Kéo chuột trên desktop → thấy DRAG_START, DRAG_MOVE*, DRAG_END
//    - Nhấn Ctrl+Shift+W → thấy "HOTKEY id=1"
// ═══════════════════════════════════════════════════════════════════════════════

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <iostream>
#include <sstream>
#include <string>
#include <chrono>
#include <atomic>
#include <iomanip>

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
#include "../../core/src/InputHook.h"
#include "../../core/src/InputHook.cpp"

// ── Console helpers ───────────────────────────────────────────────────────────

enum class C { WHITE, GREEN, RED, CYAN, YELLOW, MAGENTA };
void Print(const std::string& msg, C color = C::WHITE) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    WORD w;
    switch (color) {
    case C::GREEN:   w = FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case C::RED:     w = FOREGROUND_RED   | FOREGROUND_INTENSITY; break;
    case C::CYAN:    w = FOREGROUND_BLUE  | FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case C::YELLOW:  w = FOREGROUND_RED   | FOREGROUND_GREEN | FOREGROUND_INTENSITY; break;
    case C::MAGENTA: w = FOREGROUND_RED   | FOREGROUND_BLUE  | FOREGROUND_INTENSITY; break;
    default:         w = FOREGROUND_RED   | FOREGROUND_GREEN | FOREGROUND_BLUE; break;
    }
    SetConsoleTextAttribute(h, w);
    std::cout << msg << "\n";
    SetConsoleTextAttribute(h, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
}

// ── Global counters ───────────────────────────────────────────────────────────
std::atomic<int> g_clicks{0};
std::atomic<int> g_dragStarts{0};
std::atomic<int> g_dragMoves{0};
std::atomic<int> g_dragEnds{0};
std::atomic<int> g_hotkeys{0};

// ── Main ──────────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Print("╔══════════════════════════════════════════╗", C::CYAN);
    Print("║   WallpaperEngine — Phase 4 Test         ║", C::CYAN);
    Print("║   Input System Verification              ║", C::CYAN);
    Print("╚══════════════════════════════════════════╝", C::CYAN);
    Print("");
    Print("Instructions:", C::YELLOW);
    Print("  - Click on empty desktop area    → CLICK event", C::WHITE);
    Print("  - Click on app window            → NO event (filtered)", C::WHITE);
    Print("  - Drag mouse on desktop          → DRAG events", C::WHITE);
    Print("  - Press Ctrl+Shift+W             → HOTKEY event", C::WHITE);
    Print("  - Test runs for 15 seconds", C::WHITE);
    Print("");

    std::wstring gifPath;
    int baseGifId = -1;
    if (argc >= 2) {
        std::string p(argv[1]);
        gifPath = std::wstring(p.begin(), p.end());
        Print("GIF loaded: " + p, C::GREEN);
    }

    // ── Init WorkerW ──────────────────────────────────────────────────────────
    Print("[ TEST 1 ] WorkerW", C::CYAN);
    WorkerW workerW;
    if (!workerW.Initialize()) {
        Print("✗ WorkerW: " + workerW.GetLastErrorMessage(), C::RED);
        CoUninitialize(); return 1;
    }
    Print("✓ WorkerW OK", C::GREEN);

    // ── Init GifRenderer ──────────────────────────────────────────────────────
    Print("[ TEST 2 ] GifRenderer", C::CYAN);
    GifRenderer renderer;
    if (!renderer.Initialize(workerW.GetRenderWindow())) {
        Print("✗ GifRenderer: " + renderer.GetLastError(), C::RED);
        workerW.Shutdown(); CoUninitialize(); return 1;
    }

    if (!gifPath.empty()) {
        baseGifId = renderer.LoadGif(gifPath.c_str());
        if (baseGifId >= 0) renderer.SetBaseGif(baseGifId);
    }
    Print("✓ GifRenderer OK", C::GREEN);

    // ── Init InputHook ────────────────────────────────────────────────────────
    Print("[ TEST 3 ] InputHook install", C::CYAN);

    InputHook hook;

    // Callback — được gọi từ dispatch thread
    hook.Install([&](const InputEvent& evt) {
        auto now = std::chrono::system_clock::now();
        auto t   = std::chrono::system_clock::to_time_t(now);

        std::ostringstream oss;
        switch (evt.type) {
        case InputEventType::Click:
            ++g_clicks;
            oss << "[CLICK]      at (" << evt.x << ", " << evt.y << ")";
            Print(oss.str(), C::GREEN);
            // Spawn overlay animation tại vị trí click
            if (baseGifId >= 0) {
                renderer.SpawnOverlay(baseGifId, evt.x, evt.y, 0.9f, true);
            }
            break;

        case InputEventType::DragStart:
            ++g_dragStarts;
            oss << "[DRAG_START] at (" << evt.x << ", " << evt.y << ")";
            Print(oss.str(), C::YELLOW);
            break;

        case InputEventType::DragMove:
            ++g_dragMoves;
            if (g_dragMoves % 5 == 0) { // Print mỗi 5 event để không flood
                oss << "[DRAG_MOVE]  at (" << evt.x << ", " << evt.y << ")"
                    << " vel=(" << std::fixed << std::setprecision(2)
                    << evt.dragVelX << ", " << evt.dragVelY << ") px/ms";
                Print(oss.str(), C::YELLOW);
            }
            if (baseGifId >= 0) {
                renderer.SpawnOverlay(baseGifId, evt.x, evt.y, 0.6f, true);
            }
            break;

        case InputEventType::DragEnd:
            ++g_dragEnds;
            oss << "[DRAG_END]   at (" << evt.x << ", " << evt.y << ")"
                << " total_moves=" << g_dragMoves.load();
            Print(oss.str(), C::YELLOW);
            break;

        case InputEventType::Hotkey:
            ++g_hotkeys;
            oss << "[HOTKEY]     id=" << evt.hotkeyId;
            Print(oss.str(), C::MAGENTA);
            if (baseGifId >= 0) {
                renderer.SpawnFullscreenOverlay(baseGifId, 0.85f);
            }
            break;
        }
    });

    if (!hook.IsInstalled()) {
        Print("✗ InputHook: " + hook.GetLastError(), C::RED);
        renderer.Shutdown(); workerW.Shutdown(); CoUninitialize(); return 1;
    }
    Print("✓ InputHook installed", C::GREEN);

    // ── Register Ctrl+Shift+W hotkey ──────────────────────────────────────────
    Print("[ TEST 4 ] Hotkey registration (Ctrl+Shift+W)", C::CYAN);
    bool hotkeyOk = hook.RegisterHotkey(MOD_CONTROL | MOD_SHIFT, 'W', 1);
    if (hotkeyOk) {
        Print("✓ Hotkey Ctrl+Shift+W registered", C::GREEN);
    } else {
        Print("⚠ Hotkey registration failed: " + hook.GetLastError(), C::YELLOW);
        Print("  (Another app may be using Ctrl+Shift+W)", C::WHITE);
    }
    Print("");

    // ── Input + Render loop 15 giây ───────────────────────────────────────────
    Print("[ TEST 5 ] Live input test — 15 seconds", C::CYAN);
    Print("──────────────────────────────────────────", C::WHITE);

    auto testStart  = std::chrono::steady_clock::now();
    auto lastSecond = testStart;
    int  countdown  = 15;

    while (std::chrono::steady_clock::now() - testStart < std::chrono::seconds(15)) {
        auto nowTp  = std::chrono::steady_clock::now();
        uint64_t nowMs = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
            nowTp.time_since_epoch()).count();

        // Render tick
        bool changed = renderer.Tick(nowMs);
        if (changed) renderer.Render();

        // Countdown mỗi giây
        if (nowTp - lastSecond >= std::chrono::seconds(1)) {
            --countdown;
            std::ostringstream oss;
            oss << "  [" << std::setw(2) << countdown << "s left]"
                << "  clicks=" << g_clicks.load()
                << "  drags=" << g_dragStarts.load()
                << "  hotkeys=" << g_hotkeys.load()
                << "  queue=" << hook.GetQueueDepth();
            Print(oss.str(), C::WHITE);
            lastSecond = nowTp;
        }

        // Message pump cho hotkey window
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        Sleep(1000 / renderer.GetCurrentFPS());
    }

    // ── Cleanup ───────────────────────────────────────────────────────────────
    Print("", C::WHITE);
    Print("[ TEST 6 ] Cleanup", C::CYAN);
    hook.Uninstall();
    renderer.Shutdown();
    workerW.Shutdown();
    CoUninitialize();
    Print("✓ Cleanup complete", C::GREEN);

    // ── Summary ───────────────────────────────────────────────────────────────
    Print("", C::WHITE);
    Print("╔══════════════════════════════════════════╗", C::CYAN);
    Print("║            EVENT STATISTICS              ║", C::CYAN);
    Print("╠══════════════════════════════════════════╣", C::CYAN);

    auto stat = [](const std::string& label, int count, bool pass) {
        std::ostringstream oss;
        oss << "║  " << std::left << std::setw(20) << label
            << std::right << std::setw(6) << count
            << "  " << (pass ? "✓" : "○") << "          ║";
        Print(oss.str(), pass ? C::GREEN : C::WHITE);
    };

    stat("Clicks",     g_clicks.load(),     g_clicks > 0);
    stat("Drag starts",g_dragStarts.load(), g_dragStarts > 0);
    stat("Drag moves", g_dragMoves.load(),  g_dragMoves > 0);
    stat("Drag ends",  g_dragEnds.load(),   g_dragEnds > 0);
    stat("Hotkeys",    g_hotkeys.load(),    g_hotkeys > 0);
    Print("╚══════════════════════════════════════════╝", C::CYAN);

    bool allPass = g_clicks > 0;  // Minimum: ít nhất 1 click
    Print("", C::WHITE);
    if (allPass) {
        Print("Phase 4 PASSED! Input system working.", C::GREEN);
        Print("Proceed to Phase 5 (C# Shell integration).", C::GREEN);
    } else {
        Print("No click events received.", C::RED);
        Print("Make sure to click on empty desktop area during test.", C::YELLOW);
    }

    std::cin.get();
    return allPass ? 0 : 1;
}
