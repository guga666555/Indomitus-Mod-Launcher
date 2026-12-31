/* GEM Fauna 0.17.0 - the fake engine of the foot IK tests: bones laid out like the game's eBone (flags +0x10, local
 * +0x48, world +0xD8, parent +0x138, children +0x158 / +0x160, name +0x1C8), SetLocal, UpdateWorld and a sloped
 * GetHeight, carrying the Hierophant skeleton with its foot IK bones (tests/footik_hiero_data.h).
 * Include after src/fx/footik_core.c (or footik.c) and footik_hiero_data.h.
 */
#define BSZ 0x240
static const FkOffsets OFF = { 0x10, 0x48, 0xD8, 0x138, 0x158, 0x160, 0x1C8 };
static unsigned char *g_b[HD_NBONES];
static void **g_kids[HD_NBONES]; static int g_nk[HD_NBONES];
static int g_setlocal, g_fail;
static double g_slope_x, g_slope_y, g_ground0;

static void mark_dirty(void *b)
{
    void **cb = FK_P(b, OFF.ch_begin, void **), **ce = FK_P(b, OFF.ch_end, void **);
    FK_P(b, OFF.flags, uint16_t) |= 1;
    for (; cb && cb < ce; cb++) mark_dirty(*cb);
}
static void t_set_local(void *b, const double *m, unsigned char quiet)
{
    (void)quiet;
    if (!(FK_P(b, OFF.flags, uint16_t) & 4)) return;
    memcpy((char *)b + OFF.local, m, 96); mark_dirty(b); g_setlocal++;
}
static void t_update_world(void *b)
{
    void *p = FK_P(b, OFF.parent, void *); FkM34 l, w, pw;
    if (p) { if (FK_P(p, OFF.flags, uint16_t) & 1) t_update_world(p); memcpy(pw.m, (char *)p + OFF.world, 96); } else fk_ident(&pw);
    memcpy(l.m, (char *)b + OFF.local, 96); fk_mul(&w, &l, &pw);
    memcpy((char *)b + OFF.world, w.m, 96); FK_P(b, OFF.flags, uint16_t) &= (uint16_t)~1;
}
static float t_get_height(const float *p) { return (float)(g_ground0 + g_slope_x * p[0] + g_slope_y * p[1]); }
static const FkEngine ENG = { { 0x10, 0x48, 0xD8, 0x138, 0x158, 0x160, 0x1C8 }, t_set_local, t_update_world, t_get_height };

static void build(const double pose[][12], const double *rootxf, const char *rename_from, const char *rename_to)
{
    int i;
    for (i = 0; i < HD_NBONES; i++) {
        const char *nm = hd_name[i]; size_t n; char *s;
        if (!g_b[i]) g_b[i] = calloc(1, BSZ); else memset(g_b[i], 0, BSZ);
        if (rename_from && !strcmp(nm, rename_from)) nm = rename_to;
        n = strlen(nm); s = (char *)g_b[i] + OFF.name;
        if (n > 15) { char *h = malloc(n + 1); memcpy(h, nm, n + 1); *(char **)s = h; *(size_t *)(s + 0x18) = n; }
        else { memcpy(s, nm, n + 1); *(size_t *)(s + 0x18) = 15; }
        *(size_t *)(s + 0x10) = n;
        FK_P(g_b[i], OFF.flags, uint16_t) = 4 | 1;
        memcpy(g_b[i] + OFF.local, pose[i], 96);
        g_nk[i] = 0;
    }
    if (rootxf) { FkM34 a, b, r; memcpy(a.m, pose[0], 96); memcpy(b.m, rootxf, 96); fk_mul(&r, &a, &b); memcpy(g_b[0] + OFF.local, r.m, 96); }
    for (i = 0; i < HD_NBONES; i++) if (hd_parent[i] >= 0) g_nk[hd_parent[i]]++;
    for (i = 0; i < HD_NBONES; i++) { free(g_kids[i]); g_kids[i] = calloc(g_nk[i] + 1, sizeof(void *)); g_nk[i] = 0; }
    for (i = 0; i < HD_NBONES; i++) {
        int p = hd_parent[i];
        FK_P(g_b[i], OFF.parent, void *) = p >= 0 ? g_b[p] : 0;
        if (p >= 0) g_kids[p][g_nk[p]++] = g_b[i];
    }
    for (i = 0; i < HD_NBONES; i++) { FK_P(g_b[i], OFF.ch_begin, void **) = g_kids[i]; FK_P(g_b[i], OFF.ch_end, void **) = g_kids[i] + g_nk[i]; }
}
static int find(const char *nm) { int i; for (i = 0; i < HD_NBONES; i++) { size_t n; const char *s = fk_name(&ENG, g_b[i], &n); if (n == strlen(nm) && !memcmp(s, nm, n)) return i; } return -1; }
static FkV3 wpos(const char *nm) { FkM34 w; fk_world(&ENG, g_b[find(nm)], &w); return fk_row(&w, 3); }
