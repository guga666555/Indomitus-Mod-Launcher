/* GEM Gore 0.1 - torn wounds for {bone truncate "<bone>"} (Call to Arms: Gates of Hell, Indomitus payload)
 *
 * The engine already has the script command {bone truncate "<bone>"} (class eAction_ProcessBone, mode 3; no script of
 * the game or the mod used it). For a skinned unit it hides a body part:
 *     local = bone->local * 0.005      rotation AND position: the part folds into the PARENT joint
 *     SetLocal(bone, local)            <- the one call this dll redirects
 *     EnableBone(bone, false)          the bone and everything below it is locked, animations no longer move it
 * The result is a clean cut: a smooth patch or an open hole where the limb was.
 *
 * What this dll changes: the matrix. The cut bone keeps a small rest of its own mesh, shortened along the limb,
 * narrowed, flattened toward the wound, tilted and twisted by a random amount per cut: a ragged stump that sits in the
 * wound. The bones right below it go to a point first (they carry the rest of the limb). Shape per bone name in
 * gem_gore.ini. Scripts are the same with or without the dll.
 *
 * The point scale is 0.001 instead of the engine's 0.005: some rigs have a foot part on a bone outside the leg (the
 * lictor's hoof), and the faces between the two parts stay as a sliver from the wound to the ground; at 0.001 it is
 * thinner than a pixel.
 *
 * Game, editor and hosted-game server (same bone positions on all). One call site is redirected, found by its code,
 * and the callee, the name field and the child list are checked before anything is written. If something is missing the
 * log says what and nothing is changed.
 *
 * Build: build.bat (zig cc). build.bat test <binaries\x64>: the shape maths, the ini reader, then the finder on the exes.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

#define GG_VERSION "0.1"

/* ---------------------------------------------------------------- engine layout (1.069 game, editor, server) */
#define B_FLAGS   0x10      /* u16: 0x4 = local may be set */
#define B_LOCALD  0x48      /* double[12]: rows 0-2 = axes, row 3 = position (row vectors: world = local x parent) */
#define B_KIDS    0x158     /* std::vector<eBone*> begin */
#define B_KIDSE   0x160     /*                     end */
#define B_NAME    0x1C8     /* std::string */

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
typedef void (*SetLocalFn)(uint8_t *bone, const double *m, char quiet);

/* ---------------------------------------------------------------- rules */
enum { K_TORN, K_POINT, K_STOCK };
#define NAME_CAP  80
#define MAX_RULES 128
#define POINT     0.001
typedef struct {
    char  name[NAME_CAP]; int len;      /* lower case; "*" = every bone no other line matches */
    int   kind;
    float at;                           /* where the stump sits: 0 = parent joint, 1 = the cut joint, above 1 = sticks out */
    float length, width;                /* size of the rest of the limb, along it / across it (1 = full size) */
    float flat;                         /* how much of its depth toward the wound is left (1 = all) */
    float tilt, twist;                  /* degrees, random between - and + per cut */
} Rule;

/* the same lines as the shipped ini: used when the file or its [Cuts] section is missing */
static const char DEFAULT_CUTS[] =
    "* = 0.95 0.25 0.80 0.45 16 40\n"
    "head = 0.90 0.30 0.75 0.50 18 30\n"
    "neck = 1.10 0.60 0.90 0.80 25 40\n"
    "upperarm = 1.05 0.30 0.85 0.65 22 45\n"
    "forearm = 1.12 0.34 0.85 0.80 28 45\n"
    "lowerarm = 1.12 0.34 0.85 0.80 28 45\n"
    "lower_arm = 1.12 0.34 0.85 0.80 28 45\n"
    "thigh = 1.00 0.28 0.80 0.50 18 40\n"
    "calf = 1.15 0.36 0.85 0.85 28 45\n"
    "hoof = point\n";

static Rule g_rule[MAX_RULES];
static int  g_rules;
static int  cfg_enabled = 1, cfg_torn = 1, cfg_log = 1, cfg_live = 1;

static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

