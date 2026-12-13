/* GEM Fauna - offline test of the crush rule (0.14.1) and of the direct-control simulation (0.14.2), src/fx/contact.c
 * Builds the real contact.c and fauna.c against a fake engine: obstacle types and pather profiles laid out like the
 * engine's two vectors (types 0x40 bytes: name, flags +0x20, costs +0x28; profiles 0xF8 bytes: name, flags +0xF0),
 * fake entities, volumes and contact pairs. Checks
 *   1. crush_answer = the engine's {if can_crush}: cost of the object's obstacle type for the fauna's pather class
 *      below 100000, or BattleCrusher on a flag_crush_in_battle type; never with the object flags 0x18000
 *   2. the direct-control collision step (fx_vol_hit): soldiers and crushable objects are walked into, an object the
 *      class cannot crush is left to the engine's volume test (push-back); fauna_dc_crush_objects 0 / 1 / 2
 *   3. the crush log (fx_pair -> crush_note): one line per object, class and stage, with the volume verdict
 *   4. the collision step as a whole (fx_push_step: which steps mark the fauna for the volume test, fauna_dc_pather=off)
 *      and the hooks' originals: install_contact, install_ally_filter and install_dc_trace give each redirect the
 *      hook's own original to fill before the call is changed (0.14.8)
 *   6. contact trace (0.14.4, 0.14.5): which candidates get a line (trace_want; 0.14.5: a fauna on either side,
 *      soldiers under AI too, the events / ally-filter counts of the traced pair), the outcome a line reports for each way the
 *      engine's handler can end (trace_cand, fx_vol_step), one line per entity and outcome, the engine's handler
 *      still called exactly once
 *   7. keep collider (0.14.6): the foot chassis' control-mode handler replaces a unit's collider profile; a fauna
 *      gets its own back (fx_foot_control), a soldier does not; the profile names in the log and in the trace line
 *   (0.14.8: the sections of the 0.14.2 simulation switch and the 0.14.3 hand-over went with that code; 5 is unused.)
 * The cost numbers are the mod's (set/registry/obstacles.reg, Dec 2026).
 * build + run: any gcc/clang, also zig cc for Windows:
 *   cc -I src -o out/crush_rule_test tests/crush_rule_test.c && out/crush_rule_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ---- the engine bindings contact.c / fauna.c use (same layout as src/fx/core.c, engine.c, sprint.c) */
static char g_log[64][1536]; static int g_logN;
static void logf_(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    if (g_logN < 64) vsnprintf(g_log[g_logN++], sizeof g_log[0], fmt, ap);
    va_end(ap);
}
static uint8_t *g_base;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static int in_text(const void *a) { (void)a; return 0; }
static int is_code(const void *a) { (void)a; return 0; }     /* 0.14.7: the vtable walks of find_dc_ram / find_keep_collider - not run here, the offline check runs them on the exes */
static int in_data(const void *a) { (void)a; return 0; }
static int in_rdata(const void *a) { (void)a; return 0; }
static uint32_t g_entDefOff = 0x548;
#define ENT_FLAGS 0x30
typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
#define TAG_SIZE 0x60
#define TAG_NAME 0x40
static uint32_t g_propBegOff = 0x330, g_propEndOff = 0x338;
static uint32_t g_actorOff, g_vitOff; static int g_okVit;
static void **g_vtVitality;
static uint32_t g_stamMaxOff, g_stamCurOff, g_stamIncOff, g_stamLimitsOff; static int g_stamBlockOk, g_stamDefaultKnown, g_wantStaminaBar = 1; static float g_stamDefaultMax;
#define STAM_INC_N 20                                         /* 0.14.8: fauna.c's stamina rule (engine.c globals) */
typedef uint32_t DWORD;
static DWORD GetCurrentThreadId(void) { return 1; }
static unsigned long long g_clock = 1000;
static unsigned long long GetTickCount64(void) { return g_clock; }
static uint64_t name_id(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h | 1; }
/* finder / patch helpers contact.c references (the finders are not run here: tests/run_offline_check does that) */
static uint8_t *find_bytes(uint8_t *p, size_t n, const uint8_t *pat, size_t m) { (void)p; (void)n; (void)pat; (void)m; return NULL; }
static uint8_t *next_call(uint8_t *p, size_t w, uint8_t **site) { (void)p; (void)w; (void)site; return NULL; }
static int calls_to(uint8_t *fn, uint8_t **sites, int max) { (void)fn; (void)sites; (void)max; return 0; }
static uint32_t func_of(uint8_t *p) { (void)p; return 0; }
static void **find_vtable_rtti(const char *d) { (void)d; return NULL; }
/* redirect_call as patch.c: the original into *orig first, then the call is changed. g_redirOk = 0: it fails. Section 4
   checks which pointer each installer hands it (g_redirPtr). */
static int g_redirOk, g_redirN; static void *g_redirTarget; static void **g_redirPtr[8];
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what)
{
    (void)e8; (void)fn; (void)what;
    if (!g_redirOk) return 0;
    if (orig) *orig = g_redirTarget;
    if (g_redirN < 8) g_redirPtr[g_redirN] = orig;
    g_redirN++;
    return 1;
}
static int vt_hook(void **vt, int slot, void *fn, void **orig) { *orig = vt[slot]; vt[slot] = fn; return 1; }      /* as patch.c: orig first */
/* sprint.c: the foot chassis */
static void **g_vtFoot; static uint32_t g_footManualOff = 0x18, g_footEntOff = 0x10, g_entChassisOff = 0xDE0;
static uint8_t *g_footFaunaRet;                               /* section 5: the fauna the fake chassis belongs to */
static uint8_t *foot_fauna(void *ch) { (void)ch; return g_footFaunaRet; }

#include "fx/fauna.c"
#include "fx/contact.c"

/* ---- the fake engine */
#define F_ACTOR 2
#define F_HUMAN 4
#define F_VEH   8
typedef struct { uint8_t b[0x1000]; } FakeEnt;
typedef struct { uint8_t b[0x600]; } FakeDef;
static FakeDef *make_def(const char **props, int n)
{
    FakeDef *d = calloc(1, sizeof *d);
    uint8_t *v = calloc(n ? n : 1, TAG_SIZE);
    for (int i = 0; i < n; i++) {
        *(uint64_t *)(v + i * TAG_SIZE) = name_id(props[i]);
        MsString *s = (MsString *)(v + i * TAG_SIZE + TAG_NAME); size_t l = strlen(props[i]);
        s->size = l; if (l > 15) { s->cap = l; s->u.ptr = strdup(props[i]); } else { s->cap = 15; memcpy(s->u.buf, props[i], l); }
    }
    *(uint8_t **)(d->b + g_propBegOff) = v; *(uint8_t **)(d->b + g_propEndOff) = v + n * TAG_SIZE;
    return d;
}
#define DEF(...) make_def((const char *[]){ __VA_ARGS__ }, (int)(sizeof((const char *[]){ __VA_ARGS__ }) / sizeof(char *)))
static uint8_t g_chassisDc[0x40], g_chassisAi[0x40];
static FakeEnt *make_ent(FakeDef *d, uint8_t flags, unsigned patherClass, unsigned obstType, int dc)
{
    FakeEnt *e = calloc(1, sizeof *e);
    e->b[ENT_FLAGS] = flags;
    *(FakeDef **)(e->b + g_entDefOff) = d;
    e->b[g_entPatherOff] = (uint8_t)patherClass; e->b[g_entObstOff] = (uint8_t)obstType;
    if (flags & F_ACTOR) *(uint8_t **)(e->b + g_pairChassisOff) = dc ? g_chassisDc : g_chassisAi;
    return e;
}
static void set_str(MsString *s, const char *t)
{
    size_t l = strlen(t); s->size = l;
    if (l > 15) { s->cap = l; s->u.ptr = strdup(t); } else { s->cap = 15; memcpy(s->u.buf, t, l + 1); }
}
/* pather classes (index = order in set/pather.set) and obstacle types (index = order in obstacles.reg); only the
   classes the test uses carry real numbers */
