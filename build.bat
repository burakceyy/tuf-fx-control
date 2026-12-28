@echo off
cd /d "%~dp0"
where gcc >nul 2>nul || (echo gcc bulunamadi. Once: winget install BrechtSanders.WinLibs.POSIX.UCRT & pause & exit /b 1)
windres app.rc -O coff -o app.res > derleme.log 2>&1 || (type derleme.log & pause & exit /b 1)
gcc fxcontrol.c app.res -o FXControl.exe -municode -mwindows -O2 -s -static -ldwmapi -lwinmm -lgdi32 -ladvapi32 -lshell32 > derleme.log 2>&1
if errorlevel 1 (type derleme.log) else (echo Tamam: FXControl.exe hazir)
pause
