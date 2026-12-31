/* GEM MeleeChase - melee chase logic
 * Part of the unity build: #included by gem_meleechase.c, not compiled on its own.
 *
 * HUMANS: nothing (0.5.0). The fight-distance multiplier (two Human::eOutdoorsBattle vtable slots + the eAttack const
 *   read) is removed: infantry melee belongs to GEM MeleeStance (stance, draw, charge, blow reach), and two DLLs moving
 *   the same hand-fight distance worked against each other. The "fight/distance" readers are still LOCATED, read-only:
 *   they are how find_weapons() reaches GetCurrentWeapon, the weapon list and Tag(const char*), which the vehicle part
 *   needs. Every hook below skips human entities.
 *
 * VEHICLES / FAUNA (approach)
 *   The vehicle brain (Actor::eVS_Root) has an "approach" behaviour: when its target is out of weapon range it
 *   gives itself ONE move order (Order::eMoveTask) into a circle of 0.95 x weapon range around the target's
 *   position at that moment. While that order runs the state does not run again, so a moving target is chased
 *   to where it WAS, and only then re-approached. For a unit with a melee-tagged weapon GEM MeleeChase:
 *   - re-plans the running approach when the point it drives to is off by a fraction of the remaining distance;
 *   - for a melee-reach approach, drives to contact_factor x reach (not the edge) and aims ahead of the target;
 *   - keeps pursuing a target that backs off inside weapon range (vanilla waits until it leaves range);
 *   - stops only when the target is in reach and not getting away. smooth_repath: re-plans don't brake.
 *   ai_prioritize_melee / ai_prioritize_ranged replace the approach range the brain computed: entity tags first (0.5.4,
 *   script can switch them at runtime), then def props.
 *
 * Simulation: it changes AI decisions. Every multiplayer peer needs the DLL (like GEM Fauna's squads).
 */

/* ------------------------------------------------------------------------------------ */
/* engine layout (found at startup)                                                     */
/* ------------------------------------------------------------------------------------ */
#define ENT_FLAGS    0x30        /* byte: bit1 alive / in scene, bit2 human, bit3 vehicle class */
#define ENT_POS      0x74        /* float x, y, z (world units) */
#define WORLD_SCALE  20.0f       /* world units per metre */
#define TAG_SIZE     0x60
#define TAG_NAME     0x40        /* MSVC std::string inside a Tag */

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;

/* weapons: entity +o_weaponry -> weaponry; GetCurrentWeapon(weaponry) -> weapon in hands (or first weapon);
   weaponry +o_wlistBeg/End = vector<weapon*>; weapon +o_weapItem -> item entity; item +o_itemTagBeg/End = vector<Tag> */
typedef void *(*GetWeaponFn)(void *weaponry);
static GetWeaponFn g_getWeapon;
static uint32_t o_weaponry, o_wlistBeg, o_wlistEnd, o_weapItem, o_itemTagBeg, o_itemTagEnd;
static int g_okWeapons;

/* weapon finder (find_weapons): walks the human battle state's "fight/distance" readers to reach the weapon getter.
   Read-only since 0.5.0: nothing here is hooked any more. */
typedef void  (*TagCtorCStrFn)(void *tag, const char *s);
typedef float (*ConstGetFn)(void *brain, void *tag, float def);         /* brain const (metres) x world scale */
typedef uint64_t (*SlotFn)(void *self, uint64_t a, uint64_t b, uint64_t c);
static TagCtorCStrFn g_tagCtorCStr;
static ConstGetFn g_constGet;
static uint8_t *g_fdStr, *g_fdSiteState, *g_fdSiteAttack;               /* "fight/distance"; its two readers' getter calls */
static uint32_t o_fightOff;                                             /* eOutdoorsBattle: cached fight distance */
static uint32_t o_hStateBrain, o_hBrainEntity;                          /* state +x -> brain, brain +x -> entity */
static void **g_vtBattle;                                               /* Human::eOutdoorsBattle */
#define MAX_HSLOTS 4
static int g_hSlot[MAX_HSLOTS], g_hSlotN;

/* vehicles */
typedef void *(*MoveCircleFn)(void *circle, uint64_t flags);
typedef uint64_t (*UpdateFn)(void *order, uint64_t phase, uint64_t a, uint64_t b);
typedef void (*FinishSubFn)(void *order);
static void **g_vtVsRoot, **g_vtMoveTask;
static void **g_vtCircle;                                               /* gem_melee 0.1.40 player charge: eBoundingCircle2 */
static uint32_t o_setAiOrder;                                           /* gem_melee 0.1.40: brain vtable slot that takes the AI order */
static SlotFn g_vsTickOrig;
static MoveCircleFn g_moveCircle, g_moveCircleOrig;
static UpdateFn g_mtUpdateOrig;
typedef void *(*DtorFn)(void *self, uint64_t flags);
static DtorFn g_mtDtorOrig;
static FinishSubFn g_finishSub;                                          /* eMoveTask phase 2 minus the chassis stop */
static uint8_t *g_apSite;                                               /* "approach": call eMoveTask(circle) */
static uint32_t o_vStateBrain, o_vBrainEntity, o_vMode, o_vRecBeg, o_vRecEnd, o_recX, o_recY, o_aiOrder;
static volatile uint32_t *g_simTime;                                    /* simulation time, ms */
static int g_okVehicle;

/* weapon priority props (vehicles / fauna): override the approach range the vehicle brain computed */
typedef float (*WeaponRangeFn)(void *weapon);                           /* world units */
static WeaponRangeFn g_weaponRange;
static uint32_t o_approach;                                             /* brain: approach range (world units), -1 = none */
static uint32_t o_recEnt;                                               /* target record -> target entity (compared only) */
static uint32_t o_entDef, o_defPropBeg, o_defPropEnd;                   /* entity -> def; def {props} = vector<Tag> */
static char g_propMelee[48] = "ai_prioritize_melee", g_propRanged[48] = "ai_prioritize_ranged";
static int g_okPriority, g_wantPriority = 1;
/* 0.5.4: the same two names as ENTITY tags ({tags add "ai_prioritize_melee"} from script) override the def props.
   Precedence: tag melee, tag ranged, prop melee, prop ranged. o_entTags = entity +x -> vector<Tag> (begin, end at +8);
   0 = not found: def props only. */
static uint32_t o_entTags;

/* hold ranged fire in melee: the vehicle target evaluation hands each weapon its target with Weapon::SetTarget(weapon,
   eTarget*, a, mode, b); an eTarget of type 0 clears it (SetTarget then calls Clear(weapon, 1)) */
typedef uint64_t (*SetTargetFn)(void *weapon, void *desc, uint64_t a, uint64_t mode, uint64_t b);
typedef uint64_t (*ClearTargetFn)(void *weapon, uint64_t how);
typedef uint64_t (*EvalFn)(void *brain, uint64_t a, uint64_t b, uint64_t c);
static SetTargetFn g_setTarget;
static ClearTargetFn g_clearTarget;
static uint8_t *g_evalFn, *g_evalJump;                                  /* target evaluation; the one jump/call into it */
#define MAX_ST_SITES 8
static uint8_t *g_stSites[MAX_ST_SITES]; static int g_stSiteN;
static uint32_t o_weapOwner;                                            /* weapon -> owner entity */
static int g_okHold, g_wantHold = 1;
static float g_holdFactor = 1.0f;

/* settings */
static char  g_meleeTag[48] = "melee"; static size_t g_meleeTagLen = 5;
/* 0.5.1: second melee word for vehicle weapons. The engine gives the word "melee" a meaning of its own on weapons (it applies
   the human Melee skill; a "pattern gun" vehicle weapon tagged melee crashed the server at spawn), so vehicle guns carry this one */
static char  g_meleeTag2[48] = "veh_melee"; static size_t g_meleeTag2Len = 9;
/* re-plan threshold = clamp(distance x fraction, min, max); checks every repathMs, or repathMsClose within closeRange */
static float g_repathFrac = 0.25f, g_repathMin = 1.0f * WORLD_SCALE, g_repathMax = 10.0f * WORLD_SCALE;
static uint32_t g_repathMs = 500, g_repathMsClose = 200;
static float g_closeRange = 10.0f * WORLD_SCALE;
/* close combat: goal radius = melee reach x contact; aim lead_seconds ahead (at most lead_max); pursue a target backing
   off faster than g_recede even inside weapon range */
static float g_contact = 0.5f, g_leadSec = 0.6f, g_leadMax = 6.0f * WORLD_SCALE, g_recede = 0.3f * WORLD_SCALE;
static int   g_pursue = 1, g_okClose;
/* chase_always: a melee unit (melee-only, or ai_prioritize_melee) pursues whenever its target is outside 90% of its
   reach, not only when the target backs off; chase_run_mode: movement mode set on the chassis for a chase (-1 = keep) */
static int   g_chaseAlways = 1, g_chaseMode = 2;
static uint32_t o_chassis, o_modeSlot;                                   /* entity -> chassis; chassis vtable byte offset of SetMovementMode */
static int   g_smooth = 1, g_logChase = 1;
/* gem_melee 0.1.41-g5 player charge: [meleechase] player_charge_max_m (0 = any target the unit has), player_charge_melee_only,
   player_charge_diag (lines per mission since 0.1.59-g2; 0 = off) */
static float g_pcMax = 0.0f;
static int   g_pcMeleeOnly = 1, g_pcDiagMax = 300;
/* gem_melee 0.1.59-g2 player hunt (Gustavo, Dec 28 2026: "all faunas [do not chase] when they are in user controlled mode";
   ranged ones should "freely move, if it switches to melee priority mode, then charge"): [meleechase] player_approach (a
   player's ranged-stance unit in free move walks to weapon range of its target, as the AI does), player_approach_props (def
   props that enable it; empty = every vehicle-class unit), player_approach_range_factor (goal = longest ranged weapon's
   range x this), player_hunt_no_follow (the squad follow leaves a hunting member alone), player_charge_diag_hold (lines per
   mission of the 'hold position' refusal, the common and uninteresting one) */
static int   g_pApproach = 0, g_pNoFollow = 1, g_pcDiagHold = 20;
static float g_pApFactor = 0.85f;
static char  g_pApProps[128] = "fauna_main";

/* ------------------------------------------------------------------------------------ */
/* helpers                                                                              */
/* ------------------------------------------------------------------------------------ */
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

static int rd_u32(const uint8_t *p) { return *(const int32_t *)p; }
static uint8_t *rel32_target(uint8_t *insn, int len) { return insn + len + rd_u32(insn + len - 4); }

/* Tags are interned: two Tags are equal when their first qword (the id) is equal (the engine's Tag== at exe+0x556810).
   The ids of the melee tag and the two priority props are built once, lazily on the first engine call that needs them
   (engine thread, after CRT init), with the engine's Tag(const char*) ctor. Until then / without the ctor: name compare. */
static uint64_t g_idMelee, g_idMelee2, g_idPropMelee, g_idPropRanged;
static volatile LONG g_idState;                                         /* 0 none, 1 building, 2 ready, 3 unavailable */
static TagCtorCStrFn g_tagCtorForIds;                                   /* set by find_weapons (Tag::Tag(const char*)) */
static int ids_ready(void)
{
#ifdef FX_TEST
    return 0;
#else
    if (g_idState == 2) return 1;
    if (g_idState != 0) return 0;
    if (InterlockedCompareExchange(&g_idState, 1, 0) != 0) return 0;
    if (!g_tagCtorForIds) { g_idState = 3; return 0; }
    static uint8_t buf[4][TAG_SIZE * 2] __attribute__((aligned(16)));   /* never freed */
    const char *names[4] = { g_meleeTag, g_propMelee, g_propRanged, g_meleeTag2 };
    uint64_t *ids[4] = { &g_idMelee, &g_idPropMelee, &g_idPropRanged, &g_idMelee2 };
    for (int i = 0; i < 4; i++) {
        if (!names[i][0]) { *ids[i] = 0; continue; }                       /* second melee word switched off */
        char low[48]; size_t k = 0;
        for (; names[i][k] && k < sizeof low - 1; k++) low[k] = (char)((names[i][k] >= 'A' && names[i][k] <= 'Z') ? names[i][k] + 32 : names[i][k]);
        low[k] = 0;
        g_tagCtorForIds(buf[i], low);
        *ids[i] = *(uint64_t *)buf[i];
    }
    MemoryBarrier();
    g_idState = 2;
    return 1;
#endif
}

/* safety: for the first checks, the id result is compared with the name compare; any disagreement turns ids off */
static volatile LONG g_idChecks, g_idPos;                               /* checks done / of which positive (both agreed on a hit) */
#define IDS_TRUSTED (g_idChecks > 400 && g_idPos > 5)
static int id_verify(int byId, int byName, const char *what)
{
    if (byId != byName) {
        g_idState = 3;
#ifndef FX_TEST
        logf_("tag ids disagree with names for \"%s\" - using name compares", what);
#endif
        return byName;
    }
#ifndef FX_TEST
    if (byId) InterlockedIncrement(&g_idPos);
#endif
    return byId;
}

/* does the tag vector [beg,end) contain the melee tag */
static int tags_have_melee(uint8_t *beg, uint8_t *end)
{
    if (!beg || end < beg || (size_t)(end - beg) > TAG_SIZE * 256) return 0;
    int byId = -1;
    if (ids_ready()) {
        byId = 0;
        for (uint8_t *t = beg; t + TAG_SIZE <= end; t += TAG_SIZE)
            if (*(uint64_t *)t == g_idMelee || (g_meleeTag2Len && *(uint64_t *)t == g_idMelee2)) { byId = 1; break; }
        if (IDS_TRUSTED) return byId;
    }
    int byName = 0;
    for (uint8_t *t = beg; t + TAG_SIZE <= end && !byName; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_NAME);
        if (s->size == g_meleeTagLen && !_strnicmp(ms_cstr(s), g_meleeTag, g_meleeTagLen)) byName = 1;
        else if (g_meleeTag2Len && s->size == g_meleeTag2Len && !_strnicmp(ms_cstr(s), g_meleeTag2, g_meleeTag2Len)) byName = 1;
    }
    if (byId < 0) return byName;
#ifndef FX_TEST
    InterlockedIncrement(&g_idChecks);
#endif
    return id_verify(byId, byName, g_meleeTag);
}
static int weapon_is_melee(uint8_t *w)
{
    if (!w) return 0;
    uint8_t *item = *(uint8_t **)(w + o_weapItem);
    if (!item) return 0;
    return tags_have_melee(*(uint8_t **)(item + o_itemTagBeg), *(uint8_t **)(item + o_itemTagEnd));
}
/* which of the two priority names a Tag vector [b,en) holds (case-insensitive names, or the interned ids once trusted):
   bit 1 = prop_prioritize_melee, bit 2 = prop_prioritize_ranged. Used for the def {props} and (0.5.4) the entity tags. */
#define PRIO_MELEE  1
#define PRIO_RANGED 2
static int tags_priority_bits_by_name(uint8_t *b, uint8_t *en)  /* caller checked [b,en) */
{
    size_t nm = strlen(g_propMelee), nr = strlen(g_propRanged);
    int bits = 0;
    for (uint8_t *t = b; t + TAG_SIZE <= en; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_NAME);
        if (nm && s->size == nm && !_strnicmp(ms_cstr(s), g_propMelee, nm)) bits |= PRIO_MELEE;
        else if (nr && s->size == nr && !_strnicmp(ms_cstr(s), g_propRanged, nr)) bits |= PRIO_RANGED;
    }
    return bits;
}
static int tags_priority_bits(uint8_t *b, uint8_t *en, size_t maxTags)
{
    if (!b || en < b || (size_t)(en - b) > TAG_SIZE * maxTags) return 0;
    size_t nm = strlen(g_propMelee), nr = strlen(g_propRanged);
    int byId = -1;
    if (ids_ready()) {
        byId = 0;
        for (uint8_t *t = b; t + TAG_SIZE <= en; t += TAG_SIZE) {
            uint64_t id = *(uint64_t *)t;
            if (nm && id == g_idPropMelee) byId |= PRIO_MELEE;
            else if (nr && id == g_idPropRanged) byId |= PRIO_RANGED;
        }
        if (IDS_TRUSTED) return byId;
    }
    int byName = tags_priority_bits_by_name(b, en);
    if (byId < 0) return byName;
#ifndef FX_TEST
    InterlockedIncrement(&g_idChecks);
#endif
    return id_verify(byId, byName, "ai priority props / tags");
}
static int def_priority_bits(uint8_t *e)
{
    uint8_t *def = *(uint8_t **)(e + o_entDef);
    return def ? tags_priority_bits(*(uint8_t **)(def + o_defPropBeg), *(uint8_t **)(def + o_defPropEnd), 256) : 0;
}
/* log only: the same answer by name compare alone. No ids_ready / id_verify and no g_idChecks / g_idPos, so logging
   (a per-machine ini choice) never moves the id-trust state the decision path reads. */
static int def_priority_bits_quiet(uint8_t *e)
{
    uint8_t *def = *(uint8_t **)(e + o_entDef);
    if (!def) return 0;
    uint8_t *b = *(uint8_t **)(def + o_defPropBeg), *en = *(uint8_t **)(def + o_defPropEnd);
    if (!b || en < b || (size_t)(en - b) > TAG_SIZE * 256) return 0;
    return tags_priority_bits_by_name(b, en);
}
static int bits_to_priority(int bits) { return (bits & PRIO_MELEE) ? 2 : (bits & PRIO_RANGED) ? 1 : 0; }


/* ------------------------------------------------------------------------------------ */
/* finders                                                                              */
/* ------------------------------------------------------------------------------------ */

/* weapon -> item -> item tags, as read by the AI's "can take this pose" test (held item tagged cannot_lie):
   mov rax,[rax+ITEM] ; mov rdi,[rax+TAGS_END] ; mov rbx,[rax+TAGS_BEG]  (TAGS_END = TAGS_BEG + 8) */
static int find_weapon_layout(void)
{
    static const uint8_t pat[] = { 0x48, 0x8B, 0x80 };
    int hits = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p - 24, pat, 3)); p++) {
        if (p[5] || p[6] || p[7] != 0x48 || p[8] != 0x8B || p[9] != 0xB8 || p[14] != 0x48 || p[15] != 0x8B || p[16] != 0x98) continue;
        uint32_t item = *(uint32_t *)(p + 3), end = *(uint32_t *)(p + 10), beg = *(uint32_t *)(p + 17);
        if (item > 0x200 || end != beg + 8 || beg < 0x400 || beg > 0x4000) continue;
        if (!hits) { o_weapItem = item; o_itemTagBeg = beg; o_itemTagEnd = end; }
        else if (item != o_weapItem || beg != o_itemTagBeg) { logf_("weapons: held-item tag reads disagree"); return 0; }
        hits++;
    }
    if (!hits) { logf_("weapons: held-item tag read not found"); return 0; }
    logf_("weapons: weapon +0x%X -> item, item tags +0x%X..+0x%X (%d site(s))", o_weapItem, o_itemTagBeg, o_itemTagEnd, hits);
    return 1;
}

/* the two "fight/distance" readers: lea rdx,str ; ... call Tag::Tag(cstr) ; ... call ConstGet(brain, tag, def) */
static int fd_site(uint8_t *lea, uint8_t **ctor, uint8_t **getSite, uint8_t **getFn)
{
    uint8_t *s1, *s2;
    *ctor = next_call(lea + 7, 0x20, &s1);
    if (!*ctor) return 0;
    *getFn = next_call(s1 + 5, 0x40, &s2);
    if (!*getFn) return 0;
    *getSite = s2;
    return 1;
}

/* 0.5.0: was find_human. Locates (never patches) the human battle state's "fight/distance" readers, because one of those
   slots is the shortest known road to GetCurrentWeapon, the entity's weaponry offset and the weapon list; also the
   Tag(const char*) ctor used for the interned tag ids. The log lines keep their "human:" prefix. */
static int find_weapons(void)
{
    g_fdStr = find_cstr("fight/distance");
    if (!g_fdStr) { logf_("human: \"fight/distance\" not found"); return 0; }
    uint8_t *sites[4]; int n = 0;
    for (int k = 0; k < 4 && n < 4; k++) { uint8_t *l = find_lea_to(g_fdStr, k); if (!l) break; if (l[0] == 0x48 && l[1] == 0x8D && l[2] == 0x15) sites[n++] = l; }
    if (n != 2) { logf_("human: expected 2 readers of \"fight/distance\", found %d", n); return 0; }
    uint8_t *ctor[2], *gs[2], *gf[2];
    for (int i = 0; i < 2; i++) if (!fd_site(sites[i], &ctor[i], &gs[i], &gf[i])) { logf_("human: reader %d not recognised", i); return 0; }
    if (gf[0] != gf[1] || ctor[0] != ctor[1]) { logf_("human: the two readers call different functions"); return 0; }
    g_constGet = (ConstGetFn)gf[0]; g_tagCtorCStr = (TagCtorCStrFn)ctor[0]; g_tagCtorForIds = g_tagCtorCStr;
    /* the state's reader stores the result: movss [reg+disp32],xmm0 within 0x20 bytes after the call */
    int stateIdx = -1;
    for (int i = 0; i < 2 && stateIdx < 0; i++)
        for (uint8_t *q = gs[i] + 5; q < gs[i] + 0x20; q++)
            if (q[0] == 0xF3 && q[1] == 0x0F && q[2] == 0x11 && (q[3] & 0xC0) == 0x80 && (q[3] & 7) != 4) {
                o_fightOff = *(uint32_t *)(q + 4); stateIdx = i; break;
            }
    if (stateIdx < 0 || o_fightOff < 0x100 || o_fightOff > 0x2000) { logf_("human: cached fight distance field not found"); return 0; }
    g_fdSiteState = gs[stateIdx]; g_fdSiteAttack = gs[1 - stateIdx];

    g_vtBattle = find_vtable_rtti(".?AUeOutdoorsBattle@Human@@");
    if (!g_vtBattle) { logf_("human: Human::eOutdoorsBattle vtable not found"); return 0; }
    /* slots whose function reads the cached field: movss xmm,[reg+off] (optional REX 41..47), one pass over .text */
    uint32_t fns[12]; int nfn = 0;
    while (nfn < 12 && in_text(g_vtBattle[nfn])) { fns[nfn] = (uint32_t)((uint8_t *)g_vtBattle[nfn] - g_base); nfn++; }
    int hit[12] = { 0 };
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p - 8, (const uint8_t *)"\xF3", 1)); p++) {
        uint8_t *q = p + 1; if ((q[0] & 0xF0) == 0x40) q++;
        if (q[0] != 0x0F || q[1] != 0x10 || (q[2] & 0xC0) != 0x80 || (q[2] & 7) == 4) continue;
        if (*(uint32_t *)(q + 3) != o_fightOff) continue;
        uint32_t f = func_of(p);
        for (int s = 0; s < nfn; s++) if (fns[s] == f) hit[s] = 1;
    }
    g_hSlotN = 0;
    for (int s = 0; s < nfn; s++)
        if (hit[s]) { if (g_hSlotN >= MAX_HSLOTS) { logf_("human: too many slots read the field"); return 0; } g_hSlot[g_hSlotN++] = s; }
    if (g_hSlotN < 1) { logf_("human: no eOutdoorsBattle slot reads the field"); return 0; }

    /* in one of those slots: mov rcx,[rcx+B] (state->brain) ... mov rcx,[rcx+E] (brain->entity) ... mov rcx,[rcx+W] ; call GetCurrentWeapon */
    for (int i = 0; i < g_hSlotN && !g_getWeapon; i++) {
        uint8_t *f = (uint8_t *)g_vtBattle[g_hSlot[i]];
        uint32_t b = 0, e = 0;
        for (uint8_t *q = f; q < f + 0x80; q++) {
            if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x49) { if (!b) b = q[3]; else if (!e) e = q[3]; }
            if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x89 && q[7] == 0xE8 && b && e) {
                o_hStateBrain = b; o_hBrainEntity = e; o_weaponry = *(uint32_t *)(q + 3);
                g_getWeapon = (GetWeaponFn)rel32_target(q + 7, 5); break;
            }
        }
    }
    if (!g_getWeapon || !in_text((void *)g_getWeapon) || o_weaponry < 0x400 || o_weaponry > 0x4000) { logf_("human: weapon getter not found"); return 0; }
    /* GetCurrentWeapon falls back to the first weapon of the list: mov rax,[rcx+L] ; cmp rax,[rcx+L+8] */
    for (uint8_t *q = (uint8_t *)g_getWeapon; q < (uint8_t *)g_getWeapon + 0x40; q++)
        if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x41 && q[4] == 0x48 && q[5] == 0x3B && q[6] == 0x41 && q[7] == q[3] + 8) { o_wlistBeg = q[3]; o_wlistEnd = q[7]; break; }
    if (!o_wlistBeg) { logf_("human: weapon list not found in the weapon getter"); return 0; }
    logf_("human: fight distance field +0x%X, slots", o_fightOff);
    for (int i = 0; i < g_hSlotN; i++) logf_("  eOutdoorsBattle slot %d = exe+0x%llX", g_hSlot[i], EXE_OFF(g_vtBattle[g_hSlot[i]]));
    logf_("human: const getter exe+0x%llX, eAttack reader call exe+0x%llX, state->brain +0x%X, brain->entity +0x%X",
          EXE_OFF(g_constGet), EXE_OFF(g_fdSiteAttack), o_hStateBrain, o_hBrainEntity);
    logf_("weapons: entity +0x%X -> weaponry, current weapon exe+0x%llX, list +0x%X..+0x%X", o_weaponry, EXE_OFF(g_getWeapon), o_wlistBeg, o_wlistEnd);
    return 1;
}

static int find_vehicle(void)
{
    g_vtVsRoot = find_vtable_rtti(".?AUeVS_Root@Actor@@");
    g_vtMoveTask = find_vtable_rtti(".?AUeMoveTask@Order@@");
    void **vtSingle = find_vtable_rtti(".?AVeSingleOrder@@");
    if (!g_vtVsRoot || !g_vtMoveTask || !vtSingle) { logf_("vehicle: vtables not found (eVS_Root %p, eMoveTask %p, eSingleOrder %p)", (void *)g_vtVsRoot, (void *)g_vtMoveTask, (void *)vtSingle); return 0; }
    uint8_t *tick = (uint8_t *)g_vtVsRoot[3];
    if (!in_text(tick)) return 0;
    uint32_t tickRva = (uint32_t)(tick - g_base);

    /* tick head: mov rcx,[rcx+B] ; cmp dword [rcx+M],1 ; mov rax,[rcx+E] ; mov r12,[rcx+R] ; cmp r12,[rcx+R+8] */
    /* (the order of the entity load and the mode compare differs between the exes) */
    for (uint8_t *q = tick; q < tick + 0xC0; q++) {
        if (!o_vStateBrain && q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x49) o_vStateBrain = q[3];
        if (!o_vMode && o_vStateBrain && q[0] == 0x83 && q[1] == 0xB9 && q[6] == 0x01) o_vMode = *(uint32_t *)(q + 2);
        if (!o_vBrainEntity && o_vStateBrain && q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x41) o_vBrainEntity = q[3];
        if (!o_vRecBeg && q[0] == 0x4C && q[1] == 0x8B && q[2] == 0xA1 && q[7] == 0x4C && q[8] == 0x3B && q[9] == 0xA1 &&
            *(uint32_t *)(q + 10) == *(uint32_t *)(q + 3) + 8) { o_vRecBeg = *(uint32_t *)(q + 3); o_vRecEnd = o_vRecBeg + 8; }
    }
    if (!o_vStateBrain || !o_vMode || !o_vBrainEntity || !o_vRecBeg) { logf_("vehicle: tick head not recognised"); return 0; }

    /* the approach: movabs rax,"approach" in the tick, then the call that builds an eMoveTask from the circle */
    static const uint8_t ap[] = { 0x48, 0xB8, 'a', 'p', 'p', 'r', 'o', 'a', 'c', 'h' };
    uint8_t *mov = NULL;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p, ap, sizeof ap)); p++)
        if (func_of(p) == tickRva) { mov = p; break; }
    if (!mov) { logf_("vehicle: \"approach\" not found in the eVS_Root tick"); return 0; }
    for (uint8_t *q = mov + 10; q < mov + 0xA0 && !g_apSite; q++) {
        if (q[0] != 0xE8) continue;
        uint8_t *t = rel32_target(q, 5);
        if (!in_text(t)) continue;
        for (uint8_t *r = t; r < t + 0x40; r++)
            if (r[0] == 0x48 && r[1] == 0x8D && r[2] == 0x05 && r + 7 + rd_u32(r + 3) == (uint8_t *)g_vtMoveTask) { g_apSite = q; g_moveCircle = (MoveCircleFn)t; break; }
    }
    if (!g_apSite) { logf_("vehicle: approach move order call not found"); return 0; }
    /* right after: mov rcx,[rsi+B] ; cmp rax,[rcx+AI] (is it already the brain's AI order) */
    for (uint8_t *q = g_apSite + 5; q < g_apSite + 0x20; q++)
        if (q[0] == 0x48 && q[1] == 0x3B && q[2] == 0x81) { o_aiOrder = *(uint32_t *)(q + 3); break; }
    if (o_aiOrder < 0x40 || o_aiOrder > 0x400) { logf_("vehicle: AI order slot not found"); return 0; }
    /* gem_melee 0.1.40 player charge: the circle the tick builds (eBoundingCircle2) and the brain slot that takes the order
       (mov rdx,[rcx] ; mov r8,[rdx+SLOT] ; mov rdx,rax ; call r8). Missing = no player charge, the rest still works. */
    g_vtCircle = find_vtable_rtti(".?AVeBoundingCircle2@@");
    for (uint8_t *q = g_apSite + 5; q < g_apSite + 0x30 && !o_setAiOrder; q++)
        if (q[0] == 0x4C && q[1] == 0x8B && q[2] == 0x42 && q[4] == 0x48 && q[5] == 0x8B && q[6] == 0xD0 && q[7] == 0x41 && q[8] == 0xFF && q[9] == 0xD0)
            o_setAiOrder = q[3];
    if (!g_vtCircle || !o_setAiOrder || (o_setAiOrder & 7)) { g_vtCircle = NULL; logf_("vehicle: player charge OFF (circle vtable / AI order setter not found)"); }
    /* target record position: movss xmm0,[r12+X] ; movss xmm1,[r12+Y] in the tick */
    for (uint8_t *p = tick; p < tick + 0x800 && !o_recX; p++) {
        if (p[0] != 0xF3 || p[1] != 0x41 || p[2] != 0x0F || p[3] != 0x10 || p[4] != 0x44 || p[5] != 0x24) continue;
        for (uint8_t *q = p + 7; q < p + 0x18; q++)
            if (q[0] == 0xF3 && q[1] == 0x41 && q[2] == 0x0F && q[3] == 0x10 && q[4] == 0x4C && q[5] == 0x24 && q[6] == p[6] + 4) { o_recX = p[6]; o_recY = q[6]; break; }
    }
    if (!o_recX) { logf_("vehicle: target record position not found"); return 0; }

    /* eMoveTask slot 0 = deleting dtor(this, flags): test bl,1 ; ... (hooked to forget deleted orders) */
    if (!in_text(g_vtMoveTask[0]) || !find_bytes((uint8_t *)g_vtMoveTask[0], 0x20, (const uint8_t *)"\xF6\xC3\x01", 3)) { logf_("vehicle: eMoveTask dtor not recognised"); return 0; }
    /* eMoveTask Update (slot 19): switch on phase 0/1/2; phase 2 = chassis stop, then FinishSub(order) */
    uint8_t *upd = (uint8_t *)g_vtMoveTask[19];
    static const uint8_t ph[] = { 0x85, 0xD2, 0x74 };
    uint8_t *sw = find_bytes(upd, 0x40, ph, 3);
    if (!sw || sw[4] != 0x83 || sw[5] != 0xEA || sw[6] != 0x01) { logf_("vehicle: eMoveTask Update not recognised"); return 0; }
    static const uint8_t fs[] = { 0x33, 0xD2, 0x48, 0x8B, 0x09, 0xE8 };
    uint8_t *f2 = find_bytes(upd, 0xA0, fs, sizeof fs);
    if (f2 && f2[10] == 0x48 && f2[11] == 0x8B && f2[12] == 0xCB && f2[13] == 0xE8) g_finishSub = (FinishSubFn)rel32_target(f2 + 13, 5);
    if (!g_finishSub) logf_("vehicle: eMoveTask phase-2 helper not found - smooth_repath off");

    /* simulation clock: eSingleOrder::Tick does mov eax,[rip+QUANT] ; sub [rbx+0x24],eax ; the clock is the dword before */
    uint8_t *st = (uint8_t *)vtSingle[3];
    for (uint8_t *q = st; q < st + 0x40; q++)
        if (q[0] == 0x8B && q[1] == 0x05 && q[6] == 0x29 && q[7] == 0x43) { g_simTime = (volatile uint32_t *)(rel32_target(q, 6) - 4); break; }
    if (!g_simTime || !in_data((void *)g_simTime)) { logf_("vehicle: simulation clock not found"); return 0; }
    /* cross-check: a getter 'mov eax,[rip+CLOCK] ; ret' exists */
    int getter = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p - 8, (const uint8_t *)"\x8B\x05", 2)); p++)
        if (p[6] == 0xC3 && rel32_target(p, 6) == (uint8_t *)g_simTime) { getter = 1; break; }
    if (!getter) { logf_("vehicle: simulation clock not confirmed"); return 0; }

    logf_("vehicle: eVS_Root tick exe+0x%llX (state->brain +0x%X, mode +0x%X, brain->entity +0x%X, targets +0x%X, AI order +0x%X)",
          EXE_OFF(tick), o_vStateBrain, o_vMode, o_vBrainEntity, o_vRecBeg, o_aiOrder);
    logf_("vehicle: approach call exe+0x%llX -> eMoveTask(circle) exe+0x%llX, eMoveTask Update exe+0x%llX, record pos +0x%X/+0x%X, clock exe+0x%llX",
          EXE_OFF(g_apSite), EXE_OFF(g_moveCircle), EXE_OFF(upd), o_recX, o_recY, EXE_OFF(g_simTime));
    return 1;
}

