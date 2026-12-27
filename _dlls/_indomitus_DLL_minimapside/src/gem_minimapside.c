/* GEM MinimapSide 0.1 - {able "minimap"} per side (Call to Arms: Gates of Hell, Indomitus payload)
 *
 *     {able "minimap" 0 enemy}      not on the minimap of players who are enemies of this unit's owner
 *     {able "minimap" 1 enemy}      back on it
 *     sides: enemy, ally (the owner himself too), neutral; several in one command are fine
 *     {able "minimap" 0}            as before: on nobody's minimap, whatever the sides say
 *
 * How the engine does it. "minimap" is one of up to 32 named on / off bits of a unit ({able} names, unit+0xDAD). The
 * minimap asks one function per unit "do I draw this one?"; it tests that bit and knows no sides.
 *
 * What this dll does.
 * 1. It adds five names to the engine's own list: "enemy" and "ally", so that the parser knows the words, and
 *    "minimap_hide_enemy / _ally / _neutral", the bits that hold the state. Being real {able} names, they are saved,
 *    loaded, copied and sent to the clients of a network game by the engine itself.
 * 2. {able}'s parser reads (name, value) pairs, a missing value is 1. After it has read a command, "minimap 0" followed
 *    by side words becomes "minimap_hide_<side> 1", without touching "minimap" itself.
 * 3. The minimap's one call of its "do I draw this one?" function goes through the dll: if the engine says yes and one
 *    of the three bits is set, the side of the player at this pc decides.
 *
 * Display only: nothing of the simulation, the fog of war or the AI changes. Game and editor; the hosted-game server gets
 * parts 1 and 2 (it runs the scripts). Everything is found by its code; if a piece is missing the log says which and
 * nothing is changed.
 *
 * Build: build.bat (zig cc). build.bat test <binaries\x64>: the rules, then the finder on the three exes.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define MM_VERSION "0.1"

typedef struct { int32_t bit; uint8_t on, pad[3]; } Pair;             /* one (name, value) of an {able}; bit -1 = unknown name */
#define A_PAIRS 0x28                                                  /* the action: vector<Pair> begin, end */
#define MAX_BITS 32

typedef uintptr_t (*ParseFn)(uint8_t *action, void *reader);
typedef uint8_t   (*MarkFn)(void *minimap, void *out, uint8_t *unit);
typedef void     *(*TagCtorFn)(void *tag, const char *name);
typedef void      (*TagDtorFn)(void *tag);
typedef int32_t  *(*AddNameFn)(int32_t *bit, const void *tag);        /* the name's bit; adds the name if it is new */
typedef uint8_t  *(*LocalFn)(uint8_t *player);
typedef int32_t   (*RelFn)(const uint8_t *player, const uint8_t *unit, uint8_t undisguised);

static ParseFn   f_parse;
static MarkFn    f_mark;
static TagCtorFn f_tagctor; static TagDtorFn f_tagdtor; static AddNameFn f_addname;
static LocalFn   f_local;                                             /* the player at this pc */
static RelFn     f_rel;                                               /* 1 enemy, 2 own or ally, 0 neutral or nobody's */
static const int32_t *v_minimap, *v_neutral;                          /* the engine's own bits */
static uint32_t  o_bits;                                              /* unit -> the 32 {able} bits (not aligned) */

/* ---------------------------------------------------------------- settings + log */
static int   cfg_enabled = 1, cfg_log = 1;
static WCHAR g_logpath[MAX_PATH], g_inipath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (!cfg_log || g_lines > 200) return;
    if (!g_log && g_logpath[0]) g_log = _wfopen(g_logpath, L"w");
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    if (++g_lines == 201) { fputs("(log full, no more lines)\n", g_log); fflush(g_log); }
}

