/* offline test
   ms_test                 the rules, on a stand-in engine
   ms_test <exe>           that exe mapped from disk and relocated: finder, patch, then the ENGINE'S OWN search set-up, friend /
                           enemy test, list of players, "who sees this mine" and mine display run through the patched call.
                           Replaced by stand-ins: the walk through the map (returns the test's own mines), the entity -> mine
                           lookup, memory, the name table (Tag) and the views the display starts and stops. */
static int t_bad;
static void ok(int c, const char *w) { printf("  %-92s %s\n", w, c ? "OK" : "FAIL"); if (!c) t_bad = 1; }

#define MINES 8
static __attribute__((aligned(16))) uint8_t t_unit[2][0x2000], t_vit[0x400], t_actor[0x100], t_def[0x400], t_mdef[0x400];
static __attribute__((aligned(16))) uint8_t t_me[MINES][0x2000], t_mx[MINES][0x100], t_proxy[MINES][0x100];
static uint8_t t_tags[2][16 * TAG_SIZE], t_props[4 * TAG_SIZE]; static int t_ntag[2], t_nprop;
static uint32_t t_time = 5000, *t_clock = &t_time; static uint8_t t_local_, *t_local = &t_local_;
static int t_searches, t_shown[MINES], t_pad, t_allocs, t_badq; static float t_r; static char t_flag[MINES][32];

static uint64_t t_hash(const char *n) { uint64_t h = 5381; while (*n) h = h * 33 + (uint8_t)*n++; return h; }
static void t_settag(uint8_t *t, const char *n)             /* an engine Tag, its text in the string or on the heap */
{
    size_t l = strlen(n); memset(t, 0, TAG_SIZE); *(uint64_t *)t = t_hash(n);
    *(uint64_t *)(t + TAG_TEXT + 16) = l; *(uint64_t *)(t + TAG_TEXT + 24) = l > 15 ? 31 : 15;
    if (l > 15) *(const char **)(t + TAG_TEXT) = n; else memcpy(t + TAG_TEXT, n, l + 1);
}
static void t_vec(uint8_t *at, uint8_t *b, int n) { *(uint8_t **)at = n ? b : NULL; *(uint8_t **)(at + 8) = n ? b + n * TAG_SIZE : NULL; }
static void t_give(int u, const char *n) { t_settag(t_tags[u] + t_ntag[u]++ * TAG_SIZE, n); t_vec(t_unit[u] + O_TAGS, t_tags[u], t_ntag[u]); }
static void t_strip(int u) { t_ntag[u] = 0; t_vec(t_unit[u] + O_TAGS, t_tags[u], 0); }
static void t_only(int u, const char *n) { t_strip(u); t_give(u, "soldier"); if (n) t_give(u, n); t_give(u, "burn_resist"); }

static void *t_new(uint64_t n) { t_allocs++; return malloc((size_t)n); }
static void  t_free(void *p) { t_allocs--; free(p); }
static void t_search(void *q, PtrVec *v, int32_t max)       /* everything near, as proxies; t_pad = that many trees in front */
{
    Sphere *s = *(Sphere **)((uint8_t *)q + 8); int n = MINES + t_pad;
    t_searches++; t_r = s->r;
    if (*(void **)q != g_world || s->vt != g_spherevt || max != -1 || U32(q, 0x30) != 0 || U32(q, 0x34) != 1 || v->b || v->cap) t_badq = 1;
    uint64_t sz = (uint64_t)n * 8; uint8_t *raw = t_new(sz >= 0x1000 ? sz + 0x27 : sz), *b = raw;
    if (sz >= 0x1000) { b = (uint8_t *)(((uintptr_t)raw + 0x27) & ~(uintptr_t)31); *(uint8_t **)(b - 8) = raw; }
    v->b = (uint8_t **)b; v->e = v->cap = v->b + n;
    static uint8_t tree_e[0x2000], tree_p[0x100]; PTR(tree_p, o_owner) = tree_e;
    for (int i = 0; i < t_pad; i++) v->b[i] = tree_p;
    for (int i = 0; i < MINES; i++) v->b[t_pad + i] = t_proxy[i];
}
static uint8_t *t_mineof(uint8_t *e) { for (int i = 0; i < MINES; i++) if (e == t_me[i]) return t_mx[i]; return NULL; }
static int t_idx(const void *e) { for (int i = 0; i < MINES; i++) if (e == (void *)t_me[i]) return i; return -1; }

