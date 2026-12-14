@echo off
rem GEM ResearchTree build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_researchtree.dll + dist\gem_researchtree.ini
rem   build.bat test <binaries\x64>   -> dist\rt_test.exe: the logic on fake objects, every finder on the mapped game
rem                                      exe (values checked against the 1.069 reference), the server and editor exes
rem                                      must be refused, the copies of the mod's research files in tests\sets
rem                                      (";any" marks), the shipped ini as the dll reads it; output in dist\test.txt
rem Unity build: src\gem_researchtree.c includes rt_core.h, rt_find.c, rt_preview.c, rt_zoom.c, rt_ui.c, rt_sec.c, rt_path.c, rt_anyof.c, rt_marks.c, rt_hooks.c, rt_test.c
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
%CCX% -shared -s -o dist\gem_researchtree.dll src\gem_researchtree.c -luser32 || exit /b 1
copy /y src\gem_researchtree.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_researchtree.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DRT_TEST -o dist\rt_test.exe src\gem_researchtree.c -luser32 || exit /b 1
del dist\*.pdb >nul 2>&1
dist\rt_test.exe > dist\test.txt || (type dist\test.txt & echo TEST FAILED: logic & exit /b 1)
dist\rt_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & echo TEST FAILED: game exe & exit /b 1)
dist\rt_test.exe "%BIN%\call_to_arms_server.exe" none >> dist\test.txt || (type dist\test.txt & echo TEST FAILED: server exe & exit /b 1)
dist\rt_test.exe "%BIN%\call_to_arms_ed.exe" none >> dist\test.txt || (type dist\test.txt & echo TEST FAILED: editor exe & exit /b 1)
dist\rt_test.exe sets tests\sets >> dist\test.txt || (type dist\test.txt & echo TEST FAILED: research files & exit /b 1)
dist\rt_test.exe ini src\gem_researchtree.ini >> dist\test.txt || (type dist\test.txt & echo TEST FAILED: ini & exit /b 1)
type dist\test.txt
echo ALL TESTS PASSED
exit /b 0
