/* GEM Fauna - offline test of the small fauna vault (src/fx/vault.c, 0.16.0)
 * Builds the real vault.c, fauna.c and dodge.c (is_fauna, def_has_prop, def_size_info) against a fake engine: fake pather
 * profiles and obstacle types, a fake query builder and obstacle cost that record what they are handed, fake units with
 * a fake chassis (vault animation Tag) and a fake animation holder / forward-movement test. Checks:
 *   which units get the vault bit on their path query (prop, size 1..fauna_vault_max_size, fauna only, a vault animation
 *   that moves the unit, the borrowed profile present with {CanVault}); the engine's own vaulters are left alone
 *   what the engine's obstacle cost is handed: for a marked query on a vaultable type, a copy carrying the borrowed
 *   profile and its index (everything else byte-identical, the real query untouched); otherwise the real query
 *   the per-def answer cache: a yes is kept, a no is asked again, a changed def is asked again
 *   the vault step log passes the engine's answer through
 * build + run: any gcc/clang, also zig cc for Windows:
 *   cc -I src -o out/vault_test tests/vault_test.c -lm && out/vault_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>

/* ---- the engine bindings vault.c / dodge.c / fauna.c use (same layout as src/fx/core.c, engine.c, patch.c) */
static int g_logQuiet, g_logLines;
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); g_logLines++; if (!g_logQuiet) { printf("    log: "); vprintf(fmt, ap); printf("\n"); } va_end(ap); }
static uint8_t *g_base;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata;
static int in_text(const void *a) { (void)a; return 0; }
static int in_data(const void *a) { (void)a; return 0; }
static int is_code(const void *a) { return a != NULL; }
static uint32_t func_of(const void *a) { (void)a; return 0; }
static int prologue_len(const uint8_t *f) { (void)f; return 5; }
static int calls_to(const void *fn, uint8_t **out, int max) { (void)fn; (void)out; (void)max; return 0; }
static uint8_t *find_lea_to(const void *want, int which) { (void)want; (void)which; return NULL; }
static uint8_t *find_bytes(uint8_t *p, size_t n, const uint8_t *pat, size_t m) { (void)p; (void)n; (void)pat; (void)m; return NULL; }
static uint32_t g_entDefOff = 0x548;
#define ENT_FLAGS 0x30
#define TAG_SIZE 0x60
typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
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
static int g_redirects;
static int redirect_call(uint8_t *e8, void *fn, void **orig, const char *what) { (void)e8; (void)fn; (void)orig; (void)what; g_redirects++; return 1; }
static int patch_call_rel32(uint8_t *e8, uint8_t *pad, const char *what) { (void)e8; (void)pad; (void)what; return 1; }
static int vt_hook(void **vt, int slot, void *fn, void **orig) { *orig = vt[slot]; vt[slot] = fn; return 1; }
static int install_jmp5(uint8_t *f, void *hook, void **orig, const char *what) { (void)f; (void)hook; (void)orig; (void)what; return 0; }
static int g_okAlly;
static int relation(const uint8_t *a, const uint8_t *b) { (void)a; (void)b; return 0; }
static int chassis_manual(const uint8_t *e) { (void)e; return 0; }
static const char *ent_kind(const uint8_t *e) { (void)e; return "unit"; }

#include "fx/fauna.c"
#include "fx/dodge.c"
#include "fx/vault.c"

/* ---- fakes */
#define F_ACTOR 2
#define F_HUMAN 4
#define F_VEH   8
#define PROF_STRIDE 0xF8
#define CTX_SIZE 0xF0
static void set_name(void *at, const char *s) { MsString *m = at; memset(m, 0, sizeof *m); m->size = strlen(s); m->cap = 15; memcpy(m->u.buf, s, m->size); }

/* pather profiles: human (CanVault), human_tpc, fauna_small, fauna_med */
static uint8_t g_profBuf[4 * PROF_STRIDE], *g_profVec[2];
static uint8_t *prof(int i) { return g_profBuf + i * PROF_STRIDE; }
/* obstacle types: construction_vaultable (flag_vaultable), tank_trap, unbreakable_vaultable (flag_vaultable) */
static uint8_t g_typeBuf[3 * 0x40], *g_typeVec[2];

