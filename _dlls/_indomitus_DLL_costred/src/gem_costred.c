/* GEM CostRed 0.2 - MP buy menu: the cost is red whenever you can't afford the unit
 * (Call to Arms: Gates of Hell, GEM 2, 1.067; game exe only, the editor / server have no buy menu)
 *
 * Engine, per buy button update (two functions, game 1.067 exe+0x22FB20 and exe+0xCD03B0):
 *     text_mp = format("actionbar/count_fx", cost_mp) ; text_cp = format("actionbar/count_fx", cost_cp)
 *     if (mouse is on this button) {                              <- GATE  cmp ... ; je/jne far
 *         if (cost_mp > have_mp) text_mp = format("actionbar/count_fx_red", cost_mp - have_mp)
 *         if (cost_cp > have_cp) text_cp = format("actionbar/count_fx_red", cost_cp - have_cp)
 *     }
 *   each red block:  comiss xmmC,xmmH ; jbe far ; subss xmmC,xmmH ; ... lea rcx,"actionbar/count_fx_red"
 * So the red text only shows under the mouse, and it is the amount you are short, not the cost.
 *
 * Patch (all found by signature from the "actionbar/count_fx_red" string, nothing hard-coded):
 *   GATE jump (6 bytes)            -> nops: the red blocks run for every button, every update
 *   subss xmmC,xmmH (5 bytes)      -> call stub (5 bytes), stub = <the gate's own cmp> ; j<gate cc> +5 ; subss ; ret
 * Result: not under the mouse = the cost in red; under the mouse = the shortfall in red, as before
 * (ini HoverShortfall=0: the cost stays the cost under the mouse too, subss -> nops, no stub).
 * The gate's cmp only reads rbp-relative locals / a callee-saved register, so it works from the stub.
 * UI only, nothing synced: each player decides for themself.
 *
 * 0.2 (Dec 17 2026, dll QC, cleared by Alex): the red number has its decimals. The white text goes through the engine's float
 * formatter ("%g", game 1.069 exe+0xB7120), the red one was rounded to an int first (exe+0xA5680): 2.5 CP showed as 3.
 *   call round (function 1 only)   -> nop
 *   cvttss2si eax,xmmN             -> movd eax,xmmN (the float's bits go into the same slot)
 *   call <int formatter>           -> call <float formatter>, taken from the white text in front of the gate
 * Under the mouse the amount you are short is rounded in the stub: MP (first block) whole, CP (second) to one decimal.
 * Not recognised in an exe: the rest of the dll works as in 0.1 and the log says so.
 *
 * Build: build.bat   Offline finder test: build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

#define CR_VERSION "0.2"
#define CR_SECT    "CostRed"

static int cfg_enabled = 1, cfg_hover_shortfall = 1;

/* ---------------------------------------------------------------- log */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static void logf_(const char *fmt, ...)
{
#ifndef CR_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
    FILE *out = g_log;
#else
    FILE *out = stdout;
#endif
    va_list ap; va_start(ap, fmt);
    vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
    va_end(ap);
}

/* ---------------------------------------------------------------- PE helpers */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata;
static uint8_t *g_base;
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
    }
    return g_text.p && g_rdata.p;
}

/* ---------------------------------------------------------------- finder */
#define MAX_FN    4                 /* buy button update functions (1.067: 2) */
#define MAX_BLOCK 2                 /* red blocks per function (MP, CP) */
typedef struct {
    uint8_t *gate;                  /* the far je / jne */
    uint8_t *cmp; int cmp_len;      /* the compare in front of it */
    uint8_t *sub[MAX_BLOCK]; int nsub;
    uint8_t *round[MAX_BLOCK];      /* call round, or NULL */
    uint8_t *cvt[MAX_BLOCK];        /* cvttss2si eax,xmmN */
    uint8_t *fmt[MAX_BLOCK];        /* the call of the int formatter */
} Site;
static Site g_site[MAX_FN];
static int  g_nsite;
static uint8_t *g_ffmt, *g_ifmt;    /* the engine's float / int text formatter */
static const char *g_dec_err;       /* why the decimals are not possible, NULL = they are */

