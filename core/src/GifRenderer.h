#pragma once

// ═══════════════════════════════════════════════════════════════════════════════
//  GifRenderer.h  —  Decode GIF và render lên desktop qua Direct2D + WIC
//
//  LUỒNG DỮ LIỆU:
//    File GIF
//      → WIC Decoder       (đọc file, parse GIF structure)
//      → IWICFormatConverter (convert pixel format → BGRA32)
//      → ID2D1Bitmap        (upload lên GPU VRAM)
//      → DrawBitmap()       (vẽ lên WorkerW render window)
//
//  GIF DISPOSAL METHOD:
//    GIF chuẩn có 4 disposal modes cho mỗi frame:
//      0 = DoNotDispose  : giữ nguyên canvas, vẽ frame mới lên
//      1 = DoNotDispose  : như 0
//      2 = RestoreBackground : xóa vùng frame về màu nền trước khi vẽ tiếp
//      3 = RestorePrevious  : restore lại frame trước đó
//    Ta xử lý cả 4 để GIF hiển thị đúng (nhiều GIF dùng disposal để tiết kiệm size)
//
//  PERFORMANCE DESIGN:
//    - Tất cả frames được decode TRƯỚC vào VRAM (trade RAM lấy 0 CPU khi render)
//    - Render chỉ gọi DrawBitmap() — không decode, không CPU work
//    - FPS throttle: sleep đến frame tiếp theo thay vì busy-wait
//    - D2DERR_RECREATE_TARGET: tự rebuild render target khi GPU reset (driver crash, RDP...)
// ═══════════════════════════════════════════════════════════════════════════════

#include <Windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <propvarutil.h>
#include <vector>
#include <string>
#include <functional>

// ── GIF disposal method (theo GIF89a spec) ────────────────────────────────────
enum class GifDisposal : uint8_t {
    Unspecified        = 0,
    DoNotDispose       = 1,  // Giữ nguyên, vẽ frame tiếp lên
    RestoreBackground  = 2,  // Xóa về màu nền của GIF
    RestorePrevious    = 3,  // Khôi phục lại frame trước đó
};

// Một frame đã decode xong, sẵn sàng vẽ
struct GifFrame {
    ID2D1Bitmap* bitmap      = nullptr; // GPU texture — nullptr nếu decode fail
    uint32_t     delayMs     = 80;      // Thời gian giữ frame này (ms), min 20ms
    int          left        = 0;       // Vị trí frame trong canvas GIF (sub-frame)
    int          top         = 0;
    int          width       = 0;       // Kích thước frame (có thể < canvas)
    int          height      = 0;
    GifDisposal  disposal    = GifDisposal::DoNotDispose;
    bool         hasAlpha    = false;   // Frame này có pixel trong suốt không
};

// Một file GIF đã load hoàn chỉnh
struct LoadedGif {
    int                   id           = -1;
    std::wstring          path;
    std::vector<GifFrame> frames;
    int                   canvasWidth  = 0;  // Kích thước canvas GIF (logical screen)
    int                   canvasHeight = 0;
    uint32_t              bgColor      = 0;  // Background color (ARGB) từ GIF header
    int                   currentFrame = 0;
    uint64_t              lastFrameTime = 0;
    bool                  isValid      = false;

    // Lấy frame hiện tại an toàn (bounds-checked)
    GifFrame* CurrentFrame() {
        if (frames.empty()) return nullptr;
        return &frames[currentFrame % frames.size()];
    }
};

// Overlay animation đang active trên màn hình
struct ActiveOverlay {
    int      gifId        = -1;
    int      x            = 0;   // Tọa độ desktop, -1 = fullscreen
    int      y            = 0;
    float    alpha        = 1.0f;
    bool     playOnce     = true;
    bool     centerOnPos  = true; // true: (x,y) là tâm GIF, false: góc trên trái
    int      currentFrame = 0;
    uint64_t lastFrameTime = 0;
    bool     done         = false;
};

// ── GifRenderer ───────────────────────────────────────────────────────────────

class GifRenderer {
public:
    GifRenderer()  = default;
    ~GifRenderer() { Shutdown(); }

    // ── Lifecycle ─────────────────────────────────────────────────────────────

    // Khởi tạo D2D + WIC, tạo render target trên hwnd
    bool Initialize(HWND hwnd);

    // Dọn dẹp tất cả: giải phóng bitmaps, COM objects
    void Shutdown();

    // Gọi khi display thay đổi (WM_DISPLAYCHANGE) — rebuild render target
    bool HandleDisplayChange(HWND hwnd);

    // ── GIF Management ────────────────────────────────────────────────────────

    // Load GIF: decode tất cả frames lên VRAM
    // Trả về gifId >= 0 nếu thành công, -1 nếu thất bại
    int  LoadGif(const wchar_t* path);

