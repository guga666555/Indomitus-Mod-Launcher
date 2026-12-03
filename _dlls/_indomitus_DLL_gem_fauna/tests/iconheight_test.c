/* GEM Fauna - offline test of the over-head icon height (src/fx/iconheight.c), Windows x64 only
 * Builds the real core.c / engine.c / patch.c / fauna.c / iconheight.c.
 *   iconheight_test.exe               the rule (fx_icon_height) and the stub (ih_build_stub) on fake buttons / actors /
 *                                     defs, through a harness page that plays the engine code around the site: button
 *                                     in rsi / rdi / rbx / r14, stack aligned and off by 8; the result, every volatile
 *                                     register, CF / ZF and xmm1-5 are checked
 *   iconheight_test.exe <exe>         maps the exe (no relocation needed: every reference is rip-relative), runs
 *                                     find_icon_height, compares with the values read by hand on 1.069, patches with
 *                                     install_icon_height, checks the bytes, then runs the finder again: it must
 *                                     answer "already patched" (what a second dll would see)
 *   iconheight_test.exe <exe> none    the exe must have nothing to hook (the dedicated server)
 * build + run: tests/run_offline_check_win.py (step 4), or
 *   zig cc -target x86_64-windows-gnu -O2 -I src -Wl,--image-base=0x10000000 -o out/iconheight_test.exe tests/iconheight_test.c
 */
#include <windows.h>
#include <tlhelp32.h>
#include <wchar.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>

#define FX_VERSION "test"
#define FX_NAME    "GEM Fauna"
#define FX_INI     L"\\gem_fauna.ini"
#define FX_LOG     L"\\gem_fauna.log"
#define FX_SECT    L"fauna"
#include "fx/core.c"
#include "fx/engine.c"
#include "fx/patch.c"
#include "fx/fauna.c"
#include "fx/iconheight.c"
static void fauna_limit_changed(uint8_t *ch) { (void)ch; }           /* sprint.c is not part of this test */

static __attribute__((aligned(16))) uint8_t t_btn[0x400], t_ent[0x1000], t_def[0x1000], t_props[2][4][TAG_SIZE], t_io[0x100];
static void set_tag(uint8_t *t, const char *name)
{
    MsString *s = (MsString *)(t + TAG_NAME);
    memset(t, 0, TAG_SIZE);
    s->size = strlen(name);
    if (s->size < 16) { memcpy(s->u.buf, name, s->size + 1); s->cap = 15; }
    else { s->u.ptr = (char *)name; s->cap = 63; }
}
static void set_props(int which, const char *const p[4])
{
    for (int k = 0; k < 4; k++) set_tag(t_props[which][k], p[k]);
    *(uint8_t **)(t_def + g_propBegOff) = t_props[which][0]; *(uint8_t **)(t_def + g_propEndOff) = t_props[which][0] + TAG_SIZE * 4;
}

typedef float (*Harness)(uint8_t *btn, float *z, uint8_t *io);
static uint8_t *emit(uint8_t *p, const void *b, size_t n) { memcpy(p, b, n); return p + n; }

/* plays the engine code around the site: button in btn_reg, xmm0 = *z, CF = ZF = 1, known values in every volatile
   register and xmm1-5, then the patched site (call stub ; nop3); afterwards stores registers / flags into io, returns xmm0 */
