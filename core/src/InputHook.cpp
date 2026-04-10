#include "InputHook.h"
#include <cmath>
#include <sstream>
#include <string>

// Custom message để dừng hook thread từ bên ngoài
static constexpr UINT WM_HOOK_STOP = WM_USER + 1;

// Singleton
InputHook* InputHook::s_instance = nullptr;

// ── Install / Uninstall ───────────────────────────────────────────────────────

bool InputHook::Install(InputCallback callback) {
    if (m_installed) return true;
    if (!callback) { m_lastError = "Null callback"; return false; }

    m_callback    = callback;
    m_stopDispatch = false;

    // Dispatch thread: drain queue và gọi callback
    m_dispatchThread = std::thread(&InputHook::DispatchThreadFunc, this);

    // Hook thread: message loop + LL hooks
    // Hooks PHẢI được install từ thread có message loop
    m_hookThread = std::thread(&InputHook::HookThreadFunc, this);

    // Chờ hook thread ready (có thread ID rồi)
    for (int i = 0; i < 50 && m_hookThreadId == 0; ++i)
        Sleep(10);

    if (m_hookThreadId == 0) {
        m_lastError = "Hook thread failed to start";
        Uninstall();
        return false;
    }

    m_installed = true;
    return true;
}

void InputHook::Uninstall() {
    if (!m_installed && !m_hookThread.joinable()) return;

    // Dừng hook thread bằng custom message
    if (m_hookThreadId != 0) {
        PostThreadMessageW(m_hookThreadId, WM_HOOK_STOP, 0, 0);
    }
    if (m_hookThread.joinable()) m_hookThread.join();

    // Dừng dispatch thread
    m_stopDispatch = true;
    m_queueCV.notify_all();
    if (m_dispatchThread.joinable()) m_dispatchThread.join();

    UnregisterAllHotkeys();

    m_installed     = false;
    m_hookThreadId  = 0;
    s_instance      = nullptr;
    m_isDragging    = false;
    m_mouseDown     = false;
}

// ── Hook Thread ───────────────────────────────────────────────────────────────

void InputHook::HookThreadFunc() {
    // Lưu thread ID để Uninstall có thể gửi WM_HOOK_STOP
    m_hookThreadId = GetCurrentThreadId();
    s_instance     = this;

    // Install hooks trên thread này (bắt buộc cho LL hooks)
    m_mouseHook = SetWindowsHookExW(
        WH_MOUSE_LL, MouseHookProc,
        GetModuleHandleW(nullptr), 0  // threadId=0 = global hook
    );
    m_keyboardHook = SetWindowsHookExW(
        WH_KEYBOARD_LL, KeyboardHookProc,
        GetModuleHandleW(nullptr), 0
    );

    if (!m_mouseHook || !m_keyboardHook) {
        DWORD err1 = ::GetLastError();
        m_lastError = "SetWindowsHookExW failed (Win32=" +
              std::to_string(err1) + ")";
        m_hookThreadId = 0; // Signal failure
        return;
    }

    // Tạo message-only window cho RegisterHotKey
    WNDCLASSEXW wc = {};
    wc.cbSize       = sizeof(wc);
    wc.lpfnWndProc  = DefWindowProcW;
    wc.hInstance    = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"WE_HotkeyWindow";
    RegisterClassExW(&wc);

    m_hotkeyHwnd = CreateWindowExW(
        0, L"WE_HotkeyWindow", nullptr, 0,
        0, 0, 0, 0,
        HWND_MESSAGE,  // Invisible message-only window
        nullptr, GetModuleHandleW(nullptr), nullptr
    );

    // Re-register hotkeys đã được đăng ký trước khi thread start
    for (auto& hk : m_hotkeys) {
        ::RegisterHotKey(m_hotkeyHwnd, hk.id, hk.modifiers, hk.vkey);
    }

    // Message loop — xử lý hook callbacks + WM_HOTKEY + WM_HOOK_STOP
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_HOOK_STOP) break;

        if (msg.message == WM_HOTKEY && m_hotkeyHwnd) {
            // WM_HOTKEY: wParam = hotkey ID
            InputEvent evt;
            evt.type     = InputEventType::Hotkey;
            evt.hotkeyId = (int)msg.wParam;
            evt.x = evt.y = 0;
            EnqueueEvent(evt);
        }

        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Cleanup hooks
    if (m_mouseHook)    { UnhookWindowsHookEx(m_mouseHook);    m_mouseHook    = nullptr; }
    if (m_keyboardHook) { UnhookWindowsHookEx(m_keyboardHook); m_keyboardHook = nullptr; }
    if (m_hotkeyHwnd)   { DestroyWindow(m_hotkeyHwnd); m_hotkeyHwnd = nullptr; }
    UnregisterClassW(L"WE_HotkeyWindow", GetModuleHandleW(nullptr));
}

