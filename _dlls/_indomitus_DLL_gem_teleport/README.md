# GEM Teleport 0.3.1

Engine extension DLL for Call to Arms: Gates of Hell (GEM, 1.067) that adds a **`{teleport ...}` instruction** to the
custom interface actions (`/interface/action/*.set`, the control-panel buttons). A soldier given such an action is
locked, waits, is moved to the clicked ground point, waits again and is released - the "jump pack" ability, with the
flight masked by the mod's own animations and FX.

Loaded by the Indomitus launcher (any file name). Same DLL for `call_to_arms.exe`, `call_to_arms_ed.exe` and
`call_to_arms_server.exe`; every address is found at startup from strings, RTTI and byte patterns, and a finder that
fails only turns its feature off (see `gem_teleport.log`). **It changes the simulation: every peer of a multiplayer
match needs the DLL**, and action files that use `{teleport}` must live where only the launcher loads them (without the
DLL the engine reports "Unknown instruction" and the action is broken).

Status: 0.1.1 finders pass offline on game 6AB3DCC7, editor 6AB3DD83, server 6AB3DD21, both on the vanilla exe and
with the patches of the DLLs that load before it simulated; `dist\gem_teleport.dll` built (clang / llvm-mingw, the
toolchain `zig cc` wraps, same flags as build.bat, no warnings; imports only KERNEL32 + the Windows UCRT).
**Not yet run in game** - 0.1.0 never switched on in a launcher run (see Changes).

## Changes

**0.2.21** (Dec 17 2026, dll QC small items, cleared by Alex; offline check OK, NOT run in game)
- 512 units may be in the air at once (was 64: the 65th was neither locked nor invulnerable).
- `default_*` values in the ini outside what an action file may say are refused with a log line and the built-in value is used.

**0.2.20** (Dec 17 2026, dll QC, cleared by Alex; offline check OK, NOT run in game)
- Every human lands at the ground height of the point he really lands on. The scatter moves him away from the click, and only clamped
  jumps asked for the height there, so on a slope he ended in or over the ground. SetPos knows the terrain only, so the dll also asks for the terrain
  height at the clicked point: when the click is more than 10 units (0.5 m) off it, it was on a bridge, a roof or a platform and the click's height
  stays, as in 0.2.19 (`tp_land_z`).
- `teleport_aim_begin` / `_end`: the unit is looked up by its id in the engine's id -> entity map first (finder `find_entity_map`, the one of GEM
  ScriptTags). Before, the end event could be fired on a unit that was already deleted.
- Aim slots and landing height are in `src\tp\aim.c`, which the offline test runs as it is.
- Stack overflow: one fixed log line, the engine's own crash report stays intact.

**0.2.19** (Dec 12 2026, Alex: rear members of a selected group did not jump; offline check OK, not run in game)
- New `{teleport}` parameter `{far_clamp 1}`: a unit farther than `max_radius` from the click is no longer refused; it
  lands at `max_radius` on the line unit -> click (then scattered). The simulation side (execute, engine-thread
  IsApplicable) always accepts; only the cursor test on the thread that owns the window keeps a limit: a too-far unit
  is accepted while another unit of the same action was in range within 250 ms, so a click nobody can reach still
  shows the forbidden cursor. `min_radius` and AI jumps are unchanged. A clamped human's landing height is read from
  `Entity::SetPos` at the landing point. Edits: `tools\make_0219.py`.

**0.2.18** (Dec 7 2026, Alex: no range rings on Terminators; run in the editor by Alex: "rings show up")
- The aim events (`teleport_aim_begin` / `_end`) no longer depend on GEM Melee's quant hook. Since 0.2.7 the scan that
  fires them ran only from the `gem_quant_listen` callback once that was registered, and GEM Melee installs its quant hook
  on its first enemy scan or order event of a human: on a map with only vehicle-class units it never does, so no aim event
  was fired at all. Now, while no quant tick has arrived for 500 ms, the scan also runs from this dll's own engine-thread
  entries (IsApplicable, GiveOrder), as before 0.2.7 (`tp_aim_fallback`; log line `aim: no quant tick - ...`). It needs one
  order of any kind in the session (that is how the dll learns the engine thread), and in that fallback `teleport_aim_end`
  can lag until the next order.

