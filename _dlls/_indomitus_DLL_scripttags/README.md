# GEM ScriptTags 0.11 (was GEM SensorTags)

Entity tags set by script that drive the engine. Up to 0.9 this dll was GEM SensorTags (`gem_sensortags.dll`); it
was renamed at 0.10 (Alex, Dec 6 2026) as it does far more than the sensor tag now. The file names follow the dll
(`gem_scripttags.dll` / `.ini` / `.log`); the ini sections keep their names (`[SensorTags]` is the `sensor_off` part).
**A payload must never carry both dlls**: both hook the `{tags}` action and the `eSensor` vtable, so every effect
would run twice.

0.11 (Dec 6 2026) `[Hatch]` `Seal`: `{tags add "hatch_seal"}` shuts in the crew of a vehicle even without
`{sealable}` places: the dll marks every place that holds a man `{sealable}` (bit 19 of the place flags) for that
moment only, calls the same seal-all function as 0.10 and clears the mark again. The engine gives a vehicle the hatch
button only when its def has a `{sealable}` place (it adds the prop `hatch` itself while reading the def: game
exe+0x80A578, editor +0x68462E), and a `-hatch` in the def cannot take it away; so a def with no `{sealable}` place
shows no button while script still hides its crew. `hatch_open` now also opens places sealed this way (seal-all sets
every sealed place to the requested state, sealable or not; 0.10 refused a vehicle without `{sealable}` places). A
man in a sealed place moves to a free unsealed place of the same group if there is one (place apply exe+0x78E7B0),
else he is hidden where he sits. `hatch_close` keeps its 0.10 meaning. The last of `hatch_close` / `hatch_open` /
`hatch_seal` in one action wins. Mod use: the Tauros crews while a Valkyrie carries them, the Thunderfire's
techmarine while a Thunderhawk carries the gun, the Elysian guns of the Valkyrie cannon drops.

```
{tags add "hatch_seal"}       ; shut in every man aboard, {sealable} or not (the dll takes the tag off again)
{tags remove "hatch_seal"}    ; only for a run without the dll, so the tag never stays on
{tags add "hatch_open"}       ; let them out again
```

0.10 (Dec 6 2026) `[Hatch]`: a vehicle that runs `{tags add "hatch_close"}` closes its hatch, `{tags add "hatch_open"}`
opens it, as the vanilla hatch button does: every `{sealable}` place that holds a man is sealed (the man hidden
inside; moved to a free unsealed place of the same group if there is one) or opened again. The dll takes the tag off
again (one-shot); the last of the two in one action wins. It acts only when a place would change, so a script may
repeat the request; a `{sealable}` place nobody sits in yet is skipped (ask again once the crew is aboard). Vehicles
only. Engine 1.069: the button only sends network command 0x13; its executor (game exe+0xB9B760, editor +0xAC26B0,
server +0x96A8B0) reads the sub-code (0x1A close, 0x19 open) and tail-jumps to the seal-all function (game
exe+0x78E670, editor +0x6055B0, server +0x5A19B0; places = `[entity+0x568]`), which the dll calls itself after
checking that `[entity+0x568]` is an ePlacer (RTTI vtable). Found from the executor's bytes and checked against the
0.9 place layout. Mod use: the Thunderfire's techmarine is shut in while a Thunderhawk carries the gun.

```
{tags add "hatch_close"}      ; close (the dll takes the tag off again)
{tags remove "hatch_close"}   ; only for a run without the dll, so the tag never stays on
{tags add "hatch_open"}       ; open
```

0.9 (Dec 5 2026) `[Cargo]`: a carrier that runs `{tags add "cargo_load_<place>"}` takes its towed trailer into its
own place `<place>` (a `{place}` of its `{placer}`, any case): unhitched with the engine's `{unlink_trailer}`, then
linked into the place with the engine's own `ePlacer::Collect` (game exe+0x7904F0, editor +0x6073C0, server
+0x5A3830; the call a map's `{Link}` line ends in). A place with a `{linkbone}` carries the vehicle on that bone:
drawn there every frame, no physics / tracks / tilt, the place's `{turnoff}` flags applied; maps and saves keep it.
Script then uses vanilla words: `{with_linked_entity "<place>" {unlink}}` sets it down,
`{with_linked_entity "<place>" {delete}}` removes it. The request tag goes off again; the carrier gets the tag
`cargo_in_<place>` once the place holds something, so a script retries until it has it. Nothing happens without a
trailer or when the place is missing or switched off. Mod use: Thunderhawk Transport, Thunderfire drop and the
dreadnought drop pods (place `cargo`). Without the dll the tank stays a towed trailer beside the waiting carrier and
is unhitched at the set-down.

