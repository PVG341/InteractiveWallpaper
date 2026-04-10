using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace WallpaperShell.Models
{
    // ═══════════════════════════════════════════════════════════════════════════
    //  AppSettings.cs  —  Lưu và load cài đặt ứng dụng qua JSON
    //
    //  File lưu tại: %APPDATA%\WallpaperEngine\settings.json
    //  Tự động tạo thư mục nếu chưa có.
    // ═══════════════════════════════════════════════════════════════════════════

    public class AppSettings
    {
        // ── GIF paths ──────────────────────────────────────────────────────────
        public string? BaseGifPath     { get; set; }
        public string? ClickGifPath    { get; set; }
        public string? DragGifPath     { get; set; }
        public string? HotkeyGifPath   { get; set; }

        // ── Performance ───────────────────────────────────────────────────────
        public int  IdleFPS            { get; set; } = 30;
        public int  ActiveFPS          { get; set; } = 60;
        public float OverlayAlpha      { get; set; } = 1.0f;

        // ── Hotkey ────────────────────────────────────────────────────────────
        // Lưu dạng số nguyên để serialize đơn giản
        public uint HotkeyModifiers    { get; set; } = 0x0006; // Ctrl+Shift
        public uint HotkeyVirtualKey   { get; set; } = 0x57;   // 'W'

        // ── Startup ───────────────────────────────────────────────────────────
        public bool RunOnStartup       { get; set; } = false;

        // ── Window state ──────────────────────────────────────────────────────
        public double WindowLeft       { get; set; } = double.NaN;
        public double WindowTop        { get; set; } = double.NaN;

        // ── Persistence ───────────────────────────────────────────────────────

        private static readonly string SettingsDir =
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
                         "WallpaperEngine");

        private static readonly string SettingsPath =
            Path.Combine(SettingsDir, "settings.json");

        private static readonly JsonSerializerOptions JsonOpts = new()
        {
            WriteIndented           = true,
            DefaultIgnoreCondition  = JsonIgnoreCondition.WhenWritingNull,
        };

        /// <summary>Load từ file, trả về default nếu file không tồn tại hoặc lỗi.</summary>
        public static AppSettings Load()
        {
            try
            {
                if (!File.Exists(SettingsPath)) return new AppSettings();
                string json = File.ReadAllText(SettingsPath);
                return JsonSerializer.Deserialize<AppSettings>(json, JsonOpts)
                       ?? new AppSettings();
            }
            catch
            {
                // File corrupt → trả về default, không crash
                return new AppSettings();
            }
        }

        /// <summary>Lưu xuống file. Tạo thư mục nếu chưa có.</summary>
        public void Save()
        {
            try
            {
                Directory.CreateDirectory(SettingsDir);
                string json = JsonSerializer.Serialize(this, JsonOpts);
                File.WriteAllText(SettingsPath, json);
            }
            catch
            {
                // Lỗi lưu → im lặng (không crash app)
            }
        }

        /// <summary>Xóa file settings (reset về default).</summary>
        public static void Delete()
        {
            try { if (File.Exists(SettingsPath)) File.Delete(SettingsPath); }
            catch { }
        }
    }
}
