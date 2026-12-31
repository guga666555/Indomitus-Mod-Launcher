# GEM UnitHistory 0.1 (Dec 7 2026)

Alex: "Can we add a unit history page in conquest that shows the battle history for the selected unit? Kills, battles fought, most expensive kill".

Status: built, offline test ALL OK on the 1.069 game exe (timestamp 6AFC6D57). **Never run in game.**

## What the player gets
On the Conquest army page, under the Veterans list: a panel for the unit selected in Veterans or in a stage.
- Battles fought
- Infantry kills / Vehicle kills
- Most expensive kill: name and price
- Button `HISTORY` (Veterans button row, left of DISMISS) opens / closes it. Ini `Open=0` starts it closed.

## Where the numbers come from
| Number | Source | Counts from |
|---|---|---|
| Kills | the engine's own per-unit counters (saved in the army file as InfantryKills / TankKills) | the unit's first battle ever: old campaigns show them at once |
| Battles fought | entity tag `uh_b_<n>` | the first battle played with trigger + dll |
| Most expensive kill | entity tag `uh_k_<cost>_<h or v>_<name, / written as +>` on the killer | the first battle played with the dll |

- Battles: trigger `dcg/unit_history` (`map\multi\dcg_indomitus.inc`, first trigger of the file) tags every user-controlled unit on the map with `uh_dep` (same selector as vanilla `dcg/players_units`, re-armed every 2 s). When the army page is open the dll turns `uh_dep` into `uh_b_<n+1>` (at page bind and once a second).
- Most expensive kill: hook on the engine's kill credit (eActor / eHuman vt[63], the function that bumps the two kill counters). Killer must carry `_user` (the conquest trigger's tag for the player's units); a victim that carries it is ignored. Price = the victim's unit-set entry: human by breed path, vehicle by def name, through the engine's own lookup and `eUnit::GetCost`. A vehicle's price includes its crew, as the buy menu shows it.
- A squad shows the SUM of its living members' kills and the BEST battles / kill among them. The tags sit on the men and vehicles: a man's history dies with him.

