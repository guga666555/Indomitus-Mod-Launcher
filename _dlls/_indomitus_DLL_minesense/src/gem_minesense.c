/* GEM MineSense 0.1 - units that reveal mines (Call to Arms: Gates of Hell, Indomitus payload)
 *
 *     tag "mine_sense_30"     this unit finds every enemy mine within 30 m, all the time, without an order
 *     tag "mine_sense"        the same with DefaultRange from the ini
 *
 * How the engine keeps mines secret. Every mine has a "mine" component: is it armed, who laid it, and a list of the
 * players who know about it. A mine is hidden from the enemies of the man who laid it until one of them, or an ally of
 * theirs, is in that list; from then on they see the mine itself and its "enemy mine" flag, and can point at it. The
 * engine draws, saves and loads that list, but nothing in it ever writes to it: the mine detector does not reveal mines, it
 * disarms them. This dll fills the list in.
 *
 * eActor::Quant updates every unit once per tick. One call in it is redirected: the engine's own update runs first, then a
 * unit with the tag looks around it twice a second, with the engine's own area search (the one the mine detector uses). For
 * each armed enemy mine in range that its owner does not know yet, the owner goes into the mine's list and the mine is told
 * to show itself again. Its own side and its allies see the mine, everybody else sees what he saw before.
 *
 * A mine that was found stays found, as the engine means it: also when the unit walks on or dies, and in a saved game.
 * Laying the same mine again (or disarming it) empties the list, that is the engine's own doing.
 *
 * Multiplayer: what a player sees is decided on his own PC, and units tick there too, so every PC works it out for itself and
 * nothing is sent. Every player needs the dll; one without it does not see the flags, nothing else goes wrong. The
 * hosted-game server draws nothing, so the dll does nothing there.
 *
 * Everything is found by its code; if a piece is missing the log says which and nothing is changed.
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

#define MS_VERSION "0.1"

#define METRE     20.0f     /* engine units in a metre */
#define PLAYERS   18
#define TAG_SIZE  0x60      /* an engine Tag: hash at 0, its text (std::string) at 40h */
#define TAG_TEXT  0x40
#define O_TAGS    0x4E8     /* unit: tags it carries now (vector of Tag); checked by find_all */
#define U32(p, o) (*(uint32_t *)((uint8_t *)(p) + (o)))
#define PTR(p, o) (*(uint8_t **)((uint8_t *)(p) + (o)))

typedef struct { uint8_t **b, **e, **cap; } PtrVec;         /* std::vector as the engine has it */
typedef struct { uint8_t *b, *e, *cap; } ByteVec;
typedef struct { void *vt; float r, pad; float c[3]; float pad2; } Sphere;

typedef void     (*TickFn)(uint8_t *comp);
typedef uint32_t (*NowFn)(void);
typedef int32_t  (*RelFn)(const uint8_t *player, const uint8_t *other);
typedef void     (*QCtorFn)(void *q, void *world, void *shape, uint32_t group, uint32_t mask);
typedef void     (*QRunFn)(void *q, PtrVec *out, int32_t max);
typedef void     (*QDtorFn)(void *q);
typedef uint8_t *(*MineFn)(uint8_t *entity);
typedef void     (*FreeFn)(void *p);
typedef void     (*PushFn)(ByteVec *v, uint8_t *at, const uint8_t *value);
typedef void     (*ShowFn)(uint8_t *mine);

static TickFn  f_tick;                      /* the redirected call */
static NowFn   f_now;                       /* mission time, ms; one value for a whole tick, stands still while paused */
static RelFn   f_rel;                       /* of two players: 1 enemy, 2 same or ally, 0 neutral */
static QCtorFn f_qctor; static QRunFn f_qrun; static QDtorFn f_qdtor;   /* area search */
static MineFn  f_mine;                      /* entity -> its mine component, NULL = not a mine */
static FreeFn  f_free;                      /* engine's operator delete */
static PushFn  f_push;                      /* vector of bytes: grow and append */
static ShowFn  f_show;                      /* mine component: show or hide the mine and its flag for the local player */
static void   *g_world, *g_spherevt;        /* what the search runs in; vtable of a sphere */
static uint32_t o_comp;                     /* unit -> the block the redirected call gets */
static uint32_t o_flags, o_player, o_act, o_vit, o_state;   /* unit: flags (bit 8 = controlled), owner; -> vitality state */
static uint32_t o_def, o_props;             /* unit -> definition -> props (vector of Tag) */
static uint32_t o_owner, o_pos;             /* search result -> entity -> position */
static uint32_t o_armed, o_miner, o_known;  /* mine component: armed, who laid it, players who know it */

