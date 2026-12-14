/* GEM Fauna - offline test of the weapon choice trace (0.14.9, src/fx/wtrace.c: wt_pick, wt_aim, wt_solve)
 * A fake vehicle brain with two weapon records (a curved mortar and a 5 m melee weapon) is run through the three
 * wrappers the way the engine calls them: the evaluation calls the pick, the pick calls the aim test once per weapon, the
 * aim test calls the solve. Checks: the line lists both weapons with their aim answers and solve values, the picked
 * weapon and the "walks in" note; nothing is traced for a non-fauna; repeats are throttled, a changed pick is written at
 * once; the line cap holds; the engine's return value and out[] pass through unchanged.
 * Offsets as found in the three 1.069 exes (see the offline check): brain -> unit +0x38, weapons +0x3B8 (stride 0x1B8,
 * weapon at +8), aimer +0xA8, props +0x98, tolerance +0x15E8, context: solution +0x110, error +0x118.
 * build + run: cc -I src -o out/weapon_trace_test tests/weapon_trace_test.c && out/weapon_trace_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ---- stubs for what wtrace.c uses from the rest of the dll ---- */
typedef int LONG;
typedef struct { int x; } CRITICAL_SECTION;
static void InitializeCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static void EnterCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static void LeaveCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static LONG InterlockedIncrement(volatile LONG *v) { return ++*v; }
static uint64_t g_nowMs = 100000;
static uint64_t GetTickCount64(void) { return g_nowMs; }
static char g_last[2048]; static int g_lines;
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_last, sizeof g_last, fmt, ap); va_end(ap); g_lines++; }
#define ENT_FLAGS 0x30
#define EXE_OFF(p) ((unsigned long long)(uintptr_t)(p))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text; static uint8_t *g_base;
static int in_text(const void *a) { (void)a; return 1; }
static uint32_t func_of(const void *a) { (void)a; return 0; }
static void **find_vtable_rtti(const char *d) { (void)d; return NULL; }
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what) { (void)e8; (void)fn; (void)orig; (void)what; return 1; }
static int install_jmp5(uint8_t *f, void *hook, void **orig, const char *what) { (void)f; (void)hook; (void)orig; (void)what; return 1; }
static int is_fauna(const uint8_t *e) { return e && e[0x10] == 'F'; }       /* test marker byte */
#include "fx/wtrace.c"

/* ---- fake engine ---- */
static uint8_t g_unit[0x200], g_target[0x200], g_brain[0x400], g_rec[0x40];
static uint8_t g_wrec[2][0x1B8];                                   /* contiguous, as the brain's vector */
static uint8_t g_wMortar[0x200], g_wMelee[0x200], g_aimMortar[0x40], g_aimMelee[0x40];
static uint8_t g_propsMortar[0x1700], g_propsMelee[0x1700], g_ctx[0x200];
static void *g_vtAim[32];
static int fake_aimtype(void *aimer) { return aimer == g_aimMortar ? 1 : 0; }
static float fake_range(void *w) { return w == g_wMortar ? 180.0f * 20 : 5.0f * 20; }
static uint64_t fake_solve(uint8_t *ctx) { (void)ctx; return 0x1234; }
static int g_mortarAns = 6, g_meleeAns = 3;
static uint64_t fake_aim(void *aimer, void *target, void *out, uint64_t flag)
{
    (void)target; (void)out; (void)flag;
    int m = aimer == g_aimMortar;
    memset(g_ctx, 0, sizeof g_ctx);
    g_ctx[0x110] = m ? 0 : 1; g_ctx[0x111] = 1; g_ctx[0x112] = 0;
    *(float *)(g_ctx + 0x118) = (m ? 55.0f : 2.0f) / 57.29578f;
    uint64_t s = wt_solve(g_ctx);                  /* the aim test's third call */
    if (s != 0x1234) printf("  FAIL solve return value not passed through\n");
    return m ? g_mortarAns : g_meleeAns;
}
static int g_pickCalls, g_pickWant = 1;
static uint64_t fake_pick(void *brain, void *rec, uint64_t level, void **out, uint64_t mode)
{
    (void)brain; (void)level; (void)mode;
    g_pickCalls++;
    out[0] = NULL;
    wt_aim(g_aimMortar, rec, NULL, 1); wt_aim(g_aimMelee, rec, NULL, 1);
    out[0] = g_pickWant == 0 ? (void *)g_wrec[0] : g_pickWant == 1 ? (void *)g_wrec[1] : NULL;
    return out[0] ? 1 : 0;
}

static int g_n, g_fail;
static void check(const char *what, int ok) { g_n++; if (!ok) g_fail++; printf("  %-4s %s\n", ok ? "OK" : "FAIL", what); }