/* what the engine's mine display asks for */
static void *t_tagctor(void *t, const char *n) { t_settag(t, n); return t; }
static void t_tagdtor(void *t) { (void)t; }
static void t_view(void *e, int op, void *tag) { int i = t_idx(e); uint64_t l; const char *n = tag_text(tag, &l); if (i >= 0) { if (op == 3) snprintf(t_flag[i], 32, "%s", n); else if (!strcmp(t_flag[i], n)) t_flag[i][0] = 0; } }
static void t_vis(void *e) { int i = t_idx(e); if (i >= 0) t_shown[i]++; }
static void *t_evt[0x20];
static uint8_t (*f_sees)(uint8_t *mine, const uint8_t *player);         /* the engine's "does this player see the mine" */

static void t_world(void)                                   /* player 0 owns the units, 2 is his ally; 1 and 4 are enemies and allies of each other; 3 neutral; 5 at war with 0, 1, 2 and 4 */
{
    static const struct { float x, y, z; int by, armed; } m[MINES] = {
        { 200, 0, 0, 1, 1 }, { 0, 580, 0, 1, 1 }, { 0, 620, 0, 1, 1 }, { 100, 100, 0, 0, 1 }, { 100, -100, 0, 2, 1 }, { -100, 0, 0, 3, 1 }, { -50, 0, 0, 1, 0 }, { 420, 420, 100, 4, 1 } };
    for (int i = 0; i < 0x20; i++) t_evt[i] = (void *)t_vis;
    for (int i = 0; i < MINES; i++) {
        memset(t_me[i], 0, 0x2000); memset(t_mx[i], 0, 0x100); memset(t_proxy[i], 0, 0x100); t_flag[i][0] = 0; t_shown[i] = 0;
        *(void **)t_me[i] = t_evt; PTR(t_me[i], o_def) = t_mdef; PTR(t_proxy[i], o_owner) = t_me[i];
        float *p = (float *)(t_me[i] + o_pos); p[0] = 1000 + m[i].x; p[1] = 2000 + m[i].y; p[2] = 30 + m[i].z;
        *(void **)(t_mx[i] + 0x18) = t_me[i]; t_mx[i][o_armed] = (uint8_t)m[i].armed; t_mx[i][o_miner] = (uint8_t)m[i].by;
    }
    for (int u = 0; u < 2; u++) {
        memset(t_unit[u], 0, 0x2000); PTR(t_unit[u], o_def) = t_def; PTR(t_unit[u], o_act) = t_actor;
        U32(t_unit[u], o_flags) = 0x100; t_unit[u][o_player] = u ? 2 : 0; *(uint16_t *)(t_unit[u] + o_player + 2) = 4711;
        float *p = (float *)(t_unit[u] + o_pos); p[0] = 1000; p[1] = 2000; p[2] = 30; t_strip(u);
    }
    PTR(t_actor, o_vit) = t_vit; t_vit[o_state] = 0; t_nprop = 0; t_vec(t_def + o_props, t_props, 0); t_pad = 0;
}
static int known(int i) { ByteVec *v = (ByteVec *)(t_mx[i] + o_known); return (int)(v->e - v->b); }
static int found(void) { int m = 0; for (int i = 0; i < MINES; i++) if (known(i)) m |= 1 << i; return m; }
static int sees(int i, int pl) { uint8_t p = (uint8_t)pl; return f_sees(t_mx[i], &p); }
static void (*t_tick1)(uint8_t *comp);
static void t_ticks(int u, int n, uint32_t ms) { while (n--) { *t_clock += ms; t_searches += 0; t_tick1(t_unit[u] + o_comp); } }