static void build_harness(uint8_t *h, uint8_t *stub, int btn_reg, int stack)
{
    static const uint64_t sent[6] = { 0x1111111111111111ULL, 0x2222222222222222ULL, 0x3333333333333333ULL,
                                      0x9999999999999999ULL, 0xAAAAAAAAAAAAAAAAULL, 0xBBBBBBBBBBBBBBBBULL };
    static const uint8_t movabs[6][2] = { { 0x48, 0xB8 }, { 0x48, 0xB9 }, { 0x48, 0xBA }, { 0x49, 0xB9 }, { 0x49, 0xBA }, { 0x49, 0xBB } };
    uint8_t *p = h;
    p = emit(p, "\x53\x56\x57\x41\x56\x48\x83\xEC", 8); *p++ = (uint8_t)stack;       /* push rbx rsi rdi r14 ; sub rsp,stack */
    *p++ = (uint8_t)(0x48 | (btn_reg >= 8 ? 1 : 0)); *p++ = 0x89; *p++ = (uint8_t)(0xC8 | (btn_reg & 7)); /* mov btn,rcx */
    p = emit(p, "\xF3\x0F\x10\x02", 4);                                                /* movss xmm0,[rdx] */
    for (int i = 1; i < 6; i++) { p = emit(p, "\xF3\x41\x0F\x6F", 4); *p++ = (uint8_t)(0x40 | i << 3); *p++ = (uint8_t)(0x20 + 16 * i); } /* movdqu xmm_i,[r8+20h+16i] */
    p = emit(p, "\x31\xC0\xF9", 3);                                                    /* xor eax,eax ; stc */
    for (int i = 0; i < 6; i++) { p = emit(p, movabs[i], 2); memcpy(p, &sent[i], 8); p += 8; }
    int64_t d = (int64_t)(stub - (p + 5)); int32_t d32 = (int32_t)d;
    *p++ = 0xE8; memcpy(p, &d32, 4); p += 4; p = emit(p, "\x0F\x1F\x00", 3);          /* the patched site */
    p = emit(p, "\x49\x89\x00\x49\x89\x48\x08\x49\x89\x50\x10\x4D\x89\x48\x18\x4D\x89\x50\x20\x4D\x89\x58\x28", 23); /* regs -> io */
    p = emit(p, "\x0F\x92\xC0\x41\x88\x80\x80\x00\x00\x00\x0F\x94\xC1\x41\x88\x88\x81\x00\x00\x00", 20);           /* setc / sete -> io+80h/81h */
    for (int i = 1; i < 6; i++) { p = emit(p, "\xF3\x41\x0F\x7F", 4); *p++ = (uint8_t)(0x40 | i << 3); *p++ = (uint8_t)(0x20 + 16 * i); } /* movdqu [r8+20h+16i],xmm_i */
    p = emit(p, "\x48\x83\xC4", 3); *p++ = (uint8_t)stack;
    p = emit(p, "\x41\x5E\x5F\x5E\x5B\xC3", 6);
}

