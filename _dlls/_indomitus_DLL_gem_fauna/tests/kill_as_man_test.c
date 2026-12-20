/* GEM Fauna - offline test of the "small fauna count as infantry kills" rule (src/fx/kills.c, 0.15.0)
 * Builds the real kills.c, dodge.c and fauna.c (def_props, def_size_info) against fake entities / defs / props, a fake
 * kill credit and a fake casualty-statistics slot, and checks what the engine is handed:
 *   fauna with {props "fauna_size<N>"}, N <= fauna_kill_as_man_max_size (3) -> a stand-in unit whose class bits say
 *       human (so the engine books the man counter, the man experience and the man block), carrying the real unit's
 *       player byte for the statistics; the real unit is never written to
 *   bigger fauna, fauna without a size prop, real vehicles, humans, fauna_kill_as_man=0 -> the real unit, untouched
 *   the statistics hook only acts on a destroy event (kind 3) and always puts the event back
 * build + run: any gcc/clang, also zig cc for Windows:
 *   cc -I src -o out/kill_as_man_test tests/kill_as_man_test.c && out/kill_as_man_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>

/* ---- the engine bindings kills.c / dodge.c / fauna.c use (same layout as src/fx/core.c, engine.c, patch.c) */
static int g_logQuiet;
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); if (!g_logQuiet) { printf("    log: "); vprintf(fmt, ap); printf("\n"); } va_end(ap); }
static uint8_t *g_base;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text;
static int in_text(const void *a) { (void)a; return 0; }
static int is_code(const void *a) { return a != NULL; }
static uint32_t func_of(const void *a) { (void)a; return 0; }
static int prologue_len(const uint8_t *f) { (void)f; return 5; }
static uint32_t g_entDefOff = 0x548;
#define ENT_FLAGS 0x30
#define TAG_SIZE 0x60
static uint32_t g_propBegOff = 0x330, g_propEndOff = 0x338;
static uint32_t g_actorOff, g_vitOff; static int g_okVit;
static void **g_vtVitality;
static uint32_t g_stamMaxOff, g_stamCurOff, g_stamIncOff, g_stamLimitsOff; static int g_stamBlockOk, g_stamDefaultKnown, g_wantStaminaBar = 1; static float g_stamDefaultMax;
#define STAM_INC_N 20
typedef uint32_t DWORD;
static DWORD GetCurrentThreadId(void) { return 1; }
static uint64_t name_id(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h | 1; }
static void fake_tag_ctor(void *tag, const char *s) { *(uint64_t *)tag = name_id(s); }
typedef void (*TagCtorCStrFn)(void *tag, const char *s);
static TagCtorCStrFn g_tagCtorCStr = fake_tag_ctor;
static uint8_t *next_call(uint8_t *p, size_t w, uint8_t **site) { (void)p; (void)w; (void)site; return NULL; }
static void **g_rttiVt;                                        /* what find_vtable_rtti answers */
static void **find_vtable_rtti(const char *d) { (void)d; return g_rttiVt; }
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what) { (void)e8; (void)fn; (void)orig; (void)what; return 0; }
static int vt_hook(void **vt, int slot, void *fn, void **orig) { *orig = vt[slot]; vt[slot] = fn; return 1; }
static void *g_jmp5Target, *g_jmp5Hook, *g_jmp5Give;           /* the fake inline hook: *orig = g_jmp5Give */
static int g_jmp5Fail;
static int install_jmp5(uint8_t *f, void *hook, void **orig, const char *what)
{
    (void)what;
    if (g_jmp5Fail) return 0;
    g_jmp5Target = f; g_jmp5Hook = hook; *orig = g_jmp5Give;
    return 1;
}
static int g_okAlly;
static int relation(const uint8_t *a, const uint8_t *b) { (void)a; (void)b; return 0; }
static int chassis_manual(const uint8_t *e) { (void)e; return 0; }
static const char *ent_kind(const uint8_t *e) { (void)e; return "unit"; }

#include "fx/fauna.c"
#include "fx/dodge.c"
#include "fx/kills.c"

