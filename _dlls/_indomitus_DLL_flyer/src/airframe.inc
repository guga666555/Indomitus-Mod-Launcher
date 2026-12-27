/* ------------------------------------------------------------------------------------ */
/* {Chassis "airframe"}: an aircraft that flies baked clips and is where one sees it     */
/* ------------------------------------------------------------------------------------ */
/* The Valkyries, Stormtalons and Thunderhawks are a ground vehicle that stands at the call-in spot; what flies is the bone "body", moved by a clip, up to
   500 m away. The engine measures to the entity: spotting range, a gun's aim, its reach, the lead. So they were found and shot at by where they were called to.

   This chassis takes the entity along. After every animation stage, before anything else of the quant looks at a unit:
     W      = where the clip has put the body         = body x .. x basis x E0      (E0: the entity at the call-in spot, as the run began)
     A      = the entity a body at rest in W would have = inverse(rest) x W
     M      = A upright, with its heading only: the entity goes there. Upright, for the crew is thrown out of a unit that lies over by 70 degrees
     basis  = basis at rest x E0 x inverse(M)
   so every bone stays where the clip has it to the last digit, and what hangs on "basis" (smoke, dust, pings, the places troops get out at) stays at the call-in spot.
   A run: the body shows (no {bone hide}) and is not at rest. Else it is at home: the entity stands at E0 again and this is the engine's track chassis, no more: it drives,
   lands, unloads as before.
   Shot down in a run (a tag of FallTags, or the skeleton "<name>_xx") it becomes a flyer that falls: on along its course, by gravity, to the real ground; the hull noses down
   from the lean the clip had, and lies flat when it is down. Then the unit's {on "air_crash"} runs, on every machine.
   Its sounds stay at the call-in spot, too, up to the shot: air_sounds().
   In a run the place is not sent to the other machines nor taken from them (the engine's own switch for that): every one of them plays the clip.
   Called while it still drives there it stops at once: hk_air_tick(). Steered by hand in a run it leaves its squad: air_alone().
   A save in a run holds the call-in spot, as it always did.                                                                                                        */
enum {
    BO_FLAGS = 0x10, BO_SHOWN = 4,                              /* bit 2: {bone hide} takes it off the bone and all below: it does not show and nothing may move it */
    BO_LOCAL = 0x48, BO_PARENT = 0x138,                         /* double 3x4, rows = axes, then the position */
    AF_CHAIN = 6,                                               /* body .. basis: 2 (Thunderhawk Transporter) or 3 */
    CF_NOSYNC = 0x2000,                                         /* chassis flags, bit 13: its place is neither sent nor taken */
    SL_FIRST = 0x28, SL_ENT = 0x40, SL_STEP = 0x88, SL_HANDLE = 0x60      /* a unit's list of linked sounds: first, end, the unit; one of them: -1 = it does not play. SIG_SNDMOVE has these numbers */
};
#define SIG_SETLOCAL "48 89 5C 24 08 57 48 83 EC 50 F6 41 10 04 41 0F B6 F8 48 8B D9 74 70 0F 10 02 0F 11 41 48 0F 10 4A 10 0F 11 49 58 0F 10 42 20"
#define SIG_BONEFIND "48 8B B4 24 80 00 00 00 84 C0 48 0F 45 F7 48 89 B4 24 80 00 00 00 48 85 F6 75"
#define SIG_MODEL    "48 83 BF ?? ?? 00 00 00 0F 44 C8 48 03 CF E8"
#define SIG_NOSYNC   "44 8B 81 C0 03 00 00 41 8B C0 C1 E8 0D 83 E0 01 44 0F B6 CA 41 3B C1 74 ?? 41 0F BA F0 0D"
#define SIG_REGRID   "40 53 48 83 EC 20 8B 81 C0 01 00 00 48 8B D9 0F BA F0 1F 89 81 C0 01 00 00 A8 01 74 07 33 D2 E8"
#define SIG_SAVE     "48 8B C4 55 53 57 41 56 41 57 48 8D 68 ?? 48 81 EC D0 00 00 00 48 89 70 10 4C 8B F9 4C 89 60 18 48 8D 71 38 8B 0D"
#define SIG_SQUAD    "48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 48 85 D2 75 12 48 89 91 ?? ?? ?? ?? 48 8B 5C 24 30 48 83 C4 20 5F C3 48 8B 89 ?? ?? ?? ?? 48 85 C9 74 09 48 8B 53 38 E8"
#define SIG_SNDMOVE  "48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B 71 30 48 8B E9 48 8B 79 28 48 3B FE 74 ?? 48 89 5C 24 30 48 8D 5F 60 83 3B FF 74 ?? 48 8B 55 40 8B 0B 48 83 C2 74 E8 ?? ?? ?? ?? 48 81 C7 88 00 00 00"
#define SIG_SNDNAMED "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 48 8B F2 49 8B F9 49 8B D0 48 8B D9 E8 ?? ?? ?? ?? 4C 8B C0 4C 8B CF 48 8B 84 24 80 00 00 00"

typedef double Aff[12];
typedef void (*SetLocalFn)(void *bone, const double *m, char noStamp);
typedef uint8_t *(*BoneFindFn)(void *root, const void *name);
typedef uint8_t *(*ModelFn)(const void *name);                  /* the prototype of a def, by its name; it holds the model as the mdl has it */
typedef void (*NoSyncFn)(void *ch, char off);
typedef void (*RegridFn)(void *ent);                            /* the entity's volumes into the collision grid, now */
typedef void *(*SaveFn)(void *ent, void *stream, void *model, void *x);
static SetLocalFn f_setLocal; static BoneFindFn f_boneFind; static ModelFn f_model; static NoSyncFn f_noSync; static RegridFn f_regrid; static SaveFn f_save; static void (*f_anim)(void);
static uint8_t *g_animCall, *g_saveCall;                        /* the two calls that go through this dll */
typedef void *(*SndNewFn)(void *mgr, void *out, void *snd, const uint8_t *ent, int flags, const float *pos, void *ctx);
static SndNewFn f_sndNew; static void (*f_sndMove)(uint8_t *list); static void (*f_sndAt)(int handle, const float *pos); static uint8_t *g_sndCall[3];      /* and three for its sounds: two that start one, one that takes them along */
static uint32_t o_root, o_ownName;                              /* entity: its root bone, its def's name */
/* a script event by name: the engine's own way, as GEM Teleport does it */
static void (*f_tagCtor)(void *, const char *), (*f_tagDtor)(void *), (*f_ctxDtor)(void *), (*f_fire)(void *, const void *); static void *(*f_ctxCtor)(void *, void *), *(*f_netEffect)(void *, void *, const void *);
static uint8_t (*f_netGame)(void); static uint32_t o_entDef, o_defSet;
static const char *g_airOff = "not looked for", *g_noEvent = "not looked for", *g_noSave = "not looked for", *g_noSound = "not looked for";
static volatile LONG n_logAir, n_logRun, n_logSnd, n_logHalt;
enum { ENT_KIND = 0x30, SQ_MEN = 0x80, SQ_END = 0x88 };         /* bit 3: the def prop "vehicle" (0x94835D) | a squad's members: pointers from .. to; checked in air_find_squad() */
static void (*f_leave)(void *squad, void *ent);                 /* the engine takes a unit out of its squad (0x948F30). NULL = not found */

