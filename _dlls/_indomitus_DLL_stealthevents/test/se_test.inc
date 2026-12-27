/* offline test
   se_test                 the rules, on a stand-in engine
   se_test <exe>           that exe mapped from disk and relocated: finder, patch, then the ENGINE'S OWN sight update,
                           friend / enemy test, script event call and network command run through the patched call.
                           Replaced by stand-ins: random numbers, clock, host / client test, the name table (Tag), the
                           script handler itself and the network queue. */
static int t_bad;
static void ok(int c, const char *w) { printf("  %-86s %s\n", w, c ? "OK" : "FAIL"); if (!c) t_bad = 1; }

/* ---- a unit */
static __attribute__((aligned(16))) uint8_t t_unit[0x2000], t_vit[0x400], t_actor[0x100], t_def[0x100], t_set[0x100], t_ent[4][0x68];
static uint8_t *t_comp;
#define COUNT(p) (*(int16_t *)(t_comp + C_PLAYER + (p) * P_SIZE + P_COUNT))

/* ---- what happened, as text: D / L = handler run, d / l = sent, in order */
static char t_ev[256]; static int t_evn;
static void t_note(char c) { if (t_evn < 255) { t_ev[t_evn++] = c; t_ev[t_evn] = 0; } }
static int got(const char *w) { int r = !strcmp(t_ev, w); if (!r) printf("    got \"%s\", wanted \"%s\"\n", t_ev, w); t_evn = 0; t_ev[0] = 0; return r; }

static uint32_t t_time = 5000; static uint8_t t_net, t_cli; static int t_wreck, t_tags;
static uint32_t t_now(void) { return t_time; }
static uint8_t  t_isnet(void) { return t_net; }
static uint8_t  t_isclient(void) { return t_cli; }
static uint32_t t_r[4]; static void *t_rng(void) { t_r[2] = 77; return t_r; }
static void *t_tagctor(void *t, const char *n) { uint64_t h = 5381; while (*n) h = h * 33 + (uint8_t)*n++; memset(t, 0, 0x60); memcpy(t, &h, 8); t_tags++; return t; }
static void t_run(void *set, uint16_t h, void *ctx)
{
    if (set != (void *)t_set || *(void **)ctx != (void *)t_unit) { t_note('?'); return; }
    t_note(h == 3 ? 'D' : h == 7 ? 'L' : '?');
    if (t_wreck) memset(t_unit, 0xDD, sizeof t_unit);       /* the script deleted the unit */
}
static void t_send(uint8_t *cmd)
{
    uint16_t h = *(uint16_t *)(cmd + 0x1A0);
    t_note(*(void **)(cmd + 0x10) != (void *)t_unit || U32(cmd, 8) != 0x68 ? '!' : h == 3 ? 'd' : h == 7 ? 'l' : '!');
}

static void t_tag(uint8_t *ent, const char *n, uint16_t h) { t_tagctor(ent, n); *(uint16_t *)(ent + 0x60) = h; }
static void t_newunit(int player)                           /* memory with old rubbish in it, as the engine's heap gives */
{
    memset(t_unit, 0, sizeof t_unit); memset(t_comp - 0x10, 0xAB, 0x1D0);
    *(void **)(t_unit + o_def) = t_def; *(void **)(t_def + 0x10) = t_set;
    *(void **)(t_set + 0x30) = t_ent[0]; *(void **)(t_set + 0x38) = t_ent[0] + sizeof t_ent;
    t_tag(t_ent[0], "other", 1); t_tag(t_ent[1], "detected_by_enemy", 3); t_tag(t_ent[2], "out_of_enemy_sight", 7); t_tag(t_ent[3], "more", 9);
    *(void **)(t_unit + o_act) = t_actor; *(void **)(t_actor + o_vit) = t_vit; t_vit[o_state] = 0;
    U32(t_unit, o_flags) = 0x100; t_unit[o_player] = (uint8_t)player; t_unit[o_player + 4] = 0xFF; *(uint16_t *)(t_unit + o_player + 2) = 4711;
}
static void (*t_tick1)(void);
static void t_ticks(int n, uint32_t ms) { while (n--) { t_time += ms; t_tick1(); } }

