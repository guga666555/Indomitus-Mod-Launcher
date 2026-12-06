/*
 * GEM Guidance 1.1  -  Call to Arms: Gates of Hell (GEM engine)  -  module of gem_weaponscript.dll (Indomitus Launcher payload)
 * Fire-and-forget lock-on for guided missiles + range-dependent drift. Split out of the all-in-one GEM Converge 0.5.1.
 *
 * Per-weapon opt-ins, stuff tags:
 *   "lock_on" on the WEAPON, vanilla "atgm" on its AMMO: the entity under the sight when the shot leaves (or the
 *            ground point if nothing is there) is locked. The engine already steers any "atgm" round toward the
 *            gunner's LIVE aim point (Bullet::Quant, 10 deg/s, the CtA TOW code); every tick this dll hands that
 *            code the locked point instead, so the gunner (or the AI, which retargets right after firing) may look
 *            away. If the engine guidance cannot run (owner dead, weapon dropped) the dll turns the velocity itself
 *            at ini LockTurn deg/s.
 *   "drift_<N>" on the weapon: rounds veer off with a constant sideways pull, N = degrees off at 100 units (the miss
 *            grows with distance). Unguided rounds: the launch origin slides sideways every tick (the engine's
 *            closed-form gravity stays intact). Locked rounds: the lock point walks sideways instead.
 *   1.1.3, on a lock_on weapon:
 *   "turn_<N>" (1 .. ini TurnMax deg/s): the dll steers the locked round itself at N deg/s instead of the engine's
 *            hardcoded 10 deg/s, and keeps chasing after the round has passed the target (the engine would turn it
 *            down toward the ground there). The engine's own turn is made a no-op: the aimer target it reads is set
 *            straight ahead of the round's new velocity for the duration of the call.
 *   "lock_lead": the round steers at the predicted intercept point (target velocity from its position change per
 *            tick, intercept time from the closing geometry, capped at ini LeadMaxMs). Without turn_<N> such a round
 *            is steered by the dll at LockTurn deg/s.
 *   Rounds of weapons with neither tag run exactly the 1.1.2 code.
 *   1.1.6, on a lock_on weapon:
 *   "lock_air" (ini AirLockTag): the weapon is for aircraft only. A round whose lock is a ground point or an entity
 *            carrying none of the ini AirTags script tags blows up in flight ini AirFuseMs after launch (the engine's
 *            own detonate-at-position call, made inside Bullet::Quant).
 *
 * Hooks (chainable, see common\gem_common.h): SpawnBullet (shared with GEM Converge / GEM Overcharge) computes the
 * lock for the bullet about to be created, Bullet::Launch binds it to that bullet, Bullet::Quant (per bullet tick)
 * swaps the locked point into the aimer's target for the duration of the engine's guidance and does the drift.
 */
#define GEM_NAME    "GEM Guidance"
#define GEM_VERSION "1.1.8"
#define GEM_SECT    L"guidance"
#include "../common/gem_common.h"

typedef void    (*BulletLaunchFn)(void *bullet, float *pos, float *vel, float gravity);
typedef char    (*BulletQuantFn)(void *bullet);
typedef void   *(*GetHeldItemFn)(void *humanPart);

static BulletLaunchFn   g_bulletLaunch;     /* Bullet::Launch(bullet, pos, vel, gravityScale) */
static BulletQuantFn    g_bulletQuant;      /* Bullet::Quant(bullet) -> keep alive */
static GetHeldItemFn    g_getHeldItem;      /* human part -> held weapon item (the aimer's owner) */
static uint8_t *g_quantMs;                  /* ms per quant (int) */

/* Bullet layout (eBullet.cpp, 1.067 game/editor/server identical): */
#define BUL_AMMO     0xA0    /* ammo stuff (its tag vector carries "atgm") */
#define BUL_TICKS    0xA8    /* int16 ticks since launch (closed-form flight time) */
#define BUL_FLAGS    0xAA    /* uint16: 0x400 = finished */
#define BUL_OWNER    0xB0    /* owner entity */
#define BUL_ORIGIN   0xC8    /* float3 launch origin */
#define BUL_VEL      0xD4    /* float3 velocity, units per tick */
#define BUL_POS      0xE0    /* float3 current position */
#define BUL_SPEED    0xEC    /* |velocity| */
#define BUL_WEAPON   0x128   /* weapon stuff */

/* ---- finders ------------------------------------------------------------------------- */
/* Bullet::Launch owns the "Invalid bullet velocity - %g" assert */
static int find_bullet_launch(void)
{
    uint8_t *s = find_cstr("Invalid bullet velocity - %g");
    if (!s) { logf_("Bullet::Launch: assert string not found"); return 0; }
    uint8_t *lea = find_lea_to(g_text.p, g_text.n, s, 0x15, 0);
    if (!lea) { logf_("Bullet::Launch: string xref not found"); return 0; }
    uint8_t *f = func_start_of(lea, 0x400);          /* unwind table: a sibling's entry patch does not matter */
    if (!f) { logf_("Bullet::Launch: function start not found"); return 0; }
    g_bulletLaunch = (BulletLaunchFn)f;
    logf_("Bullet::Launch = exe+0x%llX", (unsigned long long)(f - g_base));
    return 1;
}

/* Bullet::Quant = the function that tests the ammo for the global "atgm" Tag and also calls Bullet::Launch
   (the other user of that Tag is the hit handler). Inside it: mov rcx,[owner+disp32] ; call GetHeldItem. */
static int find_quant(void)
{
    g_bulletQuant = NULL; g_getHeldItem = NULL; g_quantMs = NULL;
    uint8_t *str = find_cstr("atgm");
    if (!str) { logf_("Quant: 'atgm' not found"); return 0; }
    uint8_t *init = find_lea_to(g_text.p, g_text.n, str, 0x15, 0);
    if (!init) { logf_("Quant: 'atgm' static init not found"); return 0; }
    uint8_t *tag = NULL;
    for (uint8_t *q = init + 7; q < init + 0x20; q++)
        if (q[0] == 0x48 && q[1] == 0x8D && q[2] == 0x0D) { tag = q + 7 + *(int32_t *)(q + 3); break; }
    if (!tag) { logf_("Quant: global atgm tag not found"); return 0; }
    for (int k = 0; k < 8 && !g_bulletQuant; k++) {
        uint8_t *use = find_lea_to(g_text.p, g_text.n, tag, 0x15, k);
        if (!use) break;
        uint8_t *f = func_start_of(use, 0x1000);
        if (!f) continue;
        for (int c = 0; c < 64; c++) {
            uint8_t *t = call_target(f, 0x400, c);
            if (!t) break;
            if (t == (uint8_t *)g_bulletLaunch) { g_bulletQuant = (BulletQuantFn)f; break; }
        }
    }
    if (!g_bulletQuant) { logf_("Quant: function not found"); return 0; }
    uint8_t *f = (uint8_t *)g_bulletQuant;
    /* ms per quant: first  mov r14d,[rip+g]  (44 8B 35) */
    for (uint8_t *p = f; p < f + 0x400; p++)
        if (p[0] == 0x44 && p[1] == 0x8B && p[2] == 0x35) { g_quantMs = p + 7 + *(int32_t *)(p + 3); break; }
    /* owner -> human part: GetAimPoint reads the same field (mov rax,[r8+disp32], 49 8B 80) */
    uint8_t *ap = (uint8_t *)g_getAimPoint;
    for (uint8_t *p = ap; p < ap + 0x60; p++)
        if (p[0] == 0x49 && p[1] == 0x8B && p[2] == 0x80) { g_ownerItemOff = *(uint32_t *)(p + 3); break; }
    if (!g_ownerItemOff) { logf_("Quant: human part offset not found in GetAimPoint"); return 0; }
    /* in Quant:  mov rcx,[rcx+part] ; call GetHeldItem   (48 8B 89 disp32 E8) */
    for (uint8_t *p = f; p < f + 0x1000 && !g_getHeldItem; p++)
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x89 && *(uint32_t *)(p + 3) == g_ownerItemOff && p[7] == 0xE8)
            g_getHeldItem = (GetHeldItemFn)(p + 12 + *(int32_t *)(p + 8));
    if (!g_getHeldItem || !in_text((void *)g_getHeldItem)) { logf_("Quant: GetHeldItem not found"); return 0; }
    logf_("Bullet::Quant = exe+0x%llX, GetHeldItem = exe+0x%llX, owner->human part +0x%X, quant ms %s",
          (unsigned long long)(f - g_base), (unsigned long long)((uint8_t *)g_getHeldItem - g_base), g_ownerItemOff, g_quantMs ? "found" : "NOT found");
    return 1;
}

/* ---- config --------------------------------------------------------------------------- */
static char g_lockTag[64] = "lock_on";
static size_t g_lockTagLen;
static double g_lockTurn = 10.0;      /* deg/s, fallback steering when the engine's own guidance can't run */
static int g_lockLog = 10;
static int g_allowNet = 0;
static int g_driftMax = 45;
static int g_turnMax = 720;           /* 1.1.3: largest N accepted in turn_<N> (deg/s) */
static int g_leadMaxMs = 3000;        /* 1.1.3: lock_lead looks at most this far ahead (ms) */
static int g_seekerCone = 90;         /* 1.1.3: a turn_<N> / lock_lead round whose target is more than this many deg
                                         off its nose loses the lock for good and flies straight on (0 = never) */

/* 1.1.6: air-only weapons */
static char g_airLockTag[64] = "lock_air";
static size_t g_airLockTagLen;
#define AIR_MAXTAGS 8
static char g_airTags[AIR_MAXTAGS][48];
static int g_airTagCount;
static int g_airFuseMs = 250;

