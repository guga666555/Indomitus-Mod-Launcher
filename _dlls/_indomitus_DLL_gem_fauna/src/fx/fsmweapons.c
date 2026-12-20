/* GEM Fauna - foot fauna: weapons off the engine FSM (0.15.2)
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 *
 * Why. A fauna with a foot chassis runs the engine FSM of a soldier ({FSM "Animal"} = a copy of human_fsm). A soldier
 * holds ONE weapon; a carnifex has two or three, and every one of them drives that single state machine on its own:
 *   eAimer::AimingState     standing: requests "aim" and answers 3 (aimed) only while the current state carries the
 *                           weapon's can-aim tag - any other state (stand, stand_reload, the transit through stand after
 *                           a reload, ...) answers 5 and the aim is dropped for EVERY weapon of the unit
 *   eBulletShooter::FireNow every shot requests "fire" (owner label "fire") and then "recoil"
 *   eAmmo::Quant            every reload requests "reload" (priority 35, wins over everything) -> stand_reload, which
 *                           transits to "stand": no can-aim, no aim tag -> all weapons back to 5 -> re-aim (aim time)
 *   eChassisFoot::PerformRotate  a body turn over 30 degrees needs a state tagged "rotate" (stand, stand_aim, walk only):
 *                           while any weapon keeps the FSM in fire / recoil / reload the unit cannot turn
 * Two devourers and a claw reload and fire out of step, so the FSM is pulled through those states all the time, the
 * aim status of all weapons flickers 3 -> 5 -> 3, the aim IK is released (RestoreIKTime) and re-acquired, big turns
 * stall, and the brain re-targets (status 7 -> eRotate at another weapon's target): the "snapping" and "aim taken off
 * before each shot" of the Dec 16 2026 report. Track / wheel / human_carrier fauna have no engine FSM: eFsm::Request
 * returns 1 at once for them and AimingState answers 3 before any tag test - they are fine.
 *
 * What this does. For a fauna (fauna prop) whose FSM is active, the WEAPON side is given the no-FSM behaviour:
 *   - eAimer::AimingState (5-byte entry hook): the two non-FSM refusals are kept (the shooter's "burst in progress"
 *     test, the weaponry's disabled flag), then 3 - no "aim" request, no can-aim test, no moving-unit test (the fauna
 *     weapons all carry shoot_walking_manual anyway);
 *   - eFsm::Request (5-byte entry hook): a request whose caller name starts with eAimer:: / eBulletShooter:: /
 *     eThrowingShooter:: / eAmmo:: / eWeaponry:: is answered 1 (what an inactive FSM answers) and never reaches the
 *     state machine. Legs (move, rotate, switch-move, stop-*), idle, death, the mod's script requests and everything
 *     a human does are untouched; humans are never fauna.
 * The FSM of a foot fauna then only ever stands / walks / idles / dies, both of which carry "rotate", so the body can
 * always turn; reload / fire / recoil run on the weapon's own timers as on a tank. Same effect as writing the aim /
 * can-aim / fire / recoil tags on every stand and walk state of fauna_fsm, but for every fauna FSM and only for fauna.
 *
 * Finders (nothing hard-coded per exe): AimingState from its own name string ("eAimer::AimingState", the 4th argument
 * of its request) and its entry layout (weapon / entity / shooter / fsm / weaponry offsets read off the instructions);
 * eFsm::Request from its format string "eFsm::Request - %s" + the FSM "active" byte the AimingState layout gave.
 * The FSM -> owner entity offset is calibrated at run time on the first AimingState call of any unit (the one qword in
 * the FSM equal to the entity; a human calibrates it too), so no exe-specific value is needed for it either.
 * Caveats: a fauna weapon tagged "rocketlauncher" never fires on a foot chassis with this on (FireNow needs the FSM
 * in an aim-tagged state for that tag); a {states {prepare}} weapon never aims (status 8 is decided by a tag test in
 * eWeaponry::Quant) - neither is used by the mod's fauna.
 * ini: fauna_fsm_weapons=1, fauna_fsm_weapons_debug=0 (log the first filtered requests).
 */

