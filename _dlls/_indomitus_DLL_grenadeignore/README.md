# GEM GrenadeIgnore 0.2.0 (Dec 26 2026)

## Grenade commands

The Attack panel has a second row of grenades. With the matching mod files installed, each command uses native grenade targeting and shows a separate count.

| Command | Default | Item tags |
| --- | --- | --- |
| throw_inferno_grenade | Shift+F1 | throwable, grenade, inferno |
| throw_gas_grenade | Shift+F2 | throwable, grenade, plague |
| throw_stun_grenade | Shift+F3 | throwable, grenade, stun |

The launcher adds missing shortcuts and leaves existing bindings alone. The mod uses the apthrow tag to keep the standard frag command separate. Infantry Overcharge and Melee Stance move to Special.

Only these three action names use the native throw handler. The engine retains the action index and the original cleanup routine. Enabled=0 disables both the buttons and the dodge rules. If the action layout check fails, the log reports "grenade buttons: OFF". Ship the matching DLL, INI and mod to every player and server.

## Dodge rules

0.1.2: Rule1 `astartes : fraggrenade, mortargas`; `fake_grenade_20` (100mm gas barrage cloud) carries `mortargas` (item and entity tag); the Plagueburst fake 23 does not.

0.1.1: rules `astartes : fraggrenade`, `gasmask : gasgrenade` (Astartes breeds carry `gasmask`); the danger entity tags are matched too (the small gas cloud fake turns into an explosive with no stuff item after `{explosive 1}`); dangers kept without an item are logged. Only `fake_grenade_6` (small cloud) is gas-tagged; the medium / large / xlarge fakes make everyone run.

Launcher payload dll for Call to Arms: Gates of Hell 1.069 (Invictus). Units with a rule's unit tag do not dodge
grenades whose stuff item tags include one of the rule's item tags. Default rules (Alex, Dec 11 2026):

| unit tag | ignores grenades tagged | covers |
|---|---|---|
| `astartes` (SM + CSM breeds) | `fraggrenade`, `gasgrenade` | frag / stick / deathcult / SM frag / ork frag stikkbomb; gas grenade, ork fungus stikkbomb, gas cloud fake grenades |
| `gasmask` (Krieg etc.) | `gasgrenade` | gas only |

Everything else still makes them dodge: krak, melta, inferno, stun grenades and explosives (satchels, mines).

Offline tests cover the game, server and editor executables for 1.069. The three throws and their counts were tested with the mouse in the editor. Shortcut labels were checked visually. Keyboard activation and multiplayer are unverified.

## How it works

- Engine: `Actor::eGrenadeScanner` vtable slot 2 = the scan (sets `+0x10` found, `+0x28` the danger). Details:
  `_notes\grenade_ignore_dll_plan.md`.
- The dll swaps slot 2 (one compare-exchange). A unit with no rule tag runs the engine's own scan, untouched. A unit
  with one runs a copy of the scan that calls the engine's own helpers (early-out, dynamic_cast, speed) and passes over
  any danger whose stuff item has an ignored tag.
- Startup: class by RTTI, slot 2 by its full byte signature (game / server share one, the editor has its own:
  `src\sigs.h`, made by `re\facts.py`), every engine address from fixed spots inside it. Anything off = not hooked,
  and the log says why. Entity tags: TagContainer offset from the `{tags}` action (as KnightHUD / TeamTags).
- Runs in the brain tick inside the quant (reads only the unit's own tags and the candidate's item).

## Mod files it needs

The item tag `gasgrenade` on every gas item (added Dec 11 2026; backups `Indomitus_backups\gas_grenade_tags_2026-12-11`):
`set\stuff\grenade\gas_grenade.grenade`, `set\stuff\_ork\grenade\ork_stikkbomb_fungus.grenade`, and
`fake_grenade_6 / _20 / _23 / _30.grenade` (these got `{tag "grenade gasgrenade"}`). A new gas item or fake grenade
needs the tag too.

## ini (`gem_grenadeignore.ini`, section `[GrenadeIgnore]`)

| key | default | |
|---|---|---|
| `Enabled` | 1 | |
| `Log` | 1 | `gem_grenadeignore.log` beside the dll (`_editor` / `_server` suffix) |
| `LogItemTags` | 20 | logs the item tags of the first N dangers a rule unit sees |
| `Rule1`..`Rule8` | see above | `unit_tag : item_tag, item_tag` (exact names) |

## Unproven (check the first log)

- That a `.grenade` file's `{tag}` words are the list the engine checks for `grenade` (item desc `+0x11E0`). The
  `LogItemTags` lines show the real list: if `gasgrenade` / `fraggrenade` are missing there, nothing is ignored.
- Whether a child `{tag}` replaces the pattern's tags. The fake grenades list `grenade` themselves, so they stay
  grenades either way.
- The grenade path of the copy (dynamic_cast, item tags, speed test) ran on fake objects only. Parity with the real
  engine function is tested only on the explosive / range / flag paths.