/* one "name = values" line; 1 = taken, 0 = not a rule (bad line) */
static int add_rule(const char *s, const char *e)
{
    while (s < e && (*s == ' ' || *s == '\t' || *s == '"')) s++;
    const char *q = s; while (q < e && *q != '=') q++;
    if (q >= e || g_rules >= MAX_RULES) return 0;
    const char *ne = q; while (ne > s && (ne[-1] == ' ' || ne[-1] == '\t' || ne[-1] == '"')) ne--;
    if (ne == s || ne - s >= NAME_CAP) return 0;
    Rule r; memset(&r, 0, sizeof r);
    for (; r.len < ne - s; r.len++) r.name[r.len] = low(s[r.len]);
    char v[160]; size_t n = (size_t)(e - (q + 1)); if (n >= sizeof v) n = sizeof v - 1;
    memcpy(v, q + 1, n); v[n] = 0;
    char *p = v; while (*p == ' ' || *p == '\t') p++;
    r.at = 1;
    if (!_strnicmp(p, "stock", 5)) r.kind = K_STOCK;
    else if (!_strnicmp(p, "point", 5)) { r.kind = K_POINT; char *x; double d = strtod(p + 5, &x); if (x != p + 5) r.at = (float)d; }
    else {
        static const float lo[6] = { -2, 0.001f, 0.001f, 0.001f, 0, 0 }, hi[6] = { 4, 3, 3, 3, 90, 180 };
        float f[6];
        for (int i = 0; i < 6; i++) {
            while (*p == ' ' || *p == '\t' || *p == ',') p++;
            char *x; double d = strtod(p, &x);
            if (x == p || !(d >= -1e6 && d <= 1e6)) return 0;
            f[i] = (float)(d < lo[i] ? lo[i] : d > hi[i] ? hi[i] : d); p = x;
        }
        r.kind = K_TORN; r.at = f[0]; r.length = f[1]; r.width = f[2]; r.flat = f[3]; r.tilt = f[4]; r.twist = f[5];
    }
    g_rule[g_rules++] = r;
    return 1;
}

/* the whole ini text: [Gore] switches and [Cuts] lines. bad = first line that could not be read (0 = none) */
static void parse_ini(const char *t, size_t n, int *bad)
{
    const char *e = t + n; int sect = 0, cuts = 0, ln = 0;
    *bad = 0; g_rules = 0;
    if (n >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3)) t += 3;
    while (t < e) {
        const char *s = t, *le; ln++;
        while (t < e && *t != '\n') t++;
        le = t; if (t < e) t++;
        for (const char *c = s; c < le; c++) if (*c == ';') { le = c; break; }
        while (le > s && (le[-1] == ' ' || le[-1] == '\t' || le[-1] == '\r')) le--;
        while (s < le && (*s == ' ' || *s == '\t')) s++;
        if (s == le) continue;
        if (*s == '[') { sect = !_strnicmp(s, "[gore]", 6) ? 1 : !_strnicmp(s, "[cuts]", 6) ? 2 : 0; if (sect == 2) cuts = 1; continue; }
        if (sect == 2) { if (!add_rule(s, le) && !*bad) *bad = ln; continue; }
        if (sect == 1) {
            const char *q = s; while (q < le && *q != '=') q++;
            if (q == le) continue;
            int v = atoi(q + 1); size_t k = (size_t)(q - s); while (k && (s[k - 1] == ' ' || s[k - 1] == '\t')) k--;
            if (k == 7 && !_strnicmp(s, "Enabled", 7)) cfg_enabled = v;
            else if (k == 4 && !_strnicmp(s, "Torn", 4)) cfg_torn = v;
            else if (k == 3 && !_strnicmp(s, "Log", 3)) cfg_log = v;
            else if (k == 10 && !_strnicmp(s, "LiveReload", 10)) cfg_live = v;
        }
    }
    if (!cuts) for (const char *s = DEFAULT_CUTS; *s;) { const char *le = strchr(s, '\n'); add_rule(s, le); s = le + 1; }
}

/* the longest name that is part of the bone's name wins; "*" only when nothing else matches */
static const Rule *match(const char *n, int len)
{
    const Rule *best = NULL, *any = NULL;
    for (int r = 0; r < g_rules; r++) {
        const Rule *k = &g_rule[r];
        if (k->len == 1 && k->name[0] == '*') { any = k; continue; }
        if (best && k->len <= best->len) continue;
        for (int i = 0; i + k->len <= len; i++) {
            int j = 0; while (j < k->len && low(n[i + j]) == k->name[j]) j++;
            if (j == k->len) { best = k; break; }
        }
    }
    return best ? best : any;
}

