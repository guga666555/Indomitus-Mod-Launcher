/* GEM Fauna - end-to-end check of the BUILT dist\gem_fauna.dll's icon height in a live process (not the game).
 *
 * This exe is named call_to_arms_ihhost.exe so the dll's DllMain accepts it. It carries small copies of the engine code
 * gem_fauna needs to get as far as the icon height step:
 *   - the static Tag "bandage" initialiser (lea rdx,"bandage" ; lea rcx,tag ; call Tag::Tag) and a Tag ctor that
 *     does nothing                                               -> find_tag_ctor
 *   - the {if prop} condition: a {name, ctor} row in .data, a ctor that loads a 3-slot vtable, an eval that reads
 *     def +0x548 and props +0x330 / +0x338                       -> find_prop_cond
 *   - the height add of the squad icon update with the same instruction bytes as game 1.069, and the 80.0 constant
 * Every other gem_fauna finder fails here and only turns its feature off (that is what the log shows).
 * The exe calls its copy of the site on fake button / actor / def objects before and after loading the dlls named on
 * the command line, in that order, from its own folder:
 *     call_to_arms_ihhost.exe gem_fauna.dll
 *     call_to_arms_ihhost.exe gem_fauna.dll gem_iconheight.dll        (coexistence: gem_fauna first)
 *     call_to_arms_ihhost.exe gem_iconheight.dll gem_fauna.dll        (coexistence: the standalone dll first)
 * and prints the results and the dll logs. Build + run: tests\run_e2e.bat
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;

float fake_update(uint8_t *button, float *pos);     /* returns pos[2] + what the engine adds */
void  fake_virtual(void);

__asm__(
    ".intel_syntax noprefix\n"
    ".section .rdata,\"dr\"\n"
    "    .byte 0\n"
    "s_bandage:      .asciz \"bandage\"\n"
    "s_prop:         .asciz \"prop\"\n"
    "s_icon_vehicle: .asciz \"icon_vehicle\"\n"       /* for the standalone gem_iconheight.dll's offset finder */
    "s_icon_tank:    .asciz \"icon_tank\"\n"
    "    .balign 8\n"
    "fake_cond_vtable: .quad fake_virtual, fake_prop_eval, fake_virtual\n"
    "c_eighty:       .long 0x42A00000\n"
    ".data\n"
    "    .balign 16\n"
    "fake_tag_bandage: .fill 0x80, 1, 0\n"
    "    .balign 16\n"
    "fake_cond_row:  .quad s_prop, fake_prop_ctor\n"
    ".text\n"
    "    .fill 0x200, 1, 0xCC\n"
    ".globl fake_update\n"
    "fake_update:\n"
    "    push rsi\n"
    "    sub rsp, 0x90\n"
    "    mov rsi, rcx\n"
    "    mov rax, qword ptr [rsi + 0x1C8]\n"            /* the button's actor */
    "    mov r10, qword ptr [rax + 0xDC8]\n"
    "    mov rax, rdx\n"
    "    movss xmm0, dword ptr [rax + 8]\n"
    "    addss xmm0, dword ptr [rip + c_eighty]\n"      /* the site */
    "    movss dword ptr [rsp + 0x78], xmm0\n"
    "    mov rcx, qword ptr [rsi + 0x1C8]\n"
    "    mov rax, qword ptr [rcx]\n"
    "    call qword ptr [rax + 0x90]\n"
    "    movss xmm0, dword ptr [rsp + 0x78]\n"
    "    add rsp, 0x90\n"
    "    pop rsi\n"
    "    ret\n"
    ".globl fake_virtual\n"
    "fake_virtual:\n"
    "    xor eax, eax\n"
    "    ret\n"
    "fake_tag_ctor:\n"                                  /* Tag::Tag(tag, cstr): leaves the tag as it is */
    "    ret\n"
    "fake_tag_init:\n"                                  /* never run: the static Tag 'bandage' initialiser */
    "    lea rdx, [rip + s_bandage]\n"
    "    lea rcx, [rip + fake_tag_bandage]\n"
    "    call fake_tag_ctor\n"
    "    ret\n"
    "fake_prop_ctor:\n"                                 /* never run: {if prop} condition ctor */
    "    lea rax, [rip + fake_cond_vtable]\n"
    "    ret\n"
    "fake_prop_eval:\n"                                 /* never run: {if prop} eval */
    "    mov rax, qword ptr [rdx]\n"
    "    mov rbx, qword ptr [rax + 0x548]\n"
    "    mov rdi, qword ptr [rbx + 0x338]\n"
    "    mov rbx, qword ptr [rbx + 0x330]\n"
    "    ret\n"
    "fake_name_builder:\n"                              /* never run: what the standalone dll reads its offsets from */
    "    mov rax, qword ptr [rdi + 0x548]\n"
    "    mov r14, qword ptr [rax + 0x338]\n"
    "    mov rbx, qword ptr [rax + 0x330]\n"
    "    lea rdx, [rip + s_icon_tank]\n"
    "    nop\n"
    "    test byte ptr [rdi + 0x30], 8\n"
    "    je 1f\n"
    "    mov r8d, 12\n"
    "    lea rdx, [rip + s_icon_vehicle]\n"
    "1:  ret\n"
    "    .fill 0x200, 1, 0xCC\n"
    ".att_syntax\n"
);

static __attribute__((aligned(16))) uint8_t t_btn[0x400], t_ent[0x1000], t_def[0x1000];
static void *t_vtable[32];