static int g_wantFsmWeapons = 1, g_fsmWeaponsDebug, g_okFsmWeapons;
static uint8_t *g_fwAiming, *g_fwRequest;                              /* eAimer::AimingState, eFsm::Request */
static uint32_t o_fwWeapon, o_fwEntity, o_fwShooter, o_fwFsm, o_fwWeaponry, o_fwWryFlag, o_fwAimerReq, o_fwFsmActive;
static int g_fwShooterSlot = -1;
static volatile uint32_t g_fwOwnerOff;                                 /* fsm -> owner entity, calibrated at run time */
static volatile int g_fwOwnerBad;                                       /* calibration failed (0 or 2+ matches): feature idle */
static long g_fwFiltered, g_fwAimAnswered;

/* disp32 of 'mov r64,[base+disp32]' (REX.W 8B /r, mod=10) at p, with the given REX and modrm; 0 if not that */
static int fw_mov_d32(const uint8_t *p, uint8_t rex, uint8_t modrm, uint32_t *out)
{
    if (p[0] != rex || p[1] != 0x8B || p[2] != modrm) return 0;
    *out = *(const uint32_t *)(p + 3); return 1;
}

static int find_fsm_weapons(void)
{
    /* 1. eAimer::AimingState: the function that passes its own name to eFsm::Request (lea r9,[name]) */
    uint8_t *name = find_cstr("eAimer::AimingState");
    uint8_t *lea = name ? find_lea_to(name, 0) : NULL;
    uint32_t f = lea ? func_of(lea) : 0;
    if (!f) { logf_("fsm weapons: eAimer::AimingState not found"); return 0; }
    g_fwAiming = g_base + f;
    /* its entry, the same in game / editor / server 1.069:
         mov rcx,[rcx+10]  mov rax,[rcx+90]  mov rcx,[rcx+B8]  mov r14,[rax+DE0]  mov rbx,[rax+DB8]  mov rax,[rcx] ; call [rax+48]
         ... mov rcx,[rax+DD8] ; cmp byte [rcx+86],0 ... mov byte [rdi+B0],0 ; cmp byte [rdi+78],0 ; cmp byte [rbx+670],0 */
    const uint8_t *p = g_fwAiming, *end = g_fwAiming + 0xA0;
    for (; p < end && !(p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x49 && p[3] < 0x80); p++) ;
    if (p >= end) { logf_("fsm weapons: AimingState layout not recognised (weapon)"); return 0; }
    o_fwWeapon = p[3]; p += 4;
    uint32_t chassis;
    if (!fw_mov_d32(p, 0x48, 0x81, &o_fwEntity) || !fw_mov_d32(p + 7, 0x48, 0x89, &o_fwShooter) ||
        !fw_mov_d32(p + 14, 0x4C, 0xB0, &chassis) || !fw_mov_d32(p + 21, 0x48, 0x98, &o_fwFsm) ||
        memcmp(p + 28, "\x48\x8B\x01\xFF\x50", 5)) { logf_("fsm weapons: AimingState layout not recognised (entity / shooter / fsm)"); return 0; }
    g_fwShooterSlot = p[33] / 8;
    for (p += 34; p < end && !(p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x88 && p[7] == 0x80 && p[8] == 0xB9 && p[13] == 0); p++) ;
    if (p >= end) { logf_("fsm weapons: AimingState layout not recognised (weaponry)"); return 0; }
    o_fwWeaponry = *(const uint32_t *)(p + 3); o_fwWryFlag = *(const uint32_t *)(p + 9);
    for (p += 14; p < end && !(p[0] == 0xC6 && p[1] == 0x87 && p[6] == 0); p++) ;
    if (p >= end) { logf_("fsm weapons: AimingState layout not recognised (aimer request flag)"); return 0; }
    o_fwAimerReq = *(const uint32_t *)(p + 2);
    for (p += 7; p < end && !(p[0] == 0x80 && p[1] == 0xBB && p[6] == 0); p++) ;
    if (p >= end) { logf_("fsm weapons: AimingState layout not recognised (fsm active)"); return 0; }
    o_fwFsmActive = *(const uint32_t *)(p + 2);
    if (o_fwEntity < 0x40 || o_fwFsm < 0x400 || o_fwWeaponry < 0x400 || o_fwFsmActive < 0x100 || g_fwShooterSlot < 1) {
        logf_("fsm weapons: AimingState offsets out of range (entity +0x%X fsm +0x%X weaponry +0x%X active +0x%X slot %d)", o_fwEntity, o_fwFsm, o_fwWeaponry, o_fwFsmActive, g_fwShooterSlot);
        return 0;
    }
    /* 2. eFsm::Request: of the functions that build "eFsm::Request - %s", the one that tests the FSM's active byte
          (cmp byte [rcx+ACTIVE],0) in its first 0x30 bytes (the other is the exit-request helper) */
    uint8_t *fmt = find_cstr("eFsm::Request - %s"), *cand[8]; int n = 0;
    for (int k = 0; fmt && k < 8; k++) {
        uint8_t *l = find_lea_to(fmt, k);
        if (!l) break;
        uint32_t rf = func_of(l);
        if (!rf) continue;
        uint8_t *fn = g_base + rf, *hit = NULL;
        for (uint8_t *q = fn; q < fn + 0x30 && !hit; q++)
            if (q[0] == 0x80 && q[1] == 0xB9 && *(uint32_t *)(q + 2) == o_fwFsmActive && q[6] == 0) hit = q;
        if (!hit) continue;
        int seen = 0; for (int i = 0; i < n; i++) if (cand[i] == fn) seen = 1;
        if (!seen) cand[n++] = fn;
    }
    if (n != 1) { logf_("fsm weapons: eFsm::Request not found once (%d candidates)", n); return 0; }
    g_fwRequest = cand[0];
    logf_("fsm weapons: eAimer::AimingState exe+0x%llX (weapon +0x%X, entity +0x%X, shooter +0x%X slot %d, fsm +0x%X active +0x%X, weaponry +0x%X flag +0x%X, aimer flag +0x%X), eFsm::Request exe+0x%llX",
          EXE_OFF(g_fwAiming), o_fwWeapon, o_fwEntity, o_fwShooter, g_fwShooterSlot, o_fwFsm, o_fwFsmActive, o_fwWeaponry, o_fwWryFlag, o_fwAimerReq, EXE_OFF(g_fwRequest));
    return 1;
}

