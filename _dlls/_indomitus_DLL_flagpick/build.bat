@echo off
rem GEM FlagPick 0.1 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_flagpick.dll + dist\gem_flagpick.ini
rem   build.bat test <binaries\x64>   -> dist\fp_test.exe: the rule and both hooks on fake games built from every conquest
rem                                      map (src\maps.inc), then the finder + patches + both stubs run on the mapped game and
rem                                      server exes, "nothing found" on the editor exe, the ini; output in dist\test.txt
rem zig: ..\..\zig\zig.exe (0.14.0), else zig on PATH, else python -m ziglang
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "CCX="
if exist "%~dp0..\..\zig\zig.exe" set CCX="%~dp0..\..\zig\zig.exe" cc
if not defined CCX (where zig >nul 2>&1 && set CCX=zig cc)
if not defined CCX (python -c "import ziglang" >nul 2>&1 && set CCX=python -m ziglang cc)
if not defined CCX (echo ERROR: no zig found & exit /b 1)
set CCX=%CCX% -target x86_64-windows-gnu -mcpu=baseline -O2 -Wall -Wextra

if /i "%~1"=="test" goto :test
%CCX% -shared -s -o dist\gem_flagpick.dll src\gem_flagpick.c || exit /b 1
copy /y src\gem_flagpick.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_flagpick.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DFP_TEST -Wno-unused-variable -Wno-unused-function -o dist\fp_test.exe src\gem_flagpick.c || exit /b 1
del dist\*.pdb >nul 2>&1
dist\fp_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\fp_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\fp_test.exe "%BIN%\call_to_arms_server.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\fp_test.exe "%BIN%\call_to_arms_ed.exe" none >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\fp_test.exe ini src\gem_flagpick.ini >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