/* weapon priority: the tick reads the approach range (movss xmm0,[rcx+A] ; comiss xmm0,xmm14 ; jb) then checks the target
   with mov rdx,r12 ; call T, and T reads the target's def props (mov rax,[rsi+DEF] ; mov rdi,[rax+END] ; mov rbx,[rax+BEG]).
   The target evaluation resets the range (mov dword [rcx+A],-1.0) and gets each weapon's range with
   mov rcx,rdi ; call RANGE ; mov rcx,[rsi+x] ; movaps xmm6,xmm0. */
static int find_priority(void)
{
    uint8_t *tick = (uint8_t *)g_vtVsRoot[3], *tagFn = NULL;
    for (uint8_t *q = tick; q < tick + 0x800 && !o_approach; q++)
        if (q[0] == 0xF3 && q[1] == 0x0F && q[2] == 0x10 && q[3] == 0x81 && q[8] == 0x41 && q[9] == 0x0F && q[10] == 0x2F)
            for (uint8_t *r = q + 11; r < q + 0x20; r++)
                if (r[0] == 0x49 && r[1] == 0x8B && r[2] == 0xD4 && r[3] == 0xE8) { o_approach = *(uint32_t *)(q + 4); tagFn = rel32_target(r + 3, 5); break; }
    if (!o_approach || !in_text(tagFn)) { logf_("priority: approach range read not found"); return 0; }
    /* T starts with mov rsi,[rdx+E] : the record's entity */
    for (uint8_t *q = tagFn; q < tagFn + 0x20 && !o_recEnt; q++) if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x72) o_recEnt = q[3];
    if (!o_recEnt) { logf_("priority: target record entity offset not found"); return 0; }
    for (uint8_t *q = tagFn; q < tagFn + 0x40 && !o_entDef; q++)
        if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x86 && q[7] == 0x48 && q[8] == 0x8B && q[9] == 0xB8 && q[14] == 0x48 && q[15] == 0x8B && q[16] == 0x98 &&
            *(uint32_t *)(q + 10) == *(uint32_t *)(q + 17) + 8) { o_entDef = *(uint32_t *)(q + 3); o_defPropBeg = *(uint32_t *)(q + 17); o_defPropEnd = *(uint32_t *)(q + 10); }
    if (!o_entDef) { logf_("priority: def props read not found"); return 0; }
    uint8_t reset[10] = { 0xC7, 0x81 }; memcpy(reset + 2, &o_approach, 4); reset[6] = 0; reset[7] = 0; reset[8] = 0x80; reset[9] = 0xBF;
    uint8_t *ev = find_bytes(g_text.p, g_text.n, reset, sizeof reset);
    if (!ev) { logf_("priority: target evaluation not found"); return 0; }
    /* (the order of 'mov rcx,[rsi+x]' and 'movaps xmm6,xmm0' differs between the exes); the range is then stored with
       movss [rsi+A],xmm6 within 0x80 bytes */
    for (uint8_t *q = ev; q < ev + 0x800 && !g_weaponRange; q++) {
        if (q[0] != 0x48 || q[1] != 0x8B || q[2] != 0xCF || q[3] != 0xE8) continue;
        int a = q[8] == 0x48 && q[9] == 0x8B && q[10] == 0x4E && q[12] == 0x0F && q[13] == 0x28 && q[14] == 0xF0;
        int b = q[8] == 0x0F && q[9] == 0x28 && q[10] == 0xF0 && q[11] == 0x48 && q[12] == 0x8B && q[13] == 0x4E;
        if (!a && !b) continue;
        uint8_t st[8] = { 0xF3, 0x0F, 0x11, 0xB6 }; memcpy(st + 4, &o_approach, 4);
        if (find_bytes(q, 0x80, st, 8)) g_weaponRange = (WeaponRangeFn)rel32_target(q + 3, 5);
    }
    if (!g_weaponRange || !in_text((void *)g_weaponRange)) { logf_("priority: weapon range getter not found"); return 0; }
    logf_("priority: approach range brain +0x%X, entity +0x%X -> def, props +0x%X..+0x%X, weapon range exe+0x%llX, record entity +0x%X",
          o_approach, o_entDef, o_defPropBeg, o_defPropEnd, EXE_OFF(g_weaponRange), o_recEnt);
    return 1;
}

/* the chassis' movement-mode setter, as Order::eMovementChange uses it (slot 19): mov edi,CHASSIS ... mov edx,[rbx+0x3c] ;
   ... call [rax+MODE] */
static int find_run_mode(void)
{
    void **vt = find_vtable_rtti(".?AUeMovementChange@Order@@");
    if (!vt || !in_text(vt[19])) { logf_("run mode: eMovementChange not found"); return 0; }
    uint8_t *f = (uint8_t *)vt[19];
    for (uint8_t *q = f; q < f + 0x30 && !o_chassis; q++)
        if (q[0] == 0xBF && *(uint32_t *)(q + 1) >= 0x800 && *(uint32_t *)(q + 1) < 0x2000) o_chassis = *(uint32_t *)(q + 1);
    uint8_t *m = find_bytes(f, 0x80, (const uint8_t *)"\x8B\x53\x3C", 3);
    if (m) for (uint8_t *q = m; q < m + 0x30 && !o_modeSlot; q++)
        if (q[0] == 0xFF && q[1] == 0x90 && *(uint32_t *)(q + 2) < 0x800 && !(*(uint32_t *)(q + 2) & 7)) o_modeSlot = *(uint32_t *)(q + 2);
    if (!o_chassis || !o_modeSlot) { logf_("run mode: chassis / mode setter not recognised"); return 0; }
    logf_("run mode: entity +0x%X -> chassis, SetMovementMode = chassis vtable +0x%X", o_chassis, o_modeSlot);
    return 1;
}

/* the target evaluation (function of the 'mov dword [rcx+A],-1.0' reset), its single caller (a tail jmp), and the
   Weapon::SetTarget calls inside it. SetTarget: cmp qword [rcx+OWNERITEM],0 near the start; cmp dword [rsi+8],0 ; jne ;
   mov edx,1 ; mov rcx,rbx ; call Clear. The owner entity: the weapon's 'mov r,[rcx+OWNER]' followed by
   'mov r,[r+WEAPONRY]' (the same weaponry offset the human finder found). */
static int find_hold(void)
{
    if (!o_approach || !o_weaponry) { logf_("hold: needs the priority and weapon finders"); return 0; }
    uint8_t reset[10] = { 0xC7, 0x81 }; memcpy(reset + 2, &o_approach, 4); reset[6] = 0; reset[7] = 0; reset[8] = 0x80; reset[9] = 0xBF;
    uint8_t *ev = find_bytes(g_text.p, g_text.n, reset, sizeof reset);
    uint32_t evRva = ev ? func_of(ev) : 0;
    if (!evRva) { logf_("hold: target evaluation not found"); return 0; }
    g_evalFn = g_base + evRva;
    int callers = 0;
    for (uint8_t *p = g_text.p; p + 5 < g_text.p + g_text.n; p++)
        if ((p[0] == 0xE8 || p[0] == 0xE9) && rel32_target(p, 5) == g_evalFn) { g_evalJump = p; callers++; }
    if (callers != 1) { logf_("hold: target evaluation has %d callers (expected 1)", callers); return 0; }
    /* SetTarget = the call target inside the evaluation that starts like Weapon::SetTarget */
    g_stSiteN = 0;
    for (uint8_t *p = g_evalFn; p < g_evalFn + 0x1400; p++) {
        if (p[0] != 0xE8 || func_of(p) != evRva) continue;
        uint8_t *t = rel32_target(p, 5);
        if (!in_text(t)) continue;
        if (!g_setTarget) {
            uint8_t *c = find_bytes(t, 0x30, (const uint8_t *)"\x48\x83\xB9", 3);
            uint8_t *z = NULL;                                          /* cmp dword [rDESC+8],0 ; jne (rsi or rbp) */
            for (uint8_t *q = t; q < t + 0x90 && !z; q++)
                if (q[0] == 0x83 && (q[1] & 0xF8) == 0x78 && q[2] == 0x08 && q[3] == 0x00 && q[4] == 0x75 && q[6] == 0xBA &&
                    *(uint32_t *)(q + 7) == 1 && q[11] == 0x48 && q[12] == 0x8B && q[13] == 0xCB && q[14] == 0xE8) z = q;
            if (!c || c[7] != 0x00 || !z) continue;
            g_setTarget = (SetTargetFn)t; g_clearTarget = (ClearTargetFn)rel32_target(z + 14, 5);
        }
        if (t == (uint8_t *)g_setTarget && g_stSiteN < MAX_ST_SITES) g_stSites[g_stSiteN++] = p;
    }
    if (!g_setTarget || !g_stSiteN) { logf_("hold: Weapon::SetTarget not found in the target evaluation"); return 0; }
    for (uint8_t *q = (uint8_t *)g_setTarget; q < (uint8_t *)g_setTarget + 0x60 && !o_weapOwner; q++)
        if (q[0] == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81 && *(uint32_t *)(q + 3) >= 0x40 && *(uint32_t *)(q + 3) < 0x200 &&
            q[7] == 0x48 && q[8] == 0x8B && (q[9] & 0xC0) == 0x80 && *(uint32_t *)(q + 10) == 0x568) o_weapOwner = *(uint32_t *)(q + 3);
    if (!o_weapOwner) {
        /* fallback: any 'mov rax,[r+OWN] ; mov r,[rax+WEAPONRY]' in the exe (weapon code reading its owner's weaponry) */
        for (uint8_t *p = g_text.p; p + 14 < g_text.p + g_text.n && !o_weapOwner; p++)
            if (p[0] == 0x48 && p[1] == 0x8B && (p[2] & 0xC7) == 0x81 && *(uint32_t *)(p + 3) >= 0x40 && *(uint32_t *)(p + 3) < 0x200 &&
                p[7] == 0x48 && p[8] == 0x8B && (p[9] & 0xC7) == 0x80 && *(uint32_t *)(p + 10) == o_weaponry) o_weapOwner = *(uint32_t *)(p + 3);
    }
    if (!o_weapOwner) { logf_("hold: weapon owner offset not found"); return 0; }
    logf_("hold: target evaluation exe+0x%llX (entered from exe+0x%llX), Weapon::SetTarget exe+0x%llX (%d site(s)), clear exe+0x%llX, weapon +0x%X -> owner",
          EXE_OFF(g_evalFn), EXE_OFF(g_evalJump), EXE_OFF(g_setTarget), g_stSiteN, EXE_OFF(g_clearTarget), o_weapOwner);
    return 1;
}

/* 0.5.4: entity tags (the vector {tags add/remove} changes), read the way the engine's own vehicle-AI test
   "has tag no_auto_repair" reads them:
     lea rdx,"no_auto_repair" ; lea rcx,[TAG] ; call Tag::Tag(const char*)          static init of the Tag (same ctor as
                                                                                     the one the interned ids are built with)
     mov rcx,[rax+BRAIN_ENTITY] ; add rcx,C ; call HasTag   with lea rdx,[TAG] just before the mov (game, server) or
                                                            just before the call (editor); BRAIN_ENTITY = o_vBrainEntity
     HasTag(container, Tag*): mov rX,[rcx+B+8] / mov rY,[rcx+B] ; ... call Tag== ; ... add rY,60h
     Tag== : mov rax,[rdx] ; cmp [rcx],rax ; sete al ; ret     (entity tags compare by interned id, like item / def tags)
   entity tags = entity + C + B (1.067-1.069: 0x1D0 + 0x318 = 0x4E8). Every site found must agree. tests/check_entity_tags.py
   runs the same patterns on the three exes and checks the result against the {tags} script action's container. */
static int find_entity_tags(void)
{
    static const uint8_t tagEq[] = { 0x48, 0x8B, 0x02, 0x48, 0x39, 0x01, 0x0F, 0x94, 0xC0, 0xC3 };
    if (!o_vBrainEntity || !g_tagCtorCStr) { logf_("entity tags: needs the vehicle and weapon finders"); return 0; }
    uint8_t *str = find_cstr("no_auto_repair");
    if (!str) { logf_("entity tags: \"no_auto_repair\" not found"); return 0; }
    uint8_t *tags[4]; int nt = 0;
    uint8_t *te = g_text.p + g_text.n;
    for (uint8_t *p = g_text.p; p + 19 <= te && nt < 4; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && p[7] == 0x48 && p[8] == 0x8D && p[9] == 0x0D && p[14] == 0xE8 &&
            rel32_target(p, 7) == str && rel32_target(p + 14, 5) == (uint8_t *)g_tagCtorCStr)
            tags[nt++] = rel32_target(p + 7, 7);
    if (!nt) { logf_("entity tags: static Tag \"no_auto_repair\" not found"); return 0; }
    uint32_t off = 0; int sites = 0;
    uint8_t *site0 = NULL, *has0 = NULL;
    for (uint8_t *p = g_text.p + 0x10; p + 0x30 <= te; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15) continue;
        uint8_t *t = rel32_target(p, 7); int k = 0;
        while (k < nt && tags[k] != t) k++;
        if (k == nt) continue;
        uint8_t *mv = NULL;                                             /* mov rcx,[rax+E] ; add rcx,C */
        for (uint8_t *q = p - 0x10; q < p + 0x10 && !mv; q++)
            if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x48 && q[4] == 0x48 && q[5] == 0x81 && q[6] == 0xC1) mv = q;
        if (!mv || mv[3] != o_vBrainEntity) continue;
        uint32_t c = *(uint32_t *)(mv + 7);
        uint8_t *from = mv + 11 > p + 7 ? mv + 11 : p + 7, *call = NULL;
        for (uint8_t *q = from; q < from + 8 && !call; q++) if (q[0] == 0xE8) call = q;
        if (!call) continue;
        uint8_t *ht = rel32_target(call, 5);
        if (!in_text(ht)) continue;
        uint32_t d[2]; int nd = 0;                                      /* the vector's begin / end loads */
        for (uint8_t *q = ht; q < ht + 0x20; q++)
            if (nd < 2 && q[0] == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81) d[nd++] = *(uint32_t *)(q + 3);
        if (nd != 2 || (d[0] != d[1] + 8 && d[1] != d[0] + 8)) continue;
        int stride = 0, idEq = 0;
        for (uint8_t *q = ht; q < ht + 0x40; q++) {
            if (q[0] == 0x48 && q[1] == 0x83 && (q[2] & 0xF8) == 0xC0 && q[3] == 0x60) stride = 1;
            if (q[0] == 0xE8) { uint8_t *eq = rel32_target(q, 5); if (in_text(eq) && !memcmp(eq, tagEq, sizeof tagEq)) idEq = 1; }
        }
        if (!stride || !idEq) continue;
        uint32_t o = c + (d[0] < d[1] ? d[0] : d[1]);
        if (o < 0x100 || o >= 0x2000) continue;
        if (sites && o != off) { logf_("entity tags: the no_auto_repair tests disagree (+0x%X, +0x%X)", off, o); return 0; }
        off = o; sites++;
        if (!site0) { site0 = p; has0 = ht; }
    }
    if (!sites) { logf_("entity tags: the no_auto_repair test (HasTag on the brain's entity) not recognised"); return 0; }
    o_entTags = off;
    logf_("entity tags: entity +0x%X (no_auto_repair test exe+0x%llX, HasTag exe+0x%llX, %d site(s))", o_entTags, EXE_OFF(site0), EXE_OFF(has0), sites);
    return 1;
}

/* gem_melee 0.1.59-g2 player hunt: the engine's squad follow for vehicle-class members (what it does and why it is
   redirected: see fol_wrap below the hooks). Finder: IsFollower(brain), the vehicle follow handler's call of it, and the
   entity -> brain offset (from IsAIControlled, the test the engine's own approach runs). */
typedef uint8_t (*IsFollowerFn)(void *brain);
static uint8_t *g_folSite, *g_isFollower; static IsFollowerFn g_folOrig;
static uint32_t o_brainSquad, o_squadLeader, o_entBrain;
#define HUNT_UNITS 128
#define HUNT_FRESH_MS 1500                                              /* a hunt stamp older than this (sim ms) has lapsed: no target seen for a while */
static struct { const uint8_t *e; uint32_t ms; } g_hunt[HUNT_UNITS];
static volatile LONG g_folSkipped, g_folLogged;
static int find_follow(void)
{
    /* IsFollower: mov rax,[rcx+SQUAD] ; test rax,rax ; je +15 ; mov rax,[rax+LEADER] ; test rax,rax ; je +9 ; cmp rax,[rcx+38] ;
       je +3 ; mov al,1 ; ret ; xor al,al ; ret  (one function in each of the three 1.069 exes) */
    static const uint8_t a[] = { 0x48, 0x8B, 0x81 };
    static const uint8_t b[] = { 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x15, 0x48, 0x8B, 0x80 };
    static const uint8_t c[] = { 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x3B, 0x41, 0x38, 0x74, 0x03, 0xB0, 0x01, 0xC3, 0x32, 0xC0, 0xC3 };
    uint8_t *fn = NULL; int n = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p - 48, a, sizeof a)); p++)
        if (!memcmp(p + 5, b, sizeof b) && !memcmp(p + 17, c, sizeof c)) { n++; fn = p; }
    if (n != 1) { logf_("player hunt: IsFollower not recognised (%d matches)", n); return 0; }
    o_brainSquad = *(const uint16_t *)(fn + 3); o_squadLeader = *(const uint16_t *)(fn + 15);
    if (o_brainSquad < 0x40 || o_brainSquad > 0x400 || (o_brainSquad & 7) || o_squadLeader < 0x10 || o_squadLeader > 0x400 || (o_squadLeader & 7)) { logf_("player hunt: IsFollower offsets odd (+0x%X / +0x%X)", o_brainSquad, o_squadLeader); o_brainSquad = o_squadLeader = 0; return 0; }
    /* the vehicle follow handler: mov rcx,[rcx+30] ; call IsFollower ; mov r8,[rdi+30] ; test al,al ; jne  (its first call) */
    static const uint8_t h[] = { 0x48, 0x8B, 0x49, 0x30, 0xE8 };
    uint8_t *site = NULL; n = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p - 24, h, sizeof h)); p++)
        if (p[9] == 0x4C && p[10] == 0x8B && p[11] == 0x47 && p[12] == 0x30 && p[13] == 0x84 && p[14] == 0xC0 && p[15] == 0x75 && rel32_target(p + 4, 5) == fn) { n++; site = p + 4; }
    if (n != 1) { logf_("player hunt: follow handler call not recognised (%d matches)", n); o_brainSquad = o_squadLeader = 0; return 0; }
    /* entity -> brain, from IsAIControlled(entity): mov rax,[rcx+BRAIN] ; test rax,rax ; je +C ; test byte [rax+398],3 ; jne +3 ;
       mov al,1 ; ret ; xor al,al ; ret  (the test the engine's own approach runs on every vehicle) */
    static const uint8_t d[] = { 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x0C, 0xF6, 0x80, 0x98, 0x03, 0x00, 0x00, 0x03, 0x75, 0x03, 0xB0, 0x01, 0xC3, 0x32, 0xC0, 0xC3 };
    uint32_t eb = 0; n = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p - 48, a, sizeof a)); p++)
        if (!memcmp(p + 5, d, sizeof d)) { n++; eb = *(const uint16_t *)(p + 3); }
    if (n != 1 || eb < 0x100 || eb > 0x2000 || (eb & 7)) { logf_("player hunt: entity -> brain not recognised (%d matches)", n); o_brainSquad = o_squadLeader = 0; return 0; }
    g_isFollower = fn; g_folSite = site; o_entBrain = eb;
    logf_("player hunt: IsFollower exe+0x%llX (brain +0x%X -> squad, squad +0x%X -> leader), follow handler call @ exe+0x%llX, entity +0x%X -> brain",
          EXE_OFF(fn), o_brainSquad, o_squadLeader, EXE_OFF(site), o_entBrain);
    return 1;
}

#ifndef FX_TEST
/* ------------------------------------------------------------------------------------ */
/* vehicles: approach orders follow a moving target                                     */
/* ------------------------------------------------------------------------------------ */
typedef struct { void *order; uint8_t *ent, *brain; float cx, cy, r, reach; uint32_t next; uint8_t used, started, repath, wide, pc; uint32_t pcMs; } Chase;   /* gem_melee 0.1.27: wide = an approach to a hull ring; 0.1.59-g2: pc = a player charge / approach (1 melee, 2 ranged), pcMs = when it was given */
#define MAX_CHASE 512
static Chase g_ch[MAX_CHASE];
static int g_chHigh;                                                   /* slots [0, g_chHigh) may be used */
static volatile LONG g_chLive;                                         /* number of used slots (fast path when 0) */
static CRITICAL_SECTION g_cs;                                          /* g_ch and g_tr; 0.1.34-g3: the swing trace tables */
static int g_swingTrace = 0;                                           /* gem_melee 0.1.34-g3: [meleechase] swing_trace (log only) */
static void sw_follow(uint8_t *e);
static void sw_reset(void);
static void pc_reset(void);
static volatile LONG g_regLogged, g_repLogged, g_stopLogged, g_pursueLogged;
static _Thread_local void *t_apOrder;
static _Thread_local float t_apX, t_apY, t_apR;
/* set by vs_tick for the unit whose tick is running, read by ap_move */
static _Thread_local int t_chase, t_haveV, t_air;
static _Thread_local int t_wide;                                     /* gem_melee 0.1.27: the target is vehicle-class: the approach goes to the unit's hull ring */
static _Thread_local uint8_t *t_ent;                                 /* gem_melee 0.1.27: the unit of this brain tick */
static _Thread_local void *t_tgt;                                    /* gem_melee 0.1.27: its target entity (compared only) */
static _Thread_local float t_mel, t_vx, t_vy;
static _Thread_local float t_ux, t_uy, t_own, t_kept;               /* gem_melee 0.1.34-g1: the unit's position, own speed and the seconds its target kept its heading (lead_point) */

static int ch_find(void *o) { for (int i = 0; i < g_chHigh; i++) if (g_ch[i].used && g_ch[i].order == o) return i; return -1; }
static void ch_remove(int i) { g_ch[i].used = 0; InterlockedDecrement(&g_chLive); while (g_chHigh && !g_ch[g_chHigh - 1].used) g_chHigh--; }

/* ---- target velocity: per chasing unit, the last sample of its target record (game time) ---- */
typedef struct { uint8_t *ent; void *tgt; float x, y, vx, vy; uint32_t t; float hd; uint32_t hd_ms; void *hd_tgt;
                 float rg_r, rg_ux, rg_uy, rg_tx, rg_ty; uint32_t rg_ms;
                 float ox, oy, os, kx, ky; uint32_t k_ms; } Track;   /* gem_melee 0.1.22: hd = the hull distance vs_tick measured to hd_tgt at hd_ms (hull_note); 0.1.27: rg_* = the hull ring for tgt;
                                                                       0.1.34-g1: ox, oy = the unit's own position at the last sample, os = its speed; kx, ky = the heading the target has kept since k_ms */
#define MAX_TRACK 1024
#define TRACK_STALE_MS 3000            /* a sample older than this is restarted with velocity 0 (track) */
static Track g_tr[MAX_TRACK];

/* ---- 0.5.2: both tables are emptied when a new mission starts ---- */
/* The chase table names orders, units and brains of the running scene. A slot is freed by the order's own stop step
   or destructor (mt_update / mt_dtor); an order that goes away with its whole scene runs neither, so its slot stayed
   used into the next mission. Two effects: g_chLive stayed above 0 for the rest of the session (every eMoveTask
   update of every unit then took the lock and searched the table), and a new order allocated at a stale slot's
   address was taken for the old one, with mt_update reading that slot's dead brain and unit. GEM MeleeStance needed
   the same reset in 0.7.31 (dedicated server crash right after a match ended).
   "New mission" = the simulation clock is not where the last hooked call left it: it stepped back (restart, next
   map, a save from earlier), or it jumped ahead by more than EPOCH_GAP_MS (a save from later). Within one mission
   some hooked call runs every quant while a chase is live, and a quant is well under 100 ms, so a live chase never
   sees such a gap. The rule only reads the simulation clock, so every machine of a network game resets on the same
   quant. Caller must NOT hold g_cs. */
#define EPOCH_GAP_MS 5000
static volatile uint32_t g_epochLast;                                  /* clock at the last check, 0 = none yet */
static volatile LONG g_epochLogged;
static int epoch_changed(uint32_t last, uint32_t now) { return last && (uint32_t)(now - last) > EPOCH_GAP_MS; }
static void mission_check(void)
{
    uint32_t now = *g_simTime, last = g_epochLast;
    if (epoch_changed(last, now)) {
        EnterCriticalSection(&g_cs);
        if (epoch_changed(g_epochLast, now)) {                         /* not done by another thread meanwhile */
            int live = (int)g_chLive;
            memset(g_ch, 0, sizeof g_ch); g_chHigh = 0; InterlockedExchange(&g_chLive, 0);
            memset(g_tr, 0, sizeof g_tr);
            pc_reset();                                                 /* 0.1.42 */
            sw_reset();                                                 /* 0.1.34-g3 */
            g_epochLast = now ? now : 1;
            if (g_logChase && InterlockedIncrement(&g_epochLogged) <= 20)
                logf_("simulation clock %u -> %u ms: new mission, chase table cleared (%d slot(s) were still in use)", last, now, live);
        }
        LeaveCriticalSection(&g_cs);
        return;
    }
    g_epochLast = now ? now : 1;
}

static float dist2d(float ax, float ay, float bx, float by);
static float g_movingSpeed = 1.0f * WORLD_SCALE;                     /* gem_melee 0.1.34-g1: [meleechase] moving_speed_mps: a target at this speed or more is moving (chase_moving, the heading kept for the lead) */
/* caller holds g_cs. Velocity in world units per second, smoothed; 0 for a new target. Only floats are kept: the target
   pointer is compared, never dereferenced. */
static void track(uint8_t *e, uint8_t *rec, float *vx, float *vy)
{
    void *tgt = *(void **)(rec + o_recEnt);
    float x = *(float *)(rec + o_recX), y = *(float *)(rec + o_recY);
    uint32_t now = *g_simTime;
    size_t h = (size_t)(((uintptr_t)e >> 4) * 2654435761u) % MAX_TRACK;
    /* 0.5.3: which slot a unit gets depends on its heap address, which differs on every machine of a network game, so
       the RESULT must not depend on the slot. Before, a unit that found its 16 slots taken pushed out the oldest of
       them, even one still in use: that unit's target velocity restarted from 0 at random, on this machine only (seen
       in the offline replay from about 500 units chasing at once). Now: a unit's own slot is found wherever it is (slots are only
       emptied by mission_check, so the search ends at the first never-used one), and a new unit takes a never-used
       slot or one whose sample is older than TRACK_STALE_MS. Such a sample gives velocity 0 and is restarted below
       in any case, so taking it over changes nothing for its old owner. With more than MAX_TRACK fresh samples the
       unit gets no velocity; that depends only on how many there are, the same on every machine. */
    Track *t = NULL, *spare = NULL;
    for (int k = 0; k < MAX_TRACK; k++) {
        Track *c = &g_tr[(h + k) % MAX_TRACK];
        if (c->ent == e) { t = c; break; }
        if (!c->ent) { if (!spare) spare = c; break; }
        if (!spare && (uint32_t)(now - c->t) > TRACK_STALE_MS) spare = c;
    }
    if (!t) t = spare;
    if (!t) { *vx = *vy = 0; return; }
    float *own = (float *)(e + ENT_POS);                               /* gem_melee 0.1.34-g1: the unit's own speed and the target's kept heading, for the intercept lead */
    if (t->ent != e || t->tgt != tgt) {
        if (t->ent != e) t->os = 0;                                     /* a new target keeps what is known of the unit's own speed */
        t->ent = e; t->tgt = tgt; t->x = x; t->y = y; t->vx = t->vy = 0; t->t = now; t->hd_tgt = NULL; t->rg_r = 0; t->rg_ms = 0;   /* 0.1.27: a new target starts a new ring */
        t->ox = own[0]; t->oy = own[1]; t->kx = t->ky = 0; t->k_ms = now;
    }
    else {
        uint32_t dt = now - t->t;
        if (dt >= 100) {
            if (dt <= TRACK_STALE_MS) {
                float ix = (x - t->x) * 1000.0f / (float)dt, iy = (y - t->y) * 1000.0f / (float)dt;
                t->vx = 0.5f * t->vx + 0.5f * ix; t->vy = 0.5f * t->vy + 0.5f * iy;
                float sp = dist2d(own[0], own[1], t->ox, t->oy) * 1000.0f / (float)dt;
                t->os = sp > t->os ? sp : 0.8f * t->os + 0.2f * sp;     /* up at once, down slowly: what the unit can do, not a stumble */
                float v = __builtin_sqrtf(t->vx * t->vx + t->vy * t->vy);
                if (v < g_movingSpeed) { t->kx = t->ky = 0; t->k_ms = now; }
                else if ((t->kx * t->vx + t->ky * t->vy) / v < 0.7f) { t->kx = t->vx / v; t->ky = t->vy / v; t->k_ms = now; }   /* turned more than 45 degrees: a new heading */
            } else { t->vx = t->vy = 0; t->os = 0; t->kx = t->ky = 0; t->k_ms = now; }
            t->x = x; t->y = y; t->t = now; t->ox = own[0]; t->oy = own[1];
        }
    }
    *vx = t->vx; *vy = t->vy;
}

