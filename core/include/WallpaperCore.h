#pragma once

// ═══════════════════════════════════════════════════════════════════════════════
//  WallpaperCore.h  —  Public API của C++ DLL
//
//  Đây là file DUY NHẤT mà C# cần biết về phía C++.
//  Mọi function đều được export với extern "C" để tránh C++ name mangling
//  (name mangling làm C# không thể tìm thấy function qua P/Invoke).
//
//  Quy ước đặt tên: WE_ prefix (WallpaperEngine)
// ═══════════════════════════════════════════════════════════════════════════════

#include <Windows.h>
#include <stdint.h>

// Macro export/import: khi build DLL thì export, khi dùng thì import
#ifdef WALLPAPERCORE_EXPORTS
    #define WE_API extern "C" __declspec(dllexport)
#else
    #define WE_API extern "C" __declspec(dllimport)
#endif

// ── Kiểu dữ liệu dùng chung ────────────────────────────────────────────────────

// Callback để C++ gọi ngược lên C# khi có sự kiện (event-driven)
typedef void(__stdcall* WE_EventCallback)(int eventType, int x, int y);

// Các loại sự kiện (phải khớp với enum bên C#)
enum WE_EventType : int {
    WE_EVENT_CLICK      = 0,   // Click chuột trái
    WE_EVENT_DRAG_START = 1,   // Bắt đầu kéo
    WE_EVENT_DRAG_MOVE  = 2,   // Đang kéo
    WE_EVENT_DRAG_END   = 3,   // Kết thúc kéo
    WE_EVENT_HOTKEY     = 4,   // Tổ hợp phím đặc biệt
};

// Kết quả trả về từ các API call
enum WE_Result : int {
    WE_OK               =  0,
    WE_ERR_INIT_FAILED  = -1,
    WE_ERR_NO_WORKERW   = -2,   // Không tìm thấy WorkerW window
    WE_ERR_D2D_FAILED   = -3,   // Direct2D init thất bại
    WE_ERR_GIF_INVALID  = -4,   // File GIF không hợp lệ
    WE_ERR_HOOK_FAILED  = -5,   // Không thể cài hook chuột/bàn phím
};

// ── Lifecycle ──────────────────────────────────────────────────────────────────

// Khởi động engine: tìm WorkerW, init Direct2D, cài input hooks
// callback: hàm C# sẽ được gọi khi có sự kiện chuột/phím
WE_API WE_Result WE_Initialize(WE_EventCallback callback);

// Dừng engine sạch sẽ: gỡ hooks, giải phóng resources
WE_API void WE_Shutdown();

// ── GIF Management ─────────────────────────────────────────────────────────────

// Load một file GIF vào VRAM, trả về ID để dùng sau
// path: đường dẫn UTF-16 (wchar_t) vì Windows dùng UTF-16
// outId: ID của GIF sau khi load thành công
WE_API WE_Result WE_LoadGif(const wchar_t* path, int* outId);

// Đặt GIF nào là "base wallpaper" (loop liên tục)
WE_API WE_Result WE_SetBaseGif(int gifId);

// Giải phóng một GIF khỏi VRAM
WE_API void WE_UnloadGif(int gifId);

// ── Animation Triggers ─────────────────────────────────────────────────────────

// Gán GIF phát khi click, tại vị trí click (x, y trên desktop)
WE_API WE_Result WE_SetClickAnimation(int gifId);

// Gán GIF phát khi kéo (drag trail)
WE_API WE_Result WE_SetDragAnimation(int gifId);

// Gán GIF phát khi nhấn hotkey (toàn màn hình overlay)
WE_API WE_Result WE_SetHotkeyAnimation(int gifId);

// ── Hotkey Registration ────────────────────────────────────────────────────────

// Đăng ký tổ hợp phím kích hoạt animation đặc biệt
// modifiers: MOD_CTRL | MOD_SHIFT | MOD_ALT (từ Windows.h)
// virtualKey: mã phím (VK_F1, 'A', '1', ...)
WE_API WE_Result WE_RegisterHotkey(uint32_t modifiers, uint32_t virtualKey);

// ── Render Settings ────────────────────────────────────────────────────────────

// Giới hạn FPS khi idle để tiết kiệm CPU/GPU
WE_API void WE_SetIdleFPS(int fps);      // Mặc định: 30

// FPS khi đang có tương tác
WE_API void WE_SetActiveFPS(int fps);    // Mặc định: 60

// Độ trong suốt của overlay animation (0.0 = trong suốt, 1.0 = đục)
WE_API void WE_SetOverlayAlpha(float alpha);

// ── Debug ──────────────────────────────────────────────────────────────────────

// Trả về version string của DLL (để C# kiểm tra compatibility)
WE_API const char* WE_GetVersion();