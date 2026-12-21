/* GEM Fauna - contact of foot-chassis fauna: direct control, the collider profile, allies
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own (after sprint.c).
 *
 * Under AI a fauna on a foot chassis follows its path and walks into whatever stands on it; the physics contact between
 * the two entities then does the crushing / ramming ({on contact} in the mod's scripts), as for any vehicle-class unit.
 * Three things in the engine keep that from working for a fauna. This file undoes them (simulation, every exe; every
 * multiplayer peer needs the same settings):
 *
 * 1. The direct-control collision step (fauna_dc_contact, fauna_dc_pather, fauna_dc_crush_objects).
 *    In direct control the foot chassis moves through eChassisFoot::ManualSimulation, which - as for a soldier - runs a
 *    "human_tpc" collision step before every move: it queries the scene around the target point (mask 0x2013402) and
 *    pushes the target back out of every volume the unit would overlap. A driven fauna stopped at the edge of every
 *    soldier, fence or crate and never touched them. The step (found by its "human_tpc" class and its query mask) is
 *    wrapped; while it runs for a fauna in direct control
 *      - its pather class lookup answers the fauna's OWN class (the one its obstacleID gives, the class its AI path
 *        uses) instead of the soldier class;
 *      - its volume test reports "no overlap" for the volumes of a soldier, and of an object the fauna's pather class
 *        can crush by the engine's own {if can_crush} rule (Interaction::eCondition_Can_Crush, read at start-up): the
 *        object does not carry the flags 0x18000, and  obstacle type of the object . cost[pather class of the fauna]
 *        is below 100000 (a -1 in set/registry/obstacles.reg), or the fauna's profile is a BattleCrusher and the type
 *        has flag_crush_in_battle. Everything else pushes back as the engine does it for a soldier.
 *    The fauna then walks into those, and the engine's contact does the rest. Static terrain and buildings are not part
 *    of this step: the chassis tests the pather class at the target first, the same grid the AI path uses.
 *
 * 2. The collider profile (fauna_keep_collider).
 *    eChassisFoot's control-mode handler (a vtable slot, called by the chassis' SetManual whenever the manual-control
 *    mode changes) looks a collider profile up by NAME - "human_tpc" in manual control, "human" otherwise - and writes it
 *    to the entity. A fauna that was taken into direct control once was a "human" for the collider filter from then on
 *    (CollideWith bush / mine.ap only): no contact pair with a soldier, a construction, a tree or another fauna, driven
 *    or back under AI. The handler is hooked; a fauna gets the profile it had before the call back after it. Soldiers
 *    are not touched, and everything else the handler does stays.
 *
 * 3. Allies (fauna_ai_ally_contact, fauna_ai_ally_contact_vehicles).
 *    The contact pair of a fauna that is NOT in direct control and an allied actor (relation 2, the engine's own
 *    "friendly" value) is dropped; the engine does that for an AI vehicle against an allied soldier only. Units in
 *    direct control still contact everything.
 *
 * In the log: "contact:" (the first things a driven fauna walks into, is pushed back by, touches), "crush:" (once per
 * object: props, obstacle type, the cost for the fauna's class, the can_crush answer, whether contact events are sent),
 * "collider:" (the kept profile), "ally contact:". The contact trace (fauna_dc_trace, off by default) follows single
 * contact candidates with a fauna on either side through the engine's handler and says where the engine drops them;
 * it only reads. How this got here - 0.9 to 0.14.8, with the dead ends that were taken out again in 0.14.8 (the 0.14.2
 * simulation switch, the 0.14.3 hand-over, the probe) - is in README.md.
 */

typedef void *(*PushStepFn)(void *ch, void *dir, void *target, void *out, uint64_t a5, uint64_t a6);
typedef uint8_t (*VolHitFn)(void *ctx, void *shape, void *probe, void *xform, void *out);
static uint8_t *g_pushStep, *g_pushSites[3], *g_volHitSite; static int g_pushSiteN;
static PushStepFn g_pushStepOrig; static VolHitFn g_volHitOrig;
static uint32_t g_volXformOff;
#define VOL_OWNER 0x40                     /* collision volume -> owning entity (the engine's volume transform update reads it) */
#define PUSH_MASK 0x2013402u               /* the step's scene query: mov edx,0x2013402 */
static int g_okContact, g_wantContact = 1, g_contactObjects = 1;
/* the pather class of the step */
typedef uint8_t (*ClassByNameFn)(void *name);
static uint8_t *g_classSite, *g_classFn; static ClassByNameFn g_classOrig; static uint32_t g_entPatherOff;
enum { DCP_OFF, DCP_OWN, DCP_HUMAN };
static int g_dcPather = DCP_OWN;

static int find_contact(void)
{
    if (!g_vtFoot || !g_footEntOff || !g_entChassisOff || !g_footManualOff) { logf_("contact: needs the eChassisFoot finders (sprint)"); return 0; }
    static const char cls[] = "human_tpc";                                   /* loaded with movsd xmm0,[rip+X] (9 bytes) */
    uint8_t *s = find_bytes(g_rdata.p, g_rdata.n, (const uint8_t *)cls, sizeof cls - 1), *ld = NULL;
    static const uint8_t mask[] = { 0xBA, PUSH_MASK & 0xFF, (PUSH_MASK >> 8) & 0xFF, (PUSH_MASK >> 16) & 0xFF, PUSH_MASK >> 24 };
    for (uint8_t *p = g_text.p; s && p + 8 <= g_text.p + g_text.n && !g_pushStep; p++) {
        if (p[0] != 0xF2 || p[1] != 0x0F || p[2] != 0x10 || (p[3] & 0xC7) != 0x05 || p + 8 + *(int32_t *)(p + 4) != s) continue;
        uint32_t f = func_of(p);
        if (f && find_bytes(g_base + f, 0x600, mask, sizeof mask)) { g_pushStep = g_base + f; ld = p; }
    }
    if (!g_pushStep) { logf_("contact: direct-control collision step not found"); return 0; }
    /* the volume test: lea r9,[rsi+XFORM] ... call T ; test al,al */
    for (uint8_t *q = g_pushStep; q < g_pushStep + 0x600 && !g_volHitSite; q++) {
        if (q[0] != 0x4C || q[1] != 0x8D || q[2] != 0x4E) continue;
        uint8_t *site = NULL;
        if (next_call(q + 4, 0x30, &site) && site[5] == 0x84 && site[6] == 0xC0) { g_volHitSite = site; g_volXformOff = q[3]; }
    }
    if (!g_volHitSite || g_volXformOff < 0x20 || g_volXformOff > 0x100) { logf_("contact: volume test in the collision step not recognised"); return 0; }
    int n = calls_to(g_pushStep, g_pushSites, 3);
    if (n < 1 || n > 3) { logf_("contact: collision step has %d callers (expected 1-3)", n); return 0; }
    g_pushSiteN = n;
    logf_("contact: direct-control collision step exe+0x%llX (%d calls), volume test call @ exe+0x%llX (transform vol+0x%X)",
          EXE_OFF(g_pushStep), g_pushSiteN, EXE_OFF(g_volHitSite), g_volXformOff);
    /* the step's pather class: the first call after the "human_tpc" load is the class-by-name lookup (returns the class
       index); the query init that takes the index is the call after the next movzx edx,bl. The engine's own query
       builder for an entity loads the entity's class with movzx edx,byte [rdx+X] right before calling that init. */
    g_classSite = g_classFn = NULL; g_entPatherOff = 0;
    uint8_t *cs = NULL, *init = NULL;
    if (ld && next_call(ld + 8, 0x30, &cs)) {
        for (uint8_t *q = cs + 5; q < cs + 0x180 && !init; q++)
            if (q[0] == 0x0F && q[1] == 0xB6 && q[2] == 0xD3) init = next_call(q + 3, 0x60, NULL);
    }
    if (cs && init) {
        int hits = 0;
        for (uint8_t *q = g_text.p; q + 12 <= g_text.p + g_text.n; q++)
            if (q[0] == 0x0F && q[1] == 0xB6 && q[2] == 0x92 && q[5] == 0 && q[6] == 0 && q[7] == 0xE8 && q + 12 + *(int32_t *)(q + 8) == init) {
                uint32_t off = *(uint32_t *)(q + 3);
                if (!hits++) g_entPatherOff = off; else if (off != g_entPatherOff) g_entPatherOff = 0;
            }
        if (g_entPatherOff >= 0x200 && g_entPatherOff < 0x2000) { g_classSite = cs; g_classFn = cs + 5 + *(int32_t *)(cs + 1); } else g_entPatherOff = 0;
    }
    if (g_classSite) logf_("contact: step pather class lookup @ exe+0x%llX, entity pather class byte +0x%X", EXE_OFF(g_classSite), g_entPatherOff);
    else logf_("contact: step pather class lookup not recognised (the step keeps the soldier class)");
    return 1;
}

