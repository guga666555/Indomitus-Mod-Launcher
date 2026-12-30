/* GEM Fauna 0.17.0 / 0.17.1 - offline test of the foot IK's engine side (the real src/fx/footik.c + footik_core.c) on the fake
 * engine of tests/footik_fake.h. Checks:
 *   install: the destructor hook goes in before the constructor hook, then the redirect of the animation stage's end
 *   the unit list: a new unit is looked at 30 quants after its constructor; a unit with foot markers is listed and
 *     solved, one without is dropped, one without a skeleton keeps waiting; the destructor takes a unit off both lists
 *   every quant: the engine's own call runs first, exactly once
 *   on a 15 degree slope the listed unit's feet reach the ground under them, eased (first quant = speed x quant length)
 *   body off the terrain (in the air): the wrappers go back to the clip pose; back on the ground: solved again
 *   a quant length of 0 (pause) writes nothing
 *   ini numbers: a value in range is taken, out of range or not a number gives the default
 * build + run: any gcc/clang, also zig cc for Windows:
 *   cc -O1 -I src -o out/footik_units_test tests/footik_units_test.c -lm && out/footik_units_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>

/* ---- the bindings footik.c uses (same names as src/fx/core.c, patch.c and the Win32 calls) */
static int g_logQuiet = 1, g_logLines;
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); g_logLines++; if (!g_logQuiet) { printf("    log: "); vprintf(fmt, ap); printf("\n"); } va_end(ap); }
static uint8_t *g_base;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text;
static int in_text(const void *a) { (void)a; return 0; }
static int in_data(const void *a) { (void)a; return 0; }
static uint32_t func_of(const void *a) { (void)a; return 0; }
static int prologue_len(const uint8_t *f) { (void)f; return 5; }
static uint8_t *find_lea_to(const void *want, int which) { (void)want; (void)which; return NULL; }
static uint8_t *find_cstr(const char *s) { (void)s; return NULL; }
static void **find_vtable_rtti(const char *d) { (void)d; return NULL; }
typedef struct { int dummy; } CRITICAL_SECTION;
static int g_lockDepth, g_lockBad;
static void InitializeCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static void EnterCriticalSection(CRITICAL_SECTION *c) { (void)c; g_lockDepth++; }
static void LeaveCriticalSection(CRITICAL_SECTION *c) { (void)c; if (--g_lockDepth < 0) g_lockBad = 1; }
#define MEM_RESERVE 0
#define MEM_COMMIT 0
#define MEM_RELEASE 0
#define PAGE_EXECUTE_READWRITE 0
static void *VirtualAlloc(void *a, size_t n, int t, int p) { (void)a; (void)t; (void)p; return calloc(1, n); }
static int VirtualFree(void *a, size_t n, int t) { (void)n; (void)t; free(a); return 1; }
static void *GetCurrentProcess(void) { return NULL; }
static int FlushInstructionCache(void *h, const void *a, size_t n) { (void)h; (void)a; (void)n; return 1; }
/* hooks: recorded, in order */
static struct { uint8_t *f; uint8_t *stub; } g_jmp[4]; static int g_njmp, g_nredir, g_redirAfterJmps;
static uint8_t g_fakeTramp[2][16];
static int install_jmp5(uint8_t *f, void *hook, void **orig, const char *what)
{
    (void)what; if (g_njmp >= 2) return 0;
    *orig = g_fakeTramp[g_njmp]; g_jmp[g_njmp].f = f; g_jmp[g_njmp].stub = hook; g_njmp++; return 1;
}
static int g_animOrigCalls;
static void *fake_anim_end(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; g_animOrigCalls++; return (void *)(uintptr_t)0x77; }
static void *g_redirFn;
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what)
{
    (void)e8; (void)what; *orig = (void *)fake_anim_end; g_redirFn = fn; g_nredir++; g_redirAfterJmps = g_njmp; return 1;
}
/* ini */
static const char *g_iniKey[8], *g_iniVal[8]; static int g_nini;
static void ini_str(const char *key, const char *def, char *out, size_t n)
{
    const char *v = def;
    for (int i = 0; i < g_nini; i++) if (!strcmp(g_iniKey[i], key)) v = g_iniVal[i];
    strncpy(out, v, n - 1); out[n - 1] = 0;
}
static int ini_int(const char *key, int def) { char v[32]; ini_str(key, "", v, sizeof v); return v[0] ? atoi(v) : def; }

