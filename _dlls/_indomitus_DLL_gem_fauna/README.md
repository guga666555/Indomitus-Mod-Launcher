# GEM Fauna 0.18.1

0.18.1 (Dec 31 2026, conquest Resupply heals fauna, 1 ammo each; offline finder check on game / editor / server 1.069, host tests and the zig build of the dll OK, NOT run in game):
- on the conquest army page, Resupply (a squad or the whole army) also gives the squad's fauna full health. Each wounded
  fauna adds 1 ammo to the squad's price (`fauna_resupply_heal_cost`), whatever its size and however badly it is hurt.
  The engine heals every living soldier for free each time that page opens and skips vehicle-class units, so fauna kept
  their wounds from battle to battle. See "Conquest resupply (0.18.0, 0.18.1)" below.
- 0.18.0 (same day) healed for free and needed three more hooks to un-grey the button.

0.17.1 (Dec 30 2026, steadier foot IK; offline finder check on game / editor / server 1.069, host tests and the zig build of the dll OK, NOT run in game):
- the foot IK's leg solve is replaced. 0.17.0 (run in the editor by the mod's author: loads, chains with GEM Cloth, feet
  follow the ground, but the legs glitch during animations) searched for the best pose of a weighted goal, and that best
  pose can jump between two shapes of a leg from one tick to the next. 0.17.1 moves each foot straight up or down with
  the smallest joint turns that do it, computed directly: the same clip pose on the same ground always gives the same leg.
  New defaults `footik_speed_deg=240` (was 120) and `footik_max_reach_m=5.0` (was 3.0; cap 35% of the leg, was 30%).
  The rig convention and the mod side do not change. See "Foot IK" below.

0.17.0 (Dec 30 2026, foot IK; offline finder check on game / editor / server 1.069, host tests and the zig build of the dll OK, NOT run in game):
- a unit whose model has foot marker bones (`footik_<leg>`) and leg wrapper bones (`footik_<leg>_<n>`) keeps every marked
  foot on the ground under it: on a slope the legs bend instead of sinking in or hanging. Any unit, any rig, up to 16 legs;
  the Hierophant's patched skeleton is in `mod_side\footik\hierophant\` (copied into Indomitus_002 the same day). See "Foot IK" below.

0.16.0 (Dec 20 2026, small fauna vault; offline finder check on game / editor / server 1.069 and host tests OK, NOT built with zig, NOT run in game):
- a fauna with `{props "fauna_can_vault"}` and `fauna_size1` / `fauna_size2` vaults fences and low walls like a soldier
  (obstacle types with `{flag_vaultable}`), through the engine's own vault: path links, move order, the chassis' vault
  animation (`getover_middle` on a foot chassis). See "Small fauna vault (0.16.0)" below.

0.15.3 (Dec 20 2026, merge of Guga's 0.15.2 and Alex's 0.14.9 / 0.14.10, which were both made from 0.14.8; offline tests OK, NOT run in game):
- the two per-def caches (`is_fauna`, dodge size) keep 0.15.1's one atomic word per slot {def, answer} AND 0.14.9's props
  signature (`prop_sig`) next to it: a hit needs the word's def and the same props vector; the word is cleared before the
  signature is written and set after it. `def_cache_test` (0.15.1, threads) and `soldier_flee_test` (0.14.9, a def reloaded
  at a known address) both pass.
- 0.14.10's items are in: the vehicle panel's kept widget pointers are looked up again per newly selected unit; a too long
  ini value is cut.
- 0.14.9's stack-overflow line in the crash log is in.

0.14.10 (Dec 17 2026, dll QC small items, cleared by Alex; offline tests OK, NOT run in game):
- vehicle panel: the kept widget pointers (health / stamina rows, the hidden speed row) are looked up again for every newly selected unit. A panel
  built again for the next battle at the old address had its old widgets touched when a plain vehicle was selected first (never seen to crash).
- an ini value longer than its buffer is cut; it had no end before.

0.14.9 = Guga's 0.14.8 + two fixes (Dec 17 2026, dll QC, cleared by Alex; all offline tests OK, NOT run in game):
- "is a fauna" and the dodge size were remembered per def address for the whole session. Defs are freed between battles, so another unit's def at the
  same address could be taken for a fauna (or a fauna for a vehicle) for a whole battle. An answer now counts only while the def's props are
  the same ones (`prop_sig`).
- Stack overflow: one fixed log line, the engine's own crash report stays intact.

Engine extension DLL for Call to Arms: Gates of Hell (GEM; checked on 1.069) that makes **fauna** - vehicle-class units whose def
carries `{props "fauna_main"}` - behave like infantry in the HUD and in squads. Split out of GEM ScriptExt 0.7.0 (the fauna
features were removed from ScriptExt in 0.8.0); the two DLLs patch different engine sites and load together.

Loaded by the Indomitus launcher (any file name). Same DLL for `call_to_arms.exe`, `call_to_arms_ed.exe` and
`call_to_arms_server.exe`; every address is found at startup from strings, RTTI and byte patterns, and a finder that
fails only turns its feature off (see `gem_fauna.log`).

## Features

