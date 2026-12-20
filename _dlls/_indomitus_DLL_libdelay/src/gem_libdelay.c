/* GEM LibDelay 0.1 - runs entity {delay} blocks on the unit preview models of the Units Library
 * (Call to Arms: Gates of Hell, GEM 2, game exe 1.069)
 *
 * An entity's {delay} / {delay_ex} goes into its eEntityHandler (entity +0x540): a list of 0xA0-byte
 * entries at handler +0x88 with the due game tick at +0. The list is worked off by the handler's
 * processor (game exe+0x77A170), which the engine calls only from the per-quant entity update
 * (exe+0x730250 at +0x34D: "if (ent->handler && handler->active) process(handler)").
 * The Units Library (GUI2::eLibraryRenderEngine) never puts its preview entities through that update,
 * so every {delay} on them waits forever: SM pauldron / gear rolls and Terminator parts stay hidden,
 * anything else started from a delay never happens (live check Dec 17 2026: 5 preview marines with
 * 17-26 delays each, all ~148 s overdue).
 *
 * The dll hooks the library engine's per-frame update (game exe+0x36B3C0, called by eGUI_Library /
 * eGUI_MultiplayerLibrary slot 30). After the original has run it walks the engine's preview list
 * (engine +0x1E8..+0x1F0, 0xB0-byte elements, entity at +0xA8) and calls the engine's own processor on
 * each entity's handler under the same condition the entity update uses. Nothing else changes; game
 * entities in a mission never pass through the library engine.
 *
 * Game exe only: the editor and the dedicated server have no Units Library (no eLibraryRenderEngine).
 *
 * Build: build.bat   Offline test (finders on the three exes + the hook on a stand-in): build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define LD_VERSION "0.1"
#define LD_SECT    "LibDelay"

/* layout, all taken from the signatures below */
#define ENG_LIST_BEGIN 0x1E8
#define ENG_LIST_END   0x1F0
#define ELEM_SIZE      0xB0
#define ELEM_ENTITY    0xA8
#define ENT_HANDLER    0x540
#define H_ACTIVE       0x48
#define H_DELAYS       0x88
#define DELAY_SIZE     0xA0

static int cfg_enabled = 1, cfg_log = 1, cfg_maxlines = 100;

/* ---------------------------------------------------------------- log */
static char   g_logpath[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;
static LONG   g_lines;
static void logf_(const char *fmt, ...)
{
    char buf[512];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 3) n = (int)sizeof buf - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
#ifdef LD_TEST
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
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((char *)sh[i].Name, ".text", 8)) { g_text.p = base + sh[i].VirtualAddress; g_text.n = sh[i].Misc.VirtualSize; }
    return g_text.p != NULL;
}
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
static int has_rtti(uint8_t *base, const char *name)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    size_t k = strlen(name);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (strncmp((char *)sh[i].Name, ".data", 8)) continue;
        uint8_t *p = base + sh[i].VirtualAddress; size_t n = sh[i].Misc.VirtualSize;
        for (size_t j = 0; j + k <= n; j++) if (p[j] == name[0] && !memcmp(p + j, name, k)) return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- finders */
typedef uint64_t (*UpdFn)(void *, void *, void *, void *);
typedef void (*ProcFn)(void *handler);
static uint8_t *g_upd;      /* eLibraryRenderEngine update */
static ProcFn   g_proc;     /* eEntityHandler delay processor */

/* the update: mov r11,rsp; push rbp; push rdi; push r13; push r14; lea rbp,[r11-x]; sub rsp,x;
   mov rax,[rcx+1F0]; mov r13,rdx; mov r14,rcx; cmp [rcx+1E8],rax  (list empty -> nothing to do) */
#define PAT_UPD  "4C 8B DC 55 57 41 55 41 56 49 8D AB ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 48 8B 81 F0 01 00 00 4C 8B EA 4C 8B F1 48 39 81 E8 01 00 00"
/* in the entity update: mov rcx,[rdi+540]; test rcx,rcx; je; cmp byte [rcx+48],0; je; call process */
#define PAT_PROC "48 8B 8F 40 05 00 00 48 85 C9 74 ?? 80 79 48 00 74 ?? E8"

static const char *find_all(uint8_t *base)
{
    int nu = 0, np = 0;
    g_upd = NULL; g_proc = NULL;
    if (!get_sections(base)) return "sections not found";
    if (!has_rtti(base, ".?AVeLibraryRenderEngine@GUI2@@")) return "no Units Library in this exe (editor / server): nothing to do";
    uint8_t *u = scan(g_text.p, g_text.n, PAT_UPD, &nu);
    if (nu != 1) return nu ? "library update ambiguous" : "library update not found";
    if (((uintptr_t)u & 7) > 3) return "library update: entry straddles an 8-byte boundary";
    /* the preview loop in the same function: mov rax,[rbx+A8] ... add rbx,B0 */
    uint8_t *e1 = scan(u, 0x600, "48 8B 83 A8 00 00 00", NULL), *e2 = scan(u, 0x600, "48 81 C3 B0 00 00 00", NULL);
    if (!e1 || !e2 || e2 < e1) return "library update: preview list layout (0xB0 elements, entity +0xA8) not recognised";
    uint8_t *p = scan(g_text.p, g_text.n, PAT_PROC, &np);
    if (np != 1) return np ? "delay processor call ambiguous" : "delay processor call not found";
    uint8_t *t = p + 23 + *(int32_t *)(p + 19);
    if (t < g_text.p || t >= g_text.p + g_text.n) return "delay processor target outside .text";
    /* processor: reads handler+0x88 (lea r14,[rbp+88]) and swaps the list out */
    if (!scan(t, 0x300, "4C 8D B5 88 00 00 00", NULL)) return "delay processor: handler+0x88 list not recognised";
    g_upd = u; g_proc = (ProcFn)t;
    return NULL;
}

