# GEM Melee 0.1.59-g2

0.1.59-g2 (Dec 28 2026, Gustavo: "all faunas [do not chase targets] when they are in user controlled mode", even in free move;
ranged ones should "freely move, if it switches to melee priority mode, then charge"; on top of 0.1.59-g1, all of it kept). Chase
module only (`chase\mc\melee.c`, `chase\mc\main.c`, `chase\mc\test_main.c`), five new `[meleechase]` keys, no engine site of the
other modules touched. What the logs of Dec 22-28 showed: every `player charge refused:` line of every match was `hold position`
(a unit handed to a player is on hold), the 300-line budget was gone 20 s into the first mission and the free-move case was never
visible; where units did charge (Dec 25, Dec 28), the charge was given again every 3-10 s and the units covered 200 m at 3 m/s.
- **Player approach** (`player_approach=0` - OFF by default, Gustavo Dec 28: ranged fauna are not to move on their own; `player_approach_props=fauna_main`, `player_approach_range_factor=0.85`): a player's
  ranged-stance unit (ranged priority / `melee_hold`, or no priority and a ranged weapon; units with one of the def props, empty =
  every vehicle-class unit) in free move with a target beyond its longest ranged weapon's range walks to 85% of that range of it,
  the same approach order as the charge (`player_charge` kind 2, logged `player approach:`); it stops at the stand-off and goes
  again when the target leaves the range. The melee-priority charge is as before: the `melee_toggle` switch chooses between the two.
- **The squad follow leaves a hunting member alone** (`player_hunt_no_follow=1`). Engine (game 1.069): every 0.3 s the squad update
  raises brain+0x39C bit 10 on each member; the vehicle follow handler (game exe+0x9B0B60) asks IsFollower(brain) (exe+0x91B310:
  brain+0x100 squad, squad+0xA8 leader != the entity), and for a member away from the leader - with GEM Fauna, from its formation
  slot (1.5 m) - puts an order list with the walk back into the brain's AI order slot (+0xF0, SetAIOrder vt+0x68): the slot the
  player charge uses. A member's charge was replaced within 0.3 s and a member fighting in reach was pulled back into formation.
  The handler's IsFollower call (exe+0x9B0B6D; editor 0x8314C6, server 0x7C2EED) is redirected (`fol_wrap`): a unit that is
  hunting answers "not a follower" and the handler only clears the follow flag (bit 9). Hunting = a player's unit, free move, not
  in direct control, fire at will, no player order of its own, its squad leader runs none, and it has a target it goes after or
  fights (the gate's answer PC_OK / FAR / RING, or its own charge runs). The stamp lapses 1.5 s after the last tick with a target;
  a player order, hold position or direct control drops it at once. GEM Fauna's own patch in the same handler (the GetLeader
  call, 0x63 bytes later) is a different site. Finder `find_follow` (IsFollower by its bytes, the call site, entity+0xDC8 -> brain
  from IsAIControlled); all three exes, offline check ALL FOUND. Not found = the g5 behaviour, logged.
- **Gate** (`pc_gate`, shared by charge and approach): new refusals `direct control` (the engine's IsManualControlled: chassis+0x18,
  weaponry+0x70 bit 1, plus entity+0xBAA which the eVS_Root tick tests itself), `hold fire` (the engine's own approach test
  exe+0x91B2B0: fire mode 0, or 2 with 39C bit 18), `its squad leader runs a player order` (a retreat order moves the brood). An
  AI order in the slot refuses when it is an eMoveTask (an approach, ours or the engine's) or the unit is no squad member;
  a member's follow list is replaced. A charge that ended by our own re-plan may be given again at once (`pc_allow_now`), not
  after the 1 s pacing.
- **Log budgets per mission** (`pc_reset`): `player_charge_diag` (300) for the refusals, of which `player_charge_diag_hold` (20)
  for hold position; `player charge:` / `player approach:` 60; new `player charge ended:` / `player approach ended:` lines (60;
  how: re-plan, the move ended, deleted while running = replaced by another order, deleted before it started) with the move
  mode, the user queue and what is in the AI slot now; `player hunt:` lines for the first 20 members the follow left alone.
  `player ... refused:` lines carry `, squad member` when the unit is one.
- Start-up lines: `player approach ON (...)`, `player hunt: squad follow ON (...)`, `player hunt: IsFollower exe+...`.
- Checks: chase finder harness (`gcc -DFX_TEST src\chase\chase.c`, Linux) ALL FOUND on game 6AFC6D57, editor 6AFC6E14, server
  6AFC6DAF; host test `host_test_pc.c` (gate table 50 cases, hunt table, budgets; ASan + UBSan) ALL OK; clang / gcc whole-unit
  check of `chase.c` 0 warnings (the same 3 misleading-indentation notes as g1). Not built with zig, not run in game.

## 0.1.59-g1

0.1.59 (Dec 28 2026, player report; on top of 0.1.58-g1, all of it kept): `link\ammo_icon.h`. A blade's 999 rounds hid the
out-of-ammo marker and gave the pistol squad icon. Two engine calls are repointed: a man's melee-tagged weapon counts as empty
there while he also carries a gun. Men with blades only, creatures and vehicles: no change. The rounds are not touched, so charges
and swings stay as they were. `[Link] AmmoIcon=0` turns it off. Test: `src\test\test_ammo_icon.c` (arguments: the exes).
In game: works (Alex, Dec 28 2026, his private build 0.1.59 without the g1 part).

0.1.58-g1 (Dec 27 2026, merge of PR #17: Alex's 0.1.49 .. 0.1.58 on top of Gustavo's 0.1.48-g1 of Dec 26; everything of both is in).
Gustavo's part (0.1.48-g1: bot Lictors use the leap button like the assault marines use the jump pack; base = 0.1.48):
- `[Jump] LeapTag=tyr_lictor_tx_00`: bot soldiers with that tag leap by the jump pack's rules with their own `LeapMinDistance` 200,
  `LeapMaxDistance` 560, `LeapStandOff` 20 and `LeapLeadSeconds` 1.75 (action `ability_tyr_leap.set`: 8-30 m, down 1.75 s after the
  order). Needs GEM Teleport 0.2.17+, which picks the action that applies to the unit. Jump pack units: no change.
- `[MeleeStance] SkipTags`: `tp_leap` added (a unit in a leap is left alone like one in a jump).
- An empty `UnitTag` no longer switches the leaps off; the feature is off when both tags are empty.
- MS_TEST: ALL OK (run under Wine), 11 new leap cases; stdout identical to 0.1.48. NOT seen in game.
- `tools\make_ini.py`: OVERRIDES / NOTES entries for the `SkipTags` change, so the tool writes the ini again (`--check`: INI OK, 240 keys).

0.1.58 (Dec 26 2026, Alex: a man who stops to shoot on a move order shall not draw and lose the rest of the move).
- A player's man (outside the stance, no AutoMeleeTag) with a move order finishes it first, standing or not: no draw, no knife by the engine's own pick, no probe, no attack order from the engine's close switch or behind his move (an Ogryn as the enemy included). There = the engine takes the order away: he defends himself again.
- Whose move counts: his own first order (brain +0x70 queue, also while an order of the engine's, a grenade for instance, is on top); also behind getting out of a seat or an ending animation; for a squad follower his leader's, or until he is within 3 m of his own place (brain +0x138 / +0x13C). Follower = the engine's own test (game exe+0x962C6A and +0x91B310, same offsets in game, editor, server 1.069): brain +0x39C bit 0x200, squad brain +0x100, leader squad +0xA8, not he himself. Any other move (the engine's battle moves) stops the dll's draw for 1 s on the spot, as in 0.1.57, and never touches the engine's own weapon pick.
- The click frees his guns at once (hold and probe end). The knife is allowed when he has no gun, or when no gun was picked for 10 s (empty).
- Log: `way:` lines (stands for 1 / 5 / 15 / 40 s, whose move, distance to the goal of a click move), counters at the end of `hb reach`.
- Offline test "0.1.58 the move comes first"; mission `test_knives_i` (5 lanes, the last one a real squad).

0.1.57 (Dec 26 2026, found in `test_knives_d`: walls, a platform, a bunker). Two new ini lines in [AutoDraw].
- `NeedSight=1`: an enemy in fight range counts only when one of the two men sees the other right now (engine sight records, eSensor at actor+0xDD0). Before, distance alone counted: both sides put their guns away for a man behind a solid wall.
- `MaxHeight=40`: nor when he stands more than 2 m higher or lower and steeper than about 30 degrees (platform, upper floor).
- Outside the stance a man with a gun is refused the knife (the engine's own pick) for an enemy near by whom he cannot get at, and for a man in a bunker place or on a gun (linked target; after 10 s without any gun pick he may: empty gun).
- A player's man on his way (move, cover, place, seat, weapon; also a follower whose move sits inside an eComplexOrder): no draw (it cancelled his order), no run or fight order behind it; sent away in mid-draw, the draw is forgotten.
  (0.1.57 only: standing for 1 s = not on his way.)
- Gave up on an enemy twice in a row without a blow: 60 s with the gun instead of 15 (tank traps, wire).
- Noted orders of the dll: 2048 in buckets, forgotten when the order has left the queue (an address used again made a player's order count as the dll's). Attack orders kept for later: 256 instead of 32, and the order is cancelled only when it is kept. No fight order at a man who went down since.
- Log: `reach:` lines (who sees whom, record flags), `hb reach`; the gun-back lines restart with each mission.
- Offline test "0.1.57 sight, level, noted orders".

## 0.1.56

0.1.56 (Dec 26 2026, found in `test_knives_a`: 37 test fights, see `_tools\test_missions\make_knives2.py`). Ini unchanged.
- **The gun comes back when the enemy got away** (`ranged_back`, `gunback_flush`): the dll's own attack order on a man out of reach never ends, and the
  take-item stood behind it, up to 12 orders deep: the man ran after him knife in hand. That order now goes at the next scan (flags 5); no scan by
  the next try (2.5 s) = appended as before. Somebody else's order in front is never cancelled.
- **No fight order behind a move order** (`moving_on`, `charge_flush`): men sent away by the player got a fight order behind the move order and ran back
  to the fight from 19 m. An enemy still in range on arrival is found by the next poll. Run orders, vehicles and the player's own target as before.
- Offline test "0.1.56 own order gives way to the gun".
Simulation change: same dll and ini on every peer.

0.1.55 (Dec 25 2026, found in `test_knives`: six prone Blood Pact crawled up knife in hand and never struck, 30 stares). Ini unchanged.
- **A prone man stands up first** (`pose_of`, `rising`, `charge_flush`): the engine's own `eMovementChange(0, -1, 1)` goes in front of the attack order; a run order gets pose 0 in its
  own movement change. No new order for up to 2.5 s while that order is in front, and no stare. Posture offsets are read from the engine's own stand-up site (`find_charge`; editor and
  game / server builds have a different instruction order, both forms accepted); not found = off. Tests: six posture cases + getting up / got up. Editor: 11 stood up, 0 stares.

0.1.54 (Dec 25 2026, Alex: "your own guys should pull out melee weapons to defend themselves"). Ini: `[AutoDraw] PlayerUnits` 0 -> 1.
- **A human player's man outside the melee stance defends himself** (`pl_defend`): enemy man or fauna within `Distance` (5 m) = blade out, fight order, gun
  back when nobody is near. As the AI's men, with limits: not on hold fire or return fire (brain +0x398 bits 10-11, `ad_player_skip`); no blade
  against vehicles and none beyond Distance x LeaveFactor (`ms_decide`); no charge at an enemy beyond Distance (`charge_note`).
- Put on hold fire with the dll's blade out, he gets his gun back (`order_poll` -> `ranged_back`).
- Unchanged: the melee stance, direct control, linked men; the draw is appended, so a move order runs first. PlayerUnits=0 = 0.1.53.
- `may_melee` = `mm_tags` (stance / AutoMeleeTag, cached per clock) or `pl_defend` (not cached).
Simulation change: same dll and ini on every peer. Offline self tests OK, NOT seen in a fight.

0.1.53 (Dec 25 2026, third code review, of 0.1.52). No ini change.
- **Giving up is per man, not per enemy.** 0.1.51 / 0.1.52 kept a list of enemies a man could not get at; with two or more side by side he went from one
  to the next with the knife and never got his gun. Now a man with a gun who tried MaxSteps ways without a swing uses the gun on everyone for 15 s
  (`gave_up`), then may draw again. The list, its slots and `sg_first` are gone.
- The count of tries starts again when the enemy of the last try is dead or gone, or after 10 s without a try.
- While given up the engine's own weapon choice takes no blade against men either (`ms_decide`): the knife row stands above the melta's in ammo.set, so
  the nine melta + knife breeds had the knife back at once. The gun to go back to is the last one seen in his hand when the engine drew the blade itself.
- A jump pack jump ends the giving up; he drew his chainsword beside the new enemy and put it straight back.
- **Downed AI- and bot-owned men are no melee targets.** They were told by the tag `start_personage`, which only a human player's men get; a downed bot
  (300-400 s on the ground, in every mode since Dec 24 2026) was a live enemy for every knife within 5 m. `is_down` also reads the engine's own state
  (vitality byte, bit 2). The `[Downed]` refusal of every weapon still goes by the tag only.
- The count of tries also starts again when the last enemy is down.
- As before: men without a gun, units in the melee stance and the player's own target keep the 0.1.49 rule (another enemy, else a 4 s rest).
Simulation change: same dll and ini on every peer. Offline self tests OK, NOT seen in a fight.

0.1.52 (Dec 25 2026, second code review, of 0.1.51). No ini change.
- **Deleted enemy read (0.1.51 fault).** `cs_has` read the enemy of the close switch through a kept pointer; a gibbed man is deleted 0.6 s later,
  his memory still reads as "alive", so the hold came back and a reused block could crash. He is read only while the poll list's weak ref names him.
- **Blade-only men (0.1.51 fault).** Only a man with a gun to go back to gives an enemy up for 15 s; the others keep the old 4 s rest.
- **Gun at once.** Giving up cancels the dll's own order at that enemy and gives the take-item (`gunback_flush`, from another unit's scan, inside the
  quant); it used to wait behind that order. Someone else's order in front is not cancelled: the gun waits behind it, as before.
- **Given up only after a whole series at one enemy** (`sg_first`); the count carried over from the enemy before. (Replaced in 0.1.53.)
- **Four enemies per man, running out together**; with two, three men on a ledge kept him going round. (Replaced in 0.1.53.)
- **[Zerg] man drawn for without a gun** keeps his long charge (`auto_drawn` stayed set for the rest of the mission).
Simulation change: same dll and ini on every peer. Offline self tests OK, NOT seen in a fight.

0.1.51 (Dec 25 2026, code review of 0.1.50; needed now that every guardsman carries a knife). No ini change.
- **Far charge after a fight.** `ranged_back` cleared `auto_drawn` with the blade still in hand, so the next enemy scan could send the
  man at any enemy up to `[Charge] MaxDistance` (100 m) in front of the take-item order. In the old logs: 53 such runs. It is
  cleared when the blade is away.
- **"thrower hand".** While a grenade is in hand the engine's weapon is `thrower.hand`; it was taken for the gun to go back to and the
  gun never came (51 of 1278 draws in the old logs). It no longer counts as a gun: the noted gun is used.
- **Close switch hold.** `KeepMs` ends when the enemy of that switch is gone, dead or down; before, the next enemy waited up to 4 s.
- **An enemy he cannot get at** (wall, other floor): when `[Stare]` has used up MaxSteps, that enemy neither draws the blade nor holds the
  guns for 15 s, so the man shoots at him. Not in the melee stance, not for the player's own target.
Simulation change: same dll and ini on every peer. Offline self tests OK, NOT run in game.

0.1.50 (Dec 25 2026, Alex; on 0.1.49): the engine's own close-range switch attacks with the melee weapon, no hand fight.
- `[CloseSwitch]` (stance.c): the infantry battle AI calls a helper when an enemy human is nearer than the def's `fight/distance`; the
  helper gives eFight (the blow). Three patches per exe: the distance (100 units = 5 m for humans whose def says 0), the entry of
  the helper, and the order it makes (eAttack instead of eFight).
- At the switch: weapon in hand = the attack order; weapon on the belt = it is drawn first, guns held off; no melee weapon =
  the unit goes on shooting. Not for linked units, direct control, downed men; a human player's units only in the melee stance or
  with an AutoMeleeTag, as before.
- The mod's defs must keep `fight/distance 0`: an attack order reads the same value and starts the blow below it.
- `[Charge] NoBlow=1`: the dll itself never gives eFight, also not after EscalateMs.
- The gun to go back to: the order poll notes the gun in every listed man's hand; a man drawn for while a repair kit, a bandage or
  nothing is in his hand (medics, engineers) gets that gun back after the fight. A blade, grenade or mine never counts as the gun.
- `KeepMs`: this long after the switch the poll and the charge give the unit no second order.
- Simulation change: every multiplayer peer and the server need the same dll and ini.
- Log lines: `close switch:`, `hb close switch`.
- Goes with the mod's Dec 25 2026 change (no `{able "fight"}`, no melee button) and the guard knives.
Offline: finder and patches right on game, editor and server exe, self test OK. NOT run in game.

0.1.49 (Dec 21-22 2026, Alex; on 0.1.48): melee units that ran in and then stood at the enemy.
- `[Stare]` (stance.c): the engine's hand fight walks to 45 units and asks for a blow; when it gets none (someone else on the ray,
  angle, reach) it orders the same walk again for ever. A stance unit with its melee weapon in hand that stands still for StareMs
  at the enemy it fights, with no swing, is sent to a point StepUnits from him, further round each time, then gets the fight order
  again. After MaxSteps: the nearest other enemy within 8 m, or RestMs of rest. Never while a tag of BusyTags is on.
