"""Build / check src\\gem_melee.ini (gem_melee spec section 5.1, WP4).

usage:
  python tools\\make_ini.py            write src\\gem_melee.ini (CRLF, ASCII)
  python tools\\make_ini.py --check    verify the written file, print "INI OK (n keys)" or the problems (exit 1)

The ini = a header + [Core] + [Link], then the three dlls' own inis, unchanged apart from the values of section 5.1, the keys of table ADDED
(keys gem_melee adds to a module section) and added note lines that start with "; gem_melee": inputs\\meleestance_0.7.42\\src\\gem_meleestance.ini (every section and comment),
inputs\\meleechase_0.5.4\\gem_meleechase.ini, inputs\\penfilter_0.1.1\\gem_penfilter.ini. The inputs are only read.

--check reads the file with GetPrivateProfile rules (first section / first key wins, names case-insensitive, value = the rest
of the line after '=' trimmed, one pair of surrounding quotes removed) and, on Windows, again through the real
kernel32 GetPrivateProfileStringA, and verifies:
  (a) every key of the 5.1 table has exactly its value;
  (b) every key the three snapshots' code reads is present (80 stance + 28 chase + 19 pen; pen's two warn-only keys
      HookApproach / BlockStreak are not in the 19: HookApproach is in the table, BlockStreak must stay absent or -1);
  (c) no section name and no key inside a section appears twice;
  (d) CRLF line ends only, ASCII only, no BOM, ends with CRLF;
  (e) every literal core_ini_int / core_ini_str / chase_key key in gem_melee's own code (src\\core, src\\link) is present;
  (f) the file is what this script writes now (rerun it after editing the script);
  (g) no key outside the 5.1 table (a misspelt key would silently fall back to the code default).
"""
import os
import re
import sys

GM = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INP = os.path.join(GM, "inputs")
SRC_STANCE_INI = os.path.join(INP, "meleestance_0.7.42", "src", "gem_meleestance.ini")
SRC_CHASE_INI = os.path.join(INP, "meleechase_0.5.4", "gem_meleechase.ini")
SRC_PEN_INI = os.path.join(INP, "penfilter_0.1.1", "gem_penfilter.ini")
CODE_STANCE = os.path.join(INP, "meleestance_0.7.42", "src", "gem_meleestance.c")
CODE_CHASE = os.path.join(INP, "meleechase_0.5.4", "src", "mc", "main.c")
CODE_PEN = os.path.join(INP, "penfilter_0.1.1", "gem_penfilter.c")
OUT = os.path.join(GM, "src", "gem_melee.ini")

AIM_GUNS = "+gun,+gun1,+gun2,+gun3,+gun4,+gun5,+gun6,+gun7"    # gem_melee 0.1.9: +tag = offered by the dll though no_target
AIM_PRIORITY = ("body,cabin,bodyback;turret,mantlet;aux_turret1,aux_turret2,aux_turret3,aux_turret4,aux_turret5,aux_turret6,"
                "aux_turret7,aux_turret8,aux_turret9;arm_left,arm_right,gun_left,gun_right,hkm_left,hkm_right;leg_left,leg_right,"
                "frontleftleg,frontrightleg,midleftleg,midrightleg,backleftleg,backrightleg;" + AIM_GUNS + ";mover,track,trackleft,trackright,wheel")
AIM_PRIORITY_011 = AIM_PRIORITY.replace(AIM_GUNS + ";", "")      # the value of the 0.1.1 module ini

# spec 5.1: final values (values Alex runs today win; 0.7.42's new key keeps its 0.7.42 default; orchestrator decisions
# Q1 AutoMeleeTag=melee_infantry,melee_auto (Alex, Nov 21 2026), Q2 ProbeAnyRange=0 and CooldownMs=2000). Order inside a section = the file's order.
FINAL = {
    "Core": [("Log", "1"), ("CrashLog", "1"), ("NewBattleBackMs", "1000"), ("PatchSuspendThreads", "1"), ("LateGuardSeconds", "60")],
    "Link": [("Flip", "1"), ("FlipChanges", "5"), ("FlipWindowMs", "3000"), ("FlipLines", "20"), ("Trace", "0"),
             ("TraceTag", "ai_trace"), ("TraceLines", "2000"), ("CeasefireVeto", "1"), ("CostLine", "0")],
    "Jump": [("Enabled", "1"), ("UnitTag", "jetpack_unit"), ("CooldownTag", "tp_cooldown"), ("PlayerUnits", "0"), ("Infantry", "1"),
             ("Vehicles", "1"), ("MinDistance", "440"), ("MaxDistance", "900"), ("StandOffInfantry", "50"), ("StandOffVehicle", "140"),
             ("LeadSeconds", "2.9"), ("VehicleSkipTags", "air_vehicle,chassis_halt"), ("VehicleSkipProps", "superheavy"),
             ("IgnoreTargetTags", "no_target,forcefield"), ("MaxPerTarget", "5"), ("TargetWindowMs", "6000"), ("UnitRetryMs", "1000"),
             ("Follow", "1"), ("FollowDistance", "300"),
             ("LeapTag", "tyr_lictor_tx_00"), ("LeapMinDistance", "200"), ("LeapMaxDistance", "560"), ("LeapStandOff", "20"), ("LeapLeadSeconds", "1.75"),   # gem_melee 0.1.48-g1
             ("Log", "1")],          # gem_melee 0.1.31
    "FaunaMelee": [("Enabled", "1"), ("Prop", "fauna_main"), ("DrawExtra", "0")],   # gem_melee 0.1.32; 60 -> 0 Dec 29 2026 (Alex: blades out too early)
    "Stare": [("Enabled", "1"), ("StareMs", "1000"), ("StepUnits", "32"), ("MaxSteps", "4"), ("RestMs", "4000"),
              ("BusyTags", "sc_request_tag_fight_attack"), ("Vehicles", "1"), ("VehicleStareMs", "1500"), ("ClearUnits", "14")],   # gem_melee 0.1.49
    "CloseSwitch": [("Enabled", "1"), ("Distance", "100"), ("KeepMs", "4000")],   # gem_melee 0.1.50
    "MeleeStance": [("Enabled", "1"), ("Log", "1"), ("SkipLinked", "1"), ("DrawFromBelt", "1"), ("SkipDirectControl", "1"),
                    ("SkipTags", "tp_jetpack,hidden,melee_disabled,disable_melee,valkyrie,sensor_off,tp_leap"),
                    ("IgnoreTargetTags", "hidden,melee_disabled,valkyrie,sensor_off,air_vehicle"), ("DiagManual", "0"), ("HookTiming", "1"),
                    ("FastPass", "1"), ("ClientGate", "1"), ("Tag", "melee_stance"), ("AlwaysTag", "melee_always"),
                    ("AutoMeleeTag", "melee_infantry,melee_auto"), ("AutoMeleeAI", "1"),
                    ("MeleeAmmoTags", "melee_light,melee_heavy,medium_inf_melee_target,medium_veh_melee_target,heavy_veh_melee_target"),
                    ("DrawOnToggle", "1"), ("DrawCooldownMs", "3000"), ("DrawButton", "melee_toggle")],
    "Charge": [("Enabled", "1"), ("Tag", "has_melee_weapon"), ("MeleeInHand", "1"), ("WeaponAttack", "1"), ("NoBlow", "1"), ("PlayerUnits", "1"), ("CooldownMs", "2000"),
               ("RetargetMs", "1500"), ("RefreshMs", "400"), ("SwitchRatio", "0.6"), ("ProgressUnits", "10"), ("CloseDistance", "200"),
               ("RunMode", "2"), ("MoveRefreshUnits", "40"), ("MoveRefreshFraction", "0.4"), ("MoveRefreshMaxUnits", "200"), ("Lead", "1"), ("LeadSeconds", "3"),
               ("LeadKeep", "0.5"), ("LeadRunSpeed", "120"), ("LeadMaxFraction", "0.5"), ("Smooth", "1"), ("SmoothMs", "600"),
               ("SmoothFraction", "0.1"), ("ReplaceOwn", "1"), ("MaxDistance", "2000"),
               ("PlayerMaxDistance", "1000"), ("MinDistance", "60")],
    "Zerg": [("Enabled", "1"), ("Distance", "1600"), ("ReorderMs", "700"), ("Tag", "melee_infantry")],
    "MultiSelect": [("Enabled", "1")],
    "ShieldMelee": [("Enabled", "1"), ("SeeThroughTag", "forcefield"), ("BlowProbe", "0")],
    "Downed": [("Enabled", "1"), ("Tag", "start_personage")],
    "BlowReach": [("Enabled", "1"), ("Near", "45"), ("Medium", "45"), ("Far", "45")],
    "AutoDraw": [("Enabled", "1"), ("PlayerUnits", "1"), ("HoldMs", "2000"), ("Distance", "100"), ("Item", "melee"), ("Probe", "1"),
                 ("ProbeMs", "300"), ("ProbeCooldownMs", "4000"), ("NoMeleeMs", "20000"), ("ProbeAnyRange", "0"), ("KnownMs", "300000"),
                 ("OrderPoll", "1"), ("PollMs", "250"), ("BlindCheckMs", "8000"), ("Proximity", "1"), ("NeedSight", "1"), ("MaxHeight", "40"), ("EscalateMs", "1500"),
                 ("LeaveFactor", "1.5"), ("Tick", "1"), ("TickMs", "100"), ("FightOrder", "1"), ("FightCooldownMs", "1500"),
                 ("OrderPicks", "1")],
    "Vehicles": [("Enabled", "1"), ("InfantryMs", "500"), ("InfantryRange", "400"), ("CloseDistance", "400"), ("CloseAttackOrder", "1"),
                 ("VehicleMeleeTags", "melee_light,melee_heavy"), ("AdjacentMs", "1500"), ("ContactTag", "hull_contact"),
                 ("AdjacentMax", "120")],
    "ReloadCancel": [("Enabled", "1"),
                     ("KeepTags", "mgun,hmg_shell,stubber,lascannon,plasmacannon,sm_weapon_plasmacannon,sm_weapon_heavybolter,"
                                  "rocketlauncher,heavy_flamethrower,grenadelauncher,at_rifle,ogryn_weapon")],
    "meleechase": [("enabled", "1"), ("log", "1"), ("console", "0"), ("verbose", "1"), ("crash_log", "1"), ("log_chase", "1"),
                   ("melee_tag", "melee"), ("vehicle_melee_tag", "veh_melee"), ("vehicle_chase", "1"), ("repath_fraction", "0.25"),
                   ("repath_min_m", "1"), ("repath_max_m", "10"), ("repath_interval_ms", "500"), ("repath_interval_close_ms", "200"),
                   ("close_range_m", "10"), ("contact_factor", "0.5"), ("hull_goal", "1"), ("hull_goal_reach", "0.9"),
                   ("ring_step_m", "1"), ("ring_max_m", "25"), ("ring_slack_m", "1"), ("ring_still_m", "0.5"), ("ring_fail_ms", "1500"),
                   ("lead_seconds", "0.6"), ("lead_max_m", "6"),
                   ("lead_intercept", "1"),
                   ("lead_intercept_seconds", "3.0"),
                   ("lead_keep", "0.5"),
                   ("lead_max_fraction", "0.5"),
                   ("lead_intercept_max_m", "15"),
                   ("lead_own_speed_mps", "4.0"),
                   ("pursue_retreating", "1"), ("retreat_speed_mps", "0.3"),
                   ("chase_moving", "1"),
                   ("moving_speed_mps", "1.0"), ("chase_always", "1"), ("chase_run_mode", "2"),
                   ("hold_ranged_in_melee", "1"), ("hold_ranged_reach_factor", "1.0"), ("hull_melee", "1"), ("hull_melee_min_facing", "-2"),
                   ("aimer_reach", "1"),
                   ("infantry_hull_reach_m", "1.25"),
                   ("infantry_wide_prop", "mech_knight"),
                   ("infantry_wide_reach_m", "4.75"),
                   ("swing_infantry", "1"),
                   ("swing_infantry_min_facing", "0.8"),
                   ("hull_melee_front_deg", "60"),
                   ("hull_melee_turn_first_deg", "20"),
                   ("hull_melee_clear_fire_line", "0"),
                   ("swing_trace", "0"),
                   ("swing_trace_anim_tag", "melee_sync_anm_is_playing"),
                   ("player_charge_max_m", "0"), ("player_charge_melee_only", "1"), ("player_charge_diag", "300"),
                   ("player_charge_diag_hold", "20"), ("player_approach", "0"), ("player_approach_props", "fauna_main"),
                   ("player_approach_range_factor", "0.85"), ("player_hunt_no_follow", "1"),
                   ("chassis_halt", "1"), ("chassis_halt_tags", "chassis_halt"),
                   ("smooth_repath", "1"), ("weapon_priority", "1"),
                   ("prop_prioritize_melee", "ai_prioritize_melee"), ("prop_prioritize_ranged", "ai_prioritize_ranged")],
    "PenFilter": [("Enabled", "1"), ("Log", "1"), ("LogVerdicts", "400"), ("PierceTag", "pierce"), ("ExemptTags", "melee_light,melee_heavy,melee"),
                  ("HookRowFilter", "1"), ("HookAimCheck", "1"), ("HookAimPriority", "1"), ("HookExhaust", "1"), ("ExhaustStop", "1"),
                  ("HookApproach", "0"), ("AimPriority", AIM_PRIORITY), ("VerdictHoldMs", "8000"), ("HoldDistanceM", "15"),
                  ("CacheMs", "60000"), ("UnreachableMs", "3000"), ("PierceRule", "1"), ("PlayerUnits", "1"), ("SkipDirectControl", "1"),
                  ("Facing", "1"), ("MeleeForceAim", "1"), ("ShieldTag", "ion"), ("SkipVolumes", "ram,select"),
                  ("ShieldUpTags", "halo_up"), ("ShieldArcProps", "ion_ff"), ("ShieldArcUpTags", "ion_ff_up"),
                  ("ShieldArcs", "ion_front:-45:45, ion_left:45:135, ion_rear:135:225, ion_right:-135:-45"),
                  ("ShieldArcShape", "-10:164, 91:157, 182:130, 248:81, 274:0"), ("DiagArc", "0")],
}

