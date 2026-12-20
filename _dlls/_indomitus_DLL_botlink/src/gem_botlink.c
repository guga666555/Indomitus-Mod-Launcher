/* GEM BotLink 0.1.1 - extra commands for the bot Lua of Call to Arms: Gates of Hell (GEM 2, 1.069)
 *
 * 0.1.1 (Dec 12 2026, port to 1.069): every finder re-checked on game + server 1.069 (unchanged code, new addresses:
 *   IsSquadTagged exe+0x543770 / server 0x35BAF0). The hook no longer overwrites the function's first bytes: the one
 *   'lea rcx,[impl]' of the BotApi Lua registration (game exe+0x53128E) is repointed to a jmp on a page near the exe,
 *   as GEM CampaignLink does for GetVar in the same block. Orders: the first order a unit gets from a command is given
 *   with AddOrder flags 5 (cancel the queue, act now; ini OrderFlags), the move behind its own movement change with
 *   flags 1, as GEM Melee does. @follow re-orders only when the goal moved FollowRepath units or FollowRepathSeconds
 *   passed (the Lua escort sends follow every 4 s). Every order command logs the first unit's order queue length.
 *   Vehicle brain: eActor::AddOrder itself reads the brain at actor+0xDC8 (game exe+0x8047D3), so vehicles have it too.
 *
 * The bot Lua (script\multiplayer\modes\*.lua) can only order CaptureFlag / SeekAndDestroy and can only
 * READ squad tags. This dll gives it a command channel through the one call it already has:
 *
 *     BotApi.Scene:IsSquadTagged(squad, "@<command> <args>")
 *
 * A tag text that starts with '@' is a command for that squad; anything else goes to the engine unchanged.
 * Without the dll the same call just returns false (no unit carries a tag named "@..."), so Lua can test
 * for the dll with "@ping" and fall back.
 *
 *   @ping                    true (dll present, squad exists)
 *   @tag+ a b c              add entity tags a, b, c to every unit of the squad (lowercased)
 *   @tag- a b c              remove them
 *   @move X Y [mode]         move order to map position X Y (engine units, 20 = 1 m)
 *   @follow ID [dist] [mode] move to squad ID's position; inside dist (default 300) nothing is ordered
 *   @near ID dist            true when this squad's leader is within dist of squad ID's leader (no order)
 *   @speed mode              movement mode only (humans): 1 walk, 2 run, 3 fastest
 *   @stop                    drop the units' current orders
 *   @stop foot               the same, but not for a squad riding a vehicle (a loaded transport is not parked)
 *                            0.1.3: on foot = every man of the squad drops his orders, not the leader alone
 * 0.2.0 scene tests (no order; R in engine units from the squad leader; N defaults to 1):
 *   @enemy R [N]             true when at least N living enemy units are within R (@enemyinf men, @enemyveh vehicles)
 *   @friend R [N]            the same for the bot's own units outside this squad (@friendinf, @friendveh)
 *   @units N                 true when the squad still has at least N units
 *   @mark                    remember where the squad stands now (Lua sends it at spawn)
 *   @home [mode]             move back to the marked place; false without a mark or within 200 of it
 *
 * Engine (found at runtime; game 1.069 addresses for reference, the editor has no bot API):
 *   BotApi Scene::IsSquadTagged(this, int squadId, std::string *tag) exe+0x543770 (server 0x35BAF0), reached
 *     from the lea next to the "IsSquadTagged" name in the Lua registration (its 15-byte prologue
 *     mov rax,rsp; mov [rax+8],rbx; mov [rax+18h],rbp; mov [rax+20h],rsi is checked, not patched).
 *   FindSquad(int *id) exe+0x948020: squad list global, id at squad+0x78, unit pointers squad+0x80..+0x88,
 *     squad+0xA8 = the entity the engine orders for the whole squad (CaptureFlag / SeekAndDestroy order only that
 *                  one when it is set): the vehicle of a mounted squad, or the LEADER of a squad on foot (seen in
 *                  game Dec 12 2026: set on plain infantry squads). Vehicle or man = its kind byte.
 *   Tags: the {tags add|remove} action's own functions (same derivation as GEM TeamTags / BreedTags).
 *   Orders (same as GEM MeleeStance): MakeMove(xy, 0) = Order::eMoveTask (the "Moving to zero bug!" function),
 *     word order+0x18 = 4, eMovementChange(pose -1, mode, wait 0), eActor::AddOrder(actor, order, {1, stamp}),
 *     brain = entity+0xDC8, brain vt+0x98 (0x707) drops the unit's orders. Entity position +0x74 / +0x78,
 *     byte +0x30 bit 4 = human, dword +0x1C0 bit 28 = linked (crew / passenger).
 * Everything runs inside the bot's own Lua call, i.e. where CaptureFlag would run: only the machine that
 * runs the bot (host / dedicated server) acts on it.
 *
 * Build: build.bat      Offline finder + parser test: build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

#define BL_VERSION "0.2.1"
#define BL_SECT    "BotLink"

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;

/* ---------------------------------------------------------------- config */
static int   cfg_enabled = 1, cfg_log = 1, cfg_drop = 1, cfg_tags = 1, cfg_orders = 1, cfg_flags = 5, cfg_repath_s = 20, cfg_queries = 1;
static float cfg_follow = 300.0f, cfg_repath = 200.0f;

/* ---------------------------------------------------------------- log */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (g_lines > 4000) return;
#ifndef BL_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
    FILE *out = g_log;
#else
    FILE *out = stdout;
#endif
    va_list ap; va_start(ap, fmt);
    vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
    va_end(ap);
    g_lines++;
}

/* ---------------------------------------------------------------- PE helpers */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base, *g_end;
static RUNTIME_FUNCTION *g_rf;
static size_t g_nrf;

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = g_data.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
    }
    g_end = base + nt->OptionalHeader.SizeOfImage;
    IMAGE_DATA_DIRECTORY *d = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    g_rf = (RUNTIME_FUNCTION *)(base + d->VirtualAddress); g_nrf = d->Size / sizeof *g_rf;
    return g_text.p && g_rdata.p && g_data.p && d->VirtualAddress;
}
static int in_text(const void *a)  { return (uint8_t *)a >= g_text.p  && (uint8_t *)a < g_text.p + g_text.n; }
static int in_rdata(const void *a) { return (uint8_t *)a >= g_rdata.p && (uint8_t *)a < g_rdata.p + g_rdata.n; }
#define OFF(a) ((unsigned long long)((a) ? (uint8_t *)(a) - g_base : 0))

static uint8_t *find_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    const uint8_t *q = pat;
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == q[0] && !memcmp(p + i, q, m)) return p + i;
    return NULL;
}
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

static uint8_t *next_call(uint8_t *p, size_t window, uint8_t **site)
{
    for (size_t i = 0; i < window; i++)
        if (p[i] == 0xE8) {
            uint8_t *t = rel32(p + i, 5);
            if (in_text(t)) { if (site) *site = p + i; return t; }
        }
    return NULL;
}
/* k-th 'lea reg,[rip+disp]' in .text whose target == want */
static uint8_t *find_lea_to(const void *want, int which)
{
    int k = 0;
    for (size_t i = 0; i + 7 <= g_text.n; i++) {
        uint8_t *p = g_text.p + i;
        if ((p[0] & 0xF8) != 0x48 || p[1] != 0x8D || (p[2] & 0xC7) != 0x05) continue;
        if (rel32(p, 7) == want && k++ == which) return p;
    }
    return NULL;
}
/* whole string anywhere after .text, starting at a string boundary */
static uint8_t *find_str(const char *s)
{
    size_t m = strlen(s) + 1;
    uint8_t *lo = g_text.p + g_text.n;
    for (uint8_t *p = lo; (p = find_bytes(p, g_end - p, s, m)); p++)
        if (p[-1] == 0) return p;
    return NULL;
}
static uint8_t *func_start(uint8_t *p)
{
    uint32_t rva = (uint32_t)(p - g_base);
    size_t lo = 0, hi = g_nrf;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (rva < g_rf[mid].BeginAddress) hi = mid;
        else if (rva >= g_rf[mid].EndAddress) lo = mid + 1;
        else return g_base + g_rf[mid].BeginAddress;
    }
    return NULL;
}

/* ---------------------------------------------------------------- engine bindings */
typedef uint8_t (*TaggedFn)(void *self, int squad, const MsString *tag);
typedef void   *(*FindSquadFn)(int *id);
typedef void   *(*TcCtorFn)(void *c);
typedef void   *(*TcCopyFn)(void *dst, const void *src);
typedef void    (*TcAllFn)(void *dst, const void *src);
typedef void    (*TcFromStrFn)(void *c, const MsString *s, char sep);
typedef void    (*SetTagsFn)(void *e, const void *c);
typedef void    (*TcDtorFn)(void *c);
typedef void   *(*MkMoveFn)(const float *xy, uint8_t flag);
typedef void   *(*MvChangeFn)(int pose, int mode, uint8_t wait);
typedef void   *(*AddOrderFn)(void *actor, void *order, void *params);
typedef void    (*BrainEventFn)(void *brain, int code);
typedef int     (*RelFn)(const uint8_t *player, const uint8_t *ent, uint8_t flag);   /* 1 = enemy, 2 = same player */

#define TC_SELF_A  0x308
#define TC_SELF_B  0x310
#define TC_VEC_BEG 0x318
#define TC_VEC_END 0x320
#define TC_SIZE    0x330
#define TAG_SIZE   0x60

#define SQ_UNITS_BEG 0x80
#define SQ_UNITS_END 0x88
#define SQ_CARRIER   0xA8
#define ENT_KIND     0x30
#define ENT_POS_X    0x74
#define ENT_POS_Y    0x78
#define ENT_FLAGS    0x1C0
#define ENT_BRAIN    0xDC8
#define BRAIN_EVENT  0x98
#define PROLOGUE     15

