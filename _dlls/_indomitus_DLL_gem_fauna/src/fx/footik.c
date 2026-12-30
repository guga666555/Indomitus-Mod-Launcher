/* GEM Fauna - foot IK: feet follow the ground (0.17.0; solve replaced in 0.17.1, see footik_core.c)
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 *
 * A unit whose model carries foot markers gets its legs bent so each marked foot keeps the height the clip gives it
 * above the ground UNDER THAT FOOT (the engine places a foot-chassis unit upright at the terrain height under its
 * origin, so on a slope the uphill feet sink and the downhill feet hang). Mod side (see the README, "Foot IK"):
 *   {bone "footik_<leg>" {Position x y z}}   marker under the last leg bone, at the point that touches the ground
 *   {bone "footik_<leg>_<n>" ...}            empty wrapper bones (no matrix) around the leg bones that may bend
 * Any unit, any rig, any number of legs up to 16; the three wrappers nearest the marker are used. No def prop.
 *
 * Engine side (addresses re-derived at start-up; game / editor / server 1.069):
 *   - eActor's constructor and destructor (entry hooks through a register-preserving stub): the list of living units.
 *     A new unit's skeleton is looked at once, 30 quants after it was made; only units with a marker stay listed.
 *   - the call that ends the animation stage of the scene quant ("scene:quant.anim": begin call, the loop over the
 *     running animations, end call <- redirected; GEM Cloth redirects the same call and the two chain): after the
 *     clips have posed every skeleton and before the collision stage, the legs of the listed units are solved and the
 *     wrappers' local matrices written with the engine's own eBone::SetLocal (double version, quiet).
 *   - called only: eBone::SetLocal, eBone::UpdateWorld, the terrain height query.
 * Hit volumes follow the bones (the engine rebuilds a volume when its bone's change counter moved); the unit's
 * path obstacle is built from the entity's placement and does not change. Simulation: every multiplayer peer and
 * the dedicated server must run the same dll.
 *
 * The solve itself (no engine, no Windows) is footik_core.c; tests/footik_core_test.c runs it on a fake skeleton.
 * The entry stub's bytes are footik_stub.h; tests/footik_stub_test.c runs them.
 */

/* ------------------------------------------------------------------------------------ */
/* finders (both builds: the offline check runs them on the three exes)                 */
/* ------------------------------------------------------------------------------------ */
static uint8_t *g_fkSetLocal, *g_fkUpdateWorld, *g_fkGetHeight, *g_fkAnimSite, *g_fkActorCtor, *g_fkActorDtor;
static int32_t *g_fkTickMs;
#define FK_BONE_FLAGS  0x10        /* u16: bit 0 world dirty, bit 2 local may be set */
#define FK_BONE_LOCAL  0x48        /* double[12], rows X Y Z T */
#define FK_BONE_WORLD  0xD8        /* double[12] */
#define FK_BONE_PARENT 0x138
#define FK_BONE_CHBEG  0x158
#define FK_BONE_CHEND  0x160
#define FK_BONE_NAME   0x1C8       /* MSVC std::string */
#define FK_ENT_ROOT    0xB0        /* entity -> root bone */
#define FK_ENT_MATRIX  0x50        /* entity placement: float[12], rows X Y Z T */

/* "48 8B ?? 05": first match in [from, from+n), *count = number of matches (count may be NULL: stops at the first) */
static uint8_t *fk_pat(uint8_t *from, size_t n, const char *pat, int *count)
{
    uint8_t b[96], m[96], *first = NULL; size_t len = 0; int c = 0;
    for (const char *s = pat; *s && len < sizeof b; ) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (*s == '?') { b[len] = 0; m[len] = 0; } else { b[len] = (uint8_t)strtoul(s, NULL, 16); m[len] = 1; }
        len++; while (*s && *s != ' ') s++;
    }
    for (size_t i = 0; len && i + len <= n; i++) {
        if (from[i] != b[0]) continue;
        size_t k = 1; while (k < len && (!m[k] || from[i + k] == b[k])) k++;
        if (k < len) continue;
        if (!first) first = from + i;
        c++;
        if (!count) break;
    }
    if (count) *count = c;
    return first;
}

