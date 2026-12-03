# GEM Guidance 1.1.5 — fire-and-forget lock-on + drift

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
- offset = aim point - entity position, zero when the aim point is over 600 units from the entity;
- found by pattern in the shooter's range gate (`cmp [rcx+8],1 / mov rax,[rcx+18h] / add rax,74h`; 1.069: game
  exe+0x82C229, editor exe+0x6A7089, server exe+0x63EDB9). Not found = the 1.1.3 behaviour, with the log line
  `weapon target record not found`.

A direct-control shot still needs the crosshair on a hit volume. Log: `lock: <class> (order target) ...`.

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

## ini (`[guidance]` section of `gem_weaponscript.ini`)

| key | shipped | default | meaning |
|---|---|---|---|
| `Enabled` | 1 | 1 | 0 = do nothing |
| `LockTag` | lock_on | lock_on | weapon tag |
| `LockTurn` | 10 | 10 | fallback turn rate (deg/s) when the engine guidance can't run |
| `LockLog` | 10 | 10 | first N locks logged |
| `DriftMax` | 45 | 45 | largest N accepted in `drift_N` |
| `TurnMax` | 720 | 720 | largest N accepted in `turn_N` (deg/s; a bigger N is cut to this) |
| `LeadMaxMs` | 3000 | 3000 | `lock_lead` looks at most this far ahead (ms) |
| `SeekerCone` | 90 | 90 | a turn_N / lock_lead round whose aim point is more than this many degrees off its nose stops steering (0 = never) |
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