static uint32_t     o_tags;
static uint8_t     *f_impl, *g_site_lua;               /* g_site_lua: the registration's lea rcx,[impl] (7 bytes) */
static FindSquadFn  f_findsquad;
static TcCtorFn     f_tcctor;
static TcCopyFn     f_tccopy;
static TcAllFn      f_addall, f_rmall;
static TcFromStrFn  f_fromstr;
static SetTagsFn    f_settags;
static TcDtorFn     f_tcdtor;
static MkMoveFn     f_mkmove;
static MvChangeFn   f_mvchange;
static AddOrderFn   f_addorder;
static volatile uint32_t *g_stamp;
static int          g_can_drop;
static const char  *g_tags_err, *g_orders_err;
/* scene queries (0.2): the actor map BotApi SeekAndDestroy walks and the relation test it calls */
static uint8_t    **g_world;                          /* *g_world + 0x60 = head node of the actor map */
static RelFn        f_rel;
static uint32_t     o_oper, o_owner;                  /* entity: dword with the operatable bit 8, owner player byte */
static const char  *g_scene_err = "not looked for";

static const uint8_t SIG_PROLOGUE[PROLOGUE] = { 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x68, 0x18, 0x48, 0x89, 0x70, 0x20 };

/* Lua registration: lea rcx,[impl] ; mov r8d,1 ; lea rdx,[thunk] ; mov [rax],rcx ; ... ; lea rdx,"IsSquadTagged" */
static const char *find_bot(void)
{
    uint8_t *s = find_str("IsSquadTagged");
    if (!s) return "no bot API in this exe (\"IsSquadTagged\" not found)";
    uint8_t *lea = find_lea_to(s, 0);
    if (!lea) return "IsSquadTagged registration not found";
    uint8_t *impl = NULL, *site = NULL;
    for (uint8_t *p = lea - 0x60; p < lea; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x0D && in_text(rel32(p, 7))) { impl = rel32(p, 7); site = p; }
    if (!impl) return "IsSquadTagged implementation not found";
    if (memcmp(impl, SIG_PROLOGUE, PROLOGUE)) return "IsSquadTagged prologue changed";
    if (find_lea_to(impl, 0) != site || find_lea_to(impl, 1)) return "IsSquadTagged registration is not the only reference";
    static const uint8_t ub[] = { 0x48, 0x8B, 0xB0, 0x80, 0x00, 0x00, 0x00 }, ue[] = { 0x4C, 0x8B, 0xB0, 0x88, 0x00, 0x00, 0x00 };
    if (!find_bytes(impl, 0x60, ub, sizeof ub) || !find_bytes(impl, 0x60, ue, sizeof ue)) return "squad unit list offsets changed";
    uint8_t *fs = next_call(impl + PROLOGUE, 0x30, NULL);
    static const uint8_t idcmp[] = { 0x39, 0x4A, 0x78 };                                     /* cmp [rdx+78h],ecx */
    if (!fs || fs[0] != 0x48 || fs[1] != 0x8B || fs[2] != 0x05 || !find_bytes(fs, 0x30, idcmp, sizeof idcmp)) return "FindSquad not recognised";
    f_impl = impl; g_site_lua = site; f_findsquad = (FindSquadFn)fs;
    return NULL;
}

/* the {tags add|remove} action (GEM TeamTags derivation) */
static const char *find_tags(void)
{
    uint8_t *ctor = NULL; int hits = 0;
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
        if (!in_rdata(str) || !in_text(fn)) continue;
        if (memcmp(str, "tags", 5) || str[-1] != 0) continue;
        ctor = fn; hits++;
    }
    if (hits != 1) return hits ? "tags action entry ambiguous" : "tags action entry not found";
    uint8_t *vt = NULL, *after = NULL;
    for (uint8_t *p = ctor; p < ctor + 0x80; p++)
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && in_rdata(rel32(p, 7))) { vt = rel32(p, 7); after = p + 7; break; }
    if (!vt) return "tags action vtable not found";
    static const uint8_t ctor_sig[] = { 0xC6, 0x81, 0x00, 0x03, 0x00, 0x00, 0x00 };
    uint8_t *cc = next_call(after, 0x20, NULL);
    if (!cc || !find_bytes(cc, 0x20, ctor_sig, sizeof ctor_sig)) return "TagContainer ctor not recognised";
    f_tcctor = (TcCtorFn)cc;
    uint8_t *ev = ((uint8_t **)vt)[1], *p = NULL, *site = NULL;
    if (!in_text(ev)) return "tags action execute not in .text";
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { o_tags = *(uint32_t *)(q + 3); p = q + 7; break; }
    if (!p || o_tags < 0x100 || o_tags > 0x400) return "entity tag container offset not found";
    uint8_t *cp = next_call(p, 0x20, &site);
    if (!cp || !find_bytes(cp, 0x40, ctor_sig, sizeof ctor_sig)) return "TagContainer copy not recognised";
    f_tccopy = (TcCopyFn)cp;
    uint8_t *rmv = NULL; p = NULL;
    for (uint8_t *q = site; q < ev + 0x200 && !p; q++)
        if (q[0] == 0x80 && (q[1] & 0xF8) == 0xB8 && q[6] == 0x00)
            for (uint8_t *j = q + 7; j < q + 0x20; j++)
                if (j[0] == 0x74) { p = j + 2; rmv = j + 2 + (int8_t)j[1]; break; }
    if (!p) return "tags add/remove switch not found";
    static const uint8_t aa_sig[] = { 0x48, 0x8B, 0x9A, 0x18, 0x03, 0x00, 0x00 };
    uint8_t *aa = next_call(p, 0x10, &site);
    if (!aa || !find_bytes(aa, 0x20, aa_sig, sizeof aa_sig)) return "add_all not recognised";
    f_addall = (TcAllFn)aa;
    uint8_t *ra = (rmv && in_text(rmv) && rmv[0] == 0xE8) ? rel32(rmv, 5) : NULL;
    if (!ra || ra == aa || !in_text(ra) || !find_bytes(ra, 0x20, aa_sig, sizeof aa_sig)) return "remove_all not recognised";
    f_rmall = (TcAllFn)ra;
    static const uint8_t lea_rdx[] = { 0x48, 0x8D, 0x54, 0x24, 0x20 }, lea_rcx[] = { 0x48, 0x8D, 0x4C, 0x24, 0x20 };
    p = find_bytes(site + 5, 0x80, lea_rdx, sizeof lea_rdx);
    uint8_t *st = p ? next_call(p + 5, 0x10, &site) : NULL;
    static const uint8_t st_sig[] = { 0xE8, 0x04, 0x00, 0x00 };
    if (!st || !find_bytes(st, 0x30, st_sig, sizeof st_sig)) return "SetTags not recognised";
    f_settags = (SetTagsFn)st;
    p = find_bytes(site + 5, 0x40, lea_rcx, sizeof lea_rcx);
    uint8_t *dt = p ? next_call(p + 5, 0x10, NULL) : NULL;
    static const uint8_t dt_sig[] = { 0x48, 0x81, 0xC1, 0x10, 0x03, 0x00, 0x00 };
    if (!dt || memcmp(dt, dt_sig, sizeof dt_sig)) return "TagContainer dtor not recognised";
    f_tcdtor = (TcDtorFn)dt;
    uint8_t *ps = ((uint8_t **)vt)[5], *fs = NULL;
    if (!in_text(ps)) return "tags action parse not in .text";
    for (uint8_t *q = ps; q < ps + 0x180 && !fs; q++)
        if (q[0] == 0x41 && q[1] == 0xB0 && q[2] == 0x20) fs = next_call(q + 3, 0x10, NULL);
    if (!fs) return "FromString not found";
    int clears = 0;
    for (uint8_t *q = fs; q < fs + 0x40; q++)
        if ((q[0] & 0xFB) == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81 && *(uint32_t *)(q + 3) == TC_VEC_BEG) clears = 1;
    if (!clears) return "FromString not recognised";
    f_fromstr = (TcFromStrFn)fs;
    return NULL;
}