static int find_footik(void)
{
    int n;
    g_fkSetLocal = g_fkUpdateWorld = g_fkGetHeight = g_fkAnimSite = g_fkActorCtor = g_fkActorDtor = NULL; g_fkTickMs = NULL;
    /* eBone::SetLocal(bone, const double m[12], bool quiet): test byte [rcx+10],4 ... movups [rdx] -> [rcx+48] */
    uint8_t *p = fk_pat(g_text.p, g_text.n, "48 89 5C 24 08 57 48 83 EC 50 F6 41 10 04 41 0F B6 F8 48 8B D9 74 ?? 0F 10 02 0F 11 41 48", &n);
    if (n != 1) { logf_("footik: eBone::SetLocal - %d matches", n); return 0; }
    g_fkSetLocal = p;
    /* eBone::UpdateWorld(bone): world (+0xD8) = local (+0x48) x parent world */
    p = fk_pat(g_text.p, g_text.n, "48 89 5C 24 08 57 48 81 EC 80 00 00 00 0F 10 41 48 48 8D 99 D8 00 00 00", &n);
    if (n != 1) { logf_("footik: eBone::UpdateWorld - %d matches", n); return 0; }
    g_fkUpdateWorld = p;
    /* float GetHeight(const float pos[3]): the terrain under a point (mov rax,[rip+scene]; mov rdx,rcx; mov rcx,[rax+18]; ... jmp sampler) */
    p = fk_pat(g_text.p, g_text.n, "48 8B 05 ?? ?? ?? ?? 48 8B D1 48 8B 48 18 48 85 C9 75 04 0F 57 C0 C3 45 33 C0 E9", &n);
    if (n != 1) { logf_("footik: terrain height query - %d matches", n); return 0; }
    g_fkGetHeight = p;
    /* the quant length in ms: what the engine's own IK bones ease by (after their clamp call: movd xmm0,[rip+ms]) */
    p = fk_pat(g_text.p, g_text.n, "FF 90 08 01 00 00 F2 0F 10 B3 28 02 00 00 48 8D BB 00 02 00 00 66 0F 6E 05", &n);
    if (n != 1) { logf_("footik: quant length - %d matches", n); return 0; }
    g_fkTickMs = (int32_t *)(p + 29 + *(int32_t *)(p + 25));
    if (!in_data(g_fkTickMs)) { logf_("footik: quant length is not a .data global"); return 0; }
    /* bone layout: parent +0x138 next to the dirty bit (+0x10), children +0x158 / +0x160, name (std::string) +0x1C8 */
    fk_pat(g_text.p, g_text.n, "48 8B 99 38 01 00 00 48 85 DB 74 ?? F6 43 10 01", &n);
    if (n < 1) { logf_("footik: bone parent offset not confirmed"); return 0; }
    fk_pat(g_text.p, g_text.n, "48 8B BB 60 01 00 00 48 8B 9B 58 01 00 00 48 3B DF 74", &n);
    if (n < 1) { logf_("footik: bone children offset not confirmed"); return 0; }
    fk_pat(g_text.p, g_text.n, "48 8D 8B C8 01 00 00 48 83 79 18 0F 76 03 48 8B 09", &n);
    if (n < 1) { logf_("footik: bone name offset not confirmed"); return 0; }
    /* the animation stage: lea "scene:quant.anim"; call; call BEGIN; call LIST; loop { obj->Quant() }; call END */
    uint8_t *s = find_cstr("scene:quant.anim"), *lea = s ? find_lea_to(s, 0) : NULL;
    if (!lea || find_lea_to(s, 1)) { logf_("footik: scene:quant.anim stage not found"); return 0; }
    p = fk_pat(lea + 7, 0x60, "E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 78 08 48 8B 18 48 3B DF 74 ?? 48 8B 0B 48 85 C9 74 ?? 48 8B 01 FF 50 10 48 83 C3 08 48 3B DF 75", NULL);
    if (!p) { logf_("footik: animation stage loop not recognised"); return 0; }
    uint8_t *begin = p + 5 + *(int32_t *)(p + 1), *q = p + 45;
    if ((q[0] & 0xF8) == 0x48 && q[1] == 0x89 && q[3] == 0x24) {         /* the server stores a local first: mov [rsp+disp],r64 */
        if ((q[2] & 0xC7) == 0x84) q += 8; else if ((q[2] & 0xC7) == 0x44) q += 5;
    }
    if (q[0] == 0xE8) {
        uint8_t *t = q + 5 + *(int32_t *)(q + 1);
        if (t == begin || !in_text(t)) g_fkAnimSite = q;                 /* END is BEGIN's function; not exe code = another dll's redirect (chained) */
    }
    if (!g_fkAnimSite) { logf_("footik: the call that ends the animation stage was not found"); return 0; }
    /* eActor: the two functions that load its vtable are the constructor and the destructor; the destructor is the
       one the vtable's own slot 0 (scalar deleting destructor) calls */
    void **vt = find_vtable_rtti(".?AVeActor@@");
    if (!vt) { logf_("footik: eActor vtable not found (RTTI)"); return 0; }
    uint32_t fn[3] = { 0, 0, 0 }; int nf = 0;
    for (int k = 0; k < 16 && nf < 3; k++) {
        uint8_t *r = find_lea_to(vt, k); uint32_t f;
        if (!r) break;
        if (!(f = func_of(r))) continue;
        int i = 0; while (i < nf && fn[i] != f) i++;
        if (i == nf) fn[nf++] = f;
    }
    if (nf != 2) { logf_("footik: eActor's vtable is loaded by %d functions (2 expected)", nf); return 0; }
    uint8_t *sdd = (uint8_t *)vt[0];
    if (!in_text(sdd)) { logf_("footik: eActor vtable slot 0 is not exe code (replaced by another dll?)"); return 0; }
    for (uint8_t *q = sdd; q < sdd + 0x40 && !g_fkActorDtor; q++) {
        if (q[0] != 0xE8) continue;
        uint8_t *t = q + 5 + *(int32_t *)(q + 1);
        if (t == g_base + fn[0]) { g_fkActorDtor = t; g_fkActorCtor = g_base + fn[1]; }
        else if (t == g_base + fn[1]) { g_fkActorDtor = t; g_fkActorCtor = g_base + fn[0]; }
    }
    if (!g_fkActorDtor) { logf_("footik: eActor's destructor was not told apart from its constructor"); return 0; }
    if (!prologue_len(g_fkActorCtor) || !prologue_len(g_fkActorDtor)) { logf_("footik: eActor constructor / destructor prologue not relocatable"); return 0; }
    logf_("footik: SetLocal exe+0x%llX, UpdateWorld exe+0x%llX, terrain height exe+0x%llX, quant ms exe+0x%llX, end of animation stage exe+0x%llX%s, eActor ctor exe+0x%llX dtor exe+0x%llX",
          EXE_OFF(g_fkSetLocal), EXE_OFF(g_fkUpdateWorld), EXE_OFF(g_fkGetHeight), EXE_OFF(g_fkTickMs), EXE_OFF(g_fkAnimSite),
          in_text(g_fkAnimSite + 5 + *(int32_t *)(g_fkAnimSite + 1)) ? "" : " (already redirected by another dll: chained)",
          EXE_OFF(g_fkActorCtor), EXE_OFF(g_fkActorDtor));
    return 1;
}

