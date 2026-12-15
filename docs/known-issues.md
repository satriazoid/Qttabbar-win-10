# Known Issues — v1

## KI-1 Tab navigasi shell (selesai)
Klik tab / Ctrl+TAB pindah folder via `IShellBrowser::BrowseObject`.
`+` buka folder picker; tab baru navigasi ke folder terpilih.
Strip overlay di bawah search/address row; pane DirectUI **tidak** di-resize.
Belum ada: sync lintas-window, drag-reorder, history per-tab.

## KI-2 Ctrl+TAB butuh fokus strip (selesai)
Hook keyboard thread-local (`SetWindowsHookEx` WH_KEYBOARD) di thread UI
Explorer. Ctrl+TAB / Ctrl+Shift+TAB pindah tab tanpa perlu fokus strip.

## KI-3 Satu host frame
`g_frame` global tunggal. Multi-window Explorer → hanya window terakhir di-hook.
Window lama kehilangan strip (subclass dilepas). Perlu vektor per-HWND untuk
multi-instance.

## KI-4 Overlay, pane tak di-resize (selesai)
Strip overlay child dari frame, di-anchor ke bawah ReBar (address band) tiap
`WM_SIZE`, dimulai dari tepi kiri file pane (`SHELLDLL_DefView`) — nav pane
(Quick Access tree) tidak tertutup. Pane DirectUI (`ShellTabWindowClass`)
**tidak** disentuh → Explorer stabil. Strip dipindah pakai `SWP_NOREDRAW`
+ repaint no-erase: tak ada flash putih saat resize.
Catatan: strip tetap menutupi ~29px baris atas file pane (header kolom di
Details view); isi folder utuh.
ReBar band-insert (`RB_INSERTBAND`) ditolak Explorer build ini → overlay dipakai.
Tab: rounded rect, font Segoe UI, judul di-ellipsis; close `x` digambar
vektor (hover = merah), tombol `+` rect sendiri + glyph vektor.
Drag splitter nav pane: layout di-refresh timer 500 ms (tak ada `WM_SIZE` frame).

## KI-5 DPI (selesai)
Tinggi tab di-scale via `MulDiv(tabH, dpi, 96)` (`GetDpiForWindow`/`Strip_Dpi`).
Pada skala >100% ukuran tab menyesuaikan.

## KI-9 Warna strip (selesai)
Strip baca tema dari registry (`AppsUseLightTheme`), bukan sampling pixel (yang
gagal saat window off-screen). Latar & teks/tab adaptif terang/gelap, tak
merusak skema Explorer.

## KI-10 New tab dari klik kanan (selesai)
Context-menu shell handler (CLSID `{...0002}`) di `Directory`, `Folder`,
`Directory\Background` shellex. Klik kanan folder → "Open in new tab" buka tab
baru di frame aktif via `OpenInNewTab`.

## KI-6 Instalasi butuh admin
`DllRegisterServer` menulis HKLM (Approved + ShellServiceObjects). Butuh elevasi.
Per-user: pakai `register_peruser.ps1` (HKCU, tanpa admin).

## KI-7 Load butuh restart Explorer
`ShellServiceObjects` dibaca saat Explorer start. Setelah `regsvr32`, restart
Explorer (`taskkill /f /im explorer.exe & start explorer`).

## KI-8 Build (selesai)
Toolchain MinGW portable (x64, static link, `-Os`). DLL ~773 KB, 0 crash saat
load di Explorer. Lihat `docs/build.md`.