/* move order, movement mode, AddOrder + order stamp, brain event (GEM MeleeStance derivation) */
static const char *find_orders(void)
{
    /* MakeMove: the function holding the "Moving to zero bug!" assert */
    uint8_t *s = find_str("Moving to zero bug!");
    uint8_t *lea = s ? find_lea_to(s, 0) : NULL;
    uint8_t *mm = lea ? func_start(lea) : NULL;
    if (!mm || lea - mm > 0x100 || mm[0] != 0x48 || mm[1] != 0x89 || mm[2] != 0x5C || mm[3] != 0x24) return "MakeMove not found";
    f_mkmove = (MkMoveFn)mm;
    /* MakeAttack = the function with the unique "mov [rbx+0C1h],dil"; its UI call site is followed by
       mov rdx,rax ; lea r8,[rsp+20h] ; mov rcx,r64 ; call AddOrder ; the order stamp is loaded just before */
    static const uint8_t c1_sig[] = { 0x40, 0x88, 0xBB, 0xC1, 0x00, 0x00, 0x00 };
    uint8_t *c1 = find_bytes(g_text.p, g_text.n, c1_sig, sizeof c1_sig);
    if (!c1 || find_bytes(c1 + 1, g_text.p + g_text.n - c1 - 1, c1_sig, sizeof c1_sig)) return "attack order factory not found";
    uint8_t *mkatk = func_start(c1), *site = NULL, *add = NULL;
    if (!mkatk) return "attack order factory has no function entry";
    static const uint8_t add_sig[] = { 0x48, 0x8B, 0xD0, 0x4C, 0x8D, 0x44, 0x24, 0x20, 0x48, 0x8B };
    for (uint8_t *p = g_text.p; p + 24 <= g_text.p + g_text.n; p++) {
        if (*p != 0xE8 || rel32(p, 5) != mkatk) continue;
        uint8_t *q = p + 5; while (*q == 0x90) q++;
        if (memcmp(q, add_sig, sizeof add_sig) || q[11] != 0xE8) continue;
        if (site) return "attack command site not unique";
        site = p; add = rel32(q + 11, 5);
    }
    if (!site || !in_text(add)) return "attack command site not found";
    f_addorder = (AddOrderFn)add;
    uint8_t *stamp = NULL;
    for (uint8_t *p = site - 0x40; p < site; p++)
        if (p[0] == 0x8B && (p[1] & 0xC7) == 0x05 && p[-1] != 0x0F) {
            uint8_t *g = rel32(p, 6);
            if (g >= g_text.p + g_text.n && g < g_end) stamp = g;
        }
    if (!stamp) return "order stamp global not found";
    g_stamp = (volatile uint32_t *)stamp;
    /* eMovementChange factory: every "mov edx,[rax+rdx*4] ; call X" must agree, X allocates 0x48 bytes (optional) */
    static const uint8_t mc_sig[] = { 0x8B, 0x14, 0x90, 0xE8 }, alloc48[] = { 0xB9, 0x48, 0x00, 0x00, 0x00 };
    uint8_t *mc = NULL; int bad = 0;
    for (uint8_t *p = g_text.p; (p = find_bytes(p, g_text.p + g_text.n - p, mc_sig, sizeof mc_sig)); p++) {
        uint8_t *f = rel32(p + 3, 5);
        if (!in_text(f) || !find_bytes(f, 0x60, alloc48, sizeof alloc48)) continue;
        if (mc && mc != f) bad = 1;
        mc = f;
    }
    f_mvchange = bad ? NULL : (MvChangeFn)mc;
    /* brain event 0x707 through vt+0x98 on [human+0xDC8] (Human::CancelInventoryOps) confirms the offsets */
    static const uint8_t ev_sig[] = { 0x48, 0x8B, 0x8A, 0xC8, 0x0D, 0x00, 0x00, 0x48, 0x8B, 0xDA, 0xBA, 0x07, 0x07, 0x00, 0x00,
                                      0x48, 0x8B, 0x01, 0xFF, 0x90, 0x98, 0x00, 0x00, 0x00 };
    g_can_drop = find_bytes(g_text.p, g_text.n, ev_sig, sizeof ev_sig) != NULL;
    return NULL;
}

/* implementation behind a BotApi name: the last lea rcx,[text] in the 0x60 bytes before the lea of the name */
static uint8_t *reg_impl(const char *name)
{
    uint8_t *s = find_str(name);
    uint8_t *lea = s ? find_lea_to(s, 0) : NULL;
    uint8_t *impl = NULL;
    if (!lea) return NULL;
    for (uint8_t *p = lea - 0x60; p < lea; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x0D && in_text(rel32(p, 7))) impl = rel32(p, 7);
    return impl;
}

/* BotApi SeekAndDestroy walks every actor and asks the engine which ones are enemies. The scene queries read the same
   map and call the same test:
     mov rax,[rip+world] ; ... ; mov rbx,[rax+60h] ; mov rbx,[rbx] ; ... ; mov rdx,[rbx+28h] ; mov eax,[rdx+oper] ;
     shr eax,8 ; test al,1 ; ... ; call relation ; cmp eax,1 */
static const char *find_scene(void)
{
    static const uint8_t head[] = { 0x48, 0x8B, 0x58, 0x60 };                 /* mov rbx,[rax+60h] */
    static const uint8_t val[]  = { 0x48, 0x8B, 0x53, 0x28, 0x8B, 0x82 };     /* mov rdx,[rbx+28h] ; mov eax,[rdx+imm32] */
    static const uint8_t bit[]  = { 0xC1, 0xE8, 0x08, 0xA8, 0x01 };           /* shr eax,8 ; test al,1 */
    static const uint8_t mz[]   = { 0x0F, 0xB6, 0x82 };                       /* movzx eax,byte [rdx+imm32] */
    uint8_t *impl = reg_impl("SeekAndDestroy");
    if (!impl) return "SeekAndDestroy registration not found";
    if (next_call(impl, 0x40, NULL) != (uint8_t *)f_findsquad) return "SeekAndDestroy does not start with FindSquad";
    uint8_t *h = find_bytes(impl + 0x40, 0x100, head, sizeof head);
    if (!h) return "actor map walk not found";
    uint8_t *g = NULL;
    for (uint8_t *p = h - 0x40; p < h; p++)
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x05) {
            uint8_t *t = rel32(p, 7);
            if (t >= g_data.p && t < g_data.p + g_data.n) g = t;
        }
    if (!g) return "world pointer not found";
    uint8_t *v = find_bytes(h, 0x60, val, sizeof val);
    if (!v || memcmp(v + 10, bit, sizeof bit)) return "operatable test not found";
    uint32_t oper = *(uint32_t *)(v + 6);
    uint8_t *rel = NULL;
    for (uint8_t *p = v + 15; p < v + 15 + 0x40; p++)
        if (p[0] == 0xE8 && p[5] == 0x83 && p[6] == 0xF8 && p[7] == 0x01 && in_text(rel32(p, 5))) { rel = rel32(p, 5); break; }
    if (!rel) return "relation call not found";
    /* relation(player *, entity, 0): test rdx,rdx ; je ; mov eax,[rdx+oper] ; shr eax,8 ; test al,1 */
    if (rel[0] != 0x48 || rel[1] != 0x85 || rel[2] != 0xD2 || rel[3] != 0x74 || rel[5] != 0x8B || rel[6] != 0x82
        || *(uint32_t *)(rel + 7) != oper || memcmp(rel + 11, bit, sizeof bit)) return "relation function changed";
    uint8_t *m = find_bytes(rel + 16, 0x20, mz, sizeof mz);
    if (!m) return "owner byte not found";
    uint32_t owner = *(uint32_t *)(m + 3);
    if (oper < 0x100 || oper > 0x4000 || owner < 0x100 || owner > 0x4000) return "actor offsets out of range";
    g_world = (uint8_t **)g; f_rel = (RelFn)rel; o_oper = oper; o_owner = owner;
    return NULL;
}

static const char *find_all(uint8_t *base)
{
    f_impl = NULL; g_site_lua = NULL; f_mkmove = NULL; f_mvchange = NULL; f_addorder = NULL; g_stamp = NULL; g_can_drop = 0; o_tags = 0;
    g_world = NULL; f_rel = NULL; o_oper = 0; o_owner = 0;
    if (!get_sections(base)) return "sections not found";
    const char *e = find_bot();
    if (e) return e;
    g_tags_err = find_tags();
    g_orders_err = find_orders();
    g_scene_err = find_scene();
    return NULL;
}

/* ---------------------------------------------------------------- command parser */
enum { C_NONE, C_PING, C_TAGADD, C_TAGDEL, C_MOVE, C_FOLLOW, C_NEAR, C_SPEED, C_STOP, C_COUNT, C_UNITS, C_MARK, C_HOME };
typedef struct { int kind, id, mode, side, what, n; float x, y, dist; char text[200]; } cmd_t;

static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
static void ms_make(MsString *s, char *text)
{
    memset(s, 0, sizeof *s);
    s->size = strlen(text);
    if (s->size < 16) { memcpy(s->u.buf, text, s->size + 1); s->cap = 15; }
    else { s->u.ptr = text; s->cap = s->size; }                          /* read only: the engine copies it */
}

/* numbers after the command word; returns how many were read (max 3) */
static int nums(const char *p, double *v)
{
    int n = 0;
    while (n < 3) {
        char *e;
        while (*p == ' ') p++;
        if (!*p) break;
        double d = strtod(p, &e);
        if (e == p || (*e && *e != ' ')) return -1;
        v[n++] = d; p = e;
    }
    while (*p == ' ') p++;
    return *p ? -1 : n;
}

