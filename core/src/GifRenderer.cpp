#include "GifRenderer.h"
#include <chrono>
#include <algorithm>
#include <sstream>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

// ── Logging ───────────────────────────────────────────────────────────────────

void GifRenderer::Log(const std::string& msg) {
    if (m_logCb) m_logCb("[GifRenderer] " + msg);
    OutputDebugStringA(("[GifRenderer] " + msg + "\n").c_str());
}

void GifRenderer::LogErr(const std::string& msg) {
    m_lastError = msg;
    if (m_logCb) m_logCb("[GifRenderer][ERR] " + msg);
    OutputDebugStringA(("[GifRenderer][ERR] " + msg + "\n").c_str());
}

// ── Lifecycle ──────────────────────────────────────────────────────────────────

bool GifRenderer::Initialize(HWND hwnd) {
    if (m_initialized) return true;
    m_hwnd = hwnd;

    // 1. Direct2D factory — SINGLE_THREADED karena render loop runs on one thread
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &m_d2dFactory);
    if (FAILED(hr)) { LogErr("D2D1CreateFactory failed hr=" + std::to_string(hr)); return false; }

    // 2. WIC factory — COM phải được CoInitialize trên thread này trước
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&m_wicFactory));
    if (FAILED(hr)) { LogErr("WIC factory failed hr=" + std::to_string(hr)); return false; }

    // 3. Render target gắn với HWND của WorkerW
    if (!CreateRenderTarget(hwnd)) return false;

    m_initialized = true;
    m_currentFPS  = m_idleFPS;
    Log("Initialized OK");
    return true;
}

bool GifRenderer::CreateRenderTarget(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (rc.right == 0 || rc.bottom == 0) {
        // Fallback: dùng kích thước virtual screen
        rc.right  = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        rc.bottom = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    }

    // D2D1_PRESENT_OPTIONS_IMMEDIATELY: không đợi VSync — ta tự throttle FPS
    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
    );
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd,
        D2D1::SizeU(rc.right, rc.bottom),
        D2D1_PRESENT_OPTIONS_NONE  // Dùng NONE để tận dụng DWM compositing
    );

    HRESULT hr = m_d2dFactory->CreateHwndRenderTarget(rtProps, hwndProps, &m_renderTarget);
    if (FAILED(hr)) {
        LogErr("CreateHwndRenderTarget failed hr=" + std::to_string(hr));
        return false;
    }

    // Anti-alias mode: ALIASED vì ta chỉ vẽ bitmap, không cần AA cho đường kẻ
    m_renderTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    Log("Render target created " + std::to_string(rc.right) + "x" + std::to_string(rc.bottom));
    return true;
}

void GifRenderer::DestroyRenderTarget() {
    if (m_renderTarget) {
        m_renderTarget->Release();
        m_renderTarget = nullptr;
    }
    // Khi render target bị destroy, tất cả D2D Bitmap cũng invalid
    // → phải rebuild tất cả bitmaps từ WIC data
    // Vì ta không lưu WIC data sau khi upload, cần re-decode từ file
    // (Production: lưu WIC bitmap để tránh đọc file lại)
    Log("Render target destroyed — bitmaps invalidated");
}

bool GifRenderer::RecreateRenderTarget(HWND hwnd) {
    Log("Recreating render target...");

    // Giải phóng bitmaps cũ (đã invalid sau GPU reset)
    for (auto& gif : m_gifs) {
        for (auto& frame : gif.frames) {
            if (frame.bitmap) { frame.bitmap->Release(); frame.bitmap = nullptr; }
        }
    }

    DestroyRenderTarget();

    if (!CreateRenderTarget(hwnd)) return false;

    // Re-decode tất cả GIFs từ file
    std::vector<std::pair<int, std::wstring>> toReload;
    for (auto& gif : m_gifs) {
        if (gif.isValid) toReload.push_back({gif.id, gif.path});
    }
    m_gifs.clear();
    m_nextId = 0;

    for (auto& [oldId, path] : toReload) {
        int newId = LoadGif(path.c_str());
        Log("Reloaded GIF id=" + std::to_string(newId) + " from " +
            std::string(path.begin(), path.end()));
        (void)oldId; // TODO: remap IDs nếu cần
    }

    Log("Render target recreated OK");
    return true;
}

bool GifRenderer::HandleDisplayChange(HWND hwnd) {
    m_hwnd = hwnd;
    Log("Display change — rebuilding render target");
    return RecreateRenderTarget(hwnd);
}

