/* GEM Forcefield 0.3.4 - forcefields that are up swallow blasts (0.1), AI aim trials see through carried shields (0.2),
 * shields stop incoming grenades and pieces and meet nothing else (0.3), {if dead} on a shield answers for its wearer (0.3.1)
 * and answers dead on a psyker shield worn by a man who is not a psyker (0.3.3)
 * Call to Arms: Gates of Hell (GEM 2, 1.069). Indomitus Launcher payload dll.
 *
 * 1) BLASTS (0.1). Engine (game exe 1.069, static read Dec 8 2026; found by signature at runtime):
 *   Damage::eEffectBlastwave, apply = vtable slot 11 (exe+0xA8D760, loop in the chunk at exe+0xA8D835).
 *   One record per VOLUME in range (0xC8 bytes; +0xA0 = tracked pointer, first qword = the entity).
 *   For each record the engine casts centre -> record, sorts every record the ray crosses by distance
 *   and walks them: each one takes falloff(distance) minus what the ones in front absorbed, then
 *   absorbs some of it itself through exe+0x7FC3A0 (absorb context in rcx: +8 record, +0x18 info;
 *   info+0x2C = {unit type, value}: in = the energy arriving, out = the part this volume soaks up).
 *   What a volume soaks up = min(energy, capacity from its hit face's thickness): a thickness-1
 *   forcefield soaks up next to nothing, so the blast reaches the wearer behind it.
 *   Sphere volumes (eSphere@TraceVolume slot 3): a ray that starts inside the sphere hits it only at
 *   its exit, so a blast centred INSIDE the bubble reaches the wearer before the shield (still hurts him).
 *   This dll: the absorb call in the blastwave loop goes through hk_absorb. When the absorbing record's
 *   entity carries Tag (default "forcefield") and not OffTag ("depleted"), it soaks up ALL the energy
 *   arriving: every volume behind it along that ray gets nothing. The shield's own record keeps what
 *   reached it, so its {on blast} still drains its HP by the blast's energy. Friendly blasts the same.
 *   Bullets and fragments do not use this call site (their absorb calls are left alone).
 *
 * 2) AIM TRIALS SEE THROUGH CARRIED SHIELDS (0.2, Dec 9 2026; static read of game / editor / server 1.069):
 *   Scene-query entity filter = bool filter(query rcx, entity rdx) (game exe+0xA40F70, editor +0x8C06E0,
 *   server +0x852E10; called by the volume queries only). query+0x10 = mask, query+0x30 = ignore entity.
 *   Mask bit 11 (0x800) rejects entities whose link record [ent+0x560] has link type +0x7C == 1 (inventory
 *   ITEM). The AI aim trial (TargetAccessor::Try, mask 0x86803) and the other bit-11 queries therefore see
 *   through a worn psyker forcefield ITEM, while real rounds (no bit 11) hit it. A CARRIED shield is placed
 *   on its carrier by a placer (link type 5, read Dec 11 2026; not type 1), so the trial stopped on it: enemy AI never
 *   auto-fired at a unit inside an up carried shield, the carrier could not auto-fire out, and friendly AI
 *   would not fire past it.
 *   This dll: the filter's entry jumps to hk_filter. After the engine accepts an entity, a query with bit 11
 *   rejects it too when its link type is 2..6 (linked, not an item) and it carries Tag: a carried shield is
 *   treated exactly like a worn shield ITEM. Real rounds, blasts and melee rays do not use bit 11, so the
 *   shield still stops rounds and takes their damage.
 *
 * 3) SHIELDS STOP INCOMING GRENADES AND PIECES, NOTHING ELSE (0.3, Dec 11 2026; static read of game / editor / server 1.069):
 *   bool collides(A, B) (game exe+0x73A5A0, editor +0x5AD730, server +0x54D880; the same 0x8B-byte leaf in all three) has three
 *   callers: the contact pair gate (collides(A,B), else collides(B,A); a true pair then makes contact between their contact
 *   volumes, every step while they overlap) and the grenade flight sweep (A = the thrown grenade, B = an entity its step hits;
 *   the first true pins the grenade there). Shield volumes carry {contact 1} (40k_forcefield.ext / .inc), so on their own the
 *   engine would let them meet every collider whose CollideWith lists "human": vehicles, units, contactors.
 *   This dll: the three call sites go to hk_coll_pair / hk_coll_sweep. For a pair the engine accepted, where one side is an up
 *   shield (a linked actor carrying Tag and not OffTag):
 *     - the other side meets it only if it is a thrown grenade in flight (eGrenadeSimulator) or a moving piece (collider
 *       profile PieceCollider, "particle.fire": flame, plasma, melta, plague pieces) coming in from outside;
 *     - own projectiles pass, and allied ones too (Allies=1): a grenade's side = its thrower (player recorded on its stuff
 *       extender at the throw); a piece's side, and a script-spawned grenade's, = its creator's (spawn record, below);
 *     - the shield's surface model, from its spatial box (+0x5A8 -> +8 min / max): a bubble = the box ellipsoid; a shell (every
 *       half size >= 80: the Knight's dome) = the ellipsoid standing on the box bottom with the box height as its z half size
 *       (normal 15-17 degrees off the panel facets, 27 at the cap edge; the box ellipsoid's is up to 50 off on the lower panels);
 *     - "from outside" (0.3.1): on the grenade sweep, the hit surface decides (the engine's hit record, rbx at the call: the
 *       step enters the volume through a face that looks away from the model's centre = MET; a Knight panel's inner face looks
 *       toward it = passes). A step that starts inside a volume hits with normal = its own direction: it passes when it moves
 *       out (along the model's normal), or when it was thrown from inside: its spawn record (a hand grenade's entity is created
 *       in the thrower's hand, at his feet: static RE Dec 11 2026) lies within the shield's footprint, or, with no record, it
 *       starts deep inside a bubble. Otherwise, moving in, it was swallowed by the moving shield (the shield overtook it, or
 *       a grenade pinned on it; a grenade that met this shield before is always swallowed): MET, and its hit point is moved out
 *       along the model's normal (its level part where that points down: never toward the ground) to the surface + 0.25
 *       (bubble) or + 12 (shell: the panels lie 6 in to 4 out of the dome), so the engine pins it outside. A piece, or a
 *       grenade nobody threw, is MET while it still flies on from a spawn point outside the shield (spawned inside the model
 *       = passes; turned back = passes). Anything else (thrown grenades in the contact pass, pieces without a record) is MET
 *       while it moves into the model's surface (or toward the shield's origin with no box);
 *     - units, vehicles, buildings, contactors, resting mines, debris and other shields never meet a shield; a down shield
 *       meets nothing. Block=0: shields meet nothing.
 *   Spawn records (0.3.1): the entity create function (game exe+0x718EE0, editor +0x58B1D0, server +0x52BCD0; Entity*(Desc*),
 *   creator at Desc+0x38 when flag 0x2000) jumps to hk_create. Each non-local entity it returns with collider PieceCollider or
 *   GrenadeCollider gets a record: id (+0xC0), spawn point (+0x74) and its creator's player (an actor's +0xDA8, else up the
 *   holder chain, else the creator's own record). The engine keeps no creator on a plain entity, so this is the only owner a
 *   piece has. A hand grenade is created when its thrower draws it (in his hand, at his feet), not at the throw. Direct-mapped by
 *   id (0x20000 slots: the four id pools); every created entity voids a record left under its id; local entities are never
 *   recorded. 0.3.2 (Dec 11 2026, editor crash in hk_create at +0x588 = 0x4000E00000 on a grenade's burst): only entities
 *   with kind bit 0 (+0x30) carry a collider profile there (the engine's create gates the same way, all three exes); others
 *   are skipped, and the profile, its name and the creator's holder chain are read only from committed readable memory.
 *   The query filter hook (2) also keeps every shield out of the foot push query of a unit under direct control (mask 0x2013402),
 *   whenever shield collisions are on or SeeThrough=1.
 *
 * 4) {IF DEAD} ON A SHIELD ANSWERS FOR ITS WEARER (0.3.1, Dec 11 2026): see hook 4. The worn psyker / Iron Halo shields ask it in their
 *   5 s ping loops (40k_forcefield.inc) and delete themselves on a dead wearer.
 *   0.3.3 (Dec 11 2026): a shield carrying RejectTag ("psyker_ff") on a human holder without NeedTag ("psyker", a breed tag
 *   through gem_breedtags) answers dead too, whatever his state: a psyker forcefield a non-psyker took (looted from a downed
 *   psyker, handed over) deletes itself at its next ping. It replaces the old forcefield_checker mission trigger. Guards (any
 *   doubt keeps the shield): gem_breedtags must be in the process with Enabled on and its ApplyBreed hook found in the exe code
 *   (a 14-byte jmp into its image; its log must not report its container check failed); the reject arms only once a psyker_ff
 *   wearer WITH NeedTag has been seen; a man once seen carrying NeedTag while wearing a shield keeps that shield for good
 *   (a later empty tag read cannot take it); off when the entity layout is unverified or the dead hook is not installed; a
 *   broken holder tag vector keeps the shield. Map / save loads keep the saved {Tags} and add the breed's tags again at scene
 *   entry (eHuman scene entry forces SetBreed; static read, review Dec 11 2026).
 *
 * Multiplayer: every machine (and a host server) needs the same dll and the same ini (Enabled, SeeThrough, Tag, OffTag, Block,
 * Allies, PieceCollider, GrenadeCollider, WearerDead, WearerDown, RejectTag, NeedTag, EntityTagsOffset).
 *
 * Build: build.bat     Offline finder test: build.bat test <binaries\x64>
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#define FF_VERSION "0.3.4"

/* ---------------------------------------------------------------- config */
#define TLEN 64
static int  cfg_enabled = 1;
static int  cfg_see = 1;                     /* 0.2: bit-11 queries ignore carried shields */
static char cfg_tag[TLEN] = "forcefield";
static char cfg_offtag[TLEN] = "depleted";
static char cfg_reject[TLEN] = "psyker_ff";  /* 0.3.3: a shield carrying this tag belongs only to a man carrying cfg_need; "" = off */
static char cfg_need[TLEN] = "psyker";
static int  cfg_log = 1;
static int  cfg_diag = 0;                    /* 0.2.1: log each (query mask, shield) pair the filter accepts, once */
static uint32_t cfg_tagoff = 0x4E8;          /* entity script tag vector (1.067-1.069) */

/* ---------------------------------------------------------------- log (several engine threads may log) */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static volatile LONG g_lines;
static CRITICAL_SECTION g_loglock;
static int g_loglock_ok;
static void logf_(const char *fmt, ...)
{
    if (g_loglock_ok) EnterCriticalSection(&g_loglock);
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "a");
    if (g_log) {
        va_list ap; va_start(ap, fmt);
        vfprintf(g_log, fmt, ap);
        va_end(ap);
        fputc('\n', g_log);
        fflush(g_log);
    }
    if (g_loglock_ok) LeaveCriticalSection(&g_loglock);
}

/* ---------------------------------------------------------------- tags */
/* MSVC std::string at p: buf/ptr +0, size +0x10, cap +0x18. Case-sensitive, like the engine's tag test (0.2; 0.1 ignored case) */
static int str_is(const uint8_t *p, const char *s, size_t n)
{
    uint64_t size = *(const uint64_t *)(p + 0x10);
    uint64_t cap  = *(const uint64_t *)(p + 0x18);
    if (size != n || cap < size || cap > 0x10000) return 0;
    const char *d = cap > 15 ? *(const char *const *)p : (const char *)p;
    if (!d) return 0;
    return !memcmp(d, s, n);
}

/* entity tags: std::vector of 0x60-byte Tag at entity+cfg_tagoff, name std::string at Tag+0x40.
 * bit 0 = has Tag, bit 1 = has OffTag; -1 = the vector does not look like one */
static int tag_bits(const uint8_t *ent)
{
    const uint8_t *b = *(const uint8_t *const *)(ent + cfg_tagoff);
    const uint8_t *e = *(const uint8_t *const *)(ent + cfg_tagoff + 8);
    if (!b || !e) return 0;
    if (e < b) return -1;
    uintptr_t len = (uintptr_t)(e - b);
    if (len % 0x60 || len > 0x60 * 512) return -1;
    size_t n1 = strlen(cfg_tag), n2 = strlen(cfg_offtag);
    int r = 0;
    for (const uint8_t *t = b; t < e; t += 0x60) {
        if (n1 && str_is(t + 0x40, cfg_tag, n1)) r |= 1;
        if (n2 && str_is(t + 0x40, cfg_offtag, n2)) r |= 2;
    }
    return r;
}

/* 0.3.3: 1 = ent carries tag s, 0 = it does not (or has no tags), -1 = the vector does not look like one */
static int tag_has(const uint8_t *ent, const char *s)
{
    const uint8_t *b = *(const uint8_t *const *)(ent + cfg_tagoff);
    const uint8_t *e = *(const uint8_t *const *)(ent + cfg_tagoff + 8);
    if (!b && !e) return 0;                  /* never allocated: no tags */
    if (!b || !e || e < b) return -1;
    uintptr_t len = (uintptr_t)(e - b);
    if (len % 0x60 || len > 0x60 * 512) return -1;
    size_t n = strlen(s);
    for (const uint8_t *t = b; t < e; t += 0x60)
        if (str_is(t + 0x40, s, n)) return 1;
    return 0;
}

/* ---------------------------------------------------------------- hook 1: blast absorb */
typedef void *(*absorb_fn)(uint8_t *ctx);
static absorb_fn orig_absorb;
static volatile LONG st_seen, st_full;
static volatile LONG g_badvec;

__attribute__((used, ms_abi, force_align_arg_pointer)) void *hk_absorb(uint8_t *ctx)
{
    uint8_t *info = ctx ? *(uint8_t **)(ctx + 0x18) : NULL;
    uint64_t in = info ? *(const uint64_t *)(info + 0x2C) : 0;
    void *r = orig_absorb(ctx);
    if (!cfg_enabled || !info) return r;
    const uint8_t *rec = *(const uint8_t *const *)(ctx + 8);
    const uint8_t *ent = rec ? *(const uint8_t *const *)(rec + 0xA0) : NULL;
    if (!ent) return r;
    int bits = tag_bits(ent);
    if (bits < 0) {
        if (!InterlockedExchange(&g_badvec, 1)) logf_("WARNING: entity %p tag vector at +0x%X does not look like one (wrong EntityTagsOffset?)", (void *)ent, cfg_tagoff);
        return r;
    }
    if ((bits & 3) != 1) return r;
    InterlockedIncrement(&st_seen);
    uint32_t type = (uint32_t)in;
    float e_in; memcpy(&e_in, (const uint8_t *)&in + 4, 4);
    if (type != 2 || !(e_in > 0.0f)) return r;                 /* not blast energy (the engine absorbed 0 too) */
    float e_eng; memcpy(&e_eng, info + 0x30, 4);
    *(uint64_t *)(info + 0x2C) = in;                           /* soak up all of it */
    LONG n = InterlockedIncrement(&st_full);
    if (cfg_log && (g_lines < 60 || (cfg_log >= 2 && g_lines < 2000) || n % 500 == 0)) {
        InterlockedIncrement(&g_lines);
        logf_("shield %p took a blast: %.1f arriving, all of it stopped (engine alone: %.1f) [%ld stopped so far]",
              (void *)ent, e_in, e_eng, n);
    }
    return r;
}

/* ---------------------------------------------------------------- hook 2: scene-query entity filter */
typedef uint8_t (*filter_fn)(uint8_t *q, uint8_t *e);
static filter_fn orig_filter;                /* trampoline: the moved first instruction, then the rest of the engine's filter */
static uint32_t g_maskOff = 0x10, g_linkOff = 0x560, g_ltypeOff = 0x7C;
static volatile LONG st_skip, g_seeLines;
#define BIT_NO_ITEMS 0x800u
#define PUSH_MASK 0x2013402u                                   /* eChassisFoot push-out query: a unit under direct control */

/* 0.2.1 diagnostic (ini Diag=1): every (query mask, shield) pair the engine's filter accepts, logged once with what the hook
 * does with it. Shield = entity carrying Tag. Ids at entity +0xC0 (the map / spawn id the other GEM logs print). */
static volatile LONG64 g_dtab[2048];
static volatile LONG g_dlines;
static const char *g_dwhat;                  /* the last diag verdict text (offline test) */
static int shield_of(const uint8_t *e);
static void diag_query(const uint8_t *q, const uint8_t *e)
{
    int bits = tag_bits(e);
    if (bits <= 0 || !(bits & 1)) return;
    uint32_t mask = *(const uint32_t *)(q + g_maskOff);
    uint64_t key = ((uint64_t)mask << 40) ^ (uint64_t)(uintptr_t)e;
    if (!key) key = 1;
    uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ULL) >> 53);
    for (int i = 0; i < 16; i++) {
        volatile LONG64 *s = &g_dtab[(h + i) & 2047];
        LONG64 old = InterlockedCompareExchange64(s, (LONG64)key, 0);
        if (old == (LONG64)key) return;
        if (old) continue;
        LONG nl = InterlockedIncrement(&g_dlines);
        if (nl == 401) logf_("diag: 400-line cap reached, later (mask, shield) pairs are not logged (restart the game for a new run)");
        if (nl > 400) return;
        const uint8_t *lk = *(const uint8_t *const *)(e + g_linkOff);
        int32_t lt = lk ? *(const int32_t *)(lk + g_ltypeOff) : -1;
        const uint8_t *holder = lk ? *(const uint8_t *const *)(lk + 8) : NULL;
        const uint8_t *ign = *(const uint8_t *const *)(q + 0x30);
        const char *what = mask == PUSH_MASK ? (shield_of(e) ? "skipped (foot push query: a shield never pushes a unit)"
                                                              : "KEPT: foot push query, not a linked actor shield (filter pass only, not a hit)")
                         : !(mask & BIT_NO_ITEMS) ? "KEPT: no bit 0x800, this dll never touches this query (filter pass only, not a hit)"
                         : (lt < 2 || lt > 6) ? "KEPT: link type not 2..6 (filter pass only, not a hit)"
                         : !cfg_see ? "KEPT: SeeThrough=0 (filter pass only, not a hit)" : "skipped (see-through)";
        g_dwhat = what;
        logf_("diag: query mask 0x%X (ignore 0x%X, first sighting) has shield 0x%X %p (holder 0x%X, link type %d%s) as a candidate -> %s",
              mask, ign ? *(const uint32_t *)(ign + 0xC0) : 0, *(const uint32_t *)(e + 0xC0), (void *)e,
              holder ? *(const uint32_t *)(holder + 0xC0) : 0, lt, (bits & 2) ? ", depleted" : "", what);
        return;
    }
}

static volatile LONG st_push, g_pushLines;
/* the filter hook is needed for the see-through (SeeThrough=1) and, whenever shield collisions are on, for the push query */
static int want_filter(int see, const char *err_coll) { return see || !err_coll; }

__attribute__((used, ms_abi, force_align_arg_pointer)) uint8_t hk_filter(uint8_t *q, uint8_t *e)
{
    uint8_t r = orig_filter(q, e);
    if (!r || !q || !e) return r;
    if (cfg_diag) diag_query(q, e);
    uint32_t mask = *(const uint32_t *)(q + g_maskOff);
    if (mask == PUSH_MASK) {                                   /* 0.3.1: a shield (contact on) never pushes a unit, Block=0 too */
        if (!shield_of(e)) return r;
        LONG n = InterlockedIncrement(&st_push);
        if (cfg_log && (g_pushLines < 5 || n % 5000 == 0)) {
            InterlockedIncrement(&g_pushLines);
            logf_("push query: unit under direct control not pushed by shield 0x%X %p [%ld so far]", *(const uint32_t *)(e + 0xC0), (void *)e, n);
        }
        return 0;
    }
    if (!cfg_see) return r;
    if (!(mask & BIT_NO_ITEMS)) return r;                      /* real rounds, blasts, melee rays: untouched */
    const uint8_t *lk = *(const uint8_t *const *)(e + g_linkOff);
    if (!lk) return r;
    int32_t lt = *(const int32_t *)(lk + g_ltypeOff);
    if (lt < 2 || lt > 6) return r;                            /* not linked (items were rejected by the engine) */
    int bits = tag_bits(e);
    if (bits < 0) {
        if (!InterlockedExchange(&g_badvec, 1)) logf_("WARNING: entity %p tag vector at +0x%X does not look like one (wrong EntityTagsOffset?)", (void *)e, cfg_tagoff);
        return r;
    }
    if (!(bits & 1)) return r;
    LONG n = InterlockedIncrement(&st_skip);
    if (cfg_log && (g_seeLines < 20 || (cfg_log >= 2 && g_seeLines < 500) || n % 20000 == 0)) {
        InterlockedIncrement(&g_seeLines);
        logf_("aim query (mask 0x%X) saw through shield %p (link type %d%s) [%ld so far]",
              mask, (void *)e, lt, (bits & 2) ? ", depleted" : "", n);
    }
    return 0;
}

/* ---------------------------------------------------------------- hook 3: collides(A,B) call sites (0.3) */
/* bool collides(A, B): A's collider CollideWith holds B's ColliderId, plus the engine's flag gates. Called by the contact pair
 * gate (for a partner B in A's contact list: collides(A,B), else collides(B,A); a true pair then makes contact) and by the
 * grenade flight sweep (A = the grenade, B = what its step hits; the first true stops the grenade there). The three E8 call
 * sites go to hk_coll_pair / hk_coll_sweep: the real collides runs first, the hook only ever turns true into false. */
typedef uint8_t (*coll_fn)(uint8_t *a, uint8_t *b);
static coll_fn real_coll;
static int cfg_block = 1;                    /* 1 = up shields meet incoming grenades / pieces; 0 = shields meet nothing */
static int cfg_allies = 1;                   /* 1 = allied grenades / pieces pass like own ones; 0 = only own ones pass */
static char cfg_piececol[TLEN] = "particle.fire";   /* collider profile of the flame / plasma / melta / plague pieces */
static char cfg_grencol[TLEN] = "grenade";   /* collider profile of thrown and script-spawned grenades (spawn records only) */
#define OFF_KIND   0x30                      /* entity kind flags: bit 0 = physical (collider profile at +0x588, link block at +0x560), bit 1 = actor */
#define OFF_LOCAL  0x3A                      /* bit 0 = local entity (exists on this machine only, not lockstep) */
#define OFF_ID     0xC0                      /* entity id (pools 0 / 0x8000 / 0x10000 local / 0x18000; not always the same on every machine) */
#define OFF_FLAGS  0x1C0                     /* bit 4 = simulating (its simulator moves it) */
#define OFF_SIM    0x558                     /* simulator (vtable first) or NULL; body / grenade velocity float[3] at +0x50 (units / ms, z up) */
#define OFF_EXT    0x578                     /* extender block (never NULL): slot +0x20 = the eStuffExtender or NULL */
#define OFF_PROF   0x588                     /* collider profile entry: name std::string at +0x40 */
#define OFF_POS    0x74                      /* world position float[3] (matrix translation) */
#define OFF_PLAYER 0xDA8                     /* actor player byte */
#define SIMULATING 0x10
enum { K_NONE, K_GRENADE, K_PIECE };
enum { W_PAIR, W_SWEEP };
enum { V_MET, V_ALLIED, V_LEAVING, V_INSIDE, V_N };
static const void *g_grenVt, *g_bodyVt, *g_stuffVt;     /* eGrenadeSimulator, plain eBodySimulator, eStuffExtender@Entity */
typedef int (*rel_fn)(const uint8_t *p1, const uint8_t *p2);
static rel_fn g_rel;                         /* player vs player: 2 same / allied, 1 enemy, 0 neutral; 0 if either is >= 0x12 */
static uint32_t g_boxOff;                    /* entity spatial node pointer (+8: world box min xyz, max xyz); 0 = not found */
static volatile LONG st_cmet[2], st_cveto[2], st_callied, st_cleave, st_cinside, st_cdown, g_collLines[V_N];
static volatile LONG st_rec, st_recown;

