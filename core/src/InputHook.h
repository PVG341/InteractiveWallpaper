#pragma once

// ═══════════════════════════════════════════════════════════════════════════════
//  InputHook.h  —  Low-level input capture: mouse, keyboard, hotkeys
//
//  VẤN ĐỀ CỐT LÕI:
//    Render window của ta nằm trong WorkerW — BÊN DƯỚI mọi cửa sổ app khác.
//    Windows không bao giờ gửi WM_LBUTTONDOWN tới ta bình thường.
//    Giải pháp: WH_MOUSE_LL + WH_KEYBOARD_LL hook bắt MỌI input toàn hệ thống.
//
//  KIẾN TRÚC 3 THREAD:
//
//    [Caller thread]          [Hook thread]             [Dispatch thread]
//    Install()          →     Message loop              Event queue
//    callback được gọi  ←     Hook callbacks     →      Xử lý & gọi callback
//
//    Hook callbacks PHẢI trả về < 300ms (Windows timeout).
//    → Callbacks chỉ enqueue event, không xử lý nặng.
//    → Dispatch thread xử lý và gọi callback thực sự.
//
//  HOTKEY:
//    Dùng RegisterHotKey() + message-only window riêng.
//    Hook thread có message loop → nhận WM_HOTKEY tự nhiên.
//
//  DESKTOP FILTER:
//    Chỉ fire event khi chuột đang trên vùng desktop trống,
//    không phải khi đang trên app window, taskbar, hay icon.
// ═══════════════════════════════════════════════════════════════════════════════

#include <Windows.h>
#include <functional>
#include <vector>
#include <queue>
#include <mutex>
#include <thread>
#include <atomic>
#include <string>
#include <chrono>

// ── Event types (khớp với WE_EventType trong WallpaperCore.h) ─────────────────
enum class InputEventType : int {
    Click       = 0,
    DragStart   = 1,
    DragMove    = 2,
    DragEnd     = 3,
    Hotkey      = 4,
};

// Một sự kiện input đã được normalize
struct InputEvent {
    InputEventType type;
    int            x = 0, y = 0;   // Tọa độ desktop
    int            hotkeyId = -1;  // Chỉ dùng cho Hotkey event
    float          dragVelX = 0;   // Velocity khi drag (pixels/ms)
    float          dragVelY = 0;
};

// Registered hotkey entry
struct HotkeyEntry {
    int  id;
    UINT modifiers;
    UINT vkey;
};

// Callback được gọi từ dispatch thread (safe để làm mọi thứ)
using InputCallback = std::function<void(const InputEvent&)>;

// ── InputHook ─────────────────────────────────────────────────────────────────

class InputHook {
public:
    InputHook()  = default;
    ~InputHook() { Uninstall(); }

    // ── Lifecycle ─────────────────────────────────────────────────────────────

    // Install hooks + start dispatch thread
    // callback: được gọi khi có input event (từ dispatch thread)
    bool Install(InputCallback callback);

    // Uninstall hooks, stop threads, cleanup
    void Uninstall();

    // ── Hotkey ────────────────────────────────────────────────────────────────

    // Đăng ký hotkey. modifiers: MOD_CONTROL | MOD_SHIFT | MOD_ALT | MOD_WIN
    // vkey: virtual key code (VK_F1, 'W', '1', ...)
    // Trả về false nếu hotkey đã được app khác đăng ký
    bool RegisterHotkey(UINT modifiers, UINT vkey, int hotkeyId);

    void UnregisterHotkey(int hotkeyId);
    void UnregisterAllHotkeys();

    // ── Settings ──────────────────────────────────────────────────────────────

    // Ngưỡng pixel để phân biệt click vs drag (default: 8)
    void SetDragThreshold(int pixels) { m_dragThreshold = pixels; }

    // Throttle drag events: chỉ fire mỗi N ms (default: 16ms = ~60/s)
    void SetDragThrottleMs(int ms) { m_dragThrottleMs = ms; }

    // ── Status ────────────────────────────────────────────────────────────────

    bool IsInstalled() const { return m_installed.load(); }
    const std::string& GetLastError() const { return m_lastError; }

    // Debug: số event đang chờ trong queue
    int GetQueueDepth() const {
        std::lock_guard<std::mutex> lk(m_queueMutex);
        return (int)m_eventQueue.size();
    }

private:
    // ── Hook thread ───────────────────────────────────────────────────────────
    // Thread này có message loop để:
    //   1. Nhận WM_HOTKEY
    //   2. Serve hook callbacks (LL hooks cần message loop trên cùng thread)
    void HookThreadFunc();

    // ── Dispatch thread ───────────────────────────────────────────────────────
    // Drain event queue và gọi m_callback
    void DispatchThreadFunc();

    // ── Desktop filter ────────────────────────────────────────────────────────
    // true nếu điểm (pt) nằm trên vùng desktop trống (không có app window)
    static bool IsPointOnDesktop(POINT pt);

    // ── Internal enqueue (gọi từ hook callbacks) ──────────────────────────────
    void EnqueueEvent(const InputEvent& evt);

    // ── Win32 hook callbacks (static vì Win32 không biết "this") ─────────────
    static LRESULT CALLBACK MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK KeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam);

    // ── State ─────────────────────────────────────────────────────────────────
    static InputHook* s_instance;   // Singleton cho static callbacks

    // Threads
    std::thread       m_hookThread;
    std::thread       m_dispatchThread;
    std::atomic<bool> m_installed{false};
    std::atomic<bool> m_stopDispatch{false};
    DWORD             m_hookThreadId = 0;  // Cần để PostThreadMessage

    // Hooks
    HHOOK m_mouseHook    = nullptr;
    HHOOK m_keyboardHook = nullptr;

    // Hotkey window (message-only)
    HWND              m_hotkeyHwnd = nullptr;
    std::vector<HotkeyEntry> m_hotkeys;

    // Callback
    InputCallback m_callback;

    // Event queue (hook thread → dispatch thread)
    mutable std::mutex      m_queueMutex;
    std::condition_variable m_queueCV;
    std::queue<InputEvent>  m_eventQueue;

    // Drag state
    bool   m_isDragging      = false;
    bool   m_mouseDown       = false;
    POINT  m_dragStart       = {};
    POINT  m_lastDragPos     = {};
    int    m_dragThreshold   = 8;    // pixels
    int    m_dragThrottleMs  = 16;   // ms between drag events
    std::chrono::steady_clock::time_point m_lastDragEvent;

    // Error
    std::string m_lastError;
};
