/* GEM Melta base: frozen copy of GEM WeaponScript 1.1.25 gem_guidance.c (finders + helpers only; its hooks are never installed here).
   Changes: name defines guarded, guidance_init / guidance_selftest renamed. */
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
 *            1.1.23: when the sight line of the launcher meets something else, the unit under the crosshair (direct
 *            control) or the ordered unit is locked instead (ini LockIntended).
 *            1.1.24: a lock from the crosshair goes for the middle of the unit when nothing covers it.
 *            1.1.25: the crosshair on a man or on the ground beside a vehicle does not lock the vehicle. An ordered
 *            shot at a driving unit steers at the unit, not at the point ahead of it where the launcher had to aim.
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
 *   1.1.9:
 *   "burrow" (ini BurrowTag) on the WEAPON, no lock_on needed: the Krieg mole launcher. The round leaves the muzzle,
 *            goes into the ground and tunnels in a straight line to the aimed point (or the ordered target) at the
 *            round's own launch speed, riding the terrain surface (ini BurrowHeight) under everything on the way:
 *            the engine's flight and hit test never run for it. At the point it explodes BurrowBlastHeight above the
 *            ground with the engine's own explode routine (the ammo's blasts + terrain fx), so it erupts under the
 *            target. Ground height = the engine's terrain-only segment query (the bullet trace's own query, flag 1).
 *            BurrowTrack=1 makes it follow a target unit instead of the point where the unit stood at the shot.
 *   1.1.21, on the TARGET, not on the weapon:
 *   script tag ini DazzleTag ("hkm_dazzler") on a unit: a round locked on it (or on a man aboard it) is thrown off
 *            course ini DazzleRange units away: it curves to one side, passes the unit and goes down behind it.
 *            1.1.22: in a hosted game the shot's own id picks the side, so every player sees it go the same way.
 *
 * Hooks (chainable, see common\gem_common.h): SpawnBullet (shared with GEM Converge / GEM Overcharge) computes the
 * lock for the bullet about to be created, Bullet::Launch binds it to that bullet, Bullet::Quant (per bullet tick)
 * swaps the locked point into the aimer's target for the duration of the engine's guidance and does the drift.
 */
#ifndef GEM_NAME
#define GEM_NAME    "GEM Guidance"
#define GEM_VERSION "1.1.25"
#define GEM_SECT    L"guidance"
#endif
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
#define BUL_FLAGS    0xAA    /* uint16 */
/* 1.1.16 (game exe 1.069: 0x400 set at birth exe+0x8471B9, Quant exe+0x848D32 / +0x848DAF / +0x84A15B; server the same): */
#define BF_ENDED     0x001   /* ended (by this machine, or by the server's command on a client) */
#define BF_RELAUNCH  0x004   /* relaunched inside its own quant at the next call */
#define BF_CLIENT    0x400   /* a network client's copy of a synced round, its whole life long (up to 1.1.15 read as "finished") */
#define BF_HOLD      0x800   /* client copy that came to its end: stands still until the server's command says how it ended */
#define BUL_OWNER    0xB0    /* owner entity */
#define BUL_ORIGIN   0xC8    /* float3 launch origin */
#define BUL_VEL      0xD4    /* float3 velocity, units per tick */
#define BUL_POS      0xE0    /* float3 current position */
#define BUL_SPEED    0xEC    /* |velocity| */
#define BUL_SYNC     0x118   /* int: the shot's id in a hosted game, set before Launch and the same on every machine; 0 in solo */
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

/* 1.1.9: burrow (positions in engine units, 20 per metre) */
static char g_burrowTag[64] = "burrow";
static size_t g_burrowTagLen;
static int g_burrowHelper = 100;      /* 1.1.13: guided when another friendly man is this close to the firer (units); 0 = always guided */
static char g_burrowEvent[64] = "burrow_surface"; /* 1.1.12: script event on the target unit when the round surfaces under it */
static double g_burrowHeight = -8;    /* round height above the ground while tunnelling (its view / tail) */
static double g_burrowBlast = 10;     /* explosion height above the ground at the end */
static int g_burrowMaxMs = 9000;      /* longest tunnel run; then it explodes where it is */
static char g_burrowEnter[64] = "burrow_enter"; /* 1.1.14: script event on the round's view entity when its nose touches the ground */
#define BURROW_NOSE 6.0f              /* nose below the round's centre at the entry angle (units) */
static int g_burrowMaxRange = 1000;   /* farthest target point (x / y from the muzzle); farther = cut to this */
static int g_burrowFizzle = 1;        /* 1 = a round cut to BurrowMaxRange is removed there, no explosion */
static const float g_zero3[3] = { 0, 0, 0 };
static int g_burrowRise = 1;          /* 1 = a round aimed at a unit comes up under it and hits it from below */
static float g_burrowRiseStart = 4;   /* rise start height above the ground (units) */
#define BURROW_UNIT_SLACK 100.0       /* 1.1.10: a targeted unit may be this much past BurrowMaxRange (the engine ranges
                                         shooter to unit origin, the tunnel runs muzzle to volume centre) */
static float g_burrowRiseMax = 80;    /* no hit within this rise: erupts on the ground (units) */
static double g_burrowDive = 60;       /* 1.1.11: the round arcs from the muzzle into the ground over this distance (units) */
static int g_burrowCover = 1;         /* 1.1.15: 1 = walls in the way stop neither aiming nor the shot */
static int g_burrowLog = 20;

/* 1.1.21: dazzler (positions in engine units, 20 per metre) */
static char g_dazzleTag[48] = "hkm_dazzler";      /* script tag on the unit; empty = off */
static char g_dazzleEvent[64] = "hkm_dazzled";    /* script event raised on it when it throws a round off; empty = none */
static int g_dazzleOn;                /* tag given and entity tags found */
static double g_dazzleRange = 1000;   /* this far from the unit's centre the round is thrown off */
static double g_dazzleMiss = 170;     /* aimed to pass this far beside the centre; closer when fired from under about 50 m */
static double g_dazzleTurn = 45;      /* deg/s, sharper when it was fired from close by */
static int g_dazzleLog = 20;
#define DZ_TURN_MAX  360.0            /* deg/s: sharpest turn (a round fired from 15 m has to miss) */
#define DZ_BEND_MAX   70.0            /* deg: most it bends away from its old course */
#define DZ_ROOM      600.0            /* units still to fly: from here on it misses on either side */
#define DZ_CLIMB      15.0            /* deg: the way out leans up this much */
#define DZ_DROP       60.0            /* deg/s: nose down once it is past */
#define DZ_DROP_MAX   40.0            /* deg below level */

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
    int ageMs;           /* 1.1.6: quant ms since launch (counted for fuse and burrow rounds only) */
    float start[3];      /* launch origin (drift distance; origin itself is rebased by dll steering) */
    int burrow;          /* 1.1.9: burrow weapon: the dll moves the round along the ground (quant_burrow) */
    double bSpeed;       /* 1.1.9: tunnel speed, units per ms (the round's launch speed) */
    double dive, run;    /* 1.1.11: length of the dive into the ground, distance covered so far (x / y, units) */
    int noGround;        /* 1.1.9: ticks whose ground query found no terrain (log) */
    int fizzle;          /* 1.1.9: no target in range: removed at BurrowMaxRange without exploding */
    int riseOk;          /* 1.1.9: aimed at a unit: at the end the round rises out of the ground under it */
    int guided;          /* 1.1.12: follows the unit (a helper was near the firer); else the point where it stood */
    int entered;         /* 1.1.14: the nose has touched the ground (enter event raised) */
    const void *unit;    /* 1.1.13: the targeted unit (surface event); only used after burrow_unit_over() */
    int rising;          /* 1.1.9: rising: the engine flies it (normal hit test), the dll only watches the height */
    float riseZ0;        /* 1.1.9: rise start height */
    /* 1.1.21 */
    int dzHave;          /* dzPrev holds last tick's target point */
    float dzPrev[3];
    int dz;              /* thrown off by a dazzler: 1 = curving away, 2 = past the unit, nose down */
    double dzV0[3];      /* its course at that moment (unit vector) */
    double dzAway[3];    /* where it goes: unit vector at right angles to dzV0 */
    double dzTurn;       /* deg/s */
    double dzBend;       /* deg turned so far */
    double dzNear;       /* nearest it came to the unit's centre (log) */
    int dzMs;            /* ms since then (log) */
    int ways;            /* 1.1.24: lock from the crosshair: points to steer at, the first one that is not covered is taken */
    float way[3][3];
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
static uint32_t g_tgtOff, g_tgtModeOff, g_tgtCurOff;   /* CurOff: float3 cursor point, used while mode == 1 (0 = not found) */
static int find_weapon_target(void)
{
    static const uint8_t head[] = { 0x48, 0x8B, 0x49, 0x08, 0x83, 0xB9 };
    static const uint8_t posfn[] = { 0x83, 0x79, 0x08, 0x01, 0x75, 0x09, 0x48, 0x8B, 0x41, 0x18, 0x48, 0x83, 0xC0, 0x74, 0xC3 };
    g_tgtOff = g_tgtModeOff = g_tgtCurOff = 0;
    uint8_t *p = g_text.p; size_t left = g_text.n;
    int hits = 0; uint32_t tgt = 0, mode = 0, cur = 0;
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
                    uint32_t c = *(uint32_t *)(m + 17); if (c >= 0x40 && c < 0x1000 && *(uint32_t *)(m + 23) == c + 8) cur = c;
                }
            }
        }
        left -= (size_t)(m + 1 - p); p = m + 1;
    }
    if (hits <= 0) { logf_("weapon target record not found (%s): a lock needs a hit under the sight line, as before 1.1.4", hits ? "ambiguous" : "no match"); return 0; }
    g_tgtOff = tgt; g_tgtModeOff = mode; g_tgtCurOff = cur;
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

/* GEM Melta 0.1.13: the volume positions themselves (each brought up to date first), up to max; the count. Same guards
   as ent_vol_centre. */