static int stuff_has_tag_n(const uint8_t *stuff, const char *tag, size_t tl);

static int has_lock_tag(const uint8_t *stuff)
{
    const uint8_t *b = *(const uint8_t *const *)(stuff + g_stuffTagsBeg), *e = *(const uint8_t *const *)(stuff + g_stuffTagsEnd);
    if (!b || e < b || (size_t)(e - b) > TAG_SIZE * 256) return 0;
    for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
        size_t len; const char *s = tag_str(t, &len);
        if (len == g_lockTagLen && !_strnicmp(s, g_lockTag, len)) return 1;     /* engine lowercases tags; ini value may not be */
    }
    return 0;
}

/* ---- lock-on ------------------------------------------------------------------------- */
/* A lock = the entity (or ground point) under the sight when the shot left. Every tick we hand the
   engine's own "atgm" guidance that point instead of the live aim point, so the gunner may look away. */
typedef struct {
    void *bullet;        /* key */
    float origin[3];     /* bullet+ORIGIN at lock time: a reused bullet slot has a different one */
    void *ent;           /* locked entity, NULL = fixed point */
    const void *entVt;   /* its vtable at lock time (cheap liveness check) */
    float off[3];        /* hit point relative to the entity position */
    float point[3];      /* last target point */
    int fallback;        /* steered by us, not by the engine */
    int ticks;           /* quant calls seen (log) */
    int driftN;          /* weapon drift_<N> (0 = none), resolved on the first tick */
    float dperp[3];      /* drift direction (unit, perpendicular to the launch velocity) */
    double dtan;         /* drift slope: target offset = dtan * distance flown */
    /* 1.1.3 (all zero for a round of a weapon without turn_<N> / lock_lead) */
    int turnN;           /* weapon turn_<N> deg/s (0 = none), resolved on the first tick */
    int lead;            /* weapon lock_lead */
    int atgm;            /* ammo carries "atgm" (the engine's guided branch runs for it when the aimer exists) */
    int lost;            /* target left the seeker cone: no more steering */
    int havePrev;        /* prevT holds last tick's target point */
    float prevT[3];      /* target point one tick ago (target velocity) */
    int useVol;          /* 1.1.5: off / point are relative to the centre of the entity's volumes, not its origin */
    int fuse;            /* 1.1.6: lock_air weapon and the lock is not an aircraft: blow up at AirFuseMs */
    int ageMs;           /* 1.1.6: quant ms since launch (counted for fuse rounds only) */
    float start[3];      /* launch origin (drift distance; origin itself is rebased by dll steering) */
} Lock;
#define MAX_LOCKS 64
static Lock g_locks[MAX_LOCKS];
static int g_pendingLock;            /* set by SpawnBullet for the Bullet::Launch calls inside it */
static Lock g_pending;

static Lock *lock_find(void *bullet)
{
    for (int i = 0; i < MAX_LOCKS; i++) if (g_locks[i].bullet == bullet) return &g_locks[i];
    return NULL;
}
/* 1.1.2: how many lock slots are in use, so Bullet::Quant can leave at once when there is none */
static int g_lockCount;
static void lock_drop(Lock *l) { if (l->bullet) { l->bullet = NULL; g_lockCount--; } }

/* 1.1.4: the weapon's target record. The shooter's range gate reads it:
     mov rcx,[rcx+8] ; cmp dword [rcx+MODE],1 ; jne ; movsd xmm0,[rcx+PT] ; mov eax,[rcx+PT+8] ; jmp ; add rcx,TGT ; call pos
   and pos() is  cmp dword [rcx+8],1 ; jne +9 ; mov rax,[rcx+18h] ; add rax,74h ; ret  (entity target -> entity position).
   Same bytes and offsets (0x208 / 0xC8) in the 1.069 game, editor and server exes. Not found = the 1.1.3 behaviour. */
#define TGT_OFF_MAX 600.0            /* an aim point farther than this from the ordered entity is not a point on it */
static uint32_t g_tgtOff, g_tgtModeOff;
static int find_weapon_target(void)
{
    static const uint8_t head[] = { 0x48, 0x8B, 0x49, 0x08, 0x83, 0xB9 };
    static const uint8_t posfn[] = { 0x83, 0x79, 0x08, 0x01, 0x75, 0x09, 0x48, 0x8B, 0x41, 0x18, 0x48, 0x83, 0xC0, 0x74, 0xC3 };
    g_tgtOff = g_tgtModeOff = 0;
    uint8_t *p = g_text.p; size_t left = g_text.n;
    int hits = 0; uint32_t tgt = 0, mode = 0;
    while (left > 64) {
        uint8_t *m = find_bytes(p, left - 48, head, sizeof head);
        if (!m) break;
        /* +6 mode disp32, +10 01, +11 75 xx, +13 F2 0F 10 81 disp32, +21 8B 81 disp32, +27 EB xx, +29 48 81 C1 imm32, +36 E8 rel32 */
        if (m[10] == 0x01 && m[11] == 0x75 && m[13] == 0xF2 && m[14] == 0x0F && m[15] == 0x10 && m[16] == 0x81 && m[21] == 0x8B && m[22] == 0x81 &&
            m[27] == 0xEB && m[29] == 0x48 && m[30] == 0x81 && m[31] == 0xC1 && m[36] == 0xE8) {
            uint8_t *fn = m + 41 + *(int32_t *)(m + 37);
            if (in_text(fn) && in_text(fn + sizeof posfn) && !memcmp(fn, posfn, sizeof posfn)) {
                uint32_t md = *(uint32_t *)(m + 6), tg = *(uint32_t *)(m + 32);
                if (md >= 0x40 && md < 0x1000 && tg >= 0x40 && tg < 0x1000) {
                    if (hits && (md != mode || tg != tgt)) { hits = -1; break; }
                    mode = md; tgt = tg; hits++;
                }
            }
        }
        left -= (size_t)(m + 1 - p); p = m + 1;
    }
    if (hits <= 0) { logf_("weapon target record not found (%s): a lock needs a hit under the sight line, as before 1.1.4", hits ? "ambiguous" : "no match"); return 0; }
    g_tgtOff = tgt; g_tgtModeOff = mode;
    logf_("weapon target record +0x%X (type +8, entity +0x18), target mode +0x%X", g_tgtOff, g_tgtModeOff);
    return 1;
}

/* 1.1.5: the entity's hit volumes. An aircraft whose airframe is an animated bone (Valkyrie call-ins) keeps its entity
   position at the call-in spot while the body flies, so a lock follows the centre of the entity's volumes, not its origin.
   Engine (target position getter, all three 1.069 exes): entity+LIST = volume set, +0x10 / +0x18 = begin / end of a
   vector of volume*; refresh(vol) brings vol+POS (world position, float3) up to date with its bone (vol+0x48, version
   word bone+0x1EC):   add rcx,LIST ; call lookup ; mov rdi,rax ; test rax,rax ; je ; mov rcx,rax ; call refresh ; lea rax,[rdi+POS]
   Not found = the lock follows the entity position, as before. */
typedef void (*VolRefreshFn)(void *vol);
static VolRefreshFn g_volRefresh;
static uint32_t g_volListOff, g_volPosOff;
#define VOL_MAX 96
static int find_volumes(void)
{
    static const uint8_t head[] = { 0x48, 0x81, 0xC1 };
    static const uint8_t mid[] = { 0x48, 0x8B, 0xF8, 0x48, 0x85, 0xC0, 0x74 };
    static const uint8_t rf[] = { 0x48, 0x8B, 0x41, 0x48, 0x0F, 0xB7, 0x80, 0xEC, 0x01, 0x00, 0x00, 0x66, 0x39, 0x41, 0x08 };
    g_volRefresh = NULL; g_volListOff = g_volPosOff = 0;
    uint8_t *p = g_text.p; size_t left = g_text.n;
    int hits = 0; uint32_t list = 0, pos = 0; uint8_t *fn = NULL;
    while (left > 64) {
        uint8_t *m = find_bytes(p, left - 48, head, sizeof head);
        if (!m) break;
        if (m[7] == 0xE8 && !memcmp(m + 12, mid, sizeof mid) && m[20] == 0x48 && m[21] == 0x8B && m[22] == 0xC8 && m[23] == 0xE8 &&
            m[28] == 0x48 && m[29] == 0x8D && m[30] == 0x47) {
            uint8_t *look = m + 12 + *(int32_t *)(m + 8), *r = m + 28 + *(int32_t *)(m + 24);
            uint32_t li = *(uint32_t *)(m + 3), po = m[31];
            int vec = 0;
            if (in_text(look) && in_text(look + 0x30))
                for (uint8_t *q = look; q < look + 0x28; q++) if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x59 && q[3] == 0x10) vec = 1;
            if (vec && in_text(r) && in_text(r + sizeof rf) && !memcmp(r, rf, sizeof rf) && li >= 0x100 && li < 0x2000 && po >= 0x40 && po < 0x80) {
                if (hits && (li != list || po != pos || r != fn)) { hits = -1; break; }
                list = li; pos = po; fn = r; hits++;
            }
        }
        left -= (size_t)(m + 1 - p); p = m + 1;
    }
    if (hits <= 0) { logf_("entity volumes not found (%s): a lock follows the entity position, as before 1.1.5", hits ? "ambiguous" : "no match"); return 0; }
    g_volListOff = list; g_volPosOff = pos; g_volRefresh = (VolRefreshFn)fn;
    logf_("entity volumes +0x%X (vector +0x10), volume refresh = exe+0x%llX, world position +0x%X", g_volListOff, (unsigned long long)(fn - g_base), g_volPosOff);
    return 1;
}