## Limits
- Not priced, so never a "most expensive kill" (they still count as kills): defs with no unit-set entry of their own name. In the mod today: the 23 emplacement defs (`heavy_*`, spawned by `heavy_mg_*` entries), `dk_truck_pintle`, `salamander_transport`, `taurox_w_gat`, `malcador_infernus_trailer`. 429 of the 430 conquest vehicle entries are named like their def. The log lists each unpriced name once.
- Game exe only. Single-player conquest runs its battles there. In a hosted co-op game the battle runs in the server process, where the dll is inert: no most expensive kill is recorded. Battles and kills still show. Not tested.
- Without the dll (Guga's launcher, no launcher): button and panel stay hidden (both are `<Visible value="false"/>` in the XML), the trigger still adds `uh_dep` and nothing reads it. No crash path: no dll-only script words are used.
- Without the mod's layout: the dll logs `no "btn_unit_history" button` twice and does nothing.

## Files
- `src\gem_unithistory.c`, `src\gem_unithistory.ini` (`[UnitHistory]` Enabled, Page, Battles, BestKill, Open, Log)
- `build.bat` -> `dist\gem_unithistory.dll` + ini; `build.bat test <binaries\x64>` -> `dist\uh_test.exe`, output `dist\test.txt`
- `mod\apply_mod.py [--apply]`: the mod-side parts (idempotent; backup `Documents\Indomitus_backups\unit_history_2026-12-07`); `mod\check_layout.py`: checks the edited layout
- `launcher\make_launcher_uh.py check | build`: test launcher on the Desktop

Mod files changed by `apply_mod.py`:
- `resource\interface\layout\views\DynamicCampaignOverview.xml`: `btn_unit_history`, `unit_history` with `uh_title`, `uh_battles`, `uh_kills_inf`, `uh_kills_veh`, `uh_best`
- `resource\map\multi\dcg_indomitus.inc`: trigger `dcg/unit_history`
- `localizations\default\interface\text\dlg_frontend.pot`, `localizations\ru\...\dlg_frontend.po`, `localizations\ua\...\dlg_frontend.po`: 8 keys `main_menu2/dynamic_campaign/gem_uh_*` (ru / ua wording is Claude's)

## Log (`gem_unithistory.log` in the payload folder)
Startup: one line per part, `ON` / `off (ini)` / `OFF (engine code not recognised)`, then one `engine:` line with every address.
Then (Log=1, capped): `page: "btn_unit_history" bound`, `page: squad N (...) battles .. kills .. best kill ..`, `battles: N units were on the map in the last battle - battle count raised`, `kill: unit ... best kill -> name (cost), was ..`, `kill: "name" has no priced entry in the unit sets`.

## Load order
The launcher loads dlls alphabetically. gem_conquestui loads earlier and has already swapped the campaign view's Bind / Notify slots, so nothing here reads those slots' contents: hooks chain with whatever is in a slot. gem_usercontrol (hooks the `{tags}` action's execute slot, which the tag finder reads) loads later. A dll that hooked that slot before this one would switch tag writing OFF with a log line.

## Test in game (Alex)
1. Launcher `Desktop\Invictus TEST UnitHistory 0.1 (CampaignLink, Teleport 0.2.18, Melee 0.1.34).exe`, load a conquest save, open the army page.
2. `HISTORY` button left of DISMISS; panel under the Veterans list says "Select a unit".
3. Click a veteran: title = the unit's name, kills filled for a unit that has fought (old saves too), battles 0 on an old save.
4. Fight a battle with it, kill something, come back: battles 1, most expensive kill filled.
5. Start once with another launcher: no button, no panel, no gap.
Then send `gem_unithistory.log` if any line says OFF or a number looks wrong.

# 0.4: the combat log page (Dec 7 2026; offline test ALL OK, never run in game)

Alex: "someone sent me a sweet tool thats on my desktop called 40k Combat monitor. i want to make this a page within DCG using that button".

The COMBAT LOG button now opens a page over the Veterans list (it starts closed; ini `Open`, `HideList`):
- CAMPAIGN: battles fought, victories, defeats, ground held (map points owned / all)
- ARMY: squads, men, vehicles, empty places, infantry / vehicle kills, top squad, most expensive kill
- SELECTED UNIT: the 0.3 rows (squad, or the member row clicked in the squad inspector)
- SQUADS: 10 rows a page, PREV / NEXT: name, stage, men alive / places, battles, kills inf / veh

Everything is read live from the engine when the page refreshes (page events, as 0.3). Nothing is read from disk and no history file is kept.

## Combat Monitor comparison
The tool (`Desktop\40k Combat monitor`, Python + pywebview) has four data sources: the campaign save zip (`campaign.scn` = the army, `status` = counters, resources, research, map points), `game.log` tailed during a battle, the mod's text / unit set files, and its own record files under `%APPDATA%\IndomitusBattleMonitor` (it copies the save every time it changes and compares before / after a battle).

| Tool feature | Its source | In the page | Why / what it would take |
|---|---|---|---|
| Battles, victories, defeats, ground held | save `status` | yes | session inside the campaign view |
| Career kills, men in service, squads | save `campaign.scn` | yes | squad records + live entities (the page also has vehicle kills; the tool reads only InfantryKills) |
| Squads table: slot, battles, kills | save + its own record | yes | battles = the `uh_b_<n>` tag (counts from the first battle with dll + trigger); "men lost" is shown as empty places now, not a running total |
| Soldier rows: kills, battles | save + its own record | one man at a time | click a member row in the squad inspector; a list of every soldier is not built (names sit in the inspector's rows for the selected squad only) |
| Veterancy, health per man | save | no | engine offsets not looked up yet; the game's own inspector shows both |
| Battle log (date, map, result, who fell, kills that battle, most kills) | its own record files | no | the engine keeps no history; needs a store of our own |
| The fallen / wall of the fallen, veterans lost, squads lost | its own record files | no | a dead man's entity is gone; same store |
| Service record per man, honours, charts over time | its own record files | no | same store |
| Reinforcements log | its own record files | no | same store |
| Live battle tab (deploy marks, who went down, flags, bleed-out timers, feed) | `game.log` + a death-hook `.asi` for game 1.067 | no | it is a second-screen view of a running battle; the page lives on the army page between battles |
| Squad names, slot names, planet, sector, Imperial dates, rank ladders, Thought for the Day | made up by the tool from the seed, kills and veterancy | no | pure invention on top of the data; can be done, it is content to write, not engine work |
| Munitorum (refill advice, readiness, research advice, ledger, enemy reports) | save + mod unit sets + `game.log` | no | most of it restates what the army page already shows (resupply cost, research); enemy reports need the battle feed |
| Order of Battle plan | a static HTML plan | no | not game data |
| Save / load / new / reset campaign records, export report | its own files | no | the game's own save does this for anything kept in tags |
| Portraits, emblems, CRT look, vox sounds | mod art and sounds | no | the page uses the game's own skin |

The store question (Alex has not ruled): a battle log and the fallen need data that outlives the men.
- In the save: tags on every living army unit (the same line on each, read back as the union). Follows save / load / copies by itself; lost only when the whole army dies. Depends on tag writes from the army page working, which is still unseen in game.
- In a file kept by the dll (as the tool does): survives everything, but is tied to a campaign by name, does not follow a copied or reloaded save, and is lost with a new Windows user / PC.

## Test in game (Alex), 0.4
1. Close the game. Start `Desktop\Invictus TEST UnitHistory 0.4 combat log page (CampaignLink, Teleport 0.2.18, Melee 0.1.34).exe`, load a conquest save with a few battles played, open the army page.
2. The Veterans list shows as before, no panel. Click COMBAT LOG: the page covers the list, the list is hidden behind it.
3. CAMPAIGN numbers match the bar at the top of the page. ARMY numbers and the SQUADS rows look right; the columns line up; PREV / NEXT turn the page when there are more than 10 squads.
4. Click a stage portrait, then a member row bottom left: SELECTED UNIT follows.
5. COMBAT LOG again: page gone, the Veterans list is back and clickable.
6. Fight a battle, come back: battles 1 on the squads that were on the map.
Then send `gem_unithistory.log` from the newest payload folder if anything is off.

# 0.5: the combat log as a full page in the Combat Monitor's look (Dec 8 2026; offline test ALL OK, never run in game)

Alex: "can you make this open a new page with the same style of UI and info as that monitor?"

The COMBAT LOG button now opens a page over the whole army page (green cogitator look, own skin). CLOSE on the page, or the button again, shuts it.
- Header: campaign name, ARMY // ENEMY // DIFFICULTY
- Tiles: battles, victories, defeats, ground held, kills, in service, fallen, vehicles lost
- THEATRE OF WAR: world, sector, tithe grade (invented from the campaign's name, as the monitor invents its planet), garrison, threat
- FORCE STRENGTH and SELECTED UNIT: the 0.4 rows
- BATTLE LOG (8 rows a page): no., Imperial date, result, ground won / lost, army size, fell, vehicles lost, kills inf / veh, top kill
- THE FALLEN (8 rows a page): battle, unit type, its kills, its battles, killed by
- SQUADS (16 rows a page)

## The battle record
The engine keeps no history, so the dll keeps one text file per campaign: `%LocalAppData%\Indomitus Launcher\combat_log\<campaign name>.txt`.
- A battle is written when the army page comes back with a higher "battles played" count. Nothing is recorded for battles fought before 0.5.
- Losses = army size before and after. Kills = counted by the kill hook during the battle (date starts with 2), else from the units' kill counters (date starts with 4).
- THE FALLEN needs the engine to call its kill credit when the AI kills one of the player's units. Not known yet: the log's `kill credit:` lines of the first battle tell.
- Keyed by campaign name: two campaigns with the same name share a file. Loading an older save drops the later battles from the record. The file stays on this PC.
- Delete the file to reset a campaign's record.

## Against the Combat Monitor, after 0.5
Now covered: the Campaign tab's tiles, battle log, squads table, the fallen (by unit type), the look. Still not: soldier names and per-man service records, honours, charts, reinforcements log, map name per battle, the live battle tab, Munitorum, Order of Battle.

## Files, 0.5
- `mod\make_skin.py --apply`: 37 new tga files in the mod (`resource\interface\skin\game\frame\cogitator`, `cogitator_panel`, `cogitator_plate`, `button\window\cog_mid_00..03.tga`)
- `mod\apply_page5.py --apply`: layout (page generated between BEGIN / END comments) + 38 text keys; `mod\check_layout.py`
- `launcher\prep_final.py` + `_tools\launcher_build\build_local.py <tree> "Invictus.exe"`: the Desktop launcher
- Ini: `Record`, `Colour`, `HideMain` (new); `HideList` (gone)
- `apply_mod.py`, `apply_page.py`: history, never rerun

## Test in game (Alex), 0.5
1. Close the game and the editor (new skin files load at start). Start `Desktop\Invictus.exe`, load a conquest save, open the army page: it must look and work as before (the page's root got a wrapper).
2. COMBAT LOG: a green page fills the screen, the army page is gone behind it. Header shows the campaign's name and sides, tiles and SQUADS are filled, BATTLE LOG says no battle on record yet.
3. PREV / NEXT under SQUADS, then CLOSE: the army page is back and clickable.
4. Select a veteran, open the log: SELECTED UNIT shows it.
5. Fight a battle, come back, open the log: one BATTLE LOG row (result, fell, kills); THE FALLEN lists who went down if the engine reports it.
If cells show text like `<c(FF5A4A)>DEFEAT</c>`: set `Colour=0`. Send `gem_unithistory.log` from the newest payload folder either way: it says what was recorded.
# 0.6: portraits, cards, squad select, a 1080p page (Dec 8 2026; offline test ALL OK, never run in game)

Alex: "i want to incorperate more UI assets into it now like the conquest monitor where it shows unit portraits and stuff. id like to see a better use of this space to include stuff like the fallen", "id like to be able to select the squads as well from the menu since you cover up the veterans panel", "make sure it can scale down to 1080p". (GEM UnitHistory 0.6)

- Four columns: THEATRE (army flags, tiles, force) | BATTLE LOG + SELECTED UNIT (squad portrait, soldier portrait) | SQUADS as cards (portrait, name, stage, men, battles, kills, SELECT) | WALL OF THE FALLEN as red cards (portrait, unit, squad, kills, battles, battle, killed by).
- SELECT on a squad card selects that squad as a click on its portrait does: the panel below the page shows it, SELECTED UNIT follows.
- Two pages in the layout: wide (2 x 10 squad cards, 2 x 7 fallen, 18 battle rows) and compact (1 x 8, 1 x 4, 8 rows). Compact is used when the game window is under 2480 x 1390; `Layout=1` / `Layout=2` in the ini forces one. Under 1920 x 1080 the compact page is cut.
- A lost man's card shows his portrait and squad only if the dll could read them when he died (new record fields; losses recorded by 0.5 show the unit type only).
- Without the dll nothing of this shows; the army page is unchanged.

## Files, 0.6
- `mod\apply_page6.py --apply` (layout: both pages between the 0.6 BEGIN / END comments, + 7 text keys), `mod\make_skin.py --apply` (+ frame `cogitator_red`, 11 new tga), `mod\check_layout.py`, `mod\estimate_size.py` (does a page fit the campaign view)
- Ini: `Portraits`, `Select`, `Layout` (new)
- `apply_page5.py`: history, never rerun
- `launcher\swap_when_closed.ps1`: puts a staged launcher in place of a running `Desktop\Invictus.exe` once it closes

## Test in game (Alex), 0.6
1. Close the game and the editor (11 new skin files). If the Desktop still has `Invictus (new, UnitHistory 0.6).exe`: delete `Invictus.exe` and rename it. Start `Desktop\Invictus.exe`, load a conquest save, COMBAT LOG.
2. The page fills most of the army page area in four columns. Squad cards show portraits, the two flags show top left.
3. SELECT on a squad card: the squad panel below shows that squad, its card name turns yellow, SELECTED UNIT shows its portrait.
4. PREV / NEXT under SQUADS and the fallen, CLOSE.
5. Fight a battle and lose men: WALL OF THE FALLEN cards with portrait and squad.
6. Windowed or fullscreen at 1920 x 1080: the smaller page, nothing cut off.
Send `gem_unithistory.log` from the newest payload folder: `page: game window ...`, `page: picture ...`, `page: no picture ...`, `page: "..." is not a picture`, `select: ...`, `loss: ...` lines say what happened.
## GEM UnitHistory 0.7 (Dec 8 2026, unseen in game)
- Marker bar on the selected squad's card: the page's `cm_sxNN` pictures get `cm_mark_on` / `cm_mark_off` (`resource\interface\pages\main\dynamic_campaign`).
- Selected-unit box: `uh_strength` (men/places) and `uh_slot` (stage) beside the kill figures.
- Layout only (`mod\apply_page6.py`): card text 17 on the wide page, battle log 20 rows, right-hand titles 22.
- Test in game: open COMBAT LOG, press SELECT on a card: a yellow bar on that card, dim bars on the rest; Strength / Stage filled in the box.
## GEM UnitHistory 0.8 (Dec 8 2026, unseen in game)
- A click on a squad card's portrait (`cm_spNN`, a `<ClickablePictureDialog>`) selects the squad, as the SELECT button does.
- SORT button (`btn_cm_sort`, label `cm_sort`): army order, most kills, most battles, under strength first.
- The portrait search for SELECT starts under the army page (`cm_main`); the log line carries the time in microseconds.
- Layout only: plate behind the fallen card's portrait (`cogitator_red_pic`), bigger text on the compact page.
- Test in game: click a card's portrait (squad selected, yellow bar moves), press SORT four times (label changes, cards reorder), read the `select:` line of `gem_unithistory.log`.
## GEM UnitHistory 0.9 (Dec 8 2026, unseen in game)
- No SELECT buttons: a click anywhere on a squad card (catcher `cm_skNN`, portrait `cm_spNN`) selects the squad. Needs the 0.9 layout and dll together.
- `launcher\make_cl_uh.py <NN> check | build` puts the current dll into a CampaignLink test launcher (copy of its tree).
- Test in game: click a card's text, then a card's portrait: the squad shows in SELECTED UNIT and the yellow bar moves; `gem_unithistory.log` has "page: click on squad card N" and a `select:` line.
## GEM UnitHistory 0.10 (Dec 8 2026, unseen in game)
Alex: "add the world column to the combat log".
- BATTLE LOG: new column World (`cm_bwNN`, after Result) = the world the battle was fought on, by its GEM CampaignLink 0.7 name.
- Source: `gem_campaignlink.dll`'s export `cl_battle_world(session, battle number - 1, ...)`, looked up at first use on the army page. The name is copied into the
  battle record (16th field of a `b` line, spaces as `~`), so it stays without that dll later. Older record lines load unchanged.
- Shows `-`: battles fought before CampaignLink 0.7, a launcher with an older CampaignLink or none, CampaignLink `Names=0`. The log line `worlds: ...` says which.
- Layout + one text key (`gem_cm_bc_world`): `mod\apply_page6.py --apply`; the wide page is estimated at 2449 of 2512 px now (`mod\estimate_size.py`).
- 0.9 files: `old\0.9`. Mod backup: `Documents\Indomitus_backups\combat_log_world_2026-12-08`.
- Test in game: play a battle from a campaign save on a CampaignLink 0.7 launcher, come back to the army page, COMBAT LOG: the new row names the world
  (the same name the map shows under it); `gem_unithistory.log` has `worlds: GEM CampaignLink's cl_battle_world found` and `record: battle N won | world <name>`.
## GEM UnitHistory 0.11 (Dec 8 2026, unseen in game)
- `CardFlyIn=0` (default): the army page's cards (buy lists, veterans, stage) are all there at once instead of sliding in one after the other; `1` = the game's deal-in. Engine only, no mod file. Detail: `_notes\dll_hooks.md` "GEM UnitHistory 0.11".
- Bump the first line of `src\gem_unithistory.ini` together with `UH_VERSION`: the launcher builders check it.
- Test in game: open the army page, switch between Reinforcements / Airstrikes / Emplacements: every card is there on the first frame. `gem_unithistory.log`: `cards appear at once   ON`.
## GEM UnitHistory 0.12 (Dec 8 2026, unseen in game)
- THEATRE box, World line: a real world from GEM CampaignLink 0.7+ (`theatre_world`): the point chosen on the map, else the last battle's world, else the headquarters; with its type (`Saint Orla, Agri World`). No CampaignLink names -> `-`. Sector and tithe grade are still made up from the campaign's name (`world_of`).
- Test in game: open COMBAT LOG in a campaign; the World line must name a world that is on the map. Choose another point on the map, come back: the line follows. `gem_unithistory.log`: `page: theatre world "..." (...)`.
## GEM UnitHistory 0.13 (Dec 8 2026, unseen in game)
- THEATRE box, Tithe grade line = the campaign's economy level (`tithe_text`): Solutio Tertius (Scarce) / Decuma Secundus (Average) / Exactis Tertius (Abundant) / Exactis Extremis (Rich). The sector line stays made up (Alex: fine).
- Test in game: COMBAT LOG in a campaign started on a known economy level; `gem_unithistory.log`: `page: tithe grade "..." (resources level N)`.

## GEM UnitHistory 0.14 (Dec 9 2026, unseen in game)
- Tithe grade line reads plain word first: Scarce (Solutio Tertius) / Average (Decuma Secundus) / Abundant (Exactis Tertius) / Rich (Exactis Extremis). Alex: easier for players who do not know the lore. Text change only.

## GEM UnitHistory 0.15 (Dec 9 2026, unseen in game)
- Battle log: No., Date, Result, World only (both pages; `mod\apply_page6.py`, `check_layout.py` follow). Date = the day fought, `12.09.2026.M42`.
- A battle is written only when the army has loaded (it comes back after the counters): `settle_step`, 2 s unchanged and complete, 15 s cap. An empty session (no map points / no name) is not a campaign.
- The kill hook's losses survive the page's first look after a battle (`Acc.owner`): this is what left the wall of the fallen empty in 0.14.
- Tiles FALLEN / VEHICLES LOST: per battle the larger of army shrinkage and named losses (`lost_total`).
- Test in game: fight a battle; the log must show `record: battle N is back; waiting for the army to load` and then `record: battle N won | ... | men A -> B ... | K losses named by the kill hook` with B above 0 and K above 0; the page then shows the fallen.
## 0.16 (Dec 10 2026) - losses from the kill log only, spawners, emplacements
- A loss is a death the kill hook saw. Army size before / after a battle is no longer used (Alex: a unit that is gone and not in the kill log was deleted by script).
- `Spawners=` (ini): unit set entry / def name patterns of call-ins; not vehicles of the army, never a loss.
- `EmplacementTag=cannon` (ini): vehicles with that entity tag are emplacements: `cm_army_emp`, `cm_t_emplost`, record type `e`.
- Record `b` line: three more fields at the end (men, vehicles, emplacements lost by the kill log).
- Layout: `mod\apply_page6.py --apply` (tiles five over four, Emplacements in the ARMY row), gates `check_layout.py` OK (3924 elements, 646 ids), `estimate_size.py` wide 2439 x 727 in 2512 x 765, compact 1761 x 490 in 1872 x 549.
- Offline test ALL OK. Untested in game.

## 0.17 (Dec 10 2026)
- Alex: "ammo trailers and crates should not count as emplacements". New ini key `NotEmplacements=` (default `*ammo_crate*,*ammo_trailer*,inf_crate_*,*supply_crate*,*infernus_trailer*`): a vehicle with the `cannon` tag whose def name or unit set entry matches is a vehicle, not an emplacement (army count in `snap_now`, loss type in `on_kill`).
- Why not the tag alone: the defs say `"-cannon"` but two older saves hold `ig_ammo_crate` with the `cannon` tag.
- `is_spawner` is now `in_list(cfg_spawners, name)`; `not_emp(name)` = `in_list(cfg_notemp, name)`.
- dll 113,664 bytes, sha256 9BD116046F2DE636; copy in `old\0.17`. Offline test ALL OK (new line `not emplacements (0.17)`). Untested in game.
- No mod file changed. Without the dll: vanilla page.

## 0.18 (Dec 10 2026)
- Crates and trailers off the counts entirely (Alex): their patterns added to `SPAWNERS_DEF` / ini `Spawners=`; `snap_now` also tests each vehicle entity's def name with `is_spawner` (a trailer inside a real squad).
- Possessed vehicles and their crews are no losses (Alex): `on_kill` clears `own` when the victim vehicle has `PossessedTag` (`possessed`), or the victim man has `PossessedCrewTag` (`possessed_talk`) or `squad_possessed()` (his squad record holds a vehicle with the tag). The kill then goes down the normal kill-credit path. Log line `possessed: man|vehicle <name> is not counted as a loss`.
- Gap: the `possessed` tag is never removed by the script, so a recaptured vehicle stays excluded.
- dll 115,200 bytes, sha256 861A268700D7FF64; copy in `old\0.18`. Offline test ALL OK (new line `crates and trailers off the counts (0.18)`); possession logic has no offline test. Untested in game. No mod file changed. Without the dll: vanilla page.

## 0.19 (Dec 11 2026): soldier names
- Engine (game exe 1.069, timestamp 6AFC6D57; `eHumanNamer.cpp`): a soldier's name is two ints (first, last) at human+0x1398 (`{NameId a b}` in saves; -1 = none; flag byte +0x13A0). `GetName(human, std::string *out)` exe+0x99ADE0 = first + " " + last from the nationality's two string vectors (global map at exe+0x14ABE70, nationality from human vtable +0x210; lists loaded from localization `names/<nationality>/first|last`). It does NOT bounds-check the indices (the engine validates them when a name is assigned: exe+0x99B200, "Incorrect name for %1%, trying to reassign"). 4 callers (2 UI). Sized delete used for the result: exe+0xDA1E38 (jmp exe+0x373680); new = exe+0x373650.
- Correction to the Nov 17 note above: human+0x1370 is the BREED name ("human: %s"), not the personal name; exe+0x15F470 is the unit TYPE display name (def name +0xF0 / breed), not the soldier's name.
- dll: `find_pname()` (signature of GetName, name id offset from its first movsd, delete from its first `cmp rax,1Fh ; ja ; call`), `soldier_name()` called in `on_kill` for a lost man (ids checked 0..100000 first, result copied, control characters / `<` `>` `~` blanked, buffer freed through the engine's delete when heap-allocated). `Fallen.pname[64]`, record `f` line 10th field. Card line in `fill_page`. ini `Names=`. Startup log `  name of a lost man` + `engine: soldier name ...`.
- dll 118,272 bytes, sha256 F17079DAAF51A3C6; copy in `old\0.19`. Offline test ALL OK (finds GetName 99ADE0 / 1398 / DA1E38, record round trip). The live call has no offline test. Untested in game.

## 0.20 (Dec 11 2026): a battle is written at once
- Bug (0.15 to 0.19): `observe()` returned while `settle_step()` waited for the army; it runs only on page events (bind, notify, the view's Update, panel / inspector clicks; no timer). Dec 11 2026 22:54: `record: battle 25 is back; waiting for the army to load`, one more Update 5 s later (army not yet still for 2 s), then no event until Alex loaded another campaign: battle never written, kill hook data dropped at the next battle's first kill (other owner).
- Fix: on `cur.games > g_last.games` the battle goes through `observe_core` at once; `g_armyOf` / `g_armyBase` remember it, and a later `settle_step()` success copies the army's men / vehicles into the battle (and the counter kills for a battle the hook did not see). Log: `record: battle N is back before the army ... - written now, the army's numbers follow`, then `record: battle N: the army has loaded`.
- 0.19 seen in game the same evening: soldier name call works (`loss: man <breed> "<name>"`, 60+ calls, no crash), emplacement type, possession skip.
- dll 118,272 bytes, sha256 8FD9E929759A6F62; copy in `old\0.20`. Offline test ALL OK (the page-side `observe()` is not in the test build). Untested in game.

## 0.21 (Dec 11 2026): a hull that comes back is no loss
- Alex: a vehicle whose hull is still in the army is "taken off until its actually gone". Engine fact (saves, game 1.069): after a conquest battle a killed vehicle / gun can stay in `{CampaignSquads}` as the first member of its squad, the crew places `0xffffffff`; its entity carries `{Component "body" {State broken} {Health 0}}`. A squad whose hull is really gone is not in the list any more.
- `Fallen.mid` = the hull's squad member id (from `squad_token_of`, which now returns it); `acc_fallen_n(..., mid)` skips a second kill of the same id; `f` line 11th field `%x` while pending. `hull_pending(games)`, `hulls_core(n, armyIds, count)` (record side, in the offline test), `hulls_back(n)` (page side: ids of every squad member that resolves to a vehicle). `observe()`: when the newest battle's army numbers are due or a hull check is pending, `settle_step()` must pass first; an army that reads 0 squads is not used.
- Log: `record: battle N: vehicle|emplacement X (squad Y, id 0x..) is still in the army as a hull - taken off the fallen`, `record: battle N: hulls back in the army: a vehicles, b emplacements | gone for good: c vehicles, d emplacements`.
- dll 119,808 bytes, sha256 F49D0E5CB3EA6AF9; copy in `old\0.21`. Offline test ALL OK (new line `hull back in the army (0.21)`). Untested in game: 0.20 (battle written at once) and 0.21.

## 0.22 / 0.23 (Dec 12 2026)
- 0.20 / 0.21 seen working in game (payload 815479c3, battle 26 of `SL TEST 1 Attack`): battle written before the army, three hulls taken off by member id.
- 0.22: `fill_page` killer text on the wide page 31 whole / 28 cut (compact 18).
- 0.23 fallen sort: `UH_CODE_FSORT 0x4748000A`, `g_fsort` (0 newest, 1 kills, 2 battles), `g_ford[]` index order + `fl_cmp`, button `btn_cm_fsort[_s]`, label `cm_fsort[_s]`.
- 0.23 mission type: engine fact (1.069, 6AFC6D57): the campaign session has a byte `attacking` at +0x248 (status reader exe+0xF6F20: `lea rcx,[r15+0x248]` ... `lea rdx,["attacking"]` at exe+0xF7525; written `{attacking}` when set, `{attacking 0}` when not). `find_attack()` takes the nearest `lea r,[r15+disp32]` before the keyword's `lea rdx` and accepts it only just under the won counter. `Snap.kind` / `Battle.kind` = 'a' / 'd' / 0; `b` line 20th field; page cell `cm_bx`.
- dll 122,880 bytes, sha256 FFE1E04C08E359DF; copy in `old\0.23`. Offline test ALL OK (`attacking flag (0.23): found, session +248`). Untested in game.

## 0.24 (Dec 14 2026): unit caps on the army page
- Alex: "I want option one, the restriction only on the player", plus "only three Chapter Masters available for the entire campaign and if you lose all three, it just goes permanently greyed out".
- Ini `[UnitCaps]`: one line per pool `<pool>=<at once>,<per campaign>,<unit set entries>` (0 = no rule; entries match with or without the `(side)` suffix the army holds, `*` = any run). Shipped: `ChapterMaster=1,3,sm_squad_chapter_command` (the 1 at once is Claude's pick, not ruled). `Limits=0` turns the per-campaign counting off; `CapText` / `LimitText` = the tooltip.
- How a card is refused: hook on `eGUI_ReinforcementsPortrait` vt[75] (the "DLC locked" virtual, exe+0x195D00; the mod has no DLC units). The engine's can-buy exe+0x194C00 asks vt[74] / vt[75]; every buy path asks can-buy (double click exe+0xEE4D0, drag start card vt[72], BUY button exe+0x113E71). Card vt[59] shows `is_locked_dlc` and puts the reason in the card's tooltip. Code: `uh_caps_core.c` (pools, counting rules, purchase file, finder; in the offline test) and `uh_caps_live.c` (army walk, tags, hooks).
- Counting: squad ids are a process counter (exe+0x1495398, not saved), so a counted squad's units get the entity tag `uc_<serial>`; `<launcher data>\unit_caps\<campaign>.txt` keeps `p <serial> <played games when counted> <entry>`. On a fully loaded army: untagged pool squad -> new serial + tag; tagged squad with no line -> line back; a line of this turn or later whose squad is gone -> dropped (sold back, or an older save). Lines of earlier turns stay: lost / dismissed after a battle still counts.
- Walks happen on the page's events (bind, update, notify, the panels' notify, and a new hook on the veterans / stage panels' drop slot 72); the card hook only reads the counts, and walks again (read only) when it runs on the page's thread and the squad count moved.
- Known gaps: squads lost before 0.24 was installed are not counted (only the army as it stands then); a campaign renamed = a new record; the per-campaign file is not inside the save, so it lives next to the launcher data like the combat log.
- dll 136,704 bytes, sha256 CA4BF8C4CED06C9C; copy in `old\0.24`. Offline test ALL OK on the 1.069 exe (`unit caps (0.24): found | can-buy 194C00 locked virtual slot 75 (195D00) entry +2E8 string copy B8BA0` and the scenario line). Desktop `Invictus.exe` rebuilt (payload about 672adf3e; only UnitHistory changed). **Untested in game.**

## 0.25 (Dec 14 2026): limits in the mod's rosters, the count on the card
- Alex: "how do players know how many they get? and can we set limits in a mod file".
- Mod file (`uh_caps_mod.c`): a conquest roster row carries `; LIMIT army N campaign N [pool NAME]` in its comment (example: the Chapter Command row of `units_sm.set`). Read once, on the first army page event, from the loose `resource\set\multiplayer\units\conquest\units_*.set` of each mod game.log names in `Mod: activate mod <name>` (`<game>\mods\<name>`, or `mod_<id>` = `<steamapps>\workshop\content\400750\<id>`); a packed set folder is logged and skipped. Ini pools win over a row of the same unit; rows of one pool share the numbers of its first row. Ini: `ModFiles=0` turns it off. The ini's ChapterMaster example line is gone (the row holds it now).
- Card count: engine fact (1.069, static read): card vt[59] exe+0x194CB0 fills the card's hint (tooltip) = `[card+0x1C8]` string +0xA8: the lock reason when vt[75] / vt[74] says locked, else "" through SetHint exe+0x196D50 (compare, assign exe+0xA6400, hint vt[17]). The engine has four setters with the same code for other offsets (exe+0x359650 / +0xAD64A0 / +0xBC4E90), so the setter is taken from the call inside vt[59], not by a signature. The dll chains vt[59]: after it, a card of a pool whose hint is empty gets `InfoCap` / `InfoLimit` (`Rare: %d of %d in your army` / `%d of %d left this campaign`, ini `Info=0` turns it off). Each run sets the hint twice (the engine's "" then the count); the log line `card count set N times in 10 s` tells how often the engine runs it.
- dll 148,992 bytes, sha256 7CC746E6E4EBDC1E; copy in `old\0.25`. Offline test ALL OK on the 1.069 exe (`card count (0.25): found | SetHint 196D50 hint virtual slot 59 (194CB0) card hint +1C8 string +A8`; it also read this PC's game.log and found the Chapter Command row: army 1, campaign 3). Desktop `Invictus.exe` rebuilt 17:43 (payload about 55835701). **Untested in game.**

## 0.26 (Dec 14 2026): rare frame, LIMIT in vehicle blocks
- Alex: "can rare units have a special border for their unitcards". `uc_rare` picture in `UnitPortraitView.xml` (`frame_rare.png`, placeholder), switched on after card vt[59] on buy, veterans and stage cards (`uc_border`, `uc_info_hook`); SetActive exe+0xED4F0 taken from vt[59]. Ini `Border=uc_rare`.
- LIMIT also read in vehicle / gun blocks `{"ENTRY" ... }` (`uc_block_name`; `uc_row` takes the current block).
- dll 151,552 bytes, sha256 AFB39F3F2299C937; copy in `old\0.26`. Offline test ALL OK (`rare border (0.26): SetActive ED4F0, veterans / stage cards share the virtual: yes / yes`). NOT packed: the launcher builder waits for a CampaignLink 0.24 tree. **Untested in game.**

## 0.27 (Dec 14 2026)
- Several `; LIMIT` on one line (`uc_row_n`, nth match), pools 32 -> 64 (masks uint64_t). dll 151,040 bytes, sha256 6EC255F411B3D750, copy in `old\0.27`. Offline test ALL OK; mod read 65 LIMIT rows / 29 pools. Packed in Invictus.exe 18:15. Untested in game.

## 0.28 (Dec 14 2026)
- 256 pools (was 64): pool masks are `UcMask` (4 x uint64), `UC_HAS`, `uc_many`; test checks every pool past 64 matches its unit. dll 151,552 bytes, sha256 D7A6804F9EAECB9E, copy in `old\0.28`; sources before it in `old\pre0.28src`. In Invictus.exe 19:04. Untested in game.

## 0.29 (Dec 14 2026)
- Unique frame: `uc_unique()` (core) = any pool of the unit with cap or limit 1; `uc_border(card, kind)` 0 / 1 rare / 2 unique (falls back to the rare picture when the layout lacks `uc_unique`). Ini `BorderUnique`. Test on the real rosters: knight 1, land raider 0, chapter command 1. dll 152,064 bytes, sha256 7CEB87D70A9279E9, `old\0.29`; sources before it `old\pre0.29src`. In Invictus.exe 19:26. Untested in game.

## 0.30 (Dec 14 2026)
- Frames: `uc_limited` (gold) for limited units, `uc_rare` (purple) when a pool number is 1..RareMax (ini, default 2). Keys Border / BorderRare / RareMax. dll 152,064 bytes, sha256 273B93ABEADE80A3, `old\0.30`; sources before it `old\pre0.30src`. In Invictus.exe 19:44. Untested in game.

## 0.31 (Dec 15 2026)
- Export `GemUH_LimitKind(const char *entry)` for GEM ResearchTree 0.6 (frames on research icons). Per army refusal texts `CapText_<army>` / `LimitText_<army>`. dll sha256 2D00759D3FC29966, `old\0.31`. Untested in game.
- 0.31 (same day, Alex "flavor it and change the ig text"): InfoCap_<army> / InfoLimit_<army> too (buyable rare card tooltip); IG texts now Departmento Munitorum (no Warmaster). uc_set_army moved to uh_caps_mod.c. Offline tests ALL OK; untested in game.

## 0.32 (Dec 16 2026)
- World names in the THEATRE box and the battle log World column are shown by `gem_cl_world_<slug>` (the key GEM CampaignLink
  0.25 makes; `world_shown()`), else as recorded (English; the record file is unchanged). World type words are keys
  `gem_cm_land_agri / _forge / _hive` (`loc_word()`). Offline tests ALL OK; NOT run in game. Source before
  in `old\pre0.32src` (0.31 dll in `old\0.31`).
- Same day, same version (Alex: "All of it" = every text the dlls still had in English):
  - Unit limit texts: `uc_loc()` in `uh_caps_mod.c`. Order: `gem_cm_uc_<cap|limit|infocap|infolimit>_<army>`, then the
    ini `<Key>_<army>`, then `gem_cm_uc_<what>`, then the ini base text. A language text whose `%d` count differs from
    the ini's, or that has any other `%` conversion (`uc_pctd()`), is skipped. The ini texts stay as the fallback.
  - Army names on the page header: `gem_cm_army_ig / _tg / _sm / _csm` (`army_text()`).
  - THEATRE box lore: `lore()` = `gem_cm_lore_<slug>` for the 8 made-up sectors, 5 segmentums and the 4 tithe grades
    of `tithe_text()`. `world_of()`'s own grade list is dead: `tithe_text()` overwrites it.
  - The game's economy word in front of the tithe grade ("Rich") is already the game's own text.
  - Offline tests ALL OK; NOT run in game. dll sha256 795ad2ba7e218588..., 155,648 bytes.

## 0.33 (Dec 16 2026)
- World names (THEATRE box, battle log World column) are now shown by GEM CampaignLink 0.26's export
  `cl_world_shown`, which reads its `gem_cl_world_names_<type>` lists. UnitHistory no longer builds
  `gem_cl_world_<slug>` keys itself.
- No CampaignLink, or one older than 0.26 = the name as recorded. One log line says which.
- Offline tests ALL OK; NOT run in game. dll sha256 2eb23b512133894e.... Source before in `old\pre0.33src`; the 0.32 dll
  is in `old\0.32`.
## 0.34 (Dec 16 2026)
- KIBER's redesigned combat log page: CLOSE, SORT (squads, the fallen) and a new SORT for the battle log are `<PictureButton>`s
  (`.?AVePicturebutton@@`, vtable exe+0x102F3B0). `map_button()` takes them: the click is slot 70, the same code as the frame
  button's (`mov edx,7 ; jmp Notify`); the frame flag is only set on frame buttons.
- Battle log sort `btn_cm_bsort` / `cm_bsort` (code 0x4748000B): newest first, by date (oldest first), by result (victories
  first), by mission (attacks first), by world (shown name). Ties newest first. Keys `gem_cm_fsort0`, `gem_cm_bsort1..4`.
- The icon of a sort button follows the order: `ePicturebutton::SetResource(path)` = vt[73] (exe+0x119230),
  `button\dynamic_campaign\btn_sort_<number|date|result|mission|world|new|kills|battles|order|under_strength>`.
- Not recognised = one log line, frame buttons work as before. Compact page (`_s`) unchanged: frame buttons.
- Offline tests ALL OK (sort orders, class and slots on the 1.069 exe); NOT run in game. dll sha256 1b23290f68ba9993...,
  159,232 bytes. Source before in `old\pre0.34src`, the 0.33 dll in `old\0.33`. In `Desktop\Invictus.exe` Dec 16 23:00.

## 0.35 (Dec 17 2026, dll QC)
- One record per campaign: file names kept only plain letters, digits, `-`, `_` and space, so all Cyrillic names of the same length shared
  one battle record and one unit-limit file, and opening the second campaign cut the first one's battles. A name with other bytes now gets
  a hash of the full name added to its file name; a plain name keeps its old file. The old shared file is taken over once, by the first
  campaign that opens it.
- Campaign names up to 160 bytes (was 64: 32 Cyrillic letters got no record at all).
- Offline tests ALL OK on game / editor / server; NOT run in game. dll sha256 1c56ecf1a28bf59b. Source before: `_tools\dll_qc\before_fixes_2026-12-16\gem_unithistory`.
## 0.36 (Dec 17 2026)
- FEATURE GUIDE on the new conquest page (Alex: a button on the create conquest screen that shows a window with the new
  conquest features). Hooks `GUI2::eCampaignCreate` (vtable exe+0x1026BD8 on 1.069): Bind vt[69] binds `btn_feature_guide`
  (code 0x4748000C) and `btn_fg_close` (0x4748000D) with `map_button()`, hides the window `feature_guide` and shows the
  button; Notify vt[34] toggles the window. Ini `Guide=1` (0 = button stays hidden). Log line `feature guide (new campaign)`.
- Mod side: `DynamicCampaignCreate.xml` + `gem_fg_*` keys in `dlg_conquest_dlls` (`_tools\feature_guide\apply_guide.py`,
  check `_tools\feature_guide\check_layout.py`). Patch applied by `_tools\feature_guide\patch_uh_036.py`.
- Offline tests ALL OK (game: page found, offsets as noted; editor / server inert); NOT run in game. dll sha256 e387838c920cf970...,
  160,768 bytes. Source before in `old\pre0.36src`, the 0.35 dll in `old\0.35`.

## 0.37 (Dec 17 2026, dll QC review)
- A record under the old file name is copied instead of taken over when that name has letters in it: "Test: A" could take the file of a campaign
  really named "Test_ A". Names without any letter (Cyrillic ones) are still taken over once, by the first campaign that opens them.
- Offline tests ALL OK (run `build.bat test` with the real `binaries\x64` folder: with a copy of the exes the mod's unit lists are not found and the
  rare frame check fails). NOT run in game. dll sha256 5c1082abe2ecbafd, 161,280 bytes. 0.36 is in `old\0.36` + `old\pre0.37src`.
## 0.38 (Dec 17 2026)
- Feature guide v2 (Alex: the button under the window in the main-menu button look; icons, a bigger window, bigger
  text, clear breaks between sections). The button row `fg_row` / `btn_feature_guide` (a LargeFrameButton) and the
  window `feature_guide` / `btn_fg_close` moved from DynamicCampaignCreate.xml to MenuPopupDialogView.xml (the popup
  every menu dialog is built from; hidden there). Bind walks the page's parents (dialog parent +0xF0 on 1.069, found
  from the location resolver like CampaignLink 0.8) to the first ancestor that holds an id, only through dialogs
  whose FindChild is eDialog's; shows `fg_row` only when row, button, close and window are all there. Log line
  `new campaign page ...: guide row found (level N) button bound (class exe+0x...)`.
- `map_button()` also takes any button class whose click virtual (slot 70) is the picture button's
  (eFrameButton, eLargeMenuButton, eMenuButton share exe+0xAD7660 on 1.069; checked in the offline test).
- Offline tests ALL OK; NOT run in game. dll sha256 908f6feea962a292..., 162,816 bytes. Source before in
  `old\pre0.38src`, the 0.37 dll in `old\0.37`. Patch: `_tools\feature_guide\patch_uh_038.py`.

## 0.39 (Dec 17 2026, dll QC small items, cleared by Alex)
- new campaign before the first purchase: the squad list does not exist yet; with no battle played that now reads as an army of 0
  squads, so the page shows the ground held and the buy cards their limits at once (`squads_none`).
- tithe grade / sector / world text buffers 160 bytes (was 48 / 96): Russian and Ukrainian were cut.
- ini: `[UnitCaps] Tag=uc_` is now listed (the key was read, but not in the file).
- `uh_k_` tags outside conquest: checked, only units tagged `_user` get them, nothing reads them there; left as it is.
- tests ALL OK, not seen in game. Source before: `_tools\dll_qc\before_fixes_2026-12-17\gem_unithistory_038`.
## 0.40 (Dec 17 2026)
- Feature guide fix. 0.39 in game (Alex, 23:56): no button; log `guide row MISSING (level -1)`: at Bind the page is not
  inside its popup yet. Now Bind tries once, then the page's per-frame update (vt[20] = exe+0xABC6C0, the eDialog
  update that walks the children) retries until the row or window turns up, max 300 frames, then logs what it found
  plus the parent chain (`level N: ... class exe+0x...`).
- Offline test ALL OK; NOT run in game. dll sha256 37b5e953758efca8..., 163,840 bytes. Source before in
  `old\pre0.40src`, 0.39 in `old\0.39`. Patch: `_tools\feature_guide\patch_uh_040.py`.
## 0.41 (Dec 18 2026)
- Feature guide click fix. 0.40 in game: button shown and bound, but a click did nothing (no `feature guide opened`
  line): a notify mapping from a button OUTSIDE the target page never reaches the page. Now the click virtual
  (vt[70]) of eFrameButton and ePicturebutton is hooked: after the original click runs, if an ancestor of the clicked
  button holds it as `btn_feature_guide` / `btn_fg_close`, that ancestor's `feature_guide` is shown / hidden.
  Only active once a new conquest page has been set up. No notify mapping for the guide any more.
- Offline test ALL OK; NOT run in game. dll sha256 294ede1cc696e186..., 164,352 bytes. Source before in
  `old\pre0.41src`, 0.40 in `old\0.40`. Patch: `_tools\feature_guide\patch_uh_041.py`.
## 0.42 (Dec 18 2026)
- Feature guide click fix 2. The button and window are back inside DynamicCampaignCreate.xml (a popup passes the
  mouse only to its frame: under the popup the button got no hover, no click). 0.41 there: clicks arrive, log
  `feature guide closed (button level 1, window MISSING)`: the window was looked up only in the first ancestor that
  knows the button. Now the walk goes on upward from there until an ancestor holds `feature_guide`.
- Offline test ALL OK; NOT run in game. dll sha256 5fdaea921d1590a9..., 164,352 bytes. Source before in
  `old\pre0.42src`, 0.41 in `old\0.41`. Patch: `_tools\feature_guide\patch_uh_042.py`.
## 0.43 (Dec 18 2026)
- Abilities guide on the main menu (Alex: "one for unique gameplay features and unit abilities in the main menu to
  replace the mod launcher button"). The click hook of 0.41 / 0.42 now serves a table `GUIDES[]` = { open button,
  close button, window, log name, needs the new conquest page }: the conquest guide (needs the page set up) and the
  main menu one (`btn_gp_guide` in components\ModLinks.xml, `gp_guide` / `btn_gp_close` in PageMain.xml).
  Log: `abilities guide opened (button level N, window found)`.
- Offline test: the 0.30 rare-frame check FAILS because the newest game.log (01:50, 154 bytes) has no
  "Mod: activate mod" line, so no mod unit caps were read; nothing in 0.43 touches that code. Rerun the test after a
  normal modded game start. NOT run in game. dll sha256 49fa5d2d2f6063b6..., 164,352 bytes. Source before in
  `old\pre0.43src`, 0.42 in `old\0.42`. Patch: `_tools\feature_guide\patch_uh_043.py`.
## 0.44 (Dec 19 2026)
- Dead Terminators on the combat log (Alex: "no losses in my combat log despite losing terminators"). Terminators are
  vehicle-class and ride in deep strike squads `sm_deepstrike_term_*`, which `sm_deepstrike_*` in `Spawners=` matched,
  so on_kill dropped them ("is a spawner - not counted") and the army count left them out. New ini key
  `AsMen=sm_terminator_*,gk_terminator_*,ig_ogryn_*,bp_ogryn_*,plague_ogryn` (def names, `is_asman`; Ogryns added the same
  night, Alex: "Yes, Ogryns too"; not `*ogryn*`, which would catch the call-in `transport_ig_ogryn`): a loss of such a unit is type `h` (before the spawner
  and emplacement tests, no soldier name), the army count adds it to the squad's men; `unit_text` for `h` falls back to
  `desc/entity/<x>` when `desc/human/<x>` is missing. The marker keeps being a spawner by its def name.
- Offline test ALL OK (new line "Terminators and Ogryns counted as men (0.44)", the 0.30 rare-frame check passes again);
  NOT run in game. dll sha256 1205a321beac5b87..., 165,376 bytes. Source before in `old\pre0.44src`. Rules: `_notes\rules\ui.md`.

## 0.47 / 0.48 (Dec 21 2026)
- 0.47: works next to GEM Fauna 0.15.x. Fauna's "kill as man" puts a 5-byte jmp on the kill credit entry; 0.46 found that
  function by its first bytes, failed, and installed no army page hooks (COMBAT LOG button dead, log: everything
  `OFF (engine code not recognised)`). The finder now also accepts `E9 ?? ?? ?? ??` at the entry (body unchanged; vtable
  slots still point at the entry, so both hooks chain). Offline test patches the entry and finds the same function /
  slot / offsets. Tested in game by Alex.
- 0.48: price line on the army page: MP + CP of the selected buy card (locked cards too), top right of the preview's 3D
  view. Ini `PriceLine`, `PricePanel`, `PriceMp`, `PriceCp`; strip `unit_cost` in MultiplayerLibraryView.xml (copy in
  `_indomitus_DLL_researchtree\mod_side`). Offline ALL OK.

## 0.50 to 0.52 (Dec 22-23 2026): who fell, done right
**Faults of 0.45 to 0.48**: the army check knew men by id and name, but the engine deals new ids and sometimes new names on the
way into a battle, so living men went on the fallen (18 listed for 7 dead in the first battle looked at). The crew of a possessed
vehicle counted as the player's dead, and attack / defence was the wrong way round.
- 0.51: a man is lost when his place in his squad is empty after the battle (the engine keeps the order of squads and places). The
  army is read as the engine hands it back, before any click on the page. Attack / defence is right, old records are put right
  once. A record file that another program holds open is left alone and tried again, never overwritten.
- 0.52: vehicles nobody gets the kill for (own fire, fire, water, blown up by the crew) are listed too, from the game's own loss
  counter (slot 4 of `Scene::Stats::eCasualtyProcessor`). Whose side a unit is on comes from its owner, not from the tag `_user`.
  Spent drop pods and Cyclops that blew themselves up are no loss. Record and ini also work when the Windows user name has
  letters outside the PC's code page (`uh_wide.h`); before, the record was never written there.
- Ini: `LostVehicles`, `UsedUpTag`, `UsedUp`; `AsMen` is longer (Cataphractii, Chaos Terminators, Possessed, Bloodcrushers, Bloodletters count as men). Ship dll + ini together.
- **Load order**: after GEM Fauna, which hooks the same slot and expects engine code in it. The launcher loads by name, so it is.
- Tests: `build.bat test` = self test + `uh_page_test.exe` (the dll's own source between a made-up engine and clock, 542 checks,
  random campaigns), then the finders on the three exes. Output: `test_expected.txt`.

## 0.54 (Dec 27 2026) Combat Log banners

The theatre panel uses the battle results banners for both armies. The game loads
`/interface/pages/main/dynamic_campaign/flag_result_<army>` in the existing picture slots.
The matching Invictus layout sets those slots to 211 x 33 (wide) and 179 x 28 (compact).
The army overview keeps its regular flags. No settings or campaign records change.

## 0.55 (Dec 30 2026) Temporary Krieg infantry, Encyclopedia pages

**Krieg waves.** Infantry with an exact `support_ig_dk`, `dk_wave_new` or `dk_wave` tag (the called-in wave) no
longer counts as fallen, neither in the list nor in the totals, and is not looked for as a missing man after the
battle. Its kills still count. Recruited Krieg soldiers of the same breed count as before. Old records stay as they are.

**Encyclopedia.** The main menu guide window can hold pages: with a widget `enc_root` inside it, a click on
`enc_category_<0..2>` or `enc_topic_<0..18>` shows the matching `enc_list_<n>` / `enc_article_<n>` and marks
`enc_catmark_<n>` / `enc_mark_<n>`. The categories hold 2, 2 and 15 topics. Without `enc_root` the guide works as in
0.54. The layout comes with a later mod version. No settings change.

Offline tests ALL OK (552 page checks, 600 simulated campaigns). The Encyclopedia pages were tried in game in English;
the Krieg part has not run in game.

## 0.56 (Dec 30 2026) Full Encyclopedia

The guide window becomes a book of 123 pages in 13 categories (`src\uh_encyclopedia.inc`), in place of the 19 fixed
topics of 0.55. The window needs `enc_root` as before, and can hold `enc_query` (search box), `enc_find`, `enc_status`
(hits), `enc_back` (the last 32 pages), `enc_homebtn` and `enc_related`. The search reads the page texts of the player's
language, titles first; each click on `enc_find` goes to the next hit.

`src\uh_book.inc` is generated together with the mod's layout: categories, related pages and text keys. Layout and dll
must hold the same page list. A page the layout does not have is skipped; an empty row (`{NULL}`) is a page the search
never finds. Without `enc_root` the guide window works as in 0.54.

Offline tests ALL OK. Not run in game. No settings change.