static float dist2d(float ax, float ay, float bx, float by) { float dx = ax - bx, dy = ay - by; return __builtin_sqrtf(dx * dx + dy * dy); }

/* gem_melee 0.1.10 (Alex: dreadnoughts walked up to a Baneblade and did not swing; ogryns hit a dreadnought only once it clipped
   into them): how far a target is for melee reach = to its centre, or for a vehicle-class target to the nearest of its volume
   centres (core_hull_point, set by the pen module), whichever is nearer. A wide hull keeps the centre out of a fist's reach.
   The record's entity is the one the brain's own tick reads in the same call; simulation state only, the same on every machine. */
/* gem_melee 0.1.22 (Alex's MP test run of Nov 27 2026: access violation reading 0x31 in the approach order's update, the record's
   entity pointer was 1): an entity pointer taken from a record or an aim description is read only when it can be one - not a small
   number, aligned, and its first word a vtable in the exe's .rdata (every entity is an object of an exe class). */
static int ent_plausible(const uint8_t *t)
{
    return (uintptr_t)t >= 0x10000 && !((uintptr_t)t & 7) && in_rdata(*(const void *const *)t);
}
/* gem_melee 0.1.23 (Alex: "we can just have the melee orders ignore anything with an air_vehicle tag"; a melee-priority walker
   under a Valkyrie took 13 approach orders in 12 s, measured flat to its centre): a target tagged air_vehicle (every Valkyrie /
   Stormtalon / Fury / Thunderhawk / Marauder on spawn, conquest's airborne units) has no hull for melee reach, is not wide, gets no
   approach to melee reach and does not make a unit hold its guns. Script tag = simulation state, the same on every machine. */
static char g_tagAir[48] = "air_vehicle";
static int ent_has_tag(const uint8_t *e, const char *tag);
static int ent_air(const uint8_t *t) { return g_tagAir[0] && ent_has_tag(t, g_tagAir); }
static int tgt_air(uint8_t *rec)                                     /* caller: inside the engine call that owns the record */
{
    uint8_t *t = (o_recEnt && rec) ? *(uint8_t **)(rec + o_recEnt) : NULL;
    return ent_plausible(t) && (t[ENT_FLAGS] & 2) && ent_air(t);
}
/* ---- gem_melee 0.1.34-g1 (Gustavo, Dec 11 2026): melee reach from the weapon's aimer to the nearest volume of the target ----
   "melee units do not engage a few units due to limited range ... units using melee weapons try to target their target pivot
   node, so even if volumes they can target are in range they still don't"; "the volume distance i'm talking is the distance of
   the aimer range of the weapon towards the nearest volume of its target".
   The engine measures a weapon's range flat (x, y) from its AIMER to the target's origin (the shot range test, BulletShooter
   vt[0x60]: aimer->vt[0x30]() = the world position of the aimer's bone). 0.1.10 put the nearest volume CENTRE in place of the
   target's origin, measured from the unit's own origin, and knew box / polyhedron volumes only: his carnifex (cylinders) and
   hormagaunt (spheres) had no hull at all. With [meleechase] aimer_reach=1 every reach test of this module measures from the
   weapon's aimer position to the OUTLINE of the target's nearest volume (core_hull_near, pen's hull_near.c: box, polyhedron,
   sphere, cylinder). The position is the engine's own function, called the way the shot range test calls it (the editor build
   of it asserts on an aimer without a bone, so such an aimer is never asked). No usable aimer (or the finder failed): the
   unit's origin, to the nearest outline all the same. A unit-level test (the brain's tick, the target evaluation) uses the
   unit's longest melee weapon, the one unit_reach takes the reach from. Bone positions and volume matrices are simulation
   state, read inside the unit's own tick / weapon update: the same on every machine. */
#define AIM_WEAPON   0x10
#define W_AIMER      0xA8
#define AIM_POS_SLOT 6               /* aimer vt[6] (+0x30): position, a pointer to double x, y, z (find_aim_pos proves the function) */
typedef const double *(*AimPosFn)(void *aimer);
static AimPosFn g_aimPos;                                            /* NULL = not found / aimer_reach=0: the unit's origin */
static uint32_t o_aimBone;                                           /* aimer -> its bone (never called with NULL there) */
static int g_aimReach = 1;                                           /* [meleechase] aimer_reach */
static float g_aimSpan = 30.0f * WORLD_SCALE;                        /* an aimer this far from its unit's own origin is not an aimer position */
static float g_reachFar = 80.0f * WORLD_SCALE;                       /* no part of a target this far away is looked at (parts count within 30 m of the target, an aimer within 30 m of its unit) */
static volatile LONG st_aimUsed, st_aimNone, g_aimLogged, g_aimNoneLogged;
/* the point weapon w of unit e measures its reach from: 1 = its aimer's position, 0 = the unit's own origin */
static int weapon_origin(uint8_t *e, uint8_t *w, float o[3])
{
    float *p = (float *)(e + ENT_POS);
    o[0] = p[0]; o[1] = p[1]; o[2] = p[2];
    if (!g_aimPos || !w) return 0;
    uint8_t *a = *(uint8_t **)(w + W_AIMER);
    if ((uintptr_t)a < 0x10000 || ((uintptr_t)a & 7) || *(uint8_t **)(a + AIM_WEAPON) != w || !*(void **)(a + o_aimBone) || !in_rdata(*(void **)a)
        || (*(void ***)a)[AIM_POS_SLOT] != (void *)g_aimPos) return 0;
    const double *d = g_aimPos(a);
    if (!d) return 0;
    float x = (float)d[0], y = (float)d[1], z = (float)d[2], dx = x - p[0], dy = y - p[1], dz = z - p[2];
    if (!(dx * dx + dy * dy + dz * dz <= g_aimSpan * g_aimSpan)) return 0;     /* also NaN */
    o[0] = x; o[1] = y; o[2] = z;
    return 1;
}
/* the melee weapon unit_reach takes the unit's reach from (the longest range), NULL = none. Stance's veh_shift asks this for
   the shooter of an ammo match, not only for a unit whose brain tick is running, so nothing is read through a value that
   cannot be a pointer, and a weapon counts only when it names this unit as its owner. */
static uint8_t *unit_melee_weapon(uint8_t *e)
{
    uint8_t *wy = o_weaponry ? *(uint8_t **)(e + o_weaponry) : NULL;
    if ((uintptr_t)wy < 0x10000 || ((uintptr_t)wy & 7)) return NULL;
    uint8_t **wb = *(uint8_t ***)(wy + o_wlistBeg), **we = *(uint8_t ***)(wy + o_wlistEnd);
    if ((uintptr_t)wb < 0x10000 || ((uintptr_t)wb & 7) || we < wb || we - wb > 64) return NULL;
    uint8_t *best = NULL; float br = 0;
    for (; wb < we; wb++) {
        uint8_t *w = *wb;
        if ((uintptr_t)w < 0x10000 || ((uintptr_t)w & 7) || (o_weapOwner && *(uint8_t **)(w + o_weapOwner) != e) || !weapon_is_melee(w)) continue;
        float r = g_weaponRange ? g_weaponRange(w) : -1.0f;
        if (r > 5000.0f * WORLD_SCALE) r = 0;
        if (!best || r > br) { best = w; br = r; }
    }
    return best;
}
/* the distance of weapon w of unit e (NULL = its longest melee weapon) to target t for melee reach, the nearest point in pt;
   -1 = not known (an aircraft, no volume, the target far away): the caller keeps the engine's own answer */
static float hull_pt_w(uint8_t *e, uint8_t *w, uint8_t *t, float *pt)
{
    if (ent_air(t)) return -1.0f;
    if (!g_aimReach || !core_hull_near) return core_hull_point(e, t, pt);
    float o[3], *p = (float *)(e + ENT_POS), *q = (float *)(t + ENT_POS);
    if (!(dist2d(p[0], p[1], q[0], q[1]) <= g_reachFar)) return -1.0f;
    if (!w) w = unit_melee_weapon(e);
    int aim = weapon_origin(e, w, o);
    float h = core_hull_near(o, e, t, pt);
    if (aim) {
        InterlockedIncrement(&st_aimUsed);
        if (g_logChase && h >= 0.0f && g_aimLogged < 20 && InterlockedIncrement(&g_aimLogged) <= 20)
            logf_("melee unit %p: reach of weapon %p measured from its aimer (%.1f m from the unit's own origin, %+.1f m above it) to the target's nearest volume: %.1f m (target origin %.1f m from the unit's)",
                  (void *)e, (void *)w, dist2d(o[0], o[1], p[0], p[1]) / WORLD_SCALE, (o[2] - p[2]) / WORLD_SCALE, h / WORLD_SCALE, dist2d(p[0], p[1], q[0], q[1]) / WORLD_SCALE);
    } else {
        InterlockedIncrement(&st_aimNone);
        if (g_logChase && h >= 0.0f && g_aimNoneLogged < 10 && InterlockedIncrement(&g_aimNoneLogged) <= 10)
            logf_("melee unit %p: weapon %p has no usable aimer position (%s) - reach measured from the unit's own origin to the target's nearest volume: %.1f m",
                  (void *)e, (void *)w, !g_aimPos ? "aimer position function not found" : !w ? "no melee weapon" : "no aimer bone, or it lies over 30 m from the unit", h / WORLD_SCALE);
    }
    return h;
}
static float hull_pt(uint8_t *e, uint8_t *t, float *pt) { return hull_pt_w(e, NULL, t, pt); }
/* core_melee_origin (stance's veh_shift): the unit's melee measuring point */
static int unit_melee_origin(uint8_t *e, float *o) { return weapon_origin(e, unit_melee_weapon(e), o); }
/* Only for the brain's own tick and its target evaluation (vs_tick, the SetTarget / range hooks): there the engine reads the record's
   entity in the same call. The approach order's update (mt_update) uses hull_cached instead. */
static float tgt_dist(uint8_t *e, uint8_t *rec, float tx, float ty)
{
    float *p = (float *)(e + ENT_POS), d = dist2d(p[0], p[1], tx, ty);
    uint8_t *t = (core_hull_point && o_recEnt && rec) ? *(uint8_t **)(rec + o_recEnt) : NULL;
    if (ent_plausible(t) && t != e && (t[ENT_FLAGS] & 2) && !(t[ENT_FLAGS] & 4)) {
        float pt[3], h = hull_pt(e, t, pt);
        if (h >= 0.0f && h < d) d = h;
    }
    return d;
}
/* gem_melee 0.1.13: the target of this record is a vehicle-class entity (vehicle, walker, fauna), not a human; 0.1.23: nor an aircraft */
static int tgt_wide(uint8_t *rec)
{
    uint8_t *t = (o_recEnt && rec) ? *(uint8_t **)(rec + o_recEnt) : NULL;
    return ent_plausible(t) && (t[ENT_FLAGS] & 2) && !(t[ENT_FLAGS] & 4) && !ent_air(t);
}
/* gem_melee 0.1.22: the hull distance for the approach order's update. MeleeChase only ever compared a record's entity outside the
   brain's tick (track); 0.1.10 read it in mt_update for the hull distance, where nothing says it is still an entity (the crash
   above). vs_tick measures the distance where the engine reads the entity itself and keeps it in the unit's track slot - floats,
   the sim clock, the pointer for comparing; mt_update takes it from there while it is fresh and for the same target, else the
   distance to the record's position (0.5.4). Simulation state only. Caller holds g_cs. */
#define HULL_FRESH_MS 1000
static volatile LONG g_hullCacheLogged;
static Track *track_find(uint8_t *e)
{
    size_t h = (size_t)(((uintptr_t)e >> 4) * 2654435761u) % MAX_TRACK;
    for (int k = 0; k < MAX_TRACK; k++) {
        Track *c = &g_tr[(h + k) % MAX_TRACK];
        if (c->ent == e) return c;
        if (!c->ent) return NULL;
    }
    return NULL;
}
static void hull_note(uint8_t *e, uint8_t *rec, float hd)
{
    Track *c = track_find(e);
    if (c) { c->hd = hd; c->hd_ms = *g_simTime; c->hd_tgt = *(void **)(rec + o_recEnt); }
}
static float hull_cached(uint8_t *e, uint8_t *rec, float centre)
{
    Track *c = track_find(e);
    if (!c || !c->hd_tgt || c->hd_tgt != *(void **)(rec + o_recEnt) || (uint32_t)(*g_simTime - c->hd_ms) > HULL_FRESH_MS || !(c->hd < centre)) return centre;
    if (g_logChase && InterlockedIncrement(&g_hullCacheLogged) <= 10)
        logf_("melee unit %p: approach order measures to the hull from the brain's last tick (%.1f m, centre %.1f m, %u ms old)",
              (void *)e, c->hd / WORLD_SCALE, centre / WORLD_SCALE, (uint32_t)(*g_simTime - c->hd_ms));
    return c->hd;
}

/* gem_melee 0.1.34-g1 (Gustavo, Dec 11 2026: "vanilla units will try to aim ahead of moving targets, can this same logic be
   applied ... units when chasing moving targets will try to path forward"): the lead was a fixed lead_seconds of the target's
   velocity (0.6 s, at most 6 m), whatever the distance. With lead_intercept=1 the time is the one the unit needs to MEET the
   target: the first t with |r + v t| = s t (r = unit -> target, v = the target's velocity, s = the unit's own speed as its
   track slot measured it, at least lead_own_speed_mps). The stance part leads an infantry charge the same way ([Charge] Lead);
   the caps are its caps: lead_intercept_seconds, lead_keep x the time the target has kept its heading (never under
   lead_seconds), and the lead is at most lead_max_fraction of the distance and lead_intercept_max_m. A target the unit cannot
   catch gets the capped time. Positions, the sim clock and the track slot only: the same on every machine. */
static int g_leadIcpt = 1;                                           /* [meleechase] lead_intercept */
static float g_leadIcptSec = 3.0f, g_leadKeep = 0.5f, g_leadFrac = 0.5f;   /* lead_intercept_seconds, lead_keep, lead_max_fraction */
static float g_leadIcptMax = 15.0f * WORLD_SCALE, g_leadOwn = 4.0f * WORLD_SCALE;   /* lead_intercept_max_m, lead_own_speed_mps */
static volatile LONG g_leadLogged;
/* seconds until a unit at (ux, uy) with speed s meets a target at (tx, ty) moving at (vx, vy); -1 = never */
static float meet_time(float ux, float uy, float s, float tx, float ty, float vx, float vy)
{
    float rx = tx - ux, ry = ty - uy, a = vx * vx + vy * vy - s * s, b = 2.0f * (rx * vx + ry * vy), c = rx * rx + ry * ry;
    if (!(c > 0.0f)) return 0.0f;
    if (a > -1.0f && a < 1.0f) return b < -1e-3f ? -c / b : -1.0f;      /* equal speeds: one root */
    float disc = b * b - 4.0f * a * c;
    if (disc < 0.0f) return -1.0f;
    float q = __builtin_sqrtf(disc), t1 = (-b - q) / (2.0f * a), t2 = (-b + q) / (2.0f * a);
    if (t1 > t2) { float x = t1; t1 = t2; t2 = x; }
    return t1 > 0.0f ? t1 : t2 > 0.0f ? t2 : -1.0f;
}
/* where to go: the target's position plus its velocity over the lead time. (ux, uy) = the unit, own = its speed, kept =
   seconds the target has kept its heading (track_own). lead_intercept=0: lead_seconds, at most lead_max_m, as before. */
static void lead_point(float ux, float uy, float own, float kept, float tx, float ty, float vx, float vy, float *px, float *py)
{
    float T = g_leadSec, cap = g_leadMax;
    if (g_leadIcpt) {
        float d = dist2d(ux, uy, tx, ty), k = g_leadKeep * kept;
        T = meet_time(ux, uy, own > g_leadOwn ? own : g_leadOwn, tx, ty, vx, vy);
        if (!(T >= 0.0f) || T > g_leadIcptSec) T = g_leadIcptSec;
        if (k < g_leadSec) k = g_leadSec;
        if (T > k) T = k;
        cap = d * g_leadFrac;
        if (cap > g_leadIcptMax) cap = g_leadIcptMax;
    }
    float lx = vx * T, ly = vy * T, l = __builtin_sqrtf(lx * lx + ly * ly);
    if (l > cap && l > 0) { lx *= cap / l; ly *= cap / l; }
    *px = tx + lx; *py = ty + ly;
}
/* the unit's own speed and how long its target has kept its heading (seconds), from its track slot; caller holds g_cs */
static void track_own(uint8_t *e, float *own, float *kept)
{
    Track *c = track_find(e);
    *own = c ? c->os : 0.0f;
    *kept = c ? (float)(uint32_t)(*g_simTime - c->k_ms) / 1000.0f : 0.0f;
}

/* speed (world units/s) at which the target moves away from (x,y); negative = coming closer */
static float receding(float x, float y, float tx, float ty, float vx, float vy)
{
    float dx = tx - x, dy = ty - y, d = __builtin_sqrtf(dx * dx + dy * dy);
    return d > 0 ? (dx * vx + dy * vy) / d : 0;
}
/* gem_melee 0.1.34-g1 (Gustavo: "try to melee immediately when in range"): the unit stopped its approach whenever the target
   was in reach and not backing off faster than retreat_speed_mps. A target running past, or across, is not backing off: the unit
   braked, the target left its reach, a new approach started (stop and go beside a moving target). With chase_moving=1 a target
   moving at moving_speed_mps or more counts as getting away unless it comes towards the unit (within 60 degrees of straight at
   it): the unit keeps its approach, to the led point, and stops only for a target that stands or comes to it. */
static int g_chaseMoving = 1;                                        /* [meleechase] chase_moving */
static int gets_away(float x, float y, float tx, float ty, float vx, float vy)
{
    float back = receding(x, y, tx, ty, vx, vy);
    if (back > g_recede) return 1;
    if (!g_chaseMoving) return 0;
    float sp = __builtin_sqrtf(vx * vx + vy * vy);
    return sp >= g_movingSpeed && back > -0.5f * sp;
}

/* melee reach (largest range among melee-tagged weapons) and ranged reach of a unit; -1 = has melee, range unknown */
static float unit_reach(uint8_t *e, float *ranged)
{
    *ranged = 0;
    uint8_t *wy = *(uint8_t **)(e + o_weaponry);
    if (!wy) return 0;
    uint8_t **wb = *(uint8_t ***)(wy + o_wlistBeg), **we = *(uint8_t ***)(wy + o_wlistEnd);
    if (!wb || we < wb || we - wb > 64) return 0;
    float mel = 0;
    for (; wb < we; wb++) {
        if (!*wb) continue;
        int m = weapon_is_melee(*wb);
        float r = g_weaponRange ? g_weaponRange(*wb) : -1.0f;
        if (r > 5000.0f * WORLD_SCALE) r = 0;
        if (m) { if (r > mel || (r < 0 && mel == 0)) mel = r; }
        else if (r > *ranged) *ranged = r;
    }
    return mel;
}

/* gem_melee 0.1.27 (Alex on 0.1.26, Dec 1 2026: "he's stopping to attack 10 m from the tank"; "why are we doing all this measuring
   ... they themselves will walk into the range in which they can hit a vehicle and swing"). 0.1.26 set the approach goal from the
   nearest volume centre and stopped the walk once a part counted in reach; a part 7.4 m out from a Leman Russ's centre stopped the
   dreadnought 10 m from the hull. Against a vehicle-class target (vehicle, walker, fauna; not aircraft) the walk no longer looks at
   parts: the goal is a ring round the target's centre that the unit can reach. It starts at reach x hull_goal_reach and grows by
   ring_step_m each time an approach to it ends with neither the unit nor the target moving (the pather found no path: the ring lay
   inside the target plus the unit's own size), so the unit ends up against the hull. The unit holds while it stands on its ring and
   the target is not getting away, and a unit on its ring has its melee weapons in range of that target (ring_at in the swing hooks).
   One ring per unit and target (the track slot), started anew with a new target. Simulation state only (sim clock, positions), the
   same on every machine. Humans keep reach x contact_factor. */
static int g_hullGoal = 1;                                           /* [meleechase] hull_goal */
static float g_hullGoalReach = 0.9f;                                 /* [meleechase] hull_goal_reach: first ring = reach x this */
static float g_ringStep = 1.0f * WORLD_SCALE, g_ringMax = 25.0f * WORLD_SCALE;   /* ring_step_m, ring_max_m */
static float g_ringSlack = 1.0f * WORLD_SCALE, g_ringStill = 0.5f * WORLD_SCALE; /* ring_slack_m (on the ring), ring_still_m (did not move) */
static uint32_t g_ringFailMs = 1500;                                 /* ring_fail_ms: the next approach within this = the last one found no path */
static volatile LONG g_ringLogged, g_ringGrowLogged, g_ringHoldLogged, g_ringInLogged;
static float ring_r(Track *tr, float mel)                            /* caller holds g_cs */
{
    if (!(tr->rg_r > 0.0f)) { tr->rg_r = mel * g_hullGoalReach; if (tr->rg_r < 0.5f * WORLD_SCALE) tr->rg_r = 0.5f * WORLD_SCALE; }
    return tr->rg_r;
}
/* the unit stands on its ring round target t (t compared only, centre = the unit's distance to t's centre); any thread */
static int ring_at(uint8_t *e, void *t, float centre)
{
    if (!g_hullGoal || !e || !t) return 0;
    EnterCriticalSection(&g_cs);
    Track *tr = track_find(e);
    int at = tr && tr->tgt == t && tr->rg_r > 0.0f && centre <= tr->rg_r + g_ringSlack;
    LeaveCriticalSection(&g_cs);
    return at;
}
/* a melee weapon's distance to target t for its reach: the nearest part (pt), or wr (in reach) when the unit stands on its hull ring of t */
static _Thread_local int t_ringGrant;                                /* gem_melee 0.1.34-g2: the last melee_reach_d answer came from the hull ring, no part was measured in reach */
static float melee_reach_d(uint8_t *e, uint8_t *w, uint8_t *t, float *pt, float wr)   /* gem_melee 0.1.34-g1: w = the weapon asked about (its aimer is the measuring point) */
{
    float h = hull_pt_w(e, w, t, pt);
    t_ringGrant = 0;
    if ((h >= 0.0f && h <= wr) || !(wr > 0.0f) || (t[ENT_FLAGS] & 4) || !(t[ENT_FLAGS] & 2) || ent_air(t)) return h;
    float *p = (float *)(e + ENT_POS), *q = (float *)(t + ENT_POS);
    if (!ring_at(e, t, dist2d(p[0], p[1], q[0], q[1]))) return h;
    if (h < 0.0f) { pt[0] = q[0]; pt[1] = q[1]; pt[2] = q[2]; }
    if (g_logChase && InterlockedIncrement(&g_ringInLogged) <= 20)
        logf_("melee unit %p: on its hull ring of the target (centre %.1f m, nearest part %.1f m) - melee weapon in reach (range %.1f m)",
              (void *)e, dist2d(p[0], p[1], q[0], q[1]) / WORLD_SCALE, h / WORLD_SCALE, wr / WORLD_SCALE);
    t_ringGrant = 1;
    return wr;
}
static void *ap_move(void *circle, uint64_t flags)
{
    float *c = (float *)((uint8_t *)circle + 8);                       /* x, y, radius */
    if (t_chase && t_mel > 0 && c[2] <= t_mel + WORLD_SCALE) {         /* an approach to melee reach */
        float r = t_mel * g_contact;
        if (r < 0.5f * WORLD_SCALE) r = 0.5f * WORLD_SCALE;
        if (t_wide && t_ent) {                                          /* gem_melee 0.1.27: vehicle-class target: the hull ring */
            float *p = (float *)(t_ent + ENT_POS), r0 = -1.0f, rn = -1.0f, du = dist2d(p[0], p[1], c[0], c[1]);
            uint32_t now = *g_simTime;
            EnterCriticalSection(&g_cs);
            Track *tr = track_find(t_ent);
            if (tr && tr->tgt == t_tgt) {
                r = ring_r(tr, t_mel);
                if (tr->rg_ms && (uint32_t)(now - tr->rg_ms) <= g_ringFailMs && r < g_ringMax && du > r + g_ringSlack
                    && dist2d(p[0], p[1], tr->rg_ux, tr->rg_uy) < g_ringStill && dist2d(c[0], c[1], tr->rg_tx, tr->rg_ty) < g_ringStill) {
                    r0 = r; r += g_ringStep; if (r > g_ringMax) r = g_ringMax; tr->rg_r = rn = r;
                }
                tr->rg_ux = p[0]; tr->rg_uy = p[1]; tr->rg_tx = c[0]; tr->rg_ty = c[1]; tr->rg_ms = now ? now : 1;
            }
            LeaveCriticalSection(&g_cs);
            if (g_logChase && rn > 0.0f && InterlockedIncrement(&g_ringGrowLogged) <= 60)
                logf_("melee unit %p: the last approach to %.1f m round the target's centre ended with the unit and the target in place (no path) - hull ring %.1f -> %.1f m",
                      (void *)t_ent, r0 / WORLD_SCALE, r0 / WORLD_SCALE, rn / WORLD_SCALE);
            else if (g_logChase && rn < 0.0f && InterlockedIncrement(&g_ringLogged) <= 40)
                logf_("melee unit %p: approach to its hull ring, %.1f m round the target's centre (unit %.1f m from the centre, reach %.1f m)",
                      (void *)t_ent, r / WORLD_SCALE, du / WORLD_SCALE, t_mel / WORLD_SCALE);
        }
        c[2] = r;                                                       /* drive into contact, not to the edge of reach */
        if (t_haveV) {                                                  /* and to where the target is going */
            float gx = c[0], gy = c[1];
            lead_point(t_ux, t_uy, t_own, t_kept, c[0], c[1], t_vx, t_vy, &c[0], &c[1]);   /* gem_melee 0.1.34-g1: the meeting point (lead_intercept) */
            if (g_logChase && g_leadIcpt && dist2d(gx, gy, c[0], c[1]) > 2.0f * WORLD_SCALE && g_leadLogged < 30 && InterlockedIncrement(&g_leadLogged) <= 30)
                logf_("melee approach: goal led %.1f m ahead of the target (target %.1f m away at %.1f m/s, heading kept %.1f s; the unit's own speed %.1f m/s)",
                      dist2d(gx, gy, c[0], c[1]) / WORLD_SCALE, dist2d(t_ux, t_uy, gx, gy) / WORLD_SCALE,
                      __builtin_sqrtf(t_vx * t_vx + t_vy * t_vy) / WORLD_SCALE, t_kept, (t_own > g_leadOwn ? t_own : g_leadOwn) / WORLD_SCALE);
        }
    }
    void *o = g_moveCircleOrig(circle, flags);
    t_apOrder = o; t_apX = c[0]; t_apY = c[1]; t_apR = c[2];
    return o;
}

/* 0.5.4: a unit's priority, 0 none / 1 ranged / 2 melee. Highest first: entity tag melee, entity tag ranged, def prop
   melee, def prop ranged. Entity tags are simulation state ({tags add/remove} runs on every machine), so the result is
   the same everywhere. */
/* Log only: the first 20 (unit, result) pairs where a tag changes the def prop's choice. Nothing here is read by the
   decision path. Cost is capped: a pair already logged is skipped before any scan (lock-free look at <= 20 entries),
   the def is scanned by name only (def_priority_bits_quiet), and after 4096 such scans in all the block is off for
   the rest of the process (as it is after 20 lines). */
#define TAG_PRIO_LOG_MAX   20
#define TAG_PRIO_SCAN_MAX  4096
static volatile LONG g_tagPrioLogged, g_tagPrioScans;
static struct { uint8_t *e; int prio; } g_tagPrioSeen[TAG_PRIO_LOG_MAX];
static int tag_prio_seen(uint8_t *e, int prio)
{
    int n = (int)g_tagPrioLogged;
    for (int i = 0; i < n && i < TAG_PRIO_LOG_MAX; i++) if (g_tagPrioSeen[i].e == e && g_tagPrioSeen[i].prio == prio) return 1;
    return 0;
}
static void log_tag_priority(uint8_t *e, int prio)
{
    if (tag_prio_seen(e, prio) || InterlockedIncrement(&g_tagPrioScans) > TAG_PRIO_SCAN_MAX) return;
    int dp = bits_to_priority(def_priority_bits_quiet(e));
    if (dp == prio) return;
    EnterCriticalSection(&g_cs);
    int n = (int)g_tagPrioLogged;
    if (n < TAG_PRIO_LOG_MAX && !tag_prio_seen(e, prio)) {
        g_tagPrioSeen[n].e = e; g_tagPrioSeen[n].prio = prio;
        MemoryBarrier();                                                /* entry before count, for the lock-free look */
        g_tagPrioLogged = n + 1;
        logf_("unit %p: entity tag \"%s\" -> %s priority (def props: %s)", (void *)e, prio == 2 ? g_propMelee : g_propRanged,
              prio == 2 ? "melee" : "ranged", dp == 2 ? g_propMelee : dp == 1 ? g_propRanged : "neither");
    }
    LeaveCriticalSection(&g_cs);
}
/* gem_melee 0.1.19 (Alex: a melee toggle for vehicles; "i cant imagine someone would want their bolter dread walking ... straight at
   a baneblade"): entity tag melee_hold = ranged priority whatever the def props / other tags say, and vs_tick cancels an approach
   to melee reach. The unit still punches what comes into reach. */
static char g_tagHold[48] = "melee_hold";
static int ent_has_tag(const uint8_t *e, const char *tag)
{
    if (!o_entTags || !e) return 0;
    uint8_t *b = *(uint8_t *const *)(e + o_entTags), *en = *(uint8_t *const *)(e + o_entTags + 8);
    if (!b || en < b || (size_t)(en - b) > TAG_SIZE * 1024) return 0;
    size_t n = strlen(tag);
    for (uint8_t *t = b; t + TAG_SIZE <= en; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_NAME);
        if (s->size == n && !_strnicmp(ms_cstr(s), tag, n)) return 1;
    }
    return 0;
}
static int ent_melee_hold(uint8_t *e) { return ent_has_tag(e, g_tagHold); }
/* gem_melee 0.1.31: one word of the unit's def {props} by name (the vector the priority props are read from, find_priority);
   0 when that read was not found. Handed to the stance part as core_def_has_prop ([Jump] VehicleSkipProps). */
static __attribute__((unused)) int ent_def_has_prop(const uint8_t *e, const char *prop)
{
    if (!o_entDef || !e || !prop || !prop[0]) return 0;
    const uint8_t *def = *(const uint8_t *const *)(e + o_entDef);
    if (!def) return 0;
    uint8_t *b = *(uint8_t *const *)(def + o_defPropBeg), *en = *(uint8_t *const *)(def + o_defPropEnd);
    if (!b || en < b || (size_t)(en - b) > TAG_SIZE * 256) return 0;
    size_t n = strlen(prop);
    for (uint8_t *t = b; t + TAG_SIZE <= en; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_NAME);
        if (s->size == n && !_strnicmp(ms_cstr(s), prop, n)) return 1;
    }
    return 0;
}
static int unit_priority(uint8_t *e)
{
    if (ent_melee_hold(e)) return 1;                                   /* gem_melee 0.1.19 */
    if (o_entTags) {
        int t = tags_priority_bits(*(uint8_t **)(e + o_entTags), *(uint8_t **)(e + o_entTags + 8), 1024);
        if (t) {
            int prio = bits_to_priority(t);
            if (g_logChase && g_tagPrioLogged < TAG_PRIO_LOG_MAX && g_tagPrioScans < TAG_PRIO_SCAN_MAX)
                log_tag_priority(e, prio);
            return prio;
        }
    }
    return bits_to_priority(def_priority_bits(e));
}

