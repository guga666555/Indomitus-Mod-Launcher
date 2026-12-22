/* GEM Melee 0.1.49: the infantry-at-a-hull hooks of chase/mc/melee.c on fake objects. tools\build.py inf-hull */
#include "../chase/chase.c"
#include <stdio.h>
/* 0.1.49: the three infantry-at-a-hull answers on made-up offsets: a box hull of 180 x 180 (a Knight) */
static float ih_h = 90.0f, ih_z;
static float ih_near(const float *f, const uint8_t *u, const uint8_t *t, float *pt)
{
    (void)u; const float *q = (const float *)(t + ENT_POS); float x = f[0] - q[0], y = f[1] - q[1];
    float nx = x > ih_h ? ih_h : x < -ih_h ? -ih_h : x, ny = y > ih_h ? ih_h : y < -ih_h ? -ih_h : y;
    pt[0] = q[0] + nx; pt[1] = q[1] + ny; pt[2] = f[2] + ih_z;
    return __builtin_sqrtf((x - nx) * (x - nx) + (y - ny) * (y - ny));
}
static float ih_range(void *w) { (void)w; return 66.0f; }
static float ih_rwt(void *w, void *t) { (void)w; (void)t; return 66.0f; }
static uint64_t ih_sel(void *a, void *b, void *c, uint64_t d) { (void)a; (void)b; (void)c; (void)d; return 6; }
static uint8_t ih_spt(void *a, float *b) { (void)a; (void)b; return 0; }
static void ih_tags(uint8_t *vec, uint8_t *tag, const char *name)
{
    memset(tag, 0, TAG_SIZE); MsString *m = (MsString *)(tag + TAG_NAME); m->size = strlen(name); m->cap = 15; memcpy(m->u.buf, name, m->size);
    *(uint8_t **)vec = tag; *(uint8_t **)(vec + 8) = tag + TAG_SIZE;
}
static int inf_hull_test(void)
{
    static uint8_t man[0x5000], veh[0x5000], item[0x5000], wp[0x5000], tg[3][TAG_SIZE], firer[0x40], shooter[0x40], aim[0x40];
    int fail = 0; float pt[3] = { 0, 0, 0 };
    static uint8_t rd[64];
    g_rdata.p = rd; g_rdata.n = sizeof rd; o_wAimDesc = 0x3000; o_weapItem = 0x100; o_weapOwner = 0x20; o_itemTagBeg = 0x2000; o_itemTagEnd = 0x2008; o_entTags = 0x1800; g_idState = 3;
    *(void **)man = *(void **)veh = g_rdata.p; man[ENT_FLAGS] = 6; veh[ENT_FLAGS] = 2;
    *(float *)(man + ENT_POS) = 97.0f; *(float *)(veh + ENT_POS) = 0.0f;
    *(uint8_t **)(wp + o_weapItem) = item; *(uint8_t **)(wp + o_weapOwner) = man;
    *(int32_t *)(wp + o_wAimDesc + DESC_TYPE) = 1; *(uint8_t **)(wp + o_wAimDesc + DESC_ENTITY) = veh;
    *(uint8_t **)(firer + 0x10) = wp; *(uint8_t **)(shooter + SHOOTER_WEAPON) = wp; *(uint8_t **)(aim + 0x18) = veh;
    ih_tags(item + o_itemTagBeg, tg[0], "melee"); ih_tags(veh + o_entTags, tg[1], "tank");
    core_hull_near = ih_near; core_hull_point = NULL; g_weaponRange = ih_range; g_rwtOrig = ih_rwt; g_selOrig = ih_sel; g_sptOrig = ih_spt; g_logChase = 0;
    core_hull_point = (float (*)(const uint8_t *, const uint8_t *, float *))(void *)ih_range;     /* only tested for being there */
#define IH() ((sel_wrap(firer, aim, NULL, 0) == 3 ? 1 : 0) | (rwt_wrap(wp, veh) == 117.0f ? 2 : 0) | (spt_wrap(shooter, pt) == 1 ? 4 : 0))
#define IH0() (sel_wrap(firer, aim, NULL, 0) == 6 && rwt_wrap(wp, veh) == 66.0f && spt_wrap(shooter, pt) == 0)
    if (IH() != 7) fail |= 1;                                              /* 7 from the hull, 97 from the centre: in reach */
    *(float *)(man + ENT_POS) = 116.0f; if (!IH0()) fail |= 2;             /* 26 from the hull */
    *(float *)(man + ENT_POS) = 97.0f; ih_z = 60.0f; if (!IH0()) fail |= 4; ih_z = 0.0f;                    /* a gun barrel overhead */
    ih_tags(item + o_itemTagBeg, tg[0], "bolter"); if (!IH0()) fail |= 8;                                   /* a gun: never */
    ih_tags(item + o_itemTagBeg, tg[0], "melee"); veh[ENT_FLAGS] = 6; if (!IH0()) fail |= 16; veh[ENT_FLAGS] = 2;   /* an infantry target */
    ih_tags(veh + o_entTags, tg[1], "air_vehicle"); if (!IH0()) fail |= 32; ih_tags(veh + o_entTags, tg[1], "tank");
    *(int32_t *)(wp + o_wAimDesc + DESC_TYPE) = 0; if (spt_wrap(shooter, pt)) fail |= 64; *(int32_t *)(wp + o_wAimDesc + DESC_TYPE) = 1;   /* aimed at a place */
    *(uint8_t **)(wp + o_wAimDesc + DESC_ENTITY) = NULL; *(uint8_t **)(aim + 0x18) = NULL; if (spt_wrap(shooter, pt) || sel_wrap(firer, aim, NULL, 0) != 6) fail |= 128;
    *(uint8_t **)(wp + o_wAimDesc + DESC_ENTITY) = *(uint8_t **)(aim + 0x18) = veh;
    { float k = g_infHull; g_infHull = 0.0f; if (sel_wrap(firer, aim, NULL, 0) != 6 || rwt_wrap(wp, veh) != 66.0f) fail |= 256; g_infHull = k; }
    ih_h = 30.0f; *(float *)(man + ENT_POS) = 40.0f; if (rwt_wrap(wp, veh) != 66.0f) fail |= 512;           /* the centre is in range anyway: the engine's own number */
#undef IH
#undef IH0
    printf("0.1.49 infantry at a hull: failures 0x%X -> %s\n", fail, fail ? "FAIL" : "OK");
    return fail;
}
/* 0.1.49: a Knight: legs to 60 (box), the man at 97 = 37 from them */
static const char *wd_prop = "mech_knight";
static int wd_has(const uint8_t *e, const char *p) { (void)e; return !strcmp(p, wd_prop); }
static int wide_test(void)
{
    static uint8_t man[0x5000], veh[0x5000], tg[TAG_SIZE]; int fail = 0;
    int (*kp)(const uint8_t *, const char *) = core_def_has_prop;
    *(void **)man = *(void **)veh = g_rdata.p; man[ENT_FLAGS] = 6; veh[ENT_FLAGS] = 2; ih_tags(veh + o_entTags, tg, "tank");
    ih_h = 60.0f; ih_z = 0.0f; core_def_has_prop = wd_has;
#define AT(x) (*(float *)(man + ENT_POS) = (x), inf_hull(man, veh))
    if (!(AT(88.0f) >= 0.0f) || !(AT(94.0f) >= 0.0f)) fail |= 1;            /* where the hammers stood */
    if (AT(96.0f) >= 0.0f) fail |= 2;
    if (wide_reach(veh) != 95.0f) fail |= 4;
    *(float *)(man + ENT_POS + 8) = 70.0f; if (AT(88.0f) >= 0.0f) fail |= 8; *(float *)(man + ENT_POS + 8) = 0.0f;   /* on a roof */
    wd_prop = "mech_dreadnought"; if (AT(88.0f) >= 0.0f || wide_reach(veh) != 0.0f) fail |= 16; if (!(AT(80.0f) >= 0.0f)) fail |= 32;   /* any other target: the hull only */
    wd_prop = "mech_knight"; { float k = g_wideReach; g_wideReach = 0.0f; if (AT(88.0f) >= 0.0f) fail |= 64; g_wideReach = k; }
    { char k = g_wideProp[0]; g_wideProp[0] = 0; if (AT(88.0f) >= 0.0f) fail |= 128; g_wideProp[0] = k; }
    veh[ENT_FLAGS] = 6; if (AT(88.0f) >= 0.0f) fail |= 256; veh[ENT_FLAGS] = 2;
#undef AT
    core_def_has_prop = kp;
    printf("0.1.49 infantry at a wide walker: failures 0x%X -> %s\n", fail, fail ? "FAIL" : "OK");
    return fail;
}
int main(void) { int a = inf_hull_test(), b = wide_test(); return a || b ? 1 : 0; }
