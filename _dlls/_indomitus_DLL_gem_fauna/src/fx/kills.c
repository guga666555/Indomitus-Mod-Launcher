/* GEM Fauna - small fauna count as infantry kills, not vehicle kills (0.15.0)
 * Part of the unity build: #included by gem_fauna.c after dodge.c (it uses def_size_info / def_props).
 *
 * Fauna are vehicle-class units, so every fauna a soldier kills is booked as a vehicle kill. Two places in the engine
 * split a kill into "man" and "vehicle", both by the victim's class bits ([victim+0x30]: bit 4 = vehicle, bit 2 = human):
 *
 *   1. the kill credit of Actor (vtable +0x1F8; eActor and eHuman share the same code), called on the killer with the
 *      dead unit. It bumps the killer's own counters - [[killer+COUNTS]+8] for a vehicle, +4 for a man (the two numbers
 *      the kill-counter UI shows) - raises the counter event, and then hands the kill to the experience award
 *      (vtable +0x200) with a fixed amount: man 1, def props "cannon" 10, props "tank" 15, any other vehicle 5. The
 *      award adds it to [[killer+COUNTS]+0xC], the veterancy experience (for a vehicle killer, split among its crew).
 *   2. Scene::Stats::eCasualtyProcessor slot 4 (the multiplayer statistics): on a destroy event it picks the block of
 *      counters to bump by the same bits - the record's man block at +0x0C, the vehicle block at +0x30 (each: kills,
 *      ally kills, own, losses, and one per damage kind) - and then counts kill / ally kill / loss from the player
 *      bytes. This is what the multiplayer tabs show.
 *
 * Both are hooked. For a fauna whose def has {props "fauna_size<N>"} with N <= fauna_kill_as_man_max_size the engine
 * sees, for that one call, a stand-in unit whose class bits say "human" (and, for the statistics, carrying the real
 * victim's player byte): the engine itself then books the man counters, the man experience and the man block, and
 * everything else about the kill (who gets credited, the kill log, the events) stays the engine's. Nothing else of the
 * victim is read on either path (the credit reads the class bits only, the award the same bits, the statistics the bits
 * and the player byte), so no engine state is changed and the real unit is never touched.
 *
 * Fauna with a bigger size prop, fauna without one and every real vehicle keep the engine's answer.
 * Simulation and statistics: the answer comes from the def's props, so every machine of a network game decides the same.
 */

typedef void (*CreditKillFn)(void *self, void *victim);
typedef uint8_t (*CasualtyFn)(void *self, void *evt);

static uint8_t *g_creditFn;                 /* Actor's kill credit (entry; hooked with a 5-byte jmp) */
static CreditKillFn g_creditOrig;
static uint32_t g_killCountsOff;            /* [unit+this] = the kill counters block (man +4, vehicle +8, experience +0xC) */
static void **g_casVt;                      /* eCasualtyProcessor vtable */
static CasualtyFn g_casOrig;
static uint32_t g_casEntOff;                /* the destroyed unit inside the destroy event */
static uint32_t g_casPlayerOff;             /* [unit+this] = player byte (0xDA8) */
static int g_okCreditFind, g_okCasFind, g_okKillMan, g_okKillStats;
static int g_wantKillMan = 1, g_killManMaxSize = 3;
#define CAS_SLOT        4
#define CAS_EVT_DESTROY 3
#define KILL_FAKE_SIZE  0xE00               /* the stand-in unit: must hold the class bits and the player byte */

/* ---- finders (also built into the offline check) */

/* The kill credit, by its two counter bumps:
     test al,8 ; je + ; mov rax,[rcx+COUNTS] ; inc dword [rax+8] ; jmp + ; test al,4 ; je + ; mov rax,[rcx+COUNTS] ; inc dword [rax+4]
   The same code is in two vtables (eActor, eHuman), so the function itself is hooked, not a slot. */
