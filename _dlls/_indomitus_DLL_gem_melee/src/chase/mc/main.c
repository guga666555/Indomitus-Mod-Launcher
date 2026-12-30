/* GEM MeleeChase - startup
 * Part of the unity build: #included by gem_meleechase.c, not compiled on its own.
 * ini, the finder/installer sequence (init) and DllMain. The Indomitus launcher injects the DLL by name.
 */

#ifndef FX_TEST
static float ini_float(const char *key, float def, float lo, float hi)
{
    char d[32], v[64]; snprintf(d, sizeof d, "%g", def);
    ini_str(key, d, v, sizeof v);
    char *end; float f = strtof(v, &end);
    if (end == v || f != f) f = def;
    return f < lo ? lo : f > hi ? hi : f;
}

int chase_attach(void)                                                  /* gem_melee: was init(HMODULE) from DllMain; core_attach_all step 5 */
{
    const wchar_t *en = core_exe_namew();                               /* gem_melee: g_self, g_dir and the exe gate (call_to_arms*) are the core's */
    if (!ini_int("enabled", 1)) return 0;
    g_logfile = ini_int("log", 1); g_verbose = ini_int("verbose", 1);  /* gem_melee: key console is no longer read; the log file is the core's */
    if (!get_sections()) { logf_("not a PE I understand"); return 0; }
    logf_(FX_NAME " " FX_VERSION " loaded into %ls (timestamp %08X)", en, g_timestamp);

    ini_str("melee_tag", "melee", g_meleeTag, sizeof g_meleeTag);
    g_meleeTag[sizeof g_meleeTag - 1] = 0;
    g_meleeTagLen = strlen(g_meleeTag);
    if (!g_meleeTagLen) { logf_("melee_tag is empty - nothing to do"); return 0; }   /* gem_melee: int return */
    ini_str("vehicle_melee_tag", "veh_melee", g_meleeTag2, sizeof g_meleeTag2);   /* 0.5.1; empty = off */
    g_meleeTag2[sizeof g_meleeTag2 - 1] = 0;
    g_meleeTag2Len = strlen(g_meleeTag2);
    int wantVehicle = ini_int("vehicle_chase", 1);       /* 0.5.0: human_fight_distance / fight_distance_mult are gone (ignored if still in an ini) */
    g_repathMin = ini_float("repath_min_m", 1.0f, 0.2f, 100.0f) * WORLD_SCALE;
    g_repathMax = ini_float("repath_max_m", 10.0f, 0.2f, 500.0f) * WORLD_SCALE;
    if (g_repathMax < g_repathMin) g_repathMax = g_repathMin;
    g_repathFrac = ini_float("repath_fraction", 0.25f, 0.0f, 1.0f);
    g_repathMs = (uint32_t)ini_int("repath_interval_ms", 500);
    if (g_repathMs < 100) g_repathMs = 100; if (g_repathMs > 10000) g_repathMs = 10000;
    g_repathMsClose = (uint32_t)ini_int("repath_interval_close_ms", 200);
    if (g_repathMsClose < 50) g_repathMsClose = 50; if (g_repathMsClose > 10000) g_repathMsClose = 10000;
    g_closeRange = ini_float("close_range_m", 10.0f, 0.0f, 200.0f) * WORLD_SCALE;
    g_contact = ini_float("contact_factor", 0.5f, 0.1f, 1.0f);
    g_hullGoal = ini_int("hull_goal", 1);                                    /* gem_melee 0.1.26 */
    g_hullGoalReach = ini_float("hull_goal_reach", 0.9f, 0.1f, 1.0f);
    g_ringStep = ini_float("ring_step_m", 1.0f, 0.2f, 10.0f) * WORLD_SCALE;            /* gem_melee 0.1.27 */
    g_ringMax = ini_float("ring_max_m", 25.0f, 1.0f, 100.0f) * WORLD_SCALE;
    g_ringSlack = ini_float("ring_slack_m", 1.0f, 0.1f, 10.0f) * WORLD_SCALE;
    g_ringStill = ini_float("ring_still_m", 0.5f, 0.05f, 5.0f) * WORLD_SCALE;
    g_ringFailMs = (uint32_t)ini_int("ring_fail_ms", 1500);
    g_leadSec = ini_float("lead_seconds", 0.6f, 0.0f, 5.0f);
    g_leadMax = ini_float("lead_max_m", 6.0f, 0.0f, 50.0f) * WORLD_SCALE;
    g_pursue = ini_int("pursue_retreating", 1);
    g_chaseAlways = ini_int("chase_always", 1);
    g_chaseMode = ini_int("chase_run_mode", 2);
    g_wantHold = ini_int("hold_ranged_in_melee", 1);
    g_holdFactor = ini_float("hold_ranged_reach_factor", 1.0f, 0.2f, 5.0f);
    g_hullMelee = ini_int("hull_melee", 1);                                   /* gem_melee 0.1.21 */
    g_hmMinFace = ini_float("hull_melee_min_facing", -2.0f, -2.0f, 1.0f);
    g_aimReach = ini_int("aimer_reach", 1);                                   /* gem_melee 0.1.34-g1: reach from the weapon's aimer to the nearest volume outline */
    g_infHull = ini_float("infantry_hull_reach_m", 1.25f, 0.0f, 3.0f) * WORLD_SCALE;   /* gem_melee 0.1.49 */
    ini_str("infantry_wide_prop", "mech_knight", g_wideProp, sizeof g_wideProp);      /* gem_melee 0.1.49 */
    g_wideReach = ini_float("infantry_wide_reach_m", 4.75f, 0.0f, 10.0f) * WORLD_SCALE;
    core_wide_reach = wide_reach;
    g_leadIcpt = ini_int("lead_intercept", 1);                                /* gem_melee 0.1.34-g1: the lead is the time to meet the target */
    g_leadIcptSec = ini_float("lead_intercept_seconds", 3.0f, 0.0f, 10.0f);
    g_leadKeep = ini_float("lead_keep", 0.5f, 0.0f, 5.0f);
    g_leadFrac = ini_float("lead_max_fraction", 0.5f, 0.0f, 2.0f);
    g_leadIcptMax = ini_float("lead_intercept_max_m", 15.0f, 0.0f, 100.0f) * WORLD_SCALE;
    g_leadOwn = ini_float("lead_own_speed_mps", 4.0f, 0.5f, 50.0f) * WORLD_SCALE;
    g_chaseMoving = ini_int("chase_moving", 1);                               /* gem_melee 0.1.34-g1: no stop beside a target that moves past */
    g_movingSpeed = ini_float("moving_speed_mps", 1.0f, 0.1f, 20.0f) * WORLD_SCALE;
    g_swingInf = ini_int("swing_infantry", 1);                                /* gem_melee 0.1.34-g1: the aim status is answered for an infantry target in reach and in front */
    g_swingFace = ini_float("swing_infantry_min_facing", 0.8f, -2.0f, 1.0f);
    g_frontDeg = ini_float("hull_melee_front_deg", 60.0f, 0.0f, 90.0f);       /* gem_melee 0.1.34-g2: the aim status is answered only for a part in front of the unit */
    if (g_frontDeg > 0.0f && g_frontDeg < 10.0f) g_frontDeg = 10.0f;
    {   /* the angle's cosine by its series, its sine from that: no C runtime math call (the dll imports none); under 3e-5 off up to 90 degrees */
        float x = g_frontDeg * 0.017453293f, x2 = x * x;
        g_frontCos = 1.0f - x2 / 2.0f + x2 * x2 / 24.0f - x2 * x2 * x2 / 720.0f + x2 * x2 * x2 * x2 / 40320.0f;
        if (g_frontCos < 0.0f) g_frontCos = 0.0f;
        g_frontSin = __builtin_sqrtf(1.0f - g_frontCos * g_frontCos);
    }
    g_turnDeg = ini_float("hull_melee_turn_first_deg", 20.0f, 0.0f, 90.0f);   /* gem_melee 0.1.34-g4: on the engine's status 7 the answer waits until the unit faces the target */
    if (g_turnDeg > 0.0f && g_turnDeg < 5.0f) g_turnDeg = 5.0f;
    {   /* the cosine by its series, as above */
        float x = g_turnDeg * 0.017453293f, x2 = x * x;
        g_turnCos = 1.0f - x2 / 2.0f + x2 * x2 / 24.0f - x2 * x2 * x2 / 720.0f + x2 * x2 * x2 * x2 / 40320.0f;
        if (g_turnCos < 0.0f) g_turnCos = 0.0f;
    }
    g_clearLine = ini_int("hull_melee_clear_fire_line", 0);                    /* gem_melee 0.1.34-g2: 0 = a fire line the engine reports blocked stays blocked */
    g_pcMax = ini_float("player_charge_max_m", 0.0f, 0.0f, 2000.0f) * WORLD_SCALE;   /* gem_melee 0.1.41-g5: 0 = any target the unit has (0.1.40 / 0.1.41: 50 m fixed) */
    g_pcMeleeOnly = ini_int("player_charge_melee_only", 1);                   /* gem_melee 0.1.41-g5: melee-only units without the priority prop / tag charge too */
    g_pcDiagMax = ini_int("player_charge_diag", 300);                         /* gem_melee 0.1.41-g5: refused player charges in the log (lines per mission since 0.1.59-g2; 0 = off) */
    if (g_pcDiagMax < 0) g_pcDiagMax = 0;
    g_pcDiagHold = ini_int("player_charge_diag_hold", 20);                    /* gem_melee 0.1.59-g2: of those, 'hold position' lines per mission (they filled the whole budget in 20 s) */
    if (g_pcDiagHold < 0) g_pcDiagHold = 0;
    g_pApproach = ini_int("player_approach", 0);                              /* gem_melee 0.1.59-g2: a player's ranged-stance unit in free move walks to weapon range (off by default: Gustavo, Dec 28 2026, ranged fauna are not to move on their own) */
    ini_str("player_approach_props", "fauna_main", g_pApProps, sizeof g_pApProps);
    g_pApProps[sizeof g_pApProps - 1] = 0;
    g_pApFactor = ini_float("player_approach_range_factor", 0.85f, 0.1f, 1.0f);
    g_pNoFollow = ini_int("player_hunt_no_follow", 1);                        /* gem_melee 0.1.59-g2: the squad follow leaves a hunting member alone */
    g_swingTrace = ini_int("swing_trace", 0);                                 /* gem_melee 0.1.34-g3: every melee swing of a vehicle-brain unit and what the unit did after it, in the log (nothing is changed) */
    ini_str("swing_trace_anim_tag", "melee_sync_anm_is_playing", g_swingTag, sizeof g_swingTag);
    if (g_chaseMode > 7) g_chaseMode = 2;
    g_recede = ini_float("retreat_speed_mps", 0.3f, 0.0f, 20.0f) * WORLD_SCALE;
    g_smooth = ini_int("smooth_repath", 1);
    g_halt = ini_int("chassis_halt", 1);                                     /* gem_melee 0.1.28 */
    ini_str("chassis_halt_tags", "chassis_halt", g_haltTagStr, sizeof g_haltTagStr);
    g_logChase = ini_int("log_chase", 1);
    g_wantPriority = ini_int("weapon_priority", 1);
    ini_str("prop_prioritize_melee", "ai_prioritize_melee", g_propMelee, sizeof g_propMelee);
    ini_str("prop_prioritize_ranged", "ai_prioritize_ranged", g_propRanged, sizeof g_propRanged);
    g_propMelee[sizeof g_propMelee - 1] = 0; g_propRanged[sizeof g_propRanged - 1] = 0;

    g_okWeapons = find_weapon_layout();
    if (!g_okWeapons) { logf_("melee weapon test               OFF (engine code not recognised) - nothing to do"); return 0; }   /* gem_melee: int return */
    logf_("melee weapon = weapon whose item carries the tag \"%s\"", g_meleeTag);
    if (g_meleeTag2Len) logf_("                or the vehicle weapon tag \"%s\"", g_meleeTag2);

    /* 0.5.0: humans are not touched (infantry melee = GEM MeleeStance); nothing is hooked on human states */
    logf_("humans                         not touched (0.5.0: fight distance multiplier removed, infantry melee = GEM MeleeStance)");
    logf_("infantry at a hull             %s (0.1.49): a melee weapon within %.2f m of a vehicle's hull is in range of it", g_infHull > 0.0f && g_hullMelee && g_wantHold ? "ON" : "off", g_infHull / WORLD_SCALE);
    logf_("infantry at a wide walker      %s (0.1.49): prop '%s' in range at %.2f m from its centre", g_infHull > 0.0f && g_hullMelee && g_wantHold && g_wideReach > 0.0f && g_wideProp[0] ? "ON" : "off", g_wideProp, g_wideReach / WORLD_SCALE);

    /* simulation (every exe): vehicles / fauna. Needs the weapon list found by the weapon finder. */
    if (!wantVehicle) logf_("vehicle melee chase            off (ini)");
    else if (!o_wlistBeg && !find_weapons()) logf_("vehicle melee chase            OFF (weapon list not found)");
    else {
        int found = find_vehicle();
        /* the priority props are set up before the tick hook goes live (vs_tick reads g_okPriority) */
        /* the priority finder also gives the weapon range getter and the record's entity, which the close-combat
           chase (contact radius, lead, pursuit) needs; it runs even when the props are off in the ini */
        int prio = found && find_priority();
        g_okClose = prio;
        g_okPriority = prio && g_wantPriority;
        /* 0.5.4: the priority entity tags (vs_tick reads o_entTags, so before the hook goes live); not found = props only */
        int prioTags = g_okPriority && find_entity_tags();
#ifndef FX_TEST
        if (prioTags) core_ent_has_tag = ent_has_tag;                  /* gem_melee 0.1.24: pen reads shield arcs with it */
        if (prio) core_def_has_prop = ent_def_has_prop;                /* gem_melee 0.1.31: stance's [Jump] VehicleSkipProps */
#endif
        if (found && g_chaseMode >= 0 && !find_run_mode()) o_modeSlot = 0;
        g_okVehicle = found && install_vehicle();
        if (!g_okVehicle) g_okPriority = g_okClose = 0;
        if (g_okVehicle && g_okClose && g_vtCircle && find_follow()) {   /* gem_melee 0.1.59-g2 player hunt: the squad follow's IsFollower call (needs the player charge) */
            if (!redirect_call(g_folSite, (void *)fol_wrap, (void **)&g_folOrig, "player hunt: squad follow IsFollower", (void *)g_isFollower)) { g_folOrig = NULL; logf_("player hunt: follow handler call not redirected - a member's charge is replaced by its walk back to the formation"); }
        }
        if (g_okVehicle) logf_("vehicle melee chase            ON (re-path when the goal moves %.0f%% of the distance, %.1f..%.1f m; checked every %u ms, %u ms within %.0f m%s)",
                               g_repathFrac * 100, g_repathMin / WORLD_SCALE, g_repathMax / WORLD_SCALE, g_repathMs, g_repathMsClose, g_closeRange / WORLD_SCALE,
                               g_smooth && g_finishSub ? ", smooth" : "");
        if (g_okVehicle && g_okClose) logf_("melee close combat             ON (goal radius %.0f%% of melee reach, lead %.2f s / max %.1f m, pursue retreating targets %s)",
                               g_contact * 100, g_leadSec, g_leadMax / WORLD_SCALE, g_pursue ? "on" : "off");
        else if (g_okVehicle) logf_("melee close combat             OFF (weapon range getter not found)");
        if (g_okVehicle && g_okClose) logf_("melee chase always             %s", g_chaseAlways ? "ON (melee units chase until the target is inside 90% of their reach)" : "off (ini)");
        if (g_okVehicle && g_okClose) {                                     /* gem_melee 0.1.34-g1 */
            if (g_leadIcpt) logf_("melee lead: meeting point      ON (the time the unit needs to meet the target, at most %.1f s and %.1f x the time the target kept its heading, never under %.2f s; the lead is at most %.0f%% of the distance and %.1f m; own speed at least %.1f m/s)",
                                  g_leadIcptSec, g_leadKeep, g_leadSec, g_leadFrac * 100, g_leadIcptMax / WORLD_SCALE, g_leadOwn / WORLD_SCALE);
            else logf_("melee lead: meeting point      off (ini: lead_intercept=0): lead %.2f s / max %.1f m, as 0.1.34", g_leadSec, g_leadMax / WORLD_SCALE);
            logf_("melee chase moving targets     %s", g_chaseMoving ? "ON (a target moving past in reach does not stop the approach; only one that stands or comes to the unit does)" : "off (ini: chase_moving=0)");
        }
        if (g_okVehicle && g_okClose && g_wantHold) {
            g_okHold = find_hold() && install_hold();
            logf_("hold ranged fire in melee      %s", g_okHold ? "ON (non-melee weapons of a melee unit hold while the target is inside melee reach)" : "OFF (engine code not recognised)");
        } else if (g_okVehicle && !g_wantHold) logf_("hold ranged fire in melee      off (ini)");
        if (g_okVehicle && g_okClose) {                                     /* gem_melee 0.1.34-g1: after install_contact (it finds the aim status function); until this ran, reach is measured from the unit's origin */
            find_aim_pos();
            core_hull_shapes = g_aimReach != 0;
            if (g_aimReach) core_melee_origin = unit_melee_origin;
            logf_("melee swing at infantry        %s", !g_swingInf ? "off (ini: swing_infantry=0)" : !(g_astOrig && g_hullMelee) ? "OFF (needs the hull melee aim status hook: hull_melee=1, hold_ranged_in_melee=1)"
                  : "ON (an infantry target inside the weapon's range and in front of the unit: the aim status is answered, the weapon fires without waiting for the aim to settle)");
            if (g_swingInf && g_astOrig && g_hullMelee) logf_("melee swing at infantry        facing: swing_infantry_min_facing %.2f%s", g_swingFace, g_swingFace > -1.5f ? "" : " (no test)");
            if (g_astOrig && g_hullMelee) {                                 /* gem_melee 0.1.34-g2 */
                if (g_frontDeg > 0.0f) logf_("hull melee fire: front only    ON (hull_melee_front_deg %.0f: the aim status is answered only when a part of the target lies in front of the unit and in reach; behind or beside it the unit has to turn first)", g_frontDeg);
                else logf_("hull melee fire: front only    off (ini: hull_melee_front_deg=0): answered whatever the unit's heading, as 0.1.34");
                if (g_turnDeg > 0.0f) logf_("hull melee fire: turn first    ON (hull_melee_turn_first_deg %.0f: while the engine's aim status is 7 - it is about to turn the unit to its target - the status is answered only when the unit faces the target's origin within that angle; a part of the target in front is not enough)", g_turnDeg);
                else logf_("hull melee fire: turn first    off (ini: hull_melee_turn_first_deg=0): a part of the target in front is enough, as 0.1.34-g3");
                logf_("hull melee fire: fire line     %s", g_clearLine ? "a blocked fire line is answered clear for a forced status (ini: hull_melee_clear_fire_line=1, as 0.1.34)"
                                                                       : "the engine's own (a blocked fire line stays blocked)");
            }
            find_shots();                                                   /* gem_melee 0.1.34-g3: after find_aim_pos (the aim bone's heading) */
        }
        if (g_okVehicle) {
            if (g_chaseMode < 0) logf_("chase run mode                 off (ini)");
            else if (o_modeSlot) logf_("chase run mode                 ON (movement mode %d while chasing)", g_chaseMode);
            else logf_("chase run mode                 OFF (engine code not recognised)");
        }
        else logf_("vehicle melee chase            OFF (engine code not recognised)");
        if (!g_wantPriority) logf_("weapon priority props          off (ini)");
        else if (g_okPriority) {
            logf_("weapon priority props          ON (props \"%s\" / \"%s\")", g_propMelee, g_propRanged);
            if (prioTags) logf_("weapon priority entity tags    ON (entity +0x%X; tag \"%s\" > tag \"%s\" > prop \"%s\" > prop \"%s\")",
                                o_entTags, g_propMelee, g_propRanged, g_propMelee, g_propRanged);
            else logf_("weapon priority entity tags    OFF (entity tag list not found) - def props only");
        }
        else logf_("weapon priority props          OFF (engine code not recognised)");
        if (g_okVehicle) install_halt();                                  /* gem_melee 0.1.28: needs o_entTags (find_entity_tags) */
    }
    if (g_okVehicle) logf_("simulation change: every player of a multiplayer match needs this DLL");
    return g_okVehicle;                                                 /* gem_melee: chase module ON = vehicle part installed */
}

#endif /* FX_TEST */
