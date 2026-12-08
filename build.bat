@echo off
rem Build singbox-multiport-gui.exe
rem Keep this file ASCII-only: cmd.exe reads .bat as GBK, UTF-8 comments break it.
setlocal enabledelayedexpansion
cd /d "%~dp0"

rem Compiler: CLANG env var, then C:\llvm-mingw, then clang++ on PATH.
if not defined CLANG if exist "C:\llvm-mingw\bin\clang++.exe" set "CLANG=C:\llvm-mingw\bin\clang++.exe"
if not defined CLANG for /f "delims=" %%p in ('where clang++.exe 2^>nul') do if not defined CLANG set "CLANG=%%p"
if not defined CLANG set "CLANG=C:\llvm-mingw\bin\clang++.exe"
if not exist "%CLANG%" (
    echo [ERROR] Compiler not found: %CLANG%
    echo         Install llvm-mingw or edit CLANG in this file.
    exit /b 1
)
if not exist build\obj mkdir build\obj

set "IMGUI=third_party\imgui"
set "INCLUDES=-Isrc -I%IMGUI% -I%IMGUI%\backends -Ithird_party\qrcodegen"
set "CFLAGS=-std=c++17 -O2 -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -Wall -Wextra -Wno-unused-parameter"
set "LIBS=-ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lgdi32 -luser32 -lcomdlg32 -lshell32 -limm32 -lole32 -luuid -lwindowscodecs -lws2_32 -lwinhttp -lwininet -liphlpapi -lkernel32 -ladvapi32"

rem ---- 1. ImGui (cached: only rebuilt when .o is missing) ----
rem NOTE: object paths are written out literally instead of going through a
rem delayed-expansion variable. If enabledelayedexpansion ever gets skipped,
rem "!OBJ!" would silently become a literal filename -- been there.
set "IMGUI_OBJS="
for %%f in (%IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp %IMGUI%\backends\imgui_impl_win32.cpp %IMGUI%\backends\imgui_impl_dx11.cpp) do (
    set "IMGUI_OBJS=!IMGUI_OBJS! build\obj\%%~nf.o"
    if not exist "build\obj\%%~nf.o" (
        echo   [imgui] %%~nxf
        "%CLANG%" -std=c++17 -O2 -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX %INCLUDES% -c %%f -o "build\obj\%%~nf.o"
        if errorlevel 1 exit /b 1
    )
)

rem ---- 1b. Embedded fonts (cached: only rebuilt when .o is missing) ----
set "FONT_OBJ=build\obj\app_embedded_fonts.o"
if not exist "%FONT_OBJ%" (
    echo   [font]  embedded_fonts.cpp
    "%CLANG%" %CFLAGS% %INCLUDES% -c src\embedded_fonts.cpp -o "%FONT_OBJ%"
    if errorlevel 1 exit /b 1
)

rem ---- 2. App sources (always rebuilt) ----
for %%p in ("%CLANG%") do set "WINDRES=%%~dppllvm-windres.exe"
"%WINDRES%" -I . -O coff src\country_flags.rc -o build\obj\country_flags_res.o
if errorlevel 1 exit /b 1
"%WINDRES%" -I . -O coff src\app_icon.rc -o build\obj\app_icon_res.o
if errorlevel 1 exit /b 1

set "APP_OBJS=%FONT_OBJ% build\obj\country_flags_res.o build\obj\app_icon_res.o"
set "OUTPUT=build\singbox-multiport-gui.exe"
if /i "%~1"=="--portable" (
    if not exist build\sing-box.exe (
        echo [ERROR] Put the Windows sing-box.exe in build\ before packaging.
        exit /b 1
    )
    if not exist build\libcronet.dll (
        echo [ERROR] Put the matching libcronet.dll from the same release in build\.
        exit /b 1
    )
    "%WINDRES%" -I . -O coff src\embedded_core.rc -o build\obj\embedded_core_res.o
    if errorlevel 1 exit /b 1
    set "APP_OBJS=!APP_OBJS! build\obj\embedded_core_res.o"
    if not exist build\portable mkdir build\portable
    set "OUTPUT=build\portable\singbox-multiport-gui.exe"
)
for %%f in (third_party\qrcodegen\qrcodegen.cpp src\json.cpp src\util.cpp src\links.cpp src\subscription.cpp src\outbound.cpp src\config.cpp src\theme.cpp src\store.cpp src\netinfo.cpp src\hotkey.cpp src\core.cpp src\system_proxy.cpp src\startup.cpp src\probe.cpp src\country_flags.cpp src\app.cpp src\tray.cpp src\ui.cpp src\main.cpp) do (
    set "APP_OBJS=!APP_OBJS! build\obj\app_%%~nf.o"
    echo   [cc]    %%~nxf
    "%CLANG%" %CFLAGS% %INCLUDES% -c %%f -o "build\obj\app_%%~nf.o"
    if errorlevel 1 exit /b 1
)
if not defined APP_OBJS (
    echo [ERROR] delayed expansion is not working, aborting.
    exit /b 1
)

rem ---- 3. Link (GUI subsystem, static CRT so it runs anywhere) ----
echo   [link]  %OUTPUT%
"%CLANG%" -municode -mwindows -static -o "%OUTPUT%" %IMGUI_OBJS% %APP_OBJS% %LIBS%
if errorlevel 1 exit /b 1
if /i "%~1"=="--portable" (
    echo Done: %OUTPUT%
    exit /b 0
)

rem ---- 4. Copy sing-box.exe next to it if we can find one ----
if not exist build\sing-box.exe (
    for %%p in ("bin\sing-box.exe" "sing-box.exe") do (
        if not exist build\sing-box.exe if exist %%p (
            echo   [core]  copying %%p
            copy /y %%p build\sing-box.exe >nul
        )
    )
)

echo.
echo Done: build\singbox-multiport-gui.exe
if not exist build\sing-box.exe (
    echo [WARN] build\sing-box.exe not found. Put sing-box.exe next to the app,
    echo        or set the path in the app settings dialog.
)