#ifndef FX_TEST
#include "footik_core.c"
#include "footik_stub.h"

/* ------------------------------------------------------------------------------------ */
/* the unit list                                                                        */
/* ------------------------------------------------------------------------------------ */
#define FK_MAX_UNITS   256
#define FK_PEND_AGE    30             /* quants a new unit waits before its bones are looked at */
#define FK_PEND_GIVEUP 1800           /* ... and how long a unit without a skeleton is kept waiting */
typedef struct { uint8_t *ent; int age; } FkPend;
static CRITICAL_SECTION g_fkLock;
static FkPend *g_fkPend; static int g_fkNPend, g_fkCapPend;
static uint8_t *g_fkUnit[FK_MAX_UNITS]; static int g_fkNUnit, g_fkFullLogged;
static unsigned g_fkQuant;
static int g_wantFootIk = 1, g_okFootIk, g_fkDebug;
static double g_fkOffGround = 20.0;            /* world units: the body further than this from the terrain = legs go back to the clip */
static FkConfig g_fkCfg;
static FkEngine g_fkEng;
static void *(*g_fkAnimOrig)(void *, void *, void *, void *);

static void fk_on_ctor(uint8_t *self)
{
    EnterCriticalSection(&g_fkLock);
    if (g_fkNPend == g_fkCapPend && g_fkCapPend < 65536) {
        int nc = g_fkCapPend ? g_fkCapPend * 2 : 256; FkPend *np = realloc(g_fkPend, (size_t)nc * sizeof *np);
        if (np) { g_fkPend = np; g_fkCapPend = nc; }
    }
    if (g_fkNPend < g_fkCapPend) { g_fkPend[g_fkNPend].ent = self; g_fkPend[g_fkNPend].age = 0; g_fkNPend++; }
    LeaveCriticalSection(&g_fkLock);
}
static void fk_on_dtor(uint8_t *self)
{
    EnterCriticalSection(&g_fkLock);
    for (int i = 0; i < g_fkNPend; i++) if (g_fkPend[i].ent == self) { g_fkPend[i] = g_fkPend[--g_fkNPend]; i--; }
    for (int i = 0; i < g_fkNUnit; i++) if (g_fkUnit[i] == self) { g_fkUnit[i] = g_fkUnit[--g_fkNUnit]; i--; }
    LeaveCriticalSection(&g_fkLock);
}

