/* GEM Teleport - offline finder test
 * Part of the unity build: #included by gem_teleport.c, not compiled on its own.
 * TP_TEST build only: maps an exe at its image base and runs every finder twice - on the vanilla code, then after
 * simulating what the DLLs loaded before GEM Teleport patch (tests/run_offline_check.sh, tests/run_offline_check.py):
 *   ScriptExt  eHealthDamageCount / Pierce / Blast vtable slots 5, 10, 12 -> its own code
 *   Fauna      the move action's 'call MovementChange' and 'call GiveOrder' rel32 -> jump pads
 *   any DLL    eCustom slot 15 and the damage slot 9 already hooked (we must chain, not fail)
 * 0.2.15: the AI jump finders (find_ai_jump) are part of both passes and must give the same addresses; the test also
 * prints the facts the jump call relies on (Target layout as the engine's own code writes it) so a game update that
 * moves one of them fails here and not in game. Builds on Linux (mmap) and on Windows (VirtualAlloc; zig cc).
 */

#ifdef FX_TEST
typedef struct {
    void *readFloat, *give, *setPos, *setSub, *isap, *dmg0; uint32_t beg; int nDmgExec;
    void *exec, *tctor, *tsetg, *tdtor, *stamp, *vtInstr; uint32_t qoff; int okAi, okParse;
    void *ptPick, *ptExit, *ptEmit, *ptTagCtor, *ptTagDtor, *ptHost; int okPortal;     /* 0.3 */
} TpFound;

static int run_finders(TpFound *f)
{
    int ok = 1;
    printf("--- core finders (required)\n");
    ok &= find_instr_registry(); ok &= find_read_float(); ok &= find_custom_action(); ok &= find_order_base(); ok &= find_set_pos(); ok &= find_world_scale();
    printf("--- feature finders\n");
    ok &= find_fire_named(); ok &= find_net_effect(); ok &= find_give_order(); ok &= find_damage();
    if (ok && !prologue_len((const uint8_t *)g_giveOrder)) { printf("GiveOrder prologue NOT relocatable\n"); ok = 0; }
    printf("--- AI jump finders (0.2.15)\n");
    if (ok) { find_ai_jump(); ok &= g_okAiJump && g_okParseHook; }
    ok &= find_entity_map();                                 /* 0.2.20 */
    printf("--- portal finders (0.3)\n");
    f->okPortal = find_portal_engine(); ok &= f->okPortal;
    f->ptPick = g_ptPick; f->ptExit = (void *)g_ptExit; f->ptEmit = g_ptEmit; f->ptTagCtor = (void *)g_ptTagCtor; f->ptTagDtor = (void *)g_ptTagDtor; f->ptHost = (void *)g_ptIsNetHost;
    f->readFloat = (void *)g_rdFloat; f->give = (void *)g_giveOrder; f->setPos = (void *)g_setPos; f->setSub = (void *)g_setSubOrder;
    f->isap = g_vtCustomAction ? g_vtCustomAction[15] : NULL; f->dmg0 = (void *)g_damageExec[0]; f->beg = g_instrBegOff; f->nDmgExec = g_nDamageExec;
    f->exec = (void *)g_customExecute; f->tctor = (void *)g_targetCtor; f->tsetg = (void *)g_targetSetGround; f->tdtor = (void *)g_targetDtor;
    f->stamp = (void *)g_orderStamp; f->vtInstr = (void *)g_vtInstructions; f->qoff = g_actQueueOff; f->okAi = g_okAiJump; f->okParse = g_okParseHook;
    return ok;
}

/* 0.2.15: the layout facts gem_teleport_jump relies on, read from the engine's own code (not from the finder's patterns):
     - the order is 0x108 bytes and the Target sits at +0x48, the flag byte at +0xF0, so a Target is at most 0xA8 bytes
       (the jump's stack buffer is 0x100);
     - SetGround writes type 1 at +0, the point at +0x10 and at +4, and nothing beyond +0x1C;
     - the Target ctor zeroes the entity ref at +0x20 / +0x28 and constructs the Tag at +0x30; the dtor destroys that Tag;
     - Execute's builder stores the action at order+0x38 and ends in GiveOrder(entity, order, params). */
