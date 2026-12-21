@echo off
rem GEM TargetProfile build (zig cc; ZIG_EXE defaults to the launcher clone's zig)
rem   build.bat        -> out\gem_targetprofile.dll + .ini
rem   build.bat test   -> out\test.exe: hook sites + profile checks on the game, editor and server exes
setlocal
cd /d "%~dp0"
if not exist out mkdir out
if not defined GOH_BIN set GOH_BIN=D:\SteamLibrary\steamapps\common\Call to Arms - Gates of Hell\binaries\x64
if not defined ZIG_EXE set ZIG_EXE=%~dp0..\..\zig\zig.exe
set CC="%ZIG_EXE%" cc -target x86_64-windows-gnu -mcpu=baseline -mcx16 -O2 -Wall -Wextra -Werror -s
%CC% -shared -o out\gem_targetprofile.dll src\gem_targetprofile.c || exit /b 1
copy /y src\gem_targetprofile.ini out\ >nul
if /i "%1"=="test" (
  %CC% -o out\test.exe test.c || exit /b 1
  out\test.exe "%GOH_BIN%\call_to_arms.exe" || exit /b 1
  out\test.exe "%GOH_BIN%\call_to_arms_ed.exe" || exit /b 1
  out\test.exe "%GOH_BIN%\call_to_arms_server.exe" || exit /b 1
)
echo built out\gem_targetprofile.dll