    // Unload: giải phóng VRAM của GIF này
    void UnloadGif(int id);

    // Đặt GIF làm wallpaper nền (loop liên tục)
    void SetBaseGif(int id);

    // ── Overlay Animations ────────────────────────────────────────────────────

    // Spawn overlay tại vị trí (x, y) — mặc định center GIF tại điểm đó
    void SpawnOverlay(int gifId, int x, int y, float alpha,
                      bool playOnce = true, bool centerOnPos = true);

    // Spawn overlay toàn màn hình
    void SpawnFullscreenOverlay(int gifId, float alpha);

    // Xóa tất cả overlays đang active (dùng khi hotkey animation mới trigger)
    void ClearOverlays();

    // ── Render Loop ───────────────────────────────────────────────────────────

    // Advance animation timers — gọi mỗi frame
    // Trả về true nếu có frame nào thay đổi (cần Render)
    bool Tick(uint64_t nowMs);

    // Vẽ tất cả layers lên desktop — chỉ gọi sau Tick() trả về true
    void Render();

    // ── Settings ──────────────────────────────────────────────────────────────

    void SetIdleFPS(int fps)   { m_idleFPS   = max(1, fps); }
    void SetActiveFPS(int fps) { m_activeFPS = max(1, fps); }

    // Boost lên active FPS (gọi khi có interaction)
    void BoostFPS()  { m_currentFPS = m_activeFPS; m_boostTimer = 120; } // 120 frames
    // Trả về FPS hiện tại (để render loop biết sleep bao lâu)
    int  GetCurrentFPS() const { return m_currentFPS; }

    // ── Diagnostics ───────────────────────────────────────────────────────────

    bool IsInitialized()    const { return m_initialized; }
    int  GetLoadedGifCount() const { return (int)m_gifs.size(); }
    int  GetActiveOverlayCount() const { return (int)m_overlays.size(); }
    const std::string& GetLastError() const { return m_lastError; }

    using LogCallback = std::function<void(const std::string&)>;
    void SetLogCallback(LogCallback cb) { m_logCb = cb; }

private:
    // ── WIC decode helpers ────────────────────────────────────────────────────

    // Decode một WIC frame → D2D Bitmap (upload GPU)
    // canvas: offscreen bitmap để composite disposal frames lên
    ID2D1Bitmap* DecodeFrameToBitmap(IWICBitmapFrameDecode* wicFrame,
                                     IWICBitmap* canvas,
                                     const GifFrame& frameInfo);

    // Đọc metadata của một GIF frame (delay, disposal, offset)
    bool ReadFrameMetadata(IWICBitmapFrameDecode* wicFrame, GifFrame& outFrame);

    // Đọc global metadata của GIF (canvas size, bg color)
    void ReadGlobalMetadata(IWICBitmapDecoder* decoder, LoadedGif& gif);

    // Apply disposal method lên canvas trước khi vẽ frame tiếp theo
    void ApplyDisposal(IWICBitmap* canvas, const GifFrame& prevFrame,
                       uint32_t bgColor, IWICBitmap* savedPrev);

    // ── D2D helpers ───────────────────────────────────────────────────────────

    bool CreateRenderTarget(HWND hwnd);
    void DestroyRenderTarget();

    // Rebuild sau D2DERR_RECREATE_TARGET (GPU reset, driver update, RDP reconnect)
    bool RecreateRenderTarget(HWND hwnd);

    // ── Render helpers ────────────────────────────────────────────────────────

    void DrawGifFrame(const LoadedGif& gif, const GifFrame& frame,
                      const D2D1_RECT_F& dest, float alpha);

    // ── Internal ──────────────────────────────────────────────────────────────

    LoadedGif* FindGif(int id);
    void       Log(const std::string& msg);
    void       LogErr(const std::string& msg);

    // ── COM Objects ───────────────────────────────────────────────────────────
    ID2D1Factory*          m_d2dFactory   = nullptr;
    ID2D1HwndRenderTarget* m_renderTarget = nullptr;
    IWICImagingFactory*    m_wicFactory   = nullptr;
    HWND                   m_hwnd         = nullptr; // Cached để recreate

    // ── State ─────────────────────────────────────────────────────────────────
    std::vector<LoadedGif>    m_gifs;
    std::vector<ActiveOverlay> m_overlays;
    int m_baseGifId   = -1;
    int m_nextId      = 0;

    // FPS management
    int m_idleFPS     = 30;
    int m_activeFPS   = 60;
    int m_currentFPS  = 30;
    int m_boostTimer  = 0;  // Countdown frames trước khi throttle về idle

    bool        m_initialized = false;
    std::string m_lastError;
    LogCallback m_logCb;
};