static int check_jump_facts(void)
{
    int ok = 1;
    uint8_t *sg = (uint8_t *)g_targetSetGround, *end = sg;
    while (end < sg + 0x60 && *end != 0xC3) end++;
    static const uint8_t w0[] = { 0xC7,0x07,0x01,0x00,0x00,0x00 }, w10[] = { 0xF2,0x0F,0x11,0x47,0x10 }, w18[] = { 0x89,0x47,0x18 },
                         w4[] = { 0xF2,0x0F,0x11,0x47,0x04 }, wC[] = { 0x89,0x47,0x0C };
    size_t n = (size_t)(end - sg);
    int a = find_bytes(sg, n, w0, 6) != NULL, b = find_bytes(sg, n, w10, 5) != NULL, c = find_bytes(sg, n, w18, 3) != NULL,
        d = find_bytes(sg, n, w4, 5) != NULL, e = find_bytes(sg, n, wC, 3) != NULL;
    printf("SetGround (%u bytes): type=1 %s, +0x10 xy %s, +0x18 z %s, +4 xy %s, +0xC z %s\n", (unsigned)n + 1, a ? "yes" : "NO", b ? "yes" : "NO", c ? "yes" : "NO", d ? "yes" : "NO", e ? "yes" : "NO");
    ok &= a && b && c && d && e && *end == 0xC3;
    for (uint8_t *q = sg; q + 4 <= end; q++)                  /* no store beyond +0x1C: every [rdi+disp8] write has disp8 <= 0x18 */
        if ((q[0] == 0x89 || q[0] == 0x11) && (q[1] & 0xC7) == 0x47 && q[2] > 0x18 && q[2] < 0x80) { printf("SetGround writes at +0x%X\n", q[2]); ok = 0; }
    uint8_t *bl = g_orderBuilder; static const uint8_t new108[] = { 0xB9,0x08,0x01,0x00,0x00 };
    int sz = find_bytes(bl, 0x40, new108, 5) != NULL;
    printf("order: size 0x108 %s, Target at +0x48 (ctor exe+0x%llX), flag byte at +0xF0 -> Target is at most 0x%X bytes (buffer 0x100)\n",
           sz ? "yes" : "NO", EXE_OFF(g_targetCtor), 0xF0 - 0x48);
    ok &= sz && TGT_SIZE == 0xF0 - 0x48 && TGT_SIZE <= 0x100;
    printf("order stamp exe+0x%llX (in .data: %s), action queue byte +0x%X\n", EXE_OFF(g_orderStamp), in_data(g_orderStamp) ? "yes" : "NO", g_actQueueOff);
    ok &= in_data(g_orderStamp);
    return ok;
}

/* 0.3: the seat layout the portal move relies on, read from the engine's own code:
     - exit: 'mov word ptr [rsp+18h], r8w' (the place index is the third argument) and 'test r9,r9' (the fourth may be NULL);
     - pick (or its GetPlace helper, which the game exe inlines): the vector is walked in 0x298-byte places, the occupant is
       read at +0x280, the boarder's owner at +0x58 and the places object at owner+0x568 appear in that code;
     - the {unlink}-style callers reach exit with rcx = [vehicle+0x570] (the boarder): at least one caller of exit loads
       [reg+0x570] into rcx right before the call. */
