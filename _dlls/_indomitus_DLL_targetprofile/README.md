# GEM TargetProfile 0.2

Invictus for Gates of Hell 1.069 x64. The private Invictus launcher loads gem_targetprofile.dll and gem_targetprofile.ini into game, editor and dedicated server. All multiplayer participants should use the same mod data and payload.

## Assign a breed

Add **one** `"target_<name>"` to the breed's existing `{tags}` block. Keep the other tags. Use lowercase names. GEM BreedTags transfers the breed tags to the human actor. The suffix selects the matching class in `resource/set/target/ammo.set` and the `{class <name>}` rules in the active selector includes.

| Breed tags (examples) | Target class |
| --- | --- |
| `"target_astartes"` | `astartes`, without granting any Marine traits |
| `"astartes" "target_human"` | `human`, retaining Marine traits |
| `"astartes" "target_terminator"` | `terminator` on a human actor, retaining Marine traits |
| `"astartes"` alone on ordinary human-class infantry | `astartes` as before |

A missing, empty or conflicting assignment logs a warning and uses the old behaviour. Human-class Marines still use `astartes` when available. Other actors keep their native profile. Different explicit assignments never compete by tag order. Identical duplicates are harmless. Only human actors respond to these tags. Weapons, movement, armour and abilities keep their existing rules.

## Create a new profile

1. Run **Create target profile.cmd** from this folder. Enter a new name such as `veteran` without the prefix. Choose `human` or `astartes` to copy. Review the summary and approve the write.
2. The helper backs up the affected files under Documents/Indomitus_backups and creates three independent ammo lists plus a ranking rule after each matching source rule. It does not edit breeds. The earlier rule can win a mixed-target tie.
3. Add the tag to each intended breed and tune the new lists in `ammo.set`. Restart through Invictus and spawn fresh units. Use matching game data on all peers. No DLL build, launcher rebuild or INI entry is required.

For command-line use, `python -B create_profile.py veteran --from astartes` previews the change. Append `--apply` to write. To create lists manually, use `{veteran in_bush ...}`, `{veteran in_cover ...}`, then `{veteran ...}` inside `{select_ammo}`. The last one needs at least one ammo row. The conditional lists are optional. Use `{class veteran}` for selector rules and `"target_veteran"` for the breed.

## Tuning

Edit the three independent lists per class in `resource/set/target/ammo.set`. Their order is bush, cover, then a nonempty default. Enemy ranking lives in the includes listed by `select.set`.

| Class | Assignment | Ammo priorities |
| --- | --- | --- |
| `human` | Ordinary untagged humans, including Scouts | Original human lists |
| `astartes` | 157 SM and 51 CSM breed files with `"astartes" "gasmask" "target_astartes"` | Plasma before melta and lascannon. Krak rockets before frag. Standard bolts before frag rockets. |
| `terminator` | 37 fauna actors with native `{targetClass "terminator"}` in `troopers_terminators.inc` and its generated track variant | Melta and lascannon before plasma. Keeps krak, drops frag rockets, frag grenades and stuns. Retains Knight sweep. |

Both profiles allow AP, HEAT, anti-tank missiles and krak for AI and player units. Lasguns and multilasers have an explicit `lasgun_target` row ahead of `small_arms`. Firing without penetrating is intentional. Damage, effective range, physical penetration and target ranking are separate.

Vehicle melee comes before lasguns and other small arms. Terminator targets put infantry melee below small arms. Both profiles exclude gas, incendiary grenades and rockets, stuns, airburst, incendiary mortars, white phosphorus and demolition charges. Use specific grenade tags. General grenade and rifle-grenade tags can select unwanted items even if their dedicated rows are absent. These rules govern automatic ammo choice. Area damage and manual fire are separate.

Actual Terminators retain `{targetSelector "fauna_bullet"}` for their own weapons. Keep the fauna gameplay props. After changing the shared foot definition, regenerate the track variant with `_tools/terminator_port/track_test/make_term_track_variant.py`. The native class bypasses the human tag lookup, so the DLL log need not show a Terminator override.

The hook redirects two calls to the engine's target record getter. The engine reads just the first name from those results. The third call reads the weapon tag container following that name and must always receive the original record. The DLL uses the loaded default list's name for the duration of the query and stores no actor or list pointers between calls.

## Checks

Run `python -B audit_marines.py` for the assignments, generated definitions and 402 inventory checks. Run `python -B grenade_policy.py --verify` to check that excluded items match zero rows, including disabled ones. Run `python -B ammunition_coverage.py` for all ground rounds tagged `pierce`. The checks use authored tags. Update the expected counts or choices after intentional changes. `python -B test_profiles.py` checks the creator on throwaway copies. Avoid rerunning the one-time migrations.

For DLL development, run `build.bat test` in this folder to rebuild and exercise the installed game, editor and server functions on synthetic targets (expected output: `test_expected.txt`). The profile helper scripts named above (`Create target profile.cmd`, `create_profile.py`, the audits) live in Alex's tools folder, not in this repo.

After restarting through Invictus, let enemies automatically engage a tagged unit on foot. Check the payload log `gem_targetprofile_editor.log`, `gem_targetprofile.log` or `gem_targetprofile_server.log`. With `Log=1`, it reports installation and the first match per profile separately for ammo and selector. Diagnostic output is limited to 32 unique profile names per path. A session with only ordinary untagged humans should show no matches. The editor scene alone does not exercise combat. Check BreedTags if the unit's tag is missing. An unrecognised executable leaves the hooks off and logs the reason.