static void fk_frame(const uint8_t *ent, FkV3 *pos, FkV3 *up)
{
    const float *m = (const float *)(ent + FK_ENT_MATRIX);
    *up = fk_v(m[6], m[7], m[8]); *pos = fk_v(m[9], m[10], m[11]);
}
/* markers in this unit's skeleton; -1 = no skeleton yet. log: one line per leg. */
static int fk_scan(uint8_t *ent, int log)
{
    void *stack[1024]; int sp = 0, seen = 0, markers = 0; void *root = *(void **)(ent + FK_ENT_ROOT);
    FkV3 pos, up;
    if (!root) return -1;
    fk_frame(ent, &pos, &up);
    stack[sp++] = root;
    while (sp > 0 && seen < FK_MAX_BONES) {
        void *b = stack[--sp]; FkLeg leg;
        seen++;
        if (fk_is_marker(&g_fkEng, b, &leg)) {
            markers++;
            if (log) {
                int j = fk_build_chain(&g_fkEng, &leg), locked = 0; FkM34 w;
                for (int k = 0; j && k < leg.nchain; k++)
                    if (leg.is_joint[k] && !(*(uint16_t *)((uint8_t *)leg.chain[k] + FK_BONE_FLAGS) & 4)) locked++;
                fk_world(&g_fkEng, b, &w);
                logf_("footik: unit %p leg \"%s\": %d joint(s), marker %.2f m above the body's base plane%s%s", (void *)ent, leg.id, j,
                      fk_dot(fk_sub(fk_row(&w, 3), pos), up) / 20.0,
                      j ? "" : " - NO wrapper \"footik_<leg>_<n>\" above the marker: this leg is left alone",
                      locked ? " - some of its wrappers are not writable yet (bone flag 0x4 clear): written as soon as the engine allows" : "");
            }
        }
        void **cb = *(void ***)((uint8_t *)b + FK_BONE_CHBEG), **ce = *(void ***)((uint8_t *)b + FK_BONE_CHEND);
        if (cb && ce > cb && (size_t)(ce - cb) < 1024)
            for (; cb < ce; cb++) if (*cb && sp < 1024) stack[sp++] = *cb;
    }
    return seen < 2 ? -1 : markers;
}

