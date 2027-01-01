@echo off
rem Builds every payload DLL with the build script in its own folder and gathers the results here.
rem   build_all_dlls.bat           -> gem_*.dll + gem_*.ini of every DLL in the list below, next to this file
rem   build_all_dlls.bat nopause   -> the same, without "press a key" at the end
rem
rem Each DLL keeps its own build.bat (same compiler flags as always); this file only runs them one after
rem the other and copies what they made. Nothing is copied into launcher\payload.
rem A DLL whose build fails is reported and has no copy here afterwards, so every file in this folder
rem comes from the last run. Full compiler output of the last run: build_all_dlls.log in this folder.
rem Needs the launcher's zig (..\..\zig\zig.exe; build_zig.bat downloads it the first time it runs).
rem
rem To add a DLL: one more "call :build" line (folder under _dlls, its build script, the folder that
rem script leaves the dll and ini in, the dll name without .dll).
setlocal EnableExtensions DisableDelayedExpansion

set "BA_DEST=%~dp0"
if "%BA_DEST:~-1%"=="\" set "BA_DEST=%BA_DEST:~0,-1%"
for %%I in ("%~dp0..") do set "BA_DLLS=%%~fI"
for %%I in ("%~dp0..\..") do set "BA_ROOT=%%~fI"
set "BA_LOG=%BA_DEST%\build_all_dlls.log"
set "BA_ONE=%TEMP%\gem_build_all_%RANDOM%.txt"
set "BA_KEEPOPEN=1"
if /i "%~1"=="nopause" set "BA_KEEPOPEN="
if defined NOPAUSE set "BA_KEEPOPEN="

if not exist "%BA_ROOT%\zig\zig.exe" goto :nozig

rem what the DLL build scripts look at: ZIG_EXE = this zig (GEM HeightmapGuard's script has no other way to
rem find it), NOPAUSE / BB_LOGGED = do not wait for a key (BoardFilter, HostServer, SquadFollow, TeamTags, BombBay)
set "ZIG_EXE=%BA_ROOT%\zig\zig.exe"
set "NOPAUSE=1"
set "BB_LOGGED=1"

set /a BA_N=0
set /a BA_GOOD=0
set "BA_BAD="

> "%BA_LOG%" echo build_all_dlls %DATE% %TIME%
>> "%BA_LOG%" echo zig: %ZIG_EXE%
"%ZIG_EXE%" version >> "%BA_LOG%" 2>&1

echo Building every DLL into "%BA_DEST%"
echo.

rem           folder under _dlls                   build script        its output   dll name
call :build _indomitus_DLL_audio                 build.bat           dist         gem_audio
call :build _indomitus_DLL_boarder               build.bat           dist         gem_boardfilter
call :build _indomitus_DLL_new_airstrike         build.bat           dist         gem_bombbay
call :build _indomitus_DLL_botlink               build.bat           dist         gem_botlink
call :build _indomitus_DLL_BreedTags_0.5         build.bat           dist         gem_breedtags
call :build _indomitus_DLL_camera                build.bat           dist         gem_camera
call :build _indomitus_DLL_campaignlink          build.bat           dist         gem_campaignlink
call :build _indomitus_DLL_cloth                 build.bat           out          gem_cloth
call :build _indomitus_DLL_conquest_UI_changes   build.bat           dist         gem_conquestui
call :build _indomitus_DLL_contactdamage         build.bat           dist         gem_contactdamage
call :build _indomitus_DLL_costred               src\build.bat       src\out      gem_costred
call :build _indomitus_DLL_crewvoice             src\build.bat       src\out      gem_crewvoice
call :build _indomitus_DLL_defdoctrine           build.bat           dist         gem_defdoctrine
call :build _indomitus_DLL_doctrinefix           build.bat           dist         gem_doctrinefix
call :build _indomitus_DLL_gem_fauna             build.bat           dist         gem_fauna
call :build _indomitus_DLL_flagpick              build.bat           dist         gem_flagpick
call :build _indomitus_DLL_flyer                 build.bat           dist         gem_flyer
call :build _indomitus_DLL_forcefield            build.bat           dist         gem_forcefield
call :build _indomitus_DLL_grenadeignore         build.bat           dist         gem_grenadeignore
call :build _indomitus_DLL_hmapguard             src\build.bat       src\out      gem_hmapguard
call :build _indomitus_DLL_hiveswarm             build.bat           dist         gem_hiveswarm
call :build _indomitus_DLL_hostserver            build.bat           dist         gem_hostserver
call :build _indomitus_DLL_itempierce            build.bat           dist         gem_itempen
call :build _indomitus_DLL_killreward            build.bat           dist         gem_killreward
call :build _indomitus_DLL_libdelay              build.bat           out          gem_libdelay
call :build _indomitus_DLL_gem_melee             build.bat           out\dll      gem_melee
call :build _indomitus_DLL_melta                 build.bat           dist         gem_melta
call :build _indomitus_DLL_minesense            build.bat           dist         gem_minesense
call :build _indomitus_DLL_minimapside          build.bat           dist         gem_minimapside
call :build _indomitus_DLL_gem_noprone           source\build.bat    source\out   gem_noprone
call :build _indomitus_DLL_pathing               build.bat           dist         gem_pathing
call :build _indomitus_DLL_repairfilter          build.bat           dist         gem_repairfilter
call :build _indomitus_DLL_researchtree          build.bat           dist         gem_researchtree
call :build _indomitus_DLL_revivefilter          build.bat           dist         gem_revivefilter
call :build _indomitus_DLL_scriptext             build.bat           dist         gem_scriptext
call :build _indomitus_DLL_scripttags            build.bat           dist         gem_scripttags
call :build _indomitus_DLL_sessiondump           build.bat           dist         gem_sessiondump
call :build _indomitus_DLL_smokelauncher         build.bat           dist         gem_smokelauncher
call :build _indomitus_DLL_spawnowner            build.bat           dist         gem_spawnowner
call :build _indomitus_DLL_squadfollow           build.bat           dist         gem_squadfollow
call :build _indomitus_DLL_stealthevents         build.bat           dist         gem_stealthevents
call :build _indomitus_DLL_gem_supplytags        build.bat           out          gem_supplytags
call :build _indomitus_DLL_targetprofile         build.bat           out          gem_targetprofile
call :build _indomitus_DLL_teamsound             src\build.bat       src\out      gem_teamsound
call :build _indomitus_DLL_teamtags              build.bat           dist         gem_teamtags
call :build _indomitus_DLL_gem_teleport          build.bat           dist         gem_teleport
call :build _indomitus_DLL_unithistory           build.bat           dist         gem_unithistory
call :build _indomitus_DLL_unitname              build.bat           dist         gem_unitname
call :build _indomitus_DLL_usercontrol           src\build.bat       src\out      gem_usercontrol
call :build _indomitus_DLL_new_weaponscript      build.bat           out          gem_weaponscript

