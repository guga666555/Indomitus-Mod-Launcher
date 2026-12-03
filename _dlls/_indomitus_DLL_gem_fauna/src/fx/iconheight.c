/* GEM Fauna - height of the over-head marker from a def prop
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own (after headicon.c).
 *
 * The marker over a unit (the shield whose NAME headicon.c picks) is placed by the GameControl::eButtonActor update:
 * it takes the position of the button's actor (its own, or its carrier's), adds 80.0 to the height
 *     movss xmm0,[rax+8] ; addss xmm0,[rip+80.0] ; movss [rsp+d],xmm0      (1.069: game exe+0x4BCC60, editor exe+0x359F29)
 * and projects that point to the screen (marker centred, bottom edge on the point). One number for every unit, so on
 * a tall walker the marker sits inside the model. For a non-human unit whose def has the prop
 *     {props "iconheight_<N>"}       N = whole units above the unit's origin, 0..10000 (first such prop wins)
 * N replaces the 80; every other unit gets icon_height_default (80 = the engine's value, bit for bit).
 * The prop does not start with "icon_" on purpose: headicon.c takes the first prop starting with "icon_" as the
 * marker's NAME. A def can carry both: {props "icon_sm_knight" "iconheight_250"}.
 *
 * Hook: the 8 bytes of that addss - the only `addss xmm,[rip+x]` in .text whose operand is the float 80.0 in .rdata -
 * become `call stub ; nop3`. The stub keeps the flags, every volatile register and xmm0-5, calls
 * fx_icon_height(button) and does `addss xmm0,<height>`. The button register is read from the
 * `mov rax,[reg+ACTOR] ; mov r64,[rax+x]` before the site and checked against the
 * `mov rcx,[reg+ACTOR] ; mov rax,[rcx] ; call [rax+x]` after it (rsi in both exes, actor +0x1C8).
 * The prop is read from the def on every call (one pass over the def's props, as headicon.c does; nothing is kept per
 * def). The actor is only read inside this engine call, which reads it itself on the lines around the site.
 * 0.13.0 = GEM IconHeight 0.1.0 (a dll of its own, Nov 30 2026) folded in; the two cannot both hold the site: the one
 * loaded second finds the addss gone and stays off (one log line).
 * Display only (game and editor; the server has no such code): no simulation change, only the local machine needs it.
 */

static int g_wantIconHeight = 1, g_okIconHeight;
static char g_ihPrefix[32] = "iconheight_";
static size_t g_ihPrefixLen = 11;
static float g_ihDefault = 80.0f;
#define IH_MAX 10000
#define IH_NAME_PREFIX "icon_"                      /* headicon.c's prefix: a height prop may not start with it */

static uint8_t *g_ihSite, *g_ihTaken;               /* the addss; or, when someone patched it first, that call */
static uint8_t  g_ihOrig[8];
static int      g_ihSites, g_ihBtnReg = -1;
static uint32_t g_ihActorOff;

/* NULL = found (g_ihSite, g_ihBtnReg, g_ihActorOff set), else why not. Logs nothing on failure: the caller writes the
   one line. */
