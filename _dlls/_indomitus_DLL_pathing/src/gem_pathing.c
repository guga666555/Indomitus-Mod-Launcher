/* GEM Pathing 0.6 - better corners and a cheaper route search for ground vehicles (Call to Arms: Gates of Hell, GEM 2, 1.069)
 *
 * Two parts, each with its own switch in the ini:
 *
 * Corners. An order's route (a few way points) becomes a drivable path in chassis slot 66: the track builder (tanks, walkers, hover) or the
 *   wheel builder. Both work with one fixed TurnRadius; where that curve does not fit they put in a full stop and a turn on the spot or a
 *   piece in reverse. Slot 66 of the track, carrier and wheel vtables is wrapped: the engine's own path is kept when it has no such stop,
 *   else the engine's builders are asked again with smaller radii and with way points that lie close together joined to one, every answer is
 *   tested with the engine's own wall test, the best one is driven. Wheeled units only with Wheels=1 (0.3: Alex saw them drive worse with it on
 *   Dec 28 2026). GEM Flyer's chassis types have vtables of their own and are not touched.
 *
 * Hull (0.4). The engine tests a path for a circle of the pather radius, a vehicle is a longer box: on bends and turns on the spot its ends swing into
 *   walls and it hangs there. The box the engine itself keeps for the unit is laid along the path; a place where it does not fit counts like five
 *   stops, and way points are also tried further away from the corner.
 *
 * Way points (0.5). The engine's thinned route puts its points against the wall behind a corner. The first thing tried is a route of my own: the way pulled
 *   tight, one point per real corner, moved into the free space there, wide curves through them. In most places that is the answer at once.
 *
 * FastSearch. The grid search (game exe+0x8C5000) looks at 8 neighbours of every cell and does a ground check on 3 lines and an obstacle trace
 *   for each, then throws the answer away when the neighbour is already known at a lower cost. Costs are never below 0, so that is known
 *   earlier: before the ground check when the neighbour costs no more than the cell itself, before the trace when it costs no more than
 *   cell + ground. Two inline patches ask the engine's own final question at those two places. The route found is the same, bit for bit.
 *   Switched off for good if the loaded obstacle table holds a cost below 0 (tested before the first search).
 *
 * Both are always installed, the switches are looked at while running: a changed ini counts from the next order on (0.2), for filming old against
 * new in one session. The launcher writes its own ini back at every start.
 *
 * The search also runs on GEM Threads' planner thread: nothing is shared but two counters. Slot 66 runs on the simulation thread.
 *
 * Build: build.bat   Offline tests: test\run_tests.sh   Notes: _notes\path_builder.md
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#define GP_VERSION "0.6.2"
#define GP_SECT    L"Pathing"

static int   gp_corners = 1, gp_wheels = 0, gp_hull = 1, gp_fast = 1, gp_measure = 0, gp_logon = 1, gp_every = 30;
static float gp_low = 0.35f;

/* ---------------------------------------------------------------- log */
#ifndef GP_TEST
static WCHAR  gp_logpath[MAX_PATH];
static HANDLE gp_logh = INVALID_HANDLE_VALUE;
#endif
static void gp_log(const char *fmt, ...)
{
    char buf[900]; va_list ap; va_start(ap, fmt); int n = vsnprintf(buf, sizeof buf - 2, fmt, ap); va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 3) n = (int)sizeof buf - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
#ifdef GP_TEST
    fwrite(buf, 1, (size_t)n, stdout); fflush(stdout);
#else
    if (gp_logh == INVALID_HANDLE_VALUE && gp_logpath[0]) gp_logh = CreateFileW(gp_logpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (gp_logh != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(gp_logh, buf, (DWORD)n, &w, NULL); }
#endif
}
static double gp_us(void) { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return 1e6 * (double)a.QuadPart / (double)f.QuadPart; }

/* ---------------------------------------------------------------- ini, read again when the file changes */
static WCHAR gp_ini[MAX_PATH]; static FILETIME gp_iniTime; static volatile LONG gp_pollAt;
static float gp_goalw = 1;                                                              /* GoalWeight: the distance left counts this many times in the search */
static void gp_readini(void)
{
    WCHAR v[32];
    gp_corners = GetPrivateProfileIntW(GP_SECT, L"Corners", 1, gp_ini) != 0; gp_wheels = GetPrivateProfileIntW(GP_SECT, L"Wheels", 0, gp_ini) != 0; gp_hull = GetPrivateProfileIntW(GP_SECT, L"Hull", 1, gp_ini) != 0; gp_fast = GetPrivateProfileIntW(GP_SECT, L"FastSearch", 1, gp_ini) != 0;
    gp_measure = GetPrivateProfileIntW(GP_SECT, L"Measure", 0, gp_ini) != 0; gp_logon = GetPrivateProfileIntW(GP_SECT, L"Log", 1, gp_ini) != 0;
    int e = GetPrivateProfileIntW(GP_SECT, L"LogSeconds", 30, gp_ini); gp_every = e < 5 || e > 3600 ? 30 : e;
    GetPrivateProfileStringW(GP_SECT, L"LowestRadius", L"0.35", v, 32, gp_ini); float f = (float)wcstod(v, NULL); gp_low = f >= .35f && f <= 1 ? f : .35f;
    GetPrivateProfileStringW(GP_SECT, L"GoalWeight", L"1", v, 32, gp_ini); f = (float)wcstod(v, NULL); gp_goalw = f >= 1 && f <= 3 ? f : 1;
}
static int gp_initime(FILETIME *t) { WIN32_FILE_ATTRIBUTE_DATA a; if (!gp_ini[0] || !GetFileAttributesExW(gp_ini, GetFileExInfoStandard, &a)) return 0; *t = a.ftLastWriteTime; return 1; }
/* seconds since the program started = the times in game.log */
static unsigned gp_clock(void)
{
    FILETIME c, x, k, u, n; GetProcessTimes(GetCurrentProcess(), &c, &x, &k, &u); GetSystemTimeAsFileTime(&n);
    return (unsigned)(((((unsigned long long)n.dwHighDateTime << 32) | n.dwLowDateTime) - (((unsigned long long)c.dwHighDateTime << 32) | c.dwLowDateTime)) / 10000000);
}
/* called before every path and search, looks at the file twice a second at most */
static void gp_poll(void)
{
    LONG t = (LONG)GetTickCount(), at = gp_pollAt; FILETIME f; if (t - at < 500 || InterlockedCompareExchange(&gp_pollAt, t, at) != at) return;
    if (!gp_initime(&f) || !CompareFileTime(&f, &gp_iniTime)) return;
    gp_iniTime = f; gp_readini();
    unsigned d = gp_clock();
    gp_log("[%02u:%02u:%02u] ini changed: corners %s, wheels %s, fast search %s, goal weight %.2f, lowest radius %.2f, measure %d", d / 3600, d / 60 % 60, d % 60, gp_corners ? "ON" : "OFF", gp_wheels ? "ON" : "OFF", gp_fast ? "ON" : "OFF", gp_goalw, gp_low, gp_measure);
}

/* ---------------------------------------------------------------- finding things in the exe */
typedef struct { uint8_t *p; size_t n; } GpSec;
static GpSec gp_text, gp_rdata, gp_data;
static uint8_t *gp_base;
#define GP_OFF(a) ((unsigned long long)((uint8_t *)(a) - gp_base))
#define GP_AT(T, p, o) (*(T *)((uint8_t *)(p) + (o)))

static int gp_sections(uint8_t *base)
{
    gp_base = base; gp_text.p = gp_rdata.p = gp_data.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        GpSec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) gp_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) gp_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) gp_data = s;
    }
    return gp_text.p && gp_rdata.p && gp_data.p;
}
static int gp_intext(const void *p) { return (const uint8_t *)p >= gp_text.p && (const uint8_t *)p < gp_text.p + gp_text.n; }

/* one place by either of two masked patterns (game + server build, editor build); NULL unless there is exactly one */
static uint8_t *gp_one(const char *a, const char *b)
{
    uint8_t *hit = NULL; int n = 0;
    for (int k = 0; k < 2; k++) {
        const char *s = k ? b : a; uint8_t v[128], m[128]; size_t len = 0;
        if (!s) continue;
        for (; *s; s += 2) { while (*s == ' ') s++; if (!*s) break; m[len] = s[0] != '?'; v[len] = m[len] ? (uint8_t)strtoul(s, NULL, 16) : 0; len++; }
        for (uint8_t *p = gp_text.p, *e = gp_text.p + gp_text.n - len; p <= e; p++) {
            p = memchr(p, v[0], (size_t)(e - p) + 1); if (!p) break;
            size_t j = 1; while (j < len && (!m[j] || p[j] == v[j])) j++;
            if (j == len) { hit = p; n++; }
        }
    }
    return n == 1 ? hit : NULL;
}
static uint8_t *gp_rel(uint8_t *at) { return at + 4 + *(int32_t *)at; }                /* where the rel32 at 'at' points */
static int gp_count(const uint8_t *p, size_t n, const char *b, size_t k) { int c = 0; for (size_t i = 0; i + k <= n; i++) c += !memcmp(p + i, b, k); return c; }

static void **gp_vtable(const char *cls)
{
    size_t m = strlen(cls) + 1; uint8_t *td = NULL;
    for (uint8_t *p = gp_data.p; p + m <= gp_data.p + gp_data.n; p++) if (*p == '.' && !memcmp(p, cls, m)) { td = p - 16; break; }
    if (!td) return NULL;
    uint32_t rva = (uint32_t)(td - gp_base);
    for (size_t i = 0; i + 24 <= gp_rdata.n; i += 4) {
        uint32_t *c = (uint32_t *)(gp_rdata.p + i);
        if (c[0] != 1 || c[3] != rva || c[1] != 0 || gp_base + c[5] != (uint8_t *)c) continue;
        for (size_t j = 0; j + 8 <= gp_rdata.n; j += 8) if (*(uint8_t **)(gp_rdata.p + j) == (uint8_t *)c) return (void **)(gp_rdata.p + j + 8);
    }
    return NULL;
}
static int gp_write(void *at, const void *b, size_t n)
{
    DWORD o; if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &o)) return 0;
    memcpy(at, b, n); VirtualProtect(at, n, o, &o); FlushInstructionCache(GetCurrentProcess(), at, n); return 1;
}
/* two pages within reach of a 32-bit jump: code, then data (apart, so that counting does not flush the code) */
static uint8_t *gp_near(void)
{
    for (int64_t d = 0x10000; d < 0x70000000; d += 0x10000) for (int s = 0; s < 2; s++) {
        uint8_t *a = (uint8_t *)(((uintptr_t)gp_text.p & ~(uintptr_t)0xFFFF) + (s ? d : -d));
        MEMORY_BASIC_INFORMATION mi; if (!VirtualQuery(a, &mi, sizeof mi) || mi.State != MEM_FREE) continue;
        uint8_t *p = VirtualAlloc(a, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); if (p) return p;
    }
    return NULL;
}

