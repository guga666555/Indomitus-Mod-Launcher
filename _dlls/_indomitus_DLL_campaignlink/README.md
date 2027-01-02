# GEM CampaignLink 0.42-g1

0.42-g1 (Jan 1 2027, Guga, on top of 0.42): the switched-on mods are read from **both places the game keeps its profiles in**, `Documents\my games\gates of hell` and `%LocalAppData%\digitalmindsoft\gates of hell`; the newest `options.set` counts, as in the launcher. 0.42 looked only in the second, so on a PC of the first kind no mod counted as switched on and the order was by folder name. New log line `mods switched on: N (<file>)`. The dll now imports ADVAPI32 (the Documents folder comes from the registry). 1 new offline test. **Not run in game.**

0.42 (Dec 30 2026, Alex, on top of 0.41-g1): **the map's force numbers as a mod file.** After how many played battles a regiment can be shown with tanks, artillery, anti-air, mechanised squads or air assault comes from the mod, `resource\set\dynamic_campaign\map_forces.set`:

    {map_forces
        {regiment "cad"
            {tanks 11} {artillery 6} {anti_air 7} {mechanised 4} {air_assault 14}
        }
        {regiment "dk"
            {tanks 11} {artillery 6} {anti_air 7} {mechanised 6} {air_assault never}
        }
    }

