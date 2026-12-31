/* gem_melee 0.1.59-g2: host test of the player hunt gate (pc_gate / pa_eligible, the hunt table, fol_wrap, the log budgets) on fake brains.
   Linux: gcc -O1 -g -fsanitize=address,undefined -Wno-unused-function -Wno-unused-variable -I <stub dir with a fake windows.h> src/test/test_player_hunt.c -o test_player_hunt -lm
   (the stub = GEM Fauna's tests\stub\windows.h plus LARGE_INTEGER / QueryPerformanceCounter / InterlockedCompareExchange / InterlockedDecrement). Prints ALL OK. */
#include "../chase/chase.c"
#include <stdlib.h>

/* --- the Win32 / core bits the unit references, enough to run the gate --- */
LONG InterlockedIncrement(volatile LONG *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
LONG InterlockedDecrement(volatile LONG *p) { return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
LONG InterlockedExchange(volatile LONG *p, LONG v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { __atomic_compare_exchange_n(p, &c, v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return c; }
void InitializeCriticalSection(CRITICAL_SECTION *c) { (void)c; }
void EnterCriticalSection(CRITICAL_SECTION *c) { (void)c; }
void LeaveCriticalSection(CRITICAL_SECTION *c) { (void)c; }
void MemoryBarrier(void) {}
void GetSystemInfo(SYSTEM_INFO *s) { memset(s, 0, sizeof *s); }
SIZE_T VirtualQuery(const void *a, MEMORY_BASIC_INFORMATION *m, SIZE_T n) { (void)a; (void)m; (void)n; return 0; }
void *VirtualAlloc(void *a, SIZE_T n, DWORD f, DWORD p) { (void)a; (void)n; (void)f; (void)p; return NULL; }
BOOL VirtualFree(void *a, SIZE_T n, DWORD f) { (void)a; (void)n; (void)f; return 1; }
BOOL FlushInstructionCache(HANDLE h, const void *a, SIZE_T n) { (void)h; (void)a; (void)n; return 1; }
HANDLE GetCurrentProcess(void) { return NULL; }
DWORD GetTickCount(void) { return 0; }
DWORD GetPrivateProfileStringW(const wchar_t *a, const wchar_t *b, const wchar_t *d, wchar_t *o, DWORD n, const wchar_t *f) { (void)a; (void)b; (void)f; wcsncpy(o, d, n); return (DWORD)wcslen(o); }
UINT GetPrivateProfileIntW(const wchar_t *a, const wchar_t *b, int d, const wchar_t *f) { (void)a; (void)b; (void)f; return (UINT)d; }
int MultiByteToWideChar(UINT cp, DWORD fl, const char *s, int n, wchar_t *o, int m) { (void)cp; (void)fl; (void)n; int i = 0; for (; s[i] && i < m - 1; i++) o[i] = (wchar_t)s[i]; o[i] = 0; return i + 1; }
int WideCharToMultiByte(UINT cp, DWORD fl, const wchar_t *s, int n, char *o, int m, const char *d, int *u) { (void)cp; (void)fl; (void)n; (void)d; (void)u; int i = 0; for (; s[i] && i < m - 1; i++) o[i] = (char)s[i]; o[i] = 0; return i + 1; }
int _strnicmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }
volatile int core_flip_on, core_trace_on, core_suspect_all; int core_hull_shapes;
core_suspect_t core_suspect[CORE_SUSPECT_N];
void core_vlog(int m, const char *fmt, va_list ap) { (void)m; vprintf(fmt, ap); printf("\n"); }
const wchar_t *core_ini_pathw(void) { return L""; }
const wchar_t *core_exe_namew(void) { return L"test"; }
uint8_t *core_exe_base(void) { return NULL; }
int core_patch_code(int m, const char *w, void *d, size_t n, const void *e, const void *s) { (void)m; (void)w; (void)d; (void)n; (void)e; (void)s; return 0; }
int core_patch_ptr(int m, const char *w, void **slot, const void *e, const void *fn, void **old) { (void)m; (void)w; (void)slot; (void)e; (void)fn; (void)old; return 0; }
int core_ceasefire(int m, void *w, void *s, uint64_t *r) { (void)m; (void)w; (void)s; (void)r; return 0; }
void core_note_front(const void *u, const void *vt, const char *nm, uint32_t now) { (void)u; (void)vt; (void)nm; (void)now; }
void core_note_verdict(int m, const void *u, const void *t, int code, uint32_t now) { (void)m; (void)u; (void)t; (void)code; (void)now; }
int core_trace_unit(const void *u) { (void)u; return 0; }
void core_trace_line(int m, const void *u, const char *fmt, ...) { (void)m; (void)u; (void)fmt; }
float (*core_hull_point)(const uint8_t *, const uint8_t *, float *); int (*core_ent_has_tag)(const uint8_t *, const char *); int (*core_def_has_prop)(const uint8_t *, const char *);
void (*core_fauna_jump)(uint8_t *, uint8_t *, int); float (*core_hull_near)(const float *, const uint8_t *, const uint8_t *, float *); float (*core_wide_reach)(const uint8_t *); int (*core_melee_origin)(uint8_t *, float *);

/* --- fake world --- */
static uint8_t g_entBuf[4][0x1000], g_brainBuf[4][0x800], g_chassis[4][0x40], g_weaponry[4][0x100], g_squad[0x200], g_def[0x400], g_props[2 * TAG_SIZE];
static void *g_fakeMoveVt[64], *g_fakeListVt[64], *g_fakeCircleVt[8];
static uint32_t g_clock; static uint8_t g_fakeRdata[64];
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *ent(int i) { return g_entBuf[i]; }
static uint8_t *brain(int i) { return g_brainBuf[i]; }
static void reset_world(void)
{
    memset(g_entBuf, 0, sizeof g_entBuf); memset(g_brainBuf, 0, sizeof g_brainBuf); memset(g_chassis, 0, sizeof g_chassis); memset(g_weaponry, 0, sizeof g_weaponry);
    memset(g_squad, 0, sizeof g_squad); memset(g_hunt, 0, sizeof g_hunt); memset(g_pcd, 0, sizeof g_pcd); memset(g_pc, 0, sizeof g_pc);
    g_rdata.p = g_fakeRdata; g_rdata.n = sizeof g_fakeRdata;
    for (int i = 0; i < 4; i++) {
        *(void **)ent(i) = g_fakeRdata + 8;                                /* a vtable pointer into .rdata (ent_plausible) */
        ent(i)[ENT_FLAGS] = 2 | 8;                                       /* alive, vehicle class */
        *(uint8_t **)(brain(i) + 0x38) = ent(i);
        *(uint8_t **)(ent(i) + 0xDC8) = brain(i);
        *(uint8_t **)(ent(i) + 0xDE0) = g_chassis[i];
        *(uint8_t **)(ent(i) + 0xDD8) = g_weaponry[i];
        *(uint32_t *)(brain(i) + 0x398) = 1;                              /* player unit, free move, fire at will */
        *(uint32_t *)(brain(i) + 0x39C) = 0x1000;                         /* user-order mode, queue empty */
        *(int32_t *)(brain(i) + 0x88) = 0;
    }
}
static void make_squad(int leader, int m1, int m2)
{
    *(uint8_t **)(g_squad + 0xA8) = ent(leader);
    *(uint8_t **)(brain(leader) + 0x100) = g_squad; *(uint8_t **)(brain(m1) + 0x100) = g_squad; *(uint8_t **)(brain(m2) + 0x100) = g_squad;
}
static uint8_t fake_is_follower(void *b) { return squad_leader((uint8_t *)b) != NULL; }

int main(void)
{
    /* layout the finders would have given */
    o_vBrainEntity = 0x38; o_aiOrder = 0xF0; o_chassis = 0xDE0; o_weaponry = 0xDD8; o_brainSquad = 0x100; o_squadLeader = 0xA8; o_entBrain = 0xDC8;
    o_entDef = 0x548; o_defPropBeg = 0x330; o_defPropEnd = 0x338;
    g_vtCircle = (void **)g_fakeCircleVt; g_vtMoveTask = g_fakeMoveVt; g_folOrig = fake_is_follower; g_simTime = &g_clock; g_logChase = 1;
    g_pApproach = 1;                                                     /* the dll default is 0 (off); the approach gate is tested with it on */
    /* a def with props "fauna_main" */
    MsString *ps = (MsString *)(g_props + TAG_NAME); strcpy(ps->u.buf, "fauna_main"); ps->size = 10; ps->cap = 15;
    *(uint8_t **)(g_def + 0x330) = g_props; *(uint8_t **)(g_def + 0x338) = g_props + TAG_SIZE;
    struct { void **vt; } moveObj = { g_fakeMoveVt }, listObj = { g_fakeListVt };

    reset_world();
    /* 1. plain free-move player unit: ok */
    CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "free move -> ok, got %d", pc_gate(brain(0), ent(0)));
    /* 2. AI unit */
    *(uint32_t *)(brain(0) + 0x398) = 0; CHECK(pc_gate(brain(0), ent(0)) == PC_AI, "AI");
    /* 3. hold position / area mode */
    *(uint32_t *)(brain(0) + 0x398) = 1 | 0x1000; CHECK(pc_gate(brain(0), ent(0)) == PC_HOLD, "hold");
    *(uint32_t *)(brain(0) + 0x398) = 1 | 0x2000; CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "area mode -> ok");
    /* 4. direct control: chassis +0x18, weaponry +0x70 bit 1, entity +0xBAA */
    reset_world(); *(void **)(g_chassis[0] + 0x18) = g_squad; CHECK(pc_gate(brain(0), ent(0)) == PC_MANUAL, "manual (chassis)");
    reset_world(); *(uint32_t *)(g_weaponry[0] + 0x70) = 2; CHECK(pc_gate(brain(0), ent(0)) == PC_MANUAL, "manual (weaponry)");
    reset_world(); *(uint32_t *)(g_weaponry[0] + 0x70) = 1; CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "weaponry bit 0 is not manual");
    reset_world(); ent(0)[0xBAA] = 1; CHECK(pc_gate(brain(0), ent(0)) == PC_MANUAL, "manual (BAA)");
    /* 5. fire modes: 0 ok, 1 hold fire, 2 only with 39C bit 18, 3 refused */
    reset_world(); *(uint32_t *)(brain(0) + 0x398) = 1 | 0x400; CHECK(pc_gate(brain(0), ent(0)) == PC_HOLDFIRE, "fire mode 1");
    *(uint32_t *)(brain(0) + 0x398) = 1 | 0x800; CHECK(pc_gate(brain(0), ent(0)) == PC_HOLDFIRE, "fire mode 2 without bit 18");
    *(uint32_t *)(brain(0) + 0x39C) |= 1u << 18; CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "fire mode 2 with bit 18 -> ok");
    *(uint32_t *)(brain(0) + 0x398) = 1 | 0xC00; CHECK(pc_gate(brain(0), ent(0)) == PC_HOLDFIRE, "fire mode 3");
    /* 6. the player's own order */
    reset_world(); *(int32_t *)(brain(0) + 0x88) = 2; CHECK(pc_gate(brain(0), ent(0)) == PC_OWN_ORDER, "own order");
    /* 7. AI slot: an eMoveTask (approach) refuses; another order refuses for a non-member; a member's is replaced */
    reset_world(); *(uint32_t *)(brain(0) + 0x39C) = 0; *(void **)(brain(0) + 0xF0) = &moveObj; CHECK(pc_gate(brain(0), ent(0)) == PC_AI_ORDER, "approach running");
    *(void **)(brain(0) + 0xF0) = &listObj; CHECK(pc_gate(brain(0), ent(0)) == PC_AI_ORDER, "unknown order, no squad");
    make_squad(1, 0, 2); CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "member: the follow list is replaced");
    CHECK(pc_gate(brain(1), ent(1)) == PC_OK, "leader with an empty slot: ok");
    *(void **)(brain(1) + 0xF0) = &listObj; *(uint32_t *)(brain(1) + 0x39C) = 0; CHECK(pc_gate(brain(1), ent(1)) == PC_AI_ORDER, "leader: an unknown AI order is not replaced");
    g_folOrig = NULL; CHECK(pc_gate(brain(0), ent(0)) == PC_AI_ORDER, "no follow hook: 0.1.41-g5 rule (any AI order refuses)"); g_folOrig = fake_is_follower;
    /* 8. the leader runs a player order: members hold back, the leader itself is judged on its own queue */
    reset_world(); make_squad(1, 0, 2); *(int32_t *)(brain(1) + 0x88) = 1;
    CHECK(pc_gate(brain(0), ent(0)) == PC_LEADER_ORDER, "member, leader busy"); CHECK(pc_gate(brain(2), ent(2)) == PC_LEADER_ORDER, "member 2, leader busy");
    CHECK(pc_gate(brain(1), ent(1)) == PC_OWN_ORDER, "leader busy itself");
    *(int32_t *)(brain(1) + 0x88) = 0; CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "leader idle again");
    ent(1)[ENT_FLAGS] = 4 | 2; *(int32_t *)(brain(1) + 0x88) = 1; CHECK(pc_gate(brain(0), ent(0)) == PC_OK, "dead leader is not asked");
    /* 9. pc_eligible / pa_eligible */
    reset_world();
    CHECK(pc_eligible(brain(0), ent(0), 2, 0) == PC_OK, "prio 2 charges"); CHECK(pc_eligible(brain(0), ent(0), 0, 1) == PC_OK, "melee-only charges");
    CHECK(pc_eligible(brain(0), ent(0), 1, 0) == PC_NOT_MELEE, "ranged stance never charges"); CHECK(pc_eligible(brain(0), ent(0), 0, 0) == PC_NOT_MELEE, "prio 0 with a gun: no charge");
    g_pcMeleeOnly = 0; CHECK(pc_eligible(brain(0), ent(0), 0, 1) == PC_NOT_MELEE, "melee_only=0: prio 0 refused"); g_pcMeleeOnly = 1;
    *(uint8_t **)(ent(0) + 0x548) = g_def;
    CHECK(pa_eligible(brain(0), ent(0), 1, 0, 100.0f) == PC_OK, "ranged stance fauna approaches"); CHECK(pa_eligible(brain(0), ent(0), 0, 0, 100.0f) == PC_OK, "prio 0 with a gun approaches");
    CHECK(pa_eligible(brain(0), ent(0), 2, 0, 100.0f) == PC_NOT_RANGED, "melee priority: no ranged approach"); CHECK(pa_eligible(brain(0), ent(0), 0, 1, 100.0f) == PC_NOT_RANGED, "melee-only: no ranged approach");
    CHECK(pa_eligible(brain(0), ent(0), 1, 0, 0.0f) == PC_NOT_RANGED, "no ranged weapon");
    *(uint8_t **)(ent(0) + 0x548) = NULL; CHECK(pa_eligible(brain(0), ent(0), 1, 0, 100.0f) == PC_NOT_FAUNA, "not a fauna_main unit");
    g_pApProps[0] = 0; CHECK(pa_eligible(brain(0), ent(0), 1, 0, 100.0f) == PC_OK, "empty props list = every unit"); strcpy(g_pApProps, "tank, fauna_main");
    *(uint8_t **)(ent(0) + 0x548) = g_def; CHECK(pa_eligible(brain(0), ent(0), 1, 0, 100.0f) == PC_OK, "comma list with spaces"); strcpy(g_pApProps, "fauna_main");
    g_pApproach = 0; CHECK(pa_eligible(brain(0), ent(0), 1, 0, 100.0f) == PC_NOT_RANGED, "player_approach=0"); g_pApproach = 1;
    *(uint32_t *)(brain(0) + 0x398) = 1 | 0x1000; CHECK(pa_eligible(brain(0), ent(0), 1, 0, 100.0f) == PC_HOLD, "approach: hold position refuses too");
    /* 10. hunt table and fol_wrap */
    reset_world(); make_squad(1, 0, 2); g_clock = 10000;
    CHECK(fol_wrap(brain(0)) == 1, "member not hunting: the engine's answer (follower)"); CHECK(fol_wrap(brain(1)) == 0, "leader: not a follower");
    hunt_mark(ent(0), g_clock); CHECK(hunt_on(ent(0), g_clock), "marked"); CHECK(fol_wrap(brain(0)) == 0, "hunting member: not a follower");
    g_clock += HUNT_FRESH_MS; CHECK(fol_wrap(brain(0)) == 0, "still fresh at the limit"); g_clock += 1; CHECK(fol_wrap(brain(0)) == 1, "lapsed: follower again");
    hunt_mark(ent(0), g_clock); g_pNoFollow = 0; CHECK(fol_wrap(brain(0)) == 1, "player_hunt_no_follow=0: never touched"); g_pNoFollow = 1;
    hunt_drop(ent(0)); CHECK(fol_wrap(brain(0)) == 1, "dropped (a player order): follower");
    for (int i = 0; i < HUNT_UNITS + 10; i++) hunt_mark(ent(0) + 16 * (i + 1), g_clock);   /* table full: no crash, lapsed slots reused */
    hunt_mark(ent(2), g_clock); CHECK(hunt_on(ent(2), g_clock), "a full table still takes a unit (hash slot)");
    /* 11. the charge pacing: 1 s per unit, at once after pc_allow_now */
    reset_world(); g_clock = 50000;
    /* player_charge builds an order through ap_move -> g_moveCircleOrig (NULL here): it must return 0 without touching the brain, and keep its stamp */
    g_moveCircleOrig = NULL; t_chase = 1; t_mel = 100.0f;
    /* cannot call player_charge with a NULL ctor; test the stamp helpers only */
    g_pc[0].e = ent(0); g_pc[0].ms = g_clock; pc_allow_now(ent(0)); CHECK((uint32_t)(g_clock - g_pc[0].ms) >= 1000, "pc_allow_now opens the 1 s window");
    /* 12. mission reset clears the budgets */
    g_pcdLines = 5; g_pcdHold = 3; g_pcLogged = 7; g_pcEndLogged = 2; hunt_mark(ent(0), g_clock); pc_reset();
    CHECK(g_pcdLines == 0 && g_pcdHold == 0 && g_pcLogged == 0 && g_pcEndLogged == 0 && !hunt_on(ent(0), g_clock), "pc_reset");
    /* 13. pc_diag budgets: hold lines capped by player_charge_diag_hold, the others by player_charge_diag (one line per unit, reason, 3 s) */
    reset_world(); g_clock = 60000; g_pcDiagHold = 2; g_pcDiagMax = 3;
    for (int i = 0; i < 8; i++) { g_clock += 4000; pc_diag(brain(0), ent(0), PC_HOLD, 2, 1000.0f, 60.0f, "charge"); }
    CHECK(g_pcdHold == 2, "hold lines stop at the cap: %ld", (long)g_pcdHold);
    for (int i = 0; i < 8; i++) { g_clock += 4000; pc_diag(brain(0), ent(0), PC_OWN_ORDER, 2, 1000.0f, 60.0f, "charge"); }
    CHECK(g_pcdLines == 3, "other lines stop at their cap: %ld", (long)g_pcdLines);
    printf(fails ? "FAILED (%d)\n" : "ALL OK\n", fails);
    return fails != 0;
}