/* the engine's builder: what SetProfile + the builder leave in the ctx (bit 0x40 only for a CanVault profile) */
static int g_buildCalls;
static void fake_engine_build(void *ctx, void *ent)
{
    (void)ent; g_buildCalls++;
    uint8_t *c = ctx; const uint8_t *p = *(const uint8_t **)(c + 0xD0);
    uint32_t *fl = (uint32_t *)(c + 0xE8);
    *fl = (*fl & ~0x40u) | ((*(const uint32_t *)(p + 0xF0) & 8) ? 0x40u : 0);
}
/* the engine's obstacle cost: records the ctx it got; 5 = vaulted with a CanVault profile, 75 = the fauna's own cost */
static int g_costCalls; static const uint8_t *g_costCtx; static uint8_t g_costSeen[CTX_SIZE];
static float fake_engine_cost(void *ctx, const float *dir, const uint8_t *obst)
{
    (void)dir; g_costCalls++; g_costCtx = ctx; memcpy(g_costSeen, ctx, CTX_SIZE);
    const uint8_t *p = *(const uint8_t *const *)((const uint8_t *)ctx + 0xD0);
    const uint8_t *t = obst[0x3F] < 3 ? g_typeBuf + obst[0x3F] * 0x40 : NULL;
    if (t && (t[0x20] & 0x10) && (*(const uint32_t *)(p + 0xF0) & 8)) return (*(const uint32_t *)((const uint8_t *)ctx + 0xE8) & 0x40) ? 5.0f : 100000.0f;
    return 75.0f;
}
/* the vault animation: a Tag (name at +0x40), returned by the chassis' slot 31 */
static __attribute__((aligned(16))) uint8_t g_tagVault[0x60], g_tagEmpty[0x60];
typedef struct { void **vt; void *tag; } FakeChassis;
static void *fake_chassis_tag(void *ch) { return ((FakeChassis *)ch)->tag; }
static void *g_chassisVt[40];
/* the forward-movement test: answer and movement per test */
static int g_animCalls; static uint8_t g_animRet = 1; static float g_animMove = 0.9f;
static uint8_t fake_anim_move(void *holder, void *tag, float *v) { (void)holder; (void)tag; g_animCalls++; v[0] = g_animMove; v[1] = 0; v[2] = 0; return g_animRet; }
/* the vault step */
static uint8_t g_stepRet;
static uint8_t fake_engine_step(void *order, void *link) { (void)order; (void)link; return g_stepRet; }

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
static uint8_t g_animHolder[16], g_holderBox[0x200];
static FakeEnt *make_ent(FakeDef *d, uint8_t flags, void *tag, int holder)
{
    FakeEnt *e = calloc(1, sizeof *e);
    e->b[ENT_FLAGS] = flags;
    *(FakeDef **)(e->b + g_entDefOff) = d;
    FakeChassis *ch = calloc(1, sizeof *ch); ch->vt = g_chassisVt; ch->tag = tag;
    *(FakeChassis **)(e->b + 0xDE0) = ch;
    *(uint8_t **)(e->b + 0xB0) = holder ? g_holderBox : NULL;
    return e;
}
#define DEF(...) make_def((const char *[]){ __VA_ARGS__ }, (int)(sizeof((const char *[]){ __VA_ARGS__ }) / sizeof(char *)))

static int g_fail, g_n;
static void ok_(int cond, const char *what) { g_n++; if (!cond) { g_fail++; printf("  FAIL %s\n", what); } else printf("  OK   %s\n", what); }

/* a fresh query for unit e with pather profile p: SetProfile, then the constructor's (hooked) builder call */
static int query_marked(FakeEnt *e, int p, int *animCalls)
{
    __attribute__((aligned(16))) uint8_t ctx[CTX_SIZE]; memset(ctx, 0xA5, sizeof ctx);
    ctx[0xC8] = (uint8_t)p; *(uint8_t **)(ctx + 0xD0) = prof(p); *(uint32_t *)(ctx + 0xE8) = 0x20;
    int a = g_animCalls, b = g_buildCalls;
    fx_vault_build(ctx, e->b);
    if (animCalls) *animCalls = g_animCalls - a;
    if (g_buildCalls != b + 1) { printf("  FAIL the engine's builder ran %d times\n", g_buildCalls - b); g_fail++; }
    return (*(uint32_t *)(ctx + 0xE8) & 0x40) != 0;
}
static void check_mark(const char *what, FakeEnt *e, int want)
{
    int got = query_marked(e, 2, NULL);
    g_n++; if (got != want) g_fail++;
    printf("  %-4s %-78s -> %s\n", got == want ? "OK" : "FAIL", what, got ? "may vault" : "no vault");
}

