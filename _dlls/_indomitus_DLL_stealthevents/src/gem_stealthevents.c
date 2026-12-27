/* GEM StealthEvents 0.1 - two unit script events for stealth (Call to Arms: Gates of Hell, Indomitus payload)
 *
 *     {on "detected_by_enemy"  ...}    the first enemy sees this unit
 *     {on "out_of_enemy_sight" ...}    it had been detected, and now no enemy sees it any more
 *
 * How the engine keeps sight. Every actor holds one small record per player ("observer" component, entity+0xBE0): how
 * many of that player's sensors see this unit right now, and whether the fog of war shows it to that player. The sensors
 * move the count when a unit comes into or drops out of their view; eActor::Quant lets the component update itself once
 * per tick. That one call is what this dll redirects: after the engine's own update it looks at the counts of the
 * players that are enemies of the unit's owner, and when "somebody sees it" starts or ends it runs the script event.
 *
 * Eyes only: a unit the fog shows because it was heard firing, or for the seconds the fog keeps showing it after the
 * last enemy lost it, does not count as seen.
 *
 * What was seen last tick is kept in 4 unused bytes of the component itself (padding at +0x14), so there is no table to
 * grow, to leak or to mix up when the engine reuses a unit's memory. A new unit is known by the component's time field
 * (+0x10), which its constructor sets to 0 and every update sets to a time.
 *
 * Multiplayer: only the host has sensors that see, so only the host decides. It sends each event to the clients with the
 * engine's own "run this script handler" command (eInteractionProcessCommand, what bullet hits and blasts use), then runs
 * it itself, in the order the engine does. On a client the dll does nothing.
 *
 * Game, editor and hosted-game server. Everything is found by its code; if a piece is missing the log says which and
 * nothing is changed.
 *
 * Build: build.bat (zig cc). build.bat test <binaries\x64>: the rules, then the finder and the engine's own code on the
 * three exes.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define SE_VERSION "0.1"

/* ---------------------------------------------------------------- the observer component (1.069; checked by find_all) */
#define C_ENT     0x00      /* the unit */
#define C_NEXT    0x10      /* u32 time: 0 only between the constructor and the first update */
#define C_FREE    0x14      /* u32 of padding: our state */
#define C_PLAYER  0x18      /* one record per player, 0x18 bytes each */
#define P_SIZE    0x18
#define P_COUNT   0x0A      /* i16: how many of the player's sensors see the unit */
#define PLAYERS   18
#define U32(p, o) (*(uint32_t *)((uint8_t *)(p) + (o)))

typedef uint8_t  (*QuantFn)(uint8_t *comp);
typedef uint8_t  (*RoleFn)(void);
typedef uint32_t (*NowFn)(void);
typedef int32_t  (*RelFn)(const uint8_t *player, const uint8_t *unit, uint8_t undisguised);
typedef void    *(*TagCtorFn)(void *tag, const char *name);
typedef void    *(*CtxCtorFn)(void *ctx, const void *unit);
typedef void     (*FireFn)(void *ctx, const void *tag);
typedef void     (*CtxDtorFn)(void *ctx);
typedef void    *(*CmdCtorFn)(void *cmd, const void *ctx, uint16_t handler);

static QuantFn   f_quant;
static RoleFn    f_isnet, f_isclient;       /* a network game and this is the host / this is a client */
static NowFn     f_now;                     /* mission time, ms (stands still while paused) */
static RelFn     f_rel;                     /* 1 enemy, 2 own or ally, 0 neutral; 0 for a unit nobody controls */
static TagCtorFn f_tagctor; static CtxCtorFn f_ctxctor; static FireFn f_fire; static CtxDtorFn f_ctxdtor;
static CmdCtorFn f_cmdctor;                 /* NULL: clients get no events */
static uint32_t  o_flags, o_player, o_def;  /* unit: flags (bit 8 = somebody controls it), owner byte, definition */
static uint32_t  o_act, o_vit, o_state;     /* unit -> actor block -> vitality -> state byte (bit 0 = dead) */

/* ---------------------------------------------------------------- settings + log */
enum { EV_DETECTED, EV_LOST };
static int      cfg_enabled = 1, cfg_log = 1;
static uint32_t cfg_delay = 1500;
static char     cfg_name[2][64] = { "detected_by_enemy", "out_of_enemy_sight" };

