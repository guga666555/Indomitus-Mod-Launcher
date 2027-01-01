/* GEM Fauna - conquest: "Resupply" also heals fauna to full health (0.18.0; price and simpler hooks 0.18.1)
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 *
 * What the engine does (read in the 1.069 game exe):
 *   - soldiers: every time the army page of a campaign opens, each living soldier of the army gets full health for free
 *     (the member loop that prepares the squads: "is human" test, then vitality -> RestoreFullHealth). Fauna are
 *     vehicle-class, so that test skips them and they keep their wounds from battle to battle.
 *   - Resupply (a squad, or the whole army) puts a new man in every empty place, refills items and ammo, the building
 *     resources of engineers, fuel, supply zones and broken vehicle components. It never touches health, of anybody.
 *   - the price of a squad is the sum of two functions; each keeps its result in the squad record until the squad is
 *     resupplied or loaded again. Button text, "can it be paid", the payment and the selling value all read them. The
 *     Resupply buttons are grey when the price is 0 or cannot be paid.
 *
 * What this file does:
 *   1. price: the function for men / fuel / resources adds fauna_resupply_heal_cost ammo (1) for every wounded fauna in the
 *      squad - the same for every size and every wound. A wounded squad therefore always has a price above 0, and the
 *      engine itself switches its button on (0.18.0 healed for free and had to do that with two more hooks).
 *   2. heal: after the engine resupplied a squad (so after it was paid), every living fauna in it gets full health, with
 *      the same engine function the soldiers' free heal uses.
 *
 * Game only: the editor and the server have no campaign page (find_resupply answers -1 there). The page belongs to the
 * PC it runs on and the healed units go into the battle with their health, so nothing is sent over the network.
 */

#define RS_FULL_EPS 0.001f           /* below 99.9% of max health = wounded (the veterancy scale rounds) */
#define RS_MAX_MEMBERS 4096
#define RS_LOG_MAX 60

static uint8_t *g_rsSquadSite;                                       /* the one call of the squad resupply */
static uint8_t *g_rsPriceFn;                                         /* price of a squad: men, fuel, resources */
static uint8_t  g_rsKeptFlag, g_rsKeptPrice; static int g_rsAmmoIdx;  /* squad -> "price kept" byte, the kept 4 floats; which of the 4 is ammo */
static uint32_t g_rsMemOff;                                          /* squad -> vector<int32 entity id>, -1 = empty place */
static void *g_rsEntFn, *g_rsRestoreFn;
static int g_wantResupply = 1, g_okResupply, g_rsCost = 1;

static uint8_t *rs_call(uint8_t *p) { return p[0] == 0xE8 && in_text(p + 5 + *(int32_t *)(p + 1)) ? p + 5 + *(int32_t *)(p + 1) : NULL; }

