/* GEM HeightmapGuard 0.2 - stops the engine leaving stale patch records in its visibility heightmap, and
 * skips one instead of crashing (Call to Arms: Gates of Hell, GEM 2, 1.069)
 *
 * 0.2 (Dec 21 2026, player server crash exe+0x6AA7A0 on release v2.2 with 0.1 loaded):
 *  - where the stale records come from: a patch object has two flags, +0x1A "up to date" and +0x1B "too small"
 *    (footprint under 2.5 x 2.5 units: never registered in the grid, but it still gets one point). The sensor
 *    code hides a viewer's / target's own patch while it traces and puts it back after (server exe+0x6AF7A0 /
 *    0x6AF7C0). Both test only +0x1A, so "put back" REGISTERS a too small patch. Delete (0x6AF1F0) tests
 *    +0x1B and skips the unregister: the record stays in the cell, its patch is freed. Fix: both test
 *    word[+0x1A] == 1 (up to date and not too small), rewritten in place, the 10 int3 after them give the room.
 *  - the guard also covers the two loops of the remove function (server exe+0x6AA630), where that crash was.
 *
 * eVisibilityHeightmap keeps a grid of 10-unit cells; each cell holds a list of the heightmap patches
 * (craters, trenches, any entity with a land heightmap) that touch it. A patch = a vector of 20-byte
 * points (x, y, heights, saved bytes). Two helpers walk every record of every cell in a rectangle:
 *   restore  (server exe+0x6997E0, game exe+0x8848D0, editor exe+0x708940): saved bytes -> height grids
 *   apply    (server exe+0x699980, game exe+0x884A70, editor exe+0x708B00): grids -> saved bytes, new heights
 * The engine sometimes leaves a record in a cell after its patch was freed. The next crater on that cell
 * then reads freed memory: ACCESS_VIOLATION in the restore loop (server crash Nov 15 2026, macro barrage
 * on 3v3_trenches; game crash Oct 29 2026; _notes\known_bugs.md).
 *
 * The guard patches no engine code. It adds a first-chance vectored exception handler that acts on an
 * access violation only when the faulting instruction is inside one of the four per-record loop bodies:
 *   fault in the body [L0, N)        -> continue at N   (the loop's own "next record" step)
 *   fault at N itself (bad list node) -> continue at E   (the loop's own "cell done" step)
 * Both targets use only registers the body never changes (list node, list end) or reload from the stack,
 * so the walk carries on with the next record / next cell. Any other exception is passed on untouched.
 * The engine installs only an unhandled-exception filter, which runs after vectored handlers.
 *
 * Cost: nothing while no exception is raised. What is lost: the stale record's saved heights are not
 * written back to its cell (one 10-unit cell of the visibility heightmap may keep slightly wrong values).
 * A stale record whose memory is still readable never faults and is not seen by this dll.
 *
 * MP: wanted in the dedicated server above all (ini Server=1), and in every client / the editor.
 *
 * Build: build.bat   Offline test (finders + the engine's own loops on a faked grid): build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define HG_VERSION "0.2"
#define HG_SECT    "HeightmapGuard"

/* ---------------------------------------------------------------- config */
static int cfg_log = 1, cfg_maxlines = 200;
#ifndef HG_TEST
static int cfg_enabled = 1, cfg_server = 1, cfg_fix = 1;

