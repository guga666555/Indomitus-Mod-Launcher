# GEM DefDoctrine 0.5

Conquest: the men the engine places on the map's defence markers come from one doctrine (regiment) of the
defender's army. AI defends = the doctrine the conquest Lua plays that battle (0.1). User defends = the doctrine
he has the most research points in (0.2). Either side gets the fall-back men (the PDF, `ig_pdf_`) while that
doctrine has no man at the research stage; the user also while he has researched no doctrine (0.3 user side,
0.4 AI side). Dec 4 2026; 0.4 seen working in game Dec 5 2026.
0.5 (Dec 8 2026): the AI's defenders are the map point's garrison when GEM CampaignLink 0.3 has one. Offline-tested,
not run in game. 0.4 source, dll and ini: `old\0.4\`.

## What it does

- Hooks the one call of the engine's men pool builder (game exe+0x43560F -> exe+0x437370, server exe+0x286FEF ->
  exe+0x288D50; found by byte signature, no fixed address). Editor: nothing to hook, not installed.
- For the length of the builder call every single-breed man of the army whose name (last path part) starts with
  another regiment's prefix gets research stage minimum INT_MAX (unit+0x3D4), so the builder skips him; the values
  are put back right after the call. Men matching no prefix are shared and stay. Guns are not filtered.
- A pool is usable when it has a `lvl1` tier (without one the engine throws `invalid map<K, T> key`).

### The AI defends (session+0x248 set)

- mission var `lua_doctrine_roll` holds a doctrine id of that army = the Lua rolled before the defenders were
  placed (Alex, Dec 4 2026: the garrison spawns after the Lua loads, so this is the normal case): that doctrine is
  used and the var is set back to 0;
- else (0.5, ini `Garrison=1`) the dll asks GEM CampaignLink for the attacked point's garrison (its export
  `cl_garrison_doctrine`, looked up at the battle, so the two dlls may load in either order). A regiment id of
  that army is handled like an own pick and `def_doctrine_id` tells the Lua; log `the garrison, from GEM
  CampaignLink`. No CampaignLink, an older one, no garrison (0) or `Garrison=0`: the next line, as 0.4;
- else the dll picks one from the battle's seed and the games played count and writes its id to the mission var
  `def_doctrine_id`; `IndomitusConquest.RollDoctrine` (indomitus.lua) adopts it and sets it back to 0.
- No usable pool: the fall-back men (`<army>_fallback`, ig = `ig_pdf_`) are tried next. They are a group of their
  own, so no doctrine's regiment holds them (a Cadian garrison has no PDF man). The bot keeps its doctrine: after
  an own pick `def_doctrine_id` still gets the picked doctrine's id.
- No usable pool there either (or no fall-back list, as for tg): an own pick moves on to the army's next
  regiment, a Lua doctrine falls back to the first (base) regiment; nothing usable = the engine's own unfiltered
  pool.

### The user defends (`UserSide=1`)

- The dll reads the campaign research map (singleton getter game exe+0xE4020, server exe+0x28E700; node +0x20
  name, +0x41 unlocked, +0x50 cost, +0x60 requirements) and adds up the cost of every unlocked entry per doctrine.
  An entry belongs to a doctrine when its name is `prog_*_<word>_doctrine` or its requirements chain reaches such
  a tech; an entry reaching two doctrines counts for none.
- Order: most research points, then most entries, then the ini order. The Lua is not told (its doctrine is the
  attacker's).
- Fall-back men (`<army>_fallback=<prefix>[+<prefix>]`, ig = `ig_pdf_`, `none` = off on both sides): a group of
  their own, never part of the regiment whose prefix they also match. Tried in this order until a pool is usable:
  his first doctrine, the fall-back men, his other doctrines. Nothing researched: the fall-back men first.
  In the mod: PDF at stage 1 for everyone, Krieg until 3, Steel Legion until 4, no doctrine until 5.
- `UserSide=0`, or the research finder failing, leaves the user's pool as the engine builds it.

## Files

- `src\gem_defdoctrine.c`, `src\gem_defdoctrine.ini` (regiments per army: `<doctrine id>:<prefix>[+<prefix>]`,
  research words per army: `<army>_research=<doctrine id>:<word>`, ids = `DOCTRINE_IDS` in indomitus.lua)
- `build.bat` -> `dist\gem_defdoctrine.dll` + ini; `build.bat test <binaries\x64>` -> rule tests on fake units
  and a fake research map, finder + call-site patch on the mapped game and server exes, "nothing found" on the
  editor exe
- `re\sig.py` signatures from the game exe, searched in all three exes
- `re\gem_defdoctrine_0.1.c` / `_0.2.c` / `_0.3.c` the older sources, `re\patch_02.py` / `patch_03.py` /
  `patch_04.py` the changes
- `re\savdoc.py` the user-side rule in Python, run over the conquest saves of this PC (read-only)
- `lua\patch_lua.py` the RollDoctrine change (applied Dec 4 2026)
- `launcher\make_launcher.py` test launcher = payload of Guga's 1.0.6 exe + this dll

## Log

`gem_defdoctrine.log` in the payload folder (`server\gem_defdoctrine_server.log` on a hosted game): the install
line (with the research getter, or why it was not found), then one line per battle: the doctrine, where it came
from (`from the Lua` / `own pick` / `the user defends ... his research (N entries read): cad P pts / E, ...`), how
many men were hidden, the pool's tier count and the mission vars as they stood.

## Data check

`_tools\conquest_defenders\check_def.py` prints a table per regiment and research stage (section "pools per
regiment"): run it after editing `lvl()` / `r()` / `rm()` in the conquest `inf_*.set` files.