/* 1 = found, 0 = the page is there but not the code expected, -1 = this exe has no campaign page. Needs find_vitality. */
static int find_resupply(void)
{
    if (!find_cstr("main_menu2/dynamic_campaign/resupply_all")) return -1;

    /* the squad resupply: ends with four "mov byte [r14+N],0" (the kept prices of the squad), called from one place */
    static const uint8_t clr[] = { 0x41,0xC6,0x46,0x04,0x00, 0x41,0xC6,0x46,0x18,0x00, 0x41,0xC6,0x46,0x2C,0x00, 0x41,0xC6,0x46,0x40,0x00 };
    uint8_t *end = find_bytes(g_text.p, g_text.n, clr, sizeof clr);
    uint32_t sf = end ? func_of(end) : 0;
    if (!sf || find_bytes(end + 1, g_text.p + g_text.n - end - 1, clr, sizeof clr)) { logf_("resupply: the squad resupply function was not found"); return 0; }
    uint8_t *squadFn = g_base + sf, *site = NULL; int n = calls_to(squadFn, &site, 1);
    if (n != 1) { logf_("resupply: %d callers of the squad resupply exe+0x%llX instead of 1", n, EXE_OFF(squadFn)); return 0; }
    g_rsSquadSite = site;
    /* its member loop: mov rcx,[r14+M] ... mov rax,[r14+M+8] ... cmp dword [rcx+r9*4],-1 */
    g_rsMemOff = 0; g_rsEntFn = NULL;
    for (uint8_t *p = squadFn; p < end && !g_rsMemOff; p++) {
        if (p[0] != 0x49 || p[1] != 0x8B || p[2] != 0x8E) continue;
        uint32_t m = *(uint32_t *)(p + 3); int e2 = 0, idx = 0;
        for (uint8_t *q = p + 7; q < p + 0x34; q++) {
            if (q[0] == 0x49 && q[1] == 0x8B && q[2] == 0x86 && *(uint32_t *)(q + 3) == m + 8) e2 = 1;
            if (q[0] == 0x42 && q[1] == 0x83 && q[2] == 0x3C && q[3] == 0x89 && q[4] == 0xFF) idx = 1;
        }
        if (e2 && idx) g_rsMemOff = m;
    }
    /* id -> entity: call ; mov r15,rax ; test rax,rax ; je ; test byte [rax+0x30],2 (alive) */
    for (uint8_t *p = squadFn; p < end && !g_rsEntFn; p++)
        if (p[0] == 0xE8 && !memcmp(p + 5, "\x4C\x8B\xF8\x48\x85\xC0\x74", 7) && p[13] == 0xF6 && p[14] == 0x40 && p[15] == ENT_FLAGS && p[16] == 2) g_rsEntFn = rs_call(p);
    if (!g_rsMemOff || g_rsMemOff > 0x400 || !g_rsEntFn) { logf_("resupply: the member loop of the squad resupply exe+0x%llX was not recognised", EXE_OFF(squadFn)); return 0; }

    /* the soldiers' free heal: vit = [[entity+ACTOR]+VIT] ; test rcx,rcx ; je +5 ; call RestoreFullHealth. That function
       starts by reading the same max field GetMaxHealth reads. */
    uint32_t maxOff = 0;
    for (const uint8_t *p = (const uint8_t *)g_getMaxHealth; p && p < (const uint8_t *)g_getMaxHealth + 0x10; p++)
        if (p[0] == 0xF3 && p[1] == 0x0F && p[2] == 0x10 && p[3] == 0x89) { maxOff = *(const uint32_t *)(p + 4); break; }
    uint8_t *rest = NULL, *restSite = NULL; int nr = 0;
    for (uint8_t *p = g_text.p; maxOff && p + 0x20 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B || (p[2] & 0xF8) != 0x80 || *(uint32_t *)(p + 3) != g_actorOff) continue;      /* mov rax,[r64+ACTOR] */
        if (p[7] != 0x48 || p[8] != 0x8B || p[9] != 0x48 || p[10] != g_vitOff || memcmp(p + 11, "\x48\x85\xC9\x74\x05", 5)) continue;
        uint8_t *t = rs_call(p + 16);
        if (!t || memcmp(t, "\x40\x53\x48\x83\xEC\x20\xF3\x0F\x10\x89", 10) || *(uint32_t *)(t + 10) != maxOff) continue;
        rest = t; restSite = p; nr++;
    }
    if (nr != 1) { logf_("resupply: the engine's full heal was not recognised (%d candidates)", nr); return 0; }
    g_rsRestoreFn = rest;

    /* the price function that knows "supply_zone": f(float out[4], squad) starts with cmp byte [rdx+KEPT],0 ; ... movups
       xmm0,[rdx+PRICE] and ends with movups [rbx+PRICE],xmm0 ; mov byte [rbx+KEPT],1. KEPT is one of the bytes the
       resupply clears. */
    uint8_t *zone = find_cstr("supply_zone"); int np = 0; g_rsPriceFn = NULL;
    for (int k = 0; zone && k < 16; k++) {
        uint8_t *lea = find_lea_to(zone, k); if (!lea) break;
        uint32_t pf = func_of(lea); if (!pf || pf == sf) continue;
        uint8_t *fn = g_base + pf, *c = NULL;
        for (uint8_t *p = fn; p < fn + 0x20 && !c; p++) if (p[0] == 0x80 && p[1] == 0x7A && p[3] == 0) c = p;
        if (!c) continue;
        uint8_t kept = c[2], price = 0;
        for (uint8_t *p = c; p < c + 0x20 && !price; p++) if (p[0] == 0x0F && p[1] == 0x10 && p[2] == 0x42) price = p[3];
        const uint8_t store[] = { 0x0F, 0x11, 0x43, price, 0xC6, 0x43, kept, 0x01 };
        uint8_t *st = price ? find_bytes(lea, 0x400, store, sizeof store) : NULL;
        if (!st || func_of(st) != pf || (kept != clr[3] && kept != clr[8] && kept != clr[13])) continue;
        if (fn != g_rsPriceFn) np++;
        g_rsPriceFn = fn; g_rsKeptFlag = kept; g_rsKeptPrice = price;
    }
    if (np != 1 || !prologue_len(g_rsPriceFn)) { logf_("resupply: the squad price was not recognised (%d candidates, entry %d)", np, np == 1 ? prologue_len(g_rsPriceFn) : 0); return 0; }
    /* which of the 4 floats is ammo: the button text prints it right before "%ap%" (movss xmm1,[rdi+4*i]) */
    uint8_t *ap = find_cstr("%ap%"), *al = ap ? find_lea_to(ap, 0) : NULL; g_rsAmmoIdx = -1;
    for (uint8_t *p = al ? al - 5 : NULL; p && p > al - 0x140 && g_rsAmmoIdx < 0; p--)
        if (p[0] == 0xF3 && p[1] == 0x0F && p[2] == 0x10 && p[3] == 0x4F && p[4] <= 12 && !(p[4] & 3)) g_rsAmmoIdx = p[4] / 4;
    if (g_rsAmmoIdx < 0) { logf_("resupply: the ammo part of a price was not recognised"); return 0; }

    logf_("resupply: squad resupply exe+0x%llX (called at exe+0x%llX), members +0x%X, id -> entity exe+0x%llX, full heal exe+0x%llX (the soldiers' free heal calls it at exe+0x%llX)",
          EXE_OFF(squadFn), EXE_OFF(g_rsSquadSite), g_rsMemOff, EXE_OFF(g_rsEntFn), EXE_OFF(rest), EXE_OFF(restSite));
    logf_("resupply: squad price exe+0x%llX (kept: flag +0x%X, price +0x%X, ammo = part %d)", EXE_OFF(g_rsPriceFn), g_rsKeptFlag, g_rsKeptPrice, g_rsAmmoIdx);
    return 1;
}

