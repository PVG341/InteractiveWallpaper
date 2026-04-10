#define WALLPAPERCORE_EXPORTS
#include "../include/WallpaperCore.h"
#include "WorkerW.h"
#include "GifRenderer.h"
#include "InputHook.h"
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>

static WorkerW           g_workerW;
static GifRenderer       g_renderer;
static InputHook         g_inputHook;
static WE_EventCallback  g_callback    = nullptr;
static std::thread       g_renderThread;
static std::atomic<bool> g_running     { false };
static std::mutex        g_renderMutex;
static std::atomic<int>  g_baseGifId   { -1 };
static std::atomic<int>  g_clickGifId  { -1 };
static std::atomic<int>  g_dragGifId   { -1 };
static std::atomic<int>  g_hotkeyGifId { -1 };
static std::atomic<int>  g_idleFPS     { 30 };
static std::atomic<int>  g_activeFPS   { 60 };

static void OnInputEvent(const InputEvent& evt) {
    {
        std::lock_guard<std::mutex> lock(g_renderMutex);
        switch (evt.type) {
        case InputEventType::Click:
            if (g_clickGifId >= 0)
                g_renderer.SpawnOverlay(g_clickGifId, evt.x, evt.y, 1.0f, true);
            break;
        case InputEventType::DragStart:
        case InputEventType::DragMove:
            if (g_dragGifId >= 0)
                g_renderer.SpawnOverlay(g_dragGifId, evt.x, evt.y, 0.85f, true);
            break;
        case InputEventType::Hotkey:
            if (g_hotkeyGifId >= 0)
                g_renderer.SpawnFullscreenOverlay(g_hotkeyGifId, 0.9f);
            break;
        default: break;
        }
    }
    if (g_callback) g_callback(static_cast<int>(evt.type), evt.x, evt.y);
}

static void RenderLoop() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    using clock = std::chrono::steady_clock;
    using ms    = std::chrono::milliseconds;
    while (g_running) {
        auto start = clock::now();
        uint64_t nowMs = (uint64_t)std::chrono::duration_cast<ms>(start.time_since_epoch()).count();
        {
            std::lock_guard<std::mutex> lock(g_renderMutex);
            if (g_renderer.Tick(nowMs)) g_renderer.Render();
        }
        int fps = g_renderer.GetCurrentFPS();
        if (fps <= 0) fps = 30;
        auto rem = ms(1000/fps) - std::chrono::duration_cast<ms>(clock::now() - start);
        if (rem > ms(0)) std::this_thread::sleep_for(rem);
    }
    CoUninitialize();
}

WE_API WE_Result WE_Initialize(WE_EventCallback callback) {
    if (g_running) return WE_OK;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_callback = callback;

    if (!g_workerW.Initialize()) { CoUninitialize(); return WE_ERR_NO_WORKERW; }

    {
        std::lock_guard<std::mutex> lock(g_renderMutex);
        if (!g_renderer.Initialize(g_workerW.GetRenderWindow())) {
            g_workerW.Shutdown(); CoUninitialize(); return WE_ERR_D2D_FAILED;
        }
        g_renderer.SetIdleFPS(g_idleFPS);
        g_renderer.SetActiveFPS(g_activeFPS);
    }

    if (!g_inputHook.Install(OnInputEvent)) {
        g_renderer.Shutdown(); g_workerW.Shutdown();
        CoUninitialize(); return WE_ERR_HOOK_FAILED;
    }

    g_running = true;
    g_renderThread = std::thread(RenderLoop);
    return WE_OK;
}

WE_API void WE_Shutdown() {
    if (!g_running) return;
    g_running = false;
    if (g_renderThread.joinable()) g_renderThread.join();
    g_inputHook.Uninstall();
    { std::lock_guard<std::mutex> lock(g_renderMutex); g_renderer.Shutdown(); }
    g_workerW.Shutdown();
    g_callback = nullptr;
    g_baseGifId = g_clickGifId = g_dragGifId = g_hotkeyGifId = -1;
    CoUninitialize();
}

WE_API WE_Result WE_LoadGif(const wchar_t* path, int* outId) {
    if (!path || !outId) return WE_ERR_GIF_INVALID;
    std::lock_guard<std::mutex> lock(g_renderMutex);
    int id = g_renderer.LoadGif(path);
    if (id < 0) return WE_ERR_GIF_INVALID;
    *outId = id; return WE_OK;
}
WE_API WE_Result WE_SetBaseGif(int gifId) {
    std::lock_guard<std::mutex> lock(g_renderMutex);
    g_renderer.SetBaseGif(gifId); g_baseGifId = gifId; return WE_OK;
}
WE_API void      WE_UnloadGif(int gifId) {
    std::lock_guard<std::mutex> lock(g_renderMutex); g_renderer.UnloadGif(gifId);
}
WE_API WE_Result WE_SetClickAnimation(int gifId)   { g_clickGifId  = gifId; return WE_OK; }
WE_API WE_Result WE_SetDragAnimation(int gifId)    { g_dragGifId   = gifId; return WE_OK; }
WE_API WE_Result WE_SetHotkeyAnimation(int gifId)  { g_hotkeyGifId = gifId; return WE_OK; }

WE_API WE_Result WE_RegisterHotkey(uint32_t modifiers, uint32_t virtualKey) {
    static int nextId = 100;
    return g_inputHook.RegisterHotkey(modifiers, virtualKey, nextId++) ? WE_OK : WE_ERR_HOOK_FAILED;
}

WE_API void WE_SetIdleFPS(int fps) {
    g_idleFPS = (fps > 0) ? fps : 1;
    std::lock_guard<std::mutex> lock(g_renderMutex);
    g_renderer.SetIdleFPS(g_idleFPS);
}
WE_API void WE_SetActiveFPS(int fps) {
    g_activeFPS = (fps > 0) ? fps : 1;
    std::lock_guard<std::mutex> lock(g_renderMutex);
    g_renderer.SetActiveFPS(g_activeFPS);
}
WE_API void WE_SetOverlayAlpha(float) { /* future: global alpha */ }
WE_API const char* WE_GetVersion() { return "WallpaperEngine 1.0.0-phase5"; }

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        break;
    case DLL_PROCESS_DETACH:
        if (g_running) WE_Shutdown();
        break;
    }
    return TRUE;
}