static void story(void)
{
    cfg_period = 500; cfg_range = 25; strcpy(cfg_tag, "mine_sense"); strcpy(cfg_off, "neuro_power_off");
    t_world(); t_only(0, NULL); t_searches = 0; t_ticks(0, 100, 50);
    ok(!t_searches && !found(), "a unit without the tag: never looks, 5 s");
    t_only(0, "mine_sense_30"); t_ticks(0, 10, 50);
    ok(t_searches == 1 && t_r == 600.0f && !t_badq, "with mine_sense_30: one search in 500 ms, 30 m, set up by the engine as for its mine detector");
    ok(found() == ((1 << 0) | (1 << 1)), "found: the enemy mines at 10 and 29 m. Not: 31 m, 30.1 m uphill, own, ally's, neutral's, one not laid");
    ok(sees(0, 0) && sees(0, 2) && sees(0, 1) && sees(0, 4), "the engine now shows it to the finder, his ally, and as before to the man who laid it and his ally");
    ok(!sees(0, 5) && !sees(2, 0) && !sees(7, 0), "a third side does not see it; mines that were not found stay hidden");
    t_searches = 0; t_ticks(0, 200, 50);
    ok(t_searches == 20 && known(0) == 1 && known(1) == 1, "10 s more: 20 searches, every mine still listed once");
    t_searches = 0; t_ticks(0, 3, 0); ok(!t_searches, "paused: no search");
    t_only(1, "mine_sense_30"); t_ticks(1, 20, 50); ok(known(0) == 1 && known(1) == 1, "an ally's unit looks at a mine his side already knows: no second entry");
    float *p = (float *)(t_unit[1] + o_pos); p[1] += 60; t_ticks(1, 20, 50);
    ok(known(2) == 1 && sees(2, 0) && sees(2, 2), "the ally's unit walks on and finds the third: both sides of the alliance see it");

    t_world(); t_only(0, "mine_sense_30"); t_vit[o_state] = 1; t_ticks(0, 40, 50); ok(!found(), "dead: finds nothing");
    t_vit[o_state] = 0; U32(t_unit[0], o_flags) = 0; t_ticks(0, 40, 50); ok(!found(), "nobody controls it: finds nothing");
    U32(t_unit[0], o_flags) = 0x100; t_unit[0][o_player] = 0xFF; t_ticks(0, 40, 50); ok(!found(), "no owner: finds nothing"); t_unit[0][o_player] = 0;
    t_give(0, "neuro_power_off"); t_ticks(0, 40, 50); ok(!found(), "with the off tag (a psyker next to a Neurolictor): finds nothing");
    t_only(0, "mine_sense_30"); t_ticks(0, 10, 50); ok(found() == 3, "off tag gone: finds them");
    t_give(0, "neuro_power_off"); t_ticks(0, 40, 50); ok(sees(0, 0), "off tag again: what was found stays found");

    static const struct { const char *n; float r; } nm[] = { { "mine_sense", 500 }, { "mine_sense_5", 100 }, { "mine_sense_200", 4000 }, { "mine_sense_999", 4000 },
        { "mine_sense_", 0 }, { "mine_sense_x", 0 }, { "mine_sense_3x", 0 }, { "mine_sensei", 0 }, { "mine_sense_0", 0 }, { "mine_sense_1000", 0 }, { "mine_sens", 0 }, { "xmine_sense_30", 0 } };
    int good = 1; for (size_t i = 0; i < sizeof nm / sizeof *nm; i++) { t_only(0, nm[i].n); float r = range_of(t_unit[0]) * METRE; if (r != nm[i].r) { good = 0; printf("    %s: %g\n", nm[i].n, (double)r); } }
    ok(good, "tag names: no number = DefaultRange, 200 m at most, misspelled ones do nothing");
    t_only(0, "mine_sense_5"); t_give(0, "mine_sense_30"); t_give(0, "mine_sense_20"); ok(range_of(t_unit[0]) == 30, "several tags: the widest");
    t_only(0, NULL); t_settag(t_props, "human"); t_settag(t_props + TAG_SIZE, "mine_sense_40"); t_vec(t_def + o_props, t_props, 2); ok(range_of(t_unit[0]) == 40, "as a prop of the unit file: works too");
    t_vec(t_def + o_props, t_props, 0);
    strcpy(cfg_off, "a_rather_long_name_of_a_tag"); t_only(0, "mine_sense_30"); ok(range_of(t_unit[0]) == 30, "other off tag in the ini, not carried");
    t_give(0, "a_rather_long_name_of_a_tag"); ok(range_of(t_unit[0]) == 0, "carried, text too long for the engine's short strings"); strcpy(cfg_off, "neuro_power_off");

    t_world(); t_only(0, "mine_sense_30"); t_pad = 700; t_ticks(0, 10, 50); ok(found() == 3, "700 trees and stones around as well (a list of more than 4 KB)");
    t_world(); t_only(0, "mine_sense_200"); t_ticks(0, 10, 50); ok(found() == ((1 << 0) | (1 << 1) | (1 << 2) | (1 << 7)), "200 m: all four enemy mines");
    t_world(); int s0 = 0; for (int u = 0; u < 2; u++) { t_only(u, "mine_sense_30"); } t_searches = 0;
    for (int i = 0; i < 100; i++) { *t_clock += 50; t_tick1(t_unit[0] + o_comp); t_tick1(t_unit[1] + o_comp); } s0 = t_searches;
    ok(s0 == 20, "two units in the same ticks, 5 s: 10 searches each");
    t_searches = 0; for (int i = 0; i < 10; i++) { *t_clock += 1700; t_tick1(t_unit[0] + o_comp); } ok(t_searches == 10, "slow ticks (1.7 s): one search per tick");
    *t_clock = 100; t_tick1(t_unit[0] + o_comp); t_searches = 0; t_ticks(0, 20, 50); ok(t_searches == 2, "clock starts over (new mission): goes on as usual");
}