/* ---- AI fauna vs allies: the physics contact pair ----
   The pair function (eGameEntity contact chain, rcx = pair, [pair] = A, [pair+8] = B) holds the engine's own friendly
   skip: for a soldier B and a non-manual actor A, call R(A, B, 0); cmp eax,2; je <return>. R = relation of the two
   entities' players (same player = 2, else the diplomacy table). Its callers are found by R's byte pattern. */
typedef void (*PairFn)(void *pair);
static uint8_t *g_pairFn, *g_pairSite; static PairFn g_pairOrig;
static uint32_t g_plOff, g_plAltOff, g_chManualOff, g_plMax, g_pairChassisOff;
static int32_t *g_dipStride; static int32_t **g_dipTable;
static int g_okAlly, g_wantAllyContact = 0, g_allyVehicles = 0;

static int find_ally_filter(void)
{
    static const uint8_t pat[] = { 0x4C, 0x8B, 0xC9, 0x48, 0x85, 0xD2, 0x74 };     /* mov r9,rcx; test rdx,rdx; je */
    uint8_t *R = NULL; int nR = 0;
    for (uint8_t *p = g_text.p; p + 0x70 <= g_text.p + g_text.n; p++) {
        if (memcmp(p, pat, sizeof pat)) continue;
        if (p[8] != 0x8B || p[9] != 0x82 || p[14] != 0xC1 || p[15] != 0xE8 || p[16] != 0x08 || p[17] != 0xA8 || p[18] != 0x01) continue;
        if (!nR++) R = p;
    }
    if (nR != 1) { logf_("ally contact: relation function not found (%d candidates)", nR); return 0; }
    /* players: 0F B6 8A <alt> (B, r8 == 0 branch) right before 41 0F B6 81 <off> (A), then 3A C1, then 0F B6 8A <off> (B) */
    g_plOff = g_plAltOff = g_plMax = 0; g_dipStride = NULL; g_dipTable = NULL;
    for (uint8_t *q = R + 7; q < R + 0x60; q++) {
        if (!g_plOff && q[0] == 0x41 && q[1] == 0x0F && q[2] == 0xB6 && q[3] == 0x81 && q[-7] == 0x0F && q[-6] == 0xB6 && q[-5] == 0x8A) {
            g_plOff = *(uint32_t *)(q + 4); g_plAltOff = *(uint32_t *)(q - 4);
        }
        if (!g_plMax && q[0] == 0x83 && q[1] == 0xFA) g_plMax = q[2];
        if (!g_dipStride && q[0] == 0x0F && q[1] == 0xAF && q[2] == 0x05) g_dipStride = (int32_t *)(q + 7 + *(int32_t *)(q + 3));
        if (g_dipStride && !g_dipTable && q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x05) g_dipTable = (int32_t **)(q + 7 + *(int32_t *)(q + 3));
    }
    if (!g_plOff || !g_plAltOff || g_plMax < 2 || g_plMax > 64 || !g_dipStride || !g_dipTable) { logf_("ally contact: relation function layout not recognised"); return 0; }
    /* the pair function: two R calls, each "xor r8d,r8d; mov rdx,r; mov rcx,r; call R; cmp eax,2; je" */
    /* (one other function has a single such call) */
    uint8_t *sites[48]; uint32_t fs[48]; int n = calls_to(R, sites, 48), k = 0, m = 0; uint32_t f0 = 0;
    for (int i = 0; i < n && i < 48; i++) {
        uint8_t *c = sites[i];
        if (c[-9] != 0x45 || c[-8] != 0x33 || c[-7] != 0xC0 || c[5] != 0x83 || c[6] != 0xF8 || c[7] != 0x02 || c[8] != 0x0F || c[9] != 0x84) continue;
        uint32_t f = func_of(c);
        if (f) fs[k++] = f;
    }
    for (int i = 0; i < k; i++) {
        int c2 = 0;
        for (int j = 0; j < k; j++) c2 += fs[j] == fs[i];
        if (c2 == 2 && fs[i] != f0) { f0 = fs[i]; m++; }
    }
    if (m != 1) { logf_("ally contact: contact pair function not found (%d candidates)", m); return 0; }
    g_pairFn = g_base + f0;
    /* the manual-control test in it: call X with X = cmp dword [rcx+off],0; setne al; ret */
    /* ... called as mov rcx,[reg+CHASSIS]; call X */
    g_chManualOff = g_pairChassisOff = 0;
    for (uint8_t *q = g_pairFn; q < g_pairFn + 0x800 && !g_chManualOff; q++) {
        if (q[0] != 0xE8) continue;
        uint8_t *t = q + 5 + *(int32_t *)(q + 1);
        if (in_text(t) && t[0] == 0x83 && t[1] == 0x79 && t[3] == 0 && t[4] == 0x0F && t[5] == 0x95 && t[6] == 0xC0 && t[7] == 0xC3 &&
            (q[-7] & 0xFB) == 0x48 && q[-6] == 0x8B && (q[-5] & 0xF8) == 0x88 && q[-5] != 0x8C) {
            g_chManualOff = t[2]; g_pairChassisOff = *(uint32_t *)(q - 4);
        }
    }
    if (!g_chManualOff || g_pairChassisOff < 0x100 || g_pairChassisOff > 0x4000) { logf_("ally contact: manual-control test not found"); return 0; }
    n = calls_to(g_pairFn, &g_pairSite, 1);
    if (n != 1) { logf_("ally contact: contact pair function has %d callers (expected 1)", n); return 0; }
    logf_("ally contact: pair function exe+0x%llX (call @ exe+0x%llX), relation exe+0x%llX (player +0x%X/+0x%X, %u players), entity->chassis +0x%X, manual +0x%X",
          EXE_OFF(g_pairFn), EXE_OFF(g_pairSite), EXE_OFF(R), g_plOff, g_plAltOff, g_plMax, g_pairChassisOff, g_chManualOff);
    return 1;
}

/* ---- the engine's {if can_crush} rule ----
   Offsets and the two vectors are read from the engine's own code:
     eCondition_Can_Crush slot 1:  test dword [obj+F],0x18000 ... movzx ecx,byte [obj+OBST] ; call GetType ;
                                   test byte [profile+PF],10h ; test byte [type+TF],4 ; mov rax,[type+COST]
     GetType(id):                  begin of the types vector (std::vector: end is the next qword), 0x40 bytes a type:
                                   name (std::string) first, the costs a std::vector<float> indexed by pather class
     the step's class-by-name:     the profiles vector {begin, end} and its stride (imul), name first */
static uint8_t **g_obstTypes, **g_pathProfiles;
static uint32_t g_entObstOff, g_entCrushFlagsOff, g_profFlagsOff, g_typeFlagsOff, g_typeCostOff, g_profStride;
static int g_okCrushInfo, g_pairVolFlags;
#define OBST_TYPE_SIZE   0x40
#define COST_BLOCKED     100000.0f
#define CRUSH_OBJ_FLAGS  0x18000u
#define PAIR_VOL_A       0x90             /* contact pair: the two volumes, in the order of the two entities */
#define PAIR_VOL_B       0x98
#define VOL_STATE        0x28             /* volume: bit 0x20 = switched off */
#define VOL_ABLE         0x0C             /* volume: bit 5 = contact */

/* the std::vector a small engine function works on: its rip-relative qword operands (mov r,[rip+X] / add r,[rip+X])
   up to the function's last ret. The lowest one is `begin`; the only other one allowed is `end` = begin + 8. */