/* 0 = not a shield; else tag bits (1 = up, 3 = down): a linked actor carrying Tag */
static int shield_of(const uint8_t *e)
{
    const uint8_t *lk = *(const uint8_t *const *)(e + g_linkOff);
    if (!lk) return 0;
    int32_t lt = *(const int32_t *)(lk + g_ltypeOff);
    if (lt < 1 || lt > 6) return 0;
    if (!(*(const uint32_t *)(e + OFF_KIND) & 2)) return 0;
    int b = tag_bits(e);
    return (b > 0 && (b & 1)) ? b : 0;
}

static int prof_is(const uint8_t *pr, const char *name)
{
    size_t n = strlen(name);
    return pr && n && str_is(pr + 0x40, name, n);
}

/* 0.3.2: [p, p+n) is committed readable memory. For hk_create, which sees every entity the engine creates */
static int readable(const void *p, size_t n)
{
    uintptr_t a = (uintptr_t)p;
    if (a < 0x10000 || a >= 0x7FFFFFFF0000ULL || !n) return 0;
    MEMORY_BASIC_INFORMATION mi;
    for (int k = 0; k < 4; k++) {
        if (!VirtualQuery((const void *)a, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
        if ((mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
        uintptr_t end = (uintptr_t)mi.BaseAddress + mi.RegionSize;
        if (a + n <= end) return 1;
        n -= end - a; a = end;
    }
    return 0;
}
/* 0.3.2: a profile entry safe to compare: aligned, its name std::string (+0x40) and the text readable */
static int prof_safe(const uint8_t *pr)
{
    if (!pr || ((uintptr_t)pr & 7) || !readable(pr + 0x40, 0x20)) return 0;
    uint64_t size = *(const uint64_t *)(pr + 0x50), cap = *(const uint64_t *)(pr + 0x58);
    if (size > 64 || cap < size || cap > 0x10000) return 0;
    return cap <= 15 || readable(*(const char *const *)(pr + 0x40), size ? size : 1);
}
/* 0.3.2: an entity pointer from a link block: aligned and readable up to its player byte */
static int ent_safe(const uint8_t *e) { return e && !((uintptr_t)e & 7) && readable(e, OFF_PLAYER + 1); }

/* a thrown grenade in flight (eGrenadeSimulator) or a moving piece (collider profile PieceCollider). The sweep is the grenade's
 * own flight step: no simulating-bit test there (the engine may stop the simulation in the same step). */
static int proj_kind(const uint8_t *o, int where)
{
    const uint8_t *sim = *(const uint8_t *const *)(o + OFF_SIM);
    const void *vt = sim ? *(const void *const *)sim : NULL;
    if (where == W_SWEEP) return vt == g_grenVt ? K_GRENADE : K_NONE;
    if (!(*(const uint32_t *)(o + OFF_FLAGS) & SIMULATING)) return K_NONE;      /* at rest: a lying grenade or mine, a grounded piece */
    if (vt == g_grenVt) return K_GRENADE;
    if (prof_is(*(const uint8_t *const *)(o + OFF_PROF), cfg_piececol)) return K_PIECE;
    return K_NONE;
}

/* ---- spawn records (0.3.1). Writer: hk_create (the engine's create function). Reader: the collision verdict. Direct-mapped by
 * entity id; the id is written last (and voided first), so a reader never takes a half-written record. A record counts only for
 * the same id AND the same entity pointer. Only non-local entities are recorded. Ids come from four pools of 0x7FFF (bases 0,
 * 0x8000, 0x10000 = local, 0x18000 = sub-entities an MP client creates in a name scope, e.g. inventory items): one slot per id. */
#define PREC_N 0x20000
typedef struct { volatile uint32_t id; int32_t player; uint8_t *e; float s[3]; uint32_t pad; } prec_t;
static prec_t g_prec[PREC_N];
/* the last up shield each grenade met in flight, (grenade id << 32) | shield id, one slot per id: a grenade that met this shield
 * and now starts inside it was overtaken while pinned on it (swallowed), however deep */
static volatile LONG64 g_met[PREC_N];
static void met_put(const uint8_t *o, const uint8_t *s)
{
    uint32_t id = *(const uint32_t *)(o + OFF_ID);
    if (id != 0xFFFFFFFFu) InterlockedExchange64(&g_met[id & (PREC_N - 1)], (LONG64)(((uint64_t)id << 32) | *(const uint32_t *)(s + OFF_ID)));
}
static int met_get(const uint8_t *o, const uint8_t *s)
{
    uint32_t id = *(const uint32_t *)(o + OFF_ID);
    return id != 0xFFFFFFFFu && (uint64_t)g_met[id & (PREC_N - 1)] == (((uint64_t)id << 32) | *(const uint32_t *)(s + OFF_ID));
}
/* every entity the engine creates voids a record (and a met shield) still holding its id: a reused id never meets the old entity's */
static void rec_void(const uint8_t *e)
{
    uint32_t id = *(const uint32_t *)(e + OFF_ID);
    prec_t *r = &g_prec[id & (PREC_N - 1)];
    if (r->id == id) r->id = 0xFFFFFFFFu;
    volatile LONG64 *m = &g_met[id & (PREC_N - 1)];
    if ((uint32_t)((uint64_t)*m >> 32) == id) InterlockedExchange64(m, 0);
}
static void rec_put(uint8_t *e, int player)
{
    uint32_t id = *(const uint32_t *)(e + OFF_ID);
    if (id == 0xFFFFFFFFu) return;
    prec_t *r = &g_prec[id & (PREC_N - 1)];
    r->id = 0xFFFFFFFFu;
    MemoryBarrier();
    r->e = e; r->player = player; memcpy(r->s, e + OFF_POS, 12);
    MemoryBarrier();
    r->id = id;
}
static int rec_get(const uint8_t *e, int *player, float s[3])
{
    uint32_t id = *(const uint32_t *)(e + OFF_ID);
    if (id == 0xFFFFFFFFu) return 0;
    const prec_t *r = &g_prec[id & (PREC_N - 1)];
    uint32_t a = r->id;
    MemoryBarrier();
    if (a != id || r->e != e) return 0;
    int pl = r->player; float t[3]; memcpy(t, r->s, 12);
    MemoryBarrier();
    if (r->id != a) return 0;
    if (player) *player = pl;
    if (s) memcpy(s, t, 12);
    return 1;
}
/* the side of whoever spawned it: an actor's player; a weapon or other linked entity: up its holder chain to an actor; a piece
 * spawned by a piece: that piece's record. 0xFF = unknown */
static int creator_player(const uint8_t *c)
{
    for (int i = 0; c && i < 6; i++) {
        uint32_t k = *(const uint32_t *)(c + OFF_KIND);
        if (k & 2) return c[OFF_PLAYER];
        int p;
        if (!(k & 1)) return rec_get(c, &p, NULL) ? p : 0xFF;                  /* 0.3.2: not physical, no link block */
        const uint8_t *lk = *(const uint8_t *const *)(c + g_linkOff);         /* never NULL in the engine (unlinked: holder 0) */
        if (lk && (((uintptr_t)lk & 7) || !readable(lk + 8, 8))) return 0xFF;
        const uint8_t *h = lk ? *(const uint8_t *const *)(lk + 8) : NULL;
        if (!h) return rec_get(c, &p, NULL) ? p : 0xFF;
        if (!ent_safe(h)) return 0xFF;
        c = h;
    }
    return 0xFF;
}
typedef uint8_t *(*create_fn)(uint8_t *desc);
static create_fn orig_create;                /* trampoline: the moved first 5 bytes, then the rest of the engine's create */
__attribute__((used, ms_abi, force_align_arg_pointer)) uint8_t *hk_create(uint8_t *d)
{
    uint32_t fl = *(const uint32_t *)d;                                       /* read before: the engine marks the desc used */
    uint8_t *cr = (fl & 0x2000) ? *(uint8_t *const *)(d + 0x38) : NULL;
    uint8_t *e = orig_create(d);
    if (!e || (fl & 1)) return e;
    rec_void(e);
    if ((e[OFF_LOCAL] & 1) || !(*(const uint32_t *)(e + OFF_KIND) & 1)) return e;   /* 0.3.2: +0x588 is a profile only on kind bit 0 */
    const uint8_t *pr = *(const uint8_t *const *)(e + OFF_PROF);
    if (!prof_safe(pr) || (!prof_is(pr, cfg_piececol) && !prof_is(pr, cfg_grencol))) return e;
    int pl = cr ? creator_player(cr) : 0xFF;
    rec_put(e, pl);
    InterlockedIncrement(&st_rec);
    if (pl != 0xFF) InterlockedIncrement(&st_recown);
    return e;
}

/* thrower's player byte, recorded on the grenade's stuff extender when it is thrown (0xFF = none) */
static int thrower_player(const uint8_t *g)
{
    const uint8_t *blk = *(const uint8_t *const *)(g + OFF_EXT);
    const uint8_t *x = blk ? *(const uint8_t *const *)(blk + 0x20) : NULL;
    if (!x || *(const void *const *)x != g_stuffVt || !*(const void *const *)(x + 0x88)) return 0xFF;
    return x[0xB8];
}
/* the shield's side: its carrier's player (worn item / placed shield), else its own */
static int shield_player(const uint8_t *s)
{
    const uint8_t *lk = *(const uint8_t *const *)(s + g_linkOff);
    const uint8_t *h = lk ? *(const uint8_t *const *)(lk + 8) : NULL;
    return (h && (*(const uint32_t *)(h + OFF_KIND) & 2)) ? h[OFF_PLAYER] : s[OFF_PLAYER];
}
static int allied(int p, int q)
{
    if (p >= 0x12 || q >= 0x12) return 0;
    if (p == q) return 1;
    uint8_t a = (uint8_t)p, b = (uint8_t)q;
    return g_rel(&a, &b) == 2;
}

/* the shield's world box (its spatial node, +8: min xyz, max xyz): centre c and half sizes h. 0 = no plausible box (sizes
 * 0.5..3000 each way, the shield's origin inside it): then c = the origin */
static int shield_box(const uint8_t *s, float c[3], float h[3])
{
    const float *o = (const float *)(s + OFF_POS);
    memcpy(c, o, 12); h[0] = h[1] = h[2] = 0.0f;
    if (!g_boxOff) return 0;
    const uint8_t *nd = *(const uint8_t *const *)(s + g_boxOff);
    if (!nd) return 0;
    float mn[3], mx[3], cc[3], hh[3];
    memcpy(mn, nd + 8, 12); memcpy(mx, nd + 0x14, 12);
    for (int i = 0; i < 3; i++) {
        hh[i] = 0.5f * (mx[i] - mn[i]); cc[i] = 0.5f * (mx[i] + mn[i]);
        if (!(hh[i] >= 0.5f && hh[i] <= 3000.0f) || !(o[i] >= mn[i] - 1.0f && o[i] <= mx[i] + 1.0f)) return 0;
    }
    memcpy(c, cc, 12); memcpy(h, hh, 12);
    return 1;
}
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static int velocity(const uint8_t *o, float v[3])
{
    const uint8_t *sim = *(const uint8_t *const *)(o + OFF_SIM);
    const void *vt = sim ? *(const void *const *)sim : NULL;
    if (!vt || (vt != g_grenVt && vt != g_bodyVt)) return 0;
    memcpy(v, sim + 0x50, 12);
    return 1;
}

/* box ellipsoid: q = sum((p - c) / h)^2 (< 1 inside) */
static float ell_q(const float p[3], const float c[3], const float h[3])
{
    float q = 0.0f;
    for (int i = 0; i < 3; i++) { float u = (p[i] - c[i]) / h[i]; q += u * u; }
    return q;
}
/* how far back along -d (unit) from p, inside the ellipsoid, its surface is; 0 = p is not inside */
static float ell_exit_back(const float p[3], const float d[3], const float c[3], const float h[3])
{
    float a = 0.0f, b = 0.0f, k = -1.0f;
    for (int i = 0; i < 3; i++) {                              /* |(p - t d - c) / h|^2 = 1, t > 0 */
        float u = (p[i] - c[i]) / h[i], w = -d[i] / h[i];
        a += w * w; b += 2.0f * u * w; k += u * u;
    }
    if (!(k < 0.0f) || !(a > 0.0f)) return 0.0f;
    float disc = b * b - 4.0f * a * k;
    return disc > 0.0f ? (-b + sqrtf(disc)) / (2.0f * a) : 0.0f;
}
#define SWALLOW_BAND  6.0f                   /* bubble: deeper than this (or 15 % of its radius) inside its box: thrown from inside */
#define SHELL_HALF   80.0f                   /* box half sizes all >= this: a shell of thin panels (Knight), nobody throws from inside a panel */
#define SHELL_CLEAR  12.0f                   /* shell: push a swallowed grenade this far past the model surface (panel 6 in / 4 out of it) */
#define BACK_MAX     24.0f
static volatile LONG st_swallow, g_boxLines;
static volatile LONG64 g_bseen[256];
/* Log: the first 12 shields judged, with the box the verdicts use (the Knight's should be about +-158..164 x -10..274) */
static void box_log(const uint8_t *s, const float c[3], const float h[3], int shell)
{
    if (!cfg_log || g_boxLines >= 12) return;
    uint64_t key = ((uint64_t)*(const uint32_t *)(s + OFF_ID) << 40) ^ (uint64_t)(uintptr_t)s;
    if (!key) key = 1;
    uint32_t hh = (uint32_t)((key * 0x9E3779B97F4A7C15ULL) >> 56);
    for (int i = 0; i < 16; i++) {
        LONG64 old = InterlockedCompareExchange64(&g_bseen[(hh + i) & 255], (LONG64)key, 0);
        if (old == (LONG64)key) return;
        if (old) continue;
        if (InterlockedIncrement(&g_boxLines) > 12) return;
        const float *o = (const float *)(s + OFF_POS);
        logf_("shield 0x%X %p at (%.1f %.1f %.1f): box min (%.1f %.1f %.1f) max (%.1f %.1f %.1f) -> %s", *(const uint32_t *)(s + OFF_ID), (const void *)s,
              o[0], o[1], o[2], c[0] - h[0], c[1] - h[1], c[2] - h[2], c[0] + h[0], c[1] + h[1], c[2] + h[2],
              shell ? "shell (dome model on the box bottom)" : "bubble (box ellipsoid)");
        return;
    }
}
/* the shield's surface model (from its box): a bubble = the box ellipsoid; a shell (every half size >= SHELL_HALF: the Knight's
 * dome) = the ellipsoid standing on the box bottom with the box height as its z half size: its normal is 9 degrees off the smooth
 * dome, 15-17 off the 30-degree panel facets and 27 at the cap's lower edge (the box ellipsoid's is up to 50 off on the lower
 * panels). 1 = shell */
static int surf_model(float c[3], float h[3])
{
    float hm = h[0] < h[1] ? h[0] : h[1]; if (h[2] < hm) hm = h[2];
    if (!(hm >= SHELL_HALF)) return 0;
    c[2] -= h[2]; h[2] *= 2.0f;
    return 1;
}

/* verdict for an up shield s and a projectile o. hit = the sweep's hit record (+8 point, +0x28 normal, +0x34 step direction);
 * a swallowed grenade gets its hit point moved out along the surface normal, never down (the engine pins the grenade at the
 * point, 0.5 back along its step) */
static int judge(const uint8_t *o, const uint8_t *s, int kind, uint8_t *hit, int *rec, const char **why)
{
    int sp = shield_player(s), tp = kind == K_GRENADE ? thrower_player(o) : 0xFF, pl = tp, rpl = 0xFF;
    float s0[3];
    *rec = rec_get(o, &rpl, s0);
    if (pl == 0xFF) pl = rpl;
    if (pl != 0xFF && (pl == sp || (cfg_allies && allied(pl, sp)))) { *why = "own / allied: passes"; return V_ALLIED; }
    float c[3], h[3];
    int box = shield_box(s, c, h);
    float zlo = c[2] - h[2], zhi = c[2] + h[2];
    float bc[3] = { c[0], c[1], c[2] }, bh[3] = { h[0], h[1], h[2] };
    int shell = box && surf_model(c, h);
    if (box) box_log(s, bc, bh, shell);
    if (hit) {
        float hp[3], n[3], d[3], r[3];
        memcpy(hp, hit + 8, 12); memcpy(n, hit + 0x28, 12); memcpy(d, hit + 0x34, 12);
        r[0] = hp[0] - c[0]; r[1] = hp[1] - c[1]; r[2] = hp[2] - c[2];
        if (dot3(d, n) < 0.0f) {
            if (!(dot3(r, n) > 0.0f)) { *why = "hit a face looking inward (started inside the shell): passes"; return V_INSIDE; }
            met_put(o, s);
            *why = "enters from outside: MET"; return V_MET;
        }
        /* the step starts inside the volume (normal = its direction). Thrown from inside, or leaving: passes. Swallowed by a
           moving shield (the shield overtook the grenade's step start, or a pinned grenade): moving inward near the surface */
        float dl = sqrtf(dot3(d, d));
        if (!box || !(dl > 1e-6f)) { *why = "step leaves the volume (started inside): passes"; return V_LEAVING; }
        float g[3] = { r[0] / (h[0] * h[0]), r[1] / (h[1] * h[1]), r[2] / (h[2] * h[2]) };
        int met = met_get(o, s);
        float dg = dot3(d, g), gl = sqrtf(dot3(g, g));
        /* moving out. One that met this shield before must clearly move out: the model normal is up to 27 degrees off a facet */
        if (!(dg < 0.0f) && (!met || !(gl > 0.0f) || dg > 0.4f * dl * gl)) { *why = "step leaves the volume (started inside): passes"; return V_LEAVING; }
        if (!met) {
            /* a hand grenade's spawn record = its thrower's feet when he drew it (the entity is created in his hand; static RE
               Dec 11 2026): within the shield (a bubble: its level footprint, feet below it; the dome: its model, which narrows
               with height) and from 30 under its box to its top = thrown from inside */
            if (*rec && (s0[0] != 0.0f || s0[1] != 0.0f || s0[2] != 0.0f)) {
                float fx = (s0[0] - c[0]) / h[0], fy = (s0[1] - c[1]) / h[1];
                int in = shell ? ell_q(s0, c, h) < 1.0f : fx * fx + fy * fy < 1.0f;
                if (in && s0[2] >= zlo - 30.0f && s0[2] <= zhi) { *why = "starts inside, its thrower stood inside the shield (thrown from inside): passes"; return V_INSIDE; }
            } else if (!shell) {                                                 /* no spawn record: how deep it starts */
                float hm = h[0] < h[1] ? h[0] : h[1]; if (h[2] < hm) hm = h[2];
                float band = SWALLOW_BAND > 0.15f * hm ? SWALLOW_BAND : 0.15f * hm, in = 1.0f - band / hm;
                if (in > 0.0f && ell_q(hp, c, h) < in * in) { *why = "starts deep inside, moving in (thrown from inside): passes"; return V_INSIDE; }
            }
        }
        /* out along the surface normal (its level part where it points down: never toward the ground) */
        float on[3] = { g[0], g[1], g[2] < 0.0f ? 0.0f : g[2] }, ol = sqrtf(dot3(on, on));
        if (ol > 1e-12f) { on[0] /= ol; on[1] /= ol; on[2] /= ol; }
        else { on[0] = -d[0] / dl; on[1] = -d[1] / dl; on[2] = -d[2] / dl; }
        float bk[3] = { -on[0], -on[1], -on[2] };
        float out = ell_exit_back(hp, bk, c, h);                                     /* to the model surface along on */
        out = shell ? out + SHELL_CLEAR : (out > 0.0f ? out + 0.25f : 1.0f);
        if (out > BACK_MAX) out = BACK_MAX;
        float np[3] = { hp[0] + on[0] * out, hp[1] + on[1] * out, hp[2] + on[2] * out };
        memcpy(hit + 8, np, 12);
        met_put(o, s);
        InterlockedIncrement(&st_swallow);
        *why = "swallowed by the moving shield (starts inside near the surface, moving in): MET, pushed out";
        return V_MET;
    }
    float v[3];
    if (!velocity(o, v)) { *why = "velocity unknown: MET"; return V_MET; }
    float v2 = dot3(v, v);
    if (!(v2 > 1e-12f)) {
        if (v2 == v2) { *why = "not moving: passes"; return V_LEAVING; }
        *why = "velocity NaN: MET"; return V_MET;
    }
    const float *p = (const float *)(o + OFF_POS);
    float r[3];
    /* a piece, or a grenade nobody threw (script-spawned), with a placed spawn point: where it came from */
    if ((kind == K_PIECE || tp == 0xFF) && *rec && (s0[0] != 0.0f || s0[1] != 0.0f || s0[2] != 0.0f)) {
        if (box && ell_q(s0, c, h) < 1.0f) { *why = "spawned inside the shield: passes"; return V_INSIDE; }
        r[0] = p[0] - s0[0]; r[1] = p[1] - s0[1]; r[2] = p[2] - s0[2];
        if (dot3(v, r) > 0.0f) { *why = "flies on from its spawn point outside: MET"; return V_MET; }
        *why = "turned back (bounced): passes"; return V_LEAVING;
    }
    r[0] = p[0] - c[0]; r[1] = p[1] - c[1]; r[2] = p[2] - c[2];
    if (box) { r[0] /= h[0] * h[0]; r[1] /= h[1] * h[1]; r[2] /= h[2] * h[2]; }     /* the surface normal there */
    if (dot3(v, r) > 0.0f) { *why = box ? "moves out of the shield's surface: passes" : "moves away from the shield's origin: passes"; return V_LEAVING; }
    *why = box ? "moves into the shield's surface: MET" : "moves toward the shield's origin: MET";
    return V_MET;
}

static uint8_t coll_hook(uint8_t *a, uint8_t *b, int where, uint8_t *hit)
{
    uint8_t r = real_coll(a, b);
    if (!r || !cfg_enabled) return r;
    int sb = shield_of(b), sa = sb ? 0 : shield_of(a);
    if (!sb && !sa) return r;
    uint8_t *s = sb ? b : a, *o = sb ? a : b;
    int bits = sb ? sb : sa;
    int kind = (cfg_block && !shield_of(o)) ? proj_kind(o, where) : K_NONE;
    if (kind == K_NONE) { InterlockedIncrement(&st_cveto[where]); return 0; }   /* units, vehicles, buildings, contactors, mines, debris */
    if (bits & 2) { InterlockedIncrement(&st_cdown); return 0; }                /* down: stops nothing */
    const char *why; int rec;
    int v = judge(o, s, kind, where == W_SWEEP ? hit : NULL, &rec, &why);
    switch (v) {
    case V_MET: InterlockedIncrement(&st_cmet[where]); break;
    case V_ALLIED: InterlockedIncrement(&st_callied); r = 0; break;
    case V_INSIDE: InterlockedIncrement(&st_cinside); r = 0; break;
    default: InterlockedIncrement(&st_cleave); r = 0; break;
    }
    if (cfg_log && (g_collLines[v] < 20 || (cfg_log >= 2 && g_collLines[v] < 500))) {
        InterlockedIncrement(&g_collLines[v]);
        logf_("%s %s 0x%X %p%s vs shield 0x%X %p: %s [met %ld pair + %ld sweep (%ld swallowed), own / allied %ld, outward %ld, inside %ld, down %ld, other pairs vetoed %ld + %ld; spawn records %ld (%ld with a side)]",
              where == W_SWEEP ? "sweep:" : "pair:", kind == K_GRENADE ? "grenade" : "piece",
              *(const uint32_t *)(o + OFF_ID), (void *)o, rec ? " (spawn record)" : "", *(const uint32_t *)(s + OFF_ID), (void *)s, why,
              (long)st_cmet[0], (long)st_cmet[1], (long)st_swallow, (long)st_callied, (long)st_cleave, (long)st_cinside, (long)st_cdown,
              (long)st_cveto[0], (long)st_cveto[1], (long)st_rec, (long)st_recown);
    }
    return r;
}
__attribute__((used, ms_abi, force_align_arg_pointer)) uint8_t hk_coll_pair(uint8_t *a, uint8_t *b) { return coll_hook(a, b, W_PAIR, NULL); }
/* the sweep thunk passes the engine's hit record (rbx at the call site) as the third argument */
__attribute__((used, ms_abi, force_align_arg_pointer)) uint8_t hk_coll_sweep(uint8_t *a, uint8_t *b, uint8_t *hit) { return coll_hook(a, b, W_SWEEP, hit); }

/* ---------------------------------------------------------------- hook 4: {if dead} on a shield answers for its wearer (0.3.1) */
/* SDL {if dead} = eCondition_Dead (game exe+0x76B640, editor +0x5E24C0, server +0x57E980; static read Dec 11 2026). Its vtable slot 1
 * takes e = [ctx] (the script's own entity), returns false unless e is an actor, then slot 3 reads e's eVitalityExtender
 * ([[e+0x578]+0x18]) flags +0x174: bit 0 dead (never cleared), bit 1 senseless, bit 2 downed (personage), bit 3 dead pending (load).
 * In a worn shield's script it tests the shield, never its wearer, and with_linked_entity does not reach worn items.
 * This dll: slot 1 of eCondition_Dead's vtable points to hk_dead. On an entity carrying Tag (up or down), linked (worn item 1,
 * placed 2..6) to a human holder (its slot-0 extender's owner is the holder), {if dead} answers for the holder: dead (bit 0 or 3)
 * or being deleted (+0x38 & 0x820); downed (bit 2 without bit 0) too with WearerDown=1; 0.3.3: dead too when the shield carries
 * RejectTag and the holder lacks NeedTag (his own state aside). Anything else: the engine's own test.
 * The holder stays linked to the corpse (the engine never unlinks worn items at death). MP: vitality is decided by the host and
 * sent to clients (command 0x51), so a client may answer one update late; a client cannot delete a host entity anyway. */
typedef uint8_t (*cond_fn)(void *self, uint8_t **ctx);
static cond_fn orig_dead;
static int cfg_wearer = 1, cfg_wearer_down = 0;
static volatile LONG st_wdead, st_wlive, st_wshield, st_wreject, g_wLines;
static volatile LONG64 g_wseen[1024];
/* 1 the first time this shield (id + pointer) answers dead: {if dead} and {if not dead} both ask, every ping */
static int wseen_first(const uint8_t *e)
{
    uint64_t key = ((uint64_t)*(const uint32_t *)(e + OFF_ID) << 40) ^ (uint64_t)(uintptr_t)e;
    if (!key) key = 1;
    uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ULL) >> 54);
    for (int i = 0; i < 16; i++) {
        LONG64 old = InterlockedCompareExchange64(&g_wseen[(h + i) & 1023], (LONG64)key, 0);
        if (old == (LONG64)key) return 0;
        if (!old) return 1;
    }
    return 0;
}
#define OFF_DELFL  0x38                      /* entity flags: 0x800 delete requested, 0x20 destroyed */
static volatile LONG g_wbadvec;
/* 0.3.3: the reject trusts breed tags only when gem_breedtags' ApplyBreed hook is really in this process (without it no man
 * carries "psyker" and every psyker would lose his shield). Checked once, at the first reject candidate (payload dlls load
 * before any scene runs). Every doubt keeps the shields. */
static volatile LONG g_btState;              /* 0 = not checked yet, 1 = hook found, -1 = not: the reject stays off */
static volatile LONG g_rejArmed, g_rejWait, g_ownKeep; /* armed at a RejectTag wearer carrying NeedTag; one-time log lines */
/* the first 14-byte absolute jmp (FF 25 00000000 + target) in p[0, n) whose target lies in [lo, hi), or NULL */
static const uint8_t *find_jmp_into(const uint8_t *p, size_t n, uintptr_t lo, uintptr_t hi)
{
    size_t i = 0;
    while (n >= 14 && i <= n - 14) {
        const uint8_t *q = memchr(p + i, 0xFF, n - 13 - i);
        if (!q) break;
        if (q[1] == 0x25 && !q[2] && !q[3] && !q[4] && !q[5]) {
            uint64_t t; memcpy(&t, q + 6, 8);
            if (t >= lo && t < hi) return q;
        }
        i = (size_t)(q - p) + 1;
    }
    return NULL;
}
static int bt_ok(void)
{
    if (g_btState) return g_btState > 0;
    char why[200] = "", path[MAX_PATH];
    unsigned long long at = 0;
    HMODULE m = GetModuleHandleA("gem_breedtags.dll");
    DWORD pn = m ? GetModuleFileNameA(m, path, MAX_PATH) : 0;
    char *bs = pn && pn < MAX_PATH - 24 ? strrchr(path, '\\') : NULL;
    if (!m) snprintf(why, sizeof why, "gem_breedtags.dll is not loaded");
    else if (!bs) snprintf(why, sizeof why, "gem_breedtags.dll path not readable");
    else {
        strcpy(bs + 1, "gem_breedtags.ini");
        if (!GetPrivateProfileIntA("breedtags", "Enabled", 1, path)) snprintf(why, sizeof why, "gem_breedtags.ini has Enabled=0");
    }
    if (!why[0]) {
        const uint8_t *eb = (const uint8_t *)GetModuleHandleA(NULL), *mb = (const uint8_t *)m;
        const IMAGE_NT_HEADERS64 *ent = (const IMAGE_NT_HEADERS64 *)(eb + ((const IMAGE_DOS_HEADER *)eb)->e_lfanew);
        const IMAGE_NT_HEADERS64 *mnt = (const IMAGE_NT_HEADERS64 *)(mb + ((const IMAGE_DOS_HEADER *)mb)->e_lfanew);
        const IMAGE_SECTION_HEADER *sc = IMAGE_FIRST_SECTION(ent);
        const uint8_t *j = NULL;
        for (int i = 0; i < ent->FileHeader.NumberOfSections && !j; i++, sc++)
            if (!memcmp(sc->Name, ".text", 5))
                j = find_jmp_into(eb + sc->VirtualAddress, sc->Misc.VirtualSize, (uintptr_t)mb, (uintptr_t)mb + mnt->OptionalHeader.SizeOfImage);
        if (!j) snprintf(why, sizeof why, "gem_breedtags' ApplyBreed hook is not in the exe code (BreedTags OFF: see gem_breedtags.log)");
        else at = (unsigned long long)(j - eb);
    }
    if (!why[0]) {                           /* its log, if it is this exe's: a failed container check turns breed tags off */
        static char lg[65536];
        char exe[MAX_PATH], need[MAX_PATH + 16];
        DWORD en = GetModuleFileNameA(NULL, exe, MAX_PATH);
        const char *nm = en ? strrchr(exe, '\\') : NULL;
        snprintf(need, sizeof need, "loaded into %s", nm ? nm + 1 : exe);
        strcpy(bs + 1, "gem_breedtags.log");
        HANDLE fh = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (fh != INVALID_HANDLE_VALUE) {
            DWORD got = 0;
            if (ReadFile(fh, lg, sizeof lg - 1, &got, NULL)) {
                lg[got] = 0;
                const char *nl = strchr(lg, '\n');
                size_t l1 = nl ? (size_t)(nl - lg) : got;
                char first[512]; if (l1 >= sizeof first) l1 = sizeof first - 1;
                memcpy(first, lg, l1); first[l1] = 0;
                if (strstr(first, need) && strstr(lg, "container sanity check failed"))
                    snprintf(why, sizeof why, "gem_breedtags.log reports its container sanity check failed (breed tags OFF)");
            }
            CloseHandle(fh);
        }
    }
    LONG st = why[0] ? -1 : 1;
    if (!InterlockedCompareExchange(&g_btState, st, 0)) {
        if (st < 0) logf_("[GEM Forcefield %s] WARNING: RejectTag %s stays off: %s, so no man can be trusted to carry breed tag %s",
                          FF_VERSION, cfg_reject, why, cfg_need);
        else logf_("[GEM Forcefield %s] breed tags checked: gem_breedtags' ApplyBreed hook found (jmp at exe+0x%llX)", FF_VERSION, at);
    }
    return g_btState > 0;
}
/* 0.3.3: shield (id + pointer) -> the last man seen carrying NeedTag while wearing it; he keeps it whatever a later read says */
#define OWN_N 4096                           /* 0.3.4: was 512, filled for good over a long session; a full chain now gives up its first slot */
static volatile LONG64 g_ownK[OWN_N], g_ownV[OWN_N];
static uint64_t ent_key(const uint8_t *e)
{
    uint64_t k = ((uint64_t)*(const uint32_t *)(e + OFF_ID) << 40) ^ (uint64_t)(uintptr_t)e;
    return k ? k : 1;
}
static void own_set(const uint8_t *e, const uint8_t *h)
{
    uint64_t k = ent_key(e);
    uint32_t x = (uint32_t)((k * 0x9E3779B97F4A7C15ULL) >> 52);
    for (int i = 0; i < 16; i++) {
        int j = (int)((x + i) & (OWN_N - 1));
        LONG64 old = InterlockedCompareExchange64(&g_ownK[j], (LONG64)k, 0);
        if (!old || old == (LONG64)k) { InterlockedExchange64(&g_ownV[j], (LONG64)ent_key(h)); return; }
    }
    InterlockedExchange64(&g_ownV[x], 0); InterlockedExchange64(&g_ownK[x], (LONG64)k); InterlockedExchange64(&g_ownV[x], (LONG64)ent_key(h));
}
static int own_is(const uint8_t *e, const uint8_t *h)
{
    uint64_t k = ent_key(e);
    uint32_t x = (uint32_t)((k * 0x9E3779B97F4A7C15ULL) >> 52);
    for (int i = 0; i < 16; i++) {
        int j = (int)((x + i) & (OWN_N - 1));
        LONG64 old = g_ownK[j];
        if (old == (LONG64)k) return (uint64_t)g_ownV[j] == ent_key(h);
        if (!old) return 0;
    }
    return 0;
}
#define OFF_VIT    0x18                      /* extender block slot 0: the eVitalityExtender (its +0x18 = its owner) */
#define VIT_FLAGS  0x174
/* -1 = not a linked shield on a human (engine's own test); else 0 alive, 1 dead or going, 2 downed,
 * 3 not his (0.3.3: the shield carries RejectTag, the man lacks NeedTag; a broken tag vector keeps the shield) */
static int wearer_state(const uint8_t *e, const uint8_t **holder)
{
    int b = tag_bits(e);
    if (b <= 0 || !(b & 1)) return -1;
    const uint8_t *lk = *(const uint8_t *const *)(e + g_linkOff);
    if (!lk) return -1;
    int32_t lt = *(const int32_t *)(lk + g_ltypeOff);
    if (lt < 1 || lt > 6) return -1;
    const uint8_t *h = *(const uint8_t *const *)(lk + 8);
    if (!h || !(*(const uint32_t *)(h + OFF_KIND) & 2)) return -1;
    *holder = h;
    if (*(const uint32_t *)(h + OFF_DELFL) & 0x820) return 1;
    const uint8_t *blk = *(const uint8_t *const *)(h + OFF_EXT);
    const uint8_t *vit = blk ? *(const uint8_t *const *)(blk + OFF_VIT) : NULL;
    if (!vit || *(const uint8_t *const *)(vit + 0x18) != h) return -1;           /* no human vitality (a vehicle) */
    uint32_t f = *(const uint32_t *)(vit + VIT_FLAGS);
    if (f & 9) return 1;
    if (cfg_reject[0] && cfg_need[0] && tag_has(e, cfg_reject) == 1) {
        int hn = tag_has(h, cfg_need), bt = bt_ok();
        uint32_t eid = *(const uint32_t *)(e + OFF_ID), hid = *(const uint32_t *)(h + OFF_ID);
        if (hn > 0) {
            own_set(e, h);
            if (bt && !g_rejArmed && !InterlockedExchange(&g_rejArmed, 1))
                logf_("[GEM Forcefield %s] RejectTag %s armed: shield 0x%X's wearer 0x%X carries %s", FF_VERSION, cfg_reject, eid, hid, cfg_need);
        }
        else if (!hn && bt) {
            if (own_is(e, h)) {
                if (!InterlockedExchange(&g_ownKeep, 1))
                    logf_("[GEM Forcefield %s] shield 0x%X kept: its wearer 0x%X carried %s with it before (tags read without it now)",
                          FF_VERSION, eid, hid, cfg_need);
            }
            else if (g_rejArmed) return 3;                                    /* not his: dead whatever his state */
            else if (!InterlockedExchange(&g_rejWait, 1))
                logf_("[GEM Forcefield %s] RejectTag %s not armed yet: shield 0x%X on wearer 0x%X without %s is kept (no %s wearer seen yet)",
                      FF_VERSION, cfg_reject, eid, hid, cfg_need, cfg_need);
        }
        if (hn < 0 && !InterlockedExchange(&g_wbadvec, 1))
            logf_("WARNING: holder %p tag vector at +0x%X does not look like one (wrong EntityTagsOffset?): its %s shield is kept",
                  (const void *)h, cfg_tagoff, cfg_reject);
    }
    return (f & 4) ? 2 : 0;
}
__attribute__((used, ms_abi, force_align_arg_pointer)) uint8_t hk_dead(void *self, uint8_t **ctx)
{
    uint8_t *e = ctx ? *ctx : NULL;
    if (cfg_wearer && e) {
        const uint8_t *h = NULL;
        int w = wearer_state(e, &h);
        if (w >= 0) {
            uint8_t r = w == 1 || w == 3 || (w == 2 && cfg_wearer_down);
            InterlockedIncrement(r ? &st_wdead : &st_wlive);
            if (w == 3) InterlockedIncrement(&st_wreject);
            if (r && wseen_first(e)) {
                LONG n = InterlockedIncrement(&st_wshield);
                if (cfg_log && (g_wLines < 30 || (cfg_log >= 2 && g_wLines < 500))) {
                    InterlockedIncrement(&g_wLines);
                    char why[3 * TLEN + 64];
                    if (w == 3) snprintf(why, sizeof why, "not a %s (no tag %s; the shield carries %s)", cfg_need, cfg_need, cfg_reject);
                    else snprintf(why, sizeof why, "%s", w == 2 ? "down (WearerDown=1)" : "dead");
                    logf_("shield 0x%X %p: its wearer 0x%X %p is %s, so {if dead} on it answers dead [%ld shields so far; %ld dead / %ld alive answers, %ld not his]",
                          *(const uint32_t *)(e + OFF_ID), (void *)e, *(const uint32_t *)(h + OFF_ID), (const void *)h,
                          why, n, (long)st_wdead, (long)st_wlive, (long)st_wreject);
                }
            }
            return r;
        }
    }
    return orig_dead(self, ctx);
}

/* ---------------------------------------------------------------- finders */
#define W 0x100
/* blastwave loop: lea rax,[rbp+info]; mov rdx,[rdx+0A0h]; mov [rsp+20h],rax; call Init;
 *                 lea rcx,[rbp+ctx]; call Absorb; mov edx,2; lea rcx,[rbp+info+2Ch]; call Convert */
static const uint16_t SIG_SITE[] = {
    0x48, 0x8D, 0x45, W, 0x48, 0x8B, 0x92, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x89, 0x44, 0x24, 0x20,
    0xE8, W, W, W, W, 0x48, 0x8D, 0x4D, W, 0xE8, W, W, W, W, 0xBA, 0x02, 0x00, 0x00, 0x00,
    0x48, 0x8D, 0x4D, W, 0xE8, W, W, W, W
};
/* editor: lea rax,[rbp+info]; mov [rsp+20h],rax; mov r9,rdx; mov r8,[r14+x]; mov rdx,[rdx+0A0h];
 *         lea rcx,[rbp+ctx]; call Init; lea rcx,[rbp+ctx]; call Absorb; mov edx,2; lea rcx,[rbp+info+2Ch]; call Convert */
static const uint16_t SIG_SITE_ED[] = {
    0x48, 0x8D, 0x45, W, 0x48, 0x89, 0x44, 0x24, 0x20, 0x4C, 0x8B, 0xCA, 0x4D, 0x8B, 0x46, W,
    0x48, 0x8B, 0x92, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x8D, 0x4D, W, 0xE8, W, W, W, W,
    0x48, 0x8D, 0x4D, W, 0xE8, W, W, W, W, 0xBA, 0x02, 0x00, 0x00, 0x00, 0x48, 0x8D, 0x4D, W,
    0xE8, W, W, W, W
};
/* per variant: info disp byte, Init call, Absorb call, result disp byte */
static const struct { const uint16_t *sig; size_t n; int info, init, call, res; } VARIANTS[] = {
    { SIG_SITE,    sizeof SIG_SITE / 2,    3, 16, 25, 38 },     /* game, server */
    { SIG_SITE_ED, sizeof SIG_SITE_ED / 2, 3, 27, 36, 49 },     /* editor */
};
/* Absorb: mov [rsp+20h],rbx; push rdi; sub rsp,50h; mov rbx,rcx; movaps [rsp+40h],xmm6;
 *         mov rcx,[rcx+18h]; add rcx,2Ch; cmp dword [rcx],2 */
static const uint16_t SIG_ABSORB[] = {
    0x48, 0x89, 0x5C, 0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0xD9, 0x0F, 0x29, 0x74,
    0x24, 0x40, 0x48, 0x8B, 0x49, 0x18, 0x48, 0x83, 0xC1, 0x2C, 0x83, 0x39, 0x02
};
/* Init writes the record to ctx+8 (mov [rcx+8],r9) and the info to ctx+18h (mov [rdi+18h],rax) */
static const uint8_t INIT_REC[]  = { 0x4C, 0x89, 0x49, 0x08 };
static const uint8_t INIT_INFO[] = { 0x48, 0x89, 0x47, 0x18 };

typedef struct { uint8_t *p; size_t n; } span_t;

static int text_span(uint8_t *base, span_t *t)
{
    IMAGE_DOS_HEADER *d = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + d->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
        if (!memcmp(s->Name, ".text", 5)) { t->p = base + s->VirtualAddress; t->n = s->Misc.VirtualSize; return 1; }
    return 0;
}

static int match(const uint8_t *p, const uint16_t *sig, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (sig[i] != W && p[i] != sig[i]) return 0;
    return 1;
}

static uint8_t *rel32(uint8_t *ins, int len) { return ins + len + *(const int32_t *)(ins + len - 4); }

static int in_span(const span_t *t, const uint8_t *p) { return p >= t->p && p < t->p + t->n; }

static int has_bytes(const uint8_t *p, size_t n, const uint8_t *pat, size_t m)
{
    for (size_t i = 0; i + m <= n; i++) if (!memcmp(p + i, pat, m)) return 1;
    return 0;
}

/* finds the absorb call site of the blastwave loop and the absorb function */
static const char *find_blast(uint8_t *base, uint8_t **site_out, uint8_t **absorb_out)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    uint8_t *hit = NULL; int count = 0, v = -1;
    for (int k = 0; k < (int)(sizeof VARIANTS / sizeof VARIANTS[0]); k++)
        for (uint8_t *p = t.p; p + VARIANTS[k].n <= t.p + t.n; p++)
            if (match(p, VARIANTS[k].sig, VARIANTS[k].n)) { if (!hit) { hit = p; v = k; } count++; }
    if (!count) return "blastwave absorb call not found (unknown exe build)";
    if (count > 1) return "blastwave absorb call not unique";
    uint8_t *site = hit + VARIANTS[v].call;
    if ((uint8_t)(hit[VARIANTS[v].info] + 0x2C) != hit[VARIANTS[v].res]) return "info / result offsets do not agree";    /* the result read back is info+2Ch */
    uint8_t *init = rel32(hit + VARIANTS[v].init, 5), *absorb = rel32(site, 5);
    if (!in_span(&t, init) || !in_span(&t, absorb)) return "call targets outside .text";
    if (!match(absorb, SIG_ABSORB, sizeof SIG_ABSORB / 2))
        return "absorb function changed (patched by another dll, or a new exe build)";
    if (!has_bytes(init, 0x80, INIT_REC, sizeof INIT_REC) || !has_bytes(init, 0x80, INIT_INFO, sizeof INIT_INFO))
        return "absorb context layout changed (record +8 / info +18h not found)";
    *site_out = site; *absorb_out = absorb;
    return NULL;
}

/* filter tail, bits 10 and 11 (game / server: short je; editor: near je):
 *   bt edx,0Ah ; jae ; mov rcx,[rbx+LINK] ; mov rax,[rsi+IGN] ; cmp [rcx+8],rax ; je
 *   bt edx,0Bh ; jae ; mov rax,[rbx+LINK] ; cmp dword [rax+LTYPE],1 ; je            */
static size_t je_len(const uint8_t *p) { return p[0] == 0x74 ? 2 : (p[0] == 0x0F && p[1] == 0x84) ? 6 : 0; }
static int bits_block(const uint8_t *p, uint32_t *link, uint32_t *ign, uint32_t *ltype, size_t *len)
{
    static const uint8_t A0[] = { 0x0F, 0xBA, 0xE2, 0x0A, 0x73 }, B0[] = { 0x0F, 0xBA, 0xE2, 0x0B, 0x73 };
    if (memcmp(p, A0, 5)) return 0;
    const uint8_t *q = p + 6;                                                /* mov rcx,[rbx+LINK] */
    if (q[0] != 0x48 || q[1] != 0x8B || q[2] != 0x8B) return 0;
    uint32_t l1 = *(const uint32_t *)(q + 3); q += 7;
    if (q[0] != 0x48 || q[1] != 0x8B || q[2] != 0x46) return 0;             /* mov rax,[rsi+IGN] */
    uint32_t ig = q[3]; q += 4;
    if (q[0] != 0x48 || q[1] != 0x39 || q[2] != 0x41 || q[3] != 0x08) return 0;   /* cmp [rcx+8],rax */
    q += 4;
    size_t j = je_len(q); if (!j) return 0; q += j;
    if (memcmp(q, B0, 5)) return 0;
    q += 6;
    if (q[0] != 0x48 || q[1] != 0x8B || q[2] != 0x83) return 0;             /* mov rax,[rbx+LINK] */
    uint32_t l2 = *(const uint32_t *)(q + 3); q += 7;
    if (q[0] != 0x83 || q[1] != 0x78 || q[3] != 0x01) return 0;             /* cmp dword [rax+LTYPE],1 */
    uint32_t lt = q[2]; q += 4;
    j = je_len(q); if (!j) return 0; q += j;
    if (l1 != l2) return 0;
    *link = l1; *ign = ig; *ltype = lt; *len = (size_t)(q - p);
    return 1;
}
/* entry: mov [rsp+8],rbx ; mov [rsp+x],rbp ; mov [rsp+y],rsi ; push rdi ; sub rsp,n ; mov rbx,rdx ; mov rsi,rcx ; test rdx,rdx ; je */
static size_t entry_len(const uint8_t *p)
{
    static const uint8_t E0[] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24 };
    static const uint8_t E1[] = { 0x48, 0x89, 0x74, 0x24 };
    static const uint8_t E2[] = { 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xF1, 0x48, 0x85, 0xD2, 0x0F, 0x84 };
    if (memcmp(p, E0, sizeof E0) || memcmp(p + 10, E1, sizeof E1) || p[15] != 0x57 || p[16] != 0x48) return 0;
    size_t k;
    if (p[17] == 0x83 && p[18] == 0xEC) k = 20;
    else if (p[17] == 0x81 && p[18] == 0xEC) k = 23;
    else return 0;
    return memcmp(p + k, E2, sizeof E2) ? 0 : k + sizeof E2;
}
/* finds the filter's entry and its offsets: mask (lea rdi,[rcx+MASK]), ignore (cmp rdx,[rcx+IGN]), link record, link type */
static const char *find_filter(uint8_t *base, uint8_t **entry_out, uint32_t *mask, uint32_t *link, uint32_t *ltype)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    uint8_t *hit = NULL; int count = 0; uint32_t lk = 0, ig = 0, lt = 0; size_t blen = 0;
    for (uint8_t *p = t.p; p + 0x40 <= t.p + t.n; p++) {
        uint32_t a, b, c; size_t n;
        if (p[0] == 0x0F && bits_block(p, &a, &b, &c, &n)) { if (!hit) { hit = p; lk = a; ig = b; lt = c; blen = n; } count++; }
    }
    if (!count) return "query filter (item / holder tests) not found (unknown exe build)";
    if (count > 1) return "query filter tests not unique";
    uint8_t *entry = NULL;
    for (uint8_t *p = hit - 8; p > hit - 0x300 && p >= t.p; p--)
        if (entry_len(p)) { entry = p; break; }
    if (!entry) return "query filter entry not found";
    if (((uintptr_t)entry & 15) != 0) return "query filter entry not 16-byte aligned";
    /* in the body: cmp rdx,[rcx+IGN] (48 3B 51 IGN) and lea rdi,[rcx+MASK] (48 8D 79 MASK) */
    int okIgn = 0, okMask = 0; uint32_t mk = 0;
    for (uint8_t *p = entry; p + 4 <= hit; p++) {
        if (p[0] == 0x48 && p[1] == 0x3B && p[2] == 0x51 && p[3] == ig) okIgn = 1;
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x79 && !okMask) { okMask = 1; mk = p[3]; }
    }
    if (!okIgn) return "query filter ignore-entity test does not match the holder test";
    if (!okMask || mk != 0x10) return "query filter mask offset not found / not +0x10";
    if (lk < 0x100 || lk > 0x2000 || lt >= 0x80) return "query filter link offsets out of range";   /* lt is a signed disp8 */
    (void)blen;
    *entry_out = entry; *mask = mk; *link = lk; *ltype = lt;
    return NULL;
}