/* centre of the entity's volume positions (each brought up to date first); 0 = none usable. Only called inside the
   engine's own shot (SpawnBullet) or bullet tick (Bullet::Quant), after the entity's vtable check; every pointer is
   read guarded before the engine's refresh is handed the volume. */
static int ent_vol_centre(const void *ent, float *out)
{
    if (!g_volRefresh || !ent) return 0;
    uint8_t *b = NULL, *e = NULL;
    if (!rd_mem((const uint8_t *)ent + g_volListOff + 0x10, &b, 8) || !rd_mem((const uint8_t *)ent + g_volListOff + 0x18, &e, 8)) return 0;
    if (!b || e <= b || ((size_t)(e - b) & 7) || (size_t)(e - b) > 8 * 1024) return 0;
    size_t n = (size_t)(e - b) / 8; if (n > VOL_MAX) n = VOL_MAX;
    double s[3] = { 0, 0, 0 }; int cnt = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t *vol = NULL, *bone = NULL; uint16_t ver; float vp[3];
        if (!rd_mem(b + i * 8, &vol, 8) || !vol || !rd_mem(vol + 0x48, &bone, 8) || !bone || !rd_mem(bone + 0x1EC, &ver, 2) ||
            !rd_mem(vol + g_volPosOff, vp, 12)) continue;
#ifndef GEM_TEST
        g_volRefresh(vol);
#endif
        memcpy(vp, vol + g_volPosOff, 12);
        if (!(fabs(vp[0]) < 1e7 && fabs(vp[1]) < 1e7 && fabs(vp[2]) < 1e7)) continue;
        s[0] += vp[0]; s[1] += vp[1]; s[2] += vp[2]; cnt++;
    }
    if (!cnt) return 0;
    for (int i = 0; i < 3; i++) out[i] = (float)(s[i] / cnt);
    return 1;
}

/* ---- 1.1.6: air-only weapons ---------------------------------------------------------- */
/* entity script tags (same finder as GEM NoProne / GEM Overcharge): action table { "tags", ctor } -> eval: add rdx,imm32 */
static uint32_t g_entTagsOff;
#define TC_SELF_A   0x308   /* TagContainer: owner back-pointers (== container itself) */
#define TC_SELF_B   0x310
#define TC_VEC_BEG  0x318
#define TC_VEC_END  0x320
static int find_entity_tags_off(void)
{
    uint8_t *ctor = NULL; int hits = 0;
    g_entTagsOff = 0;
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
        if (!in_rdata(str) || !in_text(fn)) continue;
        if (memcmp(str, "tags", 5) || str[-1] != 0) continue;
        ctor = fn; hits++;
    }
    if (hits != 1) { logf_("entity tags: action table entry %s", hits ? "ambiguous" : "not found"); return 0; }
    uint8_t *vt = NULL;
    for (uint8_t *p = ctor; p < ctor + 0x80; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x05) { vt = p + 7 + *(int32_t *)(p + 3); break; }
    if (!vt || !in_rdata(vt)) { logf_("entity tags: vtable not found"); return 0; }
    uint8_t *ev = *(uint8_t **)(vt + 8);
    if (!in_text(ev)) { logf_("entity tags: eval not in .text"); return 0; }
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { g_entTagsOff = *(uint32_t *)(q + 3); break; }
    if (g_entTagsOff < 0x100 || g_entTagsOff > 0x400) { logf_("entity tags: container offset not found"); g_entTagsOff = 0; return 0; }
    return 1;
}

/* the entity carries one of the AirTags; guarded reads only (called inside SpawnBullet, the engine's own shot) */
static int ent_is_air(const void *ent)
{
    if (!ent || !g_entTagsOff) return 0;
    const uint8_t *c = (const uint8_t *)ent + g_entTagsOff, *a = NULL, *b = NULL, *vb = NULL, *ve = NULL;
    if (!rd_mem(c + TC_SELF_A, &a, 8) || !rd_mem(c + TC_SELF_B, &b, 8) || a != c || b != c) return 0;
    if (!rd_mem(c + TC_VEC_BEG, &vb, 8) || !rd_mem(c + TC_VEC_END, &ve, 8) || !vb || ve < vb || (size_t)(ve - vb) > TAG_SIZE * 256) return 0;
    char s[48];
    for (const uint8_t *t = vb; t < ve; t += TAG_SIZE) {
        if (!rd_msstr(t + TAG_STR, s, sizeof s)) continue;
        for (int i = 0; i < g_airTagCount; i++) if (!_stricmp(s, g_airTags[i])) return 1;
    }
    return 0;
}

/* The engine's "end this round, optionally exploding at a point": Bullet::Quant calls it when a round leaves the
   map or passes its max distance:
     mov r9b,1 ; lea r8,[rip+zero3] ; xor edx,edx ; mov rcx,rdi ; call F ; xor al,al        (no explosion, finish)
   F(bullet, char explode, const float3 *pos, char finish): network event when the round is synced, owner notify,
   explode -> detonate event at pos, finish -> the bullet's end routine; Quant then returns 0. Same code in the
   1.069 game (exe+0x84B380, site exe+0x84A22E), editor (exe+0x6C68B0) and server (exe+0x65DC20). */
typedef void (*BulletEndFn)(void *bullet, char explode, const float *pos, char finish);
static BulletEndFn g_bulletEnd;
static int find_bullet_end(void)
{
    g_bulletEnd = NULL;
    uint8_t *q = (uint8_t *)g_bulletQuant, *hit = NULL; int hits = 0;
    if (!q) return 0;
    for (uint8_t *p = q + 0x40; p < q + 0x2400 && in_text(p + 24); p++)
        if (p[0] == 0x41 && p[1] == 0xB1 && p[2] == 0x01 && p[3] == 0x4C && p[4] == 0x8D && p[5] == 0x05 &&
            p[10] == 0x33 && p[11] == 0xD2 && p[12] == 0x48 && p[13] == 0x8B && (p[14] & 0xF8) == 0xC8 && p[15] == 0xE8 &&
            p[20] == 0x32 && p[21] == 0xC0) { hit = p; hits++; }
    if (hits != 1) { logf_("bullet end routine not found (%s): lock_air rounds do not blow up", hits ? "ambiguous" : "no match"); return 0; }
    uint8_t *f = hit + 20 + *(int32_t *)(hit + 16);
    static const uint8_t head[] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89, 0x7C, 0x24, 0x18, 0x55, 0x41, 0x56, 0x41, 0x57 };
    if (!in_text(f) || memcmp(f, head, sizeof head)) { logf_("bullet end routine: unexpected code at the call target: lock_air rounds do not blow up"); return 0; }
    g_bulletEnd = (BulletEndFn)f;
    logf_("bullet end routine @ exe+0x%llX", (unsigned long long)(f - g_base));
    return 1;
}

/* 1.1.7: the engine's "explode here and end": sync event with the position, blast on everything in reach (the ammo's
   blast list), terrain event with the blast power, then the end routine. The hit processing calls it right before the
   end routine with explode = 0, finish = 0:
     mov rcx,r15 ; call X ; xor r9d,r9d ; lea r8,[rip+zero3] ; xor edx,edx ; mov rcx,r15 ; call F
   Game exe+0x848580 (site exe+0x84AE25), editor exe+0x6C3AA0, server exe+0x65AE40 (1.069). The end routine alone
   (1.1.6) only removed the round: its explode flag raises a terrain event with blast power 0. */
typedef void (*BulletExplodeFn)(void *bullet);
static BulletExplodeFn g_bulletExplode;
static int find_bullet_explode(void)
{
    g_bulletExplode = NULL;
    if (!g_bulletEnd) return 0;
    uint8_t *hit = NULL; int hits = 0;
    for (uint8_t *p = g_text.p; p + 28 <= g_text.p + g_text.n; p++)
        if (p[3] == 0xE8 && p[8] == 0x45 && p[9] == 0x33 && p[10] == 0xC9 && p[11] == 0x4C && p[12] == 0x8D && p[13] == 0x05 &&
            p[18] == 0x33 && p[19] == 0xD2 && p[23] == 0xE8 && (p[0] == 0x48 || p[0] == 0x49) && p[1] == 0x8B && (p[2] & 0xF8) == 0xC8 &&
            p[20] == p[0] && p[21] == 0x8B && p[22] == p[2] && p + 28 + *(int32_t *)(p + 24) == (uint8_t *)g_bulletEnd) { hit = p; hits++; }
    if (hits != 1) { logf_("bullet explode routine not found (%s)", hits ? "ambiguous" : "no match"); return 0; }
    uint8_t *f = hit + 8 + *(int32_t *)(hit + 4);
    static const uint8_t fin[] = { 0xB2, 0x01, 0x48, 0x8B, 0xCF, 0xE8 };     /* mov dl,1 ; mov rcx,rdi ; call end */
    int ok = 0;
    if (in_text(f) && in_text(f + 0x600))
        for (uint8_t *q = f; q < f + 0x600 && !ok; q++) ok = !memcmp(q, fin, sizeof fin);
    if (!ok) { logf_("bullet explode routine: unexpected code at the call target"); return 0; }
    g_bulletExplode = (BulletExplodeFn)f;
    logf_("bullet explode routine @ exe+0x%llX", (unsigned long long)(f - g_base));
    return 1;
}

