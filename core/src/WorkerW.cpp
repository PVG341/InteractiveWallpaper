#include "WorkerW.h"
#include <dwmapi.h>
#include <ShellScalingApi.h>
#include <sstream>
#include <iomanip>

#pragma comment(lib, "Shcore.lib")
#pragma comment(lib, "dwmapi.lib")

static constexpr wchar_t RENDER_CLASS_NAME[] = L"WE_RenderWindow_v1";

// ── Logging ───────────────────────────────────────────────────────────────────

void WorkerW::Log(const std::string& msg) {
    std::string line = "[OK] " + msg;
    m_diagLog.push_back(line);
    if (m_logCallback) m_logCallback(line);
    OutputDebugStringA(("[WE::WorkerW] " + line + "\n").c_str());
}

void WorkerW::LogError(const std::string& msg) {
    DWORD err = GetLastError();
    std::ostringstream oss;
    oss << "[ERR] " << msg;
    if (err != 0) oss << " (Win32=" << err << ")";
    m_lastError = oss.str();
    m_diagLog.push_back(m_lastError);
    if (m_logCallback) m_logCallback(m_lastError);
    OutputDebugStringA(("[WE::WorkerW] " + m_lastError + "\n").c_str());
}

// ── Lifecycle ──────────────────────────────────────────────────────────────────

bool WorkerW::Initialize() {
    if (m_initialized) { Log("Already initialized"); return true; }

    m_diagLog.clear();
    Log("=== WorkerW Init Start ===");

    EnumerateMonitors();
    UpdateVirtualScreenBounds();

    // Step 1 — Spawn
    Log("Step 1: Spawning WorkerW via Progman 0x052C...");
    if (!SpawnWorkerW()) return false;
    Log("Step 1: OK");

    // Step 2 — Find (retry up to 5x, Windows sometimes lags)
    Log("Step 2: Searching for WorkerW HWND...");
    for (int i = 0; i < 5 && !m_workerWHwnd; ++i) {
        if (i > 0) { Log("  Retry " + std::to_string(i) + "..."); Sleep(200); }
        m_workerWHwnd = FindWorkerW();
    }
    if (!m_workerWHwnd) {
        LogError("WorkerW not found. Possible causes: "
                 "desktop icons disabled, 3rd-party shell, or unsupported Windows build");
        return false;
    }
    {
        std::ostringstream s;
        s << "Step 2: OK — HWND=0x" << std::hex << (uintptr_t)m_workerWHwnd;
        Log(s.str());
    }

    // Step 3 — Create render child window
    Log("Step 3: Creating render window...");
    if (!CreateRenderWindow(m_workerWHwnd)) return false;
    {
        std::ostringstream s;
        s << "Step 3: OK — HWND=0x" << std::hex << (uintptr_t)m_renderHwnd
          << std::dec << " " << m_virtualWidth << "x" << m_virtualHeight
          << " @ (" << m_virtualLeft << "," << m_virtualTop << ")";
        Log(s.str());
    }

    m_initialized = true;
    Log("=== WorkerW Init Complete ===");
    return true;
}

void WorkerW::Shutdown() {
    if (!m_initialized && !m_renderHwnd) return;
    Log("Shutting down...");

    if (m_renderHwnd) {
        DestroyWindow(m_renderHwnd);
        m_renderHwnd = nullptr;
    }
    UnregisterClassW(RENDER_CLASS_NAME, GetModuleHandleW(nullptr));

    // Refresh wallpaper gốc
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, nullptr, SPIF_UPDATEINIFILE);

    m_workerWHwnd = nullptr;
    m_initialized = false;
    Log("Shutdown complete");
}

bool WorkerW::HandleDisplayChange() {
    if (!m_renderHwnd) return false;
    Log("Display change detected, resizing...");
    EnumerateMonitors();
    UpdateVirtualScreenBounds();
    BOOL ok = SetWindowPos(m_renderHwnd, HWND_TOP,
        m_virtualLeft, m_virtualTop, m_virtualWidth, m_virtualHeight,
        SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (!ok) { LogError("SetWindowPos failed on display change"); return false; }
    std::ostringstream s;
    s << "Resized to " << m_virtualWidth << "x" << m_virtualHeight;
    Log(s.str());
    return true;
}

// ── Monitor enumeration ────────────────────────────────────────────────────────

BOOL CALLBACK WorkerW::EnumMonitorsProc(HMONITOR monitor, HDC, LPRECT rect, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(lParam);
    MonitorInfo info;
    info.handle = monitor;
    info.rect   = *rect;

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(monitor, &mi);
    info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;

    UINT dx = 96, dy = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dx, &dy);
    info.dpi = (int)dx;

    list->push_back(info);
    return TRUE;
}

void WorkerW::EnumerateMonitors() {
    m_monitors.clear();
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorsProc, (LPARAM)&m_monitors);
    std::ostringstream s;
    s << "Monitors: " << m_monitors.size();
    for (size_t i = 0; i < m_monitors.size(); ++i) {
        auto& m = m_monitors[i];
        s << " | #" << i << " "
          << (m.rect.right - m.rect.left) << "x" << (m.rect.bottom - m.rect.top)
          << "@(" << m.rect.left << "," << m.rect.top << ")"
          << " " << m.dpi << "dpi"
          << (m.isPrimary ? "[P]" : "");
    }
    Log(s.str());
}