typedef struct Air {
    void *ch; void *fly[N_SLOTS];                               /* the flyer's slots, for the fall */
    int listed, seen, run, fell, inAir, homing, poses, down;    /* | looked at once | flies a clip | shot down | and not on the ground yet | it is being put back | poses since the run began or the clip jumped | wrecked on the ground, its crash is done */
    uint32_t tPose, tTum, tNote, nRun, nHeld, hullOf;           /* | of which skeleton the hull was measured */
    /* the model at rest */
    const uint8_t *root; uint32_t skin; int nChain;             /* of which skeleton */
    Aff rest[AF_CHAIN], inv, still; double mid[3];              /* its chain's own matrices | inverse of body in the entity | body in basis | where the body is over the entity's origin */
    /* the run */
    float home[12], M[12], lies[12]; Aff E0;                    /* the entity at the call-in spot | and now | the same leaning as the hull does */
    double R[9], w[3]; float v[3], yaw, yawV;                   /* the hull's lean in the entity: rows forward, side, up; how it turns, rad/s | velocity, units/s */
    /* the fall */
    float low, top, len, wid, turn;                             /* the hull; the side it rolls to */
} Air;
typedef struct AirBlock { Block b; Air a; } AirBlock;           /* the block first: hk_dtor() frees it by that */
static const char g_airMagic[] = "GEM Flyer airframe";
#define AIR(ch) ((AirBlock *)((uint8_t *)VT(ch) - offsetof(Block, slot)))
#define N_AIR 256
static struct { AirBlock *volatile b; const uint8_t *ent; } g_planes[N_AIR]; static int g_nPlanes;
static SRWLOCK g_airLock = SRWLOCK_INIT;
static AirBlock *volatile g_airNow; static DWORD g_airThread;   /* the one air_quant() works on, and where: another thread (a picture of the army page is taken down) waits for that before it frees it */
static void air_list(AirBlock *ab, int on)
{
    int i = 0;
    if (!on) {
        AcquireSRWLockExclusive(&g_airLock);
        for (; i < g_nPlanes; i++) if (g_planes[i].b == ab) { g_planes[i].b = NULL; g_planes[i].ent = NULL; }
        while (g_nPlanes && !g_planes[g_nPlanes - 1].b) g_nPlanes--;
        ab->a.listed = 0; ReleaseSRWLockExclusive(&g_airLock);
        while (g_airNow == ab && g_airThread != GetCurrentThreadId()) Sleep(0);
        return;
    }
    if (ab->a.listed) return;
    AcquireSRWLockExclusive(&g_airLock);
    while (i < g_nPlanes && g_planes[i].b) i++;
    if (i < N_AIR) { g_planes[i].ent = PTR(ab->a.ch, CH_ENT); g_planes[i].b = ab; if (i == g_nPlanes) g_nPlanes++; }
    ab->a.listed = i < N_AIR ? 1 : -1; ReleaseSRWLockExclusive(&g_airLock);
    if (i == N_AIR) LOG_N(n_logAir, 200, "over %d aircraft at once: #%d stays a ground unit under its clip", N_AIR, ab->b.f.id);
}
static int air_lives(const AirBlock *ab) { for (int i = 0; i < g_nPlanes; i++) if (g_planes[i].b == ab) return 1; return 0; }      /* what a placement sets off may do away with it */
static AirBlock *air_of(const void *ent) { for (int i = 0; i < g_nPlanes; i++) if (g_planes[i].ent == ent && g_planes[i].b) return g_planes[i].b; return NULL; }
static int air_aloft(const void *ent) { const AirBlock *ab = g_nPlanes ? air_of(ent) : NULL; return ab && ab->a.run; }

/* ---- 3x4 matrices, engine order: p' = p * M + t ------------------------------------- */
static void af_mul(const double *a, const double *b, double *o)  /* a, then b */
{
    Aff r;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j] + (i == 3 ? b[9 + j] : 0.0);
    memcpy(o, r, sizeof r);
}
static double af_det(const double *m) { return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]); }
static int af_inv(const double *a, double *o)
{
    double d = af_det(a), q; Aff r;
    if (!(fabs(d) > 1e-9)) return 0;
    q = 1.0 / d;
    r[0] = (a[4] * a[8] - a[5] * a[7]) * q; r[1] = (a[2] * a[7] - a[1] * a[8]) * q; r[2] = (a[1] * a[5] - a[2] * a[4]) * q;
    r[3] = (a[5] * a[6] - a[3] * a[8]) * q; r[4] = (a[0] * a[8] - a[2] * a[6]) * q; r[5] = (a[2] * a[3] - a[0] * a[5]) * q;
    r[6] = (a[3] * a[7] - a[4] * a[6]) * q; r[7] = (a[1] * a[6] - a[0] * a[7]) * q; r[8] = (a[0] * a[4] - a[1] * a[3]) * q;
    for (int j = 0; j < 3; j++) r[9 + j] = -(a[9] * r[j] + a[10] * r[3 + j] + a[11] * r[6 + j]);
    memcpy(o, r, sizeof r); return 1;
}
static void af_wide(const float *m, double *o) { for (int i = 0; i < 12; i++) o[i] = m[i]; }
static int af_sane(const double *m) { for (int i = 0; i < 12; i++) if (!isfinite(m[i]) || fabs(m[i]) > 1e7) return 0; return 1; }
/* the turn (axis x angle) that brings the rows of R to those of T */
static void turn_to(const double *R, const double *T, double *e)
{
    double Q[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) Q[i * 3 + j] = T[i] * R[j] + T[3 + i] * R[3 + j] + T[6 + i] * R[6 + j];
    double c = 0.5 * (Q[0] + Q[4] + Q[8] - 1.0), s[3] = { 0.5 * (Q[7] - Q[5]), 0.5 * (Q[2] - Q[6]), 0.5 * (Q[3] - Q[1]) }, l = sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]), a = atan2(l, c);
    if (l > 1e-9) for (int i = 0; i < 3; i++) e[i] = s[i] * a / l;
    else for (int i = 0; i < 3; i++) e[i] = c < 0 ? 3.14159265 * R[i] : 0;                     /* the other way up to the hair: it rolls */
}
static void turn_by(const double *R, const double *w, double k, double *o)
{
    double r[9], a = sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]), t = a * k, n[3] = { 1, 0, 0 }, c = cos(t), s = sin(t);
    if (a > 1e-12) for (int i = 0; i < 3; i++) n[i] = w[i] / a; else { c = 1; s = 0; }
    for (int i = 0; i < 9; i += 3) {
        const double *v = R + i; double d = (n[0] * v[0] + n[1] * v[1] + n[2] * v[2]) * (1.0 - c);
        r[i] = v[0] * c + (n[1] * v[2] - n[2] * v[1]) * s + n[0] * d; r[i + 1] = v[1] * c + (n[2] * v[0] - n[0] * v[2]) * s + n[1] * d; r[i + 2] = v[2] * c + (n[0] * v[1] - n[1] * v[0]) * s + n[2] * d;
    }
    memcpy(o, r, sizeof r);
}

/* ---- the bones ---------------------------------------------------------------------- */
static const void *air_name(int basis)
{
    static __attribute__((aligned(16))) uint8_t n[2][0x80]; static int made;
    if (!made) { f_nameCtor(n[0], "body"); f_nameCtor(n[1], "basis"); made = 1; }
    return n[basis];
}
/* body .. basis, basis on the root. Returns how many, 0 = not built like that */
static int air_chain(uint8_t *root, uint8_t **b)
{
    uint8_t *p = root ? f_boneFind(root, air_name(0)) : NULL, *end = p ? f_boneFind(root, air_name(1)) : NULL; int n = 0;
    if (!end || p == end || PTR(end, BO_PARENT) != root) return 0;
    while (p && p != root && n < AF_CHAIN) { b[n++] = p; if (p == end) return n; p = PTR(p, BO_PARENT); }
    return 0;
}
static const double *bone_own(const uint8_t *b) { return (const double *)(b + BO_LOCAL); }
static int bone_set(uint8_t *b, const double *m)                /* 0 = the engine did not take it */
{
    if (memcmp(b + BO_LOCAL, m, sizeof(Aff))) f_setLocal(b, m, 0);
    return !memcmp(b + BO_LOCAL, m, sizeof(Aff));
}
static uint32_t text_key(const MsString *s) { uint32_t h = 2166136261u; const char *t = ms_text(s, 300); for (size_t i = 0; t && i < s->size; i++) h = (h ^ (uint8_t)t[i]) * 16777619u; return h; }
/* The model at rest, from the prototype of the skeleton it wears. The rest place of "basis" is left out: the attack Valkyries have theirs 12 m up and 2.5 m back, the wrecks and all others at 0: with it the entity
   would hang that far below the hull, and the hull jump as it turns into the wreck */