static int find_kill_credit(void)
{
    uint8_t *hit = NULL; int n = 0;
    for (uint8_t *p = g_text.p; p + 30 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0xA8 || p[1] != 0x08 || p[2] != 0x74) continue;
        if (p[4] != 0x48 || p[5] != 0x8B || p[6] != 0x81) continue;                   /* mov rax,[rcx+disp32] */
        if (p[11] != 0xFF || p[12] != 0x40 || p[13] != 0x08 || p[14] != 0xEB) continue;
        if (p[16] != 0xA8 || p[17] != 0x04 || p[18] != 0x74) continue;
        if (p[20] != 0x48 || p[21] != 0x8B || p[22] != 0x81) continue;
        if (p[27] != 0xFF || p[28] != 0x40 || p[29] != 0x04) continue;
        if (*(uint32_t *)(p + 7) != *(uint32_t *)(p + 23)) continue;                  /* the same counters block both times */
        if (!n++) hit = p;
    }
    if (n != 1) { logf_("kill as man: the kill counters were not found (%d candidates)", n); return 0; }
    uint32_t f = func_of(hit);
    if (!f) { logf_("kill as man: the kill credit has no unwind entry (counter bump @ exe+0x%llX)", EXE_OFF(hit)); return 0; }
    uint8_t *fn = g_base + f;
    if (hit - fn > 0x40) { logf_("kill as man: the counter bump sits 0x%llX into exe+0x%X - not the kill credit", (unsigned long long)(hit - fn), f); return 0; }
    if (!prologue_len(fn)) {
        char got[64] = ""; for (int i = 0; i < 12; i++) snprintf(got + 3 * i, sizeof got - 3 * i, "%02X ", fn[i]);
        logf_("kill as man: the kill credit's prologue (exe+0x%X: %s) cannot be relocated", f, got); return 0;
    }
    g_creditFn = fn; g_killCountsOff = *(uint32_t *)(hit + 7);
    logf_("kill as man: kill credit exe+0x%X (counters [unit+0x%X]: man +4, vehicle +8, experience +0xC; bump @ exe+0x%llX)",
          f, g_killCountsOff, EXE_OFF(hit));
    return 1;
}

/* The multiplayer casualty statistics: eCasualtyProcessor slot 4. Checks the destroy branch (mov eax,[rdx]; cmp eax,3;
   jne; mov r64,[rdx+OFF] = the dead unit), the two counter blocks (vehicle 0x30 / man 0x0C) and the player byte. */
static int find_kill_stats(void)
{
    void **vt = find_vtable_rtti(".?AVeCasualtyProcessor@Stats@Scene@@");
    if (!vt) { logf_("kill as man: the multiplayer casualty statistics class was not found"); return 0; }
    uint8_t *f = (uint8_t *)vt[CAS_SLOT];
    if (!is_code(f)) { logf_("kill as man: casualty statistics vtable exe+0x%llX slot %d is not engine code", EXE_OFF(vt), CAS_SLOT); return 0; }
    uint32_t entOff = 0;
    for (uint8_t *q = f, *end = f + 0x60; q < end; q++) {
        if (q[0] != 0x8B || q[1] != 0x02) continue;                                   /* mov eax,[rdx] - the event kind */
        for (uint8_t *r = q; r < end; r++) {
            if (r[0] == 0x83 && r[1] == 0xF8 && r[2] == CAS_EVT_DESTROY) {
                for (uint8_t *s = r; s < end; s++)
                    if (s[0] == 0x48 && s[1] == 0x8B && (s[2] & 0xC7) == 0x42) { entOff = s[3]; break; }   /* mov r64,[rdx+disp8] */
                break;
            }
        }
        break;
    }
    if (!entOff) { logf_("kill as man: the destroy branch of the casualty statistics (exe+0x%llX) is not the code expected", EXE_OFF(f)); return 0; }
    uint8_t *blk = NULL;
    for (uint8_t *q = f; q < f + 0x200; q++) {
        if (q[0] != 0xA8 || q[1] != 0x08 || q[2] != 0x74 || q[3] != 0x07) continue;    /* test al,8 ; je +7 */
        if ((q[4] & 0xF8) != 0xB8 || *(uint32_t *)(q + 5) != 0x30) continue;           /* mov r32,0x30 - vehicle block */
        if (q[9] != 0xEB || q[10] != 0x0D || q[11] != 0xA8 || q[12] != 0x04) continue; /* jmp ; test al,4 */
        uint8_t *r = q + 13;
        if (r[0] == 0x74) r += 2; else if (r[0] == 0x0F && r[1] == 0x84) r += 6; else continue;
        if ((r[0] & 0xF8) != 0xB8 || *(uint32_t *)(r + 1) != 0x0C) continue;           /* mov r32,0xC - man block */
        blk = q; break;
    }
    if (!blk) { logf_("kill as man: the man / vehicle counter blocks of the casualty statistics (exe+0x%llX) were not found", EXE_OFF(f)); return 0; }
    uint32_t plOff = 0;
    for (uint8_t *q = blk; q < blk + 0x60; q++)
        if (q[0] == 0x0F && q[1] == 0xB6 && (q[2] >> 6) == 2 && (q[2] & 7) != 4) { plOff = *(uint32_t *)(q + 3); break; }
    if (plOff < 0x100 || plOff + 8 > KILL_FAKE_SIZE) {
        logf_("kill as man: the victim's player byte in the casualty statistics was not found (0x%X)", plOff); return 0;
    }
    g_casVt = vt; g_casEntOff = entOff; g_casPlayerOff = plOff;
    logf_("kill as man: multiplayer casualty statistics exe+0x%llX (vtable exe+0x%llX slot %d; destroyed unit [event+0x%X], player [unit+0x%X]; blocks: man +0xC, vehicle +0x30)",
          EXE_OFF(f), EXE_OFF(vt), CAS_SLOT, entOff, plOff);
    return 1;
}

