/* GEM Cloth offline test (built with -DCL_TEST; included at the end of gem_cloth.c)
 *   cl_test <exe>                                  finders on the mapped exe
 *   cl_test bench <ini> <rest.txt> [n] [piece]     fake skeletons with the engine's bone layout, run through the dll's
 *                                                  own discovery / tick / bone writes: math checks + time a quant
 * The rest file gives the bone locals; an "anchor" line = the chain hangs off the anchor (its rest in basis space),
 * else off basis with the anchor at the piece's AnchorRest. Units are scaled (x1.15, like the marine rig).
 * A piece with Skins= gets fake humans (eHuman vtable + skin std::string): matching ones (one upper case), one with
 * another skin, one non-human, one whose skin is set later; then a skin change drops a unit.
 * Wind (0.3): fake map-wind globals; units stand still in winds from four directions (main_strength 0.15 / 0.69).
 */
#include <ctype.h>
#define FB_SIZE   0x300
#define FB_KIDS   0x200          /* test only: children (24), count at +0x2F8 */
#define FB_NAME   0x188           /* test only: the bone's name as text */
#define MAXFB     160
#define ENT_SIZE  0x1600

typedef struct { uint8_t *b[MAXFB]; int n; } FakeSkel;
static FakeSkel g_fs[64];
static int g_nfs;
static double g_scale = 1.15;

static uint8_t *fb_new(FakeSkel *s, const char *name, uint8_t *parent, const double *local)
{
    uint8_t *b = _aligned_malloc(FB_SIZE, 16);
    memset(b, 0, FB_SIZE);
    *(uint16_t *)(b + B_FLAGS) = 0x4 | 0x1;
    memcpy(b + B_LOCALD, local, 12 * sizeof(double));
    *(uint8_t **)(b + B_PARENT) = parent;
    snprintf((char *)b + FB_NAME, 64, "%s", name);
    if (parent) { int *k = (int *)(parent + 0x2F8); ((uint8_t **)(parent + FB_KIDS))[(*k)++] = b; }
    s->b[s->n++] = b;
    return b;
}
static void fake_update(uint8_t *b)
{
    uint8_t *p = *(uint8_t **)(b + B_PARENT);
    if (p) { if (bflags(p) & 1) fake_update(p); aff_mul((double *)(b + B_LOCALD), (double *)(p + B_WORLDD), (double *)(b + B_WORLDD)); }
    else memcpy(b + B_WORLDD, b + B_LOCALD, 12 * sizeof(double));
    *(uint16_t *)(b + B_FLAGS) &= (uint16_t)~1;
}
static FakeSkel *skel_of(uint8_t *b) { for (int i = 0; i < g_nfs; i++) for (int j = 0; j < g_fs[i].n; j++) if (g_fs[i].b[j] == b) return &g_fs[i]; return NULL; }
static void fake_dirty(uint8_t *b)            /* the bone and its subtree, like eBone::Invalidate */
{
    *(uint16_t *)(b + B_FLAGS) |= 1;
    int k = *(int *)(b + 0x2F8);
    for (int i = 0; i < k; i++) fake_dirty(((uint8_t **)(b + FB_KIDS))[i]);
}
static void fake_setlocal(uint8_t *b, const double *m, char ns)
{
    (void)ns;
    if (!(bflags(b) & 4)) return;
    memcpy(b + B_LOCALD, m, 12 * sizeof(double));
    fake_dirty(b);
}
static void *fake_namector(void *name, const char *s) { snprintf((char *)name, NAME_SIZE, "%s", s); return name; }
static long g_finds;
static uint8_t *fake_find(uint8_t *root, const void *name)
{
    g_finds++;
    FakeSkel *s = skel_of(root);
    for (int j = 0; s && j < s->n; j++) if (!strcmp((char *)s->b[j] + FB_NAME, (const char *)name)) return s->b[j];
    return NULL;
}

/* rest file: "c r m0..m11" lines, "anchor m0..m11", "cap <bone> m0..m11" lines (basis space) */
static double g_rest[MAXC][MAXR + 1][12];
static char g_capName[MAXCAP][48]; static double g_capRest[MAXCAP][12]; static int g_ncapRest;
static double g_anchorBasis[12]; static int g_hasAnchorLine;
static int load_rest(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        char *q = line;
        if (line[0] == '#') continue;
        if (!strncmp(line, "anchor ", 7)) {
            q += 7;
            for (int i = 0; i < 12; i++) g_anchorBasis[i] = strtod(q, &q);
            g_hasAnchorLine = 1; continue;
        }
        if (!strncmp(line, "cap ", 4)) {
            q += 4; char *e = q; while (*e && *e != ' ') e++;
            snprintf(g_capName[g_ncapRest], 48, "%.*s", (int)(e - q), q); q = e;
            for (int i = 0; i < 12; i++) g_capRest[g_ncapRest][i] = strtod(q, &q);
            g_ncapRest++; continue;
        }
        int c = (int)strtol(q, &q, 10), r = (int)strtol(q, &q, 10);
        if (c < 0 || c >= MAXC || r < 0 || r > MAXR) continue;
        for (int i = 0; i < 12; i++) g_rest[c][r][i] = strtod(q, &q);
    }
    fclose(f);
    return 1;
}

/* fake entity + std::map */
static uint8_t g_ent[64][ENT_SIZE] __attribute__((aligned(16)));
static MapNode g_head, g_node[64];
static MapNode *g_headp = &g_head;
static void build_map(int n)
{
    memset(&g_head, 0, sizeof g_head);
    g_head.isnil = 1;
    /* a right-leaning chain is a valid binary search tree for the walks used here */
    for (int i = 0; i < n; i++) {
        MapNode *m = &g_node[i];
        memset(m, 0, sizeof *m);
        m->key = 1000 + (uint32_t)i; m->val = g_ent[i];
        m->left = &g_head; m->right = i + 1 < n ? &g_node[i + 1] : &g_head; m->parent = i ? &g_node[i - 1] : &g_head;
    }
    g_head.parent = n ? &g_node[0] : &g_head; g_head.left = n ? &g_node[0] : &g_head; g_head.right = n ? &g_node[n - 1] : &g_head;
    g_entMap = &g_headp;
}