/* 1 = a command (c filled), 0 = not a command or malformed (c->kind == C_NONE) */
static int parse(const char *t, size_t len, cmd_t *c)
{
    memset(c, 0, sizeof *c);
    c->mode = -1;
    if (len < 2 || len >= sizeof c->text || t[0] != '@') return 0;
    char buf[200]; memcpy(buf, t + 1, len - 1); buf[len - 1] = 0;
    double v[3];
    if (!strcmp(buf, "ping")) { c->kind = C_PING; return 1; }
    if (!strcmp(buf, "stop")) { c->kind = C_STOP; return 1; }
    if (!strcmp(buf, "stop foot")) { c->kind = C_STOP; c->mode = 1; snprintf(c->text, sizeof c->text, "foot"); return 1; }
    if (!strncmp(buf, "tag+", 4) || !strncmp(buf, "tag-", 4)) {
        char *o = c->text; int any = 0;
        for (const char *p = buf + 4; *p; p++) {
            unsigned char ch = (unsigned char)*p;
            if (ch == ' ') { if (o > c->text && o[-1] != ' ') *o++ = ' '; continue; }
            if (!(isalnum(ch) || ch == '_' || ch == '-' || ch == '.')) return 0;      /* tag names only */
            *o++ = (char)tolower(ch); any = 1;
        }
        while (o > c->text && o[-1] == ' ') o--;
        *o = 0;
        if (!any) return 0;
        c->kind = buf[3] == '+' ? C_TAGADD : C_TAGDEL;
        return 1;
    }
    if (!strcmp(buf, "mark")) { c->kind = C_MARK; return 1; }
    if (!strcmp(buf, "home") || !strncmp(buf, "home ", 5)) {
        int n = buf[4] ? nums(buf + 5, v) : 0;
        if (n < 0 || n > 1) return 0;
        if (n == 1) c->mode = (int)v[0];
        snprintf(c->text, sizeof c->text, "%s", buf[4] ? buf + 5 : "");
        c->kind = C_HOME; return 1;
    }
    if (!strncmp(buf, "units ", 6)) {
        if (nums(buf + 6, v) != 1 || v[0] < 1) return 0;
        c->n = (int)v[0];
        snprintf(c->text, sizeof c->text, "%s", buf + 6);
        c->kind = C_UNITS; return 1;
    }
    {   /* @enemy R [N] and its kin */
        static const struct { const char *w; int side, what; } q[] = {
            { "enemyinf ", 1, 1 }, { "enemyveh ", 1, 2 }, { "enemy ", 1, 0 },
            { "friendinf ", 2, 1 }, { "friendveh ", 2, 2 }, { "friend ", 2, 0 } };
        for (int i = 0; i < 6; i++) {
            size_t m = strlen(q[i].w);
            if (strncmp(buf, q[i].w, m)) continue;
            int n = nums(buf + m, v);
            if (n < 1 || n > 2 || v[0] <= 0 || (n == 2 && v[1] < 1)) return 0;
            c->side = q[i].side; c->what = q[i].what; c->dist = (float)v[0]; c->n = n == 2 ? (int)v[1] : 1;
            snprintf(c->text, sizeof c->text, "%s", buf + m);
            c->kind = C_COUNT; return 1;
        }
    }
    if (!strncmp(buf, "move ", 5)) {
        int n = nums(buf + 5, v);
        if (n < 2) return 0;
        c->x = (float)v[0]; c->y = (float)v[1]; if (n == 3) c->mode = (int)v[2];
        snprintf(c->text, sizeof c->text, "%s", buf + 5);
        c->kind = C_MOVE; return 1;
    }
    if (!strncmp(buf, "follow ", 7)) {
        int n = nums(buf + 7, v);
        if (n < 1) return 0;
        c->id = (int)v[0]; c->dist = n >= 2 ? (float)v[1] : -1.0f; if (n == 3) c->mode = (int)v[2];
        snprintf(c->text, sizeof c->text, "%s", buf + 7);
        c->kind = C_FOLLOW; return 1;
    }
    if (!strncmp(buf, "near ", 5)) {
        if (nums(buf + 5, v) != 2) return 0;
        c->id = (int)v[0]; c->dist = (float)v[1];
        snprintf(c->text, sizeof c->text, "%s", buf + 5);
        c->kind = C_NEAR; return 1;
    }
    if (!strncmp(buf, "speed ", 6)) {
        if (nums(buf + 6, v) != 1) return 0;
        c->mode = (int)v[0];
        snprintf(c->text, sizeof c->text, "%s", buf + 6);
        c->kind = C_SPEED; return 1;
    }
    return 0;
}
static int mode_ok(int m) { return m >= 0 && m <= 3; }

/* ---------------------------------------------------------------- squads */
#define MAXU 128
/* units that take orders: the carrier alone when the squad has one, else every unit that is not linked */
static int squad_units(const uint8_t *sq, uint8_t **out, int orders)
{
    int n = 0;
    uint8_t *car = *(uint8_t *const *)(sq + SQ_CARRIER);
    uint8_t **b = *(uint8_t **const *)(sq + SQ_UNITS_BEG), **e = *(uint8_t **const *)(sq + SQ_UNITS_END);
    if (orders && car) { out[0] = car; return 1; }
    if (!b || e < b || (size_t)(e - b) > MAXU - 1) return 0;
    for (; b < e; b++) {
        if (!*b) continue;
        if (orders && ((*(const uint32_t *)(*b + ENT_FLAGS) >> 28) & 1)) continue;
        out[n++] = *b;
    }
    if (!orders && car) {
        int seen = 0;
        for (int i = 0; i < n; i++) if (out[i] == car) seen = 1;
        if (!seen) out[n++] = car;
    }
    return n;
}
/* the squad rides a vehicle: its +0xA8 entity is set and is not a man */
static int squad_mounted(const uint8_t *sq)
{
    const uint8_t *car = *(uint8_t *const *)(sq + SQ_CARRIER);
    return car && !(car[ENT_KIND] & 4);
}
/* units a stop reaches: the vehicle of a mounted squad, else every unit that is not linked (leader included) */
static int squad_stop_units(const uint8_t *sq, uint8_t **out)
{
    uint8_t *car = *(uint8_t *const *)(sq + SQ_CARRIER);
    uint8_t **b = *(uint8_t **const *)(sq + SQ_UNITS_BEG), **e = *(uint8_t **const *)(sq + SQ_UNITS_END);
    int n = 0, seen = 0;
    if (squad_mounted(sq)) { out[0] = car; return 1; }
    if (!b || e < b || (size_t)(e - b) > MAXU - 1) return 0;
    for (; b < e; b++) {
        if (!*b || ((*(const uint32_t *)(*b + ENT_FLAGS) >> 28) & 1)) continue;
        if (*b == car) seen = 1;
        out[n++] = *b;
    }
    if (car && !seen && !((*(const uint32_t *)(car + ENT_FLAGS) >> 28) & 1)) out[n++] = car;
    return n;
}
static const uint8_t *squad_leader(const uint8_t *sq)
{
    uint8_t *u[MAXU];
    return squad_units(sq, u, 1) ? u[0] : NULL;
}
static float dist2(const uint8_t *a, const uint8_t *b)
{
    float dx = *(const float *)(a + ENT_POS_X) - *(const float *)(b + ENT_POS_X);
    float dy = *(const float *)(a + ENT_POS_Y) - *(const float *)(b + ENT_POS_Y);
    return dx * dx + dy * dy;
}

/* ---------------------------------------------------------------- actions */
static unsigned st_cmds, st_tags, st_orders, st_refused, st_bad;

static int container_ok(const uint8_t *c) { return *(const uint8_t *const *)(c + TC_SELF_A) == c && *(const uint8_t *const *)(c + TC_SELF_B) == c; }

static int do_tags(const uint8_t *sq, cmd_t *c)
{
    if (!cfg_tags || g_tags_err) return 0;
    uint8_t *u[MAXU]; int n = squad_units(sq, u, 0);
    if (!n) return 0;
    uint8_t rawa[TC_SIZE + 32], *set = (uint8_t *)(((uintptr_t)rawa + 15) & ~(uintptr_t)15);
    uint8_t rawb[TC_SIZE + 32], *tmp = (uint8_t *)(((uintptr_t)rawb + 15) & ~(uintptr_t)15);
    MsString s; ms_make(&s, c->text);
    f_tcctor(set);
    f_fromstr(set, &s, ' ');
    int done = 0;
    if (container_ok(set))
        for (int i = 0; i < n; i++) {
            uint8_t *ec = u[i] + o_tags;
            if (!container_ok(ec)) continue;
            f_tccopy(tmp, ec);
            if (c->kind == C_TAGADD) f_addall(tmp, set); else f_rmall(tmp, set);
            f_settags(u[i], tmp);
            f_tcdtor(tmp);
            done++;
        }
    f_tcdtor(set);
    st_tags += (unsigned)done;
    return done > 0;
}

static void drop_orders(uint8_t *ent)      /* 0.2.1: DropOrders is for move orders only; @stop always drops */
{
    if (!g_can_drop) return;
    void **brain = *(void ***)(ent + ENT_BRAIN);
    if (!brain || !*brain) return;
    BrainEventFn ev = *(BrainEventFn *)((uint8_t *)*brain + BRAIN_EVENT);
    if (in_text(ev)) ev(brain, 0x707);
}
/* flags: 5 = cancel the unit's queue and act now, 1 = append (dll_dev.md AddOrder rule) */
static int give(uint8_t *ent, void *order, uint32_t flags)
{
    uint32_t params[2] = { flags, *g_stamp };
    if (!order) return 0;
    if (f_addorder(ent, order, params)) { st_orders++; return 1; }
    st_refused++;
    return 0;
}
static int set_mode(uint8_t *ent, int mode, uint32_t flags)
{
    if (!f_mvchange || !mode_ok(mode) || !(ent[ENT_KIND] & 4)) return 0;     /* humans only */
    return give(ent, f_mvchange(-1, mode, 0), flags);
}
/* human brain order queue (GEM Melee front_order layout): active when [brain+0x39C] & 0x1000, count +0x88, else the
   override order at +0xF0. -1 = not a human (vehicle brain layout not read) */
static int queue_len(const uint8_t *ent)
{
    if (!(ent[ENT_KIND] & 4)) return -1;
    const uint8_t *b = *(const uint8_t *const *)(ent + ENT_BRAIN);
    if (!b) return -1;
    if (*(const uint32_t *)(b + 0x39C) & 0x1000) return *(const int32_t *)(b + 0x88);
    return *(void *const *)(b + 0xF0) ? 1 : 0;
}
static int g_qlen = -2;                                                       /* first ordered unit's queue after the last command */
static int do_move(const uint8_t *sq, float x, float y, int mode)
{
    if (!cfg_orders || g_orders_err) return 0;
    if (x * x + y * y < 1.0f) return 0;                                      /* engine asserts "Moving to zero bug!" */
    uint8_t *u[MAXU]; int n = squad_units(sq, u, 1), ok = 0;
    float xy[2] = { x, y };
    for (int i = 0; i < n; i++) {
        uint32_t fl = (uint32_t)cfg_flags;
        if (cfg_drop) drop_orders(u[i]);
        if (set_mode(u[i], mode, fl)) fl = 1;                                /* the move goes behind its own movement change */
        void *o = f_mkmove(xy, 0);
        if (o) *(uint16_t *)((uint8_t *)o + 0x18) = 4;                       /* as Action::e_move does on a click move */
        ok += give(u[i], o, fl);
    }
    if (n) g_qlen = queue_len(u[0]);
    return ok > 0;
}