- `[Stare] Vehicles`: the same at a vehicle: in to the hull first, then round it to where the blade reaches.
- The close order of `[Charge] WeaponAttack=1` (g8) is given from 100 units instead of 200: until then the run follows the enemy.
- `[meleechase] infantry_hull_reach_m` (melee.c): the engine measures infantry to a vehicle's CENTRE, a blade reaches 66 units, so a
  man at a tank's hull was often out of range. Infantry this close to the hull outline counts as in range (weapon selection,
  range, the shot's range test). Not against aircraft, not for parts more than 2 m above his feet. Needs `hull_melee=1`.
- `[meleechase] infantry_wide_prop` / `infantry_wide_reach_m`: a walker with this def prop (the Knights: `mech_knight`) has a no-walk
  circle wider than its legs; infantry this close to its centre counts as in range. 4.75 m = the mod's circle (radius 80 units) + 15
  units; change the two together.
- Simulation change: every multiplayer peer and the server need the same dll and ini.
- Log lines: `stare:`, `stare vehicle:`, `hb stare:`, `hb stare vehicle:`, `infantry ... at the hull`.
- New test `tools\build.py inf-hull`. `tools\qc_reference.py` (build.py imports it) was missing in the repo. `tools\make_ini.py` knows the
  g5 / g8 keys now, so its check passes again.
In game: editor only (Alex, Dec 22 2026), marines against infantry, tanks and a Knight. NOT tested: multiplayer, a full battle with bots.

0.1.45 to 0.1.48 (Dec 21 2026): `[ShieldMelee] Enabled=1`, forcefield wearers melee and are meleed; `BlowProbe` (log only, off).

0.1.44 (Dec 20 2026): merge of Guga's 0.1.41-g5 .. g8 (player charge for units under user control, the g6-g8 melee weapon /
blow rules) and Alex's 0.1.42 / 0.1.43 (QC of Dec 16-17), both made from 0.1.41-g4. Everything of both is in; where the two
set the same default, 0.1.43's stands: `swing_trace=0` and `swing_trace_anim_tag=melee_sync_anm_is_playing` (the mod's tag;
g3 shipped the longer script name). Offline compile and the host tests OK; NOT seen in game.

`gem_melee.dll` is GEM MeleeStance 0.7.42, GEM MeleeChase 0.5.4 and GEM PenFilter 0.1.1 in one engine hook DLL for Call to
Arms: Gates of Hell 1.069 (the Indomitus launcher payload; game, editor and dedicated server, one file for all three exes).
It replaces `gem_meleestance.dll`, `gem_meleechase.dll` and `gem_penfilter.dll` and their three inis.

0.1.43 (Dec 17 2026, small items of the same QC, cleared by Alex):
- an order counts as the dll's own only with the same address, class and unit (before: address only, so a player's order could be taken for it).
- a new unit made at a dead unit's address starts without the dead one's records (`reuse_check`, entity id +0xC0).
- test logs off: `swing_trace=0` (also switches the `adiag:` approach lines of 0.1.39); its tag is the mod's `melee_sync_anm_is_playing`.
- `hb:` lines go on after 400 (then one a minute); an empty `[BlowReach]` value = the default 45.
- offline tests OK; NOT seen in game.

0.1.42 (Dec 17 2026, QC of Dec 16, cleared by Alex; base = Guga's 0.1.41-g4):
- unit tables (`g_unit`, `g_seen`, `g_last`): new hash, 1024 slots, a full chain gives up its OLDEST slot. Humans lie 0x1510 apart
  and the old hash put them in neighbouring slots, so living units lost their record in big battles and drew the melee weapon
  again every 0.2-0.3 s (log 3572103b). Self-test: 600 units with the engine's spacing, none lost (580 lost with the old hash).
- tick hook: an order given on the loading thread no longer ends the search; that thread is skipped and the next one tried (8 tries).
  Before, the dll's tick was off for the whole session in 9 of Alex's campaign logs ("slot belongs to .?AVeMainThread@Core@@").
- ClientGate is per battle (`g_gate_open`), so a hosted game played after a single-player battle closes it again.
- new battle: the shield-panel and no_target memos of `pen` and the charge / aimer tables of `chase` are emptied too.
- a stack overflow (0xC00000FD) writes one fixed line and leaves the crash to the engine's own dump.
- no ini change. Offline tests OK on game / editor / server; NOT seen in game.

0.1.1 (Nov 21 2026, after Alex's first editor sessions on 0.1.0): the melee toggle's switch-off click gives the gun back
(section 6 item 8; 0.7.42 and 0.1.0 left the melee weapon in hand until the next fight); `AutoMeleeTag=melee_infantry,melee_auto`
(`melee_auto` = may melee without the `[Zerg]` charge, on the 12 assault marine breeds); the charge run is re-aimed after at most 10 m of enemy movement (item 9,
`[Charge] MoveRefreshMaxUnits=200`). Everything else is 0.1.0.

0.1.2 (Nov 21 2026, Alex after playing 0.1.1: "Yes, build it"): intercept lead for the far charge run (section 6 item 10,
`[Charge] Lead=1`): the run goes to where the enemy will be. Everything else is 0.1.1.

0.1.3 (Nov 21 2026, Alex on 0.1.2: "he only updates his pos once he gets to the original location"): a running charge run is
re-aimed inside its own order, the engine's squad-follow way, so the goal follows the enemy without a stop (section 6 item 11,
`[Charge] Smooth=1`); a new order, where that is not possible, is given when the run's lead time is used up.

0.1.4 (Nov 21 2026, Alex on 0.1.3: "works really well" but the frames dropped during the charge): the in-place re-aim runs inside
the engine's quant (from a weapon-pick scan), not from the dll's tick before it; the editor asserted once per re-aim (item 11).
The log gets a `[core] mem:` line (private bytes, working set) when the process's memory has moved 64 MB, or once a minute.

0.1.5 (Nov 22 2026, Alex on 0.1.4: "Frames were fine"; his log had 14 new run orders at the enemy a marine was already running at,
with no reason given): log only. Such an order gets a line `  ^ new order, not in place: ...` naming the test that said no, a
refused merge gets its own line, and an `hb: re-aims` line carries the counts. No decision changes.

0.1.6 (Nov 22 2026, Alex on the 0.1.5 log: "Yes, build it"): every order the dll gave was appended to the unit's order queue
(the engine's AddOrder flag 1), so after a target switch the new run only started when the old one had arrived, and a melee order
waited for the run to end. A new charge order now takes the place of the dll's own run order in front (flags 5; item 11,
`[Charge] ReplaceOwn=1`). A player's or the bot's order in front is never cancelled.

0.1.7 (Nov 22 2026, Alex on 0.1.6: "dudes are bugging out running off the map", "cant they just receive an updated attack order
every 2s once they choose a target"): one charge order at a time, nothing is appended any more (his log had 33 orders queued on
one unit). The order takes the place of the dll's own run order or of an attack order in front; behind any other order nothing is
given until it has ended; switching the stance off cancels what the dll left queued (item 11).

0.1.8 (Nov 22 2026, Alex on 0.1.7: "that was bad. 1.6 was way better, we just need to fix those dangling orders"): the 0.1.6 rules
again (0.1.7 gave nothing while another order was in front, and the engine's own eComplexOrder is in front of a fighting unit
nearly all the time: 150 orders not given in 16 s), with two limits: behind an order that is not the dll's own run order only
ONE order of the dll's waits, and switching the stance off cancels the unit's queue while an order of the dll's is in it.

0.1.9 (Nov 22 2026, Alex: "add in gun volumes before tracks"): gun, barrel and breech volumes carry `no_target` (vanilla
`main_weapon` define), so the engine's volume picker never collects them. `[PenFilter] AimPriority` takes `+tag` now: a part
written that way is offered by the dll itself (hook P puts the pierceable ones in place of the picker's list on a row without
`{volume "x"}`, when no group before theirs has a reachable pierceable part; hook A counts them for the ammo verdict; one the
aim solver cannot reach is blocked like an armour miss). Default: `+gun,+gun1..+gun7` as a group of its own before the tracks.

0.1.10 (Nov 22 2026, Alex: four dreadnoughts walked up to a Baneblade and did not swing; ogryns punched a dreadnought only once it
clipped into them): melee reach of vehicle-brain units against wide targets. The engine measures a melee weapon's range to the
target's centre; humans have had the hull-contact rule since MeleeStance 0.7.3, walkers and fauna had nothing. Now the pen module
hands out the nearest volume centre of a target (`core_hull_point`); stance gives it to the engine's range test for a vehicle
brain's melee ammo against a vehicle (`veh_shift`), pen cuts that weapon's volume pick to the 3 nearest parts, and chase measures
reach / stop / hold / priority to the hull (`tgt_dist`) and holds a melee unit that is in reach of it.

0.1.11 (Nov 22 2026, Alex: "Yes, cut the cost"): the weapon-pick hook cost 4.3-7.8 us per pick in his 6v6 fights (the engine's
own match: 0.28 us), nearly all of it walks over entity tag vectors repeated for every candidate ammo of every enemy. `vec_has`
takes the list words' lengths once per call and, on the simulation thread, keeps its answer per (vector, begin / end, list, sim
clock value): one scan per entity, list and quant. No setting; the answer is the scan's, a same-size tag swap is seen one quant late.

0.1.12 (Nov 22 2026, Alex on 0.1.11: the dreadnoughts "still walked up to it and stood in front not meleeing"): his log shows the
melee weapon picked and aimed at the hull, and a new approach order twice a second for a dreadnought 8.1 m from the Baneblade's
centre: its guns are useless there, so the engine's own approach range is the melee reach, to the centre. The hold at the hull
now covers every approach to melee reach (0.1.10: melee-priority / melee-only units), threshold = the reach. New `[pen] M` line:
what vehicle-brain melee picks end in (solver statuses, picks that never reach the solver).

0.1.13 (Nov 22 2026, Alex on 0.1.12: "dreads still stand in front not meleeing. is it ammo.set file making their other wapons take
priority?"): yes in effect. The engine chooses one weapon per target the ammo.set way and keeps it while it works: the
dreadnought's heavy flamer from 40 m on, also at the hull (the fist's picks stop at exactly 40 m in his log). The dreadnoughts are
`ai_prioritize_ranged`, which MeleeChase's hold-ranged-fire-in-melee-reach rule skipped. Now a ranged-priority unit in melee reach
of a vehicle-class target holds its ranged weapons too, so the engine falls through to the melee weapon. New `[chase] eval:` lines.

