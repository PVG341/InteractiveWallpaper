using System;
using System.Windows;
using System.Windows.Forms;   // NotifyIcon, ContextMenuStrip
using System.Drawing;
using Microsoft.Win32;
using WallpaperShell.Interop;
using WallpaperShell.Models;

namespace WallpaperShell
{
    // ═══════════════════════════════════════════════════════════════════════════
    //  App.xaml.cs  —  Application entry point
    //
    //  Lifecycle:
    //    OnStartup → load settings → start engine → restore GIFs → show tray
    //    OnExit    → save settings → stop engine → destroy tray
    // ═══════════════════════════════════════════════════════════════════════════

    public partial class App : System.Windows.Application
    {
        // ── Singletons ────────────────────────────────────────────────────────
        public static EngineService Engine   { get; private set; } = null!;
        public static AppSettings   Settings { get; private set; } = null!;

        // ── Tray ──────────────────────────────────────────────────────────────
        private NotifyIcon?        _trayIcon;
        private ContextMenuStrip?  _trayMenu;
        private MainWindow?        _mainWindow;

        // ── Startup ───────────────────────────────────────────────────────────

        protected override void OnStartup(StartupEventArgs e)
        {
            base.OnStartup(e);

            // 1. Load settings
            Settings = AppSettings.Load();

            // 2. Start engine
            Engine = new EngineService();
            Engine.OnError += msg =>
                System.Windows.MessageBox.Show(msg, "WallpaperEngine",
                    MessageBoxButton.OK, MessageBoxImage.Warning);

            Engine.OnEngineEvent += (type, x, y) =>
            {
                // Event từ C++ — UI đã được dispatch về UI thread bởi EngineService
                // Có thể update status ở đây nếu cần
            };

            if (!Engine.Start())
            {
                Shutdown();
                return;
            }

            // 3. Restore GIFs từ settings
            Engine.RestoreFromSettings(Settings);

            // 4. Setup tray icon
            SetupTrayIcon();

            // 5. Auto-startup registry
            ApplyStartupSetting(Settings.RunOnStartup);
        }

        // ── Tray Icon ──────────────────────────────────────────────────────────

        private void SetupTrayIcon()
        {
            _trayMenu = new ContextMenuStrip();

            // Thêm menu items
            AddMenuItem("⚙  Settings",              OnMenuSettings);
            _trayMenu.Items.Add(new ToolStripSeparator());
            AddMenuItem("🖼  Set base wallpaper...", OnMenuBaseGif);
            AddMenuItem("🖱  Set click animation...", OnMenuClickGif);
            AddMenuItem("↔  Set drag animation...", OnMenuDragGif);
            AddMenuItem("⌨  Set hotkey animation...", OnMenuHotkeyGif);
            _trayMenu.Items.Add(new ToolStripSeparator());
            AddMenuItem("❌  Exit",                  OnMenuExit);

            _trayIcon = new NotifyIcon
            {
                Text            = "WallpaperEngine",
                ContextMenuStrip = _trayMenu,
                Visible         = true,
            };

            // Tạo icon từ resource hoặc fallback hình chữ nhật màu xanh
            _trayIcon.Icon = CreateFallbackIcon();

            // Double-click mở Settings
            _trayIcon.DoubleClick += (_, _) => OpenSettings();

            ShowBalloon("WallpaperEngine đang chạy",
                        "Double-click tray icon để mở Settings", 2000);
        }

        private void AddMenuItem(string text, EventHandler handler)
        {
            var item = new ToolStripMenuItem(text);
            item.Click += handler;
            _trayMenu!.Items.Add(item);
        }

        private static Icon CreateFallbackIcon()
        {
            // Tạo icon 16x16 đơn giản nếu không có file .ico
            using var bmp = new Bitmap(16, 16);
            using var g   = Graphics.FromImage(bmp);
            g.Clear(Color.FromArgb(80, 140, 255));
            g.FillEllipse(Brushes.White, 3, 3, 10, 10);
            return Icon.FromHandle(bmp.GetHicon());
        }

