# GEM Guidance 1.1.26 — fire-and-forget lock-on + drift

Module `gem_guidance.c` of **`gem_weaponscript.dll`**; settings in the `[guidance]` section of `gem_weaponscript.ini`. Shared code: `..\common\gem_common.h`. Launcher integration / install: `..\README.md`.

## What it does

- **`lock_on`** (ini `LockTag`) on the **weapon** + the vanilla tag **`atgm`** on its **ammo**: fire-and-forget.
  The engine already steers any round whose ammo carries `atgm` toward the gunner's *live* aim point (Bullet::Quant,
  10°/s, the CtA TOW / SACLOS code), so the missile goes wherever the gunner keeps looking, and the AI, which
  retargets right after firing, throws its missiles away. With `lock_on` the entity under the sight when the shot
  leaves (or the ground point if nothing is there) is locked: the missile keeps tracking that target (entity
  position + the hit offset, so it follows a moving vehicle) and the gunner may aim elsewhere. If the engine's
  guidance cannot run (owner dead, weapon dropped) the dll turns the velocity itself at `LockTurn` deg/s.
  A locked entity that disappears (vtable changed) leaves the missile flying to its last position.
- **`drift_<N>`** (1 … `DriftMax`) on the weapon: rounds veer off their line with a constant sideways pull, so the
  miss grows with distance: N = degrees off at 100 units, about 2N at 200. Each round draws its own strength (0..N)
  and direction from its launch geometry (hashed, so lockstep machines agree). Unguided rounds: the launch origin
  slides sideways every tick, so the engine's closed-form gravity is untouched. Locked rounds (the engine flies them
  from their current position): the lock point walks sideways by tan(angle) × distance flown instead.

```
{from "rocket_launcher"
	{tag "lock_on"}
	{tag "drift_1"}
	...
}
```

Indomitus tags: `lock_on` + `drift_1` on `set\stuff\gun\HKM_launcher` and `HKM_launcher_x2`; their ammo
`HK_missile.ap.ammo` carries `atgm`. 1° drift at 4400 units = up to 77 units off.

## 1.1.3: agile lock-on (`turn_<N>`, `lock_lead`)