#include "fx/footik.c"
#include "footik_hiero_data.h"
#include "footik_fake.h"

static int g_bad;
static void expect(int cond, const char *what) { printf("  %-96s %s\n", what, cond ? "ok" : "FAILED"); if (!cond) g_bad++; }

static uint8_t *new_entity(void *root, double x, double y, double z)
{
    uint8_t *e = calloc(1, 0x200); float *m = (float *)(e + FK_ENT_MATRIX);
    m[0] = 1; m[4] = 1; m[8] = 1; m[9] = (float)x; m[10] = (float)y; m[11] = (float)z;
    *(void **)(e + FK_ENT_ROOT) = root;
    return e;
}
static void *mini_bone(const char *nm, void *parent)
{
    uint8_t *b = calloc(1, BSZ); char *s = (char *)b + OFF.name; size_t n = strlen(nm);
    memcpy(s, nm, n + 1); *(size_t *)(s + 0x10) = n; *(size_t *)(s + 0x18) = 15;
    FK_P(b, OFF.flags, uint16_t) = 4 | 1; { FkM34 id; fk_ident(&id); memcpy(b + OFF.local, id.m, 96); }
    FK_P(b, OFF.parent, void *) = parent;
    return b;
}
static const char *g_ids[4] = { "footik_fl", "footik_fr", "footik_hl", "footik_hr" };
static double worst_height_error(const double *h0)
{
    double w = 0;
    for (int i = 0; i < 4; i++) {
        FkV3 p = wpos(g_ids[i]); float f[3] = { (float)p.x, (float)p.y, (float)p.z };
        double e = fabs(p.z - t_get_height(f) - h0[i]);
        if (e > w) w = e;
    }
    return w;
}
static double worst_wrapper_turn(void)                  /* how far any wrapper's local is from identity */
{
    double w = 0; FkM34 id; fk_ident(&id);
    for (int i = 0; i < HD_NBONES; i++) {
        if (strncmp(hd_name[i], "footik_", 7) || !strchr(hd_name[i] + 7, '_')) continue;
        const double *l = (const double *)(g_b[i] + OFF.local);
        for (int k = 0; k < 12; k++) if (fabs(l[k] - id.m[k]) > w) w = fabs(l[k] - id.m[k]);
    }
    return w;
}