/* ---------------------------------------------------------------- the tick */
static volatile LONG g_ticks, g_fired;
static size_t pending(uint8_t *h)
{
    uint8_t *b = *(uint8_t **)(h + H_DELAYS), *e = *(uint8_t **)(h + H_DELAYS + 8);
    return b && e >= b ? (size_t)(e - b) / DELAY_SIZE : 0;
}
static void tick(uint8_t *eng)
{
    if (!eng) return;
    for (size_t i = 0; i < 256; i++) {
        uint8_t *b = *(uint8_t **)(eng + ENG_LIST_BEGIN), *e = *(uint8_t **)(eng + ENG_LIST_END);
        if (!b || e < b || (size_t)(e - b) % ELEM_SIZE || (size_t)(e - b) > 256 * ELEM_SIZE) return;
        if (i >= (size_t)(e - b) / ELEM_SIZE) return;
        uint8_t *ent = *(uint8_t **)(b + i * ELEM_SIZE + ELEM_ENTITY);
        if (!ent) continue;
        uint8_t *h = *(uint8_t **)(ent + ENT_HANDLER);
        if (!h || !h[H_ACTIVE]) continue;
        size_t before = pending(h);
        g_proc(h);
        size_t after = pending(h);
        if (after < before) {
            InterlockedAdd(&g_fired, (LONG)(before - after));
            if (cfg_log && InterlockedIncrement(&g_lines) <= cfg_maxlines)
                logf_("fired: preview entity %zu (%p): %zu delays pending -> %zu | %ld fired so far", i, (void *)ent, before, after, (long)g_fired);
        }
    }
}

static UpdFn g_orig;
static uint64_t hook_update(void *eng, void *a2, void *a3, void *a4)
{
    uint64_t r = g_orig(eng, a2, a3, a4);
    InterlockedIncrement(&g_ticks);
    tick((uint8_t *)eng);
    return r;
}

/* ---------------------------------------------------------------- entry hook */
/* page near the exe: [0] gate  jmp [rip+0] -> hook_update
                      [32] orig  the 5 stolen bytes (mov r11,rsp; push rbp; push rdi), jmp [rip+0] -> update+5 */