static int ent_vol_points(const void *ent, float (*out)[3], int max)
{
    if (!g_volRefresh || !ent) return 0;
    uint8_t *b = NULL, *e = NULL;
    if (!rd_mem((const uint8_t *)ent + g_volListOff + 0x10, &b, 8) || !rd_mem((const uint8_t *)ent + g_volListOff + 0x18, &e, 8)) return 0;
    if (!b || e <= b || ((size_t)(e - b) & 7) || (size_t)(e - b) > 8 * 1024) return 0;
    size_t n = (size_t)(e - b) / 8; if (n > VOL_MAX) n = VOL_MAX;
    int cnt = 0;
    for (size_t i = 0; i < n && cnt < max; i++) {
        uint8_t *vol = NULL, *bone = NULL; uint16_t ver; float vp[3];
        if (!rd_mem(b + i * 8, &vol, 8) || !vol || !rd_mem(vol + 0x48, &bone, 8) || !bone || !rd_mem(bone + 0x1EC, &ver, 2) ||
            !rd_mem(vol + g_volPosOff, vp, 12)) continue;
#ifndef GEM_TEST
        g_volRefresh(vol);
#endif
        memcpy(vp, vol + g_volPosOff, 12);
        if (!(fabs(vp[0]) < 1e7 && fabs(vp[1]) < 1e7 && fabs(vp[2]) < 1e7)) continue;
        memcpy(out[cnt++], vp, 12);
    }
    return cnt;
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

/* the entity carries one of these script tags; guarded reads only (called inside SpawnBullet, the engine's own shot) */
static int ent_has_tag(const void *ent, const char (*tags)[48], int count)
{
    if (!ent || !g_entTagsOff) return 0;
    const uint8_t *c = (const uint8_t *)ent + g_entTagsOff, *a = NULL, *b = NULL, *vb = NULL, *ve = NULL;
    if (!rd_mem(c + TC_SELF_A, &a, 8) || !rd_mem(c + TC_SELF_B, &b, 8) || a != c || b != c) return 0;
    if (!rd_mem(c + TC_VEC_BEG, &vb, 8) || !rd_mem(c + TC_VEC_END, &ve, 8) || !vb || ve < vb || (size_t)(ve - vb) > TAG_SIZE * 256) return 0;
    char s[48];
    for (const uint8_t *t = vb; t < ve; t += TAG_SIZE) {
        if (!rd_msstr(t + TAG_STR, s, sizeof s)) continue;
        for (int i = 0; i < count; i++) if (!_stricmp(s, tags[i])) return 1;
    }
    return 0;
}

static int ent_is_air(const void *ent) { return ent_has_tag(ent, (const char (*)[48])g_airTags, g_airTagCount); }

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

/* 1.1.9: the engine's segment query, as the bullet trace (called from Bullet::Quant) uses it:
     mov edx,0x403 ; ... call Init(ctx, flags, owner, player) ; mov r8,rsi ; lea rdx,[r15+0xE0] ; lea rcx,ctx ;
     call Seg(ctx, from, to) ; lea rdx,vec ; lea rcx,ctx ; call Run(ctx, vec) -> bool ; ... call Delete (ctx+0x90 vector)
   Game Init exe+0xA409C0 / Seg +0xA40A20 / Run +0xA40AC0 / delete +0xDA1E38; editor +0x8C0130 / +0x8C0190 / +0x8C0230 /
   +0xB8FE6C; server +0x852860 / +0x8528C0 / +0x852960 / +0xAE4360 (1.069, one site per exe). Flags bit 0 = terrain
   (Run ray-tests the landscape heightmap, then the water level), bit 1 = entities. Run fills a std::vector of 0x48-byte
   records sorted by distance: +0 int type (1 = terrain, 2 = water, 3/4 = entity), +4 float distance from the segment
   start along its unit direction. ctx is 0xA8 bytes: +0x90..+0xA0 = a std::vector (begin, end, cap) Run may fill. */
typedef void *(*TqInitFn)(void *ctx, int flags, void *owner, int player);
typedef void  (*TqSegFn)(void *ctx, const float *from, const float *to);
typedef char  (*TqRunFn)(void *ctx, void *vec);
typedef void  (*EngDeleteFn)(void *p);
static TqInitFn g_tqInit; static TqSegFn g_tqSeg; static TqRunFn g_tqRun; static EngDeleteFn g_engDelete;
static BulletExplodeFn g_burrowExplode;
static int find_terrain_query(void)
{
    g_tqInit = NULL; g_tqSeg = NULL; g_tqRun = NULL; g_engDelete = NULL;
    static const uint8_t movEdx[] = { 0xBA, 0x03, 0x04, 0x00, 0x00 }, leaPos[] = { 0x49, 0x8D, 0x97, 0xE0, 0x00, 0x00, 0x00 };
    uint8_t *site = NULL; int hits = 0;
    uint8_t *lim = g_text.p + g_text.n - 0x100;
    for (uint8_t *p = g_text.p; p < lim && (p = find_bytes(p, (size_t)(lim - p), movEdx, sizeof movEdx)) != NULL; p++)
        if (find_bytes(p, 0x30, leaPos, sizeof leaPos)) { site = p; hits++; }
    if (hits != 1) { logf_("terrain query not found (%s)", hits ? "ambiguous" : "no match"); return 0; }
    uint8_t *t[3]; int n = 0; uint8_t *q = site + 5;
    for (; q < site + 0x40 && n < 3; q++)
        if (*q == 0xE8) { t[n++] = q + 5 + *(int32_t *)(q + 1); q += 4; }
    uint8_t *del = NULL;
    for (uint8_t *r = q; r < q + 0x80 && !del; r++) if (*r == 0xE8) del = r + 5 + *(int32_t *)(r + 1);
    if (n != 3 || !del || !in_text(t[0]) || !in_text(t[1]) || !in_text(t[2]) || !in_text(del)) { logf_("terrain query: calls not recognised"); return 0; }
    /* Run starts: push rbp ; push rbx ; lea rbp,[rsp-..] (40 55 53 48 8D 6C) in all three 1.069 exes */
    static const uint8_t runStart[] = { 0x40, 0x55, 0x53, 0x48, 0x8D, 0x6C };
    if (memcmp(t[2], runStart, sizeof runStart)) { logf_("terrain query: unexpected code at Run"); return 0; }
    g_tqInit = (TqInitFn)t[0]; g_tqSeg = (TqSegFn)t[1]; g_tqRun = (TqRunFn)t[2]; g_engDelete = (EngDeleteFn)del;
    logf_("terrain query: init exe+0x%llX, segment exe+0x%llX, run exe+0x%llX, delete exe+0x%llX", (unsigned long long)(t[0] - g_base),
          (unsigned long long)(t[1] - g_base), (unsigned long long)(t[2] - g_base), (unsigned long long)(del - g_base));
    return 1;
}

/* MSVC std::allocator deallocate: blocks of 0x1000 bytes and more carry the real pointer just before the data */
static void eng_free_vec(uint8_t **v)
{
    uint8_t *b = v[0];
    if (!b) return;
    size_t bytes = (size_t)(v[2] - b);
    if (bytes >= 0x1000) b = ((uint8_t **)b)[-1];
    g_engDelete(b);
    v[0] = v[1] = v[2] = NULL;
}

/* ground height under (x, y): a vertical terrain-only query from 100 m above zRef to 100 m below. 0 = no terrain hit */
static int ground_z(double x, double y, double zRef, float *out)
{
    if (!g_tqRun) return 0;
    __attribute__((aligned(16))) uint8_t ctx[0x100];
    uint8_t *vec[3] = { NULL, NULL, NULL };
    memset(ctx, 0, sizeof ctx);
    float from[3] = { (float)x, (float)y, (float)(zRef + 2000.0) }, to[3] = { (float)x, (float)y, (float)(zRef - 2000.0) };
    g_tqInit(ctx, 1, NULL, -1);
    g_tqSeg(ctx, from, to);
    int ok = 0;
    if (g_tqRun(ctx, vec) && vec[0] && vec[1] > vec[0] && (size_t)(vec[1] - vec[0]) <= 0x48 * 16)
        for (uint8_t *r = vec[0]; r < vec[1]; r += 0x48) {
            int type; float d;
            memcpy(&type, r, 4); memcpy(&d, r + 4, 4);
            if (type == 1 && d >= 0 && d <= 4000.0f) { *out = from[2] - d; ok = 1; break; }
        }
    eng_free_vec(vec);
    eng_free_vec((uint8_t **)(ctx + 0x90));
    return ok;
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
typedef struct { __attribute__((aligned(16))) uint8_t tag[0x80]; int ready; } EvTag;   /* engine Tag is 0x60 bytes */
static EvTag g_evAir, g_evBurrow, g_evEnter, g_evDazzle;
static const void *g_pendingOwner;      /* the firing unit of the pending lock (event target) */
/* called inside SpawnBullet / Bullet::Quant (simulation thread) */
#ifdef GEM_TEST
static int g_testEvents, g_testEnter; static const void *g_testEventOn, *g_testEnterOn;
#endif
static void fire_event(EvTag *t, const char *name, const void *ent)
{
#ifndef GEM_TEST
    if (!f_evFire || !name[0] || !ent) return;
    if (!t->ready) { f_evTagCtor(t->tag, name); t->ready = 1; }   /* lazy: engine statics not ready at inject */
    __attribute__((aligned(16))) uint8_t buf[0x400];                              /* engine context is >= 0x18C bytes */
    void *ctx = f_evCtxCtor(buf, ent);
    f_evFire(ctx, t->tag);
    f_evCtxDtor(buf);
#else
    if (t == &g_evEnter) { g_testEnter++; g_testEnterOn = ent; } else if (name[0]) { g_testEvents++; g_testEventOn = ent; }
#endif
}

/* 1.1.10: a burrow round goes under cover, so what the shooter was ORDERED to hit comes before whatever the sight line
   meets first (fence, wall, wreck, another unit). Weapon target record as in lock_target; mode 1 = direct control: the
   sight decides. 1 = ordered entity (ent, ep), 2 = ordered ground point (ep), 0 = none / not usable. The point form is
   the getter's other branch (rec+0xC, float3); it is only taken when it lies on the sight bearing and past the sight hit. */
static int burrow_order(const uint8_t *weapon, const uint8_t *owner, const double *aim, void **ent, float *ep, char *name, size_t nn)
{
    int mode = 1, type = 0; void *cand = NULL; float op[3];
    if (!g_tgtOff || !owner || !rd_mem(weapon + g_tgtModeOff, &mode, 4) || mode == 1 || !rd_mem(weapon + g_tgtOff + 8, &type, 4) || type == 0) return 0;
    if (type == 1) {
        if (!rd_mem(weapon + g_tgtOff + 0x18, &cand, 8) || !cand || cand == owner || !rtti_name(cand, name, nn) || !rd_mem((uint8_t *)cand + ENT_POS, ep, 12)) return 0;
        if (!(fabs(ep[0]) < 1e7 && fabs(ep[1]) < 1e7 && fabs(ep[2]) < 1e7)) return 0;
        *ent = cand;
        return 1;
    }
    if (!rd_mem(weapon + g_tgtOff + 0xC, ep, 12) || !rd_mem(owner + ENT_POS, op, 12)) return 0;
    if (!(fabs(ep[0]) < 1e7 && fabs(ep[1]) < 1e7 && fabs(ep[2]) < 1e7)) return 0;
    double ax = aim[0] - op[0], ay = aim[1] - op[1], bx = (double)ep[0] - op[0], by = (double)ep[1] - op[1];
    double la = sqrt(ax*ax + ay*ay), lb = sqrt(bx*bx + by*by);
    if (la < 1 || lb <= la || ax*bx + ay*by < 0.985 * la * lb) return 0;       /* about 10 degrees */
    return 2;
}

/* 1.1.13: is a friendly man near the firer? Looked up once per burrow shot, in the engine's own actor list. Every
   exe has one walk of it with this shape (game exe+0xB17620, editor 0xA3F260, server 0x913220):
     mov rax/rdi,[rip+world] ; ... ; mov rsi/rdi,[..+60h] = head ; loop: mov rcx,[rbx+28h] ; mov eax,[rcx+38h] ;
     shr eax,9 ; test al,1 ; jne ; mov eax,[rcx+oper] ; shr eax,8 ; test al,1 ; je
   Relation function int rel(uint8_t *player, entity *, bool): 0 dead / not operatable, 1 enemy, 2 own side. */
typedef int (*RelFn)(const uint8_t *player, const void *ent, char b);
static RelFn g_rel; static uint8_t *const *g_world; static uint32_t g_ownerPl;
static RelFn g_lockRel;      /* the same for lock_wanted (g_rel is only set with BurrowHelper > 0) */
#define ENT_KIND   0x30      /* bit 2 = human */
#define ENT_FLAGS  0x1C0     /* bit 28 = linked (crew, passenger) */
static int find_actors(void)
{
    static const uint8_t w1[] = { 0x48,0x8B,0x4B,0x28,0x8B,0x41,0x38,0xC1,0xE8,0x09,0xA8,0x01,0x75 }, w2[] = { 0xC1,0xE8,0x08,0xA8,0x01 };
    uint8_t *walk = NULL, *rel = NULL, *world = NULL; int nw = 0, nr = 0, head = 0; uint32_t oper = 0;
    g_rel = NULL; g_world = NULL;
    for (uint8_t *p = g_text.p + 0x60; p + 0x40 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48) continue;
        if (!memcmp(p, w1, sizeof w1) && p[14] == 0x8B && p[15] == 0x81 && !memcmp(p + 20, w2, sizeof w2)) { walk = p; nw++; }
        if (p[1] == 0x85 && p[2] == 0xD2 && p[3] == 0x74 && p[5] == 0x8B && p[6] == 0x82 && !memcmp(p + 11, w2, sizeof w2) &&
            p[18] == 0x45 && p[19] == 0x84 && p[20] == 0xC0 && p[23] == 0x0F && p[24] == 0xB6 && p[25] == 0x82 &&
            p[32] == 0x0F && p[33] == 0xB6 && p[34] == 0x82 && p[39] == 0x0F && p[40] == 0xB6 && p[41] == 0x09) { rel = p; nr++; }
    }
    if (nw != 1 || nr != 1) { logf_("actor list: walk %d / relation %d matches", nw, nr); return 0; }
    oper = *(uint32_t *)(walk + 16);
    for (uint8_t *p = walk - 0x60; p < walk; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B) continue;
        if ((p[2] & 0xC7) == 0x05) { uint8_t *t = p + 7 + *(int32_t *)(p + 3); if (t >= g_data.p && t < g_data.p + g_data.n) world = t; }
        else if ((p[2] & 0xC0) == 0x40 && p[3] == 0x60) head = 1;
    }
    uint32_t own = *(uint32_t *)(rel + 26);
    if (!world || !head || oper != *(uint32_t *)(rel + 7) || own < 0x100 || own > 0x4000) { logf_("actor list: layout changed"); return 0; }
    g_world = (uint8_t *const *)world; g_ownerPl = own; g_rel = (RelFn)rel;
    logf_("actor list: world exe+0x%llX, relation exe+0x%llX, owner player +0x%X", (unsigned long long)(world - g_base), (unsigned long long)(rel - g_base), own);
    return 1;
}
/* std::map nodes: +0 left, +8 parent, +0x10 right, +0x19 nil byte, +0x28 entity; guarded reads, ends at the first bad one.
   fn(entity, ctx) != 0 stops the walk and is the answer */