/* ---------------------------------------------------------------- corners: engine types */
enum { GP_ENT = 0x10, GP_DIR = 0x5C, GP_FLAGS = 0x3C0, GP_RADIUS = 0x7D8, GP_SEGLEN = 0xC, GP_SEGBACK = 0x10, GP_VDIR = 5, GP_VPOS = 6, GP_BUILD = 66,
    GP_AREAS = 0xA00, GP_AREAFLAG = 0x38, GP_AREASHAPE = 0x10, GP_CTXPROF = 0xD0, GP_PROFRAD = 0x20 };       /* entity: list of ground areas; area: flag 0x40 = the body, its shape on the map */
typedef struct { void *proxy; uint8_t **map; size_t mapsize, off, size; } GpDeq;        /* MSVC std::deque, one 0x18-byte piece per block */
typedef struct { float x, y, z; } GpPt;
/* a route: its way points (std::vector, the goal first) and, at the end, whether it is valid; the editor's builder stops with an assert if it is not */
typedef struct { GpPt *b, *e, *cap; uint8_t rest[0xF8]; uint8_t valid, pad[7]; } GpWay;
typedef uint64_t (*GpBuild)(void *ch, GpWay *way, GpDeq *out, uint8_t flag);
typedef void *(*GpCtxMake)(void *ctx, void *entity);
typedef void (*GpFree)(void *p);
typedef float (*GpPathCost)(void *ctx, GpDeq *path, int *at);                           /* 100000 = blocked */
typedef void *(*GpLineMake)(void *line, void *ctx, const float *from, const float *to);
typedef float (*GpLineCost)(void *line, void *hit);
typedef void (*GpSegAt)(void *seg, float t, float *out);
static void **gp_vtBox; static void **gp_vt[3]; static GpBuild gp_build[3];                                     /* track, carrier, wheel */
_Static_assert(sizeof(GpWay) == 0x118 && offsetof(GpWay, valid) == 0x110, "route");
static GpFree gp_dqFree, gp_ctxFree; static void *(*gp_new)(size_t); static GpCtxMake gp_ctxMake; static GpPathCost gp_pathCost; static GpLineMake gp_lineMake; static GpLineCost gp_lineCost;

#define GP_M      20.f          /* units in a metre */
#define GP_WALL   99999.f
#define GP_DEG    0.017453292f
#define GP_MAXP   200           /* way points of a route this dll looks at */
#define GP_WIDE   3.f           /* metres: a wheeled unit bends no tighter if it can be helped */

enum { GP_SPOTS = 24 };
typedef struct { int n, halts, hits, ns; float spot[GP_SPOTS][2];                             /* where it stops or the hull does not fit */
    float len, piv, reach, rmin, back, cost; } GpScore;
/* one path being made: the unit, its goal, the best answer so far */
typedef struct {
    uint8_t *ch; const GpWay *way; int kind; uint8_t flag; float R, hx, hy, gx, gy; int tries;
    void *ctx; float baseCost;                                                          /* wall test context; cost of the engine's own path */
    GpPt bw[GP_MAXP + 4]; int bn, bb; float bR;                                          /* the best path so far: its way points, builder, radius */
    float hl, hw, hr, hf, ho; int hull, halts0, hits0, strict;                                                 /* the box: half length and width, pather radius, the line that covers it with that radius: half length, middle ahead of the unit's */
    GpDeq best; int have; GpScore s;
    float ms; int work, most;                                                                     /* what was done so far, in line tests, and the limit. Counted, not timed: every PC of an online game must come to the same path */
} GpJob;

static float gp_turn(float ax, float ay, float bx, float by) { return fabsf(atan2f(ax * by - ay * bx, ax * bx + ay * by)); }
static uint8_t *gp_el(const GpDeq *d, size_t i) { return d->map[(d->off + i) & (d->mapsize - 1)]; }
/* the owner block comes from the engine's allocator: the builders' short cut for a single goal swaps it into a list of its own and frees it there */
static void gp_dqInit(GpDeq *d) { memset(d, 0, sizeof *d); void **p = gp_new(0x10); p[0] = d; p[1] = NULL; d->proxy = p; }
static void gp_dqSwap(GpDeq *a, GpDeq *b) { GpDeq t = *a; a->map = b->map; a->mapsize = b->mapsize; a->off = b->off; a->size = b->size; b->map = t.map; b->mapsize = t.mapsize; b->off = t.off; b->size = t.size; }

static void gp_spot(GpScore *s, float x, float y) { if (s->ns < GP_SPOTS) { s->spot[s->ns][0] = x; s->spot[s->ns++][1] = y; } }
/* what a path is like: full stops on the way, degrees turned on the spot, tightest bend, metres in reverse; cost in metres */
static GpScore gp_look(const GpJob *j, const GpDeq *d)
{
    GpScore s = { 0 }; float px = j->hx, py = j->hy, e[3] = { 0 }; int pb = 0; s.n = (int)d->size; s.rmin = 99;
    for (int i = 0; i < s.n; i++) {
        uint8_t *g = GP_AT(uint8_t *, gp_el(d, (size_t)i), 8); void **vt = GP_AT(void **, g, 0); GpSegAt dir = (GpSegAt)vt[GP_VDIR];
        float a[3] = { 0 }, z[3] = { 0 }, o[3] = { e[0], e[1], 0 }, L = GP_AT(float, g, GP_SEGLEN) / GP_M; int bk = GP_AT(int, g, GP_SEGBACK) == 1;
        dir(g, 0, a); dir(g, 1, z); ((GpSegAt)vt[GP_VPOS])(g, 1, e);
        float t = gp_turn(px, py, a[0], a[1]); if (t > .3f * GP_DEG) s.piv += t / GP_DEG;
        if (i && (bk != pb || px * a[0] + py * a[1] < 0.9999875f)) { s.halts++; gp_spot(&s, o[0], o[1]); }           /* the engine's own test: cos 0.005 */
        s.len += L; if (bk) s.back += L;
        if (j->kind == 2 && L > .01f) {                                                 /* wheels: how tight does it bend */
            int k = 1 + (int)(L / .6f); if (k < 8) k = 8; if (k > 400) k = 400;
            int seen = 0; float q[3] = { a[0], a[1], 0 }; for (int m = 1; m <= k; m++) { float w[3] = { 0 }; dir(g, (float)m / k, w); float u = gp_turn(q[0], q[1], w[0], w[1]); if (u > .01f && L / k / u < GP_WIDE && !seen) { seen = 1; float h[3] = { 0 }; ((GpSegAt)vt[GP_VPOS])(g, (float)m / k, h); gp_spot(&s, h[0], h[1]); } if (u > .01f && L / k / u < s.rmin) s.rmin = L / k / u; q[0] = w[0]; q[1] = w[1]; }
        }
        px = z[0]; py = z[1]; pb = bk;
    }
    s.reach = hypotf(e[0] - j->gx, e[1] - j->gy) / GP_M;
    s.cost = s.len + s.piv * 5 / 90 + (s.reach > 1.5f ? 500 : 0);
    s.cost += j->kind == 2 ? 10.f * s.halts + s.back + (s.rmin < GP_WIDE ? 4 * (GP_WIDE - s.rmin) : 0) : 8.f * s.halts;
    if (!(s.cost > -1e8f && s.cost < 1e8f)) { s.n = 0; s.cost = 1e9f; }                 /* not a number: the wheel builder takes the arc cosine of 1.0000001 now and then */
    return s;
}
static int gp_good(const GpJob *j, const GpScore *s) { return s->n && s->reach < 1.5f && !s->halts && !s->hits && (j->kind == 2 ? s->rmin >= GP_WIDE : s->piv < 1); }

#ifdef GP_TEST
static int gp_w0 = 60, gp_w2 = 90, gp_effort = 1500, gp_effortP = 200, gp_nomend; static long gp_nb[3]; static double gp_nbUs[3];
#else
enum { gp_w0 = 60, gp_w2 = 90, gp_effort = 1500, gp_effortP = 200 };                       /* measured: in game a line test 1.2 us, a build 80 us. Battle of Dec 29 2026 at 1000 + 60 a point: under the limit stops 63 -> 1, at it (38 of 71 paths) 101 -> 51, so long routes get more */
#endif
static int gp_over(const GpJob *j) { return j->work > j->most; }
static long gp_ln; static double gp_lnUs;                                                 /* line tests, their time (Measure=1) */
static float gp_line(GpJob *j, float ax, float ay, float bx, float by)
{
    __attribute__((aligned(16))) uint8_t l[0x180]; float a[2] = { ax, ay }, b[2] = { bx, by }; memset(l, 0, sizeof l); double t = gp_measure ? gp_us() : 0;
    gp_lineMake(l, j->ctx, a, b); float c = gp_lineCost(l, NULL); gp_ctxFree(l + 8); gp_ln++; j->work++; if (gp_measure) gp_lnUs += gp_us() - t; return c;
}
static float gp_prad(const GpJob *j) { uint8_t *pr = GP_AT(uint8_t *, j->ctx, GP_CTXPROF); float r = pr ? GP_AT(float, pr, GP_PROFRAD) : 0; return r > 5 && r < 600 ? r : 2.5f * GP_M; }
static int gp_clear(GpJob *j, const GpPt *a, const GpPt *b) { return gp_line(j, a->x, a->y, b->x, b->y) < GP_WALL; }

/* the unit's box, from the list of areas the engine keeps for it. Not a box (a circle: Dreadnoughts) or not longer than its pather circle: nothing to test.
   0.6.2: every body box of the unit counts, the box is what covers them all (a Basilisk gave 2.25 x 2.29 m for a 3.40 m body with the first one alone) */
