/* offline test
   mm_test                 the rules, on a stand-in engine
   mm_test <exe>           that exe mapped from disk and relocated: finder and patch */
static int t_bad;
static void ok(int c, const char *w) { printf("  %-92s %s\n", w, c ? "OK" : "FAIL"); if (!c) t_bad = 1; }

/* ---- stand-in engine: 21 names, bit 12 = minimap, 13 = neutral; words are handed to the parser as text */
static char    t_names[40][32]; static int t_n;
static int     t_find(const char *n) { for (int i = 0; i < t_n; i++) if (!strcmp(t_names[i], n)) return i; return -1; }
static void   *t_tagctor(void *t, const char *n) { strcpy(t, n); return t; }
static void    t_tagdtor(void *t) { memset(t, 0, 0x60); }
static int32_t *t_add(int32_t *b, const void *t) { int i = t_find(t); if (i < 0) { i = t_n; strcpy(t_names[t_n++], t); } *b = i; return b; }
static int32_t t_minimap = 12, t_neutral = 13;
static void    t_reset(int used) { t_n = 0; for (int i = 0; i < used; i++) sprintf(t_names[t_n++], i == 12 ? "minimap" : i == 13 ? "neutral" : "n%d", i); g_state = 0; g_mask = 0; }

static Pair    t_pairs[16]; static uint8_t t_action[0x40];
static uintptr_t t_parse(uint8_t *a, void *reader)                    /* as the engine: name, value if a number follows, else 1 */
{
    Pair *w = t_pairs; char buf[128]; strcpy(buf, reader);
    for (char *s = strtok(buf, " "); s;) {
        w->bit = t_find(s); w->on = 1; s = strtok(NULL, " ");
        if (s && (*s == '0' || *s == '1')) { w->on = *s == '1'; s = strtok(NULL, " "); }
        w++;
    }
    ((Pair **)(a + A_PAIRS))[0] = t_pairs; ((Pair **)(a + A_PAIRS))[1] = w;
    return 7;
}
static uint8_t t_unit[0x1000];
static void t_run(const char *words)                                  /* read it through the hook, then run it as the engine does */
{
    char b[128]; strcpy(b, words); if (hk_parse(t_action, b) != 7) t_bad = 1;
    Pair **v = (Pair **)(t_action + A_PAIRS); uint32_t bits; memcpy(&bits, t_unit + o_bits, 4);
    for (Pair *p = v[0]; p < v[1]; p++) if (p->bit >= 0) bits = p->on ? bits | 1u << p->bit : bits & ~(1u << p->bit);
    memcpy(t_unit + o_bits, &bits, 4);
}
static int t_rel_now; static uint8_t t_me = 3;
static uint8_t *t_local(uint8_t *p) { *p = t_me; return p; }
static int32_t t_rel(const uint8_t *p, const uint8_t *u, uint8_t f) { return *p == t_me && u == t_unit && !f ? t_rel_now : -99; }
static uint8_t t_mark(void *m, void *o, uint8_t *u) { (void)m; (void)o; uint32_t b; memcpy(&b, u + o_bits, 4); return b >> t_minimap & 1; }
static const char *seen(void)                                         /* who sees the unit: e a n */
{
    static char s[4]; int k = 0;
    for (int i = 0; i < SIDES; i++) { t_rel_now = i == ENEMY ? 1 : i == ALLY ? 2 : 0; if (hk_mark(NULL, NULL, t_unit)) s[k++] = "ean"[i]; }
    s[k] = 0; return s;
}
static int is(const char *w) { const char *g = seen(); if (strcmp(g, w)) printf("    seen by \"%s\", wanted \"%s\"\n", g, w); return !strcmp(g, w); }
static uint32_t t_others(void) { uint32_t b; memcpy(&b, t_unit + o_bits, 4); return b & 0x1FFFFF & ~(1u << 12); }

