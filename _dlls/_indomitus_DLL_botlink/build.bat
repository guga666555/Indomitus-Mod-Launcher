@echo off
rem GEM BotLink 0.2.0 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_botlink.dll + dist\gem_botlink.ini
rem   build.bat test <binaries\x64>   -> dist\bl_test.exe: parser / squad / follow / scene logic on fake data, then every
rem                                      finder on the game, server and editor exe; output in dist\test.txt
rem zig: ..\..\zig\zig.exe (0.14.0), else zig on PATH, else python -m ziglang
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "CCX="
if exist "%~dp0..\..\zig\zig.exe" set CCX="%~dp0..\..\zig\zig.exe" cc
if not defined CCX (where zig >nul 2>&1 && set CCX=zig cc)
if not defined CCX (python -c "import ziglang" >nul 2>&1 && set CCX=python -m ziglang cc)
if not defined CCX (echo ERROR: no zig found & exit /b 1)
rem same flags as every other payload dll. Do not change these.
set CCX=%CCX% -target x86_64-windows-gnu -mcpu=baseline -O2 -ffp-contract=off -fno-fast-math

if /i "%~1"=="test" goto :test
%CCX% -shared -s -o dist\gem_botlink.dll src\gem_botlink.c || exit /b 1
copy /y src\gem_botlink.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_botlink.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DBL_TEST -o dist\bl_test.exe src\gem_botlink.c || exit /b 1
del dist\*.pdb >nul 2>&1
dist\bl_test.exe "%BIN%\call_to_arms.exe" > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\bl_test.exe "%BIN%\call_to_arms_server.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\bl_test.exe "%BIN%\call_to_arms_ed.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