static int check_portal_facts(void)
{
    int ok = 1;
    uint8_t *ex = (uint8_t *)g_ptExit, *exEnd = pt_func_end(ex);
    static const uint8_t spill[] = { 0x66, 0x44, 0x89, 0x44, 0x24, 0x18 }, testr9[] = { 0x4D, 0x85, 0xC9 };
    int a = find_bytes(ex, 0x20, spill, sizeof spill) != NULL, b = exEnd && find_bytes(ex, (size_t)(exEnd - ex), testr9, sizeof testr9) != NULL;
    printf("exit (%u bytes): place index in r8w %s, anim pointer tested for NULL %s\n", exEnd ? (unsigned)(exEnd - ex) : 0u, a ? "yes" : "NO", b ? "yes" : "NO");
    ok &= a && b;
    /* the layout constants, in pick and in the function its first GetPlace-style call leads to */
    uint8_t *pk = g_ptPick, *pkEnd = pt_func_end(pk);
    static const uint8_t stride[] = { 0x98, 0x02, 0x00, 0x00 }, occ[] = { 0x80, 0x02, 0x00, 0x00 }, owner[] = { 0x58 }, places[] = { 0x68, 0x05, 0x00, 0x00 };
    int sStride = 0, sOcc = 0, sPlaces = 0, sOwner = 0;
    uint8_t *regions[2] = { pk, NULL }; size_t sizes[2] = { pkEnd ? (size_t)(pkEnd - pk) : 0, 0 };
    /* the game exe inlines GetPlace into pick; the editor and server call it: scan every direct callee of pick too */
    for (uint8_t *q = pk; pkEnd && q + 5 <= pkEnd; q++) {
        if (q[0] != 0xE8) continue;
        uint8_t *t = q + 5 + *(int32_t *)(q + 1), *tEnd = in_text(t) ? pt_func_end(t) : NULL;
        if (!tEnd) continue;
        size_t n = (size_t)(tEnd - t);
        if (find_bytes(t, n, stride, 4) && find_bytes(t, n, places, 4)) { regions[1] = t; sizes[1] = n; break; }
    }
    for (int r = 0; r < 2; r++) {
        if (!regions[r]) continue;
        sStride |= find_bytes(regions[r], sizes[r], stride, 4) != NULL; sOcc |= find_bytes(regions[r], sizes[r], occ, 4) != NULL;
        sPlaces |= find_bytes(regions[r], sizes[r], places, 4) != NULL;
        for (uint8_t *q = regions[r]; q + 4 <= regions[r] + sizes[r]; q++) if ((q[0] & 0xF8) == 0x48 && q[1] == 0x8B && (q[2] & 0xC0) == 0x40 && (q[2] & 7) != 4 && q[3] == owner[0]) sOwner = 1;   /* mov r64,[r64+58h], any REX.R/B */
    }
    printf("seat layout in pick%s: owner +0x58 %s, places object +0x568 %s, place stride 0x298 %s, occupant +0x280 %s\n",
           regions[1] ? " + GetPlace" : " (GetPlace inlined)", sOwner ? "yes" : "NO", sPlaces ? "yes" : "NO", sStride ? "yes" : "NO", sOcc ? "yes" : "NO");
    ok &= sOwner && sPlaces && sStride && sOcc;
    /* a caller of exit that passes [reg+0x570] as rcx (the {unlink} handler and the editor's unlink tool do) */
    uint8_t *sites[32]; int n = pt_callers(ex, sites, 32), boarder = 0;
    for (int k = 0; k < n; k++) {
        uint8_t *q = sites[k] - 7;                            /* 48 8B 8B 70 05 00 00 = mov rcx,[rbx+570h] (any base, REX.B too) */
        if ((q[0] == 0x48 || q[0] == 0x49) && q[1] == 0x8B && (q[2] & 0xF8) == 0x88 && (q[2] & 7) != 4 && *(uint32_t *)(q + 3) == 0x570) boarder++;
    }
    printf("exit callers: %d, %d load the boarder from [vehicle+0x570] right before the call\n", n, boarder);
    ok &= n >= 2 && boarder >= 1;
    return ok;
}

/* a fake "other DLL" address: inside the mapping (readable) but outside .text */
static uint8_t *fake_code(void) { return g_data.p + 0x40; }

static void simulate_other_dlls(void)
{
    static const char *sx[] = { ".?AUeHealthDamageCount@Interaction@@", ".?AUeHealthDamagePierce@Interaction@@", ".?AUeHealthDamageBlast@Interaction@@" };
    for (int i = 0; i < 3; i++) { void **vt = find_vtable_rtti(sx[i]); if (vt) { vt[5] = fake_code(); vt[10] = fake_code(); vt[12] = fake_code(); } }
    int n = 0;
    for (uint8_t *q = g_text.p; q + 36 <= g_text.p + g_text.n; q++)
        if (q[0] == 0x48 && q[1] == 0x8D && q[2] == 0x05 && q[7] == 0x45 && q[8] == 0x33 && q[9] == 0xC0 && q[10] == 0x8B &&
            q[11] == 0x14 && q[12] == 0x90 && q[13] == 0xE8 && q[18] == 0x4C && q[19] == 0x8D && q[20] == 0x85 && q[25] == 0x48 &&
            q[26] == 0x8B && q[27] == 0xD0 && q[28] == 0x48 && q[29] == 0x8B && q[30] == 0xCF && q[31] == 0xE8) {
            *(int32_t *)(q + 14) = (int32_t)(fake_code() - (q + 18)); *(int32_t *)(q + 32) = (int32_t)(fake_code() - (q + 36)); n++;
        }
    void **vtc = find_vtable_rtti(".?AVeCustom@Action@Interface@@"); if (vtc) vtc[15] = fake_code();
    void **vtp = find_vtable_rtti(".?AUeHealthDamagePierce@Interaction@@"); if (vtp) vtp[9] = fake_code();
    printf("simulated: ScriptExt vtable swaps, Fauna call redirection (%d site), eCustom slot 15 + Pierce slot 9 pre-hooked\n", n);
}