/* comiss xmmC,xmmH ; jbe rel32 ; subss xmmC,xmmH  (both with a REX prefix: 41 0F 2F rm / F3 41 0F 5C rm) */
static int is_red_block(const uint8_t *sub)
{
    const uint8_t *c = sub - 10;
    return sub[0] == 0xF3 && (sub[1] & 0xF0) == 0x40 && sub[2] == 0x0F && sub[3] == 0x5C && sub[4] >= 0xC0 &&
           c[0] == sub[1] && c[1] == 0x0F && c[2] == 0x2F && c[3] == sub[4] &&
           c[4] == 0x0F && c[5] == 0x86;
}

static const char *find_all(uint8_t *base)
{
    static const char key[] = "actionbar/count_fx_red";
    g_nsite = 0;
    if (!get_sections(base)) return "sections not found";
    uint8_t *str = NULL;
    for (uint8_t *p = g_rdata.p; p + sizeof key <= g_rdata.p + g_rdata.n; p++)
        if (*p == 'a' && !memcmp(p, key, sizeof key)) { str = p; break; }
    if (!str) return "no buy menu in this exe (string not found)";

    /* every lea rcx,[rip+key], in address order; the subss sits at most 0x20 bytes in front of it */
    uint8_t *prev = NULL;
    for (uint8_t *p = g_text.p + 0x40; p + 7 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x0D || p + 7 + *(int32_t *)(p + 3) != str) continue;
        uint8_t *sub = NULL;
        for (uint8_t *q = p - 5; q >= p - 0x20; q--)
            if (is_red_block(q)) { sub = q; break; }
        if (!sub) return "red block not recognised";
        if (prev && sub - prev < 0x200) {                      /* second block of the same function */
            Site *s = &g_site[g_nsite - 1];
            if (s->nsub >= MAX_BLOCK) return "too many red blocks in one function";
            s->sub[s->nsub++] = sub;
        } else {                                               /* first block: the gate is right in front of its comiss */
            if (g_nsite >= MAX_FN) return "too many buy button functions";
            Site *s = &g_site[g_nsite];
            uint8_t *gate = sub - 10 - 6;
            if (gate[0] != 0x0F || (gate[1] != 0x84 && gate[1] != 0x85)) return "hover gate jump not recognised";
            if (gate[-7] == 0x80 && gate[-6] == 0xBD && gate[-1] == 0x00)         { s->cmp = gate - 7; s->cmp_len = 7; }  /* cmp byte [rbp+d32],0 */
            else if (gate[-4] == 0x48 && gate[-3] == 0x39 && gate[-2] == 0x5D)    { s->cmp = gate - 4; s->cmp_len = 4; }  /* cmp [rbp+d8],rbx */
            else return "hover gate compare not recognised";
            /* the gate must jump past this function's red blocks */
            if (gate + 6 + *(int32_t *)(gate + 2) <= sub) return "hover gate target unexpected";
            s->gate = gate; s->sub[0] = sub; s->nsub = 1;
            g_nsite++;
        }
        prev = sub;
    }
    if (!g_nsite) return "no red blocks found";
    return NULL;
}

/* lea rdx,[slot] ; mov rcx,rax ; call X  -> the call, or NULL. *disp = the slot (rsp + d8, rbp + d8, rbp + d32) */
static uint8_t *fmt_call(uint8_t *p, int32_t *disp, int *rsp)
{
    int n;
    if (p[0] != 0x48 || p[1] != 0x8D) return NULL;
    if (p[2] == 0x54 && p[3] == 0x24) { *disp = (int8_t)p[4]; *rsp = 1; n = 5; }
    else if (p[2] == 0x55)            { *disp = (int8_t)p[3]; *rsp = 0; n = 4; }
    else if (p[2] == 0x95)            { *disp = *(int32_t *)(p + 3); *rsp = 0; n = 7; }
    else return NULL;
    return p[n] == 0x48 && p[n + 1] == 0x8B && p[n + 2] == 0xC8 && p[n + 3] == 0xE8 ? p + n + 3 : NULL;
}
static uint8_t *target(uint8_t *call) { return call + 5 + *(int32_t *)(call + 1); }