/* ---------------------------------------------------------------- log (no CRT file locks: used inside the handler) */
static char   g_logpath[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;
#endif
static volatile LONG g_lines;
static void logf_(const char *fmt, ...)
{
    char buf[512];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 3) n = (int)sizeof buf - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
#ifdef HG_TEST
    fwrite(buf, 1, (size_t)n, stdout); fflush(stdout);
#else
    if (g_log == INVALID_HANDLE_VALUE && g_logpath[0])
        g_log = CreateFileA(g_logpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_log == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(g_log, buf, (DWORD)n, &w, NULL);
#endif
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
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

static size_t parse_pat(const char *s, uint8_t *b, uint8_t *m)
{
    size_t n = 0;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { b[n] = 0; m[n] = 0; }
        else { b[n] = (uint8_t)strtoul(s, NULL, 16); m[n] = 1; }
        n++; s += 2;
    }
    return n;
}
static uint8_t *scan(uint8_t *p, size_t n, const char *pat, int *count)
{
    uint8_t b[96], m[96], *first = NULL; size_t k = parse_pat(pat, b, m);
    if (count) *count = 0;
    if (k > n) return NULL;
    for (size_t i = 0; i + k <= n; i++) {
        if (p[i] != b[0]) continue;
        size_t j = 1;
        while (j < k && (!m[j] || p[i + j] == b[j])) j++;
        if (j < k) continue;
        if (!first) first = p + i;
        if (!count) break;
        ++*count;
    }
    return first;
}

/* ---------------------------------------------------------------- the four loops */
/* l0..n = record body, n = next-record step, e = cell done, t = separate list node read at the loop top (or NULL) */
typedef struct { const char *name; uint8_t *l0, *n, *e, *t; volatile LONG skips; } Site;
#define NSITE 4
static Site g_site[NSITE] = { { "restore", 0, 0, 0, 0, 0 }, { "apply", 0, 0, 0, 0, 0 },
                              { "remove-undo", 0, 0, 0, 0, 0 }, { "remove-redo", 0, 0, 0, 0, 0 } };
static uint8_t *g_hide[2];      /* sensor code: hide a patch / put it back */

/* the loop's "next record" step at n: mov rdx,[rdx(+8)] ; cmp rdx,<end> ; jne <loop> -> address after the jne */
static uint8_t *after_next(uint8_t *n, int movlen)
{
    uint8_t *c = n + movlen;                                    /* 4x 3B xx = cmp reg,reg */
    if ((c[0] & 0xF8) != 0x48 || c[1] != 0x3B) return NULL;
    if (c[3] == 0x75) return c + 5;
    if (c[3] == 0x0F && c[4] == 0x85) return c + 9;
    return NULL;
}

static const char *find_all(uint8_t *base)
{
    int na = 0, nb = 0, nc = 0, nd = 0;
    for (int i = 0; i < NSITE; i++) g_site[i].l0 = g_site[i].t = NULL;
    if (!get_sections(base)) return "sections not found";

    /* restore: mov rax,[rdx+8] ; mov rcx,[rax+10] ; mov rax,[rcx] ; mov rcx,[rcx+8] ; cmp rax,rcx ; je N */
    uint8_t *a = scan(g_text.p, g_text.n, "48 8B 42 08 48 8B 48 10 48 8B 01 48 8B 49 08 48 3B C1 74 ?? 44 8B", &na);
    if (na != 1) return na ? "restore loop ambiguous" : "restore loop not found";
    uint8_t *an = a + 0x14 + (int8_t)a[0x13];
    if (an <= a + 0x20 || an > a + 0x200 || memcmp(an, "\x48\x8B\x52\x08", 4)) return "restore loop: next-record step not recognised";
    uint8_t *ae = after_next(an, 4);
    if (!ae) return "restore loop: end of list test not recognised";
    if (!scan(a, (size_t)(an - a), "48 83 C0 14 48 3B C1", NULL)) return "restore loop: 20-byte point step not found";

    /* apply: mov rcx,[rdx+10] ; test rcx,rcx ; je N ; mov rax,[rcx] ; mov rcx,[rcx+8] ; cmp rax,rcx ; je N */
    uint8_t *b = scan(g_text.p, g_text.n, "48 8B 4A 10 48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 48 8B 49 08 48 3B C1 0F 84", &nb);
    if (nb != 1) return nb ? "apply loop ambiguous" : "apply loop not found";
    uint8_t *bn = b + 13 + *(int32_t *)(b + 9);
    if (bn <= b + 0x20 || bn > b + 0x200 || memcmp(bn, "\x48\x8B\x12", 3)) return "apply loop: next-record step not recognised";
    if (b + 29 + *(int32_t *)(b + 25) != bn) return "apply loop: the two skips differ";
    uint8_t *be = after_next(bn, 3);
    if (!be) return "apply loop: end of list test not recognised";
    if (!scan(b, (size_t)(bn - b), "48 83 C0 14 48 3B C1", NULL)) return "apply loop: 20-byte point step not found";

    /* remove, undo the newer records: mov rax,[r8+8] ; mov r8,rax ; cmp rax,r9 ; je E ; mov rdx,[rax+10] ;
       mov rax,[rdx] ; mov rdx,[rdx+8] ; cmp rax,rdx ; je N */
    uint8_t *c = scan(g_text.p, g_text.n, "49 8B 40 08 4C 8B C0 49 3B C1 0F 84 ?? ?? ?? ?? 48 8B 50 10 48 8B 02 48 8B 52 08 48 3B C2 74", &nc);
    if (nc != 1) return nc ? "remove-undo loop ambiguous" : "remove-undo loop not found";
    uint8_t *cn = c + 0x20 + (int8_t)c[0x1F];
    if (cn <= c + 0x20 || cn > c + 0x200) return "remove-undo loop: next-record step not recognised";
    uint8_t *ce = after_next(cn, 0);
    if (!ce || c + 16 + *(int32_t *)(c + 12) != ce) return "remove-undo loop: end of list test not recognised";
    if (!scan(c, (size_t)(cn - c), "48 83 C0 14 48 3B C2", NULL)) return "remove-undo loop: 20-byte point step not found";

    /* remove, redo them: mov rcx,[rbx+10] ; mov rax,[rcx] ; mov rcx,[rcx+8] ; cmp rax,rcx ; je N */
    uint8_t *d = scan(ce, 0x100, "48 8B 4B 10 48 8B 01 48 8B 49 08 48 3B C1 0F 84", &nd);
    if (nd != 1) return nd ? "remove-redo loop ambiguous" : "remove-redo loop not found";
    uint8_t *dn = d + 20 + *(int32_t *)(d + 16);
    if (dn <= d + 0x20 || dn > d + 0x200 || memcmp(dn, "\x48\x8B\x1B", 3)) return "remove-redo loop: next-record step not recognised";
    uint8_t *de = after_next(dn, 3);
    if (!de) return "remove-redo loop: end of list test not recognised";
    if (!scan(d, (size_t)(dn - d), "48 83 C0 14 48 3B C1", NULL)) return "remove-redo loop: 20-byte point step not found";

    g_site[0].l0 = a; g_site[0].n = an; g_site[0].e = ae;
    g_site[1].l0 = b; g_site[1].n = bn; g_site[1].e = be;
    g_site[2].l0 = c + 16; g_site[2].n = cn; g_site[2].e = ce; g_site[2].t = c;
    g_site[3].l0 = d; g_site[3].n = dn; g_site[3].e = de;
    return NULL;
}

/* ---------------------------------------------------------------- the source fix */
/* cmp byte[rcx+1A],0 ; je out ; mov rdx,rcx ; lea rcx,[manager] ; jmp hide / put back ; out: ret ; 10x int3 */
#define SIG_HIDE "80 79 1A 00 74 0F 48 8B D1 48 8D 0D ?? ?? ?? ?? E9 ?? ?? ?? ?? C3 CC CC CC CC CC CC CC CC CC CC"
static const char *find_fix(void)
{
    int n = 0, k = 0;
    g_hide[0] = g_hide[1] = NULL;
    uint8_t *a = scan(g_text.p, g_text.n, SIG_HIDE, &n);
    if (n != 2) return n ? "hide / put back pair ambiguous" : "hide / put back pair not found";
    uint8_t *b = scan(a + 32, 32, SIG_HIDE, NULL);              /* the two sit back to back */
    if (b != a + 32) return "hide / put back pair not back to back";
    if (a + 16 + *(int32_t *)(a + 12) != b + 16 + *(int32_t *)(b + 12)) return "hide / put back: different managers";
    /* the unregister gate, proof of the two flag offsets: cmp byte[rbx+1A],0 ; je ; cmp byte[rbx+1B],0 ; jne */
    scan(g_text.p, g_text.n, "80 7B 1A 00 74 ?? 80 7B 1B 00 75", &k);
    if (!k) return "too small flag not recognised";
    g_hide[0] = a; g_hide[1] = b;
    return NULL;
}
/* runs from DllMain, before any engine thread exists */
static const char *apply_fix(void)
{
    for (int i = 0; i < 2; i++) {
        uint8_t *p = g_hide[i], w[23] = { 0x66, 0x83, 0x79, 0x1A, 0x01,         /* cmp word[rcx+1A],1 */
                                          0x75, 0x0F,                           /* jne out */
                                          0x48, 0x8B, 0xD1, 0x48, 0x8D, 0x0D };
        int32_t lea = *(int32_t *)(p + 12) - 1, jmp = *(int32_t *)(p + 17) - 1; /* both moved down one byte */
        DWORD old;
        memcpy(w + 13, &lea, 4); w[17] = 0xE9; memcpy(w + 18, &jmp, 4); w[22] = 0xC3;
        if (!VirtualProtect(p, sizeof w, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect refused";
        memcpy(p, w, sizeof w);
        VirtualProtect(p, sizeof w, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, sizeof w);
    }
    return NULL;
}

/* ---------------------------------------------------------------- the handler */
static LONG CALLBACK hg_veh(EXCEPTION_POINTERS *x)
{
    if (x->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    uint8_t *ip = (uint8_t *)x->ContextRecord->Rip;
    for (int i = 0; i < NSITE; i++) {
        Site *s = &g_site[i];
        if (!s->l0 || ((ip < s->l0 || ip > s->n) && ip != s->t)) continue;
        int node = ip == s->n || ip == s->t;
        uint8_t *to = node ? s->e : s->n;
        LONG k = InterlockedIncrement(&s->skips);
        if (cfg_log && InterlockedIncrement(&g_lines) <= cfg_maxlines) {
            const ULONG_PTR *inf = x->ExceptionRecord->ExceptionInformation;
            logf_("skip: %s loop, fault at exe+0x%llX %s 0x%llX -> %s (exe+0x%llX) | rax %llX rcx %llX rdx %llX rbx %llX r8 %llX | %ld in this loop",
                  s->name, OFF(ip), inf[0] == 1 ? "writing" : "reading", (unsigned long long)inf[1],
                  node ? "rest of this cell skipped" : "record skipped", OFF(to),
                  x->ContextRecord->Rax, x->ContextRecord->Rcx, x->ContextRecord->Rdx, x->ContextRecord->Rbx, x->ContextRecord->R8, k);
        }
        x->ContextRecord->Rip = (DWORD64)to;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

#ifndef HG_TEST
static void install(int is_server)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (cfg_enabled && cfg_fix && g_text.p && !(is_server && !cfg_server)) {
        const char *fe = find_fix();
        if (!fe) fe = apply_fix();
        if (fe) logf_("[GEM HeightmapGuard %s] source fix NOT installed: %s", HG_VERSION, fe);
        else    logf_("[GEM HeightmapGuard %s] source fix installed | hide exe+0x%llX, put back exe+0x%llX", HG_VERSION, OFF(g_hide[0]), OFF(g_hide[1]));
    }
    if (err) { logf_("[GEM HeightmapGuard %s] NOT installed: %s", HG_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM HeightmapGuard %s] Enabled=0: not installed", HG_VERSION); return; }
    if (is_server && !cfg_server) { logf_("[GEM HeightmapGuard %s] Server=0: not installed in the server", HG_VERSION); return; }
    if (!AddVectoredExceptionHandler(1, hg_veh)) { logf_("[GEM HeightmapGuard %s] NOT installed: handler refused (%lu)", HG_VERSION, GetLastError()); return; }
    logf_("[GEM HeightmapGuard %s] installed | Log=%d", HG_VERSION, cfg_log);
    for (int i = 0; i < NSITE; i++)
        logf_("  %-11s loop exe+0x%llX..0x%llX (cell done 0x%llX)", g_site[i].name, OFF(g_site[i].l0), OFF(g_site[i].n), OFF(g_site[i].e));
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
        int server = strstr(nm, "_server") != NULL;
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_ed") ? "_editor" : (server ? "_server" : ""));
        cfg_enabled  = GetPrivateProfileIntA(HG_SECT, "Enabled", 1, ini);
        cfg_log      = GetPrivateProfileIntA(HG_SECT, "Log", 1, ini);
        cfg_server   = GetPrivateProfileIntA(HG_SECT, "Server", 1, ini);
        cfg_maxlines = GetPrivateProfileIntA(HG_SECT, "MaxLogLines", 200, ini);
        cfg_fix      = GetPrivateProfileIntA(HG_SECT, "FixSource", 1, ini);
        install(server);
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* hg_test.exe <exe>: finders on the mapped exe, then the engine's own restore / apply helpers run on a
   hand-made one-cell grid whose list holds good records and stale ones (unreadable patch, unreadable
   points, unreadable list node). Without the handler each stale case is an access violation. */
typedef void (*WalkFn)(void *self, void *grid, const int *rect);
typedef struct Node { struct Node *next, *prev; void *patch; } Node;
typedef struct { uint8_t *begin, *end; } Patch;
#pragma pack(push, 1)
typedef struct { int32_t x, y; uint8_t h, h2, saved[10]; } Point;   /* 20 bytes */
#pragma pack(pop)

static __attribute__((aligned(16))) uint8_t t_grid[0x80];
static uint8_t t_g1[100], t_g2[100];
static struct { Node *head; void *pad; } t_cell[1];
static Node  t_head, t_n[3];
static Patch t_p[3];
static Point t_pt[3];
static uint8_t *t_bad;                                              /* reserved, never committed: any access faults */

static uint8_t *func_start(uint8_t *in)
{
    for (uint8_t *a = (uint8_t *)((uintptr_t)in & ~(uintptr_t)15); a > in - 0x200; a -= 16)
        if (a[-1] == 0xCC || a[-1] == 0xC3) return a;
    return NULL;
}
static void build(int stale)                                        /* 0 none, 1 patch pointer, 2 points pointer, 3 list node */
{
    memset(t_grid, 0, sizeof t_grid); memset(t_g1, 7, sizeof t_g1); memset(t_g2, 9, sizeof t_g2);
    *(uint8_t **)(t_grid + 0x00) = t_g2; *(int32_t *)(t_grid + 0x10) = 10;
    *(uint8_t **)(t_grid + 0x18) = t_g1; *(int32_t *)(t_grid + 0x28) = 10;
    *(void **)(t_grid + 0x30) = t_cell;  *(void **)(t_grid + 0x38) = t_cell + 1;
    *(int32_t *)(t_grid + 0x48) = 1;     *(int32_t *)(t_grid + 0x60) = 0;
    t_cell[0].head = &t_head;
    t_head.next = &t_n[0]; t_head.prev = &t_n[2];
    for (int i = 0; i < 3; i++) {
        t_n[i].next = i < 2 ? &t_n[i + 1] : &t_head; t_n[i].prev = i ? &t_n[i - 1] : &t_head; t_n[i].patch = &t_p[i];
        t_pt[i] = (Point){ i + 1, i + 1, (uint8_t)(50 + i), (uint8_t)(60 + i), { (uint8_t)(20 + i), (uint8_t)(30 + i) } };
        t_p[i].begin = (uint8_t *)&t_pt[i]; t_p[i].end = (uint8_t *)(&t_pt[i] + 1);
    }
    if (stale == 1) t_n[1].patch = t_bad;
    if (stale == 2) { t_p[1].begin = t_bad + 4; t_p[1].end = t_bad + 0x800; }
    if (stale == 3) { t_n[1].prev = (Node *)t_bad; t_n[1].next = (Node *)t_bad; }
}

/* the remove function and the hide / put back pair, run for real: their operator new / delete go to malloc / free */
typedef void (*RemFn)(void *mgr, void *patch);
typedef void (*PatchFn)(void *patch);
typedef struct { uint8_t *begin, *end, *cap; uint16_t gen; uint8_t fresh, small_; uint32_t pad; int32_t x0, y0, x1, y1; void *ent; } FullPatch;
static __attribute__((aligned(16))) uint8_t t_maphead[0x40];
static void *t_new(size_t n) { return malloc(n); }
static void t_del(void *p) { free(p); }
static uint8_t *rel(uint8_t *p) { return p + 4 + *(int32_t *)p; }               /* target of a rel32 at p */
static uint8_t *nth_call(uint8_t *f, int k)                                      /* target of the k-th E8 in a short function */
{
    for (uint8_t *p = f; p < f + 0x60; p++) if (*p == 0xE8 && !k--) return rel(p + 1);
    return NULL;
}
static void redirect(uint8_t *at, void *to)
{
    DWORD o; VirtualProtect(at, 14, PAGE_EXECUTE_READWRITE, &o);
    memcpy(at, "\xFF\x25\0\0\0\0", 6); memcpy(at + 6, &to, 8);
}
static void grid_reset(void)
{
    build(0); t_head.next = t_head.prev = &t_head; *(uint64_t *)&t_cell[0].pad = 0;
    memset(t_maphead, 0, sizeof t_maphead); t_maphead[0x18] = t_maphead[0x19] = 1;
    for (int i = 0; i < 3; i++) ((void **)t_maphead)[i] = t_maphead;
    *(void **)(t_grid + 0x50) = t_maphead; *(uint64_t *)(t_grid + 0x58) = 0;
}
static int cell_count(void) { int k = 0; for (Node *n = t_head.next; n != &t_head && k < 99; n = n->next) k++; return k; }
static FullPatch mk(int i, int small_)
{
    t_pt[i] = (Point){ i + 1, i + 1, (uint8_t)(50 + i), (uint8_t)(60 + i), { 0 } };
    return (FullPatch){ (uint8_t *)&t_pt[i], (uint8_t *)(&t_pt[i] + 1), (uint8_t *)(&t_pt[i] + 1), 1, 1, (uint8_t)small_, 0, i + 1, i + 1, i + 1, i + 1, NULL };
}
static int check(const char *what, long got, long want)
{
    printf("  %-66s %ld %s\n", what, got, got == want ? "OK" : "FAIL"); return got != want;
}
static int test_source(void)
{
    int bad = 0;
    const char *err = find_fix();
    if (err) { printf("  FAIL source fix: %s\n", err); return 1; }
    uint8_t *mgr = rel(g_hide[0] + 12), *hide_in = rel(g_hide[0] + 17), *back_in = rel(g_hide[1] + 17);
    RemFn remove_ = (RemFn)nth_call(hide_in, 1), add = (RemFn)nth_call(back_in, 1);
    uint8_t *del = scan(g_site[2].e, 0x40, "48 FF 4F 08 E8", NULL), *nw = scan((uint8_t *)add, 0x280, "B9 18 00 00 00 E8", NULL);
    /* "unregister" = same gate as delete: cmp byte[rbx+1A],0 ; je ; cmp byte[rbx+1B],0 ; jne ; ... call remove ; mov byte[rbx+1A],0 ; add rsp,20 ; pop ; ret */
    uint8_t *gate = scan(g_text.p, g_text.n, "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 80 7B 1A 00 74 ?? 80 7B 1B 00 75", NULL);
    if (!gate) gate = scan(g_text.p, g_text.n, "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 84 C0 74 18 4C 8D 05 ?? ?? ?? ?? BA 1D 01 00 00 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
                                               "80 7B 1A 00 74 ?? 80 7B 1B 00 75", NULL);       /* editor: asserts the thread */
    printf("  source fix: hide exe+0x%llX, put back exe+0x%llX, remove exe+0x%llX, add exe+0x%llX, unregister exe+0x%llX\n",
           OFF(g_hide[0]), OFF(g_hide[1]), OFF(remove_), OFF(add), gate ? OFF(gate) : 0);
    if (!del || !nw || !gate) { printf("  FAIL test setup: helper calls not found\n"); return 1; }
    redirect(rel(nw + 6), (void *)t_new); redirect(rel(del + 5), (void *)t_del);
    { uint8_t *thr = rel(gate + 10); DWORD o; VirtualProtect(thr, 3, PAGE_EXECUTE_READWRITE, &o); memcpy(thr, "\x31\xC0\xC3", 3); }  /* thread check: return 0 */
    *(void **)(mgr + 0x30) = t_grid;
    PatchFn hide = (PatchFn)g_hide[0], back = (PatchFn)g_hide[1], unreg = (PatchFn)gate;

    /* remove with a stale record behind the own one = the Dec 21 2026 crash */
    for (int c = 1; c <= 3; c++) {
        grid_reset();
        FullPatch a = mk(0, 0), own = mk(1, 0), st = mk(2, 0);
        add(mgr, &a); add(mgr, &own); add(mgr, &st);
        Node *sn = t_head.prev; LONG u = g_site[2].skips, r = g_site[3].skips;
        if (c == 1) sn->patch = t_bad;
        if (c == 2) { st.begin = (uint8_t *)0x000308de000177bdull; st.end = (uint8_t *)0x000260ba00026071ull; }  /* the crash's values */
        if (c == 3) { st.begin = t_bad + 4; st.end = t_bad + 0x800; }
        remove_(mgr, &own);
        static const char *w[4] = { 0, "remove: stale patch unreadable, faults caught", "remove: the player crash's own pointers, faults caught", "remove: stale points unreadable, faults caught" };
        bad |= check(w[c], (g_site[2].skips - u) + (g_site[3].skips - r), 2);
        bad |= check("  own record gone, two left", cell_count(), 2);
        bad |= check("  own height taken back out of the grid", t_g1[2 * 10 + 2], 7);
    }
    for (int fixed = 0; fixed < 2; fixed++) {
        if (fixed && (err = apply_fix())) { printf("  FAIL %s\n", err); return 1; }
        const char *tag = fixed ? "FIXED " : "ENGINE";
        char b[96];
        grid_reset(); FullPatch s = mk(0, 1);
        hide(&s); back(&s);
        snprintf(b, sizeof b, "%s: too small patch, hide + put back: records in cell", tag); bad |= check(b, cell_count(), fixed ? 0 : 1);
        unreg(&s);
        snprintf(b, sizeof b, "%s: ... after unregister: records left behind", tag); bad |= check(b, cell_count(), fixed ? 0 : 1);
        grid_reset(); FullPatch n = mk(1, 0); add(mgr, &n);
        bad |= check("  normal patch: added", cell_count(), 1);
        hide(&n); bad |= check("  normal patch: hidden", cell_count(), 0); bad |= check("  normal patch: its height out of the grid", t_g1[22], 7);
        back(&n); bad |= check("  normal patch: put back", cell_count(), 1); bad |= check("  normal patch: its height back in", t_g1[22], 51);
        unreg(&n); bad |= check("  normal patch: unregistered", cell_count(), 0);
        grid_reset(); FullPatch z = mk(1, 0); z.fresh = 0;
        hide(&z); back(&z); bad |= check("  patch not up to date: left alone", cell_count(), 0);
    }
    return bad;
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: hg_test <exe>\n"); return 1; }
    HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
    const char *err = find_all((uint8_t *)m);
    if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
    WalkFn f[2] = { (WalkFn)func_start(g_site[0].l0), (WalkFn)func_start(g_site[1].l0) };
    printf("%s:\n", argv[1]);
    for (int i = 0; i < 2; i++)
        printf("  %-7s helper exe+0x%llX | loop exe+0x%llX, next record 0x%llX, cell done 0x%llX\n", g_site[i].name,
               OFF(f[i]), OFF(g_site[i].l0), OFF(g_site[i].n), OFF(g_site[i].e));
    if (!f[0] || !f[1]) { printf("  FAIL helper start not found\n"); return 1; }
    t_bad = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    AddVectoredExceptionHandler(1, hg_veh);

    static const int rect[4] = { 0, 0, 0, 0 };
    static const char *what[4] = { "all records good", "stale: patch unreadable", "stale: points unreadable", "stale: list node unreadable" };
    /* which of the 3 records must have been processed: restore walks back to front, apply front to back */
    /* case 3: record 1 itself is good, the node behind it (in walk order) is not: restore faults on the node's
       patch read, again on the node after "next record", then at "next record" itself; apply on the last two */
    static const int want[2][4][3] = { { {1,1,1}, {1,0,1}, {1,0,1}, {0,1,1} }, { {1,1,1}, {1,0,1}, {1,0,1}, {1,1,0} } };
    static const int faults[2][4] = { { 0, 1, 1, 3 }, { 0, 1, 1, 2 } };
    int bad = 0;
    for (int h = 0; h < 2; h++) for (int c = 0; c < 4; c++) {
        build(c);
        LONG before = g_site[h].skips;
        f[h](NULL, t_grid, rect);
        int ok = g_site[h].skips - before == faults[h][c];
        for (int i = 0; i < 3; i++) {
            int at = (i + 1) * 10 + (i + 1), done;
            if (h == 0) done = t_g1[at] == 20 + i && t_g2[at] == 30 + i;            /* saved bytes written back */
            else        done = t_pt[i].saved[0] == 7 && t_g1[at] == 50 + i;         /* grid saved, new height in */
            if (done != want[h][c][i]) ok = 0;
            if (!want[h][c][i] && t_g1[at] != 7) ok = 0;                            /* a skipped record leaves its cell bytes alone */
        }
        printf("  %-7s %-28s faults caught %ld %s\n", g_site[h].name, what[c], (long)(g_site[h].skips - before), ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    /* an access violation anywhere else must be passed on */
    {
        LONG before = g_site[0].skips + g_site[1].skips;
        EXCEPTION_RECORD er = { 0 }; CONTEXT cx = { 0 }; EXCEPTION_POINTERS xp = { &er, &cx };
        er.ExceptionCode = EXCEPTION_ACCESS_VIOLATION; cx.Rip = (DWORD64)(g_site[0].l0 - 1);
        LONG r1 = hg_veh(&xp);
        cx.Rip = (DWORD64)(g_site[1].n + 1);
        LONG r2 = hg_veh(&xp);
        er.ExceptionCode = 0xE06D7363; cx.Rip = (DWORD64)g_site[0].l0;
        LONG r3 = hg_veh(&xp);
        int ok = r1 == EXCEPTION_CONTINUE_SEARCH && r2 == EXCEPTION_CONTINUE_SEARCH && r3 == EXCEPTION_CONTINUE_SEARCH &&
                 g_site[0].skips + g_site[1].skips == before;
        printf("  faults outside the loops / other exception codes passed on %s\n", ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    for (int i = 2; i < NSITE; i++)
        printf("  %-11s loop exe+0x%llX..0x%llX, cell done 0x%llX\n", g_site[i].name, OFF(g_site[i].l0), OFF(g_site[i].n), OFF(g_site[i].e));
    bad |= test_source();
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