static uint8_t **vector_global(uint8_t *fn, size_t n)
{
    uint8_t *lo = NULL, *hi = NULL;
    for (uint8_t *q = fn; q + 7 <= fn + n; q++) {
        if (q[0] == 0xC3 && q[1] == 0xCC) break;
        if ((q[0] & 0xFB) != 0x48 || (q[1] != 0x8B && q[1] != 0x03) || (q[2] & 0xC7) != 0x05) continue;
        uint8_t *g = q + 7 + *(int32_t *)(q + 3);
        if (!in_data(g)) return NULL;
        if (!lo || g < lo) lo = g;
        if (!hi || g > hi) hi = g;
        q += 6;
    }
    return lo && (hi == lo || hi == lo + 8) ? (uint8_t **)lo : NULL;
}
static int has_shl6(const uint8_t *fn, size_t n)                 /* shl r64,6: 0x40 bytes an element */
{
    for (const uint8_t *q = fn; q + 4 <= fn + n; q++) {
        if (q[0] == 0xC3 && q[1] == 0xCC) break;
        if (q[0] == 0x48 && q[1] == 0xC1 && (q[2] & 0xF8) == 0xE0 && q[3] == 6) return 1;
    }
    return 0;
}
static int find_crush_info(void)
{
    g_okCrushInfo = 0; g_obstTypes = g_pathProfiles = NULL;
    g_entObstOff = g_entCrushFlagsOff = g_profFlagsOff = g_typeFlagsOff = g_typeCostOff = g_profStride = 0;
    void **vt = find_vtable_rtti(".?AUeCondition_Can_Crush@Interaction@@");
    uint8_t *ev = vt ? (uint8_t *)vt[1] : NULL, *getType = NULL, *q;
    if (!ev || !in_text(ev)) { logf_("crush rule: the engine's can_crush condition was not found"); return 0; }
    for (q = ev; q < ev + 0x140; q++) {
        if (!getType) {
            if (q[0] == 0xF7 && (q[1] & 0xF8) == 0x80 && (q[1] & 7) != 4 && *(uint32_t *)(q + 6) == CRUSH_OBJ_FLAGS) g_entCrushFlagsOff = *(uint32_t *)(q + 2);
            if (q[0] == 0x0F && q[1] == 0xB6 && (q[2] & 0xF8) == 0x88 && (q[2] & 7) != 4 && q[7] == 0xE8 && g_entCrushFlagsOff) {
                g_entObstOff = *(uint32_t *)(q + 3); getType = q + 12 + *(int32_t *)(q + 8); q += 11;
            }
            continue;
        }
        if (!g_profFlagsOff && q[0] == 0xF6 && q[1] == 0x81 && q[6] == 0x10) g_profFlagsOff = *(uint32_t *)(q + 2);
        else if (!g_typeFlagsOff && q[0] == 0xF6 && q[1] == 0x40 && q[3] == 0x04) g_typeFlagsOff = q[2];
        else if (!g_typeCostOff && q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x40 && g_typeFlagsOff) g_typeCostOff = q[3];
    }
    if (!getType || !in_text(getType) || g_entObstOff < 0x400 || g_entObstOff > 0x2000 || g_entCrushFlagsOff < 0x100 || g_entCrushFlagsOff > 0x400 ||
        g_profFlagsOff < 0x40 || g_profFlagsOff > 0x400 || !g_typeFlagsOff || !g_typeCostOff || g_typeCostOff + 16 > OBST_TYPE_SIZE ||
        !has_shl6(getType, 0x60) || !(g_obstTypes = vector_global(getType, 0x60))) {
        logf_("crush rule: the can_crush condition (exe+0x%llX) is not the code expected", EXE_OFF(ev)); return 0;
    }
    /* the profiles (names, the BattleCrusher flag). The function the collision step calls to turn "human_tpc" into a
       class number walks the profiles vector: imul r,r,<stride> */
    if (g_classFn && in_text(g_classFn)) {
        for (q = g_classFn; q < g_classFn + 0xC0 && !g_profStride; q++)
            if ((q[0] & 0xF0) == 0x40 && q[1] == 0x69 && (q[2] & 0xC0) == 0xC0 && q[4] == 0 && q[5] == 0 && q[6] == 0 && q[3] >= 0x40) g_profStride = q[3];
        if (g_profStride > g_profFlagsOff + 3) g_pathProfiles = vector_global(g_classFn, 0xF0);
        if (!g_pathProfiles) g_profStride = 0;
    }
    logf_("crush rule: can_crush exe+0x%llX: object obstacle type byte +0x%X, flags +0x%X; types @ exe+0x%llX (flags +0x%X, costs +0x%X)",
          EXE_OFF(ev), g_entObstOff, g_entCrushFlagsOff, EXE_OFF(g_obstTypes), g_typeFlagsOff, g_typeCostOff);
    if (g_pathProfiles) logf_("crush rule: profiles @ exe+0x%llX, 0x%X bytes each, flags +0x%X", EXE_OFF(g_pathProfiles), g_profStride, g_profFlagsOff);
    else logf_("crush rule: pather profiles not found (class numbers only, no BattleCrusher test)");
    return g_okCrushInfo = 1;
}
/* the contact pair function's own volume tests - mov r,[pair+90h|98h] ; test byte [r+28h],20h ; jne ; mov eax,[r+0Ch] ;
   shr eax,5 - so the log can say whether the engine sends the contact events for a volume pair at all */
static int find_pair_volumes(void)
{
    g_pairVolFlags = 0;
    if (!g_pairFn) return 0;
    int a = 0, b = 0;
    for (uint8_t *q = g_pairFn; q + 0x20 <= g_pairFn + 0x800; q++) {
        if ((q[0] & 0xFE) != 0x48 || q[1] != 0x8B || (q[2] & 0xC0) != 0x80 || (q[2] & 7) == 4 || q[4] || q[5] || q[6]) continue;
        if (q[3] != PAIR_VOL_A && q[3] != PAIR_VOL_B) continue;
        if (q[7] != 0xF6 || (q[8] & 0xF8) != 0x40 || (q[8] & 7) != ((q[2] >> 3) & 7) || q[9] != VOL_STATE || q[10] != 0x20) continue;
        int shr5 = 0;
        for (uint8_t *s = q + 11; s < q + 0x1C && !shr5; s++) shr5 = s[0] == 0xC1 && s[1] == 0xE8 && s[2] == 5;
        if (!shr5) continue;
        if (q[3] == PAIR_VOL_A) a = 1; else b = 1;
    }
    g_pairVolFlags = a && b;
    logf_("crush log: contact pair volume tests %s", g_pairVolFlags ? "found (pair +0x90 / +0x98)" : "not found (the log will not say whether contact events are sent)");
    return g_pairVolFlags;
}

/* ---- the entity's state flags, for the contact trace ----
     Q(e):  mov ecx,[rcx+38h] ... bts ecx,0Fh ; mov [rdx+38h],ecx        the scene's queue function
   Bit 14 of that dword = simulated: the scene runs an entity's contact step only while it is set. */
static uint32_t g_simFlagsOff;
#define SIMF_ON       0x4000u             /* bit 14: simulated - the scene runs its contact step */
#define ENT_RESTING   0x4u                /* entity flags (the dword can_crush tests): at rest, starts no contact pair */

static int find_sim_flags(void)
{
    static const uint8_t qpat[] = { 0x0F, 0xBA, 0xE9, 0x0F, 0x89, 0x4A };          /* bts ecx,0Fh ; mov [rdx+d8],ecx */
    g_simFlagsOff = 0;
    uint8_t *hit = NULL; int n = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p, qpat, sizeof qpat)); p++) if (!n++) hit = p;
    if (n != 1 || hit[6] < 0x10 || hit[6] > 0x7F) { logf_("contact trace: the scene's queue function was not found (%d candidates) - the lines will not say whether an entity is simulated", n); return 0; }
    g_simFlagsOff = hit[6];
    return 1;
}

/* ---- the contact step's candidate handler and the collider filter ----
   For the contact trace; the collider offset also cross-checks find_keep_collider.
     contact step (eActor slot 22):  ... lea rcx,[ent+HANDLE] ; call candidates ; ... loop:
                                     mov rdx,cand ; mov rcx,ent ; call X ; add cand,10h ; cmp cand,end ; jne loop
     X(ent, cand):   cmp dword [rdx],0 ; mov rax,[rdx+8] ; mov rbx,[rax+ENT]   cand = { int kind; int; handle* }, the
                     other entity = [handle+ENT]. kind 0 = handled here. X runs the collider filter T(a, b) (first
                     call; loads [b+COLLIDER] and [a+COLLIDER]), builds the contact pair, runs the volume tests and
                     the pair function (contact events, push-apart) and destroys the pair. */
