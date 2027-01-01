/* GEM Fauna - startup
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 * ini, the finder/installer sequence (init) and DllMain. No dbghelp proxy: the Indomitus launcher
 * injects the DLL by name (any name works).
 */

#ifndef FX_TEST
static void init(HMODULE self)
{
    g_self = self;
    GetModuleFileNameW(self, g_dir, MAX_PATH);
    wchar_t *bs = wcsrchr(g_dir, L'\\'); if (bs) *bs = 0;
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(NULL, exe, MAX_PATH);
    wchar_t *en = wcsrchr(exe, L'\\'); en = en ? en + 1 : exe;
    if (_wcsnicmp(en, L"call_to_arms", 12)) return;
    if (!ini_int("enabled", 1)) return;
    g_logfile = ini_int("log", 1); g_console = ini_int("console", 0); g_verbose = ini_int("verbose", 1);
    if (g_logfile) { wchar_t lp[MAX_PATH]; wcscpy(lp, g_dir); wcscat(lp, FX_LOG); g_log = _wfopen(lp, L"w"); }
    if (g_console) { AllocConsole(); SetConsoleTitleA(FX_NAME); freopen("CONOUT$", "w", stdout); }
    if (!get_sections()) { logf_("not a PE I understand"); return; }
    logf_(FX_NAME " " FX_VERSION " loaded into %ls (timestamp %08X)", en, g_timestamp);
    if (ini_int("crash_log", 1)) {
        if (AddVectoredExceptionHandler(1, fx_veh)) logf_("crash log                      ON (fatal exceptions are written here)");
        install_exit_hooks();
    }

    int wantUi = ini_int("fauna_ui", 1);
    ini_str("fauna_prop", "fauna_main", g_faunaProp, sizeof g_faunaProp);
    ini_str("hp_bar_name", "bar_health", g_barName, sizeof g_barName);
    ini_str("hp_text_name", "txt_health", g_txtName, sizeof g_txtName);
    ini_str("hp_panel_name", "pnl_health", g_pnlName, sizeof g_pnlName);
    ini_str("stamina_bar_name", "bar_stamina", g_stBarName, sizeof g_stBarName);
    ini_str("stamina_text_name", "txt_stamina", g_stTxtName, sizeof g_stTxtName);
    ini_str("stamina_panel_name", "pnl_stamina", g_stPnlName, sizeof g_stPnlName);
    ini_str("fauna_hide_in_vehicle_panel", "pnl_speed", g_faunaHide, sizeof g_faunaHide);
    ini_str("fauna_default_icon", "soldier", g_faunaIconDefault, sizeof g_faunaIconDefault);
    g_wantSqSel = ini_int("fauna_squad_select", 1);
    g_wantElect = ini_int("fauna_squad_elect", 1);
    g_wantPace  = ini_int("fauna_squad_pace", 1);
    g_wantFormation = ini_int("fauna_squad_formation", 1);
    g_formationRadiusCm = ini_int("fauna_formation_radius_cm", 150);
    if (g_formationRadiusCm < 50) g_formationRadiusCm = 50; if (g_formationRadiusCm > 1500) g_formationRadiusCm = 1500;
    g_uiDebug   = ini_int("ui_debug", 0);
    g_wantSprint = ini_int("fauna_double_click_sprint", 1);
    g_wantHeadIcon = ini_int("fauna_head_icon", 1);
    g_wantIconHeight = ini_int("icon_height", 1);
    {
        char v[256]; v[0] = 0; ini_str("icon_height_prop", g_ihPrefix, v, sizeof v); v[sizeof v - 1] = 0;
        for (char *c = v; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
        if (v[0] && strlen(v) < sizeof g_ihPrefix && strncmp(v, IH_NAME_PREFIX, sizeof IH_NAME_PREFIX - 1)) strcpy(g_ihPrefix, v);
        else logf_("icon height: icon_height_prop \"%s\" refused (1-31 characters, not starting with " IH_NAME_PREFIX "): using \"%s\"", v, g_ihPrefix);
        g_ihPrefixLen = strlen(g_ihPrefix);
        int d = ini_int("icon_height_default", 80);
        g_ihDefault = (float)(d < 0 ? 0 : d > IH_MAX ? IH_MAX : d);
    }
    g_wantFaunaSprint = ini_int("fauna_sprint", 1);
    g_sprintDebug = ini_int("fauna_sprint_debug", 0);
    g_wantDcView = ini_int("fauna_dc_hud", 1);
    g_wantStaminaBar = ini_int("fauna_stamina_bar", 1);              /* 0.14.8: read again - 0.14.x looked the key up and did nothing with it */
    g_wantContact = ini_int("fauna_dc_contact", 1);
    g_contactObjects = ini_int("fauna_dc_crush_objects", 1) != 0;    /* 0.14.8: 0 or 1 (2, "every object", is gone: it walked through walls) */
    g_wantKeepCollider = ini_int("fauna_keep_collider", 1);
    g_wantDcTrace = ini_int("fauna_dc_trace", 0);                    /* 0.14.8: off by default */
    {
        char v[16]; ini_str("fauna_dc_pather", "own", v, sizeof v);
        for (char *c = v; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
        g_dcPather = !strcmp(v, "off") || !strcmp(v, "0") ? DCP_OFF : !strcmp(v, "human") ? DCP_HUMAN : DCP_OWN;
    }
    g_wantAllyContact = ini_int("fauna_ai_ally_contact", 0);
    g_allyVehicles = ini_int("fauna_ai_ally_contact_vehicles", 0);
    g_wantDodge = ini_int("fauna_dodge", 1);
    g_dodgeMargin = ini_int("fauna_dodge_size_margin", 1);
    if (g_dodgeMargin < 0) g_dodgeMargin = 0;
    g_dodgeDefSize = ini_int("fauna_dodge_default_size", 2);
    g_dodgeVehSize = ini_int("fauna_dodge_vehicle_size", 3);
    g_dodgeTankSize = ini_int("fauna_dodge_tank_size", 4);
    g_dodgeAllies = ini_int("fauna_dodge_allies", 0);
    ini_str("fauna_dodge_never_prop", g_dodgeNeverProp, g_dodgeNeverProp, sizeof g_dodgeNeverProp);
    g_fleeMinSize = ini_int("fauna_soldier_flee_min_size", 3);
    if (g_fleeMinSize < 1) g_fleeMinSize = 1; if (g_fleeMinSize > DODGE_SIZES + 1) g_fleeMinSize = DODGE_SIZES + 1;
    g_wantFsmWeapons = ini_int("fauna_fsm_weapons", 1);
    g_fsmWeaponsDebug = ini_int("fauna_fsm_weapons_debug", 0);
    g_wantKillMan = ini_int("fauna_kill_as_man", 1);
    g_killManMaxSize = ini_int("fauna_kill_as_man_max_size", 3);
    if (g_killManMaxSize < 0) g_killManMaxSize = 0; if (g_killManMaxSize > DODGE_SIZES) g_killManMaxSize = DODGE_SIZES;
    ini_str("fauna_size_prop", g_sizePropPrefix, g_sizePropPrefix, sizeof g_sizePropPrefix);
    g_wantVault = ini_int("fauna_vault", 1);
    ini_str("fauna_vault_prop", g_vaultProp, g_vaultProp, sizeof g_vaultProp);
    ini_str("fauna_vault_profile", g_vaultProfile, g_vaultProfile, sizeof g_vaultProfile);
    g_vaultMaxSize = ini_int("fauna_vault_max_size", 2);
    if (g_vaultMaxSize < 0) g_vaultMaxSize = 0; if (g_vaultMaxSize > DODGE_SIZES) g_vaultMaxSize = DODGE_SIZES;
    g_vaultLog = ini_int("fauna_vault_log", 1);
    g_wantFootIk = ini_int("footik", 1);
    ini_str("dc_health_icon", g_dcHpIcon, g_dcHpIcon, sizeof g_dcHpIcon);
    ini_str("dc_stamina_icon", g_dcStIcon, g_dcStIcon, sizeof g_dcStIcon);
    ini_str("dc_vehicle_icon_1", g_dcFuelIcon, g_dcFuelIcon, sizeof g_dcFuelIcon);
    ini_str("dc_vehicle_icon_2", g_dcSpeedIcon, g_dcSpeedIcon, sizeof g_dcSpeedIcon);
    int wantBandage = ini_int("fauna_bandage", 1);
    g_bandagePct = ini_int("fauna_bandage_heal_percent", 15);
    if (g_bandagePct < 1) g_bandagePct = 1; if (g_bandagePct > 100) g_bandagePct = 100;
    g_wantAutoBandage = ini_int("fauna_auto_bandage", 1);
    {
        char v[256]; v[0] = 0; ini_str("fauna_auto_bandage_who", "all", v, sizeof v); v[sizeof v - 1] = 0;
        for (char *c = v; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
        g_autoWho = !strcmp(v, "no_direct_control") ? AB_NO_DIRECT : AB_ALL;
        if (g_autoWho == AB_ALL && strcmp(v, "all")) logf_("auto bandage: fauna_auto_bandage_who \"%s\" not known (all / no_direct_control; \"legacy\" is gone since 0.14.8): using all", v);
    }
    g_autoBelowPct = ini_int("fauna_auto_bandage_below", 50);
    if (g_autoBelowPct < 1) g_autoBelowPct = 1; if (g_autoBelowPct > 99) g_autoBelowPct = 99;
    g_autoCooldownS = ini_int("fauna_auto_bandage_cooldown", 10);
    if (g_autoCooldownS < 1) g_autoCooldownS = 1; if (g_autoCooldownS > 600) g_autoCooldownS = 600;
    g_wantResupply = ini_int("fauna_resupply_heal", 1);
    g_rsCost = ini_int("fauna_resupply_heal_cost", 1);
    if (g_rsCost < 1) g_rsCost = 1; if (g_rsCost > 1000) g_rsCost = 1000;      /* at 0 the button of a squad with nothing else to pay for would be grey */
    g_healEventSecs = ini_int("fauna_healing_event_seconds", 3);
    if (g_healEventSecs < 0) g_healEventSecs = 0; if (g_healEventSecs > 60) g_healEventSecs = 60;
    ini_str("fauna_healing_event_start", "start_healing", g_healEventStart, sizeof g_healEventStart);
    ini_str("fauna_healing_event_stop", "stop_healing", g_healEventStop, sizeof g_healEventStop);

    g_okFauna = find_tag_ctor() && find_prop_cond();
    if (!g_okFauna) { logf_("fauna                          OFF (engine code not recognised)"); return; }
    g_tagCtorCStr(g_tagFaunaBuf, g_faunaProp);
    logf_("fauna: tag \"%s\" id %016llX", g_faunaProp, (unsigned long long)TAG_ID(g_tagFaunaBuf));
    logf_("fauna                          ON (prop \"%s\")", g_faunaProp);

    /* simulation: game, editor and server alike - every multiplayer peer must run this DLL */
    if (g_wantElect) {
        g_okElect = find_squad_select() && find_squad_elect() && install_squad_elect();
        logf_("fauna squads get a leader       %s", g_okElect ? "ON (like infantry squads)" : "OFF (engine code not recognised)");
        if (g_okElect && g_wantFormation) {
            g_okFormation = find_follow() && install_follow();
            if (g_okFormation) logf_("fauna squad members keep formation ON (slot radius %d cm)", g_formationRadiusCm);
            else logf_("fauna squad members keep formation OFF (engine code not recognised)");
        } else if (g_okElect) logf_("fauna squad formation          off (ini)");
    } else logf_("fauna squads get a leader       off (ini)");

    /* walk/run (simulation): squad pace needs the squad offsets above; the double-click sprint does not */
    if (!g_okElect) g_wantPace = 0;
    if (g_wantPace || g_wantSprint || g_wantFaunaSprint) {
        g_okPace = find_squad_pace() && redirect_call(g_mcSite, (void *)fx_move_change, NULL, "squad pace (order)")
                                     && redirect_call(g_giveSite, (void *)fx_move_give, NULL, "squad pace (give)");
        if (!g_okPace) logf_("fauna walk/run (squad pace, double-click sprint) OFF (engine code not recognised)");
        else {
            logf_("fauna squad members match the leader's pace %s", g_wantPace ? "ON (walk/run)" : "off (ini / no squad leaders)");
            logf_("fauna double-click run sprints  %s", !g_wantSprint ? "off (ini)" : g_sprintMode >= 0 ? "ON" : "OFF (mode table not recognised)");
        }
    } else logf_("fauna walk/run (squad pace, double-click sprint) off (ini)");

    /* sprint (simulation): the foot chassis keeps a fauna's sprint request - double-click run, Shift in direct control */
    if (!g_wantFaunaSprint) logf_("fauna sprint                   off (ini)");
    else {
        g_okFaunaSprint = find_fauna_sprint() && install_fauna_sprint();
        if (!g_okFaunaSprint) logf_("fauna sprint                   OFF (engine code not recognised)");
        else logf_("fauna sprint                   ON (Shift in direct control%s; stamina limits it)%s",
                   g_okPace ? ", double-click run" : "; double-click run OFF: move order hook missing", g_sprintDebug ? " - sprint debug log on" : "");
    }

    /* simulation: a direct-controlled foot fauna walks into soldiers and the objects its pather class can crush instead
       of being pushed back like a soldier */
    if (!g_wantContact) logf_("fauna direct-control contact   off (ini)");
    else {
        g_okContact = ((g_vtFoot && g_footManualOff) || find_fauna_sprint()) && find_contact();
        if (g_okContact) { find_crush_info(); g_okContact = install_contact(); }    /* 0.14.8: the can_crush rule is read before the step is hooked */
        logf_("fauna direct-control contact   %s%s", !g_okContact ? "OFF (engine code not recognised, or the hooks did not install)"
              : g_dcPather == DCP_OFF ? "ON (no soldier collision step: moves like under AI, terrain grid only)"
              : !g_contactObjects ? "ON (walks into soldiers: ram; objects push back - ini)"
              : g_okCrushInfo ? "ON (walks into soldiers: ram, and into the objects its pather class can crush; the others push back)"
              : "ON (walks into soldiers and EVERY object: the can_crush rule was not recognised)",
              !g_okContact || g_dcPather == DCP_OFF ? "" : g_dcPather == DCP_OWN ? " - obstacles: the fauna's own pather class" : " - obstacles: soldier pather class (ini)");
    }
    /* the contact step's candidate handler and collider filter: the keep-collider cross-check and the contact trace */
    if (g_wantKeepCollider || g_wantDcTrace) find_contact_cands();
    /* 0.14.6, simulation: the foot chassis replaces a unit's collider profile by "human_tpc" / "human" on every change of
       the control mode - a fauna keeps its own, so the engine's contact code sees it as what its def says */
    if (!g_wantKeepCollider) logf_("fauna keeps its collider       off (ini: a fauna on a foot chassis becomes \"human_tpc\" / \"human\" for the collider filter once it was in direct control)");
    else {
        int found = ((g_vtFoot && g_footEntOff) || find_fauna_sprint()) && find_keep_collider();
        g_okKeepCollider = found && install_keep_collider();
        logf_("fauna keeps its collider       %s", g_okKeepCollider ? "ON (direct control no longer replaces a fauna's collider profile by the soldier one: contact with soldiers, objects and other units as its own profile says)"
              : found ? "OFF (hook did not install)" : "OFF (engine code not recognised)");
    }
    /* simulation: an AI-controlled fauna does not contact (ram / crush / push) allied units */
    if (g_wantAllyContact) logf_("fauna AI contact with allies   on (ini: engine behaviour)");
    else {
        g_okAlly = find_ally_filter() && install_ally_filter();
        if (g_okAlly && g_okCrushInfo) find_pair_volumes();   /* 0.14.1: the crush log reads the pair's two volumes */
        logf_("fauna AI contact with allies   %s", !g_okAlly ? "OFF (engine code not recognised - allies are still contacted)"
              : g_allyVehicles ? "skipped (soldiers and fauna; allied vehicles still contacted - ini)" : "skipped (soldiers, fauna and vehicles)");
    }
    /* diagnostics (0.14.4 - 0.14.6; off by default since 0.14.8): follow contact candidates with a fauna on either side
       through the engine's handler (read-only) */
    if (g_wantDcTrace) {
        int found = find_dc_trace();
        if (found) find_sim_flags();
        g_okTrace = found && install_dc_trace();
        logf_("fauna contact trace            %s", g_okTrace ? "ON (dc trace / ai trace lines: a fauna and a soldier or object, in either one's contact step - where the engine drops the pair)" : found ? "OFF (hooks did not install)" : "OFF (engine code not recognised)");
    } else logf_("fauna contact trace            off (ini)");
    logf_("fauna crush log                %s", !g_okCrushInfo ? "OFF (the can_crush rule was not recognised, or direct-control contact is off)"
          : g_okAlly ? "ON (objects a fauna touches or meets: props, obstacle type, cost for its pather class, the can_crush answer)"
          : "ON for the direct-control collision step only (fauna_ai_ally_contact=1: the contact pair is not hooked)");
    /* simulation: AI fauna get out of the way of bigger moving units (the vehicle brain's crush check, by size) */
    if (!g_wantDodge) logf_("fauna dodge bigger units       off (ini)");
    else {
        g_okDodge = find_dodge() && install_dodge();
        if (!g_okDodge) logf_("fauna dodge bigger units       OFF (engine code not recognised)");
        else logf_("fauna dodge bigger units       ON (props \"%s1..%d\"; threat = size >= own + %d; no size prop: fauna %d, tank %d, vehicle %d; %s; never: props \"%s\")",
                   g_sizePropPrefix, DODGE_SIZES, g_dodgeMargin, g_dodgeDefSize, g_dodgeTankSize, g_dodgeVehSize,
                   g_dodgeAllies ? "allies too" : (g_okAlly ? "allies only in direct control" : "allies too (ally check unavailable)"), g_dodgeNeverProp);
    }
    /* simulation: soldiers do not get out of the way of small fauna (the soldier crush scanner's threat test, by size) */
    if (g_fleeMinSize <= 1) logf_("soldiers and small fauna       off (ini: soldiers get out of the way of every fauna, as the engine does)");
    else {
        g_okFlee = find_soldier_flee() && install_soldier_flee();
        if (!g_okFlee) logf_("soldiers and small fauna       OFF (engine code not recognised - soldiers get out of the way of every fauna)");
        else logf_("soldiers and small fauna       ON (soldiers do not get out of the way of fauna with props \"%s1\"..\"%s%d\"; no size prop, bigger fauna and vehicles: as the engine does)",
                   g_sizePropPrefix, g_sizePropPrefix, g_fleeMinSize - 1);
    }

    /* simulation + statistics: a small fauna is booked as an infantry kill, not a vehicle kill - the unit's own kill
       counters and veterancy experience (kill credit) and the multiplayer statistics (casualty processor) */
    if (!g_wantKillMan || g_killManMaxSize < 1)
        logf_("small fauna count as infantry  off (ini: every fauna stays a vehicle kill, as the engine does)");
    else {
        g_okCreditFind = find_kill_credit();
        g_okKillMan = g_okCreditFind && install_kill_credit();
        g_okCasFind = find_kill_stats();
        g_okKillStats = g_okCasFind && install_kill_stats();
        logf_("small fauna count as infantry  %s (fauna with props \"%s1\"..\"%s%d\"; bigger fauna, fauna without a size prop and real vehicles stay vehicle kills)",
              g_okKillMan || g_okKillStats ? "ON" : "OFF", g_sizePropPrefix, g_sizePropPrefix, g_killManMaxSize);
        logf_("  veterancy (kill counter, experience) %s", g_okKillMan ? "ON (man counter, and the man experience instead of the vehicle one)"
              : g_okCreditFind ? "OFF (the kill credit hook did not install)" : "OFF (engine code not recognised)");
        logf_("  multiplayer statistics               %s", g_okKillStats ? "ON (infantry block: kills, ally kills and losses)"
              : g_okCasFind ? "OFF (the casualty statistics hook did not install)" : "OFF (engine code not recognised - the server/game counts them as vehicles)");
    }

    /* simulation: small fauna with the vault prop vault fences and low walls (obstacle types with {flag_vaultable}) as
       soldiers do - the path query is marked, vaultable types are judged with a soldier pather profile, the engine's own
       move order plays the chassis' vault animation */
    if (!g_wantVault || g_vaultMaxSize < 1 || !g_vaultProp[0])
        logf_("small fauna vault              off (ini)");
    else {
        int found = find_vault();
        g_okVault = found && install_vault();
        if (g_okVault)
            logf_("small fauna vault              ON (fauna with props \"%s\" and \"%s1\"..\"%s%d\" vault what pather profile \"%s\" vaults: obstacle types with {flag_vaultable}; needs a forward-moving vault animation (foot chassis: \"getover_middle\")%s)",
                  g_vaultProp, g_sizePropPrefix, g_sizePropPrefix, g_vaultMaxSize, g_vaultProfile, g_okVaultStep ? "; failed vaults are logged" : "");
        else logf_("small fauna vault              OFF (%s)", found ? "the hooks did not install" : "engine code not recognised, see the vault lines above");
    }

    /* simulation: foot fauna - the weapons no longer drive the unit's engine FSM (aim / fire / recoil / reload requests
       answered as for a unit without an FSM; legs, idle, death and script requests untouched) */
    if (!g_wantFsmWeapons) logf_("foot fauna weapons off the FSM off (ini: weapons keep driving the fauna's FSM, as the engine does)");
    else {
        g_okFsmWeapons = find_fsm_weapons() && install_fsm_weapons();
        logf_("foot fauna weapons off the FSM %s", g_okFsmWeapons
              ? "ON (eAimer::AimingState answers 3 for a fauna with an active FSM; eFsm::Request from eAimer / eBulletShooter / eThrowingShooter / eAmmo / eWeaponry answered 1 for it - the FSM only stands, walks, idles, dies)"
              : "OFF (engine code not recognised or hook not installed, see above)");
    }

    /* simulation, any unit: a model with foot markers ("footik_<leg>" bones) keeps its feet on the ground under each
       foot - the leg wrappers are turned right after the animation stage (0.17.0) */
    if (!g_wantFootIk) logf_("foot IK                        off (ini)");
    else {
        int found = find_footik();
        g_okFootIk = found && install_footik();
        if (g_okFootIk)
            logf_("foot IK                        ON (models with bones \"footik_<leg>\" + wrappers \"footik_<leg>_<n>\": joints turn up to %.0f deg at %.0f deg/s, a foot is moved up or down %.1f m at most (and %.0f%% of the leg); body more than %.1f m off the terrain = clip pose%s)",
                  g_fkCfg.max_angle * 57.29578, g_fkCfg.speed * 57.29578, g_fkCfg.max_reach / 20.0, g_fkCfg.max_reach_frac * 100.0, g_fkOffGround / 20.0, g_fkDebug ? "; debug lines on" : "");
        else logf_("foot IK                        OFF (%s)", found ? "the hooks did not install, see the line above" : "engine code not recognised, see the footik line above");
    }

    g_okVit = find_vitality();

    /* the stamina fields are found through the timer's direct SetStaminaMovementModeLimit call, which the vitality
       patch below redirects: look them up first (used by the UI later); 0.14.8: and which defs have a {Stamina} block */
    if (g_okVit && find_stamina_fields()) find_stamina_block();

    /* simulation, any unit: a vitality extender on a non-foot chassis no longer kills the game */
    if (!ini_int("vitality_any_chassis", 1)) logf_("vitality on any chassis        off (ini)");
    else if (find_vitality_chassis() && install_vitality_chassis()) logf_("vitality on any chassis        ON ({extender \"vitality\"} works with wheel/track/human_carrier chassis)");
    else logf_("vitality on any chassis        OFF (engine code not recognised)");

    /* simulation, single player and editor: a bandage double-clicked in a fauna inventory heals it */
    if (!wantBandage) logf_("fauna bandages                 off (ini)");
    else if (!g_okVit) logf_("fauna bandages                 OFF (health getters not found)");
    else {
        g_okBandage = find_bandage() && install_bandage();
        if (g_okBandage) logf_("fauna bandages                 ON (double-click a bandage in the inventory: +%d%% of max health)", g_bandagePct);
        else logf_("fauna bandages                 OFF (engine code not recognised)");
        /* AI-controlled fauna use a bandage by themselves when hurt (host side, same path as the double-click), and the
           interaction events start_healing / stop_healing around a bandage heal; both run from the vitality timer */
        if (g_okBandage) {
            int ev = g_healEventSecs > 0 && find_healing_event();
            int timer = (g_wantAutoBandage || ev) && find_bandage_auto() && install_bandage_auto();
            if (timer && g_wantAutoBandage && g_autoWho == AB_NO_DIRECT && !(g_pairChassisOff && g_chManualOff) && !(g_vtFoot && g_footManualOff))
                find_fauna_sprint();                                   /* the direct-control flag, when sprint and the ally filter are off */
            if (!timer) { g_ixCall = NULL; ev = 0; }                   /* a start without its stop would never end */
            g_okAutoBandage = timer && g_wantAutoBandage;
            if (!g_wantAutoBandage) logf_("fauna auto bandage             off (ini)");
            else if (g_okAutoBandage && g_autoWho == AB_ALL)
                logf_("fauna auto bandage             ON (every fauna below %d%% health uses one, every %d s at most; fauna_auto_bandage_who=all)", g_autoBelowPct, g_autoCooldownS);
            else if (g_okAutoBandage)
                logf_("fauna auto bandage             ON (fauna not in direct control below %d%% health use one, every %d s at most; fauna_auto_bandage_who=no_direct_control%s)", g_autoBelowPct, g_autoCooldownS,
                      (g_pairChassisOff && g_chManualOff) || (g_entChassisOff && g_footManualOff) ? "" : "; direct-control flag not found: direct-controlled fauna too");
            else logf_("fauna auto bandage             OFF (engine code not recognised)");
            if (g_healEventSecs <= 0) logf_("fauna healing events           off (ini)");
            else if (ev) logf_("fauna healing events           ON (interaction \"%s\" on a bandage heal, \"%s\" %d s later)", g_healEventStart, g_healEventStop, g_healEventSecs);
            else logf_("fauna healing events           OFF (engine code not recognised)");
        }
    }

    /* conquest army page (game only): Resupply also heals the fauna of a squad - the engine heals soldiers for free when the
       page opens and nobody at Resupply */
    if (!g_wantResupply) logf_("conquest resupply heals fauna  off (ini)");
    else if (!g_okVit) logf_("conquest resupply heals fauna  OFF (health getters not found)");
    else {
        int found = find_resupply();
        g_okResupply = found > 0 && install_resupply();
        if (g_okResupply && g_rsCost) logf_("conquest resupply heals fauna  ON (to full health, %d ammo per wounded fauna of any size, part of the squad's price)", g_rsCost);
        else if (g_okResupply) logf_("conquest resupply heals fauna  ON (to full health, for free: the price hook did not install; a button with nothing else to pay for stays grey)");
        else logf_("conquest resupply heals fauna  %s", found < 0 ? "not in this exe (no campaign page: editor, server)" : found ? "OFF (the hook did not install)" : "OFF (engine code not recognised)");
    }

    /* local: HUD (game and editor; the server has no GUI) */
    if (!wantUi) logf_("fauna UI                       off (ini)");
    else if (!g_okVit) logf_("fauna UI                       OFF (health getters not found)");
    else {
        g_okUi = find_ui() && install_ui();
        logf_("fauna UI (hp bar, squad strip) %s", g_okUi ? "ON" : "OFF (engine code not recognised / no GUI in this exe)");
        if (g_okUi) logf_("fauna stamina bar              %s", !g_wantStaminaBar ? "off (ini: no stamina bar or stamina row for any fauna)"
                          : !g_stamMaxOff ? "OFF (vitality stamina fields not recognised)"
                          : g_stamBlockOk ? "ON (only for fauna whose def has a vitality {Stamina} block)"
                          : "ON (every fauna with stamina above 0: the {Stamina} block layout was not recognised)");
        if (g_okUi && g_wantDcView) {
            g_okDcView = find_dcview() && install_dcview();
            logf_("fauna direct-control HUD        %s", g_okDcView ? "ON (health, and stamina where the stamina bar shows, instead of fuel + speed)" : "OFF (engine code not recognised)");
        } else if (g_okUi) logf_("fauna direct-control HUD        off (ini)");
        if (g_okUi && g_wantHeadIcon) {
            g_okHeadIcon = g_okIcons && find_head_icon() && install_head_icon();          /* needs the engine string assign (icon finders) */
            logf_("fauna over-head icon prop        %s", g_okHeadIcon ? "ON (def prop \"icon_<name>\" replaces the marker of any non-human)" : "OFF (engine code not recognised)");
        } else if (g_okUi) logf_("fauna over-head icon prop        off (ini)");
        if (g_okUi && g_wantSqSel) {
            g_okSqSel = (g_sqSelSite || find_squad_select()) && install_squad_select();
            logf_("fauna squads select their leader %s", g_okSqSel ? "ON (box select, like human squads)" : "OFF (engine code not recognised)");
        } else if (g_okUi) logf_("fauna squads select their leader off (ini)");
    }

    /* local, display only: the over-head marker of a non-human unit sits iconheight_<N> units above its origin instead
       of the engine's 80 (game and editor; the server has no such code). Needs only the def props found above. */
    if (!g_wantIconHeight) logf_("over-head icon height            off (ini)");
    else {
        const char *why = find_icon_height();
        g_okIconHeight = !why && install_icon_height();
        if (g_okIconHeight) logf_("over-head icon height            ON (def prop \"%s<N>\" = N units above the origin; every other unit %g)", g_ihPrefix, (double)g_ihDefault);
        else if (g_ihTaken) logf_("over-head icon height            OFF (the height add is already patched by another dll, call at exe+0x%llX - nothing changed)", EXE_OFF(g_ihTaken));
        else logf_("over-head icon height            OFF (%s)", why ? why : "not patched, see the line above");
    }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        init(h);
    } else if (reason == DLL_PROCESS_DETACH) {
        logf_("DLL detach (%s)", reserved ? "process is terminating" : "FreeLibrary");
    }
    return TRUE;
}
#endif /* FX_TEST */