Two more weapon stuff tags for a `lock_on` weapon (read in the same tag pass as `drift_<N>`, once per weapon stuff
and 500 ms window, and kept in the round's lock from its first tick):

- **`turn_<N>`** (1 … `TurnMax`, deg/s): the dll steers the locked round itself at N deg/s. The engine's own atgm
  turn is hardcoded at 10°/s (1.068 Bullet::Quant: `10 × deg2rad × quant ms / 1000`, all three exes), which at
  any useful speed is a turn radius of hundreds of metres. The same engine code turns a round toward `(0,0,-1)`
  (into the ground) once the round is farther from its owner than its target point is ("flew past"); a turn_N
  round never meets that rule, so it keeps chasing a target it has overshot.
- **`lock_lead`**: the round steers at the predicted intercept point instead of the target's current point. Target
  velocity = the locked point's change since the last tick / quant ms; intercept time = the smallest positive root
  of `|r + v_t·t| = s·t` (r = target − round, s = round speed), the flight time `|r| / s` when there is none,
  capped at `LeadMaxMs`. A `lock_lead` weapon without `turn_<N>` is steered by the dll at `LockTurn` deg/s.
- A turn_N / lock_lead round whose aim point is more than `SeekerCone` degrees off its nose loses the lock for
  good and flies straight on (a round that missed does not circle its target).

How the engine is kept out of it (per tick, `quant_agile`): the dll turns the velocity by at most N × ms / 1000
degrees inside the plane of the velocity and the aim direction (speed kept), then
- the owner has a held item and the ammo carries `atgm` (the engine's guided branch will run): the aimer target
  `aimer+0x60` is set 100000 units straight ahead along the new velocity for the duration of the call, so the
  engine's turn is ~0, its "flew past" test cannot fire, and it steps the round `pos + v × ms` as for any guided round;
- otherwise (no aimer, or ammo without `atgm`): launch origin = current position and ticks = 0 before the call, so
  the engine's closed form `origin + v × ticks` continues from here (a gravity round then falls only g × ms² per
  tick: such a weapon should carry `{gravity 0}`, as the Skyspear does).

The steering step `gd_steer()` reads only its arguments (positions, velocities, quant ms, tag values; plain double
math, no clock): lockstep machines compute the same velocity. Drift (`drift_<N>`) on such a round offsets the aim
point by tan(angle) × distance flown from the launch point, after the lead.

Rounds of weapons with neither tag run the 1.1.2 code unchanged (`test\quant_sim.c dump`: per-tick bullet bytes of
untagged rounds, engine path, no-aimer fallback and drift, identical between the 1.1.2 and the 1.1.3 module).

```
{from "pattern gun"
	{tag "lock_on"}
	{tag "turn_180"}
	{tag "lock_lead"}
	...
}
```

Indomitus: `set\stuff\gun\sm_skyspear_launcher` (Whirlwind Hunter AA missile; `lock_on` + `turn_120` +
`lock_lead`, 180 m/s, `{gravity 0}`).

Log (`Verbose=1`): `lock tick: dll steering (turn N deg/s, lead, engine turn neutralised | closed form rebased) ...`
and `lock end: ... turn N deg/s, lead[, lock lost (seeker cone)]`.

## 1.1.4: lock the ordered target

Until 1.1.3 a lock was only the first hit record of the sight-line raycast at the moment of the shot. A launcher
that lags a moving aircraft sends that ray beside it; the lock then fell back to the fixed aim point
(`lock: ground point`) and the missile flew to an empty spot in the sky. Now, when the ray hits no entity and the
weapon is not under direct control, the lock is the entity the weapon was ordered to attack:

- weapon target record `weapon+0xC8`: `+8` int type (1 = entity), `+0x18` entity*; target mode `weapon+0x208`
  (1 = direct control: the cursor point, no entity);
- offset = aim point - entity position, zero when the aim point is over 600 units from the entity (1.1.25: only with
  `LockIntended=0`, see there: against a driving unit the aim point lies ahead of it, and the round kept that distance);
- found by pattern in the shooter's range gate (`cmp [rcx+8],1 / mov rax,[rcx+18h] / add rax,74h`; 1.069: game
  exe+0x82C229, editor exe+0x6A7089, server exe+0x63EDB9). Not found = the 1.1.3 behaviour, with the log line
  `weapon target record not found`.

Until 1.1.22 a direct-control shot needed the LAUNCHER's line on a hit volume, see 1.1.23. Log: `lock: <class> (order target) ...`.

## 1.1.5: the lock follows the target's volumes

A lock was entity position (`+0x74`) + offset. An aircraft whose airframe is an animated bone (the Valkyrie
call-ins) keeps its entity position while the body flies, so the missile went to the basis instead of the airframe.
The lock point is now the centre of the entity's hit volume positions + offset (offset = aim point - centre at lock
time, zero when over 600 units):

- `entity+0x500` volume set, `+0x10` / `+0x18` begin / end of a vector of volume*, world position `vol+0x7C`;
- the position is kept current by the engine's own refresh(vol) (1.069: game exe+0x7A8A30, editor exe+0x621080,
  server exe+0x5BBD70; it compares `vol+8` with the bone's version word `[vol+0x48]+0x1EC`), which the dll calls per
  volume (at most 96) at lock time and on every bullet tick, guarded reads first;
- found by pattern in the target position getter. Not found / an entity without volumes = the entity position as
  before, with the log line `entity volumes not found`.

This applies to every `lock_on` weapon (the HKM launchers too). Log: `lock: <class> ... (volume centre)`.

## 1.1.6: air-only lock (`lock_air`)