/* ------------------------------------------------------------------------------------ */
/* once per quant, right after the animation stage (the scene's quant thread)           */
/* ------------------------------------------------------------------------------------ */
static void fk_quant(void)
{
    double dt = (double)*g_fkTickMs / 1000.0;
    if (!(dt > 0)) dt = 0;
    if (dt > 0.1) dt = 0.1;
    g_fkQuant++;
    EnterCriticalSection(&g_fkLock);
    for (int i = 0; i < g_fkNPend; i++) {
        FkPend *p = &g_fkPend[i];
        if (++p->age < FK_PEND_AGE) continue;
        int r = fk_scan(p->ent, 0);
        if (r < 0 && p->age < FK_PEND_GIVEUP) continue;
        if (r > 0) {
            if (g_fkNUnit < FK_MAX_UNITS) {
                g_fkUnit[g_fkNUnit++] = p->ent;
                if (g_fkDebug) fk_scan(p->ent, 1);
            } else if (!g_fkFullLogged) { g_fkFullLogged = 1; logf_("footik: more than %d units with foot markers at once - the others keep their clip pose", FK_MAX_UNITS); }
        }
        g_fkPend[i] = g_fkPend[--g_fkNPend]; i--;
    }
    for (int i = 0; i < g_fkNUnit; i++) {
        uint8_t *ent = g_fkUnit[i]; void *root = *(void **)(ent + FK_ENT_ROOT);
        FkV3 pos, up; FkLegInfo info[FK_MAX_LEGS]; FkConfig cfg = g_fkCfg;
        if (!root) continue;
        fk_frame(ent, &pos, &up);
        float fp[3] = { (float)pos.x, (float)pos.y, (float)pos.z };
        double off = pos.z - (double)g_fkEng.get_height(fp);
        if (!(fabs(off) <= g_fkOffGround)) cfg.max_reach = 0;            /* in the air, in deep water, falling: back to the clip pose */
        int legs = fk_update_skeleton(&g_fkEng, &cfg, root, pos, up, dt, g_fkDebug ? info : NULL, FK_MAX_LEGS);
        if (legs < 0) {                                                  /* the model changed: no marker any more - looked at again later */
            g_fkUnit[i] = g_fkUnit[--g_fkNUnit]; i--;
            if (g_fkNPend < g_fkCapPend) { g_fkPend[g_fkNPend].ent = ent; g_fkPend[g_fkNPend].age = 0; g_fkNPend++; }
            continue;
        }
        if (g_fkDebug && legs > 0 && (g_fkQuant + (unsigned)i * 37u) % 300u == 0)
            for (int k = 0; k < legs && k < FK_MAX_LEGS; k++)
                logf_("footik: unit %p leg \"%s\": ground %+.2f m%s, left over %+.3f m, joints turned %.0f %.0f %.0f deg, sole %.0f deg, %d wrapper(s) written this quant", (void *)ent, info[k].id,
                      info[k].want / 20.0, cfg.max_reach > 0 ? "" : " (body off the ground: clip pose)", info[k].gap / 20.0,
                      info[k].angle[0] * 57.29578, info[k].angle[1] * 57.29578, info[k].angle[2] * 57.29578, info[k].sole * 57.29578, info[k].wrote);
    }
    LeaveCriticalSection(&g_fkLock);
}
static void *fx_footik_after_anim(void *a, void *b, void *c, void *d)
{
    void *r = g_fkAnimOrig(a, b, c, d);                 /* the engine's own end of the animation stage (or the next dll's hook) */
    fk_quant();
    return r;
}