**0.2.17** (Dec 6 2026, Alex: bots teleport melee Terminators; with GEM Melee 0.1.33+)
- `gem_teleport_can_jump` / `gem_teleport_jump` accept vehicle-class units (ini `vehicles=1`) and no longer use "the first
  live action": every live `{teleport}` action without `no_ai` is tried and the first one the engine's own IsApplicable
  accepts for the unit (its `{item}` gate) with the point inside its radii is used. A jump pack soldier gets the jump pack
  action, a Terminator the teleport action.

**0.2.16** (Dec 6 2026, Alex: Terminator teleport button)
- New ini key `vehicles` (default 1): a click's `{teleport}` also accepts living vehicle-class units (the mod's fauna).
  They are moved with SetPos only, no lift (use `flight_time 0`). 0 = humans only, as 0.2.15.
- New instruction parameter `{no_ai 1}`: that action is never used by an AI jump.

**0.2.15** (Dec 4 2026, Alex: bots use the jump pack; offline-tested, not run in game)
- New exports `gem_teleport_can_jump(entity, xyz)` and `gem_teleport_jump(entity, xyz)` for GEM Melee 0.1.31 (section
  "AI jump" below). A jump started that way is the engine's own custom-action order for the jump action, built the way
  a click builds it, so the action's `{effect "jetpack_start"}`, the `{teleport}` instruction, the net events, the lock
  and the script cooldown all run unchanged.
- The jump action is noted when its file is parsed (hook on the `{instructions}` parser, eInstructions vtable slot 1),
  so a dedicated server knows it before any player has jumped; also at the cursor test and when the instruction runs.
- New finders (`find_ai_jump`): eCustom::Execute (vt slot 17), the Target constructor / SetGround / destructor, the
  order stamp and the action's queue byte, the eInstructions vtable. Any of them failing switches only the AI jump off
  (one `ai jump:` log line); the click path does not use them.
- ini `ai_jump=1`. The offline check also runs on Windows now: `python tests\run_offline_check.py`.

**0.2.14** (Nov 20 2026, GEM Melee): the per-quant tick (`gem_quant_listen`) is looked up in `gem_melee.dll` first, then `gem_meleestance.dll`, and the log line names the dll it registered with; nothing else changed.

**0.1.2** (Nov 8 2026, Alex: a squad jumped onto one point)
- New `{spread M}` parameter (ini `default_spread`, 0 = off): each soldier lands at a point scattered uniformly within
  M metres of the click. MP-safe: the seed is a hash of the unit's start position and the clicked point (lockstep
  state every peer shares), and the point comes from rejection sampling with plain IEEE arithmetic (no RNG state, no
  libm trig). The `max_radius` check still uses the clicked point; z stays the clicked ground height (on a slope the
  unit may land slightly above/below ground until it moves - not checked yet). No obstacle/water check for the
  scattered point either.

**0.1.1** (review of 0.1.0 against the launcher logs of 29-30 Oct)
- *Fix - the DLL was OFF in every launcher run.* `ReadFloat` was taken from `eHealthDamageCount` vtable slot 5, which
  GEM ScriptExt (loaded earlier) replaces: `reader: eHealthDamageCount not found`. Now found by its own code
  (unique signature + the reader helper `Enter` calls).
- *Fix - the order lock would have been OFF next.* `Entity::GiveOrder` was read from the move action's call site, which
  GEM Fauna's squad pace redirects. Now taken from `eCustom::Execute`'s tail jump (the path our actions use), the move
  site is the fallback.
- *Fix* - with `lock_orders=0`, `teleport_end` never fired and `invulnerable` did nothing (both hung on the lock).
  The "teleporting" set is now separate; the two options are independent.
- Sub-order installed with the engine's own `SetSubOrder` instead of a hand-made copy; eSingleOrder's empty `Start`
  is no longer overridden.
- eCustom slot 15 / damage slot 9 already hooked by another DLL: chained instead of refused; any number of damage
  execute functions.
- Exit trace removed (GEM Fauna owns those imports, 0.1.0 logged "0 import(s) hooked"); C++-throw logging is opt-in
  (`log_cpp_exceptions`), so the engine's load-time throws are no longer logged three times.
