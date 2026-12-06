@echo off
rem GEM DefDoctrine 0.4 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_defdoctrine.dll + dist\gem_defdoctrine.ini
rem   build.bat payload               -> the above, then copies both into ..\..\launcher\payload\
rem   build.bat test <binaries\x64>   -> dist\dd_test.exe: the rule on fake units and a fake research map, then the
rem                                      finder + call-site patch on the mapped game and server exes and "nothing found"
rem                                      on the editor exe; output in dist\test.txt (binaries folder: 2nd argument, else GOH_BIN)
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
%CCX% -shared -s -o dist\gem_defdoctrine.dll src\gem_defdoctrine.c || exit /b 1
copy /y src\gem_defdoctrine.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_defdoctrine.dll
if /i not "%~1"=="payload" exit /b 0
copy /y dist\gem_defdoctrine.dll ..\..\launcher\payload\ >nul || exit /b 1
copy /y dist\gem_defdoctrine.ini ..\..\launcher\payload\ >nul || exit /b 1
echo copied into launcher\payload - now rebuild the launcher
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DDD_TEST -Wno-unused-variable -Wno-unused-function -o dist\dd_test.exe src\gem_defdoctrine.c || exit /b 1
del dist\*.pdb >nul 2>&1
dist\dd_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\dd_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\dd_test.exe "%BIN%\call_to_arms_server.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\dd_test.exe "%BIN%\call_to_arms_ed.exe" none >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