# a value of a module ini that 5.1 changes: the reason, written as a note line above the key (an override without a reason
# here stops the build, so the table and the source inis cannot drift apart silently)
OVERRIDES = {
    ("autodraw", "probeanyrange"): ("1", "0"),
    ("meleestance", "automeleetag"): ("melee_infantry", "melee_infantry,melee_auto"),   # Alex, Nov 21 2026
    ("shieldmelee", "enabled"): ("0", "1"),   # Dec 21 2026 (gem_melee 0.1.45): shielded men could not melee
    ("autodraw", "playerunits"): ("0", "1"),   # Alex, Dec 25 2026: his own men defend themselves (gem_melee 0.1.54)
    ("autodraw", "holdms"): ("3000", "2000"),   # Alex, Nov 30 2026: "can we change it from 3s to 2s" (gem_melee 0.1.25)
    ("penfilter", "aimpriority"): (AIM_PRIORITY_011, AIM_PRIORITY),                    # Alex, Nov 22 2026: guns before tracks
    ("meleestance", "ignoretargettags"): ("hidden,melee_disabled,valkyrie,sensor_off", "hidden,melee_disabled,valkyrie,sensor_off,air_vehicle"),   # Alex, Nov 30 2026: aircraft are no melee targets (gem_melee 0.1.23)
    ("meleestance", "skiptags"): ("tp_jetpack,hidden,melee_disabled,disable_melee,valkyrie,sensor_off", "tp_jetpack,hidden,melee_disabled,disable_melee,valkyrie,sensor_off,tp_leap"),   # Gustavo, Dec 26 2026: a Lictor in a leap is left alone like a jump (gem_melee 0.1.48-g1)
}

