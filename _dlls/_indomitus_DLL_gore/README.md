# GEM Gore 0.1 — torn wounds

Indomitus Launcher payload DLL (`gem_gore.dll` + `gem_gore.ini`). Game, editor and hosted-game server.
**Not yet run in the game or the editor** (see "Checked / not checked").

![intact, engine only, with GEM Gore](preview.png)

## The script command

The engine has a command no script of the game or the mod used:

| Command | What it does |
|---|---|
| `{bone truncate "<bone>"}` | hides that bone's part of a skinned model and everything below it, for good (animations no longer move it) |
| `{bone show "<bone>"}` | unlocks it again |

On its own the cut is clean: a smooth patch or an open hole. With GEM Gore the cut bone keeps a small rest of its own
mesh, shortened, narrowed, pressed toward the wound, and tilted and twisted at random: a ragged stump. No new models and
no change to the scripts. The stump has the texture of the limb it comes from, not raw meat; the blood is the script's job.

## Tyranid script (`mod_side`)

`mod_side\40k_human\40k_tyr_gore.inc` takes heads, arms and legs off warriors (and primes), lictors, raveners and
termagaunts, at the shoulder / hip or at the elbow / knee (50 : 50), with the purple `tyr_blood_*` effects.

1. Copy it to `resource\set\interaction_entity\40k_human\`.
2. In `40k_human.inc` add one line under `(include "40k_human_defines.inc")`:

       (include "40k_tyr_gore.inc")

It adds its own handlers to the ten `decapitate_*_fx` / `amputate_*_fx` events, so it runs on everything that already
takes limbs: explosions, blast gibs and `melee_gib_1..4`. Bullets do not: `process_bullet_hit` asks for the volumes
`head`, `hand1r`..., and a Tyranid's volumes are named `tyr_wrr_head`, `tyr_wrr_foot1r`...

Raveners, lictors and gaunt legs have no gib models yet: warrior / hormagaunt limbs or meat fly off instead.

## Settings (`gem_gore.ini`)

One line per bone name, or part of one; the longest match wins, `*` is the rest:

    calf = 1.15  0.36  0.85  0.85  28  45
           at    length width flat tilt twist

| Value | Meaning |
|---|---|
| `at` | where the stump sits: 0 = parent joint, 1 = the cut joint, above 1 = sticks out |
| `length`, `width` | how much of the limb is left, along it and across it (1 = all) |
| `flat` | how deep it stays toward the wound (0.4 = pressed flat) |
| `tilt`, `twist` | random slant and turn in degrees, different for every cut |

`<bone> = point` leaves nothing, `<bone> = stock` is the engine's own cut, `Torn=0` is the engine's cut everywhere.

In the **editor** the ini next to the DLL (`%LocalAppData%\Indomitus Launcher\payload\<code>\gem_gore.ini`) is read again
when you save it: change a number, kill the next unit, look. Then copy the numbers into `src\gem_gore.ini`. The game and
the server read it once, at start.

## How it works

`{bone truncate}` is class `eAction_ProcessBone`, mode 3. It multiplies the bone's local matrix by 0.005 (position too, so
the part folds into the parent joint), calls `SetLocal(bone, matrix)`, then `EnableBone(bone, false)`. The DLL redirects
that one `SetLocal` call (4 address bytes): it builds its own matrix, sends the bones right below to a point (scale 0.001)
and passes the result to the engine's `SetLocal`.

0.001 instead of 0.005: the lictor's hoof hangs on `..._r_hoof` under `..._master`, outside the leg, so the faces between
foot and hoof stay as a thread from the wound to the ground. At 0.005 it shows as a dotted line, at 0.001 it is thinner
than a pixel. That is why the script also truncates the hoof.

The call is found by its code (exactly one match), and the callee, the name field (`+0x1C8`) and the child list
(`+0x158 / +0x160`) are confirmed by signatures before anything is written. If one is missing the log says so and nothing
is changed: the scripts then give the engine's clean cut.

1.069 addresses (exes of Nov 17 2026): game call exe+0x770C4A, `SetLocal` +0x5CFA60; editor +0x5E706A, +0x43E980; server
+0x583F8A, +0x3E87B0.

## Log

`gem_gore.log`, `gem_gore_editor.log`, `gem_gore_server.log` next to the DLL in the payload folder:

    [GEM Gore 0.1] installed | truncate call exe+0x770C4A, SetLocal exe+0x5CFA60 | 10 cut lines, Torn=1
    cut 1: #wrr_rig-bip01_r_calf -> torn (line "calf", at 1.15), 1 bone(s) below

No `cut` line after a kill = the script did not ask for a cut (wrong unit, or the include line is missing).

## Checked / not checked

Checked offline (Dec 24 2026):
- the finder and the patch on the three 1.069 exes (`build.bat test <binaries\x64>`);
- the built DLL loaded in a CPU emulator with each real exe: it installs, the engine's own truncate code runs through it
  with the warrior's skeleton, the leg is locked, the next animation frame is ignored on the stump, a second cut higher up
  keeps the first stump, no register is damaged;
- 20000 random stumps: finite, never inside out, never larger than the ini allows;
- the look, on the mod's own meshes and skeletons in their rest pose (`preview.png`, drawn with the DLL's code);
- the script: every bone, event, tag, effect and gib name against the files of Indomitus_001 / _002.

Not checked: the running game and editor, multiplayer, saved games.

## Good to know

- Anything linked to a cut bone (a weapon in that hand) is dropped by the engine's command.
- A bone below an earlier cut is locked: a second truncate on it does nothing. Cutting higher up works.
- `{bone show}` brings back what the animation moves; use truncate on the dead only.
- Works on any skinned unit, fauna too, once a script names its bones.