0.8 (Dec 5 2026) `[Trailer]`: a tower that runs `{tags add "to_trailer_<word>"}` gets `<word>` added to its towed
trailer (script has no way to reach a trailer from its tower); the request tag goes off again (no trailer = only
that). Trailer = the engine's GetTrailer (game exe+0x78D4E0, editor +0x604420, server +0x5A0820), the first call of
the `{unlink_trailer}` action. Hook: slot 1 (Execute) of the `{tags}` action's vtable, after the engine's own Execute,
so it runs inside the script action on every machine that runs the script. GEM UserControl hooks the same slot late
and refuses to install over a slot already hooked at its startup, so this hook goes in late too (first sensor tick),
chaining whatever is in the slot then. Mod use: a Thunderhawk Transport / Thunderfire drop destroyed before its
set-down tags its tank `th_cargo_lost`, which deletes itself.

0.7 (Dec 5 2026) `[Recon]`: a unit tagged `recon_go_<key>` is handed to the engine's own airstrike set-up (what a
player's `{action "airstrike:reconnaissance_<N>"}` click ends in, game exe+0xBA2AD0) with the unit tagged
`recon_at_<key>` as the target: it starts `Altitude` units above its own spot, flies to the target, circles there for
`Seconds`, flies back and is deleted. The engine tags the plane `no_select_visor`; a plane with that tag is never
handed over again (script reads it as "the airstrike has started"). Looked at within `CheckMs`; host / single player
only (the host sends it to the clients, as for a player's airstrike). Mod use: the MP bots' Marauders (a host without
the dll loses one plane per battle and the bots buy no more).

0.6 (Nov 30 2026): `[Visors] OffPrefix=visor_off_` - an entity tag `visor_off_<visor name>` switches that one visor of the unit off: it sees nothing and draws no sight cone, while the unit's other visors and its sensor run on. The name is the `{visor "<name>"}` of the unit's `{sensor}` block, compared without case. Remove the tag and the visor is back. Same mark as 0.4 in another bit (bit 14 of the visor's seat-reference word): a visor no seat points at then reads inactive to the engine itself, one with an occupied seat through the 0.5 IsActive wrapper (which now tests both bits). Every engine loop over a sensor's visors (look-around, vision-cone test, seen pass) skips a visor whose IsActive says no, so this is real sight, not only the cone. The visor name is found at startup (visor +0x40, next to the engine's own info dump that prints it right before calling IsActive). Looked at in the same tag pass as `sensor_off` (`CheckMs`), on the host and on clients. Mod use: the Damocles Rhino's radar is off while its dish (turret) is broken.

```
{tags add "visor_off_radar"}      ; that visor off
{tags remove "visor_off_radar"}   ; back on
```

0.5 (Nov 30 2026): `[Visors] Crewed=1` - a held unit's visors are also inactive when their crew seat is occupied. Call-ins that wait with their crew aboard (Valkyries, Stormtalons, Thunderhawk, drop pods with a crewman) kept showing their sight cones under 0.4. The dll now sends every direct call of the engine's visor IsActive (8 call sites in the game / editor / server 1.069) through a 14-byte jump stub placed next to the exe: a visor carrying the 0.4 held mark answers "inactive", every other visor gets the engine's own answer. Nothing is patched if any call site no longer calls IsActive (another dll got there first) or if IsActive has a pointer or a jump to it; the log then says why. `Crewed=0` = 0.4 behaviour. A held unit without crew already had every visor inactive under 0.4, so the engine already ran in that state.

0.4 (Nov 15 2026): `[Visors] Enabled=1` - a unit held off by the tag also stops drawing its sight cones (bit 15 of each visor's seat-reference word, so the visor reads as inactive), on the host and on clients (`eSensorClient` quant slot hooked for the visor part only). A visor whose crew seat is occupied is not hidden.

While a unit (human, vehicle, gun) carries the entity tag `sensor_off`, its sensor is off:
it sees nothing, spots nothing for its side, and its seen list is dropped. This is the same state
the engine uses for a passenger in a `{turnoff {sensor}}` seat or a `senseless` unit.
Remove the tag and the sensor comes back in whatever state the engine wants for it at that moment
(still off if the unit sits in a turnoff seat or is senseless, otherwise on).

```
{tags add "sensor_off"}      ; blind
{tags remove "sensor_off"}   ; see again
```

- Any way of setting the tag works: script `{tags add/remove}`, spawn defines, triggers, other dlls.
- The tag is read on a unit's first tick and then once per `CheckMs` (ini, default 1000 ms; 0 = every tick,
  as 0.1 did). A unit that spawns tagged is blind at once; a tag added or removed later acts within `CheckMs`.
- Each actor has its own sensor. Tagging a vehicle switches off the vehicle's visors (driver, gunner,
  commander sights). Crew humans have their own sensors (usually already off in closed seats).
- Units without a `{sensor}` block are not affected.

## no_target (0.3)
While a unit carries the entity tag `no_target`, enemies do not target it: their sensors do not mark
it as attackable, so the AI neither shoots at it nor walks up to it. Remove the tag and it is a target again.

```
{tags add "no_target"}       ; not a target
{tags remove "no_target"}    ; a target again
```

- Read in the same pass as `sensor_off`: at once on a unit's first tick, then within `CheckMs`.
- Engine: an enemy's seen record gets its "may attack" flag only while bit 15 of the unit's brain flags
  (`[[actor+0xDC8]+0x398]`) is set. That bit is the SDL `targetable` state a seat with
  `{turnoff {targetable}}` clears for its crew. The dll clears it while tagged and sets it back on untag,
  only for units it cleared itself, so a crew seat's own state is kept.
- ini `[NoTarget] Enabled` / `Tag`. Host only in MP, like the sensor tag. Units without their own sensor are not looked at.
- Used by the drop pods until they land (enemies shot at pods being brought in). Works in game (Alex, Nov 13 2026).

## Files
| File | |
|---|---|
| `gem_scripttags.dll` | the dll (game, editor and dedicated server) |
| `gem_scripttags.ini` | `[SensorTags]` `Enabled`, `Tag` (default `sensor_off`), `Log`, `CheckMs` (default 1000); `[NoTarget]` `Enabled`, `Tag` (default `no_target`); `[Visors]` `Enabled`, `Crewed`, `OffPrefix`; `[Recon]` `Enabled`, `GoPrefix`, `AtPrefix`, `Seconds`, `Altitude`; `[Trailer]` `Enabled`, `Prefix`; `[Cargo]` `Enabled`, `Prefix`; `[Hatch]` `Enabled`, `Close`, `Open`, `Seal` |
| `gem_scripttags.log` | written next to the dll (`_editor` / `_server` suffix for those exes) |

## Install
- Launcher: `build.bat payload` copies `gem_scripttags.dll` + `gem_scripttags.ini` into `launcher\payload\` and
  deletes `gem_sensortags.dll` + `gem_sensortags.ini` from it, then `build_zig.bat` in the launcher folder (it stops
  if the payload still holds both dlls). The launcher loads the same files into the host server of a hosted game.
- Check `gem_scripttags.log` for the `installed` line and the `recon ON`, `trailer ON`, `cargo ON` and `hatch ON`
  lines after it. Set `Log=1` to see every switch.

## Multiplayer
- `sensor_off`, `no_target`, the sight part of `visor_off_` and `[Recon]`: sensing runs on the host only (clients
  get the seen lists from the host), so the host must run the dll (the game when hosting from the game,
  `call_to_arms_server.exe` for a hosted MP game). Sight cones (`[Visors]`) follow each machine's own copy.
- `[Trailer]`, `[Cargo]`, `[Hatch]` (0.8 on) run inside the script's `{tags add}` action, at the same moment on
  every machine that runs the script: **every machine in an MP game needs the dll**, or the machines disagree about
  what is carried / sealed.

## How it works (game 1.067, everything found at startup)
- `eSensor` (one per actor at actor+0xDD0, owner actor at sensor+0x260) has an "off" byte at +0x18.
  Every engine reader tests it against 0; every engine writer does "compare, write if different,
  call the clear-seen-lists slot (vtable +0x58)". Writers: place enter/exit (`{turnoff {sensor}}`),
  SetSenseless, control-mode changes.
- The dll patches two `eSensor` vtable slots: the sensor quant (+0x68, called every actor tick) and
  the clear slot (+0x58).
  The quant hook only looks at the unit's tags once per `CheckMs` (0.2); the clear hook looks every time.
- While tagged, the byte holds 2 + the engine's value (2 or 3). Readers see non-zero = off. Writers
  compare 2/3 with 0/1, so they always write and call clear; the clear hook keeps the value the engine
  just wrote and holds the sensor off again. When the tag goes, the quant hook writes the engine's
  value back. So the engine's own state is never lost.

Offline test: `build.bat test` runs the finders on game, editor and server (ALL OK on 1.067; 0.5: ALL OK on
1.069, 51 checks each) plus the hold/restore logic on a fake sensor. Works in game (Nov 7 2026, local launcher build).
0.5 visor part: works in game (Alex, Nov 30 2026).
0.6 - 0.11: `build.bat test` ALL OK on game / editor / server 1.069 (every check since 0.1, 17 hatch
checks for 0.10, 14 seal checks for 0.11); not run in game yet (Dec 6 2026).
