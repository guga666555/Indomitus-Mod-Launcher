/* GEM Fauna - offline test of the two per-def caches (0.15.1): g_faunaCache (is_fauna, src/fx/fauna.c) and g_sizeCache
 * (def_size_info, src/fx/dodge.c).
 * Builds the real fauna.c and dodge.c against fake entities / defs / props, then:
 *   1. one thread: 400 defs (far more than the 64 slots, so slots are shared and evicted all the time), 200000 lookups in
 *      random order - every answer must be the def's own (fauna or not; size, never-dodge, tank);
 *   2. two threads on two defs that share a slot in both caches and have opposite answers, each thread asking only about
 *      its own def - no answer may ever be the other def's. Up to 0.15.0 a slot was several fields written one after the
 *      other, and this part failed within the first second (a fauna reported as no fauna, size 2 read as size 7).
 * build + run: any gcc/clang (-pthread), also zig cc for Windows:
 *   cc -O2 -pthread -I src -o out/def_cache_test tests/def_cache_test.c && out/def_cache_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#ifdef _WIN32
#include <process.h>
#else
#include <pthread.h>
#endif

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
#define STAM_INC_N 20
typedef uint32_t DWORD;
static DWORD GetCurrentThreadId(void) { return 1; }
static uint64_t name_id(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h | 1; }
static void fake_tag_ctor(void *tag, const char *s) { *(uint64_t *)tag = name_id(s); }
typedef void (*TagCtorCStrFn)(void *tag, const char *s);
static TagCtorCStrFn g_tagCtorCStr = fake_tag_ctor;
static uint8_t *next_call(uint8_t *p, size_t w, uint8_t **site) { (void)p; (void)w; (void)site; return NULL; }
static void **find_vtable_rtti(const char *d) { (void)d; return NULL; }
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what) { (void)e8; (void)fn; (void)orig; (void)what; return 0; }
static int vt_hook(void **vt, int slot, void *fn, void **orig) { *orig = vt[slot]; vt[slot] = fn; return 1; }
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
#define F_VEH   8
typedef struct { FakeEnt *e; int fauna, size, never, tank; } Unit;

static uint32_t g_rng = 12345;
static uint32_t rnd(void) { g_rng = g_rng * 1664525u + 1013904223u; return g_rng >> 8; }

/* a unit whose def has the given answers; the props sit among filler props, in random order */
static Unit make_unit(int fauna, int size, int never, int tank)
{
    const char *names[8]; int n = 0; char sz[32];
    names[n++] = "vehicle";
    if (fauna) names[n++] = "fauna_main";
    if (size) { snprintf(sz, sizeof sz, "fauna_size%d", size); names[n++] = sz; }
    if (never) names[n++] = "fauna_no_dodge";
    if (tank) names[n++] = "tank";
    names[n++] = "flesh";
    for (int i = n - 1; i > 0; i--) { int j = (int)(rnd() % (unsigned)(i + 1)); const char *t = names[i]; names[i] = names[j]; names[j] = t; }
    FakeDef *d = calloc(1, sizeof *d);
    uint8_t *v = calloc((size_t)n, TAG_SIZE);
    for (int i = 0; i < n; i++) *(uint64_t *)(v + i * TAG_SIZE) = name_id(names[i]);
    *(uint8_t **)(d->b + g_propBegOff) = v; *(uint8_t **)(d->b + g_propEndOff) = v + n * TAG_SIZE;
    Unit u; u.e = calloc(1, sizeof *u.e); u.fauna = fauna; u.size = size; u.never = never; u.tank = tank;
    u.e->b[ENT_FLAGS] = F_ALIVE | F_VEH;
    *(FakeDef **)(u.e->b + g_entDefOff) = d;
    return u;
}
static unsigned slot_of(const Unit *u) { return (unsigned)(((uintptr_t)*(void **)(u->e->b + g_entDefOff) >> 4) % FAUNA_CACHE_N); }

