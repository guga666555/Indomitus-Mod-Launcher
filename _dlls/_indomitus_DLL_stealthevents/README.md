# GEM StealthEvents 0.1 — two script events for stealth

Indomitus Launcher payload DLL (`gem_stealthevents.dll` + `gem_stealthevents.ini`). Game, editor and hosted-game server.
**Not yet run in the game or the editor** (see "Checked / not checked").

## The events

Write them in any `interaction_entity` script, for soldiers, vehicles, guns and fauna. The quotes are needed.

```
{on "detected_by_enemy"		; the first enemy sees this unit
	{tags add "spotted"}
}
{on "out_of_enemy_sight"	; it had been detected, and now no enemy sees it any more
	{tags remove "spotted"}
}
```

| | |
|---|---|
| `detected_by_enemy` | runs when the unit goes from "no enemy sees it" to "an enemy sees it". More enemies seeing it afterwards do not run it again |
| `out_of_enemy_sight` | runs once no enemy has seen the unit for `LostDelayMs` (1.5 s). Never before a `detected_by_enemy` |

After `out_of_enemy_sight` the next enemy that sees the unit runs `detected_by_enemy` again.

## What counts

- **Eyes only.** A unit heard firing shows through the fog, but no enemy sees it: no event. The fog also keeps showing a
  unit for a while after the last enemy lost it (`set\detect.set`); the events do not wait for that.
- **Enemy** = a player at war with the unit's owner. Its own side, allies and neutrals do not count.
- The unit's own sight rules (`set\vision`, stealth perks) decide when an enemy sees it, as before. The DLL only reports.
- **Dead units and empty vehicles** get no events. Killed or left while detected: it ends there, without
  `out_of_enemy_sight`.
- A unit the engine has put away (as read from the code: a soldier shut inside a vehicle) is not checked until it is out again.
- The detected state is not kept in saved games: after loading, a unit in sight gets `detected_by_enemy` once more.

## Settings (`gem_stealthevents.ini`)

| Key | Default | |
|---|---|---|
| `Enabled` | 1 | 0 = the DLL does nothing |
| `DetectedEvent`, `LostEvent` | the two names | other names for the events; empty = that event is off |
| `LostDelayMs` | 1500 | how long nobody may see the unit before `out_of_enemy_sight`. Every enemy looks again only each 0.5 to 1 second, so with 0 one missed look flips the events back and forth |
| `Log` | 1 | one line per event |

## Multiplayer

Only the host's units really look, so the host decides. It sends each event to the clients with the engine's own command
for that (the one bullet hits and blasts use) and then runs it itself, so the script runs once on every machine. With a
hosted game that is the server exe: it needs the DLL, which the launcher loads there.

## Log

`gem_stealthevents.log`, `gem_stealthevents_editor.log`, `gem_stealthevents_server.log` next to the DLL in the payload
folder:

    [GEM StealthEvents 0.1] installed | unit tick call exe+0x804AFD, sight update exe+0x809D00 | events ...
    detected_by_enemy: unit 4660 of player 0, seen by player 1
    out_of_enemy_sight: unit 4660 of player 0

A unit gets lines only if its scripts have the event. No line although an enemy sees it = its script does not have the
event (wrong file, or the include is missing).

## How it works

Every actor has a small "observer" component (`unit+0xBE0`) with one record per player: how many of that player's sensors
see the unit now (`+0x0A`), and whether the fog shows it to that player (`+0x0C`). `eActor::Quant` lets it update itself
once per tick. The DLL redirects that one call (4 address bytes): the engine's update runs first, then the DLL looks at
the counts of the enemy players. What it saw last time is kept in 4 unused bytes of the component (`+0x14`).

Everything is found by its code, each pattern exactly once. If something is missing the log says what and nothing is
changed: the events then never run, the scripts still load.

1.069 addresses (exes of Nov 17 2026): game call exe+0x804AFD, update +0x809D00; editor +0x67EA82, +0x683D20; server
+0x61831D, +0x61CBF0.

## Checked / not checked

Checked offline (Dec 26 2026), in a CPU emulator:
- the rules (27 checks), on a stand-in engine;
- the same rules on the 1.069 game, editor and server exes with the engine's own sight update, friend / enemy test,
  script event call and network command (35 checks each; clock, random numbers, name table, network queue and the
  script handler itself replaced);
- the built DLL loaded into each exe: only that one call changes, the engine's own fog state stays right, no register is
  damaged;
- no other DLL of the repo touches this code.

Not checked: the running game and editor, a real multiplayer match, saved games.

`build.bat test <binaries\x64>` runs the first two on Windows.