void GifRenderer::Shutdown() {
    Log("Shutting down...");

    // Giải phóng tất cả D2D Bitmaps
    for (auto& gif : m_gifs) {
        for (auto& frame : gif.frames) {
            if (frame.bitmap) { frame.bitmap->Release(); frame.bitmap = nullptr; }
        }
    }
    m_gifs.clear();
    m_overlays.clear();

    // Giải phóng COM objects theo thứ tự ngược init
    if (m_renderTarget) { m_renderTarget->Release(); m_renderTarget = nullptr; }
    if (m_wicFactory)   { m_wicFactory->Release();   m_wicFactory   = nullptr; }
    if (m_d2dFactory)   { m_d2dFactory->Release();   m_d2dFactory   = nullptr; }

    m_initialized = false;
    m_baseGifId   = -1;
    Log("Shutdown complete");
}

// ── GIF Loading ────────────────────────────────────────────────────────────────

int GifRenderer::LoadGif(const wchar_t* path) {
    if (!m_initialized || !path) return -1;

    // Kiểm tra file có tồn tại không
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        LogErr("File not found: " + std::string(
            (const char*)path, wcslen(path) * sizeof(wchar_t)));
        return -1;
    }

    // Tạo WIC decoder
    IWICBitmapDecoder* decoder = nullptr;
    HRESULT hr = m_wicFactory->CreateDecoderFromFilename(
        path, nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) {
        LogErr("CreateDecoderFromFilename failed hr=" + std::to_string(hr));
        return -1;
    }

    LoadedGif gif;
    gif.id   = m_nextId++;
    gif.path = path;

    // Đọc global metadata (canvas size, background color)
    ReadGlobalMetadata(decoder, gif);

    UINT frameCount = 0;
    decoder->GetFrameCount(&frameCount);
    if (frameCount == 0) {
        decoder->Release();
        LogErr("GIF has 0 frames");
        return -1;
    }

    // Canvas WIC bitmap để composite disposal frames
    // (Dùng để xử lý GifDisposal::RestoreBackground / RestorePrevious đúng cách)
    IWICBitmap* canvas = nullptr;
    m_wicFactory->CreateBitmap(gif.canvasWidth, gif.canvasHeight,
                                GUID_WICPixelFormat32bppPBGRA,
                                WICBitmapCacheOnLoad, &canvas);

    // Bitmap lưu frame trước (cho RestorePrevious)
    IWICBitmap* savedPrev = nullptr;
    m_wicFactory->CreateBitmap(gif.canvasWidth, gif.canvasHeight,
                                GUID_WICPixelFormat32bppPBGRA,
                                WICBitmapCacheOnLoad, &savedPrev);

    GifFrame prevFrameInfo; // Metadata của frame trước để apply disposal

    for (UINT i = 0; i < frameCount; ++i) {
        IWICBitmapFrameDecode* wicFrame = nullptr;
        if (FAILED(decoder->GetFrame(i, &wicFrame))) continue;

        GifFrame frameInfo;
        ReadFrameMetadata(wicFrame, frameInfo);

        // Apply disposal của frame TRƯỚC lên canvas trước khi vẽ frame này
        if (i > 0) {
            ApplyDisposal(canvas, prevFrameInfo, gif.bgColor, savedPrev);
        }

        // Decode frame này lên canvas, rồi snapshot canvas thành D2D Bitmap
        frameInfo.bitmap = DecodeFrameToBitmap(wicFrame, canvas, frameInfo);
        wicFrame->Release();

        // Lưu snapshot của canvas cho RestorePrevious ở frame sau
        if (frameInfo.disposal == GifDisposal::RestorePrevious) {
            // Copy canvas → savedPrev
            IWICBitmapLock* lock = nullptr;
            if (SUCCEEDED(canvas->Lock(nullptr, WICBitmapLockRead, &lock))) {
                UINT stride = 0, bufSize = 0;
                BYTE* data = nullptr;
                lock->GetStride(&stride);
                lock->GetDataPointer(&bufSize, &data);

                IWICBitmapLock* prevLock = nullptr;
                if (SUCCEEDED(savedPrev->Lock(nullptr, WICBitmapLockWrite, &prevLock))) {
                    UINT ps = 0, pb = 0;
                    BYTE* pd = nullptr;
                    prevLock->GetStride(&ps);
                    prevLock->GetDataPointer(&pb, &pd);
                    memcpy(pd, data, min(bufSize, pb));
                    prevLock->Release();
                }
                lock->Release();
            }
        }

        prevFrameInfo = frameInfo;

        if (frameInfo.bitmap) {
            gif.frames.push_back(frameInfo);
        }
    }

    if (canvas)    canvas->Release();
    if (savedPrev) savedPrev->Release();
    decoder->Release();

    if (gif.frames.empty()) {
        LogErr("No frames decoded successfully");
        return -1;
    }

    gif.isValid        = true;
    gif.lastFrameTime  = 0;
    gif.currentFrame   = 0;

    std::ostringstream oss;
    oss << "Loaded GIF id=" << gif.id
        << " frames=" << gif.frames.size()
        << " canvas=" << gif.canvasWidth << "x" << gif.canvasHeight;
    Log(oss.str());

    m_gifs.push_back(std::move(gif));
    return m_gifs.back().id;
}

