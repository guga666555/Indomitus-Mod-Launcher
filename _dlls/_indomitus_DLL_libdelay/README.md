# GEM LibDelay 0.1

Indomitus Launcher payload DLL (`gem_libdelay.dll` + `gem_libdelay.ini`), game exe 1.069 only.

Makes entity `{delay}` / `{delay_ex}` blocks run on the unit preview models of the Units Library
(random SM pauldrons / gear, Terminator parts, anything else started from a delay on spawn).

**Status (Dec 17 2026):** offline tests ALL OK on game / editor / server 1.069. Injected into a running game on the
Units Library: installed, 118 queued delays on the 5 preview marines fired, game kept running. Not yet run through
the launcher.

## Cause
- Entity `{delay}` = `Interaction::eAction_Delay`. It queues an entry in the entity's `eEntityHandler`
  (entity +0x540; list +0x88, 0xA0-byte entries, due game tick +0).
- The queue is worked off by exe+0x77A170(handler), called only from the per-quant entity update exe+0x730250.
- The Units Library (`GUI2::eLibraryRenderEngine`) never puts its preview entities through that update, so their
  delays wait forever.

## What the DLL does
- 5-byte entry hook on the library engine's per-frame update (exe+0x36B3C0, called by `eGUI_Library` /
  `eGUI_MultiplayerLibrary` slot 30).
- After the original update it walks the preview list (engine +0x1E8..+0x1F0, 0xB0-byte elements, entity +0xA8).
  For each entity whose handler exists and is active (+0x48), it calls the engine's own processor, with the same
  test the entity update uses.
- Mission entities never pass through the library engine and are not touched.
- Editor and dedicated server: no `eLibraryRenderEngine` there. One log line, nothing hooked.

## Files
- `src\gem_libdelay.c`, `src\gem_libdelay.ini`, `build.bat` (`build.bat test` = the offline test), `dist\` (release).
- `out\gem_inject.exe` + `gem_libdelay.dll`: in-house test by injection into a running game.
- `re\`: the RE tools and read-only live probes (`handlers.py`, `engvec.py`, `backref.py`, `libclock.py`, `rx.py`).

## ini
- `Enabled=1`: `0` installs no hook.
- `Log=1`: writes a `fired:` line to `gem_libdelay.log` when preview delays run.
- `MaxLogLines=100`.

## Not checked
- Whether the conquest unit inspector runs the same update each frame.