/* @follow: last goal per squad; the same goal is not ordered again until it moved cfg_repath or cfg_repath_s passed */
#define NFOL 64
typedef struct { int squad; float x, y, d; DWORD tick; } fol_t;     /* d = how far the follower was when it was ordered */
#define FOL_AWAY 100.0f                  /* 0.2.1: this much farther away than then: something else moved it off, order again */
static fol_t g_fol[NFOL];
static int   g_fol_i;
#ifdef BL_TEST
static DWORD t_tick = 1000;
#define NOW() t_tick
#else
#define NOW() GetTickCount()
#endif
static fol_t *fol_of(int squad)
{
    for (int i = 0; i < NFOL; i++) if (g_fol[i].squad == squad && g_fol[i].tick) return &g_fol[i];
    return NULL;
}
static int fol_same(int squad, float x, float y, float d)
{
    fol_t *f = fol_of(squad);
    if (!f) return 0;
    float dx = f->x - x, dy = f->y - y;
    if (d > f->d + FOL_AWAY) return 0;
    return dx * dx + dy * dy < cfg_repath * cfg_repath && (NOW() - f->tick) < (DWORD)cfg_repath_s * 1000u;
}
static void fol_set(int squad, float x, float y, float d)
{
    fol_t *f = fol_of(squad);
    if (!f) { f = &g_fol[g_fol_i]; g_fol_i = (g_fol_i + 1) % NFOL; }
    f->squad = squad; f->x = x; f->y = y; f->d = d; f->tick = NOW() ? NOW() : 1;
}
static void fol_clear(int squad) { fol_t *f = fol_of(squad); if (f) f->tick = 0; }

/* ---------------------------------------------------------------- scene queries (0.2) */
#define WORLD_ACTORS 0x60                /* *g_world + 0x60: head node of the actor map (MSVC std::map<id, entity *>) */
#define NODE_PARENT  0x08
#define NODE_RIGHT   0x10
#define NODE_NIL     0x19
#define NODE_VAL     0x28
#define MAXWALK      20000
#define POSX(e) (*(const float *)((e) + ENT_POS_X))
#define POSY(e) (*(const float *)((e) + ENT_POS_Y))
static unsigned st_queries, st_unread, st_qcount, st_qunits;
static int g_walked;                    /* actors the last scene test walked */
static int ptr_ok(const void *p) { return (uintptr_t)p > 0x10000 && !((uintptr_t)p & 7); }
static int ent_linked(const uint8_t *e) { return (*(const uint32_t *)(e + ENT_FLAGS) >> 28) & 1; }
static int in_squad(const uint8_t *sq, const uint8_t *e)
{
    uint8_t **b = *(uint8_t **const *)(sq + SQ_UNITS_BEG), **en = *(uint8_t **const *)(sq + SQ_UNITS_END);
    if (e == *(uint8_t *const *)(sq + SQ_CARRIER)) return 1;
    if (!b || en < b || (size_t)(en - b) > MAXU - 1) return 0;
    for (; b < en; b++) if (*b == e) return 1;
    return 0;
}
/* Units inside r of the squad's leader. side 1 = enemies of the squad's player (the engine's own relation test),
   2 = the player's own units outside this squad. what 0 = any, 1 = men, 2 = vehicles. Only operatable, unlinked
   units count (no crew, no passengers, no dead). -1 = the scene cannot be read (nothing is guessed). */
static int scene_count(const uint8_t *sq, int side, int what, float r)
{
    if (!cfg_queries || g_scene_err || !g_world || !f_rel) return -1;
    const uint8_t *me = squad_leader(sq);
    if (!me) return -1;
    const uint8_t *w = *g_world;
    if (!ptr_ok(w)) return -1;
    const uint8_t *hd = *(uint8_t *const *)(w + WORLD_ACTORS);
    if (!ptr_ok(hd)) return -1;
    const uint8_t *n = *(uint8_t *const *)hd;                                 /* leftmost node */
    uint8_t pl = me[o_owner];
    float x = POSX(me), y = POSY(me), r2 = r * r;
    int count = 0, i = 0;
    for (; i < MAXWALK && ptr_ok(n) && !n[NODE_NIL]; i++) {
        const uint8_t *e = *(uint8_t *const *)(n + NODE_VAL);
        if (ptr_ok(e) && ((*(const uint32_t *)(e + o_oper) >> 8) & 1) && !ent_linked(e)) {
            int man = (e[ENT_KIND] & 4) != 0;
            if (what == 0 || (what == 1) == man) {
                float dx = POSX(e) - x, dy = POSY(e) - y;
                if (dx * dx + dy * dy <= r2) {
                    int rel = f_rel(&pl, e, 0);
                    if ((side == 1 && rel == 1) || (side == 2 && rel == 2 && !in_squad(sq, e))) count++;
                }
            }
        }
        const uint8_t *rt = *(uint8_t *const *)(n + NODE_RIGHT);              /* in-order successor, as the engine walks it */
        if (!ptr_ok(rt)) return -1;
        if (!rt[NODE_NIL]) {
            n = rt;
            for (int k = 0; k < 64; k++) {
                const uint8_t *l = *(uint8_t *const *)n;
                if (!ptr_ok(l)) return -1;
                if (l[NODE_NIL]) break;
                n = l;
            }
        } else {
            const uint8_t *p = *(uint8_t *const *)(n + NODE_PARENT);
            for (int k = 0; k < 64 && ptr_ok(p) && !p[NODE_NIL] && n == *(uint8_t *const *)(p + NODE_RIGHT); k++) {
                n = p; p = *(uint8_t *const *)(p + NODE_PARENT);
            }
            n = p;
        }
    }
    if (i >= MAXWALK || !ptr_ok(n)) return -1;
    g_walked = i;
    return count;
}

/* @mark / @home: where a squad stood when Lua marked it (its spawn) */
#define NHOME 256
typedef struct { int squad; const uint8_t *sq; float x, y; } home_t;
static home_t g_home[NHOME];
static int    g_home_i;
static home_t *home_of(int squad, const uint8_t *sq)
{
    for (int i = 0; i < NHOME; i++) if (g_home[i].sq == sq && g_home[i].squad == squad) return &g_home[i];
    return NULL;
}
static int home_mark(int squad, const uint8_t *sq)
{
    const uint8_t *me = squad_leader(sq);
    if (!me) return 0;
    float x = POSX(me), y = POSY(me);
    if (x * x + y * y < 1.0f) return 0;
    home_t *h = home_of(squad, sq);
    if (!h) { h = &g_home[g_home_i]; g_home_i = (g_home_i + 1) % NHOME; }
    h->squad = squad; h->sq = sq; h->x = x; h->y = y;
    return 1;
}

static uint8_t run(const uint8_t *sq, cmd_t *c, int squad)
{
    uint8_t r = 0;
    const char *what = "", *note = "";
    g_qlen = -2;
    switch (c->kind) {
    case C_PING: r = 1; what = "ping"; break;
    case C_TAGADD: case C_TAGDEL: r = (uint8_t)do_tags(sq, c); what = c->kind == C_TAGADD ? "tag+" : "tag-"; break;
    case C_MOVE: fol_clear(squad); r = (uint8_t)do_move(sq, c->x, c->y, c->mode); what = "move"; break;
    case C_FOLLOW: case C_NEAR: {
        what = c->kind == C_FOLLOW ? "follow" : "near";
        int id = c->id;
        const uint8_t *other = f_findsquad(&id);
        const uint8_t *me = squad_leader(sq), *him = other ? squad_leader(other) : NULL;
        if (!me || !him) break;
        float d = c->dist >= 0 ? c->dist : cfg_follow;
        int inside = dist2(me, him) <= d * d;
        if (c->kind == C_NEAR) { r = (uint8_t)inside; break; }
        float hx = *(const float *)(him + ENT_POS_X), hy = *(const float *)(him + ENT_POS_Y);
        if (inside) { r = 1; note = " (inside)"; break; }
        float far_ = sqrtf(dist2(me, him));
        if (fol_same(squad, hx, hy, far_)) { r = 1; note = " (same goal: not ordered again)"; break; }
        r = (uint8_t)do_move(sq, hx, hy, c->mode);
        if (r) fol_set(squad, hx, hy, far_);
        break; }
    case C_COUNT: {
        static char nb[60];
        what = c->side == 1 ? (c->what == 1 ? "enemyinf" : c->what == 2 ? "enemyveh" : "enemy")
                            : (c->what == 1 ? "friendinf" : c->what == 2 ? "friendveh" : "friend");
        st_queries++; st_qcount++;
        int n = scene_count(sq, c->side, c->what, c->dist);
        if (n < 0) { note = " (scene not readable)"; st_unread++; break; }
        snprintf(nb, sizeof nb, " (%d inside, %d actors)", n, g_walked);
        note = nb;
        r = n >= c->n;
        break; }
    case C_UNITS: {
        static char nb[40];
        what = "units";
        st_queries++; st_qunits++;
        uint8_t *u[MAXU]; int n = squad_units(sq, u, 0);
        snprintf(nb, sizeof nb, " (%d)", n);
        note = nb;
        r = n >= c->n;
        break; }
    case C_MARK: what = "mark"; r = (uint8_t)home_mark(squad, sq); break;
    case C_HOME: {
        what = "home";
        home_t *h = home_of(squad, sq);
        const uint8_t *me = squad_leader(sq);
        if (!h || !me) { note = " (no mark)"; break; }
        float dx = POSX(me) - h->x, dy = POSY(me) - h->y;
        if (dx * dx + dy * dy <= 200.0f * 200.0f) { note = " (already there)"; break; }
        fol_clear(squad);
        r = (uint8_t)do_move(sq, h->x, h->y, c->mode);
        break; }
    case C_SPEED: {
        what = "speed";
        if (!cfg_orders || g_orders_err) break;
        uint8_t *u[MAXU]; int n = squad_units(sq, u, 1);
        for (int i = 0; i < n; i++) r |= (uint8_t)set_mode(u[i], c->mode, 1);   /* queued behind the running order, as 0.1 */
        if (n) g_qlen = queue_len(u[0]);
        break; }
    case C_STOP: {
        what = "stop";
        fol_clear(squad);
        if (!cfg_orders || g_orders_err || !g_can_drop) break;
        if (c->mode == 1 && squad_mounted(sq)) { note = " (in a vehicle: not stopped)"; break; }
        uint8_t *u[MAXU]; int n = squad_stop_units(sq, u);
        static char nb[40];
        snprintf(nb, sizeof nb, " (%d unit%s%s)", n, n == 1 ? "" : "s", squad_mounted(sq) ? ", vehicle" : "");
        note = nb;
        for (int i = 0; i < n; i++) drop_orders(u[i]);
        if (n) g_qlen = queue_len(u[0]);
        r = n > 0;
        break; }
    }
    st_cmds++;
    /* scene tests: the first 60 of each kind and the first 20 unreadable ones, all of them with Log=2 */
    int quiet = cfg_log < 2 && ((c->kind == C_COUNT && st_qcount > 60 && !(note[1] == 's' && st_unread <= 20))
                                || (c->kind == C_UNITS && st_qunits > 60));
    if (cfg_log && !quiet) {
        char q[24] = "";
        if (g_qlen >= -1) snprintf(q, sizeof q, " queue %d", g_qlen);
        logf_("squad %d @%s %s%s-> %d%s%s (commands %u, tagged %u, orders %u, refused %u)", squad, what,
              c->text, c->text[0] ? " " : "", r, note, g_qlen == -1 ? " queue veh" : q, st_cmds, st_tags, st_orders, st_refused);
    }
    return r;
}

