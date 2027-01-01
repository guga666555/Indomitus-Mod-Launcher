/* GEM Melta 0.1.14: kill credit. Before a victim's band event, the firer is written into the victim's "who hit me last"
 * record (eActor / eHuman vtable slot 46, the step every contact takes); the script's delayed health damage reads it, so a
 * kill by the cone counts for the firer (kills, veterancy, Kill Reward, unit history).
 * Finders ported from GEM SpawnOwner 0.1.1 (_tools\gem_spawnowner\src, same engine facts, rva game / editor / server 1.069):
 *   record ctor 0xA74760 / 0x8F4460 / 0x8857D0, fill from an actor 0xA74290 / 0x8F4740 / 0x885300 (found through SourceOf),
 *   player relation 0xA65410 / 0x8E55F0 / 0x876620 (2 = same or allied), slot 46 = add rcx,11E0h ; jmp.
 * A friend of the firer gets NO record: script health damage from a friendly source is refused outside network games with
 * friendly fire, and the cone is meant to burn everyone. His damage stays unowned, as before 0.1.14. */
#define MK_MS __attribute__((ms_abi))
#define MK_SLOT_LAST 46
#define MK_REC_SIZE  0xC0
#define MK_NPLAYERS  0x12
#define MK_REC_PLAYER 0x10                   /* 0xFF = none: the engine's check lets a source with no player through */
#define MK_REC_CAUSE 0xB0                    /* 1 bullet 2 blast 3 blow 4 crush 5 fire; the slot copies it with the record (exe+0xA74840) */
#define MK_CAUSE_FIRE 5                      /* what the engine itself writes for a burning source, with no weapon set */
typedef MK_MS uint8_t *(*mk_ctor_fn)(uint8_t *rec);
typedef MK_MS void     (*mk_fill_fn)(uint8_t *rec, const uint8_t *actor);
typedef MK_MS uint64_t (*mk_last_fn)(uint8_t *victim, uint8_t *rec);
typedef MK_MS int      (*mk_rel_fn)(const uint8_t *pa, const uint8_t *pb);
typedef MK_MS char     (*mk_may_fn)(const uint8_t *pl, const uint8_t *victim);     /* 0 = the engine refuses this player's script damage on it (own side, friendlyFire off) */
static mk_ctor_fn mk_ctor; static mk_fill_fn mk_fill; static mk_rel_fn mk_rel; static mk_may_fn mk_may;
static void **mk_vt[2];                         /* eActor, eHuman */
static uint8_t mk_rec[MK_REC_SIZE] __attribute__((aligned(16))); static int mk_recInit;
static unsigned mk_given, mk_friend, mk_skipped;

