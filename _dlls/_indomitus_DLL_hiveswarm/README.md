# GEM HiveSwarm 0.6

Conquest: the "Hive Fleet Swarm" (HFS) research level of the user's campaign becomes a mission variable, so the
Tyranid ally swarm triggers (`dcg_tyr_hfs.inc`, mod side) know how many creatures they may field and which.
Dec 27-28 2026. Offline-tested; 0.2 **not yet run in game** (0.1 ran and refused to install, see below).

## What it does

- Reads the campaign research map once per conquest battle (attack and defence) and counts the unlocked HFS
  entries: `prog_hfs_1` .. `prog_hfs_4` (ini `Nodes`). `prog_hfs_1` is the branch's cost-0 root and counts as soon
  as it is in the tree (ini `FirstIsFree=1`; whether the engine marks a cost-0 tech unlocked by itself is not
  known), so a Tyranid campaign is level 1 at least; another army's tree has none of them and gets 0.
- Writes mission variables: `hfs_level` = 0..4, `hfs_cp` = the level's CP budget (ini `Cp`, 75/150/225/300).
  `Mode=count` (default): unlocked in a row from the first entry; `Mode=highest`: the highest unlocked one.
- Runs inside the men pool builder of the conquest battle set-up (game exe+0x437370 on 1.069), hooked at its
  **entry** with a 14-byte jump; the six moved instructions run again from a trampoline. GEM DefDoctrine hooks the
  *call* of that builder and reaches it through our entry, so both run whatever the load order. (0.1 hooked the
  second call of the call pair; in game it turned out not to lead to the builder: "NOT installed: the two pool
  builder calls do not reach the same function".) The builder runs in every conquest battle after the mission is
  loaded, about twice; the variables are written each time.
- Editor: not installed (no conquest). Server: installs the same way, log `gem_hiveswarm_server.log`.

## 0.6 - 0.6.3 (Dec 28 2026): binding, slots, co-op

A record is only a mission player once it is bound to a **scene player** (the map's slots, global list exe+0x14AD2C0..C8:
team Tag at +0xE8, slot index +0x148, number in its entity byte +0xDA8). Campaign slot 57 (exe+0x434760) binds the local
human to a random team-"a" slot and every non-"a" record to the next "b" slot; a second team-"a" record gets nothing, so
its units sat on a map-default slot (wrong scoreboard group, no shared vision). 0.6 wraps slot 57: after the engine, the
added record is bound (exe+0xD1F260) to the team-"a" scene player carrying its slot index, else the last free one.
A player's identity inside a team is (team Tag, slot index +0x248 / +0x148): `AddPlayers` exe+0xD2B6B0 gives records
0..n-1 per team (shuffled); the defender code leaves 0, so the added record takes the first index no team-mate uses (0.6.2).
Team/army are Tags (0x60 bytes, id at +0, text at +0x40), compared by id and copied with exe+0x565020 (0.5.2).
Co-op: every step is deterministic from the session data (same records, same slots, same pick), like the engine's own
defender; all machines run the same ini. The added record takes a slot index above every human's and is bound to the
matching scene slot, never a human's; with fewer free team-"a" scene slots than humans + 1 nothing is created (0.6.3).
`Owner=auto` = the first bot on the human's team (defence: Defender AI; attack: the added player).
Log: `before[]`/`player[]` records with team, slot, army; `scene[]` after the engine bind and at deploy; `bind:`.

## 0.5 (Dec 28 2026): the team-mate player, read from the exe

`eGame::Start` (exe+0xD24E20) calls vtable slot 54 "SetupPlayers". The two campaign classes
`Multiplayer::GamePlay::eCampaignCaptureTheFlag` / `...Def` override it (exe+0x434120):
`this->defender (+0x460) = CreateDefenderPlayer(this)` (exe+0x436F10), then `eGame::SetupDiplomacy(this)` (exe+0xD2B940).
`CreateDefenderPlayer` allocates a 0x268 player record: name = localized `mp/game/campaign_defender_name` ("Defender AI"),
team string +0x28 = "a"/"b" of the defending side, army string +0xE8 = that side's, bot byte +0x1E1 = 1, lowest free
player number in +4, pushed on the game's player vector (+0x160). `SetupDiplomacy` then allies every two players whose
team strings match and makes the rest enemies. So the Defender AI exists in **every** battle - in attack on the enemy's
team, in defence on yours.

HiveSwarm writes its own function into slot 54 of both vtables: defender as before, then, when no bot is on the human's
team yet (attack) and the human's army is in `PlayerArmies`, a second record from the same engine function, relabelled
in place (MSVC std::string inline buffers) with `PlayerName`, the human's team and the human's army. Slot 16 (exe+0x432E20,
bot purchase budget, computed for every bot but the defender) is wrapped so the new player gets none (`PlayerBudget=0`).
`Owner=auto`: at every builder call the first bot on the human's team (Defender AI in defence, ours in attack) goes to
`hfs_owner`. Player list logged at every battle. `build.bat test` checks all of it on the game and server exes (both found,
2 vtable slots each; the editor exe has none of it).

Record layout (from `eGame::AddPlayer` exe+0xD2AE30, lobby slot -> record): +0 lobby id, +4 number, +8 name, +0x28 team,
+0xE8 army, +0x148 doctrine, +0x1A8 (slot+0x1B0), +0x1B8.. colours, +0x1C8 dlc vector, +0x1E1 bot (= slot type 2),
+0x1E8 (slot+0x150). Lobby slot (DoctrineFix's cfg+0x730 entries): +0x08 type, +0x0C id, +0x10 name, +0x30 team,
+0x90 army, +0xF0 doctrine.

## 0.4 (Dec 28 2026): swarm owner

`Owner=<player number>` / `OwnerVar=hfs_owner`: written next to the level at every builder call; `dcg/hfs/arrive`
hands each fresh pack to player `hfs_owner$` (0/unset = player 2, the Krieg wave's allied slot). Player 2 is allied
by diplomacy but not on the human's team, so its units share no fog of war. A **team-mate** player (in defence the
engine's "Defender AI" garrison player) does. Fixed ini value for now; the attack/defence split and auto-detection
(first non-human player on the human's team) come once the 0.3 probe log shows the team field.

## 0.3 probe (Dec 28 2026): the match's players
`ProbePlayers=1`: at the first six builder calls of a session the log gets one block per existing player number
(0..17): the object, the number byte (+4), the bot byte (+0x1E1, as GEM UserControl reads it), every readable text
inside the object and the first 0x240 bytes as hex. Purpose: find the allied garrison player ("Defender AI") and
the team field, to hand the swarm to a player of the user's team (shared vision) instead of a fixed player 2.
Lookup = the engine's GetPlayerByNumber on the game singleton (UserControl's derivation). Log only.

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