/* 1 = every answer is the unit's own */
static int answers_ok(const Unit *u)
{
    int s, nv, tk;
    if (is_fauna(u->e->b) != u->fauna) return 0;
    def_size_info(u->e->b, &s, &nv, &tk);
    return s == u->size && nv == u->never && tk == u->tank;
}

/* ---- part 2: two threads, one def each, same slot */
typedef struct { const Unit *u; long iters, wrong; volatile int done; } Job;
static volatile int g_stop;
static void job_run(Job *j)
{
    long n = 0, bad = 0;
    while (!g_stop) { for (int k = 0; k < 1000; k++) bad += !answers_ok(j->u); n += 1000; }
    j->iters = n; j->wrong = bad; j->done = 1;
}
#ifdef _WIN32
static unsigned __stdcall job_thread(void *p) { job_run(p); return 0; }
#else
static void *job_thread(void *p) { job_run(p); return NULL; }
#endif

#define NUNITS 400
int main(void)
{
    int fail = 0;
    g_okFauna = 1;
    *(uint64_t *)g_tagFaunaBuf = name_id("fauna_main");
    static uint8_t tankTag[0x80]; *(uint64_t *)tankTag = name_id("tank"); g_dodgeTankTag = tankTag;
    size_tags_init();                                           /* fauna_size1..9, fauna_no_dodge */

    /* 1. one thread */
    static Unit u[NUNITS];
    for (int i = 0; i < NUNITS; i++) u[i] = make_unit((int)(rnd() & 1), (int)(rnd() % (DODGE_SIZES + 1)), (int)(rnd() & 1), (int)(rnd() & 1));
    int used[FAUNA_CACHE_N] = { 0 }, shared = 0;
    for (int i = 0; i < NUNITS; i++) if (used[slot_of(&u[i])]++) shared++;
    long bad = 0;
    for (long k = 0; k < 200000; k++) bad += !answers_ok(&u[rnd() % NUNITS]);
    printf("  %-4s one thread: %d defs on %d slots (%d share a slot), 200000 lookups, %ld wrong\n", bad || !shared ? "FAIL" : "OK", NUNITS, FAUNA_CACHE_N, shared, bad);
    if (bad || !shared) fail = 1;

    /* 2. two threads: a fauna of size 2 that never dodges, and a tank of size 7 that is no fauna, in the same slot */
    Unit a = make_unit(1, 2, 1, 0), b = make_unit(0, 7, 0, 1);
    for (int tries = 0; slot_of(&a) != slot_of(&b) && tries < 100000; tries++) b = make_unit(0, 7, 0, 1);   /* the others are left allocated */
    if (slot_of(&a) != slot_of(&b)) { printf("  FAIL no two defs in one slot\n"); return 1; }
    Job ja = { &a, 0, 0, 0 }, jb = { &b, 0, 0, 0 };
#ifdef _WIN32
    _beginthreadex(NULL, 0, job_thread, &ja, 0, NULL); _beginthreadex(NULL, 0, job_thread, &jb, 0, NULL);
    for (volatile long w = 0; w < 600000000L; w++) { }
    g_stop = 1; while (!ja.done || !jb.done) { }
#else
    pthread_t ta, tb;
    pthread_create(&ta, NULL, job_thread, &ja); pthread_create(&tb, NULL, job_thread, &jb);
    struct timespec ts = { 2, 0 }; nanosleep(&ts, NULL);
    g_stop = 1; pthread_join(ta, NULL); pthread_join(tb, NULL);
#endif
    int ok2 = !ja.wrong && !jb.wrong && ja.iters > 1000 && jb.iters > 1000;
    printf("  %-4s two threads, two defs in slot %u: %ld + %ld lookups, wrong answers %ld + %ld\n", ok2 ? "OK" : "FAIL", slot_of(&a), ja.iters, jb.iters, ja.wrong, jb.wrong);
    if (!ok2) fail = 1;

    printf(fail ? "DEF CACHE TEST FAILED\n" : "DEF CACHE TEST OK\n");
    return fail;
}
