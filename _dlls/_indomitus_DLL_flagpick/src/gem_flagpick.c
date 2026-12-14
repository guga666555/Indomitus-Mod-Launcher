/* GEM FlagPick 0.1 - conquest: the flags of a battle and the attacker's map side are chosen together
 * (Call to Arms: Gates of Hell, GEM 2, 1.069; game exe and call_to_arms_server.exe)
 *
 * The engine (mp_game_campaign.cpp) starts a conquest battle with three virtual calls in a row:
 *   slot 0x1C0  flag pick   : shuffles the map's flag points and keeps "used" of the first "selectable"
 *                             (FlagCount in set\dynamic_campaign\duration_*.set)
 *   slot 0x1B8  ...
 *   slot 0x1C8  side swap   : draws ONE random bit (game+0x449, "SwappedSides"); when set, every map point of the
 *                             user's team is handed to the bot's team and the other way round, then the players get
 *                             their entry points
 * Neither looks at the other, so a battle can put its flags right next to the entry points the attacker gets,
 * and the defender shoots the attacker as he arrives.
 *
 * What this does:
 *   hook 1, the sort call inside the flag pick: scores every flag set the engine could pick. A set's class is the
 *     better of its two map sides, a side's class = the first step of Steps (metres) that at least MinPoints of
 *     its entry points keep to EVERY flag of the set (then the same step with one point, then the next step).
 *     Sets within the first Accept classes all stay; when none is that good only the best class stays. One of the
 *     sets that stay is drawn (own generator, seeded from the mode's seed: the engine's generator is not used
 *     for it), moved to the front of the flag vector, and "selectable" is cut to "used", so the engine's own
 *     shuffle and cut keep exactly that set.
 *   hook 2, the store of the SwappedSides bit: with the flags known, the attacker gets the map side with the
 *     better class. Equal classes: the engine's random bit stands.
 * The attacker = the user when the AI defends (session+0x248), else the bot. UserAttacks=0 leaves battles the
 * user attacks alone.
 * Anything not as expected (positions not finite, a side without entry points, more than 12 flags) = the engine's
 * own pick, one log line.
 *
 * Engine, 1.069 (found by byte signature, nothing patched unless every signature is unique):
 *   map point: +0x18 entity (entity+0x74 float x, y), +0xC8 name (std::string), +0xE8 team (name object)
 *   all map points: vector [begin, end) at game exe+0x14AD2C0
 *   game: +0x3C0 / +0x3C8 flag vector, +0x418 generator state, +0x449 SwappedSides, +0x458 session;
 *   session +0x248 = AI defends
 *   team names: user = exe+0x15D43D0, bot = exe+0x15D4430 (name objects; equality = exe+0x565340)
 *
 * Build: build.bat    Offline test: build.bat test <binaries\x64>
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#define FP_VERSION "0.1"
#define FP_SECT    "FlagPick"

#define MP_ENTITY  0x18
#define MP_NAME    0xC8
#define MP_TEAM    0xE8
#define ENT_POS    0x74
#define G_FLAGS    0x3C0
#define G_SEED     0x418
#define G_SWAPPED  0x449
#define G_SESSION  0x458
#define S_AIDEF    0x248
#define UNITS_PER_M 20.0f

#define MAX_FLAGS  12
#define MAX_ENTRY  16
#define MAX_STEPS  6
#define MAX_CLASS  (MAX_STEPS * 2)

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
static int ms_ok(const MsString *s) { return s->size <= 64 && s->cap >= s->size && s->cap < 0x1000 && (s->cap <= 15 || s->u.ptr); }

/* ---------------------------------------------------------------- config + log */
static int   cfg_enabled = 1, cfg_log = 1, cfg_flags = 1, cfg_side = 1, cfg_user_attacks = 1;
static int   cfg_nsteps = 3, cfg_minpoints = 2, cfg_accept = 3;
static float cfg_step[MAX_STEPS] = { 350.0f, 275.0f, 200.0f };

static struct { float d; int n; } g_class[MAX_CLASS];
static int g_nclass;

static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (g_lines > 4000) return;
#ifndef FP_TEST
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

static void build_classes(void)
{
    g_nclass = 0;
    if (cfg_minpoints < 1) cfg_minpoints = 1;
    if (cfg_minpoints > MAX_ENTRY) cfg_minpoints = MAX_ENTRY;
    for (int i = 0; i < cfg_nsteps; i++) {
        if (cfg_minpoints > 1) { g_class[g_nclass].d = cfg_step[i]; g_class[g_nclass++].n = cfg_minpoints; }
        g_class[g_nclass].d = cfg_step[i]; g_class[g_nclass++].n = 1;
    }
    if (cfg_accept < 0) cfg_accept = 0;
    if (cfg_accept > g_nclass) cfg_accept = g_nclass;
}

static void load_ini(const char *ini)
{
    char v[128];
    if (ini) {
        cfg_enabled      = GetPrivateProfileIntA(FP_SECT, "Enabled", 1, ini);
        cfg_log          = GetPrivateProfileIntA(FP_SECT, "Log", 1, ini);
        cfg_flags        = GetPrivateProfileIntA(FP_SECT, "PickFlags", 1, ini);
        cfg_side         = GetPrivateProfileIntA(FP_SECT, "PickSide", 1, ini);
        cfg_user_attacks = GetPrivateProfileIntA(FP_SECT, "UserAttacks", 1, ini);
        cfg_minpoints    = GetPrivateProfileIntA(FP_SECT, "MinPoints", 2, ini);
        cfg_accept       = GetPrivateProfileIntA(FP_SECT, "Accept", 3, ini);
        GetPrivateProfileStringA(FP_SECT, "Steps", "", v, sizeof v, ini);
        int n = 0;
        for (char *t = strtok(v, ", \t"); t && n < MAX_STEPS; t = strtok(NULL, ", \t")) {
            double d = strtod(t, NULL);
            if (d >= 1.0 && d <= 100000.0 && (n == 0 || (float)d < cfg_step[n - 1])) cfg_step[n++] = (float)d;   /* finite, falling */
        }
        if (n) cfg_nsteps = n;
    }
    build_classes();
}

/* ---------------------------------------------------------------- PE helpers */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text;
static uint8_t *g_base;

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((char *)sh[i].Name, ".text", 8)) { g_text.p = base + sh[i].VirtualAddress; g_text.n = sh[i].Misc.VirtualSize; }
    return g_text.p != NULL;
}
static int in_text(const void *a) { return (uint8_t *)a >= g_text.p && (uint8_t *)a < g_text.p + g_text.n; }
static int in_image(const void *a)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    return (uint8_t *)a >= g_base && (uint8_t *)a < g_base + nt->OptionalHeader.SizeOfImage;
}
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