#ifndef FX_TEST
typedef void     (*RsSquadFn)(uint8_t *squad);
typedef float   *(*RsPriceFn)(float *out, uint8_t *squad);
typedef uint8_t *(*RsEntFn)(const int32_t *id);
typedef void     (*RsRestoreFn)(void *vit);
static RsSquadFn g_rsSquadOrig;
static RsPriceFn g_rsPriceOrig;
static int g_rsLogged;

/* how many wounded fauna a squad has; heal = give them full health. *low = the lowest health seen, in percent */
static int rs_squad_fauna(const uint8_t *squad, int heal, float *low, int *total)
{
    const int32_t *id = *(const int32_t *const *)(squad + g_rsMemOff), *end = *(const int32_t *const *)(squad + g_rsMemOff + 8);
    int n = 0, all = 0; float lo = 100.f;
    if (id && end > id && end - id <= RS_MAX_MEMBERS)
        for (; id < end; id++) {
            if (*id == -1) continue;
            uint8_t *e = ((RsEntFn)g_rsEntFn)(id);
            if (!is_fauna(e)) continue;                              /* alive, not human, the fauna prop */
            void *vit = entity_vitality(e);
            if (!vit) continue;
            float cur = g_getHealth(vit), max = g_getMaxHealth(vit);
            all++;
            if (!(cur > 0.f) || !(max - cur > max * RS_FULL_EPS)) continue;
            n++;
            if (cur * 100.f / max < lo) lo = cur * 100.f / max;
            if (heal) ((RsRestoreFn)g_rsRestoreFn)(vit);
        }
    if (low) *low = lo;
    if (total) *total = all;
    return n;
}

/* the engine's price + the heal. A price the engine kept already holds the heal: it is added once, when it is worked out */
static float *fx_rs_price(float *out, uint8_t *squad)
{
    int kept = squad[g_rsKeptFlag];
    float *r = g_rsPriceOrig(out, squad);
    int n = kept ? 0 : rs_squad_fauna(squad, 0, NULL, NULL);
    if (n) {
        out[g_rsAmmoIdx] += (float)(n * g_rsCost);
        if (squad[g_rsKeptFlag]) ((float *)(squad + g_rsKeptPrice))[g_rsAmmoIdx] += (float)(n * g_rsCost);
    }
    return r;
}

static void fx_rs_squad(uint8_t *squad)
{
    g_rsSquadOrig(squad);                                            /* the engine first: dead members are replaced here */
    float low; int total, n = rs_squad_fauna(squad, 1, &low, &total);
    if (n && g_rsLogged < RS_LOG_MAX) {
        g_rsLogged++;
        logf_("resupply: squad %d: %d of %d fauna healed to full health for %d ammo (the lowest was at %.0f%%)%s", *(const int32_t *)squad, n, total, n * g_rsCost, (double)low,
              g_rsLogged == RS_LOG_MAX ? " - further ones are not logged" : "");
    }
}

/* a price hook that does not go in leaves the heal on, for free (its button is then grey when there is nothing else to pay) */
static int install_resupply(void)
{
    if (!redirect_call(g_rsSquadSite, (void *)fx_rs_squad, (void **)&g_rsSquadOrig, "resupply (squad)")) return 0;
    if (install_jmp5(g_rsPriceFn, (void *)fx_rs_price, (void **)&g_rsPriceOrig, "resupply (price)")) return 1;
    g_rsCost = 0;
    return 1;
}
#endif /* FX_TEST */