static WCHAR g_logpath[MAX_PATH], g_inipath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (!cfg_log || g_lines > 2000) return;
    if (!g_log && g_logpath[0]) g_log = _wfopen(g_logpath, L"w");
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    if (++g_lines == 2001) { fputs("(log full, no more lines)\n", g_log); fflush(g_log); }
}

static void ini_name(const WCHAR *key, char *out)           /* empty = that event is off; not in the file = unchanged */
{
    WCHAR w[64]; int i = 0;
    GetPrivateProfileStringW(L"StealthEvents", key, L"\x01", w, 64, g_inipath);
    if (w[0] == 1) return;
    for (; w[i] && i < 63; i++) out[i] = w[i] < 128 ? (char)w[i] : '?';
    out[i] = 0;
}
__attribute__((unused)) static void load_ini(void)
{
    cfg_enabled = (int)GetPrivateProfileIntW(L"StealthEvents", L"Enabled", cfg_enabled, g_inipath);
    cfg_log     = (int)GetPrivateProfileIntW(L"StealthEvents", L"Log", cfg_log, g_inipath);
    int d       = (int)GetPrivateProfileIntW(L"StealthEvents", L"LostDelayMs", (int)cfg_delay, g_inipath);
    cfg_delay   = d < 0 ? 0 : d > 600000 ? 600000 : (uint32_t)d;
    ini_name(L"DetectedEvent", cfg_name[EV_DETECTED]);
    ini_name(L"LostEvent", cfg_name[EV_LOST]);
}

/* ---------------------------------------------------------------- running the script event */
static __attribute__((aligned(16))) uint8_t g_tag[2][0x80];  /* an engine Tag is 0x60 bytes */
static int g_tags;

/* the unit's handler for the event: index in its script set, 0xFFFF = its scripts have none (the lookup Fire makes) */
static uint16_t handler_of(const uint8_t *e, const uint8_t *tag)
{
    const uint8_t *def = *(const uint8_t *const *)(e + o_def), *set = def ? *(const uint8_t *const *)(def + 0x10) : NULL;
    if (!set) return 0xFFFF;
    const uint8_t *t = *(const uint8_t *const *)(set + 0x30), *end = *(const uint8_t *const *)(set + 0x38);
    for (; t < end; t += 0x68) if (*(const uint64_t *)t == *(const uint64_t *)tag) return *(const uint16_t *)(t + 0x60);
    return 0xFFFF;
}

static void run_event(uint8_t *e, int ev, int by)
{
    if (!cfg_name[ev][0]) return;
    if (!g_tags) {                                          /* not at start-up: the engine's name table must exist */
        for (int i = 0; i < 2; i++) if (cfg_name[i][0]) f_tagctor(g_tag[i], cfg_name[i]);
        g_tags = 1;
    }
    uint16_t h = handler_of(e, g_tag[ev]);
    if (h == 0xFFFF) return;
    int net = f_isnet();
    if (ev == EV_DETECTED) logf_("%s: unit %u of player %d, seen by player %d", cfg_name[ev], *(uint16_t *)(e + o_player + 2), e[o_player], by);
    else                   logf_("%s: unit %u of player %d", cfg_name[ev], *(uint16_t *)(e + o_player + 2), e[o_player]);
    __attribute__((aligned(16))) uint8_t ctx[0x400], cmd[0x400];    /* engine sizes: 0x190 and 0x1A8 */
    memset(ctx, 0, sizeof ctx);
    f_ctxctor(ctx, e);
    if (net && f_cmdctor) {
        memset(cmd, 0, sizeof cmd);
        f_cmdctor(cmd, ctx, h);
        (*(void (***)(void *))cmd)[1](cmd);                 /* send */
        f_ctxdtor(cmd + 0x10);                              /* the command's copy of ctx */
    }
    f_fire(ctx, g_tag[ev]);
    f_ctxdtor(ctx);
}