typedef struct { uint8_t b[192], m[192]; size_t n; } Pat;
static void pat_parse(Pat *p, const char *s)
{
    p->n = 0;
    while (*s && p->n < sizeof p->b) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { p->b[p->n] = 0; p->m[p->n] = 0; }
        else { p->b[p->n] = (uint8_t)strtoul((char[]){ s[0], s[1], 0 }, NULL, 16); p->m[p->n] = 1; }
        p->n++; s += 2;
    }
}
static int pat_at(const Pat *p, const uint8_t *q)
{
    for (size_t i = 0; i < p->n; i++) if (p->m[i] && q[i] != p->b[i]) return 0;
    return 1;
}
static int pat_find(const char *text, uint8_t *lo, size_t n, uint8_t **first)
{
    Pat p; pat_parse(&p, text);
    int hits = 0; size_t k = 0;
    while (k < p.n && !p.m[k]) k++;
    if (k == p.n || p.n > n) return 0;
    for (size_t i = 0; i + p.n <= n; i++)
        if (lo[i + k] == p.b[k] && pat_at(&p, lo + i)) { if (!hits && first) *first = lo + i; hits++; }
    return hits;
}

/* ---------------------------------------------------------------- engine bindings */
typedef void (*SortFn)(void *begin, void *end, size_t count, uint64_t arg);
typedef char (*EqFn)(const void *name_a, const void *name_b);

static uint8_t  *g_site_sort;           /* the E8 that calls the flag sort inside the flag pick */
static uint8_t  *g_site_swap;           /* mov [rcx+449h],al (6 bytes) inside the side swap */
static SortFn    f_sort, orig_sort;
static EqFn      f_eq;
static uint8_t ***g_list_beg, ***g_list_end;
static uint8_t  *g_team_user, *g_team_bot;

/* used = esi, selectable = ebx, both cut to the flag count (game+3C0h / +3C8h) */
static const char SIG_PICK_USED[] =
    "8B 34 CF 8B 5C CF 04 49 8B 86 C8 03 00 00 49 2B 86 C0 03 00 00 48 C1 F8 03 3B C6 0F 4C F0 3B C3 0F 4C D8";
/* the sort call (rcx begin, rdx end, r8 count), then the shuffle over the first ebx entries of [r14+3C0h] */
static const char SIG_PICK_CALL[] =
    "49 8B 96 C8 03 00 00 44 0F B6 4D 6F 4C 8B C2 4C 2B C1 49 C1 F8 03 E8 ?? ?? ?? ?? 4D 8B 96 C0 03 00 00 48 63 C3";
/* the cut: end = begin + r15*8, then used stored at +368h / +36Ch */
static const char SIG_PICK_CUT[] =
    "49 8B 86 C0 03 00 00 4A 8D 0C F8 49 3B 8E C8 03 00 00 74 07 49 89 8E C8 03 00 00 49 8B CE 41 89 B6 68 03 00 00";
/* side swap: generator step, bit 8 -> [rcx+449h]; then the map point list and "team == r13" (user) at +E8h */
static const char SIG_SWAP[] =
    "05 31 1D A0 2A 89 81 18 04 00 00 C1 E8 08 24 01 88 81 49 04 00 00 48 8B 1D ?? ?? ?? ?? 48 3B 1D ?? ?? ?? ?? "
    "0F 84 ?? ?? ?? ?? 48 8B 0B 49 8B D5 48 81 C1 E8 00 00 00 E8 ?? ?? ?? ??";
/* its head: rdi = bot team name, r13 = user team name, r14 = game */
static const char SIG_SWAP_HEAD[] =
    "48 8D 3D ?? ?? ?? ?? 4C 89 60 20 4C 89 68 E8 4C 8D 2D ?? ?? ?? ?? 4C 89 70 E0 4C 8B F1 69 81 18 04 00 00 ED A3 F8 7F";
/* is-attacking test: session = [game+458h]; AI defends ([session+248h]) -> the user's team, else the bot's */
static const char SIG_ATTACKER[] =
    "48 8B 80 58 04 00 00 48 8D 0D ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? 80 B8 48 02 00 00 00 48 0F 45 D1";