        private void ShowBalloon(string title, string msg, int timeoutMs = 3000)
        {
            _trayIcon?.ShowBalloonTip(timeoutMs, title, msg, ToolTipIcon.None);
        }

        // ── Menu Handlers ──────────────────────────────────────────────────────

        private void OnMenuSettings(object? s, EventArgs e) => OpenSettings();

        private void OnMenuBaseGif(object? s, EventArgs e)
        {
            string? path = PickGif("Base wallpaper");
            if (path == null) return;
            if (Engine.SetBaseGif(path))
            {
                Settings.BaseGifPath = path;
                Settings.Save();
                ShowBalloon("Base wallpaper đặt thành công", System.IO.Path.GetFileName(path));
            }
        }

        private void OnMenuClickGif(object? s, EventArgs e)
        {
            string? path = PickGif("Click animation");
            if (path == null) return;
            if (Engine.SetClickAnimation(path))
            {
                Settings.ClickGifPath = path;
                Settings.Save();
                ShowBalloon("Click animation đặt thành công", "Click lên desktop để thử!");
            }
        }

        private void OnMenuDragGif(object? s, EventArgs e)
        {
            string? path = PickGif("Drag animation");
            if (path == null) return;
            if (Engine.SetDragAnimation(path))
            {
                Settings.DragGifPath = path;
                Settings.Save();
                ShowBalloon("Drag animation đặt thành công", "Kéo chuột trên desktop để thử!");
            }
        }

        private void OnMenuHotkeyGif(object? s, EventArgs e)
        {
            string? path = PickGif("Hotkey animation");
            if (path == null) return;
            if (Engine.SetHotkeyAnimation(path))
            {
                Settings.HotkeyGifPath = path;
                Settings.Save();
                ShowBalloon("Hotkey animation đặt thành công",
                    $"Nhấn hotkey để thử!");
            }
        }

        private void OnMenuExit(object? s, EventArgs e) => RequestShutdown();

        // ── Settings Window ────────────────────────────────────────────────────

        private void OpenSettings()
        {
            if (_mainWindow != null && _mainWindow.IsVisible)
            {
                _mainWindow.Activate();
                return;
            }
            _mainWindow = new MainWindow();
            _mainWindow.Show();
        }

        // ── File Picker ────────────────────────────────────────────────────────

        private static string? PickGif(string title)
        {
            // using var dlg = new OpenFileDialog
            var dlg = new Microsoft.Win32.OpenFileDialog
            {
                Title  = $"Chọn GIF — {title}",
                Filter = "GIF files|*.gif|All image files|*.gif;*.png;*.jpg|All files|*.*",
            };
            // return dlg.ShowDialog() == System.Windows.Forms.DialogResult.OK
            //        ? dlg.FileName : null;

            return dlg.ShowDialog() == true ? dlg.FileName : null;
        }

        // ── Startup Registry ───────────────────────────────────────────────────

        public static void ApplyStartupSetting(bool enable)
        {
            const string keyPath = @"SOFTWARE\Microsoft\Windows\CurrentVersion\Run";
            const string appName = "WallpaperEngine";

            using var key = Registry.CurrentUser.OpenSubKey(keyPath, writable: true);
            if (key == null) return;

            if (enable)
            {
                string exePath = System.Reflection.Assembly.GetExecutingAssembly().Location
                                 .Replace(".dll", ".exe");
                key.SetValue(appName, $"\"{exePath}\"");
            }
            else
            {
                key.DeleteValue(appName, throwOnMissingValue: false);
            }
        }

        // ── Shutdown ───────────────────────────────────────────────────────────

        public void RequestShutdown()
        {
            Settings.Save();
            Engine.Stop();

            _trayIcon?.Dispose();
            _trayIcon = null;
            _trayMenu?.Dispose();

            Shutdown();
        }

        protected override void OnExit(ExitEventArgs e)
        {
            // Safety: đảm bảo engine dừng kể cả khi Shutdown() không được gọi đúng
            if (Engine?.IsRunning == true)
            {
                Settings?.Save();
                Engine.Stop();
            }
            _trayIcon?.Dispose();
            base.OnExit(e);
        }
    }
}