static void  fk_eng_set_local(void *b, const double *m, unsigned char quiet) { ((void (*)(void *, const double *, unsigned char))(void *)g_fkSetLocal)(b, m, quiet); }
static void  fk_eng_update_world(void *b) { ((void (*)(void *))(void *)g_fkUpdateWorld)(b); }
static float fk_eng_get_height(const float *p) { return ((float (*)(const float *))(void *)g_fkGetHeight)(p); }

/* entry hook that changes nothing for the hooked function (footik_stub.h): fn(first argument) runs first, then the
   function itself with its registers and stack as its caller left them */
static int fk_hook_entry(uint8_t *f, void (*fn)(uint8_t *), const char *what)
{
    uint8_t *stub = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!stub) { logf_("%s: no memory for the stub", what); return 0; }
    memcpy(stub, g_fkEntryStub, FK_STUB_SIZE);
    *(void **)(stub + FK_STUB_FN) = (void *)fn;
    FlushInstructionCache(GetCurrentProcess(), stub, 0x60);
    if (!install_jmp5(f, stub, (void **)(stub + FK_STUB_TRAMP), what)) { VirtualFree(stub, 0, MEM_RELEASE); return 0; }
    return 1;
}

static double fk_ini_num(const char *key, double def, double lo, double hi)
{
    char v[64], *end; v[0] = 0; ini_str(key, "", v, sizeof v);
    double d = strtod(v, &end);
    if (end == v || !(d >= lo && d <= hi)) {
        if (v[0]) logf_("footik: %s=\"%s\" refused (%g .. %g): using %g", key, v, lo, hi, def);
        return def;
    }
    return d;
}

static int install_footik(void)
{
    const double deg = 3.14159265358979323846 / 180.0;
    fk_default_config(&g_fkCfg);
    g_fkCfg.speed = fk_ini_num("footik_speed_deg", 240.0, 1.0, 3600.0) * deg;
    g_fkCfg.max_angle = fk_ini_num("footik_max_angle_deg", 60.0, 1.0, 120.0) * deg;
    g_fkCfg.max_reach = fk_ini_num("footik_max_reach_m", 5.0, 0.0, 50.0) * 20.0;
    g_fkOffGround = fk_ini_num("footik_off_ground_m", 1.0, 0.05, 1000.0) * 20.0;
    g_fkDebug = ini_int("footik_debug", 0);
    FkOffsets o = { FK_BONE_FLAGS, FK_BONE_LOCAL, FK_BONE_WORLD, FK_BONE_PARENT, FK_BONE_CHBEG, FK_BONE_CHEND, FK_BONE_NAME };
    g_fkEng.o = o; g_fkEng.set_local = fk_eng_set_local; g_fkEng.update_world = fk_eng_update_world; g_fkEng.get_height = fk_eng_get_height;
    InitializeCriticalSection(&g_fkLock);
    /* the list first (destructor before constructor): the solve must never hold a unit the destructor hook cannot take
       off the list. The dll loads before the game makes any unit. */
    if (!fk_hook_entry(g_fkActorDtor, fk_on_dtor, "footik (eActor destructor)")) return 0;
    if (!fk_hook_entry(g_fkActorCtor, fk_on_ctor, "footik (eActor constructor)")) return 0;      /* the destructor hook stays: it only looks a pointer up */
    if (!redirect_call(g_fkAnimSite, (void *)fx_footik_after_anim, (void **)&g_fkAnimOrig, "footik (end of the animation stage)")) return 0;
    return 1;
}
#endif /* FX_TEST */