static const char *find_all(uint8_t *base)
{
    uint8_t *p = NULL, *q = NULL, *h = NULL, *a = NULL;
    g_site_sort = g_site_swap = NULL; f_sort = NULL; f_eq = NULL; g_list_beg = g_list_end = NULL;
    g_team_user = g_team_bot = NULL;
    if (!get_sections(base)) return "no .text section";
    int n = pat_find(SIG_PICK_USED, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "flag pick (used / selectable) ambiguous" : "flag pick not found (no conquest code in this exe)";
    if (pat_find(SIG_PICK_CALL, p, 0xC0, &q) != 1) return "flag sort call not recognised";
    if (pat_find(SIG_PICK_CUT, q, 0x100, NULL) != 1) return "flag cut not recognised";
    uint8_t *site = q + 22, *sort = rel32(site, 5);
    if (!in_text(sort)) return "flag sort target out of .text";
    n = pat_find(SIG_SWAP, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "side swap ambiguous" : "side swap not found";
    uint8_t *lb = rel32(p + 22, 7), *le = rel32(p + 29, 7), *eq = rel32(p + 55, 5);
    if (le != lb + 8 || !in_image(lb) || in_text(lb)) return "map point list globals not recognised";
    if (!in_text(eq)) return "name equality target out of .text";
    if (p - g_text.p < 0x80 || pat_find(SIG_SWAP_HEAD, p - 0x80, 0x80, &h) != 1) return "side swap head not recognised";
    uint8_t *bot = rel32(h, 7), *user = rel32(h + 15, 7);
    if (!in_image(bot) || in_text(bot) || !in_image(user) || in_text(user) || bot == user) return "team name globals not recognised";
    if (pat_find(SIG_ATTACKER, g_text.p, g_text.n, &a) != 1) return "attacker test (session+0x248) not recognised";
    if (rel32(a + 7, 7) != user || rel32(a + 14, 7) != bot) return "attacker test does not name the same two teams";
    g_site_sort = site; f_sort = (SortFn)sort; g_site_swap = p + 16; f_eq = (EqFn)eq;
    g_list_beg = (uint8_t ***)lb; g_list_end = (uint8_t ***)le; g_team_user = user; g_team_bot = bot;
    return NULL;
}

/* ---------------------------------------------------------------- the rule (pure) */
typedef struct { float x, y; } P2;

static float dist_m(P2 a, P2 b) { float dx = a.x - b.x, dy = a.y - b.y; return sqrtf(dx * dx + dy * dy) / UNITS_PER_M; }

/* class of one map side for a flag set: index into g_class (0 = best), g_nclass = none */
static int side_class(const P2 *flag, const int *set, int nset, const P2 *ent, int nent)
{
    float nearest[MAX_ENTRY];
    for (int e = 0; e < nent; e++) {
        float m = 1e30f;
        for (int k = 0; k < nset; k++) { float d = dist_m(ent[e], flag[set[k]]); if (d < m) m = d; }
        nearest[e] = m;
    }
    for (int c = 0; c < g_nclass; c++) {
        int cnt = 0;
        for (int e = 0; e < nent; e++) if (nearest[e] >= g_class[c].d) cnt++;
        if (cnt >= g_class[c].n) return c;
    }
    return g_nclass;
}

static uint32_t mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; h ^= h >> 16;
    return h;
}

/* Draws the flag set: out[0..used) = indexes into flag[0..nsel). Returns the class of the drawn set, -1 = no pick
   (leave the engine alone). *n_ok = sets that could be drawn, *n_all = all sets. */
static int pick_flags(const P2 *flag, int nsel, int used, const P2 *side0, int n0, const P2 *side1, int n1,
                      uint32_t seed, int *out, int *n_ok, int *n_all)
{
    if (used < 1 || used >= nsel || nsel > MAX_FLAGS || n0 < 1 || n1 < 1) return -1;
    int set[MAX_FLAGS], best = g_nclass + 1, all = 0;
    static uint8_t cls[4096];
    for (int i = 0; i < used; i++) set[i] = i;
    for (;;) {                                              /* every combination, lexicographic */
        int c0 = side_class(flag, set, used, side0, n0), c1 = side_class(flag, set, used, side1, n1);
        int c = c0 < c1 ? c0 : c1;
        if (all >= (int)sizeof cls) return -1;
        cls[all++] = (uint8_t)c;
        if (c < best) best = c;
        int i = used - 1;
        while (i >= 0 && set[i] == nsel - used + i) i--;
        if (i < 0) break;
        set[i]++;
        for (int k = i + 1; k < used; k++) set[k] = set[k - 1] + 1;
    }
    int lim = best < cfg_accept - 1 ? cfg_accept - 1 : best, ok = 0;
    for (int i = 0; i < all; i++) if (cls[i] <= lim) ok++;
    *n_ok = ok; *n_all = all;
    if (!ok) return -1;
    int want = (int)(mix(seed, 0x464C4147u) % (uint32_t)ok), at = 0, seen = 0;
    for (int i = 0; i < used; i++) set[i] = i;
    for (;;) {
        if (cls[at] <= lim) { if (seen == want) break; seen++; }
        at++;
        int i = used - 1;
        while (i >= 0 && set[i] == nsel - used + i) i--;
        if (i < 0) return -1;
        set[i]++;
        for (int k = i + 1; k < used; k++) set[k] = set[k - 1] + 1;
    }
    memcpy(out, set, sizeof(int) * (size_t)used);
    return cls[at];
}

/* ---------------------------------------------------------------- reading the map */
typedef struct {
    int nflag, n[2];                    /* side 0 = the user's entry points as the map has them, side 1 = the bot's */
    P2  flag[MAX_FLAGS], ent[2][MAX_ENTRY];
    char fname[MAX_FLAGS][8], ename[2][MAX_ENTRY][8];
    const char *err;
} MapInfo;

static int read_pos(const uint8_t *mp, P2 *out)
{
    const uint8_t *ent = *(const uint8_t **)(mp + MP_ENTITY);
    if (!ent) return 0;
    const float *p = (const float *)(ent + ENT_POS);
    if (!(p[0] == p[0]) || !(p[1] == p[1]) || fabsf(p[0]) > 1e6f || fabsf(p[1]) > 1e6f) return 0;
    out->x = p[0]; out->y = p[1];
    return 1;
}
static void read_name(const uint8_t *mp, char *out, size_t cap)
{
    const MsString *s = (const MsString *)(mp + MP_NAME);
    out[0] = 0;
    if (ms_ok(s)) { size_t n = s->size < cap - 1 ? s->size : cap - 1; memcpy(out, ms_cstr(s), n); out[n] = 0; }
}

/* flags = [fb, fe); entry points = every other map point whose team is the user's (side 0) or the bot's (side 1) */
static void read_map(uint8_t **fb, uint8_t **fe, MapInfo *m)
{
    memset(m, 0, sizeof *m);
    size_t nf = (size_t)(fe - fb);
    if (nf < 1 || nf > MAX_FLAGS) { m->err = "flag count out of range"; return; }
    for (size_t i = 0; i < nf; i++) {
        if (!fb[i] || !read_pos(fb[i], &m->flag[i])) { m->err = "a flag has no usable position"; return; }
        read_name(fb[i], m->fname[i], sizeof m->fname[i]);
    }
    m->nflag = (int)nf;
    uint8_t **lb = *g_list_beg, **le = *g_list_end;
    if (!lb || le < lb || le - lb > 4096) { m->err = "map point list not usable"; return; }
    for (uint8_t **it = lb; it != le; it++) {
        uint8_t *mp = *it;
        if (!mp) continue;
        int is_flag = 0;
        for (size_t i = 0; i < nf; i++) if (fb[i] == mp) is_flag = 1;
        if (is_flag) continue;
        int side = f_eq(mp + MP_TEAM, g_team_user) ? 0 : f_eq(mp + MP_TEAM, g_team_bot) ? 1 : -1;
        if (side < 0) continue;
        if (m->n[side] >= MAX_ENTRY) { m->err = "too many entry points"; return; }
        if (!read_pos(mp, &m->ent[side][m->n[side]])) { m->err = "an entry point has no usable position"; return; }
        read_name(mp, m->ename[side][m->n[side]], sizeof m->ename[side][0]);
        m->n[side]++;
    }
    if (!m->n[0] || !m->n[1]) { m->err = "a team has no entry points"; return; }
    /* positions that are all the same point = not the offset this was written for */
    float spread = 0.0f;
    for (int i = 1; i < m->nflag; i++) { float d = dist_m(m->flag[0], m->flag[i]); if (d > spread) spread = d; }
    for (int s = 0; s < 2; s++) for (int i = 0; i < m->n[s]; i++) { float d = dist_m(m->flag[0], m->ent[s][i]); if (d > spread) spread = d; }
    if (spread < 50.0f || spread > 20000.0f) m->err = "positions not plausible (map under 50 m or over 20 km across)";
}

/* -1 unknown, 0 the bot attacks, 1 the user attacks */
static int user_attacks(const uint8_t *game)
{
    const uint8_t *ses = *(const uint8_t **)(game + G_SESSION);
    if (!ses) return -1;
    return ses[S_AIDEF] ? 1 : 0;
}

/* ---------------------------------------------------------------- hooks */
static uint8_t *g_pick_game;            /* the game the last flag pick ran for */
static int      g_battles;

static void log_map(const MapInfo *m)
{
    char line[768]; size_t n = 0;
    for (int i = 0; i < m->nflag; i++)
        n += (size_t)snprintf(line + n, sizeof line - n, " %s(%.0f,%.0f)", m->fname[i], m->flag[i].x / UNITS_PER_M, m->flag[i].y / UNITS_PER_M);
    logf_("    flags, metres:%s", line);
    for (int s = 0; s < 2; s++) {
        n = 0;
        for (int i = 0; i < m->n[s]; i++)
            n += (size_t)snprintf(line + n, sizeof line - n, " %s(%.0f,%.0f)", m->ename[s][i], m->ent[s][i].x / UNITS_PER_M, m->ent[s][i].y / UNITS_PER_M);
        logf_("    %s team's entry points before the swap:%s", s ? "bot" : "user", line);
    }
}
static const char *class_text(int c, char *buf, size_t cap)
{
    if (c < 0 || c >= g_nclass) snprintf(buf, cap, "under %.0f m", g_class[g_nclass - 1].d);
    else snprintf(buf, cap, "%d point%s at %.0f m+", g_class[c].n, g_class[c].n > 1 ? "s" : "", g_class[c].d);
    return buf;
}

/* replaces the flag sort call: sorts, then moves the drawn set to the front; returns the new "selectable" */
static int hk_sort(uint8_t **begin, uint8_t **end, size_t count, uint64_t arg, uint8_t *game, uint64_t rbx, uint64_t rsi)
{
    int selectable = (int)(uint32_t)rbx, used = (int)(uint32_t)rsi;
    orig_sort(begin, end, count, arg);
    g_pick_game = NULL;
    if (!game) return selectable;
    g_pick_game = game;
    g_battles++;
    int who = user_attacks(game);
    if (!cfg_flags || who < 0 || (who == 1 && !cfg_user_attacks) || used < 1 || used >= selectable || selectable > (int)(end - begin)) {
        if (cfg_log) logf_("[battle %d] flag pick left to the engine (%s) | used %d of %d selectable, %d flags", g_battles,
                           !cfg_flags ? "PickFlags=0" : who < 0 ? "no session" : (who == 1 && !cfg_user_attacks) ? "the user attacks, UserAttacks=0" : "nothing to choose",
                           used, selectable, (int)(end - begin));
        return selectable;
    }
    MapInfo m; read_map(begin, end, &m);
    if (m.err) { if (cfg_log) logf_("[battle %d] flag pick left to the engine: %s", g_battles, m.err); return selectable; }
    int set[MAX_FLAGS], n_ok = 0, n_all = 0;
    uint32_t seed = mix(*(uint32_t *)(game + G_SEED), 0x51DEu);
    int c = pick_flags(m.flag, selectable, used, m.ent[0], m.n[0], m.ent[1], m.n[1], seed, set, &n_ok, &n_all);
    if (c < 0) { if (cfg_log) logf_("[battle %d] flag pick left to the engine: no set could be scored", g_battles); return selectable; }
    uint8_t *front[MAX_FLAGS], *rest[MAX_FLAGS]; int nfr = 0, nre = 0;
    for (int i = 0; i < selectable; i++) {
        int in = 0;
        for (int k = 0; k < used; k++) if (set[k] == i) in = 1;
        if (in) front[nfr++] = begin[i]; else rest[nre++] = begin[i];
    }
    memcpy(begin, front, sizeof(uint8_t *) * (size_t)nfr);
    memcpy(begin + nfr, rest, sizeof(uint8_t *) * (size_t)nre);
    if (cfg_log) {
        char names[128], cb[48]; size_t n = 0;
        for (int k = 0; k < used; k++) n += (size_t)snprintf(names + n, sizeof names - n, "%s%s", k ? "+" : "", m.fname[set[k]]);
        logf_("[battle %d] %s attacks | flags %s (%d of %d sets could be drawn; best side has %s)", g_battles,
              who ? "the user" : "the bot", names, n_ok, n_all, class_text(c, cb, sizeof cb));
        log_map(&m);
    }
    return used;
}

/* replaces the store of the SwappedSides bit: returns the bit to store */
static uint8_t hk_swap(uint8_t *game, uint8_t engine_bit)
{
    engine_bit &= 1;
    if (!cfg_side || !game) return engine_bit;
    int who = user_attacks(game);
    if (who < 0 || (who == 1 && !cfg_user_attacks)) return engine_bit;
    uint8_t **fb = *(uint8_t ***)(game + G_FLAGS), **fe = *(uint8_t ***)(game + G_FLAGS + 8);
    if (!fb || fe <= fb) return engine_bit;
    /* the flags in play are [fb, fe). Entry points are told from flags by their team, so the flags that were
       cut off need no list here. */
    MapInfo m;
    if ((size_t)(fe - fb) > MAX_FLAGS) return engine_bit;
    read_map(fb, fe, &m);
    if (m.err) { if (cfg_log) logf_("[battle %d] side left to the engine: %s", g_battles, m.err); return engine_bit; }
    int set[MAX_FLAGS];
    for (int i = 0; i < m.nflag; i++) set[i] = i;
    /* not swapped: the user enters on side 0, the bot on side 1. Swapped: the other way round. */
    int att = who ? 0 : 1;                                  /* the attacker's side when not swapped */
    int c_keep = side_class(m.flag, set, m.nflag, m.ent[att], m.n[att]);
    int c_swap = side_class(m.flag, set, m.nflag, m.ent[1 - att], m.n[1 - att]);
    uint8_t bit = c_swap < c_keep ? 1 : c_keep < c_swap ? 0 : engine_bit;
    if (cfg_log) {
        char a[48], b[48], names[128]; size_t n = 0;
        for (int i = 0; i < m.nflag; i++) n += (size_t)snprintf(names + n, sizeof names - n, "%s%s", i ? "+" : "", m.fname[i]);
        logf_("[battle %d] side: flags in play %s | %s enters from side %c (%s) | other side %s | engine bit %d -> SwappedSides %d%s", g_battles, names,
              who ? "the user" : "the bot", m.ename[bit ? 1 - att : att][0][0] ? m.ename[bit ? 1 - att : att][0][0] : '?',
              class_text(bit ? c_swap : c_keep, a, sizeof a), class_text(bit ? c_keep : c_swap, b, sizeof b), engine_bit, bit,
              c_keep == c_swap ? " (equal: the engine's bit stands)" : "");
        if (game != g_pick_game) log_map(&m);
    }
    return bit;
}

/* ---------------------------------------------------------------- patching */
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

/* stub 1 (replaces the sort call): hk_sort(rcx, rdx, r8, r9, r14 = game, rbx = selectable, rsi = used) -> ebx */
static const uint8_t STUB_SORT[] = {
    0x48, 0x83, 0xEC, 0x38,                         /* sub  rsp,38h            */
    0x4C, 0x89, 0x74, 0x24, 0x20,                   /* mov  [rsp+20h],r14      */
    0x48, 0x89, 0x5C, 0x24, 0x28,                   /* mov  [rsp+28h],rbx      */
    0x48, 0x89, 0x74, 0x24, 0x30,                   /* mov  [rsp+30h],rsi      */
    0xFF, 0x15, 0x09, 0x00, 0x00, 0x00,             /* call [rip+9]            */
    0x8B, 0xD8,                                     /* mov  ebx,eax            */
    0x48, 0x83, 0xC4, 0x38,                         /* add  rsp,38h            */
    0xC3,                                           /* ret                     */
    0xCC, 0xCC                                      /* pad; the 8-byte target follows at +22h */
};
/* stub 2 (replaces mov [rcx+449h],al): al = hk_swap(r14 = game, al); mov [r14+449h],al */
static const uint8_t STUB_SWAP[] = {
    0x48, 0x83, 0xEC, 0x28,                         /* sub  rsp,28h            */
    0x49, 0x8B, 0xCE,                               /* mov  rcx,r14            */
    0x0F, 0xB6, 0xD0,                               /* movzx edx,al            */
    0xFF, 0x15, 0x0E, 0x00, 0x00, 0x00,             /* call [rip+0Eh]          */
    0x41, 0x88, 0x86, 0x49, 0x04, 0x00, 0x00,       /* mov  [r14+449h],al      */
    0x48, 0x83, 0xC4, 0x28,                         /* add  rsp,28h            */
    0xC3,                                           /* ret                     */
    0xCC, 0xCC                                      /* pad; the 8-byte target follows at +1Eh */
};
#define STUB_SORT_AT 0x00
#define STUB_SWAP_AT 0x40
static uint8_t *g_page;

static const char *patch_sites(void)
{
    static const uint8_t swap_store[6] = { 0x88, 0x81, 0x49, 0x04, 0x00, 0x00 };
    if (g_site_sort[0] != 0xE8 || rel32(g_site_sort, 5) != (uint8_t *)f_sort) return "sort call site changed (patched by another dll?)";
    if (memcmp(g_site_swap, swap_store, 6)) return "side swap store changed (patched by another dll?)";
    uint8_t *page = alloc_near(g_text.p, g_text.p + g_text.n);
    if (!page) return "no memory near the exe";
    void *t1 = (void *)hk_sort, *t2 = (void *)hk_swap;
    memset(page, 0xCC, 0x1000);
    memcpy(page + STUB_SORT_AT, STUB_SORT, sizeof STUB_SORT); memcpy(page + STUB_SORT_AT + sizeof STUB_SORT, &t1, 8);
    memcpy(page + STUB_SWAP_AT, STUB_SWAP, sizeof STUB_SWAP); memcpy(page + STUB_SWAP_AT + sizeof STUB_SWAP, &t2, 8);
    DWORD old;
    if (!VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old)) return "thunk page not executable";
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    int64_t d1 = (int64_t)(page + STUB_SORT_AT - (g_site_sort + 5)), d2 = (int64_t)(page + STUB_SWAP_AT - (g_site_swap + 5));
    if (d1 > 0x7FFFFFF0LL || d1 < -0x7FFFFFF0LL || d2 > 0x7FFFFFF0LL || d2 < -0x7FFFFFF0LL) return "thunk out of reach";
    int32_t r1 = (int32_t)d1, r2 = (int32_t)d2;
    DWORD o1, o2;
    if (!VirtualProtect(g_site_sort, 5, PAGE_EXECUTE_READWRITE, &o1)) return "sort call site not writable";
    if (!VirtualProtect(g_site_swap, 6, PAGE_EXECUTE_READWRITE, &o2)) { VirtualProtect(g_site_sort, 5, o1, &old); return "side swap store not writable"; }
    orig_sort = f_sort;
    g_page = page;
    uint8_t call2[6] = { 0xE8, 0, 0, 0, 0, 0x90 };          /* call stub ; nop */
    memcpy(call2 + 1, &r2, 4);
    memcpy(g_site_swap, call2, 6);
    memcpy(g_site_sort + 1, &r1, 4);
    VirtualProtect(g_site_swap, 6, o2, &old);
    VirtualProtect(g_site_sort, 5, o1, &old);
    FlushInstructionCache(GetCurrentProcess(), g_site_sort, 5);
    FlushInstructionCache(GetCurrentProcess(), g_site_swap, 6);
    return NULL;
}