/* fake humans: vtable at +0, skin = MSVC std::string (heap form for > 15 chars) at g_skinOff */
static uint8_t g_fakeHumanVt[64], g_fakeOtherVt[64];
static char g_skinText[64][SKIN_LEN];
static void set_skin(int u, const char *s)
{
    uint8_t *p = g_ent[u] + g_skinOff;
    snprintf(g_skinText[u], SKIN_LEN, "%s", s);
    size_t len = strlen(s);
    memset(p, 0, 0x20);
    if (len <= 15) memcpy(p, s, len + 1);
    else *(char **)p = g_skinText[u];
    *(size_t *)(p + 0x10) = len; *(size_t *)(p + 0x18) = len <= 15 ? 15 : (len | 15);   /* MSVC: capacity >= size (was 31: skins of 32+ chars failed) */
}

static const double I12[12] = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
/* 0.5: fake vitality: man+0x578 -> block, block+0x18 -> vitality (+0x18 = the man, flags +0x174) */
static uint8_t g_vblk[64][0x40] __attribute__((aligned(16))), g_vit[64][0x200] __attribute__((aligned(16)));
static void set_vit(int u, uint32_t f) { *(uint32_t *)(g_vit[u] + 0x174) = f; }
static Inst *inst_of(int u) { for (int i = 0; i < g_ninst; i++) if (g_inst[i].used && g_inst[i].ent == g_ent[u]) return &g_inst[i]; return NULL; }
static double rest_err(const Piece *pc, uint8_t *(*bone)[MAXR + 1])
{
    double worst = 0;
    for (int c = 0; c < pc->C; c++) for (int r = 0; r < pc->R; r++)
        for (int i = 0; i < 12; i++) { double d = fabs(((double *)(bone[c][r] + B_LOCALD))[i] - g_rest[c][r][i]); if (d > worst) worst = d; }
    return worst;
}
static Piece *g_pc;
typedef struct { uint8_t *root, *basis, *anchor; } Rig;
static Rig g_rig[64];

static void build_unit(int u, int writable)
{
    FakeSkel *s = &g_fs[g_nfs++];
    double mir[12] = { 1,0,0, 0,-1,0, 0,0,1, 0,0,0 };
    Rig *rg = &g_rig[u];
    double root[12]; memcpy(root, I12, sizeof root);
    for (int i = 0; i < 9; i++) root[i] *= g_scale;
    root[9] = 40.0 * u; root[10] = 7.0 * u; root[11] = 3.0;
    rg->root = fb_new(s, "skeleton_root_fake", NULL, root);
    rg->basis = fb_new(s, "basis", rg->root, mir);
    rg->anchor = fb_new(s, g_pc->anchor, rg->basis, g_hasAnchorLine ? g_anchorBasis : g_pc->anchorRest);
    for (int j = 0; j < g_ncapRest; j++) fb_new(s, g_capName[j], rg->basis, g_capRest[j]);
    for (int c = 0; c < g_pc->C; c++) {
        uint8_t *par = g_hasAnchorLine ? rg->anchor : rg->basis;
        for (int r = 0; r <= g_pc->R; r++) {
            char nm[96]; snprintf(nm, sizeof nm, "%s_c%d_r%d", g_pc->bones, c, r);
            par = fb_new(s, nm, par, g_rest[c][r]);
            if (!writable && c == (g_pc->C > 2 ? 2 : g_pc->C - 1) && r == g_pc->P) *(uint16_t *)(par + B_FLAGS) &= (uint16_t)~4;
        }
    }
    *(uint8_t **)(g_ent[u] + 0xB0) = rg->root;
}

/* walk / turn / sway: the unit's root moves, the anchor sways relative to basis */
static void animate(int u, double t)
{
    Rig *rg = &g_rig[u];
    double yaw = 0.6 * sin(t * 0.7), sp = 5.0 * 20.0 * (0.5 + 0.5 * sin(t * 0.4));      /* up to 5 m/s */
    double *L = (double *)(rg->root + B_LOCALD);
    static double px[64], py[64], last[64];
    double dt = t - last[u]; last[u] = t;
    px[u] += cos(yaw) * sp * dt; py[u] += sin(yaw) * sp * dt;
    double c = cos(yaw) * g_scale, s = sin(yaw) * g_scale;
    double R[12] = { c, s, 0, -s, c, 0, 0, 0, g_scale, 40.0 * u + px[u], 7.0 * u + py[u], 3.0 + 0.4 * sin(t * 9.0) };
    memcpy(L, R, sizeof R);
    fake_dirty(rg->root);
    double a = 0.25 * sin(t * 4.5), ca = cos(a), sa = sin(a), Rz[12] = { ca, sa, 0, -sa, ca, 0, 0, 0, 1, 0, 0, 0 };
    aff_mul(g_hasAnchorLine ? g_anchorBasis : g_pc->anchorRest, Rz, (double *)(rg->anchor + B_LOCALD));
    fake_dirty(rg->anchor);
}