/* ---- fakes */
#define F_ACTOR 2
#define F_HUMAN 4
#define F_VEH   8
#define PLAYER_OFF 0xDA8
typedef struct { uint8_t b[0x600]; } FakeDef;
typedef struct { uint8_t b[0xE00]; } FakeEnt;
static FakeDef *make_def(const char **props, int n)
{
    FakeDef *d = calloc(1, sizeof *d);
    uint8_t *v = calloc(n ? n : 1, TAG_SIZE);
    for (int i = 0; i < n; i++) *(uint64_t *)(v + i * TAG_SIZE) = name_id(props[i]);
    *(uint8_t **)(d->b + g_propBegOff) = v; *(uint8_t **)(d->b + g_propEndOff) = v + n * TAG_SIZE;
    return d;
}
static FakeEnt *make_ent(FakeDef *d, uint8_t flags, uint8_t player)
{
    FakeEnt *e = calloc(1, sizeof *e);
    e->b[ENT_FLAGS] = flags; e->b[PLAYER_OFF] = player;
    *(FakeDef **)(e->b + g_entDefOff) = d;
    return e;
}
#define DEF(...) make_def((const char *[]){ __VA_ARGS__ }, (int)(sizeof((const char *[]){ __VA_ARGS__ }) / sizeof(char *)))

/* the engine's kill credit: records what victim it was given */
static int g_creditCalls; static const uint8_t *g_creditSelf, *g_creditVictim; static uint8_t g_creditFlags, g_creditPlayer;
static void fake_engine_credit(void *self, void *victim)
{
    g_creditCalls++; g_creditSelf = self; g_creditVictim = victim;
    g_creditFlags = ((const uint8_t *)victim)[ENT_FLAGS];
    g_creditPlayer = ((const uint8_t *)victim)[PLAYER_OFF];
}
/* the engine's casualty statistics slot: records the unit the event pointed at while it ran */
typedef struct { uint32_t kind; uint32_t pad; const uint8_t *unit; } FakeEvent;
static int g_casCalls; static const uint8_t *g_casUnit; static uint8_t g_casFlags, g_casPlayer;
static uint8_t fake_engine_casualty(void *self, void *evt)
{
    (void)self; g_casCalls++;
    g_casUnit = ((FakeEvent *)evt)->unit;
    g_casFlags = g_casUnit ? g_casUnit[ENT_FLAGS] : 0;
    g_casPlayer = g_casUnit ? g_casUnit[PLAYER_OFF] : 0;
    return 1;
}

static int g_fail, g_n;
static void ok_(int cond, const char *what) { g_n++; if (!cond) { g_fail++; printf("  FAIL %s\n", what); } else printf("  OK   %s\n", what); }

/* the kill credit: "as man" = the engine gets a stand-in with human bits, and the real unit is not touched */
static void check_credit(const char *what, FakeEnt *e, int asMan)
{
    uint8_t before[0xE00]; memcpy(before, e->b, sizeof before);
    int calls = g_creditCalls;
    fx_credit_kill((void *)0x1234, e->b);
    int got = g_creditCalls == calls + 1 && g_creditSelf == (const uint8_t *)0x1234;
    if (asMan) got = got && g_creditVictim != e->b && (g_creditFlags & F_HUMAN) && !(g_creditFlags & F_VEH);
    else       got = got && g_creditVictim == e->b && g_creditFlags == e->b[ENT_FLAGS];
    got = got && !memcmp(before, e->b, sizeof before);
    g_n++; if (!got) g_fail++;
    printf("  %-4s %-72s -> %s\n", got ? "OK" : "FAIL", what, asMan ? "man kill (stand-in, real unit untouched)" : "vehicle kill (the engine's own answer)");
}
/* the statistics: "as man" = while the slot runs the event points at a human stand-in with the real player byte */
static void check_stats(const char *what, FakeEnt *e, uint32_t kind, int asMan)
{
    FakeEvent ev = { kind, 0, e ? e->b : NULL };
    const uint8_t *before = ev.unit;
    uint8_t before_ent[0xE00]; if (e) memcpy(before_ent, e->b, sizeof before_ent);
    int calls = g_casCalls;
    uint8_t r = ((CasualtyFn)g_casVt[CAS_SLOT])((void *)0x5678, &ev);
    int got = r == 1 && g_casCalls == calls + 1 && ev.unit == before;                 /* the event is always put back */
    if (asMan) got = got && g_casUnit != before && (g_casFlags & F_HUMAN) && !(g_casFlags & F_VEH) && g_casPlayer == e->b[PLAYER_OFF];
    else       got = got && g_casUnit == before;
    if (e) got = got && !memcmp(before_ent, e->b, sizeof before_ent);
    g_n++; if (!got) g_fail++;
    printf("  %-4s %-72s -> %s\n", got ? "OK" : "FAIL", what, asMan ? "infantry block" : "the engine's own answer");
}