typedef struct { uint8_t *base; uint32_t size; uint8_t *lo, *hi, *pd, *pde; uint64_t pref; } mk_img;
static uint32_t mk_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *mk_calltgt(uint8_t *p) { return p + 5 + (int32_t)mk_rd32(p + 1); }
static int mk_open(mk_img *im, uint8_t *base)
{
    uint8_t *nt = base + mk_rd32(base + 0x3C);
    if (mk_rd32(nt) != 0x4550) return 0;
    memset(im, 0, sizeof *im);
    im->base = base; im->size = mk_rd32(nt + 0x18 + 0x38); memcpy(&im->pref, nt + 0x18 + 0x18, 8);
    im->pd = base + mk_rd32(nt + 0x18 + 0x88); im->pde = im->pd + mk_rd32(nt + 0x18 + 0x8C);
    int n = nt[6] | nt[7] << 8; uint8_t *s = nt + 0x18 + (nt[0x14] | nt[0x15] << 8);
    for (int i = 0; i < n; i++, s += 40)
        if (!memcmp(s, ".text\0", 6)) { im->lo = base + mk_rd32(s + 12); im->hi = im->lo + mk_rd32(s + 8); }
    return im->lo != NULL;
}
static int mk_in_text(mk_img *im, const uint8_t *p) { return p >= im->lo && p < im->hi; }
static uint8_t *mk_func_end(mk_img *im, uint8_t *f)
{
    uint32_t want = (uint32_t)(f - im->base), end = 0;
    for (uint8_t *p = im->pd; p + 12 <= im->pde; p += 12) {
        uint32_t b = mk_rd32(p), e = mk_rd32(p + 4), u = mk_rd32(p + 8);
        if (!b || b < want) continue;
        if (b == want) { end = e; continue; }
        if (!end || b != end) break;
        const uint8_t *ui = im->base + u;
        if (!((ui[0] >> 3) & 4)) break;
        end = e;
    }
    return end ? im->base + end : NULL;
}
static void **mk_vtable(mk_img *im, const char *name)
{
    size_t n = strlen(name) + 1; uint8_t *td = NULL, *end = im->base + im->size;
    for (uint8_t *p = im->hi; p + n <= end; p++) if (*p == '.' && !memcmp(p, name, n)) { td = p - 0x10; break; }
    if (!td) return NULL;
    uint32_t tdr = (uint32_t)(td - im->base);
    uint8_t *lo = (uint8_t *)(((uintptr_t)im->hi + 0xFFF) & ~(uintptr_t)0xFFF);
    for (uint8_t *p = lo; p + 24 <= end; p += 4) {
        const uint32_t *c = (const uint32_t *)p;
        if (c[0] != 1 || c[1] || c[3] != tdr || c[5] != (uint32_t)(p - im->base)) continue;
        uint64_t v1 = (uint64_t)(uintptr_t)p, v2 = (uint64_t)(p - im->base) + im->pref;
        for (uint8_t *q = lo; q + 16 <= end; q += 8) if (*(uint64_t *)q == v1 || *(uint64_t *)q == v2) return (void **)(q + 8);
    }
    return NULL;
}
static uint8_t *mk_next_call(uint8_t *p, uint8_t *end) { for (; p + 5 <= end; p++) if (*p == 0xE8) return p; return NULL; }