// ── Dispatch Thread ───────────────────────────────────────────────────────────

void InputHook::DispatchThreadFunc() {
    while (!m_stopDispatch) {
        std::unique_lock<std::mutex> lock(m_queueMutex);

        // Chờ event hoặc stop signal
        m_queueCV.wait(lock, [this] {
            return !m_eventQueue.empty() || m_stopDispatch.load();
        });

        // Drain toàn bộ queue trong một lần
        while (!m_eventQueue.empty()) {
            InputEvent evt = m_eventQueue.front();
            m_eventQueue.pop();
            lock.unlock();

            // Gọi callback ngoài lock để tránh deadlock
            if (m_callback) m_callback(evt);

            lock.lock();
        }
    }
}

void InputHook::EnqueueEvent(const InputEvent& evt) {
    {
        std::lock_guard<std::mutex> lk(m_queueMutex);
        // Giới hạn queue depth để tránh pile-up khi callback chậm
        if (m_eventQueue.size() < 64) {
            m_eventQueue.push(evt);
        }
    }
    m_queueCV.notify_one();
}

// ── Hotkey Registration ───────────────────────────────────────────────────────

bool InputHook::RegisterHotkey(UINT modifiers, UINT vkey, int hotkeyId) {
    // Lưu entry trước — hook thread sẽ register khi start
    HotkeyEntry entry{ hotkeyId, modifiers, vkey };

    // Nếu hook thread đã running, register ngay
    if (m_hotkeyHwnd) {
        if (!::RegisterHotKey(m_hotkeyHwnd, hotkeyId, modifiers, vkey)) {
            DWORD err2 = ::GetLastError();
            m_lastError = "RegisterHotKey failed — already registered? Win32=" +
                        std::to_string(err2);
            return false;
        }
    }

    // Tránh duplicate
    for (auto& hk : m_hotkeys)
        if (hk.id == hotkeyId) { hk = entry; return true; }

    m_hotkeys.push_back(entry);
    return true;
}

void InputHook::UnregisterHotkey(int hotkeyId) {
    if (m_hotkeyHwnd) ::UnregisterHotKey(m_hotkeyHwnd, hotkeyId);
    m_hotkeys.erase(
        std::remove_if(m_hotkeys.begin(), m_hotkeys.end(),
            [hotkeyId](const HotkeyEntry& h) { return h.id == hotkeyId; }),
        m_hotkeys.end()
    );
}

void InputHook::UnregisterAllHotkeys() {
    if (m_hotkeyHwnd) {
        for (auto& hk : m_hotkeys)
            ::UnregisterHotKey(m_hotkeyHwnd, hk.id);
    }
    m_hotkeys.clear();
}

// ── Desktop Filter ────────────────────────────────────────────────────────────

bool InputHook::IsPointOnDesktop(POINT pt) {
    // WindowFromPoint trả về window TRÊN CÙNG tại điểm đó
    HWND hwnd = WindowFromPoint(pt);
    if (!hwnd) return true; // Không có window → chắc chắn là desktop

    // Lấy class name của window đó
    wchar_t cls[256] = {};
    GetClassNameW(hwnd, cls, 256);

    // Danh sách class thuộc về desktop layer
    // WE_RenderWindow_v1 = render window của chính ta (WorkerW.cpp)
    if (wcscmp(cls, L"WorkerW")          == 0) return true;
    if (wcscmp(cls, L"Progman")          == 0) return true;
    if (wcscmp(cls, L"WE_RenderWindow_v1") == 0) return true;

    // SHELLDLL_DefView = container của desktop icons
    // Nếu click lên đây = click lên icon → KHÔNG phải desktop trống
    if (wcscmp(cls, L"SHELLDLL_DefView") == 0) return false;

    // Với các class khác: kiểm tra xem có phải child của WorkerW không
    // (Một số Windows build có cấu trúc hơi khác)
    HWND parent = GetAncestor(hwnd, GA_ROOT);
    if (parent) {
        wchar_t parentCls[256] = {};
        GetClassNameW(parent, parentCls, 256);
        if (wcscmp(parentCls, L"WorkerW") == 0 ||
            wcscmp(parentCls, L"Progman") == 0) {
            return true;
        }
    }

    return false;
}

