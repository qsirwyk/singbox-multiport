@echo off
rem Build single-file portable singbox-multiport-gui.exe (with embedded sing-box core + fonts)
rem Keep this file ASCII-only: cmd.exe reads .bat as GBK, UTF-8 comments break it.
setlocal
call "%~dp0build.bat" --portable
set "RC=%errorlevel%"
rem Keep the window open on failure when double-clicked (CI sets CI=true, never pauses there).
if not "%RC%"=="0" if not defined CI pause
exit /b %RC%