/* ---------------------------------------------------------------- hook */
static TaggedFn g_orig;

static uint8_t hk_tagged(void *self, int squad, const MsString *tag)
{
    if (tag && tag->size >= 2 && tag->size < 200 && tag->cap >= tag->size) {
        const char *t = ms_cstr(tag);
        if (t && t[0] == '@') {
            cmd_t c;
            if (!parse(t, tag->size, &c)) {
                if (cfg_log && st_bad++ < 50) logf_("squad %d: unknown command \"%.80s\"", squad, t);
                return 0;
            }
            int id = squad;
            const uint8_t *sq = f_findsquad(&id);
            return sq ? run(sq, &c, squad) : 0;
        }
    }
    return g_orig(self, squad, tag);
}

static void load_ini(const char *ini)
{
    cfg_enabled = GetPrivateProfileIntA(BL_SECT, "Enabled", 1, ini);
    cfg_log     = GetPrivateProfileIntA(BL_SECT, "Log", 1, ini);
    cfg_tags    = GetPrivateProfileIntA(BL_SECT, "Tags", 1, ini);
    cfg_orders  = GetPrivateProfileIntA(BL_SECT, "Orders", 1, ini);
    cfg_drop    = GetPrivateProfileIntA(BL_SECT, "DropOrders", 1, ini);
    cfg_queries = GetPrivateProfileIntA(BL_SECT, "Queries", 1, ini);
    int d       = GetPrivateProfileIntA(BL_SECT, "FollowDistance", 300, ini);
    if (d >= 20 && d <= 20000) cfg_follow = (float)d;
    int f       = GetPrivateProfileIntA(BL_SECT, "OrderFlags", 5, ini);
    if (f == 1 || f == 5) cfg_flags = f;
    int rp      = GetPrivateProfileIntA(BL_SECT, "FollowRepath", 200, ini);
    if (rp >= 0 && rp <= 20000) cfg_repath = (float)rp;
    int rs      = GetPrivateProfileIntA(BL_SECT, "FollowRepathSeconds", 20, ini);
    if (rs >= 0 && rs <= 600) cfg_repath_s = rs;
}

/* ---------------------------------------------------------------- patch (GEM CampaignLink's way) */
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
static int set_disp(uint8_t *end, uint8_t *to)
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
static uint8_t *g_page;
/* the registration's lea rcx,[impl] -> page: jmp [rip+0] hk_tagged. NULL = patched */
static const char *patch_lua(void)
{
    if (!g_site_lua || rel32(g_site_lua, 7) != f_impl) return "IsSquadTagged registration changed (patched by another dll?)";
    uint8_t *page = alloc_near(g_text.p, g_text.p + g_text.n);
    if (!page) return "no memory near the exe";
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };
    void *t = (void *)hk_tagged;
    memcpy(page, jmp, 6); memcpy(page + 6, &t, 8);
    DWORD old;
    if (!VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old)) { VirtualFree(page, 0, MEM_RELEASE); return "thunk page not executable"; }
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    g_orig = (TaggedFn)f_impl;
    if (!set_disp(g_site_lua + 7, page)) { VirtualFree(page, 0, MEM_RELEASE); return "IsSquadTagged registration not patchable"; }
    g_page = page;
    return NULL;
}

#ifndef BL_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM BotLink %s] NOT installed: %s", BL_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM BotLink %s] Enabled=0: not installed", BL_VERSION); return; }
    if ((err = patch_lua())) { logf_("[GEM BotLink %s] NOT installed: %s", BL_VERSION, err); return; }
    logf_("[GEM BotLink %s] installed | Lua registration exe+0x%llX -> IsSquadTagged exe+0x%llX, FindSquad exe+0x%llX | tags: %s (container +0x%X) | "
          "orders: %s (MakeMove exe+0x%llX, AddOrder exe+0x%llX, stamp exe+0x%llX, movement mode exe+0x%llX, drop orders %s) | "
          "scene: %s (world exe+0x%llX, relation exe+0x%llX, operatable +0x%X, owner +0x%X) | "
          "Tags=%d Orders=%d DropOrders=%d OrderFlags=%d FollowDistance=%.0f FollowRepath=%.0f FollowRepathSeconds=%d Log=%d Queries=%d",
          BL_VERSION, OFF(g_site_lua), OFF(f_impl), OFF(f_findsquad), g_tags_err ? g_tags_err : "ok", o_tags,
          g_orders_err ? g_orders_err : "ok", OFF(f_mkmove), OFF(f_addorder), OFF(g_stamp), OFF(f_mvchange), g_can_drop ? "ok" : "off",
          g_scene_err ? g_scene_err : "ok", OFF(g_world), OFF(f_rel), o_oper, o_owner,
          cfg_tags, cfg_orders, cfg_drop, cfg_flags, cfg_follow, cfg_repath, cfg_repath_s, cfg_log, cfg_queries);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        char path[MAX_PATH], ini[MAX_PATH], exe[MAX_PATH], *nm;
        DWORD n = GetModuleFileNameA(inst, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH - 16) return TRUE;
        char *dot = strrchr(path, '.');
        if (dot) *dot = 0;
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        nm = strrchr(exe, '\\'); nm = nm ? nm + 1 : exe;
        if (_strnicmp(nm, "call_to_arms", 12) || strstr(nm, "workshop")) return TRUE;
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
/* bl_test.exe [exe]: the finders on a mapped exe (engine functions are never called), the parser, and the
   squad / follow logic on fake squads with fake order functions. */
static unsigned t_moves, t_modes, t_drops;
static float t_lastx, t_lasty;
static uint8_t t_order[0x40];
static void *t_mkmove(const float *xy, uint8_t f) { (void)f; t_moves++; t_lastx = xy[0]; t_lasty = xy[1]; return t_order; }
static void *t_mvchange(int pose, int mode, uint8_t w) { (void)pose; (void)mode; (void)w; t_modes++; return t_order; }
static uint32_t t_flags[16]; static int t_nflags;
static void *t_addorder(void *a, void *o, void *p)
{
    (void)a;
    if (t_nflags < 16) t_flags[t_nflags++] = ((uint32_t *)p)[0];
    return (((uint32_t *)p)[0] == 1 || ((uint32_t *)p)[0] == 5) && ((uint32_t *)p)[1] == 77 ? o : NULL;
}
static void t_event(void *b, int code) { (void)b; if (code == 0x707) t_drops++; }
static int t_rel(const uint8_t *pl, const uint8_t *e, uint8_t f)
{
    (void)f;
    if (!((*(const uint32_t *)(e + o_oper) >> 8) & 1)) return 0;
    return e[o_owner] == *pl ? 2 : 1;
}

