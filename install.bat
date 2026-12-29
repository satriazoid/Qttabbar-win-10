@echo off
rem ============================================================================
rem QTTabBarLite - Deploy script (Phase 5)
rem ============================================================================
rem Copies DLL + config, registers server, launches Explorer.
rem Requires: QTTabBarLite.dll and QTTabBarLiteConfig.dll alongside this script.
rem ============================================================================

set SCRIPT_DIR=%~dp0
set TARGET_DIR="%SystemRoot%\System32\QTTabBarLite"

rem --- 1. Copy DLL & config ---------------------------------------------------
echo Copying files to %TARGET_DIR%...
if not exist "%TARGET_DIR%" md "%TARGET_DIR%"
copy /Y "%SCRIPT_DIR%bin\QTTabBarLite.dll" "%TARGET_DIR%\QTTabBarLite.dll" >nul
copy /Y "%SCRIPT_DIR%configs\QTTabBarLiteConfig.xml" "%TARGET_DIR%\QTTabBarLiteConfig.xml" >nul

rem --- 2. Register server ----------------------------------------------------
echo Registering server...
regsvr32 /s "%TARGET_DIR%\QTTabBarLite.dll"

rem --- 3. Launch Explorer (first run) -----------------------------------------
echo Launching Explorer...
start "" explorer.exe

echo.
echo ============================================================================
echo Deployment complete.
echo 1. Open Explorer and verify the tab strip appears above the file list.
echo 2. Use Ctrl+TAB to switch tabs.
echo 3. Middle-click a tab to close it.
echo 4. To uninstall, run:  %SystemRoot%\System32\regsvr32 /s /u "%TARGET_DIR%\QTTabBarLite.dll"
echo ============================================================================

pause
