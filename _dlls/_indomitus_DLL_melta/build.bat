@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "ZIG=zig"
if exist "%~dp0..\..\zig\zig.exe" set "ZIG=%~dp0..\..\zig\zig.exe"
if defined ZIG_EXE set "ZIG=%ZIG_EXE%"
pushd src
"%ZIG%" cc -target x86_64-windows-gnu -O2 -s -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -shared -o ..\dist\gem_melta.dll gem_melta\gem_melta_dll.c gem_melta\gem_melta.c -lkernel32 || (popd & exit /b 1)
popd
if exist dist\gem_melta.lib del dist\gem_melta.lib
copy /y src\gem_melta.ini dist\gem_melta.ini >nul || exit /b 1
if /i not "%~1"=="payload" exit /b 0
for %%F in (gem_melta.dll gem_melta.ini) do (
    copy /y "dist\%%F" "..\..\launcher\payload\%%F" >nul || exit /b 1
)
exit /b 0