static int test_exe(const char *path, int expect_none)
{
    int bad = 0;
    HMODULE m = LoadLibraryExA(path, NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\n", path, GetLastError()); return 1; }
    g_base = (uint8_t *)m;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { g_base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
        else if (!strncmp((char *)sh[i].Name, ".pdata", 8)) g_pdata = s;
    }
    printf("%s (timestamp %08X):\n", path, (unsigned)nt->FileHeader.TimeDateStamp);
    const char *why = find_icon_height();
    if (expect_none) {
        int ok = why && !g_ihSites && !g_ihTaken;
        printf("  finder: %s -> %s\n", why ? why : "FOUND", ok ? "OK (nothing to hook, the feature stays off)" : "FAIL: expected no site");
        printf(ok ? "ALL OK\n" : "SOME FAILED\n");
        return !ok;
    }
    if (why) { printf("  FAIL %s\n", why); return 1; }
    printf("  sites %d, bytes %02X %02X %02X %02X %02X %02X %02X %02X, button reg %d, actor +0x%X\n", g_ihSites, g_ihOrig[0], g_ihOrig[1],
           g_ihOrig[2], g_ihOrig[3], g_ihOrig[4], g_ihOrig[5], g_ihOrig[6], g_ihOrig[7], g_ihBtnReg, g_ihActorOff);
    if (g_ihSites != 1 || g_ihBtnReg != 6 || g_ihActorOff != 0x1C8) { printf("  FAIL values differ from the ones read by hand on 1.069 (rsi, +0x1C8)\n"); bad = 1; }
    uint8_t *site = g_ihSite;
    int inst = install_icon_height();
    uint8_t *stub = site + 5 + *(int32_t *)(site + 1);
    int ok = inst && site[0] == 0xE8 && !memcmp(site + 5, "\x0F\x1F\x00", 3) && !memcmp(site - 5, "\xF3\x0F\x10\x40\x08", 5) &&
             !memcmp(site + 8, "\xF3\x0F\x11\x44\x24", 5) && stub[0] == 0x9C && stub[13 + 1] == 0x89;
    printf("  patch on the mapped image: %s (call exe+0x%llX -> stub %p)\n", ok ? "OK" : "FAIL", EXE_OFF(site), (void *)stub);
    if (!ok) bad = 1;
    why = find_icon_height();                                   /* what a second dll (or a second install) sees */
    ok = why && g_ihTaken == site && !g_ihSite;
    printf("  finder on the patched image: %s -> %s\n", why ? why : "FOUND AGAIN", ok ? "OK (refuses, names the call)" : "FAIL");
    if (!ok) bad = 1;
    ok = !install_icon_height();
    printf("  install without a site refused: %s\n", ok ? "OK" : "FAIL");
    if (!ok) bad = 1;
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}

int main(int argc, char **argv)
{
    int bad = 0;
    g_console = 1; g_logfile = 0;                               /* logf_ -> stdout */
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1) return test_exe(argv[1], argc > 2 && !strcmp(argv[2], "none"));

    g_entDefOff = 0x548; g_propBegOff = 0x330; g_propEndOff = 0x338; g_ihActorOff = 0x1C8;
    *(uint8_t **)(t_ent + g_entDefOff) = t_def;
    uint8_t *page = VirtualAlloc(NULL, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    static const int regs[] = { 6, 7, 3, 14 };                 /* rsi (both exes), rdi, rbx, r14 */
    static const char *const rn[16] = { "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" };
    int checks = 0;
    for (size_t ri = 0; ri < sizeof regs / sizeof *regs; ri++) for (int stack = 0x28; stack >= 0x20; stack -= 8) {
        int reg = regs[ri];
        memset(page, 0xCC, 0x2000);
        ih_build_stub(page, reg, (void *)fx_icon_height);
        build_harness(page + 0x1000, page, reg, stack);
        Harness run = (Harness)(page + 0x1000);
        struct { const char *what; uint8_t kind; int actor; const char *p[4]; float def; float z; float want; } st[] = {
            { "no prop: engine value",        0x0B, 1, { "tank", "crewless", "icon_sm_knight", "superheavy" },        80.0f, 12.34f,  80.0f },
            { "iconheight_260",               0x0B, 1, { "tank", "iconheight_260", "x", "y" },                        80.0f, 12.34f, 260.0f },
            { "icon_sm_knight + iconheight_250", 0x0B, 1, { "tank", "icon_sm_knight", "iconheight_250", "x" },        80.0f, 12.34f, 250.0f },
            { "iconheight_250 + icon_sm_knight", 0x0B, 1, { "iconheight_250", "icon_sm_knight", "tank", "x" },        80.0f, 12.34f, 250.0f },
            { "iconheight_0",                 0x0B, 1, { "iconheight_0", "tank", "x", "y" },                          80.0f, -3.5f,    0.0f },
            { "iconheight_10000",             0x0B, 1, { "iconheight_10000", "tank", "x", "y" },                      80.0f,  1.0f, 10000.0f },
            { "first of two wins",            0x0B, 1, { "iconheight_120", "iconheight_300", "x", "y" },              80.0f,  0.0f,  120.0f },
            { "not a number: ignored",        0x0B, 1, { "iconheight_tall", "tank", "x", "y" },                       80.0f,  7.0f,   80.0f },
            { "not a number, then a number",  0x0B, 1, { "iconheight_tall", "iconheight_90", "x", "y" },              80.0f,  7.0f,   90.0f },
            { "over the limit: ignored",      0x0B, 1, { "iconheight_10001", "tank", "x", "y" },                      80.0f,  7.0f,   80.0f },
            { "icon_height_260: not read",    0x0B, 1, { "icon_height_260", "tank", "x", "y" },                       80.0f,  7.0f,   80.0f },
            { "upper case prop",              0x0B, 1, { "IconHeight_95", "tank", "x", "y" },                         80.0f,  7.0f,   95.0f },
            { "not alive / in scene (flag 2 off)", 0x09, 1, { "iconheight_260", "tank", "x", "y" },                   80.0f,  7.0f,  260.0f },
            { "human: untouched",             0x07, 1, { "iconheight_260", "tank", "x", "y" },                        80.0f,  7.0f,   80.0f },
            { "button without actor",         0x0B, 0, { "iconheight_260", "tank", "x", "y" },                        80.0f,  7.0f,   80.0f },
            { "default 100, no prop",         0x0B, 1, { "tank", "x", "y", "z" },                                    100.0f,  7.0f,  100.0f },
            { "default 100, human",           0x07, 1, { "tank", "x", "y", "z" },                                    100.0f,  7.0f,  100.0f },
            { "default 100, prop",            0x0B, 1, { "tank", "x", "iconheight_260", "z" },                       100.0f,  7.0f,  260.0f },
        };
        for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
            set_props((int)(i & 1), st[i].p);
            t_ent[ENT_FLAGS] = st[i].kind;
            *(uint8_t **)(t_btn + g_ihActorOff) = st[i].actor ? t_ent : NULL;
            g_ihDefault = st[i].def;
            float z = st[i].z, want = z + st[i].want;
            for (int k = 0; k < 0x50; k++) t_io[0x30 + k] = (uint8_t)(0x40 + k);
            uint8_t xin[0x50]; memcpy(xin, t_io + 0x30, 0x50);
            memset(t_io, 0, 0x30); t_io[0x80] = t_io[0x81] = 0;
            float got = run(t_btn, &z, t_io), again = run(t_btn, &z, t_io);
            uint64_t *r = (uint64_t *)t_io;
            int regs_ok = r[0] == 0x1111111111111111ULL && r[1] == 0x2222222222222222ULL && r[2] == 0x3333333333333333ULL &&
                          r[3] == 0x9999999999999999ULL && r[4] == 0xAAAAAAAAAAAAAAAAULL && r[5] == 0xBBBBBBBBBBBBBBBBULL;
            int flags_ok = t_io[0x80] == 1 && t_io[0x81] == 1, xmm_ok = !memcmp(xin, t_io + 0x30, 0x50);
            int ok = !memcmp(&got, &want, 4) && !memcmp(&again, &want, 4) && regs_ok && flags_ok && xmm_ok;
            printf("  %-4s [%s, rsp %s] %-34s z %g -> %g (want %g) regs %s flags %s xmm1-5 %s\n", ok ? "OK" : "FAIL", rn[reg],
                   stack == 0x28 ? "aligned" : "off by 8", st[i].what, (double)z, (double)got, (double)want,
                   regs_ok ? "kept" : "LOST", flags_ok ? "kept" : "LOST", xmm_ok ? "kept" : "LOST");
            checks++; if (!ok) bad++;
        }
        /* nothing is kept per def: a prop changed in place is followed at once */
        static const char *const p1[4] = { "tank", "iconheight_150", "x", "y" };
        g_ihDefault = 80.0f; t_ent[ENT_FLAGS] = 0x0B; *(uint8_t **)(t_btn + g_ihActorOff) = t_ent;
        set_props(0, p1);
        float z = 1.0f, a = run(t_btn, &z, t_io);
        set_tag(t_props[0][1], "iconheight_200");
        float b = run(t_btn, &z, t_io);
        set_tag(t_props[0][1], "heavy");
        float c = run(t_btn, &z, t_io);
        int ok = a == 151.0f && b == 201.0f && c == 81.0f;
        printf("  %-4s [%s] prop changed in place, then removed: %g, %g, %g (want 151, 201, 81)\n", ok ? "OK" : "FAIL", rn[reg], (double)a, (double)b, (double)c);
        checks++; if (!ok) bad++;
    }
    printf("%d checks, %d failed: %s\n", checks, bad, bad ? "FAILED" : "ALL OK");
    return bad != 0;
}
