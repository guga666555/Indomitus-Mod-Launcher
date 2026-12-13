/* GEM Fauna - offline test of the stamina bar rule (0.14.8, src/fx/fauna.c: vit_has_stamina, fauna_stamina)
 * Which fauna get the stamina bar in the vehicle panel and the stamina row of the direct-control HUD: only those whose
 * def has a vitality {Stamina} block. The engine gives every vitality extender stamina 100 / 100 and an empty block
 * (constructor); {Stamina} is read straight into the extender. The fake extender below is laid out as in 1.069 (read in
 * the three exes, see find_stamina_block in src/fx/engine.c): max +0xA0, current +0xA4, load columns +0xAC..+0xB8, inc
 * table +0xBC (5 movement modes x 4 load columns), movement_limits vector +0x110; the constructor's max 100.
 * build + run: cc -I src -o out/stamina_bar_test tests/stamina_bar_test.c && out/stamina_bar_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static void logf_(const char *fmt, ...) { (void)fmt; }
#define ENT_FLAGS 0x30
#define TAG_SIZE 0x60
#define TAG_NAME 0x40
static uint32_t g_entDefOff = 0x548, g_propBegOff = 0x330, g_propEndOff = 0x338;
static uint32_t g_actorOff = 0x578, g_vitOff = 0x18; static int g_okVit = 1;
static void **g_vtVitality;
static uint32_t g_stamMaxOff = 0xA0, g_stamCurOff = 0xA4, g_stamIncOff = 0xBC, g_stamLimitsOff = 0x110;
static int g_stamBlockOk = 1, g_stamDefaultKnown = 1, g_wantStaminaBar = 1; static float g_stamDefaultMax = 100.0f;
#define STAM_INC_N 20
#include "fx/fauna.c"

typedef struct { uint8_t b[0x200]; } Vit;
typedef struct { uint8_t b[0x1000]; } Ent;
static uint8_t g_actor[0x40];
static void *g_vtFake[4], *g_vtOther[4];
/* what the engine's constructor leaves in an extender (eVitalityExtender ctor, 1.069) */
static void vit_ctor(Vit *v)
{
    memset(v, 0, sizeof *v);
    *(void **)v->b = g_vtFake;
    *(float *)(v->b + 0xA0) = 100.0f; *(float *)(v->b + 0xA4) = 100.0f; *(uint64_t *)(v->b + 0xA8) = 1;
    *(float *)(v->b + 0xB0) = 20.0f; *(float *)(v->b + 0xB4) = 40.0f; *(uint64_t *)(v->b + 0xB8) = 0x42700000;   /* 60.0, then the inc table's first 0 */
}
/* {Stamina {max M} {current C} {inc ... rows} {load 0 40 65 100} {movement_limits rows}} as the reader stores it */
static float g_limitsBuf[3][3];
static void vit_block(Vit *v, float max, float cur, const float *rows5, int limits)
{
    *(float *)(v->b + 0xA0) = max; *(float *)(v->b + 0xA4) = cur;
    static const float load[4] = { 0, 40, 65, 100 };
    memcpy(v->b + 0xAC, load, sizeof load);
    if (rows5) for (int r = 0; r < 5; r++) for (int c = 0; c < 4; c++) *(float *)(v->b + 0xBC + (r * 4 + c) * 4) = rows5[r];
    if (limits) { *(void **)(v->b + 0x110) = g_limitsBuf; *(void **)(v->b + 0x118) = (uint8_t *)g_limitsBuf + 12 * limits; *(void **)(v->b + 0x120) = (uint8_t *)g_limitsBuf + sizeof g_limitsBuf; }
}
static Ent g_e;
static void own(Vit *v) { memset(&g_e, 0, sizeof g_e); g_e.b[ENT_FLAGS] = 2 | 8; *(uint8_t **)(g_e.b + 0x578) = g_actor; *(void **)(g_actor + 0x18) = v; }

static int g_n, g_fail;
static void check(const char *what, Vit *v, int want, float wantCur, float wantMax)
{
    own(v);
    float cur = -7.0f, max = -7.0f;
    int got = fauna_stamina(g_e.b, &cur, &max);
    int ok = got == want && (want ? cur == wantCur && max == wantMax : cur == -7.0f && max == -7.0f);
    g_n++; if (!ok) g_fail++;
    printf("  %-4s %-92s -> %s", ok ? "OK" : "FAIL", what, got ? "stamina shown" : "no stamina row");
    if (got) printf(" (%g / %g)", (double)cur, (double)max);
    printf("\n");
}