static int actor_walk(int (*fn)(const uint8_t *e, void *ctx), void *ctx)
{
    const uint8_t *w = NULL, *hd = NULL, *n = NULL; uint8_t nil = 0;
    if (!g_rel || !rd_mem(g_world, &w, 8) || !w || !rd_mem(w + 0x60, &hd, 8) || !hd || !rd_mem(hd, &n, 8)) return 0;
    for (int i = 0; i < 20000 && n && n != hd; i++) {
        const uint8_t *e = NULL, *c = NULL, *x = NULL;
        if (!rd_mem(n + 0x28, &e, 8)) return 0;
        int r = e ? fn(e, ctx) : 0;
        if (r) return r;
        if (!rd_mem(n + 0x10, &c, 8) || !c || !rd_mem(c + 0x19, &nil, 1)) return 0;
        if (!nil) {                                     /* leftmost node of the right branch */
            for (int k = 0; ; k++) { if (k > 64 || !rd_mem(c, &x, 8) || !x || !rd_mem(x + 0x19, &nil, 1)) return 0; if (nil) break; c = x; }
            n = c;
        } else {
            for (int k = 0; ; k++) {
                if (k > 64 || !rd_mem(n + 8, &c, 8) || !c || !rd_mem(c + 0x19, &nil, 1)) return 0;
                if (nil) return 0;                      /* back at the head: done */
                if (!rd_mem(c + 0x10, &x, 8)) return 0;
                if (x != n) break;
                n = c;
            }
            n = c;
        }
    }
    return 0;
}
typedef struct { const uint8_t *owner; uint8_t pl; float o[3]; double r, best; const uint8_t *hit; } ActorQ;
/* kind byte and relation of a free-standing actor (not the firer, not linked = crew / passenger); 0 = skip it */
static int actor_rel(const uint8_t *e, ActorQ *q, float *pos, uint8_t *kind, int *rel)
{
    uint32_t fl = 0;
    if (e == q->owner || !rd_mem(e + ENT_POS, pos, 12) || fabs((double)pos[0] - q->o[0]) > 400 || fabs((double)pos[1] - q->o[1]) > 400 ||
        !rd_mem(e + ENT_KIND, kind, 1) || !rd_mem(e + ENT_FLAGS, &fl, 4) || ((fl >> 28) & 1)) return 0;
    *rel = g_rel(&q->pl, e, 0);
    return 1;
}
static int man_near_cb(const uint8_t *e, void *ctx)
{
    ActorQ *q = ctx; float p[3]; uint8_t kind = 0; int rel = 0;
    if (e == q->owner || !rd_mem(e + ENT_POS, p, 12)) return 0;
    double dx = (double)p[0] - q->o[0], dy = (double)p[1] - q->o[1], dz = (double)p[2] - q->o[2];
    if (dx*dx + dy*dy + dz*dz > q->r * q->r) return 0;
    uint32_t fl = 0;
    if (!rd_mem(e + ENT_KIND, &kind, 1) || !(kind & 4) || !rd_mem(e + ENT_FLAGS, &fl, 4) || ((fl >> 28) & 1)) return 0;
    rel = g_rel(&q->pl, e, 0);
    return rel == 2;
}
static int man_near(const uint8_t *owner, double radius)
{
    ActorQ q; memset(&q, 0, sizeof q); q.owner = owner; q.r = radius;
    if (!g_rel || !owner || !rd_mem(owner + g_ownerPl, &q.pl, 1) || !rd_mem(owner + ENT_POS, q.o, 12)) return 0;
    return actor_walk(man_near_cb, &q);
}
/* 1.1.15: the unit standing at a cursor point: living enemy man within 25 units, vehicle not of the own side within 80
   of its centre (x / y); the closest for its size */
static int unit_at_cb(const uint8_t *e, void *ctx)
{
    ActorQ *q = ctx; float p[3], c[3]; uint8_t kind = 0; int rel = 0;
    if (!actor_rel(e, q, p, &kind, &rel) || ((kind & 4) ? rel != 1 : rel == 2)) return 0;
    if (ent_vol_centre(e, c)) memcpy(p, c, 12);
    double dx = (double)p[0] - q->o[0], dy = (double)p[1] - q->o[1], d = sqrt(dx*dx + dy*dy) / ((kind & 4) ? 25.0 : 80.0);
    if (d <= 1.0 && d < q->best) { q->best = d; q->hit = e; }
    return 0;
}
static const uint8_t *unit_at(const uint8_t *owner, const float *pt)
{
    ActorQ q; memset(&q, 0, sizeof q); q.owner = owner; q.best = 2; memcpy(q.o, pt, 12);
    if (!g_rel || !owner || !rd_mem(owner + g_ownerPl, &q.pl, 1)) return NULL;
    actor_walk(unit_at_cb, &q);
    return q.hit;
}
static int is_actor_cb(const uint8_t *e, void *ctx) { return e == ((ActorQ *)ctx)->hit; }
static int is_actor(const uint8_t *e) { ActorQ q; memset(&q, 0, sizeof q); q.hit = e; return e && actor_walk(is_actor_cb, &q); }

/* 1.1.15, direct control: the engine's cursor point (float3 weapon+g_tgtCurOff while mode == 1), so a wall between the
   firer and the cursor does not become the target. 0 = the first thing on the sight line is the target as before (it is
   at the cursor, or it is the unit the cursor is on), 1 = unit standing at the cursor, 2 = the cursor point */
static int burrow_cursor(const uint8_t *weapon, const uint8_t *owner, const double *aim, void **ent, float *ep, char *name, size_t nn)
{
    int mode = 0, type = 0; float cp[3], op[3], hp[3]; uint8_t *beg = NULL, *end = NULL; void *first = NULL;
    if (!g_burrowCover || !g_tgtCurOff || !owner || !rd_mem(weapon + g_tgtModeOff, &mode, 4) || mode != 1 ||
        !rd_mem(weapon + g_tgtCurOff, cp, 12) || !rd_mem(owner + ENT_POS, op, 12)) return 0;
    if (!(fabs(cp[0]) < 1e7 && fabs(cp[1]) < 1e7 && fabs(cp[2]) < 1e7)) return 0;
    if (cp[0] == 0 && cp[1] == 0 && cp[2] == 0) return 0;                                /* never set */
    double ax = aim[0] - op[0], ay = aim[1] - op[1], bx = (double)cp[0] - op[0], by = (double)cp[1] - op[1];
    double la = sqrt(ax*ax + ay*ay), lb = sqrt(bx*bx + by*by), gx = aim[0] - cp[0], gy = aim[1] - cp[1], gap = sqrt(gx*gx + gy*gy);
    if (gap <= 20 || la < 1 || lb < 1 || ax*bx + ay*by < 0.985 * la * lb) return 0;      /* same spot, or still turning (10 degrees) */
    if (gap <= 160 && rd_mem(g_hitVec, &beg, 8) && rd_mem(g_hitVec + 8, &end, 8) && beg && end > beg && rd_mem(beg, &type, 4) && type != 1 &&
        rd_mem(beg + 8, hp, 12) && rd_mem(beg + 0x18, &first, 8) && first != owner && is_actor(first)) return 0;
    const uint8_t *u = unit_at(owner, cp);
    if (g_burrowLog > 0) logf_("burrow cursor: %.1f %.1f %.1f, first thing on the line %.0f units %s it", cp[0], cp[1], cp[2], gap, la < lb ? "before" : "past");
    if (u && rtti_name(u, name, nn) && rd_mem(u + ENT_POS, ep, 12)) { *ent = (void *)u; return 1; }
    memcpy(ep, cp, 12);
    return 2;
}

static int is_burrow_stuff(const uint8_t *stuff)
{
    return g_tqRun && g_burrowExplode && g_burrowTagLen && stuff && stuff_has_tag_n(stuff, g_burrowTag, g_burrowTagLen);
}

/* ---- 1.1.23: the unit the gunner wants ------------------------------------------------- */
/* The sight line starts at the launcher and follows its real direction. In direct control it runs a little beside the
   crosshair: near the edge of a vehicle the lock fell on the bare point, and a tree in between became the lock, for an
   ordered shot too. Now the unit under the crosshair, or the ordered one, is the lock when the sight line meets
   something else.
   Direct control keeps no unit, only a point: the engine's crosshair pick puts its hit on the unit's volume into the
   weapon's target record (type 2), and that record reaches every machine of a hosted game. So the unit is looked up:
   segment queries through the point along the line of fire, up / down and across, each both ways, with the flags of the
   engine's own sight trace (entities, no men, nothing linked to the firer, the volumes that stop bullets, no terrain).
   The query reports every volume it enters, so the two ways give where a volume begins and ends on the line.
   1.1.25: the crosshair pick does see men, and it lands on the ground beside a vehicle: both stay as they were before
   1.1.23, the vehicle next to them is not what the gunner aims at. */
#define UC_REACH  250.0       /* half length of a segment (units) */
#define UC_TOL     25.0       /* the point may be this far outside the unit: in a hosted game it drives on while the command is on its way */
#define UC_ON       0.5       /* this close to a face the point is on it */
#define UC_MAN     10.0       /* this close to a man the crosshair is on him, unless the unit is closer (he walks on as well) */
#define UC_GROUND   2.0       /* this close to the terrain the crosshair is on the ground */
#define UC_DEEP    30.0       /* the round is sent this far into the volume (to its middle if it is thinner), so it meets
                                 it from wherever the launcher is: the pick comes from the camera */
#define UC_SPOT     3.0       /* the same for the very spot under the crosshair */
#define UC_MAX     96
typedef struct { void *e, *v; double lo, hi, gap, edge; int has; } UcVol;   /* gap = the point is this far outside, edge = this far from the nearest face */
static int g_lockWant = 1;      /* ini LockIntended */
static int g_sightFlags;        /* the sight trace's query flags; 0 = not found: the lock is what the sight line meets, as before */
#define UC_NOMEN   0x200      /* query flag: nothing with the prop "creature" (men, Terminators, Ogryns, daemons, energy shields) */
#define UC_NOITEM  0x800      /* query flag: nothing that is carried (a worn shield, a gun in the hand) */
#define UC_SOLID   0x40000    /* query flag: a wall is solid at its openings too. The engine looks for the far side of an opening
                                 without an end check (game exe+0xA42CF7): a line that grazes the rim of a round one could read past
                                 its list. Our lines never go there */
#define UC_FLAGS   (g_sightFlags | UC_SOLID)
static char (*g_hasProp)(const void *entity, const void *prop);      /* the engine's own test behind UC_NOMEN: the entity's def has this prop */
static const void *g_creature;                                       /* its string "creature" */

/* GetAimPoint: mov edx,106E02h = the flags of its trace, handed to the segment query as they are. Checked with it: what
   makes an entity a unit (the query's "units only" flag: bt edx,8 ; jae ; test byte [rbx+30h],2), that flag bit 14
   means the volumes that stop bullets (bt eax,0Eh ; jae ; test byte [r10],20h), and the flags above (test [rdi],200h ; je ;
   lea rdx,"creature" ; mov rcx,rbx ; call has prop / test [rcx+10h],40000h ; jne). 1.069 game exe+0x8329A5 / 0xA410D5 /
   0xA41208 / 0xA41070 / 0xA41390, editor exe+0x6AD8E7 / 0x8C091A / 0x8C0A48 / 0x8C08A1 / 0x8C0BD0, server exe+0x645535 /
   0x852F75 / 0x8530A8 / 0x852F10 / 0x853230 */
static int find_sight_flags(void)
{
    static const uint8_t men[] = { 0xF7, 0x07, 0x00, 0x02, 0x00, 0x00, 0x74 }, solid[] = { 0xF7, 0x41, 0x10, 0x00, 0x00, 0x04, 0x00, 0x0F, 0x85 };
    int nu = 0, nv = 0, nf = 0, nc = 0, ns = 0; uint32_t flags = 0;
    uint8_t *ap = (uint8_t *)g_getAimPoint, *lim = g_text.p + g_text.n - 0x20;
    g_sightFlags = 0;
    for (uint8_t *p = g_text.p; p < lim; p++) {
        if (p[0] == 0xF7) {
            ns += !memcmp(p, solid, sizeof solid);
            if (!memcmp(p, men, sizeof men) && !memcmp(p + 8, "\x48\x8D\x15", 3) && !memcmp(p + 15, "\x48\x8B\xCB\xE8", 4)) {
                nc++;
                g_creature = p + 15 + *(int32_t *)(p + 11);
                g_hasProp = (char (*)(const void *, const void *))(p + 23 + *(int32_t *)(p + 19));
            }
            continue;
        }
        if (p[0] != 0x0F || p[1] != 0xBA || p[4] != 0x73) continue;
        nu += p[2] == 0xE2 && p[3] == 8 && p[6] == 0xF6 && p[7] == 0x43 && p[8] == ENT_KIND && p[9] == 2;
        nv += p[2] == 0xE0 && p[3] == 14 && p[6] == 0x41 && p[7] == 0xF6 && p[8] == 2 && p[9] == 0x20;
    }
    for (uint8_t *p = ap; p < ap + 0x240 && p < lim; p++)
        if (p[0] == 0xBA && (*(uint32_t *)(p + 1) & 0xFF006003u) == 0x6002) { flags = *(uint32_t *)(p + 1); nf++; }
    if (!g_tqRun || nu != 1 || nv != 1 || nf != 1 || nc != 1 || ns != 1 || !in_text((uint8_t *)g_hasProp)) {
        logf_("sight trace: query %s, flags %d, unit test %d, volume test %d, men %d, openings %d matches", g_tqRun ? "found" : "missing", nf, nu, nv, nc, ns);
        return 0;
    }
    g_sightFlags = (int)flags;
    return 1;
}

static int uc_finite(const float *p) { return fabs(p[0]) < 1e7 && fabs(p[1]) < 1e7 && fabs(p[2]) < 1e7; }

/* one segment through p along d (back = the other way): where each volume begins, measured from p along d. The query's
   record: +0 int type (4 = entity volume), +4 float distance, +0x18 entity*, +0x20 volume*; a volume the segment starts
   in is reported at the start */