# a key gem_melee adds to a module section (no snapshot ini has it): written right after the named key, under its note lines
ADDED = {
    ("autodraw", "proximity"): [("NeedSight", [
        "0.1.57: only for an enemy one of the two can see right now (no knives through a wall), 1 / 0",
    ]), ("MaxHeight", [
        "... and not on another floor: more than this many units higher or lower (20 = 1 m) and steeper than about 30 degrees; 0 = off",
    ])],
    ("shieldmelee", "seethroughtag"): [("BlowProbe", [
        "gem_melee 0.1.47 (Dec 21 2026, diagnostic): 1 = log why the engine blow picker finds no blow after the ray passed",
        "(\"blow pick:\" lines, \"hb probe:\" counts: Melee tags, hand_right item tags, angle, reach). Needs Enabled=1. 0 = off (0.1.48: off again, shield wearers swing).",
    ])],
    ("meleestance", "automeleetag"): [("AutoMeleeAI", [
        "gem_melee 0.1.25 (Alex, Nov 30 2026: \"do it for all units\"): 1 = the rule above holds for a human player's units only (brain",
        "control = user, the {if user_control} test); every AI-controlled human may melee: the fight-range auto-draw ([AutoDraw], 5 m)",
        "puts its melee weapon in hand and a melee weapon in hand lets it charge ([Charge]). [Zerg] (the 80 m charge) still needs its",
        "own Tag. 0 = every unit needs a stance or an AutoMeleeTag tag (0.1.24). The code default is 0: keep this key.",
    ])],
    ("charge", "meleeinhand"): [("WeaponAttack", [
        "0.1.41-g8: 1 = a unit that holds its melee weapon gets the attack order on an enemy human (it strikes with the",
        "weapon, as against vehicles and fauna), 0 = eFight, the engine's hand fight (the blow; one pair at a time)",
    ]), ("NoBlow", [
        "gem_melee 0.1.50 (Alex, Dec 25 2026): 1 = the dll never gives the hand fight order (eFight); a unit whose melee weapon does not",
        "come out in time gets the attack order. 0 = eFight for him, as before.",
    ])],
    ("charge", "moverefreshfraction"): [("MoveRefreshMaxUnits", [
        "gem_melee 0.1.1 (port edit S23; Alex, Nov 21 2026: a stance marine sent in from far kept running to where the enemy had been):",
        "... and never more than this many units (0 = no upper limit, the 0.7.42 rule). With the share alone a run ordered 53 m out",
        "was first re-aimed 5.4 s later, the enemy 15 m from the ordered spot (his log). 200 = after 10 m at any range beyond 25 m;",
        "inside 25 m nothing changes (0.4 x 500 = 200), so no run is re-aimed more often than the 0.7.13 rule already does there.",
    ]), ("Lead", [
        "gem_melee 0.1.2 (port edit S24; Alex, Nov 21 2026: \"Yes, build it\"): intercept lead. 1 = the far charge run at enemy infantry goes",
        "to where the enemy will be: its position + its velocity x the time a runner needs to meet it. The velocity comes from the",
        "enemy's position every 250 ms (taken whenever a unit's scan looks at it), averaged with the sample before; an enemy that stands,",
        "jumps or was not looked at for 1.5 s has none and the run goes to its position, as before. A stall re-order runs straight at",
        "the enemy and keeps that unit unled for 15 s. Vehicles are never led. 0 = off (0.1.1). How often the goal follows: Smooth below.",
    ]), ("LeadSeconds", [
        "gem_melee 0.1.2: ... never further ahead than this many seconds of the enemy's movement (also the lead when a runner at",
        "LeadRunSpeed cannot catch it). 0 = no lead.",
    ]), ("LeadKeep", [
        "gem_melee 0.1.2: ... and never more than this x the time the enemy has kept its heading (a stop or a turn of more than 45 degrees",
        "starts it over): 0.5 = an enemy 2 s on its course is led by 1 s, one that dashes and stops by next to nothing. 0 = no such limit.",
        "Model tools\\lead_sim.py (re-aim cost 0.2-0.6 s, runner 100-135 units/s): against enemies that keep walking or running the",
        "charge closes 10-50 % sooner with a quarter to a third of the re-aims; against ones that dash and stop or only shuffle it is",
        "as 0.1.1. With 0 the first group gains a little more and dash-and-stop is up to 5 % slower. A model, not a game test.",
    ]), ("LeadRunSpeed", [
        "gem_melee 0.1.2: the charging unit's run speed for the meeting time, world units per second (20 = 1 m; marines ran 118-135 in",
        "the logs). 20..1000.",
    ]), ("LeadMaxFraction", [
        "gem_melee 0.1.2: the run goal is never further from the enemy than this share of the distance to it (0..1).",
    ]), ("Smooth", [
        "gem_melee 0.1.3 (port edit S25; Alex, Nov 21 2026 on 0.1.2: \"he only updates his pos once he gets to the original location\"):",
        "1 = a running charge run gets its new goal inside its own order instead of a new order. That is the engine's squad-follow way:",
        "the unit's front eMoveTask takes over the goal of a carrier order and re-plans its path while the unit keeps moving, so there is",
        "no stop and the goal can follow the aim point closely. Used when the unit's front order is a run order the dll gave and it is",
        "moving; otherwise, and for 10 s after an order refused it, a new order as before. The engine methods are checked once per",
        "session (log \"in-place re-aim ON\" or \"OFF\"). 0.1.4: it runs from a weapon-pick scan, inside the engine's quant (from the",
        "dll's tick the engine's path planner asserted: a hitch per re-aim in the editor). 0 = always a new order.",
    ]), ("SmoothMs", [
        "gem_melee 0.1.3: an in-place re-aim at the earliest this many ms after the unit's last order or re-aim (100 or more).",
    ]), ("SmoothFraction", [
        "gem_melee 0.1.3: ... when the aim point (the enemy, or the lead point) is further from the run's goal than this share of the",
        "distance to the enemy, at least MoveRefreshUnits. A NEW order (in place not possible) keeps the limits above (40 units / 40 % /",
        "MoveRefreshMaxUnits) and is given when the enemy leaves the course the run was aimed with or the run's lead time is used up.",
    ]), ("ReplaceOwn", [
        "gem_melee 0.1.8 (Alex, Nov 22 2026 on 0.1.7: \"1.6 was way better, we just need to fix those dangling orders\"): the engine's",
        "AddOrder flag 1, which every order of this dll used, APPENDS the order to the unit's queue; orders piled up there (his log:",
        "33 on one unit) and ran later, one outdated goal after the other. 1 = a new charge order takes the place (flags 5, what a",
        "normal click passes) of the dll's own run order in front, inside the engine's quant; behind any other order (the dll's own",
        "fight order, an order of the player, the bot or the engine) it is appended, but only one order of the dll's waits there,",
        "never more. Switching the stance off cancels the unit's queue while an order of the dll's is in it, then the gun comes",
        "back. 0 = always appended (0.1.5).",
    ])],
    ("meleechase", "hold_ranged_reach_factor"): [("hull_melee", [
        "gem_melee 0.1.21: 1 = the hull melee hooks of 0.1.14-0.1.19 are installed (a melee weapon of a walker / fauna unit with a",
        "part of a wide target in reach is selected, counts as in range, reports its aim as settled and passes the shot's range",
        "test). 0 = none of them goes in: such a unit swings only where the engine's own tests against the target's centre pass.",
        "They install only together with hold_ranged_in_melee=1 (as before).",
    ]), ("hull_melee_min_facing", [
        "gem_melee 0.1.21: the aim status of such a weapon is answered 'settled' only when the nearest part of the target lies no",
        "further off the unit's heading than this (cosine of the angle: 1 = dead ahead, 0 = 90 degrees to the side, -1 = straight",
        "behind). -2 = no test (0.1.20: in the Nov 24 2026 game 6 of 30 logged swings went at a part behind the unit). The log's",
        "`hull melee fire:` line counts the swings answered with the part behind the unit, and the ones this key refused.",
    ]), ("aimer_reach", [
        "gem_melee 0.1.34-g1 (Gustavo, Dec 11 2026: melee units \"do not engage a few units due to limited range ... because units using",
        "melee weapons try to target their target pivot node, so even if volumes they can target are in range they still don't\"; \"the",
        "volume distance i'm talking is the distance of the aimer range of the weapon towards the nearest volume of its target\"):",
        "1 = every melee reach test of a walker / fauna unit measures from the weapon's AIMER (the engine's own aimer position, the",
        "    point its shot range test measures from) to the OUTLINE of the target's nearest volume: box, polyhedron, sphere and",
        "    cylinder volumes (0.1.10 measured from the unit's origin to the nearest volume CENTRE and knew box / polyhedron only, so",
        "    a target built from cylinders or spheres - carnifex, hormagaunt - had no hull at all). Parts tagged no_target and the",
        "    [PenFilter] SkipVolumes parts (ram, select) do not count. A weapon without an aimer bone measures from the unit's origin.",
        "0 = the unit's origin to the nearest box / polyhedron centre, as 0.1.34.",
    ]), ("infantry_hull_reach_m", [
        "gem_melee 0.1.49 (Alex, Dec 22 2026): infantry this close to a vehicle's hull (metres) has it in melee range; the engine measures to",
        "the vehicle's centre. Needs hull_melee=1. 0 = off. Simulation: every multiplayer peer needs the same value.",
    ]), ("infantry_wide_prop", [
        "gem_melee 0.1.49 (Alex, Dec 22 2026): a walker with this def prop keeps infantry outside a no-walk circle wider than its legs (Knight:",
        "radius 80 units = 4 m): infantry this close to its CENTRE (metres) has it in melee range. Empty prop or 0 = off. Same value on every peer.",
    ]), ("infantry_wide_reach_m", []), ("swing_infantry", [
        "gem_melee 0.1.34-g1 (Gustavo: \"try to melee immediately when in range\"): 1 = against an INFANTRY target the aim status of a",
        "melee weapon is answered 'settled' too, when the target is inside the weapon's range (aimer to the target's origin), the",
        "weapon is ready and the target lies in front of the unit: it swings without waiting for the engine's aim to settle. The",
        "fire line and the shot's range test against infantry stay the engine's. Needs hull_melee=1. 0 = infantry targets as 0.1.34.",
    ]), ("swing_infantry_min_facing", [
        "gem_melee 0.1.34-g1: 'in front' for swing_infantry = cosine between the unit's heading and the target at least this",
        "(1 = dead ahead, 0.8 = within about 37 degrees, 0.5 = within 60, 0 = the front half; -2 = no test).",
    ]), ("hull_melee_front_deg", [
        "gem_melee 0.1.34-g2 (Gustavo on g1: units \"do not check if they are facing it or have sight towards targets, resulting in",
        "units attacking melee with their backs facing the target\"): the aim status of a melee weapon in reach of a vehicle-class",
        "target (walker, fauna, vehicle) is answered 'settled' only when a part of the target lies in FRONT of the unit: within this",
        "angle either side of the unit's heading and in reach (the full reach straight ahead, less towards the sides, none behind).",
        "A target beside or behind the unit is left to the engine, which has to turn the unit first. 10..90 degrees.",
        "0 = no test, any heading (0.1.34 and g1).",
    ]), ("hull_melee_turn_first_deg", [
        "gem_melee 0.1.34-g4 (Gustavo on the g3 trace: \"sometimes fauna melee doesn't directly face their target ... it's facing their",
        "volumes that happen to be within the aim range\"): while the ENGINE's aim status for the weapon is 7 - the status on which it",
        "turns the unit to its target - the status is answered only when the unit already faces the TARGET ITSELF: the target's origin",
        "within this angle either side of the unit's heading. A part of the target inside the front area above is then not enough;",
        "the engine turns the unit first, then its own aim lets the weapon fire or this answer is given. Other statuses and infantry",
        "targets are as before. 5..90 degrees; a smaller angle = the unit faces its target more squarely before it swings.",
        "0 = off: any part of the target in front is enough (g2 / g3). Simulation: every multiplayer peer needs the same value.",
    ]), ("hull_melee_clear_fire_line", [
        "gem_melee 0.1.34-g2: 0 = a fire line the engine reports blocked stays blocked (no swing through what stands in the way).",
        "1 = it is answered clear for such a weapon, as 0.1.17-0.1.34 did.",
    ]), ("swing_trace", [
        "gem_melee 0.1.34-g3 (Gustavo on g2: \"that melee bug is still here where fauna tries to melee with their backs facing their",
        "targets\"): LOG ONLY, nothing is decided differently. 1 = every shot of a melee weapon of a vehicle-brain unit (fauna, walker)",
        "is written to gem_melee's log as a 'melee swing:' line: how the unit faced its target at the shot, what had answered the",
        "weapon's aim status (the engine or swing_infantry / the hull rule), and the same unit 0.5 / 1.0 / 1.5 s later - facing the",
        "place the target stood at, facing the target itself, degrees turned, metres moved. A 'melee wait:' line for a unit that",
        "stood a second or more with a target in reach but not in front, and a 'melee swings:' line with the counts every 30 s.",
        "At most 40 + 80 swing lines and 60 wait lines per mission. A shot is read from the weapon's own shot counter: nothing is",
        "hooked for it. Needs hull_melee=1. 0 = no trace (g2).",
    ]), ("swing_trace_anim_tag", [
        "gem_melee 0.1.34-g3: an entity tag the swing lines report as on / off at each of the three samples - the tag the mod's",
        "fauna scripts set when the melee animation starts. Read for the log only. Empty = not looked at.",
    ]), ("player_charge_max_m", [
        "gem_melee 0.1.41-g5 (Gustavo, Dec 18 2026: \"the fauna melee units in user_control do not chase targets even when in free",
        "move mode\"). The player charge (0.1.40): the engine's own approach is for AI units only, so a human player's melee unit",
        "that is not on hold position (free move or area mode) and runs no order of its own gets an approach order to its target",
        "from the dll. player_charge_max_m = farthest target it goes after, in metres; 0 = any target the unit has (its sight",
        "decides). 0.1.40 / 0.1.41 used 50, fixed.",
    ]), ("player_charge_melee_only", [
        "1 = a melee-only unit (no ranged weapon) charges even without the ai_prioritize_melee prop / tag (genestealers,",
        "hormagaunts). 0 = only melee-priority units, as 0.1.40 / 0.1.41. Units in ranged stance (melee_hold) never charge.",
    ]), ("player_charge_diag", [
        "lines per mission (0.1.59-g2; was per process) of 'player charge refused:' / 'player approach refused:' - a player's unit",
        "with a target out of reach that got no charge / approach, and why (its own order runs, an AI order runs, direct control,",
        "hold fire, its squad leader runs a player order, too far, ...), at most one per unit and reason per 3 s. 0 = no such lines.",
    ]), ("player_charge_diag_hold", [
        "gem_melee 0.1.59-g2: of those, the lines for 'hold position' per mission - the common case (a unit handed to a player is on",
        "hold); in every match of Dec 22-28 it used up the whole budget within 20 s and the free-move refusals were never seen.",
    ]), ("player_approach", [
        "gem_melee 0.1.59-g2 (Gustavo, Dec 28 2026: all fauna under user control stand still; ranged ones should \"freely move, if",
        "it switches to melee priority mode, then charge\"). 1 = a player's ranged-stance unit (ranged priority / melee_hold, or no",
        "priority and a ranged weapon) in free move with a target beyond its longest ranged weapon's range walks to weapon range of",
        "it, as the AI does (an approach order like the charge's; it stops at the stand-off, goes again when the target leaves the",
        "range). Hold position, direct control, hold fire, a running player order and the squad leader's running player order stop",
        "it, like the charge. 0 (default; Gustavo, Dec 28 2026: ranged fauna are not to move on their own) = 0.1.41-g5 behaviour, only",
        "melee-stance units move on their own.",
    ]), ("player_approach_props", [
        "def {props} words (comma list) that enable the player approach for a unit; empty = every vehicle-class unit (tanks too).",
    ]), ("player_approach_range_factor", [
        "the stand-off = the longest ranged weapon's range x this (0.1 .. 1.0).",
    ]), ("player_hunt_no_follow", [
        "gem_melee 0.1.59-g2: 1 = the engine's squad follow leaves a fauna squad member alone while it hunts (a player's unit in free",
        "move that is after a target or fights one): the vehicle follow handler's IsFollower call is redirected, so the member is not",
        "walked back to its formation slot every 0.3 s - that walk replaced the charge in the same AI order slot and pulled a member",
        "fighting in reach away from its target. It rejoins the formation 1.5 s after it last had a target; a player order, hold",
        "position or direct control hand it back at once. 0 = the follow is never touched.",
    ]), ("chassis_halt", [
        "gem_melee 0.1.28 (Alex, Dec 1 2026: \"vehicles doing melee actions that disable their chassis still slide forwards with",
        "inertia\"): 1 = a tracked-chassis walker (dreadnought, Knight, stalk tank) whose chassis is switched off ({chassis_work 0})",
        "while it carries one of chassis_halt_tags stops in that same tick: speed, turn rate, velocity and the engine's roll-on",
        "(up to ~2 s of drive after the switch-off, then a coast) are zeroed before the chassis' move step. Foot chassis (ogryns,",
        "Bullgryn, Bloodcrusher) are not touched. 0 = the hook is not installed (0.1.27 behaviour).",
    ]), ("chassis_halt_tags", [
        "gem_melee 0.1.28: entity tags (comma list, at most 8 words of at most 47 characters); a unit carrying one stops at once",
        "whenever its chassis is off. 0.1.29 (Alex, Dec 1 2026: \"disable the roll on for engine breaks, stuns and leg loss for",
        "walkers too\"): chassis_halt, which every dreadnought, Knight and stalk tank adds at spawn (mech_main.inc, the stalk tank",
        "blocks), so engine breaks, stuns, leg loss and swings all stop them dead. 0.1.28 listed the swing tags",
        "melee_sync_anm_is_playing,dread_stomp_busy,attacking. Needs weapon_priority=1 (the entity tag list is found with it).",
    ])],
    ("meleechase", "lead_max_m"): [("lead_intercept", [
        "gem_melee 0.1.34-g1 (Gustavo, Dec 11 2026: \"vanilla units will try to aim ahead of moving targets, can this same logic be",
        "applied ... units when chasing moving targets will try to path forward\"): 1 = the lead is the time the unit needs to MEET the",
        "target (from the distance, the target's velocity and the unit's own speed), the way [Charge] Lead works for infantry, not a",
        "fixed lead_seconds. 0 = lead_seconds / lead_max_m above, as 0.1.34.",
    ]), ("lead_intercept_seconds", [
        "gem_melee 0.1.34-g1: the meeting time is never longer than this (seconds); also used for a target the unit cannot catch.",
    ]), ("lead_keep", [
        "gem_melee 0.1.34-g1: nor longer than this x the time the target has kept its heading (a target that just turned is led",
        "little), but never under lead_seconds.",
    ]), ("lead_max_fraction", [
        "gem_melee 0.1.34-g1: the lead is at most this share of the distance to the target, and at most lead_intercept_max_m metres.",
    ]), ("lead_intercept_max_m", [
    ]), ("lead_own_speed_mps", [
        "gem_melee 0.1.34-g1: the unit's own speed is measured while it chases; until it moves, and never under, this (m/s).",
    ])],
    ("meleechase", "retreat_speed_mps"): [("chase_moving", [
        "gem_melee 0.1.34-g1 (Gustavo: \"try to melee immediately when in range\"): 1 = a target that moves at moving_speed_mps or more",
        "counts as getting away unless it comes towards the unit, so a unit beside a target that runs past keeps its approach (to the",
        "led point) and does not brake, lose the target and start again. Only a target that stands, or comes to the unit, stops it.",
        "0 = only a target backing off faster than retreat_speed_mps, as 0.1.34.",
    ]), ("moving_speed_mps", [
        "gem_melee 0.1.34-g1: m/s from which a target counts as moving (chase_moving, and the kept heading of lead_keep).",
    ])],
    ("meleechase", "contact_factor"): [("hull_goal", [
        "gem_melee 0.1.27 (Alex, Dec 1 2026: \"they themselves will walk into the range in which they can hit a vehicle and swing\"):",
        "1 = against a vehicle-class target (vehicle, walker, fauna; not aircraft) a melee unit walks to a ring round the target's",
        "centre and swings when it stands on it. The ring starts at reach x hull_goal_reach and grows by ring_step_m each time an",
        "approach to it ends with neither the unit nor the target moving (no path: the ring lay inside the target), so the unit",
        "ends up against the hull. No tank part is measured for the walk (0.1.26 stopped a dreadnought 10 m from a Leman Russ).",
        "Humans keep contact_factor. 0 = off (0.1.25 behaviour).",
    ]), ("hull_goal_reach", [
        "gem_melee 0.1.27: the first ring = this share of the unit's melee reach (its longest melee weapon's range).",
    ]), ("ring_step_m", [
        "gem_melee 0.1.27: metres the ring grows after an approach that found no path.",
    ]), ("ring_max_m", [
        "gem_melee 0.1.27: the ring never grows past this (metres round the target's centre).",
    ]), ("ring_slack_m", [
        "gem_melee 0.1.27: a unit this close to its ring (metres) stands on it: it holds and its melee weapons are in reach.",
    ]), ("ring_still_m", [
        "gem_melee 0.1.27: unit and target moved less than this (metres) since the last approach = that approach found no path.",
    ]), ("ring_fail_ms", [
        "gem_melee 0.1.27: only an approach that follows the last one within this many ms counts as a failed one.",
    ])],
    ("penfilter", "facing"): [("MeleeForceAim", [
        "gem_melee 0.1.12 (Alex, Nov 22 2026: dreadnoughts stood in front of a Baneblade and did not swing): the melee weapon of",
        "a vehicle-brain unit (walker, fauna) is a gun on a fixed foresight; against a vehicle the engine's aim solver can refuse",
        "every near part (elevation limit, no ballistic solution), and without an aim nothing fires. 1 = such a pick keeps its",
        "aim when the solver refuses it (the part is inside the picker's range check; a swing needs no firing solution).",
        "0 = the solver's answer stands. The [pen] M log line counts both."]),
        ("ShieldTag", [
        "gem_melee 0.1.24 (Alex, Nov 30 2026: the Avenger shot at Knights it cannot penetrate; \"i want units to shoot the ion",
        "shield even if they cant pen the knights\"): volume tag of shield panels (Knight ion shield `ion_s<seg>_<row>`). A panel",
        "is up while the target carries one of the tags it shares with other panels (the Knight script adds `ion_front` /",
        "`ion_right` / `ion_rear` / `ion_left` while that arc is on). Hook A: when no hull volume can be pierced but a panel is up,",
        "the ammo is allowed (B then judges each pick on the real trace: the panel hit first = pierce). Hook X: panels never",
        "count, so a pick whose tries all reached the hull ends in REJECT and stops the weapon. A held verdict is dropped as soon",
        "as the set of up panels changes (arc turned, shield collapsed or back). Needs the chase module's entity tag test.",
        "Empty = off."]),
        ("SkipVolumes", [
        "gem_melee 0.1.24: volume names or tags that are never armour (vehicle.ext makes `ram` and `select` clear boxes with no",
        "thickness). Until 0.1.23 hook A counted the `ram` box as a volume every round pierces, so A allowed every ammo against",
        "every vehicle and X never ended in REJECT. Empty = count them again (the 0.1.23 behaviour)."]),
        ("ShieldUpTags", [
        "gem_melee 0.1.35 (Alex, Dec 9 2026: \"units should shoot the shields to drain them for heavier weapons to deal big",
        "damage\"): target ENTITY tags meaning an all-round carried shield is up (GEM Forcefield: the Terminator Iron Halo sets",
        "`halo_up`; the aim trial sees through the shield since Forcefield 0.2). While the target carries one, hooks A and B let",
        "through every ammo that still has penetration at that range (the rounds hit the shield) and X never stops the weapon;",
        "beyond penetration range A rejects and B blocks as before. Once the shield is down the armour rules apply again at once",
        "(a held verdict drops). Arc shields: ShieldTag (panels on the target) and ShieldArcProps (an entity of its own). Empty = off."]),
        ("ShieldArcProps", [
        "gem_melee 0.1.36 (Alex, Dec 9 2026: \"Yes, build it\"): def props of a target whose ARC shield is an entity of its own (the",
        "ion_ff Knights (every Knight since Dec 11 2026): their ion arcs live on the placed shield `ff_knight`, which the aim trial sees",
        "through since Forcefield 0.2). Hook B then reads the shield: the line from the shooter's eye to the trace's hit point",
        "enters the shell (ShieldArcShape) inside an up arc (ShieldArcs, the target's own arc tags) = the rounds hit the shield:",
        "PIERCE whatever the hull is (inside penetration range). A shooter inside the shell, a line that enters a down arc or",
        "passes under the shell (it has no floor), no up ping (ShieldArcUpTags) or a stale frame = the hull is judged as before.",
        "Targets whose panels are their own",
        "volumes (the live Knights) never use it: the trace hits their up panels first. Needs the chase module's def prop and",
        "entity tag tests and the engine's volume refresh (found by pattern). Log `arc [...]` (first 60 per battle). Empty = off."]),
        ("ShieldArcUpTags", [
        "gem_melee 0.1.36: target tags meaning that own-entity arc shield's up ping is current (the Knight gets `ion_ff_up` from",
        "its shield's `aura_ion_ff_up` ping every 1 s; it lapses 2.5 s after the last one, an `aura_ion_ff_down` ping removes it at once;",
        "40k_vehicle_main.inc). Without one, hook A counts no panel (the armour rules apply) and B reads no arc: if the pings never",
        "arrive the target is judged as in 0.1.35. Empty = no ping needed."]),
        ("ShieldArcs", [
        "gem_melee 0.1.36: arc tag:from:to, bearings in degrees in the panel frame (the first ShieldTag panel's bone; 0 = +X,",
        "90 = +Y), from -> to counter-clockwise. Default = the Knight ion panels (segment centres s01 -30 ... s12 -60 in the .vol",
        "files: front s01-s03, left s04-s06, rear s07-s09, right s10-s12)."]),
        ("ShieldArcShape", [
        "gem_melee 0.1.36: the shell as height:radius pairs (game units in the panel frame, heights rising): a dome about the",
        "frame's Z axis, default the outer face of the Knight ion panels. Keep it convex (the radius shrinking faster as it",
        "rises): the entry point is bisected. Heights that do not rise = off."]),
        ("DiagArc", [
        "gem_melee 0.1.37 test switch (Dec 9 2026): 1 = for a target of ShieldArcProps, log each pick P opens (noAimCheck,",
        "candidates, filter state, arc sig, up ping), how the previous pick ended (solver calls) and every solver answer in such",
        "a pick (`Pdiag` / `Bdiag` lines, first 160 a battle). Changes nothing else. 0 = off (code default; off again Dec 11 2026 after the ion_ff tests)."])],
}