int main(void)
{
    g_okFauna = 1;
    *(uint64_t *)g_tagFaunaBuf = name_id("fauna_main");
    g_okKillMan = g_okKillStats = 1;
    g_casPlayerOff = PLAYER_OFF; g_casEntOff = (uint32_t)offsetof(FakeEvent, unit);

    FakeEnt *f1  = make_ent(DEF("vehicle", "fauna_main", "fauna_size1"), F_ACTOR | F_VEH, 3);
    FakeEnt *f2  = make_ent(DEF("vehicle", "fauna_main", "flesh", "fauna_size2"), F_ACTOR | F_VEH, 4);
    FakeEnt *f2b = make_ent(*(FakeDef **)(f2->b + g_entDefOff), F_ACTOR | F_VEH, 4);             /* same def, second unit */
    FakeEnt *f3  = make_ent(DEF("vehicle", "fauna_main", "fauna_size3"), F_ACTOR | F_VEH, 5);
    FakeEnt *f4  = make_ent(DEF("vehicle", "fauna_main", "fauna_size4"), F_ACTOR | F_VEH, 5);
    FakeEnt *f5  = make_ent(DEF("fauna_size5", "vehicle", "fauna_main"), F_ACTOR | F_VEH, 1);
    FakeEnt *f9  = make_ent(DEF("vehicle", "fauna_main", "fauna_size9"), F_ACTOR | F_VEH, 1);
    FakeEnt *fn  = make_ent(DEF("vehicle", "fauna_main", "flesh"), F_ACTOR | F_VEH, 2);          /* fauna, no size prop */
    FakeEnt *f14 = make_ent(DEF("vehicle", "fauna_main", "fauna_size1", "fauna_size4"), F_ACTOR | F_VEH, 2);
    FakeEnt *fnd = make_ent(DEF("vehicle", "fauna_main", "fauna_size2", "fauna_no_dodge"), F_ACTOR | F_VEH, 7);
    FakeEnt *v1  = make_ent(DEF("vehicle", "wheeled", "fauna_size1"), F_ACTOR | F_VEH, 2);       /* not a fauna */
    FakeEnt *tk  = make_ent(DEF("vehicle", "tank"), F_ACTOR | F_VEH, 2);
    FakeEnt *hum = make_ent(DEF("human"), F_ACTOR | F_HUMAN, 2);
    FakeEnt *nod = make_ent(NULL, F_ACTOR | F_VEH, 2);                                           /* no def */
    FakeEnt *dead = make_ent(DEF("vehicle", "fauna_main", "fauna_size1"), F_VEH, 6);             /* actor bit gone (dead) */
    FakeEnt *hf  = make_ent(DEF("human", "fauna_main", "fauna_size1"), F_ACTOR | F_HUMAN, 2);    /* human with fauna props */
    FakeEnt *hv  = make_ent(DEF("human", "fauna_main", "fauna_size1"), F_ACTOR | F_HUMAN | F_VEH, 2);   /* both class bits */

    printf("install\n");
    g_creditFn = (uint8_t *)0xABCD; g_jmp5Give = (void *)fake_engine_credit;
    ok_(install_kill_credit() && g_jmp5Hook == (void *)fx_credit_kill && g_jmp5Target == (uint8_t *)0xABCD && g_creditOrig == fake_engine_credit,
        "the kill credit is hooked and the engine's function is kept as the original");
    static void *vt[8]; vt[CAS_SLOT] = (void *)fake_engine_casualty;
    g_casVt = vt;
    ok_(install_kill_stats() && vt[CAS_SLOT] == (void *)fx_casualty && g_casOrig == fake_engine_casualty, "the casualty statistics slot is replaced, the engine's slot kept");
    { int w = 0; for (int i = 0; i < 8; i++) if (i != CAS_SLOT && vt[i]) w++; ok_(!w, "no other vtable slot was written"); }
    g_jmp5Fail = 1; { void *o = NULL; CreditKillFn save = g_creditOrig; g_creditOrig = NULL; ok_(!install_kill_credit() && g_creditOrig == NULL, "a refused inline hook leaves the feature off"); g_creditOrig = save; (void)o; }
    g_jmp5Fail = 0;

    printf("fauna_kill_as_man_max_size = 3 (default) - veterancy (kill counter and experience)\n");
    g_killManMaxSize = 3;
    check_credit("fauna, fauna_size1", f1, 1);
    check_credit("fauna, fauna_size2", f2, 1);
    check_credit("fauna, fauna_size2, second unit of the same def (cached)", f2b, 1);
    check_credit("fauna, fauna_size3", f3, 1);
    check_credit("fauna, fauna_size4", f4, 0);
    check_credit("fauna, fauna_size5 (size prop first in the list)", f5, 0);
    check_credit("fauna, fauna_size9", f9, 0);
    check_credit("fauna without a size prop", fn, 0);
    check_credit("fauna with fauna_size1 and fauna_size4: the bigger counts", f14, 0);
    check_credit("fauna, fauna_size2 + fauna_no_dodge (that prop is about dodging)", fnd, 1);
    check_credit("vehicle (not fauna) with a fauna_size1 prop", v1, 0);
    check_credit("tank", tk, 0);
    check_credit("soldier", hum, 0);
    check_credit("vehicle class unit without a def", nod, 0);
    check_credit("fauna_size1 unit whose actor bit is gone (still booked as man)", dead, 1);
    check_credit("human-class unit carrying fauna props (never a fauna kill)", hf, 0);
    check_credit("unit with both class bits and fauna props (the engine's own answer)", hv, 0);

    printf("fauna_kill_as_man_max_size = 3 - multiplayer statistics\n");
    check_stats("destroy event, fauna, fauna_size1", f1, CAS_EVT_DESTROY, 1);
    check_stats("destroy event, fauna, fauna_size3", f3, CAS_EVT_DESTROY, 1);
    check_stats("destroy event, fauna, fauna_size4", f4, CAS_EVT_DESTROY, 0);
    check_stats("destroy event, fauna without a size prop", fn, CAS_EVT_DESTROY, 0);
    check_stats("destroy event, tank", tk, CAS_EVT_DESTROY, 0);
    check_stats("destroy event, soldier", hum, CAS_EVT_DESTROY, 0);
    check_stats("destroy event, unit with both class bits and fauna props", hv, CAS_EVT_DESTROY, 0);
    check_stats("another event kind (4), fauna_size1", f1, 4, 0);
    check_stats("destroy event without a unit", NULL, CAS_EVT_DESTROY, 0);

    printf("fauna_kill_as_man_max_size = 1\n");
    g_killManMaxSize = 1;
    check_credit("fauna, fauna_size1", f1, 1);
    check_credit("fauna, fauna_size2", f2, 0);
    check_stats("destroy event, fauna, fauna_size2", f2, CAS_EVT_DESTROY, 0);

    printf("fauna_kill_as_man_max_size = 9 (the ini maximum: every sized fauna)\n");
    g_killManMaxSize = DODGE_SIZES;
    check_credit("fauna, fauna_size9", f9, 1);
    check_credit("fauna without a size prop", fn, 0);
    check_credit("tank", tk, 0);

    printf("the hooks' own switches off (feature not installed in this exe)\n");
    g_killManMaxSize = 3; g_okKillMan = 0; g_okKillStats = 0;
    check_credit("fauna, fauna_size1 (kill credit off)", f1, 0);
    check_stats("destroy event, fauna, fauna_size1 (statistics off)", f1, CAS_EVT_DESTROY, 0);
    g_okKillMan = g_okKillStats = 1;

    printf("fauna identification off (fauna prop not found)\n");
    g_okFauna = 0;
    check_credit("fauna, fauna_size1", f1, 0);
    check_stats("destroy event, fauna, fauna_size1", f1, CAS_EVT_DESTROY, 0);
    g_okFauna = 1;

    printf("%d checks, %d failed\n", g_n, g_fail);
    printf(g_fail ? "FAILED\n" : "ALL OK\n");
    return g_fail != 0;
}