static struct { long paths, again, changed, haltsA, haltsB, hitsA, hitsB, tries, cut, nowhere; double us, usMax, usAll; } gp_c;
static void gp_box(GpJob *j, const uint8_t *ent)
{
    if (!gp_hull || !gp_vtBox || !j->ctx) return;
    uint8_t **b = GP_AT(uint8_t **, ent, GP_AREAS), **e = GP_AT(uint8_t **, ent, GP_AREAS + 8), *pr = GP_AT(uint8_t *, j->ctx, GP_CTXPROF); if (!b || e <= b || e - b > 64 || !pr) return;
    float r = GP_AT(float, pr, GP_PROFRAD), ux = GP_AT(float, ent, 0x74), uy = GP_AT(float, ent, 0x78), lo = 0, hi = 0, L = 0, W = 0, o = 0, side = 0; int k = 0, all = (int)(e - b);
    static const uint8_t *seen[48]; static int nseen, lines; int tell = 0; char t[900]; int tn = 0;
    if (gp_measure && gp_logon && lines < 80) { tell = 1; for (int i = 0; i < nseen; i++) if (seen[i] == ent) tell = 0; }
    if (!(r > 5 && r < 600)) return;
    for (; b < e; b++) {
        if (!*b) continue;
        const uint8_t *g = GP_AT(uint8_t *, *b, GP_AREASHAPE); int body = ((*b)[GP_AREAFLAG] & 0x40) != 0, box = g && GP_AT(void **, g, 0) == gp_vtBox;
        if (tell && tn < 800) { if (box) { const float *f = (const float *)(g + 8); tn += snprintf(t + tn, 90, " | %s%.2f x %.2f at %.2f %.2f, %.0f deg", body ? "BODY " : "", f[4] / GP_M, f[5] / GP_M, ((f[0] - ux) * j->hx + (f[1] - uy) * j->hy) / GP_M, ((f[1] - uy) * j->hx - (f[0] - ux) * j->hy) / GP_M, acosf(fminf(1, fabsf(f[2] * j->hx + f[3] * j->hy))) * 57.2958f); }
                               else tn += snprintf(t + tn, 40, " | %sno box", body ? "BODY " : ""); }
        if (!body) continue;
        if (!box) { if (!k) break; continue; }                                                                       /* the first body area is no box: no hull test, as before */
        const float *f = (const float *)(g + 8); float c = f[2] * j->hx + f[3] * j->hy; int along = fabsf(c) > .7071f;
        float l = along ? f[4] : f[5], w = along ? f[5] : f[4], oi = (f[0] - ux) * j->hx + (f[1] - uy) * j->hy, pi = (f[1] - uy) * j->hx - (f[0] - ux) * j->hy;
        if (!(l > 5 && l < 600 && w > 5 && w < 600) || fabsf(oi) > 400 || fabsf(pi) > 400) { if (!k) break; continue; }
        if (!k) { lo = oi - l; hi = oi + l; L = l; W = w; o = oi; side = fabsf(pi); }
        else { if (k == 1) W += side; if (oi - l < lo) lo = oi - l; if (oi + l > hi) hi = oi + l; if (w + fabsf(pi) > W) W = w + fabsf(pi); L = (hi - lo) / 2; o = (hi + lo) / 2; }
        k++;
    }
    if (k && L < 600 && W < 600) { j->hl = L; j->hw = W; j->hr = r; j->ho = fabsf(o) < L ? o : 0; j->hf = L - (r > W ? sqrtf(r * r - W * W) : 0); j->hull = j->hf > 4; }
    if (tell) { lines++; seen[nseen < 48 ? nseen++ : (lines % 48)] = ent; gp_log("areas of %p: %d, %d body boxes, pather %.2f m%s | taken %.2f x %.2f at %.2f, hull test %s", ent, all, k, r / GP_M, t, j->hl / GP_M, j->hw / GP_M, j->ho / GP_M, j->hull ? "on" : "off"); }
}
static int gp_fits(GpJob *j, float x, float y, float dx, float dy)
{
    float a = j->ho - j->hf, b = j->ho + j->hf; return gp_line(j, x + dx * a, y + dy * a, x + dx * b, y + dy * b) < GP_WALL;
}
/* places on the path where the box does not fit: bends, turns on the spot, both ends of every piece */
static void gp_swing(GpJob *j, const GpDeq *d, GpScore *s)
{
    if (!j->hull) return;
    float old[GP_SPOTS][2]; int no_ = s->ns; memcpy(old, s->spot, sizeof old); s->ns = 0;                         /* the places it hangs come first in the list */
    float px = j->hx, py = j->hy, bad = 0; int last = 0, N = 0;
    for (size_t i = 0; i < d->size && N < 900; i++) {
        uint8_t *g = GP_AT(uint8_t *, gp_el(d, i), 8); void **vt = GP_AT(void **, g, 0); GpSegAt dir = (GpSegAt)vt[GP_VDIR], pos = (GpSegAt)vt[GP_VPOS];
        float a[3] = { 0 }, h[3] = { 0 }, z[3] = { 0 }, p[3] = { 0 }, L = GP_AT(float, g, GP_SEGLEN) / GP_M; dir(g, 0, a); dir(g, .5f, h); dir(g, 1, z); pos(g, 0, p);
        float t = atan2f(px * a[1] - py * a[0], px * a[0] + py * a[1]); int k = (int)(fabsf(t) / (12 * GP_DEG));
        for (int q = 1; q <= k; q++) { float u = t * q / (k + 1), c = cosf(u), n = sinf(u); int no = !gp_fits(j, p[0], p[1], px * c - py * n, px * n + py * c); N++; if (no && !last) { s->hits++; gp_spot(s, p[0], p[1]); } if (no) bad += .5f; last = no; }
        k = gp_turn(a[0], a[1], h[0], h[1]) + gp_turn(h[0], h[1], z[0], z[1]) > .02f ? 1 + (int)(L / .8f) : 1; if (k > 60) k = 60;
        for (int q = 0; q <= k; q++) { float w[3] = { 0 }, f = (float)q / k; dir(g, f, w); pos(g, f, p); int no = !gp_fits(j, p[0], p[1], w[0], w[1]); N++; if (no && !last) { s->hits++; gp_spot(s, p[0], p[1]); } if (no) bad += L / k; last = no; }
        px = z[0]; py = z[1];
    }
    for (int i = 0; i < no_; i++) gp_spot(s, old[i][0], old[i][1]);
    s->cost += 40.f * s->hits + 2 * bad;                                                /* here somebody has to free it by hand */
}
/* corners of a route where the track builder will stop because a curve of radius R has no room: it takes R tan(half the turn) of both legs, and over .6 of
   one the builder gave up in 146 of 150 cases on the bench. Spares building paths that cannot be any good */
static int gp_unfit(const GpPt *w, int n, float R)
{
    int bad = 0;
    for (int i = 1; i + 1 < n; i++) {
        float ax = w[i].x - w[i - 1].x, ay = w[i].y - w[i - 1].y, bx = w[i + 1].x - w[i].x, by = w[i + 1].y - w[i].y, a = gp_turn(ax, ay, bx, by), L = min(hypotf(ax, ay), hypotf(bx, by));
        if (a > .02f && (a > 3 || R * tanf(a / 2) > .6f * L)) bad++;
    }
    return bad;
}
/* ask the engine's track (0) or wheel (2) builder for this route, keep the answer if it is the best so far. 1 = nothing left to wish for */
static int gp_try(GpJob *j, int builder, float R, const GpPt *w, int n)
{
    GpPt p[GP_MAXP + 4]; GpDeq d;
    if (n > GP_MAXP + 2) return 0;
    if (gp_over(j)) return 1;
    if (!builder && j->kind != 2 && gp_unfit(w, n, R) > j->s.halts) return 0;
    j->work += builder ? gp_w2 : gp_w0;
    for (int i = 0; i < n; i++) p[n - 1 - i] = w[i];                                    /* the engine wants the goal first */
    GpWay v = *j->way; v.b = p; v.e = v.cap = p + n; gp_dqInit(&d); j->tries++;
    float old = GP_AT(float, j->ch, GP_RADIUS); GP_AT(float, j->ch, GP_RADIUS) = R;
#ifdef GP_TEST
    double tb = gp_us();
#endif
    gp_build[builder](j->ch, &v, &d, j->flag);
#ifdef GP_TEST
    gp_nb[builder]++; gp_nbUs[builder] += gp_us() - tb;
#endif
    GP_AT(float, j->ch, GP_RADIUS) = old;
    GpScore s = gp_look(j, &d);
#ifdef GP_TEST
    if (getenv("TRY")) { GpScore z = s; int wk = j->work; gp_swing(j, &d, &z); j->work = wk; printf("  try builder %d R %.2f, %d points: %d stops %.0f deg %d hull, %.1f back, bend %.1f, %.0f m, cost %.0f (best %.0f), work %d of %d\n", builder, R / GP_M, n, z.halts, z.piv, z.hits, z.back, z.rmin, z.len, z.cost, j->s.cost, j->work, j->most); for (int i = 0; i < z.hits && i < GP_SPOTS; i++) printf("      hull (%.1f,%.1f)\n", z.spot[i][0] / GP_M, z.spot[i][1] / GP_M); }
#endif
    int take = s.n && s.cost < j->s.cost && !(j->kind == 2 && !builder && (s.halts || s.piv > 6));
    if (take) { gp_swing(j, &d, &s); take = s.cost < j->s.cost && (!j->strict || s.hits <= j->hits0) && (s.halts <= j->halts0 || s.hits < j->hits0 || (!j->strict && s.hits > j->hits0)); }            /* one more stop than the engine only where that frees the hull */
    if (take) { float c = gp_pathCost(j->ctx, &d, NULL); take = c < GP_WALL && c < j->baseCost * 1.3f + 100.f; }     /* walls, and no short cut over bad ground */
    if (take) { gp_dqSwap(&d, &j->best); j->s = s; j->have = 1; memcpy(j->bw, w, (size_t)n * sizeof *w); j->bn = n; j->bb = builder; j->bR = R; }
    gp_dqFree(&d);
    return take && gp_good(j, &s);
}
/* two way points closer than lim become the crossing of the legs around them, if the unit can drive that way */
static int gp_merge(GpJob *j, const GpPt *w, int n, GpPt *o, float lim)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (i > 0 && i + 2 < n && hypotf(w[i + 1].x - w[i].x, w[i + 1].y - w[i].y) < lim) {
            const GpPt *p = &o[m - 1], *q = &w[i + 2]; float ax = w[i].x - p->x, ay = w[i].y - p->y, bx = w[i + 1].x - q->x, by = w[i + 1].y - q->y, det = ax * by - ay * bx;
            if (fabsf(det) > 1.f) {
                float t = ((q->x - p->x) * by - (q->y - p->y) * bx) / det; GpPt c = { p->x + ax * t, p->y + ay * t, w[i].z };
                if (t > 1 && hypotf(c.x - w[i].x, c.y - w[i].y) < 2 * lim && gp_clear(j, p, &c) && gp_clear(j, &c, q)) { o[m++] = c; i++; continue; }
            }
        }
        o[m++] = w[i];
    }
    return m;
}
/* the points in between moved d units off the wall they turn round; d below 0: that share of the free space there, 7 m at most */
static int gp_push(GpJob *j, const GpPt *w, int n, GpPt *o, float d0)
{
    int k = 0; float d = d0; memcpy(o, w, (size_t)n * sizeof *w);
    for (int i = 1; i + 1 < n; i++) {
        float ax = w[i].x - w[i - 1].x, ay = w[i].y - w[i - 1].y, bx = w[i].x - w[i + 1].x, by = w[i].y - w[i + 1].y, a = hypotf(ax, ay), b = hypotf(bx, by); if (a < 1 || b < 1) continue;
        float x = ax / a + bx / b, y = ay / a + by / b, l = hypotf(x, y); if (l < .05f) continue;
        if (d0 < 0) { float F = 0; for (float u = 7 * GP_M; u > .5f * GP_M; u -= GP_M) if (gp_line(j, w[i].x, w[i].y, w[i].x + x / l * u, w[i].y + y / l * u) < GP_WALL) { F = u; break; } d = F * -d0; }
        for (float e = d; e > .3f * GP_M; e *= .6f) { GpPt c = { w[i].x + x / l * e, w[i].y + y / l * e, w[i].z }; if (gp_clear(j, &o[i - 1], &c) && gp_clear(j, &c, &w[i + 1])) { o[i] = c; k++; break; } }
    }
    return k;
}
/* the route pulled tight like a string: one way point per real corner, right at it. (The engine keeps the last cell in sight, which lies against the
   next wall) */