typedef void (*CandFn)(void *a, void *cand);
static uint8_t *g_candSite; static CandFn g_candFn, g_candOrig;
static uint32_t g_candEntOff, g_entColliderOff;
#define CAND_ENT_MAX 0xF8                  /* the handler reads the other entity at [handle+ENT]: ENT at most this */
/* contact trace: T = the collider filter (first call of the candidate handler), the volume step = the function that
   holds the pair function's call (one caller: the pair constructor), an entity's volume pointer list */
typedef char (*ColTFn)(const void *a, const void *b);
typedef void (*VolStepFn)(void *pair);
static ColTFn g_colT; static uint8_t *g_volStep, *g_volStepSite; static VolStepFn g_volStepOrig;
static uint32_t g_entVolsOff;
static int g_okTrace, g_wantDcTrace = 0;          /* 0.14.8: off by default */
/* keep collider: eChassisFoot's control-mode handler = the vtable slot whose function loads the two profile names
   lea reg,"human_tpc" ; lea reg,"human" ; cmovne ; ... mov reg,[chassis+ent] ; mov [reg+collider],rax  */
typedef void (*FootControlFn)(void *ch);
static int g_footControlSlot = -1; static FootControlFn g_footControlOrig;
static uint32_t g_keepColOff;
static int g_okKeepCollider, g_wantKeepCollider = 1;
#define PAIR_REL_VEL   (PAIR_VOL_A + 0x20)   /* contact pair: velocity of B minus velocity of A, 3 floats */
#define PAIR_MANUAL    (PAIR_VOL_A + 0x4C)   /* 4 bytes: A manual, B manual, A manual with movement bits, B the same */

static int find_contact_cands(void)
{
    g_candSite = NULL; g_candFn = NULL; g_colT = NULL; g_candEntOff = g_entColliderOff = 0;
    /* 1. the candidate loop of the contact step and its handler X */
    int n = 0;
    for (uint8_t *p = g_text.p; p + 0x20 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B || (p[2] & 0xF8) != 0xD0 || p[3] != 0x48 || p[4] != 0x8B || (p[5] & 0xF8) != 0xC8 || p[6] != 0xE8) continue;
        if (p[11] != 0x48 || p[12] != 0x83 || (p[13] & 0xF8) != 0xC0 || p[14] != 0x10 || (p[15] & 0xF0) != 0x40 || p[16] != 0x3B || p[18] != 0x75) continue;
        uint8_t *x = p + 11 + *(int32_t *)(p + 7);
        if (!in_text(x) || x + 0x40 > g_text.p + g_text.n) continue;
        uint32_t ent = 0; int cmp0 = 0;
        for (uint8_t *q = x; q < x + 0x30; q++) {
            if (q[0] == 0x83 && q[1] == 0x3A && q[2] == 0x00) cmp0 = 1;
            if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x42 && q[3] == 0x08 && q[4] == 0x48 && q[5] == 0x8B && (q[6] & 0xC7) == 0x80) ent = *(uint32_t *)(q + 7);
        }
        if (!cmp0 || ent < 0x20 || ent > CAND_ENT_MAX || (ent & 7)) continue;
        if (!n++) { g_candSite = p + 6; g_candFn = (CandFn)x; g_candEntOff = ent; }
    }
    if (n != 1) { logf_("contact candidates: the contact step's candidate loop was not found (%d candidates)", n); g_candFn = NULL; return 0; }
    /* 2. the collider profile pointer of an entity: T loads it for both entities */
    uint8_t *t = next_call((uint8_t *)g_candFn + 0x10, 0x70, NULL);
    for (uint8_t *q = t; t && q < t + 0x60 && !g_entColliderOff; q++) {
        if ((q[0] & 0xF0) != 0x40 || !(q[0] & 8) || q[1] != 0x8B || (q[2] & 0xC0) != 0x80 || (q[2] & 7) == 4) continue;
        uint32_t d = *(uint32_t *)(q + 3);
        if (d < 0x200 || d > 0x2000 || (d & 7)) continue;
        for (uint8_t *r = q + 7; r < q + 0x18; r++)
            if ((r[0] & 0xF0) == 0x40 && (r[0] & 8) && r[1] == 0x8B && (r[2] & 0xC0) == 0x80 && (r[2] & 7) != 4 && *(uint32_t *)(r + 3) == d) { g_entColliderOff = d; break; }
    }
    if (!g_entColliderOff) { logf_("contact candidates: the collider filter (first call of the candidate handler exe+0x%llX) was not recognised", EXE_OFF(g_candFn)); g_candFn = NULL; return 0; }
    g_colT = (ColTFn)t;
    logf_("contact candidates: handler exe+0x%llX (loop call @ exe+0x%llX; other entity = [handle+0x%X]), collider filter exe+0x%llX, collider profile +0x%X",
          EXE_OFF(g_candFn), EXE_OFF(g_candSite), g_candEntOff, EXE_OFF(g_colT), g_entColliderOff);
    return 1;
}

/* what the contact trace reads. Needs find_contact_cands (candidate handler, T) and find_ally_filter (pair function
   call site). */
static int find_dc_trace(void)
{
    g_volStep = g_volStepSite = NULL; g_entVolsOff = 0;
    if (!g_candFn || !g_colT || !g_pairSite) { logf_("contact trace: needs the candidate handler and the pair function call"); return 0; }
    uint32_t fs = func_of(g_pairSite);
    g_volStep = fs ? g_base + fs : NULL;
    uint8_t *sites[4]; int n = g_volStep ? calls_to(g_volStep, sites, 4) : 0;
    if (n != 1) { logf_("contact trace: the volume step (the function holding the pair function call) has %d callers, expected 1", n); return 0; }
    g_volStepSite = sites[0];
    /* the volume list: mov r,[ent+D] ; mov r,[ent+D+8], at least twice with the same D */
    uint32_t best = 0; int bestN = 0;
    for (uint8_t *q = g_volStep; q + 14 <= g_pairSite; q++) {
        if ((q[0] & 0xF0) != 0x40 || !(q[0] & 8) || q[1] != 0x8B || (q[2] & 0xC0) != 0x80 || (q[2] & 7) == 4) continue;
        if ((q[7] & 0xF0) != 0x40 || !(q[7] & 8) || q[8] != 0x8B || (q[9] & 0xC0) != 0x80 || (q[9] & 7) == 4) continue;
        uint32_t d = *(uint32_t *)(q + 3);
        if (d < 0x200 || d > 0x1000 || (d & 7) || *(uint32_t *)(q + 10) != d + 8) continue;
        int c = 0;
        for (uint8_t *r = g_volStep; r + 14 <= g_pairSite; r++)
            if ((r[0] & 0xF0) == 0x40 && r[1] == 0x8B && (r[2] & 0xC0) == 0x80 && *(uint32_t *)(r + 3) == d && (r[7] & 0xF0) == 0x40 && r[8] == 0x8B && *(uint32_t *)(r + 10) == d + 8) c++;
        if (c > bestN) { bestN = c; best = d; }
    }
    if (bestN < 2) { logf_("contact trace: the entity's volume list was not recognised in the volume step"); return 0; }
    g_entVolsOff = best;
    /* the pair's relative speed and manual flags are where this file's PAIR_ offsets say: the step stores / tests them */
    int rel = 0, man = 0;
    for (uint8_t *q = g_volStep; q + 8 <= g_pairSite; q++) {
        if (*(uint32_t *)q == PAIR_REL_VEL && q[-1] >= 0x80 && q[-1] <= 0xBF && q[-2] == 0x11) rel = 1;      /* movss [pair+REL],xmm */
        if (*(uint32_t *)q == PAIR_MANUAL + 2 && q[4] == 0x00 && q[-2] == 0x80) man = 1;                         /* cmp byte [pair+MANUAL+2],0 */
    }
    if (!rel || !man) { logf_("contact trace: the pair's relative speed / manual flags are not where expected (%d %d)", rel, man); return 0; }
    logf_("contact trace: collider filter exe+0x%llX, volume step exe+0x%llX (called @ exe+0x%llX), entity volumes +0x%X, pair relative speed +0x%X, manual flags +0x%X",
          EXE_OFF(g_colT), EXE_OFF(g_volStep), EXE_OFF(g_volStepSite), g_entVolsOff, PAIR_REL_VEL, PAIR_MANUAL);
    return 1;
}