/* ---------------------------------------------------------------- the rule */
static int seen_by(const uint8_t *c, const uint8_t *e)      /* an enemy player whose sensors see the unit, -1 = none */
{
    for (int p = 0; p < PLAYERS; p++) {
        if (*(const int16_t *)(c + C_PLAYER + p * P_SIZE + P_COUNT) <= 0) continue;
        uint8_t pl = (uint8_t)p;
        if (f_rel(&pl, e, 0) == 1) return p;
    }
    return -1;
}
static int in_play(const uint8_t *e)                        /* alive, and somebody controls it (no empty tank, no wreck) */
{
    if (!(U32(e, o_flags) >> 8 & 1)) return 0;
    const uint8_t *a = *(const uint8_t *const *)(e + o_act), *v = a ? *(const uint8_t *const *)(a + o_vit) : NULL;
    return !v || !(v[o_state] & 1);
}

/* state: 0 = not detected, 1 = detected and seen, 2 or more = detected, unseen since that time.
   run_event comes last and nothing of the unit is touched after it: the script may delete the unit. */
static void watch(uint8_t *c)
{
    uint8_t *e = *(uint8_t **)(c + C_ENT);
    uint32_t st = U32(c, C_FREE);
    if (!e) return;
    int by = seen_by(c, e);
    if (by < 0 && !st) return;                              /* nearly every unit, nearly always */
    if (f_isclient()) return;
    if (!in_play(e)) { U32(c, C_FREE) = 0; return; }        /* died or was left: over, without an event */
    if (by >= 0) {
        U32(c, C_FREE) = 1;
        if (!st) run_event(e, EV_DETECTED, by);
        return;
    }
    uint32_t now = f_now(); if (now < 2) now = 2;
    if (st == 1) { U32(c, C_FREE) = st = now; }
    if (now - st < cfg_delay) return;
    U32(c, C_FREE) = 0;
    run_event(e, EV_LOST, -1);
}

__attribute__((used)) static uint8_t hk_quant(uint8_t *c)
{
    int fresh = U32(c, C_NEXT) == 0;
    uint8_t dirty = f_quant(c);
    if (fresh) U32(c, C_FREE) = 0;                          /* padding is not cleared by the engine */
    watch(c);
    return dirty;
}

/* ---------------------------------------------------------------- finder */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base;
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

static int get_sections(uint8_t *base)
{
    g_base = base; memset(&g_text, 0, sizeof g_text); g_rdata = g_data = g_text;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
    }
    return g_text.p && g_rdata.p && g_data.p;
}
static int in_text(const void *a) { return (uint8_t *)a >= g_text.p && (uint8_t *)a + 0x200 < g_text.p + g_text.n; }
static uint32_t d32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *rel32(uint8_t *at, int len) { return at + len + (int32_t)d32(at + len - 4); }

/* "48 8B ?? E8": matches in [p, p+n); first one returned, their number in *count (NULL = stop at the first) */
static uint8_t *scan(uint8_t *p, size_t n, const char *pat, int *count)
{
    uint8_t b[96], m[96], *first = NULL; size_t k = 0;
    for (const char *s = pat; *s && k < 96;) {
        if (*s == ' ') { s++; continue; }
        m[k] = *s != '?'; b[k] = m[k] ? (uint8_t)strtoul(s, NULL, 16) : 0; k++; s += 2;
    }
    if (count) *count = 0;
    for (size_t i = 0; i + k <= n; i++) {
        size_t j = 0;
        while (j < k && (!m[j] || p[i + j] == b[j])) j++;
        if (j < k) continue;
        if (!first) first = p + i;
        if (!count) break;
        ++*count;
    }
    return first;
}
static uint8_t *only(const char *pat) { int n; uint8_t *p = scan(g_text.p, g_text.n, pat, &n); return n == 1 ? p : NULL; }

static void **find_vtable(const char *name)                 /* by RTTI name; the one at object offset 0 */
{
    size_t nl = strlen(name) + 1;
    for (uint8_t *p = g_data.p; p + nl <= g_data.p + g_data.n; p++) {
        if (*p != '.' || memcmp(p, name, nl)) continue;
        uint32_t td = (uint32_t)(p - 0x10 - g_base);
        for (uint8_t *q = g_rdata.p; q + 24 <= g_rdata.p + g_rdata.n; q += 4) {
            uint32_t *col = (uint32_t *)q;
            if (col[0] != 1 || col[1] != 0 || col[3] != td || col[5] != (uint32_t)(q - g_base)) continue;
            uint64_t want = (uint64_t)(uintptr_t)q;
            for (uint8_t *r = g_rdata.p; r + 16 <= g_rdata.p + g_rdata.n; r += 8)
                if (*(uint64_t *)r == want) return (void **)(r + 8);
        }
    }
    return NULL;
}