/* 1.1.8: script event on the firing unit when a lock_air weapon fires at a lock that is not an aircraft (the mod shows
   a Damage_Report). The engine's "throw_off_end" site, as GEM BoardFilter / GEM RepairFilter use it:
     lea rdx,"throw_off_end"; lea rcx,tag; call TagCtor; ... mov rdx,rXX; lea rcx,[rsp+x]; call CtxCtor;
     lea rdx,tag; mov rcx,rax; call Fire; lea rcx,[rsp+x]; call CtxDtor */
typedef void *(*EvTagCtorFn)(void *tag, const char *name);
typedef void *(*EvCtxCtorFn)(void *buf, const void *ent);
typedef void  (*EvFireFn)(void *ctx, const void *tag);
typedef void  (*EvCtxDtorFn)(void *buf);
static EvTagCtorFn f_evTagCtor; static EvCtxCtorFn f_evCtxCtor; static EvFireFn f_evFire; static EvCtxDtorFn f_evCtxDtor;
static char g_airEvent[64] = "lock_air_refused";
static uint8_t *ev_d32(uint8_t *p) { return p + 4 + *(int32_t *)p; }
static uint8_t *ev_skip_nop(uint8_t *p) { while (*p == 0x90) p++; return p; }
static int find_event(void)
{
    static const char name[] = "\0throw_off_end";
    uint8_t *str = NULL;
    f_evFire = NULL;
    for (uint8_t *p = g_rdata.p; p + sizeof name <= g_rdata.p + g_rdata.n; p++)
        if (!memcmp(p, name, sizeof name)) { str = p + 1; break; }
    if (!str) { logf_("script event: throw_off_end string not found"); return 0; }
    for (uint8_t *p = g_text.p; p + 0x80 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || ev_d32(p + 3) != str) continue;
        uint8_t *q = ev_skip_nop(p + 7);
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x0D) continue;
        uint8_t *tag = ev_d32(q + 3); q = ev_skip_nop(q + 7);
        if (q[0] != 0xE8) continue;
        uint8_t *tagctor = ev_d32(q + 1); q += 5;
        for (uint8_t *r = q; r < q + 0x40; r++) {
            uint8_t *x = r;
            if (x[0] != 0x48 || x[1] != 0x8B || (x[2] & 0xF8) != 0xD0) continue;
            x = ev_skip_nop(x + 3);
            if (x[0] != 0x48 || x[1] != 0x8D || x[2] != 0x4C || x[3] != 0x24) continue;
            x = ev_skip_nop(x + 5);
            if (x[0] != 0xE8) continue;
            uint8_t *ctx = ev_d32(x + 1); x = ev_skip_nop(x + 5);
            if (x[0] != 0x48 || x[1] != 0x8D || x[2] != 0x15 || ev_d32(x + 3) != tag) continue;
            x = ev_skip_nop(x + 7);
            if (x[0] != 0x48 || x[1] != 0x8B || x[2] != 0xC8) continue;
            x = ev_skip_nop(x + 3);
            if (x[0] != 0xE8) continue;
            uint8_t *fire = ev_d32(x + 1); x = ev_skip_nop(x + 5);
            if (x[0] != 0x48 || x[1] != 0x8D || x[2] != 0x4C || x[3] != 0x24) continue;
            x = ev_skip_nop(x + 5);
            if (x[0] != 0xE8) continue;
            uint8_t *dtor = ev_d32(x + 1);
            if (!in_text(tagctor) || !in_text(ctx) || !in_text(fire) || !in_text(dtor)) continue;
            f_evTagCtor = (EvTagCtorFn)tagctor; f_evCtxCtor = (EvCtxCtorFn)ctx; f_evFire = (EvFireFn)fire; f_evCtxDtor = (EvCtxDtorFn)dtor;
            return 1;
        }
    }
    logf_("script event: fire sequence not found");
    return 0;
}
static __attribute__((aligned(16))) uint8_t g_evTag[0x80];   /* engine Tag is 0x60 bytes */
static int g_evTagReady;
static const void *g_pendingOwner;      /* the firing unit of the pending lock (event target) */
/* called inside SpawnBullet (the engine's own shot, simulation thread), after the bullet exists */
static void fire_air_event(const void *owner)
{
#ifndef GEM_TEST
    if (!f_evFire || !g_airEvent[0] || !owner) return;
    if (!g_evTagReady) { f_evTagCtor(g_evTag, g_airEvent); g_evTagReady = 1; }   /* lazy: engine statics not ready at inject */
    __attribute__((aligned(16))) uint8_t buf[0x400];                              /* engine context is >= 0x18C bytes */
    void *ctx = f_evCtxCtor(buf, owner);
    f_evFire(ctx, g_evTag);
    f_evCtxDtor(buf);
#else
    (void)owner;
#endif
}

static void lock_target(const uint8_t *weapon, const double *aim)
{
    memset(&g_pending, 0, sizeof g_pending);
    g_pending.point[0] = (float)aim[0]; g_pending.point[1] = (float)aim[1]; g_pending.point[2] = (float)aim[2];
    const uint8_t *owner = *(const uint8_t *const *)(weapon + g_ownerOff);
    g_pendingOwner = owner;
    uint8_t *beg = NULL, *end = NULL;
    rd_mem(g_hitVec, &beg, 8); rd_mem(g_hitVec + 8, &end, 8);
    char name[96] = "";
    /* hit record (0x48 bytes, engine readers: cmp [rec],1 / cmp [rec],4 / movss [rec+4] / entity flags via
       [[rec+0x18]+0x30]): +0 int type (1 = terrain: material looked up at the point; 4 = entity volume),
       +4 float distance, +8 float3 point, +0x18 entity* */
    if (beg && end > beg) {
        float hp[3]; void *cand = NULL; int type = 0;
        if (rd_mem(beg, &type, 4) && type != 1 && rd_mem(beg + 8, hp, 12) && rd_mem(beg + 0x18, &cand, 8) && cand && cand != owner &&
            fabs(hp[0] - aim[0]) < 1.0 && fabs(hp[1] - aim[1]) < 1.0 && fabs(hp[2] - aim[2]) < 1.0 &&
            rtti_name(cand, name, sizeof name)) {
            float ep[3];
            if (rd_mem((uint8_t *)cand + ENT_POS, ep, 12)) {
                g_pending.ent = cand;
                rd_mem(cand, &g_pending.entVt, 8);
                for (int i = 0; i < 3; i++) g_pending.off[i] = g_pending.point[i] - ep[i];
            }
        }
    }
    /* 1.1.4: nothing under the sight line (the launcher lags a moving aircraft, so its foresight ray passes beside it)
       -> lock the entity the weapon was ordered to attack. Weapon target record weapon+g_tgtOff: +8 int type
       (1 = entity), +0x18 entity*; weapon+g_tgtModeOff == 1 = direct control (the cursor point, no entity). Read here,
       inside the engine's own shot (SpawnBullet), with guarded reads only. */
    int ordered = 0;
    if (!g_pending.ent && g_tgtOff) {
        int mode = 1, type = 0; void *cand = NULL; float ep[3];
        if (rd_mem(weapon + g_tgtModeOff, &mode, 4) && mode != 1 && rd_mem(weapon + g_tgtOff + 8, &type, 4) && type == 1 &&
            rd_mem(weapon + g_tgtOff + 0x18, &cand, 8) && cand && cand != owner && rtti_name(cand, name, sizeof name) &&
            rd_mem((uint8_t *)cand + ENT_POS, ep, 12) && fabs(ep[0]) < 1e7 && fabs(ep[1]) < 1e7 && fabs(ep[2]) < 1e7) {
            double d2 = 0;
            for (int i = 0; i < 3; i++) { g_pending.off[i] = g_pending.point[i] - ep[i]; d2 += (double)g_pending.off[i] * g_pending.off[i]; }
            if (d2 > TGT_OFF_MAX * TGT_OFF_MAX) for (int i = 0; i < 3; i++) { g_pending.off[i] = 0; g_pending.point[i] = ep[i]; }
            g_pending.ent = cand;
            rd_mem(cand, &g_pending.entVt, 8);
            ordered = 1;
        }
    }
    /* 1.1.5: follow the centre of the entity's volumes (see find_volumes) */
    float vc[3];
    if (g_pending.ent && ent_vol_centre(g_pending.ent, vc)) {
        double d2 = 0;
        for (int i = 0; i < 3; i++) { g_pending.off[i] = (float)aim[i] - vc[i]; d2 += (double)g_pending.off[i] * g_pending.off[i]; }
        if (d2 > TGT_OFF_MAX * TGT_OFF_MAX) for (int i = 0; i < 3; i++) g_pending.off[i] = 0;
        for (int i = 0; i < 3; i++) g_pending.point[i] = vc[i] + g_pending.off[i];
        g_pending.useVol = 1;
    }
    /* 1.1.6: an air-only weapon locked on something that is not an aircraft */
    const uint8_t *wstuff116 = NULL;
    if (g_bulletExplode && g_airLockTagLen && rd_mem(weapon + g_stuffOff, &wstuff116, 8) && wstuff116 &&
        stuff_has_tag_n(wstuff116, g_airLockTag, g_airLockTagLen) && !ent_is_air(g_pending.ent)) g_pending.fuse = 1;
    g_pendingLock = 1;
    if (g_lockLog > 0) {
        g_lockLog--;
        if (g_pending.fuse) logf_("lock_air: the lock below is not an aircraft, the round blows up %d ms after launch", g_airFuseMs);
        int type = -1; if (beg && end > beg) rd_mem(beg, &type, 4);
        logf_("lock: %s%s%s at %.1f %.1f %.1f (%d hit records, first type %d)", g_pending.ent ? name : "ground point", ordered ? " (order target)" : "",
              g_pending.useVol ? " (volume centre)" : "",
              g_pending.point[0], g_pending.point[1], g_pending.point[2], (beg && end > beg) ? (int)((end - beg) / 0x48) : 0, type);
    }
}

