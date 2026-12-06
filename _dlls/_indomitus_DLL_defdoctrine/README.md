# GEM DefDoctrine 0.4

Conquest: the men the engine places on the map's defence markers come from one doctrine (regiment) of the
defender's army. AI defends = the doctrine the conquest Lua plays that battle. User defends = the doctrine he has
the most research points in. Either side gets the fall-back men (the PDF, `ig_pdf_`) while that doctrine has no
man at the research stage; the user also while he has researched no doctrine. Game 1.069.

## How the engine places defenders (static read of the 1.069 exe)

- The engine fills the map's `cmp_def` markers itself, no Lua and no trigger. Men = random single-breed conquest
  entries (unit+0x3B8 byte) that carry the army tag (`ig` / `tg`) and a `lvlN` tag and lie inside `r()` / `rm()`
  of the research stage; guns = `"emplacement"` entries. Doctrine and the user's research are not read.
- The men pool builder (game exe+0x437370) sorts those men into tiers `lvl1`, `lvl2`, ...; the caller then tries
  the tiers upward against the defence budget. A pool without a `lvl1` tier throws `invalid map<K, T> key`.
- Unit record: name `std::string` +0x48, tags vector +0x380 / +0x388, single-breed byte +0x3B8, research stage
  minimum +0x3D4, maximum +0x3D8. Who defends: session+0x248 (set = the user attacks = the AI defends).

## What the dll does

- Hooks the one call of the builder (game exe+0x43560F -> exe+0x437370, server exe+0x286FEF -> exe+0x288D50;
  found by byte signature, no fixed address). Editor: nothing to hook, not installed.
- For the length of the builder call every single-breed man of the army whose name (last path part) belongs to
  another group gets research stage minimum INT_MAX (unit+0x3D4), so the builder skips him; the values are put
  back right after the call. Men matching no prefix are shared and stay. Guns are not filtered.
- A pool is usable when it has a `lvl1` tier; if not, the next group in the order is tried (another builder call).

### The AI defends

- mission var `lua_doctrine_roll` holds a doctrine id of that army = the Lua rolled before the defenders were
  placed: that doctrine is used and the var is set back to 0;
- else the dll picks one from the battle's seed and the games played count and writes its id to the mission var
  `def_doctrine_id`; `IndomitusConquest.RollDoctrine` (indomitus.lua) adopts it and sets it back to 0.
- No usable pool: the fall-back men (`<army>_fallback`, ig = `ig_pdf_`) are tried next. They are a group of their
  own, so no doctrine's regiment holds them. The bot keeps its doctrine: after an own pick `def_doctrine_id`
  still gets the picked doctrine's id.
- No usable pool there either (or no fall-back list, as for tg): an own pick moves on to the army's next
  regiment, a Lua doctrine falls back to the first (base) regiment; nothing usable = the engine's own pool.

### The user defends (`UserSide=1`)

- The dll reads the campaign research map (singleton getter game exe+0xE4020, server exe+0x28E700; `std::map`
  head at +0x10; node +0x19 is-nil, +0x20 name, +0x41 unlocked, +0x50 cost float, +0x60 / +0x68 requirements
  `vector<std::string>`) and adds up the cost of every unlocked entry per doctrine. An entry belongs to a doctrine
  when its name is `prog_*_<word>_doctrine` or its requirements chain reaches such a tech; an entry reaching two
  doctrines counts for none.
- Order: most research points, then most entries, then the ini order. The Lua is not told (its doctrine is the
  attacker's).
- Tried in this order until a pool is usable: his first doctrine, the fall-back men, his other doctrines. Nothing
  researched: the fall-back men first.
- `UserSide=0`, or the research finder failing, leaves the user's pool as the engine builds it.

## Ini

`Enabled`, `Log`, `Armies`, per army `<army>=<doctrine id>:<prefix>[+<prefix>],...` (first = base regiment),
`<army>_research=<doctrine id>:<word>,...`, `<army>_fallback=<prefix>[+<prefix>]` (`none` = off), `LuaVar`,
`DllVar`, `UserSide`, `PickBy` (`seed` = same pick on every machine, `time` = from the clock).

## Files

- `src\gem_defdoctrine.c`, `src\gem_defdoctrine.ini`
- `build.bat` -> `dist\gem_defdoctrine.dll` + ini; `build.bat payload`; `build.bat test <binaries\x64>`
- `test_expected.txt` the offline test output of the packed build on game 1.069

## Log

`gem_defdoctrine.log` in the payload folder (`server\gem_defdoctrine_server.log` on a hosted game): the install
line (with the research getter, or why it was not found), then one line per battle: the doctrine, where it came
from (`from the Lua` / `own pick` / `the user defends ... his research (N entries read): cad P pts / E, ...`), how
many men were hidden, the pool's tier count and the mission vars as they stood.

## History

0.1 AI side from the Lua's doctrine; 0.2 user side from his research; 0.3 PDF fall-back group on the user side;
0.4 the same on the AI side (all Dec 4 2026). First in-game run Dec 5 2026.
