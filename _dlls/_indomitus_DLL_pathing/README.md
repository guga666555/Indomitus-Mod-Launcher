# GEM Pathing 0.6.2

Ground vehicles take corners in curves instead of stopping and turning on the spot, and the route search does the same work with fewer checks. No mod files are needed and nothing changes in a def.

## What it does

- **Corners.** The engine's path builder (chassis slot 66 of the track, carrier and wheel classes) joins the way points with one fixed turn radius. Where that curve has no room it puts in a full stop and a turn on the spot. The dll looks at the finished path. If it has a stop, a turn on the spot, or a place where the hull does not fit, it builds the path again with tighter and simpler curves, moved way points and merged legs, and hands back the best one. A path that is already clean is passed through untouched.
- **Hull.** The engine tests a path for a circle of the pather radius. A vehicle is a longer box, so its ends swing into walls on bends. The dll lays the real box along the path and prefers paths where it fits. 0.6.2: the box covers every body area the engine keeps for the unit, not only the first one.
- **Fast search.** The grid search leaves out ground and obstacle checks whose answer it cannot use. The routes it returns are exactly the same.

The work for one path is counted (line tests and builds), never timed: 1500 + 200 per way point. Every PC of a network game therefore does the same work on the same path.

## Settings (`gem_pathing.ini`, read again while the game runs; all but `Enabled`)

| Key | Shipped | Meaning |
|---|---|---|
| `Enabled` | 1 | 0 = the dll does nothing |
| `Corners` | 1 | rebuild paths with stops |
| `Wheels` | 0 | 1 = also wheeled vehicles. Alex's private builds run with 1; left off here until he says so |
| `Hull` | 1 | the box test |
| `FastSearch` | 1 | the search patch |
| `GoalWeight` | 1 | experiment, leave at 1 (higher = some routes longer) |
| `LowestRadius` | 0.35 | tightest curve as a share of the unit's TurnRadius |
| `Measure` | 0 | 1 = timing and one log line per path, for measuring only |
| `Log`, `LogSeconds` | 1, 30 | a totals line in `gem_pathing[_editor|_server].log` while vehicles move |

## Hooks (game exe 1.069)

- vtable slot 66 of the track, carrier and wheel chassis classes. Another dll that needs slot 66 must chain it.
- The grid search at exe+0x8C5000: two patches inside it (exe+0x8C5AA5, exe+0x8C5CDC) and the call at exe+0x8C5E3C.
- Everything is found by signature in the game, editor and server exe. If one part is not found, that part stays off and the log says which; the rest works.

## Tested

- Offline on the game, editor and server exe 1.069: 54 runs (12 units through 8 areas on the engine's real builders, the patched search against the unpatched one), plus the load check with the whole payload on all three exes.
- In game, single PC only, on 0.6.1: two whole 3v3 bot battles (19 and 20 minutes) and one battle played by Alex (28 minutes), no crash. In Alex's battle full stops on vehicle routes went from 262 to 44 and the search took 41 % of the old time. The corner work cost 1.7 ms per route on the main thread; one outlier of 63 ms was seen.
- 0.6.2 itself (the hull box from all body areas, no work on a route to where the unit already stands, an `areas of` log line with `Measure=1`) has passed the offline runs, a 12-case box test and the load check, and has **not run in a game yet**.
- **Not tested: a network game with two or more PCs, and a hosted dedicated server match.** The work limit is counted so that all PCs build the same path, but that has not been checked live. Please run one multiplayer match before a public release.

## Build

Zig 0.14.0 on Windows; set `ZIG_EXE` if Zig is outside the repo and PATH.

- `build.bat` builds `dist\gem_pathing.dll` and copies the ini there.
- `build.bat payload` also copies the pair into `launcher\payload`.

The offline tests need copies of the three game exes and are kept in Alex's tool folder, not here.
