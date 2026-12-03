@echo off
rem End-to-end check of the built dist\gem_fauna.dll's icon height in a live process that is not the game (see e2e_host.c).
rem   tests\run_e2e.bat [folder holding the standalone gem_iconheight.dll + gem_iconheight.ini]
rem   -> out\e2e\call_to_arms_ihhost.exe + copies of dist\gem_fauna.dll / .ini; output out\e2e\e2e_test.txt
rem   With the folder given, two more runs load both dlls, in each order (coexistence).
rem zig: .\zig\zig.exe, else ..\..\zig\zig.exe, else zig on PATH, else python -m ziglang (as build.bat)
setlocal EnableExtensions
cd /d "%~dp0.."
if not exist dist\gem_fauna.dll (echo build the dll first: build.bat & exit /b 1)
if not exist out\e2e mkdir out\e2e
set ZIG=
if exist "zig\zig.exe" set ZIG="%~dp0..\zig\zig.exe"
if not defined ZIG if exist "..\..\zig\zig.exe" set ZIG="%~dp0..\..\..\zig\zig.exe"
if not defined ZIG where zig >nul 2>nul && set ZIG=zig
if not defined ZIG python -m ziglang version >nul 2>nul && set ZIG=python -m ziglang
if defined ZIG_EXE set ZIG="%ZIG_EXE%"
if not defined ZIG (echo zig not found & exit /b 1)
%ZIG% cc -target x86_64-windows-gnu -O2 -Wall -Wextra -o out\e2e\call_to_arms_ihhost.exe tests\e2e_host.c || exit /b 1
del out\e2e\*.pdb out\e2e\*.log >nul 2>nul
copy /y dist\gem_fauna.dll out\e2e\ >nul
copy /y dist\gem_fauna.ini out\e2e\ >nul
set RC=0
echo ===== gem_fauna.dll alone> out\e2e\e2e_test.txt
out\e2e\call_to_arms_ihhost.exe gem_fauna.dll >> out\e2e\e2e_test.txt || set RC=1
if "%~1"=="" goto :done
copy /y "%~1\gem_iconheight.dll" out\e2e\ >nul || exit /b 1
(echo [IconHeight]& echo Enabled=1& echo Prefix=iconheight_& echo DefaultHeight=80& echo Log=0) > out\e2e\gem_iconheight.ini
echo ===== gem_fauna.dll first, then gem_iconheight.dll>> out\e2e\e2e_test.txt
out\e2e\call_to_arms_ihhost.exe gem_fauna.dll gem_iconheight.dll >> out\e2e\e2e_test.txt || set RC=1
echo ===== gem_iconheight.dll first, then gem_fauna.dll>> out\e2e\e2e_test.txt
out\e2e\call_to_arms_ihhost.exe gem_iconheight.dll gem_fauna.dll >> out\e2e\e2e_test.txt || set RC=1
:done
type out\e2e\e2e_test.txt
exit /b %RC%
