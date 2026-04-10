using System;
using System.Runtime.InteropServices;

namespace WallpaperShell.Interop
{
    // ═══════════════════════════════════════════════════════════════════════════
    //  CoreInterop.cs  —  P/Invoke bindings cho WallpaperCore.dll
    //
    //  P/Invoke (Platform Invocation Services) cho phép C# gọi trực tiếp
    //  các hàm C++ đã được export với extern "C".
    //
    //  Mỗi [DllImport] phải khớp CHÍNH XÁC với:
    //    - Tên hàm trong C++ (phân biệt hoa/thường)
    //    - Kiểu tham số (C++ int32 ↔ C# int, wchar_t* ↔ string với CharSet.Unicode)
    //    - Calling convention (__cdecl mặc định với extern "C")
    // ═══════════════════════════════════════════════════════════════════════════

    /// <summary>
    /// Các loại sự kiện từ C++ engine — phải khớp với enum WE_EventType trong C++
    /// </summary>
    public enum WallpaperEventType : int
    {
        Click       = 0,
        DragStart   = 1,
        DragMove    = 2,
        DragEnd     = 3,
        Hotkey      = 4,
    }

    /// <summary>
    /// Kết quả trả về từ các API call — phải khớp với enum WE_Result trong C++
    /// </summary>
    public enum WallpaperResult : int
    {
        Ok              =  0,
        ErrInitFailed   = -1,
        ErrNoWorkerW    = -2,
        ErrD2DFailed    = -3,
        ErrGifInvalid   = -4,
        ErrHookFailed   = -5,
    }

    /// <summary>
    /// Delegate cho callback từ C++ → C#
    /// [UnmanagedFunctionPointer] đảm bảo calling convention đúng (stdcall theo header)
    /// </summary>
    [UnmanagedFunctionPointer(CallingConvention.StdCall)]
    public delegate void WallpaperEventCallback(int eventType, int x, int y);

    /// <summary>
    /// Tất cả P/Invoke calls tới WallpaperCore.dll
    /// </summary>
    public static class CoreInterop
    {
        // Tên DLL — phải nằm cùng thư mục với .exe hoặc trong PATH
        private const string DllName = "WallpaperCore.dll";

        // ── Lifecycle ─────────────────────────────────────────────────────────

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern WallpaperResult WE_Initialize(WallpaperEventCallback callback);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void WE_Shutdown();

        // ── GIF Management ────────────────────────────────────────────────────

        // wchar_t* trong C++ → string với CharSet.Unicode trong C#
        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
        public static extern WallpaperResult WE_LoadGif(string path, out int gifId);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern WallpaperResult WE_SetBaseGif(int gifId);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void WE_UnloadGif(int gifId);

        // ── Animation Triggers ────────────────────────────────────────────────

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern WallpaperResult WE_SetClickAnimation(int gifId);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern WallpaperResult WE_SetDragAnimation(int gifId);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern WallpaperResult WE_SetHotkeyAnimation(int gifId);

        // ── Hotkey ────────────────────────────────────────────────────────────

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern WallpaperResult WE_RegisterHotkey(uint modifiers, uint virtualKey);

        // ── Settings ──────────────────────────────────────────────────────────

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void WE_SetIdleFPS(int fps);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void WE_SetActiveFPS(int fps);

        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        public static extern void WE_SetOverlayAlpha(float alpha);

        // ── Debug ─────────────────────────────────────────────────────────────

        // const char* trong C++ → IntPtr trong C# (sau đó marshal thành string)
        [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr WE_GetVersion();

        public static string GetVersion()
            => Marshal.PtrToStringAnsi(WE_GetVersion()) ?? "unknown";
    }

    // ── Modifier key constants (khớp với Windows.h) ───────────────────────────
    public static class ModifierKeys
    {
        public const uint Alt     = 0x0001;
        public const uint Control = 0x0002;
        public const uint Shift   = 0x0004;
        public const uint Win     = 0x0008;
    }

    // ── Virtual key codes thường dùng ─────────────────────────────────────────
    public static class VirtualKeys
    {
        public const uint F1  = 0x70;
        public const uint F2  = 0x71;
        public const uint F12 = 0x7B;
        public const uint W   = 0x57;
        public const uint E   = 0x45;
    }
}