rem gem_doctrinefix and gem_spawnowner were added Dec 30 2026: both build, neither has been run in the game
rem yet and neither is in launcher\payload. Leave their two files here when moving the rest to the payload
rem until they are tested.
rem
rem Left out on purpose (these three are not in launcher\payload):
rem   gem_lobbycheck   - never shipped, never run in the game
rem   gem_sensortags   - replaced by gem_scripttags; build_zig.bat refuses a payload that has both
rem   gem_researchpath - replaced by gem_researchtree (Dec 13 2026); build_zig.bat refuses a payload that has both
rem call :build _indomitus_DLL_lobbycheck        build.bat           dist         gem_lobbycheck
rem call :build _indomitus_DLL_research_path     build.bat           dist         gem_researchpath

del /q "%BA_ONE%" >nul 2>&1
echo.
echo ------------------------------------------------------------
>> "%BA_LOG%" echo.
>> "%BA_LOG%" echo built %BA_GOOD% of %BA_N%; not built:%BA_BAD%
if defined BA_BAD goto :some_failed
echo All %BA_GOOD% DLLs built. Their .dll and .ini files are in
echo   "%BA_DEST%"
set "BA_RC=0"
goto :finish

:some_failed
echo Built %BA_GOOD% of %BA_N%. NOT built:%BA_BAD%
echo The reason is printed above and in "%BA_LOG%"
set "BA_RC=1"

:finish
echo Nothing was copied into launcher\payload.
if defined BA_KEEPOPEN pause
exit /b %BA_RC%

:nozig
echo zig was not found at "%BA_ROOT%\zig\zig.exe"
echo Run build_zig.bat in "%BA_ROOT%" once - it downloads zig - then run this again.
if defined BA_KEEPOPEN pause
exit /b 1

rem ---------------------------------------------------------------------------------------------
rem :build  folder  script  output-folder  name
:build
set /a BA_N+=1
set "BA_NAME=%~4"
set "BA_SCRIPT=%BA_DLLS%\%~1\%~2"
set "BA_OUT=%BA_DLLS%\%~1\%~3"
if exist "%BA_DEST%\%BA_NAME%.dll" del /q "%BA_DEST%\%BA_NAME%.dll"
if exist "%BA_DEST%\%BA_NAME%.ini" del /q "%BA_DEST%\%BA_NAME%.ini"
<nul set /p "=[%BA_N%] %BA_NAME% ... "
>> "%BA_LOG%" echo.
>> "%BA_LOG%" echo ==== [%BA_N%] %BA_NAME% - %~1\%~2
if not exist "%BA_SCRIPT%" goto :fail_noscript
call "%BA_SCRIPT%" < nul > "%BA_ONE%" 2>&1
set "BA_RC=%ERRORLEVEL%"
type "%BA_ONE%" >> "%BA_LOG%" 2>nul
if not "%BA_RC%"=="0" goto :fail_exit
if not exist "%BA_OUT%\%BA_NAME%.dll" goto :fail_nodll
copy /y "%BA_OUT%\%BA_NAME%.dll" "%BA_DEST%\" >nul
if errorlevel 1 goto :fail_nocopy
if exist "%BA_OUT%\%BA_NAME%.ini" copy /y "%BA_OUT%\%BA_NAME%.ini" "%BA_DEST%\" >nul
set /a BA_GOOD+=1
echo OK
>> "%BA_LOG%" echo ==== %BA_NAME%: OK
exit /b 0

:fail_noscript
echo FAILED - build script not found: "%BA_SCRIPT%"
>> "%BA_LOG%" echo ==== %BA_NAME%: FAILED, build script not found
goto :fail_note

:fail_exit
echo FAILED - its build script ended with code %BA_RC% and said:
echo.
type "%BA_ONE%"
echo.
>> "%BA_LOG%" echo ==== %BA_NAME%: FAILED, exit code %BA_RC%
goto :fail_note

:fail_nodll
echo FAILED - the build ran but left no "%BA_OUT%\%BA_NAME%.dll"
>> "%BA_LOG%" echo ==== %BA_NAME%: FAILED, no dll in the output folder after the build
goto :fail_note

:fail_nocopy
echo FAILED - could not copy "%BA_OUT%\%BA_NAME%.dll" here
>> "%BA_LOG%" echo ==== %BA_NAME%: FAILED, the copy was refused
goto :fail_note

:fail_note
set "BA_BAD=%BA_BAD% %BA_NAME%"
exit /b 1