A `lock_on` weapon that also carries the weapon tag `lock_air` (ini `AirLockTag`) is for aircraft only. At lock time
(inside SpawnBullet) the dll reads the locked entity's script tags (entity+0x1D0, the finder GEM Overcharge uses). A
lock on the ground or on an entity with none of `AirTags` (default `air_vehicle,valkyrie`, at most 8) gives the round
a fuse: after `AirFuseMs` (1000 in 1.1.6) of bullet ticks the dll calls the engine's bullet end routine with
explode = 1 at the round's position and returns 0 from Bullet::Quant, the same call and return the engine makes when
a round passes its max distance (there with explode = 0). Skipped while the bullet flags carry 0x405 (finished /
relaunch / done).

- Bullet end routine `F(bullet, char explode, const float3 *pos, char finish)` (1.069: game exe+0x84B380, editor
  exe+0x6C68B0, server exe+0x65DC20), found by its call inside Bullet::Quant (`mov r9b,1 / lea r8,[rip+zero3] /
  xor edx,edx / mov rcx,rdi / call F / xor al,al`, one match per exe) and checked by the target's prologue. It sends
  network event 5 when the round is synced, so clients see the same blast.
- Without the entity-tag finder or the bullet end routine a `lock_air` weapon is a plain `lock_on` weapon (startup
  line `air-only lock-on OFF`).
- `{bullet_detonate}` cannot do this from script: it only sets bullet flag 2, which is read in the hit processing.

