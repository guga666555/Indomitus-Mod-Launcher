# GEM Forcefield 0.3.4

0.3.4 (Dec 17 2026, dll QC small items, cleared by Alex; offline tests OK, NOT run in game): the table of psyker shield owners holds 4096 shields and
gives up an old one when it is full (512, never emptied: late in a long session new shields were not remembered); an empty `Tag=` says NOT installed.

Call to Arms: Gates of Hell 1.069 (game, editor, server). Built for Invictus forcefields.

Status (Dec 11 2026, 9 PM): 0.3.3 built (item 5 below; offline test ALL OK on the three exes, untested in game).
0.3.2 ran in the editor without a crash (Dec 11 2026 evening). Earlier: 0.3.2 built (0.3.1 crashed the editor in its create hook on an entity that is not physical: see
`_notes\dll_hooks.md`, the 0.3.2 bullet); offline test ALL OK on the game, editor and server exes, including the real
engine filter, the real engine collides() (73 cases per exe) and the real engine dead test called through the
hooks, the create hook and the spawn records. 0.3 / 0.3.1 NOT run in game yet. 0.2 was run in game (Dec 9-10 2026: AI fires at / out of carried
shields). 0.3.0 was never used in game: shield contact was still off in the data when it shipped.

## What it does

1. Blasts (0.1). A forcefield that is up stops all the blast energy that passes through it. Units behind it,
   including its wearer, take nothing from a blast centred outside the bubble. The shield still takes that
   blast itself and loses HP by its energy (its own `{on blast}`). Friendly blasts are treated the same way.
   A blast centred inside the bubble still reaches the wearer first, because the engine's sphere test hits a
   sphere only at its exit when the ray starts inside it.
2. AI fire through carried shields (0.2). The engine's AI aim trial (a test shot before every auto-fire
   decision) skips worn ITEMS: a psyker's forcefield item never blocked AI fire. A carried shield (Terminator
   Iron Halo `ff_terminator`, Knight `ff_knight`) is placed on its carrier by a placer, so the trial hit
   the shield first and failed: enemy AI would not auto-fire at a unit inside an up carried shield, the
   carrier would not auto-fire out, and friendly AI would not fire past it. 0.2 makes every engine query that
   skips items also skip a linked entity tagged `forcefield`. Real rounds, blasts and melee do not skip items,
   so the shield still stops rounds and takes their damage.