| Feature | ini key | Scope |
|---|---|---|
| fauna = vehicle-class unit whose def has the fauna prop | `fauna_prop=fauna_main` | - |
| vehicle selection panel: health row (`pnl_health` / `bar_health` / `txt_health` from the mod's layout; shown for fauna only, other vehicles unchanged) | `fauna_ui`, `hp_bar_name`, `hp_text_name`, `hp_panel_name` | local (game, editor) |
| squad strip items for fauna (human item template, hp bar, circle icon from a def prop naming a file in `interface/scene/squad/`, else `fauna_default_icon`), mixed human + fauna squads | `fauna_ui`, `fauna_default_icon` | local |
| fauna squads get a leader (the engine elects none for 2+ vehicle-class members) | `fauna_squad_elect` | **simulation** - every MP peer needs the DLL |
| box-selecting a whole fauna squad, or loose fauna (the engine makes them a squad), selects only the leader (portrait, strip, direct control, squad orders) | `fauna_squad_select` | local |
| members copy the leader's walk/run (double-click) | `fauna_squad_pace` | simulation |
| members keep their formation slot (the engine lets vehicle-class followers idle until the leader is 15 m away) | `fauna_squad_formation`, `fauna_formation_radius_cm=150` | simulation |
| double-clicking a bandage in a fauna unit's inventory uses one and heals 15% of max health (nothing is used at full health) | `fauna_bandage`, `fauna_bandage_heal_percent=15` | simulation; multiplayer: the host uses it and sends the result |
| every fauna (a bot's, a human player's, in direct control too; 0.12.5: before, only a bot's in multiplayer and conquest) below 50% health uses a bandage from their inventory by themselves, at most every 10 s; who does is an ini choice since 0.13.1 | `fauna_auto_bandage`, `fauna_auto_bandage_below=50`, `fauna_auto_bandage_cooldown=10`, `fauna_auto_bandage_who=all` | simulation (host decides, same path as the double-click) |
| conquest army page: **Resupply also heals the squad's fauna to full health**, 1 ammo per wounded fauna of any size, part of the squad's price (0.18.1) | `fauna_resupply_heal=1`, `fauna_resupply_heal_cost=1` | the campaign page (game only) |
| interaction events on a bandage heal, like a soldier being healed: `start_healing`, then `stop_healing` 3 s later (for the healing marker in the fauna's interaction script) | `fauna_healing_event_seconds=3`, `fauna_healing_event_start`, `fauna_healing_event_stop` | every peer (visual) |
| double-click run makes a fauna sprint (the "Fast" entry of its chassis), also out of a squad and in walk mode | `fauna_double_click_sprint` | simulation |
| the sprint request sticks on the fauna's foot chassis: double-click run, and **Shift in direct control** (stamina still limits it) | `fauna_sprint`, `fauna_sprint_debug` | simulation |
| direct-control HUD: health and stamina rows (human view icons) instead of fuel and speed for fauna | `fauna_dc_hud`, `dc_health_icon`, `dc_stamina_icon`, `dc_vehicle_icon_1/2` | local (game, editor) |
| over-head marker (the shield) picked by a def prop: `{props "icon_<name>"}` -> `interface/scene/squad/icon_<name>_00/_01/_02` (no faction part); any non-human unit, fauna or vehicle (0.12.2; fauna only before) | `fauna_head_icon` | local (game, editor) |
| height of that marker from a def prop: `{props "iconheight_<N>"}` = N units above the unit's origin instead of the engine's 80 (any non-human unit; e.g. a tall walker); was the separate GEM IconHeight 0.1.0 | `icon_height`, `icon_height_prop=iconheight_`, `icon_height_default=80` | local, display only (game, editor) |
| stamina bar in the vehicle panel (`bar_stamina` / `txt_stamina` / `pnl_stamina`) and the direct-control stamina row, only for fauna whose def has a vitality `{Stamina}` block (0.14.8: no more 100 / 100 bar for fauna without one) | `fauna_stamina_bar`, `stamina_bar_name`, `stamina_text_name`, `stamina_panel_name` | local |
| direct control (foot chassis): a fauna walks into soldiers (ram / run over) and into the objects its pather class can crush (the engine's `can_crush` rule, 0.14.1) instead of stopping at their edge like a soldier; every other object pushes it back; obstacles are tested with the fauna's own pather class (its PatherID), not the soldier's; the fauna stays simulated, so `{on contact}` fires on it and on what it touches as under AI (0.14.2) | `fauna_dc_contact`, `fauna_dc_crush_objects`, `fauna_dc_pather`, `fauna_dc_simulate` | **simulation** |
| a fauna keeps its own collider profile (`{collider "fauna"}`, `"tank.medium"`, ...) when it is taken into direct control and when it is let go: the engine's foot chassis would make it `human_tpc` / `human`, which cannot start a contact with soldiers, constructions, trees or other fauna - this is what the mod's ramming by size (`{on contact}`: `effector "fauna_size<N>"`, `ram_stuff`) needs (0.14.6) | `fauna_keep_collider` | **simulation** |
| AI-controlled fauna do not contact (ram / crush / push) allied units - enemies and neutrals only | `fauna_ai_ally_contact`, `fauna_ai_ally_contact_vehicles` | **simulation** |
| AI fauna get out of the way of bigger moving units (`{props "fauna_size<N>"}`), like soldiers dodge vehicles | `fauna_dodge*`, `fauna_size_prop` | **simulation** |
| soldiers do not get out of the way of small fauna: `fauna_size1` and `fauna_size2` no longer make a soldier run aside like a vehicle does (0.14.0) | `fauna_soldier_flee_min_size=3` | **simulation** |
| killing a small fauna counts as an **infantry kill**, not a vehicle kill: the killer's man kill counter and the experience of a man kill (1 instead of 5), and the infantry block of the multiplayer statistics tabs (0.15.0) | `fauna_kill_as_man`, `fauna_kill_as_man_max_size=3`, `fauna_size_prop` | **simulation** + statistics |
| small fauna **vault fences and low walls** like soldiers: a fauna with `{props "fauna_can_vault"}` and `fauna_size1` / `fauna_size2` crosses the objects whose obstacle type has `{flag_vaultable}` with the soldier's vault rule and cost, through the engine's own move order and the unit's vault animation (`getover_middle`) (0.16.0) | `fauna_vault`, `fauna_vault_prop`, `fauna_vault_max_size=2`, `fauna_vault_profile=human`, `fauna_vault_log` | **simulation** |
| **foot IK**: a unit whose model has marker bones `footik_<leg>` (one per foot) and empty wrapper bones `footik_<leg>_<n>` around its leg bones gets the legs bent after the animation step, so every marked foot keeps its animated height above the ground under it (slopes, uneven ground); any unit, fauna or not; hit volumes on the legs follow (0.17.0; solve replaced in 0.17.1) | `footik`, `footik_speed_deg=240`, `footik_max_angle_deg=60`, `footik_max_reach_m=5.0`, `footik_off_ground_m=1.0`, `footik_debug` | **simulation** |
| foot fauna: the **weapons no longer drive the unit's engine FSM** - aim / fire / recoil / reload requests are answered as for a unit without an FSM, so a multi-weapon fauna (carnifex) keeps its aim, turns its body and fires like a track fauna; legs, idle, death and script requests still use the FSM (0.15.2) | `fauna_fsm_weapons`, `fauna_fsm_weapons_debug` | **simulation** |
| `{extender "vitality"}` (Health) on a wheel/track/human_carrier chassis no longer kills the game (any unit, not only fauna) | `vitality_any_chassis` | **simulation** |
| diagnostics | `crash_log`, `ui_debug`, `fauna_sprint_debug`, `fauna_dc_trace` (off) | - |

Mod side: the vehicle panel layout (`GameVehiclePanelView.xml`) needs a progress bar `bar_health` (copy it from the
human panel), optionally a text `txt_health` and a container `pnl_health`. Fauna defs carry `{props "fauna_main" ...}`;
a further prop named like a file in `interface/scene/squad/` picks the strip icon.

## Build

`build.bat` - zig cc, mingw-w64 target, unity build of `src/gem_fauna.c`. Uses `.\zig\zig.exe`, else
`..\_indomitus_DLL_scriptext\zig\zig.exe`, else zig on PATH / `python -m ziglang`. Output `dist\gem_fauna.dll` +
`gem_fauna.ini`; copy both into the launcher payload and rebuild the launcher.

Offline check (Linux/WSL, after a game update): `sh tests/run_offline_check.sh <game.exe> <editor.exe> <server.exe>`
maps each exe and runs every finder (`FX_TEST` build), then syntax-checks the Windows build with the stub headers.

## Source layout

```
src/gem_fauna.c     unity file: version, ini/log names, include order
src/fx/core.c       log, ini, PE sections, .pdata lookup, byte/string/RIP search, RTTI vtables
src/fx/engine.c     Tag ctor (static Tag "bandage"), condition tables, def props ({if prop}), vitality (health_level)
src/fx/patch.c      alloc_near, patch_code (all other threads stopped, else no patch), install_jmp5, redirect_call, vt_hook
src/fx/fauna.c      is_fauna, entity_vitality
src/fx/ui.c         find_ui / install_ui: PanelVehicle::Update, PanelSquad GetIds/CreateItem/GetProperty/Update,
                    ePanelHuman refresh/tick, CreateItem "panel_human" entry stub, icon folder scan
src/fx/sprint.c     find_fauna_sprint / install_fauna_sprint: eChassisFoot SetMovementMode / SetMovementSpeed for fauna,
                    brain movement mode set by the move order (fauna_sprint_order)
src/fx/dcview.c     find_dcview / install_dcview: GameControl::eVehicleView (direct-control HUD) rows for fauna
src/fx/squads.c     find_squad_select/elect/pace, find_box_create + hooks: fx_box_isvehicle, fx_box_cmd_ctor,
                    fx_elect_leader (ElectLeader entry), fx_squad_update, fx_editor_set_leader, fx_move_change / fx_move_give
src/fx/follow.c     find_follow / install_follow: the vehicle follow handler's and root state's GetLeader calls answer
                    a slot record for fauna (asm stub at the handler site also sets R in xmm6)
src/fx/bandage.c    find_bandage / install_bandage: UseItem operation step (vtable slot 9) for fauna + bandage ->
                    RemoveMany one + HealPercent; inventory window click logged for fauna (diagnostics)
src/fx/resupply.c   find_resupply / install_resupply: the only call of the squad resupply (heal after it) and the entry of
                    the squad's price function (ammo per wounded fauna) (0.18.0, 0.18.1)
src/fx/crashlog.c   vectored exception log, ExitProcess/TerminateProcess IAT trace
src/fx/headicon.c   find_head_icon / install_head_icon: the over-head marker name builder (entry hook), icon_<name> prop
src/fx/iconheight.c find_icon_height / install_icon_height: the marker's height add in the eButtonActor update
                    (`addss xmm0,[80.0]` -> call stub), iconheight_<N> prop
src/fx/contact.c    find_contact / install_contact: the direct-control collision step (volume test, pather class);
                    find_crush_info: the engine's can_crush rule (obstacle types, pather profiles) for the object rule
                    and the crush log (0.14.1); find_keep_collider / install_keep_collider: the foot chassis'
                    control-mode handler, a fauna keeps its collider profile (0.14.6); find_ally_filter /
                    install_ally_filter: the physics contact pair; find_contact_cands, find_dc_trace /
                    install_dc_trace: the contact trace (diagnostics, off by default)
src/fx/dodge.c      find_dodge / install_dodge: the vehicle brain's crush condition by size (AI fauna dodge bigger
                    units); find_soldier_flee / install_soldier_flee: the soldier crush scanner's threat test (0.14.0)
src/fx/kills.c      find_kill_credit / install_kill_credit: Actor's kill credit (kill counters + experience);
                    find_kill_stats / install_kill_stats: Scene::Stats::eCasualtyProcessor (multiplayer tabs). A small
                    fauna is handed to both as a stand-in unit with human class bits (0.15.0)
src/fx/vault.c      find_vault / install_vault: the pather query constructor's builder call (vault bit for a vault fauna),
                    both calls of the obstacle cost (vaultable types judged with the borrowed profile, on a copy of
                    the query), the move order's vault step call (log only) (0.16.0)
src/fx/footik.c     find_footik / install_footik: eBone::SetLocal / UpdateWorld, the terrain height query, the quant length,
                    eActor's constructor and destructor (entry hooks: the unit list), the call that ends the animation
                    stage (redirect: the solve of the listed units) (0.17.0)
src/fx/footik_core.c the leg solve: clip pose from the bone locals, the foot moved straight up or down with the smallest joint
                    turns (one 3x3 linear solve per step, 0.17.1), joint limit, easing;
                    no engine and no Windows in it
src/fx/footik_stub.h the bytes of the entry stub that keeps a hooked function's arguments
src/fx/fsmweapons.c find_fsm_weapons / install_fsm_weapons: eAimer::AimingState and eFsm::Request entry hooks - a fauna with an
                    active FSM gets the no-FSM weapon behaviour (0.15.2); FSM -> owner offset calibrated at run time
src/fx/main.c       init order: tag ctor + prop cond -> squads (sim: elect, formation) -> pace + sprint -> kills -> vault -> fsm weapons -> foot IK -> vitality -> bandages -> resupply -> UI
                    (+ stamina fields, head icon) -> box select (+ box create) -> icon height
src/fx/test_main.c  FX_TEST main
```

## Formation fix (0.2.0) - how it works

The squad update writes each member's formation slot (world x,y) to `brain+0x138` and raises the follow request
(brain flags bit 9 / bit 10). Infantry walk to the slot; vehicle-class units run the vehicle follow handler
(editor 0x14081B8D0), which asks `GetLeader(brain)` and idles while within scale x 15.0 = 15 m of the *leader*, else
drives to the leader with stop radius 0.9 R. GEM Fauna redirects the two `GetLeader` calls of that code (the handler's,
exe+0x9926A0 / 0x81B949 / 0x7A7760, and the vehicle root state's re-target check, exe+0x99030A / 0x8195E2 / 0x7A53CA):
for a fauna member of a squad without a real vehicle they return a thread-local record positioned at the unit's own slot
(own z), and the handler-site stub sets xmm6 (= R) to scale x `fauna_formation_radius_cm`. All found by patterns:
GetLeader from the squad/leader offsets, the sites from `movss xmm6,[scale]; mulss xmm6,[15.0]; call GetLeader` and
`cmp byte [rsi+3B9],0; je; mov rcx,[rsi+30]; call GetLeader`, the slot offset from `mov rax,[r+0xDC8] .. movsd [rax+SLOT]`.

## Leader election - how it works

`ElectLeader` is hooked **at its entry** (5-byte jmp, relocated prologue), so every caller goes through `fx_elect_leader`:
squad creation, the squad update's re-election, the map/placement loader's "no leader read -> elect", the create-squad
command (built by the box select for loose units), and anything else. The engine's answer is always taken first; only when
it finds nobody and the list's vehicle-class members are all fauna (2+) does the fauna rule apply: the first member passing
the engine's own candidate test (ElectLeader on that member alone), infantry first, in list order; if nobody passes (new
units are not "operatable" - `entity+0xDB4` bit 8 - until the engine activates them), the first in-scene member - only
when the members' squad has no leader (never replaces one: a SetLeader resets the squad anchor and fires an event on every
member). If the entry hook cannot be installed, every call site is redirected instead. The squad update raises the
engine's own "elect again" flag for a leaderless fauna squad.

## Leader-only selection - how it works

- **Box over a whole existing squad:** the box select picks the leader only for a human leader; for a vehicle-class
  leader it adds a chassis check fauna fail. `fx_box_isvehicle` answers "not a vehicle" for a fauna leader at that one call.
- **Box over loose units:** the box select adds every unit, then builds the engine's create-squad command (whose
  constructor elects the leader) and nothing trims the selection. `fx_box_cmd_ctor` wraps that constructor call: if the
  elected leader is fauna, every other boxed unit is deselected (`SetSelected(e, 0)` plus the engine's selection
  add/remove). Local UI only; the command is untouched.
- **A squad's first leader while it is selected** (editor squad placement): `fx_elect_leader` leaves only the leader
  selected among the members flagged selected (local selection state).

`patch.c` is the ScriptExt 0.8.1 patcher: `patch_code` stops every other thread outside the bytes being written or does
not patch; hooks publish the original/trampoline pointer before the jump is live.

## Bandages - how it works

Double-clicking an item in the inventory window (`GameControl::eInventoryBoxView`, click handler = vtable slot 39; it
needs the owner alive and operatable, `entity+0xDB4` bit 8) queues the engine's `UseItem` inventory operation. Its process
step (`Inventory::eOperation_UseItem` vtable slot 9) runs once with state 1: a human with a `bandage` item gets the
self-bandage order, a vehicle-class owner only the "load into a vehicle holder" path - so for fauna nothing happened.
`fx_useitem_tick` wraps slot 9: owner fauna + item class tags holding the engine's static Tag `bandage` -> one bandage is
removed (`RemoveMany` on the operation's item view, as the console `inventory remove` does; reserved items or items in a
holder are left alone) and the unit gets `HealPercent(entity, fauna_bandage_heal_percent)` (the engine's call used by the
medic "care" action: capped at max, fires the health-changed event). At full health nothing is used. Anything else goes
to the engine.

Multiplayer: a client's double-click reaches the host (or dedicated server) as an interface action; only the host runs
the operation (the engine's own "is client" test, taken from its inventory-remove code, keeps clients out). On the host
the engine's step runs first (its operation-state sync to the clients), then the bandage is used as in single player and
the result goes out with the engine's own commands: `eInventoryRemoveCommand` {fauna, the bandage's class tags, count}
(vanilla execute: every client removes the same item - the engine sends it the same way when an action takes an item out
of an inventory) and `eUseMedkitCommand` {fauna, new health} (the medic heal replication; its execute only accepts human
targets, so GEM Fauna wraps it on every peer and applies the sent health to a fauna target). Every player needs GEM Fauna
(as for the squad features). If those engine pieces are not recognised, fauna bandages stay off in a network session.
The first double-clicks on a fauna inventory are logged with the
operatable/active flags, so a click the engine drops before it becomes an operation shows up in `gem_fauna.log`.

**Automatic use (0.10.0).** The vitality extender's timer (every 0.3 s per unit; host side - it returns at once on a
client) is wrapped at its single call site. After the engine's tick, a fauna that is below
`fauna_auto_bandage_below` % of max health walks its inventory the way `eInventoryRemoveCommand` does (GetBox, item view,
Find with an empty filter, GetDef) and uses the first item with the `bandage` class tag exactly like a double-click
(same heal, same multiplayer commands; a reserved stack or one in a holder is skipped for the next). After a bandage it
waits `fauna_auto_bandage_cooldown` seconds; with no usable one it looks again after 3 s.
Who may is `fauna_auto_bandage_who` (0.13.1): `all` (default) = any fauna, in direct control too, the 0.12.5 rule;
`no_direct_control` = any fauna except one whose chassis has the manual flag set (the engine's IsManual, as the contact
and sprint code read it), the 0.12.4 rule; `legacy` = the 0.10.0-0.12.3 test described next.
There is no exception since 0.12.5: any fauna, in direct control too. Up to 0.12.3 a unit whose brain flags (+0x398)
bits 0-1 were 1 was skipped as "in direct control"; that value is the controller kind: the multiplayer player's bless
(`mp_player`, exe+0xD1F390 on 1.069) writes 1 for every unit of a human player and 0 for a bot's, so in multiplayer
and conquest only bot fauna bandaged themselves.

**Healing events (0.10.0).** A soldier's healing actions call the interaction events `start_healing` / `stop_healing`
on him (scripts show the healing marker with them). A fauna's bandage heals at once, so GEM Fauna calls `start_healing`
on the fauna when a bandage heals it - where it is used (single player, host) and on every client when the host's heal
arrives - and `stop_healing` `fauna_healing_event_seconds` later, from that unit's own vitality tick on every peer (so
the call never reaches a unit that left the scene; its slot is simply dropped). The call is
the engine's own sequence from the soldier's action (Tag, interaction context for the entity, call, destructors). In the
fauna's interaction script:

    {on "start_healing" {view start ally neutral "marker_healing"}}
    {on "stop_healing"  {view pause "marker_healing"}}

A Ctrl+number group is not a squad: the engine has no leader for it (same for infantry).

Details, addresses and patch sites: project doc `gem-fauna-dll-handoff.md`.

## Conquest resupply (0.18.0, 0.18.1)

Read in the 1.069 game exe (6AFC6D57); addresses are for orientation, the dll finds them itself:

- **Soldiers heal for free, not at Resupply.** When the campaign scene behind the army page has loaded, `eCampaignSquads`
  prepares every squad (exe+0x107690, called from the page at exe+0x110142 and exe+0x1139A4). For each living member:
  `test [entity+0x30],4` (human) -> `RestoreFullHealth([[entity+0x578]+0x18])` (exe+0x93D9B0 = SetHealth(GetMaxHealth)).
  It is the only caller of that function in the exe. Fauna are vehicle-class and fail the test.
- **Resupply** = exe+0x105440(squad), called only from "resupply one" (exe+0x103A80: price, can it be paid, pay, resupply);
  "resupply all" (exe+0x103C90) calls that for every squad. It fills empty places, items and ammo, the `resources`
  extender of soldiers (what engineers build with), fuel, supply zones and broken vehicle components. No health.
- **Price of a squad** = exe+0x104240(out, squad) (men, fuel, resources) + exe+0x104730(out, squad) (items, components), 4
  floats: manpower, special, ammo, research. Each keeps its result in the squad record until the squad is resupplied or
  the campaign is loaded again. Everything reads these two: button text, "can it be paid", payment, selling value. The
  page (exe+0x113D40) enables a Resupply button only if the price can be paid **and** is above 0.

What the dll does (2 patches): exe+0x104240 is hooked at its entry; when it works out a price, every living member with the
fauna prop below 99.9% health adds `fauna_resupply_heal_cost` ammo, in the result and in the kept copy, so it is asked once.
The call of the squad resupply is redirected; after the engine's part (so after the payment) those fauna get the engine's
own RestoreFullHealth. A wounded squad always has a price above 0, so the engine lights its button by itself; without the
ammo for it the button is grey and nothing is healed. A wounded fauna also lowers the squad's selling value by that ammo
where the engine subtracts the price (it does so for every missing thing).

Log (`gem_fauna.log`): `conquest resupply heals fauna  ON ...` at start, `resupply: squad N: 3 of 10 fauna healed to full
health for 3 ammo (the lowest was at 34%)` per healed squad (first 60). Editor and server: `not in this exe` is expected.
Not seen in game yet: the click itself, co-op (the page and its army belong to the PC that shows it).

## Stamina (mod side) - how it works

The engine's stamina lives in `Actor::eVitalityExtender` - the same health component fauna already have - and its timer
update runs for fauna too: it drains or refills stamina by the foot chassis' movement mode and caps the chassis' movement
mode through `eChassisFoot::SetStaminaMovementModeLimit` (replicated to clients by `eSetStaminaMovementModeLimitCommand`,
which accepts any actor). Fauna had none only because their vitality block has no `{Stamina}`. Add one to the fauna
breed's `{extender "vitality" ...}`, e.g. (all four load columns equal: the load column comes from a human field):

