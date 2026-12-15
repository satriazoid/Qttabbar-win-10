# QTTabBarLite - Lightweight Win32 Tabbed Explorer

A pure-C++ extension for Windows 10/11 that adds tabbed windows inside File Explorer.
No .NET Framework required, no Qt libraries. Built as a single COM server (`DllRegisterServer`)
and registered via `IShellBrowser`.

## Tampilan

![Windows Explorer dengan tab strip QTTabBarLite di bawah address bar](docs/images/explorer-tabstrip.png)

Bar tab muncul di bawah address/search bar, mulai dari tepi kiri file pane —
nav pane (Quick Access) di sebelah kiri tetap terlihat penuh.

### Fungsi

- **Tab di dalam satu window Explorer** — klik tab untuk berpindah folder
  (`IShellBrowser::BrowseObject`), tanpa membuka window baru.
- **`Ctrl+TAB` / `Ctrl+Shift+TAB`** — pindah tab lewat hook keyboard thread-local Explorer.
- **Tombol `+`** — membuka folder picker; folder terpilih jadi tab baru.
- **Klik kanan folder → "Open in new tab"** — context-menu handler; juga di background folder.
- **Tutup tab** — klik `x` pada tab (hover = merah), atau klik tengah pada tab.

### Pembaruan terakhir

- Strip tidak lagi menimpa **Quick Access**: anchor pindah ke tepi kiri file
  pane (`SHELLDLL_DefView`), dan ikut menyesuaikan saat splitter nav pane digeser
  (refresh timer 500 ms).
- **Resize tanpa flash putih**: strip dipindah dengan `SWP_NOREDRAW` + repaint
  no-erase, dibuat hidden lalu diposisikan sebelum tampil pertama.
- **Icon `x` dan `+` digambar ulang rapi**: glyph vektor di tengah rect-nya
  sendiri, center vertikal ikut center tab; `x` punya pill bg saat tab
  aktif/hover dan merah penuh saat hover close.
- **Skema warna ikut Explorer**: tema terang/gelap dibaca dari registry
  (`AppsUseLightTheme`); tab aktif bergradasi dari chrome + aksen biru atas,
  font Segoe UI, judul panjang di-ellipsis.
- Tradeoff overlay tetap ada: baris atas file pane (~29px logis, header kolom
  di Details view) tertutup strip; isi folder tidak berubah.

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
| # | Aksi | Harapan |
|---|---|---|
| 1 | `dumpbin /exports QTTabBarLite.dll` | 4 export: DllGetClassObject, DllCanUnloadNow, DllRegisterServer, DllUnregisterServer |
| 2 | `regsvr32 /s /u QTTabBarLite.dll` | tidak crash, exit 0 |
| 3 | `reg query HKCR\CLSID\{71544241-0001-0000-0000-000000000001\}\InprocServer32` | key ada, default = path DLL |
| 4 | Restart explorer → tab strip muncul di atas pane | |
| 5 | Tab switch Ctrl+TAB, middle-click tutup, scroll tab | |
| 6 | Event Viewer tanpa error | |

## Known issues (v1)
- Tab click / Ctrl+TAB navigate the Explorer pane via `IShellBrowser::BrowseObject`.
- `+` opens a folder picker; new tab navigates to the chosen folder.
- Right-click any folder -> "Open in new tab" (context-menu shell handler,
  CLSID `{...0002}`). Also on folder background.
- Strip background matches Explorer's theme (reads `AppsUseLightTheme`); tabs
  use adaptive colors so nothing clashes with Explorer's own scheme.
- Strip is an overlay child of the frame, anchored under the address band and
  starting at the file pane's left edge, so the nav pane (Quick Access) stays
  visible; the DirectUI file pane is never resized. Moved with `SWP_NOREDRAW`
  + no-erase repaint (no white flash on resize). Tradeoff: it covers ~29px of
  the file pane's top row (column headers in Details view); contents stay intact.
- Tabs are rounded Segoe UI chips with ellipsis titles; the close `x` and the
  new-tab `+` are vector glyphs with their own hover states and hit rects.
- Tabs are per-window; no cross-window sync, no drag-reorder, no history.
- Ctrl+TAB handled by a thread-local `WH_KEYBOARD` hook scoped to the Explorer UI thread.
- Static MinGW link with -Os produces ~785 KB. Size not a constraint; layout follows Explorer's own scheme (overlay below the search/address row, DirectUI intact).
- Shell-service `IShellService` is declared locally (MinGW's `shdeprecated.h` ships a different `IShellService`).

See `docs/prd.md` & `docs/architecture.md` for full design.