int main(void)
{
    static int tick = 33; static uint8_t fakeCtor[16], fakeDtor[16], fakeSite[16];
    char line[160];
    /* what find_footik would have found */
    g_fkSetLocal = (uint8_t *)(void *)t_set_local; g_fkUpdateWorld = (uint8_t *)(void *)t_update_world; g_fkGetHeight = (uint8_t *)(void *)t_get_height;
    g_fkTickMs = &tick; g_fkActorCtor = fakeCtor; g_fkActorDtor = fakeDtor; g_fkAnimSite = fakeSite;

    printf("== ini numbers\n");
    g_iniKey[0] = "footik_speed_deg"; g_iniVal[0] = "90"; g_iniKey[1] = "footik_max_angle_deg"; g_iniVal[1] = "500";
    g_iniKey[2] = "footik_max_reach_m"; g_iniVal[2] = "abc"; g_iniKey[3] = "footik_off_ground_m"; g_iniVal[3] = "2.5"; g_nini = 4;
    int inst = install_footik();
    expect(fabs(g_fkCfg.speed * 57.29578 - 90.0) < 1e-3, "footik_speed_deg=90 is taken");
    expect(fabs(g_fkCfg.max_angle * 57.29578 - 60.0) < 1e-3, "footik_max_angle_deg=500 (out of range) gives the default 60");
    expect(fabs(g_fkCfg.max_reach - 100.0) < 1e-9, "footik_max_reach_m=abc (not a number) gives the default 5 m");
    expect(fabs(g_fkOffGround - 50.0) < 1e-9, "footik_off_ground_m=2.5 is taken");
    printf("== install\n");
    expect(inst == 1 && g_njmp == 2 && g_nredir == 1, "two entry hooks and one call redirect");
    expect(g_jmp[0].f == fakeDtor && g_jmp[1].f == fakeCtor, "the destructor is hooked before the constructor");
    expect(g_redirAfterJmps == 2, "the animation stage is redirected last (the list hooks are in by then)");
    expect(!memcmp(g_jmp[0].stub, g_fkEntryStub, FK_STUB_SIZE) && *(void **)(g_jmp[0].stub + FK_STUB_FN) == (void *)fk_on_dtor
           && *(void **)(g_jmp[0].stub + FK_STUB_TRAMP) == (void *)g_fakeTramp[0], "destructor stub: the stub bytes, fk_on_dtor, its trampoline");
    expect(*(void **)(g_jmp[1].stub + FK_STUB_FN) == (void *)fk_on_ctor && *(void **)(g_jmp[1].stub + FK_STUB_TRAMP) == (void *)g_fakeTramp[1],
           "constructor stub: fk_on_ctor, its trampoline");
    void *(*after_anim)(void *, void *, void *, void *) = (void *(*)(void *, void *, void *, void *))g_redirFn;

    printf("== the unit list (15 degree slope, quant 33 ms, 90 deg/s)\n");
    g_slope_x = tan(15.0 * 3.14159265358979323846 / 180.0); g_slope_y = 0; g_ground0 = 0;
    build(hd_idle0, NULL, NULL, NULL);
    double h0[4]; for (int i = 0; i < 4; i++) h0[i] = wpos(g_ids[i]).z;              /* animated heights: body at the origin, up = z */
    void *mroot = mini_bone("root", NULL), *mkid = mini_bone("body", mroot); static void *mkids[1];
    mkids[0] = mkid; FK_P(mroot, OFF.ch_begin, void **) = mkids; FK_P(mroot, OFF.ch_end, void **) = mkids + 1;
    uint8_t *A = new_entity(g_b[0], 0, 0, 0), *B = new_entity(mroot, 300, 0, 300 * g_slope_x), *C = new_entity(NULL, 0, 0, 0);
    fk_on_ctor(A); fk_on_ctor(B); fk_on_ctor(C);
    expect(g_fkNPend == 3 && g_fkNUnit == 0, "three new units wait");
    g_setlocal = 0;
    void *r = NULL;
    for (int q = 0; q < 29; q++) r = after_anim(NULL, NULL, NULL, NULL);
    expect(g_animOrigCalls == 29 && r == (void *)(uintptr_t)0x77, "29 quants: the engine's own call ran 29 times, its result is passed back");
    expect(g_setlocal == 0 && g_fkNUnit == 0 && g_fkNPend == 3, "nothing is looked at or written before quant 30");
    after_anim(NULL, NULL, NULL, NULL);
    expect(g_fkNUnit == 1 && g_fkUnit[0] == A, "quant 30: the unit with foot markers is listed");
    expect(g_fkNPend == 1 && g_fkPend[0].ent == C, "the unit without markers is dropped, the one without a skeleton keeps waiting");
    expect(g_setlocal > 0, "the listed unit's wrappers are written in that same quant");
    {   /* eased: no wrapper may have turned more than 90 deg/s x 33 ms = 2.97 deg in the first quant */
        double worst = 0;
        for (int i = 0; i < HD_NBONES; i++) {
            if (strncmp(hd_name[i], "footik_", 7) || !strchr(hd_name[i] + 7, '_')) continue;
            const double *l = (const double *)(g_b[i] + OFF.local);
            double c = (l[0] + l[4] + l[8] - 1.0) / 2.0; if (c > 1) c = 1; if (c < -1) c = -1;
            double a = acos(c) * 57.29578; if (a > worst) worst = a;
        }
        snprintf(line, sizeof line, "first quant: the largest wrapper turn is %.2f deg (limit 2.97)", worst);
        expect(worst > 0.5 && worst < 2.98, line);
    }
    for (int q = 0; q < 200; q++) after_anim(NULL, NULL, NULL, NULL);
    double e1 = worst_height_error(h0);
    snprintf(line, sizeof line, "after 200 quants every foot is on the ground under it (worst height error %.3f units = %.1f mm)", e1, e1 / 20.0 * 1000.0);
    expect(e1 < 0.25, line);
    int before = g_setlocal; for (int q = 0; q < 50; q++) after_anim(NULL, NULL, NULL, NULL);
    expect(g_setlocal == before, "once settled nothing is written");

    printf("== body off the terrain\n");
    float *am = (float *)(A + FK_ENT_MATRIX);
    am[11] = 120.0f;                                     /* the body's position says 6 m up (limit 2.5 m); the bones stay where they are */
    for (int q = 0; q < 200; q++) after_anim(NULL, NULL, NULL, NULL);
    double t1 = worst_wrapper_turn();
    snprintf(line, sizeof line, "6 m above the terrain: every wrapper is back at the clip pose (largest matrix difference %.1e)", t1);
    expect(t1 < 1e-6, line);
    am[11] = 0.0f;
    for (int q = 0; q < 200; q++) after_anim(NULL, NULL, NULL, NULL);
    double e2 = worst_height_error(h0);
    snprintf(line, sizeof line, "back on the terrain: solved again (worst height error %.3f units)", e2);
    expect(e2 < 0.25, line);

    printf("== pause, model change, destructor\n");
    build(hd_idle0, NULL, NULL, NULL); *(void **)(A + FK_ENT_ROOT) = g_b[0];      /* clip pose again */
    tick = 0; g_setlocal = 0;
    for (int q = 0; q < 20; q++) after_anim(NULL, NULL, NULL, NULL);
    expect(g_setlocal == 0, "quant length 0 (pause): nothing is written");
    tick = 33;
    *(void **)(A + FK_ENT_ROOT) = mroot;                 /* the unit's model changed to one without markers */
    after_anim(NULL, NULL, NULL, NULL);
    expect(g_fkNUnit == 0 && g_fkNPend == 2, "a listed unit whose model lost its markers leaves the list and waits to be looked at again");
    *(void **)(A + FK_ENT_ROOT) = g_b[0];
    g_fkDebug = 1; g_logQuiet = 0; int lines = g_logLines;
    FK_P(g_b[find("footik_hl_2")], OFF.flags, uint16_t) &= (uint16_t)~4;          /* one wrapper the engine does not let be written yet */
    for (int q = 0; q < 30; q++) after_anim(NULL, NULL, NULL, NULL);
    expect(g_fkNUnit == 1 && g_fkUnit[0] == A, "with markers again it is listed again 30 quants later");
    expect(g_logLines == lines + 4, "footik_debug=1: one log line per leg when the unit is listed (above; hl names its locked wrapper)");
    FK_P(g_b[find("footik_hl_2")], OFF.flags, uint16_t) |= 4;
    lines = g_logLines;
    for (int q = 0; q < 300; q++) after_anim(NULL, NULL, NULL, NULL);
    expect(g_logLines == lines + 4, "footik_debug=1: one line per leg every 300 quants (above)");
    g_fkDebug = 0; g_logQuiet = 1;
    fk_on_dtor(A); fk_on_dtor(C);
    expect(g_fkNUnit == 0 && g_fkNPend == 0, "the destructor takes a listed unit and a waiting unit off the lists");
    g_setlocal = 0; int calls = g_animOrigCalls;
    for (int q = 0; q < 40; q++) after_anim(NULL, NULL, NULL, NULL);
    expect(g_setlocal == 0 && g_animOrigCalls == calls + 40, "after that nothing is written; the engine's call still runs every quant");
    fk_on_dtor(B);
    expect(g_lockDepth == 0 && !g_lockBad, "every lock taken was released");

    printf(g_bad ? "footik_units_test: FAILED (%d)\n" : "footik_units_test: ALL OK\n", g_bad);
    return g_bad != 0;
}