/* aim point with the direct-control flag forced on, so the raycast runs for AI shots as well */
static void aim_point_raycast(const uint8_t *weapon, void *aimer, double *aim)
{
    const uint8_t *owner = *(const uint8_t *const *)(weapon + g_ownerOff);
    uint8_t *part = NULL; uint32_t flags = 0, *fp = NULL;
    if (owner && rd_mem(owner + g_ownerItemOff, &part, 8) && part && rd_mem(part + g_itemFlagOff, &flags, 4)) fp = (uint32_t *)(part + g_itemFlagOff);
    if (fp && !(flags & 2)) *fp = flags | 2;
    g_getAimPoint(aimer, aim);
    if (fp && !(flags & 2)) *fp = flags;
}

/* SpawnBullet: for a lock_on weapon compute the lock, keep it pending while the engine creates the bullet(s)
   (GEM Converge multi-shot may spawn several inside an outer hook: each gets the lock) */
static SpawnBulletFn g_spawnBulletOrig;
static int g_on;                     /* all three hooks installed; until then every hook is a pass-through */
static char hook_spawn_bullet(void *shooter, int syncIdx, float *zero, float *dir)
{
    const uint8_t *weapon = *(const uint8_t *const *)((const uint8_t *)shooter + g_weaponOff);
    const uint8_t *stuff = weapon ? *(const uint8_t *const *)(weapon + g_stuffOff) : NULL;
    void *aimer = weapon ? *(void **)(weapon + g_aimerOff) : NULL;
    if (!g_on || !stuff || !aimer || !has_lock_tag(stuff) || (!g_allowNet && g_isNetGame && g_isNetGame()))
        return g_spawnBulletOrig(shooter, syncIdx, zero, dir);
    double aim[3];
    aim_point_raycast(weapon, aimer, aim);
    lock_target(weapon, aim);
    char r = g_spawnBulletOrig(shooter, syncIdx, zero, dir);
    g_pendingLock = 0;
    if (g_pending.fuse) fire_air_event(g_pendingOwner);     /* 1.1.8 */
    g_pendingOwner = NULL;
    return r;
}

/* Bullet::Launch: the bullet SpawnBullet just created comes through here -> bind the pending lock to it.
   1.1.2: every bullet, however it was created, also comes through here: the drift question is asked now (dreg_launch) */
static void dreg_launch(void *bullet);
static BulletLaunchFn g_bulletLaunchOrig;
static void hook_bullet_launch(void *bullet, float *pos, float *vel, float gravity)
{
    g_bulletLaunchOrig(bullet, pos, vel, gravity);
    if (!g_on) return;
    dreg_launch(bullet);
    if (!g_pendingLock) return;
    Lock *l = lock_find(bullet);
    int fresh = 0;
    if (!l) { for (int i = 0; i < MAX_LOCKS; i++) if (!g_locks[i].bullet) { l = &g_locks[i]; fresh = 1; break; } }
    if (!l) return;
    *l = g_pending;
    l->bullet = bullet;
    g_lockCount += fresh;
    memcpy(l->origin, (uint8_t *)bullet + BUL_ORIGIN, 12);
}

static int lock_target_pos(Lock *l, float *out)
{
    if (l->ent) {
        const void *vt = NULL; float ep[3];
        if (rd_mem(l->ent, &vt, 8) && vt == l->entVt && rd_mem((uint8_t *)l->ent + ENT_POS, ep, 12) &&
            fabs(ep[0]) < 1e7 && fabs(ep[1]) < 1e7 && fabs(ep[2]) < 1e7) {
            if (l->useVol && !ent_vol_centre(l->ent, ep)) { memcpy(out, l->point, 12); return 1; }   /* no volumes this tick: last point */
            for (int i = 0; i < 3; i++) l->point[i] = ep[i] + l->off[i];
        } else l->ent = NULL;          /* gone: keep flying to its last position */
    }
    memcpy(out, l->point, 12);
    return 1;
}

/* ---- drift ---------------------------------------------------------------------------- */
/* weapon tag drift_<N>: the round veers off its line with a constant sideways pull, so the miss grows with
   distance (N = degrees off at 100 units, twice that at 200...). Each round draws its own strength (0..N)
   and direction from the launch geometry, so lockstep machines agree. Implemented by sliding the launch
   origin sideways every tick: the engine's closed-form flight (origin + v*t - gravity) keeps its gravity. */
/* 1.1.2: a cached answer is trusted for DRIFT_CACHE_MS only. The cache is keyed by the weapon's eStuff address, and
   every eStuff is recreated on a map load: an old address can come back as a different weapon (gem_overcharge.c keeps
   names beside its pointers for the same reason). Before, an entry lived until 32 newer weapon types pushed it out, so
   after a map change a drift_<N> launcher could fly straight, or a plain gun drift, on this machine only (heap
   addresses differ per machine: in a network game that is a desync). This module has no "new mission" signal and only
   runs while bullets fly, so entries simply expire: a map load takes far longer than the window, and reading one
   weapon's tags again twice a second costs about a microsecond. The answer itself only depends on the weapon's tags,
   so when it is read does not change the simulation. */
#define DRIFT_CACHE_MS 500
#ifdef GEM_TEST
static uint32_t g_driftTestTick;        /* the test's clock */
#define drift_now() g_driftTestTick
#else
#define drift_now() ((uint32_t)GetTickCount())
#endif
/* 1.1.3: the same read also answers turn_<N> and lock_lead (one tag pass per weapon stuff and window) */
typedef struct { const void *stuff; int n; uint32_t at; int turn; int lead; } DriftTagCache;
static DriftTagCache g_driftCache[32];

static const DriftTagCache *stuff_tag_info(const uint8_t *stuff)
{
    uint32_t now = drift_now();
    int at = -1;
    for (int i = 0; i < 32; i++) if (g_driftCache[i].stuff == stuff) {
        if ((uint32_t)(now - g_driftCache[i].at) < DRIFT_CACHE_MS) return &g_driftCache[i];
        at = i; break;                                  /* expired: read the tags again, into the same slot */
    }
    int n = 0, turn = 0, lead = 0;
    const uint8_t *b = NULL, *e = NULL;
    if (rd_mem(stuff + g_stuffTagsBeg, &b, 8) && rd_mem(stuff + g_stuffTagsEnd, &e, 8) && b && e > b && (size_t)(e - b) <= TAG_SIZE * 256)
        for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
            size_t len; const char *s = tag_str(t, &len);
            if (len > 6 && len < 64 && !_strnicmp(s, "drift_", 6)) { int v = atoi(s + 6); if (v >= 1 && v <= g_driftMax) n = v; }
            else if (len > 5 && len < 64 && !_strnicmp(s, "turn_", 5)) { int v = atoi(s + 5); if (v >= 1) turn = v > g_turnMax ? g_turnMax : v; }
            else if (len == 9 && !_strnicmp(s, "lock_lead", 9)) lead = 1;
        }
    static int slot;
    if (at < 0) { at = slot; slot = (slot + 1) % 32; }
    g_driftCache[at] = (DriftTagCache){ stuff, n, now, turn, lead };
    return &g_driftCache[at];
}

static int stuff_drift(const uint8_t *stuff) { return stuff_tag_info(stuff)->n; }

static int stuff_has_tag(const uint8_t *stuff, const char *tag);
static int stuff_has_tag_n(const uint8_t *stuff, const char *tag, size_t tl) { (void)tl; return stuff_has_tag(stuff, tag); }
/* 1.1.3: ammo stuff carries the vanilla "atgm" tag (read once per locked round) */
static int stuff_has_tag(const uint8_t *stuff, const char *tag)
{
    size_t tl = strlen(tag);
    const uint8_t *b = NULL, *e = NULL;
    if (!stuff || !rd_mem(stuff + g_stuffTagsBeg, &b, 8) || !rd_mem(stuff + g_stuffTagsEnd, &e, 8) || !b || e <= b || (size_t)(e - b) > TAG_SIZE * 256) return 0;
    for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
        size_t len; const char *s = tag_str(t, &len);
        if (len == tl && !_strnicmp(s, tag, len)) return 1;
    }
    return 0;
}

/* per-round drift draw from the launch geometry: unit direction perpendicular to v, strength tan(0..N deg) */
static int drift_params(const float *origin, const float *v, int n, float *perp, double *tanv)
{
    double vd[3] = { v[0], v[1], v[2] }, speed = vnorm(vd);
    if (speed < 1e-9) return 0;
    uint64_t h = mix64(bits_d(origin[0]) ^ mix64(bits_d(origin[1]) + bits_d(origin[2])) ^ mix64(bits_d(v[0]) ^ bits_d(v[2])));
    double u1 = (double)(h >> 11) * (1.0 / 9007199254740992.0), u2 = (double)(mix64(h) >> 11) * (1.0 / 9007199254740992.0);
    double up[3] = { 0, 0, 1 }; if (fabs(vd[2]) > 0.9) { up[0] = 1; up[2] = 0; }
    double e1[3] = { vd[1]*up[2] - vd[2]*up[1], vd[2]*up[0] - vd[0]*up[2], vd[0]*up[1] - vd[1]*up[0] }; vnorm(e1);
    double e2[3] = { vd[1]*e1[2] - vd[2]*e1[1], vd[2]*e1[0] - vd[0]*e1[2], vd[0]*e1[1] - vd[1]*e1[0] };
    double phi = 6.283185307 * u2;
    for (int i = 0; i < 3; i++) perp[i] = (float)(cos(phi) * e1[i] + sin(phi) * e2[i]);
    *tanv = tan(n * u1 * 0.01745329);
    return 1;
}

