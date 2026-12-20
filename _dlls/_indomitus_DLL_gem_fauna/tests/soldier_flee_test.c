/* GEM Fauna - offline test of the soldier rule (fx_soldier_threat in src/fx/dodge.c, 0.14.0)
 * Builds the real dodge.c and fauna.c (is_fauna, def_props, def_size_info) against fake entities / defs / props and a
 * fake soldier crush scanner, then checks which units a soldier still gets out of the way of:
 *   a fauna with {props "fauna_size<N>"}, N below fauna_soldier_flee_min_size (3)   -> no longer
 *   a fauna without a size prop, a bigger fauna, any other vehicle, a soldier       -> the engine's answer
 * The engine's test is faked as "vehicle class (flags bit3)", minus a per-unit "chassis type 7" switch.
 * build + run: any gcc/clang, also zig cc for Windows:
 *   cc -I src -o out/soldier_flee_test tests/soldier_flee_test.c && out/soldier_flee_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ---- the engine bindings dodge.c / fauna.c use (same layout as src/fx/core.c, engine.c, contact.c) */
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); printf("    log: "); vprintf(fmt, ap); va_end(ap); printf("\n"); }
static uint8_t *g_base;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text;
static int in_text(const void *a) { (void)a; return 0; }
static uint32_t g_entDefOff = 0x548;
#define ENT_FLAGS 0x30
#define TAG_SIZE 0x60
static uint32_t g_propBegOff = 0x330, g_propEndOff = 0x338;
static uint32_t g_actorOff, g_vitOff; static int g_okVit;
static void **g_vtVitality;
static uint32_t g_stamMaxOff, g_stamCurOff, g_stamIncOff, g_stamLimitsOff; static int g_stamBlockOk, g_stamDefaultKnown, g_wantStaminaBar = 1; static float g_stamDefaultMax;
#define STAM_INC_N 20                                         /* 0.14.8: fauna.c's stamina rule (engine.c globals) */
typedef uint32_t DWORD;
static DWORD GetCurrentThreadId(void) { return 1; }
/* Tag::Tag(const char*): the id of a name is its hash (the DLL only compares ids) */
static uint64_t name_id(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h | 1; }
static void fake_tag_ctor(void *tag, const char *s) { *(uint64_t *)tag = name_id(s); }
typedef void (*TagCtorCStrFn)(void *tag, const char *s);
static TagCtorCStrFn g_tagCtorCStr = fake_tag_ctor;
/* finder / patch helpers dodge.c references (the finders and the dodge hooks are not run here) */
static uint8_t *next_call(uint8_t *p, size_t w, uint8_t **site) { (void)p; (void)w; (void)site; return NULL; }
static void **find_vtable_rtti(const char *d) { (void)d; return NULL; }
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what) { (void)e8; (void)fn; (void)orig; (void)what; return 0; }
static int vt_hook(void **vt, int slot, void *fn, void **orig) { *orig = vt[slot]; vt[slot] = fn; return 1; }      /* as patch.c: orig first */
static int g_okAlly;
static int relation(const uint8_t *a, const uint8_t *b) { (void)a; (void)b; return 0; }
static int chassis_manual(const uint8_t *e) { (void)e; return 0; }
static const char *ent_kind(const uint8_t *e) { (void)e; return "unit"; }

#include "fx/fauna.c"
#include "fx/dodge.c"

/* ---- fakes */
typedef struct { uint8_t b[0x600]; } FakeDef;
typedef struct { uint8_t b[0x600]; } FakeEnt;
#define F_ALIVE 2
#define F_HUMAN 4
#define F_VEH   8
#define TYPE7   0x5F0          /* fake: "the chassis is of type 7", the engine then says no threat */
static FakeDef *make_def(const char **props, int n)
{
    FakeDef *d = calloc(1, sizeof *d);
    uint8_t *v = calloc(n ? n : 1, TAG_SIZE);
    for (int i = 0; i < n; i++) *(uint64_t *)(v + i * TAG_SIZE) = name_id(props[i]);
    *(uint8_t **)(d->b + g_propBegOff) = v; *(uint8_t **)(d->b + g_propEndOff) = v + n * TAG_SIZE;
    return d;
}
static FakeEnt *make_ent(FakeDef *d, uint8_t flags)
{
    FakeEnt *e = calloc(1, sizeof *e);
    e->b[ENT_FLAGS] = flags;
    *(FakeDef **)(e->b + g_entDefOff) = d;
    return e;
}
#define DEF(...) make_def((const char *[]){ __VA_ARGS__ }, (int)(sizeof((const char *[]){ __VA_ARGS__ }) / sizeof(char *)))
/* the engine's slot 4: sub rsp,28h; test byte [rdx+30h],8; je no; call IsChassisType7; test al,al; jne no; mov al,1 */
static int g_engineCalls;
static uint8_t fake_engine_threat(void *scanner, void *e)
{
    (void)scanner; g_engineCalls++;
    const uint8_t *u = e;
    return (u[ENT_FLAGS] & F_VEH) && !u[TYPE7];
}

