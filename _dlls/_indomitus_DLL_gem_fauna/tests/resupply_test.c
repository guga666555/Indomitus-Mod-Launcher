/* GEM Fauna - offline test of "Resupply also heals fauna" (src/fx/resupply.c, 0.18.0, 0.18.1)
 * Builds the real resupply.c and fauna.c against a fake army (squads of entity ids, entities, vitality) and a fake engine
 * that keeps a squad's price like the real one, takes it from a wallet and enables Resupply only if the price can be paid
 * and is not 0. Checks who is healed, what it costs, that it is asked once and that the engine's resupply runs first.
 *   cc -I src -o out/resupply_test tests/resupply_test.c && out/resupply_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ---- the engine bindings resupply.c / fauna.c use (same layout as src/fx/core.c, engine.c, patch.c) */
static int g_logLines; static char g_lastLog[512];
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_lastLog, sizeof g_lastLog, fmt, ap); va_end(ap); g_logLines++; printf("    log: %s\n", g_lastLog); }
static uint8_t *g_base;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text;
static int in_text(const void *a) { (void)a; return 0; }
static uint32_t func_of(const void *a) { (void)a; return 0; }
static int prologue_len(const uint8_t *f) { (void)f; return 0; }
static uint8_t *find_cstr(const char *s) { (void)s; return NULL; }
static uint8_t *find_lea_to(const void *w, int k) { (void)w; (void)k; return NULL; }
static uint8_t *find_bytes(uint8_t *p, size_t n, const uint8_t *pat, size_t m) { (void)p; (void)n; (void)pat; (void)m; return NULL; }
static int calls_to(const void *fn, uint8_t **out, int max) { (void)fn; (void)out; (void)max; return 0; }
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what) { (void)e8; (void)fn; (void)orig; (void)what; return 0; }
static int install_jmp5(uint8_t *f, void *hook, void **orig, const char *what) { (void)f; (void)hook; (void)orig; (void)what; return 0; }
static uint32_t g_entDefOff = 0x548;
#define ENT_FLAGS 0x30
#define TAG_SIZE 0x60
static uint32_t g_propBegOff = 0x330, g_propEndOff = 0x338;
static uint32_t g_actorOff = 0x578, g_vitOff = 0x18; static int g_okVit = 1;
static void **g_vtVitality;
typedef float (*VitGetFn)(void *vit);
static uint32_t g_stamMaxOff, g_stamCurOff, g_stamIncOff, g_stamLimitsOff; static int g_stamBlockOk, g_stamDefaultKnown, g_wantStaminaBar = 1; static float g_stamDefaultMax;
#define STAM_INC_N 20
static uint64_t name_id(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull; return h | 1; }
typedef struct { void **vt; float max, cur; int restores; } FakeVit;
static float fake_health(void *v) { return ((FakeVit *)v)->cur; }
static float fake_max(void *v) { return ((FakeVit *)v)->max; }
static VitGetFn g_getHealth = fake_health, g_getMaxHealth = fake_max;

#include "fx/fauna.c"
#include "fx/resupply.c"

/* ---- the fake army */
#define F_ALIVE 2
#define F_HUMAN 4
#define F_VEH   8
#define MEM 0x90
#define STRIDE 0x108
static void *g_vt[4];
static uint8_t *g_ents[64]; static int g_nEnts;
static uint8_t *make_def(const char *prop)
{
    uint8_t *d = calloc(1, 0x600), *v = calloc(2, TAG_SIZE);
    *(uint64_t *)v = name_id("vehicle"); if (prop) *(uint64_t *)(v + TAG_SIZE) = name_id(prop);
    *(uint8_t **)(d + g_propBegOff) = v; *(uint8_t **)(d + g_propEndOff) = v + (prop ? 2 : 1) * TAG_SIZE;
    return d;
}
static int32_t make_ent(uint8_t *def, uint8_t flags, float cur, float max)
{
    uint8_t *e = calloc(1, 0xE00), *actor = calloc(1, 0x100); FakeVit *v = calloc(1, sizeof *v);
    v->vt = g_vt; v->cur = cur; v->max = max;
    e[ENT_FLAGS] = flags; *(uint8_t **)(e + g_entDefOff) = def; *(uint8_t **)(e + g_actorOff) = actor; *(FakeVit **)(actor + g_vitOff) = v;
    g_ents[g_nEnts] = e; return g_nEnts++;
}
static uint8_t *ent_of(const int32_t *id) { return *id >= 0 && *id < g_nEnts ? g_ents[*id] : NULL; }
static FakeVit *vit_of(int32_t id) { return *(FakeVit **)(*(uint8_t **)(g_ents[id] + g_actorOff) + g_vitOff); }
static void fake_restore(void *v) { FakeVit *f = v; f->cur = f->max; f->restores++; }

