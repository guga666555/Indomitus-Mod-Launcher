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