typedef struct { void *bullet; float origin[3]; float perp[3]; double kk; double dPrev; int16_t lastT; } Drift;
#define MAX_DRIFT 128
static Drift g_drift[MAX_DRIFT];

static void drift_tick(uint8_t *b, int n)
{
    float *origin = (float *)(b + BUL_ORIGIN), *v = (float *)(b + BUL_VEL);
    int16_t t = *(int16_t *)(b + BUL_TICKS);
    Drift *d = NULL, *freeSlot = NULL;
    for (int i = 0; i < MAX_DRIFT; i++) { if (g_drift[i].bullet == b) { d = &g_drift[i]; break; } if (!freeSlot && !g_drift[i].bullet) freeSlot = &g_drift[i]; }
    if (d && (memcmp(d->origin, origin, 12) || t < d->lastT)) d->bullet = NULL, d = NULL;   /* slot reused / relaunched */
    if (!d) {
        if (!freeSlot) return;
        d = freeSlot; memset(d, 0, sizeof *d); d->bullet = b;
        double vd[3] = { v[0], v[1], v[2] }, speed = vnorm(vd), tanv;
        if (!drift_params(origin, v, n, d->perp, &tanv)) { d->bullet = NULL; return; }
        d->kk = tanv / 100.0 * speed * speed;    /* D(t) = kk * t^2 (t in ticks, speed units/tick) */
        d->dPrev = d->kk * (double)t * t;
        d->lastT = t;
    }
    int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
    if (ms <= 0 || ms > 1000) ms = 50;
    double tn = (double)t + ms, dn = d->kk * tn * tn, step = dn - d->dPrev;
    for (int i = 0; i < 3; i++) origin[i] += (float)(d->perp[i] * step);
    memcpy(d->origin, origin, 12);
    d->dPrev = dn; d->lastT = (int16_t)(t + ms);
}

/* ---- 1.1.2: which bullets in flight belong to a drift_<N> weapon ---------------------- */
/* Before, Bullet::Quant asked this of every bullet on every tick: a system call to read the bullet's weapon, then the
   cache above (Alex's Nov 11 2026 audit: about 0.4 us per bullet per tick, for the two launchers that carry
   drift_<N>). Now it is asked once, when the bullet is launched, and the answer is kept for the few rounds that do
   drift; with no such round and no locked round in flight Bullet::Quant goes straight to the engine.
   It is asked in the Bullet::Launch hook, not in SpawnBullet, because the exe builds bullets in three places:
   SpawnBullet, the second branch of eWeaponBulletShootingCommand (the network path of SyncedProjectiles weapons, which
   the HKM launchers are; it copies a bullet instead of calling SpawnBullet) and the HEAT jet of
   Damage::eEffectDescCumulative. All three write the weapon into bullet+0x128 and then call Bullet::Launch (1.067
   game exe: written at exe+0x81AB83 / 0xABEE8 / 0xA741E5, called at exe+0x81ADD2 / 0xABF51 / 0xA742B0). A re-launch of
   the same bullet (guided rounds, every tick) asks again and gets the same answer.
   A registration ends with the bullet's last tick. One whose bullet went without a last tick (its scene was freed
   mid-flight) is told by its age in Bullet::Quant calls, not in time, so a paused game cannot age a live round: every
   live bullet is ticked once per quant, so one not seen for DREG_STALE calls is gone. Until it is swept (at the next
   launch) it costs only the fast exit, and a new bullet at its address is asked afresh at its own launch. */
typedef struct { void *bullet; int n; uint32_t seq; } DriftReg;
#define DREG_STALE 0x10000
static DriftReg g_dreg[MAX_DRIFT];
static int g_dregCount;
static uint32_t g_quantSeq;                 /* Bullet::Quant calls seen while a registration existed */

static void drift_forget(const void *bullet) { for (int i = 0; i < MAX_DRIFT; i++) if (g_drift[i].bullet == bullet) g_drift[i].bullet = NULL; }
static DriftReg *dreg_find(const void *bullet) { for (int i = 0; i < MAX_DRIFT; i++) if (g_dreg[i].bullet == bullet) return &g_dreg[i]; return NULL; }
static void dreg_release(DriftReg *r) { drift_forget(r->bullet); r->bullet = NULL; g_dregCount--; }

static void dreg_launch(void *bullet)
{
    const uint8_t *wstuff = *(const uint8_t *const *)((const uint8_t *)bullet + BUL_WEAPON);
    int n = wstuff ? stuff_drift(wstuff) : 0;
    if (n <= 0 && !g_dregCount) return;                 /* the usual case: not a drift weapon, and none in flight */
    DriftReg *mine = NULL, *spare = NULL;
    for (int i = 0; i < MAX_DRIFT; i++) {
        DriftReg *r = &g_dreg[i];
        if (r->bullet == bullet) { mine = r; continue; }
        if (r->bullet && (uint32_t)(g_quantSeq - r->seq) > DREG_STALE) dreg_release(r);
        if (!r->bullet && !spare) spare = r;
    }
    if (n > 0) {
        if (!mine) { if (!spare) return; mine = spare; mine->bullet = bullet; g_dregCount++; }
        mine->n = n; mine->seq = g_quantSeq;
    } else if (mine) dreg_release(mine);                /* this address held a drift round that went without a last tick */
}

/* Bullet::Quant: for a locked bullet the engine's atgm branch reads aimer+target; swap our point in for the
   duration of the call. Without an aimer (owner dead, item dropped) steer the velocity ourselves. */
static BulletQuantFn g_bulletQuantOrig;

/* ---- 1.1.3: dll steering for turn_<N> / lock_lead rounds ------------------------------------ */
#define GD_DEG 0.017453292519943295
static double gd_dot(const double *a, const double *b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }

/* One steering step, plain double math on its arguments only (no engine reads, no clock, no per-machine state, so
   lockstep machines agree and the offline test runs this very function).
   p = round position, v = velocity (units per ms), t = target point, tv = target velocity (units per ms), ms = quant
   length, turnDeg = max turn rate (deg/s), lead / leadMaxMs = aim at the intercept point (looked ahead at most
   leadMaxMs), coneDeg = seeker cone (0 = none), ofs = offset added to the aim point after the lead (drift).
   Out: vout = new velocity (same speed), aimOut = the point steered at.
   Returns 0 = steered (or on course), 1 = aim point outside the seeker cone (vout = v), 2 = nothing to do. */
static int gd_steer(const double p[3], const double v[3], const double t[3], const double tv[3], int ms, double turnDeg,
                    int lead, int leadMaxMs, int coneDeg, const double ofs[3], double vout[3], double aimOut[3])
{
    double s = sqrt(gd_dot(v, v));
    for (int i = 0; i < 3; i++) { vout[i] = v[i]; aimOut[i] = t[i] + ofs[i]; }
    if (s < 1e-9 || ms <= 0) return 2;
    if (lead) {
        double r[3] = { t[0] - p[0], t[1] - p[1], t[2] - p[2] };
        double a = gd_dot(tv, tv) - s * s, bq = 2.0 * gd_dot(r, tv), c = gd_dot(r, r), tt = -1.0;
        if (fabs(a) < 1e-12) { if (bq < 0) tt = -c / bq; }
        else {
            double disc = bq * bq - 4.0 * a * c;
            if (disc >= 0) {
                double sq = sqrt(disc), t1 = (-bq - sq) / (2.0 * a), t2 = (-bq + sq) / (2.0 * a);
                if (t1 > 0 && (t2 <= 0 || t1 < t2)) tt = t1; else if (t2 > 0) tt = t2;
            }
        }
        if (tt < 0) tt = sqrt(c) / s;                     /* no intercept (faster target running away): lead by the flight time */
        if (tt > leadMaxMs) tt = leadMaxMs;
        for (int i = 0; i < 3; i++) aimOut[i] = t[i] + tv[i] * tt + ofs[i];
    }
    double vh[3] = { v[0] / s, v[1] / s, v[2] / s };
    double w[3] = { aimOut[0] - p[0], aimOut[1] - p[1], aimOut[2] - p[2] };
    double d = sqrt(gd_dot(w, w));
    if (d < 1.0) return 2;
    for (int i = 0; i < 3; i++) w[i] /= d;
    double cs = gd_dot(vh, w);
    if (cs > 1) cs = 1;
    if (cs < -1) cs = -1;
    double ang = acos(cs);
    if (coneDeg > 0 && ang > coneDeg * GD_DEG) return 1;
    double step = turnDeg * GD_DEG * ms / 1000.0;
    double nd[3];
    if (ang <= step) { for (int i = 0; i < 3; i++) nd[i] = w[i]; }
    else {
        /* turn by step inside the plane of v and the aim direction (exact angle, unlike a blend of the two) */
        double pp[3] = { w[0] - vh[0] * cs, w[1] - vh[1] * cs, w[2] - vh[2] * cs };
        double pn = sqrt(gd_dot(pp, pp));
        if (pn < 1e-9) {                                   /* aim point straight behind: any side will do, pick one fixed by v */
            double up[3] = { 0, 0, 1 }; if (fabs(vh[2]) > 0.9) { up[0] = 1; up[2] = 0; }
            pp[0] = vh[1]*up[2] - vh[2]*up[1]; pp[1] = vh[2]*up[0] - vh[0]*up[2]; pp[2] = vh[0]*up[1] - vh[1]*up[0];
            pn = sqrt(gd_dot(pp, pp));
        }
        double cst = cos(step), snt = sin(step);
        for (int i = 0; i < 3; i++) nd[i] = vh[i] * cst + pp[i] / pn * snt;
    }
    double nn = sqrt(gd_dot(nd, nd));
    if (nn < 1e-9) return 2;
    for (int i = 0; i < 3; i++) vout[i] = nd[i] / nn * s;
    return 0;
}