# note lines written right above a key of a module ini (its own comments stay as they are)
NOTES = {
    ("meleestance", "skiptags"): ["gem_melee 0.1.48-g1: tp_leap = the Lictor's leap (40k_lictor_leap.inc), same reason as tp_jetpack"],
    ("meleestance", "automeleetag"): [
        "gem_melee 0.1.0 (Alex, Nov 21 2026): melee_infantry = may melee + the AI [Zerg] charge (the 6 TG melee breeds); melee_auto =",
        "may melee only, no [Zerg] (the 12 assault marine breeds: um_assault*, um_vet_assault*, bra_assault*). The code default is",
        "melee_infantry alone, so a gem_melee.ini without this key drops melee_auto: keep this key."],
    ("meleestance", "log"): [
        "gem_melee: the stance lines go to gem_melee.log with the [stance] prefix ([Core] Log=0 stops every module's lines). Log=0 no",
        "longer cuts the link to GEM Teleport's gem_order_listen (it ran only with Log=1 before)."],
    ("charge", "cooldownms"): [
        "gem_melee: the code default is 4000, so keep this key (2000 = the value every payload runs)."],
    ("autodraw", "playerunits"): [
        "gem_melee 0.1.54 (Alex, Dec 25 2026: \"your own guys should pull out melee weapons to defend themselves\"): 1 again. A human",
        "player's man outside the melee stance draws at Distance against men (and fauna) only, and only while free to fire: on hold",
        "fire / return fire he is left alone. No blade against vehicles, no charge from further off; move orders run first."],
    ("autodraw", "probeanyrange"): [
        "gem_melee: 0 = the value every payload since Guga's 0.9.15 runs; the 0.7.42 source ini said 1 and the code default is 1,",
        "so keep this key."],
    ("autodraw", "tick"): [
        "gem_melee: the same quant hook gives GEM Teleport its per-quant tick (gem_quant_listen, jetpack aim rings); Tick=0 = no jetpack",
        "aim events at all once Teleport has registered (it then waits for quant ticks that never come)."],
    ("meleechase", "log"): [
        "gem_melee: the chase lines go to gem_melee.log with the [chase] prefix (no separate gem_meleechase.log, no truncation at start)."],
    ("meleechase", "console"): [
        "gem_melee: no longer read (no console window; the one log has every line)."],
    ("meleechase", "crash_log"): [
        "gem_melee: the crash logger belongs to the whole dll now; it runs when this key, enabled above and [Core] CrashLog are all 1, in a",
        "call_to_arms exe (MeleeChase's own conditions: enabled=0 also removes it, as in 0.5.4)."],
    ("penfilter", "aimpriority"): [
        "gem_melee 0.1.9 (Alex, Nov 22 2026: \"add in gun volumes before tracks\"): a tag written +tag names a part the engine never",
        "offers to the AI because it carries no_target (gun, barrel and breech volumes: tags gun, gun1 .. gun7). The dll offers",
        "those itself, on rows without {volume \"x\"} only, when the ammo can pierce them and no group before theirs has a",
        "reachable pierceable part. One the aim solver cannot reach is blocked like an armour miss (CacheMs / 25 degrees /",
        "HoldDistanceM), so the ammo falls through to the next row. Without the + a no_target part is never aimed at."],
    ("penfilter", "log"): [
        "gem_melee: the pen lines go to gem_melee.log with the [pen] prefix; the 10 s stats line comes from the dll's background thread."],
    ("penfilter", "exhauststop"): [
        "gem_melee: [Link] CeasefireVeto=1 refuses this stop for a weapon that MeleeChase counts as melee ([meleechase] melee_tag /",
        "vehicle_melee_tag on the weapon item)."],
}