/* collides(A,B), whole body (0x8B bytes, identical in the game / editor / server 1.069 exes): flags +0x38, profile +0x588,
 * CollideWith +0x74 / id +0x78, flags +0x1C0, NoCollideForStable +0x62, link +0x560, link type +0x7C */
static const uint8_t SIG_COLL[] = {
    0x8B, 0x42, 0x38, 0x4C, 0x8B, 0xC2, 0x4C, 0x8B, 0xC9, 0xA9, 0x20, 0x08, 0x00, 0x00, 0x75, 0x78,
    0xF6, 0x41, 0x3A, 0x01, 0x75, 0x07, 0xC1, 0xE8, 0x10, 0xA8, 0x01, 0x75, 0x6B, 0x48, 0x8B, 0x82,
    0x88, 0x05, 0x00, 0x00, 0x4D, 0x8B, 0x91, 0x88, 0x05, 0x00, 0x00, 0x0F, 0xBE, 0x40, 0x78, 0x99,
    0x83, 0xE2, 0x07, 0x03, 0xC2, 0x8B, 0xC8, 0x83, 0xE0, 0x07, 0x2B, 0xC2, 0xC1, 0xF9, 0x03, 0x48,
    0x63, 0xC9, 0x42, 0x0F, 0xB6, 0x54, 0x11, 0x74, 0x8B, 0xC8, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xD3,
    0xE0, 0x84, 0xD0, 0x74, 0x33, 0x41, 0x8B, 0x81, 0xC0, 0x01, 0x00, 0x00, 0xC1, 0xE8, 0x04, 0xA8,
    0x01, 0x75, 0x07, 0x41, 0x80, 0x7A, 0x62, 0x00, 0x75, 0x1E, 0x49, 0x8B, 0x80, 0x60, 0x05, 0x00,
    0x00, 0x83, 0x78, 0x7C, 0x02, 0x75, 0x0E, 0x41, 0x8B, 0x80, 0xC0, 0x01, 0x00, 0x00, 0xC1, 0xE8,
    0x17, 0xA8, 0x01, 0x74, 0x03, 0xB0, 0x01, 0xC3, 0x32, 0xC0, 0xC3
};
static const uint8_t SWEEP_MASK[] = { 0xBA, 0x02, 0x20, 0x11, 0x00 };          /* mov edx,112002h: the grenade sweep's query */
/* the sweep call: mov rdx,[rbx+18h] (the hit record's entity); mov rcx,[rsi+308h] (the grenade); call collides: rbx = the record */
static const uint8_t SWEEP_REC[] = { 0x48, 0x8B, 0x53, 0x18, 0x48, 0x8B, 0x8E, 0x08, 0x03, 0x00, 0x00 };
#define MAX_CSITES 8
/* finds collides() and every E8 call to it; the sweep site is the one with the 0x112002 query in the 0x180 bytes before it */
static const char *find_coll(uint8_t *base, uint8_t **fn_out, uint8_t **sites, int *kinds, int *nsites)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    uint8_t *fn = NULL; int count = 0;
    for (uint8_t *p = t.p; p + sizeof SIG_COLL <= t.p + t.n; p++)
        if (p[0] == 0x8B && !memcmp(p, SIG_COLL, sizeof SIG_COLL)) { if (!fn) fn = p; count++; }
    if (!count) return "collides() not found (unknown exe build or hooked by another dll)";
    if (count > 1) return "collides() not unique";
    if (((uintptr_t)fn & 15) || fn[-1] != 0xCC) return "collides() not at a function start";
    int n = 0, npair = 0, nsweep = 0;
    for (uint8_t *p = t.p; p + 5 <= t.p + t.n; p++) {
        if (*p == 0xE9 && rel32(p, 5) == fn) return "collides() has a tail-jump caller (unknown exe build)";
        if (*p != 0xE8 || rel32(p, 5) != fn) continue;
        if (n == MAX_CSITES) return "too many collides() call sites";
        int sw = p - t.p >= 0x180 && has_bytes(p - 0x180, 0x180, SWEEP_MASK, sizeof SWEEP_MASK);
        sites[n] = p; kinds[n] = sw ? W_SWEEP : W_PAIR; n++;
        if (sw) nsweep++; else npair++;
    }
    if (npair != 2 || nsweep != 1) return "collides() call sites are not the 2 pair-gate calls + 1 grenade-sweep call of 1.069";
    uint8_t *pp[2]; int k = 0;
    for (int i = 0; i < n; i++) {
        if (kinds[i] == W_PAIR) pp[k++] = sites[i];
        else if (sites[i] - t.p < (ptrdiff_t)sizeof SWEEP_REC || memcmp(sites[i] - sizeof SWEEP_REC, SWEEP_REC, sizeof SWEEP_REC))
            return "the grenade sweep's call is not mov rdx,[rbx+18h]; mov rcx,[rsi+308h]; call (hit record not in rbx: unknown exe build)";
    }
    if (pp[1] - pp[0] > 0x40) return "the 2 pair-gate call sites are not in one function (unknown exe build)";
    *fn_out = fn; *nsites = n;
    return NULL;
}

