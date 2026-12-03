# GEM SensorTags 0.6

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
| `gem_sensortags.dll` | the dll (game, editor and dedicated server) |
| `gem_sensortags.ini` | `Enabled`, `Tag` (default `sensor_off`), `Log`, `CheckMs` (default 1000); `[NoTarget]` `Enabled`, `Tag` (default `no_target`); `[Visors]` `Enabled`, `Crewed` (0.5, default 1) |
| `gem_sensortags.log` | written next to the dll (`_editor` / `_server` suffix for those exes) |

## Install
- Launcher: copy `gem_sensortags.dll` + `gem_sensortags.ini` into `launcher\payload\` (`build.bat payload`); the
  launcher loads the same files into the host server of a hosted game.
- In-house test: start the game or editor, stay in the main menu, run `inject.bat` (in `out\`).
  Then check `gem_sensortags.log` for the `installed` line. Set `Log=1` to see every switch.

## Multiplayer
Sensing runs on the host only: clients get the seen lists from the host. So the host must run the dll
(the game when hosting from the game, `call_to_arms_server.exe` for a hosted MP game). Clients need it
only if they can host. The dll leaves the client-side sensor class alone.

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