/* ---------------------------------------------------------------- settings + log */
static int      cfg_enabled = 1, cfg_log = 1;
static float    cfg_range = 25.0f;
static uint32_t cfg_period = 500;
static char     cfg_tag[48] = "mine_sense", cfg_off[64] = "neuro_power_off";

static WCHAR g_logpath[MAX_PATH], g_inipath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (!cfg_log || g_lines > 1000) return;
    if (!g_log && g_logpath[0]) g_log = _wfopen(g_logpath, L"w");
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    if (++g_lines == 1001) { fputs("(log full, no more lines)\n", g_log); fflush(g_log); }
}

static void ini_name(const WCHAR *key, char *out, int cap)  /* not in the file = unchanged */
{
    WCHAR w[64]; int i = 0;
    GetPrivateProfileStringW(L"MineSense", key, L"\x01", w, 64, g_inipath);
    if (w[0] == 1) return;
    for (; w[i] && i < cap - 1; i++) out[i] = w[i] < 128 ? (char)w[i] : '?';
    out[i] = 0;
}
__attribute__((unused)) static void load_ini(void)
{
    cfg_enabled = (int)GetPrivateProfileIntW(L"MineSense", L"Enabled", cfg_enabled, g_inipath);
    cfg_log     = (int)GetPrivateProfileIntW(L"MineSense", L"Log", cfg_log, g_inipath);
    int r = (int)GetPrivateProfileIntW(L"MineSense", L"DefaultRange", (int)cfg_range, g_inipath);
    int p = (int)GetPrivateProfileIntW(L"MineSense", L"PeriodMs", (int)cfg_period, g_inipath);
    cfg_range  = r < 1 ? 1.0f : r > 200 ? 200.0f : (float)r;
    cfg_period = p < 50 ? 50 : p > 10000 ? 10000 : (uint32_t)p;
    ini_name(L"Tag", cfg_tag, sizeof cfg_tag);
    ini_name(L"OffTag", cfg_off, sizeof cfg_off);
}

/* ---------------------------------------------------------------- tags */
static const char *tag_text(const uint8_t *tag, uint64_t *len)
{
    const uint8_t *s = tag + TAG_TEXT;
    uint64_t n = *(const uint64_t *)(s + 16), cap = *(const uint64_t *)(s + 24);
    *len = n;
    return n > cap ? NULL : cap > 15 ? *(const char *const *)s : (const char *)s;
}

/* the range a tag list asks for, in metres (the widest one wins); 0 = none, -1 = it has the off tag */
static float range_in(const uint8_t *vec)
{
    const uint8_t *t = *(const uint8_t *const *)vec, *end = *(const uint8_t *const *)(vec + 8);
    size_t nt = strlen(cfg_tag), no = strlen(cfg_off); float best = 0;
    if (!t || end < t || (size_t)(end - t) % TAG_SIZE) return 0;
    for (; t < end; t += TAG_SIZE) {
        uint64_t n; const char *s = tag_text(t, &n);
        if (!s) continue;
        if (no && n == no && !memcmp(s, cfg_off, no)) return -1;
        if (n < nt || !nt || memcmp(s, cfg_tag, nt)) continue;
        float r = 0;
        if (n == nt) r = cfg_range;
        else if (s[nt] == '_' && n - nt - 1 >= 1 && n - nt - 1 <= 3) {
            for (uint64_t i = nt + 1; i < n; i++) { if (s[i] < '0' || s[i] > '9') { r = 0; break; } r = r * 10 + (float)(s[i] - '0'); }
        }
        if (r > 200) r = 200;
        if (r > best) best = r;
    }
    return best;
}
static float range_of(const uint8_t *e)                     /* tags given in play or by the breed, and props of the unit file */
{
    float a = range_in(e + O_TAGS);
    if (a < 0) return 0;
    const uint8_t *def = PTR(e, o_def);
    float b = def ? range_in(def + o_props) : 0;
    return b > a ? b : a;
}

