@echo off
rem GEM Cloth build (zig cc; ZIG_EXE defaults to the launcher clone's zig)
rem   build.bat        -> out\gem_cloth.dll + out\gem_cloth.ini
rem   build.bat test   -> out\cl_test.exe: finders on the three exes, then the fake-skeleton bench (math + timing)
setlocal
cd /d "%~dp0"
if not exist out mkdir out
set GAME=D:\SteamLibrary\steamapps\common\Call to Arms - Gates of Hell\binaries\x64
if not defined ZIG_EXE set ZIG_EXE=%~dp0..\..\zig\zig.exe
set CC="%ZIG_EXE%" cc -target x86_64-windows-gnu -mcpu=baseline -O2 -Wall -Wextra
if /i "%1"=="test" (
  %CC% -DCL_TEST -o out\cl_test.exe src\gem_cloth.c || exit /b 1
  out\cl_test.exe "%GAME%\call_to_arms.exe" || exit /b 1
  out\cl_test.exe "%GAME%\call_to_arms_ed.exe" || exit /b 1
  out\cl_test.exe "%GAME%\call_to_arms_server.exe" || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\gkcape_rest.txt 20 gkcape || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\umcape_rest.txt 20 umcape || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\scoutcape_rest.txt 20 scoutcape || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\gktabs_rest.txt 20 gktabs || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\gktabl_rest.txt 20 gktabl || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\umdrape_rest.txt 20 umdrape || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\smbanner_rest.txt 20 smbanner || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\smrobef_rest.txt 20 smrobef || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\smrobel_rest.txt 20 smrobel || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\smrober_rest.txt 20 smrober || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\smpbanner_rest.txt 20 smpbanner || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\knbanner_rest.txt 20 knbanner || exit /b 1
  out\cl_test.exe bench src\gem_cloth.ini test\dbanner_rest.txt 20 dbanner || exit /b 1
  exit /b 0
)
%CC% -shared -s -o out\gem_cloth.dll src\gem_cloth.c || exit /b 1
copy /y src\gem_cloth.ini out\ >nul
echo built out\gem_cloth.dll