/* the engine's own {call} of "throw_off_end":  lea rdx,name ; lea rcx,TAG ; call TagCtor ; ... mov rdx,unit ;
   lea rcx,ctx ; call CtxCtor ; lea rdx,TAG ; mov rcx,rax ; call Fire ; lea rcx,ctx ; call CtxDtor  (as GEM ReviveFilter) */
static uint8_t *skip_nop(uint8_t *p) { while (*p == 0x90) p++; return p; }
static uint8_t *lea_ctx(uint8_t *x)                         /* lea rcx,[rsp+d8] or [rbp+d8]: what follows it, else NULL */
{
    if (x[0] != 0x48 || x[1] != 0x8D) return NULL;
    return x[2] == 0x4C && x[3] == 0x24 ? skip_nop(x + 5) : x[2] == 0x4D ? skip_nop(x + 4) : NULL;
}
static int find_event(void)
{
    static const char name[] = "\0throw_off_end";
    uint8_t *str = NULL, *end = g_text.p + g_text.n - 0x100;
    for (uint8_t *p = g_rdata.p; p + sizeof name <= g_rdata.p + g_rdata.n; p++) if (!memcmp(p, name, sizeof name)) { str = p + 1; break; }
    if (!str) return 0;
    for (uint8_t *p = g_text.p; p < end; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || rel32(p, 7) != str) continue;
        uint8_t *q = skip_nop(p + 7), *tag;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x0D) continue;
        tag = rel32(q, 7); q = skip_nop(q + 7);
        if (*q != 0xE8) continue;
        uint8_t *tagctor = rel32(q, 5); q += 5;
        for (uint8_t *r = q; r < q + 0x40; r++) {
            uint8_t *x = r, *ctx, *fire, *dtor;
            if (x[0] != 0x48 || x[1] != 0x8B || (x[2] & 0xF8) != 0xD0) continue;
            if (!(x = lea_ctx(skip_nop(x + 3))) || *x != 0xE8) continue;
            ctx = rel32(x, 5); x = skip_nop(x + 5);
            if (x[0] != 0x48 || x[1] != 0x8D || x[2] != 0x15 || rel32(x, 7) != tag) continue;
            x = skip_nop(x + 7);
            if (x[0] != 0x48 || x[1] != 0x8B || x[2] != 0xC8) continue;
            x = skip_nop(x + 3);
            if (*x != 0xE8) continue;
            fire = rel32(x, 5);
            if (!(x = lea_ctx(skip_nop(x + 5))) || *x != 0xE8) continue;
            dtor = rel32(x, 5);
            if (!in_text(tagctor) || !in_text(ctx) || !in_text(fire) || !in_text(dtor)) continue;
            f_tagctor = (TagCtorFn)tagctor; f_ctxctor = (CtxCtorFn)ctx; f_fire = (FireFn)fire; f_ctxdtor = (CtxDtorFn)dtor;
            return 1;
        }
    }
    return 0;
}

/* unit -> vitality state:  mov r1,[r+ACT] ; mov r2,[r1+VIT] ; test r2,r2 ; je ; test byte [r2+STATE],1|3
   (the test {if dead} makes; some 50 places in each exe, which must all agree) */
