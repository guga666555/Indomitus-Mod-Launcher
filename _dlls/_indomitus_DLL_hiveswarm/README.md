# GEM HiveSwarm 0.2

Conquest: the "Hive Fleet Swarm" (HFS) research level of the user's campaign becomes a mission variable, so the
Tyranid ally swarm triggers (`dcg_tyr_hfs.inc`, mod side) know how many creatures they may field and which.
Dec 27-28 2026. Offline-tested; 0.2 **not yet run in game** (0.1 ran and refused to install, see below).

## What it does

- Reads the campaign research map once per conquest battle (attack and defence) and counts the unlocked HFS
  entries: `prog_hfs_1` .. `prog_hfs_4` (ini `Nodes`). `prog_hfs_1` is the branch's cost-0 root and counts as soon
  as it is in the tree (ini `FirstIsFree=1`; whether the engine marks a cost-0 tech unlocked by itself is not
  known), so a Tyranid campaign is level 1 at least; another army's tree has none of them and gets 0.
- Writes mission variables: `hfs_level` = 0..4, `hfs_cp` = the level's CP budget (ini `Cp`, 25/50/75/100).
  `Mode=count` (default): unlocked in a row from the first entry; `Mode=highest`: the highest unlocked one.
- Runs inside the men pool builder of the conquest battle set-up (game exe+0x437370 on 1.069), hooked at its
  **entry** with a 14-byte jump; the six moved instructions run again from a trampoline. GEM DefDoctrine hooks the
  *call* of that builder and reaches it through our entry, so both run whatever the load order. (0.1 hooked the
  second call of the call pair; in game it turned out not to lead to the builder: "NOT installed: the two pool
  builder calls do not reach the same function".) The builder runs in every conquest battle after the mission is
  loaded, about twice; the variables are written each time.
- Editor: not installed (no conquest). Server: installs the same way, log `gem_hiveswarm_server.log`.

## Engine (1.069, found by byte signature; the signatures are DefDoctrine 0.5's)

- men pool builder `(game, out std::map*, army tag name*)`, called twice in a row from the deploy function
- mission vars: `int GetVar(this, std::string*)` game exe+0x543520, `void SetVar(this, name, int)` +0x5435A0
- research singleton getter game exe+0xE4020 (server exe+0x28E700): +0x10 map head; node +0x20 name,
  +0x41 unlocked, +0x50 cost, +0x60 requirements
- Nothing is patched unless every signature is unique and both calls reach the same builder.

## Mod side (not in this folder)

- `unit_research_tyr.set`: entries `prog_hfs_1` (cost 0, the root) .. `prog_hfs_4`, chained (written Dec 27, Indomitus_002).
- `dcg_vars.inc` (Alex): `hfs_level`, `hfs_cp`.
- `dcg_tyr_hfs.inc` (Indomitus_002) + `(include "dcg_tyr_hfs.inc")` in `dcg_script.inc` (Alex): the swarm
  triggers, `switch/case` on `cmp_i hfs_level$`; 0 = do nothing.

## Files

- `src\gem_hiveswarm.c`, `src\gem_hiveswarm.ini`
- `build.bat` -> `dist\gem_hiveswarm.dll` + ini; `build.bat payload` also copies into `launcher\payload`;
  `build.bat test <binaries\x64>` -> `dist\hs_test.exe`: the level rule on a fake research map, the finder and
  the call-site patch on the game and server exes (mapped from the file, no LoadLibrary), "nothing found" on
  the editor exe; output `dist\test.txt`
- `test\run_offline_check.sh` the same on Linux (gcc, `test\winstub.h` stands in for `<windows.h>`)
- `test_expected.txt` the expected test output

## Log

`gem_hiveswarm.log` next to the dll: the install line (both call sites, GetVar / SetVar, the research getter,
the levels), then one line per battle: `research entries read: N | prog_hfs_1 unlocked, prog_hfs_2 locked, ...
-> level L (cp C) -> hfs_level=L hfs_cp=C (read back L)`. `entries read: 0` on a hosted game means the server
process does not hold the user's research (DefDoctrine's open question): level 0 there.

## Open

- Not run in game: first test = one Tyranid conquest battle, then one with another army (level 0), then a
  hosted one (the server log).
- Whether a mission variable must be declared in `dcg_vars.inc` for `cmp_i` to see a value the dll set: the
  dll writes through the engine's SetVar either way; declare it, as `def_doctrine_id` is.