void GifRenderer::ReadGlobalMetadata(IWICBitmapDecoder* decoder, LoadedGif& gif) {
    // Lấy canvas size từ frame đầu tiên
    IWICBitmapFrameDecode* frame0 = nullptr;
    if (SUCCEEDED(decoder->GetFrame(0, &frame0))) {
        UINT w = 0, h = 0;
        frame0->GetSize(&w, &h);
        gif.canvasWidth  = (int)w;
        gif.canvasHeight = (int)h;
        frame0->Release();
    }

    // Đọc metadata container của toàn bộ GIF
    IWICMetadataQueryReader* meta = nullptr;
    if (SUCCEEDED(decoder->GetMetadataQueryReader(&meta))) {
        // Canvas size từ Logical Screen Descriptor
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(meta->GetMetadataByName(L"/logscrdesc/Width", &var)) && var.vt == VT_UI2)
            gif.canvasWidth = var.uiVal;
        PropVariantClear(&var);
        if (SUCCEEDED(meta->GetMetadataByName(L"/logscrdesc/Height", &var)) && var.vt == VT_UI2)
            gif.canvasHeight = var.uiVal;
        PropVariantClear(&var);

        // Background color index
        if (SUCCEEDED(meta->GetMetadataByName(L"/logscrdesc/BackgroundColorIndex", &var))
            && var.vt == VT_UI1) {
            // Sẽ resolve thành màu ARGB từ global palette sau nếu cần
            // Tạm thời dùng transparent
            gif.bgColor = 0x00000000;
        }
        PropVariantClear(&var);
        meta->Release();
    }

    // Đảm bảo canvas size hợp lệ
    if (gif.canvasWidth <= 0)  gif.canvasWidth  = 1;
    if (gif.canvasHeight <= 0) gif.canvasHeight = 1;
}

bool GifRenderer::ReadFrameMetadata(IWICBitmapFrameDecode* wicFrame, GifFrame& out) {
    // Kích thước frame thực tế (có thể là sub-frame nhỏ hơn canvas)
    UINT w = 0, h = 0;
    wicFrame->GetSize(&w, &h);
    out.width  = (int)w;
    out.height = (int)h;

    IWICMetadataQueryReader* meta = nullptr;
    if (FAILED(wicFrame->GetMetadataQueryReader(&meta))) {
        out.delayMs  = 80;
        out.disposal = GifDisposal::DoNotDispose;
        return false;
    }

    PROPVARIANT var;
    PropVariantInit(&var);

    // Frame delay: /grctlext/Delay, đơn vị 1/100s
    if (SUCCEEDED(meta->GetMetadataByName(L"/grctlext/Delay", &var)) && var.vt == VT_UI2) {
        uint32_t hundredths = var.uiVal;
        // Delay = 0 hay 1 thường là lỗi encode → clamp về 20ms tối thiểu
        out.delayMs = (hundredths <= 1) ? 20 : (hundredths * 10);
    } else {
        out.delayMs = 80; // GIF default ~12fps
    }
    PropVariantClear(&var);

    // Disposal method: /grctlext/Disposal
    if (SUCCEEDED(meta->GetMetadataByName(L"/grctlext/Disposal", &var)) && var.vt == VT_UI1) {
        uint8_t d = var.bVal;
        out.disposal = (d <= 3) ? (GifDisposal)d : GifDisposal::DoNotDispose;
    }
    PropVariantClear(&var);

    // Sub-frame offset: /imgdesc/Left, /imgdesc/Top
    if (SUCCEEDED(meta->GetMetadataByName(L"/imgdesc/Left", &var)) && var.vt == VT_UI2)
        out.left = var.uiVal;
    PropVariantClear(&var);
    if (SUCCEEDED(meta->GetMetadataByName(L"/imgdesc/Top", &var)) && var.vt == VT_UI2)
        out.top = var.uiVal;
    PropVariantClear(&var);

    // Has transparency
    if (SUCCEEDED(meta->GetMetadataByName(L"/grctlext/TransparencyFlag", &var))
        && var.vt == VT_BOOL) {
        out.hasAlpha = var.boolVal != 0;
    }
    PropVariantClear(&var);

    meta->Release();
    return true;
}