int main(void)
{
    static const float carnifex[5] = { +3, +3, +2, +1, -6 };    /* stay walk slow normal fast (Troopers_Carnifex.inc) */
    Vit v;
    g_vtVitality = g_vtFake;
    printf("stamina bar rule (fauna_stamina)\n");
    vit_ctor(&v);                                     check("no {Stamina} block (hormagaunt): the engine's 100 / 100", &v, 0, 0, 0);
    vit_ctor(&v); *(float *)(v.b + 0xA4) = 55.0f;     check("no block, current changed by something else: still no block", &v, 0, 0, 0);
    vit_ctor(&v); vit_block(&v, 150, 150, carnifex, 3); check("the carnifex's block (max 150, inc, load, 3 movement limits)", &v, 1, 150, 150);
    *(float *)(v.b + 0xA4) = 37.5f;                   check("the carnifex while sprinting: the current value", &v, 1, 37.5f, 150);
    vit_ctor(&v); vit_block(&v, 100, 100, carnifex, 0); check("a block with max 100 (the default) and inc rows, no limits", &v, 1, 100, 100);
    vit_ctor(&v); vit_block(&v, 100, 100, NULL, 2);   check("a block with max 100 and movement limits only", &v, 1, 100, 100);
    vit_ctor(&v); *(float *)(v.b + 0xBC + 19 * 4) = -6.0f; check("a block with one inc value only (fast, last load column)", &v, 1, 100, 100);
    vit_ctor(&v); *(float *)(v.b + 0xBC) = 3.0f;      check("a block with one inc value only (stay, first load column)", &v, 1, 100, 100);
    vit_ctor(&v); *(float *)(v.b + 0xA0) = 120.0f; *(float *)(v.b + 0xA4) = 120.0f; check("a block that sets max 120 only", &v, 1, 120, 120);
    vit_ctor(&v); vit_block(&v, 100, 100, NULL, 0);   check("a block that sets max 100, current 100, load only (changes nothing in the game): none", &v, 0, 0, 0);
    vit_ctor(&v); vit_block(&v, 150, 150, carnifex, 3); *(void **)(v.b + 0x118) = *(void **)(v.b + 0x110); memset(v.b + 0xBC, 0, 80);
    *(float *)(v.b + 0xA0) = 100.0f;                  check("limits vector emptied (begin == end, not NULL), no inc, max 100: none", &v, 0, 0, 0);
    vit_ctor(&v); vit_block(&v, 0, 0, carnifex, 3);   check("max 0 with a block: no row (nothing to show a share of)", &v, 0, 0, 0);
    vit_ctor(&v); vit_block(&v, -5, 0, carnifex, 3);  check("max below 0: no row", &v, 0, 0, 0);
    printf(" the engine's default max not found\n");
    g_stamDefaultKnown = 0;
    vit_ctor(&v); *(float *)(v.b + 0xA0) = 120.0f;    check("a block that sets max 120 only: not told apart, no row", &v, 0, 0, 0);
    vit_ctor(&v); vit_block(&v, 150, 150, carnifex, 3); check("the carnifex's block: shown", &v, 1, 150, 150);
    vit_ctor(&v);                                     check("no block: no row", &v, 0, 0, 0);
    g_stamDefaultKnown = 1;
    printf(" the {Stamina} block layout not recognised: as 0.14.7\n");
    g_stamBlockOk = 0;
    vit_ctor(&v);                                     check("no block: the engine's 100 / 100 shown, as 0.14.7 did", &v, 1, 100, 100);
    vit_ctor(&v); vit_block(&v, 0, 0, NULL, 0);       check("max 0: no row", &v, 0, 0, 0);
    g_stamBlockOk = 1;
    printf(" switches and missing pieces\n");
    vit_ctor(&v); vit_block(&v, 150, 150, carnifex, 3);
    g_wantStaminaBar = 0;                             check("fauna_stamina_bar=0: no row for the carnifex either", &v, 0, 0, 0);
    g_wantStaminaBar = 1;
    uint32_t mo = g_stamMaxOff; g_stamMaxOff = 0;     check("stamina fields not found: no row", &v, 0, 0, 0);
    g_stamMaxOff = mo;
    *(void **)v.b = g_vtOther;                        check("an extender of another class (vtable): no row", &v, 0, 0, 0);
    *(void **)v.b = g_vtFake;
    own(&v); *(void **)(g_actor + 0x18) = NULL;
    { float c = -7, m = -7; int got = fauna_stamina(g_e.b, &c, &m); g_n++; if (got || c != -7 || m != -7) g_fail++; printf("  %-4s %-92s -> %s\n", !got ? "OK" : "FAIL", "a unit without a vitality extender", got ? "stamina shown" : "no stamina row"); }
    own(&v); *(uint8_t **)(g_e.b + 0x578) = NULL;
    { float c = -7, m = -7; int got = fauna_stamina(g_e.b, &c, &m); g_n++; if (got) g_fail++; printf("  %-4s %-92s -> %s\n", !got ? "OK" : "FAIL", "a unit without an actor block", got ? "stamina shown" : "no stamina row"); }
    { float c = -7, m = -7; int got = fauna_stamina(NULL, &c, &m); g_n++; if (got) g_fail++; printf("  %-4s %-92s -> %s\n", !got ? "OK" : "FAIL", "no unit", got ? "stamina shown" : "no stamina row"); }
    g_okVit = 0; vit_ctor(&v); vit_block(&v, 150, 150, carnifex, 3); check("vitality finders not run: no row", &v, 0, 0, 0); g_okVit = 1;
    printf("%d checks, %d failed\n", g_n, g_fail);
    printf(g_fail ? "STAMINA BAR TEST FAILED\n" : "STAMINA BAR TEST OK\n");
    return g_fail != 0;
}