#ifndef FP_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM FlagPick %s] NOT installed: %s", FP_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM FlagPick %s] Enabled=0: not installed", FP_VERSION); return; }
    if ((err = patch_sites())) { logf_("[GEM FlagPick %s] NOT installed: %s", FP_VERSION, err); return; }
    char steps[128]; size_t n = 0;
    for (int i = 0; i < g_nclass; i++) n += (size_t)snprintf(steps + n, sizeof steps - n, "%s%.0f m x%d", i ? ", " : "", g_class[i].d, g_class[i].n);
    logf_("[GEM FlagPick %s] installed | flag sort call exe+0x%llX -> exe+0x%llX | side swap store exe+0x%llX | map points exe+0x%llX | "
          "teams user exe+0x%llX bot exe+0x%llX | name equality exe+0x%llX",
          FP_VERSION, OFF(g_site_sort), OFF(f_sort), OFF(g_site_swap), OFF(g_list_beg), OFF(g_team_user), OFF(g_team_bot), OFF(f_eq));
    logf_("  PickFlags=%d PickSide=%d UserAttacks=%d | classes, best first: %s | the first %d are accepted outright", cfg_flags, cfg_side, cfg_user_attacks, steps, cfg_accept);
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
        if (strstr(nm, "_ed")) return TRUE;                                 /* no conquest in the editor */
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_server") ? "_server" : "");
        load_ini(ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* fp_test.exe                 the rule and both hooks on fake games built from every conquest map (maps.inc)
   fp_test.exe <exe> [none]    the finder + patches on that mapped exe ("none" = must find nothing)
   fp_test.exe ini <file>      the ini as the dll reads it */
typedef struct { const char *name; float flag[5][2]; float a[4][2]; float b[4][2]; } TMap;
static const TMap T_MAPS[] = {
#include "maps.inc"
};
#define T_NMAPS ((int)(sizeof T_MAPS / sizeof T_MAPS[0]))

static __attribute__((aligned(16))) uint8_t t_game[0x800], t_ses[0x400], t_ent[13][0x100], t_mp[13][0x200], t_user[0x60], t_bot[0x60];
static uint8_t *t_all[13], **t_lb, **t_le, *t_flagvec[8];
static int t_sorted;
static void t_sort(void *b, void *e, size_t n, uint64_t a) { (void)b; (void)e; (void)n; (void)a; t_sorted++; }
static char t_eq(const void *a, const void *b) { return *(const uint8_t *)a == *(const uint8_t *)b; }

static void t_point(int k, const char *name, float x, float y, uint8_t team)
{
    memset(t_ent[k], 0, sizeof t_ent[k]); memset(t_mp[k], 0, sizeof t_mp[k]);
    ((float *)(t_ent[k] + ENT_POS))[0] = x; ((float *)(t_ent[k] + ENT_POS))[1] = y;
    *(uint8_t **)(t_mp[k] + MP_ENTITY) = t_ent[k];
    MsString *s = (MsString *)(t_mp[k] + MP_NAME);
    strcpy(s->u.buf, name); s->size = strlen(name); s->cap = 15;
    t_mp[k][MP_TEAM] = team;
    t_all[k] = t_mp[k];
}
/* a fake game on map i: flags 0-4, a = 5-8, b = 9-12. user_side 'a' = the map's a points are the user's team. */
static void t_setup(const TMap *m, int ai_defends, char user_side, uint32_t seed)
{
    char nm[8];
    memset(t_game, 0, sizeof t_game); memset(t_ses, 0, sizeof t_ses);
    t_user[0] = 1; t_bot[0] = 2;
    for (int f = 0; f < 5; f++) { snprintf(nm, sizeof nm, "f%d", f + 1); t_point(f, nm, m->flag[f][0], m->flag[f][1], 0); }
    for (int i = 0; i < 4; i++) { snprintf(nm, sizeof nm, "a%d", i + 1); t_point(5 + i, nm, m->a[i][0], m->a[i][1], user_side == 'a' ? 1 : 2); }
    for (int i = 0; i < 4; i++) { snprintf(nm, sizeof nm, "b%d", i + 1); t_point(9 + i, nm, m->b[i][0], m->b[i][1], user_side == 'a' ? 2 : 1); }
    t_lb = t_all; t_le = t_all + 13; g_list_beg = &t_lb; g_list_end = &t_le;
    g_team_user = t_user; g_team_bot = t_bot; f_eq = t_eq; orig_sort = t_sort;
    *(uint8_t **)(t_game + G_SESSION) = t_ses; t_ses[S_AIDEF] = (uint8_t)ai_defends;
    *(uint32_t *)(t_game + G_SEED) = seed;
    for (int f = 0; f < 5; f++) t_flagvec[f] = t_mp[f];
    *(uint8_t ***)(t_game + G_FLAGS) = t_flagvec; *(uint8_t ***)(t_game + G_FLAGS + 8) = t_flagvec + 5;
}
/* the engine's part after hook 1: shuffle the first sel, cut to used */
static void t_engine_cut(int sel, int used, uint32_t *rng)
{
    for (int i = 1; i < sel; i++) {
        *rng = *rng * 0x7ff8a3edu + 0x2aa01d31u;
        int j = (int)((*rng >> 8) % (uint32_t)(i + 1));
        uint8_t *t = t_flagvec[i]; t_flagvec[i] = t_flagvec[j]; t_flagvec[j] = t;
    }
    *(uint8_t ***)(t_game + G_FLAGS + 8) = t_flagvec + used;
}
static float t_best_entry(const TMap *m, const float (*ent)[2], int used)
{
    float best = 0.0f;
    for (int e = 0; e < 4; e++) {
        float nr = 1e30f;
        for (int k = 0; k < used; k++) {
            int f = (int)(t_flagvec[k] - t_mp[0]) / (int)sizeof t_mp[0];
            float d = dist_m((P2){ ent[e][0], ent[e][1] }, (P2){ m->flag[f][0], m->flag[f][1] });
            if (d < nr) nr = d;
        }
        if (nr > best) best = nr;
    }
    return best;
}

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 2 && !strcmp(argv[1], "ini")) {
        load_ini(argv[2]);
        printf("ini %s: Enabled=%d Log=%d PickFlags=%d PickSide=%d UserAttacks=%d MinPoints=%d Accept=%d | classes:", argv[2],
               cfg_enabled, cfg_log, cfg_flags, cfg_side, cfg_user_attacks, cfg_minpoints, cfg_accept);
        for (int i = 0; i < g_nclass; i++) printf(" %.0fx%d", g_class[i].d, g_class[i].n);
        printf("  %s\n", g_nclass == 6 && cfg_accept == 3 ? "OK" : "FAIL (not the shipped defaults)");
        return g_nclass == 6 && cfg_accept == 3 ? 0 : 1;
    }
    if (argc > 1) {
        HMODULE mod = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!mod) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
        const char *err = find_all((uint8_t *)mod);
        if (argc > 2 && !strcmp(argv[2], "none")) {
            printf("%s: %s\n", argv[1], err ? err : "FOUND, but nothing was expected: FAIL");
            return err ? 0 : 1;
        }
        if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
        printf("%s:\n  flag sort call exe+0x%llX -> exe+0x%llX | side swap store exe+0x%llX\n  map points exe+0x%llX / +0x%llX | user team exe+0x%llX bot team exe+0x%llX | name equality exe+0x%llX\n",
               argv[1], OFF(g_site_sort), OFF(f_sort), OFF(g_site_swap), OFF(g_list_beg), OFF(g_list_end), OFF(g_team_user), OFF(g_team_bot), OFF(f_eq));
        uint8_t b1[5], b2[6]; memcpy(b1, g_site_sort, 5); memcpy(b2, g_site_swap, 6);
        err = patch_sites();
        int ok = !err && g_site_sort[0] == 0xE8 && memcmp(b1, g_site_sort, 5) && g_site_swap[0] == 0xE8 && g_site_swap[5] == 0x90;
        if (ok) {
            uint8_t *s1 = rel32(g_site_sort, 5), *s2 = rel32(g_site_swap, 5);
            void *to1 = NULL, *to2 = NULL;
            ok = s1 == g_page + STUB_SORT_AT && s2 == g_page + STUB_SWAP_AT && !memcmp(s1, STUB_SORT, sizeof STUB_SORT) && !memcmp(s2, STUB_SWAP, sizeof STUB_SWAP);
            /* the two rip-relative calls must load exactly the 8 bytes behind each stub */
            uint8_t *c1 = s1 + 19, *c2 = s2 + 10;
            ok = ok && rel32(c1, 6) == s1 + sizeof STUB_SORT && rel32(c2, 6) == s2 + sizeof STUB_SWAP;
            memcpy(&to1, s1 + sizeof STUB_SORT, 8); memcpy(&to2, s2 + sizeof STUB_SWAP, 8);
            ok = ok && to1 == (void *)hk_sort && to2 == (void *)hk_swap && orig_sort == f_sort;
        }
        const char *again = patch_sites();
        printf("  patches: %s | second patch refused: %s  %s\n", err ? err : "written", again ? again : "NO", ok && again ? "OK" : "FAIL");
        if (!(ok && again)) return 1;
        /* run both stubs for real: stub 1 must hand r14 / rbx / rsi over and put the answer in ebx; stub 2 must
           store the answer at [r14+449h]. Done through two small callers that set the registers. */
        static const uint8_t CALL1[] = {                     /* int call1(stub, game, sel, used, begin, end) */
            0x53, 0x56, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20,                 /* push rbx; push rsi; push r14; sub rsp,20h */
            0x48, 0x8B, 0xC1, 0x4C, 0x8B, 0xF2, 0x49, 0x8B, 0xD8, 0x49, 0x8B, 0xF1, /* mov rax,rcx; mov r14,rdx; mov rbx,r8; mov rsi,r9 */
            0x48, 0x8B, 0x4C, 0x24, 0x60, 0x48, 0x8B, 0x54, 0x24, 0x68,     /* mov rcx,[rsp+60h]; mov rdx,[rsp+68h] */
            0x4C, 0x8B, 0xC2, 0x4C, 0x2B, 0xC1, 0x49, 0xC1, 0xF8, 0x03,     /* mov r8,rdx; sub r8,rcx; sar r8,3 */
            0x45, 0x33, 0xC9, 0xFF, 0xD0,                                   /* xor r9d,r9d; call rax */
            0x8B, 0xC3, 0x48, 0x83, 0xC4, 0x20, 0x41, 0x5E, 0x5E, 0x5B, 0xC3 /* mov eax,ebx; add rsp,20h; pop r14; pop rsi; pop rbx; ret */
        };
        static const uint8_t CALL2[] = {                     /* void call2(stub, game, bit) */
            0x41, 0x56, 0x48, 0x83, 0xEC, 0x20,                             /* push r14; sub rsp,20h */
            0x4C, 0x8B, 0xF2, 0x48, 0x8B, 0xD1, 0x41, 0x8A, 0xC0,           /* mov r14,rdx; mov rdx,rcx; mov al,r8b */
            0xFF, 0xD2, 0x48, 0x83, 0xC4, 0x20, 0x41, 0x5E, 0xC3            /* call rdx; add rsp,20h; pop r14; ret */
        };
        uint8_t *cp = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        memcpy(cp, CALL1, sizeof CALL1); memcpy(cp + 0x80, CALL2, sizeof CALL2);
        int (*call1)(void *, uint8_t *, uint64_t, uint64_t, uint8_t **, uint8_t **) = (void *)cp;
        void (*call2)(void *, uint8_t *, uint64_t) = (void *)(cp + 0x80);
        load_ini(NULL); cfg_log = 0;
        const TMap *m = NULL;
        for (int i = 0; i < T_NMAPS; i++) if (!strcmp(T_MAPS[i].name, "dcg_dubovka")) m = &T_MAPS[i];
        if (!m) { printf("  dcg_dubovka not in maps.inc: FAIL\n"); return 1; }
        t_setup(m, 0, 'a', 12345u); t_sorted = 0;
        int sel = call1(g_page + STUB_SORT_AT, t_game, 5, 3, t_flagvec, t_flagvec + 5);
        printf("  stub 1 run: sort called %d time(s), selectable 5 -> %d, used 3  %s\n", t_sorted, sel, t_sorted == 1 && sel == 3 ? "OK" : "FAIL");
        if (!(t_sorted == 1 && sel == 3)) bad++;
        uint32_t rng = 777u; t_engine_cut(sel, 3, &rng);
        t_game[G_SWAPPED] = 0x55;
        call2(g_page + STUB_SWAP_AT, t_game, 0);
        uint8_t s0 = t_game[G_SWAPPED];
        t_game[G_SWAPPED] = 0x55;
        call2(g_page + STUB_SWAP_AT, t_game, 1);
        uint8_t s1b = t_game[G_SWAPPED];
        printf("  stub 2 run: engine bit 0 -> stored %d, engine bit 1 -> stored %d  %s\n", s0, s1b, s0 <= 1 && s1b <= 1 ? "OK" : "FAIL");
        if (!(s0 <= 1 && s1b <= 1)) bad++;
        return bad ? 1 : 0;
    }

    load_ini(NULL);
    cfg_log = 0;
    /* 1. every map, both roles, both raw team layouts, 2 and 3 flags, 40 seeds: what the attacker's best entry
          point gets, engine alone vs hooks. The engine alone = a random set and a random side. */
    for (int used = 2; used <= 3; used++) {
        int n = 0, base_hot = 0, hk_hot = 0, base_350 = 0, hk_350 = 0, forced = 0, sets_seen = 0;
        double base_sum = 0, hk_sum = 0;
        for (int i = 0; i < T_NMAPS; i++) {
            const TMap *m = &T_MAPS[i];
            int seen[1 << 5] = { 0 }, distinct = 0;
            for (int role = 0; role < 2; role++) for (int lay = 0; lay < 2; lay++) for (uint32_t s = 1; s <= 40; s++) {
                uint32_t seed = mix(s, (uint32_t)(i * 4 + role * 2 + lay));
                char user_side = lay ? 'b' : 'a';
                /* engine alone */
                t_setup(m, role, user_side, seed);
                uint32_t rng = seed; t_engine_cut(5, used, &rng);
                rng = rng * 0x7ff8a3edu + 0x2aa01d31u;
                int bit = (int)((rng >> 8) & 1);
                /* attacker: role 1 (AI defends) = the user. user on map side user_side unless swapped. */
                char att_side = (role ? user_side : (user_side == 'a' ? 'b' : 'a'));
                if (bit) att_side = att_side == 'a' ? 'b' : 'a';
                float d0 = t_best_entry(m, att_side == 'a' ? m->a : m->b, used);
                /* with the hooks */
                t_setup(m, role, user_side, seed);
                int sel = hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, (uint64_t)used);
                if (sel != used) { printf("FAIL %s: hook 1 returned %d\n", m->name, sel); bad++; continue; }
                rng = seed; t_engine_cut(sel, used, &rng);
                rng = rng * 0x7ff8a3edu + 0x2aa01d31u;
                int ebit = (int)((rng >> 8) & 1);
                int hbit = hk_swap(t_game, (uint8_t)ebit);
                if (hbit != ebit) forced++;
                att_side = (role ? user_side : (user_side == 'a' ? 'b' : 'a'));
                if (hbit) att_side = att_side == 'a' ? 'b' : 'a';
                float d1 = t_best_entry(m, att_side == 'a' ? m->a : m->b, used);
                int mask = 0;
                for (int k = 0; k < used; k++) mask |= 1 << (int)((t_flagvec[k] - t_mp[0]) / (int)sizeof t_mp[0]);
                if (!seen[mask]) { seen[mask] = 1; distinct++; }
                n++; base_sum += d0; hk_sum += d1;
                if (d0 < 250.0f) base_hot++;
                if (d1 < 250.0f) hk_hot++;
                if (d0 >= 350.0f) base_350++;
                if (d1 >= 350.0f) hk_350++;
            }
            sets_seen += distinct;
        }
        printf("%d flags, %d battles on %d maps: attacker's best entry point under 250 m from a flag: engine %.1f %% -> hooks %.1f %% | 350 m or more: "
               "%.1f %% -> %.1f %% | mean %.0f m -> %.0f m | side changed in %.1f %% | %.1f of 10 flag sets seen per map\n",
               used, n, T_NMAPS, 100.0 * base_hot / n, 100.0 * hk_hot / n, 100.0 * base_350 / n, 100.0 * hk_350 / n, base_sum / n, hk_sum / n,
               100.0 * forced / n, (double)sets_seen / T_NMAPS);
        int ok = hk_hot * 4 <= base_hot || hk_hot == 0;
        printf("  %s\n", ok && hk_350 > base_350 ? "OK" : "FAIL");
        if (!(ok && hk_350 > base_350)) bad++;
    }
    /* 2. fixed cases */
