@echo off
rem ============================================================================
rem QTTabBarLite - Package script (Phase 5)
rem ============================================================================
rem Creates a distributable ZIP with DLL + config + docs.
rem Requires: bin\QTTabBarLite.dll already built.
rem ============================================================================
setlocal
set SCRIPT_DIR=%~dp0
set OUT_DIR=%SCRIPT_DIR%dist
set ZIP_NAME=QTTabBarLite.zip

echo === QTTabBarLite Package ===
echo.

if not exist "%SCRIPT_DIR%bin\QTTabBarLite.dll" (
    echo ERROR: bin\QTTabBarLite.dll not found. Build first.
    exit /b 1
)

if exist "%OUT_DIR%" rmdir /s /q "%OUT_DIR%"
mkdir "%OUT_DIR%"

echo Copying payload...
copy /Y "%SCRIPT_DIR%bin\QTTabBarLite.dll" "%OUT_DIR%\QTTabBarLite.dll" >nul
copy /Y "%SCRIPT_DIR%configs\QTTabBarLiteConfig.xml" "%OUT_DIR%\QTTabBarLiteConfig.xml" >nul
copy /Y "%SCRIPT_DIR%install.bat" "%OUT_DIR%\install.bat" >nul
copy /Y "%SCRIPT_DIR%README.md" "%OUT_DIR%\README.md" >nul

echo Creating ZIP...
powershell -NoProfile -Command "Compress-Archive -Path '%OUT_DIR%\*' -DestinationPath '%OUT_DIR%\%ZIP_NAME%' -Force" >nul 2>&1
if errorlevel 1 (
    echo ERROR: ZIP creation failed.
    exit /b 1
)

echo.
echo === Done ===
echo Output: %OUT_DIR%\%ZIP_NAME%
echo.
echo SHA256:
powershell -NoProfile -Command "(Get-FileHash '%OUT_DIR%\%ZIP_NAME%' -Algorithm SHA256).Hash"
echo.
echo To sign (optional):
echo   signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 "%OUT_DIR%\%ZIP_NAME%"
endlocal