3. Grenades and pieces (0.3, judged exactly in 0.3.1). Shield volumes carry contact (40k_forcefield.ext /
   .inc, `_tools\gem_forcefield\ff031_data.py`). Every engine `collides(A, B)` call (two in the contact pair gate,
   one in the grenade flight sweep) goes through the hook. When one side is an up shield, the other side meets it
   only if it is a grenade or a moving piece with collider profile `PieceCollider` (`particle.fire`: flame,
   plasma, melta, plague pieces), coming in from outside, and not own / allied. Units, vehicles, buildings,
   contactors, resting mines, debris and other shields never meet a shield, and a down shield meets nothing.
   - Shape: the shield's box gives its surface model: a bubble = the box ellipsoid; the Knight's dome (every box
     half size >= 80) = an ellipsoid standing on the box bottom (follows the dome within 9 degrees).
   - Grenades in flight: the sweep's hit record says which face of the shield volume the flight step hits.
     A step that enters the volume from outside meets it; one that hits a face looking inward (a Knight panel
     seen from inside the dome) passes. A step that starts inside the volume passes when it moves out, or when
     it was thrown from inside: its thrower stood within the shield (a bubble's level footprint, the dome
     model; a hand grenade is created in the thrower's hand at his feet when he draws it), or, for a grenade
     with no spawn record, it starts deep inside a bubble. A grenade that met this shield before must clearly
     move out to pass (the model's normal is up to 27 degrees off a Knight facet). Otherwise it was swallowed by the moving shield (a walking Knight / Terminator overtook it,
     or a grenade pinned on it; one that met this shield before always is): it meets the shield and the dll
     moves the hit point out along the surface normal, never downward (to the surface + 0.25 for a bubble,
     + 12 for the Knight's panels), so the engine pins it outside. A simulation of a walking Knight with the
     real panels (`scratchpad ff031\dome\sim.py`, Dec 11 2026) gave no grenade through the up arc.
   - Pieces never sweep. 0.3.1 hooks the engine's entity create function and records, for every piece and grenade
     (collider `PieceCollider` / `GrenadeCollider`), its spawn point and its spawner's side (the actor, or a
     weapon's holder, or the piece that spawned it). A piece spawned inside the shield's box passes; one spawned
     outside meets the shield while it flies on from its spawn point, even past the shield's centre (big steps),
     and passes once it has turned back (bounced). With no record: moving toward the shield's centre meets.
   - Own / allied: a grenade's thrower (its stuff extender), else its spawn record; a piece's spawn record. The
     carrier's player or (with `Allies=1`) an allied player passes. Side unknown = met.
   - A grenade nobody threw (script-spawned) is judged like a piece, from its spawn record.
   - A unit under direct (WASD) control is never pushed back by a shield (the engine's foot push query), also
     with `Block=0` or `SeeThrough=0`.
   - Known limits: a fast piece can step through a thin Knight panel between two frames and never touch it.
     A grenade pinned on a walking Knight is pushed along with the shield (the engine keeps its velocity): it
     can slide off the side of the up arc, or ride up the dome, and fall in through a down arc. "Thrown from
     inside" uses where the thrower drew the grenade, not where he threw it. Log=1 writes the box of the first
     12 shields judged: a Knight's should be about +-158..164 x -10..274 around it (the dome model assumes so).
4. `{if dead}` on a shield answers for its wearer (0.3.1). The engine's `{if dead}` in a shield's own script
   tests the shield; `with_linked_entity` does not reach worn items. With the hook, on an entity tagged
   `forcefield` that hangs on a man (worn item, or placed on him), `{if dead}` is true when the man is dead or
   being deleted (and, with `WearerDown=1`, downed). The worn psyker / Iron Halo shields ask it in their 5 s
   ping loops and delete themselves (`ff_wearer_dead`). Anything else keeps the engine's own test.
5. Psyker shield on a non-psyker (0.3.3, Dec 11 2026, Alex: "Build the dll check"). On a shield carrying
   `RejectTag` (`psyker_ff`, added by the psyker_ff block of 40k_forcefield.inc) whose human holder lacks
   `NeedTag` (`psyker`, the breed tag gem_breedtags copies onto the man), `{if dead}` is true whatever his state, so
   a psyker forcefield a non-psyker took (looted from a downed psyker, handed over) deletes itself at its next 5 s
   ping. Order: dead / being deleted, then not his, then downed (a downed psyker keeps his, a downed non-psyker loses
   it). Guards, each one keeps the shields on any doubt: (a) checked once, at the first candidate: gem_breedtags.dll
   loaded, its ini not `Enabled=0`, its ApplyBreed hook found in the exe's code (a 14-byte `jmp [rip]` into its image;
   log "breed tags checked: ... hook found") and its log (when it names this exe) not reporting "container sanity check
   failed"; else one WARNING line and the reject stays off; (b) it arms only once a `psyker_ff` wearer carrying `psyker`
   has been seen (log "RejectTag psyker_ff armed"); (c) a man once seen carrying `psyker` while wearing a shield keeps
   that shield for good, whatever a later tag read says (one "kept" line). Off too when the entity layout is unverified
   (query filter finder failed) or the dead hook is not installed; a holder tag vector that does not look like one keeps
   the shield (one WARNING line). Iron
   Halo, Terminator and Knight shields carry no `psyker_ff`. Replaces the old `forcefield_checker` mission trigger
   (removed Nov 10 2026). Map / save loads keep the saved `{Tags}` and the breed's tags are added again at scene entry
   (review static read, Dec 11 2026); `psyker_tag_scan.py` (this folder) lists every psyker in the maps and saves and
   whether his saved tags carry `psyker` (Dec 11 2026: 11 psykers, all fine).

A shield = a linked entity with entity tag `forcefield` and without `depleted` (both set in the ini). The blast
part needs the shield's volume to have `{blast 1}`. The see-through part ignores `depleted` (a down shield
has its bullet volumes off anyway).

## Files

- `dist\gem_forcefield.dll` + `gem_forcefield.ini`, in the same folder. The log is `gem_forcefield.log`
  (or `_editor.log` / `_server.log`) next to them.
- `dist\gem_inject.exe` + `inject.bat`: in-house test helper only.
- `src\gem_forcefield.c`, `src\gem_forcefield.ini`, `build.bat`: the source. `build.bat test <binaries\x64>`
  runs the finder tests, the fake-data tests of the hooks, the real engine filter through hook 2 and the
  real engine collides() through hook 3 (58 cases per exe, sweep cases with a fake hit record in rbx), the
  create hook with a fake engine create, record reuse, the push-query cases, and `{if dead}` through the
  patched vtable slot with the real engine wrapper and dead test behind it.
- `ff031_data.py`: the one-time data change: shield contact on, and the worn shields' ping loops call
  `ff_wearer_dead` on `{if dead}` (refuses a second run).

## Ini

`Enabled`, `SeeThrough` (0.2 part on / off), `Block` (0.3: 1 = up shields meet incoming grenades / pieces,
0 = shields meet nothing; also turns the create hook off), `Allies` (0.3.1: 1 = allied fire passes like own),
`PieceCollider` (0.3), `GrenadeCollider` (0.3.1), `WearerDead` (0.3.1: 1 = `{if dead}` on a shield answers for its
wearer), `WearerDown` (0.3.1: 1 = a downed wearer counts as dead), `RejectTag` / `NeedTag` (0.3.3: a shield carrying
RejectTag on a man without NeedTag counts as dead; empty RejectTag = off), `Tag`, `OffTag`, `Log`, `Diag`, `EntityTagsOffset`.
0.3.3: tag values (Tag, OffTag, RejectTag, NeedTag) end at the first `;`, blank or tab; NeedTag is also lowercased (breed
tags arrive lowercase through gem_breedtags; script tags are case-sensitive and kept as written).

## Launcher integration

Plain dll (no proxy). It patches in `DllMain`, so it can be injected any time before a map loads.
Shipped in Desktop\Invictus.exe by `_tools\gem_unithistory\launcher\make_invictus.py`.

- It must run on every machine in multiplayer, and on a host server, with the same ini (every key but `Log` and
  `Diag`).
- Blasts: patches one call displacement (an `E8` in the blastwave loop) to a thunk near the exe.
- AI fire: swaps the first instruction of the scene-query entity filter (game exe+0xA40F70, editor
  +0x8C06E0, server +0x852E10; `mov [rsp+8],rbx`) for a jump to the hook, with one atomic 8-byte write. The
  hook calls the engine's filter through a trampoline first and only ever turns an accept into a reject.
- Collisions (0.3): repoints the three `E8` calls to collides() (game exe+0x73A5A0, editor +0x5AD730, server
  +0x54D880) to thunks; the grenade-sweep thunk also passes the sweep's hit record (`rbx` at that call, checked
  by signature). The hook calls the engine's collides() first and only ever turns true into false. It finds
  the grenade / body simulator and stuff extender vtables by RTTI name and the player relation function by
  signature.
- Spawn records (0.3.1): swaps the first 5 bytes of the entity create function (game exe+0x718EE0, editor
  +0x58B1D0, server +0x52BCD0) for a jump to the hook (one atomic 8-byte write); a trampoline runs the moved
  instructions. Records only non-local entities, keyed by entity id. The shield box comes from the entity's
  spatial node (+0x5A8, found by signature).
- Wearer dead (0.3.1): swaps slot 1 of the eCondition_Dead vtable (found by RTTI; its test function by
  signature, game exe+0x76B640, editor +0x5E24C0, server +0x57E980) for the hook, one atomic 8-byte write.
- Each part installs on its own. If a site is already patched or the exe build is unknown, the log says
  `blasts OFF: ...` / `aim see-through OFF: ...` / `shield collisions OFF: ...` / `spawn records OFF: ...` /
  `shield box OFF: ...` / `wearer dead OFF: ...` and that part does nothing or falls back.