- Regiments `bp`, `dg`, `cad`, `ely`, `dk`, `sl`; a number = battles played, `never` = not shown. It replaces the ini's `TanksFromGame` / `ArtilleryFromGame` / `AntiAirFromGame` / `MechanisedFromGame` / `AirAssaultFromGame` rows for what it names; what it does not name, and a mod without the file, keeps the ini's numbers.
- Read once at the start of the game, from the disk like `stc_pool.set` (a loose file, not one in a pak). `[Garrison] ModForces=1` (0 = ini only).
- **When several installed mods have the file, the mod switched on in the game wins** (`{mods}` in the profile's `options.set`), for `stc_pool.set` too. Without that list the order is by folder name, as before.
- Log: `map forces: ...` lists the numbers in use, the files read and how many lines were not read.
- `mod_side\resource\set\dynamic_campaign\map_forces.set` = the numbers for the next mod version, with a syntax guide.
- Offline tests ALL OK (3 new). **Not run in game.**

0.41-g1 (Dec 30 2026, Gustavo, on top of Alex's 0.41): **STC pools as a mod file.** A mod holds the relic pools of every faction in ONE file, `resource\set\dynamic_campaign\stc_pool.set` (also under `resource\40k_set\`), next to its `unit_research_<army>.set`:

    {stc_pool
        {faction "ig"
            {"sentinel_custom" 100}                ; {"<units_<army>.set entry>" <chance>}: the faction's own pool
            {doctrine "cad"                        ; a regiment's pool, used once rows under prog_*_cad_doctrine are researched
                {"sentinel_custom"     1}
                {"wyvern"            1.5 from 2}   ; optional: only from 2 played games on
            }
        }
        {faction "tyr"
            {"lev_carnifex_oldoneye" 100}
        }
    }

- `{faction "<army>"}`: the army id of the save (`ig`, `tg`, `sm`, `tyr`, `ork` ...). The group **replaces** the ini's `Pool_<army>`, each `{doctrine "<tag>"}` group inside it its `Pool_<tag>`; an army with neither has no STC worlds, and a group without a valid line switches that army's STCs off. Unit lines outside a faction group are not read (counted in the log).
- `chance` = the entry's weight among the pool's open entries (75 and 25: three draws in four, one in four; decimals with a dot). The Guard regiments' newest-first table is used for ini pools only. Lines without a name, without a chance or with chance 0 are skipped (counted in the log).
- Read once at the start of the game, from the disk (the engine never loads the file): `<library>\steamapps\workshop\content\400750\<id>` first, then `<game>\mods\<mod>` by folder name, `set` before `40k_set`; the last mod that names a faction wins it (indomitus_002 over indomitus_001, a local mod over a Workshop one), a faction it does not name keeps the earlier mod's. Every installed mod folder is read, enabled or not. Folder names the game does not take as a mod (`- bckp`) and `stc_pool.set.bak` are not read.
- A change needs a restart of the game, not a launcher build. Co-op: the host's campaign decides, as before.
- `[Relics] ModPools=1` (0 = ini pools only). Up to 32 entries per pool (was 16), 16 pools. Log: `relics: pools: ig 1 (mod) ... tyr 1 (mod)` and `relics: mod pools ...: 1 file(s): ig 1 + doctrines cad 9 dk 9 ely 8 sl 8; tg 1 + doctrines bp 9 dg 9; sm 5; tyr 1 <- indomitus_002`.
- `mod_side\resource\set\dynamic_campaign\stc_pool.set` = the ini's pools as that file, plus the Tyranids (regiment chances = the newest-first table as fixed weights: exact with every entry open, close before). The ten `stc_pool_<tag>.set` beside it are stubs of the evening's first two versions and are not read: delete them.
- Offline tests ALL OK (5 new, under Wine). **Not run in game.**

0.41 (Dec 28 2026). An attacked world becomes known when its battle ends, no longer when it starts. Starting and then restarting or leaving a mission scouted the world for free. Worlds already known in a campaign stay known. No new INI settings. Offline tests passed. **Not run in game.**

0.40 (Dec 27 2026). Starting worlds and both headquarters are excluded from the relic roll. Each enemy world handed over after a cutoff grants its STC once. Cutoffs still pay no resources, caches or scouts. Existing holdings are not scanned for missed rewards. No new INI settings. Offline tests passed. Live Conquest and co-op are untested.

0.39 (Dec 25 2026): the result screen names what the battle won: supply cache, ammo cache or relic (STC). It fills the text `cl_battle_prize` of the mod's `views\GameResult.xml` (keys `gem_cl_won_cache`, `gem_cl_won_ammo`, `gem_cl_won_relic`); without that text field nothing is shown. No new ini keys. Offline tests ALL OK, **not run in game**.

0.36 to 0.38 (Dec 24 2026), `[Conditions]`. Offline tests ALL OK, **not run in game**.
- 0.36: the supply cache pays `CacheMP=300` at the start, rising in steps of 50 to `CacheMPLate=1000` at `CacheLateGame=20` played games.
- 0.37: ammo cache (`cl_cond` 4): pays AP once on the first win. `AmmoChance=10` % of the worlds, drawn above `Chance`: only worlds without a condition get one, a running campaign keeps its conditions. Text key `gem_cl_cond_ammo` (built-in English without it), picture `badge/cond_ammo` (the supply cache's without it).
- 0.38: `AmmoAP=1500`, `AmmoAPMid=2000` at half of `CacheLateGame`, `AmmoAPLate=3000`. `[Relics] Chance` 20 -> 15: a running campaign loses some relic worlds not taken yet.


0.35 (Dec 22 2026): conquest edge cases, found by a code review after a player got the same relic (STC) squad twice. Offline tests ALL OK (351 checks), **not run in game**.
- Relics: the free squad came a second time when the game was restarted or the save loaded again before the next battle. The record of a squad now notes the squad count and the resources from just before it was given (`relic=` line, three more fields), and a squad is given again only when the loaded save is from before that moment. Selling it after a reload gives no second one either.
- Store files (`garrisons\`): two campaigns with the same name and armies wiped each other's file; the second one now gets `<name>_<fid>_<key>.txt`. A file that another program holds open is not written over. An older dll reads this store, except those second files: do not go back below 0.35 with two campaigns of the same name.
- Older saves: warp storms and warned invasions of the last 8 turns are kept, so opening an older save does not lose the newest one's; a stored invasion whose worlds have changed owner is drawn again.
- An airfield battle won, reloaded and lost gives its scout back.
- Co-op: the host server's copy reads the game's store and never writes it. No log of a co-op conquest battle exists yet.
- Russian / Ukrainian: long unit names on the relic line of the map were cut (80 -> 160 bytes).
- Known: with a Windows user name outside the system code page the dll cannot open its ini, log and store (`GetModuleFileNameA` / `CreateFileA`), like most payload dlls.
- No new ini keys.

0.18 (Dec 10 2026, Alex: "can we show where that asset is parked so players can capture the node its on to destroy it"): asset bases. The map marks the world an enemy support asset sits on this turn: `sector\nato\a_air_base.png` / `a_offmap_base.png` (filled diamond) in the world's `_a` / `_r` slots, scouted or not (`[Garrison] AssetBases` 1 always, 2 scouted worlds only, 0 never); a scouted world that is only in reach keeps `a_air` / `a_offmap`. Hints `gem_cl_tip_air_base` / `gem_cl_tip_arty_base` ("AIR ASSETS based on this world: capture it to destroy them"), bottom line and popup `gem_cl_sup_air_base` / `gem_cl_sup_arty_base`. `[Garrison] AssetCapture=1`: an asset is destroyed for the rest of the campaign when the world it sits on becomes the user's: a won attack on it, or the engine's hand-over of a cut off world after the battle. `sup_pre` notes at the battle's end where the live assets sit (owners as the battle began), `sup_reap` (after the engine's finish function, and in the availability hook at the next played-games count) destroys those whose world is now the user's. Store line `dead=<games>=<kind>=<asset>` (kind 0 air, 1 artillery; asset = its index in the walk), counted only at a later played-games count: an older save has the asset back, and the next battle fought from it drops the later records. The bottom line reads "Enemy AIR ASSETS destroyed: n" / "Enemy FIRES destroyed: n" (`gem_cl_kill_air` / `gem_cl_kill_arty`) for the turn after the battle. Assets still roam (SupportMove) and are not replaced. New battle vars `cl_sup_air_base` / `cl_sup_arty_base` (assets based on the fought world; nothing reads them yet). Amended Dec 11 2026 (Alex's rulings, still 0.18): `AssetBases` default is now 2 (scouted worlds only) on a turn the user attacks; on a turn the user defends the map marks the bases of the assets in reach of the attacked world, scouted or not (`AssetBasesDefence` 1; 2 scouted worlds only, 0 never), and nothing else on enemy worlds. Offline tests ALL OK on the 1.069 game and server exes; **not run in game**. 0.17 source, dll, ini, build.bat and readme: `old\0.17\`. `GetVar("@cl:ver")` = 180. Launcher: `launcher\make_launcher_cl18.py tree` (tree only, no Desktop test exe), then `gem_unithistory\launcher\make_invictus.py build`.

0.17 (Dec 10 2026): air assault. Primary 4 = air assault (bot Lua `air_assault_force`: squads landed by Valkyrie), secondary 5 = air assault support (`air_assault_support_force`), 6 = light vehicles (`light_vehicle_support_force`): fourth weight in `[Garrison] Primary` / `Primary_<id>`, sixth and seventh in `Secondary` / `Secondary_<id>` (drawn by draws of their own, so a running campaign keeps its other garrisons); Elysians `Primary_4=0,0,0,1`, `Secondary_4=6,0,0,1,0,0,1` (always air assault, rare artillery or light vehicles, never mechanised); Blood Pact, Moebian 6th, Cadians `3,1,0,1,1,1`; unlock key `AirAssaultFromGame` (+ `_<id>`); symbols `p_airaslt_<r|g>_<1-3>`, `s_airaslt_<r|g>`, `s_lveh_<r|g>`; names "Air Assault Company / Battalion / Regiment", "with Air Assault Support", "with Light Vehicle Support". Lua without it (0.16 dll): ids 4 / 5 / 6 never arrive, Elysians are drawn infantry / armoured / mechanised by the map and fight as that.

0.16 (Dec 10 2026): a third primary force, mechanised (id 3; bot Lua `mechanized_force`): third weight in `[Garrison] Primary` / `Primary_<id>` (default `2,2,1`, Elysians `4,2,1`, Steel Legion `1,1,2`), unlock key `MechanisedFromGame` (+ `_<id>`), symbol `sector\nato\p_mech_<r|g>_<1-3>.png`, names "Mechanised Company / Battalion / Regiment". Infantry / armoured draws are unchanged, so a running campaign keeps its other garrisons. Offline tests: see dist\test.txt; not run in game.

0.15 (Dec 10 2026): a garrison or an attacking force names only what the regiment can buy by the played games (`[Garrison] UnlockGate=1`, `TanksFromGame`, `ArtilleryFromGame`, `AntiAirFromGame` with `_<doctrine id>` rows: copied from the conquest rosters' min_stage, keep them in step); up to 32 sky pictures per slot. Offline tests ALL OK; not run in game.

0.14 (Dec 9 2026): the enemy's attacking force, `[Garrison] AttackForce=1`. When the user defends, the attack is a force like a garrison (regiment, primary, secondary; from the campaign key and the played-games count; strength = the point's risk): battle vars `cl_atk`, `cl_atk_doctrine`, `cl_atk_primary`, `cl_atk_secondary`, `cl_atk_strength` (the bot Lua fights with it), and the map shows it on the attacked world (symbols, hint, popup rows, bottom line). Offline tests ALL OK; not run in game.

0.13 (Dec 9 2026): alerts on the map, `[Garrison] MapAlerts=1`. When the user defends: the headline rows `cl_headline` / `cl_headline2`, the warning `gs<points>_<point>_e` and the ring `_f` on the attacked world, the lane glows `gl<points>_<a>__<b>` from the enemy's worlds to it; the stormed world's `_v` carries the storm warning. Offline tests ALL OK; not run in game.

0.12 (Dec 9 2026): nothing is rolled again at a campaign load. `FixedRewards=1`: what a world pays is worked out from the campaign and the world (the engine rolls `rng % 5` at every load); `RewardWeights` = shares of airfield, ammodepot, bonus, factory, research. `FixedDefence=1`: the world the enemy attacks in a turn is worked out from the campaign and the turn. `MapSky=1` (`[Garrison]`): every campaign has its own sky on the map (a backdrop `sector/sky/bg_<n>` and one picture per cloud slot `sector/sky/neb_<slot>_<n>_<size>`, set on the layout's `banner` / `sky_neb_<slot>_<size>` pictures). Offline tests ALL OK; not run in game.

0.11 (Dec 9 2026): the garrison reads "Moebian 6th: Infantry Battalion with Artillery Support" in the primary symbol's hint, the bottom info line and the popup ("Forces: Infantry Battalion with Artillery Support"): the unit by the size mark over the symbol (I company, II battalion, III regiment = strength 1, 2, 3; text keys `gem_cl_unit_<primary>_<strength>`), the secondary force as its support (`gem_cl_with_<secondary>`); `gem_cl_str_*` gone. Offline tests ALL OK; not run in game.

0.10 (Dec 8 2026 night): the map popup labels its rows ("Garrison: ...", "Forces: ...", text keys `gem_cl_lbl_gar` / `gem_cl_lbl_force`); the support warnings carry the asset in capitals. Offline tests ALL OK; not run in game.

0.9 (Dec 8 2026 late evening, Alex: "if enemy has air support or artillery assets available for that battle it should
read like Warning: Enemy Air Assets operating in this AO or Warning: Enemy Fires active in this AO"): the hints of the
two support symbols read so (`gem_cl_tip_air`, `gem_cl_tip_arty`), and a hover layout with a StaticText
`garrison_support2` gets one warning per row (`garrison_support`, `garrison_support2`), nothing when the world has
neither asset. No new ini key. Offline-tested on the 1.069 game and server exes, **not run in game**. 0.8 source, dll,
ini, build.bat and this readme as it was: `old\0.8\`. `GetVar("@cl:ver")` = 90.

- 0.9 test launcher: `Desktop\Invictus TEST (CampaignLink 0.9 map warnings).exe` (payload about ef67d16b; builder
  `launcher\make_launcher_cl09.py check | build`, then `gem_unithistory\launcher\make_cl_uh.py 09 build`).

0.8 (Dec 8 2026 evening, Alex: "make the popup appear off to the right ... increase font size of the planet name and
enemy present and put them in that text box under risk", "the green circle nato symbols i want to see a tooltip when
i hover over it", "move the planet type ... directly under the planet") adds, all on the campaign map:
- **the hover popup beside its world** (`[Garrison] MapPopup=1`): the dll moves each hover panel to the place the
  layout's hidden marker `gs<points>_<point>_h` names; with a hover layout that has a `garrison_force` text the
  regiment and its forces go on two lines;
- **hints** (`MapHints=1`) on the four garrison symbols and the reward badge, through the layout's hit areas
  `gs<points>_<point>_tp|ts|ta|tr|tb`;
- **the reward badge slot** `gs<points>_<point>_b` under the world's name (the planet pictures no longer carry it).
Text keys `gem_cl_tip_*`, `gem_cl_str_1..3`, `gem_cl_rw_*` (English built in). Offline-tested on the 1.069 game and
server exes, **not run in game**. Without the map layouts of Dec 8 2026 evening (no `_h` / `_t*` / `_b` slots) 0.8
behaves as 0.7. 0.7 source, dll, ini, build.bat and this readme as it was: `old\0.7\`. `GetVar("@cl:ver")` = 80.

- 0.8 test launcher: `Desktop\Invictus TEST (CampaignLink 0.8 map popup and hints).exe` (payload about cf0df706;
  builder `launcher\make_launcher_cl08.py check | build`, then `gem_unithistory\launcher\make_cl_uh.py 08 build`).

0.6 (Dec 8 2026, Alex: "more of galaxy map as opposed to a left to right progression ... fighting over a star cluster ...
If you leap frog and capture a node that cuts off connections to friendlies it gets captured for no resource gain")
adds the **warp lanes** (`[Lanes]`: the campaign's links are made exactly a list) and the **cut off report**
(section "Star cluster"). It also fixes the duration offset (0.2 - 0.5 read the resources preset as the duration:
`[Links]` keys were looked up by the wrong number; `cl_difficulty` held the duration). Offline-tested on the 1.069
game and server exes (190 checks + the shipped ini's lists), **not run in game**. 0.5 source, dll and ini: `old\0.5\`.

- 0.6 test launcher: `Desktop\Invictus TEST (CampaignLink 0.6 star cluster).exe` (payload about 43cca36c = the 0.5 test
  tree with this dll / ini swapped; builder `launcher\make_launcher_cl06.py check | build`). The 0.5 test exe and the
  first 0.6 build (other lane lists, Very Long 32 points) are in `launcher\superseded\`. `GetVar("@cl:ver")` = 60.

0.5 (Dec 8 2026, Alex: "lets double the size ... put actual enemy garrison symbols on the map using the NATO symbols")
adds the **map layout by game window** and the **garrison symbols** (section "Bigger map and garrison symbols").
Offline-tested on the 1.069 game and server exes, **not run in game**. 0.4 source, dll, ini and readme: `old\0.4\`.
0.4's map screen and scouting were seen working in game Dec 8 2026 (payload b60c7f94); no battle has been finished yet.

- 0.5 test launcher (superseded): payload about 3af5e7a0 = the 0.4 test tree with the 0.5 dll / ini swapped; builder
  `launcher\make_launcher_cl05.py check | build`. `GetVar("@cl:ver")` = 50.

Conquest: the campaign screen (research, resources, map point) and the battle can read and change each other.
0.1 built Dec 4 2026 (Alex: "yes do it"); battle start half seen working in game Dec 5 2026, battle end half not reached yet.
0.2 (Dec 7 2026, Alex: "Build free map") adds the **free campaign map** (section below); its attack side was seen
working on the map screen Dec 7 2026. 0.1 source, dll and readme: `old\0.1\`.
0.3 (Dec 8 2026, Alex: "build garrisons next") adds **garrisons** (section below); never run. 0.2 source, dll and ini: `old\0.2\`.
0.4 (Dec 8 2026) adds **airfield scouts** and **roaming support assets** and names regiment 2 "Moebian 6th".
Offline-tested on the 1.069 game and server exes, **not run in game**. 0.3 source, dll and ini: `old\0.3\`.

- 0.4 test launcher: `Desktop\Invictus TEST (CampaignLink 0.4 garrisons).exe` (payload about b60c7f94 = the definitive
  tree with this dll / ini and GEM DefDoctrine 0.5 swapped; builder `launcher\make_launcher_cl04.py check | build`).
  The 0.3 test exe is in `launcher\superseded\`.
- 0.2 test launcher: `Desktop\Invictus (CampaignLink 0.2 free map, Teleport 0.2.18, Melee 0.1.34).exe` (payload 75f169fd =
  11fd6f40 with this dll and ini swapped; builder `launcher\make_launcher_cl02.py check | build`)
- `GetVar("@cl:ver")` = 20 from 0.2 on, 30 from 0.3 on, 40 from 0.4 on.

- dll + ini: `dist\gem_campaignlink.dll`, `dist\gem_campaignlink.ini` (source `src\`)
- build: `build.bat`; offline tests: `build.bat test "<binaries\x64>"` (output `dist\test.txt`, must end in ALL OK + two OK lines + the editor line)
- test launcher: `Desktop\Indomitus TEST CampaignLink 0.1 + DefDoctrine 0.4 + Melee 0.1.30 (1.0.6 payload).exe`
  (payload f46b7d52 = a30230b3 + this dll and ini; builder `launcher\make_launcher.py`)
- log: `gem_campaignlink.log` (game) / `gem_campaignlink_server.log` (host server) in the payload folder
- MP conquest: the host server needs it (the mission script and the Lua run there); a client's copy does nothing useful.
- Without the dll every `cl_*` var reads 0 and no request is applied: content built on it must do nothing at 0.

## Campaign -> battle (mission vars written at battle start)

All are plain mission vars: triggers read them with a `var` condition, the bot Lua with `BotApi.Scene:GetVar`.
They are written at the FIRST `GetVar` the bot Lua makes in the battle (the conquest Lua reads `def_doctrine_id`
in `RollDoctrine` at game start), so a trigger must wait for `cl_ready` = 1.

| var | value |
|---|---|
| `cl_ready` | 1 once everything below is written (written last) |
| `cl_has_<entry>` | 1 = the user has unlocked that research entry (entry name as in the research set, e.g. `cl_has_prog_hq_dk_doctrine`); locked entries have no var (read 0) |
| `cl_research` | number of unlocked entries |
| `cl_mp` `cl_sp` `cl_ap` `cl_rp` | the campaign resources, rounded |
| `cl_games` `cl_wins` | battles played / won before this one |
| `cl_user_attacks` | 1 = the user attacks, 0 = he defends |
| `cl_difficulty` | the campaign difficulty number |
| `cl_risk` | 0 none, 1 low, 2 standard, 3 high |
| `cl_reward` | 0 none, 1 airfield, 2 ammodepot, 3 bonus, 4 factory, 5 research |
| `cl_point_col` `cl_point_row` | the map point fought over (`point_<col>_<row>`); `hq_a` = 0 / 0, `hq_b` = 99 / 0 |
| `cl_points_user` `cl_points_total` | map points the user holds / all map points |

ini `Export=` limits which entries get a `cl_has_*` var (comma list, `*` wildcard; default all).

## Battle -> campaign (requests read at battle end)

A trigger or the Lua sets one of these mission vars to 1 (resources: to the amount) at any time in the battle.
When the engine finishes the battle (win or loss, not a quit), the dll applies them and sets them back to 0.

| var | effect |
|---|---|
| `cl_unlock_<entry>` | the research entry is unlocked (free, no cost) |
| `cl_lock_<entry>` | the entry is locked again |
| `cl_win_unlock_<entry>` / `cl_win_lock_<entry>` | only if the user won |
| `cl_lose_unlock_<entry>` / `cl_lose_lock_<entry>` | only if the user lost |
| `cl_add_mp` / `_sp` / `_ap` / `_rp` | that amount is added to the resource (negative takes; never below 0) |
| `cl_win_add_*` / `cl_lose_add_*` | only on a win / a loss |

Lock and unlock asked for the same entry = locked. An entry name that is not in the research set is ignored.
Locking does not refund and does not lock the entries that required it.

## Lua

`BotApi.Scene:GetVar("@cl:ver")` = 10 with this dll, 0 without. `"@cl:has:<entry>"` = 1 / 0 straight from the
research (no var needed). `"@cl:sync"` writes the vars again and returns the number of unlocked entries.

## Example (mission trigger, not in the mod)

In a trigger a mission var is written with a `$` behind its name (`{var "bot_wave_march$"}`); the Lua and the dll
use the bare name.

"The user holds the bunker until minute 20 -> he gets the entry `prog_stc_cache` if he wins": a trigger with the
mission's own conditions and the action

    {"set_i" {var "cl_win_unlock_prog_stc_cache$"} {op "="} {value 1}}

"The enemy brings flamers when the user has researched camo cloaks": the terms

    {"1.cmp_i" {var "cl_ready$"} {op "=="} {value 1}}
    {"2.cmp_i" {var "cl_has_<entry>$"} {op "=="} {value 1}}

Declare every `cl_*` var a trigger names in `map\multi\dcg_vars.inc` (`{"cl_ready"}`): the dll's SetVar creates a
missing var, but whether a trigger can bind to a var that does not exist yet at mission load is not known.
New triggers of the mod go in `map\multi\dcg_indomitus.inc`.

## Free campaign map (0.2)

What the game does without it (read from exe+0xFA560, the only writer of a point's "can be fought over" byte):
- The user attacks: an enemy point can be attacked when one of its neighbours is the user's AND its column is at most
  one past the lowest column that still holds an enemy point. The enemy headquarters: only when no enemy point is left
  in a lower column.
- The user defends: his points with an enemy neighbour, but only in his two front columns (his headquarters: only when
  he holds nothing else in front of it); the engine keeps ONE of them at random.
- Before either: a point with no chain of own points back to its headquarters changes sides (both ways).

What the dll changes (it runs the game's function first, then widens the result; it never takes a point away that the
game allowed, except for the one-point pick on defence):

| ini key | default | effect |
|---|---|---|
| `FreeMap` | 1 | the user may attack every enemy point next to one of his points, whatever its column |
| `AttackDepth` | 0 | columns past the lowest enemy column a point may lie; 0 = no limit, 1 = the game's rule |
| `AIFree` | 1 | the enemy's attack is drawn from every user point next to an enemy point (drawn with the session's own RNG, and only when that set differs from the game's) |
| `DefendDepth` | 0 | columns behind the user's front column; 0 = no limit, 1 = the game's rule |
| `FreeHQ` | 0 | 1 = a headquarters is attacked like any other point. 0 = the game's rule, but the enemy headquarters is opened when nothing else at all can be attacked |
| `Links` | 1 | 0 = the `[Links]` section is ignored |

`[Links]`: one key per campaign duration (`short`, `normal`, `long`, `verylong`, `unlimited` = duration number 0-4,
session+0x218, written by exe+0xF85F0 before the generator runs; 0.2 - 0.5 read +0x21C, the resources preset: fixed
in 0.6), value = pairs `point_1_1-point_3_1, point_2_1-point_4_2`.
A missing link is added to both points' saved neighbour names when a campaign is loaded or started, then the game's
link function runs again; the link is saved with the campaign. Without a lane list in use it is never taken out; with
one (0.6) a pair removed from the ini is removed from the campaign at its next load. A pair naming a point the campaign
does not have is skipped (each campaign keeps a random part of every column). The map screen draws no line between two
points of the same column.

Log (`gem_campaignlink.log`): `free map: installed | ...` at start, then one `map: the user attacks | N points |
engine: X can be attacked | free map: +Y (names)` or `map: the user defends | ...` line per campaign map load, and
`map: link added A - B` per new link. If the signatures are not found: `free map: NOT installed: <why>` and the rest of
the dll works as 0.1.

Without the dll (or `FreeMap=0`, `AIFree=0`, no links): the game's own map rules. A campaign played with the free map
loads without it, but points that only the free map made reachable can then not be attacked until the front catches up;
links added from `[Links]` stay in the save and work without the dll one column deep.
MP conquest: every machine that shows the campaign map and the host server need the same dll and ini.

Not done: links from a file inside the mod (the ini is in the launcher payload), same-column link lines, the AI
choosing its target by anything but chance.

First test: load `MAPTEST 1 Attack` with the 0.2 launcher. `point_4_1` (column 4, linked to the user's `point_1_1`)
must now show a reward icon and risk skulls and take a click; with 0.1 it was a plain dot. Log: `free map: +1 (point_4_1)`.

## Garrisons (0.3), airfield scouts and support assets (0.4)

Every enemy map point holds a fixed garrison. The user can scout it between battles; what the map shows is what fights.

A garrison = four numbers, drawn from a hash of the campaign (its name, both armies, every point's name and map) and
the point's name. Nothing of it is saved: the same campaign gives the same garrisons at every load, and a point the
enemy takes back has its old garrison again.

| part | values | where it goes |
|---|---|---|
| doctrine | a `DOCTRINE_IDS` id of indomitus.lua (1 bp = Blood Pact, 2 dg = Moebian 6th, 3 cad, 4 ely, 5 krieg, 6 steel); 0 = the army has no `army_<name>` line | the bot's regiment; the men GEM DefDoctrine 0.5 places |
| primary | 1 infantry, 2 armoured | `ConquestState.primaryForce` |
| secondary | 0 none, 1 armoured, 2 anti-tank, 3 artillery, 4 anti-air | `ConquestState.secondaryForce` |
| strength | 1 light, 2 standard, 3 heavy | the point's risk (strength - 1): the skulls, `BotApi.Conquest.Risk`, the engine's win gain |

Mission vars at battle start, only when the user attacks (all 0 on a defence, with `Garrisons=0`, without the dll):
`cl_gar` (1 = the others are valid), `cl_gar_doctrine`, `cl_gar_primary`, `cl_gar_secondary`, `cl_gar_strength`,
`cl_gar_scouted` (1 = the user had scouted the point before this battle).

Export for other dlls: `int cl_garrison_doctrine(const uint8_t *session)` (NULL = the current session; 0 = no garrison).

Scouting: `ScoutsPerTurn` scouts between two battles (a turn = the save's played games count). The Scout button
reveals the selected attackable point. A point the user attacks is known from then on. Scouted names and the scouts
used this turn are the only stored data, in `<launcher data folder>\garrisons\<campaign name>_<8 hex>.txt`
(`%LocalAppData%\Indomitus Launcher\garrisons`), not in the save: delete the file to forget all scouting.

ini `[Garrison]`:

| key | default | effect |
|---|---|---|
| `Garrisons` | 1 | 0 = no garrisons: risk is the game's own roll, the Lua rolls doctrine and forces as before |
| `MapUI` | 1 | 0 = nothing is shown on the campaign map and nothing can be scouted (the garrisons still fight) |
| `ScoutsPerTurn` | 1 | 0 = no scouts, -1 = every garrison is known from the start |
| `Strength` | 30,45,25 | weights of light, standard, heavy |
| `HQStrength` | 3 | strength of a headquarters; 0 = rolled like any other point |
| `army_<name>` | `army_tg=1,2` `army_ig=3,4,5,6` | regiments of that enemy army as `id` or `id:weight` |
| `Primary`, `Primary_<id>` | 1,1; `Primary_4=2,1` | weights infantry, armoured (per regiment with `_<id>`) |
| `Secondary`, `Secondary_<id>` | 2,1,1,1,1; `Secondary_5=1,1,1,2,1` | weights none, armoured, anti-tank, artillery, anti-air; armoured is never drawn behind an armoured primary |

| `AirfieldScouts` | 1 | scouts banked for a won battle on an airfield point (0.4); 0 = off |
| `AirAssets`, `ArtilleryAssets` | -1 | enemy support assets of each kind (0.4): -1 = one for every `AssetPoints` map points, 0 = none |
| `AssetPoints` | 10 (ini: 5) | 0.32: map points per asset when the two above are -1 (was a fixed 10) |
| `SupportRange` | 1 | links an asset reaches from its point: 0 = only that point |
| `SupportMove` | 50 | chance in % that an asset moves to a neighbouring point in a turn |

Changing a weight re-rolls the garrisons of every running campaign; changing an asset number or `SupportMove` moves
the assets of every running campaign.

Airfield scouts (0.4): a WON battle on a point whose reward is airfield (its map icon), attack or defence, banks
`AirfieldScouts` scouts. Banked scouts stay until used (cap 99); the turn's own scout is spent first. One payout per
played-games count: the same battle fought again from an older save pays nothing. A mission can bank scouts with the
request vars `cl_add_scouts`, `cl_win_add_scouts`, `cl_lose_add_scouts` (read and set back to 0 at battle end).
The map line reads `Scouts 1/1 +2` (left this turn / per turn, + banked).

Support assets (0.4): the enemy's air wings and artillery batteries sit on enemy points and wander, one link a turn
at most. Nothing is stored: each asset's walk is worked out from the campaign key for the played-games count, and an
asset whose walk stands on a point the enemy lost is on the nearest enemy point. A scouted point shows `air support`,
`off-map artillery`, both, or `no air or artillery support`, live every turn. Battle vars, attack and defence:
`cl_sup_air`, `cl_sup_arty` = assets in reach of the fought point. **Nothing in the mod reads them yet**: they are
for the planned bot purchase of air and artillery call-ins; today's scripted call-ins ignore them.

Mod side (in the mod since Dec 8 2026):
- `resource\script\multiplayer\modes\conquest\indomitus.lua`: `RollDoctrine` / `RollDoctrineForce` read the vars.
- `resource\interface\layout\views\DynamicCampaignMap.xml`: StaticText `garrison_info`, MenuButton `btn_scout` (hidden
  in the XML; the dll shows and binds it). `DynamicCampaignMapPointLarge.xml`: StaticText `garrison`.
- text keys `main_menu2/dynamic_campaign/gem_cl_*` in the three `dlg_frontend` files (English fallbacks are in the dll).
- checks: `mod\check_layout.py`, `mod\test_garrison_lua.py`.

Log: `garrisons: installed | ...` and `map screen: installed | ...` at start (or `NOT installed: <why>`; either part
can fail alone), `garrisons: campaign <name> ... key <16 hex> | N point(s) scouted | <file>` and `garrisons: N
point(s) can be attacked | ...` per campaign load, `map screen (shown): garrisons shown | N point widgets, N hover
panels, N garrison texts set | garrison_info set, btn_scout bound | scouts left N` per map display (first 40),
`map screen: scout sent to <point>: ...`, `battle N: garrison of <point> | ...`.

Without the dll: `cl_gar` reads 0 and the Lua behaves as before; both texts stay empty; the Scout button stays hidden.
Host server: garrisons install (vars, risk), no map screen there.
Not done: a garrison for the enemy's own attack, garrisons that change over a campaign, pictures instead of text.

First test (0.3 launcher, a campaign on an attack turn):
1. Map screen: every attackable point has 1-3 skulls. Hover one: a line `Garrison not scouted` at the bottom of the panel.
2. Bottom right: `Scouts 1/1 | select a sector` and a Scout button left of Continue.
3. Click a point, then Scout: the line and the hover panel name the regiment and forces, `Scouts 0/1`, the button goes.
4. Leave the campaign and load it again: same skulls, the point still scouted, no button.
5. Start the battle on that point: the defenders and the bot are that regiment. `gem_campaignlink.log`:
   `battle N: garrison of ...`; `gem_defdoctrine.log`: `the garrison, from GEM CampaignLink` or `from the Lua`.
6. After the battle: one scout again. On a defence turn: no texts, no button.
7. 0.4: a scouted point has a second hover line (`air support` / `off-map artillery` / `no air or artillery support`);
   the log has `support assets: turn N | air on ... | artillery on ...` and the places change over the turns.
8. 0.4: select an airfield point: the bottom line ends `Airfield: scouts for a win +1`. Win that battle: the log has
   `airfield <point> won: +1 scout(s) banked` and the map then reads `Scouts 1/1 +1`.
If something is missing send `gem_campaignlink.log`, `gem_defdoctrine.log` and a screenshot of the map.

## Bigger map and garrison symbols (0.5)

Mod side (generated by `_tools\sector_map\make_sector_map2.py`, checked by `check_layouts.py`): three layouts in
`resource\interface\layout\views\`, `DynamicCampaignMap.xml` (panel 1200 x 675), `DynamicCampaignMaM.xml` (1536 x 864),
`DynamicCampaignMaL.xml` (2112 x 1188), each with 368 empty picture slots `gs<points on the map>_<point>_p / _s / _a / _r`,
and the symbol pictures in `resource\interface\pages\main\dynamic_campaign\sector\nato\`.

- Map size: the map popup asks for `DynamicCampaignMap.xml`; the dll hands it the file made for the game window
  (client size): large from 2280 x 1390, medium from 1700 x 1050, else the game's own. ini `[Garrison]`:
  `MapLayout` (0 by the window, 1 small, 2 medium, 3 large), `MapLayoutMedium=1700,1050`, `MapLayoutLarge=2280,1390`.
  On 0 a bigger layout is only used when the game has the picture `sector/nato/p_unknown_r` (so an older mod keeps the
  game's own file). A literal 2x (2400 x 1350) does not fit a 1440p screen with the popup's frame.
- Symbols (`MapSymbols=1`), set whenever the map screen is filled, only on a turn the user attacks:
  scouted enemy point = `p_<inf|arm>_<r|g>_<strength 1-3>` + `s_<arm|at|art|aa>_<r|g>` + `a_air` / `a_offmap` when a
  support asset is in reach; enemy point that can be attacked and is not scouted = `p_unknown_<r|g>`; anything else =
  empty. r / g = the enemy's colour on the map (tg, csm red; ig, sm green).
- Without the dll: the 1200 x 675 layout, no symbols. `MapUI=0`: the same.
- Log: `map layout: installed | ...`, `map layout: game window W x H -> DynamicCampaignMaL.xml (...)`, and the map
  screen line ends `| symbols: N slots of this map in the layout, M shown`.

First look in game (needs a game restart: new files):
1. Open the campaign map on a turn you attack. The popup is bigger (1440p: about 2235 x 1355). If it is the old size,
   read the `map layout:` lines of the log (window size seen, file chosen).
2. Scouted points carry their symbols to the right of the world, attackable unscouted ones a "?". Scout one: the "?"
   turns into the garrison at once.
3. Watch the background for a minute: the clouds drift a little, two lightning filaments pulse, now and then a ship
   contact fades in, crosses the middle of the map and is gone.
If something is off send `gem_campaignlink.log` and a screenshot.

## Star cluster (0.6): warp lanes and cut off worlds

The campaign map is a web round seven suns instead of columns marching left to right. One design, three outputs
(`_tools\sector_map\star_cluster.py check | preview | apply`):
- the mod's `resource\set\dynamic_campaign\map_points.set`: only the x / y of the points changed. Names, landscapes,
  `Enablecount` and columns are the old ones, so old saves load and take the new places at their next load (the link
  function copies x / y from the set by point name every time).
- this dll's ini, `[Lanes]`, between the `; LANES BEGIN` / `; LANES END` lines (generated: edit the design, run
  `apply`, rebuild the dll dist and the launcher).
- the chart art and the garrison slots (`make_sector_map2.py build | install`, gate `check_layouts.py`).

Why the dll is needed for the lanes: the game's generator (exe+0xF8BC0) only ever links NEIGHBOURING columns (all
pairs, then it drops the longest crossing link until none cross). A web needs lanes between any two columns.

What the dll does (`Lanes=1`), in the availability hook, before the game's rule runs:
- picks the lane list whose points are exactly the campaign's points and that joins them in one piece (the key it
  stands under does not matter). None = one log line, nothing touched.
- makes every point's saved neighbour names exactly that list plus the `[Links]` pairs of the campaign's length:
  names that are no lane are taken out (the generator's links; a name of a point the campaign does not have), missing
  ones are pushed. Then the link function runs once more. Nothing is written if any neighbour vector looks wrong.
- a lane never joins two points of one column (the tool hands the names out that way): the map screen draws a line
  only towards a neighbour in a lower column.

Cut off worlds: this is the GAME's own rule, not the dll's (exe+0xFA560, start of the availability function): from
each headquarters it floods through that side's points along the links; every other point (not a headquarters) that
its own side's flood did not reach gets the other side as owner. Both floods are done before anything changes, one
pass. It runs at every campaign load, so right after a battle. `finish` (exe+0xF8720 -> exe+0xE5150) pays the round
gain and, on a win, the fought point's reward: nothing for points that change hands this way. So: take a choke world
and everything behind it is yours. CampaignLink claims any STCs there without awarding resources, caches or scouts. It cuts both ways: lose the world that joins your spearhead to your
capital and the spearhead is the enemy's again. Duration Unlimited: `finish` never changes an owner at all.
The DLL compares owners before and after the handover. Look for this line in the log.
`map: cut off from their headquarters, handed over by the engine without a battle or resource rewards: N to the
user (names), M to the enemy (names)`; the map's bottom line (`garrison_info`) starts with
`Cut off, taken without a battle: N` / `Cut off, lost without a battle: N` until the next battle of that campaign
(loc keys `main_menu2/dynamic_campaign/gem_cl_cut_won` / `gem_cl_cut_lost`, English built in).

A jump attack over an enemy world ("AttackRange") was NOT built: a world taken with no chain of own worlds to the
capital is handed straight back by the rule above. Leapfrogging = going round along the lanes.

`FreeHQ=0` with the cluster: a headquarters opens when its owner holds nothing else. Holding every world next to the
enemy capital cuts all his other worlds off at once, so that is the shortest win (and the same against the user).
Fewest attacks the user must win to win the campaign (Alex's numbers, Dec 8 2026; `star_cluster.py check` fails a
design that misses them): Short 5, Normal 6, Long 7, Very Long 8. With `FreeHQ=1` (a capital attacked from any one
world next to it) they would be 4 / 5 / 6 / 6. Unlimited is disabled in the mod; its list is only there to be whole.

Without the dll: the generator links neighbouring columns over the new positions: a layered web, playable, fewer
routes; the cut off rule still applies. A campaign saved with lanes loads without the dll and keeps them (they are
saved neighbour names); the game's own attack rule (one column past the front) then applies to them.
An old campaign from before 0.6: its links are rewritten to the lanes at first load; worlds whose chain to their
capital the old links held and the lanes do not hold change sides at that load (logged).
Very Long has 28 points since the second design (Dec 8 2026). An older 32-point Very Long campaign matches no lane
list (the log says so; links left alone) and four of its points are no longer in `map_points.set`: what the game does
with those is unknown, do not load one without checking.

Mission vars: `cl_duration` (0 short .. 4 unlimited) is new; `cl_difficulty` is now the difficulty by its name
(0 easy, 1 normal, 2 hard, 3 heroic, -1 unknown; only "normal" was ever seen in a save).

First look in game:
1. Start the 0.6 test launcher, open a conquest campaign (new or old), open the strategic map.
   Log: `map: this campaign's 17 points are the lane list 'normal' (26 lanes): its links are made that list` and
   `map: lanes 'normal': N neighbour name(s) added, M taken out` (once; at later loads the second line is absent).
2. The map shows a web round the suns: lines cross no world and no other line. A lane without a line = report it.
3. Win a battle on a choke world (`star_cluster.py check` lists them: "taking X cuts off ..."): back on the map the
   worlds behind it are yours, the bottom line says `Cut off, taken without a battle: N`, resources rose only by the
   battle's own gain.
If the map looks like columns again or the log says `no lane list of the ini names exactly this campaign's N points`:
the launcher's ini and the mod's `map_points.set` are not from the same `apply`.

## Worlds (0.7): type shuffle, planet pictures, names, warp storms

Offline-tested on the 1.069 game and server exes; nothing of it has run in game.

| Part | ini | What it does | Without it |
|---|---|---|---|
| Type shuffle | `[Worlds] Shuffle=1` | at a NEW campaign every system of the star cluster gets one world type at random: no type on more worlds than it has maps (`Types=`), every type on the map. The save keeps it. | the types of `map_points.set`, the same every campaign |
| Planet pictures | `Planets=1` | the chart's picture of a world = a planet of its type, the reward as a badge (`sector/world/<type>/map_point_<reward>_<army>`) | the game's own picture by reward |
| Names | `Names=1`, `Names_<type>=` | a name per world from the pool of its type, kept in the store file; on the chart, the hover panel, the bottom line | no names, no battle record |
| Warp storms | `[Storms]` | now and then one world at the front is closed for a few battles: it cannot be attacked and nothing attacks out of it. Links stay, nobody is cut off. | no storms |

The `[Worlds]` block between `; WORLDS BEGIN` and `; WORLDS END` (`Types=` and one system list per campaign length) is
written by `_tools\sector_map\star_cluster.py apply` together with `[Lanes]`. Do not edit it by hand.

Mission var at battle start: `cl_world` = 1 agri, 2 forge, 3 hive (the place of the fought world's type in `Types`), 0 = a
type that is not listed.

For other dlls (`GetModuleHandleA("gem_campaignlink.dll")` + `GetProcAddress`):

```c
int cl_world_name(const void *session, const char *point /* NULL = the selected point */, char *out, int cap);
int cl_battle_world(const void *session, int game /* played-games count as the battle began, -1 = the last */,
                    char *out, int cap, int *won);     /* both return the name's length, 0 = none */
```

Store file (`%LocalAppData%\Indomitus Launcher\garrisons\<campaign>_<id>.txt`) lines added: `world=<point>=<name>`,
`storm=<first turn>=<point>`, `fought=<games>=<won>=<point>`.

Storm settings: `Chance` = % per battle that a storm rises when none blows and the pause is over; it lasts
`MinBattles`..`MaxBattles` battles; none before `FirstBattle` battles are played; `Gap` battles at least between two.
The schedule follows from the campaign alone, so a reloaded save shows the same storm; the storm's world is drawn at
its first turn among the worlds on the front (never a headquarters) and kept in the store. A storm that would leave
nothing to fight over is not applied that turn.

Log lines to look for: `world shuffle: installed`, `planet pictures: installed`, `world names: Names=1`,
`warp storms: Storms=1`, at a new campaign `worlds: new campaign ...`, at the map `map screen (...): worlds: N name
slot(s) ... | warp storm: ...`.

## Battle conditions (0.19)
About one world in five (`[Conditions] Chance=20`) carries a condition, fixed by the campaign and the world, never on a
headquarters: **Fortified** (`cl_cond` 1; the bot Lua gives the side defending it +1 unit per opening flag and counterattack,
-1 per attacker wave) or **Supply cache** (`cl_cond` 2; the first battle the user wins there pays `CacheMP=300` manpower, more later (0.36),
then `cache=<point>` in the store marks it taken and `cl_cond` is 0 there). Shown in the popup row `world_cond` and on the
map's bottom line (keys `gem_cl_cond_fort`, `gem_cl_cond_cache`, `{n}` = CacheMP). Weights `Fortified=1` `SupplyCache=1`,
`Conditions=0` turns it off. The map shows a condition only on the user's own worlds and scouted enemy worlds. The cache pays from the battle-end hook.

## Invasion warnings (0.20)
On the user's attack turn the dll draws the next turn's enemy attack (target = a FixedDefence candidate, staging = an enemy
world beside it), stores `invasion=<games>=<target>=<staging>` and shows it on the map (`_e` texts, ring, lane glow,
headline). On that defence turn the attack goes to the target unless the user took the staging world or lost the
target: then it is disrupted (normal draw, mission var `cl_inv` = 2, bot Lua -1 unit per attack wave). Ini
`[Invasions] Invasions=1`; needs FixedDefence=1.

## Campaign map sounds (0.21)
The dll plays `gui/cl/<event>_<army|fx>_<n>` through the engine's 2D interface sound when a turn opens
(Attack / Defend / Invasion, Storm), when a scout goes out and on the confirm button. Files and the ini counts:
`_tools\map_sounds\make_map_sounds.py`. Ini `[MapSounds]`. Handle -1 in the log = no such sound in the engine.

0.34-g1 (Gustavo's change, Dec 20 2026; not in Alex's own 0.34): `<army>` is the user's army id as the save names it (`army ig` / `tyr` / `ork` ..., the name of
`set\multiplayer\armies\<id>.set`), lower case, for any army (0.21-0.33: only ig / sm / tg / csm had voices). A new
army needs only its files, e.g. `sound\gui\cl\confirm_tyr_1.wav` .. `confirm_tyr_3.wav`, and a game restart; no rebuild.
The variant count is still the ini's and the same for every army (`Confirm=3,1`: `_1` to `_3`). The briefing's army
line and the warp traffic pictures keep the fixed list ig / sm / tg / csm.

## Dotted links of the map symbols (0.22)
No patch, no ini key. After a point's symbols are set the dll shows or hides four hidden pictures of the layout:
`gs<n>_<point>_ja` / `_jr` (the regiment's frame to the air / artillery symbol; both symbols show) and `_ka` / `_kr`
(that symbol to its world; it shows without a regiment symbol). Pictures and slots: `_tools\sector_map\make_sector_map2.py links`.

## Scout counter (0.23)
The layout's StaticText `cl_scouts` gets `Scouts left: N` (key `gem_cl_scouts_left`) on a turn the user attacks with
scouting on, and is emptied otherwise. No patch, no ini key.

## Relic worlds (0.24)
Alex, Dec 14 2026: "capture a planet with a rare unit on it" -> research unlock + one free squad. `[Relics]` in the ini:
`Chance` % (15 by default) of worlds outside the starting column and both headquarters hold one entry of the user's pool: `Pool_<regiment>` (cad / dk / ely / sl / bp / dg: 0.24c, the one with the most
research points under its `prog_*_<regiment>_doctrine` rows, counted as GEM DefDoctrine counts the user's defenders), else `Pool_<army>` (own hashed roll; a relic world has no other condition,
the others keep theirs). Battle condition 3 (`cl_cond` 3), "Relic: <unit>" (key `gem_cl_cond_relic`), badge
`sector\badge\cond_relic.png`. The first victory there or a cutoff that transfers it to the player claims it. `Unlock=1` unlocks the research row
(`<entry>` or `<entry>(<army>)`), `Grant=1` gives one free squad on the next campaign map screen through the army
page's own buy (cost added first, resources written back after). Store line
`relic=<games>=<state>=<world>=<entry>=<pid>=<squad id>=<witness squad ids>`, state 0 waiting / 1 given / 2 no grant /
3 failed. Re-given only to an army loaded from a save older than the grant that has no squad of that unit.
Engine sites (1.069 game exe, by signature; server and editor: none): buy exe+0x1125B0 (view, eUnit*, stage), afford
exe+0x1033B0, cost exe+0xE4D90 (out float[4], unit, 0), squads singleton exe+0xD5A80, unit lookup exe+0xD50D20 (name
Tag), resources = campaign view +0x3E0 = session +0x208. Log section `relics:` at install; `relic ...` lines at battle
end and at the grant. Offline tests ALL OK; NOT run in game.

## First in-game test

1. Start the test launcher, load a conquest campaign, start a battle.
2. `gem_campaignlink.log`: an `installed` line, then `battle 1: vars written (first Lua GetVar of the battle)` with the
   entry / unlocked counts, the map point and the resources. Compare them with the campaign screen.
3. If that line is missing: set `EarlySync=1`, try again (then the vars are written inside the engine's battle
   start call; whether they survive the mission load is what that switch tests).
4. Finish the battle: a `battle end, user WON / lost` line. With no request set it must show `0 unlocked, 0 locked`
   and the resources of the campaign screen after the battle.
5. Request test (editor console or a test trigger): set `cl_add_rp` to 5 and `cl_unlock_<a locked entry>` to 1
   during a battle, finish it, check the campaign screen and that the save keeps both.

## Engine sites (1.069, game exe; found by signature, server exe the same)

- battle start: call exe+0x431FFE -> research loader exe+0xDC980 (research, session+0xA0, session+0x2B0)
- battle end: call exe+0x43345D -> session.finish(session, won) exe+0xF8720
- Lua registration of GetVar: `lea rcx,[GetVar]` at exe+0x53109C
- session.addUnlocked exe+0xF8830, research getter exe+0xE4020, GetVar exe+0x543520, SetVar exe+0x5435A0
- three 4-byte displacement patches to a near thunk; no function body is changed (GEM DefDoctrine's finders
  still match, either load order). Nothing is patched unless every signature is found.
- free map (0.2): a fourth displacement patch, the call at exe+0xF8462 (server +0xACE82) in the link function
  exe+0xF8300 (server +0xACD20) -> availability exe+0xFA560 (server +0xAEF80); the link function then jumps to
  risk / reward exe+0xFACA0. Engine operator new exe+0x373650, delete exe+0x373680 (server +0x1D5350 / +0x1D5380).
  exe+0xF8480 is a twin of the link function without the two calls; nothing refers to it.
- garrisons (0.3): a fifth displacement patch, the `jmp` at exe+0xF8474 (server +0xACE94) that ends the link
  function -> risk / reward exe+0xFACA0 (server +0xAF6C0), its only caller. Session +0x80 campaign name, +0xA0 army,
  +0x100 enemy army; point +0x160 risk, +0x164 reward, +0x168 map.
- map screen (0.3, game exe only): two chained vtable slots of eCampaignMap (vtable exe+0x1028270): show [19]
  exe+0xDA5D0, Notify [34] exe+0xDA720. View: campaign view +0x1D0 (session inside it at +0x1D8), point widgets
  +0x248, selected widget +0x1E0. Point widget (vtable exe+0x1027C88): point +0x1F8, hover panel +0x1F0 (vtable
  exe+0x102A6D0). Notify ids: 7 point clicked, 8 confirm, 9 refresh; ours 0x474C0001. FindChild exe+0xABD890,
  AddNotifyMapping exe+0xAC2C50, StaticText SetText exe+0xD4240.
- map layout + pictures (0.5, game exe only): a sixth displacement patch, the `call assign` at exe+0xD9BA3 in the map
  popup's constructor (exe+0xD9B60: Path() exe+0x686CD0 ; assign(path, name, 0x2E) exe+0xA6400 ; normalise
  exe+0x6874C0). Pictures: ePictureDialog vtable exe+0x10279B0, image member +0x148, SetImage(picture + 0x148, 0,
  &path, 0) exe+0xAC5800, path destructor exe+0x686D30, picture check exe+0x63F3B0 (path, 0, 0).
- star cluster (0.6): no new patch. Read for it: availability exe+0xFA560 has ONE caller (exe+0xF8462 in the link
  function); the link function exe+0xF8300 is called from the campaign page's load (exe+0x1122E1) and jumped to after
  the generator (exe+0xF7F9A; exe+0xF860C in exe+0xF85F0 = "set duration, generate, link"). Flood: a std::function
  (vtable exe+0x102E970, invoke exe+0xFBEF0) from the headquarters getters exe+0xFAFC0 / exe+0xFB040; owner change
  exe+0x565020. `map_points.set` parser exe+0x19D2A0 (name split at `_`: column, row; `hq_b` = highest column read so
  far + 1, so it must be the last entry). Generator exe+0xF8BC0 (`Enablecount` must equal the column's size).
  Session: +0x218 duration, +0x21C resources preset, +0x160 difficulty (a name object, its text at +0x40).
- RE scripts: `re\sig.py`, `re\sig_map.py` (signatures in all three exes), `re\strctx.py`, `re\sx2.py`.

## World names from the language files (0.25, Dec 16 2026)
Alex: move the planet names into the .pot. A world is SHOWN by the text of `main_menu2/dynamic_campaign/gem_cl_world_<slug>`
(slug = lower-case letters and digits, any other run one `_`: "Ferrox IX" -> `ferrox_ix`; `wn_slug()`), else by the stored
English name: chart labels, hover panel `world_name`, bottom line, storm and invasion / defence headlines (`wn_show()`, kept
per name). The store (`world=<point>=<name>`), the logs and the exports `cl_world_name` / `cl_battle_world` keep the English
name, so saves and GEM UnitHistory's record are unchanged; UnitHistory 0.32 makes the same key when it draws. `upcase()` is
UTF-8 safe and upper-cases Cyrillic (ru / ua). Keys: `localizations\<lang>\interface\text\dlg_conquest_dlls.pot / .po`,
written from the ini pools by `_tools\conquest_loc\add_world_names.py` (rerun it after changing `Names_<type>`).
Offline tests ALL OK (game, server, editor exe); NOT run in game. dll sha256 74dbdf74a5ea8239..., 0.24e in `old\0.24e`, source before
in `old\pre0.25src`. Launcher tree `launcher\make_launcher_cl25.py` -> `tree_cl25`. `GetVar("@cl:ver")` = 250.

## World names: one list per world type, 48 names a type (0.26, Dec 16 2026)
Alex: "add 24 more names per world type and can you make the string like how names are stored? its really awkward the
way it is".
- Shown names now follow the soldier name lists (`names/<voice>/first`): ONE key per world type,
  `gem_cl_world_names_<type>`, holding all names one per line ("Verdance\nSaint Orla\n...\n").
- Line i is the text of name i of the ini's `Names_<type>`. An empty or missing line shows the English name.
- Lines end at a real line break or a written `\n` (CRLF fine), and are trimmed.
- The list is read once per type, once the game has it (`wn_list_get()`, `L_list()` up to 8 KB; `L()` takes 200 characters
  at most). It is read again after the ini is (`wn_lists_reset()`).
- The 72 keys `gem_cl_world_<slug>`, `wn_slug()` and the per-name cache are gone.
- New export `cl_world_shown(name, out, cap)` = the shown name. GEM UnitHistory 0.33 uses it instead of building keys.
- The store, logs, `cl_world_name` and `cl_battle_world` stay English.
- Ini pools: 24 new names per type, 48 each, at most 64. New names go at the END of a line.
  `_tools\conquest_loc\add_world_names.py` rebuilds the three lists from the ini. It keeps every ru / ua line with its
  English name, so reordering cannot move a translation.
- Offline tests ALL OK (game, server, editor exe). dll sha256 5cf4cfeaab6afae6..., 207,360 bytes.
- TESTED in game Dec 17 2026 (Alex: "planet names and research tree all tested"; launcher sha 9fd4662e...).
- 0.25 is in `old\0.25`, the source before in `old\pre0.26src`. Tree `launcher\make_launcher_cl26.py` -> `tree_cl26`.
  `@cl:ver` = 260.

## QC small items (0.28, Dec 17 2026)
- Loading an older copy of a campaign save: relics and supply caches won in battles later than that save count as open there again (`later()`,
  `later_drop()` at the start of `hk_finish`; a cache is stored as `cache=<world>=<games>`). Before, the older copy lost them for good.
- The remembered battle session is checked before every use (`live_ses()`).
- `Garrisons=0` and `FreeMap=0` say in the log what else they switch off.
- "A waiting squad shows only on the map" is by design: it is handed over on the next map screen.
- Offline tests without a FAIL on game / editor / server, two new tests for the older save; NOT run in game. Source before:
  `_tools\dll_qc\before_fixes_2026-12-17\gem_campaignlink`. Tree `launcher\make_launcher_cl28.py` -> `tree_cl28`.

## QC fixes (0.27, Dec 17 2026)
- Invasion warnings in the battle itself: a battle's session holds neighbour names, no resolved links, so every warned defence read as
  "disrupted" (`cl_inv` 2) and the enemy lost one unit per wave. The plan now uses the names (or the lane list): `pt_beside`, `g_nb_names`.
  Warned defences get the full waves from now on.
- The relic unit won is the one the map showed: it is drawn before the engine counts the battle (`hk_finish`, `rl_award`).
- A sold relic squad stays sold: `rl_sold` marks it (given = 4) when the army page sees it gone; a reload no longer gives it again.
- Ini unchanged. Offline tests ALL OK on game / editor / server; NOT run in game. dll sha256 b5e479a48837b9fd. Tree
  `launcher\make_launcher_cl27.py` -> `tree_cl27`. Source before: `_tools\dll_qc\before_fixes_2026-12-16\gem_campaignlink`.