# a note written right above a section header line of a module ini
SECTION_NOTES = {
    "meleechase": [
        "gem_melee: the lines above are MeleeChase's own header. These keys are read from gem_melee.ini now, and what it says about",
        "gem_meleechase.log goes to gem_melee.log ([chase] prefix)."],
}

HEADER = [
    "GEM Melee 0.1.53 settings: gem_melee.dll = GEM MeleeStance 0.7.42 (stance) + GEM MeleeChase 0.5.4 (chase) + GEM PenFilter 0.1.1",
    # Keep the release header verbatim for byte parity with 0.1.43.
    "(0.1.34-g1 .. g4, Dec 11-13 2026: sixteen keys added by hand in [meleechase] - lead_intercept.., chase_moving, moving_speed_mps,",
    " aimer_reach, swing_infantry.., hull_melee_front_deg, hull_melee_turn_first_deg, hull_melee_clear_fire_line, swing_trace.. - they are",
    " not in tools\\make_ini.py yet)",
    "(pen) in one dll. Lives next to gem_melee.dll (the Indomitus launcher payload folder; a hosted MP server reads its copy in",
    "<payload>\\server\\). Read by call_to_arms.exe, call_to_arms_ed.exe and call_to_arms_server.exe.",
    "",
    "Generated by tools\\make_ini.py: [Core] and [Link] are new; every section after them is one of the three old inis with its own",
    "comments, at the values Alex runs today (payload a1d6ed3c); the 0.7.42 key AutoMeleeTag has its 0.7.42 value. Lines that start",
    "with \"; gem_melee\" are notes added for the merge.",
    "GetPrivateProfile rules: the first section / first key of a name wins, names are case-insensitive, no comment after a value.",
    "gem_meleestance.ini, gem_meleechase.ini and gem_penfilter.ini are not read any more (the log says \"... ignored\").",
    "Without this file every module runs on its code defaults: [Charge] CooldownMs 4000 instead of 2000, [AutoDraw] ProbeAnyRange 1",
    "instead of 0, and the 0.7.42 no-melee rule on ([MeleeStance] AutoMeleeTag melee_infantry).",
    "",
    "One log for the whole dll, next to it: gem_melee.log (game), gem_melee_editor.log (editor), gem_melee_server.log (dedicated",
    "server); append mode, readable while the game runs. Each line: wall time, sim clock ms, [core] / [chase] / [stance] / [pen] /",
    "[link], then the module's own text.",
    "It changes AI decisions (simulation): every player of a multiplayer match and the server need the same build.",
    "Do not rename gem_melee.dll: GEM Teleport finds the per-quant tick by this file name. Do not rename gem_teleport.dll either:",
    "[Jump] (0.1.31) finds GEM Teleport's AI jump functions by that file name.",
]

