using System;
using System.Collections.Generic;
using System.IO;
using System.Windows;
using WallpaperShell.Interop;
using WallpaperShell.Models;

namespace WallpaperShell
{
    // ═══════════════════════════════════════════════════════════════════════════
    //  EngineService.cs  —  Facade bọc toàn bộ P/Invoke calls
    //
    //  Lý do tách riêng khỏi App.xaml.cs:
    //    1. Giữ callback delegate reference (tránh GC collect)
    //    2. Track GIF IDs để unload đúng cách
    //    3. Xử lý error một chỗ
    //    4. Dễ mock/test hơn
    // ═══════════════════════════════════════════════════════════════════════════

    public class EngineService
    {
        // ── State ──────────────────────────────────────────────────────────────
        private bool _running;
        private readonly Dictionary<string, int> _loadedGifs = new(); // path → gifId

        // GifId cho từng slot
        private int _baseId     = -1;
        private int _clickId    = -1;
        private int _dragId     = -1;
        private int _hotkeyId   = -1;

        // QUAN TRỌNG: giữ delegate reference để GC không collect
        // Nếu bị collect → Access Violation khi C++ gọi callback
        private WallpaperEventCallback? _callbackDelegate;

        // ── Events ─────────────────────────────────────────────────────────────
        public event Action<WallpaperEventType, int, int>? OnEngineEvent;
        public event Action<string>? OnError;

        // ── Init / Shutdown ────────────────────────────────────────────────────

        public bool Start()
        {
            if (_running) return true;

            _callbackDelegate = EngineCallback;
            var result = CoreInterop.WE_Initialize(_callbackDelegate);

            if (result != WallpaperResult.Ok)
            {
                string msg = result switch
                {
                    WallpaperResult.ErrNoWorkerW  => "Không tìm thấy WorkerW layer.\nBảo đảm đang dùng Windows 10/11 với Explorer.",
                    WallpaperResult.ErrD2DFailed  => "Direct2D khởi tạo thất bại.\nThử cập nhật driver GPU.",
                    WallpaperResult.ErrHookFailed => "Không cài được input hook.\nThử chạy với quyền Administrator.",
                    _                             => $"Engine lỗi: {result}"
                };
                OnError?.Invoke(msg);
                return false;
            }

            _running = true;
            return true;
        }

        public void Stop()
        {
            if (!_running) return;
            CoreInterop.WE_Shutdown();
            _loadedGifs.Clear();
            _baseId = _clickId = _dragId = _hotkeyId = -1;
            _running = false;
        }

        // ── GIF Loading ────────────────────────────────────────────────────────

        /// <summary>
        /// Load GIF vào engine. Trả về gifId >= 0, hoặc -1 nếu thất bại.
        /// Tự động cache: load cùng path 2 lần → trả về ID đã load.
        /// </summary>
        public int LoadGif(string path)
        {
            if (!_running || !File.Exists(path)) return -1;

            // Cache check
            if (_loadedGifs.TryGetValue(path, out int existingId))
                return existingId;

            var result = CoreInterop.WE_LoadGif(path, out int gifId);
            if (result != WallpaperResult.Ok)
            {
                OnError?.Invoke($"Không load được GIF: {Path.GetFileName(path)}\n({result})");
                return -1;
            }

            _loadedGifs[path] = gifId;
            return gifId;
        }

        private void UnloadGifIfLoaded(ref int id, string? path)
        {
            if (id >= 0)
            {
                CoreInterop.WE_UnloadGif(id);
                if (path != null) _loadedGifs.Remove(path);
                id = -1;
            }
        }

        // ── GIF Slot Setters ───────────────────────────────────────────────────

        public bool SetBaseGif(string path)
        {
            UnloadGifIfLoaded(ref _baseId, null);
            int id = LoadGif(path);
            if (id < 0) return false;
            CoreInterop.WE_SetBaseGif(id);
            _baseId = id;
            return true;
        }

        public bool SetClickAnimation(string path)
        {
            UnloadGifIfLoaded(ref _clickId, null);
            int id = LoadGif(path);
            if (id < 0) return false;
            CoreInterop.WE_SetClickAnimation(id);
            _clickId = id;
            return true;
        }

        public bool SetDragAnimation(string path)
        {
            UnloadGifIfLoaded(ref _dragId, null);
            int id = LoadGif(path);
            if (id < 0) return false;
            CoreInterop.WE_SetDragAnimation(id);
            _dragId = id;
            return true;
        }

        public bool SetHotkeyAnimation(string path)
        {
            UnloadGifIfLoaded(ref _hotkeyId, null);
            int id = LoadGif(path);
            if (id < 0) return false;
            CoreInterop.WE_SetHotkeyAnimation(id);
            _hotkeyId = id;
            return true;
        }

        // ── Settings ───────────────────────────────────────────────────────────

        public void ApplySettings(AppSettings s)
        {
            CoreInterop.WE_SetIdleFPS(s.IdleFPS);
            CoreInterop.WE_SetActiveFPS(s.ActiveFPS);
        }

        public bool RegisterHotkey(uint modifiers, uint vkey)
        {
            var result = CoreInterop.WE_RegisterHotkey(modifiers, vkey);
            return result == WallpaperResult.Ok;
        }

        // ── Restore GIFs từ saved settings ────────────────────────────────────

        public void RestoreFromSettings(AppSettings s)
        {
            ApplySettings(s);

            if (!string.IsNullOrEmpty(s.BaseGifPath)    && File.Exists(s.BaseGifPath))
                SetBaseGif(s.BaseGifPath);
            if (!string.IsNullOrEmpty(s.ClickGifPath)   && File.Exists(s.ClickGifPath))
                SetClickAnimation(s.ClickGifPath);
            if (!string.IsNullOrEmpty(s.DragGifPath)    && File.Exists(s.DragGifPath))
                SetDragAnimation(s.DragGifPath);
            if (!string.IsNullOrEmpty(s.HotkeyGifPath)  && File.Exists(s.HotkeyGifPath))
                SetHotkeyAnimation(s.HotkeyGifPath);

            if (s.HotkeyVirtualKey != 0)
                RegisterHotkey(s.HotkeyModifiers, s.HotkeyVirtualKey);
        }

        // ── Callback từ C++ (gọi từ dispatch thread) ───────────────────────────

        private void EngineCallback(int eventType, int x, int y)
        {
            // Dispatch về UI thread trước khi fire event
            // Application.Current?.Dispatcher.BeginInvoke(() =>
            System.Windows.Application.Current?.Dispatcher.BeginInvoke(() =>
            {
                OnEngineEvent?.Invoke((WallpaperEventType)eventType, x, y);
            });
        }

        public bool IsRunning => _running;
        public string Version => CoreInterop.GetVersion();
    }
}