enum { C_HUMAN = 1, C_FAUNA_SMALL = 23, C_CREATURE_MED = 39, C_CREATURE_HUGE = 41, C_CRUSHER = 42, N_CLASS = 44 };
enum { T_FAUNA, T_TANK, T_UNBREAKABLE, T_TREE, T_BUILDING, T_BUILDING_VAULT, T_CONSTRUCTION, T_STUFF, T_BATTLE, T_NOCOST, T_SHORT, N_TYPE };
static uint8_t g_types[N_TYPE * 0x40], g_profiles[N_CLASS * 0xF8];
static uint8_t *g_typeVec[2], *g_profVec[2];
#define B 100000.0f                                           /* "blocked": -1 in the file */
static void add_type(int t, const char *name, uint32_t flags, float human, float faunaSmall, float creatureMed, float creatureHuge)
{
    uint8_t *ty = g_types + t * 0x40;
    set_str((MsString *)ty, name);
    *(uint32_t *)(ty + 0x20) = flags;
    float *c = malloc(N_CLASS * sizeof *c);
    for (int i = 0; i < N_CLASS; i++) c[i] = B;
    c[C_HUMAN] = human; c[C_FAUNA_SMALL] = faunaSmall; c[C_CREATURE_MED] = creatureMed; c[C_CREATURE_HUGE] = creatureHuge;
    *(float **)(ty + 0x28) = c; *(float **)(ty + 0x30) = c + N_CLASS; *(float **)(ty + 0x38) = c + N_CLASS;
}
static void fake_engine(void)
{
    static const char *names[N_CLASS] = { [C_HUMAN] = "human", [C_FAUNA_SMALL] = "fauna_small", [C_CREATURE_MED] = "creature_med",
                                          [C_CREATURE_HUGE] = "creature_huge", [C_CRUSHER] = "battle_crusher_profile_with_a_long_name" };
    for (int i = 0; i < N_CLASS; i++) set_str((MsString *)(g_profiles + i * 0xF8), names[i] ? names[i] : "other");
    *(uint32_t *)(g_profiles + C_CRUSHER * 0xF8 + 0xF0) = 0x10;                 /* BattleCrusher */
    *(uint32_t *)(g_profiles + C_HUMAN * 0xF8 + 0xF0) = 4 | 8;                  /* Human, CanVault */
    add_type(T_FAUNA,          "fauna",              0,  B,   B,   15,  15);
    add_type(T_TANK,           "tank",               0,  B,   B,   B,   B);
    add_type(T_UNBREAKABLE,    "unbreakable",        0,  B,   B,   B,   B);
    add_type(T_TREE,           "tree",               1,  B,   250, 0,   0);
    add_type(T_BUILDING,       "building",           1,  B,   250, 300, 100);
    add_type(T_BUILDING_VAULT, "building_vaultable", 0x11, 5, B,   250, 100);
    add_type(T_CONSTRUCTION,   "construction",       1,  B,   50,  30,  0);
    add_type(T_STUFF,          "stuff",              1,  B,   15,  15,  0);
    add_type(T_BATTLE,         "crush_in_battle",    4,  B,   B,   B,   B);     /* flag_crush_in_battle */
    add_type(T_NOCOST,         "no_cost_table",      0,  B,   B,   B,   B);
    *(float **)(g_types + T_NOCOST * 0x40 + 0x28) = NULL;
    add_type(T_SHORT,          "short_cost_table",   0,  B,   0,   0,   0);
    *(float **)(g_types + T_SHORT * 0x40 + 0x30) = *(float **)(g_types + T_SHORT * 0x40 + 0x28) + 30;   /* 30 classes only */
    g_typeVec[0] = g_types; g_typeVec[1] = g_types + sizeof g_types;
    g_profVec[0] = g_profiles; g_profVec[1] = g_profiles + sizeof g_profiles;
    g_obstTypes = g_typeVec; g_pathProfiles = g_profVec;
    g_entObstOff = 0xA3A; g_entCrushFlagsOff = 0x1C0; g_profFlagsOff = 0xF0; g_typeFlagsOff = 0x20; g_typeCostOff = 0x28; g_profStride = 0xF8;
    g_okCrushInfo = 1; g_pairVolFlags = 1;
}

static int g_fail, g_n;
static void ok_(int ok, const char *fmt, ...)
{
    char what[400]; va_list ap; va_start(ap, fmt); vsnprintf(what, sizeof what, fmt, ap); va_end(ap);
    g_n++; if (!ok) g_fail++;
    printf("  %-4s %s\n", ok ? "OK" : "FAIL", what);
}
static void answer(const char *what, FakeEnt *fauna, FakeEnt *obj, int want, const char *textHas)
{
    CrushInfo ci; char v[300];
    int got = crush_answer(fauna->b, obj->b, &ci);
    crush_text(&ci, got, v, sizeof v);
    int ok = got == want && (!textHas || strstr(v, textHas));
    g_n++; if (!ok) g_fail++;
    printf("  %-4s %-58s -> %-7s | %s\n", ok ? "OK" : "FAIL", what, got > 0 ? "YES" : got ? "unknown" : "NO", v);
}
/* the collision step's volume test */
static int g_engineVolCalls;
static uint8_t fake_vol_hit(void *ctx, void *shape, void *probe, void *xform, void *out) { (void)ctx; (void)shape; (void)probe; (void)xform; (void)out; g_engineVolCalls++; return 1; }
static uint8_t *make_vol(FakeEnt *owner, uint32_t able, uint8_t state)
{
    uint8_t *v = calloc(1, 0x100);
    *(uint8_t **)(v + VOL_OWNER) = owner->b; *(uint32_t *)(v + VOL_ABLE) = able; v[VOL_STATE] = state;
    return v;
}
static void step(const char *what, FakeEnt *fauna, FakeEnt *owner, int wantPushBack)
{
    uint8_t *vol = make_vol(owner, 0x20, 0);
    int calls = g_engineVolCalls;
    g_pushFauna = fauna ? fauna->b : NULL; g_pushTid = GetCurrentThreadId();
    int r = fx_vol_hit(NULL, NULL, NULL, vol + g_volXformOff, NULL);
    g_pushFauna = NULL; g_pushTid = 0;
    int asked = g_engineVolCalls - calls;
    int ok = r == wantPushBack && asked == wantPushBack;       /* the engine's test runs exactly when the wrapper does not answer itself */
    g_n++; if (!ok) g_fail++;
    printf("  %-4s %-86s -> %s\n", ok ? "OK" : "FAIL", what, r ? "push-back (engine test)" : "walks into it");
}
static int g_pairCalls;
static void fake_pair(void *pair) { (void)pair; g_pairCalls++; }
static void touch(FakeEnt *a, FakeEnt *b, uint32_t ableA, uint8_t stateA, uint32_t ableB, uint8_t stateB)
{
    uint8_t pair[0x100] = { 0 };
    ((uint8_t **)pair)[0] = a->b; ((uint8_t **)pair)[1] = b->b;
    *(uint8_t **)(pair + PAIR_VOL_A) = make_vol(a, ableA, stateA); *(uint8_t **)(pair + PAIR_VOL_B) = make_vol(b, ableB, stateB);
    fx_pair(pair);
}
static int log_has(int from, const char *a, const char *b)
{
    for (int i = from; i < g_logN; i++) if (strstr(g_log[i], a) && (!b || strstr(g_log[i], b))) return 1;
    return 0;
}
static int log_count(int from, const char *a) { int n = 0; for (int i = from; i < g_logN; i++) if (strstr(g_log[i], a)) n++; return n; }

/* ---- section 4 fakes: the engine's collision step, as fx_push_step calls it */
static uint8_t *g_seenFauna; static int g_seenTidOk, g_push4Calls;
static void *fake_push_step4(void *ch, void *dir, void *target, void *out, uint64_t a5, uint64_t a6)
{
    (void)ch; (void)target; (void)out; (void)a5; (void)a6;
    g_push4Calls++; g_seenFauna = g_pushFauna; g_seenTidOk = g_pushTid == GetCurrentThreadId();
    return dir;
}