static void rules(void)
{
    f_parse = t_parse; f_mark = t_mark; f_tagctor = t_tagctor; f_tagdtor = t_tagdtor; f_addname = t_add; f_local = t_local; f_rel = t_rel;
    v_minimap = &t_minimap; v_neutral = &t_neutral; o_bits = 0xDAD;
    t_reset(21); memset(t_unit, 0, sizeof t_unit);
    t_run("minimap 1 n3 n4 0"); uint32_t others = t_others();
    ok(is("ean") && others == 1u << 3 && t_n == 26, "a plain {able} works as before; five names added");
    t_run("minimap 0 enemy"); ok(is("an"), "minimap 0 enemy: gone for enemies only");
    t_run("minimap 0"); ok(is(""), "minimap 0: gone for everybody");
    t_run("minimap 1"); ok(is("an"), "minimap 1 (a script brings the unit back): still gone for enemies");
    t_run("minimap 1 enemy"); ok(is("ean"), "minimap 1 enemy: back for enemies");
    t_run("minimap 0 ally"); ok(is("en"), "minimap 0 ally");
    t_run("minimap 1 ally"); t_run("minimap 0 neutral"); ok(is("ea") && t_others() == others, "minimap 0 neutral: the engine's own \"neutral\" ability is not switched");
    t_run("minimap 0 enemy ally"); ok(is(""), "two sides in one command");
    t_run("minimap 1 enemy ally neutral"); ok(is("ean"), "three sides in one command");
    t_run("minimap 0 enemy n5 1 n3 0"); ok(is("an") && t_others() == 1u << 5, "other abilities after the side in the same command");
    t_run("n5 0 minimap enemy"); ok(is("ean") && t_others() == 0, "no number means 1, as everywhere in {able}");
    t_run("neutral 1"); ok(is("ean") && t_others() == 1u << 13, "{able neutral 1} alone still is the engine's ability");
    t_run("neutral 0 enemy 1 ally 0"); ok(is("ean") && t_others() == 0, "a side word without minimap changes nothing");
    t_run("nonsense 1 minimap 0 enemy"); ok(is("an"), "an unknown name before it");
    t_run("minimap 1 enemy"); t_run("minimap 0 enemy"); t_run("minimap 0 enemy"); ok(is("an") && t_n == 26, "said twice: the same; no more names added");
    ((Pair **)(t_action + A_PAIRS))[0] = NULL; t_run(""); ok(is("an"), "an empty {able}");
    t_reset(27); g_hide[0] = g_hide[1] = g_hide[2] = 0; memset(t_unit, 0, sizeof t_unit);
    t_run("minimap 1"); ok(is("ean") && t_n == 32 && g_state == 2, "27 names used by the engine: ours are the last five");
    t_reset(28); memset(t_unit, 0, sizeof t_unit);
    t_run("minimap 1 n5"); ok(is("ean") && g_state == 3 && !g_mask && t_others() == 1u << 5, "28 used: no room, sides off, plain {able} untouched");
}

static uint8_t *map_exe(const char *path)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *raw = malloc((size_t)sz); size_t n = fread(raw, 1, (size_t)sz, f); fclose(f);
    if (n != (size_t)sz) return NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(raw + ((IMAGE_DOS_HEADER *)raw)->e_lfanew);
    uint8_t *b = VirtualAlloc(NULL, nt->OptionalHeader.SizeOfImage, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE); if (!b) return NULL;
    memcpy(b, raw, nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        size_t k = sh[i].SizeOfRawData; if (k > sh[i].Misc.VirtualSize) k = sh[i].Misc.VirtualSize;
        memcpy(b + sh[i].VirtualAddress, raw + sh[i].PointerToRawData, k);
    }
    uint64_t delta = (uint64_t)(uintptr_t)b - nt->OptionalHeader.ImageBase;
    uint32_t rva = nt->OptionalHeader.DataDirectory[5].VirtualAddress, end = rva + nt->OptionalHeader.DataDirectory[5].Size;
    while (rva < end) {
        uint32_t page = d32(b + rva), size = d32(b + rva + 4); if (size < 8) break;
        for (uint32_t i = 8; i < size; i += 2) { uint16_t v = *(uint16_t *)(b + rva + i); if (v >> 12 == 10) *(uint64_t *)(b + page + (v & 0xFFF)) += delta; }
        rva += size;
    }
    free(raw); return b;
}
static int real(const char *path)
{
    void **slot; uint8_t *site, *b = map_exe(path); if (!b) { printf("%s: cannot be read\n", path); return 1; }
    printf("%s:\n", path);
    const char *e = find_all(b, &slot, &site);
    if (e) { printf("  FAIL %s\n", e); return 1; }
    printf("  {able}: parser +0x%llX  bits unit+0x%X   names: Tag +0x%llX  add +0x%llX  ~Tag +0x%llX  minimap bit +0x%llX  neutral +0x%llX\n", OFF(f_parse), o_bits,
           OFF(f_tagctor), OFF(f_addname), OFF(f_tagdtor), OFF(v_minimap), OFF(v_neutral));
    printf("  minimap: call +0x%llX  unit test +0x%llX   local player +0x%llX  relation +0x%llX\n", OFF(site), OFF(f_mark), OFF(f_local), OFF(f_rel));
    e = patch(slot, site); ok(!e && *slot == (void *)hk_parse, e ? e : "patch written");
    void **s2; uint8_t *again; e = find_all(b, &s2, &again); ok(e && !s2, "a second search refuses the changed code");
    return t_bad;
}
int main(int argc, char **argv)
{
    cfg_log = 0; (void)cfg_enabled; (void)g_inipath;
    if (argc > 1) return real(argv[1]);
    printf("rules:\n"); rules();
    printf("%s\n", t_bad ? "FAILED" : "ALL OK");
    return t_bad;
}