static uint8_t t_sq[2][0x100], t_ent[6][0xE00];
static uint8_t *t_list[2][4];
static void *t_vt[0x20], *t_brain[0x100] = { t_vt };          /* big enough for the queue read (+0x39C) */
static void *t_findsquad(int *id) { return *id == 1 ? t_sq[0] : (*id == 2 ? t_sq[1] : NULL); }
static void ent_set(int i, float x, float y, int human, int linked)
{
    memset(t_ent[i], 0, sizeof t_ent[i]);
    *(float *)(t_ent[i] + ENT_POS_X) = x; *(float *)(t_ent[i] + ENT_POS_Y) = y;
    t_ent[i][ENT_KIND] = (uint8_t)(human ? 6 : 2);
    if (linked) *(uint32_t *)(t_ent[i] + ENT_FLAGS) = 1u << 28;
    *(void **)(t_ent[i] + ENT_BRAIN) = t_brain;
}
#define CHECK(name, cond) do { int ok_ = (cond); printf("  %-46s %s\n", name, ok_ ? "OK" : "FAIL"); if (!ok_) bad = 1; } while (0)

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 1) {
        HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
        const char *err = find_all((uint8_t *)m);
        int editor = strstr(argv[1], "_ed.") != NULL;
        if (err) {
            printf("%s: %s\n", argv[1], err);
            if (!editor) bad = 1; else printf("  (expected: the editor has no bot API)\n");
        } else {
            printf("%s:\n  IsSquadTagged exe+0x%llX FindSquad exe+0x%llX\n  tags: %s, container +0x%X, SetTags exe+0x%llX FromString exe+0x%llX\n"
                   "  orders: %s, MakeMove exe+0x%llX AddOrder exe+0x%llX stamp exe+0x%llX mode exe+0x%llX drop %d\n",
                   argv[1], OFF(f_impl), OFF(f_findsquad), g_tags_err ? g_tags_err : "ok", o_tags, OFF(f_settags), OFF(f_fromstr),
                   g_orders_err ? g_orders_err : "ok", OFF(f_mkmove), OFF(f_addorder), OFF(g_stamp), OFF(f_mvchange), g_can_drop);
            if (g_tags_err || g_orders_err || !f_mvchange || !g_can_drop) bad = 1;
            printf("  scene: %s, world exe+0x%llX relation exe+0x%llX operatable +0x%X owner +0x%X\n",
                   g_scene_err ? g_scene_err : "ok", OFF(g_world), OFF(f_rel), o_oper, o_owner);
            if (g_scene_err) bad = 1;
            const char *pe = patch_lua();
            uint8_t *to = g_site_lua ? rel32(g_site_lua, 7) : NULL;
            int pok = !pe && to == g_page && to[0] == 0xFF && to[1] == 0x25 && *(int32_t *)(to + 2) == 0
                      && *(void **)(to + 6) == (void *)hk_tagged && g_orig == (TaggedFn)f_impl;
            printf("  registration lea exe+0x%llX patched -> thunk -> hook: %s\n", OFF(g_site_lua), pe ? pe : (pok ? "OK" : "FAIL"));
            if (!pok) bad = 1;
            const char *pe2 = patch_lua();
            printf("  second patch refused: %s\n", pe2 ? "OK" : "FAIL");
            if (!pe2) bad = 1;
        }
    }
    cmd_t c;
