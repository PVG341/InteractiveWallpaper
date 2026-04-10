#pragma once

// ═══════════════════════════════════════════════════════════════════════════════
//  WorkerW.h  —  Chiếm WorkerW layer để vẽ lên Windows desktop
//
//  CÁCH HOẠT ĐỘNG (thứ tự layer Windows desktop từ dưới lên):
//
//    ┌─────────────────────────────────┐
//    │  Wallpaper bitmap (hình nền gốc)│  ← Windows quản lý
//    ├─────────────────────────────────┤
//    │  WorkerW                        │  ← Ta inject render window vào đây
//    │    └── [Render Window của ta]   │
//    ├─────────────────────────────────┤
//    │  SHELLDLL_DefView (desktop icons│
//    ├─────────────────────────────────┤
//    │  Taskbar                        │
//    ├─────────────────────────────────┤
//    │  Application windows            │
//    └─────────────────────────────────┘
//
//  QUY TRÌNH:
//    1. Gửi message 0x052C tới Progman → Windows tạo WorkerW layer
//    2. EnumWindows để tìm HWND của WorkerW
//    3. CreateWindowEx với parent = WorkerW → render window xuất hiện trên desktop
//
//  DIAGNOSTICS:
//    Gọi GetLastError() sau Initialize() nếu trả về false.
//    Gọi GetDiagnosticLog() để xem chi tiết từng bước thất bại ở đâu.
// ═══════════════════════════════════════════════════════════════════════════════

#include <Windows.h>
#include <string>
#include <vector>
#include <functional>

// Thông tin về một monitor (dùng khi multi-monitor)
struct MonitorInfo {
    HMONITOR handle;
    RECT     rect;       // Tọa độ tuyệt đối trên virtual screen
    bool     isPrimary;
    int      dpi;        // DPI của monitor này (96 = 100%)
};

class WorkerW {
public:
    WorkerW()  = default;
    ~WorkerW() { if (m_initialized) Shutdown(); }

    // ── Lifecycle ─────────────────────────────────────────────────────────────

    // Khởi tạo: tìm WorkerW + tạo render window
    // Trả về false nếu thất bại — gọi GetLastErrorMessage() để biết lý do
    bool Initialize();

    // Dọn dẹp hoàn toàn: destroy render window, refresh wallpaper gốc
    void Shutdown();

    // Gọi khi user thay đổi cấu hình monitor (WM_DISPLAYCHANGE)
    // Resize render window cho phù hợp
    bool HandleDisplayChange();

    // ── Getters ───────────────────────────────────────────────────────────────

    HWND GetRenderWindow()  const { return m_renderHwnd; }
    HWND GetWorkerWHwnd()   const { return m_workerWHwnd; }
    int  GetVirtualWidth()  const { return m_virtualWidth; }
    int  GetVirtualHeight() const { return m_virtualHeight; }
    int  GetVirtualLeft()   const { return m_virtualLeft; }
    int  GetVirtualTop()    const { return m_virtualTop; }
    bool IsInitialized()    const { return m_initialized; }

    // Danh sách monitors đang connected
    const std::vector<MonitorInfo>& GetMonitors() const { return m_monitors; }

    // ── Diagnostics ───────────────────────────────────────────────────────────

    // Thông báo lỗi dạng human-readable (tiếng Anh để log)
    const std::string& GetLastErrorMessage() const { return m_lastError; }

    // Toàn bộ log từng bước — dùng để debug
    const std::vector<std::string>& GetDiagnosticLog() const { return m_diagLog; }

    // Callback nhận log realtime (dùng cho debug UI)
    using LogCallback = std::function<void(const std::string&)>;
    void SetLogCallback(LogCallback cb) { m_logCallback = cb; }

private:
    // ── Internal steps ────────────────────────────────────────────────────────

    // Bước 1: Gửi magic message tới Progman để spawn WorkerW
    bool SpawnWorkerW();

    // Bước 2: EnumWindows tìm HWND của WorkerW (có 2 chiến lược fallback)
    HWND FindWorkerW();

    // Bước 3: Tạo cửa sổ render con bên trong WorkerW
    bool CreateRenderWindow(HWND workerW);

    // Enumerate monitors và lưu vào m_monitors
    void EnumerateMonitors();

    // Tính virtual screen bounds (bao gồm tất cả monitors)
    void UpdateVirtualScreenBounds();

    // Log helper
    void Log(const std::string& msg);
    void LogError(const std::string& msg);

    // EnumWindows callbacks
    static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam);
    static BOOL CALLBACK EnumMonitorsProc(HMONITOR monitor, HDC, LPRECT rect, LPARAM lParam);
    static LRESULT CALLBACK RenderWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // ── State ─────────────────────────────────────────────────────────────────
    HWND        m_workerWHwnd   = nullptr;
    HWND        m_renderHwnd    = nullptr;

    // Virtual screen = bounding box của tất cả monitors
    int         m_virtualLeft   = 0;
    int         m_virtualTop    = 0;
    int         m_virtualWidth  = 0;
    int         m_virtualHeight = 0;

    std::vector<MonitorInfo> m_monitors;

    bool        m_initialized   = false;
    std::string m_lastError;
    std::vector<std::string> m_diagLog;
    LogCallback m_logCallback;
};
