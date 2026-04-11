using System;
using System.IO;
using System.Windows;
using Microsoft.Win32;
using WallpaperShell.Models;

namespace WallpaperShell
{
    public partial class MainWindow : Window
    {
        private AppSettings Settings => App.Settings;
        private EngineService Engine  => App.Engine;
        private bool _suppressEvents = false; // Tránh event loop khi load settings

        public MainWindow()
        {
            InitializeComponent();
            LoadFromSettings();
        }

        // ── Load settings vào UI ───────────────────────────────────────────────

        private void LoadFromSettings()
        {
            _suppressEvents = true;

            VersionLabel.Text = $"v1.0 — Core: {Engine.Version}";

            SetPathLabel(BaseGifPath,    Settings.BaseGifPath);
            SetPathLabel(ClickGifPath,   Settings.ClickGifPath);
            SetPathLabel(DragGifPath,    Settings.DragGifPath);
            SetPathLabel(HotkeyGifPath,  Settings.HotkeyGifPath);

            IdleFpsSlider.Value   = Settings.IdleFPS;
            ActiveFpsSlider.Value = Settings.ActiveFPS;
            IdleFpsLabel.Text     = Settings.IdleFPS.ToString();
            ActiveFpsLabel.Text   = Settings.ActiveFPS.ToString();

            StartupCheckBox.IsChecked = Settings.RunOnStartup;

            // Khôi phục vị trí window nếu đã lưu
            if (!double.IsNaN(Settings.WindowLeft) && Settings.WindowLeft >= 0)
                Left = Settings.WindowLeft;
            if (!double.IsNaN(Settings.WindowTop) && Settings.WindowTop >= 0)
                Top = Settings.WindowTop;

            _suppressEvents = false;
        }

        private static void SetPathLabel(System.Windows.Controls.TextBox box, string? path)
        {
            box.Text = string.IsNullOrEmpty(path) ? "(not set)"
                       : Path.GetFileName(path);
            box.ToolTip = path;
            box.Foreground = string.IsNullOrEmpty(path)
                ? System.Windows.Media.Brushes.Gray
                : System.Windows.Media.Brushes.DarkSlateGray;
        }

        // ── GIF Pickers ────────────────────────────────────────────────────────

        private void OnPickBase(object sender, RoutedEventArgs e)
        {
            string? path = PickGif("Base wallpaper");
            if (path == null) return;
            if (Engine.SetBaseGif(path))
            {
                Settings.BaseGifPath = path;
                Settings.Save();
                SetPathLabel(BaseGifPath, path);
            }
        }

        private void OnPickClick(object sender, RoutedEventArgs e)
        {
            string? path = PickGif("Click animation");
            if (path == null) return;
            if (Engine.SetClickAnimation(path))
            {
                Settings.ClickGifPath = path;
                Settings.Save();
                SetPathLabel(ClickGifPath, path);
            }
        }

        private void OnPickDrag(object sender, RoutedEventArgs e)
        {
            string? path = PickGif("Drag animation");
            if (path == null) return;
            if (Engine.SetDragAnimation(path))
            {
                Settings.DragGifPath = path;
                Settings.Save();
                SetPathLabel(DragGifPath, path);
            }
        }

        private void OnPickHotkey(object sender, RoutedEventArgs e)
        {
            string? path = PickGif("Hotkey animation");
            if (path == null) return;
            if (Engine.SetHotkeyAnimation(path))
            {
                Settings.HotkeyGifPath = path;
                Settings.Save();
                SetPathLabel(HotkeyGifPath, path);
            }
        }

        // ── Clear Buttons ──────────────────────────────────────────────────────

        private void OnClearBase(object sender, RoutedEventArgs e)
        {
            Settings.BaseGifPath = null;
            Settings.Save();
            SetPathLabel(BaseGifPath, null);
        }

        private void OnClearClick(object sender, RoutedEventArgs e)
        {
            Settings.ClickGifPath = null;
            Settings.Save();
            SetPathLabel(ClickGifPath, null);
        }

        private void OnClearDrag(object sender, RoutedEventArgs e)
        {
            Settings.DragGifPath = null;
            Settings.Save();
            SetPathLabel(DragGifPath, null);
        }

        private void OnClearHotkey(object sender, RoutedEventArgs e)
        {
            Settings.HotkeyGifPath = null;
            Settings.Save();
            SetPathLabel(HotkeyGifPath, null);
        }

        // ── FPS Sliders ────────────────────────────────────────────────────────

        private void OnIdleFpsChanged(object sender,
            System.Windows.RoutedPropertyChangedEventArgs<double> e)
        {
            if (_suppressEvents || IdleFpsLabel == null) return;
            int fps = (int)e.NewValue;
            IdleFpsLabel.Text = fps.ToString();
            // App.Engine.ApplySettings(Settings with { IdleFPS = fps });
            App.Engine.ApplySettings(Settings);
            Settings.IdleFPS = fps;
            Settings.Save();
        }

        private void OnActiveFpsChanged(object sender,
            System.Windows.RoutedPropertyChangedEventArgs<double> e)
        {
            if (_suppressEvents || ActiveFpsLabel == null) return;
            int fps = (int)e.NewValue;
            ActiveFpsLabel.Text = fps.ToString();
            // App.Engine.ApplySettings(Settings with { ActiveFPS = fps });
            App.Engine.ApplySettings(Settings);
            Settings.ActiveFPS = fps;
            Settings.Save();
        }

        // ── Startup ────────────────────────────────────────────────────────────

        private void OnStartupChecked(object sender, RoutedEventArgs e)
        {
            if (_suppressEvents) return;
            Settings.RunOnStartup = true;
            Settings.Save();
            App.ApplyStartupSetting(true);
        }

        private void OnStartupUnchecked(object sender, RoutedEventArgs e)
        {
            if (_suppressEvents) return;
            Settings.RunOnStartup = false;
            Settings.Save();
            App.ApplyStartupSetting(false);
        }

        // ── Window Events ──────────────────────────────────────────────────────

        private void OnWindowClosing(object sender,
            System.ComponentModel.CancelEventArgs e)
        {
            // Lưu vị trí window để lần sau mở đúng chỗ
            Settings.WindowLeft = Left;
            Settings.WindowTop  = Top;
            Settings.Save();

            // Không thực sự đóng — chỉ hide (engine vẫn chạy)
            e.Cancel = true;
            Hide();
        }

        // ── Helpers ────────────────────────────────────────────────────────────

        private static string? PickGif(string title)
        {
            // var dlg = new OpenFileDialog
            var dlg = new Microsoft.Win32.OpenFileDialog
            {
                Title  = $"Chọn GIF — {title}",
                Filter = "GIF files|*.gif|All image files|*.gif;*.png|All files|*.*",
            };
            return dlg.ShowDialog() == true ? dlg.FileName : null;
        }
    }
}