static int gp_pull(GpJob *j, const GpPt *w, int n, GpPt *o)
{
    memcpy(o, w, (size_t)n * sizeof *w);
    for (int sweep = 0; sweep < 3; sweep++) {
        int moved = 0;
        for (int i = 1; i + 1 < n; i++) {
            if (gp_clear(j, &o[i - 1], &o[i + 1])) { memmove(o + i, o + i + 1, (size_t)(n - i - 1) * sizeof *o); n--; i--; moved = 1; continue; }
            for (int side = 0; side < 2; side++) {                                      /* back along the leg before it, forward along the leg behind it */
                GpPt a = o[i], b = side ? o[i + 1] : o[i - 1], *z = side ? &o[i - 1] : &o[i + 1]; float lo = 0, hi = 1, L = hypotf(b.x - a.x, b.y - a.y); if (L < 1) continue;
                while ((hi - lo) * L > .25f * GP_M) { float u = (lo + hi) / 2; GpPt q = { a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z }; if (gp_clear(j, &q, z)) lo = u; else hi = u; }
                if (lo * L > .2f * GP_M) { o[i].x = a.x + (b.x - a.x) * lo; o[i].y = a.y + (b.y - a.y) * lo; moved = 1; }
            }
        }
        if (!moved) break;
    }
    return n;
}
/* the points in between moved off the inside of their bend, by what a curve of radius R cuts off there and a little for the swing of the hull, half of the
   free space at most: a vehicle then takes the middle of a street */
static int gp_center(GpJob *j, const GpPt *w, int n, GpPt *o, float R, float more)
{
    int k = 0; memcpy(o, w, (size_t)n * sizeof *w);
    for (int i = 1; i + 1 < n; i++) {
        float ax = w[i].x - o[i - 1].x, ay = w[i].y - o[i - 1].y, bx = w[i].x - w[i + 1].x, by = w[i].y - w[i + 1].y, a = hypotf(ax, ay), b = hypotf(bx, by); if (a < 1 || b < 1) continue;
        float x = ax / a + bx / b, y = ay / a + by / b, l = hypotf(x, y); if (l < .05f) continue;                     /* l = 2 cos of half the angle between the legs = 2 sin(half turn) */
        float s = l / 2, c = sqrtf(1 - (s < .95f ? s * s : .9f)), d = (R > 0 ? R : 0) * (1 / c - 1) + more, F = 0, lo = 0, hi = 2 * d; x /= l; y /= l;
        if (gp_line(j, w[i].x, w[i].y, w[i].x + x * hi, w[i].y + y * hi) < GP_WALL) F = hi;
        else { for (int q = 0; q < 4; q++) { float u = (lo + hi) / 2; if (gp_line(j, w[i].x, w[i].y, w[i].x + x * u, w[i].y + y * u) < GP_WALL) lo = u; else hi = u; } F = lo; }
        for (float e = F / 2; e > .3f * GP_M; e *= .6f) { GpPt g = { w[i].x + x * e, w[i].y + y * e, w[i].z }; if (gp_clear(j, &o[i - 1], &g) && gp_clear(j, &g, &w[i + 1])) { o[i] = g; k++; break; } }
    }
    return k;
}
/* what the way points lo..hi of a route cost by themselves, driven with builder b and radius R. On a copy of the chassis: nothing the game reads is touched */
static float gp_part(GpJob *j, const GpPt *w, int lo, int hi, int b, float R)
{
    __attribute__((aligned(16))) uint8_t ch[0x900]; GpJob t; GpPt p[GP_MAXP + 4]; GpDeq d; int n = hi - lo + 1;
    if (gp_over(j)) return 1e9f;
    t = *j; t.work += b ? gp_w2 : gp_w0;
    memset(ch, 0, sizeof ch); memcpy(ch, j->ch, b == 2 ? 0x8F8 : 0x7E0);
    if (lo) { t.hx = w[lo].x - w[lo - 1].x; t.hy = w[lo].y - w[lo - 1].y; float l = hypotf(t.hx, t.hy); if (l < 1) return 1e9f; t.hx /= l; t.hy /= l; }
    GP_AT(float, ch, GP_DIR) = t.hx; GP_AT(float, ch, GP_DIR + 4) = t.hy; GP_AT(float, ch, GP_RADIUS) = R; t.gx = w[hi].x; t.gy = w[hi].y;
    for (int i = 0; i < n; i++) p[n - 1 - i] = w[lo + i];
    GpWay v = *j->way; v.b = p; v.e = v.cap = p + n; gp_dqInit(&d); gp_build[b](ch, &v, &d, j->flag);
    GpScore s = gp_look(&t, &d); if (s.n) gp_swing(&t, &d, &s); j->work = t.work; gp_dqFree(&d); return s.n && s.cost < 1e9f ? s.cost : 1e9f;
}
/* the best path so far, corner by corner: only the way points next to a place where it stops or hangs are moved, any way that helps, first in big
   steps, then in small ones. The rest of the way stays as it is */
static void gp_mend(GpJob *j, int lim)
{
    static const float ST[] = { 3 * GP_M, 1.5f * GP_M, .7f * GP_M }, K[] = { 1, .7f, .5f, .35f }; GpPt g[GP_MAXP + 4]; float done[2 * GP_SPOTS][2]; int nd = 0;
    const int most = j->kind == 2 ? 4 : 2 * GP_SPOTS;                                  /* the wheel builder is ten times slower */
    for (int round = 0; round < most && j->tries < lim && !gp_over(j); round++) {
        int i = 0; for (; i < j->s.ns; i++) { int k = 0; while (k < nd && hypotf(done[k][0] - j->s.spot[i][0], done[k][1] - j->s.spot[i][1]) > 1.5f * GP_M) k++; if (k == nd) break; }
        if (i >= j->s.ns) break;
        float x = j->s.spot[i][0], y = j->s.spot[i][1], b1 = 1e9f, b2 = 1e9f, was = j->s.cost; int p1 = 0, p2 = 0, n = j->bn, b = j->bb; float R = j->bR; done[nd][0] = x; done[nd++][1] = y;
        for (int k = 1; k + 1 < n; k++) { float d = hypotf(j->bw[k].x - x, j->bw[k].y - y); if (d < b1) { b2 = b1; p2 = p1; b1 = d; p1 = k; } else if (d < b2) { b2 = d; p2 = k; } }
        if (!p1 || b1 > 15 * GP_M) continue;
        if (b2 > 15 * GP_M) p2 = 0;
        int lo = p2 && p2 < p1 ? p2 : p1, hi = p2 > p1 ? p2 : p1; lo = lo > 2 ? lo - 2 : 0; hi = hi + 2 < n ? hi + 2 : n - 1;
        memcpy(g, j->bw, sizeof g); float base = gp_part(j, g, lo, hi, b, R), best = base; int steps = b == 2 ? 2 : 3, dirs = b == 2 ? 4 : 8;
        for (int s = 0; s < steps; s++) for (int a = 0; a < (p2 ? 2 : 1); a++) {
            int p = a ? p2 : p1; GpPt o = g[p], w = o;
            float ax = o.x - g[p - 1].x, ay = o.y - g[p - 1].y, bx = o.x - g[p + 1].x, by = o.y - g[p + 1].y, la = hypotf(ax, ay), lb = hypotf(bx, by); if (la < 1 || lb < 1) continue;
            float ux = ax / la + bx / lb, uy = ay / la + by / lb, l = hypotf(ux, uy); if (l < .05f) { ux = -ay / la; uy = ax / la; l = 1; } ux /= l; uy /= l;
            for (int k = 0; k < dirs; k++) {
                float t = 6.2831853f * k / dirs, c = cosf(t), q = sinf(t); g[p] = (GpPt){ o.x + (ux * c - uy * q) * ST[s], o.y + (ux * q + uy * c) * ST[s], o.z };
                if (!gp_clear(j, &g[p - 1], &g[p]) || !gp_clear(j, &g[p], &g[p + 1])) continue;
                float f = gp_part(j, g, lo, hi, b, R); if (f < best) { best = f; w = g[p]; } }
            g[p] = w; }
        if (best > base - .5f) continue;
        if (gp_try(j, b, R, g, n)) return;
        if (!b && j->s.cost >= was) for (int k = 0; k < 4 && j->s.cost >= was; k++) if (K[k] >= gp_low - .001f && fabsf(K[k] * j->R - R) > 1 && gp_try(j, 0, j->R * K[k], g, n)) return;
    }
}
/* way points of my own (0.5): one per real corner, in the middle of the free space there, and wide curves through them. For tracks also with a turn on the
   spot at the start, wheels leave straight off the nose */