static int air_rest(Air *a, const uint8_t *ent, uint8_t *root, int n)
{
    const MsString *s = (const MsString *)(ent + o_skel); if (!s->size) s = (const MsString *)(ent + o_ownName);
    uint32_t key = text_key(s); if (a->root == root && a->skin == key && a->nChain == n) return 1;
    uint8_t *model = f_model(s), *b[AF_CHAIN]; Aff m; a->root = NULL;
    if (!model || air_chain(PTR(model, o_root), b) != n) { LOG_N(n_logAir, 200, "aircraft #%d: its model \"%s\" %s", AIR(a->ch)->b.f.id, ms_text(s, 300) ? ms_text(s, 300) : "?", model ? "has other bones than the unit" : "is not there"); return 0; }
    for (int i = 0; i < n; i++) memcpy(a->rest[i], bone_own(b[i]), sizeof(Aff));
    memcpy(a->still, a->rest[0], sizeof(Aff)); for (int i = 1; i < n - 1; i++) af_mul(a->still, a->rest[i], a->still);
    memcpy(m, a->rest[n - 1], sizeof m); m[9] = m[10] = m[11] = 0; af_mul(a->still, m, m);
    if (!af_sane(m) || !af_inv(m, a->inv)) return 0;
    for (int i = 0; i < 3; i++) a->mid[i] = m[9 + i];
    a->root = root; a->skin = key; a->nChain = n; return 1;
}

/* ---- the run ------------------------------------------------------------------------ */
static int air_shot(const uint8_t *ent) { return ent_falls(ent) || ent_wreck(ent) || ent_tagged(ent, "air_fall"); }      /* "air_fall": its script, with the shot. That stops the clip, and "exploded" may come a quant later */
static void air_speed(const Air *a, void *ch) { for (int i = 0; i < 3; i++) F32(ch, CH_VEL + 4 * i) = a->v[i] * 0.001f; }
static int air_held(const uint8_t *ent) { uint32_t fl = U32(ent, ENT_FLAGS); return (fl >> 4) & 1 || ((fl >> 28) & 1 && U32(PTR(ent, ENT_LINK), LINK_TYPE) != 6); }      /* the physics or a carrier has it */
static int air_place(AirBlock *ab, uint8_t *ent, const float *m)           /* hk_air_fit() answers with that matrix. 0 = what it set off has done away with the unit */
{
    float d[2] = { 1, 0 }, p[2] = { m[9], m[10] }; heading_of(m, d);
    f_place(ab->a.ch, p, d, 0); if (!air_lives(ab)) return 0;
    f_regrid(ent); return 1;
}
/* its run is over: the entity stands at the call-in spot again */
static void air_home(AirBlock *ab, uint8_t *ent, uint8_t *basis, const char *why)
{
    Air *a = &ab->a; void *ch = a->ch;
    LOG_N(n_logRun, 200, "aircraft #%d t=%u: run over after %u poses (%s), %.0f m from the spot it was called to; back there", ab->b.f.id, sim_now(), a->nHeld, why, hypotf(a->M[9] - a->home[9], a->M[10] - a->home[10]) / 20.f);
    a->run = 0; a->v[0] = a->v[1] = a->v[2] = 0;
    if (basis && a->root) bone_set(basis, a->rest[a->nChain - 1]);
    a->homing = 1; if (!air_place(ab, ent, a->home)) return;
    a->homing = 0;
    F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; air_speed(a, ch); f_noSync(ch, 0);
}
static void air_falls(AirBlock *ab, uint8_t *ent, uint32_t now);
static void air_hull(AirBlock *ab, uint8_t *ent, uint8_t **b, int n, uint32_t now);
static void air_event(void *ent, const char *name);
static void air_rec(const AirBlock *ab, const uint8_t *ent, uint32_t now, const double *W)
{
    const Air *a = &ab->a; if (!cfg_rec) return;               /* what = 0x40000: x, y, z = the entity; ground | hold = the body's height, top = the call-in spot's | bank = how far the hull leans */
    RecRow r = { now, (uint16_t)ab->b.f.id, num_of(ent), 0x40000 | (a->run ? 1 : 0) | (a->fell ? 2 : 0) | (ab->b.f.landed ? 4 : 0), F32(ent, ENT_POS), F32(ent, ENT_POS + 4), F32(ent, ENT_POS + 8),
                 surface_at(F32(ent, ENT_POS), F32(ent, ENT_POS + 4), 0), (float)W[11], a->home[11], a->yaw, acosf(clampf((float)a->R[8], -1.f, 1.f)), 0, 1000.f * F32(a->ch, CH_VEL), 1000.f * F32(a->ch, CH_VEL + 4), 1000.f * F32(a->ch, CH_VEL + 8),
                 hypotf(F32(ent, ENT_POS) - a->home[9], F32(ent, ENT_POS + 4) - a->home[10]) };
    rec_put(&r);
}
static void air_pose(AirBlock *ab, uint32_t now)
{
    Air *a = &ab->a; void *ch = a->ch; uint8_t *ent = PTR(ch, CH_ENT), *b[AF_CHAIN]; Aff P, W, A, Mi, B; const char *no = NULL;
    if (!ent || (U32(ent, ENT_STATE) & 0x220)) return;          /* switched off, or on its way out */
    int n = air_chain(PTR(ent, o_root), b), shot = air_shot(ent), first = !a->seen;
    if (!n || !air_rest(a, ent, PTR(ent, o_root), n)) { if (a->run) air_home(ab, ent, NULL, "its bones are gone"); return; }
    if (a->fell) { air_hull(ab, ent, b, n, now); return; }
    if (shot && !a->run && a->seen && !a->down && ent_tagged(ent, "air_fall")) {    /* the script says shot in its call, and it stands at the spot, not landed yet: it falls nowhere, it is down */
        a->down = 1; if (f_client && f_client()) return;
        LOG_N(n_logAir, 200, "aircraft #%d t=%u is shot down where it stands (%.0f, %.0f, %.0f)", ab->b.f.id, now, F32(ent, ENT_POS), F32(ent, ENT_POS + 4), F32(ent, ENT_POS + 8)); air_event(ent, "air_crash"); return;
    }
    if (air_held(ent)) return;
    a->seen = 1;
    if (a->run && shot) { air_falls(ab, ent, now); air_hull(ab, ent, b, n, now); return; }
    if (shot) {                                                 /* loaded shot down: it falls on from there. Else a wreck like any other */
        const float *m = &F32(ent, ENT_MAT); if (first) a->down = 1;
        if (first && m[11] - surface_at(m[9], m[10], m[11]) > 10.f) { memcpy(a->M, m, sizeof a->M); memcpy(a->home, m, sizeof a->home); for (int i = 0; i < 9; i++) a->R[i] = !(i % 4); air_falls(ab, ent, now); air_hull(ab, ent, b, n, now); }
        return;
    }
    memcpy(P, bone_own(b[0]), sizeof P); for (int i = 1; i < n - 1; i++) af_mul(P, bone_own(b[i]), P);
    double off = 0, lean = 0; for (int i = 0; i < 3; i++) off += (P[9 + i] - a->still[9 + i]) * (P[9 + i] - a->still[9 + i]); for (int i = 0; i < 9; i++) lean += fabs(P[i] - a->still[i]);
    if (!(U16(b[0], BO_FLAGS) & BO_SHOWN)) no = "hidden"; else if (!(off > 0.25 || lean > 0.02)) no = "it stands there"; else if (!af_sane(P)) no = "the clip's numbers are broken";
    if (no) {
        if (a->run) air_home(ab, ent, b[n - 1], no);
        else if (first) bone_set(b[n - 1], a->rest[n - 1]);     /* a battle saved in a run, and the save was not found in the engine (g_noSave) */
        return;
    }
    if (!a->run) { memcpy(a->home, ent + ENT_MAT, sizeof a->home); af_wide(a->home, a->E0); a->poses = 0; a->nHeld = 0; a->yaw = atan2f(a->home[1], a->home[0]); if (first) bone_set(b[n - 1], a->rest[n - 1]); }
    af_mul(a->rest[n - 1], a->E0, B); af_mul(P, B, W); af_mul(a->inv, W, A);
    double d = af_det(A), h[2]; float M[12] = { 0 }, was = a->yaw, dt = (now - a->tPose) * 0.001f, to = hypot(A[0], A[1]) > 0.35 ? wrap_pi(atan2f((float)A[1], (float)A[0]) - was) : 0;      /* straight up or down it has no heading: the last one */
    if (a->poses) to = clampf(to, -6.3f * dt, 6.3f * dt);       /* and past that another one at once: a turn a second, or its origin jumps */
    h[0] = cos((double)was + to); h[1] = sin((double)was + to);
    M[0] = (float)h[0]; M[1] = (float)h[1]; M[3] = -M[1]; M[4] = M[0]; M[8] = 1.f;
    M[9] = (float)(W[9] - a->mid[0] * M[0] - a->mid[1] * M[3]); M[10] = (float)(W[10] - a->mid[0] * M[1] - a->mid[1] * M[4]); M[11] = (float)(W[11] - a->mid[2]);
    af_wide(M, Mi);
    if (!af_sane(A) || fabs(d - 1.0) > 0.1 || !af_inv(Mi, Mi)) { if (a->run) air_home(ab, ent, b[n - 1], "the clip's numbers are broken"); return; }
    af_mul(B, Mi, B);
    if (!bone_set(b[n - 1], B)) { LOG_N(n_logAir, 200, "aircraft #%d: the engine does not let its bone \"basis\" be moved: it stays a ground unit under its clip", ab->b.f.id); if (a->run) air_home(ab, ent, NULL, "basis is hidden"); return; }
    /* how it leans and turns, how fast it is: from pose to pose. A cut of the clip is no flight (the fastest one, the Thunderhawk as it leaves: 5550 units/s) */
    double R[9]; for (int i = 0; i < 9; i += 3) { R[i] = A[i] * h[0] + A[i + 1] * h[1]; R[i + 1] = -A[i] * h[1] + A[i + 1] * h[0]; R[i + 2] = A[i + 2]; }
    a->yaw = atan2f(M[1], M[0]);
    if (a->poses && now != a->tPose) {
        float r[3], s = 0; for (int i = 0; i < 3; i++) { r[i] = (M[9 + i] - a->M[9 + i]) / dt; s += r[i] * r[i]; }
        if (!(s < 64e6f) || dt > 1.f) { a->poses = 0; a->v[0] = a->v[1] = a->v[2] = a->yawV = 0; memset(a->w, 0, sizeof a->w); }
        else {
            float k = a->poses == 1 ? 1.f : 1.f - expf(-dt / 0.06f); double e[3]; turn_to(a->R, R, e);
            for (int i = 0; i < 3; i++) { a->v[i] += (r[i] - a->v[i]) * k; a->w[i] += (e[i] / dt - a->w[i]) * k; }
            a->yawV += (wrap_pi(a->yaw - was) / dt - a->yawV) * k;
        }
    } else if (!a->poses) { a->v[0] = a->v[1] = a->v[2] = a->yawV = 0; memset(a->w, 0, sizeof a->w); }
    memcpy(a->R, R, sizeof R); memcpy(a->M, M, sizeof M); for (int i = 0; i < 12; i++) a->lies[i] = (float)A[i];
    if (!a->run) {
        a->run = 1; a->nRun++; LOG_N(n_logRun, 200, "aircraft #%d t=%u: run %u begins, called to (%.0f, %.0f, %.0f), it is at (%.0f, %.0f, %.0f)", ab->b.f.id, now, a->nRun, a->home[9], a->home[10], a->home[11], M[9], M[10], M[11]);
    } else if (cfg_log && now - a->tNote >= 5000 && a->nHeld > 1) {
        a->tNote = now; LOG_N(n_logRun, 200, "aircraft #%d t=%u: at (%.0f, %.0f, %.0f), %.0f over the ground, %.0f units/s, leans %.0f deg, %.0f m from the spot it was called to", ab->b.f.id, now, M[9], M[10], M[11], M[11] - surface_at(M[9], M[10], 0),
              sqrtf(a->v[0] * a->v[0] + a->v[1] * a->v[1] + a->v[2] * a->v[2]), acos(R[8] > 1 ? 1 : R[8] < -1 ? -1 : R[8]) / DEG, hypotf(M[9] - a->home[9], M[10] - a->home[10]) / 20.f);
    }
    if (now != a->tPose || !a->poses) a->poses++;
    a->tPose = now; a->nHeld++; f_noSync(ch, 1);
    air_speed(a, ch); if (!air_place(ab, ent, a->M)) return;    /* what hangs on it asks for the speed in there */
    air_speed(a, ch); air_rec(ab, ent, now, W);
    if (a->hullOf != a->skin && solid_hull(ent, a->lies, &a->low, &a->top, &a->len, &a->wid)) a->hullOf = a->skin;      /* the hull in its own frame: for the fall. Now, for its volumes stand where that pose has them */
}
/* Whoever steers a unit by hand (E) leads its squad with it, and the others go to where it is, again every 3 m (0x94C700, 0x949CB6): men and tanks once sent off with an aircraft in one click
   would run after it across the field. So in a run it leaves that squad, the way the engine does it; the engine looks at its squads later in the quant. The same when
   it was steered by hand before the call and a tank is still on its way to it. Else nobody goes after it (men go to the squad's mark), and alone in its squad, as an aircraft nearly always is, it stays in it */