int main(void)
{
    o_wtBrainEnt = 0x38; o_wtWlist = 0x3B8; o_wtWstride = 0x1B8; o_wtAimer = 0xA8; o_wtProps = 0x98; o_wtTol = 0x15E8; o_wtSol = 0x110; o_wtErr = 0x118;
    g_wtAimTypeFn = (uint8_t *)fake_aimtype; g_wtAimTypeSlot = 21; g_vtAim[21] = (void *)fake_aimtype; g_wtRangeFn = (uint8_t *)fake_range;
    g_wtPickOrig = fake_pick; g_wtAimOrig = fake_aim; g_wtSolveOrig = fake_solve;
    InitializeCriticalSection(&g_wtCs);
    *(void ***)g_aimMortar = g_vtAim; *(void ***)g_aimMelee = g_vtAim;
    *(uint8_t **)(g_aimMortar + 0x10) = g_wMortar; *(uint8_t **)(g_aimMelee + 0x10) = g_wMelee;
    *(uint8_t **)(g_wMortar + 0xA8) = g_aimMortar; *(uint8_t **)(g_wMelee + 0xA8) = g_aimMelee;
    *(uint8_t **)(g_wMortar + 0x98) = g_propsMortar; *(uint8_t **)(g_wMelee + 0x98) = g_propsMelee;
    *(float *)(g_propsMortar + 0x15E8) = 10.0f / 57.29578f; *(float *)(g_propsMelee + 0x15E8) = 40.0f / 57.29578f;
    *(uint8_t **)(g_wrec[0] + 8) = g_wMortar; *(uint8_t **)(g_wrec[1] + 8) = g_wMelee;
    *(uint8_t **)(g_brain + 0x3B8) = g_wrec[0]; *(uint8_t **)(g_brain + 0x3C0) = g_wrec[0] + 2 * 0x1B8;
    *(uint8_t **)(g_brain + 0x38) = g_unit;
    g_unit[0x10] = 'F'; g_unit[ENT_FLAGS] = 2 | 8; *(uint32_t *)(g_unit + 0xC0) = 0x8001;
    g_target[ENT_FLAGS] = 2 | 4; *(uint32_t *)(g_target + 0xC0) = 0xC005;
    *(uint8_t **)(g_rec + 0x18) = g_target; ((float *)(g_rec + 0x28))[0] = 80.0f * 20;

    printf("weapon choice trace (fake brain: w0 curved mortar 180 m, w1 melee 5 m; target a soldier 80 m away)\n");
    void *out[3] = { (void *)1, (void *)2, (void *)3 };
    int before = g_lines;
    uint64_t r = wt_pick(g_brain, g_rec, 0, out, 0);
    printf("       %s\n", g_last);
    check("engine answer passes through (found 1, out[0] = the engine's record)", r == 1 && out[0] == (void *)g_wrec[1]);
    check("one line written for a fauna", g_lines == before + 1);
    check("w0: curved 180 m, aim 6 CANNOT aim, solution 0, off 55.0 deg, tolerance 10.0",
          strstr(g_last, "[w0 curved 180 m: aim 6 CANNOT aim (solution 0, bones 1, blocked 0, off 55.0 deg, tolerance 10.0)]") != NULL);
    check("w1: direct 5 m, aim 3 can aim, tolerance 40.0", strstr(g_last, "[w1 direct 5 m: aim 3 can aim (solution 1, bones 1, blocked 0, off 2.0 deg, tolerance 40.0)]") != NULL);
    check("unit and target ids, soldier, 80.0 m", strstr(g_last, "(id 0x8001) vs soldier") && strstr(g_last, "(id 0xC005) 80.0 m"));
    check("melee picked against a target 80 m away -> \"picked w1 (beyond its range: the unit walks in)\"", strstr(g_last, "-> picked w1 (beyond its range: the unit walks in)") != NULL);

    g_nowMs += 1000; before = g_lines;
    wt_pick(g_brain, g_rec, 0, out, 0);
    check("repeat within 2 s with the same pick: no line", g_lines == before);
    g_pickWant = 0; g_mortarAns = 3; before = g_lines;
    wt_pick(g_brain, g_rec, 0, out, 0);
    printf("       %s\n", g_last);
    check("pick changed to the mortar: written at once, \"picked w0\", 80 m inside 180 m: no walk-in note",
          g_lines == before + 1 && strstr(g_last, "-> picked w0") && !strstr(g_last, "walks in"));
    g_nowMs += 2000; before = g_lines;
    wt_pick(g_brain, g_rec, 0, out, 0);
    check("same pick 2 s later: written again", g_lines == before + 1);
    g_pickWant = 2; before = g_lines;
    wt_pick(g_brain, g_rec, 0, out, 0);
    check("no weapon: \"no weapon picked\", found 0", g_lines == before + 1 && strstr(g_last, "-> no weapon picked") && strstr(g_last, "found 0"));

    g_nowMs += 3000; g_wrec[1][0] = 1; before = g_lines;
    wt_pick(g_brain, g_rec, 0, out, 0);
    check("a record with its first byte set: \"record off\"", g_lines == before + 1 && strstr(g_last, "[w1 direct 5 m: record off]"));
    g_wrec[1][0] = 0;

    g_unit[0x10] = 0; g_nowMs += 5000; before = g_lines; g_pickCalls = 0;
    r = wt_pick(g_brain, g_rec, 0, out, 0);
    check("non-fauna: engine pick called once, no line, trace not armed", g_pickCalls == 1 && g_lines == before && t_wtOn == 0);
    g_unit[0x10] = 'F';

    t_wtN = 0;
    uint64_t a = wt_aim(g_aimMortar, g_rec, NULL, 1);
    check("aim test outside a pick: answer passes through, nothing recorded", a == (uint64_t)g_mortarAns && t_wtN == 0);

    g_wtMaxLines = g_wtLines + 2; int cap0 = g_lines;
    for (int i = 0; i < 6; i++) { g_nowMs += 3000; wt_pick(g_brain, g_rec, 0, out, 0); }
    check("cap: 2 more pick lines and the cap notice, then nothing", g_lines == cap0 + 3 && strstr(g_last, "no more"));

    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