/* ---------------------------------------------------------------- the shape */
static uint32_t g_seed = 0x9E3779B9u;
static double rnd(void)                                     /* -1 .. 1 */
{
    g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5;
    return (double)(g_seed >> 8) / 8388607.5 - 1.0;
}
static double root(double x) { return __builtin_sqrt(x); }
static double len3(const double *v) { return root(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static void sincos_(double a, double *s, double *c)         /* |a| <= pi */
{
    double x = a * 0.03125, x2 = x * x;
    double sn = x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42))), cs = 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56)));
    for (int i = 0; i < 5; i++) { double t = 2 * sn * cs; cs = 1 - 2 * sn * sn; sn = t; }
    *s = sn; *c = cs;
}
static void mul3(double o[9], const double a[9], const double b[9])
{
    double t[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) t[3 * i + j] = a[3 * i] * b[j] + a[3 * i + 1] * b[3 + j] + a[3 * i + 2] * b[6 + j];
    memcpy(o, t, sizeof t);
}
static void rot3(double o[9], const double *u, double deg)  /* row vectors: v' = v R, u = unit axis */
{
    double s, c; sincos_(deg * (3.14159265358979323846 / 180.0), &s, &c);
    double k = 1 - c, x = u[0], y = u[1], z = u[2];
    double t[9] = { c + x * x * k, x * y * k + z * s, x * z * k - y * s,
                    x * y * k - z * s, c + y * y * k, y * z * k + x * s,
                    x * z * k + y * s, y * z * k - x * s, c + z * z * k };
    memcpy(o, t, sizeof t);
}
static void stretch(double o[9], const double *u, double along, double across)      /* across * I + (along - across) u u' */
{
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o[3 * i + j] = (i == j ? across : 0) + (along - across) * u[i] * u[j];
}

/* L: the bone's local matrix, limb: direction of the limb in the bone's own space (unit) */
static void torn_matrix(const double *L, const double *limb, const Rule *r, double *out)
{
    const double *pos = L + 9; double d[3], t[3], m[9], x[9], n = len3(pos);
    /* the direction the wound faces, in the parent's space: from the parent joint to the cut joint */
    if (n > 0.3) for (int i = 0; i < 3; i++) d[i] = pos[i] / n;
    else { n = len3(L); for (int i = 0; i < 3; i++) d[i] = n > 1e-9 ? L[i] / n : (i == 0); }
    stretch(m, limb, r->length, r->width);                  /* what is left of the limb */
    mul3(m, m, L);
    rot3(x, d, r->twist * rnd()); mul3(m, m, x);            /* twisted around the wound's axis */
    /* a random axis across d, the wound plane tilted around it, then flattened along it */
    int a = d[0] * d[0] < 0.5 ? 0 : 1;
    double e[3] = { a == 0, a == 1, 0 };
    t[0] = d[1] * e[2] - d[2] * e[1]; t[1] = d[2] * e[0] - d[0] * e[2]; t[2] = d[0] * e[1] - d[1] * e[0];
    n = len3(t); for (int i = 0; i < 3; i++) t[i] /= n;
    double q[9], u[3], w[3];
    rot3(q, d, 180 * rnd());
    for (int i = 0; i < 3; i++) u[i] = t[0] * q[i] + t[1] * q[3 + i] + t[2] * q[6 + i];
    rot3(q, u, r->tilt * rnd());
    for (int i = 0; i < 3; i++) w[i] = d[0] * q[i] + d[1] * q[3 + i] + d[2] * q[6 + i];
    stretch(x, w, r->flat, 1); mul3(m, m, x);
    memcpy(out, m, sizeof m);
    for (int i = 0; i < 3; i++) out[9 + i] = pos[i] * r->at;
}
static void point_matrix(const double *L, double at, double *out)
{
    for (int i = 0; i < 9; i++) out[i] = L[i] * POINT;
    for (int i = 0; i < 3; i++) out[9 + i] = L[9 + i] * at;
}
static int sane(const double *m)
{
    for (int i = 0; i < 12; i++) if (!(m[i] > -1e5 && m[i] < 1e5)) return 0;
    return 1;
}

/* ---------------------------------------------------------------- log + ini file */
static WCHAR   g_logpath[MAX_PATH], g_inipath[MAX_PATH];
static FILE   *g_log;
static int     g_lines, g_editor, g_cuts;
static FILETIME g_initime;
static SRWLOCK g_lock = SRWLOCK_INIT;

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