```
{Stamina
	{max		100}
	{current	100}
	{inc		;// movement_mode  load[0..3], per second
		{stay		+3	+3	+3	+3}
		{walk		+3	+3	+3	+3}
		{slow		+2	+2	+2	+2}
		{normal		+1	+1	+1	+1}
		{fast		-6	-6	-6	-6}
	}
	{load				0	40	65	100}
	{movement_limits			;// sprint stops at 1 stamina, comes back at 20
		{Fast		1		20}
		{Normal		0		0 }
		{Slow		-1		-1}
	}
}
```

Copy `bar_stamina` (and optionally `txt_stamina`, a container `pnl_stamina`) from the human panel into the vehicle panel
layout to see it; GEM Fauna fills them for fauna with a stamina block and hides them otherwise.

How a block is told apart (0.14.8): the engine's constructor gives every vitality extender stamina 100 / 100 and an
empty block, and `{Stamina}` is read straight into the extender (`find_stamina_block`: the reader is the only function
that references `movement_limits`; it writes max, current, the load columns, the inc table and the movement_limits vector
relative to the stamina max). A fauna shows stamina when its extender has a movement limit, an inc value other than 0, or
a max other than the engine's default (100). A def without `{Stamina}` matches none of them; so does a block that sets
nothing but max 100 - it changes nothing in the game either. 0.14.7 showed every fauna with a max above 0, which is every
fauna. `fauna_stamina_bar=0` hides the stamina row in the panel and in the direct-control HUD for every fauna.

## Double-click sprint - how it works

The move action picks the walk/run mode from `MODE_TABLE[run/walk + chassis kind + 2 * (unit in running mode)]`; in walk
mode (brain+0x398 bit 14) a double-click asks for the double-flick walk speed, which for a fauna Run block reads as no
run. At the pace hook (the movement-change GiveOrder of the move action), a fauna that got a run request (first argument
0; -1 = walk) gets a second movement change with `MODE_TABLE[3]` (run in running mode = the chassis "Fast" entry); squad
members copy it. A stamina limit still turns Fast into Normal.

## Sprint for fauna (0.6.1-0.6.2) - how it works

Fauna run on `Actor::eChassisFoot`, the human foot chassis. Its speed comes from the chassis movement mode (0 slow,
1 normal, 2 fast = sprint, 3 default, 7). Two virtual calls request it: `SetMovementMode(mode)` (slot 44) and
`SetMovementSpeed(speed)` (slot 43). A human sprints through `Order::eMovementChange` -> `SetMovementMode(2)` (double-
click) or `eChassisFoot::ManualSimulation` (direct control: Shift = chassis key bit 6 -> `SetMovementMode(2)`).

Two things kept a fauna at normal speed:
1. **The request never applied.** A request is only stored as pending; it is applied by the chassis *commit* (the
   function that also sends `eChassisFootSetModeCommand`) when the unit's FSM reaches its "movement mode" state. A
   fauna's FSM never does. GEM Fauna runs the commit right after a fauna's request whenever the resolved mode or speed
   differs from the applied one. The commit keeps the engine's own checks: IsClient, movement type, the stamina limit
   (`table[limit][mode]`, so a tired fauna drops to normal; a def without `{Stamina}` is never limited), multiplayer.