int main(void)
{
    g_logQuiet = 1;
    /* profiles / types */
    set_name(prof(0), "human");       *(uint32_t *)(prof(0) + 0xF0) = 8 | 4;
    set_name(prof(1), "human_tpc");   *(uint32_t *)(prof(1) + 0xF0) = 4;
    set_name(prof(2), "fauna_small"); *(uint32_t *)(prof(2) + 0xF0) = 0;
    set_name(prof(3), "fauna_med");   *(uint32_t *)(prof(3) + 0xF0) = 0;
    g_profVec[0] = g_profBuf; g_profVec[1] = g_profBuf + sizeof g_profBuf;
    set_name(g_typeBuf, "construction_vaultable"); g_typeBuf[0x20] = 0x10;
    set_name(g_typeBuf + 0x40, "tank_trap");       g_typeBuf[0x60] = 0x01;
    set_name(g_typeBuf + 0x80, "unbreakable_vaultable"); g_typeBuf[0xA0] = 0x10 | 0x08;
    g_typeVec[0] = g_typeBuf; g_typeVec[1] = g_typeBuf + sizeof g_typeBuf;
    set_name(g_tagVault + 0x40, "getover_middle"); set_name(g_tagEmpty + 0x40, "");
    g_chassisVt[0xF8 / 8] = (void *)fake_chassis_tag;
    *(void **)(g_holderBox + 0x150) = g_animHolder;
    /* what the finders would have found (editor 1.069 values) */
    g_vChassisOff = 0xDE0; g_vChassisSlot = 0xF8; g_vTagSizeOff = 0x50; g_vHolderOff1 = 0xB0; g_vHolderOff2 = 0x150;
    g_vProfFlagsOff = 0xF0; g_vCtxFlagsOff = 0xE8; g_vCtxProfOff = 0xD0; g_vCtxIdxOff = 0xC8; g_vProfStride = PROF_STRIDE;
    g_vTypeFlagsOff = 0x20; g_vObstIdOff = 0x3F; g_vProfiles = g_profVec; g_vTypes = g_typeVec;
    g_vBuildOrig = fake_engine_build; g_vCostOrig = fake_engine_cost; g_vAnimMove = fake_anim_move;
    g_vStepOrig = fake_engine_step; g_vStepOrderEntOff = 8; g_vStepEntAdj = -0xAF0;
    /* fauna identification + the prop tags, as main.c / install_vault set them up */
    g_okFauna = 1; g_tagCtorCStr(g_tagFaunaBuf, g_faunaProp);
    g_vCostSiteN = 2; g_vCostSites[0] = (uint8_t *)1; g_vCostSites[1] = (uint8_t *)2; g_vBuildSite = (uint8_t *)3; g_vStepSite = (uint8_t *)4;
    ok_(install_vault() && g_redirects == 4 && g_okVaultStep, "install: both obstacle-cost calls, the builder call and the vault step call redirected");

    printf("--- which units get the vault bit on their path query (fauna_vault_max_size=2, profile \"human\")\n");
    FakeEnt *s1 = make_ent(DEF("vehicle", "fauna_main", "fauna_size1", "fauna_can_vault"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *s2 = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size2"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *s3 = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size3"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *s12 = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1", "fauna_size3"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *nosz = make_ent(DEF("fauna_main", "fauna_can_vault"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *noprop = make_ent(DEF("fauna_main", "fauna_size1"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *human = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1"), F_ACTOR | F_HUMAN, g_tagVault, 1);
    FakeEnt *veh = make_ent(DEF("vehicle", "fauna_can_vault", "fauna_size1"), F_ACTOR | F_VEH, g_tagVault, 1);
    FakeEnt *dead = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1"), F_VEH, g_tagVault, 1);
    FakeEnt *notag = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1"), F_ACTOR | F_VEH, g_tagEmpty, 1);
    FakeEnt *nohold = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1"), F_ACTOR | F_VEH, g_tagVault, 0);
    check_mark("fauna, fauna_can_vault, fauna_size1, vault animation moves it", s1, 1);
    check_mark("fauna, fauna_can_vault, fauna_size2", s2, 1);
    check_mark("fauna, fauna_can_vault, fauna_size3 (bigger than the limit)", s3, 0);
    check_mark("fauna with fauna_size1 and fauna_size3 (the bigger one counts)", s12, 0);
    check_mark("fauna, fauna_can_vault, no size prop", nosz, 0);
    check_mark("fauna, fauna_size1, no fauna_can_vault", noprop, 0);
    check_mark("soldier carrying the same props", human, 0);
    check_mark("vehicle without the fauna prop, with fauna_can_vault and fauna_size1", veh, 0);
    check_mark("fauna that is not in the scene (actor bit clear)", dead, 0);
    check_mark("chassis without a vault animation (not a foot chassis)", notag, 0);
    check_mark("no animation holder yet", nohold, 0);
    {
        FakeEnt *stand = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1", "x_stand"), F_ACTOR | F_VEH, g_tagVault, 1);
        g_animMove = 0.0f; check_mark("vault animation present but does not move the unit", stand, 0);
        g_animMove = 0.9f; g_animRet = 0; check_mark("forward-movement test fails", stand, 0);
        g_animRet = 1; check_mark("same unit once its animation moves it", stand, 1);
    }
    {   /* a soldier's query: the engine already set the bit - nothing asked, nothing changed */
        int a; int got = query_marked(s1, 0, &a);
        ok_(got && a == 0, "a query with a CanVault profile keeps the engine's bit and asks nothing");
    }
    g_vaultMaxSize = 1; check_mark("fauna_size2 with fauna_vault_max_size=1", s2, 0); g_vaultMaxSize = 2;
    {   /* borrowed profile */
        strcpy(g_vaultProfile, "nobody"); g_vBorrowBegin = NULL;
        check_mark("fauna_vault_profile names no profile", s1, 0);
        strcpy(g_vaultProfile, "human_tpc"); g_vBorrowBegin = NULL;
        check_mark("fauna_vault_profile names a profile without {CanVault}", s1, 0);
        strcpy(g_vaultProfile, "human"); g_vBorrowBegin = NULL;
        check_mark("fauna_vault_profile = human again", s1, 1);
        ok_(g_vBorrowIdx == 0, "borrowed profile index = 0 (\"human\")");
        uint8_t *save = g_profVec[0]; g_profVec[0] = NULL;
        check_mark("profiles not loaded yet (empty vector)", s1, 0);
        g_profVec[0] = save;
    }
    {   /* another thread is in the forward-movement test right now */
        FakeEnt *busy = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size2", "x_busy"), F_ACTOR | F_VEH, g_tagVault, 1);
        g_vaultBusy = 1; check_mark("another thread is filling the cache: not now", busy, 0);
        g_vaultBusy = 0; check_mark("the same unit afterwards", busy, 1);
    }

    printf("--- the per-def answer cache\n");
    {
        FakeEnt *c = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1", "x_cache"), F_ACTOR | F_VEH, g_tagVault, 1);
        int a1, a2, a3;
        query_marked(c, 2, &a1); query_marked(c, 2, &a2);
        FakeEnt *c2 = make_ent(*(FakeDef **)(c->b + g_entDefOff), F_ACTOR | F_VEH, g_tagVault, 1);
        query_marked(c2, 2, &a3);
        ok_(a1 == 1 && a2 == 0 && a3 == 0, "a yes is kept: asked once for two queries and a second unit of the same def");
        FakeEnt *n = make_ent(DEF("fauna_main", "fauna_can_vault", "fauna_size1", "x_no"), F_ACTOR | F_VEH, g_tagVault, 1);
        g_animMove = 0.0f; query_marked(n, 2, &a1); query_marked(n, 2, &a2); g_animMove = 0.9f;
        ok_(a1 == 1 && a2 == 1, "a no is asked again on the next query");
        FakeDef *d = *(FakeDef **)(c->b + g_entDefOff);
        uint8_t *v = calloc(4, TAG_SIZE);
        const char *np[] = { "fauna_main", "fauna_can_vault", "fauna_size2", "x_other" };
        for (int i = 0; i < 4; i++) *(uint64_t *)(v + i * TAG_SIZE) = name_id(np[i]);
        *(uint8_t **)(d->b + g_propBegOff) = v; *(uint8_t **)(d->b + g_propEndOff) = v + 4 * TAG_SIZE;
        query_marked(c, 2, &a1);
        ok_(a1 == 1, "another def loaded at the same address (other props vector): asked again");
    }

    printf("--- what the engine's obstacle cost is handed\n");
    {
        __attribute__((aligned(16))) uint8_t ctx[CTX_SIZE], before[CTX_SIZE], obst[0x40] = { 0 };
        float dir[2] = { 1, 0 };
        for (int i = 0; i < CTX_SIZE; i++) ctx[i] = (uint8_t)(i * 7 + 3);
        ctx[0xC8] = 2; *(uint8_t **)(ctx + 0xD0) = prof(2); *(uint32_t *)(ctx + 0xE8) = 0x20 | 0x40;      /* a marked fauna query */
        memcpy(before, ctx, sizeof ctx);
        obst[0x3F] = 0;                                                                                       /* construction_vaultable */
        float r = fx_vault_cost(ctx, dir, obst);
        int same = 1;
        for (int i = 0; i < (int)(0xE8 + 4); i++) {
            if (i >= 0xD0 && i < 0xD8) continue;
            if (i == 0xC8) continue;
            if (g_costSeen[i] != before[i]) same = 0;
        }
        ok_(g_costCtx != ctx && *(uint8_t **)(g_costSeen + 0xD0) == prof(0) && g_costSeen[0xC8] == 0 && (*(uint32_t *)(g_costSeen + 0xE8) & 0x40),
            "marked query, vaultable type: a copy with profile \"human\", index 0, vault bit set");
        ok_(same, "  the copy is byte-identical to the query everywhere else (position, player, collider bits, flags)");
        ok_(!memcmp(ctx, before, sizeof ctx), "  the real query is not touched");
        ok_(r == 5.0f, "  the answer is the soldier's vault cost (5)");
        obst[0x3F] = 2; r = fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx != ctx && r == 5.0f, "marked query, a second vaultable type (unbreakable_vaultable): vaulted too");
        obst[0x3F] = 1; r = fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx == ctx && r == 75.0f, "marked query, type without flag_vaultable: the real query (the fauna's own cost)");
        obst[0x3F] = 0xFF; fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx == ctx, "marked query, obstacle without a type (0xFF): the real query");
        obst[0x3F] = 9; fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx == ctx, "marked query, type id outside the types vector: the real query");
        obst[0x3F] = 0; *(uint32_t *)(ctx + 0xE8) = 0x20; r = fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx == ctx && r == 75.0f, "unmarked fauna query, vaultable type: the real query (the fauna's own cost, as before)");
        ctx[0xC8] = 0; *(uint8_t **)(ctx + 0xD0) = prof(0); *(uint32_t *)(ctx + 0xE8) = 0x40; r = fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx == ctx && r == 5.0f, "a soldier's query (CanVault profile, engine's own bit): the real query");
        ctx[0xC8] = 2; *(uint8_t **)(ctx + 0xD0) = prof(2); *(uint32_t *)(ctx + 0xE8) = 0x40;
        int save = g_vBorrowIdx; g_vBorrowIdx = -1; fx_vault_cost(ctx, dir, obst);
        ok_(g_costCtx == ctx, "borrowed profile unknown: the real query");
        g_vBorrowIdx = save;
        ok_(g_costCalls == 8, "the engine's cost ran exactly once per call");
    }

    printf("--- the vault step log\n");
    {
        uint8_t order[0x40] = { 0 };
        *(uint8_t **)(order + 8) = s1->b + 0xAF0;
        g_logQuiet = 0; int l = g_logLines;
        g_stepRet = 0; uint8_t r0 = fx_vault_step(order, NULL);
        int logged = g_logLines > l;
        g_stepRet = 1; uint8_t r1 = fx_vault_step(order, NULL);
        g_logQuiet = 1;
        ok_(r0 == 0 && r1 == 1 && logged, "the engine's answer is passed through; a failed fauna vault is logged");
    }
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