/* section by exact name (".rdata", ".data") */
static int sec_span(uint8_t *base, const char *nm, span_t *t)
{
    IMAGE_DOS_HEADER *d = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + d->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    size_t n = strlen(nm);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
        if (!memcmp(s->Name, nm, n) && (n == 8 || !s->Name[n])) { t->p = base + s->VirtualAddress; t->n = s->Misc.VirtualSize; return 1; }
    return 0;
}

/* a class's vtable from its RTTI: type descriptor = the decorated name - 0x10 (in .data), its complete object locator at
 * offset 0 (signature 1, self rva at +0x14) in .rdata, vtable = the qword after the one pointing at that locator.
 * Exactly one of each, or NULL (eGrenadeSimulator / eBodySimulator / eStuffExtender@Entity: one each in all three 1.069 exes) */
static const void *rtti_vtable(uint8_t *base, const char *cls)
{
    span_t dt, rd, tx;
    if (!sec_span(base, ".data", &dt) || !sec_span(base, ".rdata", &rd) || !text_span(base, &tx)) return NULL;
    size_t n = strlen(cls) + 1;
    const uint8_t *col = NULL; int ncol = 0;
    for (const uint8_t *p = dt.p + 0x10; p + n <= dt.p + dt.n; p++) {
        if (*p != '.' || memcmp(p, cls, n)) continue;
        uint32_t td = (uint32_t)(p - 0x10 - base);
        for (const uint8_t *c = rd.p; c + 0x18 <= rd.p + rd.n; c += 4)
            if (*(const uint32_t *)c == 1 && *(const uint32_t *)(c + 4) == 0 && *(const uint32_t *)(c + 0xC) == td &&
                *(const uint32_t *)(c + 0x14) == (uint32_t)(c - base)) { col = c; ncol++; }
    }
    if (ncol != 1) return NULL;
    /* absolute pointers: relocated to this mapping, or still at the header's image base (an offline test maps a 2nd exe there) */
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    uint64_t ib = nt->OptionalHeader.ImageBase, sz = nt->OptionalHeader.SizeOfImage;
    uint64_t w1 = (uint64_t)(uintptr_t)col, w2 = ib + (uint64_t)(col - base);
    const uint8_t *vt = NULL; int nvt = 0;
    for (const uint8_t *q = rd.p; q + 16 <= rd.p + rd.n; q += 8)
        if (*(const uint64_t *)q == w1 || *(const uint64_t *)q == w2) { vt = q + 8; nvt++; }
    if (nvt != 1) return NULL;
    uint64_t f = *(const uint64_t *)vt;
    if (f - ib < sz && !in_span(&tx, (const uint8_t *)(uintptr_t)f)) f = (uint64_t)(uintptr_t)base + (f - ib);
    return in_span(&tx, (const uint8_t *)(uintptr_t)f) ? vt : NULL;
}

/* player vs player relation: movzx eax,[rcx]; movzx r8d,[rdx]; cmp al,r8b; jne; mov eax,2; ret; ...; imul eax,[stride];
 * add eax,ecx; movsxd rcx,eax; mov rax,[table]; mov eax,[rax+rcx*4]; ret; xor eax,eax; ret */
static const uint16_t SIG_REL[] = {
    0x0F, 0xB6, 0x01, 0x44, 0x0F, 0xB6, 0x02, 0x41, 0x3A, 0xC0, 0x75, 0x06, 0xB8, 0x02, 0x00, 0x00, 0x00, 0xC3,
    0x8B, 0xC8, 0x41, 0x8B, 0xC0, 0x83, 0xF9, 0x12, 0x73, 0x1C, 0x83, 0xF8, 0x12, 0x73, 0x17, 0x0F, 0xAF, 0x05, W, W, W, W,
    0x03, 0xC1, 0x48, 0x63, 0xC8, 0x48, 0x8B, 0x05, W, W, W, W, 0x8B, 0x04, 0x88, 0xC3, 0x33, 0xC0, 0xC3
};
/* hook 3 data: the three vtables and the relation function */
static const char *find_hook3(uint8_t *base, const void **gren, const void **body, const void **stuff, uint8_t **rel)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    *gren = rtti_vtable(base, ".?AVeGrenadeSimulator@@");
    *body = rtti_vtable(base, ".?AVeBodySimulator@@");
    *stuff = rtti_vtable(base, ".?AVeStuffExtender@Entity@@");
    if (!*gren || !*body || !*stuff || *gren == *body) return "grenade / body simulator or stuff extender vtable not found (RTTI)";
    uint8_t *hit = NULL; int count = 0;
    for (uint8_t *p = t.p; p + sizeof SIG_REL / 2 <= t.p + t.n; p++)
        if (p[0] == 0x0F && match(p, SIG_REL, sizeof SIG_REL / 2)) { if (!hit) hit = p; count++; }
    if (count != 1) return count ? "player relation function not unique" : "player relation function not found";
    if (((uintptr_t)hit & 15) || hit[-1] != 0xCC) return "player relation function not at a function start";
    *rel = hit;
    return NULL;
}

/* 0.3.1: the entity create function Entity*(Desc*). Game / server and editor builds start differently; both read the creator
 * from Desc+0x38 under flag bit 13 (bt reg,0Dh; jae; mov reg,[desc+38h]) and return 0 for a used desc (test byte [rcx],1) */
static const uint8_t SIG_CREATE_GS[] = {          /* push rbp; push rsi; push r15; lea rbp,[rsp-80h]; sub rsp,180h; xor r15d,r15d; mov rsi,rcx; test byte [rcx],1; je; xor eax,eax */
    0x40, 0x55, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0x80, 0x48, 0x81, 0xEC, 0x80, 0x01, 0x00, 0x00, 0x45, 0x33, 0xFF,
    0x48, 0x8B, 0xF1, 0xF6, 0x01, 0x01, 0x74, 0x0E, 0x33, 0xC0 };
static const uint8_t SIG_CREATE_ED[] = {          /* mov [rsp+20h],rbx; push rbp,rsi,rdi,r12-r15; lea rbp,[rsp-0C0h]; sub rsp,1C0h; movaps [rsp+1B0h],xmm6; mov rdi,rcx; xor r12d,r12d; mov [rbp+100h],r12d; test byte [rcx],1 */
    0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xAC, 0x24,
    0x40, 0xFF, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0xC0, 0x01, 0x00, 0x00, 0x0F, 0x29, 0xB4, 0x24, 0xB0, 0x01, 0x00, 0x00, 0x48,
    0x8B, 0xF9, 0x45, 0x33, 0xE4, 0x44, 0x89, 0xA5, 0x00, 0x01, 0x00, 0x00, 0xF6, 0x01, 0x01 };
static const char *find_create(uint8_t *base, uint8_t **fn_out)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    uint8_t *fn = NULL; int count = 0;
    for (uint8_t *p = t.p; p + sizeof SIG_CREATE_ED <= t.p + t.n; p++) {
        if ((p[0] == 0x40 && !memcmp(p, SIG_CREATE_GS, sizeof SIG_CREATE_GS)) ||
            (p[0] == 0x48 && !memcmp(p, SIG_CREATE_ED, sizeof SIG_CREATE_ED))) { if (!fn) fn = p; count++; }
    }
    if (count != 1) return count ? "create function not unique" : "create function not found (unknown exe build or hooked by another dll)";
    if (((uintptr_t)fn & 15) || fn[-1] != 0xCC) return "create function not at a function start";
    int creator = 0;
    for (uint8_t *p = fn; p + 12 <= fn + 0x400 && !creator; p++)
        if (p[0] == 0x0F && p[1] == 0xBA && (p[2] & 0xF8) == 0xE0 && p[3] == 0x0D)
            for (uint8_t *q = p + 4; q < p + 12; q++)
                if ((q[0] == 0x48 || q[0] == 0x4C) && q[1] == 0x8B && (q[2] & 0xC0) == 0x40 && (q[2] & 7) != 4 && q[3] == 0x38) { creator = 1; break; }
    if (!creator) return "create function: no creator read from desc+38h under flag bit 13 (unknown exe build)";
    for (uint8_t *p = t.p; p + 5 <= t.p + t.n; p++)                       /* nothing may jump into the 5 moved bytes */
        if ((*p == 0xE8 || *p == 0xE9) && rel32(p, 5) > fn && rel32(p, 5) < fn + 5) return "a branch lands inside the create function's first 5 bytes";
    *fn_out = fn;
    return NULL;
}
/* 0.3.1: the entity's spatial node (world box at +8): the grenade sweep reads it as mov r8,[rdi+disp32] shortly before its
 * box-overlap mode test (test dword [rax],1000h). One offset in every match, 0x5A8 in all three 1.069 exes */
static const char *find_box(uint8_t *base, uint32_t *off)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    static const uint8_t T1000[] = { 0xF7, 0x00, 0x00, 0x10, 0x00, 0x00 };
    uint32_t got = 0; int count = 0;
    for (uint8_t *p = t.p; p + 7 + 0x20 <= t.p + t.n; p++) {
        if (p[0] != 0x4C || p[1] != 0x8B || p[2] != 0x87) continue;
        uint32_t d = *(const uint32_t *)(p + 3);
        if (d < 0x400 || d > 0x2000 || !has_bytes(p + 7, 0x18, T1000, sizeof T1000)) continue;
        if (count && d != got) return "box offset differs between matches";
        got = d; count++;
    }
    if (!count) return "box read not found";
    *off = got;
    return NULL;
}

/* 0.3.1 hook 4: eCondition_Dead's test (slot 3), byte for byte in all three 1.069 exes:
 * test r8,r8; je; mov rax,[r8+578h]; mov rcx,[rax+18h]; test rcx,rcx; je; test byte [rcx+174h],1; je; mov al,1; ret; xor al,al; ret */
static const uint8_t SIG_DEAD[] = {
    0x4D, 0x85, 0xC0, 0x74, 0x1C, 0x49, 0x8B, 0x80, 0x78, 0x05, 0x00, 0x00, 0x48, 0x8B, 0x48, 0x18, 0x48, 0x85, 0xC9, 0x74,
    0x0C, 0xF6, 0x81, 0x74, 0x01, 0x00, 0x00, 0x01, 0x74, 0x03, 0xB0, 0x01, 0xC3, 0x32, 0xC0, 0xC3 };
/* an absolute code pointer read from .rdata: relocated to this mapping, or still at the header's image base (offline test) */
static uint8_t *abs_code(uint8_t *base, uint64_t f)
{
    span_t tx;
    if (!text_span(base, &tx)) return NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    uint64_t ib = nt->OptionalHeader.ImageBase, sz = nt->OptionalHeader.SizeOfImage;
    if (f - ib < sz && !in_span(&tx, (const uint8_t *)(uintptr_t)f)) f = (uint64_t)(uintptr_t)base + (f - ib);
    return in_span(&tx, (const uint8_t *)(uintptr_t)f) ? (uint8_t *)(uintptr_t)f : NULL;
}
/* the vtable of eCondition_Dead (RTTI), its slot 3 = the test above; slot 1 (the actor wrapper) is the one hooked */
static const char *find_dead(uint8_t *base, uint64_t **slot_out, uint8_t **wrap_out, uint8_t **test_out)
{
    span_t t;
    if (!text_span(base, &t)) return "no .text section";
    uint8_t *fn = NULL; int count = 0;
    for (uint8_t *p = t.p; p + sizeof SIG_DEAD <= t.p + t.n; p++)
        if (p[0] == 0x4D && !memcmp(p, SIG_DEAD, sizeof SIG_DEAD)) { if (!fn) fn = p; count++; }
    if (count != 1) return count ? "dead test not unique" : "dead test not found (unknown exe build)";
    const uint64_t *vt = (const uint64_t *)rtti_vtable(base, ".?AUeCondition_Dead@Interaction@@");
    if (!vt) return "eCondition_Dead vtable not found (RTTI)";
    if (abs_code(base, vt[3]) != fn) return "eCondition_Dead slot 3 is not the dead test";
    uint8_t *wrap = abs_code(base, vt[1]);
    if (wrap) {                                          /* engine code: e = [ctx]; actor test; jmp [vt+18h] (game / server / editor) */
        static const uint8_t ACT[] = { 0x41, 0xF6, 0x40, 0x30, 0x02 }, JMP3[] = { 0x48, 0xFF, 0x60, 0x18 };
        int a = 0, j = 0;
        for (int i = 0; i + 5 <= 0x80; i++) {                /* the editor's asserts [ctx] first: its jmp is at +0x50 */
            if (!memcmp(wrap + i, ACT, 5)) a = 1;
            if (a && !memcmp(wrap + i, JMP3, 4)) { j = 1; break; }
        }
        if (!j) return "eCondition_Dead slot 1 is not the actor wrapper (unknown exe build)";
    } else {                                             /* another payload dll swapped slot 1 first: chain its hook */
        IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
        uint64_t f = vt[1], ib = nt->OptionalHeader.ImageBase, sz = nt->OptionalHeader.SizeOfImage;
        if (!f || f - ib < sz || f - (uint64_t)(uintptr_t)base < sz) return "eCondition_Dead slot 1 points into the exe but not at its code";
        wrap = (uint8_t *)(uintptr_t)f;
    }
    if ((uintptr_t)(vt + 1) & 7) return "eCondition_Dead vtable not 8-byte aligned";
    *slot_out = (uint64_t *)(vt + 1); *wrap_out = wrap; *test_out = fn;
    return NULL;
}
/* swaps one vtable slot (one aligned 8-byte compare-exchange) */
static const char *patch_slot(uint64_t *slot, const void *to, uint64_t expect)
{
    DWORD prot;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &prot)) return "vtable not writable";
    LONG64 was = InterlockedCompareExchange64((volatile LONG64 *)slot, (LONG64)(uintptr_t)to, (LONG64)expect);
    VirtualProtect(slot, 8, prot, &prot);
    return (uint64_t)was == expect ? NULL : "vtable slot changed while patching";
}

/* entry patch: E9 rel32 to `to`, written as one aligned 8-byte store over the first instruction (5 bytes) */
static int entry_patch_bytes(const uint8_t *entry, const uint8_t *to, uint64_t *out)
{
    int64_t d = (int64_t)(to - (entry + 5));
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return 0;
    uint64_t q; memcpy(&q, entry, 8);
    uint8_t b[8]; memcpy(b, &q, 8);
    int32_t d32 = (int32_t)d;
    b[0] = 0xE9; memcpy(b + 1, &d32, 4);
    memcpy(out, b, 8);
    return 1;
}
static const uint8_t FIRST_INS[5] = { 0x48, 0x89, 0x5C, 0x24, 0x08 };     /* mov [rsp+8],rbx: position independent */
/* the create function's first 5 bytes, both position independent: push rbp; push rsi; push r15 (game / server) or
 * mov [rsp+20h],rbx (editor) */
static const uint8_t CREATE_GS5[5] = { 0x40, 0x55, 0x56, 0x41, 0x57 }, CREATE_ED5[5] = { 0x48, 0x89, 0x5C, 0x24, 0x20 };

/* thunk page layout */
#define PG_ABSORB   0x00     /* jmp [rip+0] -> hk_absorb */
#define PG_FILTER   0x20     /* jmp [rip+0] -> hk_filter */
#define PG_TRAMP    0x40     /* mov [rsp+8],rbx ; jmp [rip+0] -> entry+5 */
#define PG_COLLP    0x60     /* jmp [rip+0] -> hk_coll_pair */
#define PG_COLLS    0x70     /* mov r8,rbx (the hit record) ; jmp [rip+0] -> hk_coll_sweep */
#define PG_CTRAMP   0x90     /* create's first 5 bytes ; jmp [rip+0] -> create+5 */
#define PG_CREATE   0xB0     /* jmp [rip+0] -> hk_create */
#define PG_SIZE     0xC0
static void put_jmp(uint8_t *at, const void *to)
{
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };                    /* jmp [rip+0] */
    memcpy(at, jmp, 6); memcpy(at + 6, &to, 8);
}
static void build_page(uint8_t *page, uint8_t *filter_entry, uint8_t *create_entry)
{
    static const uint8_t mov_r8_rbx[3] = { 0x49, 0x89, 0xD8 };
    put_jmp(page + PG_ABSORB, (const void *)hk_absorb);
    put_jmp(page + PG_FILTER, (const void *)hk_filter);
    put_jmp(page + PG_COLLP, (const void *)hk_coll_pair);
    memcpy(page + PG_COLLS, mov_r8_rbx, 3);
    put_jmp(page + PG_COLLS + 3, (const void *)hk_coll_sweep);
    put_jmp(page + PG_CREATE, (const void *)hk_create);
    if (filter_entry) {
        memcpy(page + PG_TRAMP, FIRST_INS, 5);
        put_jmp(page + PG_TRAMP + 5, filter_entry + 5);
    }
    if (create_entry) {
        memcpy(page + PG_CTRAMP, create_entry, 5);
        put_jmp(page + PG_CTRAMP + 5, create_entry + 5);
    }
}

/* ---------------------------------------------------------------- ini */
/* 0.3.3: a tag value ends at the first ';', blank or tab (GetPrivateProfileString keeps inline comments). NeedTag is also
 * lowercased: breed tags arrive lowercase through gem_breedtags, so "NeedTag=Psyker" would match no man (script tags are
 * case-sensitive and kept as written) */