#define P(s) parse(s, strlen(s), &c)
    CHECK("parse @ping", P("@ping") && c.kind == C_PING);
    CHECK("parse @tag+ lowercases, joins", P("@tag+  Wave_March  esc1 ") && c.kind == C_TAGADD && !strcmp(c.text, "wave_march esc1"));
    CHECK("parse @tag-x", P("@tag-x") && c.kind == C_TAGDEL && !strcmp(c.text, "x"));
    CHECK("parse @tag+ rejects braces", !P("@tag+ a{b"));
    CHECK("parse @tag+ rejects empty", !P("@tag+ "));
    CHECK("parse @move x y", P("@move 1200.5 -340") && c.kind == C_MOVE && c.x == 1200.5f && c.y == -340.0f && c.mode == -1);
    CHECK("parse @move x y mode", P("@move 10 20 2") && c.mode == 2);
    CHECK("parse @move needs two numbers", !P("@move 10"));
    CHECK("parse @move rejects text", !P("@move a b"));
    CHECK("parse @follow id", P("@follow 7") && c.kind == C_FOLLOW && c.id == 7 && c.dist < 0);
    CHECK("parse @follow id dist mode", P("@follow 7 400 1") && c.dist == 400.0f && c.mode == 1);
    CHECK("parse @near id dist", P("@near 3 250") && c.kind == C_NEAR && c.id == 3 && c.dist == 250.0f);
    CHECK("parse @speed", P("@speed 3") && c.kind == C_SPEED && c.mode == 3);
    CHECK("parse @stop foot", P("@stop foot") && c.kind == C_STOP && c.mode == 1);
    CHECK("parse @stop junk rejected", !P("@stop now"));
    CHECK("parse unknown word", !P("@dance"));
    CHECK("parse plain tag is not a command", !P("_lua_mi"));

    /* fake world: squad 1 = two humans + one linked human, squad 2 = a vehicle carrier far away */
    f_findsquad = (FindSquadFn)t_findsquad; f_mkmove = (MkMoveFn)t_mkmove; f_mvchange = (MvChangeFn)t_mvchange;
    f_addorder = (AddOrderFn)t_addorder; g_can_drop = 1; g_orders_err = NULL; g_tags_err = "offline";
    static volatile uint32_t stamp = 77; g_stamp = &stamp;
    g_text.p = (uint8_t *)t_event; g_text.n = 1;                               /* drop_orders checks in_text(event fn) */
    t_vt[BRAIN_EVENT / 8] = (void *)t_event;
    ent_set(0, 1000, 1000, 1, 0); ent_set(1, 1010, 1000, 1, 0); ent_set(2, 1020, 1000, 1, 1); ent_set(3, 3000, 1000, 0, 0);
    t_list[0][0] = t_ent[0]; t_list[0][1] = t_ent[1]; t_list[0][2] = t_ent[2];
    *(uint8_t ***)(t_sq[0] + SQ_UNITS_BEG) = t_list[0]; *(uint8_t ***)(t_sq[0] + SQ_UNITS_END) = t_list[0] + 3;
    t_list[1][0] = t_ent[3];
    *(uint8_t ***)(t_sq[1] + SQ_UNITS_BEG) = t_list[1]; *(uint8_t ***)(t_sq[1] + SQ_UNITS_END) = t_list[1] + 1;
    *(uint8_t **)(t_sq[1] + SQ_CARRIER) = t_ent[3];
    cfg_log = 0;
    uint8_t *u[MAXU];
    CHECK("order units skip the linked one", squad_units(t_sq[0], u, 1) == 2);
    CHECK("tag units keep the linked one", squad_units(t_sq[0], u, 0) == 3);
    CHECK("carrier squad orders the carrier only", squad_units(t_sq[1], u, 1) == 1 && u[0] == t_ent[3]);
    P("@move 500 600 2");
    t_nflags = 0;
    CHECK("@move: 2 moves, 2 modes, 2 drops", run(t_sq[0], &c, 1) == 1 && t_moves == 2 && t_modes == 2 && t_drops == 2 && t_lastx == 500.0f);
    CHECK("@move mode: flags 5 (mode) then 1 (move) per unit", t_nflags == 4 && t_flags[0] == 5 && t_flags[1] == 1 && t_flags[2] == 5 && t_flags[3] == 1);
    P("@move 500 600");
    t_nflags = 0;
    CHECK("@move no mode: move takes flags 5", run(t_sq[0], &c, 1) == 1 && t_nflags == 2 && t_flags[0] == 5 && t_flags[1] == 5);
    cfg_flags = 1; t_nflags = 0;
    CHECK("OrderFlags=1: all appended", run(t_sq[0], &c, 1) == 1 && t_nflags == 2 && t_flags[0] == 1 && t_flags[1] == 1);
    cfg_flags = 5; t_moves = 2;
    P("@move 0 0");
    CHECK("@move 0 0 refused", run(t_sq[0], &c, 1) == 0 && t_moves == 2);
    P("@near 2 300");
    CHECK("@near far = false", run(t_sq[0], &c, 1) == 0);
    P("@near 2 2500");
    CHECK("@near inside = true", run(t_sq[0], &c, 1) == 1);
    P("@follow 1");
    t_moves = t_modes = 0;
    CHECK("@follow far: vehicle moves, no mode order", run(t_sq[1], &c, 2) == 1 && t_moves == 1 && t_modes == 0 && t_lastx == 1000.0f);
    t_nflags = 0;
    CHECK("@follow repeated, same goal: not ordered again", run(t_sq[1], &c, 2) == 1 && t_moves == 1 && t_nflags == 0);
    *(float *)(t_ent[0] + ENT_POS_X) = 1150;
    CHECK("@follow goal moved 150 < 200: not ordered", run(t_sq[1], &c, 2) == 1 && t_moves == 1);
    *(float *)(t_ent[0] + ENT_POS_X) = 1300;
    CHECK("@follow goal moved 300: ordered, flags 5", run(t_sq[1], &c, 2) == 1 && t_moves == 2 && t_nflags == 1 && t_flags[0] == 5 && t_lastx == 1300.0f);
    t_tick += 21000;
    CHECK("@follow after 21 s: ordered again", run(t_sq[1], &c, 2) == 1 && t_moves == 3);
    P("@stop");
    run(t_sq[1], &c, 2);
    P("@follow 1");
    CHECK("@follow after @stop: ordered again", run(t_sq[1], &c, 2) == 1 && t_moves == 4);
    *(float *)(t_ent[0] + ENT_POS_X) = 1000;
    t_moves = 1;
    *(float *)(t_ent[3] + ENT_POS_X) = 1200;
    CHECK("@follow inside distance: no order", run(t_sq[1], &c, 2) == 1 && t_moves == 1);
    {   /* 0.2.1: pulled away by another order, and @stop with DropOrders=0 */
        P("@follow 1");
        *(float *)(t_ent[3] + ENT_POS_X) = 3000; t_moves = 0; t_tick += 60000;
        run(t_sq[1], &c, 2); int m1 = t_moves;
        *(float *)(t_ent[3] + ENT_POS_X) = 3080; run(t_sq[1], &c, 2); int m2 = t_moves;
        *(float *)(t_ent[3] + ENT_POS_X) = 3150; run(t_sq[1], &c, 2); int m3 = t_moves;
        CHECK("@follow: 80 farther away than at the order: quiet, 150 farther: ordered again", m1 == 1 && m2 == 1 && m3 == 2);
        *(float *)(t_ent[3] + ENT_POS_X) = 1200;
        cfg_drop = 0; t_drops = 0;
        P("@stop"); run(t_sq[0], &c, 1); int d1 = t_drops;
        P("@move 500 600"); run(t_sq[0], &c, 1); int d2 = t_drops;
        cfg_drop = 1;
        CHECK("DropOrders=0: @stop still drops, @move does not", d1 > 0 && d2 == d1);
    }
    P("@follow 9");
    CHECK("@follow unknown squad = false", run(t_sq[1], &c, 2) == 0);
    P("@stop foot");
    t_drops = 0;
    CHECK("@stop foot: carrier squad refused", run(t_sq[1], &c, 2) == 0 && t_drops == 0);
    CHECK("@stop foot: squad on foot stopped", run(t_sq[0], &c, 1) == 1 && t_drops == 2);
    *(uint8_t **)(t_sq[0] + SQ_CARRIER) = t_ent[0];      /* a leader on foot in +0xA8, as the game has it */
    t_drops = 0;
    CHECK("@stop foot: leader on foot, every man stopped", run(t_sq[0], &c, 1) == 1 && t_drops == 2);
    P("@stop");
    t_drops = 0;
    CHECK("@stop: leader on foot, every man stopped", run(t_sq[0], &c, 1) == 1 && t_drops == 2);
    CHECK("leader squad: move orders the leader only", squad_units(t_sq[0], u, 1) == 1 && u[0] == t_ent[0]);
    *(uint8_t **)(t_sq[0] + SQ_CARRIER) = NULL;
    P("@stop");
    t_drops = 0;
    CHECK("@stop: vehicle squad stops the vehicle", run(t_sq[1], &c, 2) == 1 && t_drops == 1);
    P("@speed 1");
    t_modes = 0; t_nflags = 0;
    CHECK("@speed: humans only, appended", run(t_sq[0], &c, 1) == 1 && t_modes == 2 && t_flags[0] == 1 && run(t_sq[1], &c, 2) == 0);
    stamp = 5;
    P("@move 500 600");
    CHECK("refused AddOrder = false", run(t_sq[0], &c, 1) == 0);
    stamp = 77;
    P("@tag+ a");
    CHECK("tags off without the tag functions", run(t_sq[0], &c, 1) == 0);
    /* scene queries: a fake actor map (right-leaning chain) with the squad's own men, one more friend, enemies near
       and far, an enemy vehicle, a dead enemy and an enemy passenger */
    {
        static uint8_t t_world[0x80], t_nodes[12][0x30], t_more[6][0xE00];
        static uint8_t *t_wp = t_world;
        if (!o_oper) { o_oper = 0xDB4; o_owner = 0xDA8; }
        g_scene_err = NULL; g_world = &t_wp; f_rel = (RelFn)t_rel; cfg_queries = 1;
        *(uint8_t **)(t_sq[0] + SQ_CARRIER) = NULL;
        uint8_t *all[11]; int na = 0;
        static const float ex[4] = { 1000, 1010, 1020, 3000 };              /* earlier tests moved some of them */
        for (int i = 0; i < 4; i++) {
            *(float *)(t_ent[i] + ENT_POS_X) = ex[i]; *(float *)(t_ent[i] + ENT_POS_Y) = 1000;
            t_ent[i][o_owner] = 1; *(uint32_t *)(t_ent[i] + o_oper) = 1u << 8; all[na++] = t_ent[i];
        }
        /* t_more: 0 friend man 300 away, 1 enemy man 100 away, 2 enemy man 5000 away, 3 enemy vehicle 400 away,
           4 dead enemy man 50 away, 5 enemy passenger 60 away */
        static const float mx[6] = { 1300, 1100, 6000, 1400, 1050, 1060 };
        static const int   mh[6] = { 1, 1, 1, 0, 1, 1 }, mo[6] = { 1, 2, 2, 2, 2, 2 };
        for (int i = 0; i < 6; i++) {
            memset(t_more[i], 0, sizeof t_more[i]);
            *(float *)(t_more[i] + ENT_POS_X) = mx[i]; *(float *)(t_more[i] + ENT_POS_Y) = 1000;
            t_more[i][ENT_KIND] = (uint8_t)(mh[i] ? 6 : 2);
            t_more[i][o_owner] = (uint8_t)mo[i];
            *(uint32_t *)(t_more[i] + o_oper) = i == 4 ? 0 : 1u << 8;
            if (i == 5) *(uint32_t *)(t_more[i] + ENT_FLAGS) = 1u << 28;
            all[na++] = t_more[i];
        }
        uint8_t *hd = t_nodes[11];
        memset(t_nodes, 0, sizeof t_nodes);
        hd[NODE_NIL] = 1;
        for (int i = 0; i < na; i++) {
            uint8_t *nd = t_nodes[i];
            *(uint8_t **)nd = hd;
            *(uint8_t **)(nd + NODE_PARENT) = i ? t_nodes[i - 1] : hd;
            *(uint8_t **)(nd + NODE_RIGHT) = i + 1 < na ? t_nodes[i + 1] : hd;
            *(uint8_t **)(nd + NODE_VAL) = all[i];
        }
        *(uint8_t **)hd = t_nodes[0]; *(uint8_t **)(hd + NODE_PARENT) = t_nodes[0]; *(uint8_t **)(hd + NODE_RIGHT) = t_nodes[na - 1];
        *(uint8_t **)(t_world + WORLD_ACTORS) = hd;
        CHECK("parse @enemy R", P("@enemy 700") && c.kind == C_COUNT && c.side == 1 && c.what == 0 && c.dist == 700.0f && c.n == 1);
        CHECK("parse @friendinf R N", P("@friendinf 800 3") && c.kind == C_COUNT && c.side == 2 && c.what == 1 && c.n == 3);
        CHECK("parse @enemy needs a radius", !P("@enemy") && !P("@enemy ") && !P("@enemy 0") && !P("@enemyx 5"));
        CHECK("parse @units N", P("@units 4") && c.kind == C_UNITS && c.n == 4 && !P("@units 0") && !P("@units"));
        CHECK("parse @mark / @home / @home mode", P("@mark") && c.kind == C_MARK && P("@home") && c.kind == C_HOME && c.mode == -1
              && P("@home 2") && c.mode == 2 && !P("@homes") && !P("@home 1 2"));
        CHECK("enemies inside 700: man + vehicle", scene_count(t_sq[0], 1, 0, 700) == 2);
        CHECK("enemy men inside 700: 1 (dead, passenger out)", scene_count(t_sq[0], 1, 1, 700) == 1);
        CHECK("enemy vehicles inside 700: 1", scene_count(t_sq[0], 1, 2, 700) == 1);
        CHECK("enemies inside 90: none", scene_count(t_sq[0], 1, 0, 90) == 0);
        CHECK("enemies inside 6000: 3", scene_count(t_sq[0], 1, 0, 6000) == 3);
        CHECK("friends inside 700: 1 man (own squad out)", scene_count(t_sq[0], 2, 0, 700) == 1 && scene_count(t_sq[0], 2, 1, 700) == 1);
        CHECK("friends inside 2500: man + the other squad's vehicle", scene_count(t_sq[0], 2, 0, 2500) == 2 && scene_count(t_sq[0], 2, 2, 2500) == 1);
        P("@enemyinf 700");
        CHECK("@enemyinf 700 -> true", run(t_sq[0], &c, 1) == 1);
        P("@enemyinf 700 2");
        CHECK("@enemyinf 700 2 -> false", run(t_sq[0], &c, 1) == 0);
        P("@friendinf 200");
        CHECK("@friendinf 200 -> false", run(t_sq[0], &c, 1) == 0);
        P("@units 3");
        CHECK("@units 3 -> true, @units 4 -> false", run(t_sq[0], &c, 1) == 1 && P("@units 4") && run(t_sq[0], &c, 1) == 0);
        cfg_queries = 0;
        P("@enemy 700");
        CHECK("Queries=0: @enemy -> false", run(t_sq[0], &c, 1) == 0);
        cfg_queries = 1;
        *(uint8_t **)hd = NULL;
        CHECK("broken map: not readable, false", scene_count(t_sq[0], 1, 0, 700) == -1 && run(t_sq[0], &c, 1) == 0);
        *(uint8_t **)hd = t_nodes[0];
        *(uint8_t **)(t_nodes[na - 1] + NODE_RIGHT) = t_nodes[0];              /* a cycle */
        CHECK("cyclic map: not readable", scene_count(t_sq[0], 1, 0, 700) == -1);
        *(uint8_t **)(t_nodes[na - 1] + NODE_RIGHT) = hd;
        /* @mark / @home */
        P("@home");
        CHECK("@home without a mark -> false", run(t_sq[0], &c, 1) == 0);
        P("@mark");
        CHECK("@mark -> true", run(t_sq[0], &c, 1) == 1);
        P("@home");
        CHECK("@home at the mark -> false, no order", (t_moves = 0, run(t_sq[0], &c, 1)) == 0 && t_moves == 0);
        *(float *)(t_ent[0] + ENT_POS_X) = 3000; *(float *)(t_ent[1] + ENT_POS_X) = 3010;
        P("@home 2");
        CHECK("@home 2 away from the mark -> move to it", (t_moves = 0, run(t_sq[0], &c, 1)) == 1 && t_moves == 2 && t_lastx == 1000.0f && t_lasty == 1000.0f);
        *(float *)(t_ent[0] + ENT_POS_X) = 1000; *(float *)(t_ent[1] + ENT_POS_X) = 1010;
    }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
