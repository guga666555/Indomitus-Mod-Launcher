@echo off
rem GEM GrenadeIgnore build - Invictus launcher payload dll
rem   build.bat                       -> dist\gem_grenadeignore.dll + dist\gem_grenadeignore.ini
rem   build.bat test <binaries\x64>   -> dist\gi_test.exe: the filter on fake objects, then the finders + engine-vs-copy
rem                                      parity on the mapped game, server and editor exes; output in dist\test.txt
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
%CCX% -shared -s -o dist\gem_grenadeignore.dll src\gem_grenadeignore.c || exit /b 1
copy /y src\gem_grenadeignore.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_grenadeignore.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DGI_TEST -Wno-unused-variable -Wno-unused-function -o dist\gi_test.exe src\gem_grenadeignore.c || exit /b 1
del dist\*.pdb >nul 2>&1
dist\gi_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\gi_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\gi_test.exe "%BIN%\call_to_arms_server.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\gi_test.exe "%BIN%\call_to_arms_ed.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