static const char *find_icon_height(void)
{
    g_ihSite = g_ihTaken = NULL; g_ihSites = 0; g_ihBtnReg = -1;
    if (g_text.n < 0x400) return "no code section";
    for (uint8_t *p = g_text.p; p + 8 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0xF3 || p[1] != 0x0F || p[2] != 0x58 || (p[3] & 0xC7) != 0x05) continue;   /* addss xmm,[rip+x] */
        uint8_t *t = p + 8 + *(int32_t *)(p + 4);
        if (!in_rdata(t) || !in_rdata(t + 3) || *(uint32_t *)t != 0x42A00000u) continue;        /* x -> 80.0f */
        if (!g_ihSite) g_ihSite = p;
        g_ihSites++;
    }
    if (g_ihSites > 1) return "more than one height add with the 80.0 constant";
    if (!g_ihSites) {
        /* patched already? movss xmm0,[rax+8] ; call rel32 ; nop3 ; movss [rsp+d],xmm0 */
        static const uint8_t before[5] = { 0xF3, 0x0F, 0x10, 0x40, 0x08 }, after[8] = { 0x0F, 0x1F, 0x00, 0xF3, 0x0F, 0x11, 0x44, 0x24 };
        for (uint8_t *p = g_text.p; p + 18 <= g_text.p + g_text.n; p++)
            if (p[0] == 0xF3 && p[5] == 0xE8 && !memcmp(p, before, 5) && !memcmp(p + 10, after, 8)) { g_ihTaken = p + 5; break; }
        return g_ihTaken ? "the height add is already patched" : "no height add with the 80.0 constant: engine code not recognised / no GUI in this exe";
    }
    uint8_t *s = g_ihSite;
    if (s[3] != 0x05) return "the 80.0 add is not on xmm0";
    if (s - g_text.p < 0x100 || g_text.p + g_text.n - s < 0x100) return "site at the edge of the code section";
    if (memcmp(s - 5, "\xF3\x0F\x10\x40\x08", 5)) return "movss xmm0,[rax+8] before the site not found";
    if (memcmp(s + 8, "\xF3\x0F\x11\x44\x24", 5)) return "movss [rsp+d],xmm0 after the site not found";
    /* the button register: nearest `mov rax,[reg+d32] ; mov r64,[rax+d32]` before the site */
    for (uint8_t *q = s - 14; q > s - 0xC0; q--) {
        if ((q[0] != 0x48 && q[0] != 0x49) || q[1] != 0x8B || (q[2] & 0xF8) != 0x80 || (q[2] & 7) == 4) continue;
        if ((q[7] & 0xFB) != 0x48 || q[8] != 0x8B || (q[9] & 0xC7) != 0x80) continue;
        g_ihBtnReg = (q[2] & 7) | (q[0] == 0x49 ? 8 : 0);
        g_ihActorOff = *(uint32_t *)(q + 3);
        break;
    }
    if (g_ihBtnReg < 0) return "button actor load before the site not found";
    if (g_ihBtnReg != 3 && g_ihBtnReg != 6 && g_ihBtnReg != 7 && g_ihBtnReg < 13) return "button register is not a saved one";
    if (g_ihActorOff < 0x80 || g_ihActorOff > 0x1000) return "unexpected actor offset in the button";
    {   /* the same register and offset after the site: mov rcx,[reg+d32] ; mov rax,[rcx] ; call [rax+x] */
        uint8_t pat[12] = { (uint8_t)(g_ihBtnReg >= 8 ? 0x49 : 0x48), 0x8B, (uint8_t)(0x88 | (g_ihBtnReg & 7)), 0, 0, 0, 0, 0x48, 0x8B, 0x01, 0xFF, 0x90 };
        memcpy(pat + 3, &g_ihActorOff, 4);
        if (!find_bytes(s + 8, 0xC0, pat, sizeof pat)) return "button actor use after the site not found";
    }
    memcpy(g_ihOrig, s, 8);
    static const char *const reg[16] = { "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" };
    logf_("icon height: height add exe+0x%llX (80.0 at exe+0x%llX), button %s, actor +0x%X",
          EXE_OFF(s), EXE_OFF(s + 8 + *(int32_t *)(s + 4)), reg[g_ihBtnReg], g_ihActorOff);
    return NULL;
}

#ifndef FX_TEST
/* n chars of a against the lower-case b, ASCII case ignored (props are stored lower-case anyway) */
static int ih_ieq(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char x = a[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (x != b[i]) return 0;
    }
    return 1;
}

/* called from the stub with the button object: what the engine adds to the height of that button's marker */
static float fx_icon_height(const uint8_t *button)
{
    const uint8_t *e = button ? *(const uint8_t *const *)(button + g_ihActorOff) : NULL;
    if (!e || (e[ENT_FLAGS] & 4)) return g_ihDefault;                 /* humans: the engine's height */
    const uint8_t *b, *en;
    if (!def_props(e, &b, &en)) return g_ihDefault;
    for (; b + TAG_SIZE <= en; b += TAG_SIZE) {                       /* read on every call, nothing kept per def */
        const MsString *nm = (const MsString *)(b + TAG_NAME);
        if (nm->size < 4 || nm->size > 48 || nm->cap < nm->size) continue;
        const char *c = ms_cstr(nm);
        if (!c) continue;
        if (nm->size > g_ihPrefixLen && nm->size <= g_ihPrefixLen + 5 && ih_ieq(c, g_ihPrefix, g_ihPrefixLen)) {
            long v = 0; size_t i = g_ihPrefixLen;
            for (; i < nm->size && c[i] >= '0' && c[i] <= '9'; i++) v = v * 10 + (c[i] - '0');
            if (i == nm->size && v <= IH_MAX) {
                static int logged; if (logged < 6) { logged++; logf_("icon height: unit %p prop \"%.*s\" -> marker %ld units above the origin", e, (int)nm->size, c, v); }
                return (float)v;
            }
            static int bad; if (bad < 4) { bad++; logf_("icon height: prop \"%.*s\" not read (want %s<0..%d>)", (int)nm->size, c, g_ihPrefix, IH_MAX); }
        } else if (nm->size > 12 && nm->size <= 17 && ih_ieq(c, "icon_height_", 12)) {
            static int clash; if (clash < 4) { clash++; logf_("icon height: prop \"%.*s\" is not a height: it starts with icon_, which the over-head icon rule reads as an icon name - write %s<N>", (int)nm->size, c, g_ihPrefix); }
        }
    }
    return g_ihDefault;
}