void WorkerW::UpdateVirtualScreenBounds() {
    m_virtualLeft   = GetSystemMetrics(SM_XVIRTUALSCREEN);
    m_virtualTop    = GetSystemMetrics(SM_YVIRTUALSCREEN);
    m_virtualWidth  = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    m_virtualHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    if (m_virtualWidth == 0 || m_virtualHeight == 0) {
        m_virtualLeft = m_virtualTop = 0;
        m_virtualWidth  = GetSystemMetrics(SM_CXSCREEN);
        m_virtualHeight = GetSystemMetrics(SM_CYSCREEN);
        Log("Warning: SM_CXVIRTUALSCREEN=0, falling back to SM_CXSCREEN");
    }
}

// ── SpawnWorkerW ──────────────────────────────────────────────────────────────

bool WorkerW::SpawnWorkerW() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) {
        LogError("FindWindow('Progman') failed — is explorer.exe running?");
        return false;
    }
    std::ostringstream s;
    s << "Progman HWND=0x" << std::hex << (uintptr_t)progman;
    Log(s.str());

    // Send 0x052C twice — some systems need both wParam variants
    DWORD_PTR res = 0;
    SendMessageTimeoutW(progman, 0x052C, 0,    0, SMTO_NORMAL, 2000, &res);
    SendMessageTimeoutW(progman, 0x052C, 0xD,  0, SMTO_NORMAL, 2000, &res);
    return true;
}

// ── FindWorkerW ───────────────────────────────────────────────────────────────

struct FindWorkerWData { HWND workerW = nullptr; };

BOOL CALLBACK WorkerW::EnumWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* d = reinterpret_cast<FindWorkerWData*>(lParam);
    // Strategy: WorkerW is the sibling AFTER the window that owns SHELLDLL_DefView
    if (FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr)) {
        d->workerW = FindWindowExW(nullptr, hwnd, L"WorkerW", nullptr);
        if (d->workerW) return FALSE;
    }
    return TRUE;
}

HWND WorkerW::FindWorkerW() {
    FindWorkerWData d;
    EnumWindows(EnumWindowsProc, (LPARAM)&d);
    if (d.workerW) return d.workerW;

    // Fallback 1: direct child of Progman
    Log("Primary search failed, trying Fallback 1...");
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        HWND cand = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
        if (cand) { Log("Fallback 1 success"); return cand; }
    }

    // Fallback 2: EnumChildWindows on Progman
    Log("Fallback 1 failed, trying Fallback 2...");
    struct FB2 { HWND result = nullptr; };
    FB2 fb;
    if (progman) {
        EnumChildWindows(progman, [](HWND child, LPARAM lp) -> BOOL {
            wchar_t cls[64] = {};
            GetClassNameW(child, cls, 64);
            if (wcscmp(cls, L"WorkerW") == 0) {
                reinterpret_cast<FB2*>(lp)->result = child;
                return FALSE;
            }
            return TRUE;
        }, (LPARAM)&fb);
        if (fb.result) { Log("Fallback 2 success"); return fb.result; }
    }

    LogError("All search strategies failed");
    return nullptr;
}

// ── CreateRenderWindow ────────────────────────────────────────────────────────

bool WorkerW::CreateRenderWindow(HWND workerW) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    // Register class (ignore ERROR_CLASS_ALREADY_EXISTS on re-init)
    WNDCLASSEXW wc  = {};
    wc.cbSize       = sizeof(wc);
    wc.style        = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc  = RenderWindowProc;
    wc.hInstance    = hInst;
    wc.lpszClassName = RENDER_CLASS_NAME;
    wc.hCursor      = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = nullptr; // Direct2D handles clearing — no GDI background

    ATOM atom = RegisterClassExW(&wc);
    if (!atom && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        LogError("RegisterClassExW failed");
        return false;
    }

    m_renderHwnd = CreateWindowExW(
        0,
        RENDER_CLASS_NAME,
        L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        m_virtualLeft,  m_virtualTop,
        m_virtualWidth, m_virtualHeight,
        workerW,        // Parent = WorkerW  ← the key trick
        nullptr,
        hInst,
        this            // Pass 'this' for WndProc retrieval
    );

    if (!m_renderHwnd) {
        LogError("CreateWindowExW failed");
        return false;
    }

    SetWindowPos(m_renderHwnd, HWND_TOP,
        m_virtualLeft, m_virtualTop, m_virtualWidth, m_virtualHeight,
        SWP_SHOWWINDOW | SWP_NOACTIVATE);
    UpdateWindow(m_renderHwnd);
    return true;
}

// ── Window Procedure ──────────────────────────────────────────────────────────

LRESULT CALLBACK WorkerW::RenderWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    WorkerW* self = reinterpret_cast<WorkerW*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;  // Suppress GDI background erase — Direct2D owns this
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DISPLAYCHANGE:
        if (self) self->HandleDisplayChange();
        return 0;
    case WM_DESTROY:
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