void GifRenderer::ApplyDisposal(IWICBitmap* canvas, const GifFrame& prev,
                                  uint32_t bgColor, IWICBitmap* savedPrev) {
    switch (prev.disposal) {
    case GifDisposal::RestoreBackground: {
        // Xóa vùng frame trước về bgColor
        WICRect region = { prev.left, prev.top, prev.width, prev.height };
        IWICBitmapLock* lock = nullptr;
        if (SUCCEEDED(canvas->Lock(&region, WICBitmapLockWrite, &lock))) {
            UINT stride = 0, size = 0;
            BYTE* data = nullptr;
            lock->GetStride(&stride);
            lock->GetDataPointer(&size, &data);
            // Fill với bgColor (BGRA)
            BYTE b = (bgColor >> 0)  & 0xFF;
            BYTE g = (bgColor >> 8)  & 0xFF;
            BYTE r = (bgColor >> 16) & 0xFF;
            BYTE a = (bgColor >> 24) & 0xFF;
            for (int row = 0; row < prev.height; ++row) {
                BYTE* rowPtr = data + row * stride;
                for (int col = 0; col < prev.width; ++col) {
                    rowPtr[col*4+0] = b;
                    rowPtr[col*4+1] = g;
                    rowPtr[col*4+2] = r;
                    rowPtr[col*4+3] = a;
                }
            }
            lock->Release();
        }
        break;
    }
    case GifDisposal::RestorePrevious: {
        // Copy savedPrev → canvas
        IWICBitmapLock* srcLock = nullptr;
        if (SUCCEEDED(savedPrev->Lock(nullptr, WICBitmapLockRead, &srcLock))) {
            IWICBitmapLock* dstLock = nullptr;
            if (SUCCEEDED(canvas->Lock(nullptr, WICBitmapLockWrite, &dstLock))) {
                UINT ss = 0, sb = 0, ds = 0, db = 0;
                BYTE *sd = nullptr, *dd = nullptr;
                srcLock->GetStride(&ss); srcLock->GetDataPointer(&sb, &sd);
                dstLock->GetStride(&ds); dstLock->GetDataPointer(&db, &dd);
                memcpy(dd, sd, min(sb, db));
                dstLock->Release();
            }
            srcLock->Release();
        }
        break;
    }
    default:
        break; // DoNotDispose / Unspecified: giữ nguyên canvas
    }
}

ID2D1Bitmap* GifRenderer::DecodeFrameToBitmap(IWICBitmapFrameDecode* wicFrame,
                                               IWICBitmap* canvas,
                                               const GifFrame& frameInfo) {
    // 1. Convert frame sang PBGRA32
    IWICFormatConverter* converter = nullptr;
    m_wicFactory->CreateFormatConverter(&converter);
    HRESULT hr = converter->Initialize(
        wicFrame,
        GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,
        nullptr, 0.0f,
        WICBitmapPaletteTypeCustom
    );
    if (FAILED(hr)) { converter->Release(); return nullptr; }

    // 2. Vẽ frame lên đúng vị trí trong canvas (sub-frame compositing)
    {
        // Convert IWICFormatConverter → IWICBitmap để có thể Lock()
        IWICBitmap* frameBitmap = nullptr;
        m_wicFactory->CreateBitmapFromSource(converter, WICBitmapCacheOnLoad, &frameBitmap);

        if (frameBitmap) {
            IWICBitmapLock* canvasLock = nullptr;
            if (SUCCEEDED(canvas->Lock(nullptr, WICBitmapLockWrite, &canvasLock))) {
                UINT cStride = 0, cSize = 0;
                BYTE* cData = nullptr;
                canvasLock->GetStride(&cStride);
                canvasLock->GetDataPointer(&cSize, &cData);

                IWICBitmapLock* frameLock = nullptr;
                if (SUCCEEDED(frameBitmap->Lock(nullptr, WICBitmapLockRead, &frameLock))) {
                    UINT fStride = 0, fSize = 0;
                    BYTE* fData = nullptr;
                    frameLock->GetStride(&fStride);
                    frameLock->GetDataPointer(&fSize, &fData);

                    for (int row = 0; row < frameInfo.height; ++row) {
                        int canvasRow = frameInfo.top + row;
                        if (canvasRow < 0 || canvasRow >= frameInfo.height + frameInfo.top) continue;
                        BYTE* dst = cData + canvasRow * cStride + frameInfo.left * 4;
                        BYTE* src = fData + row * fStride;
                        memcpy(dst, src, frameInfo.width * 4);
                    }
                    frameLock->Release();
                }
                canvasLock->Release();
            }
            frameBitmap->Release();
        }
    }

    converter->Release();

    // 3. Upload canvas hiện tại lên GPU thành D2D Bitmap (snapshot toàn canvas)
    ID2D1Bitmap* bitmap = nullptr;
    m_renderTarget->CreateBitmapFromWicBitmap(canvas, nullptr, &bitmap);
    return bitmap;
}