/* the same story for the stand-in engine and for the real code: player 0 owns the unit, 1 is an enemy, 2 an ally, 3 neutral,
   4 a second enemy */
static void story(void (*ctor)(uint8_t *, uint8_t *))
{
    cfg_delay = 1500; t_net = t_cli = 0; t_wreck = 0; got(t_ev);
    t_newunit(0); ctor(t_comp, t_unit); t_ticks(20, 50);
    ok(got(""), "a new unit nobody sees: nothing, whatever was in its memory before");
    COUNT(0) = 2; COUNT(2) = 1; COUNT(3) = 1; t_ticks(20, 50);
    ok(got(""), "seen by its own side, an ally and a neutral: nothing");
    COUNT(1) = 1; t_ticks(1, 50); ok(got("D"), "an enemy sees it: detected, in that same tick");
    COUNT(1) = 3; COUNT(4) = 1; t_ticks(100, 50); ok(got(""), "more enemies see it, for 5 s: no second event");
    COUNT(1) = 0; t_ticks(100, 50); ok(got(""), "one enemy player loses it, another still sees it: nothing");
    COUNT(4) = 0; t_ticks(29, 50); ok(got(""), "nobody sees it, 1.4 s: not yet");
    COUNT(4) = 1; t_ticks(1, 50); COUNT(4) = 0; t_ticks(30, 50); ok(got(""), "seen again for a moment: the wait starts over");
    t_ticks(1, 50); ok(got("L"), "1.5 s without an enemy: out of sight");
    t_ticks(200, 50); ok(got(""), "10 s later: nothing more");
    COUNT(1) = 1; t_ticks(3, 50); ok(got("D"), "seen again: detected again");
    COUNT(1) = 0; t_ticks(40, 50); ok(got("L"), "and out of sight again");
    cfg_delay = 0; COUNT(1) = 1; t_ticks(1, 50); COUNT(1) = 0; t_ticks(1, 50); ok(got("DL"), "LostDelayMs=0: both without waiting"); cfg_delay = 1500;
    COUNT(1) = 1; t_ticks(2, 50); U32(t_unit, o_flags) = 0; t_ticks(100, 50); ok(got("D"), "left by its crew while seen: no out-of-sight event");
    U32(t_unit, o_flags) = 0x100; t_ticks(1, 50); ok(got("D"), "manned again in sight of an enemy: detected");
    t_vit[o_state] = 1; COUNT(1) = 0; t_ticks(100, 50); ok(got(""), "killed while seen: the body gets no event");
    COUNT(1) = 1; t_ticks(100, 50); ok(got(""), "a body an enemy looks at: no event");
    t_vit[o_state] = 0; COUNT(1) = 0; t_ticks(100, 50); ok(got(""), "revived, nobody looking: no event");
    t_vit[o_state] = 2; COUNT(1) = 1; t_ticks(2, 50); ok(got("D"), "only knocked down: still counts as a living unit");
    t_newunit(0); U32(t_comp, C_FREE) = 1; ctor(t_comp, t_unit); t_ticks(50, 50); ok(got(""), "a new unit in the memory of a detected one starts undetected");
    t_net = 1; COUNT(1) = 1; t_ticks(2, 50); COUNT(1) = 0; t_ticks(40, 50); ok(got("dDlL"), "host of a network game: sent to the clients, then run, once each");
    t_net = 0; t_cli = 1; COUNT(1) = 1; t_ticks(100, 50); COUNT(1) = 0; t_ticks(100, 50); ok(got(""), "client: nothing of its own"); t_cli = 0;
    t_tag(t_ent[1], "x", 3); COUNT(1) = 1; t_ticks(2, 50); COUNT(1) = 0; t_ticks(40, 50); ok(got("L"), "a script with only the second event");
    t_tag(t_ent[2], "y", 7); COUNT(1) = 1; t_ticks(2, 50); COUNT(1) = 0; t_ticks(40, 50); ok(got(""), "a script with neither");
    t_newunit(0); *(void **)(t_def + 0x10) = NULL; ctor(t_comp, t_unit); COUNT(1) = 1; t_ticks(2, 50); ok(got(""), "a unit without any script");
    t_newunit(0); *(void **)(t_actor + o_vit) = NULL; ctor(t_comp, t_unit); COUNT(1) = 1; t_ticks(2, 50); ok(got("D"), "a unit without health");
    t_newunit(0); ctor(t_comp, t_unit); COUNT(1) = 1; t_wreck = 1; t_ticks(1, 50); t_wreck = 0;
    int same = 1; for (size_t i = 0; i < sizeof t_unit; i++) if (t_unit[i] != 0xDD) same = 0;
    ok(got("D") && same, "the script deletes the unit: nothing is written to it afterwards");
    ok(t_tags > 0, "event names registered");
}