/* ---- a fauna on a foot chassis keeps its own collider profile ---- */
static int rip_str(const uint8_t *insn, const char *s)        /* a 7-byte rip-relative instruction whose target is this C string */
{
    const uint8_t *t = insn + 7 + *(const int32_t *)(insn + 3);
    size_t n = strlen(s) + 1;
    return in_rdata(t) && in_rdata(t + n - 1) && !memcmp(t, s, n);
}
static int find_keep_collider(void)
{
    g_footControlSlot = -1; g_keepColOff = 0;
    if (!g_vtFoot || !g_footEntOff || g_footEntOff > 0x7F) { logf_("keep collider: needs the eChassisFoot vtable and the chassis' entity offset"); return 0; }
    int n = 0;
    for (int i = 0; i < 110; i++) {
        uint8_t *f = (uint8_t *)g_vtFoot[i];
        if (!is_code(f)) break;                                                     /* past the table */
        if (!in_text(f) || f + 0x120 > g_text.p + g_text.n) continue;               /* 0.14.7: a replaced slot - this dll's sprint hooks sit in 44 and 45 by now */
        int tpc = 0, human = 0, cmov = 0; uint32_t d = 0;
        for (uint8_t *q = f; q < f + 0x100; q++) {
            if (q[0] == 0xCC && q[1] == 0xCC && q[2] == 0xCC) break;                /* padding: past the function */
            if (q[0] == 0x48 && q[1] == 0x8D && (q[2] & 0xC7) == 0x05) {           /* lea reg,[rip+..] */
                if (rip_str(q, "human_tpc")) tpc = 1; else if (rip_str(q, "human")) human = 1;
            }
            if (tpc && human && q[0] == 0x48 && q[1] == 0x0F && q[2] == 0x45 && (q[3] & 0xC0) == 0xC0) cmov = 1;   /* cmovne reg,reg */
            /* mov reg,[chassis+ent] ; mov [reg+d32],rax */
            if (cmov && !d && q[0] == 0x48 && q[1] == 0x8B && (q[2] & 0xC0) == 0x40 && (q[2] & 7) != 4 && q[3] == (uint8_t)g_footEntOff
                && q[4] == 0x48 && q[5] == 0x89 && (q[6] & 0xF8) == 0x80 && (q[6] & 7) == ((q[2] >> 3) & 7)) d = *(uint32_t *)(q + 7);
        }
        if (tpc && human && cmov && d && !n++) { g_footControlSlot = i; g_keepColOff = d; }
    }
    if (n != 1 || g_keepColOff < 0x200 || g_keepColOff > 0x2000 || (g_keepColOff & 7)) {
        logf_("keep collider: the foot chassis' control-mode handler was not found (%d candidates, collider +0x%X)", n, g_keepColOff);
        g_footControlSlot = -1; g_keepColOff = 0; return 0;
    }
    if (g_entColliderOff && g_entColliderOff != g_keepColOff) {
        logf_("keep collider: the collider offset of the handler (+0x%X) is not the collider filter's (+0x%X)", g_keepColOff, g_entColliderOff);
        g_footControlSlot = -1; g_keepColOff = 0; return 0;
    }
    logf_("keep collider: eChassisFoot control-mode handler = slot %d exe+0x%llX (sets the collider profile \"human_tpc\" / \"human\" at entity +0x%X)",
          g_footControlSlot, EXE_OFF(g_vtFoot[g_footControlSlot]), g_keepColOff);
    return 1;
}
#ifndef FX_TEST
static volatile DWORD g_pushTid; static uint8_t *volatile g_pushFauna;   /* the fauna whose collision step is running */
static const char *ent_kind(const uint8_t *e)
{
    uint8_t fl = e[ENT_FLAGS];
    return (fl & 4) ? "soldier" : !(fl & 2) ? "object" : is_fauna(e) ? "fauna" : "vehicle";
}
/* ---- the can_crush rule at run time, and the crush log ---- */
/* element `idx` of an engine std::vector {begin, end} of `stride` bytes; NULL if the vector does not look right */
static const uint8_t *vec_at(uint8_t **vec, uint32_t stride, unsigned idx)
{
    if (!vec || !stride) return NULL;
    const uint8_t *b = vec[0], *e = vec[1];
    if (!b || e <= b) return NULL;
    size_t bytes = (size_t)(e - b);
    if (bytes % stride || bytes / stride > 256 || bytes / stride <= idx) return NULL;     /* ids are one byte */
    return b + (size_t)idx * stride;
}
static const char *vec_name(uint8_t **vec, uint32_t stride, unsigned idx, char *buf, size_t n)
{
    buf[0] = 0;
    const MsString *s = (const MsString *)vec_at(vec, stride, idx);
    if (!s || !s->size || s->size >= n || s->cap < 15 || s->size > s->cap) return buf;
    memcpy(buf, ms_cstr(s), s->size); buf[s->size] = 0;
    return buf;
}
typedef struct { unsigned cls, oid; float cost; int known, crusher, refused; } CrushInfo;
/* what the engine's {if can_crush} answers for effector `fauna` on object `obj`: 1 yes, 0 no, -1 not readable.
   Same reads, in the same order, as eCondition_Can_Crush. */
static int crush_answer(const uint8_t *fauna, const uint8_t *obj, CrushInfo *ci)
{
    ci->cls = fauna[g_entPatherOff]; ci->oid = obj[g_entObstOff]; ci->cost = 0; ci->known = ci->crusher = 0;
    ci->refused = (*(const uint32_t *)(obj + g_entCrushFlagsOff) & CRUSH_OBJ_FLAGS) != 0;
    const uint8_t *type = vec_at(g_obstTypes, OBST_TYPE_SIZE, ci->oid);
    if (!type) return -1;
    const float *cost = *(const float *const *)(type + g_typeCostOff);
    uintptr_t cb = (uintptr_t)cost, ce = *(const uintptr_t *)(type + g_typeCostOff + 8);
    if (!cb || ce <= cb || (ce - cb) / 4 > 256 || (ce - cb) / 4 <= ci->cls) return -1;
    ci->known = 1; ci->cost = cost[ci->cls];
    const uint8_t *prof = vec_at(g_pathProfiles, g_profStride, ci->cls);
    if (prof) ci->crusher = (*(const uint32_t *)(prof + g_profFlagsOff) & 0x10) && (type[g_typeFlagsOff] & 4);
    else if ((type[g_typeFlagsOff] & 4) && ci->cost >= COST_BLOCKED && !ci->refused) return -1;   /* BattleCrusher not readable */
    return !ci->refused && (ci->crusher || ci->cost < COST_BLOCKED);
}
static void crush_text(const CrushInfo *ci, int answer, char *out, size_t n)
{
    char tn[48], pn[48], cs[40];
    vec_name(g_obstTypes, OBST_TYPE_SIZE, ci->oid, tn, sizeof tn);
    vec_name(g_pathProfiles, g_profStride, ci->cls, pn, sizeof pn);
    if (!ci->known) { snprintf(out, n, "obstacle type %u \"%s\": no cost readable for pather class %u \"%s\" -> can_crush unknown", ci->oid, tn, ci->cls, pn); return; }
    if (ci->cost < COST_BLOCKED) snprintf(cs, sizeof cs, "cost %g", (double)ci->cost); else snprintf(cs, sizeof cs, "blocked (-1)");
    snprintf(out, n, "obstacle type %u \"%s\": %s for pather class %u \"%s\"%s -> can_crush %s%s", ci->oid, tn, cs, ci->cls, pn,
             ci->crusher ? ", BattleCrusher on a flag_crush_in_battle type" : "", answer > 0 ? "YES" : answer ? "unknown" : "NO",
             ci->refused ? " (the object carries a flag that refuses it)" : answer ? "" : " (obstacles.reg gives this class no way through this type)");
}
/* The crush log: one line per fauna class, object and stage. 40 lines for direct control, 20 for AI fauna.
   pair: the contact pair when the line comes from the physics contact, else NULL (collision step). */
/* the contact pair function's volume gate for one pair: 1 = it sends the contact events, 0 = it does not (okF / okO:
   the fauna's / the other side's volume has contact), -1 = not readable */