/* ai_prioritize_melee / ai_prioritize_ranged (entity tag, else def prop): the approach range the tick is about to use
   becomes the melee reach (charge in) or the ranged reach (stand off and shoot); inside that reach -1 = no approach.
   Returns 0 = no prop / tag, 1 = ranged priority, 2 = melee priority. */
static volatile LONG g_prioLogged;
static int apply_priority(uint8_t *brain, uint8_t *e, uint8_t *rec, float mel, float rng)
{
    int ret = unit_priority(e), pm = ret == 2, pr = ret == 1;
    if (!ret || !rec) return ret;
    if (pr) return ret;      /* 0.5.4: ranged priority leaves the engine's approach range alone (it only counts weapons that
                                can attack the target: a broken or useless gun no longer parks the unit); it still skips
                                the melee chase and the hold-ranged-in-melee rule */
    float reach = mel;
    if (!(reach > 0.0f)) return ret;                                    /* no weapon of that kind: vanilla */
    float *p = (float *)(e + ENT_POS), *t = (float *)(rec + o_recX);
    float dx = p[0] - t[0], dy = p[1] - t[1], dz = p[2] - t[2];
    float dist = __builtin_sqrtf(dx * dx + dy * dy + dz * dz);
    if (!(g_hullGoal && tgt_wide(rec))) { float h = tgt_dist(e, rec, t[0], t[1]); if (h < dist) dist = h; }   /* gem_melee 0.1.10: a wide target's hull, not its centre; 0.1.27: not with the hull ring (vs_tick holds on the ring) */
    float want = dist >= reach ? reach : -1.0f, *cur = (float *)(brain + o_approach);
    if (*cur != want) {
        if (g_logChase && InterlockedIncrement(&g_prioLogged) <= 20)
            logf_("%s unit %p: target %.1f m, approach range %.1f -> %s", pm ? "melee-priority" : "ranged-priority", (void *)e,
                  dist / WORLD_SCALE, *cur < 0 ? -1.0f : *cur / WORLD_SCALE, want < 0 ? "hold (in reach)" : pm ? "melee reach" : "ranged reach");
        CORE_TRACE(CORE_MOD_CHASE, e, "%s priority: target %.1f m, approach range -> %s",      /* gem_melee: R5 trace (link) */
                   pm ? "melee" : "ranged", dist / WORLD_SCALE, want < 0 ? "hold (in reach)" : "melee reach");
        *cur = want;
    }
    return ret;
}

/* diagnostic: a vehicle-brain unit approached but none of its weapons has the melee tag - list what tags they do have */
static volatile LONG g_noMeleeLogged;
static void log_no_melee(uint8_t *e)
{
    if (!g_logChase || !e || InterlockedIncrement(&g_noMeleeLogged) > 15) return;
    char buf[700]; size_t n = 0; buf[0] = 0;
    uint8_t *wy = *(uint8_t **)(e + o_weaponry);
    uint8_t **wb = wy ? *(uint8_t ***)(wy + o_wlistBeg) : NULL, **we = wy ? *(uint8_t ***)(wy + o_wlistEnd) : NULL;
    int nw = 0;
    for (; wb && wb < we && we - wb <= 64 && n < sizeof buf - 80; wb++, nw++) {
        uint8_t *item = *wb ? *(uint8_t **)(*wb + o_weapItem) : NULL;
        n += snprintf(buf + n, sizeof buf - n, " [w%d:", nw);
        if (item) {
            uint8_t *tb = *(uint8_t **)(item + o_itemTagBeg), *te = *(uint8_t **)(item + o_itemTagEnd);
            for (uint8_t *t = tb; t && t + TAG_SIZE <= te && te - tb <= TAG_SIZE * 64 && n < sizeof buf - 40; t += TAG_SIZE)
                n += snprintf(buf + n, sizeof buf - n, " %.24s", ms_cstr((const MsString *)(t + TAG_NAME)));
        }
        n += snprintf(buf + n, sizeof buf - n, "]");
    }
    logf_("unit %p approaches but has no weapon tagged \"%s\" - not chased. Weapon tags:%s", (void *)e, g_meleeTag, nw ? buf : " (no weapons)");
}

/* gem_melee 0.1.40 player charge: the vanilla approach is AI-only (exe+0x804450 / 0x91B2B0), so a human player's melee-priority
   fauna unit gets the same approach from the dll. Brain +0x398 & 3 = owner (0 AI), & 0x3000 == 0x1000 = hold position; explicit
   orders: +0x39C & 0x1000 = the order deque is in use (count +0x88), else the override order at the AI order slot. */
#define PC_UNITS 64
static struct { const uint8_t *e; uint32_t ms; } g_pc[PC_UNITS];
static volatile LONG g_pcLogged;
/* gem_melee 0.1.59-g2 player hunt. The engine's squad follow for a vehicle-class squad member: every 0.3 s the squad update
   raises brain+0x39C bit 10, the vehicle follow handler asks IsFollower(brain) (brain+SQUAD -> squad, squad+LEADER != the
   entity) and, when the member is away from the leader (GEM Fauna: from its formation slot), puts an order list with a walk
   back into the brain's AI order slot - the slot the player charge uses. So a member's charge was replaced by a walk back to
   the formation within 0.3 s, and a member fighting in reach was pulled away from its target. The handler's IsFollower call
   is redirected (fol_wrap): a unit that is hunting - a player's unit in free move with a target it goes after or fights - is
   not a follower for it; the handler then only clears the follow flag. The leader itself was never a follower. */
/* the squad leader of a unit that is a follower (NULL: no squad, or the unit leads it). Pointers compared / read as the engine does. */
static uint8_t *squad_leader(const uint8_t *brain)
{
    if (!o_brainSquad || !brain) return NULL;
    uint8_t *sq = *(uint8_t *const *)(brain + o_brainSquad);
    if (!sq) return NULL;
    uint8_t *l = *(uint8_t *const *)(sq + o_squadLeader);
    return (l && l != *(uint8_t *const *)(brain + o_vBrainEntity)) ? l : NULL;
}
static int brain_user_busy(const uint8_t *b) { return (*(const uint32_t *)(b + 0x39C) & 0x1000) && *(const int32_t *)(b + 0x88) > 0; }
/* the engine's IsManualControlled (direct control): chassis +0x18 != 0, or weaponry +0x70 bit 1 (pen and stance run the same
   test); plus entity +0xBAA, the byte the eVS_Root tick itself tests before any approach (non-zero = no approach) */
static int ent_manual(const uint8_t *e)
{
    const uint8_t *ch = o_chassis ? *(const uint8_t *const *)(e + o_chassis) : NULL, *wy = o_weaponry ? *(const uint8_t *const *)(e + o_weaponry) : NULL;
    return (ch && *(void *const *)(ch + 0x18)) || (wy && (*(const uint32_t *)(wy + 0x70) & 2)) || e[0xBAA];
}
/* caller holds g_cs */
static void hunt_mark(const uint8_t *e, uint32_t now)
{
    int k = -1, fr = -1;
    for (int i = 0; i < HUNT_UNITS; i++) {
        if (g_hunt[i].e == e) { k = i; break; }
        if (fr < 0 && (!g_hunt[i].e || (uint32_t)(now - g_hunt[i].ms) > HUNT_FRESH_MS)) fr = i;
    }
    if (k < 0) k = fr >= 0 ? fr : (int)(((uintptr_t)e >> 4) % HUNT_UNITS);
    g_hunt[k].e = e; g_hunt[k].ms = now;
}
static int hunt_on(const uint8_t *e, uint32_t now)                      /* caller holds g_cs */
{
    for (int i = 0; i < HUNT_UNITS; i++) if (g_hunt[i].e == e) return (uint32_t)(now - g_hunt[i].ms) <= HUNT_FRESH_MS;
    return 0;
}
static void hunt_drop(const uint8_t *e)                                 /* caller holds g_cs */
{
    for (int i = 0; i < HUNT_UNITS; i++) if (g_hunt[i].e == e) { g_hunt[i].e = NULL; g_hunt[i].ms = 0; }
}
/* IsFollower as the vehicle follow handler sees it */
static uint8_t fol_wrap(void *brain)
{
    if (brain && g_pNoFollow && g_simTime) {
        uint8_t *e = *(uint8_t **)((uint8_t *)brain + o_vBrainEntity);
        uint32_t now = *g_simTime;
        EnterCriticalSection(&g_cs);
        int h = e && hunt_on(e, now);
        LeaveCriticalSection(&g_cs);
        if (h) {
            if (g_logChase && InterlockedIncrement(&g_folLogged) <= 20)
                logf_("player hunt: [%u ms] squad member %p is hunting - the squad follow leaves it where it is", now, (void *)e);
            InterlockedIncrement(&g_folSkipped);
            return 0;
        }
    }
    return g_folOrig(brain);
}
/* gem_melee 0.1.41-g5: a reason instead of 0/1, for the player charge diagnostic. PC_OK = charge.
   Move mode = brain +0x398 bits 12-13, the engine's setter exe+0x91B980: 0 free move, 1 hold position, 2 keep to the area
   (game 1.069). A melee-only unit (no ranged weapon, no priority tag / prop: prio 0) charges too unless
   player_charge_melee_only=0 (0.1.40 / 0.1.41 asked for prio 2, so genestealers / hormagaunts without the prop never charged).
   0.1.59-g2: the gate is shared with the ranged approach (pc_gate); direct control, hold fire (the engine's own approach test
   exe+0x91B2B0: fire mode 0, or 2 with 39C bit 18) and the leader's running player order refuse too; a follower's follow
   order list in the AI slot does not (it is replaced). */
enum { PC_OK = 0, PC_OFF, PC_AI, PC_NOT_MELEE, PC_HOLD, PC_OWN_ORDER, PC_AI_ORDER, PC_FAR, PC_RING, PC_MANUAL, PC_HOLDFIRE, PC_LEADER_ORDER, PC_NOT_RANGED, PC_NOT_FAUNA, PC_N };
static const char *const g_pcWhy[PC_N] = { "ok", "player charge off", "AI unit", "not a melee unit (ranged priority / melee_hold, or a ranged weapon without melee priority)",
                                           "hold position", "its own order runs", "an AI order runs", "target farther than player_charge_max_m", "on its hull ring",
                                           "direct control", "hold fire", "its squad leader runs a player order", "no ranged weapon", "not a player_approach_props unit" };
static int pc_gate(uint8_t *brain, uint8_t *e)
{
    if (!g_vtCircle || !brain) return PC_OFF;
    uint32_t m398 = *(uint32_t *)(brain + 0x398), m39c = *(uint32_t *)(brain + 0x39C);
    if (!(m398 & 3)) return PC_AI;                                    /* AI unit (vanilla approaches) */
    if ((m398 & 0x3000) == 0x1000) return PC_HOLD;                   /* hold position */
    if (ent_manual(e)) return PC_MANUAL;                             /* 0.1.59-g2 */
    { uint32_t fm = m398 & 0xC00; if (!(fm == 0 || (fm == 0x800 && ((m39c >> 18) & 1)))) return PC_HOLDFIRE; }   /* 0.1.59-g2: exe+0x91B2B0 */
    if (m39c & 0x1000) { if (*(int32_t *)(brain + 0x88) > 0) return PC_OWN_ORDER; }   /* the player's own order runs */
    else {
        void *o = *(void **)(brain + o_aiOrder);
        if (o && (!g_folOrig || *(void ***)o == g_vtMoveTask || !squad_leader(brain))) return PC_AI_ORDER;   /* an approach (ours or the engine's) or an unknown order; a follower's follow list is replaced */
    }
    if (g_folOrig) {                                                 /* 0.1.59-g2: the brood follows the leader's player order (a retreat), nobody charges off */
        uint8_t *l = squad_leader(brain);
        if (l && ent_plausible(l) && !(l[ENT_FLAGS] & 4) && (l[ENT_FLAGS] & 2)) {
            const uint8_t *lb = *(const uint8_t *const *)(l + o_entBrain);
            if (lb && brain_user_busy(lb)) return PC_LEADER_ORDER;
        }
    }
    return PC_OK;                                                    /* gem_melee 0.1.41: any vehicle-class unit (was def prop fauna_main) */
}
static int pc_eligible(uint8_t *brain, uint8_t *e, int prio, int meleeUnit)
{
    if (!(prio == 2 || (prio == 0 && meleeUnit && g_pcMeleeOnly))) return g_vtCircle ? PC_NOT_MELEE : PC_OFF;
    return pc_gate(brain, e);
}
/* 0.1.59-g2: a player's ranged-stance unit (ranged priority / melee_hold, or no priority and a ranged weapon) may walk to
   weapon range of its target: the def props of player_approach_props (empty = any vehicle-class unit) */
static int pa_unit(uint8_t *e)
{
    if (!g_pApProps[0]) return 1;
    char buf[sizeof g_pApProps]; memcpy(buf, g_pApProps, sizeof buf);
    for (char *s = buf, *q; s && *s; s = q) {
        q = strchr(s, ','); if (q) *q++ = 0;
        while (*s == ' ') s++;
        size_t n = strlen(s); while (n && s[n - 1] == ' ') s[--n] = 0;
        if (n && ent_def_has_prop(e, s)) return 1;
    }
    return 0;
}
static int pa_eligible(uint8_t *brain, uint8_t *e, int prio, int meleeUnit, float rng)
{
    if (!g_pApproach || !(rng > 0.0f)) return g_vtCircle ? PC_NOT_RANGED : PC_OFF;
    if (meleeUnit || prio == 2) return PC_NOT_RANGED;                /* melee stance: the charge, not this */
    if (!pa_unit(e)) return PC_NOT_FAUNA;
    return pc_gate(brain, e);
}
/* gem_melee 0.1.41-g5: why a player's melee unit with a target out of reach got no charge. Own budget (player_charge_diag lines
   per mission since 0.1.59-g2, hold position player_charge_diag_hold lines), one line per unit and reason per 3 s, so the AI
   units that fill the adiag budget cannot hide the player's. */
#define PCD_UNITS 64
static struct { const uint8_t *e; uint32_t ms; int why; } g_pcd[PCD_UNITS];
static volatile LONG g_pcdLines, g_pcdHold;
static void pc_diag(uint8_t *brain, uint8_t *e, int why, int prio, float dh, float mel, const char *what)
{
    if (!g_logChase || g_pcDiagMax <= 0 || !g_simTime || why == PC_AI || why == PC_OFF || why == PC_NOT_RANGED || why == PC_NOT_FAUNA) return;
    if (why == PC_HOLD ? g_pcdHold >= g_pcDiagHold : g_pcdLines >= g_pcDiagMax) return;
    uint32_t now = *g_simTime;
    EnterCriticalSection(&g_cs);
    int k = -1, fr = -1;
    for (int i = 0; i < PCD_UNITS; i++) { if (g_pcd[i].e == e) { k = i; break; } if (fr < 0 && !g_pcd[i].e) fr = i; }
    if (k >= 0 && g_pcd[k].why == why && (uint32_t)(now - g_pcd[k].ms) < 3000) { LeaveCriticalSection(&g_cs); return; }
    if (k < 0) { k = fr >= 0 ? fr : (int)(((uintptr_t)e >> 4) % PCD_UNITS); g_pcd[k].e = e; }
    g_pcd[k].ms = now; g_pcd[k].why = why;
    LeaveCriticalSection(&g_cs);
    LONG n = InterlockedIncrement(why == PC_HOLD ? &g_pcdHold : &g_pcdLines), cap = why == PC_HOLD ? g_pcDiagHold : g_pcDiagMax;
    if (n > cap) return;
    uint32_t m398 = *(uint32_t *)(brain + 0x398), m39c = *(uint32_t *)(brain + 0x39C);
    void *ord = *(void **)(brain + o_aiOrder);
    const uint8_t *ovt = ord ? *(const uint8_t *const *)ord : NULL;
    logf_("player %s refused: [%u ms] unit %p target %.1f m (%s %.1f m) - %s | prio %d, move mode %u (0 free, 1 hold, 2 area), "
          "fire mode %u, user queue %s (%d), AI order vt %llX%s",
          what, now, (void *)e, dh / WORLD_SCALE, why == PC_NOT_MELEE || mel <= 0.0f ? "reach" : "goal", mel / WORLD_SCALE, g_pcWhy[why], prio, (m398 >> 12) & 3, (m398 >> 10) & 3,
          (m39c & 0x1000) ? "on" : "off", *(int32_t *)(brain + 0x88), ovt ? EXE_OFF(ovt) : 0ull, squad_leader(brain) ? ", squad member" : "");
    if (n == cap) logf_("player %s refused: %s=%d lines reached, no more this mission", what, why == PC_HOLD ? "player_charge_diag_hold" : "player_charge_diag", (int)cap);
}
/* 1 = an approach order was built and set. goal = the circle's radius (melee: the reach, ap_move tightens it; ranged: the
   stand-off), dh = the distance now (log). kind 1 = melee charge, 2 = ranged approach. */
static _Thread_local int t_pcKind;                                     /* 0.1.59-g2: for the chase table entry the tick registers */
static _Thread_local float t_pcGoal;
static int player_charge(uint8_t *brain, uint8_t *e, float tx, float ty, float goal, float dh, int kind)
{
    uint32_t now = *g_simTime;
    EnterCriticalSection(&g_cs);
    int k = -1, fr = -1;
    for (int i = 0; i < PC_UNITS; i++) { if (g_pc[i].e == e) { k = i; break; } if (fr < 0 && !g_pc[i].e) fr = i; }
    if (k >= 0 && (uint32_t)(now - g_pc[k].ms) < 1000) { LeaveCriticalSection(&g_cs); return 0; }
    if (k < 0) { k = fr >= 0 ? fr : (int)(((uintptr_t)e >> 4) % PC_UNITS); g_pc[k].e = e; }
    g_pc[k].ms = now;
    LeaveCriticalSection(&g_cs);
    struct { void **vt; float x, y, r; uint32_t pad; } circ = { g_vtCircle, tx, ty, kind == 2 ? goal : goal * 0.95f, 0 };
    t_pcKind = kind; t_pcGoal = goal;
    void *o = ap_move(&circ, 0);
    if (!o) { t_pcKind = 0; return 0; }
    if (o != *(void **)(brain + o_aiOrder)) {
        typedef void (*SetOrderFn)(void *brain, void *order);
        ((SetOrderFn)(*(void ***)brain)[o_setAiOrder / 8])(brain, o);
    }
    if (g_logChase && InterlockedIncrement(&g_pcLogged) <= 60)
        logf_(kind == 2 ? "player approach: [%u ms] ranged unit %p walks to %.1f m of its target %.1f m away, approach order %p%s"
                        : "player charge: [%u ms] melee unit %p runs at its target %.1f m away (reach %.1f m), approach order %p%s",
              now, (void *)e, kind == 2 ? goal / WORLD_SCALE : dh / WORLD_SCALE, kind == 2 ? dh / WORLD_SCALE : goal / WORLD_SCALE, o, squad_leader(brain) ? " (squad member)" : "");
    return 1;
}
/* 0.1.59-g2: the next charge of this unit may come at once (its last one ended by our own re-plan) */
static void pc_allow_now(const uint8_t *e)                              /* caller holds g_cs */
{
    for (int i = 0; i < PC_UNITS; i++) if (g_pc[i].e == e) { g_pc[i].ms -= 1000; return; }
}
/* 0.1.59-g2: how a player charge / approach ended (log, per mission) */
static volatile LONG g_pcEndLogged;
static void pc_ended(const Chase *ch, const char *how, int deref)      /* deref 0 (from the order's dtor): the unit and brain are not read, they may be going too */
{
    if (!ch->pc || !g_logChase || !g_simTime || g_pcEndLogged >= 60 || InterlockedIncrement(&g_pcEndLogged) > 60) return;
    uint32_t now = *g_simTime;
    if (!deref) { logf_("player %s ended: [%u ms] unit %p, %s, after %u ms", ch->pc == 2 ? "approach" : "charge", now, (void *)ch->ent, how, now - ch->pcMs); return; }
    uint8_t *brain = ch->brain; float *p = (float *)(ch->ent + ENT_POS);
    void *ord = brain ? *(void **)(brain + o_aiOrder) : NULL;
    const uint8_t *ovt = ord ? *(const uint8_t *const *)ord : NULL;
    logf_("player %s ended: [%u ms] unit %p, %s, after %u ms, %.1f m from its goal | move mode %u, user queue %s (%d), AI order %s (vt %llX)",
          ch->pc == 2 ? "approach" : "charge", now, (void *)ch->ent, how, now - ch->pcMs, dist2d(p[0], p[1], ch->cx, ch->cy) / WORLD_SCALE,
          brain ? (*(uint32_t *)(brain + 0x398) >> 12) & 3 : 9, brain && (*(uint32_t *)(brain + 0x39C) & 0x1000) ? "on" : "off", brain ? *(int32_t *)(brain + 0x88) : -1,
          ord == ch->order ? "still ours" : ord ? "another" : "none", ovt ? EXE_OFF(ovt) : 0ull);
}

/* gem_melee 0.1.39 diagnostic: why a melee unit that wants to close gets no approach (the gates of the eVS_Root tick) */
#define ADIAG_MAX 300
#define ADIAG_UNITS 32
static volatile LONG g_adiagLines;
static struct { const uint8_t *e; uint32_t ms; float x, y; } g_adiag[ADIAG_UNITS];
/* 0.1.42: a new mission: caller holds g_cs (mission_check) */
static void pc_reset(void)
{
    memset(g_pc, 0, sizeof g_pc); memset(g_adiag, 0, sizeof g_adiag);
    memset(g_pcd, 0, sizeof g_pcd); memset(g_hunt, 0, sizeof g_hunt);                /* 0.1.59-g2: the diagnostic budgets are per mission */
    InterlockedExchange(&g_pcdLines, 0); InterlockedExchange(&g_pcdHold, 0); InterlockedExchange(&g_pcLogged, 0);
    InterlockedExchange(&g_pcEndLogged, 0); InterlockedExchange(&g_folLogged, 0);
}
static unsigned long long adiag_vt(const void *o)
{
    const uint8_t *vt = o ? *(const uint8_t *const *)o : NULL;
    return vt ? EXE_OFF(vt) : 0;
}
static void adiag_log(uint8_t *brain, uint8_t *e, void *o, float ap0, void *ord0, int prio, float mel, float rng, float dc, int pc)
{
    if (!g_swingTrace || g_adiagLines >= ADIAG_MAX || !g_simTime) return;      /* 0.1.43: a test log, with swing_trace */
    uint32_t now = *g_simTime;
    float *p = (float *)(e + ENT_POS), moved = -1.0f;
    EnterCriticalSection(&g_cs);
    int k = -1, fr = -1;
    for (int i = 0; i < ADIAG_UNITS; i++) { if (g_adiag[i].e == e) { k = i; break; } if (fr < 0 && !g_adiag[i].e) fr = i; }
    if (k >= 0 && (uint32_t)(now - g_adiag[k].ms) < 1000) { LeaveCriticalSection(&g_cs); return; }
    if (k < 0) { k = fr >= 0 ? fr : (int)(((uintptr_t)e >> 4) % ADIAG_UNITS); g_adiag[k].e = e; }
    else moved = dist2d(p[0], p[1], g_adiag[k].x, g_adiag[k].y);
    g_adiag[k].ms = now; g_adiag[k].x = p[0]; g_adiag[k].y = p[1];
    LeaveCriticalSection(&g_cs);
    if (InterlockedIncrement(&g_adiagLines) > ADIAG_MAX) return;
    uint32_t m398 = *(uint32_t *)(brain + 0x398), m39c = *(uint32_t *)(brain + 0x39C);
    float *z = (float *)(brain + 0x124);
    void *ord1 = *(void **)(brain + o_aiOrder);
    int nl = -1, n7 = 0;
    uint8_t *h = *(uint8_t **)(e + 0xDD8);
    if (h) {
        uint8_t **lb = *(uint8_t ***)(h + 0x30), **le = *(uint8_t ***)(h + 0x38);
        if (lb && le >= lb && le - lb <= 64) {
            nl = (int)(le - lb);
            for (uint8_t **q = lb; q < le; q++) {
                uint8_t *x = *q, *y = x ? *(uint8_t **)(x + 0xA8) : NULL;
                if (y && *(int32_t *)(y + 0x18) == 7) n7++;
            }
        }
    }
    logf_("adiag: [%u ms] unit %p prio %d mel %.1f m rng %.1f m target %.1f m | approach %s, moved %.1f m since last | ap %.1f -> %.1f | "
          "398 %08X (3000:%X C00:%X 3:%X) 39C %08X (200000:%d) zone %.1f %.1f r %.1f | BAA %u 1C0 %08X | order vt %llX -> %llX, E8 %p | DD8 list %d, type7 %d",
          now, (void *)e, prio, mel / WORLD_SCALE, rng / WORLD_SCALE, dc / WORLD_SCALE, pc ? "PLAYER CHARGE" : o ? "ORDERED" : "none", moved < 0 ? -1.0f : moved / WORLD_SCALE,
          ap0 < 0 ? -1.0f : ap0 / WORLD_SCALE, *(float *)(brain + o_approach) < 0 ? -1.0f : *(float *)(brain + o_approach) / WORLD_SCALE,
          m398, m398 & 0x3000, m398 & 0xC00, m398 & 3, m39c, (m39c & 0x200000) ? 1 : 0, z[0] / WORLD_SCALE, z[1] / WORLD_SCALE, z[2] / WORLD_SCALE,
          (unsigned)e[0xBAA], *(uint32_t *)(e + 0x1C0), adiag_vt(ord0), adiag_vt(ord1), *(void **)(brain + 0xE8), nl, n7);
}