static int find_dead(void)
{
    int n = 0;
    for (uint8_t *q = g_text.p, *end = g_text.p + g_text.n - 24; q < end; q++) {
        if (q[0] != 0x48 || q[1] != 0x8B || (q[2] & 0xC0) != 0x80 || (q[2] & 7) == 4 || q[7] != 0x48 || q[8] != 0x8B || (q[9] & 0xC0) != 0x40) continue;
        int r1 = q[2] >> 3 & 7, r2 = q[9] >> 3 & 7;
        if ((q[9] & 7) != r1 || r1 == 4 || r2 == 4 || q[11] != 0x48 || q[12] != 0x85 || q[13] != (0xC0 | r2 << 3 | r2) || q[14] != 0x74) continue;
        if (q[16] != 0xF6 || q[17] != (0x80 | r2) || (q[22] != 1 && q[22] != 3)) continue;
        uint32_t a = d32(q + 3), s = d32(q + 18);
        if (!n++) { o_act = a; o_vit = q[10]; o_state = s; }
        else if (a != o_act || q[10] != o_vit || s != o_state) return 0;
    }
    return n >= 10;
}

/* NULL = everything found; *site = the call to redirect */
static const char *find_all(uint8_t *base, uint8_t **site)
{
    uint8_t *p, *b;
    *site = NULL; f_cmdctor = NULL;
    if (!get_sections(base) || g_text.n < 0x100000) return "no engine code in this exe";

    /* eActor::Quant: ... test [unit+38h],220h (put away / being deleted) ; jne ; lea rcx,[unit+OBS] ; call Quant ;
       test al,al ; je ; call IsNet ; test al,al ; je */
    p = only("48 8B 8B ?? ?? 00 00 E8 ?? ?? ?? ?? F7 43 38 20 02 00 00 0F 85 ?? ?? ?? ?? 48 8D 8B ?? ?? 00 00 "
             "E8 ?? ?? ?? ?? 84 C0 74 24 E8 ?? ?? ?? ?? 84 C0 74 1B");
    if (!p) return "the unit tick was not found (game update?)";
    uint8_t *call = p + 32;
    f_quant = (QuantFn)rel32(call, 5); f_isnet = (RoleFn)rel32(call + 9, 5);
    if (!in_text(f_quant)) return "the unit tick is already changed by another dll";
    if (!in_text(f_isnet)) return "the host test was not found";

    /* the component's update: time field, count, fog byte, record size as in the defines above */
    b = (uint8_t *)f_quant;
    uint8_t *cnt = scan(b, 0x120, "66 83 7F FA 00 7F 0E E8 ?? ?? ?? ?? 3B 47 04 72 04", NULL);
    uint8_t *cli = scan(b, 0x120, "38 5F FC 74 32 E8 ?? ?? ?? ?? 84 C0 75", NULL);
    if (!cnt || !cli || !scan(b, 0x80, "41 89 46 10", NULL) || !scan(b, 0xA0, "49 8D 7E 28", NULL) || !scan(b, 0x120, "48 83 C7 18", NULL))
        return "the sight counters are not laid out as expected";
    f_now = (NowFn)rel32(cnt + 7, 5); f_isclient = (RoleFn)rel32(cli + 5, 5);
    if (!in_text(f_now) || !in_text(f_isclient)) return "the mission clock was not found";
    /* its constructor: [0] = unit, [10h] = 0, records from 18h */
    if (!only("48 89 11 45 33 C0 48 8D 51 18 44 89 41 10 48 C7 41 08 00 00 80 3F")) return "the sight counters' constructor was not found";

    /* relation(player*, unit, undisguised) */
    p = only("48 85 D2 74 ?? 8B 82 ?? ?? 00 00 C1 E8 08 A8 01 74 ?? 45 84 C0 74 09 0F B6 82 ?? ?? 00 00 EB 07 0F B6 82 ?? ?? 00 00 0F B6 09 3A C8");
    if (!p) return "the friend / enemy test was not found";
    f_rel = (RelFn)p; o_flags = d32(p + 7); o_player = d32(p + 26);
    if (!find_dead()) return "the dead test was not found";

    /* script events; Fire: set = [[unit+DEF]+10h], entries [set+30h]..[set+38h) of 68h bytes, handler at +60h */
    if (!find_event()) return "the script event call was not found";
    b = (uint8_t *)f_fire;
    uint8_t *s = scan(b, 0x80, "48 8B 5F 30 48 8B 7F 38 48 3B DF", NULL), *d = scan(b, 0x80, "?? 8B ?? 48 05 00 00 ?? 8B ?? 10", NULL);
    if (!s || !d || d > s || !scan(b, 0xA0, "48 83 C3 68", NULL) || !scan(b, 0xA0, "0F B7 53 60", NULL)) return "the script event table is not laid out as expected";
    o_def = d32(d + 3);

    /* the network command's constructor (cmd, ctx, handler): mov dword [rcx+8],68h ; lea rax,vtable ; mov [rcx],rax */
    void **vt = find_vtable(".?AUeInteractionProcessCommand@@");
    for (uint8_t *q = g_text.p, *end = g_text.p + g_text.n - 0x40; vt && q < end; q++) {
        if (q[0] != 0xC7 || q[1] != 0x41 || q[2] != 8 || d32(q + 3) != 0x68 || q[7] != 0x48 || q[8] != 0x8D || q[9] != 5 || rel32(q + 7, 7) != (uint8_t *)vt) continue;
        uint8_t *f = q; while (f[-1] != 0xCC && q - f < 0x40) f--;                  /* back to the start of the function */
        if (f[-1] == 0xCC && scan(f, 0x40, "41 0F B7 D8", NULL)) f_cmdctor = (CmdCtorFn)f;      /* handler in r8w */
        if (f_cmdctor) break;
    }
    *site = call;
    return NULL;
}

