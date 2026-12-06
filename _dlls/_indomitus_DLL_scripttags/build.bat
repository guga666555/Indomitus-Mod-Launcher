@echo off
rem GEM ScriptTags 0.10 build (was GEM SensorTags) - Indomitus Launcher payload dll
rem   build.bat          -> dist\gem_scripttags.dll + dist\gem_scripttags.ini
rem   build.bat payload  -> the above, then copies both into ..\..\launcher\payload\ and deletes gem_sensortags.dll + .ini
rem                         there (the same dll under its old name: a payload must never carry both)
rem   build.bat test     -> dist\st_test.exe, finders on the game / editor / server exe (one exe per run)
rem                         (binaries\x64 folder: 2nd argument, else GOH_BIN)
rem zig: ..\..\zig\zig.exe, else zig on PATH, else python -m ziglang
rem Flags = the mod-side build that was tested in game (this dll does no float math).
setlocal EnableExtensions
cd /d "%~dp0"
if not exist dist mkdir dist
set "CCX="
if exist "%~dp0..\..\zig\zig.exe" set CCX="%~dp0..\..\zig\zig.exe" cc
if not defined CCX (where zig >nul 2>&1 && set CCX=zig cc)
if not defined CCX (python -c "import ziglang" >nul 2>&1 && set CCX=python -m ziglang cc)
if not defined CCX (echo ERROR: no zig found & exit /b 1)
set CCX=%CCX% -target x86_64-windows-gnu -mcpu=baseline -O2 -fno-fast-math

if /i "%~1"=="test" goto :test
%CCX% -shared -s -o dist\gem_scripttags.dll src\gem_scripttags.c || exit /b 1
copy /y src\gem_scripttags.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_scripttags.dll
if /i not "%~1"=="payload" exit /b 0
if not exist "..\..\launcher\payload\" (echo ERROR: ..\..\launcher\payload\ not found - this folder belongs under _dlls\ in the launcher repository & exit /b 1)
copy /y dist\gem_scripttags.dll ..\..\launcher\payload\ >nul || exit /b 1
copy /y dist\gem_scripttags.ini ..\..\launcher\payload\ >nul || exit /b 1
echo copied gem_scripttags.dll + gem_scripttags.ini into launcher\payload
rem GEM ScriptTags is GEM SensorTags under its new name: both hook the same engine slots, so the old pair leaves the payload
set "OLDPAIR="
if exist ..\..\launcher\payload\gem_sensortags.dll set "OLDPAIR=1"
if exist ..\..\launcher\payload\gem_sensortags.ini set "OLDPAIR=1"
if defined OLDPAIR del /q ..\..\launcher\payload\gem_sensortags.dll ..\..\launcher\payload\gem_sensortags.ini >nul 2>&1
if exist ..\..\launcher\payload\gem_sensortags.dll (echo ERROR: could not delete launcher\payload\gem_sensortags.dll - delete it and gem_sensortags.ini by hand & exit /b 1)
if defined OLDPAIR echo removed gem_sensortags.dll + gem_sensortags.ini from launcher\payload: gem_scripttags replaces them
echo now run build_zig.bat in the launcher folder
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DST_TEST -o dist\st_test.exe src\gem_scripttags.c || exit /b 1
dist\st_test.exe "%BIN%\call_to_arms.exe" || exit /b 1
dist\st_test.exe "%BIN%\call_to_arms_ed.exe" || exit /b 1
dist\st_test.exe "%BIN%\call_to_arms_server.exe" || exit /b 1
exit /b 0
