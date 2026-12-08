@echo off
rem Build the logic-layer unit test (console exe). ASCII-only file.
setlocal enabledelayedexpansion
cd /d "%~dp0\.."

rem Compiler: CLANG env var, then C:\llvm-mingw, then clang++ on PATH.
if not defined CLANG if exist "C:\llvm-mingw\bin\clang++.exe" set "CLANG=C:\llvm-mingw\bin\clang++.exe"
if not defined CLANG for /f "delims=" %%p in ('where clang++.exe 2^>nul') do if not defined CLANG set "CLANG=%%p"
if not defined CLANG set "CLANG=C:\llvm-mingw\bin\clang++.exe"
if not exist "%CLANG%" (
    echo [ERROR] Compiler not found: %CLANG%
    exit /b 1
)
if not exist build\obj mkdir build\obj

set "CFLAGS=-std=c++17 -O1 -g0 -Isrc -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -Wall -Wextra -Wno-unused-parameter"

set "OBJS="
for %%f in (src\json.cpp src\util.cpp src\links.cpp src\subscription.cpp src\outbound.cpp src\config.cpp src\theme.cpp src\store.cpp src\hotkey.cpp tools\unittest.cpp) do (
    set "OBJS=!OBJS! build\obj\ut_%%~nf.o"
    echo   [cc]  %%~nxf
    "%CLANG%" %CFLAGS% -c %%f -o "build\obj\ut_%%~nf.o"
    if errorlevel 1 exit /b 1
)
if not defined OBJS (
    echo [ERROR] delayed expansion is not working, aborting.
    exit /b 1
)

echo   [link] unittest.exe
"%CLANG%" -static -o build\unittest.exe %OBJS% -lkernel32 -ladvapi32
if errorlevel 1 exit /b 1

echo Done: build\unittest.exe