/* ---------------------------------------------------------------- the names */
enum { ENEMY, ALLY, NEUTRAL, SIDES };
static const char *const k_side[SIDES] = { "enemy", "ally", "neutral" };
static int32_t       g_word[SIDES], g_hide[SIDES];                    /* bit of the word / of minimap_hide_<word> */
static int32_t       g_minimap;
static volatile LONG g_state;                                         /* 0 not yet, 1 being done, 2 ready, 3 no room */
static uint32_t      g_mask;                                          /* the three hide bits; 0 until ready */

static int32_t add_name(const char *name)
{
    static __attribute__((aligned(16))) uint8_t tag[0x80];            /* an engine Tag is 0x60 bytes */
    int32_t bit = -1;
    f_tagctor(tag, name); f_addname(&bit, tag); f_tagdtor(tag);
    return bit;
}
/* At the first {able} the game reads, not at start-up: the engine's own names must be in the list before ours. */
static int names_ready(void)
{
    LONG s = InterlockedCompareExchange(&g_state, 1, 0);
    while (s == 1) { Sleep(0); s = InterlockedCompareExchange(&g_state, 1, 1); }
    if (s) return s == 2;
    int ok = 1; uint32_t mask = 0; char name[40];
    g_minimap = *v_minimap; g_word[NEUTRAL] = *v_neutral;             /* "neutral" is an {able} name of the engine */
    g_word[ENEMY] = add_name(k_side[ENEMY]); g_word[ALLY] = add_name(k_side[ALLY]);
    for (int i = 0; i < SIDES; i++) {
        snprintf(name, sizeof name, "minimap_hide_%s", k_side[i]);
        g_hide[i] = add_name(name);
        if (g_hide[i] < 0 || g_hide[i] >= MAX_BITS || g_word[i] < 0) ok = 0; else mask |= 1u << g_hide[i];
    }
    if (g_minimap < 0) ok = 0;
    if (ok) { g_mask = mask; logf_("sides ready: {able} names %d to %d of %d are the dll's", g_word[ENEMY], g_hide[NEUTRAL], MAX_BITS); }
    else logf_("sides OFF: no room in the engine's list of {able} names (%d of %d used)", g_hide[NEUTRAL], MAX_BITS);
    InterlockedExchange(&g_state, ok ? 2 : 3);
    return ok;
}

/* ---------------------------------------------------------------- {able ...}: after the engine has read it */
static int side_of(int32_t bit) { for (int i = 0; i < SIDES; i++) if (bit == g_word[i]) return i; return -1; }

/* pairs p[0..n): "minimap V" + side words -> minimap_hide_<side> !V. Never makes more pairs than it got. */
static int apply_sides(Pair *p, int n)
{
    int out = 0;
    for (int i = 0; i < n;) {
        Pair a = p[i++];
        if (a.bit == g_minimap && i < n && side_of(p[i].bit) >= 0) {
            for (int s; i < n && (s = side_of(p[i].bit)) >= 0; i++) {
                p[out].bit = g_hide[s]; p[out++].on = !a.on;
                logf_("read {able minimap %d %s}", a.on != 0, k_side[s]);
            }
        } else if (a.bit == g_word[ENEMY] || a.bit == g_word[ALLY]) {
            logf_("{able ... %s}: a side only means something right after minimap 0 or minimap 1; ignored", k_side[side_of(a.bit)]);
        } else p[out++] = a;
    }
    return out;
}
static uintptr_t hk_parse(uint8_t *action, void *reader)
{
    int ok = names_ready();
    uintptr_t r = f_parse(action, reader);
    Pair **v = (Pair **)(action + A_PAIRS);
    if (ok && v[0] && v[1] > v[0]) v[1] = v[0] + apply_sides(v[0], (int)(v[1] - v[0]));
    return r;
}