/* the places for the decimals; NULL = all found in every function */
static const char *find_decimals(void)
{
    g_ffmt = g_ifmt = NULL;
    for (int i = 0; i < g_nsite; i++) {
        Site *s = &g_site[i];
        int white = 0, rsp; int32_t d;
        if (s->nsub != 2) return "not two red blocks";
        for (uint8_t *p = s->gate - 0x120; p < s->gate; p++) {             /* the white MP and CP text */
            uint8_t *c = fmt_call(p, &d, &rsp);
            if (!c) continue;
            if (!g_ffmt) g_ffmt = target(c);
            if (target(c) != g_ffmt) return "white texts use different formatters";
            white++;
        }
        if (white != 2) return "white texts not recognised";
        for (int k = 0; k < 2; k++) {
            uint8_t *q = s->sub[k] + 5, *cvt = NULL, *end = s->sub[k] + 0x30;
            s->round[k] = NULL;
            for (; q < end; q++) {
                if (q[0] == 0x0F && q[1] == 0x28 && q[2] >= 0xC0 && q[2] < 0xC8 && q[3] == 0xE8) s->round[k] = q + 3;  /* movaps xmm0,xmmC ; call */
                if (q[0] == 0xF3 && q[1] == 0x0F && q[2] == 0x2C && q[3] >= 0xC0 && q[3] < 0xC8) { cvt = q; break; }   /* cvttss2si eax,xmm0-7 */
            }
            if (!cvt) return "float to int not recognised";
            if (s->round[k] ? cvt != s->round[k] + 5 || cvt[3] != 0xC0 : (cvt[3] & 7) != ((s->sub[k][4] >> 3) & 7) || (s->sub[k][1] & 4))
                return "float to int takes another register";
            /* mov [slot],eax right behind it (a lea may sit between), then the call that reads this slot */
            int32_t sd = 0; int srsp = -1;
            for (q = cvt + 4; q < cvt + 16; q++) {
                if (q[0] == 0x89 && q[1] == 0x44 && q[2] == 0x24) { sd = (int8_t)q[3]; srsp = 1; break; }
                if (q[0] == 0x89 && q[1] == 0x45) { sd = (int8_t)q[2]; srsp = 0; break; }
                if (q[0] == 0x89 && q[1] == 0x85) { sd = *(int32_t *)(q + 2); srsp = 0; break; }
            }
            if (srsp < 0) return "number slot not recognised";
            s->cvt[k] = cvt; s->fmt[k] = NULL;
            for (end = q + 0x60; q < end; q++) {
                uint8_t *c = fmt_call(q, &d, &rsp);
                if (c && d == sd && rsp == srsp) { s->fmt[k] = c; break; }
            }
            if (!s->fmt[k]) return "red formatter call not recognised";
            if (!g_ifmt) g_ifmt = target(s->fmt[k]);
            if (target(s->fmt[k]) != g_ifmt) return "red texts use different formatters";
        }
    }
    if (g_ffmt == g_ifmt) return "red and white use one formatter already";
    if (g_ffmt < g_text.p || g_ffmt + 0x140 > g_text.p + g_text.n) return "formatter not in .text";
    int f = 0;                                                             /* it loads a float: movss xmm0,[r13] */
    for (uint8_t *p = g_ffmt; p < g_ffmt + 0x140; p++) if (!memcmp(p, "\xF3\x41\x0F\x10\x45\x00", 6)) f = 1;
    return f ? NULL : "float formatter body not recognised";
}

/* stub: <cmp> ; j<cc> ret ; subss ; [round] ; ret   (cc = the gate's: taken = not under the mouse = keep the cost)
   round = the shortage in 1/scale steps; eax is free there (the engine writes it next). ten = address of a float 10. */