static int uc_line(const uint8_t *owner, const float *p, const double *d, int back, int fl, UcVol *t, int n)
{
    __attribute__((aligned(16))) uint8_t ctx[0x100];
    uint8_t *vec[3] = { NULL, NULL, NULL };
    float from[3], to[3];
    for (int i = 0; i < 3; i++) { double r = back ? -UC_REACH * d[i] : UC_REACH * d[i]; from[i] = (float)(p[i] - r); to[i] = (float)(p[i] + r); }
    memset(ctx, 0, sizeof ctx);
    g_tqInit(ctx, fl, (void *)owner, -1);
    g_tqSeg(ctx, from, to);
    if (g_tqRun(ctx, vec) && vec[0] && vec[1] > vec[0] && (size_t)(vec[1] - vec[0]) <= 0x48 * 4096)
        for (uint8_t *r = vec[0]; r + 0x48 <= vec[1]; r += 0x48) {
            int type, k = 0; float dist; void *e, *v;
            memcpy(&type, r, 4); memcpy(&dist, r + 4, 4); memcpy(&e, r + 0x18, 8); memcpy(&v, r + 0x20, 8);
            if (type != 4 || !e || !v || e == owner || !(fabs(dist) <= 2 * UC_REACH)) continue;
            double s = back ? UC_REACH - dist : dist - UC_REACH;
            while (k < n && t[k].v != v) k++;
            if (k == n) { if (n == UC_MAX) continue; memset(&t[n], 0, sizeof t[n]); t[n].e = e; t[n].v = v; t[n].gap = t[n].edge = 1e9; n++; }
            if (!back) { if (!(t[k].has & 1) || s < t[k].lo) t[k].lo = s; t[k].has |= 1; }
            else { if (!(t[k].has & 2) || s > t[k].hi) t[k].hi = s; t[k].has |= 2; }
        }
    eng_free_vec(vec);
    eng_free_vec((uint8_t **)(ctx + 0x90));
    return n;
}

/* the three lines: from the firer (op) through p, up / down, across */
static void uc_axes(const float *p, const float *op, double d[3][3])
{
    for (int i = 0; i < 3; i++) { d[0][i] = (double)p[i] - op[i]; d[1][i] = i == 2; d[2][i] = 0; }
    if (vnorm(d[0]) < 1e-6) { d[0][0] = 1; d[0][1] = d[0][2] = 0; }
    d[2][0] = -d[0][1]; d[2][1] = d[0][0];
    if (vnorm(d[2]) < 1e-6) { d[2][0] = 1; d[2][1] = 0; }
}

/* the volumes on the lines through p (from line `first` on) and how far p is from each; returns their number */
static int uc_scan(const uint8_t *owner, const float *p, const double d[3][3], int first, int fl, UcVol *t)
{
    int n = 0;
    for (int a = first; a < 3; a++) {
        n = uc_line(owner, p, d[a], 0, fl, t, n);
        n = uc_line(owner, p, d[a], 1, fl, t, n);
        for (int k = 0; k < n; k++) {
            if (!t[k].has) continue;                    /* found one way only: that face counts */
            double lo = t[k].has & 1 ? t[k].lo : t[k].hi, hi = t[k].has & 2 ? t[k].hi : t[k].lo;
            double g = lo > 0 ? lo : hi < 0 ? -hi : 0, e = fabs(lo) < fabs(hi) ? fabs(lo) : fabs(hi);
            if (g < t[k].gap) t[k].gap = g;
            if (e < t[k].edge) t[k].edge = e;
            t[k].has = 0;
        }
    }
    return n;
}

/* moves p into the volume v, line by line (the first two again: they may have passed it before the other moves) */
static int uc_into(const uint8_t *owner, const void *v, const double d[3][3], double deep, float *p)
{
    int ok = 0;
    for (int a = 0; a < 5; a++) {
        UcVol t[UC_MAX];
        int n = uc_line(owner, p, d[a % 3], 0, UC_FLAGS, t, 0);
        n = uc_line(owner, p, d[a % 3], 1, UC_FLAGS, t, n);
        for (int k = 0; k < n; k++) {
            if (t[k].v != v || t[k].has != 3 || t[k].hi < t[k].lo) continue;
            double m = (t[k].hi - t[k].lo) / 2, in = m < deep ? m : deep, lo = t[k].lo + in, hi = t[k].hi - in, s = lo > 0 ? lo : hi < 0 ? hi : 0;
            for (int i = 0; i < 3; i++) p[i] = (float)(p[i] + d[a % 3][i] * s);
            ok = 1;
        }
    }
    return ok;
}

/* p = a point well inside the volume of e next to it; 0 = none within tol */
static int uc_on(const uint8_t *owner, const void *e, const float *op, double tol, float *p)
{
    double d[3][3]; UcVol t[UC_MAX]; int b = -1;
    uc_axes(p, op, d);
    int n = uc_scan(owner, p, d, 0, UC_FLAGS, t);
    for (int k = 0; k < n; k++)
        if (t[k].e == e && t[k].gap <= tol && (b < 0 || t[k].gap < t[b].gap || (t[k].gap == t[b].gap && t[k].edge < t[b].edge))) b = k;
    return b >= 0 && uc_into(owner, t[b].v, d, UC_DEEP, p);
}

/* what e belongs to, up the links (see find_linked): a crewman to his vehicle, a shield to the man who has it; NULL = linked,
   but to what cannot be read */
static uint32_t g_linkFlagOff, g_linkOff, g_linkEntOff;
static const uint8_t *link_root(const uint8_t *e)
{
    for (int i = 0; i < 6; i++) {
        uint8_t *link = NULL, *up = NULL; uint32_t fl = 0; char cls[96];
        if (!rd_mem(e + ENT_FLAGS, &fl, 4)) return NULL;
        if (!((fl >> 28) & 1)) return e;
        if (!g_linkOff || !rd_mem(e + g_linkOff, &link, 8) || !link || !rd_mem(link + g_linkEntOff, &up, 8) || !up || up == e ||
            !rtti_name(up, cls, sizeof cls)) return NULL;
        e = up;
    }
    return NULL;
}

/* how far p is from the nearest face of a man (or Terminator, Ogryn, daemon) it is on, his shield and gun included; 1e9 =
   on none. The sight trace skips them. One aboard something does not count: his vehicle or gun is meant */
static double uc_man(const uint8_t *owner, const float *p, const double d[3][3])
{
    UcVol m[UC_MAX]; double best = 1e9;
    int n = uc_scan(owner, p, d, 0, UC_FLAGS & ~(UC_NOMEN | UC_NOITEM), m);
    for (int k = 0; k < n; k++) {
        const uint8_t *r;
        if (m[k].gap <= UC_MAN && m[k].edge < best && (r = link_root(m[k].e)) && g_hasProp(r, g_creature)) best = m[k].edge;
    }
    return best;
}

static int own_side(const uint8_t *owner, const void *e) { uint8_t pl = 0; return g_lockRel && rd_mem(owner + g_ownerPl, &pl, 1) && g_lockRel(&pl, e, 0) == 2; }

/* 1 = the unit under the crosshair (direct control), 2 = the ordered entity (record type 1, for a part of it too; type 3 =
   entity and a point on the ground, only from an ammo rule with {ground}), 0 = none, or the one the sight line met (cur);
   wp = the point to steer at (for 1 there are up to three, l->way: see lock_way). Direct control = mode 1 with a type 2
   point; the engine's air attack order stores the same with a point ahead of the aircraft (no aircraft has a lock_on
   weapon). Guarded reads, called inside the engine's own shot like lock_target */
static int lock_wanted(const uint8_t *weapon, const uint8_t *owner, const void *cur, void **ent, float *wp, Lock *l, char *name, size_t nn)
{
    int mode = 0, type = 0, n = 0, u = -1, o = -1; float op[3], p[3]; void *e = NULL;
    if (!g_lockWant || !g_sightFlags || !g_tgtOff || !owner || !rd_mem(weapon + g_tgtModeOff, &mode, 4) ||
        !rd_mem(weapon + g_tgtOff + 8, &type, 4) || !rd_mem(owner + ENT_POS, op, 12) || !uc_finite(op)) return 0;
    if (type == 1 || type == 3) {
        float c[3]; double ap[3]; uint8_t *aimer = NULL;
        if (!rd_mem(weapon + g_tgtOff + 0x18, &e, 8) || !e || e == owner || e == cur || !rtti_name(e, name, nn) ||
            !rd_mem((uint8_t *)e + ENT_POS, c, 12) || !uc_finite(c)) return 0;
        ent_vol_centre(e, c);
        *ent = e;
        if (rd_mem(weapon + g_aimerOff, &aimer, 8) && aimer && rd_mem(aimer + g_aimTargetOff, ap, 24)) {       /* the gunner's own aim point, if it is on it */
            for (int i = 0; i < 3; i++) wp[i] = (float)ap[i];
            if (uc_finite(wp) && uc_on(owner, e, op, UC_TOL, wp)) return 2;
        }
        memcpy(wp, c, 12);
        if (!uc_on(owner, e, op, 1e9, wp)) memcpy(wp, c, 12);
        return 2;
    }
    if (mode != 1 || type != 2 || !rd_mem(weapon + g_tgtOff + 0xC, p, 12) || !uc_finite(p) || (p[0] == 0 && p[1] == 0 && p[2] == 0)) return 0;
    /* the point itself, then behind and below it: it lies on a face, and beside a unit that drove on the lines along that
       face would miss. Being near is only enough for the others: a unit of the own side counts when the point is on it */
    static const double more[5][2] = { { 0, 0 }, { 12, 0 }, { 0, -8 }, { 12, -8 }, { 25, -8 } };
    double d[3][3], man = 1e9; UcVol t[UC_MAX]; float at[3], gz = 0; int q = 0; const char *on = NULL;
    int ground = ground_z(p[0], p[1], p[2], &gz) && fabs((double)p[2] - gz) <= UC_GROUND;
    uc_axes(p, op, d);
    do {
        for (int i = 0; i < 3; i++) at[i] = (float)(p[i] + d[0][i] * more[q][0] + d[1][i] * more[q][1]);
        n = uc_scan(owner, at, d, more[q][0] > 0, UC_FLAGS, t);
        for (int k = 0; k < n; k++) {
            uint8_t kind = 0;
            if (rd_mem((uint8_t *)t[k].e + ENT_KIND, &kind, 1) && (kind & 2)) {
                if (t[k].gap <= UC_TOL && (u < 0 || t[k].edge < t[u].edge) && ((!q && t[k].gap <= UC_ON) || (!ground && !own_side(owner, t[k].e)))) u = k;
            } else if (!q && t[k].edge <= UC_ON && (o < 0 || t[k].edge < t[o].edge)) o = k;
        }
        if (!q) man = uc_man(owner, p, d);
    } while (++q < 5 && u < 0 && o < 0 && !ground && man > UC_REACH);
    if (man < UC_REACH && (u < 0 || man + 0.05 < t[u].edge)) on = "a man";               /* these three in front of the unit or beside it */
    else if (o >= 0 && (u < 0 || t[o].edge + UC_ON < t[u].edge)) on = "a prop";
    else if (u < 0) on = ground ? "the ground" : "no unit";
    if (g_lockLog > 0) {
        if (!on) logf_("crosshair: %.1f %.1f %.1f, on a unit (%.1f outside it, %.1f from its face, seen from %.0f units off; %d volumes near)", p[0], p[1], p[2], t[u].gap, t[u].edge, hypot(more[q-1][0], more[q-1][1]), n);
        else logf_("crosshair: %.1f %.1f %.1f, on %s (%d volumes near)", p[0], p[1], p[2], on, n);
    }
    if (on) return 0;
    e = t[u].e;
    if (e == cur || !rtti_name(e, name, nn)) return 0;
    l->ways = ent_vol_centre(e, l->way[0]) && uc_on(owner, e, op, 1e9, l->way[0]);
    memcpy(l->way[l->ways], at, 12); uc_into(owner, t[u].v, d, UC_DEEP, l->way[l->ways]);
    memcpy(wp, l->way[l->ways++], 12);
    memcpy(l->way[l->ways], at, 12); uc_into(owner, t[u].v, d, UC_SPOT, l->way[l->ways++]);
    *ent = e;
    return 1;
}

/* 1.1.24: the crosshair says which unit; the point under it is often the edge of it (the camera looks down on the near
   side, where a thin plate may stand), and a round that drifts a little passes by. So the round goes for the middle of
   the unit; when something covers that (terrain counts too) for the part under the crosshair, a turret behind a wall; else
   for the very spot. Covered = something else comes first on the straight line from the muzzle. Called inside the
   engine's own Launch, l->origin = the muzzle */