CORE_BLOCK = [
    "[Core]",
    "; 1 = write the log (gem_melee.log / gem_melee_editor.log / gem_melee_server.log next to the dll). 0 = no log file for any module",
    ";     (each module's own Log key below picks which of its lines are written while this is 1)",
    "Log=1",
    "; 1 = log fatal exceptions (first chance, with a stack scan) and who ends the process (MeleeChase's crash logger, one copy for the",
    ";     whole dll). Runs only where MeleeChase ran it: [meleechase] crash_log=1 and enabled=1, in a call_to_arms exe.",
    "CrashLog=1",
    "; new battle: the sim clock stepping back by at least this many ms is a restart (editor stop / play, match end, next mission).",
    "; Stance and pen flush their per-battle tables on it as well as on their own rules; chase keeps only its own rule. 1..60000.",
    "NewBattleBackMs=1000",
    "; 1 = each code write suspends the other threads of the process while it writes (matters only when the dll is put into a",
    ";     server that is already running; at game start no other thread exists). At load one walk over the thread list serves",
    ";     every code write of the three modules (the attach batch: the loader lock keeps the set of running threads fixed while",
    ";     the dll loads); the \"[core] code writes:\" line says how many, how many walks and how long. 0 = plain writes, as",
    ";     MeleeStance / PenFilter did.",
    "PatchSuspendThreads=1",
    "; seconds after load during which the dll looks once a second for an old gem_meleestance / gem_meleechase / gem_penfilter dll",
    "; loaded after it (WARNING line: remove it from the payload). 0 = off. An old dll loaded BEFORE gem_melee turns the matching",
    "; module off at load instead (\"... is already loaded in this process\").",
    "LateGuardSeconds=60",
]

LINK_BLOCK = [
    "[Link]",
    "; How the three modules work together (spec section 6). Log only, except CeasefireVeto. Nothing here changes which weapon a",
    "; unit picks or which order it gets.",
    "; R4 flip detector: a unit whose front order changes FlipChanges times within FlipWindowMs gets one \"[link] flip:\" block (its",
    "; last order changes and the last stance / pen / chase verdicts on it) and is then muted for 10 s. A unit becomes a suspect at",
    "; its 2nd change inside the window; only suspects' weapon picks and verdicts are noted. Inputs: stance's order poll (human units",
    "; on its poll list; not the human player's own units outside the stance with [AutoDraw] PlayerUnits=0, nor linked, SkipTags or",
    "; directly controlled units) and every chase approach registration (a vehicle in the hold / chase loop trips with the same",
    "; order class each time). FlipLines = blocks per battle for all units, at most 2 per unit; when it is reached one \"FlipLines=..",
    "; reached\" line says so (no block after it does not mean no flip) and the next battle starts with the count not written. 0 = off.",
    "Flip=1",
    "FlipChanges=5",
    "; stance samples a unit's front order once per order poll ([AutoDraw] PollMs, 250-300 ms live), so the window must hold at least",
    "; FlipChanges+1 polls; 6 in 2000 ms never trips on the live twitch log (8.4 --replay)",
    "FlipWindowMs=3000",
    "FlipLines=20",
    "; R5 trace: 1 = a unit that carries the entity tag TraceTag gets a \"[link] trace:\" line for each of these: stance's weapon pick",
    "; (every pick, PASS included; stance's charges, draws and orders are not traced, see their own lines), chase's priority change,",
    "; approach registration and hold, pen's hook A verdict (every call, held ones too) and X. At most TraceLines per battle: a traced",
    "; vehicle under pen fills 2000 within seconds of combat. No mod file sets ai_trace: give one unit the tag for a test (an editor",
    "; script / breed {tags} line). For following one unit; 0 = off (one global load per decision).",
    "Trace=0",
    "TraceTag=ai_trace",
    "TraceLines=2000",
    "; R3: 1 = pen's weapon stop ([PenFilter] HookExhaust / ExhaustStop) is refused for a weapon whose item tags hold [meleechase]",
    "; melee_tag or vehicle_melee_tag (with today's data pen never stops a melee weapon). Chase's hold is never refused. 0 = off.",
    "CeasefireVeto=1",
    "; R8 diagnostic: 1 = time pen's row filter (hook A) and write a \"[link] cost:\" line every 5 s while the numbers change: stance's",
    "; own time, the engine's MatchAmmo time incl. pen A, pen A, engine alone (needs [MeleeStance] HookTiming=1). Costs two timer",
    "; reads per hook A call and inflates stance's \"engine MatchAmmo\" share on the hb: line; pen A is printed without the timer's own",
    "; cost (measured once at load, the line says how much), which stays in \"engine alone\". Set 1 only for a cost run (AT-12).",
    "CostLine=0",
]

# gem_melee 0.1.31: [Jump] (stance module, own section). (key, note lines above it); the value comes from FINAL.
JUMP_HEAD = [
    "[Jump]",
    "; gem_melee 0.1.31 (Alex, Dec 4 2026: bots only; jump at enemy infantry AND vehicles): AI jump pack jumps. An AI-owned",
    "; soldier that carries UnitTag jumps at an enemy its own target scan looks at, through GEM Teleport 0.2.15's",
    "; gem_teleport_can_jump / gem_teleport_jump: the engine's own order for the mod's jetpack action, so the take-off, the",
    "; flight, the landing scatter, the cooldown tag and every script event run exactly as for a player's click. Decided in",
    "; the weapon-pick hook, ordered inside the engine's quant. With an older gem_teleport.dll (no such exports) or without",
    "; it the feature is off (one \"jump:\" log line says which) and nothing else changes. Distances are world units (20 = 1 m).",
    "; Simulation: the host / server decides, so it needs both dlls at these versions.",
]
# gem_melee 0.1.32: [FaunaMelee] (stance module, own section)
FAUNA_HEAD = [
    "[FaunaMelee]",
    "; gem_melee 0.1.32 (Alex, Dec 6 2026: infantry did not melee fauna, they threw grenades or shot): an enemy fauna unit (a",
    "; vehicle-class unit whose def carries Prop: Ogryns, Terminators, daemons, Carnifex) counts as enemy infantry for the",
    "; stance module: the fight-range auto-draw and its probe ([AutoDraw]), an order's weapon pick and the charge ([Charge]) see",
    "; it, and hand melee against it no longer needs the melee stance. Who may melee is unchanged ([MeleeStance] AutoMeleeTag /",
    "; AutoMeleeAI, [AutoDraw] PlayerUnits). The orders stay the vehicle ones (attack order, hull contact, no eFight).",
    "; Needs the melee rows in the fauna and human target classes of the mod's set/target/ammo.set (they are there).",
]
FAUNA_KEYS = [
    ("Enabled", ["1 = on. 0 = fauna are vehicles again (0.1.31: melee only from units in melee stance)."]),
    ("Prop", ["def prop that marks a fauna unit (the one gem_fauna.ini fauna_prop names). Needs the chase module's def finder."]),
    ("DrawExtra", ["the auto-draw sees a fauna this much farther than [AutoDraw] Distance (world units, 20 = 1 m; 60 = 3 m):",
                   "the distance is measured to the middle of its body. 60 until Dec 29 2026 (Alex: blades came out too early)."]),
]
JUMP_KEYS = [
    ("Enabled", ["1 = on. 0 = no AI unit ever jumps on its own (the player's jump button is GEM Teleport's and is not touched)."]),
    ("UnitTag", ["entity tag of a unit that may jump (the breed tag every jump pack breed carries; BreedTags copies it onto the",
                 "entity). Empty = the feature is off."]),
    ("CooldownTag", ["entity tag the mod's script holds on a unit while its jump pack recharges (40k_human.inc teleport_begin, 45 s):",
                     "a unit carrying it is not asked at all, so no \"ABILITY ON COOLDOWN\" popup is ever fired for an AI unit."]),
    ("PlayerUnits", ["0 = only units that are not a human player's (bots, mission AI). 1 = every unit that is not directly",
                     "controlled, a human player's units too: for editor tests only."]),
    ("Infantry", ["1 = jump at enemy infantry (not at men seated in a vehicle or on a gun). 0 = never."]),
    ("Vehicles", ["1 = jump at enemy vehicles, guns and fauna (see VehicleSkipTags / VehicleSkipProps). 0 = never."]),
    ("MinDistance", ["shortest jump, measured on the ground from the unit to its landing point (22 m). The action itself allows 20-50 m",
                     "(interface\\action\\jetpack.set min_radius / max_radius); GEM Teleport refuses anything outside that."]),
    ("MaxDistance", ["longest jump (45 m)."]),
    ("StandOffInfantry", ["the landing point is the enemy's position (led, see LeadSeconds) pulled back this far toward the jumper (2.5 m).",
                          "The action scatters the real touchdown 4-7 m around the ordered point."]),
    ("StandOffVehicle", ["... and this far for a vehicle, gun or fauna target (7 m)."]),
    ("LeadSeconds", ["a moving enemy is led by its velocity x this many seconds (the jump lands 2.9 s after the order: 0.5 s take-off +",
                     "2.4 s flight), at most half the distance to it. The velocity is the one [Charge] Lead measures (needs [Charge]",
                     "Lead=1; an enemy with no measured velocity, or a vehicle faster than 20 m/s, is not led). 0 = no lead. 0..10."]),
    ("VehicleSkipTags", ["a vehicle target carrying one of these entity tags is never jumped at (comma list, at most 8): aircraft, and",
                         "walkers (chassis_halt = every dreadnought, Knight, stalk tank and Sentinel)."]),
    ("VehicleSkipProps", ["... nor one whose def carries one of these props (at most 4). Read through the chase module's def finder; when",
                          "that is off the log's \"jump:\" start line says so and this key does nothing."]),
    ("IgnoreTargetTags", ["a target carrying one of these entity tags is never jumped at (at most 8), in addition to [MeleeStance]",
                          "IgnoreTargetTags, which always applies here too."]),
    ("MaxPerTarget", ["at most this many jumps (ordered or still queued) at one enemy within TargetWindowMs. 0 = no limit."]),
    ("TargetWindowMs", ["... the window, sim ms."]),
    ("UnitRetryMs", ["a unit whose jump was refused (GEM Teleport said no, the engine refused the order) is asked again this many ms",
                     "later at the earliest."]),
    ("Follow", ["1 = after the landing (2-12 s after the order, once GEM Teleport's order lock is off) the unit gets the dll's normal",
                "melee order at the infantry enemy it jumped at, if that one is still alive and within FollowDistance: melee weapon in",
                "hand = the [Charge] order, on the belt = draw it and fight ([AutoDraw]); a unit with no melee weapon gets nothing",
                "and shoots. Vehicle targets get no order (the engine's own weapon choice at 7 m). 0 = no order after a jump."]),
    ("FollowDistance", ["... (15 m)."]),
    ("LeapTag", ["gem_melee 0.1.48-g1: soldiers that leap without a jump pack (the Lictor, interface\\action\\ability_tyr_leap.set). Same rules as above",
        "with the four values below instead of MinDistance / MaxDistance / StandOffInfantry / LeadSeconds. The tag is one the Lictor breed",
        "already carries. A unit with UnitTag too follows the jump pack's values. Empty = nobody leaps on its own."]),
    ("LeapMinDistance", ["shortest leap, start to landing point (10 m). The action allows 8-30 m."]),
    ("LeapMaxDistance", ["longest leap (28 m)."]),
    ("LeapStandOff", ["the landing point is this far short of an infantry enemy (1 m; the action scatters 1-3 m, the talon hit reaches 2 m). Vehicles:",
        "StandOffVehicle."]),
    ("LeapLeadSeconds", ["a moving enemy is led by its velocity x this (0.35 s crouch + 1.4 s flight)."]),
    ("Log", ["0 = no \"jump:\" lines but the start line. 1 = one line per ordered / refused jump and per follow-up order (at most 300",
             "a battle). 2 = also why a unit with UnitTag did not jump (once per change of reason per unit, at most 400 a battle)."]),
]