static int load_ini(void)                                   /* 1 = read (again), 0 = unchanged or no file */
{
    static char b[32768]; WIN32_FILE_ATTRIBUTE_DATA a; int bad = 0;
    if (!GetFileAttributesExW(g_inipath, GetFileExInfoStandard, &a)) { if (!g_rules) parse_ini("", 0, &bad); return 0; }
    if (g_rules && !CompareFileTime(&a.ftLastWriteTime, &g_initime)) return 0;
    FILE *f = _wfopen(g_inipath, L"rb");
    if (!f) { if (!g_rules) parse_ini("", 0, &bad); return 0; }     /* being saved right now: next cut */
    size_t n = fread(b, 1, sizeof b, f); fclose(f);
    g_initime = a.ftLastWriteTime;
    parse_ini(b, n, &bad);
    if (bad) logf_("gem_gore.ini line %d could not be read (six numbers, or point, or stock): line ignored", bad);
    return 1;
}

/* ---------------------------------------------------------------- the redirected call */
static SetLocalFn f_setlocal;

__attribute__((used)) static void hk_setlocal(uint8_t *bone, const double *m, char quiet)
{
    const MsString *s = (const MsString *)(bone + B_NAME);
    const char *name = s->cap > 15 ? s->u.ptr : s->u.buf; int len = s->size < 200 && name ? (int)s->size : 0;
    double L[12], out[12], limb[3] = { 1, 0, 0 };
    AcquireSRWLockExclusive(&g_lock);
    if (g_editor && cfg_live && load_ini()) logf_("gem_gore.ini read again: %d lines", g_rules);
    const Rule *r = cfg_enabled && cfg_torn ? match(name, len) : NULL;
    memcpy(L, bone + B_LOCALD, sizeof L);
    int kind = r && sane(L) ? r->kind : K_STOCK, kids = 0;
    uint8_t **kb = *(uint8_t ***)(bone + B_KIDS), **ke = *(uint8_t ***)(bone + B_KIDSE);
    if (!kb || ke < kb || ke - kb > 64) kb = ke = NULL;
    if (kind == K_TORN) {
        double best = 0.5;
        for (uint8_t **k = kb; k < ke; k++) {
            double K[12]; memcpy(K, *k + B_LOCALD, sizeof K);
            double n = len3(K + 9);
            if (sane(K) && n > best) { best = n; for (int i = 0; i < 3; i++) limb[i] = K[9 + i] / n; }
        }
        torn_matrix(L, limb, r, out);
        if (!sane(out)) kind = K_STOCK;
    } else if (kind == K_POINT) point_matrix(L, r->at, out);
    if (kind != K_STOCK) {
        /* the next bones first, while they still take a matrix; a bone cut earlier is locked and keeps its own stump */
        for (uint8_t **k = kb; k < ke; k++) {
            double K[12], o[12]; memcpy(K, *k + B_LOCALD, sizeof K);
            if (!(*(uint16_t *)(*k + B_FLAGS) & 4) || !sane(K)) continue;
            point_matrix(K, 1, o); f_setlocal(*k, o, quiet); kids++;
        }
    }
    g_cuts++;
    if (cfg_log) {
        static const char *const what[] = { "torn", "point", "stock" };
        logf_("cut %d: %.*s -> %s (line \"%s\", at %.2f), %d bone(s) below", g_cuts, len, name ? name : "", what[kind], r ? r->name : "-", r ? r->at : 0.0, kids);
    }
    ReleaseSRWLockExclusive(&g_lock);
    f_setlocal(bone, kind == K_STOCK ? m : out, quiet);
}

/* ---------------------------------------------------------------- finder */
static uint8_t *g_base, *g_text; static size_t g_textn;
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { int32_t d; memcpy(&d, at + len - 4, 4); return at + len + d; }

/* SetLocal(bone, double[12], quiet): flags at +0x10 bit 4, local at +0x48 */
static const uint8_t SIG_SETLOCAL[] = {
    0x48,0x89,0x5C,0x24,0x08, 0x57, 0x48,0x83,0xEC,0x50, 0xF6,0x41,0x10,0x04, 0x41,0x0F,0xB6,0xF8, 0x48,0x8B,0xD9,
    0x74,0x70, 0x0F,0x10,0x02, 0x0F,0x11,0x41,0x48, 0x0F,0x10,0x4A,0x10, 0x0F,0x11,0x49,0x58 };