/* standing at (x, y) facing +x, anchor at rest (start-run / teleport tests) */
static void place(int u, double x, double y)
{
    Rig *rg = &g_rig[u];
    double R[12] = { g_scale, 0, 0, 0, g_scale, 0, 0, 0, g_scale, 40.0 * u + x, 7.0 * u + y, 3.0 };
    memcpy(rg->root + B_LOCALD, R, sizeof R); fake_dirty(rg->root);
    memcpy(rg->anchor + B_LOCALD, g_hasAnchorLine ? g_anchorBasis : g_pc->anchorRest, 12 * sizeof(double)); fake_dirty(rg->anchor);
}
/* a second chain of the same rest under another bone prefix (two pieces on one unit) */
static void add_chain(int u, const char *prefix)
{
    FakeSkel *s = skel_of(g_rig[u].root);
    for (int c = 0; c < g_pc->C; c++) {
        uint8_t *par = g_hasAnchorLine ? g_rig[u].anchor : g_rig[u].basis;
        for (int r = 0; r <= g_pc->R; r++) {
            char nm[96]; snprintf(nm, sizeof nm, "%s_c%d_r%d", prefix, c, r);
            par = fb_new(s, nm, par, g_rest[c][r]);
        }
    }
}
static void row_mean(const Inst *in, int r, float *o);
/* hem lean in the run direction (+x): degrees, + = hem behind the pinned row */
static double run_lean(const Inst *in, double b0, double drop)
{
    float top[3], hem[3];
    row_mean(in, in->pc->P - 1, top); row_mean(in, in->pc->R, hem);
    return atan2(-(hem[0] - top[0]) - b0, drop) * 180.0 / M_PI;
}
/* standing still at the spawn pose, anchor at rest */
static void stand(int u)
{
    Rig *rg = &g_rig[u];
    double R[12] = { g_scale, 0, 0, 0, g_scale, 0, 0, 0, g_scale, 40.0 * u, 7.0 * u, 3.0 };
    memcpy(rg->root + B_LOCALD, R, sizeof R); fake_dirty(rg->root);
    memcpy(rg->anchor + B_LOCALD, g_hasAnchorLine ? g_anchorBasis : g_pc->anchorRest, 12 * sizeof(double)); fake_dirty(rg->anchor);
}
static void row_mean(const Inst *in, int r, float *o)
{
    int N = in->pc->R + 1, C = in->pc->C;
    o[0] = o[1] = o[2] = 0;
    for (int c = 0; c < C; c++) for (int k = 0; k < 3; k++) o[k] += in->x[c * N + r][k] / (float)C;
}
/* deepest free particle inside the body (capsule radius without the margin), units */
static double body_depth(Inst *in)
{
    double A[12]; memcpy(A, world(in->anchor), sizeof A);
    double k = cbrt(fabs(det3(A)));
    Cap cap[MAXCAP]; int n = caps_world(in, k, cap);
    double worst = -1e9;
    for (int f = 0; f < in->pc->nfree; f++) {
        float *x = in->x[in->pc->freeIdx[f]];
        for (int j = 0; j < n; j++) {
            float ap[3] = { x[0] - cap[j].a[0], x[1] - cap[j].a[1], x[2] - cap[j].a[2] };
            float t = (ap[0] * cap[j].ab[0] + ap[1] * cap[j].ab[1] + ap[2] * cap[j].ab[2]) * cap[j].inv;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            double d[3] = { ap[0] - t * cap[j].ab[0], ap[1] - t * cap[j].ab[1], ap[2] - t * cap[j].ab[2] };
            double depth = (cap[j].r - in->pc->margin * k) - sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (depth > worst) worst = depth;
        }
    }
    return worst;
}
static float g_fakeDir[2] = { 1, 0 }, g_fakeMain;

static int count_live(int u0, int u1)
{
    int live = 0;
    for (int i = 0; i < g_ninst; i++)
        if (g_inst[i].used) for (int u = u0; u <= u1; u++) if (g_inst[i].ent == g_ent[u]) live++;
    return live;
}

