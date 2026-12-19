@echo off
rem GEM LibDelay build (zig cc; ZIG_EXE defaults to the launcher clone's zig)
rem   build.bat        -> out\gem_libdelay.dll (+ gem_inject.exe copied from gem_meleestance\out)
rem   build.bat test   -> out\ld_test.exe: finders on the three exes, then the hook on a stand-in (game exe)
setlocal
cd /d "%~dp0"
if not exist out mkdir out
set GAME=D:\SteamLibrary\steamapps\common\Call to Arms - Gates of Hell\binaries\x64
if not defined ZIG_EXE set ZIG_EXE=%~dp0..\..\zig\zig.exe
set CC="%ZIG_EXE%" cc -target x86_64-windows-gnu -mcpu=baseline -O2 -Wall -Wextra
if /i "%1"=="test" (
  %CC% -DLD_TEST -o out\ld_test.exe src\gem_libdelay.c || exit /b 1
  out\ld_test.exe "%GAME%\call_to_arms.exe" hook || exit /b 1
  out\ld_test.exe "%GAME%\call_to_arms_ed.exe" || exit /b 1
  out\ld_test.exe "%GAME%\call_to_arms_server.exe" || exit /b 1
  exit /b 0
)
%CC% -shared -s -o out\gem_libdelay.dll src\gem_libdelay.c || exit /b 1
if exist ..\gem_meleestance\out\gem_inject.exe copy /y ..\gem_meleestance\out\gem_inject.exe out\ >nul
copy /y src\gem_libdelay.ini out\ >nul
echo built out\gem_libdelay.dll
