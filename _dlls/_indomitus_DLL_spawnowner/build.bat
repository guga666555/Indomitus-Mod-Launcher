@echo off
rem GEM SpawnOwner 0.1.0 build - Indomitus Launcher payload dll
rem   build.bat          -> dist\gem_spawnowner.dll + dist\gem_spawnowner.ini
rem   build.bat payload  -> the above, then copies both into ..\..\launcher\payload\
rem zig: ..\..\zig\zig.exe, else zig on PATH, else python -m ziglang
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "CCX="
if exist "%~dp0..\..\zig\zig.exe" set CCX="%~dp0..\..\zig\zig.exe" cc
if not defined CCX (where zig >nul 2>&1 && set CCX=zig cc)
if not defined CCX (python -c "import ziglang" >nul 2>&1 && set CCX=python -m ziglang cc)
if not defined CCX (echo ERROR: no zig found & exit /b 1)
set CCX=%CCX% -target x86_64-windows-gnu -mcpu=baseline -O2 -Wall -Wextra

%CCX% -shared -s -o dist\gem_spawnowner.dll src\gem_spawnowner.c || exit /b 1
copy /y src\gem_spawnowner.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_spawnowner.dll
if /i not "%~1"=="payload" exit /b 0
copy /y dist\gem_spawnowner.dll ..\..\launcher\payload\ >nul || exit /b 1
copy /y dist\gem_spawnowner.ini ..\..\launcher\payload\ >nul || exit /b 1
echo copied into launcher\payload - now rebuild the launcher
exit /b 0
