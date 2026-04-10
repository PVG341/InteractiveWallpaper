# Phase 2 — Build & Test Guide

## Cấu trúc files Phase 2

```
core/src/
  WorkerW.h       ← Header với MonitorInfo, diagnostics API
  WorkerW.cpp     ← Implementation đầy đủ với 3 fallback strategies

tools/workerw_test/
  WorkerWTest.cpp ← Standalone test exe (không cần DLL)
  CMakeLists.txt
```

---

## Bước 1 — Cấu hình CMake (chỉ cần làm 1 lần)

Mở VS Code, nhấn `Ctrl+Shift+P` → gõ **"CMake: Select Kit"**
→ Chọn: `Visual Studio Community 2022 Release - amd64`

Sau đó: `Ctrl+Shift+P` → **"CMake: Configure"**

Hoặc dùng terminal:
```powershell
cd WallpaperEngine
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

---

## Bước 2 — Build WorkerWTest

Trong VS Code: `Ctrl+Shift+P` → **"Tasks: Run Task"** → **"CMake: Build WorkerWTest"**

Hoặc terminal:
```powershell
cmake --build build --config Debug --target WorkerWTest
```

Build thành công khi thấy:
```
[100%] Linking CXX executable WorkerWTest.exe
Build succeeded.
```

---

## Bước 3 — Chạy test

`Ctrl+Shift+P` → **"Tasks: Run Task"** → **"Test: Phase 2 WorkerW"**

Hoặc:
```powershell
.\shell\bin\Debug\WorkerWTest.exe
```

### Kết quả mong đợi

```
╔══════════════════════════════════════════╗
║     WallpaperEngine — Phase 2 Test       ║
╚══════════════════════════════════════════╝

[ TEST 1 ] WorkerW Initialization
  [OK] Monitors: 1 | #0 1920x1080@(0,0) 96dpi[P]
  [OK] Step 1: OK
  [OK] Step 2: OK — HWND=0x00030120
  [OK] Step 3: OK — HWND=0x00050088 1920x1080 @ (0,0)
✓ PASS: WorkerW initialized successfully!

[ TEST 2 ] Direct2D Render — Red fill for 3 seconds
  ← Desktop chuyển ĐỎ trong 3 giây ←
✓ PASS: Rendered ~180 frames (~60 fps)

[ TEST 3 ] Cleanup & Wallpaper Restore
✓ WorkerW shutdown complete

╔══════════════════════════════════════════╗
║  TEST 1 WorkerW Init     ✓ PASS         ║
║  TEST 2 D2D Color Fill   ✓ PASS         ║
║  TEST 3 Cleanup          ✓ PASS         ║
╚══════════════════════════════════════════╝
All tests passed! Phase 2 is complete.
```

---

## Troubleshooting

### Lỗi: "WorkerW not found after 5 attempts"

**Nguyên nhân phổ biến:**

1. **Desktop icons bị tắt** → Right-click desktop → View → Show desktop icons ✓
2. **Explorer chưa chạy** → `Ctrl+Shift+Esc` → Task Manager → New task → `explorer.exe`
3. **3rd party shell** (như Cairo Shell) → Thử với Windows Explorer mặc định
4. **Lần đầu sau restart** → Đôi khi cần gọi `SpawnWorkerW()` 2 lần, test tự retry rồi

**Quick fix:**
```powershell
# Restart explorer (PowerShell admin)
Stop-Process -Name explorer -Force
Start-Process explorer
# Chờ 2 giây rồi chạy lại test
```

---

### Lỗi: "RegisterClassExW failed" Win32=1410

Error 1410 = `ERROR_CLASS_ALREADY_EXISTS` — bình thường nếu chạy test nhiều lần.
Code đã handle case này, nhưng nếu vẫn fail thì:
```powershell
# Kill mọi instance cũ của test
taskkill /f /im WorkerWTest.exe
# Chạy lại
```

---

### Desktop chuyển đỏ nhưng chỉ một phần màn hình

→ `SM_CXVIRTUALSCREEN` trả về sai. Check log: `Virtual screen: ...`

Nếu multi-monitor và chỉ phủ primary:
- Update driver GPU
- Đảm bảo DPI scaling của các màn hình được set đúng

---

### Desktop KHÔNG chuyển đỏ dù Init thành công

→ `CreateHwndRenderTarget` thất bại (D2D không tạo được swap chain trên WorkerW window)

Kiểm tra:
1. GPU driver có hỗ trợ Direct2D không (rất cũ có thể không có)
2. Chạy `dxdiag` → DirectDraw và Direct3D Acceleration: Enabled

---

## Sau khi Phase 2 test passed

Có thể xóa `tools/` nếu không cần debug nữa, hoặc giữ lại cho sau.

**Bước tiếp theo:** Phase 3 — GIF Renderer (WIC decode + D2D animation loop)