/* NULL = found; else why not. Nothing is patched: the dll only calls what it finds. */
static const char *mk_find(uint8_t *base)
{
    static const char *const CN[2] = { ".?AVeActor@@", ".?AVeHuman@@" };
    mk_img im; int n = 0; uint8_t *fill = NULL, *ctor = NULL, *rel = NULL;
    mk_ctor = NULL; mk_fill = NULL; mk_rel = NULL; mk_vt[0] = mk_vt[1] = NULL;
    if (!mk_open(&im, base)) return "no .text section";
    void **vt[2];
    for (int i = 0; i < 2; i++) if (!(vt[i] = mk_vtable(&im, CN[i]))) return "unit vtable not found";
    /* SourceOf: ext block +0x578, item +0x88, record +0xA8, then the actor test and the call of fill */
    static const uint8_t E1[] = { 0x48, 0x8B, 0x82, 0x78, 0x05, 0x00, 0x00 }, IT[] = { 0x48, 0x83, 0xB8, 0x88, 0x00, 0x00, 0x00, 0x00 },
                         RC[] = { 0x48, 0x8D, 0x90, 0xA8, 0x00, 0x00, 0x00 };
    for (uint8_t *p = im.lo + 0x40; p + 0x40 < im.hi; p++) {
        if (memcmp(p, E1, sizeof E1)) continue;
        uint8_t *f = NULL;
        for (uint8_t *q = p; q > p - 0x30 && q > im.lo + 1; q--) if (!((q - im.base) & 15) && mk_func_end(&im, q)) { f = q; break; }   /* by the unwind table: another dll may have hooked its first bytes */
        uint8_t *fe = f ? mk_func_end(&im, f) : NULL;
        if (!fe || fe - f > 0x200) continue;
        uint8_t *it = NULL, *rc = NULL, *ac = NULL, *c;
        for (uint8_t *q = p; q + 8 < fe; q++) {
            if (!it && !memcmp(q, IT, sizeof IT)) it = q;
            if (!rc && !memcmp(q, RC, sizeof RC)) rc = q;
            if (!ac && q[0] == 0xF6 && q[1] == 0x43 && q[2] == 0x30 && q[3] == 0x02) ac = q;
        }
        if (!it || !rc || !ac) continue;
        if (!(c = mk_next_call(ac + 4, fe)) || c - ac > 32) continue;
        uint8_t *fl = mk_calltgt(c);
        if (!mk_in_text(&im, fl)) continue;
        n++; fill = fl;
    }
    if (n != 1) return n ? "damage source lookup not unique" : "damage source lookup not found";
    static const uint8_t PL[] = { 0x0F, 0xB6, 0x87, 0xA8, 0x0D, 0x00, 0x00, 0x88, 0x43, 0x10 };
    n = 0; for (uint8_t *p = fill; p < fill + 0x40; p++) if (!memcmp(p, PL, sizeof PL)) n = 1;
    if (!n) return "damage source fill not recognised";
    static const uint8_t CF[] = { 0xC6, 0x41, 0x10, 0xFF }, CP[] = { 0x48, 0xC7, 0x83, 0x98, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00 };
    for (uint8_t *p = im.lo + 0x40; p + 0x60 < im.hi && !ctor; p++) {
        if (memcmp(p, CF, sizeof CF)) continue;
        for (uint8_t *q = p; q < p + 0x40; q++) if (!memcmp(q, CP, sizeof CP)) {
            uint8_t *f = (uint8_t *)((uintptr_t)p - ((uintptr_t)(p - im.base) & 15));
            for (; f > p - 0x30; f -= 16) if (f[-1] == 0xCC && f[0] == 0x48 && f[1] == 0x89 && f[2] == 0x5C) { ctor = f; break; }
            break;
        }
    }
    if (!ctor) return "damage source ctor not found";
    static const uint8_t RL[] = { 0x0F, 0xB6, 0x01, 0x44, 0x0F, 0xB6, 0x02, 0x41, 0x3A, 0xC0, 0x75, 0x06, 0xB8, 0x02, 0x00, 0x00, 0x00, 0xC3 };
    n = 0; for (uint8_t *p = im.lo; p + sizeof RL < im.hi; p++) if (*p == 0x0F && !memcmp(p, RL, sizeof RL)) { n++; rel = p; }
    if (n != 1) return "player relation call not found once";
    static const uint8_t MY[] = { 0x48, 0x85, 0xD2, 0x0F, 0x84 }, MY2[] = { 0xF7, 0x82, 0xC0, 0x01, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00 };
    uint8_t *may = NULL; n = 0;
    for (uint8_t *p = rel; p < rel + 0x400 && p + 0x20 < im.hi; p++) if (!memcmp(p, MY, sizeof MY) && !memcmp(p + 9, MY2, sizeof MY2)) { n++; may = p; }
    if (n != 1) return "friendly fire check not found once";
    mk_may = (mk_may_fn)may;
    mk_ctor = (mk_ctor_fn)ctor; mk_fill = (mk_fill_fn)fill; mk_rel = (mk_rel_fn)rel; mk_vt[0] = vt[0]; mk_vt[1] = vt[1];
    return NULL;
}

/* the firer into the victim's "who hit me last". Both are engine objects the caller has just checked (actor list). */
static void mk_credit(const uint8_t *firer, const uint8_t *victim, uint32_t plOff)
{
    uint8_t fk = 0, fp = 0xFF, vp = 0xFF; void **vt = NULL;
    if (!mk_fill || !firer || !victim || firer == victim) return;
    if (!rd_mem(firer + 0x30, &fk, 1) || !(fk & 2) || !rd_mem(firer + plOff, &fp, 1) || !rd_mem(victim + plOff, &vp, 1) ||
        !rd_mem(victim, &vt, 8) || (vt != mk_vt[0] && vt != mk_vt[1]) || fp >= MK_NPLAYERS || vp >= MK_NPLAYERS) { mk_skipped++; return; }
    int own = !mk_may(&fp, victim);                             /* 0.1.16: own side with friendlyFire off = the firer without his player, so the damage still lands */
    if (!mk_recInit) { mk_ctor(mk_rec); mk_recInit = 1; }
    mk_fill(mk_rec, firer);
    if (own) { mk_rec[MK_REC_PLAYER] = 0xFF; mk_friend++; }
    { uint32_t cause = MK_CAUSE_FIRE; memcpy(mk_rec + MK_REC_CAUSE, &cause, 4); }      /* cause 0 = "no attacker": script damage (exe+0xA748A0) reads the record only when [victim+0x1290] = its cause is set */
    ((mk_last_fn)vt[MK_SLOT_LAST])((uint8_t *)victim, mk_rec);
    mk_fill(mk_rec, NULL);                                      /* empty again: no reference to the firer stays here */
    mk_given++;
}
