/* gem_melee 0.1.59 (player report, Alex Dec 28 2026: blades "can swing forever but still show up as out of ammo above their heads").
 * The engine counts every carried weapon with ammo: a knife's 999 rounds hid the out-of-ammo marker and gave the pistol squad icon.
 * Two calls are repointed. Both answer 0 for a melee weapon of a MAN who also carries a gun; a man with blades only keeps the
 * engine's answer. The rounds are never touched, so picks, charges and swings stay as they are.
 *   A  out-of-ammo check (weaponry tick, game exe+0x81C244): loaded rounds of an item; the unit is in r13, a stub hands it over
 *   B  squad icon scan   (game exe+0x81D6E5): loaded + spare rounds (unit, item) */
static int       cfg_ammoicon = 1;
static uint32_t  g_ai_comp, g_ai_c2, g_ai_inv;                 /* unit -> component -> part -> inventory */
static int     (*g_ai_rounds)(const uint8_t *item);
static int     (*g_ai_total)(void *unit, uint8_t *item);

/* 1 = a melee weapon, 2 = a gun, 0 = neither; def tags +0x11E0..+0x11E8, the vector the engine's own two scans read */
static int ai_kind(const uint8_t *item)
{
    const uint8_t *def = item ? *(const uint8_t *const *)(item + 0x40) : NULL;
    if (!def) return 0;
    const uint8_t *b = *(const uint8_t *const *)(def + 0x11E0), *e = *(const uint8_t *const *)(def + 0x11E8);
    if (!b || e < b || (size_t)(e - b) > LK_TAG * 256) return 0;
    int gun = 0;
    for (const uint8_t *t = b; t + LK_TAG <= e; t += LK_TAG) {
        const uint8_t *s = t + LK_TAGNAME;
        size_t n = *(const size_t *)(s + 0x10), cap = *(const size_t *)(s + 0x18);
        const char *c = cap > 15 ? *(const char *const *)s : (const char *)s;
        if (n == cfg_mtag_len && !_strnicmp(c, cfg_mtag, n)) return 1;
        if (n == 6 && !_strnicmp(c, "weapon", 6)) gun = 2;
    }
    return gun;
}
static int ai_has_gun(const uint8_t *unit)
{
    const uint8_t *p = *(const uint8_t *const *)(unit + g_ai_comp);
    if (p) p = *(const uint8_t *const *)(p + g_ai_c2);
    if (p) p = *(const uint8_t *const *)(p + g_ai_inv);
    if (!p) return 0;
    const uint8_t *const *b = *(const uint8_t *const *const *)(p + 0x10), *const *e = *(const uint8_t *const *const *)(p + 0x18);
    if (!b || e < b || e - b > 1024) return 0;
    for (; b < e; b++) if (*b && ai_kind(*b) == 2) return 1;
    return 0;
}
static int ai_ignore(const uint8_t *unit, const uint8_t *item)
{
    return unit && (unit[0x30] & 4) && ai_kind(item) == 1 && ai_has_gun(unit);
}
int link_ammo_a(const uint8_t *item, const uint8_t *unit);
int link_ammo_b(void *unit, uint8_t *item);
int link_ammo_a(const uint8_t *item, const uint8_t *unit)
{
    int n = g_ai_rounds(item);
    return n > 0 && ai_ignore(unit, item) ? 0 : n;
}
int link_ammo_b(void *unit, uint8_t *item)
{
    return ai_ignore((const uint8_t *)unit, item) ? 0 : g_ai_total(unit, item);
}