static int pair_vol_state(const void *pair, const uint8_t *fauna, int *okF, int *okO)
{
    *okF = *okO = 1;
    if (!pair || !g_pairVolFlags) return -1;
    const uint8_t *va = *(const uint8_t *const *)((const uint8_t *)pair + PAIR_VOL_A), *vb = *(const uint8_t *const *)((const uint8_t *)pair + PAIR_VOL_B);
    if (!va || !vb) return -1;
    int oa = !(va[VOL_STATE] & 0x20) && ((*(const uint32_t *)(va + VOL_ABLE) >> 5) & 1);
    int ob = !(vb[VOL_STATE] & 0x20) && ((*(const uint32_t *)(vb + VOL_ABLE) >> 5) & 1);
    int faunaIsA = *(const uint8_t *const *)pair == fauna;
    *okF = faunaIsA ? oa : ob; *okO = faunaIsA ? ob : oa;
    return *okF && *okO;
}
enum { CN_LET_IN, CN_STOPPED, CN_TOUCH };
static int g_crushDcLines, g_crushAiLines;
#define CRUSH_DC_LINES 40
#define CRUSH_AI_LINES 20
static void crush_note(const uint8_t *fauna, const uint8_t *obj, const void *pair, int stage, int dc)
{
    static struct { const uint8_t *o; uint8_t cls, key; } seen[48]; static int ns;
    if (!g_okCrushInfo || !g_entPatherOff) return;
    int *lines = dc ? &g_crushDcLines : &g_crushAiLines;
    if (*lines >= (dc ? CRUSH_DC_LINES : CRUSH_AI_LINES)) return;
    if (stage == CN_TOUCH && obj[g_entObstOff] == 0xFF) return;          /* 0.14.3: no obstacle type (the mod's melee checker dummies): they used up the log */
    int okF, okO, vs = pair_vol_state(pair, fauna, &okF, &okO), off = vs == 0;
    const char *ev = vs < 0 ? "" : vs ? "; contact events: sent to both" : !okF && !okO ? "; NO contact event: contact is off on both volumes"
                   : !okF ? "; NO contact event: contact is off on the fauna's volume" : "; NO contact event: contact is off on the object's volume";
    uint8_t cls = fauna[g_entPatherOff], key = (uint8_t)(stage | (dc ? 4 : 0) | (off ? 8 : 0));
    int n = ns < 48 ? ns : 48;
    for (int i = 0; i < n; i++) if (seen[i].o == obj && seen[i].cls == cls && seen[i].key == key) return;
    int slot = ns++ % 48; if (slot < 0) slot = 0;
    seen[slot].o = obj; seen[slot].cls = cls; seen[slot].key = key; (*lines)++;
    char v[300], props[160] = ""; const uint8_t *b, *en; CrushInfo ci = { 0 };
    if (def_props(obj, &b, &en))
        for (; b + TAG_SIZE <= en; b += TAG_SIZE) {
            const MsString *nm = (const MsString *)(b + TAG_NAME);
            if (nm->size && nm->size < 48 && strlen(props) + nm->size + 2 < sizeof props) { strncat(props, ms_cstr(nm), nm->size); strcat(props, " "); }
        }
    size_t pl = strlen(props); if (pl) props[pl - 1] = 0;
    crush_text(&ci, crush_answer(fauna, obj, &ci), v, sizeof v);
    logf_("crush: fauna %p %s %s object %p (props: %s): %s%s", fauna, dc ? "in direct control" : "under AI",
          stage == CN_LET_IN ? "is let into" : stage == CN_STOPPED ? "is stopped by" : "touches", obj, props[0] ? props : "none", v, ev);
}

static unsigned g_pairSeq;               /* counts the contact pairs that reach the pair function (fx_pair): the trace reads it */
/* ---- contact trace (fauna_dc_trace). One contact candidate with a fauna on either side, followed through the
   engine's own handler. a = the entity whose contact step holds the candidate, b = the candidate ---- */
#define TRACE_DC_LINES    90
#define TRACE_AI_LINES    40
#define TRACE_DC_UNITS    12       /* of the direct-control lines: other fauna and vehicles */
#define TRACE_DC_SOLDIERS 30
#define TRACE_AI_SOLDIERS 16
static struct { int on; DWORD tid; const uint8_t *a, *b; int built; unsigned calls, sent, ally; float rel[3]; uint8_t man[4]; } g_tr;
static int g_trDc, g_trAi, g_trDcUnits, g_trDcSoldiers, g_trAiSoldiers;
static struct { const uint8_t *a, *b; int code; } g_trSeen[96]; static int g_trSeenN;
static int chassis_manual(const uint8_t *e);

/* the engine's volume step for one contact pair (called by the pair constructor) */
static void fx_vol_step(void *pair)
{
    if (g_tr.on && pair && g_tr.tid == GetCurrentThreadId() && ((const uint8_t **)pair)[0] == g_tr.a && ((const uint8_t **)pair)[1] == g_tr.b) {
        unsigned c0 = g_pairSeq;
        g_volStepOrig(pair);
        g_tr.built = 1; g_tr.calls = g_pairSeq - c0;
        memcpy(g_tr.rel, (const uint8_t *)pair + PAIR_REL_VEL, sizeof g_tr.rel);
        memcpy(g_tr.man, (const uint8_t *)pair + PAIR_MANUAL, sizeof g_tr.man);
        return;
    }
    g_volStepOrig(pair);
}
/* volumes of an entity that can make a contact pair: not switched off, contact (bit 5) or touch (bit 3) */
static void trace_vols(const uint8_t *e, int *usable, int *all)
{
    *usable = *all = 0;
    const uint8_t *const *b = *(const uint8_t *const *const *)(e + g_entVolsOff), *const *en = *(const uint8_t *const *const *)(e + g_entVolsOff + 8);
    if (!b || en < b || en - b > 256) return;
    for (; b < en; b++) {
        const uint8_t *v = *b;
        if (!v || ((uintptr_t)v & 7)) continue;
        (*all)++;
        uint32_t able = *(const uint32_t *)(v + VOL_ABLE);
        if (!(v[VOL_STATE] & 0x20) && (able & 0x28)) (*usable)++;
    }
}
static void trace_props(const uint8_t *e, char *props, size_t n)
{
    const uint8_t *b, *en; props[0] = 0;
    if (def_props(e, &b, &en))
        for (; b + TAG_SIZE <= en; b += TAG_SIZE) {
            const MsString *nm = (const MsString *)(b + TAG_NAME);
            if (nm->size && nm->size < 48 && strlen(props) + nm->size + 2 < n) { strncat(props, ms_cstr(nm), nm->size); strcat(props, " "); }
        }
    size_t pl = strlen(props); if (pl) props[pl - 1] = 0;
}
static int trace_fauna(const uint8_t *e) { return (e[ENT_FLAGS] & 6) == 2 && is_fauna(e); }       /* an actor, not a soldier, with the fauna props */
/* a collider profile (set/colliders.set) starts with its name Tag */
static const char *collider_name(const void *profile, char *buf, size_t n)
{
    if (!profile || ((uintptr_t)profile & 7) || n < 2) return "?";
    const MsString *nm = (const MsString *)((const uint8_t *)profile + TAG_NAME);
    if (!nm->size || nm->size >= n || nm->size > 47 || nm->cap < 15 || nm->cap > 0x1000 || nm->size > nm->cap) return "?";
    if (nm->cap > 15 && (uintptr_t)nm->u.ptr < 0x10000) return "?";
    memcpy(buf, ms_cstr(nm), nm->size); buf[nm->size] = 0;
    return buf;
}
/* is this candidate worth a line: a fauna on either side (0.14.5: also when the candidate sits in the other entity's
   contact step). A driven fauna: objects, soldiers, a few other units; an AI fauna: objects and soldiers. Inside the
   budget. *fromOther: the fauna is the candidate b, the contact step is the other entity's */