static int bench(const char *ini, const char *restf, int units, const char *piece)
{
    int bad = 0, ok;
    snprintf(g_ini, sizeof g_ini, "%s", ini);
    read_cfg();
    cfg_log = 1; cfg_maxlines = 60; cfg_stats = 0;
    load_pieces();
    if (!g_npiece) { printf("FAIL: no piece in %s\n", ini); return 1; }
    g_pc = NULL;
    for (int i = 0; i < g_npiece; i++) if (!piece || !strcmp(g_piece[i].name, piece)) { g_pc = &g_piece[i]; break; }
    if (!g_pc) { printf("FAIL: piece %s not in %s\n", piece, ini); return 1; }
    if (!load_rest(restf)) { printf("FAIL: rest file %s\n", restf); return 1; }
    printf("  piece %s: %d x %d, %d pinned row(s), %d skin(s), chain under %s, units scaled x%.2f\n", g_pc->name, g_pc->C, g_pc->R,
           g_pc->P, g_pc->nskins, g_hasAnchorLine ? "the anchor" : "basis", g_scale);
    g_nameCtor = fake_namector; g_find = fake_find; g_setLocalD = fake_setlocal; g_update = fake_update;
    g_skelOff = 0xB0;
    g_humanVt = g_fakeHumanVt; g_skinOff = 0x14C0;
    static uint32_t clk = 1000; g_simClk = &clk;
    g_windDir = g_fakeDir; g_windMain = &g_fakeMain; g_fakeMain = 0;    /* no wind until the wind test */
    QueryPerformanceFrequency(&g_qpf);
    if (!alloc_state()) return 1;
    /* unit 0: one bone not writable (must be refused); units 1..n: normal; with Skins: n+1 another skin, n+2 not a
       human, n+3 no skin yet (set later). The other pieces of the ini find no bones on these skeletons. */
    int extra = g_pc->nskins ? 3 : 0, total = units + 1 + extra;
    g_nfs = 0;
    for (int u = 0; u < total; u++) build_unit(u, u != 0);
    for (int u = 0; u < total; u++) {
        *(uint8_t **)g_ent[u] = (g_pc->nskins && u == units + 2) ? g_fakeOtherVt : g_fakeHumanVt;
        if (!g_pc->nskins) continue;
        if (u <= units) {
            char up[SKIN_LEN]; snprintf(up, sizeof up, "%s", g_pc->skins[u % g_pc->nskins]);
            { size_t n = strlen(up); if (n && up[n - 1] == '*') snprintf(up + n - 1, sizeof up - (n - 1), "kt%d_1", u); }   /* name* = prefix */
            if (u == 1) for (char *q = up; *q; q++) *q = (char)toupper((unsigned char)*q);
            set_skin(u, up);
        } else if (u == units + 1) set_skin(u, "sm_bt_crusader_1");
        else if (u == units + 2) set_skin(u, g_pc->skins[0]);
        else set_skin(u, "");
    }
    g_vExt = 0x578; g_vVit = 0x18; g_vFlags = 0x174;
    for (int u = 0; u < 64; u++) {
        *(uint8_t **)(g_ent[u] + 0x578) = g_vblk[u];
        *(uint8_t **)(g_vblk[u] + 0x18) = g_vit[u];
        *(uint8_t **)(g_vit[u] + 0x18) = g_ent[u];
        set_vit(u, 0);
    }
    build_map(total);
    for (int u = 0; u < total; u++) for (int j = 0; j < g_fs[u].n; j++) fake_update(g_fs[u].b[j]);
    /* rest check: piece rest from unit 1's untouched bones, then a write at rest must give back the rest locals */
    name_pieces();
    discover();
    int live = count_live(0, total - 1);
    ok = live == units && g_pc->rest && count_live(1, units) == units;
    printf("  discovery: %d of %d units found, the one with a read-only cloth bone left alone%s %s\n", live, total,
           g_pc->nskins ? ", other skin / non-human / no skin yet left alone (skin names any case)" : "", ok ? "OK" : "FAIL"); bad |= !ok;
    if (g_pc->nskins) {
        int wild = 0; for (int i = 0; i < g_pc->nskins; i++) wild += g_pc->skins[i][strlen(g_pc->skins[i]) - 1] == '*';
        if (wild) printf("  Skins: %d names, %d of them name* (prefix): found as above\n", g_pc->nskins, wild);
    }
    Inst *in1 = NULL; for (int i = 0; i < g_ninst; i++) if (g_inst[i].used && g_inst[i].ent == g_ent[1]) in1 = &g_inst[i];
    if (!in1) { printf("FAIL: unit 1 not found\n"); return 1; }
    double A[12]; memcpy(A, world(in1->anchor), sizeof A);
    inst_reset(in1, A);
    in1->warm = 0;
    write_bones(in1, A);
    double worst = 0;
    for (int c = 0; c < g_pc->C; c++) for (int r = 0; r < g_pc->R; r++)
        for (int i = 0; i < 12; i++) { double d = fabs(((double *)(in1->bone[c][r] + B_LOCALD))[i] - g_rest[c][r][i]); if (d > worst) worst = d; }
    ok = worst < 1e-4;                                  /* float particles at ~40 units from the origin, x1.15 */
    printf("  particles at rest -> bone locals = the mdl rest locals (basis mirror, anchor rest, scale): max error %.2e %s\n", worst, ok ? "OK" : "FAIL"); bad |= !ok;
    for (int i = 0; i < g_ninst; i++) g_inst[i].warm = 0;
    if (g_pc->nskins) {                                 /* the late skin is picked up when the sweep comes round */
        long f0 = g_finds;
        clk += 17; cloth_tick();
        long revisit = g_finds - f0;
        set_skin(units + 3, g_pc->skins[0]);
        clk += 17; cloth_tick();
        ok = count_live(units + 3, units + 3) == 1 && count_live(units + 1, units + 2) == 0 && revisit == 0;
        printf("  skin set after spawn: found on the next sweep; pending humans cost no bone search (%ld) %s\n", revisit, ok ? "OK" : "FAIL"); bad |= !ok;
    }
    /* run: 60 fps for 60 s */
    double maxOff = 0, maxStretch = 0, pinOff = 0; int nan = 0;
    LARGE_INTEGER t0, t1; double us = 0; long ticks = 0;
    int N = g_pc->R + 1;
    for (int f = 0; f < 3600; f++) {
        clk += (f % 3 == 2) ? 16 : 17;
        double t = f / 60.0;
        for (int u = 0; u < total; u++) animate(u, t);
        QueryPerformanceCounter(&t0);
        cloth_tick();
        QueryPerformanceCounter(&t1);
        if (f >= 60) { us += (double)(t1.QuadPart - t0.QuadPart) * 1e6 / g_qpf.QuadPart; ticks++; }
        for (int c = 0; c < g_pc->C; c++) for (int r = 0; r < g_pc->R; r++) {
            const double *W = world(in1->bone[c][r]);
            for (int k = 0; k < 3; k++) { double d = fabs(W[9 + k] - in1->x[c * N + r][k]); if (d > maxOff) maxOff = d; if (!isfinite(W[9 + k])) nan = 1; }
        }
        double Aw[12]; memcpy(Aw, world(in1->anchor), sizeof Aw);   /* pinned particles = the anchor-rigid rest */
        for (int c = 0; c < g_pc->C; c++) for (int p = 0; p < g_pc->P; p++) {
            float q[3]; aff_pt(Aw, g_pc->prest[c * N + p], q);
            for (int k = 0; k < 3; k++) { double d = fabs(q[k] - in1->x[c * N + p][k]); if (d > pinOff) pinOff = d; }
        }
        for (int k = 0; k < g_pc->ncon; k++) {
            if (g_pc->cj[k] - g_pc->ci[k] != 1 || !g_pc->cwj[k]) continue;   /* down links to a free particle */
            float *a = in1->x[g_pc->ci[k]], *b = in1->x[g_pc->cj[k]];
            double d = sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])) / (g_pc->cL[k] * g_scale);
            if (d > maxStretch) maxStretch = d;
        }
    }
    ok = maxOff < 1e-3 && !nan;
    printf("  60 s walking / turning / swaying at 60 fps: bone origins = particles, max off %.2e units %s\n", maxOff, ok ? "OK" : "FAIL"); bad |= !ok;
    ok = pinOff < 1e-3;
    printf("  pinned rows follow the anchor: max off %.2e units %s\n", pinOff, ok ? "OK" : "FAIL"); bad |= !ok;
    ok = maxStretch < 1.15 && maxStretch > 0.98;
    printf("  max stretch of the down links (rest length x unit scale) x%.3f %s\n", maxStretch, ok ? "OK" : "FAIL"); bad |= !ok;
    int nlive = count_live(1, total - 1);
    printf("  TIME 60 fps (%d Hz, %d iterations): %.1f us a quant for %d units = %.1f us a unit\n", cfg_hz, cfg_iters, us / ticks, nlive, us / ticks / nlive);
    /* multiplayer quant: 50 ms */
    us = 0; ticks = 0;
    for (int f = 0; f < 1200; f++) {
        clk += 50;
        for (int u = 0; u < total; u++) animate(u, 60.0 + f * 0.05);
        QueryPerformanceCounter(&t0); cloth_tick(); QueryPerformanceCounter(&t1);
        us += (double)(t1.QuadPart - t0.QuadPart) * 1e6 / g_qpf.QuadPart; ticks++;
    }
    printf("  TIME 20 Hz quants (MP): %.1f us a quant = %.1f us a unit\n", us / ticks, us / ticks / nlive);
    /* wind: everyone stands still; 10 s calm, then 20 s in each wind (the first 5 s not measured) */
    if (cfg_wind) {
        static const struct { float dx, dy, ms; } WT[] = { { 1, 0, 0.15f }, { 1, 0, 0.69f }, { -1, 0, 0.15f }, { -1, 0, 0.69f },
                                                         { 0, 1, 0.15f }, { 0, 1, 0.69f }, { 0, -1, 0.15f }, { 0, -1, 0.69f } };
        Inst *iw = NULL;
        for (int i = 0; i < g_ninst; i++) if (g_inst[i].used && g_inst[i].ent == g_ent[3]) iw = &g_inst[i];
        if (!iw) { printf("FAIL: unit 3 not live for the wind test\n"); return 1; }
        float hem0[3], top0[3];
        g_fakeMain = 0;
        for (int f = 0; f < 600; f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
        row_mean(iw, g_pc->R, hem0); row_mean(iw, g_pc->P - 1, top0);
        double drop = top0[2] - hem0[2], best69 = -90, worstDepth = -1e9, wStretch = 0; int wnan = 0;
        double lean15[4] = { 0 }, lean69[4] = { 0 };
        printf("  wind (standing still; hem = the bottom row; lean = hem moved downwind vs the %.1f-unit drop from the pinned row):\n", drop);
        us = 0; ticks = 0;
        for (int w = 0; w < 8; w++) {
            g_fakeDir[0] = WT[w].dx; g_fakeDir[1] = WT[w].dy; g_fakeMain = WT[w].ms * 0.5f;   /* the engine keeps x 0.5 */
            double sum = 0, mn = 1e9, mx = -1e9; long n = 0;
            for (int f = 0; f < 1200; f++) {
                clk += (f % 3 == 2) ? 16 : 17;
                for (int u = 0; u < total; u++) stand(u);
                QueryPerformanceCounter(&t0); cloth_tick(); QueryPerformanceCounter(&t1);
                if (WT[w].ms > 0.5f) { us += (double)(t1.QuadPart - t0.QuadPart) * 1e6 / g_qpf.QuadPart; ticks++; }
                if (f < 300) continue;
                float h[3]; row_mean(iw, g_pc->R, h);
                double d = (h[0] - hem0[0]) * WT[w].dx + (h[1] - hem0[1]) * WT[w].dy;
                sum += d; n++; if (d < mn) mn = d; if (d > mx) mx = d;
                for (int i = 0; i < (g_pc->R + 1) * g_pc->C; i++) if (!isfinite(iw->x[i][0]) || !isfinite(iw->x[i][2])) wnan = 1;
                double bd = body_depth(iw); if (bd > worstDepth) worstDepth = bd;
                for (int k = 0; k < g_pc->ncon; k++) {
                    if (g_pc->cj[k] - g_pc->ci[k] != 1 || !g_pc->cwj[k]) continue;
                    float *a = iw->x[g_pc->ci[k]], *b = iw->x[g_pc->cj[k]];
                    double sd = sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])) / (g_pc->cL[k] * g_scale);
                    if (sd > wStretch) wStretch = sd;
                }
            }
            double lean = atan2(sum / n, drop) * 180.0 / M_PI;
            if (WT[w].ms > 0.5f) { lean69[w / 2] = lean; if (lean > best69) best69 = lean; } else lean15[w / 2] = lean;
            printf("    toward (%+.0f, %+.0f) main_strength %.2f: hem downwind %.1f units on average (gusts %.1f .. %.1f) = lean %.0f deg\n",
                   WT[w].dx, WT[w].dy, WT[w].ms, sum / n, mn, mx, lean);
        }
        g_fakeMain = 0;
        int mono = 1; for (int i = 0; i < 4; i++) if (lean69[i] < lean15[i] - 1.0) mono = 0;
        ok = !wnan && best69 > 20 && mono;
        printf("  wind blows the cloth downwind, a storm more than a breeze, finite %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
        ok = wStretch < 1.15;
        printf("  in wind: max stretch of the down links x%.3f %s\n", wStretch, ok ? "OK" : "FAIL"); bad |= !ok;
        ok = worstDepth < 0.5;
        printf("  in wind: deepest particle into the body (capsules without the margin) %.2f units %s\n", worstDepth, ok ? "OK" : "FAIL"); bad |= !ok;
        printf("  TIME 60 fps in a storm: %.1f us a quant = %.1f us a unit\n", us / ticks, us / ticks / nlive);
    }
    if (g_pc->nskins) {                                 /* a skin change drops the unit within 16 quants */
        set_skin(2, "sm_bt_crusader_1");
        for (int f = 0; f < 20; f++) { clk += 17; cloth_tick(); }
        ok = count_live(2, 2) == 0;
        printf("  skin changed to one not in Skins: dropped %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
    }
    /* a unit that leaves the map is dropped */
    g_node[1].val = g_ent[63];                                      /* id 1001 now another entity (no skeleton) */
    clk += 17;
    cloth_tick();
    ok = count_live(1, 1) == 0;
    printf("  unit removed from the entity map: dropped %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
    /* 0.3.1: unit 0's read-only cloth bone becomes writable: found on a later try (backoff 0.5 s doubling to 4 s) */
    {
        uint8_t *lb = NULL;
        for (int j = 0; j < g_fs[0].n; j++) if (!(bflags(g_fs[0].b[j]) & 4)) lb = g_fs[0].b[j];
        if (!lb) { printf("FAIL: unit 0 has no read-only bone\n"); return 1; }
        *(uint16_t *)(lb + B_FLAGS) |= 4;
        int f = 0;
        for (; f < 1500 && !count_live(0, 0); f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
        ok = count_live(0, 0) == 1;
        printf("  a cloth bone writable only after spawn: found %.1f s later %s\n", f * 0.017, ok ? "OK" : "FAIL"); bad |= !ok;
    }
    /* 0.3.1: a refused first write drops the unit for now; found again once its bones take writes */
    {
        Inst *i4 = NULL;
        for (int i = 0; i < g_ninst; i++) if (g_inst[i].used && g_inst[i].ent == g_ent[4]) i4 = &g_inst[i];
        if (!i4) { printf("FAIL: unit 4 not live for the refused-write test\n"); return 1; }
        uint8_t *rb = i4->bone[g_pc->C > 2 ? 2 : g_pc->C - 1][1];
        i4->warm = 0;
        *(uint16_t *)(rb + B_FLAGS) &= (uint16_t)~4;
        clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick();
        int dropped = count_live(4, 4) == 0;
        for (int f = 0; f < 120; f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
        int stillOff = count_live(4, 4) == 0;
        *(uint16_t *)(rb + B_FLAGS) |= 4;
        int f = 0;
        for (; f < 1500 && !count_live(4, 4); f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
        ok = dropped && stillOff && count_live(4, 4) == 1;
        printf("  a refused first write: dropped, kept off while locked, found again %.1f s after the bone took writes %s\n", f * 0.017, ok ? "OK" : "FAIL"); bad |= !ok;
    }
    /* 0.4: start to run / stop (the heavy-cloth check): unit 3 stands 3 s, speeds up to 5 m/s in 0.35 s, runs 4 s,
       stops in 0.35 s, stands 3 s; the lean of the hem in the run direction (+ = behind), against standing */
    {
        Inst *ir = NULL;
        for (int i = 0; i < g_ninst; i++) if (g_inst[i].used && g_inst[i].ent == g_ent[3]) ir = &g_inst[i];
        if (!ir) { printf("FAIL: unit 3 not live for the run test\n"); return 1; }
        g_fakeMain = 0;
        double X = 0, v = 0, b0 = 0, drop = 0, peakBack = -90, runSum = 0, peakFwd = 90, settle = 0, rStretch = 0; int rn = 0, rnan = 0;
        for (int f = 0; f < 600; f++) {                 /* 10 s at 60 fps */
            double t = f / 60.0, vt = (t >= 3.0 && t < 7.35) ? 100.0 : 0.0;
            if (t >= 3.0 && t < 3.35) vt = 100.0 * (t - 3.0) / 0.35;
            if (t >= 7.35 && t < 7.7) vt = 100.0 * (1.0 - (t - 7.35) / 0.35);
            v = vt; X += v / 60.0;
            clk += (f % 3 == 2) ? 16 : 17;
            for (int u = 0; u < total; u++) if (u == 3) place(u, X, 0); else stand(u);
            cloth_tick();
            if (f == 170) {
                float top[3], hem[3]; row_mean(ir, ir->pc->P - 1, top); row_mean(ir, ir->pc->R, hem);
                b0 = -(hem[0] - top[0]); drop = top[2] - hem[2];
            }
            if (f <= 170) continue;
            double a = run_lean(ir, b0, drop);
            if (!isfinite(a)) rnan = 1;
            if (t >= 3.0 && t < 4.5 && a > peakBack) peakBack = a;
            if (t >= 5.85 && t < 7.35) { runSum += a; rn++; }
            if (t >= 7.35 && t < 9.35 && a < peakFwd) peakFwd = a;
            if (t >= 7.35 && fabs(a) > 3.0) settle = t - 7.35;
            for (int k = 0; k < g_pc->ncon; k++) {
                if (g_pc->cj[k] - g_pc->ci[k] != 1 || !g_pc->cwj[k]) continue;
                float *a_ = ir->x[g_pc->ci[k]], *b_ = ir->x[g_pc->cj[k]];
                double sd = sqrt((a_[0] - b_[0]) * (a_[0] - b_[0]) + (a_[1] - b_[1]) * (a_[1] - b_[1]) + (a_[2] - b_[2]) * (a_[2] - b_[2])) / (g_pc->cL[k] * g_scale);
                if (sd > rStretch) rStretch = sd;
            }
        }
        printf("  START / STOP (Drag %.2f, Damp %.2f, BodyDamp %.2f; %.1f-unit drop): flies back %.0f deg when he starts, %.0f deg while running at 5 m/s, swings %.0f deg forward when he stops, within 3 deg %.1f s after the stop\n",
               g_pc->drag, g_pc->damp, g_pc->bodyDamp, drop, peakBack, runSum / (rn ? rn : 1), -peakFwd, settle);
        ok = !rnan && rStretch < 1.15;
        printf("  start / stop: finite, max stretch of the down links x%.3f %s\n", rStretch, ok ? "OK" : "FAIL"); bad |= !ok;
        /* teleport: 3000 units in one quant -> settled again where he is, no stretched cloth */
        long j0 = g_jumps;
        clk += 17; for (int u = 0; u < total; u++) if (u == 3) place(u, X + 3000.0, 500.0); else stand(u);
        cloth_tick();
        double tStretch = 0;
        for (int k = 0; k < g_pc->ncon; k++) {
            if (g_pc->cj[k] - g_pc->ci[k] != 1 || !g_pc->cwj[k]) continue;
            float *a_ = ir->x[g_pc->ci[k]], *b_ = ir->x[g_pc->cj[k]];
            double sd = sqrt((a_[0] - b_[0]) * (a_[0] - b_[0]) + (a_[1] - b_[1]) * (a_[1] - b_[1]) + (a_[2] - b_[2]) * (a_[2] - b_[2])) / (g_pc->cL[k] * g_scale);
            if (sd > tStretch) tStretch = sd;
        }
        float h[3]; row_mean(ir, ir->pc->R, h);
        double far_ = fabs(h[0] - (40.0 * 3 + X + 3000.0));
        ok = g_jumps == j0 + 1 && tStretch < 1.15 && far_ < 100.0;
        printf("  teleport 3000 units in one quant: re-settled where he is (stretch x%.3f, hem %.0f units from him) %s\n", tStretch, far_, ok ? "OK" : "FAIL"); bad |= !ok;
    }
    /* 0.4: two pieces on one unit: a copy of this piece under another bone prefix on a new unit; both run */
    if (g_npiece < MAXPIECE && total < 63) {
        Piece *d = &g_piece[g_npiece++];
        *d = *g_pc; d->named = 0; d->found = d->dropped = 0;
        snprintf(d->name, sizeof d->name, "%.24s_2", g_pc->name);
        snprintf(d->bones, sizeof d->bones, "%.40s_2", g_pc->bones);
        name_pieces();
        int nu = total;
        build_unit(nu, 1);
        add_chain(nu, d->bones);
        *(uint8_t **)g_ent[nu] = g_fakeHumanVt;
        if (g_pc->nskins) set_skin(nu, g_pc->skins[0]);
        { FakeSkel *fsn = skel_of(g_rig[nu].root); for (int j = 0; j < fsn->n; j++) fake_update(fsn->b[j]); }
        build_map(total + 1);
        for (int f = 0; f < 30; f++) { clk += 17; for (int u = 0; u <= nu; u++) stand(u); cloth_tick(); }
        int nA = 0, nB = 0;
        for (int i = 0; i < g_ninst; i++) if (g_inst[i].used && g_inst[i].ent == g_ent[nu]) { if (g_inst[i].pc == g_pc) nA++; else if (g_inst[i].pc == d) nB++; }
        ok = nA == 1 && nB == 1;
        printf("  two pieces on one unit (%s + %s): both found and running %s\n", g_pc->name, d->name, ok ? "OK" : "FAIL"); bad |= !ok;
    }
    /* 0.5.1: cloth on the dead / downed. Unit 5 dies at a run and stops dead: the cloth runs OffDelay s more (it swings),
       then freezes (bones keep the last locals), the slot is freed 1 s later, he is never taken again */
    if (total > 9 && cfg_offDead) {
        Inst *i5 = inst_of(5);
        if (!i5) { printf("FAIL: unit 5 not live for the death test\n"); return 1; }
        g_fakeMain = 0;
        double X = 0;
        for (int f = 0; f < 90; f++) { X += 100.0 / 60.0; clk += 17; for (int u = 0; u < total; u++) if (u == 5) place(u, X, 0); else stand(u); cloth_tick(); }
        int np = g_pc->C * (g_pc->R + 1), slots0 = 0, C = g_pc->C, R = g_pc->R;
        for (int i = 0; i < g_ninst; i++) slots0 += g_inst[i].used;
        uint8_t *bones[MAXC][MAXR + 1]; memcpy(bones, i5->bone, sizeof bones);
        static double Ls[MAXC][MAXR][12];
        float x0[MAXP][3]; memcpy(x0, i5->x, sizeof x0);
        set_vit(5, 1);
        int f = 0, frozenAt = -1, release = -1; double moved = 0;
        for (; f < 400; f++) {
            clk += 17; for (int u = 0; u < total; u++) if (u == 5) place(u, X, 0); else stand(u);
            cloth_tick();
            if (frozenAt < 0 && i5->frozen == 1) { frozenAt = f; for (int c = 0; c < C; c++) for (int r = 0; r < R; r++) memcpy(Ls[c][r], bones[c][r] + B_LOCALD, sizeof Ls[0][0]); }
            if (frozenAt < 0) for (int i = 0; i < np; i++) { double d = 0; for (int k = 0; k < 3; k++) d += (i5->x[i][k] - x0[i][k]) * (i5->x[i][k] - x0[i][k]); if (sqrt(d) > moved) moved = sqrt(d); }
            if (release < 0 && !inst_of(5)) { release = f; break; }
        }
        double err = 0;
        for (int c = 0; c < C; c++) for (int r = 0; r < R; r++) for (int i = 0; i < 12; i++) { double d = fabs(((double *)(bones[c][r] + B_LOCALD))[i] - Ls[c][r][i]); if (d > err) err = d; }
        int slots1 = 0; for (int i = 0; i < g_ninst; i++) slots1 += g_inst[i].used;
        double tf = (frozenAt + 1) * 0.017, tr = (release + 1) * 0.017;
        ok = frozenAt >= 0 && fabs(tf - cfg_offDelay) < 0.05 && moved > 0.3 && release >= 0 && tr < cfg_offDelay + 1.1 && err == 0 && slots1 == slots0 - 1;
        printf("  dead (stopped dead from a run): cloth swings on (%.1f units) and freezes %.2f s after death, slot freed at %.2f s, bones keep the frozen locals (error %.1e; %.2f off the rest locals) %s\n",
               moved, tf, tr, err, rest_err(g_pc, bones), ok ? "OK" : "FAIL"); bad |= !ok;
        for (f = 0; f < 300; f++) { if (f == 100) { memset(g_seen, 0, sizeof(Seen) * SEEN_N); g_nseen = 0; } clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
        err = 0;
        for (int c = 0; c < C; c++) for (int r = 0; r < R; r++) for (int i = 0; i < 12; i++) { double d = fabs(((double *)(bones[c][r] + B_LOCALD))[i] - Ls[c][r][i]); if (d > err) err = d; }
        ok = !inst_of(5) && err == 0;
        printf("  dead man never taken again (5 s, seen table cleared once), bones still frozen %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
        /* something rewrites a frozen bone (as if the engine reset it): put back the same quant, the corpse keeps its slot */
        {
            Inst *i8 = inst_of(8);
            set_vit(8, 1);
            for (f = 0; f < 400 && i8 && i8->frozen != 1; f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
            uint8_t *b8 = i8 ? i8->bone[0][R > 1 ? 1 : 0] : NULL;
            double keep[12]; if (b8) memcpy(keep, b8 + B_LOCALD, sizeof keep);
            if (b8) { memcpy(b8 + B_LOCALD, g_rest[0][R > 1 ? 1 : 0], sizeof keep); fake_dirty(b8); }
            clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick();
            int back = b8 && !memcmp(b8 + B_LOCALD, keep, sizeof keep);
            for (f = 0; f < 180; f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
            ok = i8 && back && inst_of(8) == i8 && i8->fixed;
            printf("  a frozen bone rewritten by something else: put back in the same quant, the corpse keeps its slot %s\n", ok ? "OK" : "FAIL"); bad |= !ok;
        }
        if (cfg_offDowned) {                            /* unit 6 downed: frozen, kept; revived: runs on from the frozen shape. Unit 7 up again before the freeze */
            Inst *i6 = inst_of(6);
            set_vit(6, 4);
            for (f = 0; f < 200; f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
            int fr6 = i6 && inst_of(6) == i6 && i6->frozen == 1;
            float xf[MAXP][3]; if (i6) memcpy(xf, i6->x, sizeof xf);
            set_vit(6, 0);
            clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick();
            double jump = 0;
            if (i6) for (int i = 0; i < np; i++) { double d = 0; for (int k = 0; k < 3; k++) d += (i6->x[i][k] - xf[i][k]) * (i6->x[i][k] - xf[i][k]); if (sqrt(d) > jump) jump = sqrt(d); }
            int run6 = i6 && inst_of(6) == i6 && !i6->frozen && !i6->off;
            Inst *i7 = inst_of(7);
            set_vit(7, 4);
            for (int g = 0; g < 30; g++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
            int mid = i7 && i7->used && i7->off == 2 && !i7->frozen;
            set_vit(7, 0);
            for (int g = 0; g < 30; g++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
            ok = fr6 && run6 && jump < 0.5 && mid && inst_of(7) == i7 && !i7->off;
            printf("  downed: frozen after %.1f s, slot kept; revived: runs on from the frozen shape (first quant %.2f units); up again before the freeze: runs on %s\n",
                   cfg_offDelay, jump, ok ? "OK" : "FAIL"); bad |= !ok;
        }
        {                                               /* OffFreeze=0 (0.5): back to the rest shape over OffBlend, then let go */
            int fz = cfg_offFreeze; float dl = cfg_offDelay;
            cfg_offFreeze = 0; cfg_offDelay = 0.0f;
            Inst *i9 = inst_of(9);
            uint8_t *b9[MAXC][MAXR + 1]; if (i9) memcpy(b9, i9->bone, sizeof b9);
            set_vit(9, 1);
            for (f = 0; f < 120 && inst_of(9); f++) { clk += 17; for (int u = 0; u < total; u++) stand(u); cloth_tick(); }
            ok = i9 && !inst_of(9) && rest_err(g_pc, b9) < 1e-4;
            printf("  OffFreeze=0: back to the rest shape and let go after %.2f s %s\n", (f + 1) * 0.017, ok ? "OK" : "FAIL"); bad |= !ok;
            cfg_offFreeze = fz; cfg_offDelay = dl;
        }
        for (int u = 0; u < 64; u++) set_vit(u, 0);
    }
    return bad;
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "bench")) {
        int bad = bench(argv[2], argv[3], argc > 4 ? atoi(argv[4]) : 20, argc > 5 ? argv[5] : NULL);
        printf(bad ? "SOME FAILED\n" : "ALL OK\n");
        return bad;
    }
    if (argc < 2) { printf("usage: cl_test <exe> | cl_test bench <ini> <rest.txt> [units] [piece]\n"); return 1; }
    HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
    cfg_log = 1; cfg_maxlines = 20;
    const char *err = find_all((uint8_t *)m);
    int srv = strstr(argv[1], "_server") != NULL;
    if (err) {
        printf("%s: %s %s\n", argv[1], srv ? "(the dll does not install on the dedicated server)" : "FAIL", err);
        return srv ? 0 : 1;
    }
    printf("%s: OK after-anim call exe+0x%llX (-> exe+0x%llX), Find +0x%llX, SetLocalD +0x%llX, Update +0x%llX, Name +0x%llX, skeleton entity+0x%X, map +0x%llX, clock %s%llX, eHuman vtable %s%llX, skin human+0x%X, wind dir %s%llX main %s%llX\n",
           argv[1], OFF(g_site), OFF(g_siteOrig), OFF(g_find), OFF(g_setLocalD), OFF(g_update), OFF(g_nameCtor), g_skelOff, OFF(g_entMap),
           g_simClk ? "+0x" : "NOT FOUND ", g_simClk ? OFF(g_simClk) : 0ULL, g_humanVt ? "+0x" : "NOT FOUND ", g_humanVt ? OFF(g_humanVt) : 0ULL, g_skinOff,
           g_windDir ? "+0x" : "NOT FOUND ", g_windDir ? OFF(g_windDir) : 0ULL, g_windMain ? "+0x" : "NOT FOUND ", g_windMain ? OFF(g_windMain) : 0ULL);
    if (!srv && (!g_humanVt || g_skinOff != 0x14C0)) { printf("FAIL: eHuman vtable / skin offset (0x14C0 expected for 1.069)\n"); return 1; }
    printf("  dead test: man+0x%X -> +0x%X -> flags +0x%X\n", g_vExt, g_vVit, g_vFlags);
    if (!srv && !(g_vExt == 0x578 && g_vVit == 0x18 && g_vFlags == 0x174)) { printf("FAIL: dead test offsets (1.069: 0x578 / 0x18 / 0x174)\n"); return 1; }
    /* 1.069: game dir 0x15C9980 main 0x14AF1A0; editor dir 0x1425500 main 0x1320120 (eWindParameters apply, read Dec 18 2026) */
    if (!srv) {
        unsigned long long d = g_windDir ? OFF(g_windDir) : 0, mm = g_windMain ? OFF(g_windMain) : 0;
        if (!((d == 0x15C9980 && mm == 0x14AF1A0) || (d == 0x1425500 && mm == 0x1320120))) { printf("FAIL: map wind globals (1.069 game 0x15C9980 / 0x14AF1A0, editor 0x1425500 / 0x1320120)\n"); return 1; }
    }
    return 0;
}