Mod use: the Whirlwind Hunter's Skyspear (`{tag "lock_air"}`). Log (first `LockLog` locks): `lock_air: the lock below
is not an aircraft, the round blows up <AirFuseMs> ms after launch`, then `lock_air: round blown up after <ms> ms at
<x y z>`.

In game on 1.1.6 (Alex, Dec 6 2026): the round only vanished. The end routine's explode flag raises a terrain event
with power 0 and never reaches the ammo's blast, so 1.1.7 calls another routine.

## 1.1.7: the round really explodes

At the fuse the dll calls the engine's bullet explode routine `X(bullet)` (1.069: game exe+0x848580, editor
exe+0x6C3AA0, server exe+0x65AE40) and returns 0 from Bullet::Quant. X is what a round runs when it detonates: sync
event 2, the ammo's blast list, the terrain event with the ammo's power, then the end routine. Found by its call site
in the hit processing (`mov rcx,r15 / call X / xor r9d,r9d / lea r8,[rip+zero3] / xor edx,edx / mov rcx,r15 /
call F`, F = the end routine of 1.1.6) and checked by the target's prologue. Without it: `air-only lock-on OFF`.

- `AirFuseMs`: dll default 250, shipped ini 100 (Alex: "do 0.1s"). One bullet tick is 20-65 ms, so the burst comes at
  the first tick at or past the value.
- What the burst SHOWS is script, not the dll: the engine raises `detonate` on the terrain `air`, handled in the mod's
  `set/interaction_terrain/effects/air.inc`, one `stuff` branch per ammo. An ammo without a branch bursts with no fx
  and no sound. The Skyspear's branch: `else stuff "sam"` -> `{spawn "ex_air_he_size3"}`.
- In game (Alex, Dec 6 2026, editor): works with the branch above.

## 1.1.8: script event on the firing unit (`AirEvent`)

A shot that gets the fuse also raises the script event `AirEvent` (default `lock_air_refused`, empty = none) on the
weapon's owner (`weapon+0x90`: the vehicle for a vehicle gun), inside SpawnBullet after the engine has created the
bullet. The event code is GEM RepairFilter's / GEM BoardFilter's (TagCtor / CtxCtor / Fire / CtxDtor taken from the
engine's `throw_off_end` site; fire = game exe+0x781240, editor exe+0x5F7B60, server exe+0x594580). One event per
shot, no cooldown; it runs on the machine that simulates the shot. Startup line `air-only lock-on warning ON (...)`;
without the fire sequence `air-only lock-on warning OFF` and the fuse still works.

Mod use: `{on "lock_air_refused" {Damage_Report "basis" "<f(impact)><c(RED)>Incorrect lock-on target"}}` in the
vehicle interaction block. A `lock_air` weapon on a unit without such a handler just gets no message.

## 1.1.23 - 1.1.25: the unit under the crosshair (`LockIntended`)

The engine finds the lock with a ray along the launcher's REAL barrel. A launcher fixed to the hull lags behind the
crosshair, and the ray stops at whatever stands in between: the missile was then locked on a tree, on a bare point beside
the tank, or on the wrong unit. Now, when that ray has met something else than the wanted unit:

- **ordered shot** (weapon target record type 1 or 3): the ordered unit is locked, at the gunner's own aim point if that
  lies on it, else in its middle;
- **direct control** (mode 1, record type 2 = the exact point under the crosshair, no unit in it): the unit is looked up
  there with the engine's own segment query (three lines through the point, both ways; up to four more looks a little
  behind and below it, for a unit that has driven on; a prop in front of the unit wins). The crosshair on the ground, a
  prop or a man: as before 1.1.23 (really so since 1.1.25).
- Another unit on the launcher's line keeps the lock when the shot was ordered, when the crosshair is more than 10 degrees
  off, or when it is the aircraft of a `lock_air` weapon.
- The ray has met the wanted unit itself: nothing changes, byte for byte.

1.1.24: the crosshair says WHICH unit. The spot under it is mostly the near edge of the unit (the camera looks down from
the side; on a Chimera that is the thin side plate), and a missile of a `drift_1` launcher is up to 24 units off at 69 m:
the fourth live shot of 1.1.23 flew past the tank. So at launch the round takes the first of three points that nothing covers on the
straight line from the muzzle (ground counts): the middle of the unit, deep inside the part under the crosshair (a turret
behind a wall), the very spot. Bench, one plated tank on open ground, shots that had no lock before: hits 58 % -> 99.6 % up to
50 m, 54 % -> 90 % at 50-100 m, 48 % -> 68 % at 100-150 m, 38 % -> 49 % beyond.

1.1.25, from the review of the two before it:

- The crosshair on a man (Terminator, Ogryn, daemon; his shield and gun too) who stood up to 1.3 m beside a vehicle locked the
  vehicle, the own ones included, because the sight ray and with it the look-up skip men. Now they are looked up as well
  and the nearer one counts. A crewman or passenger still means his vehicle.
- The crosshair on the ground up to 1.3 m beside a vehicle locked it. A point on the terrain now has to be on the vehicle
  itself; the wide search is only for a point that hangs in the air because the vehicle drove on.
- An ordered or AI shot at a unit that drives across: the launcher aims ahead of it, its ray meets nothing, and since 1.1.4 the
  round kept that distance for its whole flight and passed in front (flight model: 74 / 177 / 251 units off at 100 m and
  15 / 30 / 45 km/h). Now it steers at the unit (0 / 15 / 103).
- Our own lines treat a wall as solid at its openings: the engine's search for the far side of an opening has no end check.

Log: `crosshair: x y z, on a unit (...)` / `on a man` / `on a prop` / `on the ground` / `on no unit`, `lock: <class> (under the crosshair) ... (N hit
records, first type T; the sight line met <class | nothing>, aim point x y z)`, `lock: steers at the middle of it | the part
under the crosshair | the spot under the crosshair, x y z`.

Engine facts used: weapon+0xC8 target record (+8 type 0 none / 1 entity / 2 point / 3 entity + volume, +0xC point, +0x18
entity), weapon+0x208 mode, aimer+0x60 cached aim point, flags of the sight ray 0x106E02 (no terrain, no men), segment query
(`_notes\rules\dll_dev.md`), the prop test behind "no men" (prop `creature`). Five patterns must be found (flags of the sight
ray, unit test, volume test, the test for men, the one for openings), else
`lock on the wanted unit OFF` in the log and the 1.1.22 behaviour.

## How it works

Hooks:
- `SpawnBullet` (shared with GEM Converge / GEM Overcharge): for a `lock_on` weapon it calls the engine's aim-point
  raycast with the direct-control flag forced on (`[[owner+0xDD8]+0x70] |= 2`, so AI shots raycast too) and reads
  the first record of the engine's raycast result vector; the lock stays pending while the original runs.
- `Bullet::Launch`: binds the pending lock to each bullet created inside that SpawnBullet call (so a multi-shot
  weapon from GEM Converge locks every pellet).
- `Bullet::Quant` (per bullet tick): writes the locked point into the aimer's target point (`aimer+0x60`) for the
  duration of the engine call and restores it afterwards, so the engine's own guidance does the steering; drift for
  unlocked rounds.

Hit record (0x48 bytes, as the engine's own readers use it): `+0 int type` (1 = terrain, 4 = entity volume),
`+4 float distance`, `+8 float3 point`, `+0x18 entity*`; an entity is accepted when the type is not terrain, its
RTTI name resolves and the record point matches the aim point. Lock table 64 bullets, drift table 128.

Bullet layout (eBullet.cpp, identical in all three 1.067 exes): +0xA0 ammo stuff, +0xA8 int16 ticks since launch,
+0xAA flags (0x400 = done), +0xB0 owner, +0xC8 launch origin float3, +0xD4 velocity float3 (units per tick),
+0xE0 position float3, +0xEC |v|, +0x128 weapon stuff.

Finders: `Bullet::Launch` via the `Invalid bullet velocity - %g` assert; `Bullet::Quant` = the user of the global
`atgm` Tag that also calls Launch; `GetHeldItem`, owner +0x90, human part +0xDD8, control flag +0x70, aimer target
+0x60 and the hit-vector global parsed from Quant / GetAimPoint.

| What | game | editor | server |
|---|---|---|---|
| `Bullet::Launch(bullet, pos, vel, gravity)` | exe+0x8327B0 | exe+0x6B5DB0 | exe+0x647DC0 |
| `Bullet::Quant(bullet)` | exe+0x833DE0 | exe+0x6B73C0 | exe+0x6493F0 |

## 1.1.26: tags on the ammo (`AmmoTags`)

`lock_on`, `turn_<N>`, `lock_lead` and `drift_<N>` may also stand on the **ammo** stuff. The loaded ammo's tag wins; the
weapon's tag fills in what the ammo does not say. One gun can so have a guided and an unguided ammo type, switched with
the engine's own next-ammo key.

New, on the ammo only: `aimtype_direct`, `aimtype_curved`, `aimtype_adaptive`, `aimtype_nocurve`. The gun aims that ammo as
if its `{aimtype}` said so. The engine keeps one `{aimtype}` per gun (stuff+0x1608), also when it is written inside
`{parameters "x"}`: there it silently changes the gun for every ammo type. Range, minimum range, gravity, speed and
spreading are per ammo in the engine already (`{parameters "<type word of the ammo>" ...}`); the reload time always comes
from the gun's own (default) block. The engine picks that block twice: launch speed and gravity by the words of the ammo's
file name, range / damage / spreading by all its tags, first match in the gun's list. So a new type must not carry the word
of an older one in its `{tag}` line (a "he" there = the "he" block wins).

Example (Biovore, `Indomitus_002`): `tyr_spore_mine_mortar` is a `curved` mortar; its second ammo type
`spore_mine_mortar_ammo seeker` carries `lock_on turn_30 lock_lead aimtype_adaptive`.

- Ammo with none of these tags behaves as in 1.1.25. `lock_air` and `burrow` are still read from the weapon only.
- Without `atgm` on the ammo the round needs `turn_<N>` or `lock_lead`: the engine itself only turns `atgm` rounds.
- `adaptive`: launch angle = the line to the target + 45 degrees x distance / the gun's own (default) `range`, not the ammo's.
- Rounds: the ammo is read from the bullet (+0xA0, a parameter of its constructor). Lock: SpawnBullet hook, the ammo from the
  engine's own getter. Aim type: hook on the getter all four aimer classes share (vftable slot 21).

| | game | editor | server |
|---|---|---|---|
| loaded ammo getter (loader = weapon+0xB0) | exe+0x820B50 | exe+0x69B440 | exe+0x6333D0 |
| aim type getter | exe+0x83CCF0 | exe+0x6B7FC0 | exe+0x64F900 |

Log: `guidance tags on the ammo ON`, `aim type per ammo ON`, and once `ammo aim type: the loaded ammo is aimed as ...`.

## ini (`[guidance]` section of `gem_weaponscript.ini`)

| key | shipped | default | meaning |
|---|---|---|---|
| `Enabled` | 1 | 1 | 0 = do nothing |
| `LockTag` | lock_on | lock_on | weapon tag |
| `LockTurn` | 10 | 10 | fallback turn rate (deg/s) when the engine guidance can't run |
| `LockLog` | 10 | 10 | first N locks logged |
| `DriftMax` | 45 | 45 | largest N accepted in `drift_N` |
| `TurnMax` | 720 | 720 | largest N accepted in `turn_N` (deg/s; a bigger N is cut to this) |
| `AmmoTags` | 1 | 1 | 1.1.26: the loaded ammo may carry the guidance tags and an `aimtype_*` tag; 0 = only the weapon's tags count |
| `LeadMaxMs` | 3000 | 3000 | `lock_lead` looks at most this far ahead (ms) |
| `SeekerCone` | 90 | 90 | a turn_N / lock_lead round whose aim point is more than this many degrees off its nose stops steering (0 = never) |
| `LockIntended` | 1 | 1 | 1.1.23: lock the unit under the crosshair / the ordered unit when the sight ray met something else; 0 = always the first thing on that ray |
| `AirLockTag` | lock_air | lock_air | 1.1.6: weapon tag for an air-only `lock_on` weapon |
| `AirTags` | air_vehicle,valkyrie | air_vehicle,valkyrie | entity tags that count as aircraft (comma list, at most 8) |
| `AirFuseMs` | 100 | 250 | an `AirLockTag` round locked on anything else blows up this long after launch (1.1.6: 1000) |
| `AirEvent` | lock_air_refused | lock_air_refused | 1.1.8: script event raised on the firing unit for such a shot (empty = none) |
| `AllowMultiplayer` | 1 | 0 | 0 = no lock-on in network games (drift always applies) |
| `Verbose` | 1 | 1 | log the lines above (`LogFile` / `Console` are in `[weaponscript]`) |

Log with `Verbose=1`: `lock:` (what was locked, number of hit records), `lock tick:` (engine guidance or dll
steering), `lock end:` (ticks flown, distance from the target, distance flown, drift offset).

## Status

Feature tested in the editor in the old combined dll: lock-on (HKM Taurox / Chimera: fire at a vehicle, aim away,
missile hits) and drift (`drift_1`: 14-unit offset over 2784 flown, hit). Not yet tested: the AI firing in a real
match, moving targets, whether the engine's 10°/s turn limit loses fast crossing targets.
1.1 (module of gem_weaponscript.dll, launcher payload build): offline chain test only (`..\test`, incl. entries pre-patched by sibling payload dlls), not yet built on the PC nor run in game through the launcher.
1.1.3 (turn_N / lock_lead): offline tests only (chain_test on the three 1.068 exes, `..\..\test\quant_sim.c` flight simulation and byte-identity dump, in `_tools\gem_weaponscript_local`).
1.1.4 (ordered target) / 1.1.5 (volume centre): chain_test ALL OK on the three exes.
1.1.5 in game: works (Alex, Nov 30 2026; the test case of 1.1.3-1.1.5 was the Whirlwind Hunter's Skyspear against
flying Valkyries in the editor). Multiplayer with turn_N / lock_lead: not reported yet.
1.1.6 (lock_air): chain_test ALL OK on the three 1.069 exes; in game the round only vanished (Alex, Dec 6 2026).
1.1.7 (real explosion, 100 ms): chain_test ALL OK on the three 1.069 exes; works in game (Alex, Dec 6 2026, editor).
1.1.8 (`AirEvent`): chain_test ALL OK on the three 1.069 exes; not tested in game yet (Dec 6 2026).
1.1.26 (tags on the ammo, aim type per ammo): chain_test ALL OK on the three 1.069 exes; offline flights: 216 with untagged
ammo bit-identical to 1.1.25, 84 with the tags moved from the gun to the ammo bit-identical to the tagged gun. Not run in
game yet (Dec 31 2026).