static uint64_t vs_tick(void *s, uint64_t a, uint64_t b, uint64_t c)
{
    int dgWant = 0, dgPrio = 0; float dgAp = 0, dgMel = 0, dgRng = 0, dgDc = 0; void *dgOrd = NULL;   /* gem_melee 0.1.39 adiag */
    int pcWant = 0, pcWhy = PC_OFF; float pcX = 0, pcY = 0;                                        /* gem_melee 0.1.40 player charge; 0.1.59-g2: pcWant 2 = ranged approach, pcWhy = the gate's answer (hunting) */
    { static volatile LONG pcSaid; if (g_vtCircle && !InterlockedExchange(&pcSaid, 1)) { if (g_pcMax > 0.0f) logf_("player charge ON (eBoundingCircle2 vtable exe+0x%llX, brain slot +0x%X, every vehicle-class unit, max %.0f m, melee-only units %s)", EXE_OFF(g_vtCircle), o_setAiOrder, g_pcMax / WORLD_SCALE, g_pcMeleeOnly ? "too" : "no");
                                                                         else logf_("player charge ON (eBoundingCircle2 vtable exe+0x%llX, brain slot +0x%X, every vehicle-class unit, any distance, melee-only units %s)", EXE_OFF(g_vtCircle), o_setAiOrder, g_pcMeleeOnly ? "too" : "no");
                                                                         logf_("player approach %s (0.1.59-g2: a player's ranged-stance unit in free move walks to %.0f%% of its longest ranged weapon's range of its target; units with a def prop of \"%s\"%s; direct control, hold fire, hold position, a running player order and the leader's running player order stop it)",
                                                                               g_pApproach ? "ON" : "off (ini: player_approach=0)", g_pApFactor * 100, g_pApProps, g_pApProps[0] ? "" : " = every vehicle-class unit");
                                                                         logf_("player hunt: squad follow     %s", g_folOrig ? (g_pNoFollow ? "ON (0.1.59-g2: a fauna squad member that is after a target, or fights one, is left where it is by the squad follow; it rejoins the formation when it has no target for 1.5 s)" : "off (ini: player_hunt_no_follow=0)") : "OFF (engine code not recognised: a member's charge is replaced by the walk back to its formation slot within 0.3 s)"); } }
    t_chase = 0; t_haveV = 0; t_mel = 0; t_air = 0; t_wide = 0; t_ent = NULL; t_tgt = NULL; t_pcKind = 0; t_pcGoal = 0;
    mission_check();                                                    /* 0.5.2 */
    uint8_t *brain = *(uint8_t **)((uint8_t *)s + o_vStateBrain);
    uint8_t *e = brain ? *(uint8_t **)(brain + o_vBrainEntity) : NULL;
    if (e && !(e[ENT_FLAGS] & 4) && (e[ENT_FLAGS] & 2)) {
        sw_follow(e);                                                   /* gem_melee 0.1.34-g3: swing trace (log only) */
        float rng, mel = unit_reach(e, &rng);
        uint8_t *rec = NULL;
        if (*(int32_t *)(brain + o_vMode) == 1) {
            uint8_t **rb = *(uint8_t ***)(brain + o_vRecBeg), **re = *(uint8_t ***)(brain + o_vRecEnd);
            if (rb && rb < re) rec = *rb;
        }
        int air = rec && tgt_air(rec);                                  /* gem_melee 0.1.23: an aircraft is no melee target */
        int prio = (g_okPriority && !air) ? apply_priority(brain, e, rec, mel, rng) : 0;
        int hold = ent_melee_hold(e);                                   /* gem_melee 0.1.19 */
        if (rec && !air && o_recEnt && core_fauna_jump) {               /* gem_melee 0.1.33: [Jump] for fauna (stance decides); 0.1.34: any priority, the tag decides */
            uint8_t *tg = *(uint8_t **)(rec + o_recEnt);
            if (tg && tg != e && ent_plausible(tg)) core_fauna_jump(e, tg, tgt_wide(rec));
        }
        if (air) {
            float *cur = (float *)(brain + o_approach);
            t_air = 1;
            if (mel > 0 && *cur >= 0 && *cur <= mel + WORLD_SCALE) {     /* the engine's own approach to melee reach: none */
                static volatile LONG airLogged;
                if (g_logChase && InterlockedIncrement(&airLogged) <= 20)
                    logf_("melee unit %p: target tagged %s - approach to melee reach (%.1f m) cancelled", (void *)e, g_tagAir, *cur / WORLD_SCALE);
                *cur = -1.0f;
            }
        } else if (mel != 0 || (g_pApproach && g_vtCircle && rng > 0.0f && (*(uint32_t *)(brain + 0x398) & 3))) {   /* 0.1.59-g2: a player's ranged-only unit enters for the player approach (t_mel 0: no melee rule applies; AI units of that kind are not touched) */
            t_chase = 1; t_mel = mel;
            if (rec && g_okClose) {
                float vx, vy;
                float own, kept;
                EnterCriticalSection(&g_cs); track(e, rec, &vx, &vy); track_own(e, &own, &kept); LeaveCriticalSection(&g_cs);
                t_vx = vx; t_vy = vy; t_haveV = 1;
                { float *up = (float *)(e + ENT_POS); t_ux = up[0]; t_uy = up[1]; t_own = own; t_kept = kept; }   /* gem_melee 0.1.34-g1 */
                {   /* gem_melee 0.1.22: the hull distance for this unit's approach order (hull_cached) */
                    float hd = tgt_dist(e, rec, *(float *)(rec + o_recX), *(float *)(rec + o_recY));
                    EnterCriticalSection(&g_cs); hull_note(e, rec, hd); LeaveCriticalSection(&g_cs);
                }
                /* the vanilla brain approaches only when the target is outside weapon range, and stands still inside it.
                   A melee unit (melee-only, or melee priority) instead chases whenever the target is outside 90% of its
                   reach (chase_always), and always when the target backs off (pursue_retreating). */
                float *cur = (float *)(brain + o_approach), *p = (float *)(e + ENT_POS);
                float tx = *(float *)(rec + o_recX), ty = *(float *)(rec + o_recY);
                float ringR = -1.0f;                                    /* gem_melee 0.1.27: the hull ring (ap_move) */
                if (g_hullGoal && mel > 0 && tgt_wide(rec)) {
                    void *tg = *(void **)(rec + o_recEnt);
                    EnterCriticalSection(&g_cs);
                    { Track *tr = track_find(e); if (tr && tr->tgt == tg) ringR = ring_r(tr, mel); }
                    LeaveCriticalSection(&g_cs);
                    if (ringR > 0.0f) { t_wide = 1; t_ent = e; t_tgt = tg; }
                }
                int away = gets_away(p[0], p[1], tx, ty, vx, vy);        /* gem_melee 0.1.34-g1: backing off, or (chase_moving) moving past */
                int atRing = t_wide && dist2d(p[0], p[1], tx, ty) <= ringR + g_ringSlack && !away;
                int meleeUnit = prio == 2 || (prio == 0 && !(rng > 0));
                /* gem_melee 0.1.10 / 0.1.12: in reach of a wide target's hull (but not of its centre) and it is not getting away: no
                   approach, the unit fights where it stands instead of pushing into the hull. 0.1.12 (Alex on 0.1.11: the dreadnoughts
                   "still walked up to it and stood in front not meleeing"; log: a new approach order twice a second at 8.1 m from the
                   centre): also a unit of any priority whose approach range is its melee reach - the engine's own choice when its guns
                   cannot hurt the target - and the threshold is the reach itself. */
                if (mel > 0 && *cur >= 0 && ((prio != 1 && meleeUnit) || *cur <= mel + WORLD_SCALE)) {
                    static volatile LONG hullLogged, farLogged;
                    float dc = dist2d(p[0], p[1], tx, ty), dh = t_wide ? dc : tgt_dist(e, rec, tx, ty);
                    if (atRing) {                                       /* gem_melee 0.1.27: on its hull ring: fight where it stands */
                        if (g_logChase && InterlockedIncrement(&g_ringHoldLogged) <= 20)
                            logf_("melee unit %p: on its hull ring of the target (centre %.1f m, ring %.1f m, reach %.1f m) - holding",
                                  (void *)e, dc / WORLD_SCALE, ringR / WORLD_SCALE, mel / WORLD_SCALE);
                        *cur = -1.0f;
                    } else if (!t_wide && dh <= mel && dh < dc && !away) {
                        if (g_logChase && InterlockedIncrement(&hullLogged) <= 20)
                            logf_("melee unit %p: in reach of the target's hull (nearest part %.1f m, centre %.1f m, reach %.1f m, approach range %.1f m) - holding",
                                  (void *)e, dh / WORLD_SCALE, dc / WORLD_SCALE, mel / WORLD_SCALE, *cur / WORLD_SCALE);
                        *cur = -1.0f;
                    } else if (!t_wide && dc <= mel * 3.0f && g_logChase && InterlockedIncrement(&farLogged) <= 20)
                        logf_("melee unit %p: approach to melee reach, out of reach of every part (nearest part %.1f m, centre %.1f m, reach %.1f m)",
                              (void *)e, dh / WORLD_SCALE, dc / WORLD_SCALE, mel / WORLD_SCALE);
                }
                if (hold && mel > 0 && *cur >= 0 && *cur <= mel + WORLD_SCALE) {     /* gem_melee 0.1.19: melee_hold = no walk into melee reach */
                    static volatile LONG holdTagLogged;
                    if (g_logChase && InterlockedIncrement(&holdTagLogged) <= 20)
                        logf_("melee unit %p: tagged %s - approach to melee reach (%.1f m) cancelled", (void *)e, g_tagHold, *cur / WORLD_SCALE);
                    *cur = -1.0f;
                }
                if (meleeUnit && mel > 0) {                                  /* gem_melee 0.1.39 adiag */
                    float dc = dist2d(p[0], p[1], tx, ty), dh = t_wide ? dc : tgt_dist(e, rec, tx, ty);
                    if (dh > mel) { dgWant = 1; dgPrio = prio; dgMel = mel; dgRng = rng; dgDc = dh; }
                    if (dh > mel) {                                                                                     /* 0.1.40; 0.1.41-g5: reasons, max distance from the ini */
                        int why = pc_eligible(brain, e, prio, meleeUnit);
                        if (why == PC_OK && g_pcMax > 0.0f && dh > g_pcMax) why = PC_FAR;
                        if (why == PC_OK && atRing) why = PC_RING;
                        if (why == PC_OK) { pcWant = 1; pcX = tx; pcY = ty; dgMel = mel; dgDc = dh; }
                        else pc_diag(brain, e, why, prio, dh, mel, "charge");
                        pcWhy = why;
                    }
                    else pcWhy = pc_eligible(brain, e, prio, meleeUnit);                                               /* 0.1.59-g2: in reach = fighting; still hunting */
                } else if (!meleeUnit && g_pApproach && rng > 0.0f) {       /* 0.1.59-g2 player approach: a ranged-stance unit walks to weapon range */
                    float dc = dist2d(p[0], p[1], tx, ty), dh = t_wide ? dc : tgt_dist(e, rec, tx, ty), goal = rng * g_pApFactor;
                    if (goal < 2.0f * WORLD_SCALE) goal = 2.0f * WORLD_SCALE;
                    int why = pa_eligible(brain, e, prio, meleeUnit, rng);
                    if (why == PC_OK && g_pcMax > 0.0f && dh > g_pcMax) why = PC_FAR;
                    if (dh > rng) {
                        if (why == PC_OK) { pcWant = 2; pcX = tx; pcY = ty; dgMel = goal; dgDc = dh; }
                        else pc_diag(brain, e, why, prio, dh, goal, "approach");
                    }
                    pcWhy = why;
                }
                if (g_folOrig && g_pNoFollow && (pcWhy == PC_OK || pcWhy == PC_FAR || pcWhy == PC_RING || pcWhy == PC_AI_ORDER)) {   /* 0.1.59-g2: hunting (the squad follow leaves it alone) */
                    int hunt = pcWhy != PC_AI_ORDER;
                    uint32_t now = *g_simTime;
                    EnterCriticalSection(&g_cs);
                    if (!hunt) { int j = ch_find(*(void **)(brain + o_aiOrder)); hunt = j >= 0 && g_ch[j].pc; }   /* the running AI order is our own charge / approach */
                    if (hunt) hunt_mark(e, now);
                    LeaveCriticalSection(&g_cs);
                } else if (g_folOrig && pcWhy != PC_OFF && pcWhy != PC_AI) { EnterCriticalSection(&g_cs); hunt_drop(e); LeaveCriticalSection(&g_cs); }   /* a player order, hold, direct control, ...: the squad follow is back at once (no target at all: the stamp lapses after 1.5 s) */
                if (prio != 1 && mel > 0 && *cur < 0) {
                    float d = t_wide ? dist2d(p[0], p[1], tx, ty) : tgt_dist(e, rec, tx, ty), back = receding(p[0], p[1], tx, ty, vx, vy);   /* gem_melee 0.1.10; 0.1.27: the centre with the hull ring */
                    int atHull = t_wide ? atRing : (d <= mel && d < dist2d(p[0], p[1], tx, ty) && !away);   /* gem_melee 0.1.21: in reach of a part of a wide target that is not getting away: the hold at the hull
                                                                                                      stands (the 90 % rule gave a new approach every tick between 0.9 and 1.0 x reach and pushed the unit into the hull) */
                    int always = g_chaseAlways && meleeUnit && (t_wide || d > mel * 0.9f) && !atHull;   /* 0.1.27: off the ring = chase */
                    int retreat = g_pursue && d > mel * g_contact && away;
                    if (always || retreat) {
                        *cur = mel;
                        if (g_logChase && InterlockedIncrement(&g_pursueLogged) <= 20)
                            logf_("melee unit %p: target %.1f m (%s %.1f m/s) inside weapon range - chasing", (void *)e, d / WORLD_SCALE,
                                  back >= 0 ? "moving away at" : "closing at", (back >= 0 ? back : -back) / WORLD_SCALE);
                    }
                }
            }
        }
    }

    if (dgWant) { dgAp = *(float *)(brain + o_approach); dgOrd = *(void **)(brain + o_aiOrder); }   /* gem_melee 0.1.39 adiag */
    t_apOrder = NULL;
    uint64_t r = g_vsTickOrig(s, a, b, c);
    int pcDone = pcWant && !t_apOrder && player_charge(brain, e, pcX, pcY, dgMel, dgDc, pcWant);     /* gem_melee 0.1.40 player charge; 0.1.59-g2: 2 = ranged approach */
    if (!pcDone) t_pcKind = 0;
    void *o = t_apOrder; t_apOrder = NULL;
    if (dgWant) adiag_log(brain, e, o, dgAp, dgOrd, dgPrio, dgMel, dgRng, dgDc, pcDone);            /* gem_melee 0.1.39 adiag */
    if (!o || !brain || *(void **)(brain + o_aiOrder) != o) return r;  /* no approach, or not (any more) the AI order */
    if (!t_chase) { if (!t_air) log_no_melee(e); return r; }
    if (!(t_apR > 0.0f) || t_apR > 2000.0f * WORLD_SCALE) return r;
    float *p = (float *)(e + ENT_POS);
    float self = dist2d(p[0], p[1], t_apX, t_apY);
    EnterCriticalSection(&g_cs);
    int i = ch_find(o);
    if (i < 0) {
        i = 0;
        while (i < MAX_CHASE && g_ch[i].used) i++;
        if (i < MAX_CHASE) { if (i >= g_chHigh) g_chHigh = i + 1; InterlockedIncrement(&g_chLive); }
    }
    if (i >= 0 && i < MAX_CHASE) {
        Chase ch = { o, e, brain, t_apX, t_apY, t_apR, t_pcKind == 2 ? t_pcGoal / 0.9f : t_mel > 0 ? t_mel : t_apR,   /* 0.1.59-g2: a ranged approach is "in reach" at its stand-off */
                     *g_simTime + (self < g_closeRange ? g_repathMsClose : g_repathMs), 1, 0, 0, (uint8_t)t_wide, (uint8_t)t_pcKind, *g_simTime };
        g_ch[i] = ch;
    }
    LeaveCriticalSection(&g_cs);
    /* chase at the chosen pace (the vanilla vehicle AI moves at whatever mode the chassis has) */
    if (o_modeSlot && g_chaseMode >= 0) {
        uint8_t *chs = *(uint8_t **)(e + o_chassis);
        if (chs && *(void ***)chs) {
            typedef void (*SetModeFn)(void *chassis, int mode, int flag);
            ((SetModeFn)(*(void ***)chs)[o_modeSlot / 8])(chs, g_chaseMode, 0);
        }
    }
    CORE_NOTE_FRONT(e, *(void **)o, "chase approach", *g_simTime);     /* gem_melee: R4 front-order change (the approach order's vtable), R5 trace */
    CORE_TRACE(CORE_MOD_CHASE, e, "approach registered: %.1f m away, goal radius %.1f m", self / WORLD_SCALE, t_apR / WORLD_SCALE);
    if (g_logChase && InterlockedIncrement(&g_regLogged) <= 20)
        logf_("melee unit %p approaches (%.1f m away, goal radius %.1f m) - following the target", (void *)e, self / WORLD_SCALE, t_apR / WORLD_SCALE);
    t_pcKind = 0;
    return r;
}

static uint64_t mt_update(void *o, uint64_t phase, uint64_t a, uint64_t b)
{
    if (!g_chLive) return g_mtUpdateOrig(o, phase, a, b);
    mission_check();                                                    /* 0.5.2: a mission without vehicles never runs vs_tick */
    if (!g_chLive) return g_mtUpdateOrig(o, phase, a, b);
    EnterCriticalSection(&g_cs);
    int i = ch_find(o);
    if (i < 0) { LeaveCriticalSection(&g_cs); return g_mtUpdateOrig(o, phase, a, b); }
    if ((uint32_t)phase == 0) {                                           /* start (a reused pointer that started before is stale) */
        if (g_ch[i].started) ch_remove(i); else g_ch[i].started = 1;
        LeaveCriticalSection(&g_cs);
        return g_mtUpdateOrig(o, phase, a, b);
    }
    if ((uint32_t)phase != 1) {                                           /* stop */
        int smooth = g_ch[i].repath && g_smooth && g_finishSub;
        /* the move reached its goal but the target is backing off: the next approach follows at once, so don't brake */
        if (!smooth && g_smooth && g_finishSub && g_okClose && *(int32_t *)(g_ch[i].brain + o_vMode) == 1) {
            uint8_t **rb = *(uint8_t ***)(g_ch[i].brain + o_vRecBeg), **re = *(uint8_t ***)(g_ch[i].brain + o_vRecEnd);
            if (rb && rb < re && *rb) {
                float vx, vy, *p = (float *)(g_ch[i].ent + ENT_POS);
                track(g_ch[i].ent, *rb, &vx, &vy);
                smooth = g_pursue && gets_away(p[0], p[1], *(float *)(*rb + o_recX), *(float *)(*rb + o_recY), vx, vy);   /* gem_melee 0.1.34-g1 */
            }
        }
        Chase done = g_ch[i];                                             /* 0.1.59-g2: a player charge that ended by our re-plan may be given again at once */
        if (done.pc && done.repath) pc_allow_now(done.ent);
        ch_remove(i);
        LeaveCriticalSection(&g_cs);
        if (done.pc) pc_ended(&done, done.repath ? "re-plan (the goal moved)" : "the move ended (goal reached, in reach, or no path)", 1);
        if (smooth) { g_finishSub(o); return 1; }                         /* drop the path, keep the chassis rolling */
        return g_mtUpdateOrig(o, phase, a, b);
    }
    uint32_t now = *g_simTime;
    if ((int32_t)(now - g_ch[i].next) < 0) { LeaveCriticalSection(&g_cs); return g_mtUpdateOrig(o, phase, a, b); }
    Chase ch = g_ch[i];
    uint8_t *brain = ch.brain, *rec = NULL;
    if (*(int32_t *)(brain + o_vMode) == 1) {
        uint8_t **rb = *(uint8_t ***)(brain + o_vRecBeg), **re = *(uint8_t ***)(brain + o_vRecEnd);
        if (rb && rb < re) rec = *rb;
    }
    float vx = 0, vy = 0, own = 0, kept = 0;
    if (rec && g_okClose) { track(ch.ent, rec, &vx, &vy); track_own(ch.ent, &own, &kept); }   /* gem_melee 0.1.34-g1 */
    float *pos = (float *)(ch.ent + ENT_POS);
    float tx = rec ? *(float *)(rec + o_recX) : 0, ty = rec ? *(float *)(rec + o_recY) : 0;
    float self = rec ? hull_cached(ch.ent, rec, dist2d(pos[0], pos[1], tx, ty)) : 0;   /* gem_melee 0.1.10: a wide target's hull, not its centre; 0.1.22: as the brain's tick measured it, the record's entity is not read here */
    g_ch[i].next = now + (self < g_closeRange ? g_repathMsClose : g_repathMs);
    LeaveCriticalSection(&g_cs);
    if (!rec) return g_mtUpdateOrig(o, phase, a, b);

    float px, py; lead_point(pos[0], pos[1], own, kept, tx, ty, vx, vy, &px, &py);
    float moved = dist2d(px, py, ch.cx, ch.cy), back = receding(pos[0], pos[1], tx, ty, vx, vy);
    /* in reach and the target is not getting away: stop and fight */
    if ((ch.wide ? dist2d(pos[0], pos[1], tx, ty) <= ch.r + g_ringSlack : self <= ch.reach * 0.9f) && !gets_away(pos[0], pos[1], tx, ty, vx, vy)) {   /* 0.1.27: a ring approach stops on the ring; 0.1.34-g1: nor moving past */
        if (g_logChase && InterlockedIncrement(&g_stopLogged) <= 20)
            logf_("melee unit %p: target in reach (%.1f m) - stopping", (void *)ch.ent, self / WORLD_SCALE);
        return 1;
    }
    /* the goal moved: re-plan. The threshold shrinks near the target (fraction of the distance, min..max) */
    float thr = self * g_repathFrac;
    if (thr < g_repathMin) thr = g_repathMin; if (thr > g_repathMax) thr = g_repathMax;
    if (moved > thr) {
        EnterCriticalSection(&g_cs);
        int j = ch_find(o); if (j >= 0) g_ch[j].repath = 1;
        LeaveCriticalSection(&g_cs);
        if (g_logChase && InterlockedIncrement(&g_repLogged) <= 30)
            logf_("melee unit %p: target goal moved %.1f m - new path (%.1f m away, %s %.1f m/s)", (void *)ch.ent, moved / WORLD_SCALE,
                  self / WORLD_SCALE, back >= 0 ? "moving away at" : "closing at", (back >= 0 ? back : -back) / WORLD_SCALE);
        return 1;
    }
    return g_mtUpdateOrig(o, phase, a, b);
}

/* an approach order can be deleted without ever running its stop step (replaced before it started): forget it here,
   so a later order allocated at the same address is never mistaken for it */
static void *mt_dtor(void *o, uint64_t flags)
{
    if (g_chLive) {
        Chase done; memset(&done, 0, sizeof done);
        EnterCriticalSection(&g_cs);
        int i = ch_find(o); if (i >= 0) { done = g_ch[i]; ch_remove(i); }
        LeaveCriticalSection(&g_cs);
        if (done.pc) pc_ended(&done, done.started ? "deleted while running (replaced by another order)" : "deleted before it started (replaced by another order)", 0);   /* 0.1.59-g2 */
    }
    return g_mtDtorOrig(o, flags);
}

/* ---- hold ranged fire while the target is inside melee reach ---- */
static _Thread_local uint8_t *t_evalBrain;
static EvalFn g_evalOrig;
static SetTargetFn g_setTargetOrig;
static volatile LONG g_holdLogged;

static uint64_t eval_wrap(void *brain, uint64_t a, uint64_t b, uint64_t c)
{
    uint8_t *prev = t_evalBrain;
    t_evalBrain = (uint8_t *)brain;
    uint64_t r = g_evalOrig(brain, a, b, c);
    t_evalBrain = prev;
    return r;
}

static uint64_t st_wrap(void *w, void *desc, uint64_t a, uint64_t mode, uint64_t b)
{
    uint8_t *brain = t_evalBrain;
    {   /* gem_melee 0.1.13 (log only): what the target evaluation hands each weapon of a unit in melee reach of its target */
        static volatile LONG evLogged;
        uint8_t *de = (brain && w && desc && g_logChase && evLogged < 40) ? *(uint8_t **)(brain + o_vBrainEntity) : NULL;
        if (de && de == *(uint8_t **)((uint8_t *)w + o_weapOwner) && !(de[ENT_FLAGS] & 4) && (de[ENT_FLAGS] & 2) && *(int32_t *)(brain + o_vMode) == 1) {
            uint8_t **db = *(uint8_t ***)(brain + o_vRecBeg), **dn = *(uint8_t ***)(brain + o_vRecEnd);
            float drng, dmel = (db && db < dn && *db) ? unit_reach(de, &drng) : 0;
            if (dmel > 0) {
                float *dt = (float *)(*db + o_recX), dh = tgt_dist(de, *db, dt[0], dt[1]);
                if (dh <= dmel * 1.2f && InterlockedIncrement(&evLogged) <= 40)
                    logf_("eval: unit %p weapon %p (%s, range %.1f m) is handed target type %d, mode %llu | nearest part %.1f m, reach %.1f m, priority %d, target %s",
                          (void *)de, w, weapon_is_melee((uint8_t *)w) ? "melee" : "ranged", g_weaponRange ? g_weaponRange(w) / WORLD_SCALE : -1.0f,
                          *(int32_t *)((uint8_t *)desc + 8), (unsigned long long)mode, dh / WORLD_SCALE, dmel / WORLD_SCALE,
                          g_okPriority ? unit_priority(de) : 0, tgt_wide(*db) ? "vehicle-class" : "human");
            }
        }
    }
    /* gem_melee 0.1.15 (Alex: the claw works against the Baneblade under direct control; "cant we just let the ai shoot multiple
       weapons"): the evaluation hands the target to the one weapon its selection chose. When that is a ranged weapon and the target
       is a vehicle-class entity with a part inside a melee weapon's range, that melee weapon is handed the same target here, in the
       same call (the desc is the evaluation's own, alive now). The chosen weapon is not touched by this. */
    if (brain && w && desc && *(int32_t *)((uint8_t *)desc + 8) != 0 && g_weaponRange && o_weaponry && o_weapOwner && !weapon_is_melee((uint8_t *)w)) {
        static volatile LONG alsoLogged, st_also;
        uint8_t *me = *(uint8_t **)(brain + o_vBrainEntity);
        if (me && me == *(uint8_t **)((uint8_t *)w + o_weapOwner) && !(me[ENT_FLAGS] & 4) && (me[ENT_FLAGS] & 2) && *(int32_t *)(brain + o_vMode) == 1) {
            uint8_t **mb = *(uint8_t ***)(brain + o_vRecBeg), **mn = *(uint8_t ***)(brain + o_vRecEnd);
            uint8_t *wy = *(uint8_t **)(me + o_weaponry);
            if (mb && mb < mn && *mb && tgt_wide(*mb) && wy) {
                float *mt = (float *)(*mb + o_recX), mh = tgt_dist(me, *mb, mt[0], mt[1]);
                uint8_t **wb = *(uint8_t ***)(wy + o_wlistBeg), **we = *(uint8_t ***)(wy + o_wlistEnd);
                for (; wb && wb < we && we - wb <= 64; wb++) {
                    uint8_t *w2 = *wb;
                    if (!w2 || w2 == (uint8_t *)w || !weapon_is_melee(w2) || *(uint8_t **)(w2 + o_weapOwner) != me) continue;
                    float r2 = g_weaponRange(w2);
                    if (!(r2 > 0.0f) || mh > r2) continue;
                    g_setTargetOrig(w2, desc, a, mode, b);
                    InterlockedIncrement(&st_also);
                    if (g_logChase && InterlockedIncrement(&alsoLogged) <= 20)
                        logf_("melee unit %p: melee weapon %p is handed the target too (nearest part %.1f m, range %.1f m; the evaluation chose weapon %p, mode %llu)",
                              (void *)me, (void *)w2, mh / WORLD_SCALE, r2 / WORLD_SCALE, w, (unsigned long long)mode);
                }
            }
        }
    }
    if (brain && w && desc && *(int32_t *)((uint8_t *)desc + 8) != 0 && !weapon_is_melee((uint8_t *)w)) {
        uint8_t *e = *(uint8_t **)(brain + o_vBrainEntity);
        if (e && e == *(uint8_t **)((uint8_t *)w + o_weapOwner) && !(e[ENT_FLAGS] & 4) && (e[ENT_FLAGS] & 2) &&
            *(int32_t *)(brain + o_vMode) == 1) {
            uint8_t **rb = *(uint8_t ***)(brain + o_vRecBeg), **re = *(uint8_t ***)(brain + o_vRecEnd);
            float rng, mel = (rb && rb < re && *rb) ? unit_reach(e, &rng) : 0;
            /* not ranged priority (tag, else prop). gem_melee 0.1.13 (Alex: the dreadnoughts "still stand in front not meleeing"; log: the
               heavy flamer took the target at 40 m and the engine never looked at the fist again): a ranged-priority unit holds its
               ranged weapons too when the target in melee reach is a vehicle-class entity, so the engine falls through to the melee
               weapon. Against infantry it keeps shooting, as before. */
            if (mel > 0 && (!(g_okPriority && unit_priority(e) == 1) || tgt_wide(*rb)) && !tgt_air(*rb)) {   /* 0.1.23: never for an aircraft */
                float *p = (float *)(e + ENT_POS), *t = (float *)(*rb + o_recX);
                if ((void)p, tgt_dist(e, *rb, t[0], t[1]) <= mel * g_holdFactor) {       /* gem_melee 0.1.10 */
                    if (g_logChase && InterlockedIncrement(&g_holdLogged) <= 10)
                        logf_("melee unit %p: target in melee reach - ranged weapon holds fire", (void *)e);
                    CORE_NOTE_VERDICT(CORE_MOD_CHASE, e, NULL, CORE_CHASE_HOLD, *g_simTime);   /* gem_melee: R4 note, R5 trace, R3 cease-fire through the core (same call) */
                    CORE_TRACE(CORE_MOD_CHASE, e, "hold: target in melee reach, ranged weapon %p cleared", w);
                    { uint64_t r = 0; core_ceasefire(CORE_MOD_CHASE, w, (void *)g_clearTarget, &r); return r; }
                }
            }
        }
    }
    return g_setTargetOrig(w, desc, a, mode, b);
}

/* ---- gem_melee 0.1.49 (Alex, Dec 22 2026): infantry at a hull ----
   The hooks below left every human out, so a marine's 3.3 m blade was measured to the vehicle's CENTRE: at a Leman Russ' nose or a
   Knight's feet he is never in range (vehicle test: 79 from a Leman Russ' centre for 55 s, 96-107 from a Knight's, no swing). A human
   whose own origin is within infantry_hull_reach_m of the outline of a vehicle-class target's nearest low part now has a melee weapon
   in range of it: weapon selection, range against the target, the shot's range test. Aircraft and parts over 2 m above his feet (a
   gun barrel) do not count. Simulation state only, the same on every machine. */
static float g_infHull = 1.25f * WORLD_SCALE;                        /* [meleechase] infantry_hull_reach_m; 0 = off */
static volatile LONG st_infSel, st_infRwt, st_infSpt, g_infLogged;
/* 0.1.49 (Alex, Dec 22 2026: the hammers "couldnt attack knight"): a Knight's no-walk circle has radius 90, its legs end at about 60,
   so a man stops at 97-111 from its centre, 35-74 from any low part. Against a target with the def prop infantry_wide_prop the reach is
   the distance to its centre. The circle is 80 since Dec 22 2026 (Alex), so he stands at 87+: from 95 a hammer's
   contactor meets a leg from every side, a chainsword's from 23 of 24 directions, a knife's from 22. */
static char  g_wideProp[64] = "mech_knight";                         /* [meleechase] infantry_wide_prop; empty = off */
static float g_wideReach = 4.75f * WORLD_SCALE;                      /* [meleechase] infantry_wide_reach_m; 0 = off */
static float wide_reach(const uint8_t *t)
{
    return g_infHull > 0.0f && g_wideReach > 0.0f && g_wideProp[0] && core_def_has_prop && t && core_def_has_prop(t, g_wideProp) ? g_wideReach : 0.0f;
}
/* the distance of human e to the hull of t when he stands at it, else -1 */
static float inf_hull(uint8_t *e, uint8_t *t)
{
    if (!(g_infHull > 0.0f) || !core_hull_near || !ent_plausible(t) || t == e || (t[ENT_FLAGS] & 4) || !(t[ENT_FLAGS] & 2)) return -1.0f;
    float *p = (float *)(e + ENT_POS), *q = (float *)(t + ENT_POS), pt[3];
    if (!(dist2d(p[0], p[1], q[0], q[1]) <= g_reachFar) || ent_air(t)) return -1.0f;
    float h = core_hull_near(p, e, t, pt);
    if (h >= 0.0f && h <= g_infHull && pt[2] - p[2] <= 2.0f * WORLD_SCALE) return h;
    float w = wide_reach(t), dz = p[2] - q[2];                         /* 0.1.49 */
    return w > 0.0f && dist2d(p[0], p[1], q[0], q[1]) <= w && dz < 3.0f * WORLD_SCALE && dz > -3.0f * WORLD_SCALE ? (h >= 0.0f ? h : 0.0f) : -1.0f;
}
static void inf_hull_log(const char *what, uint8_t *e, uint8_t *w, uint8_t *t, float h)
{
    static LONG seen; static DWORD tick;
    float *p = (float *)(e + ENT_POS), *q = (float *)(t + ENT_POS);
    if (!g_logChase) return;
    if (g_infLogged < 40 && InterlockedIncrement(&g_infLogged) <= 40)
        logf_("infantry %p: weapon %p at the hull of %p (%.1f m from it, centre %.1f m): %s", (void *)e, (void *)w, (void *)t, h / WORLD_SCALE, dist2d(p[0], p[1], q[0], q[1]) / WORLD_SCALE, what);
    DWORD now = GetTickCount(); LONG sum = st_infSel + st_infRwt + st_infSpt;
    if (now - tick < 10000 || sum == seen) return;
    tick = now; seen = sum;
    logf_("infantry at a hull: kept in the weapon selection %ld, in range of the target %ld, shot range test answered %ld (0.1.49)", (long)st_infSel, (long)st_infRwt, (long)st_infSpt);
}

/* ---- gem_melee 0.1.14: a melee weapon in reach of a wide target's hull is selected and counts as in range ----
   Alex on 0.1.13 (three dreadnoughts at a Baneblade's hull, the evaluation hands the target to the heavy flamer only): the
   engine's weapon selection drops a weapon whose reach test against the target's CENTRE answers 6 (out of range) before
   ammo.set is asked, and the target evaluation compares the selected weapon's range with the distance to the centre again.
   A hull keeps a 6 m fist away from a Baneblade's centre for good. Both answers are changed only for a melee weapon of a
   vehicle-brain unit against a vehicle-class target that has a part inside the weapon's range (core_hull_point). */
typedef uint64_t (*SelCheckFn)(void *firer, void *aim, void *out, uint64_t flag);
static SelCheckFn g_selOrig;
static WeaponRangeFn g_evrOrig;
static uint8_t *g_selSite, *g_selFn, *g_evrSite;
static volatile LONG g_selLogged, g_evrLogged, st_selKeep, st_evrIn;

static uint64_t sel_wrap(void *firer, void *aim, void *out, uint64_t flag)
{
    uint64_t r = g_selOrig(firer, aim, out, flag);
    if ((uint32_t)r != 6 || !firer || !aim || !core_hull_point || !g_weaponRange || !o_weapOwner) return r;
    uint8_t *w = *(uint8_t **)((uint8_t *)firer + 0x10);
    if (!w || !weapon_is_melee(w)) return r;
    uint8_t *e = *(uint8_t **)(w + o_weapOwner), *t = *(uint8_t **)((uint8_t *)aim + 0x18);
    if (e && (e[ENT_FLAGS] & 6) == 6) {                                  /* 0.1.49 */
        float ih = inf_hull(e, t);
        if (ih < 0.0f) return r;
        InterlockedIncrement(&st_infSel); inf_hull_log("kept in the weapon selection", e, w, t, ih);
        return 3;
    }
    if (!e || !ent_plausible(t) || t == e || (e[ENT_FLAGS] & 4) || !(e[ENT_FLAGS] & 2) || (t[ENT_FLAGS] & 4) || !(t[ENT_FLAGS] & 2)) return r;   /* 0.1.22: ent_plausible */
    float pt[3], rng = g_weaponRange(w), h = melee_reach_d(e, w, t, pt, rng);   /* 0.1.27: or on its hull ring */
    if (h < 0.0f || !(rng > 0.0f) || h > rng) return r;
    InterlockedIncrement(&st_selKeep);
    if (g_logChase && InterlockedIncrement(&g_selLogged) <= 20)
        logf_("melee unit %p: weapon %p is out of range of the target's centre but a part is %.1f m away (range %.1f m) - kept in the weapon selection",
              (void *)e, (void *)w, h / WORLD_SCALE, rng / WORLD_SCALE);
    return 3;
}