static int gp_plan(GpJob *j, const GpPt *w, int n)
{
    static const float K[] = { 1, .7f, .5f, .35f }, NOSE[] = { 1, 2.5f, 4, 7, 11 }, NOSEW[] = { 1, 4, 7 }; GpPt p[GP_MAXP + 4], c[GP_MAXP + 4], q[GP_MAXP + 4]; float R = j->R, lim = 2 * gp_prad(j); int wh = j->kind == 2;
    int np = gp_pull(j, w, n, c); np = gp_merge(j, c, np, p, lim); np = gp_merge(j, p, np, c, lim); memcpy(p, c, (size_t)np * sizeof *c); if (np < 3 || np > GP_MAXP) return 0;
    for (int k = 0; k < 8; k++) {                                                      /* first as close to the corner as the curve allows (the point there is already a pather radius' curve outside it), then further out */
        float r = R * K[k / 2]; if (K[k / 2] < gp_low - .001f) break;
        if (!gp_center(j, p, np, c, k & 1 ? r : r - lim / 2, (k & 1 ? .5f : .3f) * GP_M) && k & 1) continue;
        if (!wh && gp_try(j, 0, r, c, np)) return 1;
        for (int s = 0, m = 0; s < (wh ? 3 : 5) && m < (wh ? 3 : 2); s++) {                                   /* the shortest run off the nose that leaves room for the curve behind it, and the next one */
            float d = (wh ? NOSEW : NOSE)[s] * GP_M; q[0] = c[0]; q[1] = (GpPt){ c[0].x + j->hx * d, c[0].y + j->hy * d, c[0].z };
            float a = gp_turn(j->hx, j->hy, c[1].x - q[1].x, c[1].y - q[1].y); if (!wh && (a > 2.8f || r * tanf(a / 2) > .55f * d)) continue;
            if (!gp_clear(j, &q[0], &q[1])) break;
            if (!gp_clear(j, &q[1], &c[1])) continue;
            m++;
            memcpy(q + 2, c + 1, (size_t)(np - 1) * sizeof *c);
            if (gp_try(j, 0, r, q, np + 1)) return 1;
        }
        if (wh && gp_try(j, 2, R, c, np)) return 1;
    }
    return 0;
}
static void gp_better(GpJob *j, const GpPt *w, int n)
{
    static const float K[] = { 1, .7f, .5f, .35f }; GpPt m[GP_MAXP + 4], q[GP_MAXP + 4]; float R = j->R;
    if (n > 2 && gp_plan(j, w, n)) return;
    if (j->kind != 2) {                                                                 /* tracks: smaller curves, then joined points. The first answer is the engine's own */
        for (int k = 1; k < 4; k++) if (K[k] >= gp_low - .001f && gp_try(j, 0, R * K[k], w, n)) return;
        int nm = gp_merge(j, w, n, m, 3 * R);
        if (nm != n) for (int k = 0; k < 4; k++) if (K[k] >= gp_low - .001f && gp_try(j, 0, R * K[k], m, nm)) return;
    #ifdef GP_TEST
    if (gp_nomend) return;
#endif
    gp_mend(j, j->tries + 60);
        return;
    }
    if (n == 2) {                                                                       /* wheels, straight to the goal: a point on the way gets the wheel builder instead of the engine's short cut */
        for (int i = 1; i < 4; i++) { GpPt v[3] = { w[0], { w[0].x + (w[1].x - w[0].x) * i / 4, w[0].y + (w[1].y - w[0].y) * i / 4, w[0].z }, w[1] }; if (gp_try(j, 2, R, v, 3)) return; }
        return;
    }
    int nm = gp_merge(j, w, n, m, 3 * R); if (nm != n && gp_try(j, 2, R, m, nm)) return;
    for (int a = 0; a < 2; a++) {                                                       /* curves like a tank's, the first piece straight off the nose */
        const GpPt *v = a ? w : m; int nv = a ? n : nm; if (a && nm == n) break;
        for (int s = 0; s < 3; s++) {
            float d = (s * 3.f + 1) * GP_M; q[0] = v[0]; q[1] = (GpPt){ v[0].x + j->hx * d, v[0].y + j->hy * d, v[0].z };
            if (!gp_clear(j, &q[0], &q[1]) || !gp_clear(j, &q[1], &v[1])) continue;
            memcpy(q + 2, v + 1, (size_t)(nv - 1) * sizeof *v);
            for (int k = 0; k < 3; k++) if (K[k] >= gp_low - .001f && gp_try(j, 0, R * K[k], q, nv + 1)) return;
        }
    }
    for (int a = 0; a < 2; a++) { const GpPt *v = a ? m : w; int nv = a ? nm : n; if (a && nm == n) break; for (int s = 0; s < 3; s++) if (gp_push(j, v, nv, q, (.8f + s * 1.2f) * GP_M) && gp_try(j, 2, R, q, nv)) return; }
#ifdef GP_TEST
    if (gp_nomend) return;
#endif
    gp_mend(j, j->tries + 60);
}

/* ---------------------------------------------------------------- corners: the hook. Simulation thread */
static void gp_tick(void);
/* Measure=1: one line for every path, where it starts and what it is like (m = metres on the map) */
static void gp_path_line(const GpJob *j, const uint8_t *ent, int n, const GpScore *a, const char *what)
{
    static int lines; if (!gp_measure || !gp_logon || lines >= 4000) return;
    lines++; unsigned d = gp_clock(); static const char *K[] = { "track", "carrier", "wheel" };
    gp_log("[%02u:%02u:%02u] path %s %p at %.0f %.0f to %.0f %.0f m, radius %.1f, %d points, box %.2f x %.2f pather %.2f m: engine %d stops, %d hull, %.0f deg on the spot, %.1f m back, bend %.1f, %.0f m | %s %d stops, %d hull, %.0f deg, %.1f m back, bend %.1f, %.0f m, %d tries, work %d of %d, %.2f ms", d / 3600, d / 60 % 60, d % 60, K[j->kind], ent,
        GP_AT(float, ent, 0x74) / GP_M, GP_AT(float, ent, 0x78) / GP_M, j->gx / GP_M, j->gy / GP_M, j->R / GP_M, n, j->hl / GP_M, j->hw / GP_M, j->hr / GP_M, a->halts, a->hits, a->piv, a->back, a->rmin, a->len, what, j->s.halts, j->s.hits, j->s.piv, j->s.back, j->s.rmin, j->s.len, j->tries, j->work, j->most, j->ms);
}
/* Measure=1: way points and the finished path (a point a metre), in centimetres, for replaying a live case on the bench */
static void gp_dump(const GpJob *j, const uint8_t *ent, const GpWay *way, const GpDeq *d)
{
#ifndef GP_TEST
    static HANDLE h = INVALID_HANDLE_VALUE; static int lines; static char b[60000]; int n = 0; DWORD w; if (!gp_measure || !gp_logon || lines >= 600) return;
    if (h == INVALID_HANDLE_VALUE) { WCHAR p[MAX_PATH]; lstrcpyW(p, gp_logpath); WCHAR *q = wcsrchr(p, L'.'); if (!q) return; lstrcpyW(q, L"_paths.log"); h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); if (h == INVALID_HANDLE_VALUE) { lines = 9999; return; } }
    lines++; n = snprintf(b, 400, "W %u %p %d %.4f %.5f %.5f %.3f %.3f %.3f %.3f %d", gp_clock(), ent, j->kind, j->R / GP_M, j->hx, j->hy, j->hl / GP_M, j->hw / GP_M, j->hr / GP_M, j->ho / GP_M, (int)(way->e - way->b));
    for (GpPt *p = way->e; p-- > way->b && n < 50000;) n += snprintf(b + n, 40, " %.0f %.0f", p->x * 5, p->y * 5);
    n += snprintf(b + n, 40, "\r\nP %p", ent);
    for (size_t i = 0; i < d->size && n < 59000; i++) { uint8_t *g = GP_AT(uint8_t *, gp_el(d, i), 8); int k = 1 + (int)(GP_AT(float, g, GP_SEGLEN) / GP_M); if (k > 400) k = 400;
        for (int q = i ? 1 : 0; q <= k && n < 59000; q++) { float e[3] = { 0 }; ((GpSegAt)GP_AT(void **, g, 0)[GP_VPOS])(g, (float)q / k, e); n += snprintf(b + n, 40, " %.0f %.0f", e[0] * 5, e[1] * 5); } }
    n += snprintf(b + n, 4, "\r\n"); WriteFile(h, b, (DWORD)n, &w, NULL);
#else
    (void)j; (void)ent; (void)way; (void)d;