static void tag_clean(char *v, int lower)
{
    for (char *c = v; *c; c++) {
        if (*c == ';' || *c == ' ' || *c == '\t') { *c = 0; break; }
        if (lower && *c >= 'A' && *c <= 'Z') *c = (char)(*c + ('a' - 'A'));
    }
}
__attribute__((unused)) static void load_ini(const char *ini)
{
    cfg_enabled = GetPrivateProfileIntA("Forcefield", "Enabled", 1, ini);
    cfg_see = GetPrivateProfileIntA("Forcefield", "SeeThrough", 1, ini);
    GetPrivateProfileStringA("Forcefield", "Tag", "forcefield", cfg_tag, sizeof cfg_tag, ini);
    GetPrivateProfileStringA("Forcefield", "OffTag", "depleted", cfg_offtag, sizeof cfg_offtag, ini);
    cfg_log = GetPrivateProfileIntA("Forcefield", "Log", 1, ini);
    cfg_diag = GetPrivateProfileIntA("Forcefield", "Diag", 0, ini);
    cfg_block = GetPrivateProfileIntA("Forcefield", "Block", 1, ini);
    GetPrivateProfileStringA("Forcefield", "PieceCollider", "particle.fire", cfg_piececol, sizeof cfg_piececol, ini);
    GetPrivateProfileStringA("Forcefield", "GrenadeCollider", "grenade", cfg_grencol, sizeof cfg_grencol, ini);
    cfg_allies = GetPrivateProfileIntA("Forcefield", "Allies", 1, ini);
    cfg_wearer = GetPrivateProfileIntA("Forcefield", "WearerDead", 1, ini);
    cfg_wearer_down = GetPrivateProfileIntA("Forcefield", "WearerDown", 0, ini);
    GetPrivateProfileStringA("Forcefield", "RejectTag", "psyker_ff", cfg_reject, sizeof cfg_reject, ini);
    GetPrivateProfileStringA("Forcefield", "NeedTag", "psyker", cfg_need, sizeof cfg_need, ini);
    tag_clean(cfg_tag, 0); tag_clean(cfg_offtag, 0); tag_clean(cfg_reject, 0); tag_clean(cfg_need, 1);
    if (!cfg_need[0]) cfg_reject[0] = 0;
    char buf[32];
    GetPrivateProfileStringA("Forcefield", "EntityTagsOffset", "0x4E8", buf, sizeof buf, ini);
    cfg_tagoff = (uint32_t)strtoul(buf, NULL, 0);
    if (cfg_tagoff < 0x100 || cfg_tagoff > 0x2000) cfg_tagoff = 0x4E8;
}

