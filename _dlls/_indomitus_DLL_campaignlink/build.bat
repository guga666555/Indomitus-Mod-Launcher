@echo off
rem GEM CampaignLink 0.18 build - Indomitus Launcher payload dll
rem   build.bat                       -> dist\gem_campaignlink.dll + dist\gem_campaignlink.ini
rem   build.bat test <binaries\x64>   -> dist\cl_test.exe: the rules on a fake session / research map / mission vars / campaign
rem                                      map / lanes + cut off points / garrisons / map layout + symbols / worlds (types, names, storms), then the finders + patches on the mapped game exe, the same without
rem                                      the map screen on the server exe and "nothing found" on the editor exe; output in
rem                                      dist\test.txt (last lines: the lane lists and the [Worlds] / [Storms] sections of src\gem_campaignlink.ini as the dll reads them)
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
%CCX% -shared -s -o dist\gem_campaignlink.dll src\gem_campaignlink.c -ladvapi32 || exit /b 1
copy /y src\gem_campaignlink.ini dist\ >nul
del dist\*.lib dist\*.pdb >nul 2>&1
echo built dist\gem_campaignlink.dll
exit /b 0

:test
set "BIN=%GOH_BIN%"
if not "%~2"=="" set "BIN=%~2"
if "%BIN%"=="" (echo pass the binaries\x64 folder or set GOH_BIN & exit /b 1)
%CCX% -DCL_TEST -Wno-unused-variable -Wno-unused-function -o dist\cl_test.exe src\gem_campaignlink.c -ladvapi32 || exit /b 1
del dist\*.pdb >nul 2>&1
dist\cl_test.exe > dist\test.txt || (type dist\test.txt & exit /b 1)
dist\cl_test.exe "%BIN%\call_to_arms.exe" >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\cl_test.exe "%BIN%\call_to_arms_server.exe" noui >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\cl_test.exe "%BIN%\call_to_arms_ed.exe" none >> dist\test.txt || (type dist\test.txt & exit /b 1)
dist\cl_test.exe ini src\gem_campaignlink.ini >> dist\test.txt || (type dist\test.txt & exit /b 1)
type dist\test.txt
exit /b 0