/* Quant of a locked turn_<N> / lock_lead round: the dll turns the velocity, then hands the round to the engine so
   that it only moves it. Engine facts (1.068 game exe Bullet::Quant, exe+0x849009 on): an "atgm" round whose owner
   has a held item turns its velocity toward [aimer+0x60] by at most 10 deg/s x quant ms and steps from its current
   position (pos + v x ms); when the round is farther from the owner than that point is ("flew past") it turns toward
   (0,0,-1) instead. Every other round flies the closed form origin + v x ticks. So:
   - aimer and "atgm": the aimer target is set 100000 units straight ahead along the new velocity for the duration
     of the call: the engine's turn is ~0 and its "flew past" test can never fire;
   - otherwise: origin = current position and ticks = 0 before the call, so the closed form continues from here. */
#define GD_AHEAD 100000.0
static char quant_agile(Lock *l, uint8_t *b, float *tp)
{
    int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
    if (ms <= 0 || ms > 1000) ms = 50;
    float *v = (float *)(b + BUL_VEL), *pos = (float *)(b + BUL_POS);
    double pd[3] = { pos[0], pos[1], pos[2] }, vd[3] = { v[0], v[1], v[2] }, td[3] = { tp[0], tp[1], tp[2] };
    double tv[3] = { 0, 0, 0 }, ofs[3] = { 0, 0, 0 }, nv[3], aim[3];
    if (l->havePrev) for (int i = 0; i < 3; i++) tv[i] = ((double)tp[i] - l->prevT[i]) / ms;
    memcpy(l->prevT, tp, 12); l->havePrev = 1;
    if (l->driftN > 0) {
        double dx = pos[0] - l->start[0], dy = pos[1] - l->start[1], dz = pos[2] - l->start[2];
        double flown = sqrt(dx*dx + dy*dy + dz*dz);
        if (flown > 0 && flown < 1e6) for (int i = 0; i < 3; i++) ofs[i] = l->dperp[i] * l->dtan * flown;
    }
    int res = 2;
    if (!l->lost) {
        res = gd_steer(pd, vd, td, tv, ms, l->turnN > 0 ? (double)l->turnN : g_lockTurn, l->lead, g_leadMaxMs, g_seekerCone, ofs, nv, aim);
        if (res == 1) l->lost = 1;
        if (res == 0) for (int i = 0; i < 3; i++) v[i] = (float)nv[i];
    }

    double *aimTarget = NULL; double saved[3];
    const uint8_t *owner = *(const uint8_t *const *)(b + BUL_OWNER);
    uint8_t *part = NULL; void *item = NULL; uint8_t *aimer = NULL;
    if (l->atgm && owner && rd_mem(owner + g_ownerItemOff, &part, 8) && part && (item = g_getHeldItem(part)) != NULL &&
        rd_mem((uint8_t *)item + g_aimerOff, &aimer, 8) && aimer) {
        double vv[3] = { v[0], v[1], v[2] }, sp = vnorm(vv);
        aimTarget = (double *)(aimer + g_aimTargetOff);
        memcpy(saved, aimTarget, 24);
        for (int i = 0; i < 3; i++) aimTarget[i] = pos[i] + (sp > 1e-9 ? vv[i] : 0.0) * GD_AHEAD;
    } else {
        memcpy(b + BUL_ORIGIN, pos, 12);
        *(int16_t *)(b + BUL_TICKS) = 0;
    }
    char alive = g_bulletQuantOrig(b);
    if (aimTarget) memcpy(aimTarget, saved, 24);
    memcpy(l->origin, b + BUL_ORIGIN, 12);                 /* the slot-reuse test at the next tick compares with this */
    if (l->ticks++ == 0 && g_lockLog > 0)
        logf_("lock tick: dll steering (turn %d deg/s%s, %s), target %.1f %.1f %.1f, bullet at %.1f %.1f %.1f", l->turnN > 0 ? l->turnN : (int)g_lockTurn,
              l->lead ? ", lead" : "", aimTarget ? "engine turn neutralised" : "closed form rebased", tp[0], tp[1], tp[2], pos[0], pos[1], pos[2]);
    if (!alive || (*(uint16_t *)(b + BUL_FLAGS) & 0x400)) {
        if (g_lockLog > 0) {
            double dx = pos[0] - tp[0], dy = pos[1] - tp[1], dz = pos[2] - tp[2];
            double ox = pos[0] - l->start[0], oy = pos[1] - l->start[1], oz = pos[2] - l->start[2];
            logf_("lock end: %d ticks, %.1f units from the target, flew %.0f units, turn %d deg/s%s%s", l->ticks, sqrt(dx*dx + dy*dy + dz*dz),
                  sqrt(ox*ox + oy*oy + oz*oz), l->turnN > 0 ? l->turnN : (int)g_lockTurn, l->lead ? ", lead" : "", l->lost ? ", lock lost (seeker cone)" : "");
        }
        lock_drop(l);
        DriftReg *r;
        if (!alive && g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
    }
    return alive;
}

static char hook_bullet_quant(void *bullet)
{
    if (!g_on) return g_bulletQuantOrig(bullet);
    if (!g_lockCount && !g_dregCount) return g_bulletQuantOrig(bullet);   /* 1.1.2: no locked and no drift_<N> round in flight */
    DriftReg *r = NULL;
    if (g_dregCount) { g_quantSeq++; r = dreg_find(bullet); if (r) r->seq = g_quantSeq; }
    Lock *l = g_lockCount ? lock_find(bullet) : NULL;
    if (!l) {
        if (r) drift_tick((uint8_t *)bullet, r->n);
        char alive = g_bulletQuantOrig(bullet);
        /* looked up again: the engine can re-launch the bullet inside its own quant, which passes dreg_launch */
        if (!alive && g_dregCount && (r = dreg_find(bullet)) != NULL) dreg_release(r);
        return alive;
    }
    uint8_t *b = (uint8_t *)bullet;
    if (memcmp(l->origin, b + BUL_ORIGIN, 12) && !l->fallback) { lock_drop(l); return g_bulletQuantOrig(bullet); }   /* slot reused */
    /* 1.1.6: air-only weapon, lock is not an aircraft: explode in flight at AirFuseMs. Same call and return as the
       engine's own max-distance end inside this function (skipped while the round is being relaunched / finished) */
    if (l->fuse && g_bulletExplode) {
        int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
        if (ms <= 0 || ms > 1000) ms = 50;
        l->ageMs += ms;
        if (l->ageMs >= g_airFuseMs && !(*(uint16_t *)(b + BUL_FLAGS) & 0x405)) {
            float pos[3]; memcpy(pos, b + BUL_POS, 12);
            if (g_lockLog > 0) logf_("lock_air: round blown up after %d ms at %.1f %.1f %.1f", l->ageMs, pos[0], pos[1], pos[2]);
            lock_drop(l);
            if (g_dregCount && (r = dreg_find(bullet)) != NULL) dreg_release(r);
            g_bulletExplode(bullet);        /* 1.1.7: explodes at the round's position and ends it */
            return 0;
        }
    }
    float tp[3]; lock_target_pos(l, tp);
    /* drift on a guided round: the engine flies it from its current position (no closed form to bend),
       so the lock point itself walks sideways with the distance flown -> the miss grows with range */
    if (l->ticks == 0) {
        const uint8_t *wstuff = NULL; int n = 0;
        if (rd_mem(b + BUL_WEAPON, &wstuff, 8) && wstuff) {
            const DriftTagCache *ti = stuff_tag_info(wstuff);
            n = ti->n; l->turnN = ti->turn; l->lead = ti->lead;     /* 1.1.3 */
        }
        if (n > 0 && drift_params(l->origin, (const float *)(b + BUL_VEL), n, l->dperp, &l->dtan)) l->driftN = n;
        if (l->turnN > 0 || l->lead) {
            const uint8_t *ammo = NULL;
            if (rd_mem(b + BUL_AMMO, &ammo, 8)) l->atgm = stuff_has_tag(ammo, "atgm");
            memcpy(l->start, l->origin, 12);
        }
    }
    if (l->turnN > 0 || l->lead) return quant_agile(l, b, tp);      /* 1.1.3: dll steering */
    if (l->driftN > 0) {
        /* distance flown from our own launch record (the bullet's +0xFC field gave offsets far above tan(N)*d) */
        const float *pos = (const float *)(b + BUL_POS);
        double dx = pos[0] - l->origin[0], dy = pos[1] - l->origin[1], dz = pos[2] - l->origin[2];
        double flown = sqrt(dx*dx + dy*dy + dz*dz);
        if (flown > 0 && flown < 1e6) for (int i = 0; i < 3; i++) tp[i] += (float)(l->dperp[i] * l->dtan * flown);
    }

    double *aimTarget = NULL; double saved[3];
    const uint8_t *owner = *(const uint8_t *const *)(b + BUL_OWNER);
    uint8_t *part = NULL; void *item = NULL; uint8_t *aimer = NULL;
    if (owner && rd_mem(owner + g_ownerItemOff, &part, 8) && part && (item = g_getHeldItem(part)) != NULL &&
        rd_mem((uint8_t *)item + g_aimerOff, &aimer, 8) && aimer) {
        aimTarget = (double *)(aimer + g_aimTargetOff);
        memcpy(saved, aimTarget, 24);
        aimTarget[0] = tp[0]; aimTarget[1] = tp[1]; aimTarget[2] = tp[2];
    }
    char alive = g_bulletQuantOrig(bullet);
    if (l->ticks++ == 0 && g_lockLog > 0)
        logf_("lock tick: %s, target %.1f %.1f %.1f, bullet at %.1f %.1f %.1f", aimTarget ? "engine guidance (aimer target swapped)" : "no aimer -> dll steering",
              tp[0], tp[1], tp[2], ((float *)(b + BUL_POS))[0], ((float *)(b + BUL_POS))[1], ((float *)(b + BUL_POS))[2]);
    if (aimTarget) memcpy(aimTarget, saved, 24);
    else if (alive) {
        /* no engine guidance this tick: rotate the velocity toward the target (<= LockTurn deg/s) and
           restart the closed-form flight from the current position */
        float *v = (float *)(b + BUL_VEL), *pos = (float *)(b + BUL_POS);
        double vd[3] = { v[0], v[1], v[2] }, speed = vnorm(vd);
        double want[3] = { tp[0] - pos[0], tp[1] - pos[1], tp[2] - pos[2] };
        if (speed > 1e-6 && vnorm(want) > 1.0) {
            int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
            if (ms <= 0 || ms > 1000) ms = 50;
            double maxTurn = g_lockTurn * 0.01745329 * ms / 1000.0;
            double dot = vd[0]*want[0] + vd[1]*want[1] + vd[2]*want[2];
            if (dot > 1) dot = 1;
            if (dot < -1) dot = -1;
            double ang = acos(dot);
            if (ang > 1e-4) {
                double t = ang <= maxTurn ? 1.0 : maxTurn / ang;
                double nd[3] = { vd[0] + (want[0] - vd[0]) * t, vd[1] + (want[1] - vd[1]) * t, vd[2] + (want[2] - vd[2]) * t };
                if (vnorm(nd) > 1e-6) {
                    for (int i = 0; i < 3; i++) v[i] = (float)(nd[i] * speed);
                    memcpy(b + BUL_ORIGIN, pos, 12);
                    *(int16_t *)(b + BUL_TICKS) = 0;
                    memcpy(l->origin, pos, 12);
                    l->fallback = 1;
                }
            }
        }
    }
    if (!alive || (*(uint16_t *)(b + BUL_FLAGS) & 0x400)) {
        if (g_lockLog > 0) {
            const float *pos = (const float *)(b + BUL_POS);
            double dx = pos[0] - tp[0], dy = pos[1] - tp[1], dz = pos[2] - tp[2];
            double ox = pos[0] - l->origin[0], oy = pos[1] - l->origin[1], oz = pos[2] - l->origin[2];
            double flown = sqrt(ox*ox + oy*oy + oz*oz);
            logf_("lock end: %d ticks, %.1f units from the target, flew %.0f units, drift offset %.1f%s", l->ticks, sqrt(dx*dx + dy*dy + dz*dz),
                  flown, l->driftN > 0 ? l->dtan * flown : 0.0, l->fallback ? " (dll steering)" : "");
        }
        lock_drop(l);
        /* a round that is only flagged finished keeps its registration until its last tick, as it kept drifting before */
        if (!alive && g_dregCount && (r = dreg_find(bullet)) != NULL) dreg_release(r);
    }
    return alive;
}

/* ---- setup ---------------------------------------------------------------------------- */
/* finders, then the hooks; 1 = feature ON */
static int setup(int install)
{
    int ok = find_launch() && find_spawn_bullet_parts() && find_aim_point() && find_stuff_tags()
          && find_bullet_launch() && find_quant() && find_aim_extras();
    /* Bullet::Launch + Bullet::Quant first: once SpawnBullet is hooked the lock path is live */
    if (!ok || (install && !(install_hook_at("Bullet::Launch", (void *)g_bulletLaunch, (void *)hook_bullet_launch, (void **)&g_bulletLaunchOrig) &&
                             install_hook_at("Bullet::Quant", (void *)g_bulletQuant, (void *)hook_bullet_quant, (void **)&g_bulletQuantOrig) &&
                             install_hook_at("SpawnBullet", (void *)g_spawnBullet, (void *)hook_spawn_bullet, (void **)&g_spawnBulletOrig)))) {
        logf_("lock-on guidance / drift       OFF (engine code not recognised%s)", g_bulletLaunchOrig || g_bulletQuantOrig ? "; the hooks already in place pass straight through" : "");
        return 0;
    }
    find_weapon_target();                             /* optional: without it only the sight-line lock */
    find_volumes();                                   /* optional: without it a lock follows the entity position */
    /* optional, 1.1.6: without both a lock_air weapon is a plain lock_on weapon */
    if (find_entity_tags_off() && find_bullet_end() && find_bullet_explode())
        logf_("air-only lock-on               ON (weapon tag \"%s\": a lock without one of %d air tags blows the round up after %d ms; entity tags @ +0x%X)",
              g_airLockTag, g_airTagCount, g_airFuseMs, g_entTagsOff);
    else { g_bulletEnd = NULL; g_bulletExplode = NULL; logf_("air-only lock-on               OFF"); }
    if (g_bulletExplode && g_airEvent[0] && find_event())
        logf_("air-only lock-on warning       ON (script event \"%s\" on the firing unit, fire exe+0x%llX)", g_airEvent, (unsigned long long)((uint8_t *)f_evFire - g_base));
    else { f_evFire = NULL; logf_("air-only lock-on warning       OFF"); }
    g_on = 1;
    logf_("lock-on guidance / drift       ON (stuff tag \"%s\" on the weapon + \"atgm\" on the ammo; fallback turn %g deg/s; drift_N up to %d deg per 100 units; multiplayer %s)",
          g_lockTag, g_lockTurn, g_driftMax, g_allowNet ? "allowed" : "off");
    logf_("agile lock-on                  ON (weapon tags turn_N up to %d deg/s and lock_lead, lead looks %d ms ahead at most, seeker cone %d deg%s)",
          g_turnMax, g_leadMaxMs, g_seekerCone, g_seekerCone ? "" : " = off");
    log_mp_note(1);                                   /* drift always applies, so the dll always changes the simulation */
    if (!g_allowNet) logf_("lock-on stands down in network games (AllowMultiplayer=0); drift_N still applies there");
    return 1;
}

static void read_config(void)
{
    ini_str("LockTag", "lock_on", g_lockTag, sizeof g_lockTag);
    g_lockTagLen = strlen(g_lockTag);
    g_lockTurn = ini_int("LockTurn", 10);
    g_lockLog = g_verbose ? ini_int("LockLog", 10) : 0;
    g_driftMax = ini_int("DriftMax", 45);
    g_turnMax = ini_int("TurnMax", 720);
    if (g_turnMax < 1) g_turnMax = 1;
    g_leadMaxMs = ini_int("LeadMaxMs", 3000);
    if (g_leadMaxMs < 0) g_leadMaxMs = 0;
    g_seekerCone = ini_int("SeekerCone", 90);
    if (g_seekerCone < 0 || g_seekerCone >= 180) g_seekerCone = 0;
    g_allowNet = ini_int("AllowMultiplayer", 0);
    ini_str("AirEvent", "lock_air_refused", g_airEvent, sizeof g_airEvent);     /* 1.1.8 */
    /* 1.1.6 */
    ini_str("AirLockTag", "lock_air", g_airLockTag, sizeof g_airLockTag);
    g_airLockTagLen = strlen(g_airLockTag);
    g_airFuseMs = ini_int("AirFuseMs", 250);
    if (g_airFuseMs < 0) g_airFuseMs = 0;
    char list[256]; ini_str("AirTags", "air_vehicle,valkyrie", list, sizeof list);
    g_airTagCount = 0;
    for (char *p = list; *p && g_airTagCount < AIR_MAXTAGS; ) {
        while (*p == ',' || *p == ' ') p++;
        char *e = p; while (*e && *e != ',' && *e != ' ') e++;
        size_t n = (size_t)(e - p);
        if (n && n < sizeof g_airTags[0]) { memcpy(g_airTags[g_airTagCount], p, n); g_airTags[g_airTagCount][n] = 0; g_airTagCount++; }
        p = e;
    }
}

#ifndef GEM_TEST
/* called from gem_weaponscript.c DllMain; 1 = feature ON */
int guidance_init(void)
{
    int on = 0;
    if (gem_module_open()) {
        read_config();
        if (!g_lockTagLen) logf_("LockTag= is empty - nothing to do");
        else on = setup(1);
    }
    gem_module_close();
    return on;
}
#else
int guidance_selftest(uint8_t *base, const char *exePath, void ***hooked, int *nhooked, GemFound *found)
{
    gem_test_reset();
    g_testExe = exePath;
    g_bulletLaunch = NULL; g_bulletQuant = NULL; g_getHeldItem = NULL; g_quantMs = NULL;
    get_sections(base);
    read_config();
    int r = setup(1);
    *hooked = g_hooked; *nhooked = g_nhooked;
    gem_found(found);
    found->bulletLaunch = (uint8_t *)g_bulletLaunch; found->bulletQuant = (uint8_t *)g_bulletQuant;
    return r;
}
#endif