#define CHECK(what, cond) do { int ok_ = (cond); printf("%-78s %s\n", what, ok_ ? "OK" : "FAIL"); if (!ok_) bad++; } while (0)
    const TMap *m = &T_MAPS[0];
    for (int i = 0; i < T_NMAPS; i++) if (!strcmp(T_MAPS[i].name, "[40k]dcg_rzhev")) m = &T_MAPS[i];
    /* Rzhev: f3 is 169 m from b4, f4 165 m from b3: with flags f3+f4+f5 the bot must not come from side b */
    t_setup(m, 0, 'a', 1u);
    t_flagvec[0] = t_mp[2]; t_flagvec[1] = t_mp[3]; t_flagvec[2] = t_mp[4];
    *(uint8_t ***)(t_game + G_FLAGS + 8) = t_flagvec + 3;
    int c_b = 0, c_a = 0; { int set[3] = { 2, 3, 4 }; P2 fl[5], ea[4], eb[4];
        for (int f = 0; f < 5; f++) fl[f] = (P2){ m->flag[f][0], m->flag[f][1] };
        for (int e = 0; e < 4; e++) { ea[e] = (P2){ m->a[e][0], m->a[e][1] }; eb[e] = (P2){ m->b[e][0], m->b[e][1] }; }
        c_a = side_class(fl, set, 3, ea, 4); c_b = side_class(fl, set, 3, eb, 4); }
    int want = c_a < c_b ? 1 : c_b < c_a ? 0 : -1;          /* bot is on b unswapped (user on a); better a = swap */
    CHECK("rzhev f3+f4+f5, bot attacks from b unless swapped: bit follows the better side",
          want < 0 ? hk_swap(t_game, 0) == 0 && hk_swap(t_game, 1) == 1 : hk_swap(t_game, 0) == want && hk_swap(t_game, 1) == want);
    printf("    side classes: a %d, b %d (lower is better)\n", c_a, c_b);
    cfg_side = 0;
    CHECK("PickSide=0: the engine's bit stands", hk_swap(t_game, 0) == 0 && hk_swap(t_game, 1) == 1);
    cfg_side = 1;
    t_ses[S_AIDEF] = 1; cfg_user_attacks = 0;
    CHECK("the user attacks, UserAttacks=0: the engine's bit stands", hk_swap(t_game, 0) == 0 && hk_swap(t_game, 1) == 1);
    t_setup(m, 1, 'a', 1u);
    CHECK("the user attacks, UserAttacks=0: selectable unchanged", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3) == 5);
    cfg_user_attacks = 1;
    CHECK("the user attacks, UserAttacks=1: a set is drawn", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3) == 3);
    t_setup(m, 0, 'a', 1u);
    CHECK("used == selectable: nothing to choose", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 3, 3) == 3);
    CHECK("selectable 4 of 5: only the first four can be drawn", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 4, 2) == 2
          && t_flagvec[0] != t_mp[4] && t_flagvec[1] != t_mp[4]);
    { int perm = 1; for (int f = 0; f < 5; f++) { int found = 0; for (int k = 0; k < 5; k++) if (t_flagvec[k] == t_mp[f]) found++; if (found != 1) perm = 0; }
      CHECK("the flag vector is still the same five flags", perm); }
    t_setup(m, 0, 'a', 1u); *(uint8_t **)(t_game + G_SESSION) = NULL;
    CHECK("no session: selectable unchanged, bit unchanged", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3) == 5 && hk_swap(t_game, 1) == 1);
    t_setup(m, 0, 'a', 1u); ((float *)(t_ent[6] + ENT_POS))[0] = NAN;
    CHECK("an entry point with a NaN position: engine left alone", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3) == 5 && hk_swap(t_game, 0) == 0);
    t_setup(m, 0, 'a', 1u); for (int k = 0; k < 13; k++) { ((float *)(t_ent[k] + ENT_POS))[0] = 5.0f; ((float *)(t_ent[k] + ENT_POS))[1] = 5.0f; }
    CHECK("every position the same point: engine left alone", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3) == 5 && hk_swap(t_game, 1) == 1);
    t_setup(m, 0, 'a', 1u); for (int k = 5; k < 9; k++) t_mp[k][MP_TEAM] = 7;
    CHECK("a team without entry points: engine left alone", hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3) == 5 && hk_swap(t_game, 1) == 1);
    t_setup(m, 0, 'a', 99u);
    { hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3); uint8_t *first[3] = { t_flagvec[0], t_flagvec[1], t_flagvec[2] };
      t_setup(m, 0, 'a', 99u); hk_sort(t_flagvec, t_flagvec + 5, 5, 0, t_game, 5, 3);
      CHECK("same seed, same set (no re-roll at a reload)", first[0] == t_flagvec[0] && first[1] == t_flagvec[1] && first[2] == t_flagvec[2]); }
    t_setup(m, 0, 'a', 1u);
    *(uint8_t ***)(t_game + G_FLAGS + 8) = t_flagvec + 1;
    { uint8_t r0 = hk_swap(t_game, 0), r1 = hk_swap(t_game, 1); CHECK("one flag in play: a bit comes back", r0 <= 1 && r1 <= 1); }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad ? 1 : 0;
}
#endif
