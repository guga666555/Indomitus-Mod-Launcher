# GEM Audio 0.2.0 for Invictus

Gates of Hell 1.069 with Miles 9.3y. The game and editor get two new buffer choices. The dedicated server skips the extension.

## Settings

The launcher sets Options > Audio > Buffers to 96 once per game profile, including existing profiles. Players can switch to 128 or choose a lower setting at any time. The launcher keeps that choice across updates. The original profile is saved as options.set.launcher-audio96-backup. Profiles from the earlier 128-buffer test build keep any lower choice. Keep that backup in place because its presence marks the default as applied. The game creates missing profiles on its initial unmodded run. The launcher applies the default on the first Invictus launch with that profile. Select 64 before going back to an older launcher. More active sounds can increase CPU use.

| Buffers | Main channels | Effects | Unit voices |
|---|---:|---:|---:|
| 16 | 16 | 11 | 3 |
| 32 | 32 | 22 | 6 |
| 64 | 51 | 36 | 10 |
| 96 | 96 | 70 | 19 |
| 128 | 128 | 95 | 26 |

The last two rows assume the Invictus mix and FillUnused=1. At 128 the driver allocates 141 handles including eight ambient channels, four media streams and one spare.

For a persistent override, copy gem_audio.ini to %LOCALAPPDATA%\Indomitus Launcher\gem_audio.ini and edit that file. Restart the game or editor after changes. The launcher may replace files inside the payload folder.

- MaxCopies=6 allows up to six simultaneous copies of each sound file within its category budget. Valid values are 3 through 8. Setting 3 leaves the original selector in place. Malformed values fall back to 3. The game's timing filter still skips copies less than 50 ms apart in playback position.
- FillUnused=1 assigns unused slots to effects for the original Invictus category settings at 96 and 128. Set 0 to keep the original proportions.

## Implementation and testing

The expanded preset table serves the native options list, profile reader and writer, validation and device setup. The selector stores additional playback positions in a bounded table for the current pass only. The original three timestamps and adjacent live flag fit in the engine record unchanged. The driver retries its original capacity if opening the larger pool fails. Check gem_audio.log or gem_audio_editor.log for the actual count.

Use Zig 0.14.0 in the launcher tree or on PATH. Run build.bat for the DLL and INI, build.bat payload to copy both into the launcher, or build.bat test with GOH_BIN pointing to the game binaries\x64 directory. The tests exercise the mapped game and editor menus, name conversions, independent copy limits, category quotas and silent Miles playback. They also check server exclusion and the launcher's one-time profile change using scratch files.
