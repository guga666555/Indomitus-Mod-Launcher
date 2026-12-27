@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "ZIG=zig"
if exist "%~dp0..\..\zig\zig.exe" set "ZIG=%~dp0..\..\zig\zig.exe"
if defined ZIG_EXE set "ZIG=%ZIG_EXE%"
set "FLAGS=-target x86_64-windows-gnu -mcpu=baseline -std=c11 -O2 -Wall -Wextra -Werror -s"
"%ZIG%" cc %FLAGS% -shared src\gem_camera.c -o dist\gem_camera.dll || exit /b 1
copy /y src\gem_camera.ini dist\gem_camera.ini >nul || exit /b 1
if /i "%~1"=="test" goto test
if /i not "%~1"=="payload" exit /b 0
for %%F in (gem_camera.dll gem_camera.ini) do (
    copy /y "dist\%%F" "..\..\launcher\payload\%%F" >nul || exit /b 1
)
exit /b 0

:test
"%ZIG%" cc %FLAGS% tests\test.c -o dist\test.exe || exit /b 1
dist\test.exe || exit /b 1
exit /b 0
