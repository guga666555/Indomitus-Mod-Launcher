/* GEM Fauna - offline test of "foot fauna weapons off the FSM" (0.15.2, src/fx/fsmweapons.c)
 * A fake unit (entity, weapon, aimer, shooter, weaponry, FSM) is run through the two hooks the way the engine calls
 * them. Checks: the FSM -> owner offset is calibrated on the first AimingState call (one match; two matches = idle);
 * a fauna with an active FSM gets 3 from AimingState (5 when the shooter or the weaponry refuses) without the engine's
 * function; a human, a fauna without an active FSM, and everything before calibration go to the engine; eFsm::Request
 * answers 1 for a fauna's weapon callers only (eAimer / eBulletShooter / eThrowingShooter / eAmmo / eWeaponry) and
 * hands every other request, and every request of a human, to the engine unchanged.
 * Offsets as found in the three 1.069 exes (see the offline check): aimer->weapon +0x10, weapon->entity +0x90,
 * weapon->shooter +0xB8 (slot 9), entity->fsm +0xDB8 (active byte +0x670, owner +0x690), entity->weaponry +0xDD8
 * (disabled flag +0x86), aimer request flag +0xB0.
 * build + run: cc -I src -o out/fsm_weapons_test tests/fsm_weapons_test.c && out/fsm_weapons_test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ---- stubs for what fsmweapons.c uses from the rest of the dll ---- */
static char g_last[1024]; static int g_lines;
static void logf_(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_last, sizeof g_last, fmt, ap); va_end(ap); g_lines++; }
#define EXE_OFF(p) ((unsigned long long)(uintptr_t)(p))
#define TAG_NAME 0x40
typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_rdata; static uint8_t *g_base;
static int in_rdata(const void *a) { return (uint8_t *)a >= g_rdata.p && (uint8_t *)a < g_rdata.p + g_rdata.n; }
static uint32_t func_of(const void *a) { (void)a; return 0; }
static uint8_t *find_cstr(const char *s) { (void)s; return NULL; }
static uint8_t *find_lea_to(const void *w, int k) { (void)w; (void)k; return NULL; }
static int install_jmp5(uint8_t *f, void *hook, void **orig, const char *what) { (void)f; (void)hook; (void)orig; (void)what; return 1; }
static int is_fauna(const uint8_t *e) { return e && e[0x10] == 'F'; }       /* test marker byte */
#include "fx/fsmweapons.c"