static float evr_wrap(void *weapon)
{
    float r = g_evrOrig(weapon);
    uint8_t *brain = t_evalBrain, *w = (uint8_t *)weapon;
    if (!brain || !w || !core_hull_point || !(r > 0.0f) || !o_weapOwner || !weapon_is_melee(w)) return r;
    uint8_t *e = *(uint8_t **)(brain + o_vBrainEntity);
    if (!e || e != *(uint8_t **)(w + o_weapOwner) || (e[ENT_FLAGS] & 4) || !(e[ENT_FLAGS] & 2) || *(int32_t *)(brain + o_vMode) != 1) return r;
    uint8_t **rb = *(uint8_t ***)(brain + o_vRecBeg), **re = *(uint8_t ***)(brain + o_vRecEnd);
    if (!rb || rb >= re || !*rb || !tgt_wide(*rb)) return r;
    float *p = (float *)(e + ENT_POS), *t = (float *)(*rb + o_recX);
    float dx = p[0] - t[0], dy = p[1] - t[1], dz = p[2] - t[2], dc = __builtin_sqrtf(dx * dx + dy * dy + dz * dz);
    float dh = tgt_dist(e, *rb, t[0], t[1]);
    if (!(dh <= r) && ring_at(e, *(void **)(*rb + o_recEnt), dist2d(p[0], p[1], t[0], t[1]))) dh = r;   /* 0.1.27: on its hull ring */
    if (!(dh <= r) || dc < r) return r;                               /* no part in reach, or the centre is in range anyway */
    InterlockedIncrement(&st_evrIn);
    if (g_logChase && InterlockedIncrement(&g_evrLogged) <= 20)
        logf_("melee unit %p: weapon %p counts as in range in the target evaluation (nearest part %.1f m, centre %.1f m, range %.1f m)",
              (void *)e, (void *)w, dh / WORLD_SCALE, dc / WORLD_SCALE, r / WORLD_SCALE);
    return dc + WORLD_SCALE;
}

/* gem_melee 0.1.16 (Alex on 0.1.15: "they still stand there", "an attack order against LR it works"): the fist had its target and
   an accepted aim and still did not fire. The engine's range(weapon, target) = target->vt[0x80]() + weaponRange(weapon) is compared
   by the weapon's fire task and by the attack task with the distance to the target's CENTRE (the aim's entity position, whatever
   part the aim names): fine against a Leman Russ, never against a Baneblade. Every call site of that function goes through here:
   for a melee weapon of a vehicle-brain unit against a vehicle-class target with a part inside the weapon's range the answer is at
   least the centre distance + 1 m. */
typedef float (*RangeWTFn)(void *weapon, void *target);
static RangeWTFn g_rwtOrig;
static uint8_t *g_rwtFn;
static volatile LONG g_rwtLogged, st_rwt;
static float rwt_wrap(void *weapon, void *target)
{
    float r = g_rwtOrig(weapon, target);
    uint8_t *w = (uint8_t *)weapon, *t = (uint8_t *)target;
    if (!w || !ent_plausible(t) || !core_hull_point || !g_weaponRange || !o_weapOwner || !weapon_is_melee(w)) return r;   /* 0.1.22: ent_plausible */
    uint8_t *e = *(uint8_t **)(w + o_weapOwner);
    if (e && (e[ENT_FLAGS] & 6) == 6) {                                  /* 0.1.49 */
        float *ip = (float *)(e + ENT_POS), *iq = (float *)(t + ENT_POS);
        float ix = ip[0] - iq[0], iy = ip[1] - iq[1], iz = ip[2] - iq[2], ic = __builtin_sqrtf(ix * ix + iy * iy + iz * iz);
        if (ic + WORLD_SCALE <= r) return r;                             /* the centre is in range anyway */
        float ih = inf_hull(e, t);
        if (ih < 0.0f) return r;
        InterlockedIncrement(&st_infRwt); inf_hull_log("in range of the target", e, w, t, ih);
        return ic + WORLD_SCALE;
    }
    if (!e || t == e || (e[ENT_FLAGS] & 4) || !(e[ENT_FLAGS] & 2) || (t[ENT_FLAGS] & 4) || !(t[ENT_FLAGS] & 2)) return r;
    float *p = (float *)(e + ENT_POS), *q = (float *)(t + ENT_POS);
    float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2], dc = __builtin_sqrtf(dx * dx + dy * dy + dz * dz);
    if (dc + WORLD_SCALE <= r) return r;                               /* the centre is in range anyway */
    float pt[3], wr = g_weaponRange(w), h = melee_reach_d(e, w, t, pt, wr);     /* 0.1.27: or on its hull ring */
    if (h < 0.0f || !(wr > 0.0f) || h > wr) return r;
    InterlockedIncrement(&st_rwt);
    if (g_logChase && InterlockedIncrement(&g_rwtLogged) <= 20)
        logf_("melee unit %p: weapon %p range against its target %.1f -> %.1f m (nearest part %.1f m, centre %.1f m, weapon range %.1f m)",
              (void *)e, (void *)w, r / WORLD_SCALE, (dc + WORLD_SCALE) / WORLD_SCALE, h / WORLD_SCALE, dc / WORLD_SCALE, wr / WORLD_SCALE);
    return dc + WORLD_SCALE;
}
static void install_rwt(void)
{
    /* ... call qword [rax+0x80] ; movaps xmm6,xmm0 ; jmp +3 ; xorps xmm6,xmm6 ; mov rcx,rbx ; call weaponRange ; addss xmm0,xmm6 */
    static const uint8_t pat[] = { 0xFF, 0x90, 0x80, 0x00, 0x00, 0x00, 0x0F, 0x28, 0xF0, 0xEB, 0x03, 0x0F, 0x57, 0xF6, 0x48, 0x8B, 0xCB, 0xE8 };
    int m = 0, sites = 0, ok = 0;
    if (g_weaponRange)
        for (uint8_t *p = g_text.p; p + sizeof pat + 8 < g_text.p + g_text.n; p++)
            if (!memcmp(p, pat, sizeof pat) && rel32_target(p + 17, 5) == (uint8_t *)g_weaponRange && p[22] == 0xF3 && p[23] == 0x0F && p[24] == 0x58 && p[25] == 0xC6) {
                uint32_t rva = func_of(p);
                if (rva) { g_rwtFn = g_base + rva; m++; }
            }
    if (m == 1) {
        for (uint8_t *p = g_text.p; p + 5 < g_text.p + g_text.n; p++)
            if (p[0] == 0xE8 && rel32_target(p, 5) == g_rwtFn && func_of(p)) {
                sites++;
                ok += redirect_call(p, (void *)rwt_wrap, (void **)&g_rwtOrig, "melee range against a target", g_rwtFn);
            }
    }
    logf_("hull melee                     range against a target %s (range(weapon, target) exe+0x%llX, %d of %d call sites): a melee weapon with a part of a wide target in reach is in range of it",
          ok && ok == sites ? "ON" : ok ? "PARTLY ON" : m == 1 ? "OFF (no call site redirected)" : "OFF (function not recognised)", EXE_OFF(g_rwtFn), ok, sites);
}

/* gem_melee 0.1.17 (Alex on 0.1.16: same problem at the Baneblade, a Macharius is not hit either, a Leman Russ is; "why cant you make
   them just fire the melee weapon against the hulls? they are clearly in range and can aim"). The 0.1.16 range rule never fired:
   range was not the gate. The weaponry quant fires a weapon only when (1) its aimer's status (vtable +0x48) is 3 or 4 - the aim
   bones reach the picked part inside their limits, error under the weapon's aimingTolerance - and (2) the aimer's fire line check
   (vtable +0x18, a trace along the barrel) is clear. At a big hull the picked part is beside / above the fist and the fist is inside
   the target's volumes. For a melee weapon of a vehicle-brain unit whose entity target has a part inside the weapon's range, both
   are answered here: status 3 when the engine's own readiness gate says the weapon is ready, fire line clear. */
#define AIM_WEAPON   0x10        /* aimer -> its weapon (mov rbx / rcx,[rcx+0x10] at the top of the status function, all three exes) */
#define W_AIMER      0xA8        /* weapon -> its aimer; checked on every call */
#define DESC_TYPE    0x08        /* aim desc: 1 = an entity */
#define DESC_ENTITY  0x18
typedef int (*AimStatFn)(void *aimer);
typedef uint8_t (*AimBlkFn)(void *aimer);
typedef int (*AimGateFn)(void *aimer, uint8_t reset);
static AimStatFn g_astOrig;
static AimBlkFn g_blkOrig;
static AimGateFn g_astGate;
static uint8_t *g_astFn, *g_blkFn;
static uint32_t o_wAimDesc, o_wFireMode;
static void *g_hmAimer; static uint8_t *g_hmE, *g_hmW;       /* status call -> fire line call of the same weapon, same quant */
static volatile LONG st_astForced, st_astNotReady, st_astAimed, st_blkCleared, g_astLogged, g_astNrLogged, g_blkLogged;
static volatile LONG st_sptForced;                                  /* gem_melee 0.1.18 */
static int g_hullMelee = 1;                                         /* gem_melee 0.1.21: [meleechase] hull_melee, 0 = none of the 0.1.14-0.1.19 hooks is installed */
static float g_hmMinFace = -2.0f;                                   /* gem_melee 0.1.21: [meleechase] hull_melee_min_facing: the aim status is not answered when the nearest part lies further off the unit's heading (cosine; -2 = no test) */
static volatile LONG st_astBehind, st_astFaceKept, g_astFaceLogged;
static volatile LONG st_astInf, st_astInfFace, g_astInfLogged, g_astInfFaceLogged;   /* gem_melee 0.1.34-g1: infantry targets (swing_infantry) */
static volatile LONG st_astNotFront, st_astNoHeading, g_astFrontLogged;              /* gem_melee 0.1.34-g2: hull_melee_front_deg */
static volatile LONG st_astTurnFirst, g_astTurnLogged;                               /* gem_melee 0.1.34-g4: hull_melee_turn_first_deg */
/* ---- gem_melee 0.1.34-g3: swing trace (log only - nothing the engine or this module decides is changed) -------------------
   Gustavo on g2, Dec 12 2026: "that melee bug is still here where fauna tries to melee with their backs facing their targets".
   His log of g2 (two sessions): every aim status this module forced began with the target in front (90 logged, facing 0.38
   to 1.00; 1838 not answered because it was not), the engine's own aim answered 4400 more - and no line says how a unit stood
   when its weapon really fired, what it did while the swing went on (his fauna hit by an animation event the mod plays on the
   weapon's fire: the hormagaunt's about 1.3 s after it, the carnifex's later still), nor how long a unit stood with a target
   at its back. What he sees cannot be read from that log. This block records it and nothing else:
   - a SWING is a shot of a melee weapon of a vehicle-brain unit, seen by the shot counter of its bullet shooter (find_shots;
     the engine's post-fire function counts every shot there). The counter is read, nothing is hooked: the fire step itself
     (eBulletShooter vt[11]) and the call after it belong to the weapon script dlls, whose finders read both. It is looked at
     in the weapon's own status call and in the unit's brain tick, so a shot is seen a frame or a tick after it was made: the
     unit's heading against its target, the weapon's aim bone, what had answered the aim status;
   - the same unit 0.5 / 1.0 / 1.5 s later, read in its own brain tick: its heading against the place the target stood at and
     against the target itself (while that stays this weapon's target), how far it turned and moved, whether it carries the
     tag the mod sets while its melee animation plays (swing_trace_anim_tag);
   - a WAIT: a target in reach that the front rule of g1 / g2 did not answer, from the first such status call to the swing
     that ends it or to the last one of them.
   Counters go to one summary line, single swings and waits to lines of their own, with a budget per mission. Everything is
   read from simulation state inside the engine's own calls; the tables hold floats, and pointers that are only compared. */
#define SWG_ENGINE  1                 /* what answered the aim status the shot went by: the engine itself (3 / 4) */
#define SWG_INF     2                 /* this module, for an infantry target (swing_infantry) */
#define SWG_HULL    3                 /* this module, for a part of a hull */
#define SWG_NOTES   1024
#define SWG_PROBE   4
#define SWG_MAX     128
#define SWG_STAGES  3
#define SWW_MAX     64
#define SWG_NOTE_MS 250               /* an aim status / a target sighting older than this (before the look that missed the shot) is not the shot's */
#define SWG_SAME_MS 150               /* the target is still this weapon's while its status calls saw it this lately */
#define SWG_LOST_MS 5000              /* a swing or a wait whose unit's brain did not tick for this long is closed as it stands */
#define SWW_GAP_MS  300               /* a wait ends when the weapon was not asked about that target for this long */
#define SWG_LOG_ANY 40                /* lines per mission: any swing */
#define SWG_LOG_BAD 80                /* ... and swings that began or went on with the target not in front */
#define SWW_LOG     60                /* ... and waits of a second or more */
static const uint16_t SWG_AT[SWG_STAGES] = { 500, 1000, 1500 };
/* what is known of one melee weapon (lossy: the least recently used of SWG_PROBE slots goes) */
typedef struct {
    uint8_t *w; void *tgt;
    uint32_t use, ms, look, tms, cnt;                               /* sim ms: last use / last aimed status / last look at the counter / last sighting of the target; the counter then */
    float tx, ty;                                                    /* the target's position at tms */
    uint8_t src, st, haveCnt, human;
} SwNote;
typedef struct {
    uint8_t *w, *e; void *tgt;
    uint32_t t0, lms, late;                                          /* sim ms the swing was seen / of the target's last sighting; ms since the look before */
    float ux, uy, hx, hy, tx, ty, lx, ly;                            /* at the swing: unit position and heading, target position; the target's last position */
    float f0, a0, off, dist, range;                                  /* facing by the unit's heading / by the aim bone (9 = not readable), degrees between the two, distance, weapon range */
    uint8_t used, src, st, human, stage, haveH;
    float fs[SWG_STAGES], fn[SWG_STAGES], tu[SWG_STAGES], mv[SWG_STAGES];   /* per sample: facing the place / the target (9 = not its target any more), degrees turned (-1 = not readable), moved */
    uint16_t dt[SWG_STAGES]; uint8_t tag[SWG_STAGES];
} Swing;
typedef struct { uint8_t *w, *e; void *tgt; uint32_t t0, tl; float f0, fl, hx, hy, ux, uy, hx1, hy1, ux1, uy1; uint8_t used, human, st; } SwWait;
static SwNote g_swNote[SWG_NOTES];                                    /* all three tables: under g_cs */
static Swing g_sw[SWG_MAX];
static SwWait g_wt[SWW_MAX];
static volatile LONG g_swLive;                                       /* used slots of g_sw (fast path when 0) */
static volatile LONG g_swLogged, g_swBadLogged, g_wtLogged;          /* per mission (sw_reset) */
static volatile LONG st_swAll, st_swEng, st_swInf, st_swHull, st_swUnk, st_swNoTgt, st_swManual, st_swDropped, st_swLate;
static volatile LONG st_swFront, st_swSide, st_swBehind, st_swNoHead;
static volatile LONG st_swFollowed, st_swAwayPlace, st_swAwayTgt, st_swStill, st_swTurned;
static volatile LONG st_wtAll, st_wtSwing, st_wt1s, st_wt3s;
static char g_swingTag[64] = "melee_sync_anm_is_playing";   /* [meleechase] swing_trace_anim_tag (logged only; empty = not looked at) */
static void **g_vtShooter;                                           /* Weapon::eBulletShooter's vftable: only such a shooter is read */
static uint32_t o_wShooter, o_shotCount;                             /* weapon -> its shooter; shooter -> shots made (find_shots) */
static int g_okShots;                                                /* the shot counter was found: the trace runs */

/* degrees between two headings from their cosine. No C runtime math (the dll imports none): acos by Abramowitz-Stegun 4.4.45,
   under 0.01 degrees off. */
static float deg_of_cos(float c)
{
    if (!(c == c)) return 0.0f;
    if (c > 1.0f) c = 1.0f; else if (c < -1.0f) c = -1.0f;
    float x = c < 0.0f ? -c : c;
    float a = __builtin_sqrtf(1.0f - x) * (1.5707288f + x * (-0.2121144f + x * (0.0742610f - 0.0187293f * x)));
    if (c < 0.0f) a = 3.14159265f - a;
    return a * 57.29578f;
}
/* the unit's flat heading: the entity's X row, the one hull_front and hull_melee_min_facing read; 0 = not readable */
static int ent_heading(const uint8_t *e, float *hx, float *hy)
{
    const float *fw = (const float *)(e + ENT_POS - 0x24);
    float l = __builtin_sqrtf(fw[0] * fw[0] + fw[1] * fw[1]);
    if (!(l > 0.5f && l < 1.5f)) return 0;
    *hx = fw[0] / l; *hy = fw[1] / l;
    return 1;
}
/* cosine between a heading at (ux, uy) and the direction to (tx, ty); 9 = the point lies on the unit */
static float facing_to(float hx, float hy, float ux, float uy, float tx, float ty)
{
    float dx = tx - ux, dy = ty - uy, l = __builtin_sqrtf(dx * dx + dy * dy);
    return l > 1.0f ? (dx * hx + dy * hy) / l : 9.0f;
}
/* the flat heading of weapon w's aim bone: the X row of the bone's world matrix. The engine's position function (g_aimPos,
   find_aim_pos) returns the matrix's fourth row, [bone+0x120]; the matrix starts 9 doubles before it ([bone+0xD8], the block
   the bone's refresh fills, read in 1.069). A row that is not a unit vector means the layout is not that one: 0, not used. */
static int aim_heading(uint8_t *w, float *ax, float *ay)
{
    if (!g_aimPos || !w) return 0;
    uint8_t *a = *(uint8_t **)(w + W_AIMER);
    if ((uintptr_t)a < 0x10000 || ((uintptr_t)a & 7) || *(uint8_t **)(a + AIM_WEAPON) != w || !*(void **)(a + o_aimBone) || !in_rdata(*(void **)a)
        || (*(void ***)a)[AIM_POS_SLOT] != (void *)g_aimPos) return 0;
    const double *d = g_aimPos(a);
    if (!d) return 0;
    float x = (float)d[-9], y = (float)d[-8], z = (float)d[-7], l3 = x * x + y * y + z * z, l = __builtin_sqrtf(x * x + y * y);
    if (!(l3 > 0.81f && l3 < 1.21f) || !(l > 0.2f)) return 0;        /* also NaN; or the bone points straight up */
    *ax = x / l; *ay = y / l;
    return 1;
}
/* a new mission: caller holds g_cs (mission_check) */
static void sw_reset(void)
{
    memset(g_swNote, 0, sizeof g_swNote); memset(g_sw, 0, sizeof g_sw); memset(g_wt, 0, sizeof g_wt);
    InterlockedExchange(&g_swLive, 0);
    InterlockedExchange(&g_swLogged, 0); InterlockedExchange(&g_swBadLogged, 0); InterlockedExchange(&g_wtLogged, 0);
}
/* the note of weapon w: its own slot, else the least recently used of the SWG_PROBE it may take, emptied for it. Caller holds g_cs. */
static SwNote *sw_note(uint8_t *w, uint32_t now)
{
    uintptr_t v = (uintptr_t)w;
    uint32_t h = (uint32_t)((v >> 4) ^ (v >> 14));
    SwNote *old = NULL;
    for (int i = 0; i < SWG_PROBE; i++) {
        SwNote *n = &g_swNote[(h + (uint32_t)i) & (SWG_NOTES - 1)];
        if (n->w == w) { n->use = now; return n; }
        if (!old || !n->w || (old->w && (int32_t)(n->use - old->use) < 0)) old = n;
    }
    memset(old, 0, sizeof *old);
    old->w = w; old->use = now;
    return old;
}
/* ast_wrap: the aim status of melee weapon w is 3 / 4 for this call - the engine's own (SWG_ENGINE) or forced here */
static void sw_aimed(uint8_t *w, int src, int st)
{
    if (!g_okShots) return;
    uint32_t now = *g_simTime;
    EnterCriticalSection(&g_cs);
    SwNote *n = sw_note(w, now);
    n->ms = now ? now : 1; n->src = (uint8_t)src; n->st = (uint8_t)st;
    LeaveCriticalSection(&g_cs);
}
/* a wait is over: counted, and logged when it lasted a second or more. how: 1 = a swing ended it. Not under g_cs. */
static void wait_end(const SwWait *s, int how)
{
    uint32_t ms = s->tl - s->t0;
    InterlockedIncrement(&st_wtAll);
    if (how) InterlockedIncrement(&st_wtSwing);
    if (ms >= 1000) InterlockedIncrement(&st_wt1s);
    if (ms >= 3000) InterlockedIncrement(&st_wt3s);
    if (!g_logChase || ms < 1000 || g_wtLogged >= SWW_LOG || InterlockedIncrement(&g_wtLogged) > SWW_LOG) return;
    logf_("melee wait: unit %p weapon %p stood %u ms with its %s target %p in reach but not in front (facing %.2f at first, %.2f at last; the unit turned %.0f deg and moved %.1f m meanwhile; engine aim status %d) - %s",
          (void *)s->e, (void *)s->w, ms, s->human ? "infantry" : "hull", s->tgt, s->f0, s->fl,
          deg_of_cos(s->hx * s->hx1 + s->hy * s->hy1), dist2d(s->ux, s->uy, s->ux1, s->uy1) / WORLD_SCALE, (int)s->st,
          how ? "then it swung" : "no swing followed (the target left reach or changed, or the weapon was not ready)");
}
/* ast_wrap: target t is in reach of melee weapon w of unit e and the front rule left the engine's status st standing */
static void sw_wait(uint8_t *e, uint8_t *w, uint8_t *t, int human, int st)
{
    float hx, hy, *p = (float *)(e + ENT_POS), *q = (float *)(t + ENT_POS);
    if (!g_okShots || !ent_heading(e, &hx, &hy)) return;
    float f = facing_to(hx, hy, p[0], p[1], q[0], q[1]);
    uint32_t now = *g_simTime;
    SwWait done[2]; int nd = 0;
    EnterCriticalSection(&g_cs);
    SwWait *s = NULL, *fr = NULL, *old = NULL;
    for (int i = 0; i < SWW_MAX; i++) {
        SwWait *x = &g_wt[i];
        if (!x->used) { if (!fr) fr = x; continue; }
        if (x->w == w) { s = x; break; }
        if (!old && now - x->tl > SWG_LOST_MS) old = x;
    }
    if (s && (s->tgt != (void *)t || now - s->tl > SWW_GAP_MS)) { done[nd++] = *s; s->used = 0; fr = s; s = NULL; }   /* another target, or the old wait ran out */
    if (!s && !fr && old) { done[nd++] = *old; old->used = 0; fr = old; }                                        /* table full: a wait whose unit ticks no more goes */
    if (!s && fr) {
        memset(fr, 0, sizeof *fr);
        fr->used = 1; fr->w = w; fr->e = e; fr->tgt = t; fr->t0 = now; fr->f0 = f; fr->hx = hx; fr->hy = hy; fr->ux = p[0]; fr->uy = p[1];
        fr->human = (uint8_t)(human != 0); fr->st = (uint8_t)st;
        s = fr;
    }
    if (s) { s->tl = now; s->fl = f; s->hx1 = hx; s->hy1 = hy; s->ux1 = p[0]; s->uy1 = p[1]; }
    LeaveCriticalSection(&g_cs);
    for (int i = 0; i < nd; i++) wait_end(&done[i], 0);
}
/* a followed swing is closed (all samples taken, or its unit's brain ticked no more): counted by its sample a second after
   the swing, logged within the mission's budget. Not under g_cs. */
static void sw_done(const Swing *s)
{
    int bad = s->f0 < 0.5f;                                              /* 9 = not readable: not counted as bad */
    if (s->stage > 1) {
        InterlockedIncrement(&st_swFollowed);
        if (s->fs[1] < 0.0f) { InterlockedIncrement(&st_swAwayPlace); bad = 1; }
        if (s->fn[1] < 8.0f) { InterlockedIncrement(&st_swStill); if (s->fn[1] < 0.0f) { InterlockedIncrement(&st_swAwayTgt); bad = 1; } }
        if (s->tu[1] >= 90.0f) InterlockedIncrement(&st_swTurned);
    }
    if (!g_logChase) return;
    if (bad) { if (g_swBadLogged >= SWG_LOG_BAD || InterlockedIncrement(&g_swBadLogged) > SWG_LOG_BAD) return; }
    else if (g_swLogged >= SWG_LOG_ANY || InterlockedIncrement(&g_swLogged) > SWG_LOG_ANY) return;
    char b[1400]; int n = 0;
    n += snprintf(b + n, sizeof b - (size_t)n, "melee swing: unit %p weapon %p (range %.1f m) at its %s target %p %.1f m away: ",
                  (void *)s->e, (void *)s->w, s->range / WORLD_SCALE, s->human ? "infantry" : "hull", s->tgt, s->dist / WORLD_SCALE);
    if (s->f0 < 8.0f) n += snprintf(b + n, sizeof b - (size_t)n, "facing %.2f", s->f0);
    else n += snprintf(b + n, sizeof b - (size_t)n, "heading not readable");
    if (s->a0 < 8.0f) n += snprintf(b + n, sizeof b - (size_t)n, ", aim bone %.2f (%.0f deg off the unit's heading)", s->a0, s->off);
    else n += snprintf(b + n, sizeof b - (size_t)n, ", aim bone not readable");
    if (s->late > 100) n += snprintf(b + n, sizeof b - (size_t)n, ", seen up to %u ms after the shot", s->late);
    if (s->src == SWG_ENGINE) n += snprintf(b + n, sizeof b - (size_t)n, "; aim status %d, the engine's own", (int)s->st);
    else if (s->src == SWG_INF) n += snprintf(b + n, sizeof b - (size_t)n, "; aim status forced for an infantry target (the engine said %d)", (int)s->st);
    else if (s->src == SWG_HULL) n += snprintf(b + n, sizeof b - (size_t)n, "; aim status forced for a hull (the engine said %d)", (int)s->st);
    else n += snprintf(b + n, sizeof b - (size_t)n, "; aim status not one this module saw just before");
    for (int k = 0; k < s->stage && k < SWG_STAGES && n < (int)sizeof b - 220; k++) {
        n += snprintf(b + n, sizeof b - (size_t)n, " | +%.1f s: ", s->dt[k] / 1000.0f);
        if (s->fs[k] < 8.0f) n += snprintf(b + n, sizeof b - (size_t)n, "facing the place %.2f", s->fs[k]);
        else n += snprintf(b + n, sizeof b - (size_t)n, "facing not readable");
        if (s->fn[k] < 8.0f) n += snprintf(b + n, sizeof b - (size_t)n, ", the target %.2f", s->fn[k]);
        else n += snprintf(b + n, sizeof b - (size_t)n, ", no longer its target");
        if (s->tu[k] >= 0.0f) n += snprintf(b + n, sizeof b - (size_t)n, ", turned %.0f deg", s->tu[k]);
        n += snprintf(b + n, sizeof b - (size_t)n, ", moved %.1f m", s->mv[k] / WORLD_SCALE);
        if (g_swingTag[0]) n += snprintf(b + n, sizeof b - (size_t)n, ", animation tag %s", s->tag[k] ? "on" : "off");
    }
    if (s->stage < SWG_STAGES && n < (int)sizeof b - 80) snprintf(b + n, sizeof b - (size_t)n, " | the unit's brain did not tick again in time");
    logf_("%s", b);
}
static void sw_summary(void)
{
    static LONG seen; static DWORD tick;
    DWORD now = GetTickCount();
    LONG sum = st_swAll + st_swNoTgt + st_swManual + st_swFollowed + st_wtAll;
    if (!g_logChase || now - tick < 30000 || sum == seen) return;
    tick = now; seen = sum;
    logf_("melee swings: %ld by melee weapons of vehicle-brain units (aim status: the engine's own %ld, forced for infantry %ld, forced for a hull %ld, not seen %ld)"
          " | target at the swing: in front %ld, to the side %ld, behind %ld, heading not readable %ld"
          " | 1 s later, of %ld followed: the unit faced away from the place the target stood at %ld, from the target itself %ld of the %ld still its target, had turned 90 deg or more %ld"
          " | waits (target in reach, not in front): %ld, ended by a swing %ld, a second or longer %ld, three seconds or longer %ld"
          " | not counted above: aimed by hand %ld, no target seen just before %ld; seen over 100 ms late %ld, not followed (table full) %ld",
          (long)st_swAll, (long)st_swEng, (long)st_swInf, (long)st_swHull, (long)st_swUnk,
          (long)st_swFront, (long)st_swSide, (long)st_swBehind, (long)st_swNoHead,
          (long)st_swFollowed, (long)st_swAwayPlace, (long)st_swAwayTgt, (long)st_swStill, (long)st_swTurned,
          (long)st_wtAll, (long)st_wtSwing, (long)st_wt1s, (long)st_wt3s,
          (long)st_swManual, (long)st_swNoTgt, (long)st_swLate, (long)st_swDropped);
}
/* melee weapon w of unit e made a shot since it was last looked at, `late` ms ago at most: the swing. The target is the one
   its last status call saw (position kept then: nothing is read through the pointer now). Not under g_cs. */
