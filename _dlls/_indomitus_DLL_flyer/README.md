# GEM Flyer 0.9.1

Two chassis types for units that fly, Gates of Hell 1.069 (game, editor, dedicated server).

| Type | For |
|---|---|
| `{Chassis "flyer"}` | units that never land and hold a real altitude: vehicles and fauna. The Blight Drone uses it |
| `{Chassis "airframe"}` | call-in aircraft that fly baked clips: the unit is where the clip has the aircraft, so it is spotted, aimed at and led there, and shot down it falls to the real ground |

**A mod with one of these words in a def does not load without this dll:** the game stops with `Unknown chassis 'flyer'`. The launcher that carries it has to be out before such a mod version.

**It has to be loaded before the game reads its defs** (game, editor and host server). The launcher does that by loading the dlls before the exe's first instruction. Loaded late it still adds itself to the running list, but a def that was read before that has already stopped the load.

**Multiplayer:** it changes the simulation. Every player and the server need the same dll and ini.

## What a `flyer` does
- Flies over the smoothed terrain at its `Altitude`, over water over the surface. It climbs over houses, walls and big walkers and flies through trees.
- Takes orders in wide, banked turns, does not stop at way points and keeps apart from other flyers. A group flies side by side.
- Led by the computer it fights at range (`StandOff=1`) unless it carries a weapon tagged `veh_melee`.
- By hand: W, S, A, D as in a tank, S flies backwards, Q and left Alt take it up and down (the engine's helicopter keys), left Shift with A or D pushes it sideways.
- Goes down when it wears one of the tags in `FallTags` or a skeleton named `<name>_xx`.
- AI crews stay at their guns under a flyer (`CrewsStay=1`).

## In a def

```
{Chassis "flyer" {Altitude 100} {Bank 18} ...}
{collider "flyer"}
{PatherID "flyer_small"}
{obstacleID "flyer"}
{obstacleID "tank" "wreck"}
{NoVisibilityPatch}
{props "flyer_air" "obstacle_ignore_height" "fauna_no_dodge"}
```

The mod's `properties\40k_entity_extensions\40k_flyer.ext` has all of this for vehicles. Every setting below `Altitude` in `gem_flyer.ini` can stand in the chassis block of a def. The ini explains each one. `Enabled`, `Log`, `LogFits`, `Record`, `FallTags`, `CrewsStay` and `Airframes` stand only in the ini, in a def they stop the load.

Without the prop `obstacle_ignore_height` the engine gives a unit up there no ground area. The dll keeps that from crashing and says so in its log.

## What it changes in the engine
Two entries in the list of chassis types and a vtable of its own for its objects (20 of 84 slots). A few 4 byte call redirections, one pointer in the vehicle brain's table and the hooks for `airframe`. Everything is found by pattern. What is not found stays off, and the log says which part.

It shares two calls with other dlls, and both chain in any load order: the crews' question with GEM Fauna, the animation stage with GEM Cloth.

## Files
- `src\gem_flyer.c` is the dll and its offline test, `src\airframe.inc` the second chassis type, `src\gem_flyer.ini` the settings. The built-in defaults are the values in the ini.
- `Record=1` writes every tick of every flight to `gem_flyer.rec` beside the log, up to 1 GB. For tests only, keep it at 0 in a release.
- `build.bat test <binaries\x64>` runs the offline tests, expected output in `test_expected.txt`. The larger simulations named in the source comments (`qc\`) are in Alex's tools folder, not in this repo.