/* ---------------------------------------------------------------- the rule */
static int in_play(const uint8_t *e)                        /* alive, and somebody controls it */
{
    if (!(U32(e, o_flags) >> 8 & 1) || e[o_player] >= PLAYERS) return 0;
    const uint8_t *a = PTR(e, o_act), *v = a ? PTR(a, o_vit) : NULL;
    return !v || !(v[o_state] & 1);
}
static int knows(const uint8_t *mine, uint8_t pl)           /* the engine's own test: he, or a player who is no enemy of his, is in the list */
{
    const ByteVec *v = (const ByteVec *)(mine + o_known);
    for (const uint8_t *p = v->b; p < v->e; p++) { uint8_t k = *p; if (f_rel(&pl, &k) != 1) return 1; }
    return 0;
}
static int reveal(uint8_t *mine, uint8_t pl)                /* 1 = it was news to him */
{
    uint8_t by = mine[o_miner];
    if (!mine[o_armed] || by >= PLAYERS || f_rel(&pl, &by) != 1 || knows(mine, pl)) return 0;
    ByteVec *v = (ByteVec *)(mine + o_known);
    if (v->e != v->cap) *v->e++ = pl; else f_push(v, v->e, &pl);
    f_show(mine);
    return 1;
}

static void sense(uint8_t *e, float metres)
{
    __attribute__((aligned(16))) uint8_t q[0x200];          /* engine size: under 0xC0 */
    uint8_t pl = e[o_player]; const float *at = (const float *)(e + o_pos);
    Sphere s = { g_spherevt, metres * METRE, 0, { at[0], at[1], at[2] }, 0 };
    PtrVec v = { NULL, NULL, NULL };
    memset(q, 0, sizeof q);
    f_qctor(q, g_world, &s, 0, 1);
    f_qrun(q, &v, -1);
    int n = 0; float far2 = 0;
    for (uint8_t **p = v.b; p < v.e; p++) {
        uint8_t *x = PTR(*p, o_owner); if (!x) continue;
        const float *c = (const float *)(x + o_pos);
        float dx = c[0] - s.c[0], dy = c[1] - s.c[1], dz = c[2] - s.c[2], d2 = dx * dx + dy * dy + dz * dz;
        if (!(d2 < s.r * s.r)) continue;                    /* the search goes by bounding boxes */
        uint8_t *m = f_mine(x);
        if (m && reveal(m, pl)) { n++; if (d2 > far2) far2 = d2; }
    }
    if (v.b) {                                              /* as the engine's vector frees its memory */
        uint8_t *mem = (uint8_t *)v.b;
        if ((size_t)((uint8_t *)v.cap - mem) >= 0x1000) mem = *(uint8_t **)(mem - 8);
        f_free(mem);
    }
    f_qdtor(q);
    if (n) {
        float d = 0; while ((d + 1) * (d + 1) * METRE * METRE <= far2) d++;
        logf_("unit %u of player %d (range %d m) found %d mine%s, farthest about %d m away", *(uint16_t *)(e + o_player + 2), pl, (int)metres, n, n > 1 ? "s" : "", (int)d);
    }
}

static uint32_t g_t, g_prev;                                /* time of this tick and of the one before */
static int due(const uint8_t *e, uint32_t now)              /* every cfg_period ms, spread over the ticks by the unit's address */
{
    if (now != g_t) { g_prev = g_t; g_t = now; }
    uint32_t ph = (uint32_t)(((uintptr_t)e >> 4) * 2654435761u) % cfg_period;
    return (g_t + ph) / cfg_period != (g_prev + ph) / cfg_period;
}