static size_t make_stub(uint8_t *out, const Site *s, const uint8_t *sub, int scale, const uint8_t *ten)
{
    size_t n = 0, j;
    int c = ((sub[4] >> 3) & 7) | (sub[1] & 4 ? 8 : 0);
    memcpy(out, s->cmp, s->cmp_len); n += s->cmp_len;
    out[n++] = (uint8_t)(s->gate[1] - 0x10); j = n++;          /* 0F 84 -> 74, 0F 85 -> 75 */
    memcpy(out + n, sub, 5); n += 5;
    if (scale) {
#define OP(rex, op, rm) (out[n++] = 0xF3, (void)(c >= 8 ? out[n++] = (rex) : 0), out[n++] = 0x0F, out[n++] = (op), out[n++] = (uint8_t)(rm))
#define TEN()           (*(int32_t *)(out + n) = (int32_t)(ten - (out + n + 4)), n += 4)
        if (scale == 10) { OP(0x44, 0x59, 0x05 | (c & 7) << 3); TEN(); }   /* mulss xmmC,[ten] */
        OP(0x41, 0x2D, 0xC0 | (c & 7));                                    /* cvtss2si eax,xmmC (nearest) */
        OP(0x44, 0x2A, 0xC0 | (c & 7) << 3);                               /* cvtsi2ss xmmC,eax */
        if (scale == 10) { OP(0x44, 0x5E, 0x05 | (c & 7) << 3); TEN(); }   /* divss xmmC,[ten] */
    }
    out[j] = (uint8_t)(n - j - 1);
    out[n++] = 0xC3;
    return n;
}