/* ---- section 6 fakes: the engine's collider filter, its volume step, a candidate handler that may build a pair */
static int g_tYes[2], g_tCalls;                       /* answer for (fauna, other) and (other, fauna) */
static const uint8_t *g_tFauna;
static char fake_colT(const void *a, const void *b) { (void)b; g_tCalls++; return (char)g_tYes[a == g_tFauna ? 0 : 1]; }
static int g_volStepCalls, g_stepPairCalls; static float g_stepRel[3]; static uint8_t g_stepMan[4];
static uint8_t *g_stepVolA, *g_stepVolB;                /* 0.14.5: the two volumes the pair function is called for */
static void fake_vol_step(void *pair)
{
    g_volStepCalls++;
    *(uint8_t **)((uint8_t *)pair + PAIR_VOL_A) = g_stepVolA; *(uint8_t **)((uint8_t *)pair + PAIR_VOL_B) = g_stepVolB;
    memcpy((uint8_t *)pair + PAIR_REL_VEL, g_stepRel, sizeof g_stepRel); memcpy((uint8_t *)pair + PAIR_MANUAL, g_stepMan, sizeof g_stepMan);
    for (int i = 0; i < g_stepPairCalls; i++) fx_pair(pair);
}
static int g_s6Build, g_s6CandCalls;                  /* does the engine's handler get as far as a contact pair */
static void fake_cand6(void *a, void *cand)
{
    g_s6CandCalls++;
    if (!g_s6Build) return;
    uint8_t pair[0x100] = { 0 }; uint8_t *h = *(uint8_t **)((uint8_t *)cand + 8);
    ((uint8_t **)pair)[0] = a; ((uint8_t **)pair)[1] = *(uint8_t **)(h + g_candEntOff);
    fx_vol_step(pair);
}
typedef struct { int32_t kind, sub; uint8_t *h; } Cand6;
static uint8_t g_h6[8][0x100];
static Cand6 cand6(int i, FakeEnt *other, int kind) { memset(g_h6[i], 0, sizeof g_h6[i]); *(uint8_t **)(g_h6[i] + g_candEntOff) = other->b; Cand6 c = { kind, 0, g_h6[i] }; return c; }
static void give_vols(FakeEnt *e, int usable, int off, int noContact)
{
    static const uint8_t *lists[16][12]; static int nl;
    const uint8_t **l = lists[nl++ % 16]; int n = 0;
    for (int i = 0; i < usable; i++) l[n++] = make_vol(e, i & 1 ? 0x20 : 0x08, 0);     /* contact or touch */
    for (int i = 0; i < off; i++) l[n++] = make_vol(e, 0x20, 0x20);                     /* switched off */
    for (int i = 0; i < noContact; i++) l[n++] = make_vol(e, 0x200, 0);                 /* neither contact nor touch */
    *(const uint8_t ***)(e->b + g_entVolsOff) = l; *(const uint8_t ***)(e->b + g_entVolsOff + 8) = l + n;
}

/* ---- section 7 fakes: the engine's control-mode handler of the foot chassis: writes a collider profile to the unit */
static uint8_t *g_fcEnt; static void *g_fcSet; static int g_fcCalls;
static void fake_foot_control(void *ch) { (void)ch; g_fcCalls++; if (g_fcEnt) *(void **)(g_fcEnt + g_keepColOff) = g_fcSet; }
static uint8_t *make_profile(const char *name)
{
    uint8_t *p = calloc(1, 0x88);
    set_str((MsString *)(p + TAG_NAME), name);
    return p;
}