/* ---------------------------------------------------------------- install */
static uint8_t *alloc_near(uint8_t *lo, uint8_t *hi)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, reach = 0x70000000;
    uintptr_t from = (uintptr_t)hi > reach ? ((uintptr_t)hi - reach + g) & ~(g - 1) : g;
    uintptr_t to = (uintptr_t)lo + reach;
    for (uintptr_t a = (uintptr_t)lo & ~(g - 1); a >= from && a >= g; a -= g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    for (uintptr_t a = ((uintptr_t)hi + g) & ~(g - 1); a < to; a += g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

/* repoints the 4-byte displacement that ends at `end` to `to` */
__attribute__((unused)) static int set_disp(uint8_t *end, uint8_t *to)
{
    int64_t d = (int64_t)(to - end);
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return 0;
    int32_t d32 = (int32_t)d; DWORD old;
    if (!VirtualProtect(end - 4, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(end - 4, &d32, 4);
    VirtualProtect(end - 4, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), end - 8, 8);
    return 1;
}

/* swaps a function's first 5 bytes (whole instructions, `first`) for a jmp to the thunk: one aligned 8-byte compare-exchange */
static const char *patch_entry(uint8_t *entry, uint8_t *to, const uint8_t *first)
{
    if ((uintptr_t)entry & 7) return "entry not 8-byte aligned";
    if (memcmp(entry, first, 5)) return "first 5 bytes are not the expected instructions (patched by another dll?)";
    uint64_t old8, new8; memcpy(&old8, entry, 8);
    if (!entry_patch_bytes(entry, to, &new8)) return "thunk out of jmp range";
    DWORD prot;
    if (!VirtualProtect(entry, 8, PAGE_EXECUTE_READWRITE, &prot)) return "entry not writable";
    LONG64 was = InterlockedCompareExchange64((volatile LONG64 *)entry, (LONG64)new8, (LONG64)old8);
    VirtualProtect(entry, 8, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), entry, 8);
    return (uint64_t)was == old8 ? NULL : "entry changed while patching";
}

#ifndef FF_TEST
static void install(void)
{
    uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
    if (!cfg_enabled) { logf_("[GEM Forcefield %s] Enabled=0, not installed", FF_VERSION); return; }
    if (!cfg_tag[0]) { logf_("[GEM Forcefield %s] NOT installed: Tag= is empty in the ini, nothing can be a shield", FF_VERSION); return; }   /* 0.3.4: every part said ON */
    uint8_t *site = NULL, *absorb = NULL, *fentry = NULL;
    uint32_t mk = 0, lk = 0, lt = 0;
    const char *err1 = find_blast(base, &site, &absorb);
    uint8_t *cfn = NULL, *csite[MAX_CSITES], *crel = NULL; int ckind[MAX_CSITES], ncs = 0;
    const void *gvt = NULL, *bvt = NULL, *svt = NULL;
    const char *err3 = find_coll(base, &cfn, csite, ckind, &ncs);
    if (!err3) err3 = find_hook3(base, &gvt, &bvt, &svt, &crel);
    /* the query filter carries the aim see-through (SeeThrough) and the foot push veto (whenever shield collisions are on) */
    const char *err2 = want_filter(cfg_see, err3) ? find_filter(base, &fentry, &mk, &lk, &lt) : "SeeThrough=0, shield collisions off";
    uint8_t *cre = NULL; uint32_t boff = 0;
    const char *errc = err3 ? "shield collisions off" : !cfg_block ? "Block=0" : find_create(base, &cre);
    const char *errb = err3 ? "shield collisions off" : find_box(base, &boff);
    uint64_t *dslot = NULL; uint8_t *dwrap = NULL, *dtest = NULL;
    const char *err4 = cfg_wearer ? find_dead(base, &dslot, &dwrap, &dtest) : "WearerDead=0";
    if (err1 && err2 && err3 && err4) {
        logf_("[GEM Forcefield %s] NOT installed: blasts: %s | aim: %s | shield collisions: %s | wearer dead: %s", FF_VERSION, err1, err2, err3, err4);
        return;
    }
    /* a new exe that moved the entity layout has probably moved the tag vector too: trust only the known layout
       (1.067-1.069: tags +0x4E8, link record +0x560, link type +0x7C) or a tag offset set on purpose in the ini */
    if (!err2 && (lk != 0x560 || lt != 0x7C) && cfg_tagoff == 0x4E8) {
        logf_("[GEM Forcefield %s] NOT installed: entity layout changed (link record +0x%X, link type +0x%X; 1.069: +0x560 / +0x7C): find the tag vector offset and set EntityTagsOffset in the ini",
              FF_VERSION, lk, lt);
        return;
    }
    if (err2 && cfg_reject[0] && cfg_need[0]) {
        logf_("[GEM Forcefield %s] RejectTag %s off: the entity layout is not verified (query filter: %s)", FF_VERSION, cfg_reject, err2);
        cfg_reject[0] = 0;
    }
    span_t t; text_span(base, &t);
    uint8_t *page = alloc_near(t.p, t.p + t.n);
    if (!page) { logf_("[GEM Forcefield %s] NOT installed: no memory near the exe", FF_VERSION); return; }
    if (!err2) { g_maskOff = mk; g_linkOff = lk; g_ltypeOff = lt; orig_filter = (filter_fn)(void *)(page + PG_TRAMP); }
    if (!errc) orig_create = (create_fn)(void *)(page + PG_CTRAMP);
    build_page(page, err2 ? NULL : fentry, errc ? NULL : cre);
    DWORD old;
    if (!VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old)) {
        logf_("[GEM Forcefield %s] NOT installed: thunk page not executable (error %lu)", FF_VERSION, GetLastError());
        VirtualFree(page, 0, MEM_RELEASE);
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    if (!err1) {
        orig_absorb = (absorb_fn)absorb;
        if (!set_disp(site + 5, page + PG_ABSORB)) err1 = "call site not patchable";
    }
    if (!err1)
        logf_("[GEM Forcefield %s] blasts ON: blastwave absorb call exe+0x%llX -> hook (absorb exe+0x%llX)",
              FF_VERSION, (unsigned long long)(site - base), (unsigned long long)(absorb - base));
    else logf_("[GEM Forcefield %s] blasts OFF: %s", FF_VERSION, err1);
    if (!err2) err2 = patch_entry(fentry, page + PG_FILTER, FIRST_INS);
    if (!err2 && cfg_see)
        logf_("[GEM Forcefield %s] aim see-through ON: query filter exe+0x%llX -> hook (mask +0x%X, link +0x%X, link type +0x%X; bit 0x800 queries skip linked entities tagged %s; the foot push query of a unit under direct control skips every shield)",
              FF_VERSION, (unsigned long long)(fentry - base), mk, lk, lt, cfg_tag);
    else if (!err2)
        logf_("[GEM Forcefield %s] aim see-through OFF (SeeThrough=0); query filter exe+0x%llX -> hook for the foot push query only (a unit under direct control is never pushed by a shield)",
              FF_VERSION, (unsigned long long)(fentry - base));
    else {
        logf_("[GEM Forcefield %s] aim see-through OFF: %s", FF_VERSION, err2);
        if (!err3) logf_("[GEM Forcefield %s] WARNING: query filter not hooked: a unit under direct control is pushed by shields (their volumes have contact on)", FF_VERSION);
    }
    if (!err3) {
        g_grenVt = gvt; g_bodyVt = bvt; g_stuffVt = svt; g_rel = (rel_fn)(void *)crel; real_coll = (coll_fn)(void *)cfn;
        if (!errb) g_boxOff = boff;
        if (!errc) errc = patch_entry(cre, page + PG_CREATE, cre[0] == 0x40 ? CREATE_GS5 : CREATE_ED5);
        int done = 0;
        for (; done < ncs; done++)
            if (!set_disp(csite[done] + 5, page + (ckind[done] == W_SWEEP ? PG_COLLS : PG_COLLP))) break;
        if (done < ncs) { while (done-- > 0) set_disp(csite[done] + 5, cfn); err3 = "a collides() call site is not patchable (all put back)"; }
    }
    if (!err3) {
        char sites[160] = ""; size_t at = 0;
        for (int i = 0; i < ncs && at < sizeof sites - 40; i++)
            at += (size_t)snprintf(sites + at, sizeof sites - at, "%s exe+0x%llX (%s)", i ? "," : "", (unsigned long long)(csite[i] - base), ckind[i] == W_SWEEP ? "grenade sweep" : "contact pair");
        logf_("[GEM Forcefield %s] shield collisions ON: collides() exe+0x%llX; calls%s -> hook; grenade sim vt exe+0x%llX, body sim vt exe+0x%llX, stuff vt exe+0x%llX, relation exe+0x%llX",
              FF_VERSION, (unsigned long long)(cfn - base), sites, (unsigned long long)((const uint8_t *)gvt - base),
              (unsigned long long)((const uint8_t *)bvt - base), (unsigned long long)((const uint8_t *)svt - base), (unsigned long long)(crel - base));
        if (!errc) logf_("[GEM Forcefield %s] spawn records ON: create exe+0x%llX -> hook (pieces and grenades: spawn point, creator's side)",
                         FF_VERSION, (unsigned long long)(cre - base));
        else if (!cfg_block) logf_("[GEM Forcefield %s] spawn records OFF (Block=0: shields meet nothing)", FF_VERSION);
        else logf_("[GEM Forcefield %s] spawn records OFF (%s): pieces and script-spawned grenades have no side (own and allied ones are met too) and are judged by their motion toward the shield's centre", FF_VERSION, errc);
        if (!errb) logf_("[GEM Forcefield %s] shield box: entity +0x%X -> +8", FF_VERSION, boff);
        else logf_("[GEM Forcefield %s] shield box OFF (%s): the shield's origin stands in for its centre, no spawned-inside or swallow test", FF_VERSION, errb);
    }
    else logf_("[GEM Forcefield %s] shield collisions OFF: %s", FF_VERSION, err3);
    if (!err4) {
        uint64_t was = *dslot;
        orig_dead = (cond_fn)(void *)dwrap;
        err4 = (uint8_t *)(uintptr_t)was == dwrap ? patch_slot(dslot, (const void *)hk_dead, was) : "vtable slot 1 changed while installing";
    }
    if (!err4) {
        span_t tx4; text_span(base, &tx4);
        char rej[3 * TLEN + 128];
        if (cfg_reject[0] && cfg_need[0]) snprintf(rej, sizeof rej, "; one tagged %s on a man without tag %s answers dead (needs gem_breedtags' hook; arms at the first %s wearer seen)", cfg_reject, cfg_need, cfg_need);
        else snprintf(rej, sizeof rej, "; RejectTag off");
        if (in_span(&tx4, dwrap))
            logf_("[GEM Forcefield %s] wearer dead ON: {if dead} (eCondition_Dead vtable slot 1 exe+0x%llX, test exe+0x%llX) -> hook: on a linked entity tagged %s it answers for its human holder (WearerDown=%d)%s",
                  FF_VERSION, (unsigned long long)(dwrap - base), (unsigned long long)(dtest - base), cfg_tag, cfg_wearer_down, rej);
        else
            logf_("[GEM Forcefield %s] wearer dead ON: {if dead} (eCondition_Dead vtable slot 1, already hooked by another dll at %p: chained; test exe+0x%llX) -> hook: on a linked entity tagged %s it answers for its human holder (WearerDown=%d)%s",
                  FF_VERSION, (void *)dwrap, (unsigned long long)(dtest - base), cfg_tag, cfg_wearer_down, rej);
    }
    else {
        logf_("[GEM Forcefield %s] wearer dead OFF: %s", FF_VERSION, err4);
        cfg_reject[0] = 0;                   /* the reject rides on the dead hook */
    }
    logf_("[GEM Forcefield %s] Tag=%s OffTag=%s SeeThrough=%d Block=%d Allies=%d PieceCollider=%s GrenadeCollider=%s WearerDead=%d WearerDown=%d RejectTag=%s NeedTag=%s Log=%d Diag=%d EntityTagsOffset=0x%X",
          FF_VERSION, cfg_tag, cfg_offtag, cfg_see, cfg_block, cfg_allies, cfg_piececol, cfg_grencol, cfg_wearer, cfg_wearer_down,
          cfg_reject[0] ? cfg_reject : "(off)", cfg_need, cfg_log, cfg_diag, cfg_tagoff);
    if (cfg_diag && err2) logf_("[GEM Forcefield %s] Diag=1 needs the query filter hook (not installed): no diag lines", FF_VERSION);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_loglock); g_loglock_ok = 1;
        char path[MAX_PATH], ini[MAX_PATH];
        DWORD n = GetModuleFileNameA(inst, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH - 16) return TRUE;
        char *dot = strrchr(path, '.');
        if (dot) *dot = 0;
        char exe[MAX_PATH], *nm;
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        nm = strrchr(exe, '\\'); nm = nm ? nm + 1 : exe;
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path,
                 strstr(nm, "_ed") ? "_editor" : (strstr(nm, "_server") ? "_server" : ""));
        load_ini(ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* ff_test.exe <exe>...: finders on each mapped exe, then both hooks on fake data */
static void fake_str(uint8_t *p, const char *s)
{
    size_t n = strlen(s);
    memset(p, 0, 0x20);
    if (n <= 15) { memcpy(p, s, n); *(uint64_t *)(p + 0x18) = 15; }
    else { char *h = _strdup(s); *(char **)p = h; *(uint64_t *)(p + 0x18) = n; }
    *(uint64_t *)(p + 0x10) = n;
}

static float g_fake_cap = 3.0f;
/* stands in for the engine's absorb: result = {2, min(energy, cap)} */
static void *fake_absorb(uint8_t *ctx)
{
    uint8_t *info = *(uint8_t **)(ctx + 0x18);
    float e; memcpy(&e, info + 0x30, 4);
    if (*(uint32_t *)(info + 0x2C) == 2 && e > g_fake_cap) memcpy(info + 0x30, &g_fake_cap, 4);
    return info + 0x2C;
}

static float run(uint8_t *ent, uint32_t type, float energy)
{
    static uint8_t ctx[0x30], rec[0xC8], info[0x40];
    memset(ctx, 0, sizeof ctx); memset(rec, 0, sizeof rec); memset(info, 0, sizeof info);
    *(uint8_t **)(ctx + 8) = rec; *(uint8_t **)(ctx + 0x18) = info;
    *(uint8_t **)(rec + 0xA0) = ent;
    *(uint32_t *)(info + 0x2C) = type; memcpy(info + 0x30, &energy, 4);
    hk_absorb(ctx);
    float out; memcpy(&out, info + 0x30, 4);
    return out;
}

/* stands in for the engine's filter: accepts unless the entity's byte at +0x10 says reject */
static uint8_t fake_filter(uint8_t *q, uint8_t *e) { (void)q; return e && e[0x10] == 0; }
static uint8_t frun(uint32_t mask, uint8_t *e)
{
    static uint8_t q[0x40];
    memset(q, 0, sizeof q);
    *(uint32_t *)(q + 0x10) = mask;
    return hk_filter(q, e);
}

/* ---- hook 3 offline test: finders vs the RE addresses (1.069), site patches on the mapped exe, then the REAL engine
 * collides() through the thunks with fake entities. The relation function reads a game table, so a stub stands in for it
 * (the real one is only called where it returns before reading). */
static const struct { uint32_t coll, gren, body, stuff, rel, s[3], create, box; const char *nm; } RE069[] = {
    { 0x73A5A0, 0x10F4640, 0x10F45D8, 0x10FD200, 0xA65410, { 0x73A797, 0x73A7B7, 0x7445B8 }, 0x718EE0, 0x5A8, "game" },
    { 0x5AD730, 0xF50990, 0xF50928, 0xF5A438, 0x8E55F0, { 0x5AD927, 0x5AD943, 0x5B7A37 }, 0x58B1D0, 0x5A8, "editor" },
    { 0x54D880, 0xDF2F10, 0xDF2EA8, 0xDFBB80, 0x876620, { 0x54DA77, 0x54DA97, 0x557898 }, 0x52BCD0, 0x5A8, "server" },
};
static int stub_rel(const uint8_t *p, const uint8_t *q)          /* players 0 and 2 allied, everyone else enemies */
{
    int a = *p, b = *q;
    if (a == b) return 2;
    return ((a == 0 && b == 2) || (a == 2 && b == 0)) ? 2 : 1;
}
static uint8_t *fent(size_t i) { static uint8_t pool[64][0x1000] __attribute__((aligned(16))); if (i >= 64) { printf("fent pool overflow\n"); exit(1); } memset(pool[i], 0, 0x1000); *(uint32_t *)(pool[i] + OFF_ID) = 1000 + (uint32_t)i; return pool[i]; }
static void fprof(uint8_t *p, int id, const int *with, int nw, const char *name)
{
    memset(p, 0, 0x88);
    if (name) fake_str(p + 0x40, name);
    p[0x78] = (uint8_t)id;
    for (int i = 0; i < nw; i++) p[0x74 + (with[i] >> 3)] |= (uint8_t)(1 << (with[i] & 7));
}
static void fpos(uint8_t *e, float x, float y, float z) { memcpy(e + 0x74, &x, 4); memcpy(e + 0x78, &y, 4); memcpy(e + 0x7C, &z, 4); }
static void fvel(uint8_t *sim, float x, float y, float z) { memcpy(sim + 0x50, &x, 4); memcpy(sim + 0x54, &y, 4); memcpy(sim + 0x58, &z, 4); }
static void fbox(uint8_t *node, float x0, float y0, float z0, float x1, float y1, float z1)
{
    float b[6] = { x0, y0, z0, x1, y1, z1 };
    memset(node, 0, 0x40); memcpy(node + 8, b, 24);
}
/* a sweep hit record: point +8, normal +0x28, step direction +0x34 */
static uint8_t *fhit(uint8_t *h, float px, float py, float pz, float nx, float ny, float nz, float dx, float dy, float dz)
{
    float pt[3] = { px, py, pz }, n[3] = { nx, ny, nz }, d[3] = { dx, dy, dz };
    memset(h, 0, 0x48); *(uint32_t *)h = 4; memcpy(h + 8, pt, 12); memcpy(h + 0x28, n, 12); memcpy(h + 0x34, d, 12);
    return h;
}
/* calls the sweep thunk the way the engine's call site does: rbx = the hit record */
static uint8_t call_sweep(const void *thunk, uint8_t *a, uint8_t *b, const uint8_t *rec)
{
    register uint8_t *ra __asm__("rcx") = a;
    register uint8_t *rb __asm__("rdx") = b;
    uint64_t r;
    __asm__ volatile("mov %%rsp, %%r12\n\t"
                     "and $-16, %%rsp\n\t"
                     "sub $32, %%rsp\n\t"
                     "mov %[rec], %%rbx\n\t"
                     "call *%[t]\n\t"
                     "mov %%r12, %%rsp"
                     : "=a"(r), "+r"(ra), "+r"(rb)
                     : [t] "r"(thunk), [rec] "r"(rec)
                     : "rbx", "r8", "r9", "r10", "r11", "r12", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "memory", "cc");
    return (uint8_t)r;
}
static uint8_t *g_fake_ret;
static uint8_t *fake_create(uint8_t *d) { (void)d; return g_fake_ret; }

static int test_coll(uint8_t *base, const char *nm)
{
    uint8_t *fn = NULL, *sites[MAX_CSITES], *rel = NULL, *cre = NULL; int kinds[MAX_CSITES], ns = 0;
    const void *gv = NULL, *bv = NULL, *sv = NULL; uint32_t boff = 0;
    const char *err = find_coll(base, &fn, sites, kinds, &ns);
    if (!err) err = find_hook3(base, &gv, &bv, &sv, &rel);
    if (err) { printf("%s: shield collisions FAIL %s\n", nm, err); return 1; }
    const char *errc = find_create(base, &cre), *errb = find_box(base, &boff);
    if (errc) { printf("%s: create FAIL %s\n", nm, errc); return 1; }
    if (errb) { printf("%s: box FAIL %s\n", nm, errb); return 1; }
    uint32_t rc = (uint32_t)(fn - base), rg = (uint32_t)((const uint8_t *)gv - base), rb = (uint32_t)((const uint8_t *)bv - base),
             rs = (uint32_t)((const uint8_t *)sv - base), rr = (uint32_t)(rel - base), rcr = (uint32_t)(cre - base);
    int known = -1, agree = 0;
    for (int k = 0; k < 3; k++) if (RE069[k].coll == rc) known = k;
    if (known >= 0) {
        agree = RE069[known].gren == rg && RE069[known].body == rb && RE069[known].stuff == rs && RE069[known].rel == rr && ns == 3 &&
                RE069[known].create == rcr && RE069[known].box == boff;
        for (int i = 0; i < ns && agree; i++) agree = (uint32_t)(sites[i] - base) == RE069[known].s[i] && kinds[i] == (i == 2 ? W_SWEEP : W_PAIR);
    }
    printf("%s: collides() exe+0x%X, sites exe+0x%X (%s) exe+0x%X (%s) exe+0x%X (%s); vtables grenade exe+0x%X body exe+0x%X stuff exe+0x%X; relation exe+0x%X; create exe+0x%X; box +0x%X -> %s\n",
           nm, rc, (uint32_t)(sites[0] - base), kinds[0] ? "sweep" : "pair", (uint32_t)(sites[1] - base), kinds[1] ? "sweep" : "pair",
           (uint32_t)(sites[2] - base), kinds[2] ? "sweep" : "pair", rg, rb, rs, rr, rcr, boff,
           known < 0 ? "not a known 1.069 exe (no reference)" : agree ? "MATCHES the static read" : "DIFFERS from the static read");
    if (known >= 0 && !agree) return 1;
    /* patch the mapped exe's call sites and the create entry like install() and check each now reaches its thunk */
    span_t tx; text_span(base, &tx);
    uint8_t *pg = alloc_near(tx.p, tx.p + tx.n);
    if (!pg) { printf("%s: no page near the mapped exe\n", nm); return 1; }
    uint8_t first5[5]; memcpy(first5, cre, 5);
    build_page(pg, NULL, cre);
    DWORD o;
    if (!VirtualProtect(pg, 0x1000, PAGE_EXECUTE_READ, &o)) { printf("%s: thunk page not executable\n", nm); return 1; }
    FlushInstructionCache(GetCurrentProcess(), pg, 0x1000);
    int okp = 1;
    for (int i = 0; i < ns; i++) {
        uint8_t *to = pg + (kinds[i] == W_SWEEP ? PG_COLLS : PG_COLLP);
        if (!set_disp(sites[i] + 5, to) || rel32(sites[i], 5) != to || sites[i][0] != 0xE8) okp = 0;
    }
    const uint8_t *exp5 = first5[0] == 0x40 ? CREATE_GS5 : CREATE_ED5;
    const char *perr = patch_entry(cre, pg + PG_CREATE, exp5);
    int okcre = !perr && cre[0] == 0xE9 && rel32(cre, 5) == pg + PG_CREATE && !memcmp(pg + PG_CTRAMP, exp5, 5) &&
                pg[PG_CTRAMP + 5] == 0xFF && pg[PG_CTRAMP + 6] == 0x25 && *(uint8_t *const *)(pg + PG_CTRAMP + 11) == cre + 5 &&
                *(void *const *)(pg + PG_CREATE + 6) == (void *)hk_create;
    if (perr) printf("%s: create entry patch FAIL %s\n", nm, perr);
    int okt = *(void *const *)(pg + PG_COLLP + 6) == (void *)hk_coll_pair && pg[PG_COLLS] == 0x49 && pg[PG_COLLS + 1] == 0x89 &&
              pg[PG_COLLS + 2] == 0xD8 && *(void *const *)(pg + PG_COLLS + 3 + 6) == (void *)hk_coll_sweep;
    /* the real relation where it does not read its table */
    rel_fn realrel = (rel_fn)(void *)rel;
    uint8_t p0 = 0, p3 = 3, p13 = 0x13, pff = 0xFF;
    int okr = realrel(&p3, &p3) == 2 && realrel(&p13, &p0) == 0 && realrel(&p0, &pff) == 0 && realrel(&pff, &pff) == 2;
    /* fake world: profiles human 5, grenade 7, piece 9, vehicle 3 (CollideWith both ways) */
    static uint8_t P_hum[0x88] __attribute__((aligned(16))), P_gren[0x88] __attribute__((aligned(16))), P_piece[0x88] __attribute__((aligned(16))),
                   P_veh[0x88] __attribute__((aligned(16))), P_none[0x88] __attribute__((aligned(16)));
    const int hw[] = { 3, 5, 7, 9 }, ow[] = { 3, 5 };
    fprof(P_hum, 5, hw, 4, "human"); fprof(P_gren, 7, ow, 2, "grenade"); fprof(P_piece, 9, ow, 2, "particle.fire");
    fprof(P_veh, 3, hw, 4, "tank.heavy"); fprof(P_none, 11, NULL, 0, "nothing");
    static uint8_t L0[0x100] __attribute__((aligned(16))), L5[0x100] __attribute__((aligned(16))), L1[0x100] __attribute__((aligned(16))),
                   Lsolo[0x100] __attribute__((aligned(16))), tg[0x60 * 3], NB[0x40], NBk[0x40], NBbad[0x40];
    memset(tg, 0, sizeof tg); fake_str(tg + 0x40, "forcefield"); fake_str(tg + 0x60 + 0x40, "depleted"); fake_str(tg + 0xC0 + 0x40, "gunner");
    fbox(NB, -29, -29, -5, 29, 29, 53);                    /* Terminator bubble: r29 around z 24, origin at the feet */
    fbox(NBk, -164, -164, -10, 164, 164, 284);             /* Knight dome box */
    fbox(NBbad, 500, 500, 500, 510, 510, 510);             /* a box the origin is not in: ignored */
    size_t k = 0;
    uint8_t *KN = fent(k++), *HU = fent(k++);
    KN[0x30] = 2; KN[0xDA8] = 0; *(uint8_t **)(KN + 0x588) = P_veh; *(uint8_t **)(KN + 0x560) = L0;
    HU[0x30] = 2; HU[0xDA8] = 0; *(uint8_t **)(HU + 0x588) = P_hum; *(uint8_t **)(HU + 0x560) = L0;
    memset(L0, 0, sizeof L0); memset(L5, 0, sizeof L5); memset(L1, 0, sizeof L1); memset(Lsolo, 0, sizeof Lsolo);
    *(int32_t *)(L5 + 0x7C) = 5; *(uint8_t **)(L5 + 8) = KN;
    *(int32_t *)(L1 + 0x7C) = 1; *(uint8_t **)(L1 + 8) = HU;
    *(int32_t *)(Lsolo + 0x7C) = 5;                                                     /* placed, holder gone */
    #define SHIELD(E, LK, T0, T1) (E[0x30] = 2, *(uint8_t **)(E + 0x588) = P_hum, *(uint8_t **)(E + 0x560) = (LK), \
                                   *(uint8_t **)(E + 0x4E8) = (T0), *(uint8_t **)(E + 0x4F0) = (T1), *(uint8_t **)(E + 0x5A8) = NB)
    uint8_t *S = fent(k++), *Sd = fent(k++), *Si = fent(k++), *Ss = fent(k++), *Gun = fent(k++), *Sk = fent(k++), *Sx = fent(k++);
    SHIELD(S, L5, tg, tg + 0x60); SHIELD(Sd, L5, tg, tg + 0xC0); SHIELD(Si, L1, tg, tg + 0x60); SHIELD(Ss, Lsolo, tg, tg + 0x60);
    SHIELD(Gun, L5, tg + 0xC0, tg + 0x120);                                             /* a placed gunner: not a shield */
    SHIELD(Sk, L5, tg, tg + 0x60); *(uint8_t **)(Sk + 0x5A8) = NBk;                     /* Knight shell */
    SHIELD(Sx, L5, tg, tg + 0x60); *(uint8_t **)(Sx + 0x5A8) = NBbad;                   /* shield whose box is implausible */
    Ss[0xDA8] = 1; S[0xDA8] = 1; Sd[0xDA8] = 1; Si[0xDA8] = 1; Sk[0xDA8] = 1; Sx[0xDA8] = 1;   /* own side only via the carrier */
    #undef SHIELD
    static uint8_t sims[48][0x100], xs[48][0x100], blks[48][0x40], hits[40][0x48];
    int ns_ = 0, nx = 0, nh = 0;
    /* grenade: thrower player pl (-1 = no stuff extender), at (x,y,z) with velocity v, flags */
    #define GREN(E, PL, X, Y, Z, VX, VY, VZ, FL) do { uint8_t *sm = sims[ns_++]; memset(sm, 0, 0x100); *(const void **)sm = gv; fvel(sm, VX, VY, VZ); \
        uint8_t *bk = blks[nx]; memset(bk, 0, 0x40); *(uint8_t **)(E + 0x578) = bk; \
        if ((PL) >= 0) { uint8_t *x = xs[nx]; memset(x, 0, 0x100); *(const void **)x = sv; *(void **)(x + 0x88) = x; x[0xB8] = (uint8_t)(PL); *(uint8_t **)(bk + 0x20) = x; } \
        nx++; *(uint8_t **)(E + 0x558) = sm; *(uint8_t **)(E + 0x588) = P_gren; *(uint8_t **)(E + 0x560) = L0; *(uint32_t *)(E + 0x1C0) = (FL); fpos(E, X, Y, Z); } while (0)
    #define PIECE(E, VT, X, Y, Z, VX, VY, VZ) do { uint8_t *sm = sims[ns_++]; memset(sm, 0, 0x100); *(const void **)sm = (VT); fvel(sm, VX, VY, VZ); \
        *(uint8_t **)(E + 0x558) = sm; *(uint8_t **)(E + 0x588) = P_piece; *(uint8_t **)(E + 0x560) = L0; *(uint32_t *)(E + 0x1C0) = SIMULATING; \
        *(uint8_t **)(E + 0x578) = blks[nx]; memset(blks[nx++], 0, 0x40); fpos(E, X, Y, Z); } while (0)
    #define HIT(PX, PY, PZ, NX, NY, NZ, DX, DY, DZ) fhit(hits[nh++], PX, PY, PZ, NX, NY, NZ, DX, DY, DZ)
    uint8_t *Ge = fent(k++), *Go = fent(k++), *Ga = fent(k++), *Gl = fent(k++), *Gn = fent(k++), *Gr = fent(k++), *Gd = fent(k++), *Gx = fent(k++),
            *Gs = fent(k++), *Gt = fent(k++), *Gf = fent(k++), *Gm = fent(k++), *Gi = fent(k++), *Gq = fent(k++), *Gki = fent(k++),
            *Gm2 = fent(k++), *Gs2 = fent(k++), *Gz = fent(k++), *Gkz = fent(k++), *Gkr = fent(k++), *Gw = fent(k++), *Gw0 = fent(k++);
    GREN(Ge, 1, 30, 0, 10, -1, 0, -0.1f, SIMULATING);     /* enemy, coming in */
    GREN(Go, 0, 30, 0, 10, -1, 0, -0.1f, SIMULATING);     /* own side */
    GREN(Ga, 2, 30, 0, 10, -1, 0, -0.1f, SIMULATING);     /* allied player */
    GREN(Gl, 1, 30, 0, 10, 1, 0.2f, 0, SIMULATING);       /* enemy, going out */
    GREN(Gn, -1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* no stuff extender: thrower unknown */
    GREN(Gr, 1, 30, 0, 10, -1, 0, 0, 0);                  /* not simulating */
    GREN(Gd, 1, 30, 0, 10, -1, 0, 0, SIMULATING); *(uint32_t *)(Gd + 0x38) = 0x20;   /* dying: the engine says no */
    GREN(Gx, 0xFF, 30, 0, 10, -1, 0, 0, SIMULATING);      /* extender with no source player */
    GREN(Gs, -1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* script-spawned (no extender), spawn record says player 2 (ally) */
    GREN(Gt, -1, -10, 0, 30, -1, 0, 0, SIMULATING);       /* past the centre plane, moving on: the contact pass sees it go out */
    GREN(Gf, 1, 30, 0, 10, -1, 0, 0, SIMULATING);         /* enemy, never met a shield (thrown from inside) */
    GREN(Gm, 1, 30, 0, 10, -1, 0, 0, SIMULATING);         /* enemy, met the bubble, then overtaken deep */
    GREN(Gi, 1, 30, 0, 10, -1, 0, 0, SIMULATING);         /* enemy, drawn while standing 25 from the bubble's axis (inside it) */
    GREN(Gq, 1, 30, 0, 10, -1, 0, 0, SIMULATING);         /* enemy, drawn 60 out, overtaken deep by a running wearer */
    GREN(Gki, 1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* enemy inside the Knight dome (came in through a down arc) */
    GREN(Gm2, 1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* met the Knight, later deep in the bubble: the depth test (met is per shield) */
    GREN(Gs2, 1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* first contact a swallow, then overtaken deep: swallowed again */
    GREN(Gz, 1, 30, 0, 10, -1, 0, 0, SIMULATING);         /* drawn over the bubble's footprint but 250 above its top */
    GREN(Gkz, 1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* drawn over the dome's footprint, 50 under its box */
    GREN(Gkr, 1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* drawn on a roof beside the dome (in its box, outside the dome) */
    GREN(Gw, 1, 30, 0, 10, -1, 0, 0, SIMULATING);         /* met the Knight, then a grazing step out of a panel */
    GREN(Gw0, 1, 30, 0, 10, -1, 0, 0, SIMULATING);        /* the same grazing step, never met */
    *(uint32_t *)(Gf + OFF_ID) = 0x8101; *(uint32_t *)(Gm + OFF_ID) = 0x8102; *(uint32_t *)(Ge + OFF_ID) = 0x8103;
    uint8_t *Pi = fent(k++), *Po = fent(k++), *Pst = fent(k++), *Pf = fent(k++), *Pu = fent(k++), *Pb = fent(k++), *Pv = fent(k++),
            *Pd = fent(k++), *Pin = fent(k++), *Pbk = fent(k++), *Pown = fent(k++), *Pal = fent(k++), *Pk = fent(k++), *Pz = fent(k++),
            *Pw = fent(k++), *Pq = fent(k++);
    PIECE(Pi, bv, 25, 5, 20, -0.5f, -0.1f, 0);            /* no record, coming in */
    PIECE(Po, bv, 10, 0, 30, 0.5f, 0, -0.05f);            /* no record, going out */
    PIECE(Pst, bv, 10, 0, 20, 0, 0, 0);                   /* not moving yet */
    PIECE(Pf, bv, 1, 0, 60, 0, 0, -0.5f);                 /* no record, dropping onto the top */
    PIECE(Pu, bv, 1, 0, 30, 0, 0, 0.5f);                  /* no record, going straight up from inside */
    PIECE(Pb, sv, 25, 5, 20, 0.5f, 0, 0);                 /* unknown simulator class: velocity unread = MET */
    PIECE(Pv, gv, 25, 5, 30, -0.5f, 0, 0);                /* grenade-class sim, piece profile, thrown by the carrier's side, coming in */
    { uint8_t *x = xs[nx - 1]; memset(x, 0, 0x100); *(const void **)x = sv; *(void **)(x + 0x88) = x; x[0xB8] = 0; *(uint8_t **)(blks[nx - 1] + 0x20) = x; }
    PIECE(Pw, gv, 25, 5, 30, -0.5f, 0, 0);                /* grenade-class sim, piece profile, thrower unknown, coming in */
    PIECE(Pq, gv, 25, 5, 30, 0.5f, 0, 0);                 /* grenade-class sim, piece profile, thrower unknown, going out */
    PIECE(Pd, bv, -10, 0, 24, -0.8f, 0, 0);               /* record: spawned 200 out, already past the centre: still MET */
    PIECE(Pin, bv, 20, 0, 24, 0.8f, 0, 0);                /* record: spawned inside the bubble */
    PIECE(Pbk, bv, 27, 0, 24, 0.5f, 0, 0);                /* record: spawned outside, turned back (bounced) */
    PIECE(Pown, bv, 20, 0, 24, -0.8f, 0, 0);              /* record: player 0 (the carrier's), from outside */
    PIECE(Pal, bv, 20, 0, 24, -0.8f, 0, 0);               /* record: player 2 (allied), from outside */
    PIECE(Pk, bv, 40, 0, 120, -0.8f, 0, 0);               /* record: enemy inside the Knight shell (spawned at 60), firing inward */
    PIECE(Pz, bv, -10, 0, 24, 0.8f, 0, 0);                /* record with a zero spawn point (unplaced): motion test, coming in */
    #undef GREN
    #undef PIECE
    uint8_t *U = fent(k++), *V = fent(k++);
    U[0x30] = 2; *(uint8_t **)(U + 0x588) = P_hum; *(uint8_t **)(U + 0x560) = L0; *(uint8_t **)(U + 0x578) = blks[nx++];
    V[0x30] = 2; *(uint8_t **)(V + 0x588) = P_veh; *(uint8_t **)(V + 0x560) = L0; *(uint32_t *)(V + 0x1C0) = SIMULATING; *(uint8_t **)(V + 0x578) = blks[nx++];
    /* through the thunks */
    coll_fn pair = (coll_fn)(void *)(pg + PG_COLLP);
    const void *sw = pg + PG_COLLS;
    coll_fn sr = real_coll; rel_fn srel = g_rel; const void *s1 = g_grenVt, *s2 = g_bodyVt, *s3 = g_stuffVt; int slog = cfg_log; uint32_t sbox = g_boxOff;
    real_coll = (coll_fn)(void *)fn; g_rel = stub_rel; g_grenVt = gv; g_bodyVt = bv; g_stuffVt = sv; cfg_log = 0; g_boxOff = boff;
    memset(g_prec, 0, sizeof g_prec); memset((void *)g_met, 0, sizeof g_met);
    #define REC(E, PL, X, Y, Z) do { float sp_[3]; memcpy(sp_, (E) + OFF_POS, 12); fpos(E, X, Y, Z); rec_put(E, PL); memcpy((E) + OFF_POS, sp_, 12); } while (0)
    REC(Gs, 2, 300, 0, 10); REC(Pd, 1, 200, 0, 24); REC(Pin, 1, 5, 0, 24); REC(Pbk, 1, 300, 0, 24); REC(Pown, 0, 300, 0, 24);
    REC(Pal, 2, 300, 0, 24); REC(Pk, 1, 60, 0, 120); REC(Pz, 1, 0, 0, 0);
    REC(Gi, 1, 25, 0, 0); REC(Gq, 1, 60, 0, 0); REC(Gki, 1, 100, 0, 0);
    REC(Gz, 1, 10, 0, 300); REC(Gkz, 1, 100, 0, -60); REC(Gkr, 1, 150, 0, 200);                  /* hand grenades: the thrower's feet at the draw */
    #undef REC
    /* sweep hit records: entering the bubble from outside; a step that starts inside (normal = its direction); a Knight
       panel's inner face from inside; its outer face from outside */
    uint8_t *Hin = HIT(29, 0, 24, 1, 0, 0, -1, 0, 0), *Hout = HIT(28.99f, 0, 24, 1, 0, 0, 1, 0, 0),
            *Hk_in = HIT(150, 0, 120, -1, 0, 0, 1, 0, 0), *Hk_out = HIT(164, 0, 120, 1, 0, 0, -1, 0, 0),
            *Hgraze = HIT(20, 20.5f, 44, 0.69f, 0.71f, 0.69f, -0.2f, -0.1f, -0.97f),   /* steep lob onto the far top: entering */
            /* 0.3.1 swallow: step starts inside (normal = direction) */
            *Hsw = HIT(27, 0, 24, -1, 0, 0, -1, 0, 0),           /* bubble, 2 deep, moving in: swallowed -> pushed out to x 29.25 */
            *Hsw_own = HIT(27, 0, 24, -1, 0, 0, -1, 0, 0),       /* the same for an own grenade: passes, point kept */
            *Hsw_lo = HIT(20, 0, 6, -0.8f, 0, 0.6f, -0.8f, 0, 0.6f),  /* bubble's lower half, rising in: pushed out level, never down */
            *Hdeep = HIT(10, 0, 24, -1, 0, 0, -1, 0, 0),         /* bubble, 19 deep, moving in, never met it: thrown from inside */
            *Hm_in = HIT(29, 0, 24, 1, 0, 0, -1, 0, 0),          /* Gm meets the bubble... */
            *Hm_deep = HIT(10, 0, 24, -1, 0, 0, -1, 0, 0),       /* ...and is overtaken 19 deep (a running wearer): swallowed */
            *Hk_sw = HIT(158, 0, 50, -1, 0, 0, -1, 0, 0),        /* Knight lower panel, moving in: out along the dome normal */
            *Hk_up = HIT(80, 0, 240, -0.6f, 0, -0.8f, -0.6f, 0, -0.8f),   /* Knight upper panel, moving in */
            *Hk_dn = HIT(158, 0, 20, -0.5f, 0, -0.866f, -0.5f, 0, -0.866f),   /* lower panel, falling in at 60 deg (the box-centre model: leaving) */
            *Hk_rise = HIT(158, 0, 3, -0.8f, 0, 0.6f, -0.8f, 0, 0.6f),   /* lower panel at the ground, rising in: not lowered */
            *Hk_o2 = HIT(156, 0, 90, -1, 0, 0, -1, 0, 0),        /* panel point just outside the dome model: SHELL_CLEAR out */
            *Hk_lv = HIT(158, 0, 50, 1, 0, 0, 1, 0, 0),          /* Knight panel, moving out */
            *Hin2 = HIT(29, 0, 24, 1, 0, 0, -1, 0, 0),           /* plain entry: point kept */
            *Hi_band = HIT(27, 0, 30, -0.8f, 0, -0.6f, -0.8f, 0, -0.6f),   /* first step of a throw from inside the band */
            *Hq_deep = HIT(10, 0, 24, -1, 0, 0, -1, 0, 0),       /* deep, thrower outside, never met: swallowed */
            *Hki = HIT(158, 0, 50, -1, 0, 0, -1, 0, 0),          /* Knight panel, moving in, thrower inside the dome */
            *Hm2_k = HIT(164, 0, 120, 1, 0, 0, -1, 0, 0), *Hm2_deep = HIT(10, 0, 24, -1, 0, 0, -1, 0, 0),
            *Hs2_sw = HIT(27, 0, 24, -1, 0, 0, -1, 0, 0), *Hs2_deep = HIT(10, 0, 24, -1, 0, 0, -1, 0, 0),
            *Hz_band = HIT(27, 0, 30, -0.8f, 0, -0.6f, -0.8f, 0, -0.6f),
            *Hkz = HIT(158, 0, 50, -1, 0, 0, -1, 0, 0), *Hkr = HIT(80, 0, 240, -0.6f, 0, -0.8f, -0.6f, 0, -0.8f),
            *Hw_k = HIT(164, 0, 120, 1, 0, 0, -1, 0, 0),
            *Hw_graze = HIT(158, 0, 50, 0.2f, 0.98f, 0, 0.2f, 0.98f, 0), *Hw0_graze = HIT(158, 0, 50, 0.2f, 0.98f, 0, 0.2f, 0.98f, 0);
    int m1 = call_sweep(sw, Gm, S, Hm_in), m2 = call_sweep(sw, Gm, S, Hm_deep);    /* in this order: met, then overtaken */
    int ma1 = call_sweep(sw, Gm2, Sk, Hm2_k), ma2 = call_sweep(sw, Gm2, S, Hm2_deep);  /* met the Knight only: deep in the bubble passes */
    int mb1 = call_sweep(sw, Gs2, S, Hs2_sw), mb2 = call_sweep(sw, Gs2, S, Hs2_deep);  /* a swallow marks it met too */
    int mw1 = call_sweep(sw, Gw, Sk, Hw_k), mw2 = call_sweep(sw, Gw, Sk, Hw_graze), mw3 = call_sweep(sw, Gw0, Sk, Hw0_graze);
    struct { const char *what; int got, want; } c[] = {
        { "enemy grenade in, pair", pair(Ge, S), 1 },          { "same, shield first", pair(S, Ge), 1 },
        { "enemy grenade in, sweep", call_sweep(sw, Ge, S, Hin), 1 },  { "own grenade", pair(Go, S), 0 },
        { "own grenade, sweep", call_sweep(sw, Go, S, Hin), 0 },       { "allied grenade", call_sweep(sw, Ga, S, Hin), 0 },
        { "enemy grenade going out", pair(Gl, S), 0 },         { "thrower unknown, in", call_sweep(sw, Gn, S, Hin), 1 },
        { "no source player, in", call_sweep(sw, Gx, S, Hin), 1 },     { "resting grenade, pair", pair(Gr, S), 0 },
        { "resting grenade, sweep", call_sweep(sw, Gr, S, Hin), 1 },   { "dying grenade (engine)", pair(S, Gd), 0 },
        { "sweep step starting inside", call_sweep(sw, Ge, S, Hout), 0 }, { "steep lob on the far top, sweep", call_sweep(sw, Ge, S, Hgraze), 1 },
        { "Knight panel inner face from inside", call_sweep(sw, Ge, Sk, Hk_in), 0 }, { "Knight panel outer face", call_sweep(sw, Ge, Sk, Hk_out), 1 },
        { "script grenade, allied by its spawn record", pair(Gs, S), 0 }, { "grenade past the centre, moving on", pair(Gt, S), 0 },
        { "piece in (no record)", pair(Pi, S), 1 },            { "piece in, shield first", pair(S, Pi), 1 },
        { "piece out (no record)", pair(Po, S), 0 },           { "piece not moving yet", pair(Pst, S), 0 },
        { "piece dropping on top (no record)", pair(Pf, S), 1 }, { "piece going up from inside (no record)", pair(Pu, S), 0 },
        { "piece, unknown sim", pair(Pb, S), 1 },              { "grenade-sim piece, thrower unknown, going out", pair(Pq, S), 0 },
        { "piece on the sweep (not a grenade)", call_sweep(sw, Pi, S, Hin), 0 },
        { "piece from outside, past the centre", pair(Pd, S), 1 }, { "piece spawned inside", pair(Pin, S), 0 },
        { "piece turned back", pair(Pbk, S), 0 },              { "own piece from outside", pair(Pown, S), 0 },
        { "allied piece from outside", pair(Pal, S), 0 },      { "enemy inside the Knight shell", pair(Pk, Sk), 0 },
        { "piece with a zero spawn point: motion, in", pair(Pz, S), 1 }, { "piece out, implausible box: origin", pair(Po, Sx), 0 },
        { "grenade-sim piece, own thrower, in: a grenade", pair(Pv, S), 0 }, { "grenade-sim piece, thrower unknown, sweep", call_sweep(sw, Pw, S, Hin), 1 },
        { "swallowed by a moving bubble", call_sweep(sw, Ge, S, Hsw), 1 }, { "own grenade inside, moving in", call_sweep(sw, Go, S, Hsw_own), 0 },
        { "deep inside, moving in, never met (thrown from inside)", call_sweep(sw, Gf, S, Hdeep), 0 },
        { "met the bubble, then overtaken deep: swallowed", m1 && m2, 1 },
        { "swallowed low on a bubble, rising", call_sweep(sw, Ge, S, Hsw_lo), 1 },
        { "swallowed by a Knight lower panel", call_sweep(sw, Ge, Sk, Hk_sw), 1 }, { "swallowed by a Knight upper panel", call_sweep(sw, Ge, Sk, Hk_up), 1 },
        { "Knight lower panel, falling in steeply", call_sweep(sw, Ge, Sk, Hk_dn), 1 }, { "Knight panel at the ground, rising in", call_sweep(sw, Ge, Sk, Hk_rise), 1 },
        { "Knight panel just outside the dome model", call_sweep(sw, Ge, Sk, Hk_o2), 1 },
        { "thrown from the bubble's band, thrower inside it", call_sweep(sw, Gi, S, Hi_band), 0 },
        { "deep, thrower outside (record), never met: swallowed", call_sweep(sw, Gq, S, Hq_deep), 1 },
        { "Knight panel, moving in, thrower inside the dome", call_sweep(sw, Gki, Sk, Hki), 0 },
        { "met the Knight, then deep in the bubble: thrown from inside", ma1 == 1 && ma2 == 0, 1 },
        { "first contact a swallow, then deep: swallowed", mb1 == 1 && mb2 == 1, 1 },
        { "thrower over the bubble's footprint but far above it: swallowed", call_sweep(sw, Gz, S, Hz_band), 1 },
        { "thrower over the dome's footprint but under its box: swallowed", call_sweep(sw, Gkz, Sk, Hkz), 1 },
        { "thrower on a roof beside the dome: swallowed", call_sweep(sw, Gkr, Sk, Hkr), 1 },
        { "met the Knight, grazing step out of a panel: swallowed", mw1 == 1 && mw2 == 1, 1 },
        { "never met, the same grazing step: passes", mw3, 0 },
        { "inside a Knight panel, moving out", call_sweep(sw, Ge, Sk, Hk_lv), 0 }, { "plain entry", call_sweep(sw, Ge, S, Hin2), 1 },
        { "piece spawned inside, implausible box: no inside test", pair(Pin, Sx), 1 },
        { "unit vs shield", pair(U, S), 0 },                   { "shield vs unit", pair(S, U), 0 },
        { "vehicle vs shield", pair(V, S), 0 },                { "shield vs vehicle", pair(S, V), 0 },
        { "carrier vs its shield", pair(KN, S), 0 },           { "enemy grenade vs down shield", call_sweep(sw, Ge, Sd, Hin), 0 },
        { "shield vs shield", pair(S, Si), 0 },                { "enemy grenade vs worn item shield", call_sweep(sw, Ge, Si, Hin), 1 },
        { "own grenade vs worn item shield", call_sweep(sw, Go, Si, Hin), 0 },
        { "grenade of player 1 vs player-1 shield with no carrier", call_sweep(sw, Ge, Ss, Hin), 0 },
        { "piece vs placed gunner (no shield)", pair(Pi, Gun), 1 }, { "unit vs vehicle (no shield)", pair(U, V), 1 },
        { "grenade vs unit (no shield)", call_sweep(sw, Ge, U, Hin), 1 },
    };
    #undef HIT
    float pt[3];
    #define PT(H, X, Y, Z) (memcpy(pt, (H) + 8, 12), fabsf(pt[0] - (X)) < 0.05f && fabsf(pt[1] - (Y)) < 0.05f && fabsf(pt[2] - (Z)) < 0.05f)
    int okpt = PT(Hsw, 29.25f, 0, 24) && PT(Hsw_own, 27, 0, 24) && PT(Hsw_lo, 22.99f, 0, 6) && PT(Hdeep, 10, 0, 24) && PT(Hk_sw, 172.43f, 0, 51.71f) &&
               PT(Hk_up, 91.92f, 0, 251.60f) && PT(Hk_dn, 175.11f, 0, 21.01f) && PT(Hk_rise, 175.83f, 0, 3.46f) && PT(Hk_o2, 167.77f, 0, 92.35f) &&
               PT(Hk_lv, 158, 0, 50) && PT(Hin2, 29, 0, 24) && PT(Hi_band, 27, 0, 30) && PT(Hki, 158, 0, 50);
    if (!okpt) {
        uint8_t *hs[] = { Hsw, Hsw_lo, Hk_sw, Hk_up, Hk_dn, Hk_rise, Hk_o2 };
        for (int i = 0; i < 7; i++) { memcpy(pt, hs[i] + 8, 12); printf("   swallow point %d -> %.2f %.2f %.2f\n", i, pt[0], pt[1], pt[2]); }
    }
    #undef PT
    int nc = (int)(sizeof c / sizeof c[0]), okc = okpt;
    for (int i = 0; i < nc; i++) if (c[i].got != c[i].want) { okc = 0; printf("   case FAIL: %s -> %d (want %d)\n", c[i].what, c[i].got, c[i].want); }
    *(uint8_t **)(Gn + 0x588) = P_none;
    int e1 = pair(Gn, S);                                  /* engine: CollideWith lacks the id */
    *(uint8_t **)(Gn + 0x588) = P_gren;
    cfg_block = 0; int e2 = pair(Ge, S), e3 = call_sweep(sw, Ge, S, Hin), e4 = pair(U, V); cfg_block = 1;
    cfg_enabled = 0; int e5 = pair(U, S); cfg_enabled = 1;
    cfg_allies = 0; int e6 = pair(Pal, S), e7 = call_sweep(sw, Ga, S, Hin), e8 = pair(Pown, S); cfg_allies = 1;
    static uint8_t hnb[0x48]; fhit(hnb, 27, 0, 24, -1, 0, 0, -1, 0, 0);
    g_boxOff = 0; int e9 = pair(Pin, S), e10 = pair(Pd, S), e11 = call_sweep(sw, Ge, S, hnb); g_boxOff = boff;   /* no box: no spawned-inside / swallow test, chord still */
    int oke = e1 == 0 && e2 == 0 && e3 == 0 && e4 == 1 && e5 == 1 && e6 == 1 && e7 == 1 && e8 == 0 && e9 == 1 && e10 == 1 && e11 == 0;
    /* spawn records through hk_create, with a fake engine create */
    create_fn scr = orig_create; orig_create = fake_create;
    static uint8_t desc[0x40];
    uint8_t *Wpn = fent(k++), *Pp = fent(k++), *Ec = fent(k++);
    *(uint8_t **)(Wpn + 0x560) = L1; Wpn[OFF_KIND] = 1;                                   /* a weapon held by HU (player 0) */
    *(uint8_t **)(Pp + 0x560) = L0; *(uint8_t **)(Pp + 0x588) = P_piece; Pp[OFF_KIND] = 1;   /* a piece that spawns pieces */
    memset(g_prec, 0, sizeof g_prec); rec_put(Pp, 2);
    HU[0xDA8] = 3;
    int pl; float s0[3]; int okrec = 1;
    #define CREATEK(FL, CR, PROF, LOCAL, ID, WANT_REC, WANT_PL, KIND) do { \
        memset(desc, 0, sizeof desc); *(uint32_t *)desc = (FL); *(uint8_t **)(desc + 0x38) = (CR); \
        memset(Ec, 0, 0x1000); *(uint32_t *)(Ec + OFF_ID) = (ID); *(uint8_t **)(Ec + 0x588) = (PROF); Ec[OFF_LOCAL] = (LOCAL); \
        Ec[OFF_KIND] = (KIND); fpos(Ec, 7, 8, 9); \
        g_fake_ret = Ec; uint8_t *got_ = hk_create(desc); \
        int has_ = rec_get(Ec, &pl, s0); \
        if (got_ != Ec || has_ != (WANT_REC) || (has_ && (pl != (WANT_PL) || s0[0] != 7 || s0[1] != 8 || s0[2] != 9))) { \
            okrec = 0; printf("   create case FAIL: id %d rec %d player %d\n", (ID), has_, has_ ? pl : -1); } } while (0)
    #define CREATE(FL, CR, PROF, LOCAL, ID, WANT_REC, WANT_PL) CREATEK(FL, CR, PROF, LOCAL, ID, WANT_REC, WANT_PL, 1)
    CREATE(0x2000, HU, P_piece, 0, 501, 1, 3);             /* creator an actor */
    CREATE(0x2000, Wpn, P_piece, 0, 502, 1, 3);              /* creator a held weapon: its holder's side */
    CREATE(0x2000, Pp, P_piece, 0, 503, 1, 2);             /* creator a recorded piece: its side */
    CREATE(0x2000, KN, P_gren, 0, 504, 1, 0);              /* a script grenade spawned by a vehicle */
    CREATE(0, HU, P_piece, 0, 505, 1, 0xFF);               /* no creator flag: side unknown */
    CREATE(0x2000, HU, P_piece, 1, 506, 0, 0);             /* local entity: never recorded */
    CREATE(0x2000, HU, P_hum, 0, 507, 0, 0);               /* not a piece or grenade */
    CREATE(0x2001, HU, P_piece, 0, 508, 0, 0);             /* used desc */
    /* 0.3.2: the editor crash (Dec 11 2026): +0x588 = 0x4000E00000 on a created entity. Reserved (not committed) and no-access
     * pages stand in for unmapped garbage: reading either would crash this test */
    uint8_t *rsv = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    uint8_t *nac = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
    CREATEK(0x2000, HU, rsv, 0, 509, 0, 0, 0);             /* not physical (kind bit 0 clear): +0x588 never read */
    CREATEK(0x2000, HU, P_piece, 0, 510, 0, 0, 2);         /* an actor without bit 0: skipped too */
    CREATE(0x2000, HU, rsv, 0, 511, 0, 0);                 /* physical, profile pointer into reserved memory */
    CREATE(0x2000, HU, nac, 0, 512, 0, 0);                 /* physical, profile pointer into a no-access page */
    CREATE(0x2000, HU, P_piece + 1, 0, 513, 0, 0);         /* misaligned profile pointer */
    static uint8_t P_long[0x88] __attribute__((aligned(16)));
    memcpy(P_long, P_piece, 0x88); *(uint64_t *)(P_long + 0x58) = 31; *(uint8_t **)(P_long + 0x40) = nac;
    CREATE(0x2000, HU, P_long, 0, 514, 0, 0);              /* heap-form name whose text is not readable */
    uint8_t *Cx = fent(k++), *Cy = fent(k++), *Cz = fent(k++);
    *(uint8_t **)(Cx + 0x560) = rsv;                                       /* not physical: its +0x560 is not a link block */
    Cy[OFF_KIND] = 1; *(uint8_t **)(Cy + 0x560) = rsv;                      /* physical, link pointer into reserved memory */
    static uint8_t Lbad[0x100] __attribute__((aligned(16))); memcpy(Lbad, L0, sizeof Lbad); *(uint8_t **)(Lbad + 8) = nac;
    Cz[OFF_KIND] = 1; *(uint8_t **)(Cz + 0x560) = Lbad;                    /* physical, holder pointer into a no-access page */
    CREATE(0x2000, Cx, P_piece, 0, 515, 1, 0xFF);
    CREATE(0x2000, Cy, P_piece, 0, 516, 1, 0xFF);
    CREATE(0x2000, Cz, P_piece, 0, 517, 1, 0xFF);
    rec_put(Cx, 4); CREATE(0x2000, Cx, P_piece, 0, 518, 1, 4);   /* a non-physical creator with its own record */
    VirtualFree(nac, 0, MEM_RELEASE); VirtualFree(rsv, 0, MEM_RELEASE);
    /* a reused id: any created entity voids the old record (a man, a local entity); ids 16384 apart no longer share a slot */
    uint8_t *R1 = fent(k++), *R2 = fent(k++), *R3 = fent(k++);
    uint8_t *R4 = fent(k++), *R5 = fent(k++);
    *(uint32_t *)(R1 + OFF_ID) = 600; *(uint32_t *)(R2 + OFF_ID) = 601; *(uint32_t *)(R3 + OFF_ID) = 600 + 16384;
    *(uint32_t *)(R4 + OFF_ID) = 0x8000 + 77; *(uint32_t *)(R5 + OFF_ID) = 0x18000 + 77;      /* pool B and pool D, the same low 16 bits */
    rec_put(R1, 1); rec_put(R2, 1); rec_put(R3, 2); rec_put(R4, 1); rec_put(R5, 2);
    int r13 = rec_get(R1, NULL, NULL) && rec_get(R3, NULL, NULL) && rec_get(R4, NULL, NULL) && rec_get(R5, NULL, NULL);
    met_put(R1, S); met_put(R3, S); int mv0 = met_get(R1, S) && met_get(R3, S);
    CREATE(0x2000, HU, P_hum, 0, 600, 0, 0);               /* a man created under R1's id */
    CREATE(0x2000, HU, P_piece, 1, 601, 0, 0);             /* a local piece under R2's id */
    int rv = !rec_get(R1, NULL, NULL) && !rec_get(R2, NULL, NULL) && rec_get(R3, NULL, NULL);
    int mv1 = mv0 && !met_get(R1, S) && met_get(R3, S);                     /* the met shield goes with the reused id, not the other */
    if (!r13 || !rv || !mv1) { okrec = 0; printf("   record reuse FAIL: %d %d %d\n", r13, rv, mv1); }
    #undef CREATE
    #undef CREATEK
    g_fake_ret = NULL; int okn = hk_create(desc) == NULL;
    HU[0xDA8] = 0; orig_create = scr;
    real_coll = sr; g_rel = srel; g_grenVt = s1; g_bodyVt = s2; g_stuffVt = s3; cfg_log = slog; g_boxOff = sbox;
    memset(g_prec, 0, sizeof g_prec);
    printf("%s: site patches %s, create entry patch + trampoline %s, thunks %s, real relation %s, LIVE engine collides() through the hook: %d cases %s, engine-no / Block=0 / Enabled=0 / Allies=0 / no box %d %d %d %d %d %d %d %d %d %d %d %s, spawn records %s\n",
           nm, okp ? "OK" : "BAD", okcre ? "OK" : "BAD", okt ? "OK" : "BAD", okr ? "OK" : "BAD", nc, okc ? "OK" : "FAIL",
           e1, e2, e3, e4, e5, e6, e7, e8, e9, e10, e11, oke ? "OK" : "FAIL", okrec && okn ? "OK" : "FAIL");
    return !(okp && okcre && okt && okr && okc && oke && okrec && okn);
}

/* ---- hook 4 offline test: finder vs the static read, the mapped exe's vtable slot patched, then {if dead} through it with fake
 * entities; the engine's own wrapper and dead test run live for everything the hook hands back */
static const struct { uint32_t test, vt, wrap; const char *nm; } DEAD069[] = {
    { 0x76B640, 0x10F80E0, 0x76B5F0, "game" }, { 0x5E24C0, 0xF54CD8, 0x5E2420, "editor" }, { 0x57E980, 0xDF69E0, 0x57E930, "server" },
};
static int test_dead(uint8_t *base, const char *nm)
{
    uint64_t *slot = NULL; uint8_t *wrap = NULL, *test = NULL;
    const char *err = find_dead(base, &slot, &wrap, &test);
    if (err) { printf("%s: wearer dead FAIL %s\n", nm, err); return 1; }
    uint32_t rt = (uint32_t)(test - base), rv = (uint32_t)((uint8_t *)(slot - 1) - base), rw = (uint32_t)(wrap - base);
    int known = -1;
    for (int i = 0; i < 3; i++) if (DEAD069[i].test == rt) known = i;
    int agree = known >= 0 && DEAD069[known].vt == rv && (!DEAD069[known].wrap || DEAD069[known].wrap == rw);
    printf("%s: dead test exe+0x%X, eCondition_Dead vtable exe+0x%X, slot 1 (wrapper) exe+0x%X -> %s\n", nm, rt, rv, rw,
           known < 0 ? "not a known 1.069 exe (no reference)" : agree ? "MATCHES the static read" : "DIFFERS from the static read");
    if (known >= 0 && !agree) return 1;
    uint64_t raw = *slot;
    const char *perr = patch_slot(slot, (const void *)hk_dead, raw);
    int okslot = !perr && *slot == (uint64_t)(uintptr_t)hk_dead;
    if (perr) printf("%s: vtable patch FAIL %s\n", nm, perr);
    /* a later finder (another dll, or a second load) sees a foreign hook in slot 1: it chains it */
    uint64_t *slot2 = NULL; uint8_t *wrap2 = NULL, *test2 = NULL;
    const char *err2 = find_dead(base, &slot2, &wrap2, &test2);
    int okchain = !err2 && slot2 == slot && wrap2 == (uint8_t *)(void *)hk_dead && test2 == test;
    if (!okchain) printf("%s: chain over a hooked slot FAIL %s\n", nm, err2 ? err2 : "wrong slot / target");
    okslot = okslot && okchain;
    cond_fn sorig = orig_dead; orig_dead = (cond_fn)(void *)wrap;
    int slog = cfg_log; cfg_log = 0;
    memset((void *)g_wseen, 0, sizeof g_wseen); st_wshield = 0;
    static uint64_t fvt[4]; fvt[1] = (uint64_t)(uintptr_t)wrap; fvt[3] = (uint64_t)(uintptr_t)test;
    static uint64_t *obj; obj = fvt; void *self = &obj;                        /* the wrapper jumps through [[self]+0x18] */
    cond_fn ifdead = (cond_fn)(void *)(uintptr_t)*slot;
    static uint8_t tg[0x60 * 3], Lw[0x100], Lv[0x100], Lnone[0x100], bH[0x40], bS[0x40], bV[0x40], bM[0x40], vH[0x200], vS[0x200], vM[0x200];
    static uint8_t H[0x1000], V[0x1000], Sh[0x1000], Sv[0x1000], Su[0x1000], M[0x1000];
    memset(tg, 0, sizeof tg); fake_str(tg + 0x40, "forcefield"); fake_str(tg + 0x60 + 0x40, "depleted");
    memset(H, 0, sizeof H); memset(V, 0, sizeof V); memset(Sh, 0, sizeof Sh); memset(Sv, 0, sizeof Sv); memset(Su, 0, sizeof Su); memset(M, 0, sizeof M);
    memset(bH, 0, sizeof bH); memset(bS, 0, sizeof bS); memset(bV, 0, sizeof bV); memset(bM, 0, sizeof bM);
    memset(vH, 0, sizeof vH); memset(vS, 0, sizeof vS); memset(vM, 0, sizeof vM);
    memset(Lw, 0, sizeof Lw); memset(Lv, 0, sizeof Lv); memset(Lnone, 0, sizeof Lnone);
    *(int32_t *)(Lw + 0x7C) = 1; *(uint8_t **)(Lw + 8) = H;                     /* worn by the man H */
    *(int32_t *)(Lv + 0x7C) = 5; *(uint8_t **)(Lv + 8) = V;                     /* placed on the vehicle V */
    H[0x30] = 2; *(uint8_t **)(H + 0x578) = bH; *(uint8_t **)(bH + 0x18) = vH; *(uint8_t **)(vH + 0x18) = H;
    V[0x30] = 2; *(uint8_t **)(V + 0x578) = bV;                                  /* a vehicle: no slot-0 vitality */
    M[0x30] = 2; *(uint8_t **)(M + 0x578) = bM; *(uint8_t **)(bM + 0x18) = vM; *(uint8_t **)(vM + 0x18) = M; *(uint8_t **)(M + 0x560) = Lnone;
    #define SH(E, LK, T1) (E[0x30] = 2, *(uint8_t **)(E + 0x560) = (LK), *(uint8_t **)(E + 0x4E8) = tg, *(uint8_t **)(E + 0x4F0) = (T1), \
                           *(uint8_t **)(E + 0x578) = bS)
    SH(Sh, Lw, tg + 0x60); SH(Sv, Lv, tg + 0x60); SH(Su, Lnone, tg + 0x60);
    *(uint8_t **)(bS + 0x18) = vS; *(uint8_t **)(vS + 0x18) = Sh;              /* the shields' own vitality (alive) */
    #undef SH
    #define DEAD(E) (ctxe = (E), ifdead(self, &ctxe))
    #define HF(F) (*(uint32_t *)(vH + 0x174) = (F))
    uint8_t *ctxe;
    HF(0); int a1 = DEAD(Sh);                                                    /* wearer alive */
    HF(1); int a2 = DEAD(Sh);                                                    /* wearer dead */
    HF(6); int a3 = DEAD(Sh); cfg_wearer_down = 1; int a4 = DEAD(Sh); cfg_wearer_down = 0;   /* downed */
    HF(8); int a5 = DEAD(Sh);                                                    /* dead pending (load) */
    HF(0); *(uint32_t *)(H + 0x38) = 0x800; int a6 = DEAD(Sh); *(uint32_t *)(H + 0x38) = 0;  /* wearer being deleted */
    HF(1); *(uint8_t **)(Sh + 0x4F0) = tg + 0xC0; int a7 = DEAD(Sh); *(uint8_t **)(Sh + 0x4F0) = tg + 0x60;   /* depleted shield */
    cfg_wearer = 0; int a8 = DEAD(Sh); cfg_wearer = 1;                           /* WearerDead=0: the shield's own (alive) */
    *(uint8_t **)(vH + 0x18) = M; int a9 = DEAD(Sh); *(uint8_t **)(vH + 0x18) = H;   /* vitality owner mismatch: the shield's own */
    *(uint32_t *)(vS + 0x174) = 1; int a10 = DEAD(Sv), a11 = DEAD(Su); *(uint32_t *)(vS + 0x174) = 0;   /* vehicle holder / unlinked: own (dead) */
    *(uint32_t *)(vM + 0x174) = 1; int a12 = DEAD(M); *(uint32_t *)(vM + 0x174) = 0; int a13 = DEAD(M);   /* a man, no shield: the engine */
    M[0x30] = 0; *(uint32_t *)(vM + 0x174) = 1; int a14 = DEAD(M); M[0x30] = 2; *(uint32_t *)(vM + 0x174) = 0;   /* not an actor: engine false */
    /* 0.3.3: a shield tagged psyker_ff (Sp) on the man H: dead unless H carries tag psyker; his own state when he does */
    static uint8_t tp[0x60 * 2], th[0x60 * 3], Sp[0x1000];
    memset(tp, 0, sizeof tp); fake_str(tp + 0x40, "forcefield"); fake_str(tp + 0x60 + 0x40, "psyker_ff");
    memset(th, 0, sizeof th); fake_str(th + 0x40, "gunner"); fake_str(th + 0x60 + 0x40, "psyker"); fake_str(th + 0xC0 + 0x40, "Psyker");
    memset(Sp, 0, sizeof Sp); Sp[0x30] = 2; *(uint8_t **)(Sp + 0x560) = Lw; *(uint8_t **)(Sp + 0x578) = bS;
    *(uint8_t **)(Sp + 0x4E8) = tp; *(uint8_t **)(Sp + 0x4F0) = tp + 0xC0;
    #define HT(B, E) (*(uint8_t **)(H + 0x4E8) = (B), *(uint8_t **)(H + 0x4F0) = (E))
    st_wreject = 0; LONG sbt = g_btState; g_btState = 1; g_rejArmed = 1;        /* gem_breedtags.dll "loaded", reject armed */
    HF(0); HT(NULL, NULL); int b1 = DEAD(Sp);                                    /* no tags: not his */
    HT(th, th + 0x60); int b2 = DEAD(Sp);                                        /* gunner only: not his */
    #define OWNCLR() (memset((void *)g_ownK, 0, sizeof g_ownK), memset((void *)g_ownV, 0, sizeof g_ownV))
    OWNCLR();
    HT(th, th + 0xC0); int b3 = DEAD(Sp); OWNCLR();                              /* gunner + psyker: his, alive */
    HT(th + 0xC0, th + 0x120); int b4 = DEAD(Sp);                                /* "Psyker" only: case-sensitive, not his */
    HT(th + 0x60, th + 0xC0); HF(6); int b5 = DEAD(Sp); OWNCLR();                /* psyker downed (WearerDown=0): alive */
    HF(1); int b6 = DEAD(Sp);                                                    /* psyker dead: dead */
    HT(NULL, NULL); HF(6); int b7 = DEAD(Sp);                                    /* non-psyker downed: not his */
    HF(0); cfg_reject[0] = 0; int b8 = DEAD(Sp); strcpy(cfg_reject, "psyker_ff");   /* RejectTag empty: off, alive */
    HT(th + 0x60, th); int b9 = DEAD(Sp);                                        /* broken holder tag vector: kept */
    HT(NULL, NULL); *(uint8_t **)(Sp + 0x4F0) = tp + 0x60; int b10 = DEAD(Sp);   /* no psyker_ff (an Iron Halo): kept */
    *(uint8_t **)(Sp + 0x4F0) = tp + 0xC0;
    *(uint8_t **)(Sp + 0x560) = Lv; int b11 = DEAD(Sp); *(uint8_t **)(Sp + 0x560) = Lw;   /* placed on a vehicle: the shield's own (alive) */
    g_btState = -1; HT(NULL, NULL); int b12 = DEAD(Sp); g_btState = 1;         /* no gem_breedtags.dll: kept */
    char c1[TLEN] = "Psyker ; NeedTag", c2[TLEN] = "PSYKER_FF\tx", c3[TLEN] = ";"; tag_clean(c1, 1); tag_clean(c2, 0); tag_clean(c3, 0);
    int b13 = !strcmp(c1, "psyker") && !strcmp(c2, "PSYKER_FF") && !c3[0];
    HT(th, NULL); int b14 = DEAD(Sp);                                            /* holder vector half NULL: broken, kept */
    g_rejArmed = 0; HT(NULL, NULL); int b15 = DEAD(Sp);                          /* not armed: a non-psyker keeps it */
    HT(th + 0x60, th + 0xC0); int b16 = DEAD(Sp), armed = g_rejArmed;            /* a psyker wearer seen: arms */
    HT(NULL, NULL); int b19 = DEAD(Sp);                                          /* the same man, tags read empty: his (owner) */
    LONG sw = st_wshield; *(uint32_t *)(Sp + 0xC0) ^= 0x55; int b20 = DEAD(Sp); *(uint32_t *)(Sp + 0xC0) ^= 0x55; st_wshield = sw;   /* another shield id: not his */
    int kept = 1;
    {   /* 0.3.4: the owner table never fills up: 6000 shields, the newest one is always kept */
        static uint8_t oe[0x2000];
        OWNCLR();
        for (uint32_t i = 1; i <= 6000; i++) { *(uint32_t *)(oe + OFF_ID) = i; own_set(oe, th); kept &= own_is(oe, th) && !own_is(oe, th + 8); }
        printf("0.3.4: shield owners, 6000 in a row: %s\n", kept ? "OK" : "FAIL");
        OWNCLR();
    }
    OWNCLR(); int b17 = DEAD(Sp);                                                /* armed, no owner: not his */
    HT(NULL, th + 0x60); int b21 = DEAD(Sp); HT(NULL, NULL);                     /* holder vector begin NULL: broken, kept */
    g_btState = 0; int b18 = DEAD(Sp), bt18 = g_btState; g_btState = sbt;       /* real check: no gem_breedtags.dll in ff_test */
    OWNCLR();
    #undef OWNCLR
    static uint8_t jb[64]; memset(jb, 0x90, sizeof jb); jb[40] = 0xFF; jb[41] = 0x25; memset(jb + 42, 0, 4);   /* jmp at 40, target 0x5000 */
    uint64_t jt = 0x5000; memcpy(jb + 46, &jt, 8); jb[10] = 0xFF; jb[11] = 0x25; jb[12] = 1;   /* not a 14-byte abs jmp */
    int j1 = find_jmp_into(jb, sizeof jb, 0x4000, 0x6000) == jb + 40;
    int j2 = !find_jmp_into(jb, sizeof jb, 0x6000, 0x7000);                     /* target outside the image */
    int j3 = !find_jmp_into(jb, 53, 0x4000, 0x6000) && !find_jmp_into(jb, 13, 0, ~(uintptr_t)0);   /* cut short */
    span_t jx; LARGE_INTEGER q0, q1, qf; QueryPerformanceFrequency(&qf);        /* the in-game scan over this exe's .text */
    int j4 = text_span(base, &jx); QueryPerformanceCounter(&q0);
    j4 = j4 && !find_jmp_into(jx.p, jx.n, 1, 2); QueryPerformanceCounter(&q1);
    double jms = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart;
    printf("%s: breed-tag hook scan over .text (%.1f MB) %.2f ms\n", nm, (double)jx.n / 1048576.0, jms);
    HT(NULL, NULL);
    #undef HT
    HF(0);
    #undef DEAD
    #undef HF
    int ok = okslot && a1 == 0 && a2 == 1 && a3 == 0 && a4 == 1 && a5 == 1 && a6 == 1 && a7 == 1 && a8 == 0 && a9 == 0 && a10 == 1 && a11 == 1 &&
             a12 == 1 && a13 == 0 && a14 == 0 && st_wshield == 2 &&
             b1 == 1 && b2 == 1 && b3 == 0 && b4 == 1 && b5 == 0 && b6 == 1 && b7 == 1 && b8 == 0 && b9 == 0 && b10 == 0 && b11 == 0 && b12 == 0 && b13 == 1 &&
             b14 == 0 && b15 == 0 && b16 == 0 && armed == 1 && b17 == 1 && b18 == 0 && bt18 == -1 &&
             b19 == 0 && b20 == 1 && b21 == 0 && kept && j1 && j2 && j3 && j4 && st_wreject == 6;
    printf("%s: %ld shield(s) counted dead (2 expected: dead answers on two shields); vtable slot patch %s; {if dead} through it: worn shield, wearer alive %d dead %d downed %d (WearerDown=1 %d) dead-pending %d deleting %d, depleted shield %d, WearerDead=0 %d, owner mismatch %d, vehicle holder %d, unlinked %d; LIVE engine test: dead man %d, live man %d, non-actor %d; psyker_ff shield on a man with no tags %d, gunner %d, gunner+psyker %d, Psyker %d, psyker downed %d, psyker dead %d, non-psyker downed %d, RejectTag off %d, broken holder tags %d, no psyker_ff %d, on a vehicle %d, no gem_breedtags %d, ini tag clean-up %d, half-NULL holder vector %d, not armed %d, psyker seen %d (armed %d), armed %d, real breedtags check %d (state %d), owner with empty read %d, other shield id %d, begin-NULL vector %d, jmp scan %d%d%d (%ld not-his answers, 6 expected) -> %s\n",
           nm, (long)st_wshield, okslot ? "OK" : "BAD", a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14,
           b1, b2, b3, b4, b5, b6, b7, b8, b9, b10, b11, b12, b13, b14, b15, b16, armed, b17, b18, bt18, b19, b20, b21, j1, j2, j3, (long)st_wreject, ok ? "OK" : "FAIL");
    orig_dead = sorig; cfg_log = slog;
    return !ok;
}

int main(int argc, char **argv)
{
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        HMODULE m = LoadLibraryExA(argv[i], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[i], GetLastError()); bad = 1; continue; }
        uint8_t *base = (uint8_t *)m, *site = NULL, *absorb = NULL, *fe = NULL;
        if (test_coll(base, argv[i])) bad = 1;
        if (test_dead(base, argv[i])) bad = 1;
        const char *err = find_blast(base, &site, &absorb);
        if (err) { printf("%s: blasts FAIL %s\n", argv[i], err); bad = 1; }
        else printf("%s: absorb call exe+0x%llX -> absorb exe+0x%llX\n", argv[i],
                    (unsigned long long)(site - base), (unsigned long long)(absorb - base));
        uint32_t mk, lk, lt;
        err = find_filter(base, &fe, &mk, &lk, &lt);
        if (err) { printf("%s: aim FAIL %s\n", argv[i], err); bad = 1; continue; }
        /* patch bytes and trampoline as install() would write them, checked without writing */
        static uint8_t page[PG_SIZE];
        memset(page, 0xCC, sizeof page);
        build_page(page, fe, NULL);
        uint64_t n8; uint8_t nb[8];
        int okpatch = 0;
        uint8_t *near_to = fe + 0x1000;                          /* a thunk in range */
        if (entry_patch_bytes(fe, near_to, &n8)) {
            memcpy(nb, &n8, 8);
            okpatch = nb[0] == 0xE9 && fe + 5 + *(int32_t *)(nb + 1) == near_to && !memcmp(nb + 5, fe + 5, 3);
        }
        const uint8_t *tr = page + PG_TRAMP;
        int oktramp = !memcmp(tr, FIRST_INS, 5) && !memcmp(fe, FIRST_INS, 5) && tr[5] == 0xFF && tr[6] == 0x25 &&
                      *(uint8_t *const *)(tr + 11) == fe + 5;
        int okjmp = page[PG_FILTER] == 0xFF && *(void *const *)(page + PG_FILTER + 6) == (void *)hk_filter;
        printf("%s: query filter exe+0x%llX (mask +0x%X, link +0x%X, link type +0x%X), entry patch %s, trampoline %s, thunk %s\n",
               argv[i], (unsigned long long)(fe - base), mk, lk, lt, okpatch ? "OK" : "BAD", oktramp ? "OK" : "BAD", okjmp ? "OK" : "BAD");
        if (!okpatch || !oktramp || !okjmp || mk != 0x10 || lk != 0x560 || lt != 0x7C) { bad = 1; continue; }
        /* live: patch the mapped exe's filter like install() does and call the REAL engine code through the hook.
           With the masks used here the engine filter only reads the query and the entity's link record (no calls). */
        span_t tx; text_span(base, &tx);
        uint8_t *pg = alloc_near(tx.p, tx.p + tx.n);
        const char *perr = pg ? NULL : "no page near the mapped exe";
        if (!perr) {
            build_page(pg, fe, NULL);
            DWORD o;
            if (!VirtualProtect(pg, 0x1000, PAGE_EXECUTE_READ, &o)) perr = "thunk page not executable";
            FlushInstructionCache(GetCurrentProcess(), pg, 0x1000);
            if (!perr) perr = patch_entry(fe, pg + PG_FILTER, FIRST_INS);
        }
        if (perr) { printf("%s: live patch FAIL %s\n", argv[i], perr); bad = 1; continue; }
        filter_fn saved = orig_filter;
        orig_filter = (filter_fn)(void *)(pg + PG_TRAMP);
        filter_fn real = (filter_fn)(void *)fe;
        static uint8_t holder[0x100], lrec2[0x100], lrec1[0x100], ttag[0x60 * 2];
        static uint8_t eshield[0x1000], egun[0x1000], eitem[0x1000];
        memset(ttag, 0, sizeof ttag); fake_str(ttag + 0x40, "forcefield"); fake_str(ttag + 0x60 + 0x40, "gunner");
        *(uint8_t **)(lrec2 + 8) = holder; *(int32_t *)(lrec2 + 0x7C) = 2;
        *(uint8_t **)(lrec1 + 8) = holder; *(int32_t *)(lrec1 + 0x7C) = 1;
        memset(eshield, 0, sizeof eshield); *(uint8_t **)(eshield + 0x560) = lrec2;
        *(uint8_t **)(eshield + 0x4E8) = ttag; *(uint8_t **)(eshield + 0x4F0) = ttag + 0x60;          /* carried shield */
        memset(egun, 0, sizeof egun); *(uint8_t **)(egun + 0x560) = lrec2;
        *(uint8_t **)(egun + 0x4E8) = ttag + 0x60; *(uint8_t **)(egun + 0x4F0) = ttag + 0xC0;        /* placed gunner */
        memset(eitem, 0, sizeof eitem); *(uint8_t **)(eitem + 0x560) = lrec1;
        *(uint8_t **)(eitem + 0x4E8) = ttag; *(uint8_t **)(eitem + 0x4F0) = ttag + 0x60;             /* worn shield item */
        static uint8_t q[0x40];
        #define QRUN(MASK, IGN, ENT) (memset(q, 0, sizeof q), *(uint32_t *)(q + 0x10) = (MASK), *(uint8_t **)(q + 0x30) = (IGN), real(q, (ENT)))
        int L1 = QRUN(0x86803, holder, eshield), L2 = QRUN(0x1023403, egun, eshield), L3 = QRUN(0x86803, holder, egun),
            L4 = QRUN(0x86803, egun, eitem), L5 = QRUN(0x86803, eshield, eshield), L6 = QRUN(0x1023403, holder, eshield),
            L7 = QRUN(0x86803, holder, NULL), L8 = QRUN(0x6003, egun, eshield);
        cfg_see = 0; int L9 = QRUN(0x86803, holder, eshield); cfg_see = 1;
        #undef QRUN
        orig_filter = saved;
        int okl = L1 == 0 && L2 == 1 && L3 == 1 && L4 == 0 && L5 == 0 && L6 == 0 && L7 == 0 && L8 == 1 && L9 == 1;
        printf("%s: LIVE engine filter through the hook: trial vs carried shield %d, real round vs shield %d, trial vs gunner %d, trial vs item %d, ignore-self %d, own round vs own shield %d, null %d, melee ray %d, SeeThrough=0 %d -> %s\n",
               argv[i], L1, L2, L3, L4, L5, L6, L7, L8, L9, okl ? "OK" : "FAIL");
        if (!okl) bad = 1;
    }
    /* blast hook on fake data */
    static uint8_t shield[0x1000], depleted[0x1000], human[0x1000], broken[0x1000], tags[0x60 * 4];
    memset(tags, 0, sizeof tags);
    fake_str(tags + 0x00 + 0x40, "shield_on");
    fake_str(tags + 0x60 + 0x40, "forcefield");
    fake_str(tags + 0xC0 + 0x40, "depleted");
    fake_str(tags + 0x120 + 0x40, "a_much_longer_tag_name_on_the_heap");
    *(uint8_t **)(shield + 0x4E8) = tags;          *(uint8_t **)(shield + 0x4F0) = tags + 0xC0;    /* shield_on, forcefield */
    *(uint8_t **)(depleted + 0x4E8) = tags;        *(uint8_t **)(depleted + 0x4F0) = tags + 0x120; /* + depleted */
    *(uint8_t **)(human + 0x4E8) = tags + 0x120;   *(uint8_t **)(human + 0x4F0) = tags + 0x180;    /* other tag only */
    *(uint8_t **)(broken + 0x4E8) = tags;          *(uint8_t **)(broken + 0x4F0) = tags + 0x50;    /* not a vector */
    orig_absorb = fake_absorb; cfg_log = 0;
    float a = run(shield, 2, 50.0f), b = run(depleted, 2, 50.0f), c = run(human, 2, 50.0f),
          d = run(broken, 2, 50.0f), e = run(shield, 6, 50.0f), f = run(NULL, 2, 50.0f), g = run(shield, 2, 1.0f);
    cfg_enabled = 0; float h = run(shield, 2, 50.0f); cfg_enabled = 1;
    static uint8_t capsent[0x1000], capstag[0x60];                                                 /* "ForceField": the engine's test is case-sensitive */
    memset(capstag, 0, sizeof capstag); fake_str(capstag + 0x40, "ForceField");
    *(uint8_t **)(capsent + 0x4E8) = capstag;     *(uint8_t **)(capsent + 0x4F0) = capstag + 0x60;
    float k = run(capsent, 2, 50.0f);
    int ok = a == 50.0f && b == 3.0f && c == 3.0f && d == 3.0f && e == 50.0f && f == 3.0f && g == 1.0f && h == 3.0f && k == 3.0f;
    printf("blast hook: shield %.0f, depleted %.0f, other unit %.0f, bad vector %.0f, other unit type %.0f, no entity %.0f, small blast %.0f, disabled %.0f, wrong case %.0f -> %s\n",
           a, b, c, d, e, f, g, h, k, ok ? "OK" : "FAIL");
    if (!ok) bad = 1;
    /* filter hook on fake data: link record at +0x560, type at +0x7C; engine verdict byte at +0x10 */
    static uint8_t lk_item[0x100], lk_place[0x100], lk_none[0x100], lk_trailer[0x100], lk_odd[0x100];
    *(int32_t *)(lk_item + 0x7C) = 1; *(int32_t *)(lk_place + 0x7C) = 2; *(int32_t *)(lk_none + 0x7C) = 0;
    *(int32_t *)(lk_trailer + 0x7C) = 6; *(int32_t *)(lk_odd + 0x7C) = 7;
    static uint8_t cs[0x1000], csd[0x1000], cman[0x1000], cfree[0x1000], citem[0x1000], crej[0x1000], cbad[0x1000], cnolk[0x1000], codd[0x1000];
    memcpy(cs, shield, sizeof cs);     *(uint8_t **)(cs + 0x560) = lk_place;               /* carried shield */
    memcpy(csd, depleted, sizeof csd); *(uint8_t **)(csd + 0x560) = lk_trailer;            /* carried shield, down, other link type */
    memcpy(cman, human, sizeof cman);  *(uint8_t **)(cman + 0x560) = lk_place;             /* gunner in a place: not a shield */
    memcpy(cfree, shield, sizeof cfree); *(uint8_t **)(cfree + 0x560) = lk_none;           /* shield lying loose */
    memcpy(citem, shield, sizeof citem); *(uint8_t **)(citem + 0x560) = lk_item;           /* worn item: engine's own case */
    memcpy(crej, shield, sizeof crej); *(uint8_t **)(crej + 0x560) = lk_place; crej[0x10] = 1;   /* engine rejected already */
    memcpy(cbad, broken, sizeof cbad); *(uint8_t **)(cbad + 0x560) = lk_place;             /* bad tag vector */
    memcpy(cnolk, shield, sizeof cnolk); *(uint8_t **)(cnolk + 0x560) = NULL;             /* no link record */
    memcpy(codd, shield, sizeof codd); *(uint8_t **)(codd + 0x560) = lk_odd;               /* unknown link type */
    orig_filter = fake_filter;
    const uint32_t TRIAL = 0x86803, BULLET = 0x1023403, MUZZLE = 0x106E02;
    int f1 = frun(TRIAL, cs), f2 = frun(BULLET, cs), f3 = frun(MUZZLE, cs), f4 = frun(TRIAL, csd), f5 = frun(TRIAL, cman),
        f6 = frun(TRIAL, cfree), f7 = frun(TRIAL, citem), f8 = frun(TRIAL, crej), f9 = frun(TRIAL, cbad), f10 = frun(TRIAL, cnolk),
        f11 = frun(TRIAL, codd), f12 = frun(0x6003, cs), f13 = hk_filter(NULL, cs);
    cfg_see = 0; int f14 = frun(TRIAL, cs); cfg_see = 1;
    /* 0.3.1 foot push query (a unit under direct control): never pushed by a shield (actor flag +0x30 bit 1 set here) */
    cs[0x30] = 2; csd[0x30] = 2; citem[0x30] = 2; cman[0x30] = 2;
    int f15 = frun(PUSH_MASK, cs), f16 = frun(PUSH_MASK, citem), f17 = frun(PUSH_MASK, cman), f18 = frun(PUSH_MASK, csd), f19 = frun(PUSH_MASK, crej);
    cfg_see = 0; int f20 = frun(PUSH_MASK, cs); cfg_see = 1;                                /* the filter is installed for the push too */
    cfg_block = 0; int f21 = frun(PUSH_MASK, cs); cfg_block = 1;                            /* Block=0: shields meet nothing, push nobody */
    int f22 = frun(PUSH_MASK | 0x800, citem);                                               /* any other mask: the 0.2 rules (item: engine's) */
    int fw = want_filter(0, NULL) == 1 && want_filter(0, "x") == 0 && want_filter(1, "x") == 1 && want_filter(1, NULL) == 1;   /* install gate */
    int ok2 = f1 == 0 && f2 == 1 && f3 == 0 && f4 == 0 && f5 == 1 && f6 == 1 && f7 == 1 && f8 == 0 && f9 == 1 && f10 == 1 &&
              f11 == 1 && f12 == 1 && f13 == 1 && f14 == 1 && f15 == 0 && f16 == 0 && f17 == 1 && f18 == 0 && f19 == 0 && f20 == 0 &&
              f21 == 0 && f22 == 1 && fw;
    printf("filter hook (push query): shield %d, item shield %d, gunner %d, down shield %d, engine-rejected %d, SeeThrough=0 %d, Block=0 %d, other mask (item) %d, install gate %s\n",
           f15, f16, f17, f18, f19, f20, f21, f22, fw ? "OK" : "FAIL");
    printf("filter hook: trial vs carried shield %d, real round %d, muzzle check %d, down shield %d, gunner %d, loose shield %d, item %d, engine-rejected %d, bad vector %d, no link %d, odd link %d, melee ray %d, no query %d, disabled %d -> %s\n",
           f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, ok2 ? "OK" : "FAIL");
    if (!ok2) bad = 1;
    /* 0.2.1 Diag: same verdicts, one log line per new (mask, shield) pair, none for a non-shield or an engine reject */
    cfg_diag = 1; g_dlines = 0;
    int d1 = frun(TRIAL, cs), d2 = frun(TRIAL, cs), d3 = frun(BULLET, cs), d4 = frun(TRIAL, cnolk), d5 = frun(TRIAL, cman), d6 = frun(TRIAL, crej);
    cfg_see = 0; int d7 = frun(MUZZLE, cs); cfg_see = 1;
    int d8 = frun(PUSH_MASK, cs), t8 = g_dwhat && !strncmp(g_dwhat, "skipped", 7);
    int d9 = frun(PUSH_MASK, cnolk), t9 = g_dwhat && !strncmp(g_dwhat, "KEPT", 4);       /* tagged, not a linked actor: pushed, says so */
    cfg_diag = 0;
    int ok3 = d1 == 0 && d2 == 0 && d3 == 1 && d4 == 1 && d5 == 1 && d6 == 0 && d7 == 1 && d8 == 0 && t8 && d9 == 1 && t9 && g_dlines == 6;
    printf("diag: verdicts %d %d %d %d %d %d %d %d %d, push texts %s, lines %ld (6 expected) -> %s\n", d1, d2, d3, d4, d5, d6, d7, d8, d9,
           t8 && t9 ? "OK" : "FAIL", (long)g_dlines, ok3 ? "OK" : "FAIL");
    if (!ok3) bad = 1;
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