static int air_followed(const uint8_t *q, const uint8_t *ent)
{
    for (uint8_t **m = (uint8_t **)PTR(q, SQ_MEN), **e = (uint8_t **)PTR(q, SQ_END); m < e; m++) {
        const uint8_t *b = *m && *m != ent && U32(*m, ENT_KIND) & 8 ? PTR(*m, o_brain) : NULL;      /* a vehicle that has the order "to your leader" (0x91B360) */
        if (b && U32(b, o_follow) & 0x200) return 1;
    }
    return 0;
}
static void air_alone(const AirBlock *ab, uint32_t now)
{
    void *ch = ab->a.ch; uint8_t *ent = PTR(ch, CH_ENT), *b, *q;
    if (!f_leave || !ent || !(b = PTR(ent, o_brain)) || !(q = PTR(b, o_group)) || PTR(q, o_leader) != ent || PTR(q, SQ_END) - PTR(q, SQ_MEN) <= 8 || (!U32(ch, CH_MANUAL) && !air_followed(q, ent))) return;
    LOG_N(n_logAir, 200, "aircraft #%d t=%u: %s, it leaves its squad: the others stay where they are", ab->b.f.id, now, U32(ch, CH_MANUAL) ? "steered by hand in its run" : "others still go after it"); f_leave(q, ent);
}
/* after the animation stage of a quant, before the collision grid, the physics, the bullets and the sensors look at anything */
static void air_quant(void)
{
    uint32_t now = sim_now(); g_airThread = GetCurrentThreadId();
    for (int i = 0; i < g_nPlanes; i++) { AirBlock *ab = g_planes[i].b; g_airNow = ab; __atomic_thread_fence(__ATOMIC_SEQ_CST); if (ab && g_planes[i].b == ab) { air_pose(ab, now); if (g_planes[i].b == ab && ab->a.run) air_alone(ab, now); } g_airNow = NULL; }
}
static void hk_anim(void) { f_anim(); if (g_nPlanes) air_quant(); }

/* A sound without a bone starts at the unit's origin and goes along with it: {play_sound}, {start_sound}, the guns' shots. An aircraft in its run sounds from where it was called to, as it did when it stood there:
   the call-in voices are heard there (they carry 250 m), and so are its guns (Alex, Nov 13 2026: "let the sounds play at the basis"). What is to be heard from the aircraft itself its script spawns on the bone "body".
   From the shot on its sounds are where it is. NULL = where the unit is */