int main(void)
{
    g_okFauna = 1; *(uint64_t *)g_tagFaunaBuf = name_id("fauna_main");
    g_entPatherOff = 0xDB4; g_pairChassisOff = 0xDE0; g_chManualOff = 0x18; g_volXformOff = 0x58;
    *(int32_t *)(g_chassisDc + 0x18) = 1;
    g_volHitOrig = fake_vol_hit; g_pairOrig = fake_pair;
    fake_engine();

    FakeDef *dFauna = DEF("vehicle", "fauna_mm", "nocover", "flesh", "fauna_main", "FSM_common", "fauna_size2");
    FakeEnt *small = make_ent(dFauna, F_ACTOR | F_VEH, C_FAUNA_SMALL, T_FAUNA, 1);
    FakeEnt *med   = make_ent(DEF("vehicle", "fauna_main", "fauna_size5"), F_ACTOR | F_VEH, C_CREATURE_MED, T_TANK, 1);
    FakeEnt *huge  = make_ent(DEF("vehicle", "fauna_main", "fauna_size7"), F_ACTOR | F_VEH, C_CREATURE_HUGE, T_TANK, 1);
    FakeEnt *crusher = make_ent(DEF("vehicle", "fauna_main"), F_ACTOR | F_VEH, C_CRUSHER, T_TANK, 1);
    FakeEnt *medAi = make_ent(DEF("vehicle", "fauna_main", "fauna_size5", "ai"), F_ACTOR | F_VEH, C_CREATURE_MED, T_TANK, 0);
    FakeEnt *far   = make_ent(DEF("vehicle", "fauna_main", "x"), F_ACTOR | F_VEH, 200, T_TANK, 1);          /* a class number past the tables */
    FakeEnt *fence = make_ent(DEF("construction", "fence", "wood"), 0, 0, T_CONSTRUCTION, 0);
    FakeEnt *wall  = make_ent(DEF("construction", "unbreakable_wall_with_a_rather_long_prop_name"), 0, 0, T_UNBREAKABLE, 0);
    FakeEnt *tree  = make_ent(DEF("tree"), 0, 0, T_TREE, 0);
    FakeEnt *house = make_ent(DEF("building"), 0, 0, T_BUILDING, 0);
    FakeEnt *hut   = make_ent(DEF("building", "vaultable"), 0, 0, T_BUILDING_VAULT, 0);
    FakeEnt *crate = make_ent(DEF("stuff"), 0, 0, T_STUFF, 0);
    FakeEnt *wreck = make_ent(DEF("vehicle", "tank"), 0, 0, T_TANK, 0);                          /* a dead tank is no actor any more */
    FakeEnt *gate  = make_ent(DEF("construction", "gate"), 0, 0, T_BATTLE, 0);
    FakeEnt *fenceLocked = make_ent(DEF("construction", "fence"), 0, 0, T_CONSTRUCTION, 0); *(uint32_t *)(fenceLocked->b + 0x1C0) = 0x8000;
    FakeEnt *fenceLocked2 = make_ent(DEF("construction", "fence"), 0, 0, T_CONSTRUCTION, 0); *(uint32_t *)(fenceLocked2->b + 0x1C0) = 0x10000 | 0x40;
    FakeEnt *fenceOther = make_ent(DEF("construction", "fence"), 0, 0, T_CONSTRUCTION, 0); *(uint32_t *)(fenceOther->b + 0x1C0) = 0x4000 | 0x20000;
    FakeEnt *odd   = make_ent(DEF("odd"), 0, 0, 77, 0);                                          /* a type id past the list */
    FakeEnt *nocost = make_ent(DEF("odd"), 0, 0, T_NOCOST, 0);
    FakeEnt *shortc = make_ent(DEF("odd"), 0, 0, T_SHORT, 0);
    FakeEnt *nodef = make_ent(NULL, 0, 0, T_CONSTRUCTION, 0);
    FakeEnt *soldier = make_ent(DEF("human"), F_ACTOR | F_HUMAN, C_HUMAN, 0, 0);
    FakeEnt *tank  = make_ent(DEF("vehicle", "tank"), F_ACTOR | F_VEH, 5, T_TANK, 0);

    printf("1. the can_crush rule (crush_answer)\n");
    answer("fauna_small on a fence (construction 50)", small, fence, 1, "cost 50 for pather class 23 \"fauna_small\"");
    answer("creature_med on a fence (construction 30)", med, fence, 1, "\"construction\": cost 30 for pather class 39 \"creature_med\"");
    answer("creature_huge on a fence (construction 0)", huge, fence, 1, "cost 0 ");
    answer("fauna_small on an unbreakable wall", small, wall, 0, "blocked (-1)");
    answer("creature_huge on an unbreakable wall", huge, wall, 0, "no way through");
    answer("fauna_small on a tree (250)", small, tree, 1, "cost 250");
    answer("fauna_small on a building (250)", small, house, 1, NULL);
    answer("fauna_small on a vaultable building (blocked)", small, hut, 0, "\"building_vaultable\": blocked");
    answer("creature_med on a vaultable building (250)", med, hut, 1, NULL);
    answer("creature_med on a tank wreck", med, wreck, 0, "\"tank\"");
    answer("creature_med on another fauna's obstacle type (15)", med, small, 1, "\"fauna\": cost 15");
    answer("fauna_small on a fauna obstacle type (blocked)", small, small, 0, NULL);
    answer("creature_med on a crush_in_battle gate (blocked, no BattleCrusher)", med, gate, 0, NULL);
    answer("BattleCrusher profile on a crush_in_battle gate", crusher, gate, 1, "BattleCrusher on a flag_crush_in_battle type");
    answer("BattleCrusher profile on an unbreakable wall (type without the flag)", crusher, wall, 0, NULL);
    answer("creature_med on a fence carrying flag 0x8000", med, fenceLocked, 0, "flag that refuses");
    answer("creature_med on a fence carrying flag 0x10000", med, fenceLocked2, 0, "flag that refuses");
    answer("creature_med on a fence carrying other flags only", med, fenceOther, 1, NULL);
    answer("BattleCrusher on a refused crush_in_battle gate", crusher, (*(uint32_t *)(gate->b + 0x1C0) = 0x8000, gate), 0, "flag that refuses");
    *(uint32_t *)(gate->b + 0x1C0) = 0;
    answer("obstacle type id past the engine's list", med, odd, -1, "unknown");
    answer("type without a cost table", med, nocost, -1, "unknown");
    answer("cost table shorter than the class number", med, shortc, -1, "unknown");
    answer("same type, a class inside the short table", small, shortc, 1, NULL);
    answer("class number past every table", far, fence, -1, "unknown");
    g_pathProfiles = NULL;
    answer("profiles not readable: plain cost still answers", med, fence, 1, "pather class 39 \"\"");
    answer("profiles not readable: blocked crush_in_battle type -> unknown", crusher, gate, -1, "unknown");
    answer("profiles not readable: blocked plain type -> no", med, wall, 0, NULL);
    g_pathProfiles = g_profVec;
    {   /* a vector that does not look like one must never be indexed */
        uint8_t *bad[2] = { g_types, g_types + sizeof g_types - 8 };
        g_obstTypes = bad; answer("types vector with a broken size", med, fence, -1, "unknown");
        uint8_t *empty[2] = { g_types, g_types };
        g_obstTypes = empty; answer("empty types vector", med, fence, -1, "unknown");
        g_obstTypes = g_typeVec;
    }

    printf("2. the direct-control collision step (fx_vol_hit); the engine's own volume test says \"overlap\"\n");
    printf(" fauna_dc_crush_objects=1 (default): by pather class\n");
    g_contactObjects = 1;
    step("creature_med, a soldier", med, soldier, 0);
    step("creature_med, a fence its class can crush", med, fence, 0);
    step("creature_med, an unbreakable wall", med, wall, 1);
    step("creature_med, a tank wreck", med, wreck, 1);
    step("creature_med, a vaultable building (250)", med, hut, 0);
    step("fauna_small, a vaultable building (blocked for it)", small, hut, 1);
    step("fauna_small, a crate (stuff 15)", small, crate, 0);
    step("creature_med, a fence with the refusing flag", med, fenceLocked, 1);
    step("creature_med, an object whose type is not readable (kept as before: walked into)", med, odd, 0);
    step("creature_med, a live tank (an actor: always the engine's test)", med, tank, 1);
    step("creature_med, another fauna (an actor)", med, small, 1);
    step("creature_med, its own volume", med, med, 1);
    step("BattleCrusher profile, a crush_in_battle gate", crusher, gate, 0);
    step("no fauna step running (a soldier's own collision step), a fence", NULL, fence, 1);
    printf(" fauna_dc_crush_objects=2: 0.14.8 reads it as 1 (the \"every object\" mode is gone)\n");
    g_contactObjects = 2;
    step("creature_med, an unbreakable wall: pushed back, as with 1", med, wall, 1);
    step("creature_med, a fence", med, fence, 0);
    step("creature_med, a soldier", med, soldier, 0);
    step("creature_med, a live tank", med, tank, 1);
    printf(" fauna_dc_crush_objects=0: soldiers only\n");
    g_contactObjects = 0;
    step("creature_med, a fence", med, fence, 1);
    step("creature_med, a soldier", med, soldier, 0);
    printf(" fauna_dc_crush_objects=1, the can_crush rule not recognised: every object (and the start-up line says so)\n");
    g_contactObjects = 1; g_okCrushInfo = 0;
    step("creature_med, an unbreakable wall", med, wall, 0);
    g_okCrushInfo = 1;
    {
        int a = log_has(0, "is let into object", "\"construction\": cost 30 for pather class 39 \"creature_med\" -> can_crush YES");
        int b = log_has(0, "is stopped by object", "\"unbreakable\": blocked (-1) for pather class 39 \"creature_med\" -> can_crush NO");
        int c = log_has(0, "pushed back by object", "its pather class cannot crush it");
        int d = log_has(0, "is stopped by object", "props: construction unbreakable_wall_with_a_rather_long_prop_name");
        ok_(a, "log: the fence is reported as let in, with type, cost, class and the answer");
        ok_(b && d, "log: the wall is reported as stopping the fauna, with its props");
        ok_(c, "log: the push-back line names the reason");
    }

    printf("3. the crush log from the physics contact pair (fx_pair)\n");
    int from = g_logN, calls = g_pairCalls;
    touch(med, tree, 0x20, 0, 0x20, 0);
    touch(tree, med, 0x20, 0, 0x20, 0);                           /* same two, other order: no second line */
    touch(med, tree, 0x20, 0, 0x20, 0);
    ok_(g_pairCalls == calls + 3, "every pair still reaches the engine's pair function");
    ok_(log_count(from, "crush: ") == 1, "one line for one fauna class + object, whatever the order and however often");
    ok_(log_has(from, "in direct control touches object", "(props: tree): obstacle type 3 \"tree\": cost 0 for pather class 39 \"creature_med\" -> can_crush YES; contact events: sent to both"),
        "the line names props, type, cost, class, the answer and the volume verdict");
    from = g_logN;
    touch(med, tree, 0x00, 0, 0x20, 0);
    ok_(log_has(from, "touches object", "NO contact event: contact is off on the fauna's volume"), "fauna volume without the contact bit: said so (a new line)");
    from = g_logN;
    touch(fence, med, 0x20, 0x20, 0x20, 0);
    ok_(log_has(from, "touches object", "NO contact event: contact is off on the object's volume"), "object volume switched off (state 0x20), object first in the pair: said so");
    from = g_logN;
    touch(med, crate, 0x08, 0, 0x08, 0x20);
    ok_(log_has(from, "touches object", "contact is off on both volumes"), "both volumes without contact: said so");
    from = g_logN;
    touch(medAi, tree, 0x20, 0, 0x20, 0);
    ok_(log_has(from, "under AI touches object", "can_crush YES"), "an AI fauna of the same class gets its own line (\"under AI\")");
    from = g_logN;
    touch(small, tree, 0x20, 0, 0x20, 0);
    ok_(log_has(from, "touches object", "cost 250 for pather class 23 \"fauna_small\""), "another class on the same object: its own line");
    from = g_logN; calls = g_pairCalls;
    touch(tank, fence, 0x20, 0, 0x20, 0);
    touch(soldier, fence, 0x20, 0, 0x20, 0);
    touch(fence, tree, 0x20, 0, 0x20, 0);
    touch(med, tank, 0x20, 0, 0x20, 0);
    ok_(log_count(from, "crush: ") == 0 && g_pairCalls == calls + 4, "no crush line for a tank, a soldier, two objects or fauna against a vehicle");
    from = g_logN;
    touch(med, nodef, 0x20, 0, 0x20, 0);
    ok_(log_has(from, "touches object", "(props: none)"), "an object without a def: props none, no crash");
    g_pairVolFlags = 0; from = g_logN;
    touch(med, house, 0x00, 0, 0x00, 0);
    ok_(log_count(from, "crush: ") == 1 && !log_has(from, "contact event", NULL), "volume tests not found: the line carries no volume verdict");
    g_pairVolFlags = 1;
    {   /* budgets: 40 lines for direct control, 20 for AI, and the AI lines never use up the direct-control ones */
        int dc0 = g_crushDcLines, ai0 = g_crushAiLines;
        g_logN = 0;
        for (int i = 0; i < 60; i++) { FakeEnt *o = make_ent(DEF("stuff"), 0, 0, T_STUFF, 0); touch(medAi, o, 0x20, 0, 0x20, 0); }
        int aiAfter = g_crushAiLines;
        for (int i = 0; i < 60; i++) { FakeEnt *o = make_ent(DEF("stuff"), 0, 0, T_STUFF, 0); g_logN = 0; touch(med, o, 0x20, 0, 0x20, 0); }
        ok_(aiAfter == CRUSH_AI_LINES && ai0 < CRUSH_AI_LINES, "AI fauna: the log stops at %d lines", CRUSH_AI_LINES);
        ok_(g_crushDcLines == CRUSH_DC_LINES && dc0 < CRUSH_DC_LINES, "direct control: the log stops at %d lines, AI lines did not use them up", CRUSH_DC_LINES);
        calls = g_pairCalls; g_logN = 0;
        touch(med, make_ent(DEF("stuff"), 0, 0, T_STUFF, 0), 0x20, 0, 0x20, 0);
        ok_(g_logN == 0 && g_pairCalls == calls + 1, "after that: nothing more is written, the pair still runs");
    }
    printf("4. the collision step as a whole (fx_push_step) and the hooks' originals (install_contact, install_ally_filter, install_dc_trace)\n");
    {
        static uint8_t coll[0x88];                                  /* a collider profile is 0x88 bytes (the trace reads its name at +0x40; 0.14.7's test had 16) */
        g_entColliderOff = 0x588; g_candEntOff = 0x98; g_footManualOff = 0x18; g_dcPather = DCP_OWN; g_contactObjects = 1;
        FakeEnt *all[] = { med, small, fence, wall, tree, crate, soldier, tank, medAi, house };
        for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++) *(void **)(all[i]->b + g_entColliderOff) = coll;
        PushStepFn ps = g_pushStepOrig; VolHitFn vh = g_volHitOrig; PairFn pf = g_pairOrig;
        float dir[2] = { 1.0f, 0.5f };
        g_pushStepOrig = fake_push_step4; g_pushFauna = NULL; g_pushTid = 0;
        g_footFaunaRet = med->b; g_seenFauna = (uint8_t *)1; g_push4Calls = 0;
        void *r = fx_push_step(g_chassisDc, dir, NULL, NULL, 0, 0);
        ok_(g_push4Calls == 1 && g_seenFauna == med->b && g_seenTidOk && r == dir && !g_pushFauna && !g_pushTid,
            "a fauna in direct control: the engine's step runs with this fauna marked for the volume test, the mark is gone after it");
        g_seenFauna = (uint8_t *)1; fx_push_step(g_chassisAi, dir, NULL, NULL, 0, 0);
        ok_(g_push4Calls == 2 && !g_seenFauna, "the same fauna not in direct control: the engine's step, nothing marked");
        g_footFaunaRet = NULL; g_seenFauna = (uint8_t *)1; fx_push_step(g_chassisDc, dir, NULL, NULL, 0, 0);
        ok_(g_push4Calls == 3 && !g_seenFauna, "a soldier's chassis in direct control: the engine's step, nothing marked");
        g_footFaunaRet = med->b; g_dcPather = DCP_OFF;
        r = fx_push_step(g_chassisDc, dir, NULL, NULL, 0, 0);
        ok_(g_push4Calls == 3 && r == dir && dir[0] == 0.0f && dir[1] == 0.0f, "fauna_dc_pather=off: no step for a driven fauna, no push-back");
        g_dcPather = DCP_OWN; g_footFaunaRet = NULL;
        /* 0.14.8: each redirect gets the hook's own original to fill - it stores it before the call is changed, so the
           hook never runs with a NULL original (0.14.7 kept it in a local and stored it after the redirect) */
        static uint8_t sites[6][8];
        g_volHitSite = sites[0]; g_classSite = sites[1]; g_pushSites[0] = sites[2]; g_pushSites[1] = sites[3]; g_pushSiteN = 2;
        g_redirOk = 1; g_redirN = 0; g_redirTarget = (void *)fake_vol_hit; g_volHitOrig = NULL; g_classOrig = NULL; g_pushStepOrig = NULL;
        int ic = install_contact();
        ok_(ic && g_redirN == 4 && g_redirPtr[0] == (void **)&g_volHitOrig && g_redirPtr[1] == (void **)&g_classOrig && g_redirPtr[2] == (void **)&g_pushStepOrig && g_redirPtr[3] == (void **)&g_pushStepOrig
            && g_volHitOrig == (VolHitFn)(void *)fake_vol_hit && g_dcPather == DCP_OWN, "install_contact: volume test, pather class and both step calls, each redirect filling the hook's own original");
        g_classSite = NULL; g_redirN = 0; int f4 = g_logN;
        ok_(install_contact() && g_dcPather == DCP_HUMAN && log_has(f4, "the step keeps the soldier pather class", NULL), "install_contact without the pather class call: the soldier class, said so");
        g_dcPather = DCP_OFF; g_redirN = 0;
        ok_(install_contact() && g_redirN == 2 && g_redirPtr[0] == (void **)&g_pushStepOrig, "install_contact with fauna_dc_pather=off: only the step calls (they skip the step for a driven fauna)");
        g_dcPather = DCP_OWN; g_redirOk = 0;
        ok_(!install_contact(), "install_contact: the volume test call not redirected -> not installed");
        g_redirOk = 1; g_redirN = 0; g_pairSite = sites[4];
        ok_(install_ally_filter() && g_redirN == 1 && g_redirPtr[0] == (void **)&g_pairOrig, "install_ally_filter: the redirect fills the pair function's original");
        g_redirN = 0; g_candSite = sites[5]; g_volStepSite = NULL; g_candOrig = NULL;
        ok_(!install_dc_trace() && g_redirN == 0 && !g_candOrig, "install_dc_trace without the volume step: refused, nothing redirected");
        g_volStepSite = sites[4];
        ok_(install_dc_trace() && g_redirN == 2 && g_redirPtr[0] == (void **)&g_candOrig && g_redirPtr[1] == (void **)&g_volStepOrig, "install_dc_trace: the candidate call and the volume step, each filling its own original");
        g_redirOk = 0; g_redirN = 0; g_candOrig = NULL; g_candSite = NULL; g_volStepSite = NULL; g_pairSite = NULL;
        g_volHitSite = g_classSite = NULL; g_pushSites[0] = g_pushSites[1] = NULL; g_pushSiteN = 0;
        g_pushStepOrig = ps; g_volHitOrig = vh; g_pairOrig = pf; g_classOrig = NULL;
    }
    printf("6. contact trace (trace_want, trace_cand, fx_vol_step)\n");
    {
        g_entVolsOff = 0x510; g_colT = fake_colT; g_volStepOrig = fake_vol_step; g_candOrig = fake_cand6; g_okTrace = 1; g_simFlagsOff = 0x38;
        g_trDc = g_trAi = g_trDcUnits = g_trDcSoldiers = g_trAiSoldiers = g_trSeenN = 0; g_tFauna = med->b;
        FakeEnt *dummy = make_ent(DEF("steel", "contactor", "melee_tyr_carnifex"), 0, 0, 0xFF, 0);       /* the mod's melee checker: no obstacle type */
        *(void **)(dummy->b + g_entColliderOff) = (void *)dummy; *(void **)(tank->b + g_entColliderOff) = (void *)tank;
        give_vols(med, 3, 1, 2); give_vols(fence, 2, 0, 0); give_vols(tree, 0, 1, 1); give_vols(tank, 4, 0, 0); give_vols(medAi, 1, 0, 0);
        int dc = -1, fo = -1;
        /* which candidates get a line */
        ok_(trace_want(med->b, fence->b, &dc, &fo) && dc == 1, "a driven fauna's candidate, an object with an obstacle type: traced, as direct control");
        ok_(trace_want(med->b, tank->b, &dc, &fo) && dc == 1, "a driven fauna's candidate, a unit: traced");
        ok_(trace_want(medAi->b, fence->b, &dc, &fo) && dc == 0, "an AI fauna's candidate, an object: traced, as AI");
        ok_(!trace_want(medAi->b, tank->b, &dc, &fo), "an AI fauna's candidate, a unit: not traced");
        ok_(trace_want(medAi->b, soldier->b, &dc, &fo) && dc == 0 && fo == 0, "an AI fauna's candidate, a soldier: traced (0.14.5)");
        ok_(trace_want(med->b, soldier->b, &dc, &fo) && dc == 1 && fo == 0, "a driven fauna's candidate, a soldier: traced, seen from the fauna's side");
        ok_(trace_want(soldier->b, med->b, &dc, &fo) && dc == 1 && fo == 1, "a soldier's candidate, a driven fauna: traced, seen from the soldier's side (0.14.5)");
        ok_(trace_want(soldier->b, medAi->b, &dc, &fo) && dc == 0 && fo == 1, "a soldier's candidate, an AI fauna: traced, as AI, from the soldier's side");
        ok_(trace_want(fence->b, medAi->b, &dc, &fo) && dc == 0 && fo == 1, "an object's candidate, an AI fauna: traced from the object's side");
        ok_(!trace_want(tank->b, medAi->b, &dc, &fo), "a tank's candidate, an AI fauna: not traced (AI: objects and soldiers only)");
        ok_(trace_want(tank->b, med->b, &dc, &fo) && dc == 1 && fo == 1, "a tank's candidate, a driven fauna: traced (a unit, direct control)");
        ok_(!trace_want(dummy->b, med->b, &dc, &fo), "a melee dummy's candidate, a fauna: not traced");
        ok_(!trace_want(tank->b, soldier->b, &dc, &fo) && !trace_want(soldier->b, tank->b, &dc, &fo), "no fauna on either side: not traced");
        ok_(trace_want(med->b, medAi->b, &dc, &fo) && dc == 1 && fo == 0 && !trace_want(medAi->b, med->b, &dc, &fo), "two fauna: the step's own fauna decides (driven: a unit line; AI: no unit lines)");
        ok_(!trace_want(NULL, med->b, &dc, &fo), "no entity: not traced");
        g_trDcSoldiers = TRACE_DC_SOLDIERS; ok_(!trace_want(med->b, soldier->b, &dc, &fo) && trace_want(med->b, fence->b, &dc, &fo) && trace_want(med->b, tank->b, &dc, &fo), "direct control, the soldier lines used up: no more soldiers, objects and other units still traced"); g_trDcSoldiers = 0;
        g_trDcUnits = TRACE_DC_UNITS; ok_(!trace_want(med->b, tank->b, &dc, &fo) && trace_want(med->b, soldier->b, &dc, &fo), "direct control, the unit lines used up: no more units, soldiers still traced"); g_trDcUnits = 0;
        g_trAiSoldiers = TRACE_AI_SOLDIERS; ok_(!trace_want(medAi->b, soldier->b, &dc, &fo) && trace_want(medAi->b, fence->b, &dc, &fo), "AI, the soldier lines used up: objects still traced"); g_trAiSoldiers = 0;
        ok_(!trace_want(med->b, dummy->b, &dc, &fo), "an object without an obstacle type (melee checker dummy): not traced");
        ok_(!trace_want(tank->b, fence->b, &dc, &fo), "a tank's candidate: not traced (not a fauna)");
        ok_(!trace_want(soldier->b, fence->b, &dc, &fo), "a soldier's candidate: not traced");
        ok_(!trace_want(med->b, med->b, &dc, &fo) && !trace_want(med->b, NULL, &dc, &fo), "itself / no other entity: not traced");
        g_okTrace = 0; ok_(!trace_want(med->b, fence->b, &dc, &fo), "trace off: nothing traced"); g_okTrace = 1;
        /* outcome 1: the handler builds no pair, the filter says no both ways */
        Cand6 c = cand6(0, fence, 0); int f8 = g_logN;
        g_tYes[0] = g_tYes[1] = 0; g_s6Build = 0; g_s6CandCalls = 0; g_tCalls = 0; g_volStepCalls = 0;
        fx_cand(med->b, &c);
        ok_(g_s6CandCalls == 1 && g_tCalls == 2 && g_volStepCalls == 0, "traced candidate: the engine's handler called once, the filter asked both ways (%d, %d)", g_s6CandCalls, g_tCalls);
        ok_(log_has(f8, "dc trace: fauna", "object") && log_has(f8, "props: construction fence wood", "obstacle type 6 \"construction\"") && log_has(f8, "candidate kind 0; fauna not resting, other not resting", "collider filter fauna->other no, other->fauna no; NO contact pair built (the collider filter says no both ways)"),
            "line: props, obstacle type, kind, resting, filter both ways, no pair built");
        ok_(g_trDc == 1 && !g_tr.on, "one line counted; the trace is switched off again after the call");
        /* the same entity, the same outcome: no second line; the handler still runs */
        f8 = g_logN; g_s6CandCalls = 0;
        fx_cand(med->b, &c); fx_cand(med->b, &c);
        ok_(log_count(f8, "trace:") == 0 && g_s6CandCalls == 2 && g_trDc == 1, "the same entity with the same outcome: no second line, the handler still called every time");
        /* outcome 1 with the filter passing one way */
        f8 = g_logN; g_tYes[0] = 1; *(uint32_t *)(med->b + 0x1C0) |= ENT_RESTING; *(uint32_t *)(tree->b + 0x1C0) |= ENT_RESTING;
        c = cand6(0, tree, 0); fx_cand(med->b, &c);
        ok_(log_has(f8, "fauna resting, other resting", "collider filter fauna->other yes, other->fauna no; NO contact pair built (the filter passes one way: stopped by the resting rule or the link test)"),
            "filter passes one way, no pair: the line says so, with the resting flags");
        *(uint32_t *)(med->b + 0x1C0) &= ~ENT_RESTING; *(uint32_t *)(tree->b + 0x1C0) &= ~ENT_RESTING;
        /* outcome 3: pair built, the pair function not reached */
        f8 = g_logN; g_s6Build = 1; g_stepPairCalls = 0; g_stepRel[0] = 0.0f; g_stepRel[1] = -1.25f; g_stepRel[2] = 0.5f; g_stepMan[0] = 1; g_stepMan[1] = 0; g_stepMan[2] = 0; g_stepMan[3] = 0;
        c = cand6(0, fence, 0); fx_cand(med->b, &c);
        ok_(g_volStepCalls == 1 && log_has(f8, "pair built: relative speed (0.000 -1.250 0.500), manual 1/0, movement bits 0/0; volumes that can make contact: fauna 3 of 6, other 2 of 2", "pair function not reached (no relative movement, or no two volumes touch)"),
            "pair built, pair function not reached: relative speed, manual flags and the usable volumes of both (a new outcome for the fence: a new line)");
        /* outcome 4: the pair function ran */
        f8 = g_logN; g_stepPairCalls = 2; int pc6 = g_pairCalls;
        fx_cand(med->b, &c);
        ok_(g_pairCalls - pc6 == 2 && log_has(f8, "dc trace:", "pair function RAN 2 time(s)"), "pair function ran twice: the line says so");
        /* outcome 0: left to the other side */
        f8 = g_logN; g_s6Build = 0; *(uint32_t *)(tank->b + g_simFlagsOff) = SIMF_ON;
        c = cand6(1, tank, 1); fx_cand(med->b, &c);
        ok_(log_has(f8, "dc trace: fauna", "unit") && log_has(f8, "candidate kind 1;", "other not resting, simulated") && log_has(f8, "left to the other entity's own contact step", ""),
            "kind 1 and the other simulated: left to the other entity's own contact step");
        /* 0.14.5: the pair sits in the other entity's contact step (a soldier's; the fauna is the candidate) */
        {
            char want[96]; snprintf(want, sizeof want, "dc trace: fauna %p - soldier %p", (void *)med->b, (void *)soldier->b);
            f8 = g_logN; g_tFauna = med->b; g_tYes[0] = 1; g_tYes[1] = 0; g_s6Build = 1; g_stepPairCalls = 1; g_tCalls = 0; g_s6CandCalls = 0;
            g_stepMan[0] = 0; g_stepMan[1] = 1; g_stepMan[2] = 0; g_stepMan[3] = 1; give_vols(soldier, 5, 0, 0);
            *(void **)(soldier->b + g_entColliderOff) = (void *)soldier; *(uint32_t *)(med->b + g_simFlagsOff) = SIMF_ON;
            g_stepVolA = make_vol(soldier, 0x20, 0); g_stepVolB = make_vol(med, 0x20, 0); int pc7 = g_pairCalls, ds = g_trDcSoldiers;
            c = cand6(5, med, 0); fx_cand(soldier->b, &c);
            ok_(g_s6CandCalls == 1 && g_tCalls == 2 && g_pairCalls == pc7 + 1, "a soldier's candidate, a driven fauna: the engine's handler called once with the soldier's own arguments, the pair function reached");
            ok_(log_has(f8, want, "in the other entity's contact step (fauna simulated)"), "line: the fauna named first, the soldier second, seen in the other entity's contact step");
            ok_(log_has(f8, want, "props: human") && log_has(f8, want, ": soldier; candidate kind 0;"), "line: the props and kind are the soldier's");
            ok_(log_has(f8, want, "collider filter fauna->other yes, other->fauna no"), "line: the filter answers by role (fauna->other, other->fauna), not by argument order");
            ok_(log_has(f8, want, "manual 1/0, movement bits 1/0; volumes that can make contact: fauna 3 of 6, other 5 of 5"), "line: the pair's A/B flags and the volumes are reported as fauna / other");
            ok_(log_has(f8, want, "pair function RAN 1 time(s): contact events sent in 1;"), "line: the pair function ran once and sent contact events");
            ok_(g_trDcSoldiers == ds + 1, "counted as a soldier line");
            /* kind 1 in the soldier's step, the fauna simulated: the engine leaves it to the fauna's step */
            f8 = g_logN; g_s6Build = 0; c = cand6(5, med, 1); fx_cand(soldier->b, &c);
            ok_(log_has(f8, want, "left to the fauna's own contact step; in the other entity's contact step (fauna simulated)"), "kind 1 in the soldier's step, the fauna simulated: left to the fauna's own contact step");
            /* the same, the fauna not simulated: the soldier's step handles it (no pair here: the fake builds none) */
            f8 = g_logN; *(uint32_t *)(med->b + g_simFlagsOff) = 0; fx_cand(soldier->b, &c);
            ok_(log_has(f8, want, "NO contact pair built") && log_has(f8, want, "(fauna not simulated)"), "kind 1, the fauna not simulated: not left to it - the line reports what the soldier's step did");
            *(uint32_t *)(med->b + g_simFlagsOff) = SIMF_ON; g_stepMan[0] = 1; g_stepMan[1] = 0; g_stepMan[2] = 0; g_stepMan[3] = 0;
        }
        /* 0.14.5: contact events of the traced pair: both volumes with contact / one of them only touch */
        {
            *(void **)(crate->b + g_entColliderOff) = (void *)crate; give_vols(crate, 1, 0, 0); *(void **)(hut->b + g_entColliderOff) = (void *)hut; give_vols(hut, 1, 0, 0);
            f8 = g_logN; g_s6Build = 1; g_stepPairCalls = 2; g_stepVolA = make_vol(med, 0x20, 0); g_stepVolB = make_vol(crate, 0x20, 0);
            c = cand6(6, crate, 0); fx_cand(med->b, &c);
            ok_(log_has(f8, "dc trace:", "pair function RAN 2 time(s): contact events sent in 2;"), "both volumes have contact: events sent in both calls");
            f8 = g_logN; g_stepVolB = make_vol(hut, 0x08, 0);
            c = cand6(6, hut, 0); fx_cand(med->b, &c);
            ok_(log_has(f8, "dc trace:", "pair function RAN 2 time(s): contact events sent in 0;"), "the other volume has touch only: the pair function ran, no contact events");
            f8 = g_logN; g_stepVolA = make_vol(med, 0x20, 0x20); g_stepVolB = make_vol(wall, 0x20, 0); *(void **)(wall->b + g_entColliderOff) = (void *)wall; give_vols(wall, 1, 0, 0);
            c = cand6(6, wall, 0); fx_cand(med->b, &c);
            ok_(log_has(f8, "dc trace:", "contact events sent in 0;"), "the fauna's volume switched off: no contact events");
            g_pairVolFlags = 0; f8 = g_logN; g_stepVolA = make_vol(med, 0x20, 0); g_stepVolB = make_vol(gate, 0x20, 0); *(void **)(gate->b + g_entColliderOff) = (void *)gate; give_vols(gate, 1, 0, 0);
            c = cand6(6, gate, 0); fx_cand(med->b, &c);
            ok_(log_has(f8, "dc trace:", "pair function RAN 2 time(s);") && !log_has(f8, "dc trace:", "contact events sent"), "the pair's volume tests not found: the line does not claim to know about events");
            g_pairVolFlags = 1;
        }
        /* 0.14.5: this dll's own ally filter drops an AI fauna's pair with an allied soldier - the line says so */
        {
            uint32_t po = g_plOff, pa2 = g_plAltOff, pm = g_plMax; int32_t *ds2 = g_dipStride; int32_t **dt = g_dipTable;
            static int32_t dip[18 * 18], stride = 18; static int32_t *dipp = dip;
            g_plOff = 0xDA8; g_plAltOff = 0xDAC; g_plMax = 18; g_dipStride = &stride; g_dipTable = &dipp;
            FakeEnt *ally = make_ent(DEF("human", "ally"), F_ACTOR | F_HUMAN, C_HUMAN, 0, 0), *enemy = make_ent(DEF("human", "enemy"), F_ACTOR | F_HUMAN, C_HUMAN, 0, 0);
            medAi->b[0xDA8] = 3; medAi->b[0xDAC] = 3; ally->b[0xDA8] = 3; ally->b[0xDAC] = 3; enemy->b[0xDA8] = 5; enemy->b[0xDAC] = 5;
            *(void **)(ally->b + g_entColliderOff) = (void *)ally; *(void **)(enemy->b + g_entColliderOff) = (void *)enemy; give_vols(ally, 2, 0, 0); give_vols(enemy, 2, 0, 0);
            g_tFauna = medAi->b; g_tYes[0] = 1; g_tYes[1] = 0; g_s6Build = 1; g_stepPairCalls = 3;
            f8 = g_logN; g_stepVolA = make_vol(medAi, 0x20, 0); g_stepVolB = make_vol(ally, 0x20, 0); int pc8 = g_pairCalls;
            c = cand6(7, ally, 0); fx_cand(medAi->b, &c);
            ok_(g_pairCalls == pc8, "an AI fauna and an allied soldier: this dll's ally filter keeps the engine's pair function from running (as since 0.11)");
            ok_(log_has(f8, "ai trace: fauna", "- soldier") && log_has(f8, "ai trace:", "pair function RAN 3 time(s): contact events sent in 0, 3 dropped by this dll's ally filter (fauna_ai_ally_contact=0);"),
                "the trace line says the pair function was reached 3 times and all 3 were dropped by the ally filter");
            f8 = g_logN; g_stepVolB = make_vol(enemy, 0x20, 0); pc8 = g_pairCalls;
            c = cand6(7, enemy, 0); fx_cand(medAi->b, &c);
            ok_(g_pairCalls == pc8 + 3 && log_has(f8, "ai trace:", "pair function RAN 3 time(s): contact events sent in 3;") && !log_has(f8, "ai trace:", "dropped by"),
                "an AI fauna and an enemy soldier: the pair function runs, events sent, nothing dropped");
            ok_(g_trAiSoldiers == 2, "both counted as AI soldier lines (%d)", g_trAiSoldiers);
            /* the pair of another two entities inside the traced call is not counted for the trace */
            { uint8_t other[0x100] = { 0 }; ((uint8_t **)other)[0] = tank->b; ((uint8_t **)other)[1] = fence->b;
              *(uint8_t **)(other + PAIR_VOL_A) = make_vol(tank, 0x20, 0); *(uint8_t **)(other + PAIR_VOL_B) = make_vol(fence, 0x20, 0);
              g_tr.on = 1; g_tr.tid = GetCurrentThreadId(); g_tr.a = medAi->b; g_tr.b = enemy->b; g_tr.sent = g_tr.ally = 0;
              fx_pair(other);
              ok_(g_tr.sent == 0 && g_tr.ally == 0, "another pair's function call while a trace runs: not counted for the traced pair");
              g_tr.on = 0; }
            g_plOff = po; g_plAltOff = pa2; g_plMax = pm; g_dipStride = ds2; g_dipTable = dt; g_tFauna = med->b;
            medAi->b[0xDA8] = 0; medAi->b[0xDAC] = 0;
        }
        /* an AI fauna's object */
        f8 = g_logN; g_tFauna = medAi->b; g_tYes[0] = 1; g_tYes[1] = 0; g_s6Build = 1; g_stepPairCalls = 1; int ai0 = g_trAi;
        c = cand6(2, fence, 0); fx_cand(medAi->b, &c);
        ok_(log_has(f8, "ai trace: fauna", "pair function RAN 1 time(s)") && g_trAi == ai0 + 1, "an AI fauna's object: an 'ai trace' line");
        /* another pair inside the volume step while a trace runs is not mistaken for it */
        { uint8_t other[0x100] = { 0 }; ((uint8_t **)other)[0] = tank->b; ((uint8_t **)other)[1] = fence->b;
          g_tr.on = 1; g_tr.tid = GetCurrentThreadId(); g_tr.a = med->b; g_tr.b = tree->b; g_tr.built = 0; int vc = g_volStepCalls;
          fx_vol_step(other);
          ok_(g_volStepCalls == vc + 1 && !g_tr.built, "volume step for another pair while a trace runs: passed on, not recorded");
          g_tr.on = 0; }
        /* not traced: straight to the engine */
        g_s6CandCalls = 0; g_tCalls = 0; f8 = g_logN; c = cand6(3, dummy, 0);
        fx_cand(med->b, &c); c = cand6(3, fence, 0); fx_cand(tank->b, &c);
        ok_(g_s6CandCalls == 2 && g_tCalls == 0 && log_count(f8, "trace:") == 0, "untraced candidates (a melee dummy; a tank's): the handler called, the filter not asked, no line");
        /* the budget */
        g_trDc = TRACE_DC_LINES; g_trAi = TRACE_AI_LINES; g_s6CandCalls = 0; g_tCalls = 0; f8 = g_logN;
        c = cand6(4, house, 0); *(void **)(house->b + g_entColliderOff) = (void *)house; fx_cand(med->b, &c);
        ok_(g_s6CandCalls == 1 && g_tCalls == 0 && log_count(f8, "trace:") == 0, "budget used up: no line, no extra work, the handler still called");
    }
    printf("7. a fauna keeps its own collider profile (fx_foot_control, collider_name)\n");
    {
        uint8_t *pOwn = make_profile("tank.medium"), *pHuman = make_profile("human"), *pTpc = make_profile("human_tpc"), *pLong = make_profile("particle.construction");
        char nb[48];
        ok_(!strcmp(collider_name(pOwn, nb, sizeof nb), "tank.medium") && !strcmp(collider_name(pLong, nb, sizeof nb), "particle.construction"), "profile name: short (in place) and long (heap) names are read");
        { uint8_t *pEmpty = calloc(1, 0x88); char small[6];
          ok_(!strcmp(collider_name(NULL, nb, sizeof nb), "?") && !strcmp(collider_name(pEmpty, nb, sizeof nb), "?") && !strcmp(collider_name(pOwn + 1, nb, sizeof nb), "?") && !strcmp(collider_name(pOwn, small, sizeof small), "?"),
              "profile name: no profile, an empty name, a misaligned pointer, a name longer than the buffer -> \"?\""); }
        g_keepColOff = 0x588; g_wantKeepCollider = 1; g_footControlOrig = fake_foot_control;
        /* a fauna is taken into direct control */
        g_logN = 0;                                                       /* the test's log keeps 64 lines */
        int f9 = g_logN; g_fcCalls = 0;
        *(void **)(med->b + 0x588) = pOwn; g_footFaunaRet = med->b; g_fcEnt = med->b; g_fcSet = pTpc;
        fx_foot_control(g_chassisDc);
        ok_(g_fcCalls == 1 && *(void **)(med->b + 0x588) == (void *)pOwn, "a fauna enters direct control: the engine's handler runs, the fauna's own profile is put back");
        ok_(log_has(f9, "collider: fauna", "enters direct control - the foot chassis set the collider profile \"human_tpc\"; its own profile \"tank.medium\" is kept"), "log line: which profile the engine set, which one is kept");
        /* the same fauna leaves direct control (an AI chassis: manual off) */
        f9 = g_logN; *(void **)(medAi->b + 0x588) = pOwn; g_footFaunaRet = medAi->b; g_fcEnt = medAi->b; g_fcSet = pHuman;
        fx_foot_control(g_chassisAi);
        ok_(g_fcCalls == 2 && *(void **)(medAi->b + 0x588) == (void *)pOwn && log_has(f9, "collider: fauna", "leaves direct control - the foot chassis set the collider profile \"human\""), "a fauna leaves direct control: \"human\" is not kept either");
        /* a soldier: the engine's profile stays */
        f9 = g_logN; *(void **)(soldier->b + 0x588) = pHuman; g_footFaunaRet = NULL; g_fcEnt = soldier->b; g_fcSet = pTpc;
        fx_foot_control(g_chassisDc);
        ok_(g_fcCalls == 3 && *(void **)(soldier->b + 0x588) == (void *)pTpc && log_count(f9, "collider:") == 0, "a soldier (not a fauna): the handler runs, its profile is the engine's \"human_tpc\", no line");
        /* the handler does not change the profile: nothing to do */
        f9 = g_logN; g_footFaunaRet = med->b; g_fcEnt = med->b; g_fcSet = pOwn;
        fx_foot_control(g_chassisDc);
        ok_(g_fcCalls == 4 && *(void **)(med->b + 0x588) == (void *)pOwn && log_count(f9, "collider:") == 0, "the handler leaves the profile alone: nothing changed, no line");
        /* a fauna without a profile before the call: the engine's value is not replaced by nothing */
        *(void **)(med->b + 0x588) = NULL; g_fcSet = pTpc;
        fx_foot_control(g_chassisDc);
        ok_(*(void **)(med->b + 0x588) == (void *)pTpc, "a fauna that had no profile: the engine's profile stays");
        /* switched off in the ini */
        g_wantKeepCollider = 0; *(void **)(med->b + 0x588) = pOwn; g_fcSet = pTpc;
        fx_foot_control(g_chassisDc);
        ok_(*(void **)(med->b + 0x588) == (void *)pTpc, "fauna_keep_collider=0: engine behaviour (the fauna becomes \"human_tpc\")");
        g_wantKeepCollider = 1;
        /* the finder did not run: no offset, nothing is written */
        g_keepColOff = 0; *(void **)(med->b + 0x588) = pOwn; g_fcEnt = NULL; int fc0 = g_fcCalls;
        fx_foot_control(g_chassisDc);
        ok_(g_fcCalls == fc0 + 1 && *(void **)(med->b + 0x588) == (void *)pOwn, "no collider offset: the handler still runs, nothing is read or written by the hook");
        g_keepColOff = 0x588; g_fcEnt = med->b;
        /* the log budget */
        f9 = g_logN;
        for (int i = 0; i < 12; i++) { *(void **)(med->b + 0x588) = pOwn; g_fcSet = pTpc; fx_foot_control(g_chassisDc); }
        ok_(log_count(f9, "collider:") == 6 && *(void **)(med->b + 0x588) == (void *)pOwn, "8 log lines in all (2 used above), the profile is kept every time (%d)", log_count(f9, "collider:"));
        /* install: the vtable slot, the original first */
        { void *vt7[70] = { 0 }; vt7[64] = (void *)fake_foot_control; g_vtFoot = vt7; g_footControlSlot = 64; g_footControlOrig = NULL;
          ok_(install_keep_collider() && vt7[64] == (void *)fx_foot_control && g_footControlOrig == fake_foot_control && !vt7[63] && !vt7[65], "install: slot 64 of the foot chassis vtable, the engine's handler kept as the original");
          g_footControlSlot = -1; ok_(!install_keep_collider(), "install: refused when the handler was not found"); }
        /* the trace line names both collider profiles */
        g_candOrig = fake_cand6; g_okTrace = 1; g_trDc = g_trAi = g_trDcUnits = g_trDcSoldiers = g_trAiSoldiers = g_trSeenN = 0; g_tFauna = med->b; g_entColliderOff = 0x588;
        *(void **)(med->b + 0x588) = pOwn; *(void **)(soldier->b + 0x588) = pHuman; g_tYes[0] = 1; g_tYes[1] = 0; g_s6Build = 0;
        f9 = g_logN; Cand6 c7 = cand6(0, soldier, 0); fx_cand(med->b, &c7);
        ok_(log_has(f9, "dc trace: fauna", "colliders \"tank.medium\" / \"human\"; collider filter fauna->other yes, other->fauna no"), "trace line: the two collider profiles by name, fauna first");
        f9 = g_logN; c7 = cand6(0, med, 0); fx_cand(soldier->b, &c7);
        ok_(log_has(f9, "dc trace: fauna", "colliders \"tank.medium\" / \"human\";") && log_has(f9, "dc trace: fauna", "in the other entity's contact step"), "trace line from the soldier's step: still fauna first");
    }
    printf("%d checks, %d failed\n", g_n, g_fail);
    printf(g_fail ? "CRUSH RULE TEST FAILED\n" : "CRUSH RULE TEST OK\n");
    return g_fail != 0;
}