#ifndef FX_TEST
/* fsm -> owner entity: the one qword in the FSM object (after its state table pointers) equal to the entity. Done once,
   on the first AimingState call of any unit with an active FSM. 0 or several matches: the feature stays idle. */
static void fw_calibrate_owner(const uint8_t *fsm, const uint8_t *entity)
{
    if (g_fwOwnerOff || g_fwOwnerBad) return;
    uint32_t hit = 0; int hits = 0;
    for (uint32_t off = 0x400; off < 0xA00; off += 8)
        if (*(const uint8_t *const *)(fsm + off) == entity) { hit = off; hits++; }
    if (hits == 1) { g_fwOwnerOff = hit; logf_("fsm weapons: FSM owner entity = fsm+0x%X (calibrated on a%s unit)", hit, is_fauna(entity) ? " fauna" : " human"); }
    else { g_fwOwnerBad = 1; logf_("fsm weapons: FSM owner entity not found (%d matches) - weapon requests of fauna are NOT filtered", hits); }
}

typedef int (*AimingStateFn)(uint8_t *aimer, uint8_t doRequest);
typedef uint8_t (*FsmRequestFn)(uint8_t *fsm, int mode, void *tag, const char *who, int labelMode, const void *label);
typedef uint8_t (*BoolThisFn)(void *self);
static AimingStateFn g_origAimingState; static FsmRequestFn g_origFsmRequest;