__attribute__((used)) static void hk_tick(uint8_t *comp)
{
    f_tick(comp);
    uint8_t *e = comp - o_comp;
    if (!due(e, f_now())) return;
    float r = range_of(e);
    if (r > 0 && in_play(e)) sense(e, r);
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
static int in_sec(const Sec *s, const void *a) { return (uint8_t *)a >= s->p && (uint8_t *)a + 0x10 < s->p + s->n; }
static int in_text(const void *a) { return in_sec(&g_text, a); }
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
static uint8_t *last_in(uint8_t *a, uint8_t *b, const char *pat)        /* the last match that starts in [a, b) */
{
    uint8_t *r = NULL;
    for (uint8_t *p = a; p < b && (p = scan(p, (size_t)(b - p) + 16, pat, NULL)) && p < b; p++) r = p;
    return r;
}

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

/* unit -> vitality state:  mov r1,[r+ACT] ; mov r2,[r1+VIT] ; test r2,r2 ; je ; test byte [r2+STATE],1|3
   (the test {if dead} makes; some 50 places in each exe, which must all agree; as GEM StealthEvents) */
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

/* The mine detector's own search (in eHuman::Quant, or in a function of its own in the editor):
     sphere = { vtable, radius, centre } ; QueryCtor(q, world, &sphere, 0, 1) ; QueryRun(q, &found, -1)
     for each: x = [[found]+OWNER] ; distance from [x+POS] ; m = MineOf(x) ; armed? ; Relation(&me, &[m+MINER]) == 1 ? ...
     delete found ; QueryDtor(q) */
static const char *find_search(void)
{
    uint8_t *mid = only("F3 0F 58 D0 0F 2F F2 76 ?? E8 ?? ?? ?? ?? 48 8B ?? 48 85 C0 74 ??"), *a, *run, *c, *p, *x;
    if (!mid) return "the mine detector's search was not found (game update?)";
    a = mid - 0x130;
    f_mine = (MineFn)rel32(mid + 9, 5);

    run = last_in(a, mid, "41 B8 FF FF FF FF 48 8D 54 24 ?? 48 8D");
    if (!run) return "the area search was not found";
    x = run + 11;                                                       /* lea rcx,[rbp+d8] or [rsp+d8] ; (found = empty) ; call */
    x += x[2] == 0x4D ? 4 : x[2] == 0x4C && x[3] == 0x24 ? 5 : 0;
    if (x[0] == 0xF3 && x[1] == 0x0F && x[2] == 0x7F && x[3] == 0x44 && x[4] == 0x24) x += 6;     /* movdqu [rsp+d8],xmm0 */
    if (*x != 0xE8) return "the area search was not found";
    f_qrun = (QRunFn)rel32(x, 5);

    c = last_in(a, run, "C7 44 24 20 01 00 00 00");                     /* 5th argument = 1, then the constructor's call */
    if (!c) return "the area search's set-up was not found";
    for (x = c + 8;;) {                                                 /* the editor sets the other arguments after it */
        if (x[0] == 0x45 && x[1] == 0x33 && x[2] == 0xC9) x += 3;                               /* xor r9d,r9d */
        else if (x[0] == 0x4C && x[1] == 0x8D && x[2] == 0x44 && x[3] == 0x24) x += 5;          /* lea r8,[rsp+d8] */
        else if (x[0] == 0x48 && x[1] == 0x8D && x[2] == 0x15) x += 7;                          /* lea rdx,world */
        else if (x[0] == 0x48 && x[1] == 0x8D && x[2] == 0x4C && x[3] == 0x24) x += 5;          /* lea rcx,[rsp+d8] */
        else if (x[0] == 0x48 && x[1] == 0x8D && x[2] == 0x4D) x += 4;                          /* lea rcx,[rbp+d8] */
        else break;
    }
    if (*x != 0xE8 || !scan(a, (size_t)(x - a) + 3, "45 33 C9", NULL)) return "the area search's set-up was not found";
    f_qctor = (QCtorFn)rel32(x, 5);
    p = last_in(a, x, "48 8D 15"); c = last_in(a, x, "48 8D 05");
    if (!p || !c) return "the area search's sphere was not found";
    g_world = rel32(p, 7); g_spherevt = rel32(c, 7);
    if (!in_sec(&g_data, g_world) || !in_sec(&g_rdata, g_spherevt) || !in_text(*(void **)g_spherevt)) return "the area search's sphere was not found";
    /* constructor: [q] = world, [q+8] = sphere, [q+30h] = 4th argument, [q+34h] = 5th */
    if (!scan((uint8_t *)f_qctor, 0xA0, "48 89 11", NULL) || !scan((uint8_t *)f_qctor, 0xA0, "4C 89 41 08", NULL)) return "the area search is not laid out as expected";

    p = last_in(run, mid, "48 8B 88 ?? ?? 00 00 F3 0F 10 49 ??");       /* mov rcx,[rax+OWNER] ; movss xmm1,[rcx+POS] */
    if (!p) return "the search results are not laid out as expected";
    o_owner = d32(p + 3); o_pos = p[11];

    p = scan(mid + 14, 0x40, "0F B6 88 ?? ?? 00 00", NULL);             /* movzx ecx,byte [rax+MINER] */
    if (!p) return "the mine's owner was not found";
    o_miner = d32(p + 3); o_armed = o_miner - 2;
    int armed = 0; for (x = mid + 14; x < p; x++) if (d32(x) == o_armed) armed = 1;
    x = scan(p, 0x40, "E8 ?? ?? ?? ?? 83 F8 01 75", NULL);
    if (!armed || !x) return "the mine is not laid out as expected";
    f_rel = (RelFn)rel32(x, 5);

    p = scan(x, 0xC0, "48 8B ?? E8 ?? ?? ?? ?? 0F 57 C0", NULL);        /* mov rcx,.. ; call delete ; xorps xmm0,xmm0 */
    if (!p || (p[2] & 0xF8) != 0xC8) return "the engine's delete was not found";
    f_free = (FreeFn)rel32(p + 3, 5);
    c = scan(p + 8, 0x40, "48 8D 4C 24 ?? E8", NULL); x = scan(p + 8, 0x40, "48 8D 4D ?? E8", NULL);
    if (!c && !x) return "the area search's clean-up was not found";
    f_qdtor = (QDtorFn)(c && (!x || c < x) ? rel32(c + 5, 5) : rel32(x + 4, 5));
    if (!in_text(f_mine) || !in_text(f_qrun) || !in_text(f_qctor) || !in_text(f_rel) || !in_text(f_free) || !in_text(f_qdtor)) return "the mine detector's search is not as expected";
    return NULL;
}

/* the mine component: what shows it, and the list of players who know it */
static const char *find_mine(void)
{
    uint8_t *p = only("48 8B D9 E8 ?? ?? ?? ?? 80 BB ?? ?? 00 00 00 74 ?? 48 8D 15"), *b, *v;
    void **vt = find_vtable(".?AVeMineExtender@Entity@@");
    if (!p || !vt || p < (uint8_t *)vt[10] || p > (uint8_t *)vt[10] + 0x20 || d32(p + 10) != o_armed + 1) return "the mine component was not found";
    f_show = (ShowFn)rel32(p + 3, 5);
    if (!in_text(f_show)) return "the mine component was not found";
    v = scan((uint8_t *)vt[9], 0x40, "48 8B 81 ?? ?? 00 00 48 3B 81 ?? ?? 00 00 74 ?? 48 89 81", NULL);     /* list emptied when it is laid */
    if (!v || d32(v + 10) != d32(v + 3) + 8 || d32(v + 19) != d32(v + 3) + 8) return "the mine's list of players was not found";
    o_known = d32(v + 3);
    b = (uint8_t *)f_show;
    p = scan(b, 0x260, "48 8B ?? ?? ?? 00 00 48 8B ?? 38 03 00 00 48 8B ?? 30 03 00 00", NULL);             /* unit -> definition -> props */
    if (!p) return "the unit's props were not found";
    o_def = d32(p + 3); o_props = 0x330;
    /* reading a saved list back:  cmp rdx,[rbx+10h] ; je ; mov [rdx],al ; inc qword [rbx+8] ; jmp ; lea r8,.. ; mov rcx,rbx ; call Grow */
    p = only("48 3B 53 10 74 ?? 88 02 48 FF 43 08 EB ?? 4C 8D 44 24 ?? 48 8B CB E8");
    if (!p || p < b - 0x2000 || p > b + 0x2000) return "the mine's list of players cannot grow";
    f_push = (PushFn)rel32(p + 22, 5);
    return in_text(f_push) ? NULL : "the mine's list of players cannot grow";
}

/* NULL = everything found; *site = the call to redirect */
static const char *find_all(uint8_t *base, uint8_t **site)
{
    static const char mark[] = "\0scene:quant:actor:cmp";
    uint8_t *p, *str = NULL; const char *err; int n;
    *site = NULL;
    if (!get_sections(base) || g_text.n < 0x100000) return "no engine code in this exe";

    /* eActor::Quant:  lea rdx,"scene:quant:actor:cmp" ; call ; lea rcx,[unit+COMP] ; call Tick */
    for (p = g_rdata.p; p + sizeof mark <= g_rdata.p + g_rdata.n; p++) if (!memcmp(p, mark, sizeof mark)) { str = p + 1; break; }
    if (!str) return "the unit tick was not found (game update?)";
    uint8_t *call = NULL;
    for (p = g_text.p; p < g_text.p + g_text.n - 0x40; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || rel32(p, 7) != str) continue;
        uint8_t *q = p + 7;
        if (*q != 0xE8) return "the unit tick is not as expected";
        q += 5; if (*q == 0x90) q++;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x8B || q[7] != 0xE8) return "the unit tick is not as expected";
        o_comp = d32(q + 3); call = q + 7; break;
    }
    if (!call) return "the unit tick was not found (game update?)";
    f_tick = (TickFn)rel32(call, 5);
    if (!in_text(f_tick)) return "the unit tick is already changed by another dll";

    p = only("66 83 7F FA 00 7F 0E E8 ?? ?? ?? ?? 3B 47 04 72 04");     /* the sight counters read the clock here */
    if (!p || !in_text(f_now = (NowFn)rel32(p + 7, 5)) || *(uint8_t *)f_now != 0x8B) return "the mission clock was not found";
    p = only("48 85 D2 74 ?? 8B 82 ?? ?? 00 00 C1 E8 08 A8 01 74 ?? 45 84 C0 74 09 0F B6 82 ?? ?? 00 00 EB 07 0F B6 82 ?? ?? 00 00 0F B6 09 3A C8");
    if (!p) return "the unit's owner was not found";
    o_flags = d32(p + 7); o_player = d32(p + 26);
    if (!find_dead()) return "the dead test was not found";
    scan(g_text.p, g_text.n, "48 8B ?? F0 04 00 00 48 8B ?? E8 04 00 00", &n);
    if (n < 10) return "the unit's tags are not where they were";
    if ((err = find_search()) || (err = find_mine())) return err;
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
    uint8_t *pg = near_page(site); DWORD old; void *hook = (void *)hk_tick;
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

