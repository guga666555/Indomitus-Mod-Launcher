/* GEM Fauna - fauna identification
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 * A fauna unit = alive entity whose def carries the fauna prop (ini fauna_prop). Also the def-props walk and the
 * entity -> vitality (health) helper.
 */

#ifndef FX_TEST
static int g_okFauna;
static char g_faunaProp[64] = "fauna_main";
static __attribute__((aligned(16))) uint8_t g_tagFaunaBuf[0x80];   /* Tag built from g_faunaProp (only its id is compared) */
#define TAG_ID(t) (*(const uint64_t *)(t))

/* the def props of an entity ({props "a" "b" ...}: a vector of Tags); 0 if none or the vector looks wrong */
static int def_props(const uint8_t *e, const uint8_t **b, const uint8_t **en)
{
    if (!e || !g_propBegOff) return 0;
    const uint8_t *def = *(const uint8_t *const *)(e + g_entDefOff);
    if (!def) return 0;
    *b = *(const uint8_t *const *)(def + g_propBegOff); *en = *(const uint8_t *const *)(def + g_propEndOff);
    return *b && *en >= *b && *en - *b <= TAG_SIZE * 512;
}

static int def_has_prop(const uint8_t *e, uint64_t id)
{
    const uint8_t *b, *en;
    if (!def_props(e, &b, &en)) return 0;
    for (; b + TAG_SIZE <= en; b += TAG_SIZE) if (TAG_ID(b) == id) return 1;
    return 0;
}
/* 0.14.9: what a cached answer about a def was read from. Defs are freed and loaded again between battles, so another unit's
   def can come to lie at a cached address: an answer counts only while the props vector is still the same one (both ends, its
   first and its last tag). */
typedef struct { const uint8_t *b, *en; uint64_t first, last; } PropSig;
static PropSig prop_sig(const uint8_t *def)
{
    PropSig s = { 0, 0, 0, 0 };
    if (!g_propBegOff) return s;
    s.b = *(const uint8_t *const *)(def + g_propBegOff); s.en = *(const uint8_t *const *)(def + g_propEndOff);
    if (s.b && s.en >= s.b + TAG_SIZE && s.en - s.b <= TAG_SIZE * 512) { s.first = TAG_ID(s.b); s.last = TAG_ID(s.en - TAG_SIZE); }
    return s;
}
static int sig_same(const PropSig *a, const PropSig *b) { return a->b == b->b && a->en == b->en && a->first == b->first && a->last == b->last; }
/* is_fauna is on hot paths (every chassis speed call, panel refreshes): the answer per def is cached - a def's props
   never change after load. Small direct-mapped cache; a miss walks the props once. The engine and the window thread both
   ask: the def is cleared before and written after the answer. */
#define FAUNA_CACHE_N 64
static struct { const void *volatile def; PropSig sig; volatile int yes; } g_faunaCache[FAUNA_CACHE_N];
static int is_fauna(const uint8_t *e)
{
    if (!g_okFauna || !e || !(e[ENT_FLAGS] & 2) || (e[ENT_FLAGS] & 4)) return 0;      /* humans are never fauna */
    const void *def = *(const void *const *)(e + g_entDefOff);
    if (!def) return 0;
    unsigned h = (unsigned)(((uintptr_t)def >> 4) % FAUNA_CACHE_N);
    PropSig sig = prop_sig((const uint8_t *)def);
    if (g_faunaCache[h].def == def && sig_same(&g_faunaCache[h].sig, &sig)) { int y = g_faunaCache[h].yes; if (g_faunaCache[h].def == def) return y; }
    int yes = def_has_prop(e, TAG_ID(g_tagFaunaBuf));
    g_faunaCache[h].def = NULL; g_faunaCache[h].sig = sig; g_faunaCache[h].yes = yes; g_faunaCache[h].def = def;
    return yes;
}

/* the entity's Actor::eVitalityExtender, NULL if missing or (with the RTTI vtable known) of another class */
static void *entity_vitality(const uint8_t *e)
{
    if (!g_okVit) return NULL;
    const uint8_t *actor = *(const uint8_t *const *)(e + g_actorOff);
    if (!actor) return NULL;
    void *vit = *(void *const *)(actor + g_vitOff);
    if (!vit) return NULL;
    if (g_vtVitality && *(void **)vit != (void *)g_vtVitality) return NULL;
    return vit;
}

/* 0.14.8: the extender carries a vitality {Stamina} block (engine.c, find_stamina_block): a movement limit, an inc
   value other than 0, or a max other than the engine's default. A def without the block keeps the engine's 100 / 100
   and an empty block - 0.14.7 showed that as a stamina bar for every fauna. A block that sets none of these changes
   nothing in the game either and counts as none. Block layout not recognised: as 0.14.7 (max above 0). */
static int vit_has_stamina(const uint8_t *vit)
{
    float max = *(const float *)(vit + g_stamMaxOff);
    if (!(max > 0.0f)) return 0;
    if (!g_stamBlockOk) return 1;
    const uint8_t *const *lim = (const uint8_t *const *)(vit + g_stamLimitsOff);
    if (lim[0] != lim[1]) return 1;
    const float *inc = (const float *)(vit + g_stamIncOff);
    for (int i = 0; i < STAM_INC_N; i++) if (inc[i] != 0.0f) return 1;
    return g_stamDefaultKnown && max != g_stamDefaultMax;
}
/* what the stamina bar (vehicle panel) and the stamina row (direct-control HUD) show for a fauna: 1 with *cur / *max,
   0 = no stamina for this one (no {Stamina} block, fauna_stamina_bar=0, stamina fields not found). e: a fauna. */
static int fauna_stamina(const uint8_t *e, float *cur, float *max)
{
    if (!g_wantStaminaBar || !g_stamMaxOff || !e) return 0;
    const uint8_t *vit = entity_vitality(e);
    if (!vit || !vit_has_stamina(vit)) return 0;
    *max = *(const float *)(vit + g_stamMaxOff); *cur = *(const float *)(vit + g_stamCurOff);
    return 1;
}
#endif /* FX_TEST */