/* ---------------------------------------------------------------- the minimap: draw this unit? */
static uint8_t hk_mark(void *minimap, void *out, uint8_t *unit)
{
    uint8_t yes = f_mark(minimap, out, unit);
    if (!yes) return yes;
    uint32_t bits; memcpy(&bits, unit + o_bits, 4);
    if (!(bits & g_mask)) return yes;                                 /* nearly every unit */
    uint8_t me = 0xFF; f_local(&me);
    int rel = f_rel(&me, unit, 0);                                    /* the same question that picks the icon's colour */
    return bits >> g_hide[rel == 1 ? ENEMY : rel == 2 ? ALLY : NEUTRAL] & 1 ? 0 : yes;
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

static void **find_vtable(const char *name)                           /* by RTTI name; the one at object offset 0 */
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

/* the static initialiser of an {able} name:  lea rdx,"name" ; lea rcx,tag ; call Tag ; lea rdx,tag ; lea rcx,BIT ;
   call AddName ; lea rcx,tag ; call ~Tag     (the editor has nops in between) */
static uint8_t *skip_nop(uint8_t *p) { while (*p == 0x90) p++; return p; }
static int find_name(const char *name, const int32_t **bit)
{
    static const uint8_t lea_rcx[5] = { 0x48, 0x8D, 0x4C, 0x24, 0x20 }, lea_rdx[5] = { 0x48, 0x8D, 0x54, 0x24, 0x20 };
    size_t nl = strlen(name) + 1; int found = 0;
    for (uint8_t *p = g_text.p, *end = g_text.p + g_text.n - 0x60; p < end; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || memcmp(p + 7, lea_rcx, 5)) continue;
        uint8_t *str = rel32(p, 7), *q = p + 12, *ctor, *add, *dtor, *var;
        if (str < g_rdata.p || str + nl > g_rdata.p + g_rdata.n || memcmp(str, name, nl) || *q != 0xE8) continue;
        ctor = rel32(q, 5); q = skip_nop(q + 5);
        if (memcmp(q, lea_rdx, 5)) continue;
        q += 5;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x0D || q[7] != 0xE8) continue;
        var = rel32(q, 7); add = rel32(q + 7, 5); q = skip_nop(q + 12);
        if (memcmp(q, lea_rcx, 5) || q[5] != 0xE8) continue;
        dtor = rel32(q + 5, 5);
        if (!in_text(ctor) || !in_text(add) || !in_text(dtor) || var < g_data.p || var >= g_data.p + g_data.n) continue;
        if (found++) return 0;
        *bit = (const int32_t *)var; f_tagctor = (TagCtorFn)ctor; f_addname = (AddNameFn)add; f_tagdtor = (TagDtorFn)dtor;
    }
    return found == 1;
}