static const float *air_sounds(const uint8_t *ent)
{
    const AirBlock *ab = ent && g_nPlanes && GetCurrentThreadId() == g_airThread ? air_of(ent) : NULL;
    return ab && ab->a.run && !air_shot(ent) ? ab->a.home + 9 : NULL;
}
static void *hk_snd_new(void *mgr, void *out, void *snd, const uint8_t *ent, int flags, const float *pos, void *ctx)
{
    const float *at = pos ? air_sounds(ent) : NULL;
    if (at && !memcmp(pos, ent + ENT_POS, 12)) { LOG_N(n_logSnd, 40, "aircraft #%d t=%u: a sound starts, at the spot it was called to and not %.0f m off", air_of(ent)->b.f.id, sim_now(), hypotf(pos[0] - at[0], pos[1] - at[1]) / 20.f); pos = at; }
    return f_sndNew(mgr, out, snd, ent, flags, pos, ctx);
}
static void hk_snd_move(uint8_t *list)
{
    const float *at = air_sounds(PTR(list, SL_ENT)); if (!at) { f_sndMove(list); return; }
    for (uint8_t *s = PTR(list, SL_FIRST), *end = PTR(list, SL_FIRST + 8); s != end; s += SL_STEP) if (U32(s, SL_HANDLE) != ~0u) f_sndAt((int)U32(s, SL_HANDLE), at);
}
/* A save in a run: as if it stood where it was called to, the bone at rest. The height goes into it only when slot 30 answers another one, so that has to be at home, too. The clip starts again after the load, as it always did */
static void *hk_save(void *ent, void *stream, void *model, void *x)
{
    AirBlock *ab = g_nPlanes ? air_of(ent) : NULL; uint8_t *b[AF_CHAIN], *e = ent; int n;
    if (!ab || !ab->a.run || !(n = air_chain(PTR(e, o_root), b)) || n != ab->a.nChain) return f_save(ent, stream, model, x);
    Air *a = &ab->a; void *ch = a->ch; float m[12], d[2], v[3]; Aff was; uint32_t fl = U32(ch, CH_FLAGS);
    memcpy(m, e + ENT_MAT, sizeof m); memcpy(d, &F32(ch, CH_DIR), sizeof d); memcpy(v, &F32(ch, CH_VEL), sizeof v); memcpy(was, bone_own(b[n - 1]), sizeof was);
    a->run = 0; memcpy(e + ENT_MAT, a->home, sizeof m); heading_of(a->home, &F32(ch, CH_DIR)); memset(&F32(ch, CH_VEL), 0, sizeof v); U32(ch, CH_FLAGS) = fl & ~(uint32_t)CF_NOSYNC; bone_set(b[n - 1], a->rest[n - 1]);
    void *r = f_save(ent, stream, model, x);
    a->run = 1; memcpy(e + ENT_MAT, m, sizeof m); memcpy(&F32(ch, CH_DIR), d, sizeof d); memcpy(&F32(ch, CH_VEL), v, sizeof v); U32(ch, CH_FLAGS) = fl; bone_set(b[n - 1], was); return r;
}

/* ---- the fall ----------------------------------------------------------------------- */
static void air_event(void *ent, const char *name)              /* the unit's {on "name"}, in a network game on the clients, too */
{
    if (g_noEvent || !(U32(ent, 0x30) & 2)) return;
    uint8_t *def = PTR(ent, o_entDef); if (!def || !PTR(def, o_defSet)) return;      /* no script: the engine would read it all the same */
    __attribute__((aligned(16))) uint8_t ctx[0x400], tag[0x80], msg[0x400]; memset(ctx, 0, sizeof ctx); memset(tag, 0, sizeof tag);
    f_ctxCtor(ctx, ent); f_tagCtor(tag, name);
    if (f_netEffect && f_netGame()) { memset(msg, 0, sizeof msg); void **m = f_netEffect(msg, ent, tag); if (m && *m) { ((void (*)(void *))(*(void ***)m)[1])(m); f_ctxDtor((uint8_t *)m + 0x10); } }
    f_fire(ctx, tag); f_tagDtor(tag); f_ctxDtor(ctx);
}
/* From here on it is a flyer that falls: its slots, its state as the shot found it. The wreck's skeleton comes a moment later or not at all */
static void air_falls(AirBlock *ab, uint8_t *ent, uint32_t now)
{
    Air *a = &ab->a; Flyer *f = &ab->b.f; void *ch = a->ch; float m[12], d[2] = { a->M[0], a->M[1] }, q[3] = { a->M[9], a->M[10], 0 }, v = hypotf(a->v[0], a->v[1]), k = v > 2900.f ? 2900.f / v : 1.f;
    int ran = a->run; a->run = 0; a->fell = 1; a->inAir = 1; a->tTum = now;
    if (!a->hullOf) { a->low = 0; a->top = 80.f; a->len = 150.f; a->wid = 120.f; }     /* it never had volumes in flight */
    memcpy(ab->b.slot, a->fly, sizeof a->fly); ab->b.magic = (void *)g_magic; *((uint8_t *)ch + CH_NOSLOPE) = 1;
    heading_of(a->M, d); F32(ch, CH_DIR) = d[0]; F32(ch, CH_DIR + 4) = d[1]; F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; U32(ch, CH_ROLL) &= ~0xFu;
    ground_fit(f, ch, m, q, d); float g0 = isfinite(m[11]) ? m[11] : a->M[11];
    f->init = f->adopted = f->falling = f->stays = 1; f->landed = f->phys = f->away = 0; f->slowT = 2.2f; f->num = o_num ? U16(ent, o_num) : 0;
    f->px = q[0]; f->py = q[1]; f->h = f->hold = f->fallZ = a->M[11]; f->g0 = f->ground = g0; f->yaw = f->psi = atan2f(d[1], d[0]); f->psiV = ran ? clampf(a->yawV, -1.f, 1.f) : 0; f->fallL = a->M[11] - g0 > 1.f ? a->M[11] - g0 : 1.f;
    f->vx = a->v[0] * k; f->vy = a->v[1] * k; f->vz = clampf(a->v[2], -1500.f, 250.f); f->up[0] = f->up[1] = 0; f->up[2] = 1.f; f->leanH = f->leanK = 0; f->hLow = a->low; f->hTop = a->top; f->hLen = a->len; f->hWid = a->wid; f->hRad = hypotf(a->len, a->wid);
    f->tFall = f->tLast = f->tMove = ran && now - a->tPose <= 2 * quant_ms() ? a->tPose : now - quant_ms(); f->unit = ent; fly_list(f, 1);       /* its first step is from there */
    a->turn = U16(ent, o_num ? o_num : ENT_FLAGS) & 1 ? 1.f : -1.f; double w = sqrt(a->w[0] * a->w[0] + a->w[1] * a->w[1] + a->w[2] * a->w[2]);
    for (int i = 0; i < 3; i++) a->w[i] *= w > 1.5 ? 1.5 / w : 1.0;
    a->w[0] += 0.5 * a->turn;                                   /* an engine is out: it rolls to that side */
    if (f_client && f_client()) f_noSync(ch, 0);                /* the server's one sends nothing until it is down: then this one is to lie where that lies */
    LOG_N(n_logAir, 200, "aircraft #%d t=%u is shot down at (%.0f, %.0f, %.0f), %.0f over the ground, %.0f units/s level, %.0f up, leans %.0f deg (hull %.0f to %.0f, half length %.0f, half width %.0f%s)", f->id, now, q[0], q[1], a->M[11], a->M[11] - g0, v, a->v[2],
          acos(a->R[8] > 1 ? 1 : a->R[8] < -1 ? -1 : a->R[8]) / DEG, a->low, a->top, a->len, a->wid, a->hullOf ? "" : ", not measured");
}
/* how low its hull comes under the entity's origin, leaning by R about the body */
static float air_dip(const Air *a, const double *R)
{
    double z = 1e9;
    for (int i = 0; i < 8; i++) {
        double p[3] = { (i & 1 ? a->len : -a->len) - a->mid[0], (i & 2 ? a->wid : -a->wid) - a->mid[1], (i & 4 ? a->top : a->low) - a->mid[2] }, q = a->mid[2] + p[0] * R[2] + p[1] * R[5] + p[2] * R[8];
        if (q < z) z = q;
    }
    return (float)z;
}
/* The hull in its fall: all bones at rest, "basis" turned about the body. It noses down along its course, 38 degrees at most, and rolls to one side, heavily: a spring that takes a second and a half, from the lean and the
   turn the clip had. It may lean only as far as there is air under it: the nose comes down first, the tail falls after it, and it lies as the ground does */
