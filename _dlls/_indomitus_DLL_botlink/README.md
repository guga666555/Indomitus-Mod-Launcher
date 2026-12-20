# GEM BotLink 0.2.1

0.2.1 (Dec 17 2026, dll QC small items, cleared by Alex; offline test OK, NOT run in game): `@stop` drops the orders with `DropOrders=0` too (it
answered true and did nothing); `@follow` orders again at once when the follower is 100 units farther away than at its last order (the flag
rotation had sent it off and the dll kept quiet for up to 20 s).

Extra squad commands and scene questions for the bot Lua of Call to Arms: Gates of Hell 1.069 (game exe timestamp `6AFC6D57`).

The bot Lua can only order `CaptureFlag` / `SeekAndDestroy` and can only read squad tags. The dll hooks the native behind
`BotApi.Scene:IsSquadTagged(squad, tag)`: a tag text starting with `@` is a command for that squad, and the call's
true / false is the answer. Only the machine that runs the bot Lua (the player's game in single player, the host /
dedicated server in MP) needs the dll.

## Status (Dec 12 2026)

- Offline test (`build.bat test`): ALL OK on the 1.069 game exe and server exe; the editor has no bot API (reported, not an error).
- In the launcher: `Desktop\Invictus.exe` of Dec 12 2026 carries this build.
- In game: loaded in nine conquest battles (single player, Dec 12 2026), no assertion, exception or minidump.
  The column "in game" below says which commands actually ran there. Nothing was tried with vehicles, on a dedicated
  server or in an MP mode.
- The only Lua user is the conquest bot (`modes\conquest\indomitus.lua` in Alex's mod).

## Commands

| command | does | returns | in game |
|---|---|---|---|
| `@ping` | nothing | true when the dll is loaded and the squad exists | yes |
| `@tag+ a b` / `@tag- a b` | add / remove entity tags on every unit of the squad (lowercased) | true when a unit was changed | not run |
| `@move X Y [mode]` | move order to a map position (20 units = 1 m) | true when a unit took the order | not run |
| `@follow ID [dist] [mode]` | move to squad ID's position; inside `dist` (ini `FollowDistance`) nothing is ordered; re-orders only when the goal moved (`FollowRepath`) | false when squad ID is gone | not run |
| `@near ID dist` | no order | true when the two squad leaders are within `dist` | not run |
| `@speed mode` | movement mode for humans (1 walk, 2 run, 3 fastest) | true when a unit took it | not run |
| `@stop` | drop the units' running orders | true | not run |
| `@stop foot` | the same, but not for a squad riding a vehicle; on foot every man of the squad stops (0.1.3) | true when a unit was stopped | yes, 75+ times, none refused since 0.1.3 |
| `@enemy R [N]` | no order (0.2.0) | true when at least N (default 1) living enemy units are within R of the squad leader | yes (`-> 1 (11 inside, 430 actors)`) |
| `@enemyinf R [N]`, `@enemyveh R [N]` | the same for men only / vehicles only | | not run |
| `@friend R [N]`, `@friendinf`, `@friendveh` | the same for the bot's own units outside this squad | | not run |
| `@units N` | no order (0.2.0) | true when the squad still has at least N units | yes (12, 7, 6 men counted right) |
| `@mark` | remembers where the squad stands (0.2.0; the Lua sends it when it first sees the squad) | true | yes |
| `@home [mode]` | move back to the marked place (0.2.0) | false without a mark or within 200 of it | yes, 6 times |

Scene tests count units that are operatable and not linked (no crew, no passengers), by the engine's own relation
function (enemy = relation 1, same player = 2). They walk the world's actor map: 430 to 503 actors in the test battles.

Orders go to the entity the engine itself orders for the squad (squad+0xA8: the vehicle of a mounted squad, the leader
of a squad on foot), else to every unit that is not linked. `DropOrders=1` drops the unit's running orders first
(brain event 0x707), else a move queues behind them. The first order a command gives uses AddOrder flags 5 (cancel the
queue, act now).

## Ini (`gem_botlink.ini`)

`Enabled`, `Tags`, `Orders`, `DropOrders`, `OrderFlags=5`, `FollowRepath=200`, `FollowRepathSeconds=20`,
`FollowDistance=300`, `Queries=1` (0 = the scene tests answer false), `Log=1` (every order and tag command, capped at
4000 lines, plus the first 60 scene tests of each kind; 2 = every scene test).

Log: `gem_botlink.log` (`gem_botlink_server.log` on the server) next to the dll. First line = what was found:
`[GEM BotLink 0.2.0] installed | ... | scene: ok (world exe+0x15C7D58, relation exe+0xA653A0, operatable +0xDB4, owner +0xDA8) | ...`.
Every finder is a byte-pattern search with checks; one that fails switches its feature off (the command then answers false).

## Lua side (Alex's mod)

`IndomitusConquest.BotLink(squad, "follow 12 350")` in `resource\script\multiplayer\modes\conquest\indomitus.lua`.
Switches in `runtime_config.lua` next to it:

| behaviour | switch | commands used |
|---|---|---|
| whole squad stops when shot | `ConquestConfig.CombatHold.StopWholeSquad` | `@stop foot` |
| tank escort (infantry follows a tank), no follow orders while the tank fights | `TankMarch.UseBotLink`, `TankMarch.HoldFollowInCombat` | `@follow`, `@near`, `@stop` |
| role tags `bot_tank` / `bot_artillery` / `bot_escort` | (with the roles) | `@tag+` |
| fall back of a broken squad | `ConquestConfig.FallBack.Enabled` | `@mark`, `@units`, `@enemy`, `@stop foot`, `@home` |
| tank caution | `ConquestConfig.TankCaution.Enabled` | `@enemyinf`, `@friendinf`, `@stop` |

## Still unknown

- Whether a vehicle's brain is at entity+0xDC8 like a human's (the drop-orders call relies on it).
- Whether a move order leaves a tank free to shoot on the way.
- Anything on a dedicated server (the server exe passes the offline test only).

## Versions

- 0.1 (Nov 10 2026, game 1.067): first build, never run in game. Kept in `old\0.1`.
- 0.1.1 (Dec 12 2026): port to 1.069. Hook by repointing the BotApi Lua registration `lea` (no code bytes patched);
  AddOrder flags 5 for the first order; `@follow` re-orders only when the goal moved.
- 0.1.2: `@stop foot`.
- 0.1.3: squad+0xA8 is the leader of a squad on foot, not only a transport (0.1.2 refused every foot squad); a foot
  stop reaches every man.
- 0.2.0: scene tests `@enemy* / @friend* R [N]`, `@units N`, `@mark`, `@home [mode]`; finder `find_scene()`; ini `Queries`.

Build: `build.bat`, test: `build.bat test <binaries\x64>`. Engine details are in the header of `gem_botlink.c`.