/* 0.2.20: landing height, and the aim events on fake units (real tp_alive / tp_aim_scan, the engine's event call replaced) */
static char g_evLog[256]; static uint8_t g_ua[0x200], g_ub[0x200];
static void fire_named(void *e, const char *name)
{
    size_t n = strlen(g_evLog);
    snprintf(g_evLog + n, sizeof g_evLog - n, "%s%s", e == g_ua ? "a" : e == g_ub ? "b" : "?", strstr(name, "begin") ? "+" : "-");
}
static int check_0220(void)
{
    int ok = 1;
    #define TK(what, c) do { int ok_ = (c); printf("  %-74s %s\n", what, ok_ ? "OK" : "FAIL"); if (!ok_) ok = 0; } while (0)
    TK("landing: click on a slope -> the ground at the landing point", tp_land_z(130.0f, 101.0f, 100.0f, 0) == 130.0f && tp_land_z(70.0f, 97.0f, 100.0f, 0) == 70.0f);
    TK("landing: click on a deck 1, 3, 8 m up -> the click's height", tp_land_z(0.0f, 0.0f, 20.0f, 0) == 20.0f && tp_land_z(55.0f, 0.0f, 60.0f, 0) == 60.0f && tp_land_z(0.0f, 0.0f, 160.0f, 0) == 160.0f);
    TK("landing: clamped jump -> always the ground", tp_land_z(0.0f, 50.0f, 900.0f, 1) == 0.0f);
    uint8_t *ua = g_ua, *ub = g_ub; static TpMapNode head, n1, n2, n3; static TpMapNode *headp = &head;
    TpMapNode **keep = g_entMap;
    *(uint32_t *)(ua + ENT_ID) = 7; *(uint32_t *)(ub + ENT_ID) = 9;
    head.isnil = 1; head.parent = &n2; head.left = &n1; head.right = &n3;
    n2.left = &n1; n2.right = &n3; n2.parent = &head; n2.key = 8; n1.key = 7; n3.key = 9; n1.val = ua; n3.val = ub; n2.val = NULL;
    n1.left = n1.right = n3.left = n3.right = &head; n1.parent = n3.parent = &n2;
    g_entMap = &headp;
    TK("alive: both units found by id", tp_alive(ua, 7) && tp_alive(ub, 9));
    TK("alive: id not in the map / id now another unit's / no map yet", !tp_alive(ua, 6) && !tp_alive(ua, 10) && !tp_alive(ua, 9));
    ULONGLONG now = GetTickCount64();
    memset((void *)g_aim, 0, sizeof g_aim); g_evLog[0] = 0;
    g_aim[0].entity = ua; g_aim[0].id = 7; g_aim[0].seen = now; g_aim[1].entity = ub; g_aim[1].id = 9; g_aim[1].seen = now;
    tp_aim_scan();
    TK("aim: both begin", !strcmp(g_evLog, "a+b+"));
    g_evLog[0] = 0; n1.key = 5; n1.val = NULL;                       /* unit a dies and leaves the map; both no longer aimed */
    g_aim[0].seen = g_aim[1].seen = now - TP_AIM_FRESH - 5000;
    tp_aim_scan();
    TK("aim: the dead unit gets no end event, the living one does, both slots free", !strcmp(g_evLog, "b-") && !g_aim[0].entity && !g_aim[1].entity);
    g_evLog[0] = 0; tp_aim_scan();
    TK("aim: nothing more on the next scan", !g_evLog[0]);
    g_entMap = NULL; g_aim[0].entity = ua; g_aim[0].active = 1; g_aim[0].seen = now - TP_AIM_FRESH - 5000; g_evLog[0] = 0;
    tp_aim_scan();
    TK("aim: no entity map found at load -> events as before", !strcmp(g_evLog, "a-"));
    g_entMap = keep;
    return ok;
}

