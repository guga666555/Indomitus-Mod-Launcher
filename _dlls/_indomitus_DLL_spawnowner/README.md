# GEM SpawnOwner 0.1.1

The extra word `owner` in a script's `{spawn}` call: what the spawned entity kills by contact counts as a kill of the unit that spawned it (kill credit, veterancy, stats, Kill Reward), not as "world crush". For Call to Arms: Gates of Hell 1.069 (game, editor, server).

    {spawn "melee_sm_chainsword" "spawn_melee_ctc" x owner {tags add "team1"}}

`owner` goes after the name / bone / axis and **before** the `{..}` block. Inside the block it does not work. Spawns without the word stay as they are.

**Without the dll** `owner` is a script error ("invalid parameter"), like every other word the engine does not know. Put the dll in the payload before the scripts use it.

## Who becomes the owner
- A unit's script (soldier, creature, vehicle): that unit.
- A weapon's script (flamers fire from the gun's own `{on fire}`): whoever holds the gun.
- An entity that has an owner itself and spawns with `owner`: the same owner is passed on. Without the word: nobody.
- Scenery, or anything that belongs to nobody: no owner, one log line.

No def changes are needed. Melee contactors already have an item slot (`contact_all.ext`, `dummy_checker`), and the owner is written there exactly like the thrower of a grenade. Entities without one (`40k_bullet_flamer*`) are remembered by the dll (the newest 4096).

## What changes in play
- **No friendly fire from owned contactors:** the engine gives no script health damage when the source is the victim's own or an allied player. Flamers that burn your own men today will stop doing so once they use `owner`.
- The attacker's own damage modifiers can apply, as with his bullets.
- The owner is read at the contact and kept on the victim ("who hit me last"), so damage given after a `{delay}` is credited too.

## Mod side (not done by this dll)
- **Melee, one macro:** `Spawn_Actor_With_Same_Tag` in `Indomitus_001 ... 40k_essentials\40k_team.inc`, 18 lines (team0-team17): `x {tags add "teamN"}` -> `x owner {tags add "teamN"}`. `Spawn_CTC` and `Spawn_1_CTC` go through it.
- **Hand flamers, one macro:** `flamer_shot` in `40k_weapon\40k_equipment.inc`, two `{spawn "%piece" "%bone" x` lines, plus the twin-nozzle `heavy_flamethrower` below it.
- **Vehicle flamers:** the `{spawn "40k_bullet_flamer_..."` lines in `40k_fx\40k_muzzle_defines.inc` and the `40k_vehicle` files.

## Settings (`gem_spawnowner.ini`)
| key | default | meaning |
|---|---|---|
| Enabled | 1 | install the hooks (0 = `owner` is a script error again) |
| Log | 40 | owned spawns written to `gem_spawnowner.log` per run |

## Engine (rva game / editor / server 1.069, all found at run time)
- `Interaction::eAction_Spawn` vtable (RTTI): slot 5 Read 0x766AC0 / 0x5DBE10 / 0x579E00, slot 1 Execute 0x765FB0 / 0x5DB240 / 0x5792F0, slot 0 destructor 0x767070 / 0x5DC3A0 / 0x57A3B0. All three slots are wrapped.
- In Read: the word reader call (0x766B89 / 0x5DBEBD / 0x579EC9) and the script error call (0x766FCB / 0x5DC30D / 0x57A30B).
- In Execute: the entity create call (0x766738 / 0x5DBA2C / 0x579A78). Forcefield hooks the create function itself, further down; both work together.
- Damage source lookup 0xA741F0 / 0x8F45E0 / 0x885260: entry hook. The contact event calls it for the toucher.
- If any of these is not found exactly once, nothing is installed and the log says which one.

## Multiplayer
The host decides damage. Every player and the host server need the dll, because all of them read the scripts.

## Build and test
`build.bat`, or `build.bat payload` to copy into `launcher\payload`. The offline test (`tests\so_test.h`) is for Linux: `gcc -no-pie -O1 -w -DSO_TEST src/gem_spawnowner.c -o so_test && ./so_test call_to_arms.exe 0` (editor 1, server 2). It runs the exe's real word loop and source lookup through the hooks.

Launcher rows still to add:
- `_dlls\_all_dlls_shotcurt\build_all_dlls.bat`: `call :build _indomitus_DLL_spawnowner          build.bat           dist         gem_spawnowner`
- `launcher\res\features.txt`: a `[gem_spawnowner]` card (group `Infantry and melee`).
- `README.md`: a row in the dll table.

## Versions
- **0.1.1** (Dec 30 2026, bug found by Alex): the list of `owner` spawns stopped at 12,288. Macros write each melee hit out for every team and attack group, so his scripts have at least 23,868, and everything past the limit still counted as "world crush". The list now grows as needed, and a spawn leaves it when the engine unloads its script. The log's first `owned:` line is preceded by the number of `owner` spawns loaded.
- 0.1.0: first version.

## Status
Offline test ALL OK on the three 1.069 exes, with 23,868 and 200,000 `owner` spawns read through the engine's own word loop. 0.1.1 has not been run in game.
