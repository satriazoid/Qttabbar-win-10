# QTTabBarLite - Lightweight Win32 Tabbed Explorer

> Adds tabbed navigation to Windows File Explorer as a single pure-C++ COM DLL; no .NET, no Qt.

[![Windows](https://img.shields.io/badge/Windows-10%2F11%20x64-blue.svg)](https://www.microsoft.com/en-us/windows)
[![Language](https://img.shields.io/badge/Language-C%2B%2B17-blue.svg)](https://en.cppreference.com/w/cpp)
[![Build](https://img.shields.io/badge/Build-CMake%203.15%2B-green.svg)](https://cmake.org/)

## Screenshot

![Windows Explorer with QTTabBarLite tab strip below the address bar](explorer-tabstrip.png)

The tab strip sits below the address/search bar, starting at the left edge of the
file pane. The nav pane (Quick Access) on the left stays fully visible.

## 1. Features

- Click a tab to switch folders via `IShellBrowser::BrowseObject`; no new window.
- `Ctrl+TAB` / `Ctrl+Shift+TAB` switch tabs (thread-local Explorer keyboard hook).
- `+` button opens a folder picker; the chosen folder becomes a new tab.
- Right-click a folder or the pane background -> "Open in new tab" (menu CLSID `{71544241-0002-0000-0000-000000000002}`).
- Close a tab: click the tab's `x` (the whole tab turns red on hover) or middle-click the tab.
- Drag a tab left/right past its neighbour to reorder tabs.
- When tabs overflow the strip width, left/right chevron buttons scroll them.
- Strip follows Explorer's light/dark theme (`AppsUseLightTheme`); tabs are rounded Segoe UI chips with ellipsized titles.

## 2. Strip layout

- The strip is a child of the Explorer frame; its top is anchored to the ReBar bottom (absolute, cached per frame), so layout ticks cannot drift it.
- The strip starts at the file pane's left edge, so Quick Access is never covered.
- The file pane window is never moved from outside: Explorer lays it out relative to its current rect, so external moves accumulate on every pass.
- Space for the strip is reserved inside Explorer's own layout: the DefView host's (`CtrlNotifySink`) proposed rect is adjusted in `WM_WINDOWPOSCHANGING` (y += stripH, cy -= stripH), and DefView is clamped to the host's client height.
- The strip moves with `SWP_NOREDRAW` plus a no-erase repaint, so resizing never flashes white.

### 2.1 Actual Results

Measured live on the build machine, 2026-12-29 (window client 1055 px wide):

| Item | Value |
|---|---|
| Strip rect | top **189**, bottom **218** (height 29 px), left 162 |
| DefView top | **218** — equals the strip bottom, zero overlap |
| Drift after 8 s of layout ticks | **none** (rect identical) |
| Resize +80x40 then restore | **exact restore** (DefView bottom 571 -> 611 -> 571) |
| Exports | **4** — DllGetClassObject, DllCanUnloadNow, DllRegisterServer, DllUnregisterServer (objdump, 2026-12-29) |
| DLL size (MinGW, static CRT) | **801.7 KB** (820,891 bytes, 2026-12-29) |

Note: pixel values depend on frame size and DPI; the invariants are DefView top = strip bottom and zero drift across ticks and resizes.

## 3. Registration

- Main CLSID `{71544241-0001-0000-0000-000000000001}` ("QTTabBarLite Shell Extension", ThreadingModel Apartment).
- Menu CLSID `{71544241-0002-0000-0000-000000000002}` for the context-menu handler.
- Per-user, no admin: `register_peruser.ps1` writes the CLSID + InprocServer32, a Browser Helper Objects key, a ShellServiceObjects key, the Approved list, and three ContextMenuHandlers keys (Directory, Folder, Directory\Background) under HKCU.
- System-wide, admin: `register.reg` plus `regsvr32 /s QTTabBarLite.dll` (`bho_hklm.reg` covers the HKLM BHO key).
- The registry InprocServer32 points at `bin\QTTabBarLite.dll`, so every build must be copied there and Explorer restarted.

## Quick Start

### Prerequisites

- Windows 10/11 (x64)
- CMake 3.15+
- MSVC (Visual Studio 2019+) or MinGW-w64 (g++, mingw32-make) on PATH

### Execution

```powershell
# Automatic: uses MSVC when cl is on PATH, otherwise MinGW Makefiles
powershell -ExecutionPolicy Bypass -File qttabbar-lite\build.sh
```

```powershell
# Manual (MinGW)
cmake -G "MinGW Makefiles" -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

```powershell
# Deploy and register (per-user), then restart Explorer
Copy-Item build\QTTabBarLite.dll bin\ -Force
powershell -ExecutionPolicy Bypass -File register_peruser.ps1
taskkill /f /im explorer.exe
Start-Process explorer.exe
```

Output: `build\QTTabBarLite.dll` (single x64 DLL). MinGW links the C++ runtime statically (`-static`), so no runtime DLLs are needed.

## Folder Structure

```
Qtabbar/
├── bin/
│   └── QTTabBarLite.dll
├── build/
├── configs/
│   └── QTTabBarLiteConfig.xml
├── docs/
│   ├── README.md
│   ├── architecture.md
│   ├── build.md
│   ├── known-issues.md
│   ├── prd.md
│   ├── release.md
│   └── roadmap.md
├── include/
│   └── QTTabBarLite.h
├── qttabbar-lite/
│   ├── CMakeLists.txt
│   ├── build.cmd
│   ├── build.sh
│   ├── configs/
│   │   └── QTTabBarLiteConfig.xml
│   ├── install.bat
│   ├── src/
│   │   └── QTTabBarLite.cpp
│   ├── uninstall.bat
│   └── verify_exports.bat
├── .gitignore
├── CMakeLists.txt
├── README.md
├── TESTPLAN.md
├── bho_hklm.reg
├── explorer-tabstrip.png
├── findstrip.ps1
├── install.bat
├── loadtest.ps1
├── package.bat
├── qttabbar-lite.def
├── register.reg
├── register_peruser.ps1
├── shot.png
├── verify.ps1
└── winact.ps1
```

`bin/` and `build/` are git-ignored build/deploy output; the tree shows them because they exist on disk.

## Notes

- Root and `qttabbar-lite/` each ship a CMakeLists.txt that build the same DLL from the same single source.
- Registration is per-user (HKCU, no admin); the `.reg` paths are the system-wide (admin) alternative.
- Tabs are per-window: no cross-window sync, no tab history.
- Full design in `docs/` (PRD, architecture, build, roadmap, release, known issues); test matrix in `TESTPLAN.md`.
- No LICENSE file is included yet.

## Author

satriazoid - GitHub: `satriazoid`

## License

No license file is included in the repository yet.
