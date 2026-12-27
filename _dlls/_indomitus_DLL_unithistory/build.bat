@echo off
rem GEM UnitHistory 0.1 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_unithistory.dll + dist\gem_unithistory.ini
rem   build.bat test <binaries\x64>   -> dist\uh_test.exe: the tag / name logic on fake containers, then every finder on
rem                                      the mapped game exe; the server and editor exes are only reported (the dll is
rem                                      inert there by exe name); output in dist\test.txt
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
%CCX% -shared -s -o dist\gem_unithistory.dll src\gem_unithistory.c -luser32 || exit /b 1
copy /y src\gem_unithistory.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_unithistory.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DUH_TEST -Wno-unused-variable -Wno-unused-function -o dist\uh_test.exe src\gem_unithistory.c || exit /b 1
del dist\*.pdb >nul 2>&1
%CCX% -Wno-unused-variable -Wno-unused-function -o dist\uh_page_test.exe src\uh_page_test.c -luser32 || exit /b 1
del dist\*.pdb dist\uh_page_test.lib >nul 2>&1
dist\uh_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
if not exist "%TEMP%\uh_page" mkdir "%TEMP%\uh_page"
dist\uh_page_test.exe "%TEMP%\uh_page" 600 >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\uh_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\uh_test.exe "%BIN%\call_to_arms_server.exe" report >> dist\test.txt
dist\uh_test.exe "%BIN%\call_to_arms_ed.exe" report >> dist\test.txt
type dist\test.txt
exit /b 0