/* ---- stand-in engine */
static int32_t s_rel(const uint8_t *a, const uint8_t *b)
{
    static const int8_t r[6][6] = { { 2, 1, 2, 0, 1, 1 }, { 1, 2, 1, 0, 2, 1 }, { 2, 1, 2, 0, 1, 1 }, { 0, 0, 0, 2, 0, 0 }, { 1, 2, 1, 0, 2, 1 }, { 1, 1, 1, 0, 1, 2 } };
    return *a < 6 && *b < 6 ? r[*a][*b] : 0;
}
static uint8_t s_sees(uint8_t *m, const uint8_t *p) { uint8_t by = m[o_miner]; return !m[o_armed] || s_rel(p, &by) != 1 || knows(m, *p); }
static void s_tick(uint8_t *c) { (void)c; }
static uint32_t s_now(void) { return t_time; }
static void s_qctor(void *q, void *w, void *s, uint32_t g, uint32_t m) { *(void **)q = w; ((void **)q)[1] = s; U32(q, 0x30) = g; U32(q, 0x34) = m; }
static void s_qdtor(void *q) { (void)q; }
static void s_push(ByteVec *v, uint8_t *at, const uint8_t *x) { size_t n = (size_t)(v->e - v->b); (void)at; v->b = realloc(v->b, n + 1); v->b[n] = *x; v->e = v->cap = v->b + n + 1; }
static void s_show(uint8_t *m) { (void)m; }

