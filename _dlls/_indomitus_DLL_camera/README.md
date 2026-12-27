# GEM Camera 0.1.0

In Invictus, open **Options > Game**. The sliders sit below the third-person aim speed.

- **Camera shake intensity** ranges from zero to twice the original strength. The midpoint is the default. Enable Screen Shake still controls whether explosions shake the camera.
- **Unit outline intensity** ranges from zero to the original brightness. The right end is the default. Regular and emphasized outlines keep their relative brightness. Visibility, selection, colours and targeting stay under the game's control.

## Integration

The game and editor use the active profile's `options.set`. The `game` section stores `shake_strength` (0 to 2) and `outline_strength` (0 to 1). Both default to 1. The existing `camera_shakes` flag is independent. The matching Invictus mod supplies `options/game/shake_strength` and `options/game/outline_strength`, each with its `#desc` key, in the English, Russian and Ukrainian dlg_frontend files. Ship those strings with the mod update.

GEM 1.069 x64 builds the menu from its options serializer. The DLL registers the two floats alongside camera speed, maintains separate values for each native options object, resets those values with the object and releases them on destruction. Only the active profile publishes values to the camera and outline callbacks. The game can preview edits on the active profile. The separate snapshot lets Cancel restore the last applied values.

The camera callback scales the final translation and roll after the engine updates them. The outline callback scales both original intensity constants from their baseline, including after a scene reload. The DLL skips the dedicated server. If the supported executable layout or required methods differ, it leaves the original controls alone. See `gem_camera.log` or `gem_camera_editor.log` beside the DLL.

## Build and test

Use Zig 0.14.0 on Windows. Set `ZIG_EXE` if Zig is outside the repo and PATH.

- `build.bat` builds the DLL and copies the INI to dist.
- `build.bat test` also runs the offline checks for Apply, Cancel, reset, object reuse, bounds and frame scaling.
- `build.bat payload` copies the pair into the launcher payload.

For an in-game check, move both sliders, cancel and reopen the menu. Confirm the old positions. Move them again, apply and restart. Confirm the saved positions and check the camera log. In a battle, compare an explosion with shake enabled at zero, midpoint and maximum, then compare highlighted units at full, half and zero intensity.
