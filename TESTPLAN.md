# QTTabBarLite - Test Plan (Phase 4)

Target: Windows 10 IoT Enterprise LTSC 2021 (10.0.19044) atau Windows 11 2H22.

## Prasyarat
- Build `QTTabBarLite.dll` (lihat README build).
- `QTTabBarLiteConfig.xml` di folder yang sama dengan DLL.
- Shell admin (regsvr32 butuh HKCR/HKLM).

## Langkah

| # | Aksi | Harapan | Hasil |
|---|------|---------|-------|
| 1 | `dumpbin /exports QTTabBarLite.dll` | 4 export: DllGetClassObject, DllCanUnloadNow, DllRegisterServer, DllUnregisterServer | |
| 2 | `regsvr32 /s QTTabBarLite.dll` | tidak crash, exit 0 | |
| 3 | `reg query HKCR\CLSID\{71544241-0001-0000-0000-000000000001}\InprocServer32` | key ada, default = path DLL | |
| 4 | Restart explorer (`taskkill /f /im explorer.exe & start explorer`) | Explorer buka tanpa crash, tab strip muncul di atas pane | |
| 5 | Buka 2 folder | 2 tab tampil, tab aktif benar | |
| 6 | Klik tab lain | tab aktif pindah | |
| 7 | Ctrl+TAB di strip | tab berikutnya aktif (wrap) | |
| 8 | Middle-click tab | tab tutup, sisanya rapi | |
| 9 | Klik `+` | tab "New Tab" muncul | |
| 10 | Ubah `TabWidth`/`TabHeight` di config, restart explorer | ukuran tab berubah | |
| 11 | Ubah ColorActive/ColorInactive, restart | warna tab berubah | |
| 12 | Event Viewer → Windows Logs → Application | tidak ada error crash dari explorer | |
| 13 | `regsvr32 /s /u QTTabBarLite.dll` | key CLSID + Approved terhapus, Explorer normal lagi | |

## Catatan
- Ctrl+TAB hanya aktif saat strip punya fokus keyboard (implementasi ini belum hook keyboard global ke pane).
- Bila tab tidak muncul: cek `HKLM\...\Explorer\ShellServiceObjects\{CLSID}` dan `...\Shell Extensions\Approved`.