#endif
}
#ifdef GP_TEST
static int gp_lastwork;
#endif
static uint64_t gp_hkbuild(void *ch, GpWay *way, GpDeq *out, uint8_t flag)
{
    void **vt = GP_AT(void **, ch, 0); int kind = vt == gp_vt[2] ? 2 : vt == gp_vt[1] ? 1 : 0; int mine = vt == gp_vt[kind] && out && !out->size;
    uint64_t r = gp_build[kind](ch, way, out, flag); gp_poll();
    int n = way ? (int)(way->e - way->b) : 0;
    if ((!gp_corners && !gp_measure) || !mine || !out->size || !way->valid || n < 2 || n > GP_MAXP) return r;
    uint8_t *ent = GP_AT(uint8_t *, ch, GP_ENT); GpJob j; memset(&j, 0, sizeof j);
    j.ch = ch; j.way = way; j.kind = kind; j.flag = flag; j.R = GP_AT(float, ch, GP_RADIUS); j.hx = GP_AT(float, ch, GP_DIR); j.hy = GP_AT(float, ch, GP_DIR + 4); j.gx = way->b[0].x; j.gy = way->b[0].y;
    if (!ent || !(j.R > 1 && j.R < 2000) || !(fabsf(hypotf(j.hx, j.hy) - 1) < .1f) || (GP_AT(uint32_t, ch, GP_FLAGS) & 0x40)) return r;       /* 0x40: ordered to back up */
    GpScore s0 = j.s = gp_look(&j, out);
    if (s0.len < 1) { gp_c.nowhere++; if (gp_corners) gp_tick(); return r; }                                           /* 0.6.2: a route to where it stands (262 from one unit in a battle): left alone, not counted, no line */
    if (!gp_corners || (kind == 2 && !gp_wheels)) { gp_path_line(&j, ent, n, &s0, "left alone"); gp_dump(&j, ent, way, out); if (gp_corners) gp_tick(); return r; }
    GpPt w[GP_MAXP]; for (int i = 0; i < n; i++) w[i] = way->b[n - 1 - i];
    double t = gp_us(); __attribute__((aligned(16))) uint8_t ctx[0x140]; memset(ctx, 0, sizeof ctx);
    gp_ctxMake(ctx, ent); j.ctx = ctx; j.most = gp_effort + gp_effortP * n; gp_box(&j, ent); gp_swing(&j, out, &s0); j.s = s0; memcpy(j.bw, w, (size_t)n * sizeof *w); j.bn = n; j.bb = kind == 2 ? 2 : 0; j.bR = j.R; j.halts0 = s0.halts; j.hits0 = s0.hits;
    gp_c.paths++; gp_c.haltsA += s0.halts; gp_c.hitsA += s0.hits;
    if (gp_good(&j, &s0)) { gp_ctxFree(ctx); gp_c.usAll += gp_us() - t; gp_c.haltsB += s0.halts; gp_path_line(&j, ent, n, &s0, "good as it is"); gp_dump(&j, ent, way, out); gp_tick(); return r; }
    gp_dqInit(&j.best);
    j.baseCost = gp_pathCost(ctx, out, NULL); if (j.baseCost >= GP_WALL) j.s.cost += 500;
    GpScore from = j.s; gp_better(&j, w, n);
    if (j.have && !(j.s.hits <= j.hits0 && (j.s.halts <= j.halts0 || j.s.hits < j.hits0))) {      /* on the way anything may be tried, the answer hangs nowhere more often than the engine's: once more from the start, strictly */
        gp_dqFree(&j.best); gp_dqInit(&j.best); j.have = 0; j.strict = 1; j.most = j.work + 400; j.s = from; memcpy(j.bw, w, (size_t)n * sizeof *w); j.bn = n; j.bb = kind == 2 ? 2 : 0; j.bR = j.R; gp_better(&j, w, n);
    }
    if (j.have) { gp_dqSwap(out, &j.best); gp_c.changed++; }
    gp_dqFree(&j.best); gp_ctxFree(ctx);
#ifdef GP_TEST
    gp_lastwork = j.work;
#endif
    t = gp_us() - t; j.ms = t / 1000; gp_c.usAll += t; gp_c.again++; gp_c.cut += gp_over(&j); gp_c.tries += j.tries; gp_c.haltsB += j.s.halts; gp_c.hitsB += j.s.hits; gp_c.us += t; if (t > gp_c.usMax) gp_c.usMax = t;
    gp_path_line(&j, ent, n, &s0, j.have ? "REPLACED" : "nothing better"); gp_dump(&j, ent, way, out); gp_tick(); return r;
}

/* ---------------------------------------------------------------- search */
enum { GP_CELLS = 0x120, GP_NCELLS = 0x11C };
typedef struct { volatile uint8_t on; uint8_t pad[7]; void *volatile off; volatile uint64_t ground, trace; volatile float w; } GpShared;       /* read and counted by the patches */
static GpShared *gp_sh; static uint8_t *gp_code;
typedef uint64_t (*GpSearch)(uint8_t *search, void *query);
static GpSearch gp_search; static uint8_t **gp_obst; static uint8_t *gp_obstSeen; static volatile int gp_tableOk;
static struct { volatile LONG n, cells; volatile LONG64 ns; } gp_m[2]; static volatile LONG gp_turnNo;

/* the obstacle table (one row of 0x40 bytes per type, a list of costs at +0x28): every cost 0 or more? */
static int gp_costsOk(void)
{
    uint8_t *b = gp_obst[0], *e = gp_obst[1]; int rows = (int)((e - b) / 0x40), n = 0; float hi = 0; if (rows < 1 || rows > 255) return 0;
    for (int i = 0; i < rows; i++) { float *f = GP_AT(float *, b, i * 0x40 + 0x28), *g = GP_AT(float *, b, i * 0x40 + 0x30); if (g < f || g - f > 4096) return 0; for (; f < g; f++, n++) { if (!(*f >= 0)) return 0; if (*f > hi) hi = *f; } }
    gp_log("[GEM Pathing] obstacle table: %d types, %d costs, 0 to %.0f, none below 0: fast search ON", rows, n, hi); return 1;
}
/* Measure=1: grid searches by profile (it is told by its radius; infantry has a network of its own and does not come here) */
static struct { void *volatile p; volatile LONG n, cells; volatile LONG64 ns; } gp_pf[48];
static void gp_byProfile(uint8_t *s, int cells, double us)
{
    void *p = GP_AT(void *, s, 0x2E0); if (!p) return;
    for (int i = 0; i < 48; i++) { void *w = gp_pf[i].p; if (!w) { w = InterlockedCompareExchangePointer(&gp_pf[i].p, p, NULL); if (!w) w = p; }
        if (w == p) { InterlockedIncrement(&gp_pf[i].n); InterlockedExchangeAdd(&gp_pf[i].cells, cells); InterlockedExchangeAdd64(&gp_pf[i].ns, (LONG64)(us * 1000)); return; } }
}
static uint64_t gp_hksearch(uint8_t *s, void *q)
{
    uint8_t *tb = gp_obst[0]; gp_poll();
    if (tb != gp_obstSeen) { gp_obstSeen = tb; int ok = tb && gp_costsOk(); gp_tableOk = ok; if (!ok) gp_log("[GEM Pathing] fast search OFF: the obstacle table holds a cost below 0 or was not recognised"); }
    uint8_t on = gp_tableOk && gp_fast; if (gp_sh->on != on) gp_sh->on = on; if (gp_sh->w != gp_goalw) gp_sh->w = gp_goalw;
    if (!gp_corners) gp_tick();
    if (!gp_measure || !gp_sh->on) return gp_search(s, q);
    int old = 0; if (InterlockedIncrement(&gp_turnNo) & 1) old = !InterlockedCompareExchangePointer(&gp_sh->off, s, NULL);
    double t = gp_us(); uint64_t r = gp_search(s, q); t = gp_us() - t; if (old) gp_sh->off = NULL;
    uint32_t *c = GP_AT(uint32_t *, s, GP_CELLS); int n = GP_AT(int, s, GP_NCELLS), k = 0; if (c && n > 0) for (int i = 0; i < n; i++) k += c[2 * i + 1] >> 31;
    InterlockedIncrement(&gp_m[old].n); InterlockedExchangeAdd(&gp_m[old].cells, k); InterlockedExchangeAdd64(&gp_m[old].ns, (LONG64)(t * 1000)); if (!old) gp_byProfile(s, k, t); return r;
}
static void gp_line_(void)
{
    if (gp_c.paths) gp_log("corners: %ld paths, %ld with a stop or turn on the spot built again (%.1f tries), %ld replaced, full stops %ld -> %ld, places the hull does not fit %ld -> %ld, extra time on the main thread %.3f ms each (longest %.2f, %ld at the work limit), %.1f ms for all paths together, %ld line tests of %.1f us, %ld routes to where the unit stood left out",
        gp_c.paths, gp_c.again, gp_c.again ? (double)gp_c.tries / gp_c.again : 0, gp_c.changed, gp_c.haltsA, gp_c.haltsB, gp_c.hitsA, gp_c.hitsB, gp_c.again ? gp_c.us / gp_c.again / 1000 : 0, gp_c.usMax / 1000, gp_c.cut, gp_c.usAll / 1000, gp_ln, gp_ln ? gp_lnUs / gp_ln : 0, gp_c.nowhere);
    if (gp_sh) gp_log("search: left out %llu ground checks, %llu obstacle traces", (unsigned long long)gp_sh->ground, (unsigned long long)gp_sh->trace);
    if (gp_measure && gp_m[0].cells && gp_m[1].cells) { double a = (double)gp_m[1].ns / gp_m[1].cells, b = (double)gp_m[0].ns / gp_m[0].cells;
        gp_log("measured: old way %ld searches, %.2f ms and %ld cells each, %.0f ns a cell | new way %ld searches, %.2f ms and %ld cells each, %.0f ns a cell | new = %.0f%% of old per search", gp_m[1].n, gp_m[1].ns / 1e6 / gp_m[1].n, gp_m[1].cells / gp_m[1].n, a, gp_m[0].n, gp_m[0].ns / 1e6 / gp_m[0].n, gp_m[0].cells / gp_m[0].n, b, 100. * gp_m[0].ns / gp_m[0].n / ((double)gp_m[1].ns / gp_m[1].n)); }
    if (gp_measure && gp_pf[0].p) { char l[2000]; int n = 0; for (int i = 0; i < 48 && gp_pf[i].p && n < 1900; i++) if (gp_pf[i].n) n += snprintf(l + n, 80, " | %.2f m: %ld of %.2f ms, %ld cells", GP_AT(float, gp_pf[i].p, GP_PROFRAD) / GP_M, gp_pf[i].n, gp_pf[i].ns / 1e6 / gp_pf[i].n, gp_pf[i].cells / gp_pf[i].n); gp_log("searches by pather radius%s", l); }
}
static void gp_tick(void)
{
    static ULONGLONG last; if (!gp_logon) return;
    ULONGLONG t = GetTickCount64(); if (!last) last = t; if (t - last < (ULONGLONG)gp_every * 1000) return; last = t; gp_line_();
}