/* ---- finder ---- */
static uint8_t *ai_find(uint8_t *b, size_t n, const int16_t *sig, size_t len, int *hits)   /* -1 = any byte */
{
    uint8_t *r = NULL; *hits = 0;
    for (size_t i = 0; i + len <= n; i++) {
        if (b[i] != (uint8_t)sig[0] || b[i + 1] != (uint8_t)sig[1]) continue;
        size_t k = 2;
        while (k < len && (sig[k] < 0 || b[i + k] == (uint8_t)sig[k])) k++;
        if (k == len) { if (!*hits) r = b + i; ++*hits; }
    }
    return r;
}
static uint8_t *ai_rel(uint8_t *call) { int32_t d; memcpy(&d, call + 1, 4); return call + 5 + d; }
static uint8_t *ai_near(uint8_t *at)
{
    for (uintptr_t d = 0x10000; d < 0x70000000; d += 0x10000)
        for (int s = 0; s < 2; s++) {
            uintptr_t a = ((uintptr_t)at & ~(uintptr_t)0xFFFF) + (s ? d : (uintptr_t)0 - d);
            uint8_t *p = (uint8_t *)VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p) return p;
        }
    return NULL;
}
static int ai_attach(void)
{
    cfg_ammoicon = core_ini_int("Link", "AmmoIcon", 1);
    if (!cfg_ammoicon) { core_log(CORE_MOD_LINK, "ammo icon: off (AmmoIcon=0)"); return 0; }
    if (!cfg_mtag_len) { core_log(CORE_MOD_LINK, "ammo icon: OFF, no melee_tag"); return 0; }
    uint8_t *x = core_exe_base(), *tx = NULL; size_t tn = 0;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(x + ((IMAGE_DOS_HEADER *)x)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!memcmp(sh[i].Name, ".text", 6)) { tx = x + sh[i].VirtualAddress; tn = sh[i].Misc.VirtualSize; break; }
    if (!tx) return 0;
    #define X -1
    /* mov rcx,r14 ; call rounds ; test eax,eax ; jg ; lea r8,[rbp+120h] ; mov [rsp+20h],1 ; xor r9d,r9d ; then mov rdx,r13 (the unit) and lea rcx in
     * either order (the editor swaps them) */
    static const int16_t sa[] = { 0x49,0x8B,0xCE,0xE8,X,X,X,X,0x85,0xC0,0x7F,X,0x4C,0x8D,0x85,0x20,0x01,0x00,0x00,0xC6,0x44,0x24,0x20,0x01,
                                  0x45,0x33,0xC9 };
    /* mov rbx,[rdx] ; cmp [rax],0 ; je ; mov rcx,[rcx+10h] ; mov rdx,rbx ; mov rcx,[rcx] ; call total ; test eax,eax ; je */
    static const int16_t sb[] = { 0x48,0x8B,0x1A,0x80,0x38,0x00,0x74,0x17,0x48,0x8B,0x49,0x10,0x48,0x8B,0xD3,0x48,0x8B,0x09,0xE8,X,X,X,X,
                                  0x85,0xC0,0x0F,0x84 };
    /* the engine's inventory getter */
    static const int16_t si[] = { 0x48,0x85,0xC9,0x74,0x18,0x48,0x8B,0x81,X,X,X,X,0x48,0x8B,0x40,X,0x48,0x85,0xC0,0x74,0x08,0x48,0x8B,0x80,
                                  X,X,X,X,0xC3 };
    /* its item list: test edx,edx ; js ; mov r8,[rcx+10h] ; mov rax,[rcx+18h] ; sub rax,r8 ; movsxd r9,edx ; sar rax,3 */
    static const int16_t sl[] = { 0x85,0xD2,0x78,X,0x4C,0x8B,0x41,0x10,0x48,0x8B,0x41,0x18,0x49,0x2B,0xC0,0x4C,0x63,0xCA,0x48,0xC1,0xF8,0x03 };
    #undef X
    static const uint8_t rd[] = { 0x8B, 0x81, 0xDC, 0x00, 0x00, 0x00, 0xC3 };
    int na, nb, ni, nl;
    uint8_t *a = ai_find(tx, tn, sa, sizeof sa / 2, &na), *b = ai_find(tx, tn, sb, sizeof sb / 2, &nb);
    uint8_t *v = ai_find(tx, tn, si, sizeof si / 2, &ni);
    (void)ai_find(tx, tn, sl, sizeof sl / 2, &nl);
    if (na != 1 || nb != 1 || ni != 1 || nl < 1) {
        core_log(CORE_MOD_LINK, "ammo icon: OFF, code not recognised (check %d, scan %d, inventory %d, list %d)", na, nb, ni, nl);
        return 0;
    }
    int r13 = 0;
    for (int i = 0; i < 6; i++) if (!memcmp(a + sizeof sa / 2 + i, "\x49\x8B\xD5", 3)) r13 = 1;
    if (!r13) { core_log(CORE_MOD_LINK, "ammo icon: OFF, the unit is not in r13"); return 0; }
    a += 3; b += 18;
    uint8_t *ta = ai_rel(a), *tb = ai_rel(b);
    if (ta < tx || ta + sizeof rd > tx + tn || memcmp(ta, rd, sizeof rd) || tb < tx || tb >= tx + tn) {
        core_log(CORE_MOD_LINK, "ammo icon: OFF, a call was already repointed"); return 0;
    }
    memcpy(&g_ai_comp, v + 8, 4); g_ai_c2 = v[15]; memcpy(&g_ai_inv, v + 24, 4);
    uint8_t *pg = ai_near(a), pa[5], pb[5]; DWORD old;
    if (!pg) { core_log(CORE_MOD_LINK, "ammo icon: OFF, no memory near the exe"); return 0; }
    static const uint8_t th[] = { 0x49, 0x8B, 0xD5, 0xFF, 0x25, 0, 0, 0, 0 };          /* mov rdx,r13 ; jmp [rip] */
    void *ha = (void *)link_ammo_a, *hb = (void *)link_ammo_b;
    memcpy(pg, th, 9); memcpy(pg + 9, &ha, 8);
    memcpy(pg + 32, th + 3, 6); memcpy(pg + 38, &hb, 8);
    int64_t da = pg - (a + 5), db = pg + 32 - (b + 5);
    if (da != (int32_t)da || db != (int32_t)db || !VirtualProtect(pg, 0x1000, PAGE_EXECUTE_READ, &old)) {
        VirtualFree(pg, 0, MEM_RELEASE); core_log(CORE_MOD_LINK, "ammo icon: OFF, stub page"); return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), pg, 64);
    g_ai_rounds = (int (*)(const uint8_t *))ta; g_ai_total = (int (*)(void *, uint8_t *))tb;
    int32_t ia = (int32_t)da, ib = (int32_t)db;
    pa[0] = pb[0] = 0xE8; memcpy(pa + 1, &ia, 4); memcpy(pb + 1, &ib, 4);
    MemoryBarrier();
    int wa = core_patch_code(CORE_MOD_LINK, "ammo icon: out-of-ammo check", a, 5, a, pa);
    int wb = core_patch_code(CORE_MOD_LINK, "ammo icon: squad icon scan", b, 5, b, pb);
    core_log(CORE_MOD_LINK, "ammo icon: out-of-ammo check exe+0x%X %s, squad icon scan exe+0x%X %s: a man's \"%s\" weapon counts as empty there "
             "while he carries a gun", (unsigned)(a - x), wa ? "on" : "NOT WRITTEN", (unsigned)(b - x), wb ? "on" : "NOT WRITTEN", cfg_mtag);
    return wa + wb;
}
