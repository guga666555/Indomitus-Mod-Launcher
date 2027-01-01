@echo off
rem GEM MineSense 0.1 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_minesense.dll + dist\gem_minesense.ini
rem   build.bat payload               -> the above, then copies both into ..\..\launcher\payload\
rem   build.bat test <binaries\x64>   -> dist\ms_test.exe: the rules, then finder, patch and the engine's own mine code of
rem                                      the game, editor and server exes, mapped from disk; output in dist\test.txt
rem                                      (binaries folder: 2nd argument, else GOH_BIN)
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
%CCX% -shared -s -o dist\gem_minesense.dll src\gem_minesense.c || exit /b 1
copy /y src\gem_minesense.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_minesense.dll
if /i not "%~1"=="payload" exit /b 0
copy /y dist\gem_minesense.dll ..\..\launcher\payload\ >nul || exit /b 1
copy /y dist\gem_minesense.ini ..\..\launcher\payload\ >nul || exit /b 1
echo copied into launcher\payload - now rebuild the launcher
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DMS_TEST -o dist\ms_test.exe src\gem_minesense.c || exit /b 1
del dist\*.pdb >nul 2>&1
dist\ms_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\ms_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\ms_test.exe "%BIN%\call_to_arms_ed.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\ms_test.exe "%BIN%\call_to_arms_server.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