static uint8_t *alloc_near(uint8_t *at)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, lo = (uintptr_t)at > 0x70000000 ? (uintptr_t)at - 0x70000000 : g;
    for (uintptr_t a = ((uintptr_t)at - g) & ~(g - 1); a > lo; a -= g) {
        MEMORY_BASIC_INFORMATION mb;
        if (!VirtualQuery((void *)a, &mb, sizeof mb)) continue;
        if (mb.State != MEM_FREE) continue;
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}
static void put_absjmp(uint8_t *at, void *to)
{
    at[0] = 0xFF; at[1] = 0x25; *(int32_t *)(at + 2) = 0; *(void **)(at + 6) = to;
}
static const char *hook(uint8_t *fn, void *to, UpdFn *orig)
{
    static const uint8_t stolen[5] = { 0x4C, 0x8B, 0xDC, 0x55, 0x57 };
    if (memcmp(fn, stolen, 5)) return "entry bytes changed (already hooked?)";
    uint8_t *pg = alloc_near(fn);
    if (!pg) return "no free page within 2 GB of the exe";
    put_absjmp(pg, to);
    memcpy(pg + 32, stolen, 5); put_absjmp(pg + 37, fn + 5);
    FlushInstructionCache(GetCurrentProcess(), pg, 64);
    *orig = (UpdFn)(pg + 32);
    volatile LONG64 *q = (volatile LONG64 *)((uintptr_t)fn & ~(uintptr_t)7);
    size_t k = (size_t)(fn - (uint8_t *)q);
    DWORD old;
    if (!VirtualProtect((void *)q, 8, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect refused";
    LONG64 was = *q, now = was;
    uint8_t *nb = (uint8_t *)&now;
    nb[k] = 0xE9; *(int32_t *)(nb + k + 1) = (int32_t)(pg - (fn + 5));
    LONG64 got = InterlockedCompareExchange64(q, now, was);
    VirtualProtect((void *)q, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)q, 8);
    return got == was ? NULL : "entry changed while patching";
}

#ifndef LD_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM LibDelay %s] not installed: %s", LD_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM LibDelay %s] Enabled=0: not installed", LD_VERSION); return; }
    err = hook(g_upd, (void *)hook_update, &g_orig);
    if (err) { logf_("[GEM LibDelay %s] NOT installed: %s", LD_VERSION, err); return; }
    logf_("[GEM LibDelay %s] installed | library update exe+0x%llX | delay processor exe+0x%llX | Log=%d",
          LD_VERSION, OFF(g_upd), OFF(g_proc), cfg_log);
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
        cfg_enabled  = GetPrivateProfileIntA(LD_SECT, "Enabled", 1, ini);
        cfg_log      = GetPrivateProfileIntA(LD_SECT, "Log", 1, ini);
        cfg_maxlines = GetPrivateProfileIntA(LD_SECT, "MaxLogLines", 100, ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* ld_test.exe <exe>: the finders on the mapped exe; then (once) the hook on a stand-in update with the same
   five entry bytes, a fake engine list and a stand-in processor. */
static int t_calls[8];
static void fake_proc(void *h)
{
    uint8_t *hh = h;
    t_calls[hh[0]]++;
    *(uint8_t **)(hh + H_DELAYS + 8) = *(uint8_t **)(hh + H_DELAYS);        /* everything due: list emptied */
}
int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: ld_test <exe> [hook]\n"); return 1; }
    HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
    const char *err = find_all((uint8_t *)m);
    int want_lib = !strstr(argv[1], "_ed.exe") && !strstr(argv[1], "_server.exe");
    if (err) {
        int ok = !want_lib && strstr(err, "no Units Library");
        printf("%s: %s %s\n", argv[1], err, ok ? "(expected) OK" : "FAIL");
        if (!ok) return 1;
    } else {
        printf("%s: update exe+0x%llX, processor exe+0x%llX %s\n", argv[1], OFF(g_upd), OFF((uint8_t *)g_proc), want_lib ? "OK" : "FAIL (unexpected)");
        if (!want_lib) return 1;
    }
    if (argc < 3) return 0;

    /* stand-in update: mov r11,rsp; push rbp; push rdi; pop rdi; pop rbp; mov rax,rcx; add rax,rdx; add rax,r8; add rax,r9; ret */
    static const uint8_t body[] = { 0x4C,0x8B,0xDC,0x55,0x57, 0x5F,0x5D, 0x48,0x89,0xC8, 0x48,0x01,0xD0, 0x4C,0x01,0xC0, 0x4C,0x01,0xC8, 0xC3 };
    uint8_t *fn = alloc_near((uint8_t *)m);
    if (!fn) { printf("  FAIL no page\n"); return 1; }
    fn += 0x800;                                                             /* 16-aligned */
    memcpy(fn, body, sizeof body);
    g_proc = fake_proc;
    err = hook(fn, (void *)hook_update, &g_orig);
    if (err) { printf("  FAIL hook: %s\n", err); return 1; }
    int bad = 0;
    /* engine: 4 elements; 0 null entity, 1 handler inactive, 2 handler active + 3 delays, 3 entity w/o handler */
    static uint8_t eng[0x200], list[4 * ELEM_SIZE], ent[4][0x600], hnd[4][0x100], dl[3 * DELAY_SIZE];
    *(uint8_t **)(eng + ENG_LIST_BEGIN) = list; *(uint8_t **)(eng + ENG_LIST_END) = list + sizeof list;
    for (int i = 1; i < 4; i++) *(uint8_t **)(list + i * ELEM_SIZE + ELEM_ENTITY) = ent[i];
    for (int i = 1; i < 3; i++) { *(uint8_t **)(ent[i] + ENT_HANDLER) = hnd[i]; hnd[i][0] = (uint8_t)i; }
    hnd[1][H_ACTIVE] = 0; hnd[2][H_ACTIVE] = 1;
    for (int i = 1; i < 3; i++) { *(uint8_t **)(hnd[i] + H_DELAYS) = dl; *(uint8_t **)(hnd[i] + H_DELAYS + 8) = dl + sizeof dl; }
    uint64_t r = ((UpdFn)fn)(eng, (void *)1, (void *)2, (void *)3);
    int ok = r == (uint64_t)(uintptr_t)eng + 6;
    printf("  hooked stand-in: original ran, return value forwarded %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
    ok = t_calls[2] == 1 && t_calls[1] == 0 && pending(hnd[2]) == 0 && pending(hnd[1]) == 3 && g_fired == 3;
    printf("  processor run only on the active handler, null entity / no handler skipped %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
    *(uint8_t **)(eng + ENG_LIST_END) = list + sizeof list - 8;              /* broken list: walk refused */
    memset(t_calls, 0, sizeof t_calls); *(uint8_t **)(hnd[2] + H_DELAYS + 8) = dl + sizeof dl;
    ((UpdFn)fn)(eng, 0, 0, 0);
    ok = t_calls[2] == 0;
    printf("  list size not a multiple of 0xB0: no walk %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
    ok = hook(fn, (void *)hook_update, &g_orig) != NULL;
    printf("  second hook on the same entry refused %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