/* executable page within rel32 reach of the exe's code */
static uint8_t *alloc_near(uint8_t *lo, uint8_t *hi)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, reach = 0x70000000;
    uintptr_t from = (uintptr_t)hi > reach ? ((uintptr_t)hi - reach + g) & ~(g - 1) : g;
    uintptr_t to = (uintptr_t)lo + reach;
    for (uintptr_t a = (uintptr_t)lo & ~(g - 1); a >= from && a >= g; a -= g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    for (uintptr_t a = ((uintptr_t)hi + g) & ~(g - 1); a < to; a += g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

static int poke(uint8_t *at, const uint8_t *bytes, size_t n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return 1;
}

static const uint8_t nop6[6] = { 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00 }, nop5[5] = { 0x0F, 0x1F, 0x44, 0x00, 0x00 };

/* the red text of every block: the float's bits into the slot, the float formatter reads them */
static int patch_decimals(void)
{
    for (int i = 0; i < g_nsite; i++)
        for (int k = 0; k < g_site[i].nsub; k++) {
            uint8_t *cvt = g_site[i].cvt[k], *fmt = g_site[i].fmt[k];
            uint8_t movd[4] = { 0x66, 0x0F, 0x7E, (uint8_t)(0xC0 | (cvt[3] & 7) << 3) };
            int32_t rel = (int32_t)(g_ffmt - (fmt + 5));
            if (g_site[i].round[k] && !poke(g_site[i].round[k], nop5, 5)) return 0;
            if (!poke(cvt, movd, 4) || !poke(fmt + 1, (uint8_t *)&rel, 4)) return 0;
        }
    return 1;
}

#ifndef CR_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM CostRed %s] NOT installed: %s", CR_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM CostRed %s] Enabled=0: not installed", CR_VERSION); return; }
    g_dec_err = find_decimals();

    uint8_t *page = NULL, *w = NULL;
    if (cfg_hover_shortfall) {
        page = w = alloc_near(g_text.p, g_text.p + g_text.n);
        if (!page) { logf_("[GEM CostRed %s] NOT installed: no memory near the exe", CR_VERSION); return; }
        *(float *)page = 10.0f; w += 16;
    }
    /* stubs first, then the subss sites, the gates last: until a gate goes the red blocks only run under the mouse */
    for (int i = 0; i < g_nsite; i++)
        for (int k = 0; k < g_site[i].nsub; k++) {
            uint8_t *sub = g_site[i].sub[k];
            if (!cfg_hover_shortfall) { if (!poke(sub, nop5, 5)) goto fail; continue; }
            uint8_t call[5] = { 0xE8 };
            size_t n = make_stub(w, &g_site[i], sub, g_dec_err ? 0 : k ? 10 : 1, page);
            *(int32_t *)(call + 1) = (int32_t)(w - (sub + 5));
            w += (n + 15) & ~(size_t)15;
            if (!poke(sub, call, 5)) goto fail;
        }
    if (page) { DWORD old; VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old); FlushInstructionCache(GetCurrentProcess(), page, 0x1000); }
    if (!g_dec_err && !patch_decimals()) goto fail;
    for (int i = 0; i < g_nsite; i++)
        if (!poke(g_site[i].gate, nop6, 6)) goto fail;
    for (int i = 0; i < g_nsite; i++)
        logf_("  function %d: gate exe+0x%llX, red blocks %d (exe+0x%llX%s)", i + 1, OFF(g_site[i].gate), g_site[i].nsub,
              OFF(g_site[i].sub[0]), g_site[i].nsub > 1 ? ", ..." : "");
    if (g_dec_err) logf_("  decimals OFF: %s (a red 2.5 shows as 3)", g_dec_err);
    else logf_("  decimals ON: red text through exe+0x%llX (was exe+0x%llX)", OFF(g_ffmt), OFF(g_ifmt));
    logf_("[GEM CostRed %s] installed | %d function(s) | HoverShortfall=%d", CR_VERSION, g_nsite, cfg_hover_shortfall);
    return;
fail:
    logf_("[GEM CostRed %s] VirtualProtect failed (%lu): partly installed", CR_VERSION, GetLastError());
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
        if (strstr(nm, "_ed") || strstr(nm, "_server")) return TRUE;         /* no buy menu there: stay silent */
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s.log", path);
        cfg_enabled         = GetPrivateProfileIntA(CR_SECT, "Enabled", 1, ini);
        cfg_hover_shortfall = GetPrivateProfileIntA(CR_SECT, "HoverShortfall", 1, ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* build.bat test -> cr_test.exe <exe> [expected functions]: the finder on that mapped exe + the stub bytes */
/* cr_run(stub, rbp, rbx, xmm): calls the stub with xmm6-xmm9 = xmm[0..3], gives them back there */
void cr_run(void *stub, void *rbp, uint64_t rbx, float *xmm);
__asm__(
    ".text\n.globl cr_run\ncr_run:\n"
    "    push %rbp\n    push %rbx\n    push %rsi\n    sub $0x40, %rsp\n"
    "    movups %xmm6, (%rsp)\n    movups %xmm7, 0x10(%rsp)\n    movups %xmm8, 0x20(%rsp)\n    movups %xmm9, 0x30(%rsp)\n"
    "    mov %r9, %rsi\n    mov %rdx, %rbp\n    mov %r8, %rbx\n"
    "    movss (%rsi), %xmm6\n    movss 4(%rsi), %xmm7\n    movss 8(%rsi), %xmm8\n    movss 12(%rsi), %xmm9\n"
    "    call *%rcx\n"
    "    movss %xmm6, (%rsi)\n    movss %xmm7, 4(%rsi)\n"
    "    movups (%rsp), %xmm6\n    movups 0x10(%rsp), %xmm7\n    movups 0x20(%rsp), %xmm8\n    movups 0x30(%rsp), %xmm9\n"
    "    add $0x40, %rsp\n    pop %rsi\n    pop %rbx\n    pop %rbp\n    ret\n");

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: cr_test <exe> [expected functions]\n"); return 1; }
    int want = argc > 2 ? atoi(argv[2]) : -1;
    HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
    const char *err = find_all((uint8_t *)m);
    printf("%s:\n", argv[1]);
    if (err) {
        printf("  %s\n  %s\n", err, want == 0 ? "OK (none expected)" : "FAIL");
        return want != 0;
    }
    int bad = want >= 0 && g_nsite != want;
    uint8_t *run = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!run) return 1;
    *(float *)run = 10.0f;
    g_dec_err = find_decimals();
    printf("  decimals: %s\n", g_dec_err ? g_dec_err : "found");
    if (g_dec_err) bad = 1;
    else printf("  float formatter exe+0x%llX, int formatter exe+0x%llX\n", OFF(g_ffmt), OFF(g_ifmt));
    for (int i = 0; i < g_nsite; i++) {
        Site *s = &g_site[i];
        printf("  function %d: cmp exe+0x%llX (%d bytes), gate exe+0x%llX j%s -> exe+0x%llX\n", i + 1, OFF(s->cmp), s->cmp_len,
               OFF(s->gate), s->gate[1] == 0x84 ? "e" : "ne", OFF(s->gate + 6 + *(int32_t *)(s->gate + 2)));
        if (s->nsub != 2) bad = 1;
        for (int k = 0; k < s->nsub; k++) {
            uint8_t *stub = run + 16; size_t n = make_stub(stub, s, s->sub[k], k ? 10 : 1, run);
            printf("    red block exe+0x%llX, stub:", OFF(s->sub[k]));
            for (size_t j = 0; j < n; j++) printf(" %02X", stub[j]);
            printf("\n");
            /* run it: not under the mouse = the cost; under it = the shortage, MP whole, CP to 0.1 */
            static const struct { float cost, have, mp, cp; } T[] = { { 2.5f, 1, 2, 1.5f }, { 2.5f, 0, 2, 2.5f }, { 0.75f, 0.5f, 0, 0.2f },
                { 350, 123.4567f, 227, 226.5f }, { 12, 11.7f, 0, 0.3f }, { 900, 20, 880, 880 } };
            for (size_t t = 0; t < sizeof T / sizeof *T; t++)
                for (int hover = 0; hover < 2; hover++) {
                    static uint8_t frame[0x1000]; uint8_t *rbp = frame + 0x400;
                    memset(frame, 0, sizeof frame);
                    /* je gate (cmp byte,0): byte 1 = under the mouse; jne gate (cmp [rbp+d],rbx): equal = under the mouse */
                    if (s->gate[1] == 0x84) rbp[*(int32_t *)(s->cmp + 2)] = (uint8_t)hover;
                    else *(uint64_t *)(rbp + (int8_t)s->cmp[3]) = hover ? 7 : 8;
                    float x[4] = { T[t].cost, T[t].cost, T[t].have, T[t].have }, w = hover ? (k ? T[t].cp : T[t].mp) : T[t].cost;
                    cr_run(stub, rbp, 7, x);
                    char a[32], b[32]; snprintf(a, sizeof a, "%g", x[k]); snprintf(b, sizeof b, "%g", w);
                    if (strcmp(a, b)) { printf("    FAIL cost %g have %g hover %d: \"%s\", wanted \"%s\"\n", T[t].cost, T[t].have, hover, a, b); bad = 1; }
                }
            printf("    stub run: %s\n", bad ? "see above" : "OK");
            /* the block's jbe must land at or before the gate's target, and after the subss */
            uint8_t *jbe = s->sub[k] - 6, *t = jbe + 6 + *(int32_t *)(jbe + 2);
            if (t <= s->sub[k] || t > s->gate + 6 + *(int32_t *)(s->gate + 2)) { printf("    FAIL jbe target exe+0x%llX\n", OFF(t)); bad = 1; }
        }
    }
    if (!g_dec_err) {                                           /* the real edits on this private mapping, for the disassembler */
        if (!patch_decimals()) { printf("  FAIL patch\n"); bad = 1; }
        for (int i = 0; i < g_nsite; i++)
            for (int k = 0; k < 2; k++) {
                printf("  patched %d/%d exe+0x%llX:", i + 1, k + 1, OFF(g_site[i].sub[k]));
                for (uint8_t *p = g_site[i].sub[k]; p < g_site[i].fmt[k] + 5; p++) printf("%02X", *p);
                printf("\n");
            }
    }
    printf(bad ? "  FAIL\n" : "  OK\n");
    return bad;
}
#endif