/* entered by `call` from the site: xmm0 = the position's height, btn_reg = the button object.
   pushfq ; push rax rcx rdx r8-r11 rbx ; mov rcx,button ; mov rbx,rsp ; and rsp,-16 ; sub rsp,80h ; save xmm0-5 ;
   call fn ; movaps xmm1,xmm0 ; xmm0 back ; addss xmm0,xmm1 ; xmm1-5 back ; mov rsp,rbx ; pops ; popfq ; ret */
static void ih_build_stub(uint8_t *p, int btn_reg, void *fn)
{
    memcpy(p, "\x9C\x50\x51\x52\x41\x50\x41\x51\x41\x52\x41\x53\x53", 13); p += 13;
    *p++ = (uint8_t)(0x48 | (btn_reg >= 8 ? 4 : 0)); *p++ = 0x89; *p++ = (uint8_t)(0xC0 | ((btn_reg & 7) << 3) | 1);   /* before rbx is reused */
    memcpy(p, "\x48\x89\xE3\x48\x83\xE4\xF0\x48\x81\xEC\x80\x00\x00\x00", 14); p += 14;
    for (int i = 0; i < 6; i++) { memcpy(p, "\xF3\x0F\x7F", 3); p[3] = (uint8_t)(0x44 | i << 3); p[4] = 0x24; p[5] = (uint8_t)(0x20 + 16 * i); p += 6; }
    *p++ = 0x48; *p++ = 0xB8; memcpy(p, &fn, 8); p += 8;
    memcpy(p, "\xFF\xD0\x0F\x28\xC8\xF3\x0F\x6F\x44\x24\x20\xF3\x0F\x58\xC1", 15); p += 15;
    for (int i = 1; i < 6; i++) { memcpy(p, "\xF3\x0F\x6F", 3); p[3] = (uint8_t)(0x44 | i << 3); p[4] = 0x24; p[5] = (uint8_t)(0x20 + 16 * i); p += 6; }
    memcpy(p, "\x48\x89\xDC\x5B\x41\x5B\x41\x5A\x41\x59\x41\x58\x5A\x59\x58\x9D\xC3", 17);
}

static int install_icon_height(void)
{
    if (!g_ihSite || memcmp(g_ihSite, g_ihOrig, 8)) { logf_("icon height: site bytes changed since they were read - not patched"); return 0; }
    uint8_t *stub = alloc_near(g_ihSite, 0x1000);
    if (!stub) { logf_("icon height: no memory within 2GB for the stub"); return 0; }
    int64_t rel = (int64_t)(stub - (g_ihSite + 5));
    if (rel > 0x7FFFFFFF || rel < -0x80000000LL) { logf_("icon height: stub too far"); VirtualFree(stub, 0, MEM_RELEASE); return 0; }
    ih_build_stub(stub, g_ihBtnReg, (void *)fx_icon_height);
    FlushInstructionCache(GetCurrentProcess(), stub, 0x1000);
    uint8_t patch[8] = { 0xE8, 0, 0, 0, 0, 0x0F, 0x1F, 0x00 };          /* call stub ; nop3 */
    int32_t r32 = (int32_t)rel; memcpy(patch + 1, &r32, 4);
    if (!patch_code(g_ihSite, patch, 8, "icon height")) { VirtualFree(stub, 0, MEM_RELEASE); return 0; }
    return 1;
}
#endif /* FX_TEST */