/* the truncate branch: lea rcx,[bone+1C8h] = the name */
static const uint8_t SIG_NAME[] = { 0x49,0x8D,0x8E,0xC8,0x01,0x00,0x00 };
/* EnableBone: mov rbx,[rbp+158h] ; cmp rbx,[rbp+160h] = the child list */
static const uint8_t SIG_KIDS[] = { 0x48,0x8B,0x9D,0x58,0x01,0x00,0x00, 0x48,0x3B,0x9D,0x60,0x01,0x00,0x00 };

static int has(const uint8_t *lo, const uint8_t *hi, const uint8_t *sig, size_t n)
{
    for (; lo + n <= hi; lo++) if (!memcmp(lo, sig, n)) return 1;
    return 0;
}
static const char *find_site(uint8_t *base, uint8_t **site)
{
    g_base = base; g_text = NULL; *site = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((char *)sh[i].Name, ".text", 8)) { g_text = base + sh[i].VirtualAddress; g_textn = sh[i].Misc.VirtualSize; }
    if (!g_text || g_textn < 0x100000) return "no engine code in this exe";
    /* call SetLocal ; xor edx,edx ; mov rcx,r14 ; call EnableBone ; movzx eax,word [r14+10h] */
    int hits = 0; uint8_t *end = g_text + g_textn - 32;
    for (uint8_t *p = g_text + 0x260; p < end; p++) {
        if (p[0] != 0xE8 || p[5] != 0x33 || p[6] != 0xD2 || p[7] != 0x49 || p[8] != 0x8B || p[9] != 0xCE || p[10] != 0xE8) continue;
        if (p[15] != 0x41 || p[16] != 0x0F || p[17] != 0xB7 || p[18] != 0x46 || p[19] != 0x10) continue;
        uint8_t *f = rel32(p, 5), *en = rel32(p + 10, 5);
        if (f < g_text || f > end - sizeof SIG_SETLOCAL || memcmp(f, SIG_SETLOCAL, sizeof SIG_SETLOCAL)) continue;
        if (en < g_text || en > end - 0x80 || !has(en, en + 0x80, SIG_KIDS, sizeof SIG_KIDS)) continue;
        if (!has(p - 0x240, p, SIG_NAME, sizeof SIG_NAME)) continue;
        *site = p; hits++;
    }
    if (hits == 1) return NULL;
    *site = NULL;
    return hits ? "the truncate code was found more than once" : "the truncate code was not found (game update, or another dll changed it)";
}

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
    uint8_t *pg = near_page(site); DWORD old; void *hook = (void *)hk_setlocal;
    if (!pg) return "no free memory near the game's code";
    pg[0] = 0xFF; pg[1] = 0x25; memset(pg + 2, 0, 4); memcpy(pg + 6, &hook, 8);        /* jmp [rip] -> hook */
    if (!VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old)) return "could not make the jump executable";
    f_setlocal = (SetLocalFn)rel32(site, 5);
    int32_t rel = (int32_t)(pg - (site + 5));
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) return "the game's code could not be written";
    memcpy(site + 1, &rel, 4);
    VirtualProtect(site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return NULL;
}

#ifndef GG_TEST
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
    g_editor = !_wcsnicmp(nm, L"call_to_arms_ed", 15);
    wcscpy(g_inipath, path); wcscat(g_inipath, L".ini");
    wcscpy(g_logpath, path); wcscat(g_logpath, g_editor ? L"_editor.log" : !_wcsnicmp(nm, L"call_to_arms_server", 19) ? L"_server.log" : L".log");
    g_seed ^= GetTickCount() * 2654435761u; if (!g_seed) g_seed = 1;
    load_ini();
    if (!cfg_enabled) { logf_("[GEM Gore %s] Enabled=0: not installed", GG_VERSION); return TRUE; }
    uint8_t *site; const char *err = find_site((uint8_t *)GetModuleHandleW(NULL), &site);
    if (!err) err = patch_site(site);
    if (err) { logf_("[GEM Gore %s] NOT installed: %s. {bone truncate} still works, with the engine's clean cut.", GG_VERSION, err); return TRUE; }
    logf_("[GEM Gore %s] installed | truncate call exe+0x%llX, SetLocal exe+0x%llX | %d cut lines, Torn=%d%s", GG_VERSION, OFF(site), OFF(f_setlocal),
          g_rules, cfg_torn, g_editor && cfg_live ? " | editor: gem_gore.ini is read again when you save it" : "");
    return TRUE;
}
#else
#include "../test/gg_test.inc"
#endif
