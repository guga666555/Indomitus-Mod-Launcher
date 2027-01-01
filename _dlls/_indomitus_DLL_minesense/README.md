# GEM MineSense 0.1 — units that reveal mines

Indomitus Launcher payload DLL (`gem_minesense.dll` + `gem_minesense.ini`). Game and editor.
**Not yet run in the game or the editor** (see "Checked / not checked").

## Use

Give the unit one tag:

| Where | What |
|---|---|
| soldier: breed file | `{tags "soldier" ... "mine_sense_30"}` |
| creature, vehicle, gun: `.def` or an include of it | `{props "mine_sense_30"}` |
| script, while playing | `{tags add "mine_sense_30"}`, `{tags remove "mine_sense_30"}` |

The number is the range in metres (1 to 200). `mine_sense` without a number uses `DefaultRange` (25). With several tags the
widest one counts.

## What happens

- Every enemy mine in range becomes visible to the unit's player and his allies: the mine itself and the game's own
  "enemy mine" flag. As read from the code they can then also point at it, so an ally's engineer can be sent to disarm it.
- No button, no order: it works all the time, also while moving or fighting, twice a second.
- **Nobody else is told.** The player who laid the mine sees what he saw before.
- **It stays found**, also when the unit walks on or dies. Saved games keep it too (the engine writes that list itself).
- Mines are only revealed, not disarmed: they still go off. (The game's own mine detector is the other way round: it disarms
  mines within 10 m and reveals nothing.)
- Mines of its own side, its allies and neutrals are left alone, they are visible anyway.
- Walls and hills do not matter, only the distance (measured in 3D).

A dead unit, one nobody controls, and one with the tag `neuro_power_off` (ini `OffTag`: psykers next to an enemy Neurolictor)
find nothing.

## Settings (`gem_minesense.ini`)

| Key | Default | |
|---|---|---|
| `Enabled` | 1 | 0 = the DLL does nothing |
| `Tag` | mine_sense | other name for the tag |
| `DefaultRange` | 25 | metres, for the tag without a number |
| `OffTag` | neuro_power_off | a unit with this tag finds nothing; empty = no such tag |
| `PeriodMs` | 500 | how often each unit looks |
| `Log` | 1 | one line per find |

## Multiplayer

What a player sees is decided on his own PC, and units tick there as well, so every PC works it out for itself and nothing
is sent. Every player needs the DLL; without it he does not see the flags, nothing else goes wrong. In the hosted-game
server the DLL does nothing: nobody looks at a screen there.

## Log

`gem_minesense.log`, `gem_minesense_editor.log` next to the DLL in the payload folder:

    [GEM MineSense 0.1] installed | unit tick call exe+0x804B45, area search exe+0x7849F0, mine display exe+0x7BA1A0 | tag ...
    unit 4711 of player 0 (range 30 m) found 3 mines, farthest about 27 m away

## How it works

Every mine has a component `eMineExtender`: `+0xB8` armed, `+0xB9` disarmed, `+0xBA` who laid it, `+0xA0` a list of the
players who know about it. The engine hides a mine from the enemies of the man who laid it until one of them, or an ally of
theirs, is in that list. It reads, saves and loads the list, but no code in it ever adds a player.

The DLL redirects one call in `eActor::Quant` (4 address bytes). The engine's update runs first; then a tagged unit searches
around itself with the engine's own area search, set up exactly as in the mine detector (`eHuman::Quant`). For each armed
enemy mine that its player does not know yet it adds him to the list and calls the engine's own "show this mine" function.

Everything is found by its code, each pattern exactly once. If something is missing the log says what and nothing is changed.

1.069 addresses (exes of Nov 17 2026), game / editor / server: tick call 0x804B45 / 0x67EACB / 0x618365, area search
0x7849F0 / 0x5FB5D0 / 0x597D30, entity to mine 0x7BAB10 / 0x632C60 / 0x5CDC00, list grows 0x7BB1F0 / 0x633340 / 0x5CE2E0,
show mine 0x7BA1A0 / 0x6322C0 / 0x5CD290.

## Checked / not checked

Checked offline (Dec 31 2026, zig 0.14.0, under Wine), `dist\test.txt`:
- the rules (26 checks), on a stand-in engine;
- the same rules on the 1.069 game, editor and server exes with the engine's own search set-up, friend / enemy test, list of
  players, "who sees this mine" test and mine display, and what the display then shows on the PC of the finder, his ally,
  the man who laid the mine and a third side (37 checks each). Replaced by stand-ins: the walk through the map, the
  entity to mine lookup, memory, the name table and the views;
- only that one call changes; no other DLL of the repo touches it (GEM StealthEvents uses the call before it).

Not checked: the running game and editor, a real multiplayer match, saved games.

`build.bat test <binaries\x64>` runs the same on Windows.