void GifRenderer::UnloadGif(int id) {
    auto it = std::find_if(m_gifs.begin(), m_gifs.end(),
        [id](const LoadedGif& g) { return g.id == id; });
    if (it == m_gifs.end()) return;

    for (auto& f : it->frames)
        if (f.bitmap) f.bitmap->Release();

    if (m_baseGifId == id) m_baseGifId = -1;

    // Xóa overlays đang dùng GIF này
    for (auto& ov : m_overlays)
        if (ov.gifId == id) ov.done = true;

    m_gifs.erase(it);
    Log("Unloaded GIF id=" + std::to_string(id));
}

LoadedGif* GifRenderer::FindGif(int id) {
    for (auto& g : m_gifs)
        if (g.id == id) return &g;
    return nullptr;
}

// ── GIF Config ─────────────────────────────────────────────────────────────────

void GifRenderer::SetBaseGif(int id) {
    m_baseGifId = id;
    LoadedGif* gif = FindGif(id);
    if (gif) {
        gif->currentFrame  = 0;
        gif->lastFrameTime = 0; // Reset — Tick sẽ set khi lần đầu chạy
    }
    Log("Base GIF set to id=" + std::to_string(id));
}

void GifRenderer::SpawnOverlay(int gifId, int x, int y, float alpha,
                                bool playOnce, bool centerOnPos) {
    LoadedGif* gif = FindGif(gifId);
    if (!gif) return;

    ActiveOverlay ov;
    ov.gifId        = gifId;
    ov.alpha        = alpha;
    ov.playOnce     = playOnce;
    ov.centerOnPos  = centerOnPos;
    ov.currentFrame = 0;
    ov.lastFrameTime = 0;
    ov.done         = false;

    // Center GIF tại điểm click/drag
    if (centerOnPos) {
        ov.x = x - gif->canvasWidth  / 2;
        ov.y = y - gif->canvasHeight / 2;
    } else {
        ov.x = x;
        ov.y = y;
    }

    // Giới hạn số overlays để tránh memory pile-up khi click liên tục
    if (m_overlays.size() >= 16) {
        m_overlays.erase(m_overlays.begin()); // Xóa overlay cũ nhất
    }

    m_overlays.push_back(ov);
    BoostFPS();
}

void GifRenderer::SpawnFullscreenOverlay(int gifId, float alpha) {
    LoadedGif* gif = FindGif(gifId);
    if (!gif) return;

    ActiveOverlay ov;
    ov.gifId        = gifId;
    ov.x            = -1; // -1 = fullscreen flag
    ov.y            = -1;
    ov.alpha        = alpha;
    ov.playOnce     = true;
    ov.currentFrame = 0;
    ov.lastFrameTime = 0;
    ov.done         = false;

    m_overlays.push_back(ov);
    BoostFPS();
}

void GifRenderer::ClearOverlays() {
    m_overlays.clear();
}

// ── Render Loop ────────────────────────────────────────────────────────────────