0.1.14 (Nov 22 2026, Alex on 0.1.13 with a screenshot of three dreadnoughts at the hull: "still standing in front of the baneblade
not using melee"): the engine's weapon selection drops a weapon whose reach test against the target's centre fails before
ammo.set is asked, and the target evaluation tests the selected weapon's range against the centre again. Two call-site hooks in
the chase module (`sel_wrap`, `evr_wrap`) answer both for a melee weapon of a vehicle brain with a part of a vehicle-class target
in range. The selection hook is found on the editor exe only so far.

0.1.15 (Nov 22 2026, Alex: the claw works against the Baneblade under direct control; "cant we just let the ai shoot multiple
weapons"): the target evaluation hands the target to one weapon. In the SetTarget hook, when that weapon is a ranged one and a
part of a vehicle-class target is inside a melee weapon's range, the melee weapon is handed the same target in the same call.
Works on all three exes (the 0.1.14 selection hooks: editor only). Ranged weapons firing together is not built.

0.1.16 (Nov 22 2026, Alex on 0.1.15: "they still stand there"; "an attack order against LR it works"): the fist had its target
and an accepted aim, but the engine's fire task and attack task compare `range(weapon, target)` with the distance to the target's
centre. All 6 call sites of that function (found on all three exes) go through `rwt_wrap`: a melee weapon of a vehicle brain with
a part of a vehicle-class target inside its range is in range of that target.

0.1.17 (Nov 22 2026, Alex on 0.1.16: same at the Baneblade, a Macharius is not hit either, a Leman Russ is): range was never the
gate (the 0.1.16 rule fired 0 times). The engine fires a weapon only when its aimer's status is 3 / 4 (aim bones on the picked
part inside their limits) and the aimer's fire line check is clear. `ast_wrap` / `blk_wrap` on those two slots of the five aimer
vtables (all three exes) answer status 3 and a clear line for a melee weapon of a vehicle-brain unit with a part of its entity
target inside the weapon's range, when the engine's readiness gate says the weapon is ready. Log lines name what refused.

0.1.18 (Nov 22 2026, Alex on 0.1.17: "ogryns cant melee tanks, dreads dont do it"; direct control works): with status 3 and a
clear fire line the engine did call the shooter, whose update only shoots when the 2D distance from the aimer to a point is
inside the ammo's min / max range: the cursor's aim point under direct control, the target entity's CENTRE for the AI. `spt_wrap`
on the +0x60 slot of the three shooter vtables (all three exes) answers true when that test fails for a melee weapon of a
vehicle-brain unit, the point is the target's centre and a part of the target is inside the weapon's range.

0.1.19 (Nov 22 2026, Alex: "both"): the 0.1.14 weapon-selection reach test is found on the game and server exes too (one site
each); entity tag `melee_hold` (the vehicle melee button's off side) = ranged priority and no approach to melee reach.

0.1.20 (Nov 22 2026, first online game: stance units stood still): a stance unit under an attack order kept that order in
front (it cannot shoot, so the order never ends) and the dll's melee order waited behind it. `front_kind` 5 = someone else's
eAttack in front: the dll's order takes its place (flags 5).

0.1.31 (Dec 4 2026, Alex: bots only; jump at enemy infantry AND vehicles; into the two existing dlls, no new dll). AI jump pack
jumps, ini section `[Jump]` (stance module; needs GEM Teleport 0.2.15, which exports `gem_teleport_can_jump(entity, xyz)` and
`gem_teleport_jump(entity, xyz)`; source `_tools\gem_teleport_0215`). Not run in game.
- Who: a human unit that carries `UnitTag` (`jetpack_unit`, the breed tag of every jump pack breed), is not a human player's
  (`PlayerUnits=0`; 1 = every unit that is not directly controlled, for editor tests), is not directly controlled, downed,
  seated, already jumping (`tp_jetpack`, a `[MeleeStance] SkipTags` word) or on cooldown (`CooldownTag` `tp_cooldown`).
- At what: the enemy its own target scan looks at (the weapon-pick hook, next to `scan_note`, on the fast pass too): another
  owner and an enemy by the engine's live relation (`core_not_ally`, the 0.1.30 test), not downed, not on `[MeleeStance]
  IgnoreTargetTags` nor `[Jump] IgnoreTargetTags` (`no_target`, `forcefield`), not a ghost record (recorded position far
  from the entity), infantry not seated (`Infantry=1`), vehicles / guns / fauna (`Vehicles=1`) unless they carry a
  `VehicleSkipTags` tag (`air_vehicle`, `chassis_halt` = walkers) or their def a `VehicleSkipProps` prop (`superheavy`, read
  through the chase module's def finder, handed over as `core_def_has_prop`).
- Where: the enemy's position, led by its measured velocity x `LeadSeconds` (2.9 s = the action's take-off + flight; at most
  half the distance; the `[Charge] Lead` velocity samples), pulled back `StandOffInfantry` 50 / `StandOffVehicle` 140 units
  toward the jumper; the jump's length on the ground must lie in `MinDistance`..`MaxDistance` (440..900 units = 22..45 m; the
  action allows 20-50 m and scatters the touchdown 4-7 m).
- How: `gem_teleport_can_jump` is asked first (silent, so an AI unit never gets the cooldown popup); a yes is queued with weak
  references (one entry per unit) and ordered by `gem_teleport_jump` from a later pick of the same quant or the next one,
  never for the unit that is scanning, never when the entry is older than 1.5 s, and only if the unit and the enemy still
  pass the cheap tests. GEM Teleport gives the engine's own order for the mod's jetpack action (flags 5: it replaces the
  queue), so the script events, the flight, the cooldown tag and the net events are those of a player's click.
  `MaxPerTarget=5` jumps (ordered or queued) at one enemy per `TargetWindowMs=6000`; a refused unit is asked again after
  `UnitRetryMs=1000`, a unit that jumped after 5 s at the earliest (then its cooldown tag holds it for 45 s).
- For 1 s after the order every stance path leaves the unit alone (`in_manual` answers 1: the `tp_jetpack` tag only appears
  when the jump begins), and its queued charge / draw / want entries are dropped.
- After the landing (`Follow=1`): GEM Teleport's order lock drops every order for 3.7 s, and the dll's own rules pick a
  landed unit up only when an enemy stands within `[AutoDraw] Distance` (5 m) or its blade is already in hand. So from the
  jumper's own scan picks, 2 to 12 s after the order and once `gem_teleport_can_jump` no longer answers "locked", the unit
  gets the dll's normal melee order at the infantry enemy it jumped at, if that one is still a living enemy within
  `FollowDistance` (300): blade in hand = the `[Charge]` order (`pend_push`), blade on the belt = draw + wanted fight order
  (`[AutoDraw]`); no melee weapon, or `[Charge] Enabled=0` = nothing, it shoots. Vehicle targets get no order.
- Missing or older gem_teleport.dll: looked for once a second for 60 s on the helper thread, then one `jump:` line and the
  feature stays off; nothing else changes. Log lines `jump:` (`Log=1` each ordered / refused jump and follow-up, `Log=2` also
  why a unit did not jump).
- Also: the 0.1.30 and 0.1.31 port edits are recorded (`tools\port_rules_0131.py`: rules F1-F8 / pen F1 for 0.1.30, which
  had none, J1-J7 for 0.1.31, older rules S5 S24i H3 Q4 V1 V2 / chase Z1 Q21 brought up to date); the 0.1.30 self-test line
  and the new one print on stderr, so the stance test's stdout is the 0.7.42 reference again (parity P-2); parity P-5b reads
  the version from core.h.
Offline (zig 0.14.0, GOH_BIN = the D: install), three runs with identical printouts: INI OK 187 keys, PORT CHECK OK, dll
exports `gem_quant_listen` only, self-test ALL OK on the three exes (`out\test_run_0131.txt`); PARITY: only the five P-1
reference runs fail (D: vs C: game path). dll 363008 bytes, sha256 5c376e8a (`release\0.1.31`); ini 69b5d04f.

0.1.30 (Dec 4 2026, player reports on launcher 1.0.6 / Melee 0.1.29: friendly AI stuck trying to melee allied or player
units; `tools\patch_0130_friend.py`). The stance part took "enemy" from the owner byte or from an owner pair once marked
hostile for the whole battle; every target pick and every order now also asks the engine's live relation (pen's finder,
handed over as `core_not_ally`), log `friend:`. Frozen dll `release\0.1.30`, record `out\test_run_0130.txt`. (This entry
was written with 0.1.31; 0.1.30 shipped without a README entry.)

0.1.29 (Dec 1 2026, Alex: "disable the roll on for engine breaks, stuns and leg loss for walkers too"). Only the default of
`[meleechase] chassis_halt_tags` changes: `chassis_halt`, a tag every dreadnought, Knight and stalk tank adds at spawn (mod:
mech_main.inc `{"mech_tank"}`, the two stalk tank blocks in 40k_vehicle_specifics.inc). So the 0.1.28 halt now applies to every
chassis-off of those units (engine or mover break, crew stun, leg loss, engine switched off, swings), not only to swings. No code
path changed. Sentinels (eChassisTrack, `mobility_tank`) carry no tag and roll on as before.
Offline (zig 0.14.0, GOH_BIN = the D: install): INI OK 167 keys, PORT CHECK OK (chase rehashed, no new rule), self-test ALL OK,
PARITY: only the five P-1 reference runs fail (D: vs C: game path); hook ON with `tags chassis_halt` on all three exes, 48
patches per exe. dll 345600 bytes, sha256 25ee1682; ini 8b45fa0a. Not run in game.

0.1.28 (Dec 1 2026, Alex picked "GEM Melee fix" for "vehicles doing melee actions that disable their chassis still slide forwards
with inertia"). A moving tracked-chassis walker (eChassisTrack: dreadnoughts, Knights, Blood Pact stalk tanks) whose swing script
runs `{chassis_work 0}` gets the engine's roll-on from the base chassis tick: up to ~2 s of drive at the brake rate toward Fast
speed, veering in the second half, then a coast.
- chase (`install_halt`, `halt_step`): a pre-hook on slot 70 of the one eChassisTrack vtable (the move step, called only by the base
  chassis tick, inside the quant). When the chassis is off (+0x3C0 bit0) and still moving (speed +0x830 or turn +0x834 not 0, or a
  roll-on running: +0x8BC bit0) and the owner entity carries a `[meleechase] chassis_halt_tags` tag (`melee_sync_anm_is_playing`
  dreadnought / Knight swing, `dread_stomp_busy` Hellfire stomp, `attacking` stalk tanks), speed, turn, velocity (+0x20..+0x28)
  and roll-on bits 0-3 are zeroed before the original runs: the unit stops in that tick and orders cannot drive it while the
  chassis is off. eChassisHumanCarrier shares the function but keeps its own slot; eChassisFoot (ogryns, Bullgryn, Bloodcrusher)
  is not touched. Chassis on = one load and a branch. Log (40 per process): `unit P (id 0xN): chassis off with tag "x" - halted
  (speed, turn before; roll-on was running / no roll-on; N halts so far)`.
- Finders (each must match exactly once, else `chassis halt OFF (reason)`): the RTTI vtable once, its slot 70 starting with the
  move step's head bytes (matched once in .text), the base tick's +0x1C0 / +0x64 / +0x830 block at fn+0xD, its chassis-off branch
  (+0x3C0 bit0, +0x8BC bit0), the `{chassis_work}` handler (+0xDE0 / +0x10 / +0x3C0 bit0), vt[19]'s reset (+0x20..+0x28, the
  +0x830 / +0x834 qword), vt[53] ClearVelocity (+0x20 / +0x24 / +0x28), the move step's speed, turn and roll-on tests; one pass
  over .text. Needs chase's entity tag offset (`no entity tag offset` = OFF).
- ini `[meleechase] chassis_halt=1` (0 = not installed), `chassis_halt_tags=melee_sync_anm_is_playing,dread_stomp_busy,attacking`
  (at most 8 words). Tags are simulation state: every MP machine and the server should run this build (the host's placement wins).
Offline (zig 0.14.0, GOH_BIN = the D: install): INI OK 167 keys, PORT CHECK OK (new chase rules V1-V3, C22 grown), self-test ALL OK,
PARITY: only the five P-1 reference runs fail, identical to the baselines once the game path (D: vs C:) is normalised; 48 patches
per exe (the new one `melee chassis halt slot` at exe+0x11060B0 / ed +0xF649A0 / server +0xE04A30). dll 345600 bytes, sha256
5f4a8c7b; ini 1ad870f6. Not run in game.

0.1.27 (Dec 1 2026, Alex on 0.1.26: "he's stopping to attack 10 m from the tank", "keep it simple"). Against a vehicle-class target
(not aircraft) the walk measures no parts: the approach goal is a ring round the target's centre, first reach x `hull_goal_reach`
(0.9), grown by `ring_step_m` (1 m) whenever the next approach comes within `ring_fail_ms` with neither unit nor target moved
`ring_still_m` (no path), up to `ring_max_m`; on its ring (+ `ring_slack_m`) the unit holds and its melee weapons count as in reach
of that target in the selection, evaluation, range, aim status and shot range hooks. Pen, log only: `hull point:` names the nearest
part. Offline: INI OK 165 keys, port check OK (rules Y1-Y3), run-test OK, parity only the five path-only P-1 lines.

0.1.26 (Dec 1 2026, Alex: "build 0.1.26 and the combined launcher"). Chase: against a vehicle-class target the approach goal circle =
the target's hull depth on the unit's side (capped at 15 m) + reach x 0.9 (`hull_goal`, `hull_goal_reach`, `hull_goal_depth_max_m`;
replaced by the ring in 0.1.27). Stance (`order_poll`): under a foreign non-attack front order an enemy inside Distance x
LeaveFactor keeps the blade. Offline: INI OK 161 keys, port check OK (chase W1-W4, stance V1-V3), run-test ALL OK, parity only the
five path-only P-1 lines.

0.1.25 (Nov 30 2026, Alex: bots do not draw melee weapons at point blank; "do it for all units", "can we change it from 3s to
2s"). Built on 0.1.24 (another session's Knight ion shield pen work: `dll_hooks.md` "GEM Melee 0.1.24").
- stance: `[MeleeStance] AutoMeleeAI` (new key, code default 0, shipped 1): `may_melee` answers yes for every AI-controlled human
  (brain +0x398 & 3 != 1, the `{if user_control}` test); a human player's unit still needs the stance or an AutoMeleeTag tag. So any
  AI soldier with a melee weapon gets the fight-range auto-draw (enemy within `[AutoDraw] Distance` 5 m: guns refused, melee drawn,
  back to the gun HoldMs after the last such sighting) and, with the melee weapon in hand, the charge within 2 x Distance. `[Zerg]`
  (80 m) still needs its own Tag `melee_infantry`. Start-up log line `no-melee rule for human players' units only (AutoMeleeAI=1)`.
- ini: `[AutoDraw] HoldMs` 3000 -> 2000.
Offline: INI OK 158 keys, PORT CHECK OK (stance rules Y1-Y4), self-test ALL OK, PARITY OK apart from the five path-only P-1 lines.
dll 331776 bytes, sha256 b94c00f6; ini 92196a28.

0.1.23 (Nov 30 2026, Alex's editor check 4 on 0.1.22 - a walker under an aircraft - then "we can just have the melee orders
ignore anything with an air_vehicle tag"). The 0.1.21 overhead rule held (no forced swing at the aircraft), but a melee-priority
dreadnought took about 13 approach orders to melee reach in 12 s under a Valkyrie hovering 6.3 m away on the ground plane:
`apply_priority` takes min(3D distance, `tgt_dist`), and `tgt_dist` falls back to the flat centre distance when every part is
left out as overhead. A target entity tagged `air_vehicle` (script tag: every Valkyrie / Stormtalon / Fury / Thunderhawk /
Marauder on spawn, conquest's airborne units) is no melee target any more:
- chase, `vs_tick`: no melee priority against it (`apply_priority` is skipped) and the engine's own approach to melee reach is
  cancelled (log, 20 lines: `target tagged air_vehicle - approach to melee reach (x m) cancelled`); no chase, no `log_no_melee`.
- chase: `tgt_wide` is false for it and `hull_pt` (in place of `core_hull_point` in `tgt_dist`, `sel_wrap`, `rwt_wrap`,
  `hull_melee_aimer`) answers -1, so none of the 0.1.14-0.1.19 hull-melee hooks acts on it; the hold-ranged-fire rule in
  `st_wrap` never holds against it (a melee-priority unit under an aircraft kept its guns quiet within its melee reach).
- stance: ini only, `[MeleeStance] IgnoreTargetTags` gains `air_vehicle` (`valkyrie` was already there).
The tag name is fixed in the code (`g_tagAir`, like `melee_hold`). Tags are simulation state: every MP machine needs this build.
Offline (zig 0.14.0, GOH_BIN = the D: install): INI OK 155 keys, PORT CHECK OK, self-test ALL OK, PARITY OK apart from the five P-1
lines whose only difference from the baselines is the game path they print. dll 326656 bytes, sha256 3ad47166.

0.1.22 (Nov 27 2026, Alex's MP test run on 0.1.20 crashed at 19:03; "Yes, build 0.1.22"). Access violation reading 0x31 at
gem_melee.dll+0x1160C on the quant thread, `scene:quant:vehicle:buq > brain:beo(eMoveTask)`: the chase module's hook on the
approach order's update (`mt_update`) took the target entity out of the unit's target record for the hull distance (0.1.10)
and read its flags; the pointer was 1. MeleeChase had only ever compared that pointer outside the brain's own tick. The unit
was a melee-priority fauna unit running at an infantry target 25 m away. 0.1.20 and 0.1.21 both have it.
- `mt_update` no longer reads the record's entity. `vs_tick` (the brain's tick, where the engine reads that entity itself)
  measures the hull distance and keeps it in the unit's track slot (`hull_note`: the distance, the sim clock, the pointer for
  comparing); the order's update takes it from there while it is at most 1 s old and for the same target (`hull_cached`), else
  the distance to the record's position, as MeleeChase 0.5.4 did. Log (10 lines): `approach order measures to the hull from the
  brain's last tick`.
- `ent_plausible`: every target entity pointer the hull-melee hooks take from a record, an aim description or a call argument
  (`tgt_dist`, `tgt_wide`, `sel_wrap`, `rwt_wrap`, `hull_melee_aimer`) is read only when it is not a small number, is aligned and
  starts with a vtable in the exe's .rdata (checked on the crash dump: the unit's first word is exe+0x1100E38).
Why the record held 1 is not traced (the dump does not hold the brain's memory). Checked in the binary: the 0.1.20 hook has the
flag read at +0x1160C, the 0.1.22 hook has no byte read at [reg+0x30] at all. Offline: `build.py all` exit 0.

0.1.21 (Nov 27 2026, QC of 0.1.20: offline suite, the Nov 22-24 logs, a source review of the 0.1.1-0.1.20 edits; Alex: "Yes, build
0.1.21"). Nothing here has been run in game yet.
- stance, a downed unit gets no charge order: the charge path tested the TARGET for `start_personage`, never the unit, and the
  engine's AddOrder refuses a downed unit. Alex's local game of Nov 22 has one player unit with 77 melee orders refused in a row
  over 6.5 min (every 1.7 s, to the end of the match). `charge_note` queues nothing for a downed unit and `charge_flush` drops
  its entry. The charge line now says `NOT BUILT (the order maker returned none)` when no order object came back (it said
  `REFUSED by AddOrder` for both), and a refused / not built order gets a `  ^ not given: unit now has ...` line (40 per mission).
- stance, order pile-up through the late path: the first scan of a quant cleared `g_sm_defer` before `charge_flush` skipped the
  scanning unit's own entry, so that unit's kept re-aim / replace was never done inside the quant; after 0.6 s it was appended,
  and for the dll's own run order in front (front_kind 1) without the one-order limit: a pair of orders per round, up to 16.
  Now the skipped entry re-arms the flush for the next scan of the quant, and the late path gives nothing while one order of
  the dll's already waits (log `no order, one of the dll's already waits behind its own run order (no scan came by ...)`,
  counted with `its own fight` on `hb: re-aims`). Neither log of Nov 22 shows the pile-up (`appended for want of a scan 0`).
- stance, orders known by address only: `front_kind` drops orders that have left the queue from `own[]` (and all of them when
  the queue is empty), the in-place re-aim needs the dll's newest order (`last_o`) still queued, and `last_of` no longer gives
  a slot away while its run is being re-aimed in place (a chase of over 60 s). A freed order's address comes back for other
  orders; with an old address in the list someone else's order could be replaced (flags 5) or re-aimed. Narrower, not closed:
  an address reused inside one unit's queue between two charge orders is still taken for the dll's.
- stance, the stance switched off: a unit outside the stance is queued only with its melee weapon in hand, so an entry flushed
  after it put the weapon away (a `melee_auto` marine after the switch-off click) is dropped; it drew the melee weapon again.
- stance: the lead samples and the per-mission line budgets are cleared with the other tables on a new battle.
- chase, hold at the hull: `chase_always` (melee units close in to 90 % of their reach) gave a new approach every tick to a unit
  between 0.9 and 1.0 x reach of a part of a wide target, undoing the 0.1.12 hold and pushing it into the hull. In reach of a
  part of a wide target that is not getting away, the hold stands. Against a target measured to its centre nothing changes.
- chase, forced fire: the fire line was answered clear for every melee aimer in reach, also when the engine itself said aimed
  or not ready; now only for a status this call forced (it has fired 0 times in every log so far).
- chase, `[meleechase] hull_melee` (1; 0 = none of the 0.1.14-0.1.19 hooks is installed) and `hull_melee_min_facing` (-2 = no
  test, the shipped value): the aim status is not forced when the nearest part lies further off the unit's heading than this
  cosine. Shipped OFF: whether the engine turns a walker towards a target it holds at is not known, and a unit that stops
  swinging is the bug of 0.1.10-0.1.17. The `hull melee fire:` line now counts the swings answered with the part behind the
  unit (6 of 30 logged ones in the Nov 24 game) and the ones the key refused.
- pen, the hull point (`core_hull_point`, what stance and chase measure melee reach to): parts tagged `no_target` (gun barrels,
  track guards, skirts), parts more than 8 m above or below the unit (an aircraft overhead) and parts more than 30 m from the
  target's own position (the Nov 24 log has a 6 m fist `in reach` of a target whose centre was 46 m away) are left out.
- pen: a `+tag` part counts for the ammo verdict only while hook P can offer it; a blocked volume is remembered together with
  the target's volume count (a cut limb shifts the indices, the entry was then another part's for up to CacheMs).
Not changed, known: the weapon-selection redirect (`sel_wrap`, 0.1.14 / 0.1.19) has never fired in any log (the reviewer's
reading of the call site: its aim argument is a point, not an entity); it stays installed because the evaluation-range hook
goes in with it and does fire. `fire mode +0x0` on the game and server exes is a finder miss in a log-only field. The 0.1.20
rule (someone else's attack order in front is replaced with flags 5) also drops what was shift-queued behind that order.
Offline: `build.py all` exit 0 (INI OK 155 keys, PORT CHECK OK, self-test ALL OK, PARITY OK); 47 patches per exe as 0.1.20.

Test results of the 0.1.0 build (sections 7's numbers are that build's: 26 patches, 270848 bytes; 0.1.21 has 47 patches, 324096
bytes) (after the review fixes, design\reports\REVIEW_fixes.md, and the start-up fix, design\reports\
STARTUP_batch.md): every offline test passes (`build.py all`:
ini check, port check, self-test `ALL OK`, parity `PARITY OK`; section 7); the in-game checks of section 7 have not been run yet.

## 1. What it is

Three modules on one shared core. Each module is its old dll's code plus the edits the build spec records (logging, ini path,
code writes and the new-battle check go through the core); every finder, hook, decision, ini default and log text is the old
one (section 6 lists everything that differs).

| module | was | what it does | acts on |
|---|---|---|---|
| stance | GEM MeleeStance 0.7.42 | melee stance (`melee_toggle` button, tag `melee_stance`), charges, fight-range auto-draw, `melee_infantry` 80 m charge (`[Zerg]`), stance melee on vehicles, multi-select `{instant}` buttons, downed-target ignore, blow reach 45, reload cancel; per-quant tick (also GEM Teleport's, export `gem_quant_listen`) | humans only |
| chase | GEM MeleeChase 0.5.4 | vehicle-brain units (fauna, dreadnoughts, walkers, vehicles) with a melee weapon re-plan their approach to a moving target, lead it, run, hold ranged weapons in melee reach; `ai_prioritize_melee` / `_ranged` props and entity tags | non-human actors only |
| pen | GEM PenFilter 0.1.1 | the AI does not fire `pierce` ammo at vehicle armour it cannot penetrate and aims at the most important part it can (AimPriority groups) | `pierce` ammo vs vehicle targets, melee ammo exempt |
| core | new | one log, one ini, one background thread, patch registry, crash logger, shared new-battle detector | - |
| link | new | integration rules R1-R8 (section 5): flip detector, trace, cease-fire veto, cost line; log only except the veto | - |

Install order inside the dll: chase, stance, pen (their old alphabetical load order). Banner `GEM Melee 0.1.0 (stance 0.7.42,
chase 0.5.4, pen 0.1.1)`; the module banners keep their own texts and versions (`[GEM MeleeStance 0.7.42]`, `GEM MeleeChase
0.5.4`, `[GEM PenFilter 0.1.1]`).

Alex's decisions it keeps (design\map_requirements.md section 2; none of them is changed by the merge):
- Stance: Dawn of War style toggle, tag-driven, no mission triggers (D-S1); blow reach 45 / 45 / 45 (D-S2); nobody fires at or
  charges downed units (D-S3); `[ShieldMelee] Enabled=0` (D-S5); the toggle draws the melee weapon (D-S6); double-click run
  beyond 200 units, `eFight` inside (D-S7); fight range draws melee, stance units also go after vehicles and stay on them
  (D-S8, D-S9, D-S10); units under direct control are left alone (D-S11); melee rows stay below the gun rows (D-S12); fight
  range = melee + fight order, back to the gun when nobody is in range, NoMeleeMs 20000, LeaveFactor 1.5 (D-S13, D-S14);
  SkipTags / IgnoreTargetTags (D-S15); the 80 m `melee_infantry` charge replaces the `melee_inf_atk` triggers (D-S16);
  `[AutoDraw] PlayerUnits=0` (D-S18); a player's attack order is honoured, PlayerMaxDistance 1000 (D-S20); the 0.7.42 no-melee
  rule `AutoMeleeTag=melee_infantry` (D-S21).
- Chase: humans untouched (D-C1); vehicle melee weapons use `veh_melee`, never the word `melee` on a `pattern gun` set (D-C2);
  entity tags `ai_prioritize_melee` / `_ranged` override the def props (D-C3); ranged priority keeps the engine's approach range
  (D-C4).
- Pen: the volume choice is PenFilter's job (D-P1), melee rows at the bottom of the vehicle classes catch its rejections (D-P2),
  aim priority body ; turret, mantlet ; aux turrets ; arms ; legs ; tracks (D-P4).
- One dll for the three (D-M1). Flanking is not in 0.1.0 (D-F1).

Detailed behaviour of each module: the old READMEs, `inputs\meleestance_0.7.42\README.md`, `inputs\meleechase_0.5.4\README.md`,
`inputs\penfilter_0.1.1\README.md` (their ini sections are now sections of gem_melee.ini; their log file names are replaced by
section 3 below).

## 2. Payload swap

1. Remove `gem_meleestance.dll` + `gem_meleestance.ini`, `gem_meleechase.dll` + `gem_meleechase.ini`, `gem_penfilter.dll` +
   `gem_penfilter.ini` from the payload (launcher `launcher\payload\`, or the DEV `dll_dir`). Guga's `build.bat payload` in
   `_dlls\_indomitus_DLL_meleestance` / `_meleechase` copies the old files back in: do not run it for this payload.
2. Add `gem_melee.dll` + `gem_melee.ini` (`out\dll\`). The file name sorts between `gem_itempen` and `gem_noprone`, so it loads
   after GEM Fauna and before GEM Teleport and UserControl, as the old dlls did. The one order change: pen now installs before
   GEM NoProne (harmless: NoProne's finders are string-anchored, no shared bytes).
3. Replace `gem_teleport.dll` with Teleport 0.2.14 (`compat\teleport_0.2.14\dist\gem_teleport.dll`, its `gem_teleport.ini` only
   has one comment changed). 0.2.13 finds the per-quant tick only in a dll named `gem_meleestance.dll`: with gem_melee and 0.2.13
   the jetpack aim events (range rings) fire only when some unit gets an order. 0.2.14 looks for `gem_melee.dll` first, then
   `gem_meleestance.dll`. Teleport is Guga's dll: 0.2.14 is a proposal (source diff `compat\teleport_0.2.14\teleport_0.2.14.patch`).
4. `gem_contactdamage.dll` must stay in the payload: stance units hit vehicles through script contactors whose
   `{vehicle_health_damage_pierce}` line crashes the game and the server without it, on every vehicle melee hit (CS-11).
5. Every machine of a multiplayer match and the server need the same build (it changes AI decisions); the payload fingerprint
   changes, as with any payload change. Guga's live 1.0.3 has MeleeStance 0.7.41 + MeleeChase 0.5.3 and no PenFilter: never mix.
6. Do not rename `gem_melee.dll` while Teleport 0.2.14 is in the payload: Teleport finds `gem_quant_listen` by this file name
   (a rename needs a Teleport rebuild with the new name). The ini and log names follow the dll's own file name.
7. Old and new together: an old dll already loaded when gem_melee loads (an old one in the payload with gem_melee in the DEV
   `dll_dir`) turns the matching module off (`<name> is already loaded in this process: the <mod> module stays off (remove one of
   them)`); with an old gem_meleestance.dll, gem_melee's `gem_quant_listen` passes Teleport's registration on to it. An old dll
   loaded after gem_melee (both in one payload) cannot be seen at load: the core warns within `[Core] LateGuardSeconds` (60 s)
   `WARNING: <name> was loaded after gem_melee.dll: remove it from the payload`; the old stance / pen then find their sites
   patched and install nothing, the old chase installs only its crash logger. Nothing is ever unloaded.

## 3. Files and logs

| file | where |
|---|---|
| `gem_melee.dll`, `gem_melee.ini` | payload folder (`%LocalAppData%\Indomitus Launcher\payload\<fingerprint>\`); a hosted MP server gets its own copy in `<payload>\server\` |
| `gem_melee.log` | game (`call_to_arms.exe`) |
| `gem_melee_editor.log` | editor (exe name contains `_ed`) |
| `gem_melee_server.log` | dedicated server (exe name contains `_server`), in `<payload>\server\` |

The ini name is `<dll path without extension>.ini`; the log name is the same + `_editor` / `_server` + `.log`. Append mode, opened
on the first line, shared read (readable while the game runs). `[Core] Log=0` writes no file at all. The log is opened by its wide
(Unicode) path, so it is written in any payload folder; a fatal-exception line never opens the file itself (it is written only to
a log that is already open). In a folder whose name has characters outside the ANSI code page, chase reads the ini by its wide
path (as MeleeChase did; the core reads the crash logger's `[meleechase] crash_log` / `enabled` the same way) while stance, pen, core and link read it through the ANSI path (as MeleeStance / PenFilter did) and run on
their code defaults there; the banner then says `found by its wide name only` and one line explains it. gem_meleestance.ini,
gem_meleechase.ini and gem_penfilter.ini next to the dll are not read (one `... ignored (gem_melee.ini replaces it)` line each); a
missing gem_melee.ini gives one line naming the code defaults that then apply (section 4).

Line format: `HH:MM:SS.mmm` (wall clock), the sim clock in ms (9 wide; `        -` before the clock is found), the module tag
`[core]` / `[chase]` / `[stance]` / `[pen]` / `[link]`, then the module's own text, unchanged. Chase's own truncated
`gem_meleechase.log`, its debugger copy and its console window are gone; its lines are `[chase]` lines in the one log.

Line families other tools and people look for (the text after the prefix is the old one):
- stance: `hb:` (`_tools\server_tickrate\hb.py` / `simspeed.py`: pass them `gem_melee_server.log`; their regexes use `re.search`,
  so the prefix does not matter), `no-melee:`, `charge:`, `orders:`, `tick:`;
- chase: `melee unit ... approaches ... following the target`, `melee-priority`, `approaches but has no weapon tagged`
  (conquest.md:22);
- pen: `A [`, `B [`, `P [`, `X [`, `new battle [`, `stats [`, `row filter (hook A) installed` and the other install lines;
- new: `[core] --- new battle`, `[core] patches:`, `[core] code writes:` (how many code writes, thread walks and ms at load), `[core] WARNING: <mod> clock`, `[stance] flush for core new battle` / `[pen]
  flush for core new battle`, `[link] flip:` (plus `[link] flip: FlipLines=20 reached for this battle ...`, `[link] flip: N more
  trips in the last battle were not written ...` and `[link] flip: new battle on the stance|chase clock ... (link's own rule)`),
  `[link] trace:`, `[link] cost:`, `[link] R1 owner words:`, `[link] R6 player policy:`, and link's other attach lines: `[link] clock check: core exe+0x.., stance .., chase .., pen ..: equal`, `[link]
  cease-fire: chase clear target exe+0x.. = pen weapon stop exe+0x..: one engine function ...`, `[link] R2 one pick: ...`,
  `[link] R3 cease-fire veto: ...`, `[link] R4 flip detector: ... | R5 trace: ... | R8 cost line: ...` (a mismatch in the first
  three says `WARNING`).

Tools that find the logs by FILE NAME: `_tools\bot_lua_qc\botlog.py` (`collect`, botlog.py:156-167) looks for
`<payload>\server\gem_meleestance_server.log` and `<payload>\gem_meleestance.log`, newest by mtime over every payload folder, and
`report` (botlog.py:387-388) classifies files by the word `meleestance`. After the swap it would silently collect an OLD session's
MeleeStance log from an older payload folder and build ticks.csv / hb verdicts from the wrong match. It must look for
`gem_melee_server.log` / `gem_melee.log` / `gem_melee_editor.log`; the main session patches it before the next bot QC run.

## 4. Settings (gem_melee.ini)

One ini for the three modules: a header, `[Core]`, `[Link]`, then the three old inis with all their sections and comments
(no section name repeats; the same key name in different sections stays separate). Values = what Alex runs today (payload
a1d6ed3c); the one 0.7.42 key, AutoMeleeTag, has its 0.7.42 value. Every key is explained in the ini comments; notes added for the
merge start with `; gem_melee`. GetPrivateProfile rules: first section / first key wins, case-insensitive, no comment after a
value. The ini is generated: `python tools\make_ini.py` writes it, `python tools\make_ini.py --check` verifies it.

The three code-default traps (an ini without these keys, or no ini at all, behaves differently from today):
- `[Charge] CooldownMs=2000`: the code default is 4000.
- `[AutoDraw] ProbeAnyRange=0`: the code default (and the 0.7.42 source ini) is 1; every payload since Guga's 0.9.15 runs 0.
- `[MeleeStance] AutoMeleeTag=melee_infantry,melee_auto` (Alex, Nov 21 2026: `melee_auto` = may melee without the `[Zerg]`
  charge, carried by the 12 assault marine breeds): written out on purpose. The code default is the same word, so the rule is on even
  without the key; empty = 0.7.41 behaviour (every human with a melee weapon may be switched to it). Only 6 MP breeds carry
  `melee_infantry` (open question Q1, section 8).

Sections:
- `[Core]` (new): `Log` (the whole log file on / off), `CrashLog` (fatal exception and process-exit logger; it is MeleeChase's,
  so it also needs MeleeChase's own conditions: `[meleechase] crash_log=1` and `enabled=1`, in a `call_to_arms*` exe; `[meleechase]
  enabled=0` removes it as in 0.5.4), `NewBattleBackMs` (the sim clock stepping back by at least this many ms is a new battle; stance and
  pen flush on it as well as on their own rules), `PatchSuspendThreads` (code writes suspend the other threads; matters only when
  the dll is put into a running server; at load ONE walk over the thread list serves all 13 code writes, the attach batch: the
  loader lock keeps the set of running threads fixed while the dll loads), `LateGuardSeconds` (how long the core looks for old dlls loaded after it).
- `[Link]` (new): the integration switches of section 5 (`Flip*`, `Trace*`, `CeasefireVeto`, `CostLine`). Log only, except
  CeasefireVeto.
- `[MeleeStance]`: the stance itself (tag, AlwaysTag, AutoMeleeTag, melee ammo words), who is left alone (SkipLinked,
  SkipDirectControl, SkipTags, IgnoreTargetTags), the toggle draw (DrawOnToggle, DrawButton, DrawCooldownMs), cost switches
  (HookTiming, FastPass, ClientGate, DiagManual), `Log` (the stance lines; Log=0 no longer cuts the Teleport order link).
- `[Zerg]`: the 80 m charge of AI units tagged `melee_infantry` that hold their melee weapon.
- `[Charge]`: charge orders (double-click run beyond CloseDistance, `eFight` inside, re-order rules, distances, player units).
- `[MultiSelect]`: `{instant}` + `{apply_to_all}` buttons on several selected units.
- `[ShieldMelee]`: engine paired melee through forcefields (off, Alex's 0.6.1 decision).
- `[Downed]`: no weapon is chosen against a unit tagged `start_personage`.
- `[BlowReach]`: the vanilla paired-blow start distances (17 / 29 / 35 -> 45 for every paired fight).
- `[AutoDraw]`: fight-range auto-draw, probe, order poll, the per-quant tick (`Tick=1` is also what gives GEM Teleport its
  per-quant tick), fight order, LeaveFactor; only for units in stance or tagged AutoMeleeTag.
- `[Vehicles]`: stance units attacking vehicles (VehicleMeleeTags, infantry first, hull contact).
- `[ReloadCancel]`: a melee draw cancels a reload, except for weapons tagged with one of KeepTags.
- `[meleechase]`: the chase (melee words `melee` / `veh_melee`, re-path, lead, run mode, hold ranged in melee, weapon priority
  props / tags), `log` / `verbose` / `log_chase` / `crash_log`. Key `console` is no longer read.
- `[PenFilter]`: the hooks (A row filter, B aim check, P aim priority, X exhausted pick + ExhaustStop), PierceTag, ExemptTags,
  AimPriority, caches and holds, PierceRule, PlayerUnits, SkipDirectControl, Facing.

Cost measurement: `[Link] CostLine=1` (with `[MeleeStance] HookTiming=1`) times pen's hook A inside stance's measured engine time
and writes a `[link] cost:` line every 5 s. It is off by default because it adds two timer reads to every hook A call and inflates
stance's "engine MatchAmmo" share on the `hb:` line; set it to 1 only for a cost run (AT-12). The timer's own cost (what an empty
pair of reads reports, measured once at load: `timer bias N ns per pen A call removed` on the attach line) is taken off the pen A
figure and stays in "engine alone"; without that, pen A read about one timer latency (~20 ns) high per call.

## 5. Integration rules R1-R8 (link)

Link never calls into a module except their read-only answers; its tables are fixed-size, direct-mapped, log-only, keyed by
(entity pointer, entity id) and copy every name they keep. Only R3 can change an AI decision.

| rule | what it does in 0.1.0 | switch (shipped) | log |
|---|---|---|---|
| R1 owner | By construction: stance decides only humans, chase only non-human actors, pen only `pierce` ammo vs vehicle targets that is not exempt. At attach link checks that every `[Vehicles] VehicleMeleeTags` word and `[meleechase] melee_tag` is in `[PenFilter] ExemptTags` | always | `[link] R1 owner words: ...` (+ ` \| WARNING: ...` when a word is missing) |
| R2 one pick, one order | The order of the hooks on one weapon pick is unchanged: pen W records the context, stance H1 decides (ignored target, downed target -> no weapon, fast pass, skip rules, no-melee rule, zerg, vehicles, probe), and only MELEE / PASS reach the engine's MatchAmmo, inside which pen A runs | - (structure) | - |
| R3 cease-fire | Chase's hold and pen's X stop call the same engine function through one core helper. Pen's stop is refused for a weapon whose item tags hold chase's melee word (cannot happen with today's data: pen exempts every melee ammo). Chase is never vetoed. R3b (chase hold sparing a weapon pen holds on another target) is not built | `[Link] CeasefireVeto=1` | `R3: pen stop of melee weapon ... refused: the weapon was NOT stopped (...)` (pen writes its X line, `weapon stopped`, before it asks), `R3: weapon ... stopped by chase and pen in the same sim ms` (20 per battle each) |
| R4 flip detector | Front-order changes per unit from two inputs: stance's order poll (human units on its poll list, sampled every PollMs; not the human player's own units outside the stance with `[AutoDraw] PlayerUnits=0`, nor linked, SkipTags or directly controlled units; nothing at all with `[AutoDraw] Enabled=0` or `OrderPoll=0`, or when stance found neither attack-order vtable, eAttack / eAttackBasic; the attach line says which inputs are on and why one is OFF: stance answers it, S21) and every chase approach registration (same order class each time: a vehicle in the 5.8 m hold / chase loop trips). A stance note that repeats the unit's previous class is not counted (stance's unit slot was reused and handed back empty). The 2nd change inside FlipWindowMs makes the unit a suspect; at FlipChanges changes inside the window one block is written and the unit is muted for 10 s; at most 2 blocks per unit per battle and FlipLines for all units, then one `FlipLines=20 reached` line, and the next battle starts with the number of trips not written. Only suspects' picks and verdicts are noted (an ordinary pick costs one slot load and a pointer compare). New battle: the core's detector, or link's own rule (a note's clock stepping back by `[Core] NewBattleBackMs`) when no core clock or no core poll exists | `Flip=1`, `FlipChanges=5`, `FlipWindowMs=3000`, `FlipLines=20` per battle | `[link] flip:` block: the last 8 order changes, stance's last non-PASS verdict, pen's last A verdict, chase's last hold |
| R5 trace | A unit tagged TraceTag gets one line for each: stance weapon pick (every pick, PASS included; charges, draws and stance orders are not traced, their own lines are), chase priority change, approach registration and hold, pen hook A verdict (every call, held ones too) and X. Pen alone fills TraceLines within seconds for a traced vehicle in combat. No mod file sets `ai_trace`: for a test give one unit the tag (an editor script `{tags add "ai_trace"}` on it, or a breed `{tags}` line) | `Trace=0`, `TraceTag=ai_trace`, `TraceLines=2000` per battle | `[link] trace: [N ms] <mod> unit P: ...` |
| R6 player policy | Unchanged per module (stance and pen test direct control differently; chase does not test it); one table line at attach | - | `[link] R6 player policy: ...` |
| R7 MP | Same compiler flags for every file (`-mcpu=baseline -O2 -ffp-contract=off -fno-fast-math`), ClientGate kept, link / core tables log only, chase's new-battle rule stays its own. Accepted stance exceptions: see section 6 | build | `out\obj\<target>\commands.txt` |
| R8 cost | Stance's own hook timing unchanged (`hb:` line). Pen A timed only with CostLine=1, its timer bias taken off | `CostLine=0` | `[link] cost: [N ms] stance own ... \| engine MatchAmmo ... incl. pen A ... (N ns/call, timer bias N ns/call removed) \| engine alone ...` (max 400 lines) |

Flip block (one per trip, `[link]` prefix on every line):
```
flip: [N ms] unit P (human|vehicle|actor, owner N, id 0xN[, traced]) front order changed N times in N ms (FlipChanges=5, FlipWindowMs=3000):
  [N ms] <order class> (vt P)                     <- up to the last 8 changes
  stance: last <verdict> at N ms: ammo "<name>" vs P   (or "none")
  pen: last <ALLOW|REJECT> vs target 0xN at N ms       (or "none")
  chase: last hold at N ms                             (or "none")
  (no more flip blocks for this unit in this battle: 2 per unit)   <- only on a unit's 2nd block
```
For a chase unit the header says `chase approach registered N times` and each change line is `[N ms] chase approach (vt P)`.
A missing ammo or target prints as `none` (`ammo none`, `vs none`, `vs target none`).

## 6. What changed against the three dlls

Simulation-relevant:
1. Stance flushes its per-mission tables also when the core saw the core clock step back by 1-5 s (its own rule needs > 5 s, ms:2274),
   and when the core's per-quant poll or pen's call saw the restart first. (H22: the three detectors disagreed.) Not on its first
   log_epoch call of the session (as before: nothing to flush then).
2. Pen flushes its caches when the core detected a restart even if pen's first call in the new battle comes at a later clock than its
   last call in the old one (its own rule then misses the restart, pf:1047; H22). Not on its first call of the session (as before).
3. Stance runs its flush check at the start of each quant (S3) once its quant hook is in, with ms_tick's own "no mission",
   ClientGate, engine-thread and re-entry tests, so on the host it flushes in the first quant of a new battle instead of at its next
   throttled tick or hook call (units noted by order events in between are no longer wiped, D1). Clients: unchanged (ClientGate).
4. Stance connects to Teleport's `gem_order_listen` also with `[MeleeStance] Log=0` (was: no helper thread at Log=0, ms:3158; OB-9).
   The shipped ini has Log=1, so no change in practice.
5. R3 veto: pen's weapon stop is refused for a weapon whose item tags hold chase's melee word (cannot happen with today's data).
6. Modules turn off when their old dll is already loaded (guard); with an old gem_meleestance.dll, gem_melee's `gem_quant_listen`
   passes Teleport's registration on to it (S19).
7. Chase is compiled with `-mcpu=baseline -ffp-contract=off -fno-fast-math` (bit-identical results, map_chase 6b).
8. (0.1.1, port edit S22; Alex, Nov 21 2026) The melee toggle's switch-off click gives the unit a take-item order for the weapon
   it held at the switch-on click that drew its melee weapon. 0.7.42 gave no order: the unit kept the melee weapon until the
   engine's next weapon pick in combat, and for a human player's unit nothing else asked (`[AutoDraw] PlayerUnits=0`). Only for
   a unit that carries the toggle tag and not AlwaysTag, holds its melee weapon or has a draw of it running, is not linked and
   carries no SkipTags tag. The name is kept in a table of its own, so the order poll reads nothing new. Nothing is cancelled:
   a unit with an order in front takes the gun after it, and a may-melee unit (AutoMeleeTag) with enemies in view can still be
   sent in by `[Charge]` while the melee weapon is in hand. Log `[stance] ranged: ... melee stance switched off: take-item order
   for "<gun>" added`.
9. (0.1.1, port edit S23; Alex, Nov 21 2026) The charge run is re-aimed when the enemy has moved 40 units or 40 % of the
   distance from the ordered spot, and now never more than `[Charge] MoveRefreshMaxUnits` (200 = 10 m; 0 = no upper limit, the
   0.7.42 rule). In 0.7.42 the limit grew with the distance (21 m at 53 m), so a stance unit sent in from far kept running at
   the spot the enemy had left. Inside 25 m nothing changes. The run still goes to where the enemy is, not to where it will
   be (0.1.1; the lead is item 10).
10. (0.1.2, port edit S24; Alex, Nov 21 2026) Intercept lead: the far charge run at enemy infantry goes to where the enemy will
   be (`[Charge] Lead`, `LeadSeconds`, `LeadKeep`, `LeadRunSpeed`, `LeadMaxFraction`). Velocity = position samples 250 ms apart
   per enemy human, taken in the scan hook and averaged with the one before; lead = velocity x the time a runner needs to meet
   it, at most LeadSeconds and at most LeadKeep x the time the enemy has kept its heading, never more than LeadMaxFraction of
   the distance. No usable velocity (standing, a jump, not scanned for 1.5 s, fewer than two moving samples) = the enemy's
   position, as before. A stall re-order runs straight at the enemy and keeps that unit unled for 15 s; vehicles are never
   led; nothing knows the map's edge or what stands on the lead point. Log `  ^ lead: run goal N units ahead of the enemy ...`
   under the charge line. The numbers come from `tools\lead_sim.py` (a model of the rules, not the dll's code);
   `tools\lead_mutants.py` checks that the self-test notices each rule being broken. Table hash `ptr_hash` (high half of a
   64-bit multiply; S22's toggle-gun table uses it too).
11. (0.1.3, port edit S25; Alex, Nov 21 2026 on 0.1.2: "he only updates his pos once he gets to the original location") In-place
   re-aim (`[Charge] Smooth`, `SmoothMs`, `SmoothFraction`). A new run order makes the unit stop and re-path, which is why re-aims
   were rationed. The engine moves a squad follower's goal without that: its "following" state builds an eMoveTask, asks the
   unit's front order `vt[13](front, new)` (started, flags +0x18 bit 0x10000, and the same class) and calls `vt[14](front, new)`,
   which, while the front order is moving (state +0x3C = 3 or 4), takes over the new goal, plans the path and merges it into the
   running path-follow sub-order; the carrier order is released (`vt[4]`) and deleted (`vt[0]`). `smooth_reaim` does the same for
   a running charge run the dll gave, so the goal follows the aim point (SmoothFraction of the distance, at least
   MoveRefreshUnits, every SmoothMs) while the unit keeps running. The method bodies are checked once per session (`smooth_vt`,
   log `in-place re-aim ON / OFF`); `tools\smooth_check.py` shows that the game, editor and server exes agree. A front order that
   is not ours or not started, one that stays in planning for 1.5 s, or a refused merge falls back to a new order under the old
   limits for 10 s. For a NEW order the rule is 'hybrid' in `tools\lead_sim.py`: the running order's own prediction while its
   lead time lasts, then the point a new order would get (0.1.2 kept an order until the enemy was 200 past its goal: re-aims
   2.3-4.1 s apart in Alex's log). Log `charge: ... run re-aimed in place (N so far): goal G units ahead of the enemy; the unit
   ran R units in the T ms before (S units/s)`: S near the run speed means no stop. Not run in game before 0.1.3 went out.
   0.1.4: the merge plans a path, and the engine's planner must run inside the quant. The dll's tick runs at the start of the
   quant executor's function, before that function marks the quant as begun, and a merge from there made the editor log
   `Assertion failed : quantControl.InsideQuant() (ePP_Cost.cpp:386)` once per re-aim with a hitch each (Alex on 0.1.3: works
   really well, but "TANKING my frames"; 25 asserts for 25 re-aims). `charge_flush` now merges only when a unit's weapon-pick
   scan calls it; in the tick such a re-aim is kept for the next scan, and becomes a new order if none comes for 0.6 s.
   0.1.5: the log says why a run at the enemy the unit was already running at became a new order (`  ^ new order, not in place:
   ...`: held off after a failed try and what failed, another order in front, run order not started, no run order on record,
   stall), writes a line when the order refuses a merge, and counts all of it on `hb: re-aims`. Log only (Alex's 0.1.4 run had
   14 such orders and no reason in the log).
   0.1.6: the reason lines of 0.1.5 showed `another order is in front, not the run order` on all 25 such orders of Alex's run. The
   engine's `eActor::AddOrder(actor, order, {flags, stamp})` appends with flags 1 (what the dll always passed), inserts at the front
   with 2 and cancels the queue first with 4; a normal click passes 5 (`tools\re_addorder_flags.py`, the three exes agree). So a new
   run order for a unit still on an older run order of the dll's waited for that run to arrive, and a melee order inside
   CloseDistance waited for the run to end. `[Charge] ReplaceOwn=1`: when the unit's front order is a run order of the dll's own
   chain (`last_t.last_o`, the newest order the dll added, is still in the queue, and the front order is in `own[]` and is not a
   fight / attack order), the first order of the new charge order goes in with flags 5 (the eMoveTask after its eMovementChange
   keeps 1). Inside the quant only (a scan flush); with no scan for 0.6 s it is appended as before. Log `  ^ takes the place of the
   dll's own run order in front (AddOrder flags 5)` under the order line, counts on `hb: re-aims`.
   0.1.7: 0.1.6 still appended when someone else's order was in front (an attack click, an engine order), one order every 1-3 s:
   Alex's log has `melee stance switched off ... unit now has 33 order(s)`, and the units then ran one outdated goal after the other
   ("running off the map"). Now one order at a time (`front_kind`): none in front = added; the dll's own run order or anyone's
   attack order in front = replaced with flags 5; the dll's own fight order or any other order in front = nothing is given (log
   `charge: ... no order, ...`); outside the quant with no scan for 0.6 s = nothing. The stance switched off: the gun's take-item
   order goes in with flags 5 while the dll's orders are still queued (`stop_flags`), or a movement change cancels them when no gun
   goes back (`charge_stop`). In the offline test `ReplaceOwn` is off except in the 0.1.7 block (its older cases expect appended
   orders).
   0.1.8: 0.1.7's "nothing behind another order" kept the marines from charging (the engine's eComplexOrder sits in front of a
   fighting unit nearly all the time; Alex: "1.6 was way better, we just need to fix those dangling orders"). `front_kind` 1 (the
   dll's own run order) = replaced with flags 5 as in 0.1.6; 2-4 (its own fight order, someone's attack order, any other order)
   = appended as in 0.1.6, unless `last_o` is still queued and is not the front order, i.e. one order of the dll's already waits
   there (log `charge: ... no order, one of the dll's already waits behind ...`). A late order (no scan for 0.6 s) is appended again.
   Stance off: `stop_flags` = 5 whenever an order of the dll's is in the queue, also behind someone else's order (that order ends
   with the stance), so nothing of the dll's runs on after the switch.
Chase's new-battle rule is unchanged (it does not use the core detector, D1): it flushes exactly when 0.5.4 does, on every machine.
A module whose clock pointer differs from the core's (`[core] WARNING ... clock` line; none on the 1.069 exes) keeps only its own rule:
then items 1-3 do not apply to it.
Not simulation-relevant: code writes happen with the other threads suspended (no other threads exist at early-bird injection;
safer in the server late-load path), at load with ONE thread walk for all of them (the attach batch; ~0.5 s less per start on
a PC with ~5900 threads than one walk per write, STARTUP_batch.md; one `[core] code writes:` line); one log file with prefixes, opened by its wide path (MeleeStance and PenFilter wrote no log in a
folder whose name is outside the ANSI code page; their ini reads there are unchanged); one background thread; flip / trace / cost
lines (flip and trace notes only for suspects / traced units); the `flush for core new battle` line; registry table. The crash
logger keeps MeleeChase's conditions (`[meleechase] enabled` / `crash_log`, call_to_arms exe) plus `[Core] CrashLog`.
Nothing else changes: every finder, hook, verdict, order, ini default and log text of the three modules is the snapshot's.

R7 note: the core, link, chase and pen keep no address- or wall-clock-dependent simulation state; stance keeps two (pointer-hashed
eviction in `unit_of`, ms:341-344, and the wall-clock tick throttle, ms:1741-1743), as in 0.7.42. They cannot desync (only the
hosting process makes these decisions, ClientGate ms:1737-1740), but they make two server runs of the same match differ, so
run-to-run differences in hosted tests are not merge bugs.

## 7. Tests

Build (`build.bat <target>` = `python tools\build.py <target>`; zig 0.14.0 from `C:\Users\alex_\Documents\IndomitusLauncher\zig`,
every compile with `-target x86_64-windows-gnu -mcpu=baseline -O2 -ffp-contract=off -fno-fast-math`, a build fails on any
`warning:` line, every command line goes to `out\obj\<target>\commands.txt`):

| target | output | pass |
|---|---|---|
| `core-test` | out\wp0\core_test.exe | `ALL OK` (core cases C-1..C-10) |
| `test-stance` / `test-pen` | out\wp1\stance_test.txt, out\wp3\pen_test.txt | byte-identical to `baseline\ms_test_0.7.42.txt` / `baseline\pf_test_0.1.1.txt` |
| `test-chase` | out\wp2\chase_<exe>.txt | identical to `probe\chase\out_<exe>.txt` |
| `link-stance` / `link-chase` / `link-pen` | link only | every reference resolves, no warning |
| `dll` | out\dll\gem_melee.dll (+ gem_melee.ini, README.md) | exports exactly `gem_quant_listen` |
| `test`, `run-test` | out\test\gem_melee_test.exe, gem_melee_itest.exe, out\test\test_output.txt | last line `ALL OK` |
| `parity` | out\parity\parity_report.txt | last line `PARITY OK` |
| `ini-check` / `port-check` | - | `make_ini.py --check` -> `INI OK (..)`, `port_check.py all` -> `PORT CHECK OK` |
| `all` | ini-check, port-check, dll, test, run-test, parity | |

build.py checks once per run that `zig version` prints 0.14.0 and writes `# zig 0.14.0, zig.exe sha256 ...` as the first line of
each commands.txt. `port_check.py` holds every port edit to its reviewed form: each rule must be used, add exactly its recorded
number of lines and match its recorded SHA-256 (a later, reviewed edit is recorded with `python tools\port_check.py --rehash all`).

Self-test `out\test\gem_melee_test.exe` (no arguments = the three 1.069 exes in `binaries\x64`; env `GOH_BIN` overrides the
folder): each step runs in its own child process and prints `== <step>: exit <n>`: `--core` (core cases), `--stance` and `--pen`
(the modules' own self-tests, output byte-identical to the baselines), `--linked` (both module self-tests again with link
attached, every unit a suspect and traced: same output + `LINKED OK`), `--chase <exe>` (finder probe per exe), then
`gem_melee_itest.exe --install <exe>` per exe (dry install of all three modules into a mapped copy of the exe: 26 writes, 0
refused, all clocks equal, and every written jump, call or slot leads to the gem_melee function it must reach: `targets: 25
entries lead to their gem_melee function, 1 data`; the dry run has no attach batch: `code writes: 13 ... 13 thread walks`; the R4
line says the order poll is on because stance can run it; `INSTALL OK`), `--epoch` (new-battle detector and the stance / pen flush terms,
plus stance's quant hook frame_hook itself: core poll and stance flush before the engine's frame function, none on a thread that
is not stance's engine thread; `EPOCH OK`), `--replay` (today's twitch log through the real R4 detector: units
`00000001EB7D9490` and `000000023326A590` flip, `REPLAY OK`), `--link` (R4 incl. the per-unit and per-battle caps, repeated
classes, chase registrations and link's own new-battle rule without a core clock; R5 incl. no core clock; R8 incl. the timer bias;
`LINK OK`). `--linked` also requires stance front-order notes, stance pick notes and pen verdict notes to reach link, and stance's
`--amtag` second pass runs with link attached too.

Parity `python tools\parity.py` (P-1 old test binaries still give the baselines; P-2 merged module tests = old outputs; P-3 dry
install patch set = the old dlls' own install lines and the exe bytes, written in the install order chase, stance, pen; P-3c the
same attach with the attach batch (`gem_melee_itest.exe --attach-time <exe> batch`): the 13 code writes share one thread walk; P-4
every editor address of today's live logs found again; P-5 exports / imports / TLS; P-5b a copy of the shipped dll and its ini loaded
into child python processes: banner with `ini ... found`, modules line, the real attach's batch (`code writes: none (attach batch
open, no thread walk needed)`), no crash logger outside a call_to_arms exe, the early guard
with an empty dll named gem_penfilter.dll loaded first, the late guard's WARNING with it loaded after (written only by the core
background thread); P-7 every compile and link command exactly as spec 1.3 says for that object). `--live <gem_melee_editor.log>
[<gem_teleport.log>]` (P-6) checks a real editor run: the old install addresses, the `tick: ... vtable slot exe+0xF381D0 hooked`
line, `patches: 26 written, 0 refused`, `code writes: 13 with the other threads suspended, 1 thread walk (attach batch, ...`, no
`[core] WARNING`, `[core] crash log ... ON`, a `[stance] hb:` line, and with the Teleport
log `[stance] orders: listening to GEM Teleport's GiveOrder hook` and Teleport's `aim: per-quant tick from gem_melee.dll
(gem_quant_listen) registered` (Teleport registers on the first jump-pack aim or jump order, so the editor run must include one).

Teleport 0.2.14: `python compat\teleport_0.2.14\check.py` (0.2.13 rebuilt from source is still byte-identical to the live dll,
SHA-256 98D4F8FE...052D; the 0.2.14 diff touches only the listed lines; exports of 0.2.14 = {gem_order_listen}).
`python compat\teleport_0.2.14\make_0.2.14.py` regenerates the folder, the patch and `dist\`.

Results of this build (Nov 21 2026, offline, after the review fixes and the start-up fix, design\reports\STARTUP_batch.md;
`python tools\build.py clean`, then `python tools\build.py all` exit 0):
- `python tools\make_ini.py --check`: `INI OK (142 keys)` (every key the three modules' code reads is present: 80 stance + 28 chase
  + 19 pen; the 26 keys gem_melee's own code reads are present too)
- `python compat\teleport_0.2.14\check.py`: `OK` (0.2.13 rebuilt = 98D4F8FE...052D; 0.2.14 `dist\gem_teleport.dll` SHA-256
  B29AD36641F58442B7F415B1A53C6030962F230055359C8397BFEE12E9CF4BC5, 65024 bytes, exports `gem_order_listen`)
- `python tools\snapshot_inputs.py --check`: `originals unchanged since the snapshot`
- `build.bat dll` (exports): `['gem_quant_listen']`; every commands.txt starts `# zig 0.14.0, zig.exe sha256 8cad11fe...ddc18`
- `build.bat run-test` (`out\test\test_output.txt`): all 13 steps `exit 0`: core `ALL OK` (incl. C-3 exact NewBattleBackMs
  boundary and listener order, C-4 thread suspension with and without the attach batch: one walk for a batch's writes, handles
  closed, exited and parked threads); stance / pen self-tests; linked `LINKED OK (notes 27, traces 35)` (each
  source reached link; the `--amtag` pass ran with link); chase x 3; install x 3 `INSTALL OK` (26 written, 0 refused, all four clocks
  and both stop functions equal, `targets: 25 entries lead to their gem_melee function, 1 data, 0 wrong, 0 unknown`); epoch
  `EPOCH OK` (incl. case 7, frame_hook itself); replay `REPLAY OK` (16 flip blocks on 13 units, both required units); link `LINK OK`;
  last line `ALL OK`
- `python tools\parity.py`: `PARITY OK`, 40 checks, 0 FAIL (P-1 references = baselines; P-2 / P-2b merged tests = references; P-3 26
  patches per exe = the references and the exe bytes, in the order chase, stance, pen; P-3c one thread walk with the attach batch,
  per exe; P-4 all 23 + 17 + 36 live editor addresses;
  P-5 exports / KERNEL32 + CRT imports / TLS; P-5b load tests plain / early / late of a copy of the shipped dll; P-7 28 compile and 4
  link lines exactly as spec 1.3)
- `python tools\port_check.py all`: `PORT CHECK OK` (stance 31 hunks incl. S21, chase 7 files + core_crash.c, pen 25 hunks; every
  rule used, with exactly its recorded lines and SHA-256)
- gem_melee.dll SHA-256 / size: 685E572373861F1E1BC593FC139D082128D7A1FD401B3F713D17D163F35EA39F, 270848 bytes (the build is
  deterministic: a copy of the tree in another folder, work\startup\mut\clean_deep, built the same file)
- start-up (work\startup\ab\timing.md): the whole attach on the mapped exes took 1334 / 1232 / 1196 ms (game / editor / server,
  median of 3) with one thread walk per code write and takes 766 / 683 / 636 ms with the attach batch (floor without any
  suspension 750 / 634 / 590 ms); the walks themselves ~590 ms -> ~46 ms, on a PC with ~6200 threads
Not yet run: the editor / game / server checks below (T4 / T5).

In-game checks (Alex; test launcher = today's payload with the swap of section 2, logs in the payload folder; expected lines are
the old texts with a module prefix):

| # | steps | expected |
|---|---|---|
| AT-0 start | open the editor through the launcher | one banner `GEM Melee 0.1.0`; stance install lines (`ammo match exe+0x7AADA0`, charge, multi-unit 9/9 vtables, auto-draw, vehicles, reload cancel, direct control, downed, blow reach 17/29/35 -> 45, `no-melee rule ON`); chase lines containing `humans` + `not touched`, `vehicle melee chase` + `ON`, `weapon priority entity tags` + `ON` (MeleeChase pads its names with spaces: `humans                         not touched`); pen hooks A / B / P / X installed; `[core] patches: 26 written, 0 refused`; `[core] code writes: 13 with the other threads suspended, 1 thread walk (attach batch, ...)`; no OFF / FAILED / not found except the server-only manager line. Teleport log: `order listeners: callback ... registered`; after the first jump-pack action is aimed or a jump is ordered: `aim: per-quant tick from gem_melee.dll (gem_quant_listen) registered`. After play: `[stance] tick: .?AVeQuantExecutor@Scene@@ ... hooked` |
| AT-1 toggle + charge | 5 assault marines, melee toggle, double-click an enemy squad 40 m off | popup On on all 5, melee icon; `draw:` lines; `charge: ... run`, then melee inside 10 m; toggle again: Off, ranged icon |
| AT-2 fight range (AI) | AI tactical marines (knife on the belt) meet AI guardsmen at 5 m | knife out within ~1 s, fight order, gun back beyond 7.5 m - only for breeds AutoMeleeTag lets melee (Q1) |
| AT-3 scouts | SM scout with chainsword / combat knife in stance | swings |
| AT-4 melee_infantry bots | `dg_melee` squad (AI) 60 m from enemy infantry | runs in and fights (`[Zerg]`) |
| AT-5 twitch | CSM bolter squad vs a hostile SM dread on test.mi, 2 min | `no-melee:` lines. The merge does not change the weapon pick these marines get (0.7.41 refused the melee row through the vehicle rule, 0.7.42 through the no-melee rule: the engine sees NULL either way), so a squad that still flips is not a merge regression: then `[link] flip:` blocks show it, with pen's last verdict and stance's `no-melee REJECT`. No block = they do not flip, unless a `[link] flip: FlipLines=20 reached` line came first (a looping dread trips at most 2 blocks per battle) |
| AT-6 stance vs tank | stance squad on a Leman Russ | `attack-vehicle`, `pressed against`, swings land, Russ dies, no running round the hull |
| AT-7 dread vs Russ | AI assault-cannon dread vs AI Russ | `[pen] A ... REJECT` for the AC drum at the front; `[chase] melee-priority unit P: target ... approach range ... -> melee reach` and `[chase] melee unit P approaches (...) - following the target`; it punches; no 5.8 m loop (if it loops: a `[link] flip:` block `chase approach registered N times`) |
| AT-8 Russ vs dread | AI Russ (AP + HE) vs a dread | AP / HE changes at most once per 8 s, no reload every second, `P ... aim group` lines |
| AT-9 broken arm | break a ranged dread's `gun_right` | `[chase] ... entity tag "ai_prioritize_melee" -> melee priority`; it charges; repair -> ranged again |
| AT-10 direct control | drive a stance marine mid-fight, then a Russ under pen | no swap / charge for the driven unit (`manual:` lines); `direct control skips` count up in `[pen] stats`; normal again after release |
| AT-11 restart | stop and restart the scene twice | one `[core] --- new battle` line per restart; with the quant hook in, stance's `--- clock` line in the same quant (same sim field; preceded by `flush for core new battle` when stance's own > 5 s rule did not fire); pen's `new battle [` line at its next hook call (with the same extra line when its own rule did not fire); chase's `simulation clock ... new mission` line from its own rule at its next vehicle tick; first pen verdicts not `held since` an old time |
| AT-12 cost | 10 min bot battle with `[Link] CostLine=1` | `hb:` dll time per call not above the 0.7.41 + PenFilter numbers (~0.5-2.3 us dll, ~1.6 us engine incl. pen); stance's own ns per call with Flip=1 within 2% of a Flip=0 run; `[link] cost:` lines |
| AT-13 hosted MP | host a 2-player game with bots, melee squads, a dread and tanks, 15+ min, end the match, play a second battle | `server\gem_melee_server.log` has the install lines; the client's log shows the tick gated and no `[pen] A [`, `P [`, `B [`, `X [` or `stats [` line (pen idle on clients: whether its aim-picker hooks run there is not traced); no crash at match end or in the second battle; jetpack jumps show on the client; the client's toggle and charges work; no desync messages in game.log |

## 8. Known open items

- Q1 AutoMeleeTag: shipped as `melee_infantry,melee_auto` (Alex, Nov 21 2026). `melee_auto` is on the 12 assault marine breeds
  (they draw at fight range as bots, no 80 m charge; the thunder-hammer veteran now spawns pistol in hand). Before that:
  shipped as `melee_infantry` (0.7.42 default, Alex's Nov 20 rule; orchestrator decision). Only 6 MP breed files
  carry the tag (bp / dg cultist5, bp_storm_melee, dg_melee, dg_vet_melee): assault marines, raptors, ork boyz / grots, cultist6,
  commissars and officers never melee outside the stance until their breeds are tagged. Empty = 0.7.41 behaviour.
- Q2 `[AutoDraw] ProbeAnyRange=0` (live payload) and `[Charge] CooldownMs=2000` shipped (the values Alex runs).
- Q3 R3b (chase's hold sparing a weapon pen holds on a pierceable volume of a second target) is not built: it would change
  Alex's hold design.
- Q4 Chase keeps acting on player-owned and directly controlled vehicle-brain units (no check, as in 0.5.4).
- Q5 Teleport 0.2.14 is Guga's dll: built under `compat\teleport_0.2.14\` and used in the test launcher; who ships it is open.
- Q6 The quant-hook install on the 1.069 game and server exes is unproven (only the editor is logged): the T4 / T5 runs must show
  the `tick:` line.
- Q7 The MeleeChase 5.8 m hold / chase loop (OB-5) and the CSM twitch (OB-1) are carried unchanged; the R4 `flip:` block is the
  tool to look at them in the next test (FlipChanges=5 / FlipWindowMs=3000 trips on 13 units in a replay of today's twitch log,
  the old 6 / 2000 on none).
- Q8 Chase keeps its own new-battle rule instead of the shared core detector (its reset must not depend on which hooks ran on a
  machine).
- `_tools\bot_lua_qc\botlog.py` still looks for `gem_meleestance*.log` (section 3): patch it before the next bot QC run.
- Ini words no mod file uses (Nov 20 2026 scan of resource\set, properties, entity, map, script): `AlwaysTag=melee_always`,
  `melee_disabled` (SkipTags / IgnoreTargetTags), the `melee_auto` example, `TraceTag=ai_trace`; `disable_melee` is only in two
  test maps and sits in SkipTags but not in IgnoreTargetTags (such a unit is left alone as a shooter but still charged and fought
  as a target). All inherited from MeleeStance 0.7.42 except ai_trace; adding `disable_melee` to IgnoreTargetTags would change who
  is attacked: Alex's call.
- Launcher card: a `[gem_melee]` section for Guga's `launcher\res\features.txt` is proposed in
  `compat\launcher_features_gem_melee.txt`; the old `[gem_meleestance]` / `[gem_meleechase]` cards then show nothing.

0.1.32 (Dec 6 2026, Alex: infantry "aren't engaging fauna with melee, they just take grenades out or shoot"): an enemy
fauna unit (vehicle-class, def prop `[FaunaMelee] Prop` = fauna_main) counts as enemy infantry for the stance module's
auto-draw, probe, order picks and charge; its orders stay the vehicle ones. `[FaunaMelee] Enabled=0` = 0.1.31. Everything
else is 0.1.31.

0.1.33 / 0.1.34 (Dec 6 2026, Alex: bots teleport Terminators "like the assault marines"): `[Jump]` for fauna. Chase's
vehicle-brain tick (`vs_tick`, `chase\mc\melee.c`) calls the new core pointer `core_fauna_jump` (core.h / core.c) with a
vehicle-class unit and the entity of its first target record; stance's `fauna_jump_note` applies the `[Jump]` rules (bot
owned, distance window, cooldown tag) and puts the jump into the same queue as the jump pack jumps. The unit must carry
the ENTITY tag `[Jump] FaunaTag` (default `tp_ai`; the key is read but not written in the shipped ini, so the ini is
byte-identical to 0.1.32). 0.1.33 called it for melee-priority units only; 0.1.34 calls it at any priority, the tag alone
decides. Needs GEM Teleport 0.2.17+ (vehicle-class AI jumps). Start log line `jump: fauna (0.1.34): ...`.
Open item seen on Dec 7 2026: the quant hook is installed from the enemy-scan hook or from `order_event`, and
`order_event` returns for non-humans before `frame_hook_try`, so on a map with only fauna the hook (and every
`gem_quant_listen` callback) never runs. GEM Teleport 0.2.18 no longer depends on it; not changed here.

0.1.35 (Dec 9 2026, Alex: "units should shoot the shields to drain them for heavier weapons to deal big damage"): PenFilter
and carried shields (GEM Forcefield 0.2 lets the engine's aim trial see through a carried shield entity, so B judges the
carrier's own armour). While an all-round carried shield is up the rounds hit the shield, so the armour does not matter:
the target carries one of the new `[PenFilter] ShieldUpTags` (default `halo_up`, the Terminator Iron Halo's carrier tag):
A (every row) and B let through every ammo with penetration at that range, X never stops the weapon (beyond penetration
range A rejects and B blocks as before). A held verdict drops the moment the
shield goes up or down. Start log line `carried shields (0.1.35): ...`. Arc shields are NOT covered: a shooter-bearing arc
test was built (`patch_0135b_arc_bearing.py`) and removed again by hand after review, because on the live Knights it
overrode B's exact trace (their up panels are on the Knight, the trace hits them first; a hull hit means the round went
round the up arc or started inside the shell). The ion_ff test Knight (shield entity ff_knight) still has 0.1.34 behaviour:
weak in-arc fire at it is blocked. Patches `tools\patch_0135_carried_shields.py`, `patch_0135b_arc_bearing.py` (undone),
`patch_0135c_x_test.py`, port rules `tools\port_rules_0135.py`.

0.1.36 (Dec 9 2026, Alex: "Yes, build it"): PenFilter reads an arc shield that is an entity of its own. New `[PenFilter]
ShieldArcProps` (default `ion_ff`, the test Knight `sm_knight_paladin_ff`, whose ion arcs live on the placed shield `ff_knight`
that the aim trial sees through): hook B takes the line from the shooter's eye to the trace's hit point and finds where it
enters the shell (`ShieldArcShape`, height:radius pairs, default the outer face of the Knight ion panels) in the frame of the
target's first ShieldTag panel, refreshed with the engine's own volume refresh first (found by pattern, all three exes). Entry
bearing inside an up arc (`ShieldArcs`, the target's own `ion_<arc>` tags) = PIERCE (the rounds hit the shield). Shooter inside
the shell, entry in a down arc or through the shell's open base, a frame more than 2 m off the target, or the target carrying
none of `ShieldArcUpTags` (default `ion_ff_up`, kept on by the shield's up ping, lapses 2.5 s after the last one; A then counts
no panel either) = the hull is judged as in 0.1.35. Targets whose panels are their own
volumes (the live Knights) never use it. Log `arc [...]` lines (first 60 per battle) give the shooter's and the entry bearing
in the panel frame. Mod side: `ff_knight.def` gets `ff_pings`; the vehicle contact handler keeps `ion_ff_up` on an `ion_ff`
Knight from its shield's own pings `aura_ion_ff_up` / `_down` (new defs, so a halo Terminator's `aura_ff_*` cannot touch it;
`mech_knight.inc` clears the tag on spawn). Shield memo log lines: once per def / panel count. Patches
`tools\patch_0136_arc_shell.py`, `patch_0136b_review_fixes.py` (adversarial review: open base, fail-closed signal, no loop in
in_arc, log text), `patch_0136c_recheck_fixes.py` (second review: A / empty-UpTags tests, spans over 360 deg, OFF without
hook B), port rules `tools\port_rules_0136.py`.

0.1.34-g1 (Dec 11 2026, Gustavo's side, on top of Alex's 0.1.34; "g1" so it cannot be taken for a 0.1.35 of Alex's). Chase
module (vehicle-brain units: fauna, walkers, vehicles with a melee weapon) only; four changes, each with its own
`[meleechase]` switch, each `=0` giving 0.1.34 back for that part. Written from the 1.069 exes and Gustavo's editor log of
0.1.32; **compiled for Windows without warnings, not linked, not run in game**.

1. `aimer_reach=1` - reach from the weapon's aimer to the nearest volume. Gustavo: melee units "do not engage a few units
   due to limited range ... because units using melee weapons try to target their target pivot node, so even if volumes they
   can target are in range they still don't"; "the volume distance i'm talking is the distance of the aimer range of the
   weapon towards the nearest volume of its target". The engine measures a weapon's range flat from its aimer (the bone's
   world position, aimer vt[6]) to the target's origin. 0.1.10 replaced the origin by the nearest volume CENTRE, measured
   from the unit's own origin, for `TraceVolume::eBox` / `ePolyhedron` only; his tyranids are cylinders (carnifex) and
   spheres (hormagaunt), so they had no hull at all. Now every reach test of the chase module (`tgt_dist`, the selection,
   evaluation, `range(weapon, target)`, aim status and shot range hooks) asks `core_hull_near` (new, `pen\hull_near.c`,
   included by `pen.c`): the flat distance from a given point to the outline of the target's nearest box / polyhedron /
   sphere / cylinder volume, 0 over it. The point is the weapon's aimer position, read with the engine's own function
   (`find_aim_pos` proves it: the same function in slot 6 of all five aimer vtables, with the bytes read in 1.069; an aimer
   without a bone is never asked, the editor build asserts there). No aimer: the unit's origin. Left out: `no_target`
   parts, parts over 8 m above / below, parts over 30 m from the target, and the `[PenFilter] SkipVolumes` parts
   (`ram`, `select`). Shape fields (same in the game, editor and server exe): box half sizes at trace volume +0x58 / +0x5C
   / +0x60, sphere radius +0x58, cylinder half length +0x58 (local z) and radius +0x5C, polyhedron corners = vector of
   12-byte points at +0x78 / +0x80. Stance's `veh_shift` (a vehicle brain's melee ammo match) uses the same measure through
   `core_melee_origin` + `core_hull_near`; pen's nearest-parts cut of a vehicle-brain melee pick counts sphere / cylinder
   parts too (`core_hull_shapes`). Log: `melee reach from the aimer ON (...)`, `hull reach: unit ... nearest part ...`,
   `melee unit ...: reach of weapon ... measured from its aimer ...`.
2. `lead_intercept=1` - the approach goal is where the unit MEETS the target (the stance module's `[Charge] Lead` solver:
   first t with |r + v t| = s t), not target + 0.6 s of its velocity. s = the unit's own speed from its track slot, at least
   `lead_own_speed_mps`; caps `lead_intercept_seconds`, `lead_keep` x the time the target kept its heading,
   `lead_max_fraction` of the distance, `lead_intercept_max_m`. Log: `melee lead: meeting point ON`, `melee approach: goal
   led ... m ahead`.
3. `chase_moving=1` - a target moving at `moving_speed_mps` or more counts as getting away unless it comes towards the
   unit; the approach is not stopped "in reach" beside a target that runs past (`gets_away` in `vs_tick` / `mt_update`).
4. `swing_infantry=1` - the aim status hook answers 3 for an INFANTRY target too when it is inside the weapon's range
   (aimer to the target's origin), the readiness gate says ready and the target is in front
   (`swing_infantry_min_facing`, default 0.8). Fire line and shot range test against infantry stay the engine's.
   Log: `melee swing at infantry ON`, `... in reach of its infantry target ...: aim status N -> 3`, and two counters at the
   end of the `hull melee fire:` line.

Files: `chase\mc\melee.c`, `chase\mc\main.c`, `pen\pen.c` (+ new `pen\hull_near.c`), `stance\stance.c` (`veh_shift`),
`core\core.c`, `core\core.h` (three new shared names, version string), `gem_melee.ini` (eleven keys, written by hand: not in
`tools\make_ini.py`), this file, new `test\test_hull_near.c` (host test of `hull_near.c`: `cc -O1 -o t
src/test/test_hull_near.c -lm && ./t`, 54 checks). `build.bat` is unchanged (the new .c is #included, the test is not
part of the dll). `tools\port_check.py` was already failing on 0.1.34 as it arrived (LF line endings, hunks of 0.1.30+
without rules), so the port rules were not extended for these edits.
Not done: no run in game or editor, no multiplayer run; the swing against infantry (4) and the keep-moving rule (3) change
how every fauna fight plays and want Gustavo's test before a release. Every peer needs the same build and ini.

0.1.34-g2 (Dec 11 2026, Gustavo after his first editor session on g1: "the units are checking range to engage melee weapons,
but do not check if they are facing it or have sight towards targets, resulting in units attacking melee with their backs
facing the target"). His g1 log: 3894 forced aim answers in five minutes, 452 with the part behind the unit, nearly all on
the engine's status 7; `hull_melee_min_facing` ships at -2, so the forced answer of 0.1.17 never looked at the heading. Before
g1 it only reached targets with box / polyhedron volumes (his 0.1.32 log: 626 of 2716 behind); with spheres and cylinders
counting it reached every fauna target. Two new `[meleechase]` keys, chase module only (`chase\mc\melee.c`, `main.c`):

- `hull_melee_front_deg=60` - the aim status is answered only when a part of the target lies in front of the unit and in
  reach (`hull_front`): the target's outline has to touch a disc that starts at the weapon's aimer, ends at the weapon's range
  along the unit's heading and is as wide as the angle allows (60 degrees: centre reach x 0.54 ahead, radius reach x 0.46;
  90 degrees = reach x cos of the angle off the heading). A reach that comes from the hull ring needs the target's origin
  inside the angle. Heading = the entity's X row (what `hull_melee_min_facing` reads); not readable = no forced answer.
  Without the answer the engine's own status stands, and the range hooks still tell it the target is in range. `0` = g1.
- `hull_melee_clear_fire_line=0` - a fire line the engine reports blocked is no longer answered clear (in his logs it never
  was, in 6600 forced answers). `1` = 0.1.17-0.1.34.

Log: `hull melee fire: front only ON (hull_melee_front_deg 60: ...)`, `... but no part of the target lies in front of it - aim
status N kept, the unit has to turn`, and `not answered: no part in front N, heading not readable N` at the end of the
`hull melee fire:` line (the `answered with the part behind the unit` count should stay near 0 now).
Checked like g1: Windows-target compile without warnings; the chase functions cut out of the real source, 80 host checks
(25 for `hull_front`, 20,000 random points against the disc), six deliberate breakages each caught. Not run in game.
Why it turns now (read in the game, editor and server exes of 1.069): the weaponry quant stores the value the status call
returns in `aimer+0x18`; the vehicle brain's root tick (`Actor::eVS_Root` slot 3: game exe+0x9AF190, editor exe+0x82FB3A, server
exe+0x7C1510; `Actor::eABS_Root` the same) walks the unit's weapons and orders an `Order::eRotate` at the target of a weapon
whose stored status is 7. The forced 3 was stored too, so the brain never ordered the turn. The brain asks three more things
before that loop (a brain flag, an entity flag, a chassis test) that were not followed further: a unit type that stands with
its target behind it and never turns would be the sign (`hull_melee_front_deg=0` is g1 again).

0.1.34-g3 (Dec 12 2026, Gustavo on g2: "that melee bug is still here where fauna tries to melee with their backs facing their
targets"). LOG ONLY: nothing the engine or this module decides is changed. His g2 log of two editor sessions could not show
what he saw. Every aim status the module forced began with the target in front (90 logged, facing 0.38 to 1.00; 1838 calls
not answered because it was not) and the engine's own aim answered 4400 more - but no line says how a unit stood when its
weapon really fired, what it did while the swing went on, nor how long it stood with a target at its back. His fauna hit by
an animation event the mod plays on the weapon's fire (`{on fire "Melee"}` -> `SC_FSM_MELEE_Call_Play_Animations` ->
`ani_play "meleeN"` -> `sc_spawn_melee_ctc` at a bone in front of the model): the hormagaunt's about 1.3 s after the shot
(frame 23 at speed 0.6), the carnifex's later, and their foot chassis turns 360 degrees a second. Two new `[meleechase]`
keys, chase module only (`chase\mc\melee.c`, `main.c`):

- `swing_trace=1` - the trace below. `0` = g2.
- `swing_trace_anim_tag=sc_tp_Request_tag_mp_melee_sync_anm_is_playing` - an entity tag reported on / off at each sample
  (the tag his fauna scripts add when the melee animation starts).

What it writes (chase lines of `gem_melee.log`):

- `melee swing: unit U weapon W (range R m) at its infantry|hull target T D m away: facing F, aim bone A (N deg off the unit's
  heading); aim status ... | +0.5 s: facing the place F1, the target F2, turned N deg, moved M m, animation tag on|off | +1.0 s:
  ... | +1.5 s: ...` - one per shot of a melee weapon of a vehicle-brain unit. `facing` is the cosine between the unit's
  heading (the entity's X row, the one the front rule reads) and the target: 1 dead ahead, 0 beside, -1 behind. `aim status`
  says what had let the weapon fire: `the engine's own`, `forced for an infantry target` (swing_infantry), `forced for a hull`
  (the hull rule), or none this module saw in the 250 ms before (then it was not forced: every forced answer is noted).
  `the place` is where the target stood at the shot, `the
  target` where it is at the sample while it still is this weapon's target (else `no longer its target`). 40 lines per
  mission for swings that began and stayed in front, 80 more for swings that began with the target not in front (facing under
  0.5) or whose unit faced away one second later.
- `melee wait: unit U weapon W stood N ms with its infantry|hull target T in reach but not in front (facing F at first, F at
  last; the unit turned N deg and moved M m meanwhile; engine aim status S) - then it swung | no swing followed (...)` - a
  target in reach that the front rule of g1 / g2 left to the engine, from the first such status call to the swing that ends
  it or to the last one of them; written when it lasted a second or more (60 per mission).
- `melee swings: N by melee weapons of vehicle-brain units (aim status: ...) | target at the swing: in front N, to the side N,
  behind N ... | 1 s later, of N followed: the unit faced away from the place the target stood at N, from the target itself N
  of the N still its target, had turned 90 deg or more N | waits ...: N, ended by a swing N, a second or longer N, three
  seconds or longer N | ...` - the counts, every 30 s while they move.
- at start: `melee swing trace ON (...)`, or `OFF (reason)` when a finder did not recognise the exe.

How a shot is seen: read, not hooked. Weapon::eBulletShooter's update (vt[1]) runs the fire step (vt[11]) and then its
post-fire function, which ends with `inc dword [shooter+10h]`; that counter is written nowhere else but zeroed by the
shooter's constructor and its attach to a weapon (read in the editor exe; the pattern is found in all three exes). The trace
compares it with the value of the last look - in the weapon's own status call (the aim status hook, before anything else) and
in the unit's brain tick - so a shot is seen a frame or a tick after it was made (`seen up to N ms after the shot` in the
line when the look before was over 100 ms ago). The fire step itself and the call after it are left alone on purpose: the
weapon script dlls (`gem_weaponscript`, `gem_overcharge`, `gem_converge`, `gem_bombbay`) take `eBulletShooter::Launch` from
vtable slot 11 and reach `GetAimPoint` through the call after it (`common\gem_common.h`: `find_launch`, `find_aim_point`); a
pointer or a call that no longer leads into the exe would switch their features off. `weapon -> shooter` (+0xB8) is taken
from the readiness gate the aim status hook already uses. Only a shooter whose vftable is eBulletShooter's is read (the
carnifex's `pattern mgun` claws and the hormagaunt's `sword pattern` = `pattern bullet` claws both are).
The aim bone's heading is the X row of the bone's world matrix, 9 doubles before the position the engine's own position
function returns (`find_aim_pos`); a row that is not a unit vector is reported as `aim bone not readable`.

Checked (Dec 12 2026): Windows-target compile of every unit without warnings, the chase object imports nothing new. The real
`find_shots`, cut out of the source, on the game, editor and server exes of 1.069: found in all three (weapon -> shooter
+0xB8, shots +0x10) and refused in five spoiled cases (no status hook, key off, the post-fire call redirected, a second match
in the gate, the increment gone). The trace functions cut out of the real source: 97 host checks (gcc with ASan + UBSan, and
clang), 40 deliberate breakages each caught. g2 against g3: 400,000 pseudo-random calls through the real aim status hook and
fire line hook of both trees with scripted engine answers, the trace running in g3 (47,055 swings, 34,127 waits): every
return value, every counter and every line of the hook itself identical. No engine function is called and no line written
while the module's lock is held (counted in the tests).
Not done: not built with zig, not linked, not run in game or editor, no multiplayer run. The trace only reads; a build with
it and one without it must still not be mixed in multiplayer (every peer needs the same payload).

0.1.34-g4 (Dec 13 2026, Gustavo on the g3 trace: "i think i understand why sometimes fauna melee doesn't directly face their
target is because it's facing their volumes that happen to be within the aim range"). He is right, and his log of g3 says by
how much (editor, fauna against fauna, weapons of 5 m range; 61 swings counted, 48 written as lines):

- the 23 swings the ENGINE's own aim status let go began 0 to 11 degrees off the target's origin (median 0);
- the 25 swings THIS MODULE answered ("forced for a hull") began 0 to 100 degrees off it: median 37, 18 over 20 degrees, 13
  over 30, 5 over 45, one at 100. Every one of them on the engine's status 7.

Status 7 is the engine saying the target is outside what the weapon's aim bone can reach and the place may rotate; the vehicle
brain answers it with an `Order::eRotate` at the weapon's target (see g2). The front rule of g2 asks for a PART of the target
inside a wide area ahead of the unit (60 degrees). A big target standing beside the unit has a part in there, the status is
answered 3, the weapon fires where the unit stands and the brain never orders the turn: one unit swung eight times in a row
37 degrees off its target and did not turn once. Where the front rule did leave a unit to the engine it was turned at once:
17 waits in that log, none of a second (one hormagaunt with its target behind it turned some 70 degrees in 0.7 s).

One new `[meleechase]` key, chase module only (`chase\mc\melee.c`: `ast_wrap`, `ast_summary`; `main.c`):

- `hull_melee_turn_first_deg=20` - while the engine's status is 7 the status is answered for a hull target only when the unit
  already faces the target itself: the target's origin within this angle of the unit's heading (the heading the front rule
  reads, the facing the swing lines print). Else the 7 stands and the engine turns the unit. `0` = off, as g3.
  Not touched: statuses 5 / 6 (no turn is coming, answered as before), infantry targets (`swing_infantry_min_facing`), a
  target whose origin lies on the unit, a unit whose heading cannot be read while the front rule is off. Nothing is stored
  between calls; the rule reads the two positions and the heading of that call.

Log: `hull melee fire: turn first ON (hull_melee_turn_first_deg 20: ...)` at start; `melee unit U: weapon W in reach of the
hull ... and a part of it in front, but the unit does not face the target itself (facing its origin F; ...) - aim status 7
kept, the engine turns the unit first` (first 30); the hook's summary line ends with `| not answered: the engine turns the unit
to its target first N (0.1.34-g4)`. Each such call is also a wait of the swing trace, so a unit the engine does NOT turn
shows up as a `melee wait: ... stood N ms` line of a second or more.

What it does not do, and what the same log shows besides: in 7 of the 47 swing lines with a later sample the unit turned 52 to
166 degrees or walked 5.5 m while the mod's melee animation tag was still on - mostly one carnifex under AI taking a new target in
mid-swing. The hit comes from the animation event in front of the model, so such a swing lands somewhere else. That is the
unit's chassis being free during the animation, not the aim status; nothing here changes it.

Limits. The angle is measured to the target's ORIGIN, the point the engine's own turn ended at in his log (its own swings: 0
to 11 degrees off). Against a target much longer than the weapon's reach the unit therefore turns to the middle of the target
before it swings. A unit the engine cannot turn (a place without `{Rotate}` never gets status 7 and is not concerned; a
chassis that cannot be operated is) swings at such a target only inside this angle, where g2 let it swing inside the front
area. A simulation change: every multiplayer peer needs the same payload.

Checked (Dec 13 2026): Windows-target compile of every unit without warnings, the chase object imports nothing new; of the 82
functions of `melee.c` only `ast_wrap` and `ast_summary` differ from g3. g3 against g4 through the REAL aim status and fire
line hooks of both trees, 400,000 pseudo-random calls with scripted engine answers and the trace running (gcc with ASan +
UBSan, and clang -O2): with the key at 0 every return value, fire line answer, counter and line of the hook is g3's; at 5,
20, 45 and 90 degrees g4 differs from g3 exactly where the rule says - the 7 handed back and the fire line left alone in
each call where g3 had answered a 7 with a 3 for a hull target with the origin outside the angle (24,799 calls at 20
degrees), the same answer everywhere else (15,543 such calls inside the angle, 53,271 other forced answers) - and the
counters add up. 18 deliberate breakages of the rule, each caught. The trace's own tests (97 checks) and the `find_shots`
finder on the three exes are unchanged and pass; their functions are byte-identical to g3's.
Not done: not built with zig, not linked, not run in game or editor, no multiplayer run.

0.1.41-g5 (Dec 18 2026, Gustavo: "the fauna melee units in user_control do not chase targets even when in free move
mode"; he tested melee-only fauna, and wants them to go after any target they have). Player charge only (`chase\mc\melee.c`
`pc_eligible`, `pc_diag`, the gate in `vs_tick`; `chase\mc\main.c`; three `[meleechase]` keys):
- `player_charge_max_m` (0 = any target the unit has; 0.1.40 / 0.1.41: 50 m fixed, `PC_MAX` removed).
- `player_charge_melee_only=1`: a unit with prio 0 that has no ranged weapon (the chase module's `meleeUnit`) charges too;
  0.1.40 / 0.1.41 needed prio 2 (`ai_prioritize_melee` prop or tag), so genestealers / hormagaunts without it never charged.
- `player_charge_diag=300`: a `player charge refused:` line (own budget, one per unit per 3 s) for a player's melee unit with a
  target out of reach and no charge: hold position, its own order runs, an AI order runs (with the order's vtable), too far,
  on its hull ring. The adiag lines (300 per process) were all used up by AI units before any player unit showed.
Engine facts used (game 1.069): brain +0x398 bits 12-13 = move mode, setter exe+0x91B980 (0 free move, 1 hold position -
the engine's `HoldPosition()` and the panel's `icon_free_move` agree, 2 = keep to the area around the current position); a
unit handed to a player is put on hold (exe+0x435CE9). +0x39C bit 0x1000 = user-order mode: front order = user queue (+0x40,
count +0x88) when set, AI slot +0xF0 otherwise (exe+0x91DF00); SetAIOrder (eVehicleBrain vt +0x68, exe+0x91DB30) clears it, so
the charge does take over from an idle player queue. The vanilla approach is AI-only (exe+0x804450, control bits == 0).
For prio 1 / 2 units the gate gives 0.1.41's answer (200,000 random brain states); melee-only units are the only change, plus
the distance. A simulation change: every multiplayer peer needs the same payload.
Checked (Dec 18 2026): the chase unit compiles for Windows (zig's mingw headers, -Wall -Wextra) without warnings, same
imports and globals as g4. Not done: not built with zig, not linked, not run in game or editor, no multiplayer run.

0.1.41-g6 (Dec 18 2026, code review of the Dec 17 game log: 311 charge orders refused by AddOrder in one evening, 278 of
them for 10 units that never took an order again). Stance part only (`stance\stance.c` `order_poll`, `want_poll`,
`charge_flush`; new `stance\vit_state.h`; no ini key):
- **A dead unit leaves the order poll list.** A dead soldier's entity stays in the scene (the body) and the engine does not
  clear the weak refs to it, so the poll treated it as a live unit: it was polled every round and each fight / take-item
  order was refused by AddOrder, and it stayed the "nearest hostile" of every live unit within `[AutoDraw] Distance` of the
  body - guns held off, the blade kept instead of going back to the gun (`enemy_within`), melee orders on a dead man. In the
  log: two units 103 units apart "fought" each other for 90 s after both had stopped taking orders, and four live units
  were sent at one of them up to 73 s later.
- The test is the engine's own. `Actor::AddOrder` opens with `vit = [[unit+0x578]+0x18]; if (vit && (byte [vit+0x174] & 3))`
  -> the order is destroyed and none is returned (no line in game.log). Bit 0 is what `{if dead}` reads (game exe+0x76B640).
  `vs_find` reads the three offsets and the mask from AddOrder's entry at install (the address the stance part already
  has); `vs_state(unit)` returns the masked byte. If the code is not that shape the log says so and nothing changes.
- `order_poll`: a listed unit whose state has the dead bit is taken off the list (`poll: ... is dead: taken off the poll
  list`, 12 lines per mission). A unit in the other state AddOrder refuses (bit 1 - knocked down, as far as the engine code
  was read; not checked in game) gets no order that round and stays listed, and an enemy for the others.
- `charge_flush` / `want_poll`: a queued order is dropped when its unit takes no orders, or its enemy died, since it was
  queued (it went to the "dropped" count before only after AddOrder had refused it).
- Not changed: the pick hook (the engine does not pick against the dead), every other table, the chase and pen parts. In an
  `MS_TEST` build the finder does not run, `vs_state` answers 0 and every test sees the 0.1.41-g5 behaviour.
A simulation change: every multiplayer peer needs the same payload.
Checked (Dec 18 2026): every unit compiles for Windows (clang, mingw-w64 headers, the build.bat flags plus -Wall -Wextra on
stance.c: the same two unused-variable warnings as g5); the `MS_TEST` build of stance.c gives the same four warnings as g5.
`tools\vit_state_test.c` (gcc, ASan + UBSan): 27 checks - the finder on the 1.069 entry bytes, with other registers and on
twelve inputs it must refuse; `vs_state` on fake units; and the three 1.069 exes, where AddOrder is found through the engine's
"Attempt add order ..." message: game exe+0x8047C0, editor exe+0x67E750, server exe+0x617FE0, each +0x578 / +0x18 / +0x174,
mask 3. Not done: not built with zig, not linked, `tools\build.py test` not run (Windows only), not run in game or editor,
no multiplayer run.

0.1.41-g7 (Dec 19 2026, Gustavo's editor run of g6: Tyranid warriors against fauna drew the melee weapon and went straight
back to the gun). Stance part only (`stance\stance.c`, the infantry / fauna scan; no ini key):
- **An enemy fauna in range now counts as "an enemy in fight range" for the gun-back rule.** 0.1.32 made fauna count as
  infantry for the draw and the charge, but the order poll that decides "keep the blade or take the gun back" lists humans
  only. With a fauna in front of him a unit got its attack order and, in the same tick, `ranged: ... nobody in fight range:
  take-item order for "<gun>"`. In the log: one unit re-drew 6 times in 7 s and its front order changed 5 times in 2.4 s; 17
  of 41 gun-back orders came within 3 s of an attack order on a fauna (40 such cases in the Dec 17 log of g4, so not new).
- The scan that sees the fauna at every weapon pick now stamps the unit's fight-range time while the fauna is inside
  `Distance + [FaunaMelee] DrawExtra` (times `LeaveFactor` once the blade is in hand, as for infantry) and the unit's melee
  ammo was offered recently. `ranged_back` already holds off while that stamp is younger than `[AutoDraw] HoldMs`.
- Not changed: the order poll itself, the charge, human-against-human behaviour. A simulation change: same payload on every
  peer.
Checked (Dec 19 2026): every unit compiles for Windows (clang, mingw-w64 headers, build.bat flags; stance.c with -Wall
-Wextra: the same two warnings; `MS_TEST` build: the same four). Not built with zig, not run in game, `tools\build.py test`
not run.

0.1.41-g8 (Dec 19 2026, Gustavo: cultists "kinda engaged, then when they faced space marines they stopped"; his rule: a
unit holding a melee weapon attacks with the weapon, never with the blow). Stance part (`stance\stance.c`), new ini key
`[Charge] WeaponAttack=1`:
- In the g6 editor log about 18 cultists got an eFight order on one marine within five seconds (14 on a second marine), all
  accepted, and then stood around him. eFight is the engine's hand fight (the blow).
- With `WeaponAttack=1` the close order of a unit that **holds its melee weapon** is the attack order (eAttack) on an enemy
  human too, as it already was against vehicles and fauna: the unit strikes with the weapon. A unit without one in hand
  still gets eFight. Enemies may still use eFight on it. `fight_running` also counts that attack order as the running fight.
- `MS_TEST` builds default to 0, so the offline tests see the g7 orders.
Not verified: that the engine limits eFight to one attacker per target (read from the log, not from the engine code); how an
attack order with a melee weapon behaves against humans in game (approach, re-ordering). A simulation change: same payload
on every peer. Checked: compiles for Windows (clang, mingw-w64 headers; same warnings as g7). Not built with zig, not run.