static uint8_t g_army[4 * STRIDE]; static int32_t g_mem[4][8]; static float g_price[4][4];
static void set_squad(int k, int32_t id, const int32_t *m, int n, float ammo)
{
    uint8_t *s = g_army + k * STRIDE; memset(s, 0, STRIDE);
    *(int32_t *)s = id; memcpy(g_mem[k], m, n * sizeof *m);
    *(int32_t **)(s + MEM) = g_mem[k]; *(int32_t **)(s + MEM + 8) = g_mem[k] + n;
    memset(g_price[k], 0, sizeof g_price[k]); g_price[k][2] = ammo;
}

/* the engine's price of a squad, kept in the record (flag +4, 4 floats +8; ammo = part 2) */
static int g_worked;
static float *fake_price(float *o, uint8_t *s)
{
    if (!s[4]) { g_worked++; memcpy(s + 8, g_price[(s - g_army) / STRIDE], 16); s[4] = 1; }
    memcpy(o, s + 8, 16); return o;
}
/* the engine's resupply: puts g_newMember in the empty places, throws the kept price away; notes what it saw */
static int g_engineRuns, g_healedBeforeEngine; static int32_t g_newMember = -1;
static void fake_resupply(uint8_t *s)
{
    g_engineRuns++;
    for (int32_t *p = *(int32_t **)(s + MEM); p < *(int32_t **)(s + MEM + 8); p++) {
        if (*p >= 0 && vit_of(*p)->restores) g_healedBeforeEngine = 1;
        if (*p == -1 && g_newMember >= 0) *p = g_newMember;
    }
    memset(g_price[(s - g_army) / STRIDE], 0, sizeof g_price[0]); s[4] = 0;
}
static float g_ammo;
static float ammo_price(int k) { float c[4]; fx_rs_price(c, g_army + k * STRIDE); return c[2]; }
static int button(int k) { float c = ammo_price(k); return c <= g_ammo && c > 0; }                          /* exe+0x113D40's rule */
static int click(int k) { float c = ammo_price(k); if (g_ammo < c) return 0; g_ammo -= c; fx_rs_squad(g_army + k * STRIDE); return 1; }   /* exe+0x103A80 */

static int g_fail, g_n;
static void ok_(int c, const char *w) { g_n++; if (!c) g_fail++; printf("  %-4s %s\n", c ? "OK" : "FAIL", w); }

