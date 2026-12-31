# GEM Melta 0.1.18

Cone blast for melta weapons. Engine hook dll for Call to Arms: Gates of Hell 1.069 (game, editor, server).

## What it does
A weapon whose set file has the tag `melta_cone` fires a cone of heat instead of a flying round. The engine still
launches its round (the AI needs it to aim and to decide to shoot), and the dll ends that round at once (`Round=0`).

Per shot the dll finds every unit inside the cone that the blast can reach and raises a script event on it:
`<prefix>0` (full power), `<prefix>1`, `<prefix>2`, `<prefix>3` (edge). The dll deals no damage itself: the mod's
handlers for those events do (hull damage, burning, crew kills, force field damage).

Weapon tags:
- `melta_cone`: the weapon is a cone weapon.
- `cone_len_<m>`: reach in metres. `cone_full_<m>`: full power up to, metres. `cone_deg_<N>`: half angle, degrees.
- `cone_ev_<prefix>`: event prefix for this weapon (default `melta_b` from the ini), so weapon classes can have
  their own damage.

Rules of the blast:
- It travels: units are hit when the blast front reaches them, not in the frame of the shot.
- Everyone in the cone is hit: enemies, neutrals, the firer's own side, the dead and the downed. Never the firer,
  the unit he is aboard or anyone else aboard it.
- Walls, buildings, wrecks and other props that stop bullets stop the blast.
- Plants (def props in `FloraProps`, default `tree,bush,wheat`) never stop it and get `FloraEvent` (default `burn`,
  the game's own flora fire).
- Kill credit (`KillCredit=1`): before each event the firer is written into the victim's "who hit me last" record,
  so kills count for him (kill feed, veterancy, GEM KillReward). For his own side he is named without his player,
  or the engine would drop the damage while friendly fire is off.
- Network games (`AllowMultiplayer=1`): the cone runs on the host; damage is decided there.

## What the mod must have
- The weapon tags above on the melta weapon sets.
- Handlers for the band events on men and vehicles. Without them a cone weapon does nothing at all.
- Vehicle hull damage in the mod's handler goes through GEM ContactDamage, so that dll must be in the payload.

A mod without the tags is not affected: the dll does nothing for weapons that lack `melta_cone`.

## Settings
`gem_melta.ini`, next to the dll. Every key is explained in the file. `Enabled=0` loads nothing.

## Build
`build.bat` (zig cc, as the other dlls); `build.bat payload` also copies dll + ini into `launcher\payload`.
The dll in `launcher\payload` was built with this file from these sources, byte for byte.

## Test state (Dec 30 2026)
- Offline: bench (87 checks, plus copies broken on purpose that must fail), fake-engine test (274 checks), hook
  chain on game / editor / server, joint load with the other payload dlls. All pass.
- In game: cone on men, creatures, vehicles and plants, kill credit, crew kills and engine fire, a hosted game with
  one player. Works.
- Not yet run: a network game with a second player; a long battle with bots using melta weapons.