/* ---------------------------------------------------------------- finding and installing */
#define GPSIG_SEARCH_G "48 89 54 24 10 55 56 57 41 55 41 56 41 57 48 8D AC 24 58 FE FF FF 48 81 EC A8 02 00 00 33 FF 44 0F 29 A4 24 20 02 00 00 89 7C 24 6C 4C 8B EA 4C 8B F9"
#define GPSIG_SEARCH_E "48 8B C4 48 89 50 10 55 53 56 57 41 54 41 55 41 56 41 57 48 8D A8 28 FE FF FF 48 81 EC 98 02 00 00 0F 29 70 A8 0F 29 78 98 44 0F 29 40 88"
#define GPSIG_CELL_G   "4C 8D 2C C8 49 8B 8F E8 02 00 00 49 63 C0 4C 6B E0 1C 48 8B 45 B0 F3 44 0F 58 50 FC F3 0F 58 38 48 8B 01 F3 44 0F 11 54 24 78 F3 0F 11 7C 24 7C FF 50 10"
#define GPSIG_CELL_E   "4C 8D 2C C8 49 63 C0 4C 6B E0 1C F2 0F 10 75 80 F3 44 0F 10 55 80 48 8B 45 B8 F3 44 0F 58 50 FC F3 44 0F 11 54 24 78"
#define GPSIG_GROUND_G "F3 43 0F 59 B4 3C 40 01 00 00 4D 8D 47 08 48 8D 55 90 48 C7 45 A0 00 00 00 00 F3 44 0F 10 44 24 78 48 8D 4D C8 F3 0F 10 7C 24 7C 0F 57 C0"
#define GPSIG_GROUND_E "F3 43 0F 59 B4 3C 40 01 00 00 0F 57 C0 F3 0F 7F 45 98 48 C7 45 A8 00 00 00 00 F3 0F 10 44 24 40 F3 41 0F 11 87 C8 00 00 00"
#define GPSIG_CMP_G    "44 0F 2F CE 0F 86 ?? ?? ?? ?? 48 8B 45 C0 41 8B 4D 04 F3 0F 58 30 0F BA E1 1E 72 ?? 85 C9 79 ?? F3 41 0F 10 45 00 0F 2F C6 0F 86 ?? ?? ?? ??"
#define GPSIG_CMP_E    "44 0F 2F CE 0F 86 ?? ?? ?? ?? 48 8B 45 C0 F3 0F 58 30 41 8B 4D 04 0F BA E1 1E 72 ?? 85 C9 79 ?? F3 41 0F 10 45 00 0F 2F C6 0F 86 ?? ?? ?? ??"
#define GPSIG_HEUR     "F3 41 0F 5C BF 0C 02 00 00 F3 45 0F 5C 87 08 02 00 00 0F 28 CF 41 0F 28 C0 E8 ?? ?? ?? ??"
#define GPSIG_NEXT     "49 C7 C4 FF FF FF FF F3 44 0F 10 25 ?? ?? ?? ?? F3 44 0F 10 2D ?? ?? ?? ?? 8B 9D E0 01 00 00 8B BD F0 01 00 00 8B 44 24 68"
#define GPSIG_ROW_G    "48 63 C1 48 C1 E0 06 48 03 05 ?? ?? ?? ?? C3"
#define GPSIG_ROW_E    "40 53 48 83 EC 20 48 63 D9 85 C9 78 ?? 48 8B 05 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 2B C1 48 C1 F8 06 48 3B D8 72 ?? 4C 8D 05 ?? ?? ?? ?? BA 19 01 00 00"
#define GPSIG_CTXFREE  "48 89 5C 24 10 56 48 83 EC 20 48 8B 99 E0 00 00 00 48 8B F1 48 85 DB 74 ?? 48 89 7C 24 30 BF FF FF FF FF 8B C7 F0 0F C1 43 08 83 F8 01 75 ?? 48 8B 03 48 8B CB FF 10 F0 0F C1 7B 0C 83 FF 01 75 ?? 48 8B 03 48 8B CB FF 50 08 48 8B 7C 24 30 48 8B CE 48 8B 5C 24 38 48 83 C4 20 5E"
#define GPSIG_CTX_G    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 C6 41 68 FF 48 8D 05 ?? ?? ?? ?? 48 89 41 08 33 FF 48 89 41 20 0F 57 C0 48 89 41 38 48 8B F2 48 89 41 50 48 8B D9 66 89 B9 80 00 00 00 66 C7 01 00 00"
#define GPSIG_CTX_E    "48 89 5C 24 10 48 89 74 24 18 48 89 4C 24 08 57 48 83 EC 20 48 8B F2 48 8B D9 66 C7 01 00 00 C6 41 02 00 48 8D 05 ?? ?? ?? ?? 48 89 41 08 48 89 41 20 48 89 41 38 48 89 41 50 C6 41 68 FF 48 C7 41 78 FF FF FF FF 33 FF"
#define GPSIG_PCOST_G  "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 60 48 8B 5A 18 48 8B FA 48 8B 32 4D 8B F0 48 8B 52 20 48 8B E9 0F 29 74 24 50 0F 57 F6 0F 29 7C 24 40 44 0F 29 44 24 30 48 8D 04 1A 48 3B D8 74 ??"
#define GPSIG_PCOST_E  "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 60 48 8B 5A 18 4D 8B F0 48 8B 32 48 8B FA 0F 29 74 24 50 48 8B E9 0F 29 7C 24 40 0F 57 F6 F3 0F 10 3D ?? ?? ?? ?? 45 33 FF"
#define GPSIG_LMAKE_G  "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 48 8B F1 49 8B F9 48 83 C1 08 49 8B D8 E8 ?? ?? ?? ?? F2 0F 10 03 48 8D 9E 00 01 00 00 F2 0F 11 86 F8 00 00 00 F2 0F 10 07 F2 0F 11 03"
#define GPSIG_LMAKE_E  "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 48 89 4C 24 08 57 48 83 EC 20 49 8B F9 49 8B D8 48 8B F1 48 83 C1 08 E8 ?? ?? ?? ?? 90 F2 0F 10 03 F2 0F 11 86 F8 00 00 00 48 8D 9E 00 01 00 00 F2 0F 10 07"
#define GPSIG_LCOST    "48 89 5C 24 08 57 48 83 EC 30 80 39 00 48 8B FA 48 8B D9 74 ?? 48 83 C1 08 E8 ?? ?? ?? ?? 84 C0 74 ?? F3 0F 10 05 ?? ?? ?? ?? 48 8B 5C 24 40 48 83 C4 30 5F C3 48 8B D7 0F 29 74 24 20 48 8B CB E8 ?? ?? ?? ?? F3 0F 10 0D ?? ?? ?? ?? 0F 28 F0"

#define GPSIG_AREA_G   "48 8B 81 00 0A 00 00 45 33 F6 48 8B 89 08 0A 00 00 48 3B C1 74 1E 0F 1F 44 00 00 48 8B 38 F6 47 38 40"
#define GPSIG_AREA_E   "48 8B 81 00 0A 00 00 48 8B 89 08 0A 00 00 48 3B C1 74 21 0F 1F 84 00 00 00 00 00 48 8B 38 F6 47 38 40"
static const char *gp_find_corners(void)
{
    static const char *CLS[3] = { ".?AVeChassisTrack@Actor@@", ".?AVeChassisHumanCarrier@Actor@@", ".?AVeChassisWheel@Actor@@" };
    for (int i = 0; i < 3; i++) {
        if (!(gp_vt[i] = gp_vtable(CLS[i]))) return "a chassis class was not found";
        uint8_t *f = gp_vt[i][GP_BUILD]; if (!gp_intext(gp_vt[i][GP_BUILD - 1]) || !gp_intext(gp_vt[i][GP_BUILD + 1])) return "chassis vtable not recognised";
        if (gp_intext(f) && (!gp_count(f, 0x1A0, "\xD8\x07\x00\x00", 4) || !gp_count(f, 0x1A0, "\x48\x83\xE0\xF8", 4))) return "path builder (slot 66) not recognised";
        gp_build[i] = (GpBuild)f;
    }
#define GP_FIND(v, T, a, b, what) if (!((v) = (T)gp_one(a, b))) return what
    /* the track builder makes and destroys a list of candidates: new(38h) ... lea rcx,[rdi+10h] ; call <list destructor> ; mov edx,38h ; mov rcx,rdi ; call delete */
    uint8_t *f = NULL, *nw = NULL, *fr = NULL; int nn = 0, nf = 0; for (int i = 0; i < 2 && !f; i++) if (gp_intext(gp_build[i])) f = (uint8_t *)gp_build[i];
    if (!f) return "track path builder is hooked by another dll";
    for (uint8_t *p = f; p < f + 0x1A0; p++) {
        if (!memcmp(p, "\xB9\x38\x00\x00\x00", 5)) { uint8_t *c = p + 5; if (!memcmp(c, "\x48\xC7\x44\x24", 4)) c += 9; if (*c == 0xE8) { nw = gp_rel(c + 1); nn++; } }
        if (!memcmp(p, "\x48\x8D\x4F\x10\xE8", 5) && !memcmp(p + 9, "\xBA\x38\x00\x00\x00\x48\x8B\xCF\xE8", 9)) { fr = gp_rel(p + 5); if (gp_intext(fr) && *fr == 0xE9) fr = gp_rel(fr + 1); nf++; }      /* editor: over a jump */
    }
    if (nn != 1 || nf != 1 || !gp_intext(nw) || !gp_intext(fr) || !gp_count(fr, 0x140, "\xBA\x10\x00\x00\x00", 5)) return "path list: make and free not found";
    gp_new = (void *(*)(size_t))nw; gp_dqFree = (GpFree)fr;
    GP_FIND(gp_ctxFree, GpFree, GPSIG_CTXFREE, NULL, "wall test context: free not found");
    GP_FIND(gp_ctxMake, GpCtxMake, GPSIG_CTX_G, GPSIG_CTX_E, "wall test context: make not found");
    GP_FIND(gp_pathCost, GpPathCost, GPSIG_PCOST_G, GPSIG_PCOST_E, "path wall test not found");
    GP_FIND(gp_lineMake, GpLineMake, GPSIG_LMAKE_G, GPSIG_LMAKE_E, "line wall test: make not found");
    GP_FIND(gp_lineCost, GpLineCost, GPSIG_LCOST, NULL, "line wall test not found");
    gp_vtBox = gp_one(GPSIG_AREA_G, GPSIG_AREA_E) ? gp_vtable(".?AVeBoundingObb2@@") : NULL;          /* not found: no hull test, the rest works */
    return NULL;
}
static uint8_t *gp_fSearch, *gp_pCell, *gp_pGround, *gp_pCmp, *gp_pNext, *gp_pHeur;
static const char *gp_find_search(void)
{
    GP_FIND(gp_fSearch, uint8_t *, GPSIG_SEARCH_G, GPSIG_SEARCH_E, "search not found");
    GP_FIND(gp_pCell, uint8_t *, GPSIG_CELL_G, GPSIG_CELL_E, "search: next cell not found");
    GP_FIND(gp_pGround, uint8_t *, GPSIG_GROUND_G, GPSIG_GROUND_E, "search: ground cost not found");
    GP_FIND(gp_pCmp, uint8_t *, GPSIG_CMP_G, GPSIG_CMP_E, "search: final question not found");
    GP_FIND(gp_pNext, uint8_t *, GPSIG_NEXT, NULL, "search: loop step not found");
    uint8_t *row; GP_FIND(row, uint8_t *, GPSIG_ROW_G, GPSIG_ROW_E, "obstacle table not found");
    if (!(gp_fSearch < gp_pCell && gp_pCell < gp_pGround && gp_pGround < gp_pCmp && gp_pCmp < gp_pNext && gp_pNext < gp_fSearch + 0x1200)) return "search: places out of order";
    if (gp_rel(gp_pCmp + 6) != gp_pNext || gp_rel(gp_pCmp + 0x2B) != gp_pNext) return "search: the final question leads elsewhere";
    int k = 0; for (uint8_t *p = gp_pCell - 0x40; p < gp_pCell; p++) k += p[0] == 0x0F && p[1] == 0x83 && gp_rel(p + 2) == gp_pNext + 0x25;
    gp_pHeur = gp_one(GPSIG_HEUR, NULL); if (gp_pHeur && !(gp_pCmp < gp_pHeur && gp_pHeur < gp_pNext && gp_intext(gp_rel(gp_pHeur + 0x1A)))) gp_pHeur = NULL;      /* not found: no GoalWeight, the rest works */
    if (k != 2) return "search: the edge of the grid leads elsewhere";                  /* the two bounds tests leave for the place the patch leaves for */
    gp_obst = (uint8_t **)(row[0] == 0x48 ? gp_rel(row + 10) : gp_rel(row + 23)); if (row[0] == 0x40 && gp_rel(row + 16) != (uint8_t *)(gp_obst + 1)) return "obstacle table not recognised";
    return NULL;
}
static uint8_t *gp_o;                                                                   /* where the next patch byte goes */
static void gp_b(const char *b, int n) { memcpy(gp_o, b, (size_t)n); gp_o += n; }
static void gp_r(const void *to, int after) { *(int32_t *)gp_o = (int32_t)((const uint8_t *)to - (gp_o + 4 + after)); gp_o += 4; }
static void gp_jump(uint8_t *at, uint8_t *to, int n) { uint8_t b[16]; memset(b, 0x90, sizeof b); b[0] = 0xE9; *(int32_t *)(b + 1) = (int32_t)(to - (at + 5)); gp_write(at, b, (size_t)n); }

