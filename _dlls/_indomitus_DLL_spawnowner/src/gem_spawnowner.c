/* GEM SpawnOwner 0.1.1 - {spawn "<entity>" "<bone>" x owner}: what a unit's script spawns kills in the unit's name
 * Call to Arms: Gates of Hell (GEM 2, 1.069: game, editor, server)
 *
 * Script use: the extra word "owner" in a {spawn} call (anywhere the engine takes a word: after the name, the bone or the axis,
 * before the {..} block). The spawned entity's contact damage then belongs to the spawner: kill, veterancy, stats, Kill Reward.
 *     {spawn "melee_sm_chainsword" "spawn_melee_ctc" x owner {tags add "team1"}}
 *
 * Engine (rva: game / editor / server 1.069, all found at runtime):
 *   Interaction::eAction_Spawn (RTTI) vtable slot 5 Read (0x766AC0 / 0x5DBE10 / 0x579E00): loops over words; an unknown word goes to
 *     the script error call ("invalid parameter"). Slot 1 Execute(this, ctx) (0x765FB0 / 0x5DB240 / 0x5792F0): ctx+0 = the script's
 *     own entity; creates the entity through one call (0x766738 / 0x5DBA2C / 0x579A78), then runs the {..} block on it.
 *   Damage source record (0xA0 bytes): +0 weak entity ref, +0x10 player byte (0xFF none), +0x18 Tag, +0x78 is-human, +0x80 name.
 *     ctor 0xA74760, copy 0xA74410, fill from an actor 0xA74290 (editor 0x8F4460 / 0x8F48C0 / 0x8F4740, server 0x8857D0 / 0x885480 / 0x885300).
 *   SourceOf(rec, entity) (0xA741F0 / 0x8F45E0 / 0x885260): entity with a stuff extender ([[ent+0x578]+0x20]) that holds an item
 *     (+0x88) -> the record kept in the extender (+0xA8); else an actor -> itself; else empty. The contact event calls it for the
 *     toucher and copies the result to the victim ("who hit me last"), which delayed script damage reads later.
 * Hooks: destructor / Read / Execute vtable slots; in Read the word reader call and the script error call; in Execute the create call; SourceOf's
 *   entry (first instruction moved to a trampoline).
 * Owner = the script's own entity if it is a unit; a weapon's or other carried entity's holder (flamers fire from the gun's script);
 *   a thing that has an owner itself passes it on. Kept in the spawned entity's extender when it has one (melee contactors:
 *   contact_all.ext "dummy_checker"), exactly like a thrown grenade; otherwise (40k_bullet_flamer* pieces) in this dll's table.
 * 0.1.1 (Dec 30 2026, found by Alex): the list of owner spawns stopped at 12288; his melee scripts have 23868 (each hit is written
 *   out per team and attack group), the rest had no owner. The list now grows, and vtable slot 0 (deleting destructor, 0x767070 /
 *   0x5DC3A0 / 0x57A3B0) takes an action off it when the engine frees its script.
 * MP: damage is decided on the host, so the host needs it; every peer needs it to read the scripts (unknown word = script error).
 *
 * Build: build.bat
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#ifndef SO_TEST
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#define MS __attribute__((ms_abi))
#define HOOK __attribute__((used, ms_abi, force_align_arg_pointer))

#define SO_VERSION "0.1.1"
#define SO_WORD    "owner"

/* ---------------------------------------------------------------- config / log */
static int  cfg_enabled = 1, cfg_log = 40;
static char g_logpath[520];
static FILE *g_log;
static int  g_lines, g_warns;
static void logf_(const char *fmt, ...)
{
    if (!g_log) {
        if (!g_logpath[0]) return;
        g_log = fopen(g_logpath, "a");
        if (!g_log) return;
    }
    va_list ap; va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

/* ---------------------------------------------------------------- engine layout */
#define OFF_KIND   0x30                      /* bit 0 = physical entity (has link block), bit 1 = actor */
#define OFF_ID     0xC0
#define OFF_DEF    0x548
#define OFF_LINK   0x560                     /* link block: +8 = holder or NULL (same offset GEM Forcefield finds) */
#define OFF_EXT    0x578                     /* extender block: +0x20 = eStuffExtender or NULL */
#define OFF_PLAYER 0xDA8
#define EXT_ITEM   0x88
#define EXT_REC    0xA8
#define REC_PLAYER 0x10
#define REC_SIZE   0xC0                      /* 0xA0 used; the ctor of the bigger variant writes up to +0xB3 */
#define NPLAYERS   0x12
#define ACT_NAME   0x50                      /* eAction_Spawn: entity name std::string */

typedef MS uint64_t (*exec_fn)(void *self, void **ctx, void *a3, void *a4);
typedef MS void *(*dtor_fn)(void *self, uint64_t flags);
typedef MS uint64_t (*read_fn)(void *self, void *reader, void *a3, void *a4);
typedef MS uint8_t *(*word_fn)(void *reader, uint64_t flag);
typedef MS uint64_t (*err_fn)(const char *file, uint64_t line, const char *text, uint64_t code);
typedef MS uint8_t *(*create_fn)(uint8_t *desc);
typedef MS uint8_t *(*source_fn)(uint8_t *rec, uint8_t *ent);
typedef MS uint8_t *(*ctor_fn)(uint8_t *rec);
typedef MS uint8_t *(*copy_fn)(uint8_t *dst, uint8_t *src);
typedef MS void     (*fill_fn)(uint8_t *rec, uint8_t *actor);
static dtor_fn o_dtor; static exec_fn o_exec; static read_fn o_read; static word_fn o_word; static err_fn o_err; static create_fn o_create;
static source_fn o_source; static ctor_fn e_ctor; static copy_fn e_copy; static fill_fn e_fill;
static const void *g_stuffVt;

static const char *str_get(const uint8_t *p, size_t *n)
{
    uint64_t size = *(const uint64_t *)(p + 0x10), cap = *(const uint64_t *)(p + 0x18);
    if (cap < size || cap > 0x100000) { *n = 0; return ""; }
    *n = (size_t)size;
    return cap > 15 ? *(const char *const *)p : (const char *)p;
}

/* ---------------------------------------------------------------- marked {spawn} actions
 * open addressing, at most half full (doubles when it would pass that), backward-shift delete: a miss always ends at a free slot */
#define MARK_MIN 0x10000
static void **g_mark;
static uint32_t g_markCap, g_marks;
static uint32_t mhash(const void *p) { uint64_t x = (uint64_t)(uintptr_t)p >> 4; x *= 0x9E3779B97F4A7C15ull; return (uint32_t)(x >> 36); }
static int64_t mark_find(const void *a)
{
    if (!g_marks) return -1;
    uint32_t m = g_markCap - 1;
    for (uint32_t i = mhash(a) & m; g_mark[i]; i = (i + 1) & m) if (g_mark[i] == a) return i;
    return -1;
}
static void mark_put(void **t, uint32_t m, void *a)
{
    uint32_t i = mhash(a) & m;
    while (t[i]) i = (i + 1) & m;
    t[i] = a;
}
static int mark_set(void *a)
{
    if (mark_find(a) >= 0) return 1;
    if ((g_marks + 1) * 2 > g_markCap) {
        uint32_t nc = g_markCap ? g_markCap * 2 : MARK_MIN;
        void **t = nc <= 0x8000000 ? (void **)calloc(nc, sizeof *t) : NULL;
        if (t) {
            for (uint32_t i = 0; i < g_markCap; i++) if (g_mark[i]) mark_put(t, nc - 1, g_mark[i]);
            free(g_mark); g_mark = t; g_markCap = nc;
        } else if (g_marks + 1 >= g_markCap) return 0;            /* no memory: use the old one up, always one free slot */
    }
    mark_put(g_mark, g_markCap - 1, a);
    g_marks++;
    return 1;
}
static void mark_clear(const void *a)
{
    int64_t f = mark_find(a);
    if (f < 0) return;
    uint32_t m = g_markCap - 1, i = (uint32_t)f;
    for (uint32_t j = (i + 1) & m; g_mark[j]; j = (j + 1) & m) {
        uint32_t h = mhash(g_mark[j]) & m;
        if (((j - h) & m) >= ((j - i) & m)) { g_mark[i] = g_mark[j]; i = j; }   /* its search path crosses the hole */
    }
    g_mark[i] = NULL; g_marks--;
}

/* ---------------------------------------------------------------- per-thread state (scripts can be read on a loading thread) */
typedef struct { void *reading; int word_owner; void *exec; uint8_t *self; } tls_t;
#ifdef SO_TEST
static tls_t g_tls1; static tls_t *tls(void) { return &g_tls1; }
static void lock(void) {} static void unlock(void) {}
#else
static DWORD g_tlsi = TLS_OUT_OF_INDEXES; static SRWLOCK g_lock = SRWLOCK_INIT;
static tls_t *tls(void)
{
    DWORD le = GetLastError();
    tls_t *t = (tls_t *)TlsGetValue(g_tlsi);
    if (!t) { t = (tls_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY | HEAP_GENERATE_EXCEPTIONS, sizeof *t); TlsSetValue(g_tlsi, t); }
    SetLastError(le);
    return t;
}
static void lock(void) { AcquireSRWLockExclusive(&g_lock); } static void unlock(void) { ReleaseSRWLockExclusive(&g_lock); }
#endif

/* ---------------------------------------------------------------- owners of entities without an item slot (flame pieces) */
#define OWN_N  4096                          /* ring: the oldest goes first */
#define IDX_N  0x20000                       /* by entity id (four id pools) */
typedef struct { uint8_t *e; const void *def; uint32_t id; int init; uint8_t rec[REC_SIZE] __attribute__((aligned(16))); } own_t;
static own_t g_own[OWN_N];
static uint16_t g_idx[IDX_N];                /* ring slot + 1 */
static uint32_t g_next;
static own_t *own_get(const uint8_t *e)
{
    uint32_t id = *(const uint32_t *)(e + OFF_ID);
    uint32_t k = g_idx[id & (IDX_N - 1)];
    if (!k) return NULL;
    own_t *o = &g_own[k - 1];
    return (o->e == e && o->id == id && o->def == *(const void *const *)(e + OFF_DEF)) ? o : NULL;
}
static void own_drop(const uint8_t *e) { own_t *o = own_get(e); if (o) o->e = NULL; }
static own_t *own_new(uint8_t *e)
{
    uint32_t id = *(const uint32_t *)(e + OFF_ID), s = g_next++ % OWN_N;
    own_t *o = &g_own[s];
    if (o->e && g_idx[o->id & (IDX_N - 1)] == s + 1) g_idx[o->id & (IDX_N - 1)] = 0;
    if (!o->init) { e_ctor(o->rec); o->init = 1; }
    o->e = e; o->id = id; o->def = *(const void *const *)(e + OFF_DEF);
    g_idx[id & (IDX_N - 1)] = (uint16_t)(s + 1);
    return o;
}

/* the entity's stuff extender if it holds an item (then the engine reads the owner from it), else NULL */
static uint8_t *item_ext(const uint8_t *e)
{
    if (!(*(const uint32_t *)(e + OFF_KIND) & 1)) return NULL;
    const uint8_t *blk = *(const uint8_t *const *)(e + OFF_EXT);
    uint8_t *x = blk ? *(uint8_t *const *)(blk + 0x20) : NULL;
    if (!x || *(const void *const *)x != g_stuffVt || !*(const void *const *)(x + EXT_ITEM)) return NULL;
    return x;
}
/* the owner an entity carries itself, NULL if none */
static uint8_t *carried(const uint8_t *e)
{
    uint8_t *x = item_ext(e);
    if (x) return x[EXT_REC + REC_PLAYER] < NPLAYERS ? x + EXT_REC : NULL;
    own_t *o = own_get(e);
    return o ? o->rec : NULL;
}
/* who a script's own entity acts for: *rec = a ready record, or *actor = a unit to make one from. 0 = nobody */
static int resolve(uint8_t *n, uint8_t **rec, uint8_t **actor)
{
    *rec = *actor = NULL;
    for (int i = 0; n && i < 6; i++) {
        uint32_t k = *(const uint32_t *)(n + OFF_KIND);
        if (k & 2) {                                              /* a unit, or a contactor ({actor}) that carries an owner */
            if ((*rec = carried(n))) return 1;
            if (n[OFF_PLAYER] < NPLAYERS) { *actor = n; return 1; }
            return 0;
        }
        if (k & 1) {                                              /* carried things first ask their holder: a gun's own record is old */
            const uint8_t *lk = *(const uint8_t *const *)(n + OFF_LINK);
            uint8_t *h = lk ? *(uint8_t *const *)(lk + 8) : NULL;
            if (h) { n = h; continue; }
        }
        return (*rec = carried(n)) != NULL;
    }
    return 0;
}

/* ---------------------------------------------------------------- hooks */
static unsigned st_slot, st_table, st_none, st_used;
static const char *act_name(const void *act, char *buf, size_t cap)
{
    size_t n; const char *s = str_get((const uint8_t *)act + ACT_NAME, &n);
    if (n >= cap) n = cap - 1;
    memcpy(buf, s, n); buf[n] = 0;
    return buf;
}

HOOK void *hk_dtor(void *self, uint64_t flags)
{
    lock(); mark_clear(self); unlock();
    return o_dtor(self, flags);
}
HOOK uint64_t hk_read(void *self, void *reader, void *a3, void *a4)
{
    tls_t *t = tls(); void *pr = t->reading; int pw = t->word_owner;
    lock(); mark_clear(self); unlock();                           /* a freed action's address can come back */
    t->reading = self; t->word_owner = 0;
    uint64_t r = o_read(self, reader, a3, a4);
    t->reading = pr; t->word_owner = pw;
    return r;
}
HOOK uint8_t *hk_word(void *reader, uint64_t flag)
{
    uint8_t *s = o_word(reader, flag);
    size_t n; const char *p = s ? str_get(s, &n) : NULL;
    tls()->word_owner = p && n == sizeof SO_WORD - 1 && !memcmp(p, SO_WORD, n);
    return s;
}
HOOK uint64_t hk_err(const char *file, uint64_t line, const char *text, uint64_t code)
{
    tls_t *t = tls();
    if (!t->word_owner || !t->reading) return o_err(file, line, text, code);
    t->word_owner = 0;
    lock(); int ok = mark_set(t->reading); unlock();
    if (!ok && g_warns++ < 5) logf_("WARNING: out of memory for the list of \"" SO_WORD "\" spawns (%u so far): this one is not owned", g_marks);
    return 0;
}
HOOK uint64_t hk_exec(void *self, void **ctx, void *a3, void *a4)
{
    tls_t *t = tls(); void *pe = t->exec; uint8_t *ps = t->self;   /* a spawn's block can spawn again */
    lock(); int m = mark_find(self) >= 0; unlock();
    t->exec = m ? self : NULL; t->self = m && ctx ? (uint8_t *)ctx[0] : NULL;
    uint64_t r = o_exec(self, ctx, a3, a4);
    t->exec = pe; t->self = ps;
    return r;
}
static void give_owner(const void *act, uint8_t *e, uint8_t *self)
{
    char nm[64]; uint8_t *rec, *actor; const char *how;
    if (!(*(const uint32_t *)(e + OFF_KIND) & 1)) return;          /* a pure effect: touches nothing */
    if (!self || !resolve(self, &rec, &actor)) {
        st_none++;
        if (cfg_log && g_warns < 20) { g_warns++; logf_("no owner: \"%s\" was spawned by an entity that belongs to nobody", act_name(act, nm, sizeof nm)); }
        return;
    }
    uint8_t *x = item_ext(e), *dst;
    if (x) { dst = x + EXT_REC; how = "item slot"; st_slot++; }
    else   { dst = own_new(e)->rec; how = "table"; st_table++; }
    if (rec) { if (rec != dst) e_copy(dst, rec); } else e_fill(dst, actor);
    if (g_lines < cfg_log) {
        if (!g_lines++) logf_("\"" SO_WORD "\" spawns in the loaded scripts: %u", g_marks);
        size_t n; const char *s = str_get(dst + 0x80, &n);
        logf_("owned: \"%s\" -> player %d, %.*s (%s%s)", act_name(act, nm, sizeof nm), dst[REC_PLAYER], (int)(n > 60 ? 60 : n), s, how, rec ? ", passed on" : "");
    }
}
HOOK uint8_t *hk_create(uint8_t *desc)
{
    tls_t *t = tls(); void *act = t->exec; uint8_t *self = t->self;
    uint8_t *e = o_create(desc);
    if (!e) return e;
    lock();
    own_drop(e);                                                  /* a reused address + id never keeps the old entity's owner */
    if (act) give_owner(act, e, self);
    unlock();
    return e;
}
HOOK uint8_t *hk_source(uint8_t *rec, uint8_t *ent)
{
    if (ent && !item_ext(ent)) {
        lock();
        own_t *o = own_get(ent);
        if (o) {
            e_copy(rec, o->rec);
            if (!st_used++ && cfg_log) logf_("first contact by a table-owned entity: player %d", o->rec[REC_PLAYER]);
        }
        unlock();
        if (o) return rec;
    }
    return o_source(rec, ent);
}

/* ---------------------------------------------------------------- finders (raw PE, no windows headers) */
typedef struct { uint8_t *base; uint32_t size; uint8_t *lo, *hi, *pd, *pde; uint64_t pref; } img_t;
typedef struct {
    void **vt; uint8_t *dtor, *read, *exec, *source, *wordsite, *errsite, *createsite;
    uint8_t *word, *err, *create, *ctor, *copy, *fill; void **stuff;
} sites_t;
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *calltgt(uint8_t *p) { return p + 5 + (int32_t)rd32(p + 1); }
static int img_open(img_t *im, uint8_t *base)
{
    uint8_t *nt = base + rd32(base + 0x3C);
    if (rd32(nt) != 0x4550) return 0;
    memset(im, 0, sizeof *im);
    im->base = base; im->size = rd32(nt + 0x18 + 0x38); memcpy(&im->pref, nt + 0x18 + 0x18, 8);
    im->pd = base + rd32(nt + 0x18 + 0x88); im->pde = im->pd + rd32(nt + 0x18 + 0x8C);
    int n = nt[6] | nt[7] << 8; uint8_t *s = nt + 0x18 + (nt[0x14] | nt[0x15] << 8);
    for (int i = 0; i < n; i++, s += 40)
        if (!memcmp(s, ".text\0", 6)) { im->lo = base + rd32(s + 12); im->hi = im->lo + rd32(s + 8); }
    return im->lo != NULL;
}
static uint8_t *fixp(img_t *im, uint64_t x) { return (x - im->pref < im->size) ? im->base + (x - im->pref) : (uint8_t *)(uintptr_t)x; }
static int in_text(img_t *im, const uint8_t *p) { return p >= im->lo && p < im->hi; }
/* end of the function that starts at f: its unwind entry plus the chained parts right after it */
static uint8_t *func_end(img_t *im, uint8_t *f)
{
    uint32_t want = (uint32_t)(f - im->base), end = 0;
    for (uint8_t *p = im->pd; p + 12 <= im->pde; p += 12) {
        uint32_t b = rd32(p), e = rd32(p + 4), u = rd32(p + 8);
        if (!b || b < want) continue;
        if (b == want) { end = e; continue; }
        if (!end || b != end) break;
        const uint8_t *ui = im->base + u;
        if (!((ui[0] >> 3) & 4)) break;
        end = e;
    }
    return end ? im->base + end : NULL;
}
static void **vtable(img_t *im, const char *name)
{
    size_t n = strlen(name) + 1; uint8_t *td = NULL, *end = im->base + im->size;
    for (uint8_t *p = im->hi; p + n <= end; p++) if (*p == '.' && !memcmp(p, name, n)) { td = p - 0x10; break; }
    if (!td) return NULL;
    uint32_t tdr = (uint32_t)(td - im->base);
    uint8_t *lo = (uint8_t *)(((uintptr_t)im->hi + 0xFFF) & ~(uintptr_t)0xFFF);
    for (uint8_t *p = lo; p + 24 <= end; p += 4) {
        const uint32_t *c = (const uint32_t *)p;
        if (c[0] != 1 || c[1] || c[3] != tdr || c[5] != (uint32_t)(p - im->base)) continue;
        uint64_t v1 = (uint64_t)(uintptr_t)p, v2 = (uint64_t)(p - im->base) + im->pref;
        for (uint8_t *q = lo; q + 16 <= end; q += 8) if (*(uint64_t *)q == v1 || *(uint64_t *)q == v2) return (void **)(q + 8);
    }
    return NULL;
}
static uint8_t *next_call(uint8_t *p, uint8_t *end) { for (; p + 5 <= end; p++) if (*p == 0xE8) return p; return NULL; }

static const char *find_all(uint8_t *base, sites_t *s)
{
    img_t im; memset(s, 0, sizeof *s);
    if (!img_open(&im, base)) return "no .text section";
    if (!(s->vt = vtable(&im, ".?AUeAction_Spawn@Interaction@@"))) return "eAction_Spawn vtable not found";
    if (!(s->stuff = vtable(&im, ".?AVeStuffExtender@Entity@@"))) return "eStuffExtender vtable not found";
    s->dtor = fixp(&im, (uint64_t)(uintptr_t)s->vt[0]);
    s->exec = fixp(&im, (uint64_t)(uintptr_t)s->vt[1]); s->read = fixp(&im, (uint64_t)(uintptr_t)s->vt[5]);
    if (!in_text(&im, s->dtor) || !in_text(&im, s->exec) || !in_text(&im, s->read)) return "spawn vtable slots 0 / 1 / 5 not in .text (already hooked?)";
    /* slot 0 = a deleting destructor: test bl,1 ; je ; mov edx,size ; mov rcx,rdi ; call delete */
    static const uint8_t DD[] = { 0xF6, 0xC3, 0x01, 0x74, 0x0D, 0xBA };
    int dd = 0; for (uint8_t *p = s->dtor; p < s->dtor + 0x60; p++) if (!memcmp(p, DD, sizeof DD)) dd = 1;
    if (!dd) return "spawn vtable slot 0 is not the destructor";
    uint8_t *re = func_end(&im, s->read), *xe = func_end(&im, s->exec);
    if (!re || !xe) return "spawn Read / Execute extent not found";
    /* Read: exactly one script error (mov r9d,0BAD0001h ... call) and one word read (mov dl,1 ; mov rcx,r12 ... call) */
    static const uint8_t BAD[] = { 0x41, 0xB9, 0x01, 0x00, 0xAD, 0x0B }, WRD[] = { 0xB2, 0x01, 0x49, 0x8B, 0xCC };
    int n = 0;
    for (uint8_t *p = s->read; p + 0x20 < re; p++) if (!memcmp(p, BAD, sizeof BAD)) { n++;
        /* mov r9d ; lea r8,[text] ; mov edx,line ; lea rcx,[file] ; call */
        if (p[6] != 0x4C || p[7] != 0x8D || p[8] != 0x05 || p[13] != 0xBA || p[18] != 0x48 || p[19] != 0x8D || p[20] != 0x0D || p[25] != 0xE8) return "spawn Read error call shape";
        if (memcmp(p + 13 + (int32_t)rd32(p + 9), "invalid parameter", 18)) return "spawn Read error text";
        s->errsite = p + 25; }
    if (n != 1) return "spawn Read error call not found once";
    n = 0;
    for (uint8_t *p = s->read; p + 0x20 < re; p++) if (!memcmp(p, WRD, sizeof WRD)) { n++;
        uint8_t *q = p + sizeof WRD;
        if (q[0] == 0x48 && (q[1] & 0xF8) == 0xB8) q += 10;        /* movabs between them in the game / server */
        if (*q != 0xE8) return "spawn Read word call shape";
        s->wordsite = q; }
    if (n != 1) return "spawn Read word call not found once";
    s->err = calltgt(s->errsite); s->word = calltgt(s->wordsite);
    /* Execute: call create ; mov reg,rax ; test rax,rax, create = a jmp to the shared entity create */
    n = 0;
    for (uint8_t *p = s->exec; p + 16 < xe; p++) {
        if (p[0] != 0xE8 || (p[5] != 0x48 && p[5] != 0x4C) || p[6] != 0x8B || (p[7] & 0xC7) != 0xC0 || p[8] != 0x48 || p[9] != 0x85 || p[10] != 0xC0) continue;
        uint8_t *t = calltgt(p);
        if (!in_text(&im, t) || t[0] != 0xE9) continue;
        n++; s->createsite = p; s->create = t;
    }
    if (n != 1) return "spawn Execute create call not found once";
    /* SourceOf: ext block +0x578 / +0x20, item +0x88, record lea rdx,[rax+0A8h], call copy ; then the actor test and call fill */
    static const uint8_t E1[] = { 0x48, 0x8B, 0x82, 0x78, 0x05, 0x00, 0x00 }, IT[] = { 0x48, 0x83, 0xB8, 0x88, 0x00, 0x00, 0x00, 0x00 },
                         RC[] = { 0x48, 0x8D, 0x90, 0xA8, 0x00, 0x00, 0x00 }, HD[] = { 0x48, 0x89, 0x5C, 0x24, 0x08 };
    n = 0;
    for (uint8_t *p = im.lo; p + 0x40 < im.hi; p++) {
        if (memcmp(p, E1, sizeof E1)) continue;
        uint8_t *f = NULL;
        for (uint8_t *q = p; q > p - 0x30 && q > im.lo + 1; q--) if (!((q - im.base) & 15) && !memcmp(q, HD, sizeof HD)) { f = q; break; }
        uint8_t *fe = f ? func_end(&im, f) : NULL;
        if (!fe || fe - f > 0x200) continue;
        uint8_t *it = NULL, *rc = NULL, *ac = NULL, *c;
        for (uint8_t *q = p; q + 8 < fe; q++) {
            if (!it && !memcmp(q, IT, sizeof IT)) it = q;
            if (!rc && !memcmp(q, RC, sizeof RC)) rc = q;
            if (!ac && q[0] == 0xF6 && q[1] == 0x43 && q[2] == 0x30 && q[3] == 0x02) ac = q;    /* test byte [rbx+30h],2 */
        }
        if (!it || !rc || !ac) continue;
        if (!(c = next_call(rc, fe)) || c - rc > 16) continue;
        uint8_t *copy = calltgt(c);
        if (!(c = next_call(ac + 4, fe)) || c - ac > 32) continue;
        uint8_t *fill = calltgt(c);
        if (!in_text(&im, copy) || !in_text(&im, fill)) continue;
        n++; s->source = f; s->copy = copy; s->fill = fill;
    }
    if (n != 1) return n ? "damage source lookup not unique" : "damage source lookup not found";
    /* fill: player [actor+0DA8h] -> [rec+10h] */
    static const uint8_t PL[] = { 0x0F, 0xB6, 0x87, 0xA8, 0x0D, 0x00, 0x00, 0x88, 0x43, 0x10 };
    n = 0; for (uint8_t *p = s->fill; p < s->fill + 0x40; p++) if (!memcmp(p, PL, sizeof PL)) n = 1;
    if (!n) return "damage source fill not recognised";
    /* record ctor: mov byte [rcx+10h],0FFh near the entry, name capacity 15 at +98h */
    static const uint8_t CF[] = { 0xC6, 0x41, 0x10, 0xFF }, CP[] = { 0x48, 0xC7, 0x83, 0x98, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00 };
    for (uint8_t *p = im.lo + 0x40; p + 0x60 < im.hi && !s->ctor; p++) {
        if (memcmp(p, CF, sizeof CF)) continue;
        for (uint8_t *q = p; q < p + 0x40; q++) if (!memcmp(q, CP, sizeof CP)) {
            uint8_t *f = (uint8_t *)((uintptr_t)p - ((uintptr_t)(p - im.base) & 15));
            for (; f > p - 0x30; f -= 16) if (f[-1] == 0xCC && f[0] == 0x48 && f[1] == 0x89 && f[2] == 0x5C) { s->ctor = f; break; }
            break;
        }
    }
    if (!s->ctor) return "damage source ctor not found";
    return NULL;
}

/* ---------------------------------------------------------------- patching */
static void put_abs(uint8_t *p, const void *to) { p[0] = 0xFF; p[1] = 0x25; memset(p + 2, 0, 4); memcpy(p + 6, &to, 8); }
static void put_rel(uint8_t *site, uint8_t op, const uint8_t *to) { int32_t d = (int32_t)(to - (site + 5)); site[0] = op; memcpy(site + 1, &d, 4); }
static int near_ok(const uint8_t *a, const uint8_t *b) { int64_t d = a - b; return d > -0x7FFF0000ll && d < 0x7FFF0000ll; }
/* page: 0x00 word, 0x10 err, 0x20 create, 0x30 source, 0x40 source trampoline. The code pages must be writable now. */
static void patch(const sites_t *s, uint8_t *page)
{
    o_dtor = (dtor_fn)s->dtor; o_exec = (exec_fn)s->exec; o_read = (read_fn)s->read; o_word = (word_fn)s->word; o_err = (err_fn)s->err; o_create = (create_fn)s->create;
    e_ctor = (ctor_fn)s->ctor; e_copy = (copy_fn)s->copy; e_fill = (fill_fn)s->fill; g_stuffVt = s->stuff;
    put_abs(page, (void *)hk_word); put_abs(page + 0x10, (void *)hk_err); put_abs(page + 0x20, (void *)hk_create); put_abs(page + 0x30, (void *)hk_source);
    memcpy(page + 0x40, s->source, 5); put_abs(page + 0x45, s->source + 5);
    o_source = (source_fn)(page + 0x40);
    put_rel(s->wordsite, 0xE8, page); put_rel(s->errsite, 0xE8, page + 0x10); put_rel(s->createsite, 0xE8, page + 0x20);
    put_rel(s->source, 0xE9, page + 0x30);
    s->vt[0] = (void *)hk_dtor; s->vt[1] = (void *)hk_exec; s->vt[5] = (void *)hk_read;
}

#ifndef SO_TEST
static uint8_t *near_page(uint8_t *at)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, a = (uintptr_t)at & ~(g - 1);
    for (uintptr_t d = g; d < 0x70000000; d += g) {
        for (int k = 0; k < 2; k++) {
            uintptr_t t = k ? a + d : a - d;
            if (!k && a < d + 0x10000) continue;
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery((void *)t, &mi, sizeof mi) || mi.State != MEM_FREE) continue;
            void *p = VirtualAlloc((void *)t, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p) return (uint8_t *)p;
        }
    }
    return NULL;
}
static void install(void)
{
    uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
    if (!cfg_enabled) { logf_("[GEM SpawnOwner %s] Enabled=0: the word \"" SO_WORD "\" is a script error again", SO_VERSION); return; }
    static sites_t s;
    const char *err = find_all(base, &s);
    if (err) { logf_("[GEM SpawnOwner %s] NOT installed: %s", SO_VERSION, err); return; }
    if (memcmp(s.source, "\x48\x89\x5C\x24\x08", 5)) { logf_("[GEM SpawnOwner %s] NOT installed: damage source lookup already hooked", SO_VERSION); return; }
    uint8_t *page = near_page(s.exec);
    if (!page || !near_ok(page, s.source) || !near_ok(page, s.exec)) { logf_("[GEM SpawnOwner %s] NOT installed: no memory near the exe", SO_VERSION); return; }
    g_tlsi = TlsAlloc();
    if (g_tlsi == TLS_OUT_OF_INDEXES) { logf_("[GEM SpawnOwner %s] NOT installed: no thread slot", SO_VERSION); return; }
    uint8_t *at[5] = { s.wordsite, s.errsite, s.createsite, s.source, (uint8_t *)&s.vt[0] }; SIZE_T len[5] = { 5, 5, 5, 5, 48 };
    DWORD old[5];
    /* call sites can share a page: unlock one by one, restore in reverse */
    for (int i = 0; i < 5; i++) if (!VirtualProtect(at[i], len[i], i < 4 ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &old[i])) {
        while (--i >= 0) { DWORD t; VirtualProtect(at[i], len[i], old[i], &t); }
        logf_("[GEM SpawnOwner %s] NOT installed: code pages locked", SO_VERSION); return;
    }
    patch(&s, page);
    DWORD t; VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &t);
    for (int i = 4; i >= 0; i--) VirtualProtect(at[i], len[i], old[i], &t);
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
#define R(p) (unsigned long long)((uint8_t *)(p) - base)
    logf_("[GEM SpawnOwner %s] installed: {spawn .. " SO_WORD "} | Read exe+0x%llX, Execute exe+0x%llX, create call exe+0x%llX, source lookup exe+0x%llX, copy 0x%llX, fill 0x%llX, ctor 0x%llX",
          SO_VERSION, R(s.read), R(s.exec), R(s.createsite), R(s.source), R(s.copy), R(s.fill), R(s.ctor));
}
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        char path[MAX_PATH], ini[MAX_PATH + 16], exe[MAX_PATH], *nm;
        DWORD n = GetModuleFileNameA(inst, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH - 16) return TRUE;
        char *dot = strrchr(path, '.'); if (dot) *dot = 0;
        GetModuleFileNameA(NULL, exe, MAX_PATH); exe[MAX_PATH - 1] = 0;
        nm = strrchr(exe, '\\'); nm = nm ? nm + 1 : exe;
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_ed") ? "_editor" : (strstr(nm, "_server") ? "_server" : ""));
        cfg_enabled = GetPrivateProfileIntA("SpawnOwner", "Enabled", 1, ini);
        cfg_log = GetPrivateProfileIntA("SpawnOwner", "Log", 40, ini);
        install();
    } else if (reason == DLL_THREAD_DETACH && g_tlsi != TLS_OUT_OF_INDEXES) {
        void *t = TlsGetValue(g_tlsi);
        if (t) { HeapFree(GetProcessHeap(), 0, t); TlsSetValue(g_tlsi, NULL); }
    }
    return TRUE;
}
#else
#include "../tests/so_test.h"
#endif