static int trace_want(const uint8_t *a, const uint8_t *b, int *dc, int *fromOther)
{
    if (!g_okTrace || !a || !b || b == a || ((uintptr_t)b & 7)) return 0;
    if (g_trDc >= TRACE_DC_LINES && g_trAi >= TRACE_AI_LINES) return 0;
    const uint8_t *f, *o;
    if (trace_fauna(a)) { f = a; o = b; *fromOther = 0; }
    else if (trace_fauna(b)) { f = b; o = a; *fromOther = 1; }
    else return 0;
    int object = !(o[ENT_FLAGS] & 2), soldier = (o[ENT_FLAGS] & 4) != 0;
    if (object && g_okCrushInfo && o[g_entObstOff] == 0xFF) return 0;                               /* the untyped melee dummies */
    *dc = chassis_manual(f);
    if (*dc) return g_trDc < TRACE_DC_LINES && (object || (soldier ? g_trDcSoldiers < TRACE_DC_SOLDIERS : g_trDcUnits < TRACE_DC_UNITS));
    return g_trAi < TRACE_AI_LINES && (object || (soldier && g_trAiSoldiers < TRACE_AI_SOLDIERS));
}
static void trace_cand(uint8_t *a, void *cand, uint8_t *b, int dc, int fromOther)
{
    uint8_t *f = fromOther ? b : a, *o = fromOther ? a : b;                                       /* the fauna, the other entity */
    int kind = *(const int32_t *)cand, object = !(o[ENT_FLAGS] & 2), soldier = (o[ENT_FLAGS] & 4) != 0;
    uint32_t ff = g_okCrushInfo ? *(const uint32_t *)(f + g_entCrushFlagsOff) : 0, fo = g_okCrushInfo ? *(const uint32_t *)(o + g_entCrushFlagsOff) : 0;
    int simF = g_simFlagsOff ? (*(const uint32_t *)(f + g_simFlagsOff) & SIMF_ON) != 0 : -1, simO = g_simFlagsOff ? (*(const uint32_t *)(o + g_simFlagsOff) & SIMF_ON) != 0 : -1;
    int simB = fromOther ? simF : simO;                                                           /* the candidate: the engine's kind rule looks at it */
    int cols = *(void **)(f + g_entColliderOff) && *(void **)(o + g_entColliderOff);
    int tfo = cols ? g_colT(f, o) != 0 : -1, tof = cols ? g_colT(o, f) != 0 : -1;                 /* the engine's own filter, asked both ways */
    g_tr.a = a; g_tr.b = b; g_tr.built = 0; g_tr.calls = g_tr.sent = g_tr.ally = 0; g_tr.tid = GetCurrentThreadId(); g_tr.on = 1;
    g_candOrig(a, cand);
    g_tr.on = 0;
    int code = g_tr.built ? (g_tr.calls ? 4 : 3) : (kind && simB == 1) ? 0 : 1;
    int n = g_trSeenN < 96 ? g_trSeenN : 96;
    for (int i = 0; i < n; i++) if (g_trSeen[i].a == a && g_trSeen[i].b == b && g_trSeen[i].code == code) return;   /* said already for these two */
    g_trSeen[g_trSeenN % 96].a = a; g_trSeen[g_trSeenN % 96].b = b; g_trSeen[g_trSeenN % 96].code = code; g_trSeenN++;
    if (dc) { g_trDc++; if (soldier) g_trDcSoldiers++; else if (!object) g_trDcUnits++; } else { g_trAi++; if (soldier) g_trAiSoldiers++; }
    char props[200], what[320], res[420], where[96], cf[48], co[48];
    void *pf = g_entColliderOff ? *(void **)(f + g_entColliderOff) : NULL, *po = g_entColliderOff ? *(void **)(o + g_entColliderOff) : NULL;   /* the two collider profiles */
    trace_props(o, props, sizeof props);
    if (object && g_okCrushInfo && g_entPatherOff) { CrushInfo ci = { 0 }; crush_text(&ci, crush_answer(f, o, &ci), what, sizeof what); } else snprintf(what, sizeof what, "%s", ent_kind(o));
    if (code == 0) snprintf(res, sizeof res, fromOther ? "left to the fauna's own contact step" : "left to the other entity's own contact step");
    else if (code == 1) snprintf(res, sizeof res, "NO contact pair built (%s)", tfo == 0 && tof == 0 ? "the collider filter says no both ways"
                                 : tfo == 1 || tof == 1 ? "the filter passes one way: stopped by the resting rule or the link test" : "filter not asked");
    else {
        int uf, nf, uo, no; trace_vols(f, &uf, &nf); trace_vols(o, &uo, &no);
        int mf = fromOther ? 1 : 0, mo = fromOther ? 0 : 1;                                       /* the pair's A is a, its B is b */
        snprintf(res, sizeof res, "pair built: relative speed (%.3f %.3f %.3f), manual %u/%u, movement bits %u/%u; volumes that can make contact: fauna %d of %d, other %d of %d; pair function %s",
                 (double)g_tr.rel[0], (double)g_tr.rel[1], (double)g_tr.rel[2], g_tr.man[mf], g_tr.man[mo], g_tr.man[2 + mf], g_tr.man[2 + mo], uf, nf, uo, no,
                 code == 4 ? "RAN" : "not reached (no relative movement, or no two volumes touch)");
        if (code == 4) {
            size_t l = strlen(res);
            if (g_pairVolFlags) snprintf(res + l, sizeof res - l, " %u time(s): contact events sent in %u", g_tr.calls, g_tr.sent);
            else snprintf(res + l, sizeof res - l, " %u time(s)", g_tr.calls);
            if (g_tr.ally) { l = strlen(res); snprintf(res + l, sizeof res - l, ", %u dropped by this dll's ally filter (fauna_ai_ally_contact=0)", g_tr.ally); }
        }
    }
    if (fromOther) snprintf(where, sizeof where, "in the other entity's contact step (fauna %s)", simF == 1 ? "simulated" : simF == 0 ? "not simulated" : "?");
    else snprintf(where, sizeof where, "in the fauna's own contact step");
    float dx = *(const float *)(o + 0x74) - *(const float *)(f + 0x74), dy = *(const float *)(o + 0x78) - *(const float *)(f + 0x78);   /* entity origin, as follow.c reads it */
    logf_("%s trace: fauna %p - %s %p (props: %s): %s; candidate kind %d; fauna %s, other %s%s; colliders \"%s\" / \"%s\"; collider filter fauna->other %s, other->fauna %s; %s; %s; origins %.1f m apart",
          dc ? "dc" : "ai", f, object ? "object" : soldier ? "soldier" : "unit", o, props[0] ? props : "none", what, kind,
          !g_okCrushInfo ? "?" : (ff & ENT_RESTING) ? "resting" : "not resting", !g_okCrushInfo ? "?" : (fo & ENT_RESTING) ? "resting" : "not resting",
          simO == 1 ? ", simulated" : simO == 0 ? ", not simulated" : "", collider_name(pf, cf, sizeof cf), collider_name(po, co, sizeof co),
          tfo < 0 ? "?" : tfo ? "yes" : "no", tof < 0 ? "?" : tof ? "yes" : "no", res, where,
          (double)(__builtin_sqrtf(dx * dx + dy * dy) / 20.0f));
}
/* the engine's contact step calls this per candidate (hooked only while the contact trace is on) */
static void fx_cand(void *a, void *cand)
{
    if (a && cand) {
        const uint8_t *h = *(const uint8_t *const *)((const uint8_t *)cand + 8);
        uint8_t *b = h ? *(uint8_t *const *)(h + g_candEntOff) : NULL;
        int dc = 0, fromOther = 0;
        if (trace_want(a, b, &dc, &fromOther)) { trace_cand(a, cand, b, dc, fromOther); return; }
    }
    g_candOrig(a, cand);
}
/* both originals are in place before the engine can reach the hooks (redirect_call fills *orig first) */
static int install_dc_trace(void)
{
    if (!g_candSite || !g_volStepSite) return 0;
    if (!redirect_call(g_candSite, (void *)fx_cand, (void **)&g_candOrig, "contact trace (contact candidates)")) { g_candOrig = NULL; return 0; }
    return redirect_call(g_volStepSite, (void *)fx_vol_step, (void **)&g_volStepOrig, "contact trace (volume step)");
}

/* ---- a fauna on a foot chassis keeps its own collider profile (finder: find_keep_collider, above) ---- */
/* the handler, for every foot chassis (soldiers too). A fauna gets back the profile it had before the call */
static void fx_foot_control(void *ch)
{
    uint8_t *e = g_wantKeepCollider && g_keepColOff ? foot_fauna(ch) : NULL;
    void *own = e ? *(void **)(e + g_keepColOff) : NULL;
    g_footControlOrig(ch);
    if (!e || !own) return;
    void *now = *(void **)(e + g_keepColOff);
    if (now == own) return;
    *(void **)(e + g_keepColOff) = own;
    static int logged;
    if (logged < 8) {
        char a[48], b[48]; logged++;
        logf_("collider: fauna %p %s direct control - the foot chassis set the collider profile \"%s\"; its own profile \"%s\" is kept",
              e, (g_footManualOff && *(const int32_t *)((const uint8_t *)ch + g_footManualOff)) ? "enters" : "leaves",   /* the foot chassis' own field (the ally filter's offsets need not be there) */
              collider_name(now, a, sizeof a), collider_name(own, b, sizeof b));
    }
}
static int install_keep_collider(void)
{
    if (g_footControlSlot < 0) return 0;
    if (!vt_hook(g_vtFoot, g_footControlSlot, (void *)fx_foot_control, (void **)&g_footControlOrig)) { logf_("keep collider: the eChassisFoot vtable could not be written"); return 0; }
    return 1;
}