bool GifRenderer::Tick(uint64_t nowMs) {
    bool changed = false;

    // FPS boost countdown
    if (m_boostTimer > 0) {
        --m_boostTimer;
        if (m_boostTimer == 0) {
            m_currentFPS = m_idleFPS;
            Log("FPS throttled back to idle=" + std::to_string(m_idleFPS));
        }
    }

    // Advance base GIF
    if (m_baseGifId >= 0) {
        LoadedGif* gif = FindGif(m_baseGifId);
        if (gif && !gif->frames.empty()) {
            if (gif->lastFrameTime == 0) gif->lastFrameTime = nowMs;
            uint32_t delay = gif->frames[gif->currentFrame].delayMs;
            if (nowMs - gif->lastFrameTime >= delay) {
                gif->currentFrame = (gif->currentFrame + 1) % (int)gif->frames.size();
                gif->lastFrameTime = nowMs;
                changed = true;
            }
        }
    }

    // Advance overlays
    for (auto& ov : m_overlays) {
        if (ov.done) continue;
        LoadedGif* gif = FindGif(ov.gifId);
        if (!gif || gif->frames.empty()) { ov.done = true; continue; }

        if (ov.lastFrameTime == 0) ov.lastFrameTime = nowMs;

        uint32_t delay = gif->frames[ov.currentFrame % (int)gif->frames.size()].delayMs;
        if (nowMs - ov.lastFrameTime >= delay) {
            ov.currentFrame++;
            if (ov.currentFrame >= (int)gif->frames.size()) {
                if (ov.playOnce) {
                    ov.done = true;
                } else {
                    ov.currentFrame = 0;
                }
            }
            ov.lastFrameTime = nowMs;
            changed = true;
        }
    }

    // Prune finished overlays
    m_overlays.erase(
        std::remove_if(m_overlays.begin(), m_overlays.end(),
            [](const ActiveOverlay& o) { return o.done; }),
        m_overlays.end()
    );

    // Nếu không có base GIF nhưng có overlay → vẫn cần render
    if (!m_overlays.empty() && m_baseGifId < 0) changed = true;

    return changed;
}

void GifRenderer::Render() {
    if (!m_renderTarget || !m_initialized) return;

    m_renderTarget->BeginDraw();
    m_renderTarget->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f)); // Clear đen
    // m_renderTarget->Clear(D2D1::ColorF(D2D1::ColorF::Red));

    // ── Vẽ base GIF (wallpaper nền) ───────────────────────────────────────────
    if (m_baseGifId >= 0) {
        LoadedGif* gif = FindGif(m_baseGifId);
        if (gif && !gif->frames.empty()) {
            GifFrame* frame = gif->CurrentFrame();
            if (frame && frame->bitmap) {
                D2D1_SIZE_F size = m_renderTarget->GetSize();
                // Scale GIF để phủ toàn màn hình (stretch fit)
                DrawGifFrame(*gif, *frame, D2D1::RectF(0, 0, size.width, size.height), 1.0f);
                // DrawGifFrame(*gif, *frame, D2D1::RectF(0, 0, 800, 600), 1.0f);
            }
        }
    }

    // ── Vẽ overlays ───────────────────────────────────────────────────────────
    D2D1_SIZE_F rtSize = m_renderTarget->GetSize();
    for (const auto& ov : m_overlays) {
        LoadedGif* gif = FindGif(ov.gifId);
        if (!gif || gif->frames.empty()) continue;

        int fi = ov.currentFrame % (int)gif->frames.size();
        GifFrame& frame = gif->frames[fi];
        if (!frame.bitmap) continue;

        D2D1_RECT_F dest;
        if (ov.x < 0) {
            // Fullscreen
            dest = D2D1::RectF(0, 0, rtSize.width, rtSize.height);
        } else {
            dest = D2D1::RectF(
                (float)ov.x,
                (float)ov.y,
                (float)(ov.x + gif->canvasWidth),
                (float)(ov.y + gif->canvasHeight)
            );
        }

        DrawGifFrame(*gif, frame, dest, ov.alpha);
    }

    // ── EndDraw: xử lý D2DERR_RECREATE_TARGET ────────────────────────────────
    HRESULT hr = m_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        // GPU bị reset (driver update, RDP reconnect, screen lock/unlock...)
        // Tự động rebuild — user không cần làm gì
        Log("D2DERR_RECREATE_TARGET — rebuilding...");
        if (m_hwnd) RecreateRenderTarget(m_hwnd);
    } else if (FAILED(hr)) {
        LogErr("EndDraw failed hr=" + std::to_string(hr));
    }
}

void GifRenderer::DrawGifFrame(const LoadedGif& gif, const GifFrame& frame,
                                const D2D1_RECT_F& dest, float alpha) {
    // Source rect: toàn bộ canvas (vì ta đã composite frame vào canvas khi decode)
    D2D1_RECT_F src = D2D1::RectF(0, 0,
        (float)gif.canvasWidth, (float)gif.canvasHeight);

    m_renderTarget->DrawBitmap(
        frame.bitmap,
        dest,
        alpha,
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, // Linear interpolation khi scale
        src
    );
}
