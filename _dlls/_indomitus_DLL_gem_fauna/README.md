# GEM Fauna 0.14.0

Engine extension DLL for Call to Arms: Gates of Hell (GEM, 1.067) that makes **fauna** - vehicle-class units whose def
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
| interaction events on a bandage heal, like a soldier being healed: `start_healing`, then `stop_healing` 3 s later (for the healing marker in the fauna's interaction script) | `fauna_healing_event_seconds=3`, `fauna_healing_event_start`, `fauna_healing_event_stop` | every peer (visual) |
| double-click run makes a fauna sprint (the "Fast" entry of its chassis), also out of a squad and in walk mode | `fauna_double_click_sprint` | simulation |
| the sprint request sticks on the fauna's foot chassis: double-click run, and **Shift in direct control** (stamina still limits it) | `fauna_sprint`, `fauna_sprint_debug` | simulation |
| direct-control HUD: health and stamina rows (human view icons) instead of fuel and speed for fauna | `fauna_dc_hud`, `dc_health_icon`, `dc_stamina_icon`, `dc_vehicle_icon_1/2` | local (game, editor) |
| over-head marker (the shield) picked by a def prop: `{props "icon_<name>"}` -> `interface/scene/squad/icon_<name>_00/_01/_02` (no faction part); any non-human unit, fauna or vehicle (0.12.2; fauna only before) | `fauna_head_icon` | local (game, editor) |
| height of that marker from a def prop: `{props "iconheight_<N>"}` = N units above the unit's origin instead of the engine's 80 (any non-human unit; e.g. a tall walker); was the separate GEM IconHeight 0.1.0 | `icon_height`, `icon_height_prop=iconheight_`, `icon_height_default=80` | local, display only (game, editor) |
| stamina bar in the vehicle panel (`bar_stamina` / `txt_stamina` / `pnl_stamina`) for fauna with a vitality `{Stamina}` block | `fauna_stamina_bar`, `stamina_bar_name`, `stamina_text_name`, `stamina_panel_name` | local |
| direct control (foot chassis): a fauna walks into soldiers (ram / run over) and objects (crush) instead of stopping at their edge like a soldier; obstacles are tested with the fauna's own pather class (its obstacleID), not the soldier's | `fauna_dc_contact`, `fauna_dc_crush_objects`, `fauna_dc_pather` | **simulation** |
| AI-controlled fauna do not contact (ram / crush / push) allied units - enemies and neutrals only | `fauna_ai_ally_contact`, `fauna_ai_ally_contact_vehicles` | **simulation** |
| AI fauna get out of the way of bigger moving units (`{props "fauna_size<N>"}`), like soldiers dodge vehicles | `fauna_dodge*`, `fauna_size_prop` | **simulation** |
| soldiers do not get out of the way of small fauna: `fauna_size1` and `fauna_size2` no longer make a soldier run aside like a vehicle does (0.14.0) | `fauna_soldier_flee_min_size=3` | **simulation** |
| `{extender "vitality"}` (Health) on a wheel/track/human_carrier chassis no longer kills the game (any unit, not only fauna) | `vitality_any_chassis` | **simulation** |
| diagnostics | `crash_log`, `ui_debug`, `fauna_sprint_debug` | - |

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
src/fx/crashlog.c   vectored exception log, ExitProcess/TerminateProcess IAT trace
src/fx/headicon.c   find_head_icon / install_head_icon: the over-head marker name builder (entry hook), icon_<name> prop
src/fx/iconheight.c find_icon_height / install_icon_height: the marker's height add in the eButtonActor update
                    (`addss xmm0,[80.0]` -> call stub), iconheight_<N> prop
src/fx/dodge.c      find_dodge / install_dodge: the vehicle brain's crush condition by size (AI fauna dodge bigger
                    units); find_soldier_flee / install_soldier_flee: the soldier crush scanner's threat test (0.14.0)
src/fx/main.c       init order: tag ctor + prop cond -> squads (sim: elect, formation) -> pace + sprint -> vitality -> bandages -> UI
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
row 2 the stamina icon and "cur / max" (row hidden when the def has no Stamina block). Any other vehicle gets the fuel and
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

## History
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