- Dead code removed (call-site redirection). Offline test runs every finder twice: vanilla, then with ScriptExt's
  vtable swaps, Fauna's call redirection and pre-hooked slots simulated.
- `mod_side`: tag pattern to tell abilities apart (`{effect "<ability>_start"}` in the action file).

## The action file

```
{action
	{target ground}            ; ground clicks only - a click on an entity (house, wall, vehicle, tree) is refused
	{cursor "jump"}
	{notifyselect}
	{item "jetpack_ability"} {item_in_box}
	{button "jetpack"} {Key "actions/jetpack"}
	{apply_to_all}
	{instructions
		{effect "jetpack_start"}   ; optional: tags the soldier so the shared events know which ability this is
		{teleport {max_radius 40} {pre_use_delay 0.8} {post_use_delay 0.6}}
	}
}
```

| parameter | unit | meaning | default (ini) |
|---|---|---|---|
| `max_radius` | metres | a ground click farther from the soldier shows the forbidden cursor; the order also fails if the unit is farther when it executes | `default_max_radius=30` |
| `pre_use_delay` | seconds | from the click (lock, `teleport_begin`) to the move (`teleport_jump`) | `default_pre_use_delay=0.5` |
| `post_use_delay` | seconds | from the move to the release (`teleport_end`) | `default_post_use_delay=0.5` |