WARN_ONLY = {("penfilter", "hookapproach"), ("penfilter", "blockstreak")}   # pen reads them only to print a warning (pf:1894-1895)
EXPECT_CODE_KEYS = {"stance": 80, "chase": 28, "pen": 19}


# ------------------------------------------------------------------------------------------------------------- reading
CLOSE_HEAD = ["[CloseSwitch]"]
CLOSE_KEYS = [
    ("Enabled", ["gem_melee 0.1.50 (Alex, Dec 25 2026): 1 = the engine's own close-range switch of the infantry battle AI gives an attack order",
                 "with the melee weapon, not the hand fight (the blow). A unit with its weapon on the belt draws it first; one without a",
                 "melee weapon goes on shooting. A human player's units only in the melee stance. The defs keep fight/distance 0: that",
                 "value also starts the blow inside an attack order."]),
    ("Distance", ["world units (20 = 1 m); a unit whose def has a fight/distance above 0 keeps its own"]),
    ("KeepMs", ["this long after the switch the dll gives the unit no fight order of its own"]),
]
STARE_HEAD = ["[Stare]"]
STARE_KEYS = [
    ("Enabled", ["gem_melee 0.1.49 (Alex, Dec 21 2026): 1 = a unit with its melee weapon in hand that stands still for StareMs at an enemy",
                 "it fights, with no swing, is sent to a point StepUnits from him, further round him each time."]),
    ("StareMs", []),
    ("StepUnits", ["distance from the enemy it steps to, world units (20 = 1 m; 20..45)"]),
    ("MaxSteps", ["steps in a row without a swing; then the nearest other enemy within 8 m, or (none, or the player ordered this one) RestMs of rest"]),
    ("RestMs", []),
    ("BusyTags", ["entity tags a unit carries while its swing animation runs (at most 2): never interrupted"]),
    ("Vehicles", ["1 = the same for a stance unit that attacks a vehicle: still for VehicleStareMs with no swing, it steps in to ClearUnits from",
                  "the hull, then round it to where the blade reaches, and gets the attack order again."]),
    ("VehicleStareMs", []),
    ("ClearUnits", []),
]


def read_lines(path):
    with open(path, "rb") as f:
        data = f.read()
    text = data.decode("ascii")
    if text.startswith("﻿"):
        raise SystemExit(f"{path}: BOM")
    return text.replace("\r\n", "\n").split("\n")


def key_of(line):
    """(key, value) of a GetPrivateProfile key line, else None (comments start with ';', sections with '[')."""
    s = line.strip()
    if not s or s[0] in ";[" or "=" not in s:
        return None
    k, v = s.split("=", 1)
    return k.strip(), v.strip()


def final_map():
    return {sec.lower(): {k.lower(): (k, v) for k, v in kv} for sec, kv in FINAL.items()}


# ------------------------------------------------------------------------------------------------------------- building
def module_block(path, title, fm, used, errors):
    """The lines of one module ini with the 5.1 values and the note lines; every key must be in FINAL."""
    out = [f"; {'=' * 40} {title} {'=' * 40}"[:132]]
    lines = read_lines(path)
    while lines and lines[-1] == "":
        lines.pop()
    sec = None
    for line in lines:
        s = line.strip()
        if s.startswith("[") and "]" in s:
            sec = s[1:s.index("]")].strip().lower()
            if sec not in fm:
                errors.append(f"{os.path.basename(path)}: section [{sec}] is not in the 5.1 table")
            for n in SECTION_NOTES.get(sec, []):
                out.append("; " + n)
            out.append(line)
            continue
        kv = key_of(line)
        if kv is None or sec is None:
            out.append(line)
            continue
        k, v = kv
        kk = (sec, k.lower())
        want = fm.get(sec, {}).get(k.lower())
        if want is None:
            errors.append(f"{os.path.basename(path)}: [{sec}] {k} is not in the 5.1 table")
            out.append(line)
            continue
        if kk in used:
            errors.append(f"{os.path.basename(path)}: [{sec}] {k} appears twice")
        used.add(kk)
        for n in NOTES.get(kk, []):
            out.append("; " + n)
        if v != want[1]:
            ov = OVERRIDES.get(kk)
            if not ov or ov != (v, want[1]):
                errors.append(f"{os.path.basename(path)}: [{sec}] {k}={v} but 5.1 says {want[1]} and no OVERRIDES entry explains it")
        out.append(f"{want[0]}={want[1]}")
        for ak, notes in ADDED.get(kk, []):
            aw = fm.get(sec, {}).get(ak.lower())
            if aw is None or (sec, ak.lower()) in used:
                errors.append(f"ADDED key [{sec}] {ak}: not in the 5.1 table, or written twice")
                continue
            used.add((sec, ak.lower()))
            out += ["; " + n for n in notes] + [f"{aw[0]}={aw[1]}"]
    return out


def port_reads(sec, key):
    """True when the module's port reads [sec] key: stance through GetPrivateProfile*A("sec", "key"), pen ([PenFilter]) through
    the GI("key", default) macro of its load_ini or a GetPrivateProfileStringA("PenFilter", "key" call."""
    if sec.lower() == "penfilter":
        with open(os.path.join(GM, "src", "pen", "pen.c"), "rb") as f:
            t = f.read().decode("latin1")
        return re.search(r'(?:\bGI\(\s*|GetPrivateProfileStringA\(\s*"PenFilter"\s*,\s*)"%s"' % re.escape(key), t, re.I) is not None
    if sec.lower() == "meleechase":                           # gem_melee 0.1.21: chase reads its keys through ini_int / ini_float / ini_str("key", ...)
        with open(os.path.join(GM, "src", "chase", "mc", "main.c"), "rb") as f:
            t = f.read().decode("latin1")
        return re.search(r'\bini_(?:int|float|str)\(\s*"%s"' % re.escape(key), t, re.I) is not None
    with open(os.path.join(GM, "src", "stance", "stance.c"), "rb") as f:
        t = f.read().decode("latin1")
    return re.search(r'GetPrivateProfile(?:Int|String)A\(\s*"%s"\s*,\s*"%s"' % (re.escape(sec), re.escape(key)), t, re.I) is not None


def build():
    fm = final_map()
    errors = []
    used = set()
    lines = ["; " + h if h else ";" for h in HEADER]
    lines.append("")
    lines += CORE_BLOCK
    lines.append("")
    lines += LINK_BLOCK
    lines.append("")
    lines += JUMP_HEAD                                            # gem_melee 0.1.31
    for k, notes in JUMP_KEYS:
        want = fm["jump"].get(k.lower())
        if want is None or want[0] != k:
            errors.append(f"JUMP_KEYS key {k}: not in the 5.1 table [Jump] (or spelt differently)")
            continue
        if not port_reads("Jump", k):
            errors.append(f"[Jump] {k}: no read of it in stance.c")
        lines += ["; " + n for n in notes] + [f"{k}={want[1]}"]
    if [k for k, _ in JUMP_KEYS] != [k for k, _ in FINAL["Jump"]]:
        errors.append("JUMP_KEYS and FINAL[\"Jump\"] do not list the same keys in the same order")
    lines.append("")
    lines += FAUNA_HEAD                                           # gem_melee 0.1.32
    for k, notes in FAUNA_KEYS:
        want = fm["faunamelee"].get(k.lower())
        if want is None or want[0] != k:
            errors.append(f"FAUNA_KEYS key {k}: not in the 5.1 table [FaunaMelee] (or spelt differently)")
            continue
        if not port_reads("FaunaMelee", k):
            errors.append(f"[FaunaMelee] {k}: no read of it in stance.c")
        lines += ["; " + n for n in notes] + [f"{k}={want[1]}"]
    lines.append("")
    lines += STARE_HEAD                                           # gem_melee 0.1.49
    for k, notes in STARE_KEYS:
        want = fm["stare"].get(k.lower())
        if want is None or want[0] != k:
            errors.append(f"STARE_KEYS key {k}: not in the 5.1 table [Stare] (or spelt differently)")
            continue
        if not port_reads("Stare", k):
            errors.append(f"[Stare] {k}: no read of it in stance.c")
        lines += ["; " + n for n in notes] + [f"{k}={want[1]}"]
    lines.append("")
    lines += CLOSE_HEAD                                           # gem_melee 0.1.50
    for k, notes in CLOSE_KEYS:
        want = fm["closeswitch"].get(k.lower())
        if want is None or want[0] != k:
            errors.append(f"CLOSE_KEYS key {k}: not in the 5.1 table [CloseSwitch] (or spelt differently)")
            continue
        if not port_reads("CloseSwitch", k):
            errors.append(f"[CloseSwitch] {k}: no read of it in stance.c")
        lines += ["; " + n for n in notes] + [f"{k}={want[1]}"]
    for sec in ("core", "link", "jump", "faunamelee", "stare", "closeswitch"):
        for k in fm[sec]:
            used.add((sec, k))
    lines.append("")
    lines += module_block(SRC_STANCE_INI, "MeleeStance 0.7.42 (stance module; its own ini, sections [MeleeStance] .. [ReloadCancel])",
                          fm, used, errors)
    lines.append("")
    lines += module_block(SRC_CHASE_INI, "MeleeChase 0.5.4 (chase module; its own ini, section [meleechase])", fm, used, errors)
    lines.append("")
    lines += module_block(SRC_PEN_INI, "PenFilter 0.1.1 (pen module; its own ini, section [PenFilter])", fm, used, errors)
    for sec, kv in fm.items():
        for k in kv:
            if (sec, k) not in used:
                errors.append(f"5.1 key [{sec}] {kv[k][0]} was not written (missing in its module ini)")
    for kk in NOTES:
        if kk not in used:
            errors.append(f"NOTES entry {kk} names no written key")
    for kk, added in ADDED.items():
        if kk not in used:
            errors.append(f"ADDED entry {kk} names no written key")
        for ak, _ in added:                                   # the module's port must read the key it adds
            if not port_reads(kk[0], ak):
                errors.append(f"ADDED key [{kk[0]}] {ak}: no read of it in the module's port (stance.c / pen.c)")
    for kk in OVERRIDES:
        if kk not in used:
            errors.append(f"OVERRIDES entry {kk} names no written key")
    for i, l in enumerate(lines):
        try:
            l.encode("ascii")
        except UnicodeEncodeError:
            errors.append(f"line {i + 1} is not ASCII")
    data = ("\r\n".join(lines) + "\r\n").encode("ascii", "replace")
    return data, errors