2. **The vehicle brain asked for normal again.** A fauna has a vehicle brain whose states re-request the brain's
   movement mode (brain+0x398 bits 6..9, 1 for vehicles) when a move starts. The move order (pace hook) now writes those
   bits: 2 for a double-click run, back to 1 on any other order (squad members too), and for a fauna that should sprint
   a `SetMovementMode(1/3)` becomes `SetMovementMode(2)` ("should sprint": in direct control, Shift held while moving -
   ManualSimulation's own key test; otherwise brain mode 2).

After a sprint order the fauna keeps the sprint pace for its own moves until the next player move order.
`fauna_sprint_debug=1` logs the first chassis calls and commits (caller, direct-control flag, keys, brain mode, result).

## Direct-control HUD (0.6.1) - how it works

In direct control a vehicle-class unit gets `GameControl::eVehicleView` (`vehicle_view` in SceneGameManualView), built in
code: two rows {panel, picture, text, loc key} at view+0x190 and view+0x1E0 - fuel (from a fuel chassis; a foot chassis
has none, so the text stayed empty) and speed ("14 km/h (Ground)"). vt slot 2 (event 1 = the view's timer) runs Update;
GEM Fauna runs after it: for a fauna, row 1 gets the health icon (`/interface/scene/human_view/health`) and "cur / max",
row 2 the stamina icon and "cur / max" (row hidden when the def has no Stamina block - 0.14.8, as the panel's stamina bar
above). Any other vehicle gets the fuel and
speed icons back. No layout change is needed (the view has no XML).

## Over-head icon (0.8.0, any non-human since 0.12.2) - how it works

The marker over a unit's head is an image named by the engine's marker-name builder (found through its
`spectator_enemy` / `icon_vehicle` strings; called by the marker views):
`/interface/scene/squad/` + BASE + `(` + faction tag + `)`. For a non-human, BASE is icon_tank / icon_cannon /
icon_airborne / icon_helicopter from def props, else `icon_vehicle` for any vehicle-class unit (so every fauna), else
icon_stub; the image set adds the `_00/_01/_02` states (normal / selected / highlighted). GEM Fauna hooks the builder's
entry: for any non-human unit (fauna or vehicle; alive / in scene, flag bit 1) whose def has a prop starting with
`icon_`, the whole name becomes that prop (no faction part - fauna have no nationality, and a vehicle names its side
in the prop). Example: `{props "icon_carnifex"}` -> `interface/scene/squad/icon_carnifex_00.tga`, `_01`, `_02`
(normal / selected / highlighted), one set for every player; `{props "icon_sm_cannon"}` on a gun whose props say
`tank` -> `icon_sm_cannon_00/_01/_02` instead of `icon_tank(<faction>)`. Spectator icons, humans and units without
such a prop are untouched. 0.8.0-0.12.1 applied it to fauna only. The prop is read from the def on every marker build
(one pass over the def's props; nothing is kept per def, so a reloaded def shows its new icon at once). The engine
itself picks icon_tank / icon_cannon / icon_airborne / icon_helicopter from the props `tank`, `cannon`, `airborne`,
`helicopter`, so a def without an `icon_` prop is never affected. Only the marker is extended: the squad strip icon (`fauna_icon_name` in ui.c), the HUD
rows and the selection rules stay fauna-only. Replaces the 0.6.0 `squad_view_<file>` prop, which targeted the role badges (`interface/scene/squad_view/`),
not this marker; `src/fx/sqview.c` is no longer built and can be deleted.

## Over-head icon height (0.13.0) - how it works

The marker is placed by the `GameControl::eButtonActor` update (vtable slot 42; 1.069: game exe+0x4BCB20, editor
exe+0x359E10; the same update calls the marker-name builder above with the same actor). It takes the position of the
button's actor (`[button+0x1C8]`; the actor's own +0x74, or its carrier's), adds 80.0 to the height and projects that
point to the screen, marker centred with its bottom edge on the point:
`movss xmm0,[rax+8] ; addss xmm0,[rip+80.0] ; movss [rsp+d],xmm0` (game exe+0x4BCC60, editor exe+0x359F29). One
number for every unit, so the marker of a tall walker sits inside the model (a Knight: between the legs).

GEM Fauna turns the 8 bytes of that addss into `call stub ; nop3`. The stub keeps the flags, every volatile register
and xmm0-5, calls `fx_icon_height(button)` and does `addss xmm0,<height>`: for a non-human unit whose def has
`{props "iconheight_<N>"}` the height is N (whole units, 0..10000, first such prop wins), for every other unit
`icon_height_default` (80 = the engine's own value, so the result is bit for bit what it was). The prop is read from
the def on every call, one pass over its props like the icon rule; nothing is kept per def. The prop must not start
with `icon_` (the icon rule would read it as a marker name: `icon_height_250` is wrong and gets a log line); a def can
carry both, `{props "icon_sm_knight" "iconheight_250"}`. The height does not follow animation, and a unit riding a
carrier keeps its own prop on the carrier's position.

Finder (nothing is patched unless every step passes; a miss = one `OFF (...)` log line): exactly one
`addss xmm,[rip+x]` in .text whose operand is the float 80.0 in .rdata, on xmm0; `movss xmm0,[rax+8]` right before
and `movss [rsp+d],xmm0` right after it; the nearest `mov rax,[reg+d32] ; mov r64,[rax+d32]` before it gives the
button register and the actor offset, and the same register and offset must come back after it as
`mov rcx,[reg+d32] ; mov rax,[rcx] ; call [rax+x]`; the register must be a saved one. The server exe has no such
code and logs `OFF (no height add ...)`.

This was GEM IconHeight 0.1.0, a dll of its own (worked in game, Nov 30 2026). With this build `gem_iconheight.dll`
leaves the payload. If both are loaded, the first one takes the site and the second finds the addss gone, logs one
line and changes nothing (`OFF (the height add is already patched ...)` here, `NOT installed: no addss with the
80.0 constant` there). Display only: no simulation change, a machine without it only draws the marker at 80.

## Direct-control contact (0.9.0) - how it works

Under AI a foot-chassis fauna follows its path and walks into whatever stands on it; the physics contact between the two
entities then rams / crushes, as for any vehicle-class unit. In direct control the foot chassis moves through
`eChassisFoot::ManualSimulation`, which first tests the target point against the unit's own pather class (terrain and
static obstacles - the same grid the AI path uses) and then runs a soldier's collision step (pather class `human_tpc`):
it queries the scene around the target (mask `0x2013402`) and pushes the target back out of every volume the unit would
overlap. So a controlled fauna stopped at the edge of every soldier, fence or crate and never touched them.
GEM Fauna wraps that step (found by the `human_tpc` literal and the query mask; 2 callers, both foot chassis). While it
runs for a fauna in direct control, its volume test (the call after `lea r9,[vol+0x58]`) answers "no overlap" for
volumes owned by a soldier, and by any entity that is not an actor (`fauna_dc_crush_objects`, default on). The fauna
then walks into them and the engine's own contact handles the rest. Vehicles and other fauna still push it back;
buildings and terrain are still blocked by the pather test. If a fauna walks through something it should not, set
`fauna_dc_crush_objects=0` (soldiers only) and send the log.

0.11.0: the step first tests whether the target is blocked for a pather class, and only then pushes back. That class was
the literal soldier class `human_tpc`, so a fauna was stopped by everything a soldier cannot cross (fences,
hedgehogs...) even where its own obstacle class lets it through under AI. The class-by-name lookup in the step (the first
call after the `human_tpc` load) is redirected to the fauna's own pather class: the entity byte (+0xDB4) the engine's
own query builder reads (`movzx edx,byte [rdx+X]` before the query init). `fauna_dc_pather=human` keeps the engine's
class, `off` skips the step (the fauna then moves exactly like under AI: terrain grid only, nothing pushes it back).
The log names what a controlled fauna touches and what pushes it back (first 8 of each).

### Which objects break, and the object rule (0.14.1)

Nothing in the DLL breaks an object. An object goes down when its own script says so on the engine's `contact` event,
and for most constructions that script is `{on contact {if can_crush {call "break"}}}` (fences, posts, sheds, sandbags,
construction parts, towers, the mod's `40k_construction/building.inc`). `can_crush` is
`Interaction::eCondition_Can_Crush`:

- the effector is an actor and the object does not carry the entity flags `0x18000`;
- the object's obstacle type (def `obstacleID`, `set/registry/obstacles.reg`) has a cost below 100000 for the
  effector's pather class (def `PatherID`, `set/pather.set`; a `-1` in the file is stored as 100000), or the
  effector's profile is a `BattleCrusher` and the type has `flag_crush_in_battle`.

So "which fauna rams what" is the obstacles.reg table, per pather class - the same numbers the AI path uses. Scripts
that do not ask `can_crush` do not follow it: a tree (`flora.inc`, the mod's `40k_flora/flora_specifics.inc`) only
falls for `{if effector "tank"}`, `"airborne"` or `"fauna_CH_bloodcrusher"`, whatever the class - any other fauna
only shakes it.

Before 0.14.1 the wrapper let a controlled fauna into every object once the step found its target blocked - and since
0.11.0 the target is only blocked for things the fauna's class cannot pass. The fauna therefore walked through walls,
wrecks and rocks, and nothing broke. Now the wrapper asks the `can_crush` rule for each object the step meets
(`crush_answer` in `contact.c`, the same reads as the engine's condition): an object the class can crush is walked into
and the contact breaks it, any other one is left to the engine's volume test and pushes the fauna back.
`fauna_dc_crush_objects=2` keeps "every object", `0` none. If the rule cannot be read the old behaviour stays and the
start-up line says so.

`find_crush_info` reads everything from the engine's code: the condition by RTTI, in its slot 1 the object's obstacle
type byte (+0xA3A), the refusing flags (+0x1C0), the type getter (types vector, 0x40 bytes a type: name, flags +0x20,
cost vector +0x28) and the profile flags (+0xF0); the profiles vector and its stride (0xF8) from the function the
collision step calls with `"human_tpc"`. `find_pair_volumes` finds the pair function's two volume tests
(`[pair+0x90]`, `[pair+0x98]`: bit 0x20 of +0x28 clear and bit 5 of +0xC set, else no contact event).

**Crush log.** For every object a fauna touches (physics contact pair; direct control or AI) or meets in the collision
step, once per object, class and stage (40 lines for direct control, 20 for AI). The format (numbers are examples):

```
crush: fauna <ptr> in direct control touches object <ptr> (props: construction fence): obstacle type 12 "construction":
       cost 30 for pather class 39 "creature_med" -> can_crush YES; contact events: sent to both
crush: fauna <ptr> in direct control is stopped by object <ptr> (props: ...): obstacle type 5 "unbreakable":
       blocked (-1) for pather class 39 "creature_med" -> can_crush NO (obstacles.reg gives this class no way through this type)
```

`touches` + `can_crush YES` + `contact events: sent` on an object that still stands means its script wants something
else than `can_crush` (look up its props in `set/interaction_entity`). `NO contact event` means the model's volume has
no `contact` flag. No `touches` line at all for an object the fauna stands in means the engine made no contact pair:
`set/colliders.set` (`CollideWith` of the fauna's `collider` and of the object's).

`tests/crush_rule_test.c` runs the rule, the collision-step wrapper, the log and the 0.14.2 simulation switch on a
fake engine (96 checks).

### No contact events in direct control (0.14.2)

Observed with 0.14.0: a controlled fauna walked through trees and fences and neither its own `{on contact}` nor theirs
ran; the log showed the engine's contact pair function for it only in rare bursts of a few calls.

The scene keeps a list of "simulated" entities and, each step, calls slot 22 of every one of them
(`eGameEntity`, editor exe+0x5A28A0): it walks the entity's contact candidates, builds the contact pairs
(collider profiles, exe+0x5AD8E0), tests the volumes and sends the contact events. An entity is on that list while
bit 14 of its state flags (entity+0x38) is set. The bit is written by one update function U (editor exe+0x5823E0):
unless bit 9 is set it asks the virtual `NeedSimulation()` (vtable +0xF8, slot 31), stores the answer, and queues the
entity (Q, the only writer of bit 15). An entity that leaves the list is flagged as resting (bit 2 of entity+0x1C0),
and a resting entity starts no pair of its own - a pair is then only made when the *other* side is simulated and its
collider's `CollideWith` names it (a rolling barrel does; a tree or a fence never does).

`eActor::NeedSimulation` (editor exe+0x67EDA0): for a vehicle-class actor with a brain an actor flag, else busy
animation, the chassis' own answer (wheel / track: "is moving"; the foot chassis answers for a stamina state only),
a running order, a few physics states. A soldier is always simulated. A fauna is vehicle-class on a foot chassis: with
an order it is simulated; in direct control - by this reading of the code, not yet seen in game - it is not. The log
settles it: the `dc simulate:` line below is written when a controlled fauna is found not simulated.

GEM Fauna hooks slot 31 of the `eActor` vtable: after the engine's own answer, a fauna whose chassis is in manual
control (chassis+0x18) is simulated. The collision step (which only runs while the player moves the fauna) calls U
once when it finds the fauna not simulated, so the switch does not wait for the engine's next re-evaluation. Nothing
else changes: candidates, pairs, volume tests, events and the push-apart resolve are the engine's. A unit in manual
control counts as movable there, so a controlled fauna is now pushed back by what does not give way (as a vehicle in
direct control is) - a tree that does not fall for it included; `NoContactWith` in `set/colliders.set` exempts a
collider from that push without stopping the events (the vanilla `cannon` profile does it for `tree`).
`fauna_dc_simulate=0` switches the hook and the call off. The finder: Q by its bytes (`bts ecx,0Fh ; mov [rdx+38h],
ecx`, unique), U as Q's only caller, the slot from U's `call [rax+0F8h]`, `eActor` by RTTI.

**Probe.** Every 2 s a fauna is moved in direct control:

```
dc probe: fauna <ptr> (pather class 39) moved in direct control for 2000 ms: simulated; contact pairs run by the
          engine: 14 with objects (14 sent contact events), 0 with units; collision step: let into 0 object volume(s), stopped by 2
```

and once per fauna `dc simulate: fauna <ptr> in direct control was not simulated by the engine (...) - simulation
switched on`. `NOT simulated` or `0 with objects` while it stands in an object means the cause is elsewhere.

### Direct-control ram (0.14.3)

0.14.2 ran in game on Dec 11-12 2026 and its probe disproved the section above. Three fauna (pather classes 23 and
39), about 40 probe lines: `simulated` on every one, never switched on by the dll, and
`contact pairs run by the engine: 0 with objects (0 sent contact events), 0 with units` on every one. The scene walks
one queue of simulated entities twice per quant - the contact step (slot 22) and the update (slot 23: brain, chassis,
that is the movement) - so a unit that moves has its contact step run. What it does not get is contact pairs. The
pair filter (editor exe+0x5AD8E0), the relative-movement test and the volume tests (exe+0x5AE110) all pass on paper
for a moving fauna and a fence; where the engine drops them (most likely the candidates of the broadphase) was not
found. 0.14.3 does not depend on it:

- The collision step (exe+0x6DD380) only looked at the volumes in front of the unit where its pre-test said the spot
  is blocked for the pather class (`cost >= 100000`). For a fauna in direct control the pre-test is now answered
  "blocked" (`fx_step_cost`), so the step always looks. At a spot that is not really blocked the wrapper pushes back
  nothing - movement is as in 0.14.2 - it only notes the objects (`fx_vol_hit`, `ram_add`).
- After the chassis step that moved the fauna (`fx_foot_step`, eChassisFoot vtable slot 32) every noted object is
  handed to the engine's contact candidate handler (the function the contact step calls per candidate) as a candidate
  of kind 0. The engine does the rest: collider filter, contact pair, volume tests, `{on contact}` on both sides,
  push-apart. Objects only; units are not handed over (their own contact step makes those pairs).
- The hand-over happens in the update phase, not in the contact phase. A list is only used in the step that noted it.
- `fauna_dc_simulate` defaults to 0 now.

Log (first 12 objects, then the counts every 2 s of movement):

```
ram: fauna <ptr> in direct control - object <ptr> handed to the engine's contact handler: contact pair run (volumes touch) (...)
dc probe: fauna <ptr> (pather class 39) moved in direct control for 2000 ms: simulated; the engine's own contact step:
          0 candidate(s), 0 of them objects; ram: 31 object(s) handed to the engine's contact handler, 12 of them got
          a contact pair; contact pairs run by the engine: 12 with objects (12 sent contact events), 0 with units; ...
```

Reading it: `ram: 0 object(s)` while walking into things = the collision step saw no object volume. Objects handed
but `0 of them got a contact pair` = the engine's filter or volume test refused (the `ram:` line names the resting
flags). Pairs with `0 sent contact events` = contact is off on a volume (the `crush:` lines say which). The
`0 candidate(s)` figure is the engine's own side: if it stays 0 the engine never offered the fauna anything.

Not run in game. Not known: how the engine's push-apart treats a driven fauna against an object that does not break.

### Contact trace (0.14.4)

0.14.3 ran in game on Dec 12 2026 (a carnifex, pather class 39, 70 s of driving). What its log showed:

- The hand-over works as a mechanism: objects handed to the engine's candidate handler got contact pairs and events
  (`ram 46 (pair 25)`, `100 with objects (100 sent contact events)`).
- But the only objects the collision step ever met were the mod's melee checker dummies (props `contactor ...`,
  obstacle type 255). In every interval without a melee attack: `let into 0 object volume(s), stopped by 0`.
- The engine's own contact step had candidates for the driven fauna on every frame (`488 candidate(s), 234 of them
  objects` per 2 s) and built no contact from them.

So two things are unknown: which objects the engine offers the fauna, and at which of its tests they are dropped.
0.14.4 adds a trace that answers both, and nothing else in the simulation:

- `trace_cand` (inside the candidate hook `fx_cand`): for a candidate of a fauna - a driven fauna's objects and
  units, an AI fauna's objects - it asks the engine's collider filter both ways (exe+0x5AD730, read-only), lets the
  engine's handler run, and sees through `fx_vol_step` (redirect of the pair constructor's call of the volume step
  exe+0x5AE110) whether a pair was built and whether the pair function ran.
- One line per pair of entities and outcome:

```
dc trace: fauna <p> - object <p> (props: construction fence wood): obstacle type 6 "construction": cost 30 for pather
          class 39 "creature_med" -> can_crush YES; candidate kind 0; fauna not resting, other resting, not simulated;
          collider filter fauna->other yes, other->fauna no; pair built: relative speed (0.000 -1.250 0.000), manual
          1/0, movement bits 0/0; volumes that can make contact: fauna 6 of 8, other 1 of 1; pair function not reached
          (no relative movement, or no two volumes touch); origins 2.4 m apart
```

  Outcomes: `left to the other entity's own contact step` / `NO contact pair built (...)` / `pair built: ... pair
  function not reached` / `pair function RAN n time(s)`. `ai trace:` is the same for an AI fauna's objects.
- Objects without an obstacle type are no longer noted or handed over by the ram, and never traced.

### Contact trace, both sides (0.14.5)

What is wanted (Dec 12 2026): a fauna on a foot chassis rams obstacles and soldiers by its size. The mod's scripts do
the ramming in `{on contact}` (`40k_human.inc`: `effector "fauna_size<N>"` -> blood, damage, knock-out;
`40k_fauna.inc`: `ram_stuff` for trees, posts, fences, sandbags, foxholes), so the feature needs the engine's contact
events between the fauna and those. No log up to 0.14.3 shows one contact pair of a fauna with a soldier or a map
object - driven or under AI - only with melee checker dummies and with other fauna.

Read from the engine for this version (editor 1.069; game and server have the same code):

- The broadphase (exe+0x600080) keeps, per entity, a list of the entities whose bounds overlap its own (added on
  "enter", removed on "leave"; proxy at entity+0x5A0, list at +0xA0, entries `{kind, pad, other proxy}`). An entity is
  told about another when its mask (+0x34) meets the other's group (+0x30): actors have group 3 / mask 1, plain game
  entities group 1 / mask 0. A pair of two actors is listed on both sides: `kind 0` on one, `kind 1` on the other.
- The contact step (exe+0x5A28A0) walks that list every quant and calls the handler exe+0x5AD8E0 per entry. `kind 1`
  entries are left alone while the other entity is simulated (it holds the `kind 0` entry and handles the pair in its
  own step). So a soldier - fauna pair may be handled in the soldier's contact step, with the soldier as the pair's A.
- The handler asks the collider filter exe+0x5AD730 for (A, B) unless A rests, then for (B, A) unless B rests; then
  the link test, the pair constructor exe+0x5ADF30 and the volume step exe+0x5AE110: skipped when the two do not move
  against each other (speed components <= 1e-5) and neither is in manual control with movement bits (`chassis+0x48 &
  3`; the foot chassis' manual simulation sets 0x10 / 0x20 there, not those two); else every volume of A against every volume of B
  that is not switched off and has contact or touch, overlap test exe+0x620D50, pair function exe+0x5AEB20.
- Apart from those manual flags, nothing in that chain looks at the chassis type or at direct control, and the mod's
  collider profiles pass the filter (`fauna`, `tank.*`: `CollideWith ... human construction tree ...`). Where it stops for a fauna and a soldier
  or an object is not known from reading; the trace has to show it.

0.14.4's trace only followed entries in the fauna's own contact step. 0.14.5:

- follows an entry with a fauna on either side (`trace_want`: `fromOther` = the fauna is the candidate, the contact
  step is the other entity's); the line names the fauna first either way, reports the filter, manual flags and volumes
  by role, and ends with `in the fauna's own contact step` or `in the other entity's contact step (fauna simulated)`;
- follows soldiers under AI too (`ai trace: fauna <p> - soldier <p>`), 16 lines; in direct control 30 soldier lines
  and 12 lines for other fauna / vehicles, objects as before; 90 + 40 lines in all;
- `pair function RAN n time(s): contact events sent in k[, j dropped by this dll's ally filter
  (fauna_ai_ally_contact=0)]` - `k` = calls where both volumes have contact and are switched on (the engine sends the
  events only then), `j` = calls this DLL's own AI-ally filter kept from the engine (same player or allied: in the
  editor every unit of one player is an ally);
- the `dc probe:` line also counts soldiers among the driven fauna's candidates, pairs with soldiers, and what the
  collision step's scene trace returned (`tested n volume(s), m of them soldiers'`).

Still read-only. Not run in game.

### The cause: the foot chassis replaces the collider profile (0.14.6)

0.14.5 ran in game on Dec 12 2026: a carnifex (`fauna_size5`, def collider `tank.medium`) driven among hormagaunts,
then left to the AI next to soldiers. Every trace line of the carnifex:

```
dc trace: fauna <carnifex> - unit <hormagaunt>: ... collider filter fauna->other no, other->fauna yes; NO contact pair built
ai trace: fauna <carnifex> - soldier <p>: ...   collider filter fauna->other no, other->fauna no;  NO contact pair built
```

`tank.medium` has `CollideWith ... "fauna" ... "human" ...` in `set/colliders.set`, so the filter (exe+0x5AD730:
`A.CollideWith` must hold `B.ColliderId`) should say yes. It says no because the carnifex no longer has that profile:

- `eChassisFoot` vtable slot 64 (game exe+0x85FA00, editor exe+0x6DAFF0, server exe+0x671AC0) is the chassis'
  control-mode handler. `SetManual` (editor exe+0x6CFFD0) calls it whenever the manual-control mode changes:
  `if (chassis.entity && chassis.manual != mode) { chassis.manual = mode; vt[64](); }`.
- The base part (exe+0x6D0C70) clears the movement keys. The foot chassis then picks a collider profile **by name** -
  `"human_tpc"` in manual control, `"human"` otherwise - looks it up (exe+0x5AAEF0) and writes it to `entity+0x588`.
  It also switches the ram volume and selects the obstacle `"impassable"` in manual control.
- No other place looks a unit's collider up by name at run time: the other four lookups are the def loader
  (`{collider}`), the third-person camera (`tpc_camera`), locally spawned entities (`local`) and a `nothing` default.
- `human` / `human_tpc`: `{CollideWith "bush" "mine.ap" "mine.ap.grenade"} {NoContactsAtAll}`. A unit with it starts a
  contact pair with nothing else; only a unit whose own `CollideWith` holds `"human"` (vehicles, small fauna) still
  gets a pair with it - which is why the never-driven hormagaunts passed the filter towards the carnifex and the
  carnifex passed it towards nobody.

So: a fauna on a foot chassis works as its def says until the player takes it into direct control once; from then on
it is a soldier for the collider filter - in direct control and afterwards under AI. No contact pair, no
`{on contact}`, no ramming.

Fix (`fauna_keep_collider=1`, `find_keep_collider` / `fx_foot_control` in `src/fx/contact.c`): the handler is hooked
in the eChassisFoot vtable; for a fauna (`foot_fauna`: fauna props, cached per def) the profile it had before the call
is written back after it. Soldiers keep the engine's behaviour, and so does everything else the handler does. Finder:
the vtable slot whose function loads `"human_tpc"` and `"human"` (`lea` + `cmovne`) and stores `rax` to
`[entity + collider]`; the offset must be the collider filter's.

Consequences:

- The engine's own contact step now builds the pairs of a driven fauna, so the 0.14.3 hand-over is off by default
  (`fauna_dc_ram=0`); the candidate hook of the probe and the trace is installed by itself (`install_cand_probe`).
- In direct control this DLL's ally filter does not apply (it never did): a driven fauna contacts its own side too,
  like a driven tank. The scripts' damage is still refused for allies by the engine (`health_damage_*`: no damage from
  the victim's own side); what else the handler does (blood, knock-out) runs.
- Not hooked: other chassis classes that reuse the foot chassis (the vtable of `eChassisFoot` only).
- The trace lines now name both collider profiles: `colliders "tank.medium" / "human"`.

0.14.6 in game (Dec 12 2026, 16:37, editor): the fix did not switch on. `gem_fauna.log` said `keep collider: the foot
chassis' control-mode handler was not found (0 candidates, collider +0x0)` and `fauna keeps its collider OFF (engine
code not recognised)`; the one trace line of that run shows the carnifex with its own profile, never driven
(`colliders "tank.medium" / "human"; collider filter fauna->other yes`). The finder walked the eChassisFoot vtable
(76 slots in 1.069) until the first slot that does not point into the exe, meant as the end of the table - and in game
this DLL's own sprint hooks sit in slots 44 and 45 by the time it runs, so it stopped there and never looked at slot
64. The offline check found the handler because it has no hooks in.

0.14.7: a slot that holds code of another module is passed over and only a value that is not code ends the table
(`is_code` in `src/fx/core.c`: the exe's `.text`, or committed executable memory); the same in the walk for the step
function in `find_dc_ram` (it found slot 32 only because 32 comes before 44). The offline check
(`src/fx/test_main.c`) now runs both walks a second time with slots 44, 45 and 32 replaced the way they are in game,
a third time with the handler's own slot replaced (must be refused), and again on the plain table; run against the
0.14.6 walk it fails. The log line of the hook takes "enters / leaves direct control" from the foot chassis' own
field. Nothing else is changed.

Not run in game: the hook itself (`fx_foot_control`) has never run in a game or editor process.

### What stayed (0.14.8)

With the collider profile kept (0.14.6 / 0.14.7) the engine's own contact step builds the pairs: Gustavo's run of
0.14.7 (Dec 13 2026) showed a driven carnifex keeping `tank.medium`, getting contact pairs and contact events with
hormagaunts, being pushed back by the fauna that did not give way, and a tree getting its contact events. 0.14.8 took out
what was built on the wrong guesses before that:

- the 0.14.2 simulation switch (`fauna_dc_simulate`, `eActor::NeedSimulation` hook) - the engine simulates a moving
  unit itself;
- the 0.14.3 hand-over (`fauna_dc_ram`: the step's pre-test answered "blocked", the objects handed to the engine's
  contact handler a second time after the chassis step) - it would give an object two contact pairs per step;
- the probe (`fauna_dc_probe`, `dc probe:` lines).

The contact trace stays in the code, off by default (`fauna_dc_trace=0`); it now hooks the engine's candidate loop
itself while on. `fauna_dc_crush_objects=2` (every object) is gone - it is what let a driven fauna walk through walls.

## AI fauna and allies (0.11.0)

The physics contact pair (`[pair]` = A, `[pair+8]` = B; one caller) already holds a friendly skip: for a soldier B and a
non-manual actor A it calls the relation function R(A, B, 0) and returns when it gives 2 (same player, or allied in the
diplomacy table). Fauna against fauna or vehicles are not covered. GEM Fauna wraps the pair call: when one side is a
fauna not in direct control (chassis+0x18 == 0) and the other an actor not in direct control whose relation is 2, the
pair is dropped - no ram, crush or push. R is found by its bytes (unique in all three exes); the pair function is the
one holding two `xor r8d,r8d ... call R; cmp eax,2; je` sites. The relation is computed like R (players +0xDA8/+0xDAC,
table and stride read from R). `fauna_ai_ally_contact_vehicles=1` keeps the contact with allied vehicles.

## Vitality on any chassis (0.7.0) - how it works

The engine ties the vitality extender to the foot chassis: its timer update (health and stamina regeneration, host side)
ends every tick with `dynamic_cast<eChassisFoot&>(entity->chassis)` - a *reference* cast, which throws `std::bad_cast`
for any other chassis - followed by `eChassisFoot::SetStaminaMovementModeLimit(limit)`. It gets there even without a
`{Stamina}` block (the empty movement_limits case still applies limit 2), so a unit with `{extender "vitality" {Health}}`
and `{Chassis "human_carrier"}` (the Carnifex), wheel or track was a fatal error on its first tick. GEM Fauna flips the
cast's throw flag (the `isReference` argument, 1 -> 0) and redirects the SetStaminaMovementModeLimit call to a wrapper
that skips a NULL chassis. The client-side path of the same function calls a base-class virtual every chassis has.
Game 1.068 fixed this in the engine (a pointer cast and a NULL test before the call), so there GEM Fauna only wraps the
call. Stamina limits still work on foot chassis; a non-foot chassis simply has no stamina speed limit. Finder: the
SetStaminaMovementModeLimit call inside the timer (the function longer than 0x200 bytes), preceded by
`mov rcx,rax ; xor r8d,r8d ; mov edx,ebx` and the `mov dword [rsp+0x20],1` within 0x50 bytes before it.

## Performance notes (0.6.3)

Nothing runs per frame unless a fauna is selected or in direct control. Then: the vehicle panel rows (widgets resolved
once per selection, bar redrawn and caption written only on change), the direct-control rows (text only on change,
icons only on a unit change), and the chassis speed wrappers (one cached per-def lookup for non-fauna calls). `is_fauna`
caches its answer per def (64-entry direct-mapped table). Orders, election, selection and bandages run on player
actions only; the over-head icon rule runs when the engine builds a marker name (one pass over the def's props). The
icon height rule runs once per drawn marker and frame: one pass over the def's props, a size test per prop and a
compare only for names of the right length; soldiers return before the pass. All debug logs are capped and off by default.

## Dodging bigger units (0.12.0)

Soldiers dodge vehicles through a crush scanner in the human FSM. The vehicle brain (which fauna run) has its own version:
the root state's "crush" transition. Its condition (called right after the root update's "not in direct control" test,
`and cl,3; cmp cl,1; je; mov rcx,rsi; call C` - unique) returns false for a unit with `{props "tank"}`, and otherwise
walks the units its sensor sees: a unit with `{props "tank"}` (tag compare B) that is moving (velocity call V) and whose
predicted path (crush/min_danger_zone_time / _length, the engine's danger-zone code) covers this unit makes it enter the
"crush" state, which drives it to a random point aside. Vanilla vehicles therefore flee only from moving tanks.

For a fauna, the condition's call is wrapped: while it runs, B answers yes for every unit and V answers "not moving" for
a unit that is no threat, so the engine skips it and keeps its own moving test, danger zone and flee state for the rest.
Threat = an actor, not a soldier, whose size is at least the fauna's size + `fauna_dodge_size_margin`. Size = N of the
unit's `{props "fauna_size<N>"}` (1-9, cached per def), else `fauna_dodge_default_size` (fauna),
`fauna_dodge_tank_size` (props "tank") or `fauna_dodge_vehicle_size`. Allies count only in direct control
(`fauna_dodge_allies=0`), since AI allies no longer contact AI fauna (0.11.0). `{props "fauna_no_dodge"}` opts a fauna
out. The fauna's FSM must have the vehicle "crush" transition (the vehicle FSM has it); the log says
`dodge: fauna ... runs the vehicle crush check` the first time it is evaluated for a fauna.

## Soldiers and small fauna (0.14.0)

A soldier gets out of the way of vehicles with the crush scanner of his root state: `Human::eHS_RootGeneric` holds an
`Actor::eCrushScannerVehicle`. Every tick the scanner walks the engine's list of moving units and their paths and asks
its virtual slot 4 whether a unit can run the soldier over; for a unit that can, it tests whether the soldier stands in
that unit's path (allies with a smaller margin) and, if so, makes him step aside. Slot 4 is 36 bytes, the same in the
game, the editor and the server: `test byte [unit+30h],8` (vehicle class) and not a chassis of type 7.

Fauna are vehicle class, so every fauna counted. A fauna that walks up to a soldier to fight him has a path that ends on
that soldier: he ran aside, again and again, and a soldier with a melee weapon never got to fight it.

The DLL replaces that one vtable slot. The engine's answer is asked first and stands, except for a fauna whose
`{props "fauna_size<N>"}` is below `fauna_soldier_flee_min_size` (default 3, so `fauna_size1` and `fauna_size2`): that
unit is no threat. What does not change:

- fauna of that size or bigger, and real vehicles;
- a fauna without a size prop (the default size of the dodge rule is not used here: no prop, no exemption);
- the scanner of the non-human root state (`Actor::eCrushScannerVehicleHuman` in `Actor::eAS_Root`): it has its own
  vtable and calls the engine function directly;
- what happens on contact. A size 1 or 2 fauna that does walk into a soldier still contacts him as before.

`fauna_soldier_flee_min_size=1` turns the rule off. The log says
`soldier flee: a soldier does not get out of the way of fauna ...` the first 8 times the rule decides.
`tests/soldier_flee_test.c` checks the rule on fake units with the real `dodge.c` and `fauna.c`.

## Foot fauna weapons off the engine FSM (0.15.2) - how it works

Report (Dec 16 2026): an AI carnifex (foot chassis, two devourers + claws, or a cannon + claws) snaps between
targets, takes its aim off before shots and never settles on one weapon; the same unit on a track chassis is fine.

The engine side, read in the 1.069 editor (`claude/gem-fauna-foot-fsm-multiweapon-aim.md` and the follow-up note):

- A foot-chassis fauna has an engine FSM (`{FSM "Animal"}` = a trimmed `human_fsm`). One FSM per unit; a soldier
  holds one weapon, a carnifex has two or three, and each weapon drives the machine on its own:
  - `eAimer::AimingState` (standing): requests `aim` (mode 1, priority 20) and answers 3 only while the current state
    carries the weapon's can-aim tag; otherwise 5, and `eAimer` slot 9 computes no aim at all -> the "aimed" flag of the
    weapon is lost, the aim IK is released after `RestoreIKTime`.
  - `eBulletShooter::FireNow`: each shot requests `fire` (owner label "fire") then `recoil` (priority 30);
    `stand_fire` -> `stand_recoil` -> transit `stand_aim`. While the owner label is "fire", requests labelled "none"
    (aim, rotate, move) are neither processed nor marked reached.
  - `eAmmo::Quant`: every reload requests `reload` (priority 35, beats everything) -> `stand_reload`, whose transit is
    `stand`: no aim tag, no can-aim -> every weapon back to 5 -> `aim` again (`stand_aim_prepare` -> `stand_aim`), and
    the weapon's aim time (`props +0x153C`) starts over.
  - `eChassisFoot::PerformRotate`: a body turn over 30 degrees needs `Request(mode 2, "rotate")` answered true; only
    `stand`, `stand_aim`, `stand_holdback_in` and `walk` carry `rotate`. While any weapon holds the FSM in fire / recoil /
    reload the body does not turn (small turns under the chassis threshold are applied directly).
  - The vehicle brain answers an aimer status 7 (target outside the bone arc) with an `eRotate` order towards the
    FIRST weapon in the list that says 7 - with three weapons on three targets, the order target flips.
- Devourers reload often and the three weapons fire out of step, so the FSM is pulled through those states all the
  time: aim 3 -> 5 -> 3 for every weapon, re-aim delays, stalled turns, order target flips. The can-aim tags written
  into `stand_fire` / `stand_recoil` on Dec 16 closed one gap (shots) and not the others (reload -> stand, rotate).
- Track / wheel / human_carrier fauna have no engine FSM: `eFsm::Request` returns 1 at once for them (`fsm+0x670`
  inactive) and `AimingState` answers 3 before any tag test. That is the behaviour the fix gives foot fauna.
- **Taking the `{FSM "Animal"}` block out of `40k_fauna.inc` is not an option** (tried Dec 18 23:31, editor crash at
  exe+0x6DE7FB in `eChassisFoot::RequestMode`): the `foot` chassis class answers its "uses an FSM" virtual (vtable
  +0x258, exe+0x6DF280) with a constant true and then reads the FSM's current state (`fsm+0x9F0`, NULL without a block)
  without testing the active byte. The no-FSM fallback in that code belongs to a sibling chassis class (second foot-type
  vtable exe+0xF64190, whose virtual answers false), not to `foot`. Hence the DLL route, which keeps the FSM.

What the DLL does (`src/fx/fsmweapons.c`), only for a fauna (fauna prop) whose FSM is active:

- `eAimer::AimingState` (5-byte entry hook): the engine's two non-FSM refusals are kept (`shooter` slot 9 false =
  burst in progress -> 5; `weaponry+0x86` disabled -> 5), the aimer's request flag is cleared as the engine does, then
  3. No `aim` request, no can-aim test, no moving-unit test (every mod fauna weapon carries `shoot_walking_manual`
  anyway, and a track fauna has none of these tests either).
- `eFsm::Request` (5-byte entry hook): a request whose caller name (the 4th argument, a static string:
  `eAimer::AimingState`, `eAimer::QuantHoldback`, `eBulletShooter::FireNow` / `Firing`, `eThrowingShooter::Firing`,
  `eAmmo::Quant`, `eWeaponry::WeaponPrepare`) starts with one of those class prefixes is answered 1 - what an inactive
  FSM answers for every mode - and never reaches the state machine. `eChassisFoot::*` (move, rotate, switch-move,
  movement type), `eFsmHandler::RequestIdle`, `eFsmRequest::Exec` / `eFsmRequestCommand::Execute` (scripts),
  `ePlayAnimation` and all human code pass through. Humans are never fauna.
- So the foot fauna's FSM only ever stands, walks, idles or dies; `stand` and `walk` both carry `rotate`, so the body
  can always turn; reload, fire and recoil run on the weapon's own timers as on a tank. Same effect as writing the
  aim / can-aim / fire / recoil tags on every stand and walk state of `fauna_fsm` ("test B" of Dec 16), but for every
  fauna FSM, and without data edits.

Finders: `AimingState` from its own name string (`find_cstr("eAimer::AimingState")` -> the `lea r9` -> `func_of`), and
its first instructions give the offsets (aimer->weapon +0x10, weapon->entity +0x90, weapon->shooter +0xB8 and its
slot 9, entity->fsm +0xDB8, the FSM active byte +0x670, entity->weaponry +0xDD8 and its flag +0x86, the aimer flag
+0xB0; identical bytes in the three 1.069 exes). `eFsm::Request` = the function that builds `"eFsm::Request - %s"`
and tests that active byte in its first 0x30 bytes (the exit-request helper builds the same string and does not).
The FSM -> owner entity offset (+0x690) is not in any of that code, so it is calibrated at run time: on the first
`AimingState` call of any unit with an active FSM (a human does), the one qword in the FSM equal to the entity; zero
or several matches = the feature stays idle and says so. Before calibration, and when it fails, both hooks pass
everything to the engine (all or nothing). Known limits: a fauna weapon tagged `rocketlauncher` would never fire
on a foot chassis (`FireNow` wants the FSM in an aim-tagged state for that tag); a weapon with `{states {prepare}}`
would never aim (`eWeaponry::Quant` decides status 8 by a tag test) - neither exists among the mod's fauna.

Test: `tests/fsm_weapons_test.c` (fake unit through both hooks: calibration, fauna / human / inactive FSM, which
callers are filtered); the offline check runs `find_fsm_weapons` on every exe and checks both prologues relocate.

## Small fauna count as infantry kills (0.15.0)

Fauna are vehicle-class units, so killing one was booked as a vehicle kill everywhere. Two places in the engine split a
kill into "man" and "vehicle", both by the victim's class bits (`[unit+0x30]`: bit 3 = vehicle, bit 2 = human):

1. **The kill credit** - `Actor`'s virtual at vtable `+0x1F8` (`eActor` and `eHuman` share the same code: game
   `exe+0x805FB0`, editor `exe+0x67FF30`, server `exe+0x618DB0` on 1.069), called on the killer with the dead unit:
   - it bumps the killer's own counters, `[[killer+0x1178]+8]` for a vehicle and `+4` for a man - the two numbers the
     kill-counter UI shows - and raises the counter event;
   - then it hands the kill to the experience award (vtable `+0x200`) with a fixed amount: **man 1**, def
     `{props "cannon"}` 10, `{props "tank"}` 15, **any other vehicle 5**. The award adds it to `[[killer+0x1178]+0xC]`,
     the veterancy experience (for a vehicle killer, split among its crew).
2. **The multiplayer statistics** - `Scene::Stats::eCasualtyProcessor` slot 4 (game `exe+0xA75450`, editor
   `exe+0x8F5920`, server `exe+0x8864C0`). On a destroy event it picks the block of counters by the same bits - the
   record's man block at `+0x0C`, the vehicle block at `+0x30`, each holding kills, ally kills, own, losses and one
   counter per damage kind - and then decides kill / ally kill / loss from the player bytes. This is what the
   multiplayer tabs show.

Both are hooked (the kill credit with a 5-byte inline hook, because the same code sits in two vtables; the statistics
with a vtable slot swap). For a fauna whose def has `{props "fauna_size<N>"}` with N at most
`fauna_kill_as_man_max_size` (default 3, so sizes 1, 2 and 3) the engine is handed, **for that one call**, a stand-in
unit whose class bits say "human" - carrying the real unit's player byte for the statistics. The engine itself then
books the man counter, the man experience and the man block, and everything else about the kill (who is credited, the
kill log, the events, the loss side) stays the engine's.

Nothing else of the victim is read on either path - the kill credit reads the class bits, the award the same bits, the
statistics the bits and the player byte - so no engine state is changed and the real unit is never written to. What does
not change: bigger fauna, fauna without a size prop, and every real vehicle; a unit that carries both class bits.

Because a fauna lost is classified by the same function, a small fauna of your own also counts in the infantry block of
the statistics (infantry lost), not the vehicle one.

The decision comes from the def's props only, so with the same payload every peer of a network game counts the same;
`fauna_kill_as_man=0` turns both hooks off. The log says `kill as man: ...` the first 8 times each rule decides.
`tests/kill_as_man_test.c` checks both rules on fake units with the real `kills.c`.

## Small fauna vault (0.16.0)

What it does: a fauna whose def has `{props "fauna_can_vault"}` (`fauna_vault_prop`) and a size prop `fauna_size1` or
`fauna_size2` (up to `fauna_vault_max_size`) vaults what a soldier vaults - the map objects whose obstacle type has
`{flag_vaultable}` in `obstacles.reg` (in the mod: `unbreakable_vaultable`, `building_vaultable`,
`small_building_vaultable`, `construction_vaultable`) - with the soldier's vault cost (5) and the soldier's rule that a
vault crosses within 45 degrees of straight on. Every other obstacle type keeps the fauna's own cost. In
`40k_fauna.inc` `fauna_size00` and `fauna_size01` give `fauna_size1`, `fauna_size02` gives `fauna_size2`.

How the engine vaults (1.069; editor offsets, game / server have the same code and are found by bytes):

- Every pather query has a context (ctx). Its constructor (editor `exe+0x75CD50`) calls SetProfile(ctx, unit's pather
  byte `+0xDB4`) `exe+0x75CE70` - ctx `+0xC8` = profile index, `+0xD0` = profile, ctx flags `+0xE8` bit `0x40` = the
  profile's `{CanVault}` (profile flags `+0xF0` bit 8) - and then the builder `exe+0x75CF90(ctx, unit)`, which keeps
  bit `0x40` only if the chassis has a vault animation (chassis vtable `+0xF8` returns a Tag: `getover_middle` for
  the foot chassis, `vault_frontflip` for the horse, an empty name for every other chassis). Nothing tests "is a
  soldier".
- The obstacle cost `exe+0x7401C0(ctx, dir, obstacle)`, 2 callers: type = types[obstacle `+0x3F`]. If the profile has
  CanVault and the type `{flag_vaultable}` (type `+0x20` bit `0x10`): blocked unless ctx bit `0x40`, a direction, a box
  shape, a cost for the profile, and a crossing within 45 degrees; else that cost. Otherwise the ordinary (crush) cost.
- Both callers (`exe+0x73EE70`, `exe+0x740510`) record a crossing as a vault link (kind 2) when ctx bit `0x40` is set
  and the type is vaultable - they do not look at the profile again. At such a link the move order (`Order::eMove`)
  calls the vault step `exe+0x78B8C0`: the chassis Tag; the animation's movement from the unit's animation holder
  (`[[unit+0xB0]+0x150]`, test `exe+0x44BA30`, at least 1e-5 horizontally); when close enough an
  `Order::ePlayAnimation` of the Tag's name - the animation's own movement carries the unit over. For a non-human unit
  ePlayAnimation plays it on the animation holder directly (the horse's path), not through the FSM. A failed step
  ends the move (`UNIT_MOVE.end.blocked_obstacle`).
- The direct-control collision step builds its own ctx (`human_tpc` for soldiers, no CanVault) and calls the builder
  itself, not through the constructor.

What 0.16.0 changes (3 call redirections + 1 for the log):

1. The constructor's call of the builder: after the engine's builder, a vault fauna gets ctx bit `0x40`. Checked: the
   fauna prop, the vault prop, a size prop 1..max (the bigger one counts), the borrowed profile exists and has
   CanVault, and the chassis' vault animation moves the unit forward - the vault step's own test, with the same
   function and threshold. A yes is kept per def (with its props signature, as `is_fauna`); a no is asked again next
   time, so a model that was not loaded yet does not switch vaulting off for good. A ctx with bit `0x40` whose
   profile has no CanVault can only come from here: that is the mark. The direct-control step's own builder call is
   not redirected, so a driven fauna is not let through fences by that step.
2. Both calls of the obstacle cost: for a marked ctx on a vaultable type, the engine's cost runs on a stack copy of the
   ctx that carries the borrowed profile (`fauna_vault_profile`, default `human`) and its index - the soldier's vault
   rule and cost. The real ctx is never written. On any other type the real ctx goes through: the fauna's own cost
   (bit `0x40` changes nothing outside the vault branch). The cost function reads only the ctx's collider bits,
   position, player, profile, index and flags, and never writes it.
3. The move order's vault step call: a failed vault of a fauna is logged (read-only).

The pather profile is looked up by name when it is first needed (the profiles are not loaded when the DLL starts) and
again if the profiles vector moves. No change to `PATHER.SET` or `obstacles.reg` is needed.

Mod side: put `{props "fauna_can_vault"}` on the unit, and give its animations a sequence named `getover_middle` whose
root movement carries the unit forward over the obstacle (for the soldier skeleton the mod has
`animation/human/[LV]/getover_middle.anm`; a fauna skeleton needs its own, e.g.
`{sequence "getover_middle" {File "vault"} {speed 1}}` in the unit's `Animations.inc`). Without it the log says
`... it does NOT vault (add a sequence named "getover_middle" ...)` and the unit paths around fences as before.

Simulation: decided from def props, the pather data and the animation data, the same on every peer. Log lines
(`fauna_vault_log=1`): which units may vault (first 8), each def's animation answer (24 defs), the first 12 vaulted or
refused crossings, failed vaults (16). `tests/vault_test.c` runs the real `vault.c` on a fake engine (40 checks; 16 of
16 mutations of the rules caught).

Not known yet (needs the game): whether the foot chassis carries a vehicle-class unit over the obstacle with the
animation's movement as it does a soldier; what the fauna's physics collider does with the fence while it passes;
whether the direct-control vault key reaches a fauna's control class (its executor uses the same marked ctx).

## Foot IK (0.17.0, solve of 0.17.1)

What the engine does (1.069, read from the three exes): a foot-chassis unit is placed by `eChassisFoot`'s placement method
at the terrain height under its origin with its up axis straight up (movement types 0 and 2); nothing looks at the ground
under the feet. Vehicles have a suspension (prismatic `suspension*` bones above `wheel*` bones, eased to the terrain
height under each wheel) and a body tilt; a foot chassis has neither. On a 15 degree slope the Hierophant's uphill feet
are 1.6 m in the ground and its downhill feet 1.9 m in the air.

What 0.17.0 adds: the legs of a unit whose model asks for it are bent every quant, right after the engine's animation
stage, so each marked foot keeps the height its clip gives it above the ground under that foot.

### Mod side: two kinds of bones in the skeleton

| Bone | Name | Where | Contains |
|---|---|---|---|
| marker, one per foot | `footik_<leg>` | child of the bone the sole is skinned to, at the point that touches the ground | `{Position x y z}` only |
| joint wrapper, 1 to 3 per leg | `footik_<leg>_<anything>` | wrapped around a leg bone that may bend, on the path from the body to the marker | only the bone it wraps (no matrix, never keyed by a clip) |

`<leg>` = letters and digits, no underscore, under 16 characters, different per leg (`fl`, `fr`, `hl`, `hr`). Lower-case
`footik_`. The three wrappers nearest the marker are used. Up to 16 legs per unit, up to 256 such units at once.

```
{bone "def-spine_008"
    {bone "footik_fl_1"                         ; thigh joint: wraps the bone that starts at the hip
        {bone "def-front_thigh_l"
            {Matrix34 ...}                      ; unchanged
            {bone "footik_fl_2"                 ; knee joint
                {bone "def-front_shin_l"
                    {Matrix34 ...}
                    {bone "footik_fl_3"         ; foot joint
                        {bone "def-front_foot_l"
                            {Matrix34 ...}
                            {bone "footik_fl" {Position -0.10 75.77 1.40}}      ; marker at the sole
                            ...
```

A wrapper turns the bone it wraps about that bone's own origin, so wrap the bone whose origin is the joint. The dll picks
the turning axes from the pose: the first joint lifts the leg (horizontal axis across the hip-to-foot line), the others
bend in the plane of the two segments they join. One or two wrappers work too (stiffer leg). Skin, volumes, clips and
script commands address bones by name and are not affected. The rig guide (Claude doc "Foot IK rig setup guide (GEM
Fauna)") has the step-by-step, the checks and the troubleshooting table; `mod_side\footik\hierophant\Skeleton.inc` is the
Hierophant's skeleton with its 16 new bones (192 -> 208 bones, the rest pose of every old bone unchanged) - it replaces
`entity\[40k]heavy_inf\tyranids\hierophant\T_hierophant\MDL\Skeleton.inc` and is NOT copied there by anything.

### Engine side

| What | How it is found | What the dll does |
|---|---|---|
| `eActor`'s constructor and destructor | the two functions that load the `eActor` vtable (RTTI); the destructor is the one vtable slot 0 calls | entry hooks through a stub that keeps the registers (`footik_stub.h`): a new unit is put on a waiting list and its skeleton looked at once, 30 quants later; units with a marker go on the unit list; the destructor takes a unit off both |
| the call that ends the animation stage | `"scene:quant.anim"`, the loop over the running animations, the call after it (game exe+0xA39F3E, editor exe+0x8B9198, server exe+0x84C013) | redirected: the engine's call runs, then the listed units are solved. GEM Cloth redirects the same call; whichever loads second chains to the first |
| `eBone::SetLocal` (double, quiet), `eBone::UpdateWorld`, the terrain height query, the quant length (ms) | byte patterns, each unique in the three exes | called / read only |

Per leg and quant: the clip pose is rebuilt from the bone locals with the wrappers at identity; the wanted height is
`terrain(marker.xy) + the marker's animated height above the body's base plane`, limited to `footik_max_reach_m` (and 35% of
the leg length) from where the clip has the foot. The marker is then moved straight up or down to that height with the
smallest joint turns that do it (0.17.1): least squares over the turns of all the leg's joints, where a knee or ankle
turning off its own bend axis (the normal of the two segments it joins) costs twice as much as turning about it. It is
taken in 6 equal steps from the clip pose plus 2 closing steps, each one 3x3 linear solve - no search, nothing accepted
or rejected, no early exit, nothing remembered between quants. If a joint would pass `footik_max_angle_deg` the foot is
moved by the largest share of the way that keeps every joint inside it. Every wrapper is eased from the matrix it holds
by at most `footik_speed_deg` x quant length and written with `SetLocal` only when it changes. On flat ground nothing is
written. The legs go back to the clip pose while the unit's origin is more than `footik_off_ground_m` from the terrain; a
unit whose up axis leans more than 60 degrees is left as it is. A leg with one wrapper swings about the hip.

What the foot does and does not do: it does not move sideways (0.17.0 let it drift up to 0.8 m); a foot the clip lifts
stays that high above the ground under it; the sole turns with the leg (Hierophant, 15 degree slope: up to 15 degrees
walking, up to 21 on a slope with bumps), it is not held at the clip's angle.

Why the 0.17.0 solve was replaced (measured, the Hierophant's clips played at 30 quants a second on a 15 degree slope
by the real core on the fake engine): 0.17.0 minimised a weighted goal (height, sideways drift, sole direction, small
angles) with 10 damped least-squares iterations from zero. On flat ground and in the walk it was mostly right. In the
turn clip the hind legs - thigh and shin folded sharply, the foot tucked under the hip - have two leg shapes that score
almost the same, and the best one changes with the clip pose: the joint targets went from (2, 34, -22) to (15, -3, 3)
to (23, -17, 2) degrees within 3 quants and back 10 quants later. Starting the search from the last answer, a
stay-near-the-last-answer term and a fixed-step solver did not remove it: the goal itself has the two answers.

| 7 scenarios: walk x3, turn x2, idle, melee; 15 degree slope, with and without bumps | 0.17.0 | 0.17.1 |
|---|---|---|
| planted foot off the ground, worst | 1.06 m | 0 cm |
| lifted foot off its animated height, worst | 1.07 m | 0 cm |
| foot inside the ground, worst | 1.02 m | 0 cm |
| joints moved by the solve, largest change in one quant | 9.0 m | 1.1 m (the melee clip; walk 0.3 m, turn 0.6 m) |
| changes above 0.2 m in one quant | 304 | 152 |
| acceleration added to the foot, rms / worst | 23 / 1392 m/s2 | 3.9 / 132 m/s2 (the clips' own: 130 to 620) |

Halving the quant halves 0.17.1's largest change per quant (turn clip: 57 cm at 33 ms, 17 cm at 8 ms); 0.17.0's stayed
at 9 m at 33 and 17 ms. Part of 0.17.0's foot error was its limits, not the jumps: the 3 m reach left the front feet 0.4 m
in the ground walking up 15 degrees, and at 120 degrees a second the easing was the largest remaining source of jolts
once the target was steady - hence the new defaults.

Effects outside the legs: hit volumes follow their bones (the engine rebuilds a volume when its bone's change counter
moved, so volumes on leg bones are where the legs are drawn). The unit's path obstacle is built from the entity's
placement, not from bones, and the pather is not touched. Bridges and objects are not ground: the height comes from the
terrain heightmap. The body still stands level, so low parts can dip into a hill (Hierophant facing up 15 degrees: cannon
arm tips 0.3 m in the ground).

### What was checked, and what was not

- `tests/footik_core_test.c` (the real `footik_core.c`, fake bones laid out like `eBone`, the Hierophant skeleton in three
  clip poses): flat ground = 0 writes; 15 degree slopes uphill / downhill / across, with standing and lifted feet: height
  error and sideways move 0.00 units, no writes once settled, first-quant step = the speed limit; 2 joints and 1 joint;
  the solve alone (-4 m .. +4 m: height, sideways and segment lengths exact to 5e-5 units; a 20 degree joint limit gives
  a share of the move; a 0.01 unit nudge of the input moves the solved joints by 0.012 units); a moved, turned and 1.5x
  scaled root; a 40 degree slope stops exactly at the reach limit.
- `tests/footik_clip_test.c` (0.17.1; fixture `tests/footik_clips.bin`, the walk and turn clips at 30 quants a second,
  body walking 3.3 m/s or turning 12.7 degrees a second): flat ground = 0 writes over the whole clip; on a 15 degree
  slope along / across / with bumps: planted and lifted feet 0.0 cm off, 0.0 cm in the ground, joints moved by the solve
  change by at most 36 cm in one quant (limit 100), acceleration added to the foot at most 97 m/s2 (limit 150).
- `tests/footik_units_test.c` (the real `footik.c`): hook order, the 30-quant wait, units without markers or without a
  skeleton, the engine's call run once per quant, the off-ground rule, a quant length of 0, a model that loses its
  markers, the destructor, the ini numbers.
- `tests/footik_stub_test.c`: the entry stub's bytes executed - 4 register arguments (integer and float) and 3 stack
  arguments arrive at the hooked function unchanged although the callback overwrites every volatile register.
- The finders (`FX_TEST`) on game / editor / server 1.069: every address found, and equal to the ones read by hand.
- In the editor (the mod's author, 0.17.0, Dec 30): the dll loads, the finder line shows the addresses read by hand, the
  end-of-animation call is "already redirected by another dll: chained" (GEM Cloth), foot IK ON, and the Hierophant's
  feet follow the ground - with glitches during animations, which 0.17.1 answers. So a wrapper no clip keys does keep
  the local the dll wrote, and lower-case `footik_` names are found.
- 0.17.1 itself is NOT run in the game or the editor. Open: how the new solve looks while walking and turning (the
  numbers above are from clips played offline; blends between clips, `{smooth}`, were not simulated); the quant length
  the game really runs at (33 ms assumed; the solve was also run at 17, 8 and 4 ms); a wrapper whose bone flag 0x4 is
  still clear cannot be written (GEM Cloth saw that on a freshly spawned unit; the solve tries again every quant and
  the debug line says so); the look of a dying or dead unit on a slope; cost with many units (a walk through the bone
  tree and, per leg, up to 16 small linear solves per quant - 2 passes of 8 - or about 250 when a joint limit binds).

## History
- 0.18.1 - Dec 31 2026: **healing costs 1 ammo per wounded fauna** (`fauna_resupply_heal_cost`), inside the engine's own
  squad price. The three hooks of 0.18.0 that un-greyed a zero-price button are gone, `core.c` is 0.17.1's again.
- 0.18.0 - Dec 31 2026: **conquest Resupply heals fauna.** New `src/fx/resupply.c`, `tests/resupply_test.c`, ini key
  `fauna_resupply_heal`. Game only: 1 call redirect (squad resupply) and, since 0.18.1, 1 entry hook (squad price). Every
  other finder answers as in 0.17.1 on the three exes. 0.17.1's versions of the changed files are in
  `_backup\gem_fauna_0.17.1_before_resupply.zip`.
- 0.17.1 - Dec 30 2026: **foot IK: steadier leg solve.** `footik_core.c`: the weighted search of 0.17.0 (which could jump
  between two leg shapes from one quant to the next - Hierophant hind legs, turn clip, on a slope) is replaced by a
  direct solve that moves the foot straight up or down with the smallest joint turns; the ground is read a second time
  under the solved foot (this matters for a one-wrapper leg, whose foot shifts sideways as the leg swings). Defaults:
  `footik_speed_deg` 120 -> 240, `footik_max_reach_m` 3.0 -> 5.0, reach cap 30% -> 35% of the leg. The debug line prints
  how far each joint and the sole are turned. New `tests/footik_clip_test.c` + `tests/footik_clips.bin` (whole clips);
  `footik_core_test.c` adapted. No new patch, no change to the hooks, the rig convention or the mod side.
  0.17.0's files are in `_backup\gem_fauna_0.17.0_before_stable_solve.zip`.
- 0.17.0 - Dec 30 2026: **foot IK.** Units whose model has `footik_<leg>` marker bones and `footik_<leg>_<n>` wrapper
  bones get their legs bent after the animation stage so every marked foot keeps its animated height above the ground
  under it. New `src/fx/footik.c`, `footik_core.c`, `footik_stub.h`; `tests/footik_core_test.c`, `footik_units_test.c`,
  `footik_stub_test.c` (+ `footik_fake.h`, `footik_hiero_data.h`); `mod_side\footik\hierophant\Skeleton.inc`; ini keys
  `footik`, `footik_speed_deg`, `footik_max_angle_deg`, `footik_max_reach_m`, `footik_off_ground_m`, `footik_debug`.
  3 new patches: 2 entry hooks (`eActor` constructor / destructor) and 1 call redirect (end of the animation stage).
  First version built with zig (0.17.1, `python -m ziglang`) on the host; not run in game.
- 0.16.0 - Dec 20 2026: **small fauna vault fences and low walls.** A fauna with `{props "fauna_can_vault"}` and
  `fauna_size1` / `fauna_size2` (`fauna_vault_max_size`) gets the vault bit on its path queries (the constructor's
  builder call) when its chassis has a forward-moving vault animation; both calls of the obstacle cost judge
  vaultable types for it on a copy of the query with the `human` profile (`fauna_vault_profile`). The engine's own
  vault links, move order and animation do the rest. New `src/fx/vault.c`, `tests/vault_test.c`, ini keys
  `fauna_vault`, `fauna_vault_prop`, `fauna_vault_max_size`, `fauna_vault_profile`, `fauna_vault_log`.
  `tests/stub/windows.h`: `InterlockedExchange` declared (the Windows-target syntax check stopped at crashlog.c
  since 0.14.9). `src/fx/contact.c`: the three `CrushInfo ci` locals start zeroed (zig 0.17's clang turns
  `-Wuninitialized-const-pointer` into an error under `-Werror`; no change in behaviour). Built with zig 0.17.1
  (`-Werror` clean); not yet run in the game.
- 0.15.2 - Dec 19 2026: **foot fauna weapons off the engine FSM.** A fauna with a foot chassis and an active FSM
  gets the weapon side of a unit without one: `eAimer::AimingState` answers 3 (after the engine's own shooter /
  weaponry refusals) and the FSM requests of `eAimer` / `eBulletShooter` / `eThrowingShooter` / `eAmmo` / `eWeaponry`
  are answered 1 without reaching the state machine (two 5-byte entry hooks). Cause of the Dec 16 "snapping carnifex":
  two or three weapons driving one soldier FSM (aim / fire + recoil / reload -> stand) so every weapon's aim status
  flickered, reload of any weapon re-started every aim, body turns over 30 degrees waited for a `rotate` state and the
  brain's eRotate target flipped between weapons. New `src/fx/fsmweapons.c`, `tests/fsm_weapons_test.c`, ini keys
  `fauna_fsm_weapons`, `fauna_fsm_weapons_debug`. Not yet run in the game.
- 0.15.1 - Dec 18 2026 (code review): **the two per-def caches can no longer hand out another def's answer.**
  `is_fauna` keeps "is this def fauna" in a 64-slot cache and `def_size_info` keeps a def's size / never-dodge / tank
  props in another. A slot was several fields (`{def, yes}`, `{def, size, never, tank}`) written one after the other,
  and `is_fauna` runs on two threads (the simulation, and the UI for the panels and the squad strip): a thread that had
  just matched the def of a slot could read the answer the other thread was writing there for a different def. One
  call then saw a fauna as a vehicle or the reverse - on one machine only, so in a network game also a way to
  desync. A slot is now one 64-bit word (the def pointer with the answer packed into its unused bits) that is read
  once and written once. Nothing else changes: same answers, same slots, no new ini key. New
  `tests/def_cache_test.c`: 400 defs on the 64 slots, then two threads on two defs that share a slot - the 0.15.0
  code gives hundreds of thousands of wrong answers there in two seconds, 0.15.1 none.
- 0.15.0 - Dec 17 2026: **small fauna count as infantry kills.** A fauna with `{props "fauna_size1..3"}`
  (`fauna_kill_as_man_max_size`) is booked as a man kill instead of a vehicle kill in both places the engine splits
  kills: the killer's kill counter and veterancy experience (`Actor`'s kill credit, 5-byte inline hook) and the
  multiplayer statistics tabs (`Scene::Stats::eCasualtyProcessor` slot 4, vtable hook). Bigger fauna, fauna without a
  size prop and real vehicles are unchanged. New `src/fx/kills.c`, `tests/kill_as_man_test.c`, ini keys
  `fauna_kill_as_man`, `fauna_kill_as_man_max_size`. The orphan 0.14.9 files (`src/fx/wtrace.c`,
  `tests/weapon_trace_test.c`, withdrawn and built by nothing) are still in the folder.
- 0.14.8 - Dec 13 2026: clean-up after 0.14.7 worked in game, and the stamina bar.
  - **Stamina bar / direct-control stamina row only for fauna whose def has a vitality `{Stamina}` block**
    (`fauna_stamina`, `find_stamina_block`). The engine gives every unit 100 / 100 without one, so 0.14.7 showed a
    stamina bar for every fauna. `fauna_stamina_bar=0` works again (0.14.x read the key and did nothing with it).
  - Hook originals: `install_contact`, `install_ally_filter`, the dodge, sprint, head icon, squad leader and auto
    bandage installers kept the engine's original in a local and stored it after the hook was live, so a thread that
    reached the hook in between would have called NULL - or, for the ElectLeader entry hook, ElectLeader's own hooked
    entry, i.e. itself. Each installer now gives `redirect_call` / `vt_hook` / `install_jmp5` the hook's own original,
    filled before the code is changed. Only matters if game threads already run while the DLL starts.
  - Direct-control collision step: the can_crush rule is read before the step is hooked (before, the first steps
    could let a fauna into every object).
  - Taken out: the 0.14.2 simulation switch, the 0.14.3 hand-over and the probe (`fauna_dc_simulate`, `fauna_dc_ram`,
    `fauna_dc_probe` are no longer read; see "What stayed"), `fauna_dc_crush_objects=2`, `fauna_auto_bandage_who=legacy`
    (both now mean the default), the "new since 0.12.3" log block, the `gem_iconheight.dll` check. `fauna_dc_trace`
    now defaults to 0. `src/fx/sqview.c` is still not built (since 0.12.2) and can be deleted.
  - Tests: `tests/stamina_bar_test.c` (new); `tests/crush_rule_test.c` lost the sections of the removed code and got
    one for the collision step and the hooks' originals; its fake collider profile was 16 bytes for a 0x88-byte
    profile (ASan found it once the layout moved).
- 0.14.7 - Dec 12 2026: 0.14.6's fix did not switch on in game - `fauna keeps its collider OFF (engine code not
  recognised)`. Its finder took the first vtable slot this DLL had already replaced (the sprint hooks, 44 and 45) for
  the end of the eChassisFoot vtable and never reached the control-mode handler in slot 64. Replaced slots are passed
  over now (`is_code`), also in the walk for the step function; the offline check replays the in-game order of hooks.
- 0.14.6 - Dec 12 2026: **a fauna keeps its own collider profile** (`fauna_keep_collider=1`). The engine's foot
  chassis replaces a unit's collider by `human_tpc` / `human` (by name) on every change of the control mode, so a
  fauna that was driven once could start no contact with soldiers, objects or other fauna any more - found with the
  0.14.5 trace (`collider filter fauna->other no` on every line of a driven carnifex). `fauna_dc_ram` now defaults to
  0 (the engine's contact step does it); trace lines name both collider profiles; log lines up to 1535 characters.
- 0.14.5 - Dec 12 2026: the contact trace follows a pair with a fauna on either side (0.14.4 only looked inside the
  fauna's own contact step; the engine may handle a soldier - fauna pair in the soldier's), soldiers under AI too, and
  says how often the pair function sent contact events and how often this DLL's ally filter dropped the pair. Probe
  line: soldiers among the candidates, pairs with soldiers, volumes the collision step tested. Diagnostics only: the
  cause of the missing fauna - soldier / fauna - object contacts is still not known.
- 0.14.4 - Dec 12 2026: contact trace (`fauna_dc_trace=1`): `dc trace:` / `ai trace:` lines say for a fauna's
  contact candidates what the other entity is and where the engine's contact code ends for it (`find_dc_trace`,
  `trace_cand`, `fx_vol_step` in `src/fx/contact.c`). Diagnostics only. The direct-control ram no longer hands over
  objects without an obstacle type (0.14.3 gave the melee checker dummies extra contacts). 0.14.3's log: the
  hand-over works, but the collision step met no map object in 70 s, and the engine's own step had candidates on
  every frame and made no contact.
- 0.14.3 - Dec 12 2026: direct-control ram. 0.14.2's probe showed a driven fauna simulated and still without a
  single contact pair. The collision step now always looks at the volumes in front of a fauna in direct control
  (pre-test answered blocked, `fx_step_cost`), and the objects it does not push the fauna out of are handed to the
  engine's contact candidate handler after the chassis step (`fx_foot_step`, `find_dc_ram` in `src/fx/contact.c`).
  ini `fauna_dc_ram=1`, `fauna_dc_probe=1`; `fauna_dc_simulate` now 0. The crush log no longer spends its lines on
  objects without an obstacle type (the mod's melee checker dummies). Not built or run in game by its author.
- 0.14.2 - Dec 6 2026: a fauna in direct control gets contact events. The engine does not simulate a vehicle-class
  unit on a foot chassis without an order, so in direct control its contact step never ran: nothing it walked into
  got `{on contact}`, and neither did the fauna. `eActor::NeedSimulation` (vtable slot 31) now says yes for a fauna
  in manual control and the collision step switches the simulation on through the engine's update function
  (`find_dc_sim`, `fx_need_sim`, `dc_sim_step` in `src/fx/contact.c`); ini `fauna_dc_simulate=1`. New `dc probe:` /
  `dc simulate:` log lines. Not built into a launcher between 0.14.1 and this.
- 0.14.1 - Dec 6 2026: direct control - a fauna is only let into the objects its pather class can crush. The wrapper
  of the collision step's volume test asks the engine's `can_crush` rule per object (`find_crush_info`,
  `crush_answer` in `src/fx/contact.c`); before, every object was let in once the step found the target blocked, which
  since 0.11.0 means the objects the class can not crush: a controlled fauna walked through walls and wrecks and
  nothing broke. `fauna_dc_crush_objects`: 1 = by class (new meaning), 2 = every object (old), 0 = none. New crush log
  (`crush: ...` lines: props, obstacle type, cost for the class, the `can_crush` answer, whether contact events are
  sent). The first-8 contact lines no longer repeat the same object. No change for AI-controlled fauna.
  `tests/crush_rule_test.c`.
- 0.14.0 - Dec 6 2026: soldiers do not get out of the way of small fauna. The soldier crush scanner's threat test
  (`Actor::eCrushScannerVehicle` slot 4, vtable hook in `src/fx/dodge.c`) answers no for a fauna with `fauna_size1` or
  `fauna_size2`; ini `fauna_soldier_flee_min_size=3` (1 = off). Reason: soldiers kept running away from small fauna as
  if they were vehicles, so melee soldiers never fought them. The size and never-dodge prop Tags are now built once for
  both size rules (`size_tags_init`). Finder found in game, editor and server 1.069; `tests/soldier_flee_test.c`
  (30 checks) passes. Not run in game yet.
- 0.13.1 - Nov 30 2026, local build by Alex: everything since the released 0.12.3 in one dll = 0.12.5 (who
  bandages by itself) + 0.13.0 (over-head icon height), and each of the two can be switched back to what 0.12.3
  does: `icon_height=0`, and the new `fauna_auto_bandage_who` = `all` (default, the 0.12.5 rule) /
  `no_direct_control` (the 0.12.4 rule) / `legacy` (the 0.12.3 test). The start-up log ends with a
  `---- new since 0.12.3 ----` block: one `[ON ]` / `[off]` line per new behaviour with its ini key.
  `tests/autobandage_gate_test.c` checks the three rules on fake units. Nothing else changes.
- 0.13.0 - Nov 30 2026, local build by Alex on 0.12.3 (never released; in 0.13.1): the over-head marker's height from a def prop
  `iconheight_<N>` (`src/fx/iconheight.c`, ini `icon_height`, `icon_height_prop`, `icon_height_default`), any
  non-human unit; first use the Knights, whose marker sat between the legs. It is GEM IconHeight 0.1.0 folded in
  (that dll worked in game the same day; it leaves the payload). Nothing else changes: with `icon_height=0` the dll
  patches exactly what 0.12.3 patches. Tests: `fx_test` has an "icon height finders" line (required on the game and
  editor exes), `tests/headicon_gate_test.c` two more cases (an `iconheight_` prop is never a marker name),
  `tests/iconheight_test.c` (the rule and the stub on fake objects through a harness that plays the engine code
  around the site; finder + patch + "second patch refused" on the mapped exes) and `tests/run_e2e.bat` (the built
  dll in a host exe that carries a copy of the site, alone and with gem_iconheight.dll in both load orders).
- 0.12.5 - local build by Alex (Nov 27 2026; never released; in 0.13.1): every fauna uses bandages by itself, a human player's and one in
  direct control too. The auto bandage skipped a unit whose brain flags bits 0-1 were 1, meant as "in direct
  control"; the engine sets that value on every unit of a human player (0 for a bot's), so in multiplayer and
  conquest only bot fauna bandaged themselves. The test is removed (0.12.4, never run, replaced it with the chassis'
  manual flag). Nothing else changes. Simulation: in multiplayer the host / server decides, so they need this build.
- 0.12.3 - Nov 23 2026: the 0.12.2 rule made ready for release. The `icon_` prop is read from the def on every marker
  build, as up to 0.12.1, instead of from 0.12.2's per-def copy (keyed by the def's address and never cleared: a
  reloaded def or a reused address kept the old icon, and two threads could not share it safely). The `LOCAL BUILD`
  log line is gone. `tests/headicon_gate_test.c` has three more cases (a def whose `icon_` prop is renamed or removed).
  Offline: finders ALL FOUND on the 1.069 game, editor and server exes, Windows-target check with no warnings, gate
  test 22 of 22. Untested in game.
- 0.12.2 - local build by Alex (Nov 22 2026), never released: the over-head marker rule works for any
  non-human unit whose def has an `icon_` prop, not only fauna (first use: a tank-class gun shown as a cannon,
  `icon_sm_cannon`). Same alive / non-human gate as `is_fauna`; the prop lookup is cached per def. Log banner line
  `LOCAL BUILD ...`. Nothing else changes. Windows test runner `tests/run_offline_check_win.py` (zig cc; finders
  against the exes, `tests/headicon_gate_test.c` for the rule). Untested in game.
- 0.12.1 - game 1.068 (works on 1.067 too; no change in behaviour). That update moved things the finders had fixed:
  the foot chassis got a virtual in the middle of its vtable and a 4-byte field before its request "kind"
  (SetMovementMode slot 44 -> 45, kind +0x468 -> +0x46C), `Inventory::eOperation` went from 11 to 16 virtuals (the
  UseItem process step is slot 14 instead of 9), network commands got two virtuals before "set target" (slot 5 -> 7),
  and the vitality timer keeps `this` in rsi instead of rdi. 0.12.0 therefore lost the sprint, the direct-control
  contact, the stamina bar, the bandages and the automatic bandage on 1.068. The step and the set-target slot are now
  found by their code, the register and field distances are no longer assumed. 1.068 also casts the chassis to a
  pointer in the vitality timer and skips a non-foot chassis itself, so "vitality on any chassis" no longer patches the
  cast there (log: `this game build skips a non-foot chassis itself`); the limit call is still wrapped.
- 0.12.0 - AI fauna get out of the way of bigger moving units (size props), through the vehicle AI's crush reaction
  (`fauna_dodge*`).
- 0.11.0 - direct control: the soldier collision step tests obstacles with the fauna's own pather class instead of
  `human_tpc`, so a fauna passes what its obstacleID passes (`fauna_dc_pather`); log of what pushes a controlled fauna
  back. AI-controlled fauna no longer contact allied units (`fauna_ai_ally_contact*`).
- 0.10.1 - direct-control HUD: the stamina row showed the engine's speed text between stamina changes (the engine
  rewrites that row every frame; GEM Fauna only wrote it on change since 0.6.3) - now written every frame, stamina only.
- 0.10.0 - AI-controlled fauna use a bandage by themselves below 50% health (`fauna_auto_bandage*`); the interaction
  events `start_healing` / `stop_healing` are called on a fauna healed by a bandage (`fauna_healing_event_*`).
  Cleanup: one `calls_to` helper for call-site scans, `fauna_use_bandage` reports whether it used one.
- 0.9.0 - direct control: foot-chassis fauna walk into soldiers and objects (ram / crush) instead of being pushed back
  by the soldier collision step (`fauna_dc_contact`, `fauna_dc_crush_objects`).
- 0.8.0 - over-head marker from a def prop `icon_<name>` (replaces icon_vehicle(faction) for fauna, no faction part);
  the 0.6.0 `squad_view_` prop (wrong icon) is removed.
- 0.7.2 - an exhausted fauna drops out of sprint at once (the stamina limit change is committed for fauna, whose FSM
  never applies it; before, it sprinted on until its next move); the speed row of the vehicle panel is hidden for fauna
  (`fauna_hide_in_vehicle_panel`, default `pnl_speed`).
- 0.7.1 - fix: the stamina bar (vehicle panel and direct-control HUD) was gone in 0.7.0 - the stamina fields are found
  through the call the vitality patch redirects, so they are now looked up before the patch.
- 0.7.0 - vitality on any chassis: the vitality timer's foot-chassis reference cast no longer throws, so `{extender
  "vitality" {Health}}` works with human_carrier/wheel/track chassis (Carnifex). Simulation; every MP peer needs it.
- 0.6.4 - crash log: C++ throws are logged with the thrown type and message (engine errors), up to 40, with a
  16-frame chain. Diagnostics only.
- 0.6.3 - cleanup: per-def fauna cache, vehicle-panel widgets resolved once per selection, captions and direct-control
  texts written only on change, sprint debug log off by default. Behaviour unchanged from 0.6.2.
- 0.6.2 - fauna chassis mode/speed changes are committed right away (their FSM never commits them), so the sprint
  request from direct control and from the double-click actually applies; debug log adds the commit lines.
- 0.6.1 - sprint fix: the fauna foot chassis keeps the sprint request (double-click run, Shift in direct control) instead
  of the vehicle brain's normal speed; sprint debug log. Direct-control HUD shows health and stamina for fauna instead of
  fuel and speed. Patterns pass offline on game, editor, server.
- 0.6.0 - double-click sprint for any fauna (also alone / in walk mode); over-head icon from a def prop
  (`squad_view_<file>`, `squad_view_leader_<file>`; extra squad_view files loaded); stamina bar row in the vehicle panel
  (stamina itself is a vitality `{Stamina}` block in the def - see above). Patterns pass offline on game, editor, server.

- 0.5.1 - fauna bandages in multiplayer: the host uses the bandage and sends the inventory change and the new health
  with the engine's `eInventoryRemoveCommand` / `eUseMedkitCommand` (the latter wrapped to accept fauna targets).
- 0.5.0 - fauna bandages: double-clicking a bandage in a fauna unit's inventory uses one and heals
  `fauna_bandage_heal_percent` (15) % of max health (`fx/bandage.c`); patterns pass offline on game, editor and server.
- 0.4.0 - cleanup after the working 0.3.4 (behaviour unchanged): removed the two hooks the log showed never firing
  (0.3.1 SetSelected wrapper at the select-leader call sites, 0.2.1 SquadOf wrapper - the one hook that set a leader from
  a local mouse action); box create deselects through SetSelected as well, so a first box no longer deselects twice;
  SetSelected is optional (its absence no longer turns leader election off); one member-vector offset (checked against
  the box select's); pace reaches up to 64 members (was 16); clearer election log labels; the 0.3.2 "not fauna"
  diagnostic only with `ui_debug=1`.
- 0.3.4 - first box over loose fauna selects the new squad's leader (wrapper of the create-squad command constructor in
  the box select). Confirmed working in the editor 2026-10-29.
- 0.3.3 - a squad's first fauna leader, if selected, leaves only itself selected (inside fx_elect_leader).
- 0.3.2 - diagnostic: why a vehicle in the panel is not fauna (props listing).
- 0.3.1 - leader-only selection right when a fauna squad is created from a box selection (SetSelected wrapper at the
  two select-leader call sites, found by pattern in all three exes).
- 0.3.0 - merged onto the 0.2.3 cleanup tree (engine.c, fauna.c, ui.c, tests, ini as cleaned up; squads.c before
  ui.c in the unity file since ui.c owns squad_debug). ElectLeader hooked at its entry (all callers); forced first-member leader for a leaderless fauna squad whose
  members are not yet operatable, never during re-validation; ScriptExt 0.8.1 patch.c; IsVehicle redirect through
  redirect_call.
- 0.2.2 - every ElectLeader call site is hooked (3 per exe): the third one is the squad_create command (editor unit
  tool / in-game create-squad on a selection), which elected the new squad's leader itself and got NULL for fauna.
- 0.2.1 - leaderless fauna squad gets its leader at the first box-select (SquadOf wrapper); log line when the engine
  election finds nobody eligible.
- 0.2.0 - fauna followers keep their formation slot (`fx/follow.c`); patterns pass offline on game 6AB3DCC7,
  editor 6AB3DD83, server 6AB3DD21.
- 0.1.0 - first standalone build: ScriptExt 0.7.0 fauna/ui/squads modules unchanged, new init and ini
  (`[fauna]` section, `gem_fauna.ini` / `gem_fauna.log`), no dbghelp proxy, no script/event code.