static uint8_t *map_image(uint64_t base, uint32_t size)
{
#ifdef _WIN32
    return (uint8_t *)VirtualAlloc((void *)(uintptr_t)base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    return mmap((void *)base, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
#endif
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: tp_test <call_to_arms.exe>\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *file = malloc(n); if (fread(file, 1, n, f) != (size_t)n) return 2; fclose(f);
    uint32_t pe = *(uint32_t *)(file + 0x3c);
    uint16_t nsec = *(uint16_t *)(file + pe + 6), opt = *(uint16_t *)(file + pe + 20);
    uint64_t base = *(uint64_t *)(file + pe + 24 + 24);
    uint32_t imgsz = *(uint32_t *)(file + pe + 24 + 56);
    g_base = map_image(base, imgsz);
    if (g_base != (uint8_t *)(uintptr_t)base) { printf("mapping at the image base 0x%llX failed\n", (unsigned long long)base); return 1; }
    for (int i = 0; i < nsec; i++) {
        uint8_t *sh = file + pe + 24 + opt + 40 * i;
        uint32_t vs = *(uint32_t *)(sh + 8), va = *(uint32_t *)(sh + 12), rs = *(uint32_t *)(sh + 16), raw = *(uint32_t *)(sh + 20);
        memcpy(g_base + va, file + raw, rs < vs ? rs : vs);
        Sec s = { g_base + va, vs };
        if (!strncmp((char *)sh, ".text", 8)) g_text = s; else if (!strncmp((char *)sh, ".rdata", 8)) g_rdata = s; else if (!strncmp((char *)sh, ".data", 8)) g_data = s; else if (!strncmp((char *)sh, ".pdata", 8)) g_pdata = s;
    }
    printf("%s timestamp %08X\n", argv[1], *(uint32_t *)(file + pe + 8));
    TpFound a = { 0 }, b = { 0 };
    printf("=== pass 1: vanilla exe\n");
    int ok1 = run_finders(&a);
    int facts = ok1 && check_jump_facts();
    int pfacts = ok1 && check_portal_facts();
    printf("=== pass 2: after the DLLs that load before GEM Teleport\n");
    simulate_other_dlls();
    int ok2 = run_finders(&b);
    int same = a.readFloat == b.readFloat && a.give == b.give && a.setPos == b.setPos && a.setSub == b.setSub && a.beg == b.beg;
    int sameAi = a.exec == b.exec && a.tctor == b.tctor && a.tsetg == b.tsetg && a.tdtor == b.tdtor && a.stamp == b.stamp && a.vtInstr == b.vtInstr && a.qoff == b.qoff && a.okAi && b.okAi && a.okParse && b.okParse;
    int chained = b.isap == fake_code() && b.nDmgExec == a.nDmgExec + 1;
    int samePt = a.okPortal && b.okPortal && a.ptPick == b.ptPick && a.ptExit == b.ptExit && a.ptEmit == b.ptEmit && a.ptTagCtor == b.ptTagCtor && a.ptTagDtor == b.ptTagDtor && a.ptHost == b.ptHost;
    printf("pass 2 finds the same engine functions: %s; pre-hooked slots chained: %s; AI jump finders the same in both passes: %s; jump layout facts: %s; portal finders the same: %s; seat layout facts: %s\n",
           same ? "yes" : "NO", chained ? "yes" : "NO", sameAi ? "yes" : "NO", facts ? "yes" : "NO", samePt ? "yes" : "NO", pfacts ? "yes" : "NO");
    printf("=== 0.2.20: landing height, units that are gone\n");
    int t20 = check_0220();
    int ok = ok1 && ok2 && same && chained && sameAi && facts && t20 && samePt && pfacts;
    printf(ok ? "ALL FOUND\n" : "FAILED\n");
    fflush(stdout);
    return !ok;
}
#endif
