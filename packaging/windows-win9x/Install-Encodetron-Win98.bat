@echo off
echo ========================================================
echo   Encodetron 32-Bit Offline-Installer (Windows 98/ME/XP)
echo ========================================================
set DEST=C:\Programme\Encodetron
if not exist C:\Programme set DEST=C:\Program Files\Encodetron
if exist redist\unicows.exe start /wait redist\unicows.exe /Q /T:%WINDIR%\SYSTEM /C
if exist redist\KernelEx-4.5.2.exe start /wait redist\KernelEx-4.5.2.exe /S
if exist redist\directx_Jun2010_redist.exe start /wait redist\directx_Jun2010_redist.exe /Q /T:%TEMP%\dx9
if exist %TEMP%\dx9\DXSETUP.exe start /wait %TEMP%\dx9\DXSETUP.exe /silent
if exist redist\vc_redist.x86.exe start /wait redist\vc_redist.x86.exe /install /quiet /norestart
mkdir "%DEST%"
xcopy /E /I /Y bin "%DEST%\bin"
xcopy /E /I /Y data "%DEST%\data"
xcopy /E /I /Y obs-plugins "%DEST%\obs-plugins"
xcopy /E /I /Y config "%DEST%\config"
echo Installation abgeschlossen! Starte Encodetron (Direct3D 9)...
start "" "%DEST%\bin\32bit\encodetron.exe" --portable