/* ---- fake engine ---- */
static uint8_t g_ent[0xE00], g_human[0xE00], g_weapon[0x100], g_hweapon[0x100], g_aimer[0x100], g_haimer[0x100];
static uint8_t g_shooter[0x40], g_weaponry[0x100], g_fsm[0x1000], g_hfsm[0x1000], g_tag[0x60];
static void *g_vtShooter[16];
static int g_shooterOk = 1;
static uint8_t fake_shooter_slot9(void *self) { (void)self; return (uint8_t)g_shooterOk; }
static int g_origAimCalls, g_origReqCalls; static uint8_t *g_lastReqFsm; static const char *g_lastWho;
static int fake_aiming(uint8_t *aimer, uint8_t doRequest) { (void)aimer; (void)doRequest; g_origAimCalls++; return 77; }
static uint8_t fake_request(uint8_t *fsm, int mode, void *tag, const char *who, int lm, const void *label)
{ (void)mode; (void)tag; (void)lm; (void)label; g_origReqCalls++; g_lastReqFsm = fsm; g_lastWho = who; return 2; }
static char g_rd[256];                                            /* fake .rdata holding the caller names */
static const char *rd_name(const char *s) { char *d = g_rd; while (*d) d += strlen(d) + 1; strcpy(d, s); return d; }

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { g_fail++; printf("  FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void wire(uint8_t *ent, uint8_t *weapon, uint8_t *aimer, uint8_t *fsm, char mark)
{
    memset(ent, 0, 0xE00); memset(weapon, 0, 0x100); memset(aimer, 0, 0x100); memset(fsm, 0, 0x1000);
    ent[0x10] = mark;
    *(uint8_t **)(aimer + 0x10) = weapon; *(uint8_t **)(weapon + 0x90) = ent; *(uint8_t **)(weapon + 0xB8) = g_shooter;
    *(uint8_t **)(ent + 0xDB8) = fsm; *(uint8_t **)(ent + 0xDD8) = g_weaponry;
    fsm[0x670] = 1; *(uint8_t **)(fsm + 0x690) = ent;
}

int main(void)
{
    g_rdata.p = (uint8_t *)g_rd; g_rdata.n = sizeof g_rd;
    o_fwWeapon = 0x10; o_fwEntity = 0x90; o_fwShooter = 0xB8; g_fwShooterSlot = 9; o_fwFsm = 0xDB8; o_fwFsmActive = 0x670;
    o_fwWeaponry = 0xDD8; o_fwWryFlag = 0x86; o_fwAimerReq = 0xB0;
    g_vtShooter[9] = (void *)fake_shooter_slot9; *(void **)g_shooter = g_vtShooter;
    g_origAimingState = fake_aiming; g_origFsmRequest = fake_request;
    strcpy((char *)g_tag + TAG_NAME, "fire"); ((MsString *)(g_tag + TAG_NAME))->cap = 15;
    const char *whoFire = rd_name("eBulletShooter::FireNow"), *whoAim = rd_name("eAimer::AimingState"), *whoAmmo = rd_name("eAmmo::Quant"),
               *whoRot = rd_name("eChassisFoot::PerformRotate"), *whoIdle = rd_name("eFsmHandler::RequestIdle"), *whoScript = rd_name("eFsmRequest::Exec");
    static const char notRd[] = "eAimer::AimingState";                   /* same text, not in .rdata */
    wire(g_ent, g_weapon, g_aimer, g_fsm, 'F'); wire(g_human, g_hweapon, g_haimer, g_hfsm, 'H');

    printf("1. before calibration: a weapon request of the fauna goes to the engine\n");
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, whoFire, 0, NULL) == 2 && g_origReqCalls == 1, "not passed through");

    printf("2. first AimingState call (a human) calibrates the owner offset and goes to the engine\n");
    CHECK(fx_aiming_state(g_haimer, 1) == 77 && g_origAimCalls == 1, "human not passed to the engine");
    CHECK(g_fwOwnerOff == 0x690 && !g_fwOwnerBad, "owner offset %X bad %d", g_fwOwnerOff, g_fwOwnerBad);
    CHECK(strstr(g_last, "fsm+0x690") && strstr(g_last, "human"), "log: %s", g_last);

    printf("3. fauna with an active FSM: 3 without the engine, request flag cleared on doRequest\n");
    g_aimer[0xB0] = 1;
    CHECK(fx_aiming_state(g_aimer, 1) == 3 && g_origAimCalls == 1, "not 3 / engine called");
    CHECK(g_aimer[0xB0] == 0, "aimer request flag not cleared");
    g_aimer[0xB0] = 1;
    CHECK(fx_aiming_state(g_aimer, 0) == 3 && g_aimer[0xB0] == 1, "doRequest=0 must leave the flag");
    g_shooterOk = 0; CHECK(fx_aiming_state(g_aimer, 1) == 5, "shooter refusal must answer 5"); g_shooterOk = 1;
    g_weaponry[0x86] = 1; CHECK(fx_aiming_state(g_aimer, 1) == 5, "weaponry disabled must answer 5"); g_weaponry[0x86] = 0;
    CHECK(g_origAimCalls == 1, "engine called for a fauna with an active FSM");

    printf("4. fauna without an active FSM, and a human: the engine's own function\n");
    g_fsm[0x670] = 0; CHECK(fx_aiming_state(g_aimer, 1) == 77 && g_origAimCalls == 2, "inactive FSM not passed through"); g_fsm[0x670] = 1;
    CHECK(fx_aiming_state(g_haimer, 1) == 77 && g_origAimCalls == 3, "human not passed through");

    printf("5. eFsm::Request: weapon callers of the fauna answered 1, everything else to the engine\n");
    long before = g_fwFiltered; g_origReqCalls = 0;
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, whoFire, 0, NULL) == 1, "FireNow not filtered");
    CHECK(fx_fsm_request(g_fsm, 0, g_tag, whoAim, 2, NULL) == 1, "AimingState not filtered");
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, whoAmmo, 2, NULL) == 1, "eAmmo not filtered");
    CHECK(fx_fsm_request(g_fsm, 3, g_tag, rd_name("eWeaponry::WeaponPrepare"), 2, NULL) == 1, "WeaponPrepare not filtered");
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, rd_name("eThrowingShooter::Firing"), 2, NULL) == 1, "ThrowingShooter not filtered");
    CHECK(g_origReqCalls == 0 && g_fwFiltered == before + 5, "engine called for a filtered request (%d calls, %ld filtered)", g_origReqCalls, g_fwFiltered - before);
    CHECK(fx_fsm_request(g_fsm, 2, g_tag, whoRot, 2, NULL) == 2 && g_lastWho == whoRot, "PerformRotate must reach the engine");
    CHECK(fx_fsm_request(g_fsm, 0, g_tag, whoIdle, 2, NULL) == 2, "RequestIdle must reach the engine");
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, whoScript, 2, NULL) == 2, "a script request must reach the engine");
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, notRd, 0, NULL) == 2, "a caller name outside .rdata must reach the engine");
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, NULL, 0, NULL) == 2, "a NULL caller name must reach the engine");
    CHECK(fx_fsm_request(g_hfsm, 1, g_tag, whoFire, 0, NULL) == 2 && g_lastReqFsm == g_hfsm, "a human's FireNow must reach the engine");
    g_fsm[0x670] = 0; CHECK(fx_fsm_request(g_fsm, 1, g_tag, whoFire, 0, NULL) == 2, "inactive FSM must reach the engine"); g_fsm[0x670] = 1;
    CHECK(g_origReqCalls == 7, "engine calls %d, expected 7", g_origReqCalls);
    g_fsmWeaponsDebug = 1; fx_fsm_request(g_fsm, 1, g_tag, whoFire, 0, NULL);
    CHECK(strstr(g_last, "eBulletShooter::FireNow") && strstr(g_last, "\"fire\""), "debug line: %s", g_last); g_fsmWeaponsDebug = 0;

    printf("6. calibration with two matches: idle (fauna goes to the engine, nothing filtered)\n");
    g_fwOwnerOff = 0; g_fwOwnerBad = 0;
    *(uint8_t **)(g_fsm + 0x6A0) = g_ent;                                /* a second qword equal to the entity */
    int oa = g_origAimCalls;
    CHECK(fx_aiming_state(g_aimer, 1) == 77 && g_origAimCalls == oa + 1, "must pass through when the owner is unknown");
    CHECK(g_fwOwnerBad && !g_fwOwnerOff && strstr(g_last, "2 matches"), "bad calibration not recorded: %s", g_last);
    int orq = g_origReqCalls;
    CHECK(fx_fsm_request(g_fsm, 1, g_tag, whoFire, 0, NULL) == 2 && g_origReqCalls == orq + 1, "must pass through when the owner is unknown");
    CHECK(fx_aiming_state(g_aimer, 1) == 77 && g_fwOwnerBad, "a failed calibration must not be retried");

    printf(g_fail ? "FAILED (%d)\n" : "OK\n", g_fail);
    return g_fail != 0;
}