Timing runs on the engine's own order countdown (simulation time, milliseconds), so all multiplayer peers agree.
Other instructions can precede or follow `{teleport}` in the same `{instructions}` block (`{fsm_request}`,
`{animations ... totaltime}`, `{take_item}`...); the custom order runs them in sequence. `nocheck` is accepted like
for any instruction (`{teleport nocheck {...}}` skips the per-tick re-check of the action's conditions).

### While teleporting (pre_use_delay + post_use_delay)

- `Entity::GiveOrder` refuses every new order for the soldier (move, attack, another jump...) - `lock_orders=1`.
- The `health_damage_*` interaction actions (pierce, blast, blow, count, crush: all infantry health loss) do nothing
  to the soldier - `invulnerable=1`. Independent of `lock_orders`.
- Not covered: the soldier's own AI (it may still aim/fire), fire/burning.
- Humans only (the unit's human flag); fauna and vehicles are refused with a log line.

### Events for the visuals (`events=1`)

The DLL fires three named interaction events on the soldier (`{on "..."}` in its interaction_entity script):

| event | when |
|---|---|
| `teleport_begin` | at the click, after the lock |
| `teleport_jump` | right after the position change |
| `teleport_end` | at the release |

All `{teleport}` actions fire the same three events. To tell abilities apart, start each action's `{instructions}`
with `{effect "<ability>_start"}` - the engine's own instruction, it fires `{on "<ability>_start"}` on the soldier at
once - tag the soldier there, and branch on the tag in the shared events (`{if tagged "tp_jetpack"}`).
`mod_side/teleport_events.inc` shows it for two abilities.

Put animations in the events, not before `{teleport}` in the action file: instructions before `{teleport}` run before
the lock starts. A take-off animation started from `teleport_begin` (length ~ `pre_use_delay`) and a landing animation
from `teleport_jump` (length ~ `post_use_delay`) make the teleport read as a jump; the entity never leaves the ground.

### Landing point

- `{target ground}` makes the engine refuse a click on an entity, so the point is never inside a house, wall, vehicle
  or tree. Terrain passability (deep water, steep slopes, map edge) is **not** checked in 0.1.0.
- `{apply_to_all}` sends every selected soldier to the same point (they land on top of each other).

## AI jump (0.2.15)

Two exports let another payload dll start a jump for a unit nobody clicked for (GEM Melee 0.1.31 does it for bot
jump pack units; its `[Jump]` section holds every decision: who, at what, from how far, where to land):

```c
int gem_teleport_can_jump(void *entity, const float xyz[3]);   /* silent test */
int gem_teleport_jump(void *entity, const float xyz[3]);       /* test, then the jump order */
```

- `xyz` = landing point in world units (z = ground height there). The instruction scatters it like a click
  (`spread_near` .. `spread`), so the unit lands within that many metres of it.
- Both must be called on the engine thread inside the simulation quant (GEM Melee calls them from its weapon-pick
  hook); a call from another thread is refused once the engine thread is known.
- Return: `1` = yes / order accepted. `0` = feature off (`ai_jump=0`, a finder failed) or no jump action known yet,
  `-1` not a living human, `-2` already jumping, `-3` carries the cooldown tag (`cooldown_tag`), `-4` nearer than the
  action's `min_radius`, `-5` beyond `max_radius`, `-6` the engine's own applicability test says no (unit kind, the
  action's `{item}` gate, target kind), `-7` the engine refused the order, `-8` wrong thread. `can_jump` fires no
  event and writes no log line: a caller that asks it first never causes the "ABILITY ON COOLDOWN" popup.
- `jump` = the click path: a stack `Target` (engine ctor, `SetGround(xyz)`), flag byte 0, order params
  `{1 | 4, order stamp}` (4 unless the action's queue byte says otherwise, as `ApplyToUnits` does), then the action's
  own `Execute` (vt slot 17), which builds the `eCustomActionOrder` and hands it to `Entity::GiveOrder`, then the
  engine's Target destructor. From there on nothing differs from a player's jump: `{effect "jetpack_start"}`, the
  `{teleport}` instruction with its events / net events / lock / invulnerability, and the mod's script cooldown.
- The jump action = the first live `eCustom` action whose instruction list holds a `{teleport}`; each one found is
  logged (`ai jump: action ... holds {teleport} ...`). The mod has one (`interface\action\jetpack.set`).
- Old GEM Melee + this dll: nobody calls the exports. This dll + no / old `{teleport}` action: the exports answer 0.

## ini

`ai_jump` (0.2.15): 1 = the two exports work and the `{instructions}` parser is hooked; 0 = both answer 0.

`gem_teleport.ini` next to the DLL: `enabled`, `log`, `console`, `verbose`, `crash_log`, `log_cpp_exceptions`,
`default_max_radius`, `default_pre_use_delay`, `default_post_use_delay`, `events`, `lock_orders`, `invulnerable`.
Everything from `default_max_radius` down changes the simulation: in multiplayer all players need the same values (the
sealed launcher payload guarantees it).

## Build

`build.bat` - zig cc, mingw-w64 target, unity build of `src/gem_teleport.c`. Uses `.\zig\zig.exe`, else the launcher's
`..\..\zig\zig.exe`, else `..\_indomitus_DLL_scriptext\zig\zig.exe`, else zig on PATH / `python -m ziglang`. Output
`dist\gem_teleport.dll` + `gem_teleport.ini`; `build.bat payload` also copies both into the launcher payload; then
rebuild the launcher.

Offline check (Linux/WSL, after a game update): `sh tests/run_offline_check.sh <game.exe> <editor.exe> <server.exe>`
maps each exe and runs every finder twice (`TP_TEST` build: vanilla, then with the earlier DLLs' patches simulated),
then syntax-checks the Windows build with the stub headers (which define `near`/`far` like the real ones).
On Windows (0.2.15): `python -B tests\run_offline_check.py` builds the same test with zig cc and runs it on the three
exes of `GOH_BIN` (default: the D: install), then compiles the dll with `-Werror`. `python -B tools\make_0215.py`
builds `dist\`, writes `teleport_0.2.15.patch` (diff against 0.2.14) and checks exports, line endings and version.

## Source layout

```
src/gem_teleport.c   unity file: version, ini/log names, include order
src/tp/core.c        log, ini, PE sections, .pdata lookup, byte/string/RIP search, RTTI vtables   (GEM Fauna core)
src/tp/patch.c       alloc_near, thread suspension, install_jmp5, vt_hook                        (GEM Fauna patch)
src/tp/engine.c      finders: instruction registry + reader API, ReadFloat, eCustom / eCustomActionOrder,
                     eSingleOrder + SetSubOrder, Entity::SetPos, Entity::GiveOrder, damage classes, world scale, events
src/tp/teleport.c    TpInstr (parse / execute), TpOrder (the sub-order: Update / dtor), teleporting set,
                     hooks (IsApplicable, GiveOrder, damage execute), registry insertion
src/tp/crashlog.c    vectored exception log
src/tp/main.c        init order, registry watch thread, DllMain
src/tp/test_main.c   TP_TEST main
mod_side/            example action file and interaction snippet
```

## How it works (engine facts, GoH 1.067)

- `{instructions}` parser (`eInterfaceActionInstruction.cpp`): a linked registry `{next, {name, ctor}}` with a
  function-local static head (game `0x1415a0480`, accessor `0x140b5fc50`), walked with `strcmp`; no match = "Unknown
  instruction". The DLL prepends its node once the registry is built (watch thread, compare-exchange, 2 s re-check) -
  no code patch, same mechanism as ScriptExt's `{if}` conditions. Nodes come from the engine's `operator new`
  because the registry's atexit destructor frees them.
- Instruction vtable: `[0]` deleting dtor `[1]` parse(reader) `[2]` ready() `[3]` execute(action, order, entity,
  Target*, flag*). The engine writes the `nocheck` byte at `+8`.
- `Order::eCustomActionOrder::Update` (vt 19) runs the instructions; an instruction that takes time installs a
  sub-order at `order+0x30`; the parent ticks it (`eSingleOrder::Tick`, vt 3) and moves on when it returns 1.
  `TpOrder` is an `eSingleOrder` clone (vtable copied, slots 0 and 19 replaced) installed with the engine's
  `SetSubOrder` (`0x140901940`), and it uses the base class's own wait:
  flag bit 20 + a millisecond countdown at `+0x24` that `Tick` decrements by the simulation quant.
  `Finish` (vt 4) calls `Update(this, 2)` on a started order - the release point.
- Move: `Entity::SetPos(entity, pos[3], 0)` (`0x1406fdd20`, the editor's `e_teleport` action), which rebuilds the
  world matrix (entity `+0x50`, position `+0x74`) and notifies the world (vt 33, reason 3).
- Cursor / order validation: `Interface::Action::eCustom` vt 15 `IsApplicable(this, flag*, entity, Target*)`,
  hooked; Target = `{int type (1 ground, 2 entity); float pos[3]; ...}`. The action's instructions sit in a
  `vector<Instruction*>` at `action+0x4A8`.
- Lock: inline hook on `Entity::GiveOrder` (`0x1407efa10`, the tail jump of `eCustom::Execute`; refused orders are
  Finished + deleted like the engine does); vtable slot 9 of `eHealthDamage{,Pierce,Blast,Blow,Count,Crush}` (two
  execute functions in vanilla) skips teleporting units.
- Coexistence (load order Fauna, BreedTags, MeleeChase, ScriptExt, NoProne, then Teleport): ScriptExt swaps
  eHealthDamageCount/Pierce/Blast slots 5/10/12, Fauna redirects the move action's MovementChange/GiveOrder calls -
  no finder reads those. No other payload DLL touches the instruction registry, eCustom, GiveOrder's entry or slot 9.
- World scale 20 units/m (`.data` 20.0, 1000, 1000, 3600); named events through `Tag(cstr)` / `Ctx(entity)` /
  `FireNamed` as in ScriptExt.

## Portals (0.3.1, Dec 28 2026 - finders verified offline on the three 1.069 exes; first in-game run pending)

Gate networks the DoW1 webway way: a gate is a mod entity (rooted fauna, `human_carrier`, hidden seats, GEM BoardFilter decides who
boards). Units ENTER with the engine's own board order. A button on the gate runs `{portal_call}`: the passengers of the player's
other ready gates are taken out of their seats and put at this gate, inside the simulation (a custom action click is a networked
command, so it runs where the orders run), and the script digs them up there (10 s, `mod_side/portal_gate.inc`). Nothing is stored
between ticks except a running order: no pair table, nothing to rebuild after a load.

```
{action
	{button "portal_call"} {Key "actions/portal_call"}
	{instant {portal_call {gate_tag tyr_gate_ready} {max_units 10} {max_range 0} {pre_use_delay 0}}}   ; INSTANT: a no-target button; with {instructions} and no {target} the press never reaches the dll
}
```

| parameter | meaning | default (ini) |
|---|---|---|
| `gate_tag` | script tag of a READY gate of this network (the caller must carry it too). **A bare word, no quotes**: the engine's identifier reader throws "Identifier expected" on a quoted value | none: required |
| `max_units` | most units moved by one press (1..64) | `portal_default_max_units=10` |
| `max_range` | metres: only gates this close are drained; 0 = whole map | `portal_default_max_range=0` |
| `pre_use_delay` | seconds between press and move; the units stay seated where they are meanwhile | `portal_default_pre_use_delay=0` |
| `allies` | 1 = allied players' gates too - **parsed only, not implemented** | 0 |

Events (net): `portal_call_begin` (delayed call started) / `portal_call_done` / `portal_call_empty` on the caller,
`portal_call_taken` on each drained gate; on each moved unit `portal_arrive` (the tick he left his seat; he is already at the
caller) and, one settle tick later (`portal_settle_ms=100`), `portal_arrive_outside` (he stands at the caller, the script's dig
starts).

**How the move is done, and why it is multiplayer-safe.** The engine keeps a vehicle's seats in an ePlacer object:
vehicle+0x568 -> places object, its `std::vector` of 0x298-byte places at +0x28/+0x30, the occupant at +0x280 of a place; the
boarder (walker) at vehicle+0x570. Leaving a seat is the engine's own instant exit - the function the script `{unlink}` runs
(Ravener deep strike): `Exit(boarder, &out, placeIndex, NULL, &float3{0,0,0})`. It picks a door, starts the walker's exit and,
when this peer is the network host, **sends the engine's own net command**, so the clients take the man out the same way. The
dll never writes seat memory: a seat written by hand on the host is a seat the clients never hear about - which is also why the
man is **not re-seated** in the called gate (the only ways in are the walk-in transition `eBoarder::StartIn` or a hand-written
`ePlacer::Include`, invisible to clients). After the exit he is moved with `Entity::SetPos` onto the caller (positions are state
the clients receive), twice: at once and one settle tick later from the sub-order's engine timer, in case the walker writes his
position after the exit. Units are tracked by entity id across that tick. Consequence for the mod: the called gate's panel does
not list the arrivals; the DoW1 "second click" is folded into the call (press = everyone comes up here in 10 s).

Finders (no RVAs in the ini): the function holding the only `lea` of `" ] NO DOOR"` is the door pick; its first three calls are
the Tag ctor / assign / dtor (the exit's out buffer carries a Tag at +8); the caller of pick that spills `r8w` to `[rsp+18h]` is
the exit; the last call inside the exit is the walker's emit; inside it `call X; test al,al; je; movzx eax,word [reg+0DAAh]` gives
the net-host predicate (logged only: false in single player). `tests/run_offline_check.sh` (Linux) / `.py` (Windows) resolve all of
them on game, editor and server and check the seat layout bytes in the exe's own code.
1.069 (Nov 17 2026): game pick 0x797B60 exit 0x796980 emit 0x79FDF0; editor 0x60F150 / 0x60DF90 / 0x617F00; server 0x5AAEA0 /
0x5A9CC0 / 0x5B3130.

Possible 0.4 (re-seat, DoW1 second click): `StartIn(boarder, human, &door, flag)` needs a place reserved for the human
(`eBoarder::CapturePlace`, place+0x290) and the door descriptor the board order builds (order+0xF0; a std::string at +0x40) - all
of it networked by the engine. Not done: allies, an IsApplicable test for the button (the instruction refuses at run time instead:
the button shows always), vehicle-class passengers (humans only are moved).

## Open

1. Run in the editor via the launcher: the log must show every feature ON, `{teleport} instruction ON (registered)`,
   then `{teleport} parsed: ...` when the action loads. Click test: forbidden cursor outside the radius and on
   entities; the soldier jumps after `pre_use_delay`; a move order during the jump logs `lock: order refused`.
   Also try it on a soldier inside a vehicle or building (not handled specially - see what the engine does).
2. Animations / FX on the three events (mod side).
3. Possible 0.2: terrain passability check (pather network), spread for `{apply_to_all}`, AI-side immobility.
