@echo off
rem GEM Forcefield 0.2 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_forcefield.dll + dist\gem_forcefield.ini
rem   build.bat test <binaries\x64>   -> dist\ff_test.exe: finders on the game / editor / server exes + the hook on fake data
rem zig: ..\..\zig\zig.exe, else zig on PATH, else python -m ziglang
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "CCX="
if exist "%~dp0..\..\zig\zig.exe" set CCX="%~dp0..\..\zig\zig.exe" cc
if not defined CCX (where zig >nul 2>&1 && set CCX=zig cc)
if not defined CCX (python -c "import ziglang" >nul 2>&1 && set CCX=python -m ziglang cc)
if not defined CCX (echo ERROR: no zig found & exit /b 1)
set CCX=%CCX% -target x86_64-windows-gnu -mcpu=baseline -O2 -fno-fast-math -Wall -Wextra

if /i "%~1"=="test" goto :test
%CCX% -shared -s -o dist\gem_forcefield.dll src\gem_forcefield.c || exit /b 1
copy /y src\gem_forcefield.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_forcefield.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DFF_TEST -o dist\ff_test.exe src\gem_forcefield.c || exit /b 1
dist\ff_test.exe "%BIN%\call_to_arms.exe" "%BIN%\call_to_arms_ed.exe" "%BIN%\call_to_arms_server.exe"
exit /b %errorlevel%
