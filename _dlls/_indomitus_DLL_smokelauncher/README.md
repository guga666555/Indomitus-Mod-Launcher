# GEM SmokeLauncher 0.1

Lets the engine's own vehicle smoke launcher (`{extender "smokescreen" ...}`, the smoke button on the vehicle panel)
work on crewless vehicles and on vehicles with no gun. Ammo use (itemTags) and cooldown stay vanilla.

## Rule

- A vehicle with the runtime tag or def prop `smoke_crewless` (ini `CrewlessWord`) needs no human aboard. With
  `RequireOperatable=1` it must be "operatable" instead (engine flag; crewless vehicles get it from
  `{auto_operatable 1}` in the mod's `{"crewless"}` block), so a dead walker cannot waste its grenades.
- A vehicle with `smoke_unarmed` (ini `UnarmedWord`) needs no weapon. A human must still be aboard unless it also
  has `smoke_crewless`.
- Every other vehicle: the engine's own check, untouched.
- Exact, case-sensitive word. Tags are read on every check, so script `{tags add/remove}` works at once.

## What vanilla asks for (1.068, game exe RVAs)

`Entity::eSmokeScreenExtender` vtable slot 9 = CanDeploy (game exe+0x127450, editor 0xCF6D0, server 0xCEC80):
1. a weapon: `eWeaponry` main weapon getter (exe+0x81B0C0) on entity+0xDD8 must return non-null -> fails for a
   vehicle with no gun;
2. a human aboard: the `ePlacer` (entity+0x568) list of seats held by humans (+0x10..+0x18, filled by
   `ePlacer::Include` only for actor + human occupants) must not be empty -> fails for a crewless vehicle;
3. ItemReady (exe+0x127070): an inventory item matching itemTags, and the cooldown over.

The panel button state, the button list and Deploy (slot 10: take one item, fire script event `deploy_smoke`,
start cooldown) all ask slot 9 through the vtable. The dll swaps slot 9 only.

The smoke itself is script: vanilla `tank-main.inc` `{"tank"}` block `{on "deploy_smoke" {if operatable {if work
"body" {call "smoke_screen"}}}}`, and the vehicle's `{"smoke <type>"}` block spawns the grenades.

## Settings (`gem_smokelauncher.ini`)

| Key | Default | Meaning |
|---|---|---|
| Enabled | 1 | 0 = do nothing |
| CrewlessWord | smoke_crewless | tag / prop: no human aboard needed (empty = off) |
| UnarmedWord | smoke_unarmed | tag / prop: no weapon needed (empty = off) |
| RequireOperatable | 1 | crewless vehicles must be operatable instead |
| Server | 1 | also patch the dedicated server exe |
| Log | 0 | 1 = log each change of an opted-in vehicle's smoke state (first 300 lines) |

Log: `gem_smokelauncher.log` (editor `gem_smokelauncher_editor.log`, server `gem_smokelauncher_server.log`) next
to the DLL. The first line says whether it installed and the offsets it read.

## Multiplayer

The button is read on the clicking player's machine; the deploy runs where the command executes. Every player and
the server need the DLL with the same ini.

## Build

`build.bat` (zig from `..\..\zig`, PATH or `python -m ziglang`); `build.bat payload` copies the dll + ini into `launcher\payload`. `build.bat test` runs the finders on the three
1.068 exes in the binaries\x64 folder given as 2nd argument (or GOH_BIN) (checked against the hand-read values) and the rule on fake objects.