/* NULL = everything found; *slot = the {able} parser in its vtable, *site = the minimap's call to redirect */
static const char *find_all(uint8_t *base, void ***slot, uint8_t **site)
{
    uint8_t *p;
    *slot = NULL; *site = NULL;
    if (!get_sections(base) || g_text.n < 0x100000) return "no engine code in this exe";
    if (!find_name("neutral", &v_neutral) || !find_name("minimap", &v_minimap)) return "the engine's list of {able} names was not found";

    /* {able}: slot 9 runs it (pairs at +28h, bits at unit + d32), slot 5 reads it */
    void **vt = find_vtable(".?AUeAble@Interaction@@");
    if (!vt || !in_text(vt[9])) return "the {able} command was not found";
    p = vt[9];
    if (scan(p, 0x20, "4C 8B 49 28 4C 3B 49 30 74 ?? 4C 8B 51 30 4D 3B CA 74 ?? 49 81 C0", NULL) != p || !scan(p, 0x60, "41 80 79 04 00", NULL) || !scan(p, 0x60, "49 83 C1 08", NULL))
        return "the {able} command is not laid out as expected";
    o_bits = d32(p + 22);
    if (!in_text(vt[5])) return "the {able} parser is already changed by another dll";
    f_parse = (ParseFn)vt[5];

    /* the minimap: mov r8,unit ; lea rdx,out ; mov rcx,minimap ; call Mark ; test al,al ; je ; (the same) ; call Add */
    p = only("4C 8B 43 28 48 8D 54 24 30 49 8B CD E8 ?? ?? ?? ?? 84 C0 74 ?? 4C 8B 43 28 48 8D 54 24 30 49 8B CD E8");
    if (!p) return "the minimap's unit loop was not found";
    p += 12; f_mark = (MarkFn)rel32(p, 5);
    if (!in_text(f_mark)) return "the minimap is already changed by another dll";
    int reads = 0;                                                    /* Mark must be the function that tests the "minimap" bit */
    for (uint8_t *q = (uint8_t *)f_mark; q < (uint8_t *)f_mark + 0x140; q++) if (q[0] == 0x8B && q[1] == 5 && rel32(q, 6) == (uint8_t *)v_minimap) reads = 1;
    if (!reads) return "the minimap's unit test does not look at the {able} bit";

    uint8_t *loc = only("0F B6 05 ?? ?? ?? ?? 88 01 48 8B C1 C3");
    uint8_t *rel = only("48 85 D2 74 ?? 8B 82 ?? ?? 00 00 C1 E8 08 A8 01 74 ?? 45 84 C0 74 09 0F B6 82 ?? ?? 00 00 EB 07 0F B6 82 ?? ?? 00 00 0F B6 09 3A C8");
    if (!loc || !rel) return "the friend / enemy test was not found";
    f_local = (LocalFn)loc; f_rel = (RelFn)rel;
    *slot = &vt[5]; *site = p;
    return NULL;
}

/* ---------------------------------------------------------------- patch: one vtable slot, 4 address bytes of one call */
static uint8_t *near_page(uint8_t *site)                              /* a page a 32-bit call can reach */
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
static const char *patch(void **slot, uint8_t *site)                  /* site NULL = the server: no minimap */
{
    DWORD old, prot; void *hook = (void *)hk_mark;
    if (site) {
        uint8_t *pg = near_page(site);
        if (!pg) return "no free memory near the game's code";
        pg[0] = 0xFF; pg[1] = 0x25; memset(pg + 2, 0, 4); memcpy(pg + 6, &hook, 8);        /* jmp [rip] -> hook */
        if (!VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old)) return "could not make the jump executable";
        int32_t rel = (int32_t)(pg - (site + 5));
        if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) return "the game's code could not be written";
        memcpy(site + 1, &rel, 4);
        VirtualProtect(site, 5, old, &prot);
        FlushInstructionCache(GetCurrentProcess(), site, 5);
    }
    /* last: without it no unit ever gets a hide bit, and the call above changes nothing */
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) return "the {able} command's table could not be written";
    *slot = (void *)hk_parse;
    VirtualProtect(slot, 8, old, &prot);
    return NULL;
}

#ifndef MM_TEST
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
    cfg_enabled = (int)GetPrivateProfileIntW(L"MinimapSide", L"Enabled", cfg_enabled, g_inipath);
    cfg_log     = (int)GetPrivateProfileIntW(L"MinimapSide", L"Log", cfg_log, g_inipath);
    if (!cfg_enabled) { logf_("[GEM MinimapSide %s] Enabled=0: not installed", MM_VERSION); return TRUE; }
    void **slot; uint8_t *site; const char *err = find_all((uint8_t *)GetModuleHandleW(NULL), &slot, &site);
    if (!err) err = patch(slot, server ? NULL : site);
    if (err) { logf_("[GEM MinimapSide %s] NOT installed: %s. {able minimap 0 <side>} hides from everyone.", MM_VERSION, err); return TRUE; }
    logf_("[GEM MinimapSide %s] installed | {able} parser exe+0x%llX%s exe+0x%llX", MM_VERSION, OFF(f_parse),
          server ? " | server: no minimap to change, unit test" : " | minimap unit test", OFF(f_mark));
    return TRUE;
}
#else
#include "../test/mm_test.inc"
#endif