/* ---- stand-in engine */
static uint8_t s_quant(uint8_t *c) { U32(c, C_NEXT) = t_time + 1500; return 0; }
static int32_t s_rel(const uint8_t *p, const uint8_t *e, uint8_t f)
{
    static const int8_t r[5] = { 2, 1, 2, 0, 1 }; (void)f;
    return U32(e, o_flags) >> 8 & 1 && *p < 5 ? r[*p] : 0;
}
static void *s_ctxctor(void *c, const void *u) { memset(c, 0xEE, 0x190); *(const void **)c = u; return c; }
static void s_ctxdtor(void *c) { memset(c, 0, 0x190); }
static void s_fire(void *c, const void *t) { uint16_t h = handler_of(*(uint8_t **)c, t); if (h != 0xFFFF) t_run(t_set, h, c); }
static void *s_vt[2] = { NULL, (void *)t_send };
static void *s_cmdctor(void *m, const void *c, uint16_t h) { *(void ***)m = s_vt; U32(m, 8) = 0x68; memcpy((uint8_t *)m + 0x10, c, 0x190); *(uint16_t *)((uint8_t *)m + 0x1A0) = h; return m; }
static void s_ctor(uint8_t *c, uint8_t *u) { *(uint8_t **)c = u; U32(c, C_NEXT) = 0; for (int p = 0; p < PLAYERS; p++) COUNT(p) = 0; }
static void s_tick(void) { hk_quant(t_comp); }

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
static uint8_t *t_site; static int t_dirty;
static void r_tick(void) { t_dirty += ((QuantFn)rel32(t_site, 5))(t_comp); }    /* through the patched call's target */
static void (*r_ctorf)(uint8_t *, uint8_t *);
static void r_ctor(uint8_t *c, uint8_t *u) { r_ctorf(c, u); }