static void air_hull(AirBlock *ab, uint8_t *ent, uint8_t **b, int n, uint32_t now)
{
    Air *a = &ab->a; const Flyer *f = &ab->b.f; double S[9], I[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, e[3]; Aff D, B; (void)ent;
    float dt = (now - a->tTum) * 0.001f, air = f->h - f->g0;
    if (!(U16(b[n - 1], BO_FLAGS) & BO_SHOWN)) return;
    if (f->landed) memcpy(S, I, sizeof S);
    else {
        if (dt > 0.2f) dt = 0.2f;
        for (int k = 0; k < 8 && dt > 0; k++) {
            float g[12], h = dt / 8.f; attitude(g, 1.f, 0.f, a->turn * 28.f * DEG, clampf(atan2f(-f->vz, hypotf(f->vx, f->vy) + 1.f), 0, 38.f * DEG));
            double T[9]; for (int i = 0; i < 9; i++) T[i] = g[i];
            turn_to(a->R, T, e); for (int i = 0; i < 3; i++) a->w[i] += (2.6 * e[i] - 2.9 * a->w[i]) * h;
            turn_by(a->R, a->w, h, a->R);
        }
        a->tTum = now; memcpy(S, a->R, sizeof S);
        float low = a->low - fmaxf(air, 0.f) - 1.f;
        if (air_dip(a, S) < low) {
            double lo = 0, hi = 1; turn_to(I, a->R, e);
            for (int k = 0; k < 12; k++) { double c = 0.5 * (lo + hi); turn_by(I, e, c, S); if (air_dip(a, S) < low) hi = c; else lo = c; }
            turn_by(I, e, lo, S);
        }
    }
    memcpy(D, S, sizeof S); for (int i = 0; i < 3; i++) D[9 + i] = a->mid[i] - (a->mid[0] * S[i] + a->mid[1] * S[3 + i] + a->mid[2] * S[6 + i]);
    memcpy(B, a->rest[n - 1], sizeof B); B[9] = B[10] = B[11] = 0; af_mul(B, D, B);
    for (int i = 0; i < n - 1; i++) bone_set(b[i], a->rest[i]);
    bone_set(b[n - 1], B);
}
static void hk_air_fall(void *ch)                               /* slot 32 from the shot on */
{
    AirBlock *ab = AIR(ch); Air *a = &ab->a; Flyer *f = &ab->b.f; uint8_t *ent = PTR(ch, CH_ENT), *b[AF_CHAIN]; int n;
    hk_tick(ch);
    if (!ent) return;
    if ((n = air_chain(PTR(ent, o_root), b)) && air_rest(a, ent, PTR(ent, o_root), n)) air_hull(ab, ent, b, n, sim_now());       /* the wreck's bones came at rest in this quant */
    if (!a->inAir || !f->landed) return;
    a->inAir = 0; if (!f_client || !f_client()) { f_noSync(ch, 0); LOG_N(n_logAir, 200, "aircraft #%d t=%u is down at (%.0f, %.0f, %.0f), %.0f m from the spot it was called to", f->id, sim_now(), F32(ent, ENT_POS), F32(ent, ENT_POS + 4), F32(ent, ENT_POS + 8), hypotf(F32(ent, ENT_POS) - a->home[9], F32(ent, ENT_POS + 4) - a->home[10]) / 20.f); air_event(ent, "air_crash"); }
}

/* ---- the slots ---------------------------------------------------------------------- */
/* the water over a spot, -1e9 = there is none */
static float water_at(float x, float y)
{
    void *scene = *g_scene; float p[3] = { x, y, 0 }; if (!scene) return -1e9f;
    p[2] = f_ground(p); return f_surface(scene, p) && isfinite(p[2]) ? p[2] : -1e9f;
}
static void *hk_air_fit(void *ch, float *out, const float *pos, const float *dir)
{
    AirBlock *ab = AIR(ch); Air *a = &ab->a; const uint8_t *ent = PTR(ch, CH_ENT); float dx, dy;
    if (a->homing) { memcpy(out, a->home, sizeof a->home); return out; }
    if (!a->run || !ent) {
        void *r = ab->b.f.o_fit(ch, out, pos, dir); float x = out[9], y = out[10], w = ent ? water_at(x, y) : -1e9f;
        /* it crosses a lake on the water, not along the bottom, and is called from there: these aircraft had a boat chassis beside the track one for that */
        if (w > out[11] + 1.f && !air_shot(ent)) { facing(ch, dir, &dx, &dy); attitude(out, dx, dy, 0, 0); out[9] = x; out[10] = y; out[11] = w; }
        return r;
    }
    if ((const uint8_t *)out == ent + ENT_MAT || (!pos && !dir)) { memcpy(out, a->M, sizeof a->M); return out; }
    facing(ch, dir, &dx, &dy); attitude(out, dx, dy, 0, 0); out[9] = pos ? pos[0] : a->M[9]; out[10] = pos ? pos[1] : a->M[10]; out[11] = a->M[11];      /* and if it stood there: as high as now */
    return out;
}
static void hk_air_tick(void *ch)
{
    AirBlock *ab = AIR(ch); Air *a = &ab->a; Flyer *f = &ab->b.f; uint8_t *ent = PTR(ch, CH_ENT);
    if (ent) air_list(ab, 1);
    if (a->run && ent && air_shot(ent)) { air_falls(ab, ent, sim_now()); hk_air_fall(ch); return; }
    if (!a->run || !ent) {
        /* Called while it still drives there: it stops where it was called, for there its smoke and its pings are. Switched off at 200 km/h the engine lets it roll on for 40 to 65 m and turn
           (0x874300, 0x870DB0). GEM Melee stops the units with the tag chassis_halt, but only on the engine's own table of the track chassis */
        if (ent && (U32(ch, CH_FLAGS) & 1)) {
            if (F32(ch, CH_SPEED) != 0) LOG_N(n_logHalt, 60, "aircraft #%d t=%u: called at %.0f km/h, it stops at (%.0f, %.0f)", f->id, sim_now(), fabsf(F32(ch, CH_SPEED)) * 180.f, F32(ent, ENT_POS), F32(ent, ENT_POS + 4));
            F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; F32(ch, CH_VEL) = F32(ch, CH_VEL + 4) = F32(ch, CH_VEL + 8) = 0; U32(ch, CH_ROLL) &= ~0xFu;
        }
        f->o_tick(ch); return;
    }
    /* in a run the clip moves it, nobody else: no speed, no key, no "it moves" (its script hides an aircraft that drives off) */
    uint32_t keys = U32(ch, CH_KEYS); U32(ch, CH_KEYS) = 0; F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; U32(ch, CH_ROLL) &= ~0xFu; U32(ch, CH_ROUTET) = sim_now() + 1000;
    f->o_tick(ch);
    U32(ch, CH_KEYS) = keys; F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; U32(ch, CH_EVT) &= ~0x10u;
    if (!air_held(ent) && memcmp(ent + ENT_MAT, a->M, sizeof a->M) && !air_place(ab, ent, a->M)) return;
    air_speed(a, ch);
}
static int hk_air_rail(void *ch, void *mv, int mode) { AirBlock *ab = AIR(ch); return ab->a.run && mode != 1 ? 5 : ab->b.f.o_rail(ch, mv, mode); }       /* an order in a run: failed. 1 = it ends */
static void hk_air_move(void *ch, const float *pos, const float *dir, float dist) { AirBlock *ab = AIR(ch); if (!ab->a.run) ab->b.f.o_move(ch, pos, dir, dist); }
static void hk_air_route(void *ch, void *cursor) { AirBlock *ab = AIR(ch); if (!ab->a.run) ab->b.f.o_route(ch, cursor); }
static char hk_air_awake(void *ch) { AirBlock *ab = AIR(ch); return !ab->a.listed || ab->a.run || ab->b.f.o_awake(ch); }
static char hk_air_down(void *ch) { AirBlock *ab = AIR(ch); return ab->a.run ? 0 : ab->b.f.o_down(ch); }
static char hk_air_slope(void *ch) { AirBlock *ab = AIR(ch); return ab->a.run ? 0 : ab->b.f.o_slope(ch); }
static int air_class_for(void *ch, uint8_t **sp) __asm__("flyer_air_class_for") __attribute__((used));
static int air_class_for(void *ch, uint8_t **sp)               /* see class_for() */
{
    AirBlock *ab = AIR(ch);
    return !ab->a.run || !g_heliRet || (sp[0] == g_heliRet && sp[6] != g_runRet) ? ab->b.f.o_class(ch) : 7;
}
__attribute__((naked)) static int hk_air_class(void *ch) { __asm__("movq %rsp, %rdx\n\tjmp flyer_air_class_for"); }

static void *hk_air_dtor(void *ch, unsigned flags) { AirBlock *ab = AIR(ch); air_list(ab, 0); ab->a.listed = -1; return hk_dtor(ch, flags); }
static AirBlock *air_attach(void *ch);
static void *hk_air_new(void *src) { void *ch = AIR(src)->b.f.o_new(src); if (ch) air_attach(ch); return ch; }
static AirBlock *air_attach(void *ch)
{
    void **vt = VT(ch); if (vt != V_TRACK) return NULL;
    AirBlock *ab = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *ab); if (!ab) return NULL;
    Block *b = &ab->b; void **s = b->slot; Air *a = &ab->a;
    b->magic = (void *)g_airMagic; b->self = &b->f; b->col = vt[-1]; a->ch = ch;
    memcpy(s, vt, sizeof b->slot); settings_default(&b->f); flyer_slots(b);
    memcpy(a->fly, s, sizeof a->fly); a->fly[S_DTOR] = (void *)hk_air_dtor; a->fly[S_NEW] = (void *)hk_air_new; a->fly[S_TICK] = (void *)hk_air_fall;
    memcpy(s, vt, sizeof b->slot);
    s[S_DTOR] = (void *)hk_air_dtor; s[S_NEW] = (void *)hk_air_new; s[S_FIT] = (void *)hk_air_fit; s[S_TICK] = (void *)hk_air_tick; s[S_RAIL] = (void *)hk_air_rail; s[S_MOVE] = (void *)hk_air_move; s[S_ROUTE] = (void *)hk_air_route;
    s[S_AWAKE] = (void *)hk_air_awake; s[S_DOWN] = (void *)hk_air_down; s[S_SLOPE] = (void *)hk_air_slope; s[S_CLASS] = (void *)hk_air_class;
    b->f.id = (int)InterlockedIncrement(&g_made); InterlockedIncrement(&g_live);
    __atomic_thread_fence(__ATOMIC_SEQ_CST); VT(ch) = s; return ab;
}
/* the type record's create(). It keeps the name "track": a unit with several chassis is saved with their names, and the aircraft had two */
static void *air_create(void)
{
    uint8_t *ch = f_trackCreate();
    if (ch && !g_airOff) air_attach(ch);
    return ch;
}
static Rec g_airRec = { "airframe", air_create };              /* flyer_register() puts it into the list */