static void sw_swing(uint8_t *e, uint8_t *w, uint32_t late, const SwNote *nt)
{
    uint32_t now = *g_simTime;
    if (o_wFireMode && *(int32_t *)(w + o_wFireMode - 4) == 1) { InterlockedIncrement(&st_swManual); return; }   /* aimed by hand (direct control): the player's own doing */
    if (!nt->tgt || now - nt->tms > SWG_NOTE_MS + late) { InterlockedIncrement(&st_swNoTgt); return; }
    float *p = (float *)(e + ENT_POS), hx = 0.0f, hy = 0.0f, ax = 0.0f, ay = 0.0f;
    int haveH = ent_heading(e, &hx, &hy), haveA = aim_heading(w, &ax, &ay);
    float f0 = haveH ? facing_to(hx, hy, p[0], p[1], nt->tx, nt->ty) : 9.0f;
    float a0 = haveA ? facing_to(ax, ay, p[0], p[1], nt->tx, nt->ty) : 9.0f;
    float range = g_weaponRange ? g_weaponRange(w) : 0.0f;
    int src = (nt->ms && now - nt->ms <= SWG_NOTE_MS + late) ? nt->src : 0;
    SwWait wdone; int haveW = 0, how = 0;
    InterlockedIncrement(&st_swAll);
    InterlockedIncrement(f0 > 8.0f ? &st_swNoHead : f0 >= 0.5f ? &st_swFront : f0 >= 0.0f ? &st_swSide : &st_swBehind);
    InterlockedIncrement(src == SWG_ENGINE ? &st_swEng : src == SWG_INF ? &st_swInf : src == SWG_HULL ? &st_swHull : &st_swUnk);
    if (late > 100) InterlockedIncrement(&st_swLate);
    EnterCriticalSection(&g_cs);
    for (int i = 0; i < SWW_MAX; i++)
        if (g_wt[i].used && g_wt[i].w == w) { wdone = g_wt[i]; haveW = 1; how = g_wt[i].tgt == nt->tgt && now - g_wt[i].tl <= SWW_GAP_MS + late; g_wt[i].used = 0; break; }
    Swing *s = NULL;
    for (int i = 0; i < SWG_MAX; i++) if (!g_sw[i].used) { s = &g_sw[i]; break; }
    if (s) {
        memset(s, 0, sizeof *s);
        s->used = 1; s->w = w; s->e = e; s->tgt = nt->tgt; s->t0 = now; s->lms = nt->tms; s->late = late;
        s->ux = p[0]; s->uy = p[1]; s->hx = hx; s->hy = hy; s->haveH = (uint8_t)haveH; s->tx = s->lx = nt->tx; s->ty = s->ly = nt->ty;
        s->f0 = f0; s->a0 = a0; s->off = (haveH && haveA) ? deg_of_cos(hx * ax + hy * ay) : 0.0f;
        s->dist = dist2d(p[0], p[1], nt->tx, nt->ty); s->range = range;
        s->src = (uint8_t)src; s->st = nt->st; s->human = nt->human;
        InterlockedIncrement(&g_swLive);
    }
    LeaveCriticalSection(&g_cs);
    if (!s) InterlockedIncrement(&st_swDropped);
    if (haveW) wait_end(&wdone, how);
}
/* the shot counter of melee weapon w of unit e against the value of the last look: 1 to 16 more = it fired */
static void sw_poll(uint8_t *e, uint8_t *w)
{
    uint8_t *sh = *(uint8_t **)(w + o_wShooter);
    if ((uintptr_t)sh < 0x10000 || ((uintptr_t)sh & 7) || *(void ***)sh != g_vtShooter) return;   /* a bullet-type weapon's shooter and no other */
    uint32_t cnt = *(uint32_t *)(sh + o_shotCount), now = *g_simTime, late = 0;
    SwNote nt; int fired = 0;
    EnterCriticalSection(&g_cs);
    SwNote *n = sw_note(w, now);
    if (n->haveCnt) {
        uint32_t d = cnt - n->cnt;
        if (d >= 1 && d <= 16) { fired = 1; late = now - n->look; nt = *n; }
    }
    n->haveCnt = 1; n->cnt = cnt; n->look = now;
    LeaveCriticalSection(&g_cs);
    if (fired) sw_swing(e, w, late, &nt);
}
/* ast_wrap, every status call: a melee weapon of a vehicle-brain unit - its shots since the last look, then the target it has
   now, kept for the next look and for the swings that are followed */
static void sw_status(void *aimer)
{
    uint8_t *w = *(uint8_t **)((uint8_t *)aimer + AIM_WEAPON);
    if (!w || *(void **)(w + W_AIMER) != aimer) return;
    uint8_t *e = *(uint8_t **)(w + o_weapOwner);
    if (!e || (e[ENT_FLAGS] & 4) || !(e[ENT_FLAGS] & 2) || !weapon_is_melee(w)) return;   /* humans leave here, as in hull_melee_aimer */
    sw_poll(e, w);
    uint8_t *d = w + o_wAimDesc;
    if (*(int32_t *)(d + DESC_TYPE) != 1) return;
    uint8_t *t = *(uint8_t **)(d + DESC_ENTITY);
    if (!ent_plausible(t) || t == e || !(t[ENT_FLAGS] & 2)) return;
    float *q = (float *)(t + ENT_POS);
    uint32_t now = *g_simTime;
    EnterCriticalSection(&g_cs);
    SwNote *n = sw_note(w, now);
    n->tgt = t; n->tx = q[0]; n->ty = q[1]; n->tms = now; n->human = (t[ENT_FLAGS] & 4) != 0;
    if (g_swLive)
        for (int i = 0; i < SWG_MAX; i++)
            if (g_sw[i].used && g_sw[i].w == w && g_sw[i].tgt == (void *)t) { g_sw[i].lx = q[0]; g_sw[i].ly = q[1]; g_sw[i].lms = now; }
    LeaveCriticalSection(&g_cs);
}
/* vs_tick: the brain tick of vehicle-brain unit e - the shots of its melee weapons, the samples of its swings, its waits that
   ran out */
static void sw_follow(uint8_t *e)
{
    if (!g_okShots) return;
    {   /* its melee weapons (the list unit_melee_weapon walks) */
        uint8_t *wy = o_weaponry ? *(uint8_t **)(e + o_weaponry) : NULL;
        if ((uintptr_t)wy >= 0x10000 && !((uintptr_t)wy & 7)) {
            uint8_t **wb = *(uint8_t ***)(wy + o_wlistBeg), **we = *(uint8_t ***)(wy + o_wlistEnd);
            if ((uintptr_t)wb >= 0x10000 && !((uintptr_t)wb & 7) && we >= wb && we - wb <= 64)
                for (; wb < we; wb++) {
                    uint8_t *w = *wb;
                    if ((uintptr_t)w < 0x10000 || ((uintptr_t)w & 7) || *(uint8_t **)(w + o_weapOwner) != e || !weapon_is_melee(w)) continue;
                    sw_poll(e, w);
                }
        }
    }
    float hx = 0.0f, hy = 0.0f, *p = (float *)(e + ENT_POS);
    int haveH = ent_heading(e, &hx, &hy), tag = -1;
    uint32_t now = *g_simTime;
    Swing done[4]; SwWait wdone[4]; int nd = 0, nw = 0;
    EnterCriticalSection(&g_cs);
    if (g_swLive)
        for (int i = 0; i < SWG_MAX; i++) {
            Swing *s = &g_sw[i];
            if (!s->used) continue;
            if (s->e != e) {                                            /* someone else's: closed here only when its own unit ticks no more */
                if (now - s->t0 > SWG_LOST_MS && nd < 4) { done[nd++] = *s; s->used = 0; InterlockedDecrement(&g_swLive); }
                continue;
            }
            while (s->stage < SWG_STAGES && now - s->t0 >= SWG_AT[s->stage]) {
                int k = s->stage++;
                uint32_t dt = now - s->t0;
                if (tag < 0) tag = g_swingTag[0] && ent_has_tag(e, g_swingTag);
                s->dt[k] = (uint16_t)(dt > 60000 ? 60000 : dt);
                s->fs[k] = haveH ? facing_to(hx, hy, p[0], p[1], s->tx, s->ty) : 9.0f;
                s->fn[k] = (haveH && now - s->lms <= SWG_SAME_MS) ? facing_to(hx, hy, p[0], p[1], s->lx, s->ly) : 9.0f;
                s->tu[k] = (haveH && s->haveH) ? deg_of_cos(hx * s->hx + hy * s->hy) : -1.0f;
                s->mv[k] = dist2d(p[0], p[1], s->ux, s->uy);
                s->tag[k] = (uint8_t)tag;
            }
            if (s->stage >= SWG_STAGES && nd < 4) { done[nd++] = *s; s->used = 0; InterlockedDecrement(&g_swLive); }
        }
    for (int i = 0; i < SWW_MAX && nw < 4; i++)
        if (g_wt[i].used && g_wt[i].e == e && now - g_wt[i].tl > SWW_GAP_MS) { wdone[nw++] = g_wt[i]; g_wt[i].used = 0; }
    LeaveCriticalSection(&g_cs);
    for (int i = 0; i < nd; i++) sw_done(&done[i]);
    for (int i = 0; i < nw; i++) wait_end(&wdone[i], 0);
    sw_summary();
}
/* the shot counter (all three exes; read only, nothing is written to the exe):
   - weapon -> shooter: the readiness gate install_ast found (g_astGate) loads it right after the weapon:
     mov rcx,[rcx+10h] ; mov rax,[rcx+owner] ; mov rcx,[rcx+shooter] ; ... call [rax+48h]
   - shooter -> shots made: Weapon::eBulletShooter's update (vt[1]) runs the fire step and then its post-fire function
     (mov rax,[rdi] ; mov rcx,rdi ; call [rax+58h] ; mov rcx,rdi ; call post), which ends with inc dword [r+10h] ; inc dword
     [r+1Ch]. The first is never written again but by the shooter's constructor and its attach to a weapon (zero).
   A call that no longer goes into the exe (another dll redirected it) or a pattern met twice: not found, the trace stays off. */
static void find_shots(void)
{
    static const uint8_t wq[] = { 0x48, 0x8B, 0x49, 0x10 };                                /* mov rcx,[rcx+10h] */
    static const uint8_t cs[] = { 0x48, 0x8B, 0x07, 0x48, 0x8B, 0xCF, 0xFF, 0x50, 0x58, 0x48, 0x8B, 0xCF, 0xE8 };
    if (!g_swingTrace) { logf_("melee swing trace              off (ini: swing_trace=0)"); return; }
    uint8_t *gate = (uint8_t *)g_astGate, *pf = NULL, *site = NULL;
    uint32_t sh = 0, cnt = 0; int nq = 0, ns = 0, ni = 0;
    if (g_astOrig && gate && in_text(gate) && in_text(gate + 0x60)) {
        for (uint8_t *p = gate; p < gate + 0x40; p++) {
            if (memcmp(p, wq, sizeof wq)) continue;
            nq++;
            for (uint8_t *q = p + 4; q < p + 4 + 0x18; q++)
                if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x89 && !sh) { sh = *(uint32_t *)(q + 3); break; }
        }
    }
    void **vt = find_vtable_rtti(".?AVeBulletShooter@Weapon@Actor@@");
    uint8_t *upd = vt ? (uint8_t *)vt[1] : NULL;
    if (upd && in_text(upd) && in_text(upd + 0x420)) {
        for (uint8_t *p = upd; p < upd + 0x400; p++) if (!memcmp(p, cs, sizeof cs)) { site = p; ns++; }
        if (ns == 1) pf = rel32_target(site + 12, 5);
    }
    if (pf && in_text(pf) && in_text(pf + 0x808))
        for (uint8_t *p = pf; p < pf + 0x800; p++)
            if (p[0] == 0xFF && p[3] == 0xFF && p[1] == p[4] && (p[1] == 0x43 || p[1] == 0x46 || p[1] == 0x47) && p[5] == 0x1C && p[2] < 0x1C) { cnt = p[2]; ni++; }
    int okW = nq == 1 && sh >= 0x40 && sh <= 0x400 && !(sh & 7), okC = ns == 1 && ni == 1 && cnt >= 0x10 && !(cnt & 3);
    if (okW && okC && o_wAimDesc && o_weapOwner && o_weaponry && g_weaponRange) { g_vtShooter = vt; o_wShooter = sh; o_shotCount = cnt; g_okShots = 1; }
    if (g_okShots)
        logf_("melee swing trace              ON (log only, nothing is changed: a shot is read from the shooter's own counter - weapon -> shooter +0x%X, shooter -> shots made +0x%X, counted by the post-fire function exe+0x%llX; each swing with the unit 0.5 / 1.0 / 1.5 s after it, and waits with the target in reach but not in front; animation tag \"%s\")",
              o_wShooter, o_shotCount, EXE_OFF(pf), g_swingTag);
    else
        logf_("melee swing trace              OFF (%s)", !g_astOrig ? "needs the hull melee aim status hook: hull_melee=1"
              : !okW ? "weapon -> shooter not recognised in the readiness gate" : !okC ? "the shooter's shot counter not recognised" : "needs the weapon finders");
}

static LONG g_astSumSeen; static DWORD g_astSumTick;
static void ast_summary(void)
{
    DWORD now = GetTickCount();
    LONG sum = st_astForced + st_astNotReady + st_astAimed + st_blkCleared + st_sptForced + st_astFaceKept + st_astNotFront + st_astNoHeading + st_astTurnFirst;
    if (!g_logChase || now - g_astSumTick < 5000 || sum == g_astSumSeen) return;
    g_astSumTick = now; g_astSumSeen = sum;
    logf_("hull melee fire: aim status answered 3 %ld times (the engine said aimed %ld, weapon not ready %ld), blocked fire line cleared %ld, shot range test answered %ld"
          " | answered with the part behind the unit %ld, not answered for its facing %ld"
          " | reach measured from the aimer %ld times, from the unit's origin %ld (0.1.34-g1)"
          " | not answered: no part in front %ld, heading not readable %ld (0.1.34-g2)"
          " | not answered: the engine turns the unit to its target first %ld (0.1.34-g4)",
          (long)st_astForced, (long)st_astAimed, (long)st_astNotReady, (long)st_blkCleared, (long)st_sptForced, (long)st_astBehind, (long)st_astFaceKept,
          (long)st_aimUsed, (long)st_aimNone, (long)st_astNotFront, (long)st_astNoHeading, (long)st_astTurnFirst);
}
/* gem_melee 0.1.34-g1: the infantry counters (swing_infantry), one line per 30 s at most while they move */
static void inf_summary(void)
{
    static LONG seen; static DWORD tick;
    DWORD now = GetTickCount();
    LONG sum = st_astInf + st_astInfFace;
    if (!g_logChase || now - tick < 30000 || sum == seen) return;
    tick = now; seen = sum;
    logf_("melee swing at infantry: aim status answered 3 %ld times, not answered because the target was not in front %ld",
          (long)st_astInf, (long)st_astInfFace);
}
/* gem_melee 0.1.34-g1 (Gustavo: melee units "will try to path forward and try to melee immediately when in range"): every hook
   of this block left at once for an infantry target, so against infantry a vehicle-brain unit swung only when the engine's own
   aimer reported the aim settled - which a unit that is still turning beside a running target rarely gets. With
   swing_infantry=1 the aim status is answered 3 for an infantry target too, when it is inside the weapon's range as the engine
   measures it for infantry (flat, aimer to the target's origin), the engine's readiness gate says the weapon is ready and the
   target lies in front of the unit (swing_infantry_min_facing, cosine against the unit's heading; unknown heading = no answer).
   Nothing else is answered for infantry: the fire line and the shot's range test stay the engine's. */
/* gem_melee 0.1.34-g2 (Gustavo on g1, Dec 11 2026: "the units are checking range to engage melee weapons, but do not check if
   they are facing it or have sight towards targets, resulting in units attacking melee with their backs facing the target").
   His log of g1: 3894 forced aim answers, 452 of them with the part behind the unit, nearly all on the engine's status 7. The
   forced answer of 0.1.17 never looked at the unit's heading (hull_melee_min_facing shipped at -2 = no test); with sphere and
   cylinder volumes counting since g1 it now reaches every fauna target, so a unit with a target at its back swung where it stood
   and the engine never turned it.
   hull_melee_front_deg (60; 0 = no test, as 0.1.34): the aim status is answered only when a part of the target lies in FRONT of
   the unit and in reach: the target's outline must touch a disc that starts at the weapon's aimer, runs out to the weapon's
   range along the unit's heading and is as wide as that angle allows (60 degrees: reach x 0.54 ahead, radius reach x 0.46).
   Straight ahead that is the full reach, to the side it shrinks, behind there is none. A reach that comes from the hull ring
   (no part measured) needs the target's origin inside that angle instead. The heading is the entity's X row, the one
   hull_melee_min_facing reads; a unit whose heading cannot be read gets no forced answer. Without the answer the engine's own
   status stands, and the range hooks still tell it the target is in range.
   Why the status has to stay 7 (read in the three 1.069 exes): the weaponry quant stores what the status call returns in
   aimer+0x18, and the vehicle brain's root tick (Actor::eVS_Root slot 3, game exe+0x9AF190 / editor exe+0x82FB3A / server
   exe+0x7C1510; Actor::eABS_Root the same) walks the unit's weapons and, for one whose stored status is 7, orders an
   Order::eRotate at that weapon's target. A forced 3 is stored like any other, so the brain never ordered the turn.
   hull_melee_clear_fire_line (0): 0 = a fire line the engine reports blocked stays blocked (0.1.17 answered it clear for a forced
   status; in his logs that never happened once in 6600 forced answers, so nothing is lost and sight is the engine's again). */
static float g_frontDeg = 60.0f, g_frontSin = 0.8660254f, g_frontCos = 0.5f;   /* [meleechase] hull_melee_front_deg */
/* gem_melee 0.1.34-g4 (Gustavo, Dec 13 2026, on the g3 trace: "sometimes fauna melee doesn't directly face their target ...
   it's facing their volumes that happen to be within the aim range"). His log of g3 (editor, fauna against fauna): 48 swing
   lines. The 23 the engine's own aim status let go began 0 to 11 degrees off the target's origin. The 25 this module answered
   began up to 100 degrees off it (median 37; 18 over 20, 5 over 45), every one of them on the engine's status 7 - the status
   the vehicle brain answers with an Order::eRotate at the weapon's target (see g2 above). A part of a big target standing
   beside the unit lies inside the front disc of g2, the status is answered 3, the weapon fires where the unit stands and
   the brain never orders the turn: one unit swung eight times in a row 37 degrees off and never turned. Units the front
   rule did leave to the engine were turned at once (17 waits in that log, none of a second).
   hull_melee_turn_first_deg (20; 0 = off, as g3): while the engine's status is 7 the answer is given only when the unit
   already faces the TARGET - its origin within this angle of the unit's heading, the heading the front rule reads. Else
   the 7 stands and the engine turns the unit; when it has, the engine's own status lets the weapon fire or this one
   answers. Other statuses (5 / 6: no turn is coming) are answered as before, so is a unit whose heading cannot be read
   with the front rule off. Nothing is stored between calls. A unit the engine cannot turn swings at such a target only
   inside this angle (inside the front disc before); the trace's 'melee wait:' lines show a unit that is left standing. */
static float g_turnDeg = 20.0f, g_turnCos = 0.9396926f;                         /* [meleechase] hull_melee_turn_first_deg */
static int g_clearLine = 0;                                          /* [meleechase] hull_melee_clear_fire_line */
/* 1 = a part of target t lies in front of unit e inside the reach wr of weapon w; 0 = not; -1 = the unit's heading cannot be
   read. ring = that reach came from the hull ring. *pd = the outline's distance from the disc's centre (-1 = not measured). */