/* ---- the real exe */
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
static void t_put(void *at, void *fn) { uint8_t *p = at; p[0] = 0x48; p[1] = 0xB8; memcpy(p + 2, &fn, 8); p[10] = 0xFF; p[11] = 0xE0; }   /* mov rax,fn ; jmp rax */
static uint8_t *t_site;
static void r_tick(uint8_t *c) { ((TickFn)rel32(t_site, 5))(c); }        /* through the patched call's target */

static int real(const char *path)
{
    uint8_t *b = map_exe(path), *site, *p, *q; if (!b) { printf("%s: cannot be read\n", path); return 1; }
    printf("%s:\n", path);
    const char *e = find_all(b, &site);
    if (e) { printf("  FAIL %s\n", e); return 1; }
    printf("  tick call +0x%llX -> +0x%llX  clock +0x%llX  search: set-up +0x%llX run +0x%llX clean-up +0x%llX world +0x%llX sphere +0x%llX\n", OFF(site), OFF(f_tick), OFF(f_now), OFF(f_qctor), OFF(f_qrun), OFF(f_qdtor), OFF(g_world), OFF(g_spherevt));
    printf("  mine of +0x%llX  relation +0x%llX  delete +0x%llX  list grows +0x%llX  display +0x%llX\n", OFF(f_mine), OFF(f_rel), OFF(f_free), OFF(f_push), OFF(f_show));
    printf("  unit: block %X flags %X owner %X def %X props %X dead %X %X %X  result: entity %X position %X  mine: armed %X by %X known %X\n", o_comp, o_flags, o_player, o_def, o_props, o_act, o_vit, o_state, o_owner, o_pos, o_armed, o_miner, o_known);
    uint8_t before[96]; memcpy(before, site - 40, 96); void *want = (void *)f_tick;
    e = patch_site(site); ok(!e, e ? e : "patch written");
    int same = 1; for (int i = 0; i < 96; i++) if ((i < 41 || i > 44) && before[i] != (site - 40)[i]) same = 0;
    ok(same && (void *)f_tick == want, "only the 4 address bytes of the call changed");
    uint8_t *again; find_all(b, &again); ok(!again, "a second search refuses the changed call"); f_tick = (TickFn)want; t_site = site;

    t_clock = (uint32_t *)rel32((uint8_t *)f_now, 6); *t_clock = 5000;
    /* the engine's test "does this player see the mine":  lea rcx,[rsp+B0h] ; call LocalPlayer ; mov rdx,rax ; mov rcx,rdi ; call Sees */
    uint8_t *s = (uint8_t *)f_show;
    p = scan(s, 0x140, "48 8D 8C 24 B0 00 00 00 E8 ?? ?? ?? ?? 48 8B D0 48 8B CF E8", NULL); ok(p != NULL, "display: local player, who sees it"); if (!p) return 1;
    f_sees = (uint8_t (*)(uint8_t *, const uint8_t *))rel32(p + 19, 5); q = rel32(p + 8, 5); t_local = rel32(q, 7); *t_local = 0;
    p = scan(s, 0x60, "48 8D 4C 24 30 E8", NULL); t_put(rel32(p + 5, 5), (void *)t_tagctor);
    p = scan(s, 0x80, "BA 04 00 00 00", NULL); while (*p != 0xE8) p++;
    t_put(rel32(p, 5), (void *)t_view); p = scan(p, 0x20, "48 8D 4C 24 30 E8", NULL); t_put(rel32(p + 5, 5), (void *)t_tagdtor);
    p = scan((uint8_t *)f_push, 0x140, "48 8B CD E8", NULL); if (!p) p = scan((uint8_t *)f_push, 0x140, "48 8B CB E8", NULL);
    uint8_t *nw = NULL; for (q = (uint8_t *)f_push; q < (uint8_t *)f_push + 0x140; q++) if (*q == 0xE8 && in_text(rel32(q, 5)) && rel32(q, 5)[-1] == 0xCC) { nw = rel32(q, 5); break; }
    ok(nw != NULL, "list grows: memory call"); if (!nw) return 1; printf("  new +0x%llX\n", OFF(nw));
    t_put(nw, (void *)t_new); t_put((void *)f_free, (void *)t_free);
    t_put((void *)f_qrun, (void *)t_search); t_put((void *)f_mine, (void *)t_mineof);
    /* diplomacy: 18 x 18, [b * 18 + a]; matrix pointer and stride are the relation code's two globals */
    static int32_t m[18 * 18]; for (uint8_t a = 0; a < 6; a++) for (uint8_t c = 0; c < 6; c++) m[c * 18 + a] = s_rel(&a, &c);
    p = scan((uint8_t *)f_rel, 0x40, "0F AF 05", NULL); q = scan((uint8_t *)f_rel, 0x48, "48 8B 05", NULL); ok(p && q, "relation: matrix and stride"); if (!p || !q) return 1;
    U32(rel32(p, 7), 0) = 18; *(void **)rel32(q, 7) = m;
    t_tick1 = r_tick; story();

    /* what the player at this PC gets to see */
    t_world(); *t_local = 0; for (int i = 0; i < MINES; i++) f_show(t_mx[i]);
    ok(!t_flag[0][0] && !(U32(t_me[0], 0x38) & 0x40) && !strcmp(t_flag[3], "mined_own") && (U32(t_me[3], 0x38) & 0x40), "before: enemy mine hidden without a flag, own mine with its own flag");
    t_only(0, "mine_sense_30"); t_ticks(0, 10, 50);
    ok(!strcmp(t_flag[0], "mined_enemy") && (U32(t_me[0], 0x38) & 0x40) && t_shown[0], "found: the engine shows the mine with the flag \"mined_enemy\"");
    ok(!t_flag[2][0] && !(U32(t_me[2], 0x38) & 0x40), "the one out of range stays hidden");
    t_world(); *t_local = 2; for (int i = 0; i < MINES; i++) f_show(t_mx[i]); t_only(0, "mine_sense_30"); t_ticks(0, 10, 50);
    ok(!strcmp(t_flag[0], "mined_enemy"), "on the ally's PC: the same");
    t_world(); *t_local = 1; for (int i = 0; i < MINES; i++) f_show(t_mx[i]); t_only(0, "mine_sense_30"); t_ticks(0, 10, 50);
    ok(!strcmp(t_flag[0], "mined_own"), "on the PC of the man who laid it: nothing changes, he is not told");
    t_world(); *t_local = 5; for (int i = 0; i < MINES; i++) f_show(t_mx[i]); t_only(0, "mine_sense_30"); t_ticks(0, 10, 50);
    ok(!t_flag[0][0] && !(U32(t_me[0], 0x38) & 0x40), "on the PC of a third side: still hidden");
    printf("%s\n", t_bad ? "FAILED" : "ALL OK");
    return t_bad;
}

int main(int argc, char **argv)
{
    cfg_log = 0;
    if (argc > 1) return real(argv[1]);
    o_comp = 0xB90; o_flags = 0xDB4; o_player = 0xDA8; o_def = 0x548; o_props = 0x330; o_act = 0x578; o_vit = 0x18; o_state = 0x174;
    o_owner = 0x98; o_pos = 0x74; o_armed = 0xB8; o_miner = 0xBA; o_known = 0xA0; g_world = t_def; g_spherevt = t_vit;
    f_tick = s_tick; f_now = s_now; f_rel = s_rel; f_qctor = s_qctor; f_qrun = t_search; f_qdtor = s_qdtor; f_mine = t_mineof; f_free = t_free; f_push = s_push; f_show = s_show; f_sees = s_sees;
    t_tick1 = hk_tick; printf("rules:\n"); story();
    ok(t_allocs == 0, "all memory given back");
    printf("%s\n", t_bad ? "FAILED" : "ALL OK");
    return t_bad;
}
