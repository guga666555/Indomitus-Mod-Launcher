# GEM MinimapSide 0.1 — `{able "minimap"}` per side

Indomitus Launcher payload DLL (`gem_minimapside.dll` + `gem_minimapside.ini`). Game, editor and hosted-game server.
**Not yet run in the game or the editor** (see "Checked / not checked").

## The command

`{able "minimap" 0}` and `{able "minimap" 1}` take a side after the number: `enemy`, `ally` or `neutral`.

```
{able "minimap" 0 enemy}		; enemies of this unit no longer have it on their minimap; everyone else does
{able "minimap" 1 enemy}		; they have it again
{able "minimap" 0 enemy neutral}	; several sides in one command
{able "minimap" 0}			; as before: on nobody's minimap
```

| Side | Whose minimap |
|---|---|
| `enemy` | players at war with the unit's owner |
| `ally` | the owner himself and his allies |
| `neutral` | players who are neither. For a unit nobody controls (an empty vehicle): everybody |

- **The plain command is the main switch and stays separate.** A unit is on a player's minimap if the main switch is on
  and that player's side is not switched off. So `{able "minimap" 0}` ... `{able "minimap" 1}` (a deep strike, for example)
  does not bring back a side that was taken off with `0 enemy`; only `1 enemy` does.
- For a unit that starts hidden, in its `.def`: `{able "minimap" "minimap_hide_enemy"}` (also `minimap_hide_ally`,
  `minimap_hide_neutral`). The `0 enemy` form is for scripts only.
- `{able}` already has an ability called `neutral`. Right after `minimap 0` or `minimap 1` the word now means the side;
  the ability itself goes in its own `{able neutral 1}`, as the vanilla scripts write it.

## What it does not do

- It hides the mark on the minimap, not the unit: in the 3D view and for the AI nothing changes.
- Icons that `minimap.set` gives to a **tag** (`{view "..." {tags "..."}}`) are drawn for everyone, as they are with the
  plain `{able "minimap" 0}`.

## Multiplayer

The host runs the script and sends the command to every player's game, which each apply it, so it works for `{able}` as
it always did. Each game then decides for the player who sits there. A player without this DLL reads
`{able "minimap" 0 enemy}` as `{able "minimap" 0}`: the unit is on nobody's minimap for him.

## Settings (`gem_minimapside.ini`)

| Key | Default | |
|---|---|---|
| `Enabled` | 1 | 0 = the DLL does nothing |
| `Log` | 1 | start-up, and each `{able minimap 0/1 <side>}` the game reads from a script |

## Log

`gem_minimapside.log`, `gem_minimapside_editor.log`, `gem_minimapside_server.log` next to the DLL in the payload folder:

    [GEM MinimapSide 0.1] installed | {able} parser exe+0x7546F0 | minimap unit test exe+0xB3FF70
    sides ready: {able} names 21 to 25 of 32 are the dll's
    read {able minimap 0 enemy}

The `read` lines come when a script file is loaded, not when the command runs. No such line = the game never read that
script, or `minimap` and the side are not in the same `{able ...}`.

## How it works

`minimap` is one of at most 32 named on / off bits of a unit (`unit+0xDAD`), and the minimap asks one function per unit
whether to draw it. The engine's bit knows no sides, so the DLL
1. adds five names to the engine's list: `enemy` and `ally` (words for the parser) and `minimap_hide_enemy`, `_ally`,
   `_neutral` (the state). The engine uses 21, so 6 stay free;
2. lets the engine read `{able ...}` and turns "minimap 0" + side into "minimap_hide_<side> 1" (one entry in the command's
   table);
3. redirects the minimap's one call of its test (4 address bytes): if the engine says "draw it" and the unit has a hide bit,
   the relation between the unit and the player at this PC decides, with the same engine function that picks the mark's
   colour. The server draws nothing, so it gets only 1 and 2.

Everything is found by its code. If something is missing the log says what and nothing is changed.

1.069 addresses (exes of Nov 17 2026), parser / minimap call / test: game exe+0x7546F0 / 0xB3F71B / 0xB3FF70; editor
+0x5C8460 / 0xA6608C / 0xA66640; server +0x567990 / 0x9352AB / 0x935B00.

## No vanilla way

Looked for first. `{able "minimap"}` is one bit for all players; `minimap.set` picks icons by props and tags, without
sides; a check for the local player around the command does not work online, because clients do what the host sends. The
only exception is the tag `bleeding`: its icon is not drawn for enemies. But the engine treats a unit with that tag as a dying
soldier in about ten other places.

## Checked / not checked

Checked offline (Dec 26 2026), in a CPU emulator:
- the rules (18 checks), on a stand-in engine;
- the built DLL loaded into the 1.069 game, editor and server exes: only the places above change. Then, with the engine's own
  name list, `{able}` parser and runner, unit-file reader, minimap test and friend / enemy test: own, allied, enemy and neutral
  units and an empty vehicle, for each side (about 20 checks per exe; the text reader and the "is it selected" test
  replaced);
- no other DLL of the repo touches this code.

Not checked: the running game and editor, a real multiplayer match, saved games (the engine writes these bits by name, so
they should be kept).

`build.bat test <binaries\x64>` runs the rules, the finder and the patch on Windows.