int main(void)
{
    g_okFauna = 1; *(uint64_t *)g_tagFaunaBuf = name_id("fauna_main"); g_vtVitality = g_vt;
    g_rsMemOff = MEM; g_rsEntFn = (void *)ent_of; g_rsRestoreFn = (void *)fake_restore;
    g_rsKeptFlag = 4; g_rsKeptPrice = 8; g_rsAmmoIdx = 2;
    g_rsSquadOrig = fake_resupply; g_rsPriceOrig = fake_price;

    uint8_t *fauna = make_def("fauna_main"), *tank = make_def(NULL), *man = make_def(NULL);
    int32_t hurt = make_ent(fauna, F_ALIVE | F_VEH, 300, 1000), hurt2 = make_ent(fauna, F_ALIVE | F_VEH, 10, 75000), fit = make_ent(fauna, F_ALIVE | F_VEH, 1000, 1000);
    int32_t dead = make_ent(fauna, F_VEH, 0, 1000), zero = make_ent(fauna, F_ALIVE | F_VEH, 0, 1000), car = make_ent(tank, F_ALIVE | F_VEH, 500, 1000);
    int32_t soldier = make_ent(man, F_ALIVE | F_HUMAN, 40, 100), rounded = make_ent(fauna, F_ALIVE | F_VEH, 999.95f, 1000), fresh = make_ent(fauna, F_ALIVE | F_VEH, 1000, 1000);
    vit_of(hurt2)->vt = g_vt;

    printf("a squad is resupplied\n");
    int32_t m1[] = { hurt, hurt2, fit, dead, zero, car, soldier, -1 };
    g_newMember = fresh; set_squad(0, 7, m1, 8, 50);
    fx_rs_squad(g_army);
    ok_(g_engineRuns == 1 && !g_healedBeforeEngine, "the engine's resupply runs once, before the heal");
    ok_(vit_of(hurt)->cur == 1000 && vit_of(hurt2)->cur == 75000, "wounded fauna: full health");
    ok_(!vit_of(fit)->restores && !vit_of(fresh)->restores, "fauna at full health (and the new member): not touched");
    ok_(!vit_of(dead)->restores && !vit_of(zero)->restores, "dead fauna: not touched");
    ok_(vit_of(car)->cur == 500 && vit_of(soldier)->cur == 40, "tank and soldier: health as the engine left it");
    ok_(strstr(g_lastLog, "squad 7: 2 of ") && strstr(g_lastLog, "for 2 ammo (the lowest was at 0%)"), "log line: squad, how many, lowest health");
    int lines = g_logLines; fx_rs_squad(g_army); ok_(g_logLines == lines, "nothing wounded: no log line");
    set_squad(0, 8, m1, 0, 0); fx_rs_squad(g_army);
    memset(g_army + MEM, 0, 16); fx_rs_squad(g_army); ok_(g_engineRuns == 4, "squad without members / without a list: only the engine's part");

    printf("the price\n");
    int32_t a[] = { hurt, hurt2, fit }, b[] = { soldier, car }, r[] = { rounded, fit };
    vit_of(hurt)->cur = 999 - 2; vit_of(hurt2)->cur = 10; g_ammo = 1000; g_worked = 0;
    set_squad(0, 1, a, 3, 50); set_squad(1, 2, b, 2, 30); set_squad(2, 3, r, 2, 0); set_squad(3, 4, a, 2, 0);
    ok_(ammo_price(0) == 52, "50 ammo of refill + 2 wounded fauna (a scratch on a small one, a huge one nearly dead) = 52");
    ok_(ammo_price(0) == 52 && ammo_price(0) == 52 && g_worked == 1, "asked again (button, all, payment): still 52, not added twice");
    ok_(ammo_price(1) == 30, "wounded soldier and tank: the engine's price");
    ok_(ammo_price(2) == 0 && !button(2), "fauna at 99.995% (rounding) and at 100%: nothing to pay, button grey");
    ok_(ammo_price(3) == 2 && button(3), "nothing to refill, 2 wounded: 2 ammo, and the engine's rule lights the button");
    ok_(click(3) && g_ammo == 998 && vit_of(hurt)->cur == 1000 && vit_of(hurt2)->cur == 75000, "clicked: 2 ammo paid, both healed");
    ok_(ammo_price(3) == 0 && !button(3), "afterwards: nothing to pay, button grey");
    vit_of(hurt)->cur = 300; set_squad(0, 1, a, 3, 50); g_ammo = 50.5f;
    ok_(!button(0) && !click(0) && vit_of(hurt)->cur == 300 && g_ammo == 50.5f, "refill 50 + 1 heal with 50.5 ammo: grey, not healed, nothing taken");
    g_ammo = 51; ok_(button(0) && click(0) && g_ammo == 0 && vit_of(hurt)->cur == 1000, "with 51: paid to 0, healed");
    vit_of(hurt)->cur = 300; g_rsCost = 5; set_squad(0, 1, a, 3, 0); ok_(ammo_price(0) == 5, "fauna_resupply_heal_cost=5: 5 for one wounded");
    float c[4]; g_price[0][0] = 7; g_army[4] = 0; fx_rs_price(c, g_army); ok_(c[0] == 7 && c[1] == 0 && c[3] == 0, "manpower, special and research points: untouched");
    printf("resupply_test: %d checks, %d failed: %s\n", g_n, g_fail, g_fail ? "FAILED" : "ALL OK");
    return g_fail != 0;
}
