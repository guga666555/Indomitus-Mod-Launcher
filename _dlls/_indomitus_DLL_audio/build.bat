@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "ZIG=zig"
if exist "%~dp0..\..\zig\zig.exe" set "ZIG=%~dp0..\..\zig\zig.exe"
if defined ZIG_EXE set "ZIG=%ZIG_EXE%"
set "FLAGS=-target x86_64-windows-gnu -mcpu=baseline -std=c11 -O2 -Wall -Wextra -Werror -s"
"%ZIG%" cc %FLAGS% -shared src\gem_audio.c -o dist\gem_audio.dll || exit /b 1
copy /y src\gem_audio.ini dist\gem_audio.ini >nul || exit /b 1
if /i "%~1"=="test" goto test
if /i not "%~1"=="payload" exit /b 0
for %%F in (gem_audio.dll gem_audio.ini) do (
    copy /y "dist\%%F" "..\..\launcher\payload\%%F" >nul || exit /b 1
)
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if not defined BIN (echo Pass the game binaries\x64 folder or set GOH_BIN & exit /b 1)
"%ZIG%" cc %FLAGS% tests\bench.c -municode -o dist\bench.exe || exit /b 1
for %%G in (call_to_arms.exe call_to_arms_ed.exe call_to_arms_server.exe) do (
    dist\bench.exe "%BIN%" %%G || exit /b 1
)
"%ZIG%" c++ -target x86_64-windows-gnu -mcpu=baseline -std=c++17 -O1 -DUNICODE -D_UNICODE -municode -s -static tests\profile.cpp -o dist\profile.exe -lshlwapi -lpsapi -lshell32 -ladvapi32 -luser32 -lgdi32 -lmsimg32 -lcomctl32 -lwinmm -lbcrypt -lwinhttp -lkernel32 || exit /b 1
dist\profile.exe "%BIN%" || exit /b 1
exit /b 0