// ── Mouse Hook Callback ───────────────────────────────────────────────────────

LRESULT CALLBACK InputHook::MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    // nCode < 0: bắt buộc forward, không được xử lý
    if (nCode < 0 || !s_instance) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    auto* info = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
    POINT pt   = info->pt;

    // Chỉ xử lý khi chuột trên desktop (không phải trên app window)
    bool onDesktop = IsPointOnDesktop(pt);

    switch (wParam) {
    case WM_LBUTTONDOWN: {
        // Luôn track mousedown kể cả khi không trên desktop
        // để detect khi user bấm trên app rồi kéo vào desktop
        s_instance->m_mouseDown  = true;
        s_instance->m_isDragging = false;
        s_instance->m_dragStart  = pt;
        s_instance->m_lastDragPos = pt;
        s_instance->m_lastDragEvent = std::chrono::steady_clock::now();
        break;
    }

    case WM_LBUTTONUP: {
        bool wasDragging = s_instance->m_isDragging;
        bool wasDown     = s_instance->m_mouseDown;
        s_instance->m_mouseDown  = false;
        s_instance->m_isDragging = false;

        if (!onDesktop) break; // Không trên desktop → bỏ qua

        if (wasDragging) {
            InputEvent evt;
            evt.type = InputEventType::DragEnd;
            evt.x = pt.x; evt.y = pt.y;
            s_instance->EnqueueEvent(evt);
        } else if (wasDown) {
            // Click thuần: mousedown và mouseup cùng gần nhau, không drag
            InputEvent evt;
            evt.type = InputEventType::Click;
            evt.x = pt.x; evt.y = pt.y;
            s_instance->EnqueueEvent(evt);
        }
        break;
    }

    case WM_MOUSEMOVE: {
        if (!s_instance->m_mouseDown) break;

        float dx = (float)(pt.x - s_instance->m_dragStart.x);
        float dy = (float)(pt.y - s_instance->m_dragStart.y);
        float dist = std::sqrtf(dx*dx + dy*dy);

        if (!s_instance->m_isDragging) {
            if (dist >= s_instance->m_dragThreshold) {
                // Bắt đầu drag: vượt ngưỡng threshold
                s_instance->m_isDragging = true;
                if (onDesktop) {
                    InputEvent evt;
                    evt.type = InputEventType::DragStart;
                    evt.x = pt.x; evt.y = pt.y;
                    s_instance->EnqueueEvent(evt);
                }
            }
        } else if (onDesktop) {
            // Đang drag: throttle events để không flood queue
            auto now = std::chrono::steady_clock::now();
            auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - s_instance->m_lastDragEvent).count();

            if (elapsedMs >= s_instance->m_dragThrottleMs) {
                // Tính velocity (pixels/ms)
                float vx = 0, vy = 0;
                if (elapsedMs > 0) {
                    vx = (float)(pt.x - s_instance->m_lastDragPos.x) / elapsedMs;
                    vy = (float)(pt.y - s_instance->m_lastDragPos.y) / elapsedMs;
                }

                InputEvent evt;
                evt.type    = InputEventType::DragMove;
                evt.x       = pt.x;
                evt.y       = pt.y;
                evt.dragVelX = vx;
                evt.dragVelY = vy;
                s_instance->EnqueueEvent(evt);

                s_instance->m_lastDragPos   = pt;
                s_instance->m_lastDragEvent = now;
            }
        }
        break;
    }
    } // switch

    // QUAN TRỌNG: luôn forward — không swallow event của Windows
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

// ── Keyboard Hook Callback ────────────────────────────────────────────────────

LRESULT CALLBACK InputHook::KeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    // Keyboard hook hiện tại chỉ để placeholder
    // Hotkeys được xử lý qua RegisterHotKey + WM_HOTKEY trong message loop
    // Có thể mở rộng sau để detect key sequences (ví dụ: double-tap Shift)
    if (nCode < 0 || !s_instance) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}
