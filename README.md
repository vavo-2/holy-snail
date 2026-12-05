# holy-snail

Lightweight taskbar system monitor for Windows 10/11 featuring a procedural pixel kiwi-snail.
Written in pure Win32 C++ with zero external dependencies (~1.5 MB RAM, ~0% idle CPU).

## Features
- **Native Taskbar Integration:** Transparent background (`LWA_COLORKEY`) with subtle hover highlight and 120 FPS smooth layout/dragging transitions.
- **Fullscreen Auto-Hide:** Automatically hides when fullscreen games or videos are active.
- **Direct Hardware & Kernel Telemetry:**
  - **GPU Temp:** 3-tier fallback (`D3DKMTQueryAdapterInfo` WDDM kernel query for Intel/AMD/NVIDIA, `nvapi64.dll`, and `atiadlxx.dll`).
  - **Active Window FPS:** Real-time frame counting for the foreground process via `Microsoft-Windows-DxgKrnl` ETW trace.
  - **CPU & RAM:** Native `GetSystemTimes` and `GlobalMemoryStatusEx`.
  - **Ping:** Async ICMP echo (`IcmpSendEcho`) to `1.1.1.1` (Cloudflare) or `8.8.8.8` (Google).
- **Decoupled Architecture:**
  - `holy-snail.exe` — lightweight background taskbar & tray daemon.
  - `holy-snailcontrol.exe` — separate dark-themed configuration utility communicating via Shared Memory (`CreateFileMappingW`) and window messages.

## Controls
- **Drag (Hold LMB):** Move the widget smoothly along the taskbar.
- **Configure (RMB / MMB / Double-click LMB on widget or tray icon):** Launch `holy-snailcontrol.exe`.
- **`Alt + O`:** Toggle widget visibility.

## Build
1. Open the solution in **Visual Studio 2022** (`v143` toolset, Windows 10/11 SDK).
2. Select **Release | x64** and build the solution (`Ctrl + Shift + B`).
3. Keep `holy-snail.exe` and `holy-snailcontrol.exe` in the same directory.

> **Note:** Live active-window FPS tracking via ETW (`StartTraceW`) requires running as Administrator (or membership in the *Performance Log Users* group). All other sensors work without elevation.
 fps not work correctly
