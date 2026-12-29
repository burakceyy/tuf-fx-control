@echo off
cd /d "%~dp0"
where gcc >nul 2>nul || (echo gcc not found. Install first: winget install BrechtSanders.WinLibs.POSIX.UCRT & pause & exit /b 1)
windres app.rc -O coff -o app.res > build.log 2>&1 || (type build.log & pause & exit /b 1)
gcc fxcontrol.c app.res -o FXControl.exe -municode -mwindows -O2 -s -static -ldwmapi -lwinmm -lgdi32 -ladvapi32 -lshell32 -lole32 > build.log 2>&1
if errorlevel 1 (type build.log) else (echo Done: FXControl.exe is ready)
pause