# ------------------------------------------------------------------------------------------------------------- checking
def parse_profile(text):
    """GetPrivateProfile view: {sec_lower: {key_lower: value}}, first section / key wins; plus repeats found."""
    out, repeats, cur, seen_sec = {}, [], None, set()
    for i, line in enumerate(text.split("\n"), 1):
        s = line.strip()
        if s.startswith("["):
            name = s[1:s.index("]")].strip() if "]" in s else s[1:].strip()
            nl = name.lower()
            if nl in seen_sec:
                repeats.append(f"section [{name}] repeated at line {i}")
                cur = None
                continue
            seen_sec.add(nl)
            cur = out.setdefault(nl, {})
            continue
        kv = key_of(line)
        if kv is None or cur is None:
            continue
        k, v = kv
        if len(v) >= 2 and v[0] == v[-1] and v[0] in "\"'":
            v = v[1:-1]
        if k.lower() in cur:
            repeats.append(f"key {k} repeated at line {i}")
            continue
        cur[k.lower()] = v
    return out, repeats


def code_keys():
    """(module, section_lower, key_lower) of every key the snapshot code reads (regexes of compat\\scan\\ini_table.py)."""
    keys = []
    with open(CODE_STANCE, "rb") as f:
        t = f.read().decode("latin1")
    for m in re.finditer(r'GetPrivateProfile(?:Int|String)A\(\s*"(\w+)"\s*,\s*"(\w+)"', t):
        keys.append(("stance", m.group(1).lower(), m.group(2).lower()))
    m = re.search(r'bk\[3\]\s*=\s*\{([^}]*)\}', t)
    for k in re.findall(r'"(\w+)"', m.group(1)) if m else []:
        keys.append(("stance", "blowreach", k.lower()))
    with open(CODE_CHASE, "rb") as f:
        t = f.read().decode("latin1")
    for m in re.finditer(r'ini_(?:int|str|float)\(\s*"(\w+)"', t):
        keys.append(("chase", "meleechase", m.group(1).lower()))
    with open(CODE_PEN, "rb") as f:
        t = f.read().decode("latin1")
    for m in re.finditer(r'\bGI\(\s*"(\w+)"', t):
        keys.append(("pen", "penfilter", m.group(1).lower()))
    for m in re.finditer(r'GetPrivateProfileStringA\(\s*"(\w+)"\s*,\s*"(\w+)"', t):
        keys.append(("pen", m.group(1).lower(), m.group(2).lower()))
    uniq, seen = [], set()
    for k in keys:
        if k not in seen:
            seen.add(k)
            uniq.append(k)
    return uniq


def own_code_keys():
    """(file, section_lower, key_lower) of literal core_ini_int / core_ini_str reads in src\\core and src\\link, and of the [meleechase]
    keys core_dllmain.c reads the way chase does (chase_key(L"key", ...), wide path; STARTUP_batch / review N1)."""
    out = []
    for sub in ("core", "link"):
        d = os.path.join(GM, "src", sub)
        if not os.path.isdir(d):
            continue
        for fn in sorted(os.listdir(d)):
            if not fn.endswith(".c"):
                continue
            with open(os.path.join(d, fn), "rb") as f:
                t = f.read().decode("latin1")
            for m in re.finditer(r'core_ini_(?:int|str)\(\s*"(\w+)"\s*,\s*"(\w+)"', t):
                out.append((f"src/{sub}/{fn}", m.group(1).lower(), m.group(2).lower()))
            for m in re.finditer(r'chase_key\(\s*L"(\w+)"', t):
                out.append((f"src/{sub}/{fn}", "meleechase", m.group(1).lower()))
    return out


def win_profile_get(path, sec, key):
    import ctypes
    buf = ctypes.create_string_buffer(8192)
    miss = b"\x01gem_melee_missing\x01"
    ctypes.windll.kernel32.GetPrivateProfileStringA(sec.encode("ascii"), key.encode("ascii"), miss, buf, len(buf),
                                                    os.path.abspath(path).encode("mbcs"))
    v = buf.value
    return None if v == miss else v.decode("ascii")


def check():
    problems = []
    if not os.path.isfile(OUT):
        print(f"INI FAILED: {OUT} does not exist (run python tools\\make_ini.py)")
        return 1
    with open(OUT, "rb") as f:
        data = f.read()
    # (d) CRLF / ASCII
    if data.startswith(b"\xef\xbb\xbf"):
        problems.append("(d) file starts with a UTF-8 BOM")
    bad = [i for i, b in enumerate(data) if b >= 0x80]
    if bad:
        problems.append(f"(d) {len(bad)} non-ASCII bytes, first at offset {bad[0]}")
    lf_alone = len(re.findall(rb"(?<!\r)\n", data))
    cr_alone = len(re.findall(rb"\r(?!\n)", data))
    if lf_alone or cr_alone:
        problems.append(f"(d) line ends: {lf_alone} LF without CR, {cr_alone} CR without LF")
    if not data.endswith(b"\r\n"):
        problems.append("(d) the file does not end with CRLF")
    text = data.decode("ascii", "replace").replace("\r\n", "\n")
    prof, repeats = parse_profile(text)
    # (c) no repeats
    for r in repeats:
        problems.append("(c) " + r)
    # (a) the 5.1 values, by the Python reader and by kernel32
    use_win = os.name == "nt"
    nkeys_table = 0
    for sec, kv in FINAL.items():
        for k, v in kv:
            nkeys_table += 1
            got = prof.get(sec.lower(), {}).get(k.lower())
            if got != v:
                problems.append(f"(a) [{sec}] {k}: expected {v!r}, file has {got!r}")
            if use_win:
                wg = win_profile_get(OUT, sec, k)
                if wg != v:
                    problems.append(f"(a) [{sec}] {k}: expected {v!r}, kernel32 GetPrivateProfileStringA returns {wg!r}")
    # (b) every key the snapshots' code reads
    counts = {"stance": 0, "chase": 0, "pen": 0}
    for mod, sec, k in code_keys():
        if (sec, k) in WARN_ONLY:
            continue
        counts[mod] += 1
        if k not in prof.get(sec, {}):
            problems.append(f"(b) {mod} code reads [{sec}] {k}: not in the file")
    for mod, n in EXPECT_CODE_KEYS.items():
        if counts[mod] != n:
            problems.append(f"(b) {mod}: {counts[mod]} keys read by the snapshot code, expected {n} (key extraction out of date?)")
    bs = prof.get("penfilter", {}).get("blockstreak")
    if bs is not None and bs != "-1":
        problems.append(f"(b) [PenFilter] BlockStreak={bs}: warn-only key (pf:1895), keep it out of the ini")
    # (g) no key outside the 5.1 table (a misspelt key would silently fall back to the code default)
    fm = final_map()
    for sec, kv in prof.items():
        for k in kv:
            if k not in fm.get(sec, {}):
                problems.append(f"(g) [{sec}] {k} is not a key of the 5.1 table")
    # (e) gem_melee's own code
    for fn, sec, k in own_code_keys():
        if k not in prof.get(sec, {}):
            problems.append(f"(e) {fn} reads [{sec}] {k}: not in the file")
    # (f) up to date
    gen, errors = build()
    for e in errors:
        problems.append("(f) generator: " + e)
    if gen != data:
        problems.append("(f) src\\gem_melee.ini differs from what tools\\make_ini.py writes now: run python tools\\make_ini.py")
    nkeys = sum(len(v) for v in prof.values())
    if problems:
        for p in problems:
            print(p)
        print(f"INI FAILED ({len(problems)} problems)")
        return 1
    print(f"code keys present: {counts['stance']} stance + {counts['chase']} chase + {counts['pen']} pen; "
          f"5.1 table {nkeys_table} keys{' (also via kernel32)' if use_win else ''}; own code keys {len(own_code_keys())}")
    print(f"INI OK ({nkeys} keys)")
    return 0


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--check":
        return check()
    if len(sys.argv) > 1:
        print(__doc__)
        return 2
    data, errors = build()
    if errors:
        for e in errors:
            print(e)
        print("NOT written")
        return 1
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "wb") as f:
        f.write(data)
    print(f"written {OUT} ({len(data)} bytes, {data.count(b'\r\n')} lines)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