static void set_tag(uint8_t *t, const char *name)
{
    MsString *s = (MsString *)(t + 0x40);
    memset(t, 0, 0x60);
    s->size = strlen(name);
    if (s->size < 16) { memcpy(s->u.buf, name, s->size + 1); s->cap = 15; }
    else { s->u.ptr = (char *)name; s->cap = 63; }
}

static int g_bad;
static void run(const char *what, uint8_t kind, const char *prop, float z, float want_add)
{
    static uint8_t alt[2][4][0x60]; static int flip;
    uint8_t (*pv)[0x60] = alt[flip ^= 1];              /* a new props vector address per case */
    set_tag(pv[0], "tank"); set_tag(pv[1], prop); set_tag(pv[2], "icon_sm_knight"); set_tag(pv[3], "superheavy");
    *(uint8_t **)(t_def + 0x330) = pv[0]; *(uint8_t **)(t_def + 0x338) = pv[0] + 4 * 0x60;
    t_ent[0x30] = kind;
    float pos[3] = { 100.0f, 200.0f, z }, want = z + want_add;
    float got = fake_update(t_btn, pos), again = fake_update(t_btn, pos);
    int ok = !memcmp(&got, &want, 4) && !memcmp(&again, &want, 4);
    printf("  %-4s %-34s z %g -> %g (want %g)\n", ok ? "OK" : "FAIL", what, (double)z, (double)got, (double)want);
    if (!ok) g_bad = 1;
}

static void show_log(const char *dir, const char *name, const char *pat1, int *seen1, const char *pat2, int *seen2)
{
    char path[MAX_PATH], line[1400];
    snprintf(path, sizeof path, "%s\\%s", dir, name);
    FILE *f = fopen(path, "r");
    printf("log %s:\n", name);
    if (!f) { printf("  (no log file)\n"); return; }
    while (fgets(line, sizeof line, f)) {
        printf("  | %s", line);
        if (strstr(line, pat1)) ++*seen1;
        if (strstr(line, pat2)) ++*seen2;
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    char dir[MAX_PATH], path[MAX_PATH];
    setvbuf(stdout, NULL, _IONBF, 0);
    GetModuleFileNameA(NULL, dir, MAX_PATH);
    *strrchr(dir, '\\') = 0;
    t_vtable[0x90 / 8] = (void *)fake_virtual;
    *(void ***)t_ent = t_vtable;
    *(uint8_t **)(t_btn + 0x1C8) = t_ent;
    *(uint8_t **)(t_ent + 0x548) = t_def;
    const uint8_t *site = (const uint8_t *)fake_update;
    for (int i = 0; i < 0x40 && !(site[0] == 0xF3 && site[1] == 0x0F && site[2] == 0x58); i++) site++;
    uint8_t orig[8]; memcpy(orig, site, 8);

    printf("before any dll is loaded (the copy of the engine code as it is):\n");
    run("iconheight_260, no dll", 0x0B, "iconheight_260", 12.5f, 80.0f);

    int fauna = 0, alone = 0;
    for (int i = 1; i < argc; i++) {
        char log[MAX_PATH]; snprintf(log, sizeof log, "%s\\%.*s.log", dir, (int)(strlen(argv[i]) - 4), argv[i]);
        DeleteFileA(log);
    }
    for (int i = 1; i < argc; i++) {
        snprintf(path, sizeof path, "%s\\%s", dir, argv[i]);
        uint8_t was[8]; memcpy(was, site, 8);
        HMODULE m = LoadLibraryA(path);
        if (!m) { printf("LoadLibrary %s failed: %lu\nSOME FAILED\n", path, GetLastError()); return 1; }
        int changed = memcmp(was, site, 8) != 0;
        printf("loaded %s at %p: site bytes %s (%02X %02X %02X %02X %02X %02X %02X %02X)\n", argv[i], (void *)m, changed ? "CHANGED by this dll" : "unchanged",
               site[0], site[1], site[2], site[3], site[4], site[5], site[6], site[7]);
        if (changed && i > 1 && memcmp(was, orig, 8)) { printf("  FAIL: a second dll wrote over a patched site\n"); g_bad = 1; }
        if (!_stricmp(argv[i], "gem_fauna.dll")) fauna = 1; else alone = 1;
    }
    printf("after the load%s:\n", argc > 2 ? "s" : "");
    run("iconheight_260",                   0x0B, "iconheight_260",  12.5f, 260.0f);
    run("iconheight_215",                   0x0B, "iconheight_215",  -40.0f, 215.0f);
    run("no prop",                          0x0B, "crewless",        12.5f,  80.0f);
    run("icon_height_260 (not a height)",   0x0B, "icon_height_260", 12.5f,  80.0f);
    run("human with the prop",              0x07, "iconheight_260",  12.5f,  80.0f);

    int on = 0, off = 0, st = 0, stoff = 0;
    if (fauna) show_log(dir, "gem_fauna.log", "over-head icon height            ON", &on, "over-head icon height            OFF (the height add is already patched", &off);
    if (alone) show_log(dir, "gem_iconheight.log", "] installed (", &st, "NOT installed", &stoff);
    printf("summary: gem_fauna icon height %s, gem_iconheight.dll %s\n", !fauna ? "not loaded" : on ? "ON" : off ? "OFF (site already patched)" : "?",
           !alone ? "not loaded" : st ? "installed" : stoff ? "NOT installed" : "?");
    if (on + st != 1 || (fauna && alone && off + stoff != 1)) { printf("FAIL: exactly one of the dlls must hold the site, the other must refuse\n"); g_bad = 1; }
    printf(g_bad ? "SOME FAILED\n" : "ALL OK\n");
    return g_bad;
}