#ifndef FX_TEST
/* A fauna small enough to be booked as infantry. Read from the def's props only (no engine state, same answer on every
   peer). is_fauna is not used: the victim is being destroyed, and only its class bits matter here. */
static int kill_counts_as_man(const uint8_t *e)
{
    if (!g_okFauna || !e) return 0;
    if (!(e[ENT_FLAGS] & 8) || (e[ENT_FLAGS] & 4)) return 0;                          /* vehicle class, never a human */
    if (!def_has_prop(e, TAG_ID(g_tagFaunaBuf))) return 0;
    int s, nv, tk; def_size_info(e, &s, &nv, &tk);
    return s && s <= g_killManMaxSize;
}
/* the stand-in unit the engine books instead of the fauna: its class bits say human, its player byte is the real one */
static void kill_fake_unit(uint8_t *fake, const uint8_t *e, uint32_t playerOff)
{
    memset(fake, 0, KILL_FAKE_SIZE);
    fake[ENT_FLAGS] = (uint8_t)((e[ENT_FLAGS] & ~0x08u) | 0x04u);
    if (playerOff) fake[playerOff] = e[playerOff];
}

/* 1. the kill credit: man counter and man experience instead of the vehicle ones */
static void fx_credit_kill(void *self, void *victim)
{
    const uint8_t *v = (const uint8_t *)victim;
    if (!self || !v || !g_okKillMan || !kill_counts_as_man(v)) { g_creditOrig(self, victim); return; }
    uint8_t fake[KILL_FAKE_SIZE];
    kill_fake_unit(fake, v, 0);
    static int logged;
    if (logged < 8) { logged++; logf_("kill as man: %p killed fauna %p - man kill counter and man experience", self, v); }
    g_creditOrig(self, fake);
}

/* 2. the multiplayer statistics: the man block instead of the vehicle block */
static uint8_t fx_casualty(void *self, void *evt)
{
    if (!evt || !g_okKillStats || *(const uint32_t *)evt != CAS_EVT_DESTROY) return g_casOrig(self, evt);
    const uint8_t **slot = (const uint8_t **)((uint8_t *)evt + g_casEntOff);
    const uint8_t *v = *slot;
    if (!v || !kill_counts_as_man(v)) return g_casOrig(self, evt);
    uint8_t fake[KILL_FAKE_SIZE];
    kill_fake_unit(fake, v, g_casPlayerOff);
    static int logged;
    if (logged < 8) { logged++; logf_("kill as man: fauna %p counted as infantry in the multiplayer statistics", v); }
    *slot = fake;
    uint8_t r = g_casOrig(self, evt);
    *slot = v;
    return r;
}

static int install_kill_credit(void)
{
    if (!g_tagCtorCStr) { logf_("kill as man: no tag constructor"); return 0; }
    size_tags_init();
    return install_jmp5(g_creditFn, (void *)fx_credit_kill, (void **)&g_creditOrig, "kill as man (kill credit)");
}
static int install_kill_stats(void)
{
    if (!g_tagCtorCStr) { logf_("kill as man: no tag constructor"); return 0; }
    size_tags_init();
    if (!vt_hook(g_casVt, CAS_SLOT, (void *)fx_casualty, (void **)&g_casOrig)) { logf_("kill as man: the casualty statistics vtable slot could not be written"); return 0; }
    return 1;
}
#endif /* FX_TEST */