static int real(const char *path)
{
    uint8_t *b = map_exe(path), *site; if (!b) { printf("%s: cannot be read\n", path); return 1; }
    printf("%s:\n", path);
    const char *e = find_all(b, &site);
    if (e) { printf("  FAIL %s\n", e); return 1; }
    printf("  tick call +0x%llX  sight update +0x%llX  host +0x%llX  client +0x%llX  clock +0x%llX  relation +0x%llX\n", OFF(site), OFF(f_quant), OFF(f_isnet), OFF(f_isclient), OFF(f_now), OFF(f_rel));
    printf("  Tag +0x%llX  Ctx +0x%llX  Fire +0x%llX  ~Ctx +0x%llX  command +0x%llX  unit: flags %X owner %X def %X  dead: %X %X %X\n", OFF(f_tagctor), OFF(f_ctxctor), OFF(f_fire), OFF(f_ctxdtor),
           f_cmdctor ? OFF(f_cmdctor) : 0, o_flags, o_player, o_def, o_act, o_vit, o_state);
    ok(f_cmdctor != NULL, "network command found");
    uint8_t before[96]; memcpy(before, site - 40, 96);
    void *want = (void *)f_quant;
    e = patch_site(site); ok(!e, e ? e : "patch written");
    int same = 1; for (int i = 0; i < 96; i++) if ((i < 41 || i > 44) && before[i] != (site - 40)[i]) same = 0;
    ok(same && (void *)f_quant == want, "only the 4 address bytes of the call changed");
    CmdCtorFn cmd = f_cmdctor; uint8_t *again; find_all(b, &again);
    ok(!again, "a second search refuses the changed call");
    f_quant = (QuantFn)want; f_cmdctor = cmd; t_site = site;

    /* stand-ins; everything else is the engine's own code */
    uint8_t *q = (uint8_t *)f_quant, *p = scan(q, 0x40, "E8", NULL);
    t_put(rel32(p, 5), (void *)t_rng); t_put((void *)f_now, (void *)t_now);
    t_put((void *)f_isnet, (void *)t_isnet); 
    if ((uint8_t *)f_isclient != (uint8_t *)f_isnet) t_put((void *)f_isclient, (void *)t_isclient);
    t_put((void *)f_tagctor, (void *)t_tagctor);
    p = scan((uint8_t *)f_fire, 0xC0, "48 8B 49 10 E8", NULL);              /* mov rcx,[rcx+10h] ; call Run(set, handler, ctx) */
    ok(p != NULL, "Fire: the call that runs the handler");
    if (!p) return 1;
    t_put(rel32(p + 4, 5), (void *)t_run);
    void **vt = find_vtable(".?AUeInteractionProcessCommand@@"); t_put(vt[1], (void *)t_send);
    /* diplomacy: 18 x 18, [owner * 18 + looker]; the matrix pointer and the stride are the relation code's two globals */
    static int32_t m[18 * 18]; m[1] = m[4] = 1; m[2] = 2;
    uint8_t *st = scan((uint8_t *)f_rel, 0x60, "0F AF 0D", NULL), *mp = scan((uint8_t *)f_rel, 0x68, "48 8B 05", NULL);
    ok(st && mp, "relation: matrix and stride"); if (!st || !mp) return 1;
    U32(rel32(st, 7), 0) = 18; *(void **)rel32(mp, 7) = m;
    p = scan(q + 0x60, 0x20, "33 ED E8", NULL);                              /* xor ebp,ebp ; call PlayerCount: mov eax,[n] ; ret */
    ok(p != NULL, "sight update: number of players"); if (!p) return 1;
    uint8_t *pc = rel32(p + 2, 5); printf("  number of players in the exe: %u\n", d32(rel32(pc, 6)));
    r_ctorf = (void (*)(uint8_t *, uint8_t *))scan(g_text.p, g_text.n, "48 89 11 45 33 C0 48 8D 51 18 44 89 41 10 48 C7 41 08 00 00 80 3F", NULL);
    uint32_t obs = d32(site - 4); printf("  sight counters at unit+0x%X\n", obs);
    t_comp = t_unit + obs; t_tick1 = r_tick; g_tags = 0; t_dirty = 0;
    story(r_ctor);
    ok(t_dirty > 0, "the engine's own answer (send the fog state) comes back through the dll");
    return t_bad;
}

int main(int argc, char **argv)
{
    cfg_log = 0;
    if (argc > 1) return real(argv[1]);
    o_flags = 0xDB4; o_player = 0xDA8; o_def = 0x548; o_act = 0x578; o_vit = 0x18; o_state = 0x174;
    f_quant = s_quant; f_isnet = t_isnet; f_isclient = t_isclient; f_now = t_now; f_rel = s_rel; f_tagctor = t_tagctor;
    f_ctxctor = s_ctxctor; f_fire = s_fire; f_ctxdtor = s_ctxdtor; f_cmdctor = s_cmdctor;
    t_comp = t_unit + 0xBE0; t_tick1 = s_tick;
    printf("rules:\n");
    story(s_ctor);
    printf("%s\n", t_bad ? "FAILED" : "ALL OK");
    return t_bad;
}
