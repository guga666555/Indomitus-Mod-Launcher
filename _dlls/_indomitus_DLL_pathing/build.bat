@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "ZIG=zig"
if exist "%~dp0..\..\zig\zig.exe" set "ZIG=%~dp0..\..\zig\zig.exe"
if defined ZIG_EXE set "ZIG=%ZIG_EXE%"
"%ZIG%" cc -target x86_64-windows-gnu -mcpu=baseline -O2 -Wall -Wextra -shared -s -o dist\gem_pathing.dll src\gem_pathing.c || exit /b 1
copy /y src\gem_pathing.ini dist\gem_pathing.ini >nul || exit /b 1
if /i not "%~1"=="payload" exit /b 0
for %%F in (gem_pathing.dll gem_pathing.ini) do (
    copy /y "dist\%%F" "..\..\launcher\payload\%%F" >nul || exit /b 1
)
exit /b 0