/* the two patches. In: r13 = the neighbour's cell (cost, then flags: bit 30 or 31 = it has a cost), [rbp-40h] = the own cell, xmm6 = ground cost of the step.
   rax, rcx (first) and xmm0 are dead at both places, the flags too */
static void gp_patch(int second)
{
    uint8_t *at = second ? gp_pGround : gp_pCell, *in = gp_o, *j[4], *leave = second ? gp_pNext : gp_pNext + 0x25; int tail = second ? 0 : gp_pCell[5] == 0x8B ? 7 : 3, own = second ? 10 : 4;
    memcpy(gp_o, at, (size_t)own); gp_o += own;                                         /* mulss xmm6,ground | lea r13,[rax+rcx*8] */
    gp_b("\x41\xF7\x45\x04\x00\x00\x00\xC0\x74", 9); j[0] = gp_o++;                     /* test dword [r13+4],C0000000h ; jz go */
    gp_b("\x80\x3D", 2); gp_r((const void *)&gp_sh->on, 1); gp_b("\x00\x74", 2); j[1] = gp_o++;      /* cmp byte [on],0 ; je go */
    gp_b("\x4C\x3B\x3D", 3); gp_r((const void *)&gp_sh->off, 0); gp_b("\x74", 1); j[2] = gp_o++;     /* cmp r15,[off] ; je go */
    gp_b("\x48\x8B\x45\xC0", 4);                                                        /* mov rax,[rbp-40h] */
    if (second) gp_b("\x0F\x28\xC6\xF3\x0F\x58\x00", 7); else gp_b("\xF3\x0F\x10\x00", 4);           /* xmm0 = xmm6 + own cost | own cost */
    gp_b("\x41\x0F\x2F\x45\x00\x72", 6); j[3] = gp_o++;                                 /* comiss xmm0,[r13] ; jb go */
    gp_b("\x48\xFF\x05", 3); gp_r((const void *)(second ? &gp_sh->trace : &gp_sh->ground), 0);       /* inc qword [count] */
    gp_b("\xE9", 1); gp_r(leave, 0);
    for (int i = 0; i < 4; i++) *j[i] = (uint8_t)(gp_o - (j[i] + 1));
    memcpy(gp_o, at + own, (size_t)tail); gp_o += tail; gp_b("\xE9", 1); gp_r(at + own + tail, 0);
    gp_jump(at, in, own + tail);
}
/* GoalWeight. In the search the place 'cost so far + straight distance to the goal' decides which cell is looked at next. The call that measures the distance goes through here
   and the distance is multiplied: the search heads for the goal and looks at far fewer cells. r15 = the search. A search run the old way for measuring is left alone */
static void gp_patch_heur(void)
{
    uint8_t *call = gp_pHeur + 0x19, *in = gp_o, *j[2], c[5] = { 0xE8 };
    gp_b("\x48\x83\xEC\x28\xE8", 5); gp_r(gp_rel(call + 1), 0);                         /* sub rsp,28h ; call distance */
    gp_b("\x80\x3D", 2); gp_r((const void *)&gp_sh->on, 1); gp_b("\x00\x74", 2); j[0] = gp_o++;      /* cmp byte [on],0 ; je out */
    gp_b("\x4C\x3B\x3D", 3); gp_r((const void *)&gp_sh->off, 0); gp_b("\x74", 1); j[1] = gp_o++;     /* cmp r15,[off] ; je out */
    gp_b("\xF3\x0F\x59\x05", 4); gp_r((const void *)&gp_sh->w, 0);                         /* mulss xmm0,[w] */
    for (int i = 0; i < 2; i++) *j[i] = (uint8_t)(gp_o - (j[i] + 1));
    gp_b("\x48\x83\xC4\x28\xC3", 5);                                                      /* add rsp,28h ; ret */
    *(int32_t *)(c + 1) = (int32_t)(in - (call + 5)); gp_write(call, c, 5);
}
static const char *gp_install_search(void)
{
    uint8_t *pg = gp_near(); if (!pg) return "no memory near the exe";
    gp_code = gp_o = pg; gp_sh = (GpShared *)(pg + 0x1000);
    int n = gp_fSearch[2] == 0xC4 ? 7 : 5;                                              /* mov rax,rsp ; mov [rax+10h],rdx | mov [rsp+10h],rdx */
    uint8_t *tr = gp_o; memcpy(gp_o, gp_fSearch, (size_t)n); gp_o += n; gp_b("\xE9", 1); gp_r(gp_fSearch + n, 0); gp_search = (GpSearch)tr;
    uint8_t *hk = gp_o; gp_b("\xFF\x25\x00\x00\x00\x00", 6); void *f = (void *)gp_hksearch; memcpy(gp_o, &f, 8); gp_o += 8;
    gp_sh->w = 1; gp_patch(0); gp_patch(1); if (gp_pHeur) gp_patch_heur(); gp_jump(gp_fSearch, hk, n);
    DWORD o; VirtualProtect(pg, 0x1000, PAGE_EXECUTE_READ, &o); FlushInstructionCache(GetCurrentProcess(), pg, 0x1000); return NULL;
}
static void gp_install_corners(void)
{
    void *f = (void *)gp_hkbuild; for (int i = 0; i < 3; i++) gp_write(&gp_vt[i][GP_BUILD], &f, 8);
}
static void gp_start(uint8_t *base, const char *who)
{
    const char *e1 = NULL, *e2 = NULL;
    if (!gp_sections(base)) { gp_log("[GEM Pathing " GP_VERSION "] OFF: sections not found"); return; }
    if (!(e1 = gp_find_corners())) gp_install_corners();
    if (!(e2 = gp_find_search())) e2 = gp_install_search();
    if (e2) gp_sh = NULL;
    gp_log("[GEM Pathing " GP_VERSION "] %s | corners %s%s, wheels %s | fast search %s%s", who, e1 ? "OFF: " : gp_corners ? "ON" : "off (ini)", e1 ? e1 : "", gp_wheels ? "ON" : "off (ini)", e2 ? "OFF: " : gp_fast ? "in, waits for the obstacle table" : "off (ini)", e2 ? e2 : "");
    if (!e1) gp_log("  slot 66: track exe+0x%llX, carrier exe+0x%llX, wheel exe+0x%llX | lowest radius %.2f | hull test %s", GP_OFF(gp_build[0]), GP_OFF(gp_build[1]), GP_OFF(gp_build[2]), gp_low, !gp_vtBox ? "OFF: areas not recognised" : gp_hull ? "ON" : "off (ini)");
    if (!e2) gp_log("  search exe+0x%llX, patches exe+0x%llX and exe+0x%llX, goal weight %.2f%s, measure %d", GP_OFF(gp_fSearch), GP_OFF(gp_pCell), GP_OFF(gp_pGround), gp_goalw, gp_pHeur ? "" : " (OFF: place not found)", gp_measure);
}

#ifndef GP_TEST
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res; if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    WCHAR path[MAX_PATH], exe[MAX_PATH]; DWORD n = GetModuleFileNameW(inst, path, MAX_PATH); if (!n || n >= MAX_PATH - 16) return TRUE;
    WCHAR *dot = wcsrchr(path, L'.'); if (dot) *dot = 0;
    n = GetModuleFileNameW(NULL, exe, MAX_PATH); if (!n || n >= MAX_PATH) return TRUE;
    WCHAR *nm = wcsrchr(exe, L'\\'); nm = nm ? nm + 1 : exe; const char *who = wcsstr(nm, L"_ed") ? "editor" : wcsstr(nm, L"_server") ? "server" : "game";
    lstrcpyW(gp_ini, path); lstrcatW(gp_ini, L".ini"); lstrcpyW(gp_logpath, path); lstrcatW(gp_logpath, *who == 'e' ? L"_editor.log" : *who == 's' ? L"_server.log" : L".log");
    if (!GetPrivateProfileIntW(GP_SECT, L"Enabled", 1, gp_ini)) { gp_log("[GEM Pathing " GP_VERSION "] off (ini)"); return TRUE; }
    gp_initime(&gp_iniTime); gp_readini();
    gp_start((uint8_t *)GetModuleHandleW(NULL), who); return TRUE;
}
#endif