static int way_clear(const Lock *l, const uint8_t *owner, const float *to)
{
    __attribute__((aligned(16))) uint8_t ctx[0x100];
    uint8_t *vec[3] = { NULL, NULL, NULL };
    double own = 1e9, other = 1e9;
    memset(ctx, 0, sizeof ctx);
    g_tqInit(ctx, UC_FLAGS | 1, (void *)owner, -1);
    g_tqSeg(ctx, l->origin, to);
    if (g_tqRun(ctx, vec) && vec[0] && vec[1] > vec[0] && (size_t)(vec[1] - vec[0]) <= 0x48 * 4096)
        for (uint8_t *r = vec[0]; r + 0x48 <= vec[1]; r += 0x48) {
            int type; float dist; void *e;
            memcpy(&type, r, 4); memcpy(&dist, r + 4, 4); memcpy(&e, r + 0x18, 8);
            if (type == 2 || !(dist >= 0)) continue;                                      /* water */
            if (type != 1 && e == l->ent) { if (dist < own) own = dist; } else if (dist < other) other = dist;
        }
    eng_free_vec(vec);
    eng_free_vec((uint8_t **)(ctx + 0x90));
    return own < 1e9 && own <= other;
}
static void lock_way(Lock *l, const uint8_t *owner)
{
    int k = 0;
    while (k < l->ways && !way_clear(l, owner, l->way[k])) k++;
    if (k < l->ways) for (int i = 0; i < 3; i++) { l->off[i] += l->way[k][i] - l->point[i]; l->point[i] = l->way[k][i]; }
    if (g_lockLog > 0) logf_("lock: steers at %s, %.1f %.1f %.1f", k == l->ways ? "the part under the crosshair (it is covered)" : k == l->ways - 1 ? "the spot under the crosshair" :
                             k == l->ways - 2 ? "the part under the crosshair" : "the middle of it", l->point[0], l->point[1], l->point[2]);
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
    const uint8_t *wstuff119 = NULL;
    int burrow = rd_mem(weapon + g_stuffOff, &wstuff119, 8) && is_burrow_stuff(wstuff119), order = 0, cursor = 0;
    double aimOrd[3];
    if (burrow) {
        void *cand = NULL; float ep[3];
        order = burrow_order(weapon, owner, aim, &cand, ep, name, sizeof name);
        if (!order) order = cursor = burrow_cursor(weapon, owner, aim, &cand, ep, name, sizeof name);
        if (order == 1) {
            g_pending.ent = cand;
            rd_mem(cand, &g_pending.entVt, 8);
            for (int i = 0; i < 3; i++) g_pending.off[i] = 0;
        }
        if (order) { for (int i = 0; i < 3; i++) { g_pending.point[i] = ep[i]; aimOrd[i] = ep[i]; } aim = aimOrd; }
    }
    /* hit record (0x48 bytes, engine readers: cmp [rec],1 / cmp [rec],4 / movss [rec+4] / entity flags via
       [[rec+0x18]+0x30]): +0 int type (1 = terrain: material looked up at the point; 4 = entity volume),
       +4 float distance, +8 float3 point, +0x18 entity* */
    if (!order && beg && end > beg) {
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
    if (!order && !g_pending.ent && g_tgtOff) {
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
    /* 1.1.23: the gunner's own target when the sight line met something else (see lock_wanted). 1.1.25: or nothing; until then
       the round of an ordered shot kept the distance between the line and the unit for its whole flight, and as the launcher
       aims ahead of a driving unit it passed in front of it. Another unit in the line of fire keeps the lock of an ordered
       shot, and in direct control when the crosshair is more than 10 degrees off (the launcher is still turning) or, for an
       air-only weapon, on no aircraft */
    int wanted = 0; char met[160] = ""; double aimWant[3];
    if (!burrow) {
        void *want = NULL; const uint8_t *cur = ordered ? NULL : g_pending.ent; float wp[3], ep[3], op[3]; char wname[96] = ""; uint8_t kOld = 0;
        wanted = lock_wanted(weapon, owner, cur, &want, wp, &g_pending, wname, sizeof wname);
        if (wanted && cur && rd_mem(cur + ENT_KIND, &kOld, 1) && (kOld & 2)) {
            if (wanted == 2 || !rd_mem(owner + ENT_POS, op, 12)) wanted = 0;
            else {
                double ax = aim[0] - op[0], ay = aim[1] - op[1], bx = (double)wp[0] - op[0], by = (double)wp[1] - op[1];
                if (ax*bx + ay*by < 0.985 * sqrt(ax*ax + ay*ay) * sqrt(bx*bx + by*by)) wanted = 0;
                else if (g_airLockTagLen && wstuff119 && stuff_has_tag_n(wstuff119, g_airLockTag, g_airLockTagLen) && ent_is_air(cur) && !ent_is_air(want)) wanted = 0;
            }
        }
        if (wanted && rd_mem((uint8_t *)want + ENT_POS, ep, 12)) {
            snprintf(met, sizeof met, "; the sight line met %s, aim point %.1f %.1f %.1f", cur ? name : "nothing", aim[0], aim[1], aim[2]);
            g_pending.ent = want;
            rd_mem(want, &g_pending.entVt, 8);
            for (int i = 0; i < 3; i++) { g_pending.point[i] = wp[i]; g_pending.off[i] = wp[i] - ep[i]; aimWant[i] = wp[i]; }
            aim = aimWant;
            memcpy(name, wname, sizeof name);
            ordered = 0;
        } else wanted = 0;
        if (!wanted) g_pending.ways = 0;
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
    /* 1.1.9: burrow weapon (a lock_on tag on it is ignored). Aimed at a unit it goes to the unit's centre and rises there;
       1.1.13: guided (follows the unit) with a friendly man near the firer, else it goes to where the unit stood */
    if (burrow) {
        g_pending.burrow = 1; g_pending.fuse = 0;
        int helper = g_burrowHelper <= 0 || man_near(owner, g_burrowHelper);
        int unit = g_pending.ent != NULL;
        g_pending.unit = g_pending.ent;
        if (unit && g_burrowRise) {
            g_pending.riseOk = 1;
            for (int i = 0; i < 3; i++) { g_pending.point[i] -= g_pending.off[i]; g_pending.off[i] = 0; }
        }
        g_pending.guided = unit && helper;
        if (!g_pending.guided) g_pending.ent = NULL;
        if (g_burrowLog > 0)
            logf_("burrow: %s%s, %s, target point %.1f %.1f %.1f", unit ? name : "ground point", cursor ? " (at the cursor)" : order ? " (ordered)" : " (under the sight)",
                  g_pending.guided ? "guided: follows it" : helper ? "fixed point" : "nobody near the firer: fixed point",
                  g_pending.point[0], g_pending.point[1], g_pending.point[2]);
    }
    g_pendingLock = 1;
    if (g_lockLog > 0) {
        g_lockLog--;
        if (g_pending.fuse) logf_("lock_air: the lock below is not an aircraft, the round blows up %d ms after launch", g_airFuseMs);
        int type = -1; if (beg && end > beg) rd_mem(beg, &type, 4);
        logf_("lock: %s%s%s at %.1f %.1f %.1f (%d hit records, first type %d%s)", g_pending.ent ? name : "ground point",
              wanted == 1 ? " (under the crosshair)" : ordered || wanted ? " (order target)" : "", g_pending.useVol ? " (volume centre)" : "",
              g_pending.point[0], g_pending.point[1], g_pending.point[2], (beg && end > beg) ? (int)((end - beg) / 0x48) : 0, type, met);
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
    if (!g_on || !stuff || !aimer || !(has_lock_tag(stuff) || is_burrow_stuff(stuff)) ||
        (!g_allowNet && g_isNetGame && g_isNetGame()))
        return g_spawnBulletOrig(shooter, syncIdx, zero, dir);
    double aim[3];
    aim_point_raycast(weapon, aimer, aim);
    lock_target(weapon, aim);
    char r = g_spawnBulletOrig(shooter, syncIdx, zero, dir);
    g_pendingLock = 0;
    if (g_pending.fuse) fire_event(&g_evAir, g_airEvent, g_pendingOwner);     /* 1.1.8 */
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
    if (l->ways && l->ent) lock_way(l, g_pendingOwner);                       /* 1.1.24 */
}

/* 1.1.13: the targeted unit still exists and stands over the hole (its origin within 5 m of it) */
static int burrow_unit_over(const Lock *l, double x, double y)
{
    const void *vt = NULL; float ep[3];
    if (!l->unit || !rd_mem(l->unit, &vt, 8) || vt != l->entVt || !rd_mem((const uint8_t *)l->unit + ENT_POS, ep, 12)) return 0;
    return (ep[0] - x) * (ep[0] - x) + (ep[1] - y) * (ep[1] - y) <= 100.0 * 100.0;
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
static char steered_step(Lock *l, uint8_t *b, int *neutral)
{
    float *v = (float *)(b + BUL_VEL), *pos = (float *)(b + BUL_POS);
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
    *neutral = aimTarget != NULL;
    return alive;
}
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

    int neutral = 0;
    char alive = steered_step(l, b, &neutral);
    if (l->ticks++ == 0 && g_lockLog > 0)
        logf_("lock tick: dll steering (turn %d deg/s%s, %s), target %.1f %.1f %.1f, bullet at %.1f %.1f %.1f", l->turnN > 0 ? l->turnN : (int)g_lockTurn,
              l->lead ? ", lead" : "", neutral ? "engine turn neutralised" : "closed form rebased", tp[0], tp[1], tp[2], pos[0], pos[1], pos[2]);
    if (!alive || (*(uint16_t *)(b + BUL_FLAGS) & (BF_ENDED | BF_HOLD))) {     /* 1.1.16: was 0x400: on a client every lock ended after one tick */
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

/* ---- 1.1.21: dazzler ------------------------------------------------------------------- */
/* A unit that carries the script tag DazzleTag throws locked rounds off. The mod's script owns the tag (part fitted,
   crew aboard, not knocked out); the dll only looks at it while a locked round is within DazzleRange of the unit.
   The round then flies a bend the dll steers (same engine step as turn_<N>): sideways and a little up, away from the
   side the unit is on or moves to, sharp enough to aim DazzleMiss units beside its centre (closer when fired from under
   about 50 m); once it is past and going away it noses down and hits the ground behind the unit. It never takes the lock up again. Fired from so close that
   DZ_TURN_MAX is not enough, it still hits.
   dz_plan() / dz_step() are plain math on their arguments and the lock (no clock), so the offline test flies these very
   functions. A hosted game is not lockstep: the server's round counts, and each player's copy has its own lock point and
   muzzle. 1.1.22: there the side comes from the shot's id, so with more than 30 m to go all copies bend the same way. */

/* the vehicle a man is aboard: {if linked} condition eval (eCondition_Linked vtable slot 1), same finder as GEM Overcharge:
   bit 28 of [entity+0x1C0] = linked, [entity+0x560] -> link, [link+8] = the entity he is linked to */
static int find_linked(void)
{
    g_linkFlagOff = g_linkOff = g_linkEntOff = 0;
    uint8_t *vt = find_vtable(".?AUeCondition_Linked@Interaction@@");
    if (!vt) { logf_("linked: vftable not found"); return 0; }
    uint8_t *f = vt_slot_orig(vt, 1, "linked");
    if (!in_text(f)) { logf_("linked: eval not in .text"); return 0; }
    uint8_t *p = NULL; uint32_t flag = 0;
    for (uint8_t *s = f; s < f + 0x80 && !p; s++) {
        const uint8_t *t = s + (s[0] == 0x41);
        if (t[0] != 0x8B || (t[1] & 0xF8) != 0x80 || (t[1] & 7) == 4) continue;
        if (!memcmp(t + 6, "\xC1\xE8\x1C", 3)) { p = s; flag = *(uint32_t *)(t + 2); }
    }
    if (p) for (uint8_t *s = p + 9; s < p + 0x80; s++) {
        if ((s[0] != 0x48 && s[0] != 0x49) || s[1] != 0x8B || (s[2] & 0xC0) != 0x80 || (s[2] & 7) == 4) continue;
        if (s[7] == 0x48 && s[8] == 0x8B && (s[9] & 0xC0) == 0x40 && (s[9] & 7) != 4 && s[10] <= 0x20) {
            uint32_t off = *(uint32_t *)(s + 3);
            if (flag < 0x100 || flag > 0x400 || off < 0x400 || off > 0x1000) break;
            g_linkFlagOff = flag; g_linkOff = off; g_linkEntOff = s[10];
            logf_("linked: flag [entity+0x%X] bit 28, link [entity+0x%X] -> entity +0x%X", flag, off, g_linkEntOff);
            return 1;
        }
    }
    logf_("linked: code not recognised");
    return 0;
}

/* the unit whose dazzler meets this lock: the locked unit or the vehicle the locked man is aboard; NULL = none.
   Called in the bullet tick, after lock_target_pos() has checked the locked entity; guarded reads only */
static void *dazzler_of(const Lock *l)
{
    const char (*tag)[48] = (const char (*)[48])g_dazzleTag;
    if (ent_has_tag(l->ent, tag, 1)) return l->ent;
    const uint8_t *e = l->ent; uint8_t *link = NULL, *veh = NULL; uint32_t fl = 0; char cls[96];
    if (!g_linkOff || !rd_mem(e + g_linkFlagOff, &fl, 4) || !((fl >> 28) & 1) || !rd_mem(e + g_linkOff, &link, 8) || !link ||
        !rd_mem(link + g_linkEntOff, &veh, 8) || !veh || veh == e || !rtti_name(veh, cls, sizeof cls)) return NULL;
    return ent_has_tag(veh, tag, 1) ? veh : NULL;
}

/* p, v = the round (units, units per ms), c, cv = the unit's centre and velocity, seed = picks the side when nothing
   else does; shared = the seed is the same on every machine and picks it whenever there is room. Out: v0 = its course, away = where to (at right angles to it), turn = deg/s. 0 = it is not coming at the unit */
static int dz_plan(const double p[3], const double v[3], const double c[3], const double cv[3], uint64_t seed, int shared, double miss, double minTurn,
                   double v0[3], double away[3], double *turn)
{
    double s = sqrt(gd_dot(v, v)), r[3];
    if (s < 1e-9) return 0;
    for (int i = 0; i < 3; i++) { v0[i] = v[i] / s; r[i] = c[i] - p[i]; }
    double along = gd_dot(r, v0);
    if (along <= 0) return 0;
    double side[3] = { -v0[1], v0[0], 0 }, h = sqrt(side[0]*side[0] + side[1]*side[1]);
    if (h < 0.05) {                                         /* straight up or down: any side will do */
        side[0] = 1 - v0[0]*v0[0]; side[1] = -v0[0]*v0[1]; side[2] = -v0[0]*v0[2];
        h = sqrt(gd_dot(side, side));
    }
    for (int i = 0; i < 3; i++) side[i] /= h;
    double up[3] = { v0[1]*side[2] - v0[2]*side[1], v0[2]*side[0] - v0[0]*side[2], v0[0]*side[1] - v0[1]*side[0] };
    double tgo = along / s;
    double q = gd_dot(r, side) + gd_dot(cv, side) * tgo;    /* where the unit will be, seen from the old course */
    if (shared && along > DZ_ROOM) q = 0;
    double sg = q > 5.0 ? -1.0 : q < -5.0 ? 1.0 : (seed & 1) ? 1.0 : -1.0;
    double ca = cos(DZ_CLIMB * GD_DEG), sa = sin(DZ_CLIMB * GD_DEG);
    for (int i = 0; i < 3; i++) away[i] = sg * side[i] * ca + up[i] * sa;
    double need = miss + gd_dot(r, away) + gd_dot(cv, away) * tgo;
    if (need < miss * 0.5) need = miss * 0.5;
    double w = 1.25 * 2.0 * s * need / (along * along + need * need) * 1000.0 / GD_DEG;     /* the arc through that point */
    *turn = w < minTurn ? minTurn : w > DZ_TURN_MAX ? DZ_TURN_MAX : w;
    return 1;
}

/* one tick: turns v (its length stays). dist = distance to the unit's centre, for the log */
static void dz_step(Lock *l, const double p[3], double v[3], const double c[3], int ms, double miss, double *dist)
{
    double r[3] = { c[0] - p[0], c[1] - p[1], c[2] - p[2] }, d = sqrt(gd_dot(r, r)), s = sqrt(gd_dot(v, v));
    *dist = d;
    if (s < 1e-9) return;
    if (l->dz == 1 && d > miss && gd_dot(r, v) <= 0) l->dz = 2;
    if (l->dz == 1) {
        l->dzBend += l->dzTurn * ms / 1000.0;
        if (l->dzBend > DZ_BEND_MAX) l->dzBend = DZ_BEND_MAX;
        double cb = cos(l->dzBend * GD_DEG), sb = sin(l->dzBend * GD_DEG);
        for (int i = 0; i < 3; i++) v[i] = s * (l->dzV0[i] * cb + l->dzAway[i] * sb);
        return;
    }
    double hx = v[0], hy = v[1], h = sqrt(hx*hx + hy*hy), pitch = atan2(v[2], h);
    if (h < 1e-6 * s) { hx = l->dzAway[0]; hy = l->dzAway[1]; h = sqrt(hx*hx + hy*hy); if (h < 1e-9) return; }
    double low = -DZ_DROP_MAX * GD_DEG, np = pitch - DZ_DROP * GD_DEG * ms / 1000.0;
    if (np < low) np = pitch < low ? pitch : low;
    v[0] = s * cos(np) * hx / h; v[1] = s * cos(np) * hy / h; v[2] = s * sin(np);
}

/* a locked round, once per tick before it flies: is it to be thrown off now? tp = its target point this tick, changed
   when the lock moves from a man to his vehicle. The unit's velocity needs two ticks, so never on a round's first one. */
static void dazzle_check(Lock *l, uint8_t *b, float *tp)
{
    float prev[3]; int have = l->dzHave;
    memcpy(prev, l->dzPrev, 12);
    memcpy(l->dzPrev, tp, 12); l->dzHave = 1;
    if (!have || !l->ent) return;
    const float *pos = (const float *)(b + BUL_POS), *v = (const float *)(b + BUL_VEL);
    double p[3], c[3], cv[3], vd[3], d2 = 0;
    for (int i = 0; i < 3; i++) { p[i] = pos[i]; vd[i] = v[i]; c[i] = (double)tp[i] - l->off[i]; d2 += (c[i] - p[i]) * (c[i] - p[i]); }
    if (d2 > g_dazzleRange * g_dazzleRange) return;
    void *u = dazzler_of(l);
    if (!u) return;
    int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
    if (ms <= 0 || ms > 1000) ms = 50;
    for (int i = 0; i < 3; i++) cv[i] = ((double)tp[i] - prev[i]) / ms;
    if (u != l->ent) {                                      /* locked on a man aboard: from now on his vehicle counts */
        float vc[3]; const void *vt = NULL;
        if (!rd_mem(u, &vt, 8) || !rd_mem((uint8_t *)u + ENT_POS, vc, 12)) return;
        l->ent = u; l->entVt = vt; l->useVol = ent_vol_centre(u, vc);
        memset(l->off, 0, sizeof l->off);
        memcpy(l->point, vc, 12); memcpy(tp, vc, 12);
        for (int i = 0; i < 3; i++) c[i] = vc[i];
    }
    uint64_t seed = mix64(bits_d(l->origin[0]) ^ mix64(bits_d(l->origin[1]) + bits_d(l->origin[2])) ^ bits_d(v[0]) ^ mix64(bits_d(v[1])));
    int id = 0; rd_mem(b + BUL_SYNC, &id, 4);               /* 1.1.22 */
    if (id) seed = mix64((uint32_t)id);
    if (!dz_plan(p, vd, c, cv, seed >> 17, id != 0, g_dazzleMiss, g_dazzleTurn, l->dzV0, l->dzAway, &l->dzTurn)) return;
    const uint8_t *ammo = NULL;
    if (rd_mem(b + BUL_AMMO, &ammo, 8)) l->atgm = stuff_has_tag(ammo, "atgm");
    l->dz = 1; l->dzBend = 0; l->dzMs = 0; l->dzNear = sqrt(d2);
    if (g_dazzleLog > 0) {
        char name[96] = ""; rtti_name(u, name, sizeof name);
        logf_("dazzler: round thrown off %.0f units from %s after %d ticks, %.0f deg/s to the %s, event \"%s\"", sqrt(d2), name, l->ticks, l->dzTurn,
              l->dzV0[0] * l->dzAway[1] - l->dzV0[1] * l->dzAway[0] > 0 ? "right" : "left", g_dazzleEvent);   /* the world is mirrored: x is left of y */
    }
    fire_event(&g_evDazzle, g_dazzleEvent, u);
}

static char quant_dazzled(Lock *l, uint8_t *b, const float *tp)
{
    int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
    if (ms <= 0 || ms > 1000) ms = 50;
    float *v = (float *)(b + BUL_VEL); const float *pos = (const float *)(b + BUL_POS);
    double p[3], vd[3], c[3], d = 0; int neutral = 0;
    for (int i = 0; i < 3; i++) { p[i] = pos[i]; vd[i] = v[i]; c[i] = (double)tp[i] - l->off[i]; }
    dz_step(l, p, vd, c, ms, g_dazzleMiss, &d);
    if (d < l->dzNear) l->dzNear = d;
    for (int i = 0; i < 3; i++) v[i] = (float)vd[i];
    char alive = steered_step(l, b, &neutral);
    l->ticks++; l->dzMs += ms;
    if (!alive || (*(uint16_t *)(b + BUL_FLAGS) & (BF_ENDED | BF_HOLD))) {
        if (g_dazzleLog > 0) {
            g_dazzleLog--;
            double x = pos[0] - c[0], y = pos[1] - c[1], z = pos[2] - c[2];
            logf_("dazzler: that round ended %d ms later, %.0f units from the unit, nearest was %.0f%s", l->dzMs, sqrt(x*x + y*y + z*z), l->dzNear,
                  neutral ? "" : " (no aimer)");
        }
        lock_drop(l);
        DriftReg *r;
        if (!alive && g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
    }
    return alive;
}

/* 1.1.10: the round's {view} entity (its mesh + {tail} fx) sits at bullet+g_viewOff and only moves when Bullet::Quant
   moves it: it writes the 3x3 matrix (row 0 = flight direction) and the position into the entity, then commits with the
   entity's virtual (entity, 3 = position + rotation, 0). The burrow tick skips Bullet::Quant, so it does the same here. */
typedef void (*ViewCommitFn)(void *view, uint32_t what, uint32_t arg);
static uint32_t g_viewOff, g_viewMat, g_viewPos, g_viewVt;
static int find_view(void)
{
    g_viewOff = 0;
    uint8_t *f = (uint8_t *)g_bulletQuant;
    uint32_t off = 0, pos = 0;
    /* mov rcx,[rdi+off] ... movsd [rcx+pos],xmm0 ... mov [rcx+pos+8],eax */
    for (uint8_t *p = f; p < f + 0xC00 && !off; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B || p[2] != 0x8F) continue;
        for (uint8_t *q = p + 7; q < p + 0x50; q++)
            if (q[0] == 0xF2 && q[1] == 0x0F && q[2] == 0x11 && q[3] == 0x41) {
                for (uint8_t *w = q + 5; w < q + 0x28; w++)
                    if (w[0] == 0x89 && w[1] == 0x41 && w[2] == q[4] + 8) { off = *(uint32_t *)(p + 3); pos = q[4]; break; }
                break;
            }
    }
    if (!off || off > 0x400) { logf_("view: write not found in Quant"); return 0; }
    /* lea rcx,[rbx+mat] ; call rotation ; lea rcx,[rbp+x] ; call commit ; lea rdx,[rsp+x] ; mov rcx,rdi ; call trace */
    for (uint8_t *p = f; p < f + 0x1400; p++) {
        if (!(p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x4B && p[4] == 0xE8 && p[9] == 0x48 && p[10] == 0x8D && p[11] == 0x4D && p[13] == 0xE8 &&
              p[18] == 0x48 && p[19] == 0x8D && p[20] == 0x54 && p[21] == 0x24 && p[23] == 0x48 && p[24] == 0x8B && p[25] == 0xCF && p[26] == 0xE8)) continue;
        if ((uint32_t)p[3] + 0x24 != pos) continue;
        uint8_t *c = p + 18 + *(int32_t *)(p + 14);
        if (!in_text(c) || !in_text(c + 0x30)) continue;
        for (uint8_t *q = c; q < c + 0x28; q++)
            if (q[0] == 0xFF && (q[1] == 0xA0 || q[1] == 0x90)) {       /* jmp / call [rax+vt] */
                uint32_t vt = *(uint32_t *)(q + 2);
                if (vt >= 0x400 || (vt & 7)) return 0;
                g_viewVt = vt; g_viewMat = p[3]; g_viewPos = pos; g_viewOff = off;
                logf_("bullet view @ +0x%X, matrix +0x%X, position +0x%X, commit vt+0x%X", off, g_viewMat, pos, vt);
                return 1;
            }
    }
    logf_("view: commit not found in Quant");
    return 0;
}

/* put the round's view at pos, facing (dx, dy) (unit length), nose down by slope dn (units down per unit forward) */
static void move_view(uint8_t *b, const float *pos, double dx, double dy, double dn)
{
    uint8_t *view = NULL, *vt = NULL, *fn = NULL;
    if (!g_viewOff || !rd_mem(b + g_viewOff, &view, 8) || !view || !rd_mem(view, &vt, 8) || !vt || !rd_mem(vt + g_viewVt, &fn, 8) || !in_text(fn)) return;
    double c = 1.0 / sqrt(1.0 + dn * dn), n = dn * c;
    float m[9] = { (float)(dx*c), (float)(dy*c), (float)-n,  (float)-dy, (float)dx, 0,  (float)(dx*n), (float)(dy*n), (float)c };
    memcpy(view + g_viewMat, m, sizeof m);
    memcpy(view + g_viewPos, pos, 12);
    ((ViewCommitFn)fn)(view, 3, 0);
}

/* 1.1.9: a burrow round. The engine's quant is not called while it tunnels: no flight, no hit test, nothing on the way
   is touched. It arcs into the ground over BurrowDive units (1.1.11), then steps straight toward the target point (x / y)
   at its launch speed and sits
   BurrowHeight above the ground there; origin stays at the muzzle, ticks = 0, velocity = this tick's step, and the dll
   moves the round's view itself (move_view). Within one step of the point (or after BurrowMaxMs) it is put
   BurrowBlastHeight above the ground and the engine's explode routine ends it (blast list + terrain event, synced).
   A round the engine itself is finishing (ended / held / relaunched) goes back to the engine.
   1.1.16: a network client's copy tunnels the same way, but it never ends itself: where the server blows the round up or
   removes it, the copy stands still (BF_HOLD, the engine's own way) until the server's command ends it. */
static char burrow_hold(Lock *l, uint8_t *b, const char *why)
{
    if (g_burrowLog > 0) { g_burrowLog--; logf_("burrow: %s after %d ms (%d ticks), this is a client's copy: waits for the server", why, l->ageMs, l->ticks); }
    *(uint16_t *)(b + BUL_FLAGS) |= BF_HOLD;
    lock_drop(l);
    return 1;
}
/* 1.1.14: the round's view is the engine's entity "bullet" (service/slicer/bullet.def, prop bullet_sound), made by the
   same builder call as a script {spawn}, so it takes script events */
static void burrow_enter(Lock *l, const uint8_t *b, float over)
{
    uint8_t *view = NULL; char name[96] = "";
    l->entered = 1;
    if (!g_viewOff || !g_burrowEnter[0] || !rd_mem(b + g_viewOff, &view, 8) || !view) return;
#ifndef GEM_TEST
    if (!rtti_name(view, name, sizeof name)) return;
#endif
    if (g_burrowLog > 0) logf_("burrow enter: nose in the ground after %d ms, centre %.1f above it, event \"%s\" on %s", l->ageMs, over, g_burrowEnter, name);
    fire_event(&g_evEnter, g_burrowEnter, view);
}

static char quant_burrow(Lock *l, uint8_t *b)
{
    DriftReg *r;
    const int client = (*(uint16_t *)(b + BUL_FLAGS) & BF_CLIENT) != 0;      /* 1.1.16 */
    if (*(uint16_t *)(b + BUL_FLAGS) & (BF_ENDED | BF_RELAUNCH | BF_HOLD)) {
        lock_drop(l);
        char alive = g_bulletQuantOrig(b);
        if (!alive && g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
        return alive;
    }
    int ms = 0; if (g_quantMs) rd_mem(g_quantMs, &ms, 4);
    if (ms <= 0 || ms > 1000) ms = 50;
    float *pos = (float *)(b + BUL_POS), *v = (float *)(b + BUL_VEL);
    if (l->rising) {                                    /* engine flies it up; hit = normal hit processing */
        if (pos[2] - l->riseZ0 > g_burrowRiseMax) {     /* nothing above: erupt on the ground */
            float gz; double ez = ground_z(pos[0], pos[1], pos[2], &gz) ? gz + g_burrowBlast : l->riseZ0;
            if (g_burrowLog > 0) { g_burrowLog--; logf_("burrow rise: nothing hit within %.0f units, erupts on the ground", g_burrowRiseMax); }
            pos[2] = (float)ez;
            memcpy(b + BUL_ORIGIN, pos, 12);
            *(int16_t *)(b + BUL_TICKS) = 0;
            if (client) return burrow_hold(l, b, "nothing above");
            lock_drop(l);
            if (g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
            g_burrowExplode(b);
            return 0;
        }
        char alive = g_bulletQuantOrig(b);
        if (alive && (*(uint16_t *)(b + BUL_FLAGS) & (BF_ENDED | BF_HOLD))) return burrow_hold(l, b, "came up into something");   /* 1.1.16: client copy */
        if (!alive) {
            if (g_burrowLog > 0) { g_burrowLog--; logf_("burrow rise: round ended by the engine at %.1f %.1f %.1f (%.1f above the start)", pos[0], pos[1], pos[2], pos[2] - l->riseZ0); }
            lock_drop(l);
            if (g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
        } else memcpy(l->origin, b + BUL_ORIGIN, 12);
        return alive;
    }
    if (l->ticks == 0) {
        double sp = sqrt((double)v[0]*v[0] + (double)v[1]*v[1] + (double)v[2]*v[2]);
        l->bSpeed = (sp > 1e-4 && sp < 1000.0) ? sp : 1.0;
        memcpy(l->start, pos, 12);
    }
    float tp[3]; lock_target_pos(l, tp);
    if (l->ticks == 0 && g_burrowMaxRange > 0) {        /* aimed at nothing / too far: erupt at BurrowMaxRange */
        double rx = (double)tp[0] - pos[0], ry = (double)tp[1] - pos[1], rd = sqrt(rx*rx + ry*ry);
        if (rd > g_burrowMaxRange + (l->riseOk ? BURROW_UNIT_SLACK : 0.0)) {
            l->ent = NULL;
            l->point[0] = (float)(pos[0] + rx / rd * g_burrowMaxRange); l->point[1] = (float)(pos[1] + ry / rd * g_burrowMaxRange); l->point[2] = pos[2];
            memcpy(tp, l->point, 12);
            l->fizzle = g_burrowFizzle && g_bulletEnd;
            if (g_burrowLog > 0) logf_("burrow: target %.0f units away, cut to BurrowMaxRange %d (%s there)", rd, g_burrowMaxRange, l->fizzle ? "removed" : "erupts");
        }
    }
    if (l->ticks == 0) {                                /* 1.1.11: dive length; longer from a high muzzle, half the way at most */
        double rx = (double)tp[0] - pos[0], ry = (double)tp[1] - pos[1], rd = sqrt(rx*rx + ry*ry);
        float g0; double drop = ground_z(pos[0], pos[1], pos[2], &g0) ? pos[2] - (g0 + g_burrowHeight) : 0;
        l->run = 0; l->dive = g_burrowDive;
        if (l->dive > 0 && drop * 1.2 > l->dive) l->dive = drop * 1.2;
        if (l->dive > rd * 0.5) l->dive = rd * 0.5;
    }
    l->ageMs += ms;
    double dx = (double)tp[0] - pos[0], dy = (double)tp[1] - pos[1], d = sqrt(dx*dx + dy*dy), step = l->bSpeed * ms;
    float gz;
    int spent = l->guided && g_burrowMaxRange > 0 && l->run > g_burrowMaxRange + BURROW_UNIT_SLACK;   /* 1.1.12: chased a unit past the range */
    if (d <= step || spent || l->ageMs >= g_burrowMaxMs) {
        double ex = d <= step ? tp[0] : pos[0], ey = d <= step ? tp[1] : pos[1];
        double ez = ground_z(ex, ey, pos[2], &gz) ? gz + g_burrowBlast : pos[2];
        if (g_burrowLog > 0) {
            g_burrowLog--;
            double sx = ex - l->start[0], sy = ey - l->start[1];
            logf_("burrow end: %s after %d ms (%d ticks, %d without ground), tunnelled %.0f units at %.2f units/ms, erupts at %.1f %.1f %.1f",
                  d <= step ? (l->fizzle ? "at max range, no target: removed" : "at the target") : spent ? "target outran it (BurrowMaxRange)" : "out of time (BurrowMaxMs)", l->ageMs, l->ticks, l->noGround, sqrt(sx*sx + sy*sy), l->bSpeed, ex, ey, ez);
        }
        if (l->riseOk && d <= step && !l->fizzle) {        /* come up under the unit, flying straight up */
            float sz = ground_z(tp[0], tp[1], pos[2], &gz) ? gz + g_burrowRiseStart : pos[2];
            pos[0] = tp[0]; pos[1] = tp[1]; pos[2] = sz;
            v[0] = 0; v[1] = 0; v[2] = (float)l->bSpeed;
            memcpy(b + BUL_ORIGIN, pos, 12);
            *(int16_t *)(b + BUL_TICKS) = 0;
            l->rising = 1; l->riseZ0 = sz;
            if (g_burrowLog > 0) logf_("burrow rise: from %.1f %.1f %.1f at %.2f units/ms", pos[0], pos[1], pos[2], l->bSpeed);
            if (!client && burrow_unit_over(l, pos[0], pos[1])) fire_event(&g_evBurrow, g_burrowEvent, l->unit);     /* 1.1.12: the mod's burst out of the ground; 1.1.16: it spawns things, so the server's only */
            char alive = g_bulletQuantOrig(b);
            if (!alive) { lock_drop(l); if (g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r); }
            else memcpy(l->origin, b + BUL_ORIGIN, 12);
            return alive;
        }
        if (client) {                                       /* 1.1.16: the server ends it */
            pos[0] = (float)ex; pos[1] = (float)ey; pos[2] = (float)(l->fizzle && d <= step ? pos[2] : ez);
            memcpy(b + BUL_ORIGIN, pos, 12);
            *(int16_t *)(b + BUL_TICKS) = 0;
            return burrow_hold(l, b, d <= step ? "at the target" : spent ? "target outran it" : "out of time");
        }
        if (l->fizzle && d <= step) {                       /* engine's own max-distance end: no explosion, finish */
            lock_drop(l);
            if (g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
            g_bulletEnd(b, 0, g_zero3, 1);
            return 0;
        }
        pos[0] = (float)ex; pos[1] = (float)ey; pos[2] = (float)ez;
        memcpy(b + BUL_ORIGIN, pos, 12);
        *(int16_t *)(b + BUL_TICKS) = 0;
        lock_drop(l);
        if (g_dregCount && (r = dreg_find(b)) != NULL) dreg_release(r);
        g_burrowExplode(b);
        return 0;
    }
    /* 1.1.11: the dive: level at the muzzle, then nose down into the ground (z falls with the square of the way covered).
       The forward step shrinks with the slope, so the round keeps its speed along the arc. */
    int diving = l->run < l->dive;
    if (diving) {
        float g0; double drop = ground_z(pos[0], pos[1], pos[2], &g0) ? l->start[2] - (g0 + g_burrowHeight) : 0;
        double sl = 2.0 * drop * (l->run + step * 0.5) / (l->dive * l->dive);
        step /= sqrt(1.0 + sl * sl);
    }
    l->run += step;
    double nx = pos[0] + dx / d * step, ny = pos[1] + dy / d * step;
    int ground = ground_z(nx, ny, pos[2], &gz);
    double nz = ground ? gz + g_burrowHeight : pos[2];
    if (diving && ground && l->run < l->dive) {
        double u = l->run / l->dive;
        nz = l->start[2] + (nz - l->start[2]) * u * u;
    }
    if (!ground) l->noGround++;
    float was[3]; memcpy(was, pos, 12);
    v[0] = (float)((nx - pos[0]) / ms); v[1] = (float)((ny - pos[1]) / ms); v[2] = (float)((nz - pos[2]) / ms);
    pos[0] = (float)nx; pos[1] = (float)ny; pos[2] = (float)nz;
    *(int16_t *)(b + BUL_TICKS) = 0;
    move_view(b, pos, dx / d, dy / d, diving && step > 1e-6 ? (was[2] - nz) / step : 0);
    if (!l->entered && ground && nz <= gz + BURROW_NOSE) burrow_enter(l, b, (float)(nz - gz));
    if (l->ticks++ == 0 && g_burrowLog > 0)
        logf_("burrow tick: %.0f units to go at %.2f units/ms (%d ms ticks), from %.1f %.1f %.1f, ground %s, dives in over %.0f units", d, l->bSpeed, ms,
              was[0], was[1], was[2], ground ? "found" : "NOT found", l->dive);
    return 1;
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
    if (l->burrow) return quant_burrow(l, b);         /* 1.1.9 */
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
    if (g_dazzleOn && !l->dz && !l->lost && !l->fuse) dazzle_check(l, b, tp);      /* 1.1.21 */
    if (l->dz) return quant_dazzled(l, b, tp);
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
    if (!alive || (*(uint16_t *)(b + BUL_FLAGS) & (BF_ENDED | BF_HOLD))) {     /* 1.1.16: was 0x400: on a client every lock ended after one tick */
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

/* ---- 1.1.15: aiming over cover --------------------------------------------------------- */
/* A burrow round passes under walls, so the engine's line-of-fire tests do not count for it. Two users of the flight
   trace: Try (attack orders, AI picks; game exe+0x835790: rcx = {.., +8 weapon}, rdx target, r8 hit record) and the order
   check (0x833CA0: aimer, hit record). Both answer 3 = clear, 4 = a friend in the way, 5 = something in the way, and
   both ask the barrel test first (0x834D80: aimer -> bool "muzzle is in a wall", answer kept in a byte of the aimer;
   the firing code asks it too). Other answers (cannot reach the angle, not ready) stay as they are. */
typedef int (*AimTryFn)(uint8_t *tr, void *target, uint8_t *rec);
typedef int (*AimOrderFn)(uint8_t *aimer, uint8_t *rec);
typedef char (*BarrelFn)(uint8_t *aimer, int arg);
static AimTryFn g_aimTry, g_aimTryOrig; static AimOrderFn g_aimOrder, g_aimOrderOrig; static BarrelFn g_barrel, g_barrelOrig;
static uint32_t g_barrelByte; static int g_cover; static int g_coverSaid;
static int cover_weapon(const uint8_t *weapon)
{
    /* plain reads: the engine itself has just used this weapon, and the AI asks this very often */
    const uint8_t *st = g_cover && weapon ? *(const uint8_t *const *)(weapon + g_stuffOff) : NULL;
    if (!st) return 0;
    const uint8_t *b = *(const uint8_t *const *)(st + g_stuffTagsBeg), *e = *(const uint8_t *const *)(st + g_stuffTagsEnd);
    if (!b || e <= b || (size_t)(e - b) > TAG_SIZE * 256) return 0;
    for (; b < e; b += TAG_SIZE) { size_t n; const char *t = tag_str(b, &n); if (n == g_burrowTagLen && !_strnicmp(t, g_burrowTag, n)) return 1; }
    return 0;
}
static int cover_status(int st, const uint8_t *weapon, uint8_t *rec)
{
    if ((st != 4 && st != 5) || !cover_weapon(weapon)) return st;
    if (rec) memset(rec, 0, 0x48);                      /* 3 = reached the aim point: the engine leaves the record empty */
    if (g_burrowLog > 0 && !__atomic_exchange_n(&g_coverSaid, 1, __ATOMIC_RELAXED)) logf_("burrow over cover: a blocked line of fire was cleared (said once)");
    return 3;
}
static int hook_aim_try(uint8_t *tr, void *target, uint8_t *rec)
{
    const uint8_t *weapon = *(const uint8_t *const *)(tr + 8);
    return cover_status(g_aimTryOrig(tr, target, rec), weapon, rec);
}
static int hook_aim_order(uint8_t *aimer, uint8_t *rec)
{
    return cover_status(g_aimOrderOrig(aimer, rec), *(const uint8_t *const *)(aimer + 0x10), rec);
}
static char hook_barrel(uint8_t *aimer, int arg)
{
    char r = g_barrelOrig(aimer, arg);
    if (r && cover_weapon(*(const uint8_t *const *)(aimer + 0x10))) { aimer[g_barrelByte] = 0; return 0; }
    return r;
}
static int find_cover(void)
{
    static const uint8_t mask[] = { 0xC7,0x44,0x24,0x20,0x00,0x08,0x08,0x00 };          /* mov dword [rsp+20h],80800h */
    static const uint8_t ord[] = { 0x48,0x89,0x5C,0x24,0x10,0x57,0x48,0x83,0xEC,0x30,0x48,0x8B,0x41,0x10 };
    static const uint8_t t1[] = { 0x40,0x55,0x56,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8D,0xAC,0x24 }, t2[] = { 0x48,0x8B,0xC4,0x48,0x89,0x58,0x10,0x48,0x89,0x70,0x18,0x55,0x57,0x41,0x54 };
    uint8_t *p = g_text.p, *end = g_text.p + g_text.n, *bar[2] = { NULL, NULL }, *fo = NULL, *ft = NULL; int n = 0;
    g_aimTry = NULL; g_aimOrder = NULL; g_barrel = NULL; g_barrelByte = 0;
    while (p + 0x40 < end && (p = find_bytes(p, (size_t)(end - p) - 8, mask, sizeof mask)) != NULL) {
        uint8_t *call = NULL;
        if (++n > 2) break;
        for (uint8_t *q = p; q > p - 0x100 && q > g_text.p; q--)
            if (q[0] == 0xE8 && q[5] == 0x84 && q[6] == 0xC0 && (q[7] == 0x75 || (q[7] == 0x0F && q[8] == 0x85))) { call = q; break; }
        if (call) bar[n - 1] = call + 5 + *(int32_t *)(call + 1);
        for (uint8_t *q = (uint8_t *)((uintptr_t)p & ~(uintptr_t)15); q > p - 0x900 && q > g_text.p + 16; q -= 16) {
            if (q[-1] != 0xCC && q[-1] != 0xC3) continue;
            if (!memcmp(q, ord, sizeof ord) && p - q < 0x100) { fo = q; break; }
            if (!memcmp(q, t1, sizeof t1) || !memcmp(q, t2, sizeof t2)) { ft = q; break; }
        }
        p += 8;
    }
    if (n != 2 || !fo || !ft || !bar[0] || bar[0] != bar[1] || !in_text(bar[0])) { logf_("aim over cover: %d trace sites, order %d, try %d, barrel test %s", n, fo != NULL, ft != NULL, bar[0] && bar[0] == bar[1] ? "ok" : "differs"); return 0; }
    /* order check: mov rcx,[rax+aimer] must be the aimer offset known from SpawnBullet */
    uint32_t ao = 0; for (int i = 14; i < 32; i++) if (fo[i] == 0x48 && fo[i+1] == 0x8B && fo[i+2] == 0x88) { ao = *(uint32_t *)(fo + i + 3); break; }
    for (int i = 0; i < 40; i++) if (bar[0][i] == 0xC6 && bar[0][i+1] == 0x81 && bar[0][i+6] == 0) { g_barrelByte = *(uint32_t *)(bar[0] + i + 2); break; }
    if (ao != g_aimerOff || g_barrelByte < 0x40 || g_barrelByte > 0x1000) { logf_("aim over cover: layout changed (aimer +0x%X, byte +0x%X)", ao, g_barrelByte); return 0; }
    g_aimTry = (AimTryFn)ft; g_aimOrder = (AimOrderFn)fo; g_barrel = (BarrelFn)bar[0];
    logf_("aim over cover: try exe+0x%llX, order check exe+0x%llX, barrel test exe+0x%llX (byte +0x%X), cursor point weapon+0x%X", (unsigned long long)(ft - g_base),
          (unsigned long long)(fo - g_base), (unsigned long long)(bar[0] - g_base), g_barrelByte, g_tgtCurOff);
    return 1;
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
    int haveExplode = find_bullet_end() && find_bullet_explode();
    g_burrowExplode = haveExplode ? g_bulletExplode : NULL;     /* 1.1.9: burrow needs only the explode routine */
    int haveTags = find_entity_tags_off();
    if (haveExplode && haveTags)
        logf_("air-only lock-on               ON (weapon tag \"%s\": a lock without one of %d air tags blows the round up after %d ms; entity tags @ +0x%X)",
              g_airLockTag, g_airTagCount, g_airFuseMs, g_entTagsOff);
    else { g_bulletEnd = NULL; g_bulletExplode = NULL; logf_("air-only lock-on               OFF"); }
    if ((g_airEvent[0] || g_burrowEvent[0] || g_burrowEnter[0] || g_dazzleEvent[0]) && !find_event()) f_evFire = NULL;
    if (g_bulletExplode && g_airEvent[0] && f_evFire)
        logf_("air-only lock-on warning       ON (script event \"%s\" on the firing unit, fire exe+0x%llX)", g_airEvent, (unsigned long long)((uint8_t *)f_evFire - g_base));
    else logf_("air-only lock-on warning       OFF");
    g_dazzleOn = g_dazzleTag[0] && haveTags;            /* 1.1.21 */
    if (g_dazzleOn || g_lockWant) find_linked();        /* optional: without it a lock on a man aboard is not thrown off, and a shield is nobody's */
    if (g_dazzleOn) {
        logf_("dazzler                        ON (unit script tag \"%s\": a round locked on the unit%s is thrown off %.0f units away, %.0f deg/s, aims %.0f beside it; "
              "script event \"%s\" %s)", g_dazzleTag, g_linkOff ? " or on a man aboard" : "", g_dazzleRange, g_dazzleTurn, g_dazzleMiss, g_dazzleEvent, f_evFire && g_dazzleEvent[0] ? "ON" : "OFF");
    } else logf_("dazzler                        OFF%s", g_dazzleTag[0] ? "" : " (DazzleTag= is empty)");
    int haveQuery = find_terrain_query();
    /* 1.1.23, optional */
    int burrowRel = g_burrowTagLen && g_burrowExplode && haveQuery && g_burrowHelper > 0, wantRel = g_lockWant && haveQuery && g_tgtOff && find_sight_flags();
    if (burrowRel || wantRel) find_actors();
    g_lockRel = g_rel;
    if (!burrowRel) g_rel = NULL;
    if (wantRel)
        logf_("lock on the wanted unit        ON (the unit under the crosshair or the ordered one, when the sight line meets something else; query flags 0x%X, men by exe+0x%llX, own side %s)",
              g_sightFlags, (unsigned long long)((uint8_t *)g_hasProp - g_base), g_lockRel ? "known" : "not known");
    else logf_("lock on the wanted unit        OFF%s", g_lockWant ? "" : " (LockIntended=0)");
    if (g_burrowTagLen && g_burrowExplode && haveQuery) {
        if (!find_view())
            logf_("burrow view                    OFF (the round's view / tail stays at the muzzle)");
    }
    if (g_burrowTagLen && g_burrowExplode && g_tqRun) {
        logf_("burrow                         ON (weapon tag \"%s\": the round tunnels to the aimed point at its launch speed and erupts there; "
              "dive %g, height %g, blast height %g, at most %d units / %d ms)", g_burrowTag,
              g_burrowDive, g_burrowHeight, g_burrowBlast, g_burrowMaxRange, g_burrowMaxMs);
        if (g_burrowCover) {
            int okc = find_cover();
            if (okc && install)                           /* each hook passes straight through until g_cover is set */
                okc = install_hook_at("aim barrel test", (void *)g_barrel, (void *)hook_barrel, (void **)&g_barrelOrig) &&
                      install_hook_at("aim order check", (void *)g_aimOrder, (void *)hook_aim_order, (void **)&g_aimOrderOrig) &&
                      install_hook_at("aim try", (void *)g_aimTry, (void *)hook_aim_try, (void **)&g_aimTryOrig);
            g_cover = okc;
            logf_("burrow over cover              %s (a wall in the way stops neither the order nor the shot; direct control: %s)", okc ? "ON" : "OFF",
                  g_tgtCurOff ? "the round goes to the cursor point" : "cursor point not found, first thing on the sight line");
        }
        logf_("burrow guidance                %s (a friendly man within %d units of the firer: the round follows the targeted unit, else it goes to where it stood; surface event \"%s\", enter event \"%s\" %s)",
              g_burrowHelper <= 0 ? "ALWAYS" : g_rel ? "ON" : "OFF (actor list not found)", g_burrowHelper, g_burrowEvent, g_burrowEnter, f_evFire ? "ON" : "OFF");
    }
    else logf_("burrow                         OFF%s", g_burrowTagLen ? "" : " (BurrowTag= is empty)");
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
    g_lockWant = ini_int("LockIntended", 1) != 0;                                          /* 1.1.23 */
    ini_str("AirEvent", "lock_air_refused", g_airEvent, sizeof g_airEvent);     /* 1.1.8 */
    /* 1.1.6 */
    ini_str("AirLockTag", "lock_air", g_airLockTag, sizeof g_airLockTag);
    g_airLockTagLen = strlen(g_airLockTag);
    g_airFuseMs = ini_int("AirFuseMs", 250);
    if (g_airFuseMs < 0) g_airFuseMs = 0;
    /* 1.1.9 */
    ini_str("BurrowTag", "burrow", g_burrowTag, sizeof g_burrowTag);
    g_burrowTagLen = strlen(g_burrowTag);
    g_burrowHelper = ini_int("BurrowHelperRange", 100);                                    /* 1.1.13 */
    if (g_burrowHelper < 0 || g_burrowHelper > 10000) g_burrowHelper = 100;
    ini_str("BurrowEnterEvent", "burrow_enter", g_burrowEnter, sizeof g_burrowEnter);      /* 1.1.14 */
    ini_str("BurrowEvent", "burrow_surface", g_burrowEvent, sizeof g_burrowEvent);
    g_burrowHeight = ini_int("BurrowHeight", -8);
    if (g_burrowHeight < -200 || g_burrowHeight > 200) g_burrowHeight = -8;
    g_burrowDive = ini_int("BurrowDive", 60);
    if (g_burrowDive < 0 || g_burrowDive > 1000) g_burrowDive = 60;
    g_burrowBlast = ini_int("BurrowBlastHeight", 10);
    if (g_burrowBlast < 0 || g_burrowBlast > 400) g_burrowBlast = 10;
    g_burrowFizzle = ini_int("BurrowFizzle", 1) != 0;
    g_burrowRise = ini_int("BurrowRise", 1) != 0;
    g_burrowRiseStart = (float)ini_int("BurrowRiseStart", 4);
    if (g_burrowRiseStart < 0 || g_burrowRiseStart > 40) g_burrowRiseStart = 4;
    g_burrowRiseMax = (float)ini_int("BurrowRiseMax", 80);
    if (g_burrowRiseMax < 10 || g_burrowRiseMax > 1000) g_burrowRiseMax = 80;
    g_burrowMaxRange = ini_int("BurrowMaxRange", 1000);
    if (g_burrowMaxRange < 0 || g_burrowMaxRange > 100000) g_burrowMaxRange = 1000;
    g_burrowMaxMs = ini_int("BurrowMaxMs", 9000);
    if (g_burrowMaxMs < 100 || g_burrowMaxMs > 60000) g_burrowMaxMs = 9000;
    g_burrowCover = ini_int("BurrowOverCover", 1) != 0;                                    /* 1.1.15 */
    g_burrowLog = g_verbose ? ini_int("BurrowLog", 20) : 0;
    /* 1.1.21 */
    ini_str("DazzleTag", "hkm_dazzler", g_dazzleTag, sizeof g_dazzleTag);
    ini_str("DazzleEvent", "hkm_dazzled", g_dazzleEvent, sizeof g_dazzleEvent);
    g_dazzleRange = ini_int("DazzleRange", 1000);
    if (g_dazzleRange < 100 || g_dazzleRange > 10000) g_dazzleRange = 1000;
    g_dazzleMiss = ini_int("DazzleMiss", 170);
    if (g_dazzleMiss < 20 || g_dazzleMiss > 2000) g_dazzleMiss = 170;
    g_dazzleTurn = ini_int("DazzleTurn", 45);
    if (g_dazzleTurn < 1 || g_dazzleTurn > DZ_TURN_MAX) g_dazzleTurn = 45;
    g_dazzleLog = g_verbose ? ini_int("DazzleLog", 20) : 0;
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
int meltabase_init(void)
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
int meltabase_selftest(uint8_t *base, const char *exePath, void ***hooked, int *nhooked, GemFound *found)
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