/* ---- finders ------------------------------------------------------------------------ */
static uint8_t *af_text(const char *s) { size_t m = strlen(s) + 1; for (uint8_t *p = g_rdata.p; (p = find_bytes(p, (size_t)(g_rdata.p + g_rdata.n - p), s, m)); p++) if (p == g_rdata.p || !p[-1]) return p; return NULL; }
static uint8_t *af_lea(const uint8_t *want, int which)
{
    for (uint8_t *p = g_text.p; p + 7 <= g_text.p + g_text.n; p++) if ((p[0] & 0xF8) == 0x48 && p[1] == 0x8D && (p[2] & 0xC7) == 5 && rel32_target(p, 3, 7) == want && !which--) return p;
    return NULL;
}
static uint8_t *af_call(uint8_t *p, size_t n, uint8_t **site) { for (; n--; p++) if (*p == 0xE8 && in_text(rel32_target(p, 1, 5))) { if (site) *site = p; return rel32_target(p, 1, 5); } return NULL; }
static uint8_t *af_only_call(const uint8_t *fn)                 /* the one call there is of a function */
{
    uint8_t *hit = NULL; for (uint8_t *p = g_text.p; p + 5 <= g_text.p + g_text.n; p++) if (*p == 0xE8 && rel32_target(p, 1, 5) == fn) { if (hit) return NULL; hit = p; }
    return hit;
}
static const char *air_find(void)
{
    int n; uint8_t *s = af_text("scene:quant.anim"), *p = s ? af_lea(s, 0) : NULL, *c = NULL;
    g_animCall = g_saveCall = NULL; f_setLocal = NULL; f_boneFind = NULL; f_model = NULL; f_noSync = NULL; f_regrid = NULL; o_root = o_ownName = 0;
    /* lea rdx, "scene:quant.anim"; call; call; for (all animation systems) quant(); call. That last one: GEM Cloth sends it through itself, too */
    if (!p || af_lea(s, 1) || p[7] != 0xE8) return "the animation stage was NOT found";
    for (uint8_t *q = p + 12; q < p + 0x60 && !c; q++) if (!memcmp(q, "\xFF\x50\x10\x48\x83\xC3\x08\x48\x3B\xDF\x75", 11)) c = q + 12;
    if (c && !memcmp(c, "\x4C\x89\xAC\x24", 4)) c += 8;        /* the server keeps a register there */
    if (!c || *c != 0xE8) return "the end of the animation stage was NOT found";
    if (!(p = find_sig_one(SIG_SETLOCAL, &n))) return "the function that moves a bone was NOT found";
    f_setLocal = (SetLocalFn)p;
    if (!(p = find_sig_one(SIG_BONEFIND, &n))) return "the search for a bone was NOT found";
    for (int i = 0x30; i < 0x48; i++) if (p[-i - 1] == 0xCC && p[-i] != 0xCC) { f_boneFind = (BoneFindFn)(p - i); break; }
    if (!f_boneFind || !find_bytes((uint8_t *)f_boneFind, 0x48, "\x48\x8D\x97\x88\x01\x00\x00", 7)) return "the search for a bone was not recognised";
    /* cmp qword [entity + skeleton's name, length], 0; cmove ecx <- the def's name; call the prototype; its root bone */
    if (!(p = find_sig_one(SIG_MODEL, &n)) || !o_skel || rd32(p + 3) != o_skel + 0x10) return "the lookup of a unit's model was NOT found";
    for (int i = 5, k = 0; i < 0x18; i++) {                     /* mov ecx, skeleton's name; mov eax, the def's: in either order */
        if (p[-i] == 0xB9 && rd32(p - i + 1) == o_skel) k = 1;
        if (p[-i] == 0xB8 && !o_ownName && rd32(p - i + 1) >= 0x40 && rd32(p - i + 1) <= 0x1000) o_ownName = rd32(p - i + 1);
        if (i == 0x17 && !k) o_ownName = 0;
    }
    for (int i = 0x13; i < 0x24; i++) if (!memcmp(p + i, "\x48\x8B\x88", 3)) { o_root = rd32(p + i + 3); break; }
    f_model = (ModelFn)rel32_target(p + 14, 1, 5);
    if (o_ownName < 0x40 || o_ownName > 0x1000 || o_root < 0x40 || o_root > 0x1000 || !in_text((void *)f_model)) return "the lookup of a unit's model was not recognised";
    if (!(f_noSync = (NoSyncFn)find_sig_one(SIG_NOSYNC, &n))) return "the netcode's switch for a unit's place was NOT found";
    if (!(f_regrid = (RegridFn)find_sig_one(SIG_REGRID, &n))) return "the collision grid's refresh was NOT found";
    g_animCall = c; g_noSave = "the engine's save of a unit was NOT found";
    if ((p = find_sig_one(SIG_SAVE, &n)) && (g_saveCall = af_only_call(p))) g_noSave = NULL;
    return NULL;
}
static const char *air_find_event(void)
{
    static const char no[] = "the engine's script events were NOT found"; uint8_t *s = af_text("start_healing"), *ev = af_text("EVENT: "), *fn[5], *p, *at; int i, ok = 0;
    f_netEffect = NULL; f_netGame = NULL; if (!s || !ev) return no;
    for (int k = 0; k < 8 && !ok && (p = af_lea(s, k)); k++) {
        for (i = 0; i < 5; i++) { if (!(fn[i] = af_call(p, 0x40, &at))) break; p = at + 5; }
        if (i < 5 || memcmp(fn[4], "\x48\x83\xC1\x38\xE9", 5) || !find_bytes(fn[1], 0x20, "\x48\x89\x11", 3)) continue;
        for (uint8_t *q = fn[2]; q < fn[2] + 0x100 && !ok; q++) if (*q == 0xE8) { uint8_t *t = rel32_target(q, 1, 5); if (in_text(t)) for (int j = 0; j < 0x400 && !ok; j++) if ((t[j] == 0x8D || t[j] == 0x8B) && (t[j + 1] & 0xC7) == 5 && rel32_target(t + j, 2, 6) == ev) ok = 1; }
    }
    if (!ok) return no;
    o_entDef = o_defSet = 0;
    for (uint8_t *q = fn[2]; q < fn[2] + 0x80; q++) if ((q[0] & 0xF8) == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x80 && (q[7] & 0xF8) == 0x48 && q[8] == 0x8B && (q[9] & 0xC0) == 0x40 && rd32(q + 3) > 0x100 && rd32(q + 3) < 0x1000) { o_entDef = rd32(q + 3); o_defSet = q[10]; break; }
    if (!o_entDef || !o_defSet) return no;
    f_tagCtor = (void (*)(void *, const char *))fn[0]; f_ctxCtor = (void *(*)(void *, void *))fn[1]; f_fire = (void (*)(void *, const void *))fn[2]; f_ctxDtor = (void (*)(void *))fn[3]; f_tagDtor = (void (*)(void *))fn[4];
    void **vt = find_vtable_rtti(".?AUeInstruction_effect@Action@Interface@@"); uint8_t *c[6];
    if (vt && in_text(vt[3])) {
        for (i = 0, p = vt[3]; i < 6; i++) { if (!(c[i] = af_call(p, 0x40, &at))) break; p = at + 5; }
        if (i == 6 && c[0] == fn[1] && c[3] == fn[3] && c[4] == fn[2] && c[5] == fn[3] && find_bytes(c[2], 0x90, "\x48\x8D\x4E\x10", 4)) { f_netGame = (uint8_t (*)(void))c[1]; f_netEffect = (void *(*)(void *, void *, const void *))c[2]; }
    }
    return NULL;
}
/* the start of a sound by its name calls the start of a sound; so does the one for a gun's shot. And the one place that takes a unit's sounds along */
static const char *air_find_sound(void)
{
    int n, k = 0; uint8_t *p = find_sig_one(SIG_SNDNAMED, &n), *c = NULL, *to = p ? af_call(p, 0x40, &c) : NULL;
    f_sndAt = NULL; to = to ? af_call(c + 5, 0x40, &c) : NULL; if (!to) return "the start of a sound was NOT found";
    for (uint8_t *q = g_text.p; q + 5 <= g_text.p + g_text.n; q++) if (*q == 0xE8 && rel32_target(q, 1, 5) == to) { if (k < 2) g_sndCall[k] = q; k++; }
    if (k != 2) return "the start of a sound was not recognised";
    if (!(p = find_sig_one(SIG_SNDMOVE, &n)) || !(g_sndCall[2] = af_only_call(p))) return "what takes a unit's sounds along was NOT found";
    f_sndAt = (void (*)(int, const float *))rel32_target(p + 55, 1, 5); return in_text((void *)f_sndAt) ? NULL : "what moves a sound was not recognised";
}
/* the brain's "this is your squad now": out of the old one first */
static void air_find_squad(void)
{
    int n; uint8_t *p = find_sig_one(SIG_SQUAD, &n), *to = p ? rel32_target(p + 55, 1, 5) : NULL; f_leave = NULL;
    if (o_brain && to && in_text(to) && rd32(p + 24) == o_group && rd32(p + 42) == o_group && find_bytes(to, 0x120, (const char *)&o_leader, 4)
        && find_bytes(to, 0x20, "\x48\x8B\x91\x88\x00\x00\x00", 7) && find_bytes(to, 0x20, "\x48\x8B\x89\x80\x00\x00\x00", 7)) f_leave = (void (*)(void *, void *))to;
}
static void air_install(void)
{
    if (f_anim) return;                                         /* a second start in one process (the offline tests) */
    air_find_squad();
    g_airOff = cfg_air ? air_find() : "Airframes=0"; g_noEvent = air_find_event(); g_noSound = air_find_sound();
    if (!g_airOff) g_airOff = redirect(g_animCall, (void *)hk_anim, (void **)&f_anim);
    if (!g_airOff && !g_noSave) g_noSave = redirect(g_saveCall, (void *)hk_save, (void **)&f_save);
    if (!g_airOff && !g_noSound) {
        void *w; if (!(g_noSound = redirect(g_sndCall[2], (void *)hk_snd_move, (void **)&f_sndMove)) && !(g_noSound = redirect(g_sndCall[0], (void *)hk_snd_new, (void **)&f_sndNew))) g_noSound = redirect(g_sndCall[1], (void *)hk_snd_new, &w);
    }
    logf_("chassis \"airframe\"     %s%s", g_airOff ? "OFF, an aircraft is found and shot at where it was called to, as before: " : "ON: an aircraft is where one sees it", g_airOff ? g_airOff : "");
    if (g_airOff) return;
    logf_("engine: after the animations exe+0x%llX -> exe+0x%llX%s, move bone exe+0x%llX, find bone exe+0x%llX, model exe+0x%llX (own name +0x%X, root +0x%X), no sync exe+0x%llX, regrid exe+0x%llX", EXE_OFF(g_animCall), EXE_OFF(f_anim), in_text((void *)f_anim) ? "" : " (another dll's, chained)",
          EXE_OFF(f_setLocal), EXE_OFF(f_boneFind), EXE_OFF(f_model), o_ownName, o_root, EXE_OFF(f_noSync), EXE_OFF(f_regrid));
    if (g_noSave) logf_("a battle saved while an aircraft flies holds the wrong place for it: %s", g_noSave); else logf_("engine: save of a unit, call exe+0x%llX -> exe+0x%llX", EXE_OFF(g_saveCall), EXE_OFF(f_save));
    if (g_noSound) logf_("an aircraft's sounds go along with it, the call-in voices, too: %s", g_noSound); else logf_("engine: a sound starts, calls exe+0x%llX and exe+0x%llX, and goes along with its unit, call exe+0x%llX", EXE_OFF(g_sndCall[0]), EXE_OFF(g_sndCall[1]), EXE_OFF(g_sndCall[2]));
    if (f_leave) logf_("engine: out of a squad exe+0x%llX", EXE_OFF(f_leave)); else logf_("the way out of a squad was NOT found in the engine: units once sent off together with an aircraft go after it when it is steered by hand in its run");
    if (g_noEvent) logf_("{on \"air_crash\"} does not come: %s", g_noEvent); else logf_("engine: script event exe+0x%llX, to the clients %s", EXE_OFF(f_fire), f_netEffect ? "found" : "NOT found: theirs crash without it");
}