/* does a request from this engine caller belong to the weapon side */
static int fw_weapon_caller(const char *who)
{
    static const char *const pre[] = { "eAimer::", "eBulletShooter::", "eThrowingShooter::", "eAmmo::", "eWeaponry::" };
    if (!who || !in_rdata(who)) return 0;                                /* the engine passes a static name; anything else is left alone */
    for (size_t i = 0; i < sizeof pre / sizeof *pre; i++) if (!strncmp(who, pre[i], strlen(pre[i]))) return 1;
    return 0;
}

static int fx_aiming_state(uint8_t *aimer, uint8_t doRequest)
{
    uint8_t *weapon = aimer ? *(uint8_t **)(aimer + o_fwWeapon) : NULL;
    uint8_t *ent = weapon ? *(uint8_t **)(weapon + o_fwEntity) : NULL;
    uint8_t *fsm = ent ? *(uint8_t **)(ent + o_fwFsm) : NULL;
    if (!fsm || !fsm[o_fwFsmActive]) return g_origAimingState(aimer, doRequest);          /* no FSM: the engine already answers 3 here */
    if (!g_fwOwnerOff && !g_fwOwnerBad) fw_calibrate_owner(fsm, ent);
    if (!g_fwOwnerOff || !is_fauna(ent)) return g_origAimingState(aimer, doRequest);   /* owner unknown: all or nothing - the engine's own path */
    /* the engine's own two refusals before the FSM is looked at */
    uint8_t *shooter = *(uint8_t **)(weapon + o_fwShooter);
    if (!shooter) return g_origAimingState(aimer, doRequest);
    if (!((BoolThisFn)(*(void ***)shooter)[g_fwShooterSlot])(shooter)) return 5;          /* burst in progress */
    uint8_t *weaponry = *(uint8_t **)(ent + o_fwWeaponry);
    if (weaponry && weaponry[o_fwWryFlag]) return 5;                                      /* weaponry disabled */
    if (doRequest) aimer[o_fwAimerReq] = 0;
    g_fwAimAnswered++;
    return 3;                                                                             /* as a unit without an FSM */
}

static uint8_t fx_fsm_request(uint8_t *fsm, int mode, void *tag, const char *who, int labelMode, const void *label)
{
    uint32_t off = g_fwOwnerOff;
    if (off && fsm && fsm[o_fwFsmActive] && fw_weapon_caller(who)) {
        uint8_t *ent = *(uint8_t **)(fsm + off);
        if (is_fauna(ent)) {
            if (g_fsmWeaponsDebug && g_fwFiltered < 60) {
                const char *tn = tag ? ms_cstr((const MsString *)((const uint8_t *)tag + TAG_NAME)) : "?";
                logf_("fsm weapons: %p %s request \"%s\" mode %d answered without the FSM", (void *)ent, who, tn, mode);
            }
            g_fwFiltered++;
            return 1;                                                                     /* what an inactive FSM answers, every mode */
        }
    }
    return g_origFsmRequest(fsm, mode, tag, who, labelMode, label);
}

/* eFsm::Request first: its filter is idle until AimingState has calibrated the owner offset, so a failed AimingState
   hook leaves a Request hook that changes nothing */
static int install_fsm_weapons(void)
{
    if (!install_jmp5(g_fwRequest, (void *)fx_fsm_request, (void **)&g_origFsmRequest, "fsm weapons (eFsm::Request)")) return 0;
    if (!install_jmp5(g_fwAiming, (void *)fx_aiming_state, (void **)&g_origAimingState, "fsm weapons (AimingState)")) {
        logf_("fsm weapons: eFsm::Request is hooked but AimingState is not - the hook stays idle, nothing changes");
        return 0;
    }
    return 1;
}
#endif
