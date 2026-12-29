# QTTabBarLite - Lightweight Win32 Tabbed Explorer

A pure-C++ extension for Windows 10/11 that adds tabbed windows inside File Explorer.
No .NET Framework required, no Qt libraries. Built as a single COM server (`DllRegisterServer`)
and registered via `IShellBrowser`.

## Screenshot

![Windows Explorer with QTTabBarLite tab strip below the address bar](explorer-tabstrip.png)

The tab strip appears below the address/search bar, starting from the left edge of
the file pane. The nav pane (Quick Access) on the left stays fully visible.

### Features

- **Tabs within one Explorer window**: click a tab to switch folders
  (`IShellBrowser::BrowseObject`), without opening a new window.
- **`Ctrl+TAB` / `Ctrl+Shift+TAB`**: switch tabs via a thread-local Explorer keyboard hook.
- **`+` button**: opens a folder picker; the selected folder becomes a new tab.
- **Right-click a folder, choose "Open in new tab"**: context-menu handler; also works on the folder background.
- **Close a tab**: click the `x` on the tab (red on hover), or middle-click the tab.

### Recent updates

- Strip no longer covers **Quick Access**: the anchor moved to the left edge of
  the file pane (`SHELLDLL_DefView`), and it follows when the nav-pane splitter is
  dragged (500 ms refresh timer).
- **Resize without white flash**: the strip is moved with `SWP_NOREDRAW` + repaint
  with no erase; it is hidden and positioned before first appearing.
- **`x` and `+` icons redrawn cleanly**: vector glyphs centered in their own rects,
  vertically centered on the tab; `x` has a pill background when the tab is
  active/hover, solid red when hovered to close.
- **Color scheme follows Explorer**: light/dark theme read from the registry
  (`AppsUseLightTheme`); active tab gradients from chrome with a blue top accent,
  Segoe UI font, long titles ellipsized.
- File pane shifted down by the strip height: the DefView host's proposed
  rect is adjusted in `WM_WINDOWPOSCHANGING`, so the pane's top row (column
  headers in Details view, first icon row in Large/Medium/Tiles) stays visible
  below the strip instead of being covered.

## Features (core only)
- Create / delete / close tabs.
- Switch between tabs (Ctrl+TAB).
- Scroll within a tab.

## Requirements
- Windows 10/11 (x64)
- Visual Studio 2019+ (MSVC) or MinGW-w64 + CMake 3.15+

## Build
MSVC:
```
cmake -B build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
MinGW-w64:
```
cmake -G "MinGW Makefiles" -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```
Or run `qttabbar-lite\build.cmd` (Windows) / `qttabbar-lite\build.sh` (PowerShell), which pick MSVC or MinGW automatically.
Output: `build\QTTabBarLite.dll` (x64, single DLL). MinGW builds link the C++ runtime statically, so no MinGW runtime DLLs are needed.

## Install
- System-wide (needs admin): `register.reg` + `regsvr32 /s QTTabBarLite.dll`.
- Per-user (no admin): `powershell -ExecutionPolicy Bypass -File register_peruser.ps1`, then restart Explorer.
The per-user path writes `HKCU\Software\Classes\CLSID\...` plus a `ShellServiceObjects` entry (File Explorer loads tab extensions via ShellServiceObjects, not the legacy IE BHO).

## Test (Phase 4 checklist)
| # | Action | Expected |
|---|---|---|
| 1 | `dumpbin /exports QTTabBarLite.dll` | 4 exports: DllGetClassObject, DllCanUnloadNow, DllRegisterServer, DllUnregisterServer |
| 2 | `regsvr32 /s /u QTTabBarLite.dll` | no crash, exit 0 |
| 3 | `reg query HKCR\CLSID\{71544241-0001-0000-0000-000000000001\}\InprocServer32` | key exists, default = DLL path |
| 4 | Restart explorer, tab strip appears above the pane | |
| 5 | Tab switch Ctrl+TAB, middle-click close, scroll tab | |
| 6 | Event Viewer with no errors | |

## Known issues (v1)
- Tab click / Ctrl+TAB navigate the Explorer pane via `IShellBrowser::BrowseObject`.
- `+` opens a folder picker; new tab navigates to the chosen folder.
- Right-click any folder -> "Open in new tab" (context-menu shell handler,
  CLSID `{...0002}`). Also on folder background.
- Strip background matches Explorer's theme (reads `AppsUseLightTheme`); tabs
  use adaptive colors so nothing clashes with Explorer's own scheme.
- Strip is a child of the frame, anchored under the address band and
  starting at the file pane's left edge, so the nav pane (Quick Access) stays
  visible. The file pane's host rect is adjusted in its
  `WM_WINDOWPOSCHANGING` so the pane starts below the strip; the pane window
  is never moved directly (Explorer's layout accumulates external moves).
  Moved with `SWP_NOREDRAW` + no-erase repaint (no white flash on resize).
- Tabs are rounded Segoe UI chips with ellipsis titles; the close `x` and the
  new-tab `+` are vector glyphs with their own hover states and hit rects.
- Tabs are per-window; no cross-window sync, no history. Tabs can be
  drag-reordered by dragging a tab left/right past its neighbour.
- Ctrl+TAB handled by a thread-local `WH_KEYBOARD` hook scoped to the Explorer UI thread.
- Static MinGW link with -Os produces ~785 KB. Size not a constraint; layout follows Explorer's own scheme (overlay below the search/address row, DirectUI intact).
- Shell-service `IShellService` is declared locally (MinGW's `shdeprecated.h` ships a different `IShellService`).

See `docs/prd.md` & `docs/architecture.md` for full design.