static int g_fail, g_n;
static void **g_vt;
static void check(const char *what, FakeEnt *e, int want)
{
    int calls = g_engineCalls;
    int got = ((SoldierThreatFn)g_vt[FLEE_SLOT])(NULL, e->b);
    int ok = got == want && g_engineCalls == calls + 1;          /* the engine's test runs exactly once, whatever the answer */
    g_n++; if (!ok) g_fail++;
    printf("  %-4s %-78s -> %s%s\n", ok ? "OK" : "FAIL", what, got ? "gets out of the way" : "stays", ok ? "" : got == want ? "   (engine test not called once)" : "   WRONG");
}

int main(void)
{
    g_okFauna = 1;
    *(uint64_t *)g_tagFaunaBuf = name_id("fauna_main");
    void *vt[6] = { 0 };
    vt[FLEE_SLOT] = (void *)fake_engine_threat;
    g_vt = g_fleeVt = vt;

    FakeEnt *f1  = make_ent(DEF("vehicle", "fauna_main", "fauna_size1"), F_ALIVE | F_VEH);
    FakeEnt *f2  = make_ent(DEF("vehicle", "fauna_main", "flesh", "fauna_size2"), F_ALIVE | F_VEH);
    FakeEnt *f2b = make_ent(*(FakeDef **)(f2->b + g_entDefOff), F_ALIVE | F_VEH);             /* a second unit of the same def */
    FakeEnt *f3  = make_ent(DEF("vehicle", "fauna_main", "fauna_size3"), F_ALIVE | F_VEH);
    FakeEnt *f5  = make_ent(DEF("fauna_size5", "vehicle", "fauna_main"), F_ALIVE | F_VEH);
    FakeEnt *f9  = make_ent(DEF("vehicle", "fauna_main", "fauna_size9"), F_ALIVE | F_VEH);
    FakeEnt *fn  = make_ent(DEF("vehicle", "fauna_main", "flesh"), F_ALIVE | F_VEH);          /* fauna, no size prop */
    FakeEnt *f14 = make_ent(DEF("vehicle", "fauna_main", "fauna_size1", "fauna_size4"), F_ALIVE | F_VEH);   /* two size props: the bigger counts */
    FakeEnt *fno = make_ent(DEF("vehicle", "fauna_main", "fauna_size2", "fauna_no_dodge"), F_ALIVE | F_VEH);
    FakeEnt *v1  = make_ent(DEF("vehicle", "wheeled", "fauna_size1"), F_ALIVE | F_VEH);       /* a vehicle with a size prop is not a fauna */
    FakeEnt *tk  = make_ent(DEF("vehicle", "tank"), F_ALIVE | F_VEH);
    FakeEnt *car = make_ent(DEF("vehicle", "car"), F_ALIVE | F_VEH);
    FakeEnt *hum = make_ent(DEF("human"), F_ALIVE | F_HUMAN);
    FakeEnt *f7t = make_ent(DEF("vehicle", "fauna_main", "fauna_size5"), F_ALIVE | F_VEH); f7t->b[TYPE7] = 1;   /* the engine already says no */
    FakeEnt *f1t = make_ent(DEF("vehicle", "fauna_main", "fauna_size1"), F_ALIVE | F_VEH); f1t->b[TYPE7] = 1;
    FakeEnt *nod = make_ent(NULL, F_ALIVE | F_VEH);                                           /* vehicle class without a def */
    FakeEnt *dead = make_ent(DEF("vehicle", "fauna_main", "fauna_size1"), F_VEH);             /* not alive: is_fauna says no */

    printf("install: the hook goes into slot %d of the scanner vtable\n", FLEE_SLOT);
    int inst = install_soldier_flee();
    g_n += 2;
    if (!inst || vt[FLEE_SLOT] != (void *)fx_soldier_threat) { g_fail++; printf("  FAIL install_soldier_flee did not replace the slot\n"); } else printf("  OK   slot %d replaced\n", FLEE_SLOT);
    if (g_fleeOrig != fake_engine_threat) { g_fail++; printf("  FAIL the engine's test was not kept as the original\n"); } else printf("  OK   the engine's test is kept and called first\n");
    for (int i = 0; i < 6; i++) if (i != FLEE_SLOT && vt[i]) { g_fail++; printf("  FAIL slot %d was written\n", i); }

    printf("0.14.9: another unit's def loaded at an address the caches know\n");
    {   g_fleeMinSize = 3;
        FakeEnt *r = make_ent(DEF("vehicle", "fauna_main", "fauna_size1"), F_ALIVE | F_VEH);
        FakeDef *d = *(FakeDef **)(r->b + g_entDefOff);
        FakeDef *t1 = DEF("vehicle", "tank", "x"), *t2 = DEF("vehicle", "fauna_main", "fauna_size5"), *t3 = DEF("vehicle", "fauna_main", "fauna_size2");
        check("def A: fauna, fauna_size1", r, 0);
        memcpy(d->b, t1->b, sizeof d->b); check("same address, now a tank", r, 1);
        memcpy(d->b, t2->b, sizeof d->b); check("same address, now fauna_size5", r, 1);
        memcpy(d->b, t3->b, sizeof d->b); check("same address, now fauna_size2", r, 0);
        uint8_t *v = *(uint8_t **)(d->b + g_propBegOff); *(uint64_t *)(v + 2 * TAG_SIZE) = name_id("fauna_size6");
        check("same address and same props vector, last prop now fauna_size6", r, 1);
    }
    printf("fauna_soldier_flee_min_size = 3 (default)\n");
    g_fleeMinSize = 3;
    check("fauna, fauna_size1", f1, 0);
    check("fauna, fauna_size2", f2, 0);
    check("fauna, fauna_size2, second unit of the same def (cached)", f2b, 0);
    check("fauna, fauna_size3", f3, 1);
    check("fauna, fauna_size5 (size prop first in the list)", f5, 1);
    check("fauna, fauna_size9", f9, 1);
    check("fauna without a size prop", fn, 1);
    check("fauna with fauna_size1 and fauna_size4: the bigger counts", f14, 1);
    check("fauna, fauna_size2 + fauna_no_dodge (that prop is about the fauna's own dodging)", fno, 0);
    check("vehicle (not fauna) with a fauna_size1 prop", v1, 1);
    check("tank", tk, 1);
    check("car", car, 1);
    check("soldier (the engine says no)", hum, 0);
    check("fauna_size5 on a chassis the engine exempts (the engine says no)", f7t, 0);
    check("fauna_size1 on a chassis the engine exempts", f1t, 0);
    check("vehicle class unit without a def", nod, 1);
    check("fauna_size1 unit that is not alive (not counted as fauna)", dead, 1);

    printf("fauna_soldier_flee_min_size = 2\n");
    g_fleeMinSize = 2;
    check("fauna, fauna_size1", f1, 0);
    check("fauna, fauna_size2", f2, 1);
    check("fauna, fauna_size3", f3, 1);

    printf("fauna_soldier_flee_min_size = 6\n");
    g_fleeMinSize = 6;
    check("fauna, fauna_size5", f5, 0);
    check("fauna, fauna_size9", f9, 1);
    check("fauna without a size prop", fn, 1);
    check("tank", tk, 1);

    printf("fauna_soldier_flee_min_size = 10 (the ini maximum: every sized fauna)\n");
    g_fleeMinSize = DODGE_SIZES + 1;
    check("fauna, fauna_size9", f9, 0);
    check("fauna without a size prop", fn, 1);

    printf("fauna identification off (fauna prop not found): the engine's answer for everything\n");
    g_fleeMinSize = 3; g_okFauna = 0;
    check("fauna, fauna_size1", f1, 1);
    check("tank", tk, 1);
    g_okFauna = 1;

    printf("%d checks, %d failed\n", g_n, g_fail);
    printf(g_fail ? "FAILED\n" : "ALL OK\n");
    return g_fail != 0;
}