static uint8_t fx_vol_hit(void *ctx, void *shape, void *probe, void *xform, void *out)
{
    uint8_t *fauna = g_pushFauna, *owner = NULL;
    int stopped = 0;
    if (fauna && xform && g_pushTid == GetCurrentThreadId()) {
        owner = *(uint8_t **)((uint8_t *)xform - g_volXformOff + VOL_OWNER);
        if (owner && owner != fauna && !((uintptr_t)owner & 7)) {
            uint8_t fl = owner[ENT_FLAGS];
            int human = (fl & 4) != 0, object = !(fl & 2);         /* bit2 human; no bit1 = not an actor (no chassis):
                                                                     fence, crate, tree... (as the engine's contact code tells them) */
            if (human || (object && g_contactObjects)) {
                /* an object: only one the fauna's pather class can crush; every object while that rule is not readable */
                CrushInfo ci = { 0 }; int let = 1;
                if (object && g_okCrushInfo && g_entPatherOff) let = crush_answer(fauna, owner, &ci);
                if (let) {
                    static int logged; static const uint8_t *last;                  /* a unit / object once in a row, 8 lines */
                    if (logged < 8 && owner != last) { last = owner; logged++; logf_("contact: fauna %p in direct control walks into %s %p (no push-back)", fauna, human ? "soldier" : "object", owner); }
                    if (object) crush_note(fauna, owner, NULL, CN_LET_IN, 1);
                    return 0;
                }
                stopped = 1;                                                        /* the engine's test decides */
            }
        } else owner = NULL;
    }
    uint8_t r = g_volHitOrig(ctx, shape, probe, xform, out);
    if (r && owner) {
        static int logged; static const uint8_t *last;
        if (logged < 8 && owner != last) {
            last = owner; logged++;
            logf_("contact: fauna %p in direct control pushed back by %s %p (flags 0x%02X)%s", fauna, ent_kind(owner), owner, owner[ENT_FLAGS],
                  stopped ? " - its pather class cannot crush it" : "");
        }
        if (stopped) crush_note(fauna, owner, NULL, CN_STOPPED, 1);
    }
    return r;
}
static uint8_t fx_class_by_name(void *name)
{
    uint8_t *e = g_pushFauna;
    if (e && g_pushTid == GetCurrentThreadId()) {
        uint8_t c = e[g_entPatherOff];
        static int logged; if (logged < 2) { logged++; logf_("contact: fauna %p in direct control - collision step uses its own pather class %u (soldier class %u)", e, c, g_classOrig(name)); }
        return c;
    }
    return g_classOrig(name);
}
static void *fx_push_step(void *ch, void *dir, void *target, void *out, uint64_t a5, uint64_t a6)
{
    uint8_t *e = foot_fauna(ch);
    if (!e || !*(int32_t *)((uint8_t *)ch + g_footManualOff)) return g_pushStepOrig(ch, dir, target, out, a5, a6);
    if (g_dcPather == DCP_OFF) { ((float *)dir)[0] = ((float *)dir)[1] = 0.0f; return dir; }  /* no push-back step (like AI movement) */
    uint8_t *prevF = g_pushFauna; DWORD prevT = g_pushTid;                 /* (not expected to nest) */
    g_pushTid = GetCurrentThreadId(); g_pushFauna = e;
    void *r = g_pushStepOrig(ch, dir, target, out, a5, a6);
    g_pushFauna = prevF; g_pushTid = prevT;
    return r;
}
/* every original is in place before the engine can reach its hook (redirect_call fills *orig before it changes the
   call; 0.14.8 - they used to be stored after the call was already redirected) */
static int install_contact(void)
{
    int n = 0;
    if (g_dcPather != DCP_OFF) {
        if (!redirect_call(g_volHitSite, (void *)fx_vol_hit, (void **)&g_volHitOrig, "contact (volume test)")) return 0;
        if (g_dcPather == DCP_OWN && !(g_classSite && redirect_call(g_classSite, (void *)fx_class_by_name, (void **)&g_classOrig, "contact (step pather class)"))) {
            g_dcPather = DCP_HUMAN; logf_("contact: the step keeps the soldier pather class");
        }
    }
    for (int i = 0; i < g_pushSiteN; i++)
        if (redirect_call(g_pushSites[i], (void *)fx_push_step, (void **)&g_pushStepOrig, "contact (collision step)")) n++;
    return n > 0;
}

/* AI fauna vs allies */
static int chassis_manual(const uint8_t *e)
{
    const uint8_t *ch = *(const uint8_t *const *)(e + g_pairChassisOff);
    return ch && *(const int32_t *)(ch + g_chManualOff) != 0;
}
static int relation(const uint8_t *a, const uint8_t *b)       /* the engine's R(a, b, 0): 2 = friendly */
{
    unsigned pa = a[g_plOff], pb = b[g_plAltOff];
    if (pa == pb || pa == b[g_plOff]) return 2;
    pb = b[g_plOff];
    if (pa >= g_plMax || pb >= g_plMax) return 0;
    const int32_t *t = *g_dipTable;
    return t ? t[pb * (unsigned)*g_dipStride + pa] : 0;
}
static int ally_skip(uint8_t *a, uint8_t *b)                   /* a: an AI-controlled fauna; b: an allied actor not driven by the player */
{
    if (!(a[ENT_FLAGS] & 2) || !(b[ENT_FLAGS] & 2) || !is_fauna(a) || chassis_manual(a) || chassis_manual(b)) return 0;
    if (g_allyVehicles && !(b[ENT_FLAGS] & 4) && !is_fauna(b)) return 0;        /* ini: allied vehicles still contacted */
    return relation(a, b) == 2;
}
static void fx_pair(void *pair)
{
    uint8_t *a = pair ? ((uint8_t **)pair)[0] : NULL, *b = pair ? ((uint8_t **)pair)[1] : NULL;
    g_pairSeq++;                                                           /* the contact trace counts the pairs of the candidate it follows */
    if (a && b) {
        int traced = g_tr.on && a == g_tr.a && b == g_tr.b && g_tr.tid == GetCurrentThreadId();   /* the pair the trace follows */
        int ab = ally_skip(a, b);
        if (ab || ally_skip(b, a)) {
            uint8_t *f = ab ? a : b, *o = ab ? b : a;
            if (traced) g_tr.ally++;
            static int logged; if (logged < 8) { logged++; logf_("ally contact: AI fauna %p - contact with allied %s %p skipped", f, ent_kind(o), o); }
            return;
        }
        /* diagnostics. A fauna and an object: the crush log, under AI too. Anything a controlled fauna
           touches: the first 8, a unit once in a row */
        int objA = !(a[ENT_FLAGS] & 2), objB = !(b[ENT_FLAGS] & 2);
        if (traced) { int okF, okO; if (pair_vol_state(pair, a, &okF, &okO) > 0) g_tr.sent++; }
        if (g_okCrushInfo && objA != objB && (g_crushDcLines < CRUSH_DC_LINES || g_crushAiLines < CRUSH_AI_LINES)) {
            uint8_t *f = objA ? b : a, *o = objA ? a : b;
            if (is_fauna(f)) crush_note(f, o, pair, CN_TOUCH, chassis_manual(f));
        }
        static int dcLogged; static const uint8_t *dcLast;
        if (dcLogged < 8) {
            uint8_t *f = is_fauna(a) && chassis_manual(a) ? a : is_fauna(b) && chassis_manual(b) ? b : NULL;
            uint8_t *o = f == a ? b : a;
            if (f && o != dcLast && ((o[ENT_FLAGS] & 2) || !g_okCrushInfo || o[g_entObstOff] != 0xFF)) { dcLast = o; dcLogged++; logf_("contact: fauna %p in direct control touches %s %p", f, ent_kind(o), o); }
        }
    }
    g_pairOrig(pair);
}
static int install_ally_filter(void)
{
    return redirect_call(g_pairSite, (void *)fx_pair, (void **)&g_pairOrig, "ally contact (contact pair)");   /* the original first, then the call */
}
#endif /* FX_TEST */