static int hull_front(uint8_t *e, uint8_t *w, uint8_t *t, float wr, int ring, float *pd)
{
    float *fw = (float *)(e + ENT_POS - 0x24), fl = __builtin_sqrtf(fw[0] * fw[0] + fw[1] * fw[1]), o[3];
    *pd = -1.0f;
    if (!(fl > 0.5f && fl < 1.5f)) return -1;
    float hx = fw[0] / fl, hy = fw[1] / fl;
    weapon_origin(e, w, o);
    if (!ring && g_aimReach && core_hull_near && !ent_air(t)) {
        float c = wr / (1.0f + g_frontSin), q[3], p[3] = { o[0] + hx * c, o[1] + hy * c, o[2] };
        float d = core_hull_near(p, e, t, q);
        *pd = d;
        return d >= 0.0f && d <= wr - c;
    }
    float *tp = (float *)(t + ENT_POS), dx = tp[0] - o[0], dy = tp[1] - o[1], dl = __builtin_sqrtf(dx * dx + dy * dy);
    if (!(dl > 1.0f)) return 1;
    return (dx * hx + dy * hy) / dl >= g_frontCos;
}
static int g_swingInf = 1;                                           /* [meleechase] swing_infantry */
static float g_swingFace = 0.8f;                                     /* [meleechase] swing_infantry_min_facing (-2 = no test) */
static _Thread_local uint8_t *t_hmTarget; static _Thread_local int t_hmRing;   /* gem_melee 0.1.34-g2: the target and the ring flag of the last hull_melee_aimer answer (hull_front) */
static int hull_melee_aimer(void *aimer, uint8_t **pe, uint8_t **pw, float *ph, float *pwr, float *pface, int *phuman)
{
    uint8_t *w = *(uint8_t **)((uint8_t *)aimer + AIM_WEAPON);
    if (!w || *(void **)(w + W_AIMER) != aimer) return 0;
    uint8_t *e = *(uint8_t **)(w + o_weapOwner);
    if (!e || (e[ENT_FLAGS] & 4) || !(e[ENT_FLAGS] & 2)) return 0;       /* humans leave here */
    if (!weapon_is_melee(w)) return 0;
    uint8_t *d = w + o_wAimDesc;
    if (*(int32_t *)(d + DESC_TYPE) != 1) return 0;
    uint8_t *t = *(uint8_t **)(d + DESC_ENTITY);
    if (!ent_plausible(t) || t == e || !(t[ENT_FLAGS] & 2)) return 0;   /* 0.1.22: ent_plausible */
    int human = (t[ENT_FLAGS] & 4) != 0;
    if (human && !g_swingInf) return 0;                                   /* 0.1.34-g1: an infantry target only with swing_infantry */
    float pt[3] = { 0, 0, 0 }, wr = g_weaponRange(w), h;
    if (human) {                                                          /* its origin, from the aimer: the engine's own measure for infantry */
        float o[3], *q = (float *)(t + ENT_POS);
        weapon_origin(e, w, o);
        h = dist2d(o[0], o[1], q[0], q[1]); pt[0] = q[0]; pt[1] = q[1]; pt[2] = q[2];
        t_ringGrant = 0;
    } else h = melee_reach_d(e, w, t, pt, wr);                           /* 0.1.27: or on its hull ring */
    *phuman = human; t_hmTarget = t; t_hmRing = t_ringGrant;
    if (h < 0.0f || !(wr > 0.0f) || h > wr) return 0;
    float *p = (float *)(e + ENT_POS), *fw = (float *)(e + ENT_POS - 0x24);          /* log only: the entity's X row, if the matrix sits before the position */
    float dx = pt[0] - p[0], dy = pt[1] - p[1], dl = __builtin_sqrtf(dx * dx + dy * dy), fl = __builtin_sqrtf(fw[0] * fw[0] + fw[1] * fw[1]);
    *pface = dl > 1.0f && fl > 0.5f && fl < 1.5f ? (dx * fw[0] + dy * fw[1]) / (dl * fl) : 9.0f;
    *pe = e; *pw = w; *ph = h; *pwr = wr;
    return 1;
}
static int ast_wrap(void *aimer)
{
    int st = g_astOrig(aimer);
    if (g_okShots && aimer) sw_status(aimer);                             /* gem_melee 0.1.34-g3: swing trace (log only) */
    uint8_t *e = NULL, *w = NULL; float h = 0.0f, wr = 0.0f, face = 0.0f; int human = 0;
    if (!aimer || !core_hull_point || !hull_melee_aimer(aimer, &e, &w, &h, &wr, &face, &human)) { if (g_hmAimer == aimer) g_hmAimer = NULL; return st; }
    g_hmAimer = NULL;                                                     /* gem_melee 0.1.21: the fire line is answered only for a status this call forces (it was answered for every melee aimer in reach, also when the engine itself said aimed or not ready) */
    if (st == 3 || st == 4) { InterlockedIncrement(&st_astAimed); sw_aimed(w, SWG_ENGINE, st); ast_summary(); return st; }
    int gate = g_astGate(aimer, 0);                                       /* the engine's readiness gate, asked without its side effects */
    int mode = o_wFireMode ? *(int32_t *)(w + o_wFireMode) : -1;
    if (gate != 3) {
        InterlockedIncrement(&st_astNotReady);
        if (g_logChase && !human && InterlockedIncrement(&g_astNrLogged) <= 20)      /* 0.1.34-g1: the line speaks of a hull; an infantry target is only counted */
            logf_("melee unit %p: weapon %p in reach of the hull (nearest part %.1f m, range %.1f m): aim status %d kept, the weapon is not ready (engine gate %d, fire mode %d)",
                  (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, st, gate, mode);
        ast_summary();
        return st;
    }
    if (human) {                                                          /* gem_melee 0.1.34-g1: an infantry target in reach (swing_infantry) */
        if (g_swingFace > -1.5f && !(face < 8.0f && face >= g_swingFace)) {
            InterlockedIncrement(&st_astInfFace);
            if (g_logChase && g_astInfFaceLogged < 20 && InterlockedIncrement(&g_astInfFaceLogged) <= 20)
                logf_("melee unit %p: weapon %p in reach of its infantry target (%.1f m, range %.1f m): aim status %d kept, the target is not in front of the unit (facing %.2f, swing_infantry_min_facing %.2f)",
                      (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, st, face, g_swingFace);
            sw_wait(e, w, t_hmTarget, 1, st);                             /* 0.1.34-g3 */
            inf_summary();
            return st;
        }
        InterlockedIncrement(&st_astInf);
        if (g_logChase && g_astInfLogged < 30 && InterlockedIncrement(&g_astInfLogged) <= 30)
            logf_("melee unit %p: weapon %p in reach of its infantry target (%.1f m from the aimer, range %.1f m), in front (facing %.2f): aim status %d -> 3 (fire mode %d)",
                  (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, face, st, mode);
        sw_aimed(w, SWG_INF, st);                                          /* 0.1.34-g3 */
        inf_summary();
        return 3;                                                         /* the fire line stays the engine's (g_hmAimer not set) */
    }
    if (face < 8.0f && face < g_hmMinFace) {                              /* gem_melee 0.1.21 */
        InterlockedIncrement(&st_astFaceKept);
        if (g_logChase && InterlockedIncrement(&g_astFaceLogged) <= 20)
            logf_("melee unit %p: weapon %p in reach of the hull (nearest part %.1f m, range %.1f m): aim status %d kept, the part is not in front of the unit (facing %.2f, hull_melee_min_facing %.2f)",
                  (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, st, face, g_hmMinFace);
        sw_wait(e, w, t_hmTarget, 0, st);                                 /* 0.1.34-g3 */
        ast_summary();
        return st;
    }
    if (g_frontDeg > 0.0f) {                                              /* gem_melee 0.1.34-g2: only for a part in front of the unit */
        float fd = -1.0f;
        int fr = hull_front(e, w, t_hmTarget, wr, t_hmRing, &fd);
        if (fr != 1) {
            InterlockedIncrement(fr < 0 ? &st_astNoHeading : &st_astNotFront);
            if (g_logChase && g_astFrontLogged < 30 && InterlockedIncrement(&g_astFrontLogged) <= 30)
                logf_("melee unit %p: weapon %p in reach of the hull (nearest part %.1f m, range %.1f m) but %s - aim status %d kept, the unit has to turn (facing %.2f%s)",
                      (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE,
                      fr < 0 ? "its heading cannot be read" : t_hmRing ? "the target's origin is not in front of it (hull ring)" : "no part of the target lies in front of it",
                      st, face, t_hmRing ? ", on its hull ring" : "");
            sw_wait(e, w, t_hmTarget, 0, st);                             /* 0.1.34-g3 */
            ast_summary();
            return st;
        }
    }
    if (g_turnDeg > 0.0f && st == 7) {                                    /* gem_melee 0.1.34-g4: the engine is about to turn the unit to its target - no answer until it faces it */
        float hx, hy, *up = (float *)(e + ENT_POS), *tq = (float *)(t_hmTarget + ENT_POS);
        float tf = ent_heading(e, &hx, &hy) ? facing_to(hx, hy, up[0], up[1], tq[0], tq[1]) : 9.0f;
        if (tf < g_turnCos) {                                             /* 9 = the target's origin lies on the unit, or no heading: answered as before */
            InterlockedIncrement(&st_astTurnFirst);
            if (g_logChase && g_astTurnLogged < 30 && InterlockedIncrement(&g_astTurnLogged) <= 30)
                logf_("melee unit %p: weapon %p in reach of the hull (nearest part %.1f m, range %.1f m) and a part of it in front, but the unit does not face the target itself (facing its origin %.2f; hull_melee_turn_first_deg %.0f) - aim status 7 kept, the engine turns the unit first",
                      (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, tf, g_turnDeg);
            sw_wait(e, w, t_hmTarget, 0, st);
            ast_summary();
            return st;
        }
    }
    if (face < 0.0f) InterlockedIncrement(&st_astBehind);
    if (g_clearLine) { g_hmAimer = aimer; g_hmE = e; g_hmW = w; }         /* 0.1.34-g2: the fire line is answered only with hull_melee_clear_fire_line=1 */
    InterlockedIncrement(&st_astForced);
    if (g_logChase && InterlockedIncrement(&g_astLogged) <= 30)
        logf_("melee unit %p: weapon %p in reach of the hull (nearest part %.1f m, range %.1f m): aim status %d -> 3 (fire mode %d, facing %.2f)",
              (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, st, mode, face);
    sw_aimed(w, SWG_HULL, st);                                             /* 0.1.34-g3 */
    ast_summary();
    return 3;
}
static uint8_t blk_wrap(void *aimer)
{
    uint8_t r = g_blkOrig(aimer);
    if (aimer && g_hmAimer == aimer) {
        g_hmAimer = NULL;
        if (r) {
            InterlockedIncrement(&st_blkCleared);
            if (g_logChase && InterlockedIncrement(&g_blkLogged) <= 20)
                logf_("melee unit %p: weapon %p in reach of the hull: the engine reports its fire line blocked - answered clear", (void *)g_hmE, (void *)g_hmW);
            return 0;
        }
    }
    return r;
}
static void install_ast(void)
{
    /* inside the status function: mov dl,1 ; mov rcx,rdi ; call gate ; cmp eax,3 ; jne ... ; then add rcx, <aim desc offset> */
    static const uint8_t pat[] = { 0xB2, 0x01, 0x48, 0x8B, 0xCF, 0xE8 };
    static const uint8_t bp[] = { 0x48, 0x83, 0xEC, 0x28, 0x80, 0x79, 0x78, 0x00, 0x75 };   /* fire line slot: sub rsp,28 ; cmp byte [rcx+78],0 ; jne */
    int m = 0, slots = 0, okS = 0, okB = 0;
    uint8_t *site = NULL;
    for (uint8_t *p = g_text.p; p + 0x60 < g_text.p + g_text.n; p++)
        if (!memcmp(p, pat, sizeof pat) && p[10] == 0x83 && p[11] == 0xF8 && p[12] == 0x03 && p[13] == 0x0F && p[14] == 0x85) { site = p; m++; }
    if (m == 1) {
        uint32_t rva = func_of(site);
        uint8_t *gate = rel32_target(site + 5, 5);
        if (rva && site - (g_base + rva) < 0x80 && in_text(gate)) {
            g_astFn = g_base + rva; g_astGate = (AimGateFn)gate;
            for (uint8_t *q = site + 15; q < site + 0x50; q++)
                if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC1 && !q[5] && !q[6]) { o_wAimDesc = *(uint32_t *)(q + 3); break; }
        }
    }
    if (g_setTarget)                                                    /* log only: mov [rbx+X],r32 ; mov [rbx+X+4],r32 = the weapon's target mode / fire mode */
        for (uint8_t *q = (uint8_t *)g_setTarget; q < (uint8_t *)g_setTarget + 0x100 && !o_wFireMode; q++)
            if (q[0] == 0x89 && (q[1] & 0xC7) == 0x83 && q[6] == 0x89 && (q[7] & 0xC7) == 0x83 && *(uint32_t *)(q + 8) == *(uint32_t *)(q + 2) + 4 && *(uint32_t *)(q + 2) < 0x400)
                o_wFireMode = *(uint32_t *)(q + 8);
    if (g_astFn && o_wAimDesc && o_weapOwner && g_weaponRange)
        for (size_t j = 9 * 8; j + 8 <= g_rdata.n; j += 8) {
            void **slot = (void **)(g_rdata.p + j);
            if (*slot != (void *)g_astFn) continue;
            void **vt = slot - 9;
            uint8_t *b = (uint8_t *)vt[3];
            int isb = (b == (uint8_t *)blk_wrap) || (in_text(b) && !memcmp(b, bp, sizeof bp) && (!g_blkFn || g_blkFn == b));
            slots++;
            if (isb && b != (uint8_t *)blk_wrap) { g_blkFn = b; okB += core_patch_ptr(CORE_MOD_CHASE, "melee fire line slot", vt + 3, b, (void *)blk_wrap, (void **)&g_blkOrig); }
            if (g_blkOrig) okS += core_patch_ptr(CORE_MOD_CHASE, "melee aim status slot", slot, g_astFn, (void *)ast_wrap, (void **)&g_astOrig);
        }
    logf_("hull melee fire                aim status %s, fire line %s (status exe+0x%llX, readiness gate exe+0x%llX, fire line exe+0x%llX; %d + %d of %d aimer vtables; aim desc +0x%X, fire mode +0x%X): a melee weapon with a part of its target in reach fires",
          okS && okS == slots ? "ON" : okS ? "PARTLY ON" : "OFF", okB && okB == slots ? "ON" : okB ? "PARTLY ON" : "OFF",
          EXE_OFF(g_astFn), EXE_OFF((uint8_t *)g_astGate), EXE_OFF(g_blkFn), okS, okB, slots, o_wAimDesc, o_wFireMode);
}

/* gem_melee 0.1.18 (Alex on 0.1.17: "ogryns cant melee tanks, dreads dont do it", "i can clearly take direct control and aim and fire
   the melee"). With the aim status 3 and a clear fire line the weaponry quant did call the shooter with fire = 1, and still nothing.
   The shooter's update only shoots when shooter->vt[0x60](point) says the point is between the min and max range of the weapon's
   ammo, measured from the aimer in 2D. Under direct control the point is the cursor's aim point; for the AI it is the target
   ENTITY's position, its centre: 7-10 m from a fist at a Baneblade's hull, always out of an ogryn's 3.5 m. When that test fails for
   a melee weapon of a vehicle-brain unit, the tested point is the target's centre and a part of the target is inside the weapon's
   range, the answer is true. */
#define SHOOTER_WEAPON 0x08      /* shooter -> its weapon */
typedef uint8_t (*ShotPtFn)(void *shooter, float *pt);
static ShotPtFn g_sptOrig;
static uint8_t *g_sptFn;
static volatile LONG g_sptLogged;
static uint8_t spt_wrap(void *shooter, float *pt)
{
    uint8_t r = g_sptOrig(shooter, pt);
    if (r || !shooter || !pt || !core_hull_point) return r;
    uint8_t *w = *(uint8_t **)((uint8_t *)shooter + SHOOTER_WEAPON);
    if (!w) return r;
    if (g_infHull > 0.0f && o_weapOwner && o_wAimDesc) {                 /* 0.1.49 */
        uint8_t *ie = *(uint8_t **)(w + o_weapOwner);
        if (ie && (ie[ENT_FLAGS] & 6) == 6) {
            if (!weapon_is_melee(w) || *(int32_t *)(w + o_wAimDesc + DESC_TYPE) != 1) return r;
            uint8_t *it = *(uint8_t **)(w + o_wAimDesc + DESC_ENTITY);
            float ih = inf_hull(ie, it);
            if (ih < 0.0f) return r;
            InterlockedIncrement(&st_infSpt); inf_hull_log("the shot's range test answered in range", ie, w, it, ih);
            return 1;
        }
    }
    void *aimer = *(void **)(w + W_AIMER);
    uint8_t *e = NULL, *w2 = NULL; float h = 0.0f, wr = 0.0f, face = 0.0f; int human = 0;
    if (!aimer || !hull_melee_aimer(aimer, &e, &w2, &h, &wr, &face, &human) || w2 != w || human) return r;   /* 0.1.34-g1: the shot's range test against infantry stays the engine's */
    uint8_t *t = *(uint8_t **)(w + o_wAimDesc + DESC_ENTITY);
    float *c = (float *)(t + ENT_POS), *p = (float *)(e + ENT_POS);
    if (pt[0] != c[0] || pt[1] != c[1]) return r;                         /* a direct-control aim point stays the engine's */
    InterlockedIncrement(&st_sptForced);
    if (g_logChase && InterlockedIncrement(&g_sptLogged) <= 30) {
        float dx = p[0] - c[0], dy = p[1] - c[1];
        logf_("melee unit %p: weapon %p in reach of the hull (nearest part %.1f m, range %.1f m): the shot's range test against the target's centre (%.1f m) failed - answered in range",
              (void *)e, (void *)w, h / WORLD_SCALE, wr / WORLD_SCALE, __builtin_sqrtf(dx * dx + dy * dy) / WORLD_SCALE);
    }
    ast_summary();
    return 1;
}
static void install_spt(void)
{
    /* mov [rsp+8],rbx ; push rdi ; sub rsp,30 ; mov rax,[rcx+8] */
    static const uint8_t sp[] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x41, 0x08 };
    void **vt = find_vtable_rtti(".?AVeBulletShooter@Weapon@Actor@@");
    int slots = 0, ok = 0;
    uint8_t *fn = vt ? (uint8_t *)vt[12] : NULL;
    if (fn && in_text(fn) && !memcmp(fn, sp, sizeof sp) && g_astFn && o_wAimDesc && o_weapOwner && g_weaponRange) {
        g_sptFn = fn;
        for (size_t j = 12 * 8; j + 8 <= g_rdata.n; j += 8) {
            void **slot = (void **)(g_rdata.p + j);
            if (*slot != (void *)fn) continue;
            slots++;
            ok += core_patch_ptr(CORE_MOD_CHASE, "melee shot range slot", slot, fn, (void *)spt_wrap, (void **)&g_sptOrig);
        }
    }
    logf_("hull melee fire                shot range %s (shooter point test exe+0x%llX, %d of %d shooter vtables): a melee weapon with a part of its target in reach is not held back by the distance to the target's centre",
          ok && ok == slots ? "ON" : ok ? "PARTLY ON" : "OFF", EXE_OFF(g_sptFn), ok, slots);
}

/* gem_melee 0.1.34-g1: the engine's Aimer position function (aimer vt[6]) for weapon_origin. The aimer vtables are the ones
   whose slot 9 is the aim status function (install_ast's pattern); every one of them must hold the same function in slot 6, and
   that function must be the one read in 1.069: push rbx ; sub rsp,20h ... the bone at [aimer+0x20] ... test byte [rbx+10h],1
   (refresh when dirty) ... lea rax,[rbx+120h]. Anything else: not used, reach is measured from the unit's own origin. */
static void find_aim_pos(void)
{
    static const uint8_t pat[] = { 0xB2, 0x01, 0x48, 0x8B, 0xCF, 0xE8 };
    static const uint8_t pre[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20 };                 /* push rbx ; sub rsp,20h */
    static const uint8_t dirty[] = { 0xF6, 0x43, 0x10, 0x01 };                            /* test byte [rbx+10h],1 */
    static const uint8_t lea[] = { 0x48, 0x8D, 0x83, 0x20, 0x01, 0x00, 0x00 };            /* lea rax,[rbx+120h] */
    static const uint8_t b1[] = { 0x48, 0x8B, 0x59, 0x20 }, b2[] = { 0x48, 0x8B, 0x5B, 0x20 };   /* mov rbx,[rcx+20h] / mov rbx,[rbx+20h] */
    uint8_t *ast = g_astFn, *gp = NULL; int m = 0, slots = 0, same = 1;
    if (!g_aimReach) { logf_("melee reach from the aimer     off (ini: aimer_reach=0): the unit's origin to the nearest volume centre, as 0.1.34"); return; }
    if (!ast) {                                                         /* hull_melee=0: install_ast did not run */
        uint8_t *site = NULL;
        for (uint8_t *p = g_text.p; p + 0x60 < g_text.p + g_text.n; p++)
            if (!memcmp(p, pat, sizeof pat) && p[10] == 0x83 && p[11] == 0xF8 && p[12] == 0x03 && p[13] == 0x0F && p[14] == 0x85) { site = p; m++; }
        uint32_t rva = m == 1 ? func_of(site) : 0;
        if (rva && site - (g_base + rva) < 0x80) ast = g_base + rva;
    }
    if (ast)
        for (size_t j = 9 * 8; j + 8 <= g_rdata.n; j += 8) {
            void **slot = (void **)(g_rdata.p + j);
            if (*slot != (void *)ast && *slot != (void *)ast_wrap) continue;
            uint8_t *f = (uint8_t *)(slot - 9)[AIM_POS_SLOT];
            slots++;
            if (!gp) gp = f; else if (gp != f) same = 0;
        }
    int ok = gp && slots && same && in_text(gp) && !memcmp(gp, pre, sizeof pre);
    if (ok) {
        int hd = 0, hl = 0, hb = 0;
        for (uint8_t *q = gp; q < gp + 0x60; q++) {
            if (!memcmp(q, dirty, sizeof dirty)) hd = 1;
            if (!memcmp(q, lea, sizeof lea)) hl = 1;
            if (!memcmp(q, b1, sizeof b1) || !memcmp(q, b2, sizeof b2)) hb = 1;
        }
        ok = hd && hl && hb;
    }
    if (ok) { g_aimPos = (AimPosFn)gp; o_aimBone = 0x20; }
    logf_("melee reach from the aimer     %s (aimer position exe+0x%llX, the same in %d aimer vtable(s)%s; aimer bone +0x%X): %s",
          ok ? "ON" : "OFF", EXE_OFF(gp), slots, same ? "" : " - NOT the same in all", o_aimBone,
          ok ? "a melee weapon's reach is measured from its aimer's position" : "engine code not recognised - reach is measured from the unit's own origin");
}

static void install_contact(void)
{
    if (!g_hullMelee) { logf_("hull melee                     off (ini: hull_melee=0, none of the hull melee hooks is installed)"); return; }   /* gem_melee 0.1.21 */
    if (g_hmMinFace > -1.5f) logf_("hull melee fire                facing test ON (hull_melee_min_facing %.2f: no forced aim status for a part further off the unit's heading)", g_hmMinFace);
    install_rwt();                                                      /* gem_melee 0.1.16: all three exes */
    install_ast();                                                      /* gem_melee 0.1.17: all three exes */
    install_spt();                                                      /* gem_melee 0.1.18: all three exes */
    if (!g_evalFn || !g_weaponRange || !o_weapOwner) { logf_("hull melee: needs the hold and weapon range finders - off"); return; }
    uint32_t evRva = func_of(g_evalFn); int n = 0;
    for (uint8_t *p = g_evalFn; p < g_evalFn + 0x1400; p++)
        if (p[0] == 0xE8 && func_of(p) == evRva && rel32_target(p, 5) == (uint8_t *)g_weaponRange) { g_evrSite = p; n++; }
    int okE = 0;
    /* the selection's reach test: mov rcx,[rcx+0xA8] ; call F, with mov r9b,1 in the 20 bytes before and mov ebx,eax in the 16 bytes
       after (gem_melee 0.1.19: all three exes; the release builds order these instructions differently from the editor build) */
    int m = 0;
    for (uint8_t *p = g_text.p + 24; p + 40 < g_text.p + g_text.n; p++)
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x89 && *(uint32_t *)(p + 3) == 0xA8 && p[7] == 0xE8 && in_text(rel32_target(p + 7, 5))) {
            int r9 = 0, bx = 0;
            for (int k = 3; k <= 20; k++) if (p[-k] == 0x41 && p[-k + 1] == 0xB1 && p[-k + 2] == 0x01) r9 = 1;
            for (int k = 12; k <= 26; k++) if (p[k] == 0x8B && p[k + 1] == 0xD8) bx = 1;
            if (r9 && bx) { g_selSite = p + 7; m++; }
        }
    int okS = 0;
    if (m == 1 && n == 1) {                                             /* both or none: the range hook alone changes nothing when the selection drops the weapon */
        g_selFn = rel32_target(g_selSite, 5);
        okS = redirect_call(g_selSite, (void *)sel_wrap, (void **)&g_selOrig, "melee weapon selection reach test", g_selFn);
        okE = okS && redirect_call(g_evrSite, (void *)evr_wrap, (void **)&g_evrOrig, "melee range in the target evaluation", (void *)g_weaponRange);
    }
    logf_("hull melee                     selection %s, evaluation range %s (a melee weapon with a part of a wide target in reach is selected and counts as in range)",
          okS ? "ON" : m > 1 ? "OFF (several matches)" : m ? "OFF" : "OFF (this exe's selection code is not recognised yet)",
          okE ? "ON" : n == 1 ? "OFF (goes in with the selection hook only)" : "OFF (range call not found once)");
    if (okS) logf_("hull melee: selection reach test exe+0x%llX -> exe+0x%llX; evaluation range call exe+0x%llX", EXE_OFF(g_selSite), EXE_OFF(g_selFn), EXE_OFF(g_evrSite));
}

static int install_hold(void)
{
    if (!redirect_call(g_evalJump, (void *)eval_wrap, (void **)&g_evalOrig, "target evaluation", g_evalFn)) return 0;   /* gem_melee: + expect */
    for (int i = 0; i < g_stSiteN; i++)
        if (!redirect_call(g_stSites[i], (void *)st_wrap, (void **)&g_setTargetOrig, "weapon target", (void *)g_setTarget)) return i > 0;   /* gem_melee: + expect */
    install_contact();                                                  /* gem_melee 0.1.14: never fails the hold */
    return 1;
}

/* gem_melee 0.1.28 (Alex, Dec 1 2026: "vehicles doing melee actions that disable their chassis still slide forwards with inertia"):
   a moving eChassisTrack unit (dreadnought, Knight, stalk tank) whose chassis {chassis_work 0} switches off starts the base tick's
   roll-on (up to ~2 s of drive at the brake rate, then a coast). A pre-hook on the Track move step (vt[70], called only by the base
   chassis tick, sim thread, inside the quant) zeroes speed, turn, velocity and the roll-on bits when the chassis is off and the
   owner carries a [meleechase] chassis_halt_tags tag (0.1.29: chassis_halt, added at spawn by every walker: any chassis-off); the move step then moves nothing that tick and orders cannot drive it. Only
   the Track vtable's slot (eChassisHumanCarrier shares the function, eChassisFoot has another layout). Script tags = simulation
   state, the same on every machine. Every offset is proved by a pattern that matches once in the running exe, else OFF. */
#define CHS_OWNER  0x10          /* chassis -> owner entity */
#define CHS_VEL    0x20          /* float x, y, z: world velocity */
#define CHS_OFF    0x3C0         /* dword, bit0 = chassis off */
#define CHS_SPEED  0x830         /* float */
#define CHS_TURN   0x834         /* float */
#define CHS_ROLL   0x8BC         /* dword: bit0 roll-on, bits1-2 swerve, bit3 random */
#define CHS_SLOT   70            /* Track vtable: the move step */
#define ENT_ID     0xC0
#define HALT_TAGS  8
typedef uint64_t (*ChsStepFn)(void *chs);
static ChsStepFn g_haltOrig;
static void **g_vtTrack;
static int g_halt = 1;                                              /* [meleechase] chassis_halt */
static char g_haltTagStr[256] = "chassis_halt";   /* [meleechase] chassis_halt_tags; 0.1.29: one walker tag */
static char g_haltTag[HALT_TAGS][48]; static int g_haltTagN;
static volatile LONG g_haltLogged, st_halt;
static __attribute__((noinline)) void halt_off(uint8_t *c)
{
    float sp = *(float *)(c + CHS_SPEED), tn = *(float *)(c + CHS_TURN);
    uint32_t ro = *(uint32_t *)(c + CHS_ROLL);
    if (sp == 0.0f && tn == 0.0f && !(ro & 1)) return;
    if (*(void **)c != (void *)g_vtTrack) return;
    uint8_t *e = *(uint8_t **)(c + CHS_OWNER);
    if (!e) return;
    int k = 0;
    while (k < g_haltTagN && !ent_has_tag(e, g_haltTag[k])) k++;
    if (k == g_haltTagN) return;
    float *v = (float *)(c + CHS_VEL);
    *(float *)(c + CHS_SPEED) = 0.0f; *(float *)(c + CHS_TURN) = 0.0f;
    v[0] = 0.0f; v[1] = 0.0f; v[2] = 0.0f;
    *(uint32_t *)(c + CHS_ROLL) = ro & ~0xFu;
    LONG n = InterlockedIncrement(&st_halt);
    if (g_logChase && InterlockedIncrement(&g_haltLogged) <= 40)
        logf_("unit %p (id 0x%X): chassis off with tag \"%s\" - halted (speed %.3f, turn %.4f before; %s; %ld halts so far)",
              (void *)e, *(uint32_t *)(e + ENT_ID), g_haltTag[k], sp, tn, (ro & 1) ? "roll-on was running" : "no roll-on", (long)n);
}
static uint64_t halt_step(void *chs)
{
    if (*(const uint32_t *)((uint8_t *)chs + CHS_OFF) & 1) halt_off((uint8_t *)chs);
    return g_haltOrig(chs);
}
/* one pass over .text for every pattern: match count and first match (mask 'x' = byte, '?' = any; first byte fixed) */
typedef struct { const uint8_t *pat; const char *mask; size_t n; int cnt; uint8_t *hit; } HaltPat;
static void halt_scan(HaltPat *t, int nt)
{
    uint16_t first[256] = { 0 };
    for (int j = 0; j < nt; j++) first[t[j].pat[0]] |= (uint16_t)(1u << j);
    uint8_t *end = g_text.p + g_text.n;
    for (uint8_t *p = g_text.p; p < end; p++)
        for (unsigned m = first[*p]; m; m &= m - 1) {
            HaltPat *q = &t[__builtin_ctz(m)];
            if ((size_t)(end - p) < q->n) continue;
            size_t i = 1;
            while (i < q->n && (q->mask[i] == '?' || p[i] == q->pat[i])) i++;
            if (i == q->n) { if (!q->cnt) q->hit = p; q->cnt++; }
        }
}
static void install_halt(void)
{
    /* move step head: push rdi ; sub rsp,100 ; mov rax,[rcx] ; mov rdi,rcx ; call [rax+280] ; test al,al ; jne */
    static const uint8_t head[] = { 0x40, 0x57, 0x48, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0xF9, 0xFF, 0x90, 0x80, 0x02, 0x00, 0x00, 0x84, 0xC0, 0x0F, 0x85 };
    static const char headm[] = "xxxxxxxxxxxxxxxxxxxxxxxxx";
    /* base tick +0xD: mov rcx,[rcx+10] ; ... ; mov eax,[rcx+1C0] ; shr eax,4 ; test al,1 ; jne ; cmp dword [rdi+64],0 ; jne ; movss xmm1,[rdi+830] */
    static const uint8_t tk[] = { 0x48, 0x8B, 0x49, 0x10, 0xF2, 0x0F, 0x10, 0x41, 0x74, 0xF2, 0x0F, 0x11, 0x87, 0x48, 0x08, 0x00, 0x00, 0x8B, 0x41, 0x7C, 0x89, 0x87, 0x50, 0x08, 0x00, 0x00,
        0x8B, 0x81, 0xC0, 0x01, 0x00, 0x00, 0xC1, 0xE8, 0x04, 0xA8, 0x01, 0x0F, 0x85, 0, 0, 0, 0, 0x83, 0x7F, 0x64, 0x00, 0x0F, 0x85, 0, 0, 0, 0, 0xF3, 0x0F, 0x10, 0x8F, 0x30, 0x08, 0x00, 0x00 };
    static const char tkm[] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx????xxxxxx????xxxxxxxx";
    /* base tick, chassis off: lea rcx,[rdi+3C0] ; test byte [rcx],1 ; je ; lea rsi,[rdi+8BC] ; mov edx,[rbx] ; test dl,1 ; jne (start the roll-on) */
    static const uint8_t of[] = { 0x48, 0x8D, 0x8F, 0xC0, 0x03, 0x00, 0x00, 0xF6, 0x01, 0x01, 0x74, 0, 0x48, 0x8D, 0xB7, 0xBC, 0x08, 0x00, 0x00, 0x8B, 0x13, 0xF6, 0xC2, 0x01, 0x0F, 0x85 };
    static const char ofm[] = "xxxxxxxxxxx?xxxxxxxxxxxxxx";
    /* {chassis_work}: mov rcx,[r8+DE0] ; cmp qword [rcx+10],0 ; je ; mov edx,[rcx+3C0] ; ... sete r8b (value 0) ; ... and edx,-2 ; or edx,r8d ; mov [rcx+3C0],edx */
    static const uint8_t cw[] = { 0x49, 0x8B, 0x88, 0xE0, 0x0D, 0x00, 0x00, 0x48, 0x83, 0x79, 0x10, 0x00, 0x74, 0, 0x8B, 0x91, 0xC0, 0x03, 0x00, 0x00, 0x45, 0x33, 0xC0, 0x44, 0x38, 0x40, 0x28,
        0x8B, 0xC2, 0x41, 0x0F, 0x94, 0xC0, 0x83, 0xE0, 0x01, 0x41, 0x3B, 0xC0, 0x74, 0, 0x48, 0x8B, 0x01, 0x83, 0xE2, 0xFE, 0x41, 0x0B, 0xD0, 0x89, 0x91, 0xC0, 0x03, 0x00, 0x00 };
    static const char cwm[] = "xxxxxxxxxxxxx?xxxxxxxxxxxxxxxxxxxxxxxxxx?xxxxxxxxxxxxxxx";
    /* vt[19] reset: movsd [rcx+20],xmm0 ; mov eax,[rip] ; mov [rcx+28],eax ; add rcx,5C ; call ; xor eax,eax ; mov [rbx+830],rax (speed + turn) */
    static const uint8_t rs[] = { 0xF2, 0x0F, 0x11, 0x41, 0x20, 0x8B, 0x05, 0, 0, 0, 0, 0x89, 0x41, 0x28, 0x48, 0x83, 0xC1, 0x5C, 0xE8, 0, 0, 0, 0, 0x33, 0xC0, 0x48, 0x89, 0x83, 0x30, 0x08, 0x00, 0x00 };
    static const char rsm[] = "xxxxxxx????xxxxxxxx????xxxxxxxxx";
    /* vt[53] ClearVelocity: movss xmm0..2,[rip] ; movss [rcx+20],xmm0 ; movss [rcx+24],xmm1 ; movss [rcx+28],xmm2 ; ret */
    static const uint8_t cv[] = { 0xF3, 0x0F, 0x10, 0x05, 0, 0, 0, 0, 0xF3, 0x0F, 0x10, 0x0D, 0, 0, 0, 0, 0xF3, 0x0F, 0x10, 0x15, 0, 0, 0, 0,
        0xF3, 0x0F, 0x11, 0x41, 0x20, 0xF3, 0x0F, 0x11, 0x49, 0x24, 0xF3, 0x0F, 0x11, 0x51, 0x28, 0xC3 };
    static const char cvm[] = "xxxx????xxxx????xxxx????xxxxxxxxxxxxxxxx";
    /* move step: movss xmm0,[rdi+830] ; xorps xmm8,xmm8 ; ucomiss xmm0,xmm8 ; jp ; jne  /  movss xmm0,[rdi+834] ; ucomiss ; jp ; jne  /  lea rbx,[rdi+8BC] ; test al,al ; jne ; test byte [rbx],1 ; jne */
    static const uint8_t sp[] = { 0xF3, 0x0F, 0x10, 0x87, 0x30, 0x08, 0x00, 0x00, 0x45, 0x0F, 0x57, 0xC0, 0x41, 0x0F, 0x2E, 0xC0, 0x7A, 0, 0x75 };
    static const char spm[] = "xxxxxxxxxxxxxxxxx?x";
    static const uint8_t tn[] = { 0xF3, 0x0F, 0x10, 0x87, 0x34, 0x08, 0x00, 0x00, 0x41, 0x0F, 0x2E, 0xC0, 0x7A, 0, 0x75 };
    static const char tnm[] = "xxxxxxxxxxxxx?x";
    static const uint8_t ro[] = { 0x48, 0x8D, 0x9F, 0xBC, 0x08, 0x00, 0x00, 0x84, 0xC0, 0x75, 0, 0xF6, 0x03, 0x01, 0x75 };
    static const char rom[] = "xxxxxxxxxx?xxxx";
    _Static_assert(sizeof headm - 1 == sizeof head && sizeof tkm - 1 == sizeof tk && sizeof ofm - 1 == sizeof of && sizeof cwm - 1 == sizeof cw && sizeof rsm - 1 == sizeof rs, "mask");
    _Static_assert(sizeof cvm - 1 == sizeof cv && sizeof spm - 1 == sizeof sp && sizeof tnm - 1 == sizeof tn && sizeof rom - 1 == sizeof ro, "mask");
    if (!g_halt) { logf_("chassis halt                   off (ini: chassis_halt=0)"); return; }
    g_haltTagN = 0;
    for (const char *s = g_haltTagStr; *s && g_haltTagN < HALT_TAGS; ) {        /* comma list, at most 8 words of at most 47 characters */
        while (*s == ',' || *s == ' ' || *s == '\t') s++;
        size_t n = 0;
        while (s[n] && s[n] != ',') n++;
        size_t t = n;
        while (t && (s[t - 1] == ' ' || s[t - 1] == '\t')) t--;
        if (t && t < sizeof g_haltTag[0]) { memcpy(g_haltTag[g_haltTagN], s, t); g_haltTag[g_haltTagN][t] = 0; g_haltTagN++; }
        else if (t) logf_("chassis halt: tag \"%.*s...\" is longer than 47 characters - skipped", 20, s);
        s += n;
    }
    if (!g_haltTagN) { logf_("chassis halt                   OFF (chassis_halt_tags is empty)"); return; }
    if (!o_entTags) { logf_("chassis halt                   OFF (no entity tag offset)"); return; }
    void **vt = find_vtable_rtti(".?AVeChassisTrack@Actor@@");
    int nvt = 0;
    if (vt) for (size_t j = 0; j + 8 <= g_rdata.n; j += 8) if (*(void **)(g_rdata.p + j) == vt[-1]) nvt++;
    if (nvt != 1) { logf_("chassis halt                   OFF (eChassisTrack vtable: %d found, want 1)", nvt); return; }
    uint8_t *fn = (uint8_t *)vt[CHS_SLOT];
    HaltPat ps[] = { { head, headm, sizeof head, 0, NULL }, { tk, tkm, sizeof tk, 0, NULL }, { of, ofm, sizeof of, 0, NULL }, { cw, cwm, sizeof cw, 0, NULL },
                     { rs, rsm, sizeof rs, 0, NULL }, { cv, cvm, sizeof cv, 0, NULL }, { sp, spm, sizeof sp, 0, NULL }, { tn, tnm, sizeof tn, 0, NULL }, { ro, rom, sizeof ro, 0, NULL } };
    if (in_text(fn)) halt_scan(ps, (int)(sizeof ps / sizeof ps[0]));
    if (!in_text(fn) || memcmp(fn, head, sizeof head) || ps[0].cnt != 1 || ps[0].hit != fn) {
        logf_("chassis halt                   OFF (eChassisTrack vt[%d] exe+0x%llX is not the move step)", CHS_SLOT, EXE_OFF(fn)); return;
    }
    uint32_t mrva = func_of(fn);
    int cT = ps[1].cnt, cO = ps[2].cnt, cC = ps[3].cnt, cR = ps[4].cnt, cV = ps[5].cnt, cS = ps[6].cnt, cN = ps[7].cnt, cB = ps[8].cnt;
    uint8_t *hT = ps[1].hit, *hO = ps[2].hit, *hC = ps[3].hit, *hR = ps[4].hit, *hV = ps[5].hit, *hS = ps[6].hit, *hN = ps[7].hit, *hB = ps[8].hit;
    uint32_t trva = cT == 1 ? func_of(hT) : 0;
    const char *why = NULL;
    if (cT != 1 || !trva || hT != g_base + trva + 0xD) why = "base tick (+0x1C0 / +0x64 / +0x830)";
    else if (cO != 1 || func_of(hO) != trva) why = "base tick chassis-off branch (+0x3C0 bit0 / +0x8BC bit0)";
    else if (cC != 1) why = "chassis_work handler (+0xDE0 / +0x10 / +0x3C0 bit0)";
    else if (cR != 1 || !in_text(vt[19]) || func_of(hR) != func_of(vt[19])) why = "vt[19] reset (+0x20..+0x28, +0x830 / +0x834)";
    else if (cV != 1 || hV != (uint8_t *)vt[53]) why = "vt[53] ClearVelocity (+0x20 / +0x24 / +0x28)";
    else if (cS != 1 || !mrva || func_of(hS) != mrva) why = "move step speed test (+0x830)";
    else if (cN != 1 || func_of(hN) != mrva) why = "move step turn test (+0x834)";
    else if (cB != 1 || func_of(hB) != mrva) why = "move step roll-on test (+0x8BC bit0)";
    if (why) { logf_("chassis halt                   OFF (%s not recognised: matches %d/%d/%d/%d/%d/%d/%d/%d)", why, cT, cO, cC, cR, cV, cS, cN, cB); return; }
    g_vtTrack = vt;
    if (!core_patch_ptr(CORE_MOD_CHASE, "melee chassis halt slot", vt + CHS_SLOT, fn, (void *)halt_step, (void **)&g_haltOrig)) {
        logf_("chassis halt                   OFF (slot not written)"); return;
    }
    char tags[HALT_TAGS * 50]; size_t tl = 0; tags[0] = 0;
    for (int k = 0; k < g_haltTagN; k++) tl += (size_t)snprintf(tags + tl, sizeof tags - tl, "%s%s", k ? "," : "", g_haltTag[k]);
    logf_("chassis halt                   ON (eChassisTrack vtable exe+0x%llX slot %d move step exe+0x%llX; base tick exe+0x%llX, chassis_work exe+0x%llX, vt[19] exe+0x%llX, vt[53] exe+0x%llX; tags %s): a walker whose chassis is switched off with one of these tags stops at once",
          EXE_OFF(vt), CHS_SLOT, EXE_OFF(fn), EXE_OFF(g_base + trva), EXE_OFF(hC), EXE_OFF(vt[19]), EXE_OFF(vt[53]), tags);
}

static int install_vehicle(void)
{
    InitializeCriticalSection(&g_cs);
    if (!vt_hook(g_vtMoveTask, 0, (void *)mt_dtor, (void **)&g_mtDtorOrig, "vt eMoveTask[0] dtor")) { logf_("vehicle: eMoveTask dtor not hooked"); return 0; }   /* gem_melee: registry names, + expect */
    if (!vt_hook(g_vtMoveTask, 19, (void *)mt_update, (void **)&g_mtUpdateOrig, "vt eMoveTask[19] Update")) { logf_("vehicle: eMoveTask Update not hooked"); return 0; }
    if (!redirect_call(g_apSite, (void *)ap_move, (void **)&g_moveCircleOrig, "approach move order", (void *)g_moveCircle)) return 0;
    if (!vt_hook(g_vtVsRoot, 3, (void *)vs_tick, (void **)&g_vsTickOrig, "vt eVS_Root[3] tick")) { logf_("vehicle: eVS_Root tick not hooked"); return 0; }
    return 1;
}
/* ------------------------------------------------------------------------------------ */
/* gem_melee API (src/core/core.h): read-only views of what the finders found           */
int chase_layout(uint32_t *weap_item, uint32_t *tag_beg, uint32_t *tag_end)
{ if (!g_okWeapons) return 0; *weap_item = o_weapItem; *tag_beg = o_itemTagBeg; *tag_end = o_itemTagEnd; return 1; }
void *chase_clock_ptr(void) { return (void *)g_simTime; }
void *chase_ceasefire_fn(void) { return (void *)g_clearTarget; }
uint32_t chase_enttags_off(void) { return o_entTags; }
int chase_status(void) { return (g_okVehicle ? 1 : 0) | (g_okClose ? 2 : 0) | (g_okPriority ? 4 : 0) | (g_okHold ? 8 : 0); }
#endif /* FX_TEST */