/* ---------------------------------------------------------------- patch: 4 address bytes of one call */
static uint8_t *near_page(uint8_t *site)                    /* a page a 32-bit call can reach */
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, s = (uintptr_t)site & ~(g - 1);
    for (uintptr_t d = g; d < 0x70000000u; d += g) {
        uint8_t *p = VirtualAlloc((void *)(s + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!p && s > d + 0x10000) p = VirtualAlloc((void *)(s - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    return NULL;
}
static const char *patch_site(uint8_t *site)
{
    uint8_t *pg = near_page(site); DWORD old; void *hook = (void *)hk_quant;
    if (!pg) return "no free memory near the game's code";
    pg[0] = 0xFF; pg[1] = 0x25; memset(pg + 2, 0, 4); memcpy(pg + 6, &hook, 8);        /* jmp [rip] -> hook */
    if (!VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old)) return "could not make the jump executable";
    int32_t rel = (int32_t)(pg - (site + 5));
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) return "the game's code could not be written";
    memcpy(site + 1, &rel, 4);
    VirtualProtect(site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return NULL;
}

#ifndef SE_TEST
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    WCHAR path[MAX_PATH], exe[MAX_PATH], *nm, *dot;
    DWORD n = GetModuleFileNameW(inst, path, MAX_PATH);
    if (!n || n >= MAX_PATH - 20) return TRUE;
    if ((dot = wcsrchr(path, L'.'))) *dot = 0;
    n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n >= MAX_PATH) return TRUE;
    nm = wcsrchr(exe, L'\\'); nm = nm ? nm + 1 : exe;
    if (_wcsnicmp(nm, L"call_to_arms", 12) || !_wcsnicmp(nm, L"call_to_arms_workshop", 21)) return TRUE;
    int editor = !_wcsnicmp(nm, L"call_to_arms_ed", 15);
    wcscpy(g_inipath, path); wcscat(g_inipath, L".ini");
    wcscpy(g_logpath, path); wcscat(g_logpath, editor ? L"_editor.log" : !_wcsnicmp(nm, L"call_to_arms_server", 19) ? L"_server.log" : L".log");
    load_ini();
    if (!cfg_enabled) { logf_("[GEM StealthEvents %s] Enabled=0: not installed", SE_VERSION); return TRUE; }
    uint8_t *site; const char *err = find_all((uint8_t *)GetModuleHandleW(NULL), &site);
    if (!err) err = patch_site(site);
    if (err) { logf_("[GEM StealthEvents %s] NOT installed: %s. The two events never run.", SE_VERSION, err); return TRUE; }
    logf_("[GEM StealthEvents %s] installed | unit tick call exe+0x%llX, sight update exe+0x%llX | events \"%s\", \"%s\" after %u ms unseen",
          SE_VERSION, OFF(site), OFF(f_quant), cfg_name[EV_DETECTED], cfg_name[EV_LOST], cfg_delay);
    if (!editor && !f_cmdctor) logf_("the network command was not found: in a multiplayer match the events run on the host only");
    return TRUE;
}
#else
#include "../test/se_test.inc"
#endif