#ifndef MS_TEST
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
    int editor = !_wcsnicmp(nm, L"call_to_arms_ed", 15), server = !_wcsnicmp(nm, L"call_to_arms_server", 19);
    wcscpy(g_inipath, path); wcscat(g_inipath, L".ini");
    wcscpy(g_logpath, path); wcscat(g_logpath, editor ? L"_editor.log" : server ? L"_server.log" : L".log");
    load_ini();
    if (!cfg_enabled) { logf_("[GEM MineSense %s] Enabled=0: not installed", MS_VERSION); return TRUE; }
    if (server) { logf_("[GEM MineSense %s] not needed in the hosted-game server: every player's own game shows him the mines", MS_VERSION); return TRUE; }
    uint8_t *site; const char *err = find_all((uint8_t *)GetModuleHandleW(NULL), &site);
    if (!err) err = patch_site(site);
    if (err) { logf_("[GEM MineSense %s] NOT installed: %s. No unit reveals mines.", MS_VERSION, err); return TRUE; }
    logf_("[GEM MineSense %s] installed | unit tick call exe+0x%llX, area search exe+0x%llX, mine display exe+0x%llX | tag \"%s_<metres>\", or \"%s\" = %d m; every %u ms; off while tagged \"%s\"",
          MS_VERSION, OFF(site), OFF(f_qrun), OFF(f_show), cfg_tag, cfg_tag, (int)cfg_range, cfg_period, cfg_off);
    return TRUE;
}
#else
#include "../test/ms_test.inc"
#endif
