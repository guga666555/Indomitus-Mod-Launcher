@echo off
rem GEM HiveSwarm 0.4 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_hiveswarm.dll + dist\gem_hiveswarm.ini
rem   build.bat payload               -> the above, then copies both into ..\..\launcher\payload\
rem   build.bat test <binaries\x64>   -> dist\hs_test.exe: the level rule on a fake research map, then the finder +
rem                                      call-site patch on the game and server exes (mapped from the file) and
rem                                      "nothing found" on the editor exe; output in dist\test.txt
rem                                      (binaries folder: 2nd argument, else GOH_BIN)
rem zig: ZIG_EXE, else ..\..\zig\zig.exe (0.14.0), else zig on PATH, else python -m ziglang
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "CCX="
if defined ZIG_EXE if exist "%ZIG_EXE%" set CCX="%ZIG_EXE%" cc
if not defined CCX if exist "%~dp0..\..\zig\zig.exe" set CCX="%~dp0..\..\zig\zig.exe" cc
if not defined CCX (where zig >nul 2>&1 && set CCX=zig cc)
if not defined CCX (python -c "import ziglang" >nul 2>&1 && set CCX=python -m ziglang cc)
if not defined CCX (echo ERROR: no zig found & exit /b 1)
set CCX=%CCX% -target x86_64-windows-gnu -mcpu=baseline -O2 -Wall -Wextra

if /i "%~1"=="test" goto :test
%CCX% -shared -s -o dist\gem_hiveswarm.dll src\gem_hiveswarm.c || exit /b 1
copy /y src\gem_hiveswarm.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_hiveswarm.dll
if /i not "%~1"=="payload" exit /b 0
copy /y dist\gem_hiveswarm.dll ..\..\launcher\payload\ >nul || exit /b 1
copy /y dist\gem_hiveswarm.ini ..\..\launcher\payload\ >nul || exit /b 1
echo copied into launcher\payload - now rebuild the launcher
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DHS_TEST -Wno-unused-function -o dist\hs_test.exe src\gem_hiveswarm.c || exit /b 1
del dist\*.pdb >nul 2>&1
dist\hs_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\hs_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\hs_test.exe "%BIN%\call_to_arms_server.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\hs_test.exe "%BIN%\call_to_arms_ed.exe" none >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
