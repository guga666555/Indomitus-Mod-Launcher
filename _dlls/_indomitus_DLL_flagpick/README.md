# GEM FlagPick 0.1

Conquest: the flags of a battle and the map side the attacker enters from are chosen together, so the attacker
does not arrive next to a flag. Dec 10 2026 (Alex: "i want side aware flag pick too"). Offline-tested on the 1.069
game and server exes, NOT run in game.

## What the engine does on its own

A conquest battle starts with three virtual calls in a row (game exe+0xD24F70):

1. slot 0x1C0, flag pick (exe+0x434150): shuffles the map's flag points and keeps `used` of the first `selectable`
   (`FlagCount` in `set\dynamic_campaign\duration_*.set`).
2. slot 0x1B8.
3. slot 0x1C8, side swap (exe+0x434760): draws one random bit into game+0x449 (`BotApi.Conquest.SwappedSides`).
   When it is set, every map point of the user's team is handed to the bot's team and the other way round. Then
   the user gets a random entry point of his team and the bots get theirs.

So the map side is a coin flip that knows nothing about the flags.

## What the dll does

- Hook 1 replaces the flag sort call inside the flag pick (exe+0x434631). After the sort it scores every flag set
  the engine could pick. A set's class = the better of its two map sides; a side's class = the first step of
  `Steps` (350 / 275 / 200 m) that at least `MinPoints` (2) of its entry points keep to every flag of the set,
  then the same step with one point, then the next step. Sets within the first `Accept` (3) classes all stay in
  the draw; when none is that good only the best class found stays. One set is drawn with the dll's own generator
  (seeded from the mode's seed at game+0x418, so a reload gives the same set; the engine's generator is not
  advanced by it), moved to the front of the flag vector, and `selectable` (ebx in the caller) is cut to `used`:
  the engine's own shuffle and cut then keep exactly that set.
- Hook 2 replaces the store of the SwappedSides bit (exe+0x4347C8). With the flags known it gives the attacker
  the map side with the better class. Equal classes: the engine's random bit stands.
- The attacker = the user when the AI defends (session+0x248), else the bot. `UserAttacks=0` leaves battles the
  user attacks to the engine.
- Fail closed: positions not finite, every position the same point, a team without entry points, no session,
  more than 12 flags = the engine's own pick and one log line.

It works together with the Lua entry rule (`conquest\entry_points.lua`): the dll picks flags and side, the Lua
then keeps the bot off the entry points of that side that are still close.

Without the dll (or `Enabled=0`): vanilla behaviour, nothing in the mod depends on it.
Co-op conquest: untested. Flags and sides come from the host's battle start; a host without the dll = vanilla.

## Numbers (offline, `dist\test.txt`, 35 maps, both roles, 5,600 simulated battle starts per flag count)

- 2 flags: the attacker has an entry point 350 m or more from every flag in 84.7 % of battles with the engine
  alone, 95.8 % with the hooks; the side is changed in 19 % of battles; 9.6 of the 10 flag sets still come up.
- 3 flags: 75.0 % -> 89.3 %; side changed in 27 %; 9.5 of 10 flag sets still come up.
- `Accept=1` (only the best class) would give 97-100 % but leaves Barrikady one flag set and Ruetzen two.

## Engine facts used (1.069, all found by byte signature)

- map point: +0x18 entity (entity+0x74 float x, y; taken from gem_melee's ENT_POS, NOT yet confirmed for map
  points in game: the first log shows the positions, compare with `_tools\conquest_spawn_flags\scan.json`),
  +0xC8 name, +0xE8 team name object
- all map points: vector at game exe+0x14AD2C0 (server exe+0x1116330)
- game: +0x3C0 flag vector, +0x418 generator, +0x449 SwappedSides, +0x458 session; session+0x248 AI defends
- team names: user exe+0x15D43D0, bot exe+0x15D4430; name equality exe+0x565340
- server exe: sort call exe+0x286011, swap store exe+0x2861A8

## Files

- `src\gem_flagpick.c`, `src\gem_flagpick.ini`, `src\maps.inc` (test data, generated from the conquest scan)
- `build.bat` -> `dist\gem_flagpick.dll` + ini; `build.bat test <binaries\x64>` -> rule + hook tests on fake
  games of every conquest map, finder + patches + both stubs RUN on the mapped game and server exes, "nothing
  found" on the editor exe
- `launcher\make_launcher.py check | build` -> `Desktop\Invictus FlagPick test.exe` = the tree Desktop\Invictus.exe
  was built from + this dll (label `PRIVATE TEST ... + FLAGPICK 0.1`). It is NOT in `make_invictus.py` yet.
- `_tools\conquest_spawn_flags\sidepick_stats.py [accept]`: the variety / class numbers per map in Python

## Log

`gem_flagpick.log` in the payload folder (`gem_flagpick_server.log` on a hosted game): the install line, then per
battle one line for the flag pick (who attacks, the flags, how many sets could be drawn, all positions in metres)
and one for the side (flags in play, side letter the attacker enters from, both sides' classes, engine bit ->
stored bit).

## First in-game check

1. Start a conquest battle from `Invictus FlagPick test.exe`.
2. `gem_flagpick.log`: the positions must match the map (flags f1-f5, entry points a1-b4, metres = game units / 20).
3. The side letter in the log must be where the attacker really enters (bot attacking: game.log line
   `Print: entry points side <x> ...` from the Lua must show the same letter).
