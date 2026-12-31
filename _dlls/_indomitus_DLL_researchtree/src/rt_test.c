/*
 * GEM ResearchTree - offline test (build.bat test -> dist\rt_test.exe).
 *   rt_test.exe                  pure logic on fake objects: zoom maths, path walk / highlight / lines, tooltip text,
 *                                preview state machine + library guard, merged hook order, Guga clash rule, ini helpers;
 *                                0.2: [tabs] / [anyof] lines, tab scroll maths, tabs / toggle / background on fake
 *                                widgets, the any-of predicates (truth table), first paint, any-of walk + tooltip
 *   rt_test.exe <game exe>       maps the real exe (LoadLibraryEx DONT_RESOLVE_DLL_REFERENCES), runs every finder, prints
 *                                each found RVA / offset and checks it against the 1.069 reference; repeats with the
 *                                hooked slots pre-swapped by a "foreign dll"; installs the hooks into the mapped vtables;
 *                                0.2: calls the real Research::Afford (a leaf), entry-patches the two any-of predicates
 *                                in the mapped image, calls them through the patch, restores them
 *   rt_test.exe <exe> none       editor / server: must be refused by name AND hold no research tree classes
 *   rt_test.exe ini <file>       prints the ini as the dll reads it
 * 0.3:
 *   rt_test.exe                  + the ";any" mark reader, the row parser hook on a fake reader / lexer, section bands /
 *                                labels / active tab on fake widgets, the new ini keys
 *   rt_test.exe <game exe>       + the row parser entry patch, calls through it (stub trampoline), the lazy predicate
 *                                hooks, the install policy, the three 0.3 finder units with one thing wrong each
 *   rt_test.exe sets <dir>       the copies of the mod's research files in tests\sets: same result as mod\check_marks.py,
 *                                no marks today = 0.2's lists; the marked scratch copy
 *   rt_test.exe set <file>       prints entries / marks / warnings of one research file (by hand)
 * Engine functions are never called, except the leaf Research::Afford (four float compares). Modelled on Guga's rp_test_main.c / zoom_test.c and gem_unithistory's UH_TEST.
 */
#include <math.h>

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("  FAIL line %d: %s\n", __LINE__, #c); g_fail++; } } while (0)
static void *uf_loc_entry(const char *key);             /* 0.7: used by the tooltip test before its definition */
static int u_reqLoc;

/* real 1.069 offsets for the fake objects */
enum { F_PARENT = 0xF0, F_CHILD = 0xD8, F_NAME = 0x58, F_POS = 0x98, F_SIZE = 0xA0, F_PREF = 0x120, F_MIN = 0x128, F_MAX = 0x130,
       F_OWNER = 0x1E8, F_PANE = 0x210, F_LINES = 0x220, F_UNITS = 0x230, F_NODE = 0x2E0, F_STATE = 0x2E8, F_PREREQ = 0x20,
       F_LA = 0x1A0, F_LB = 0x1A8, F_FX = 0x148, F_COLOR = 0x60, F_SPR_ANIM = 0xF0, F_SPR_BUILT = 0x14, F_SPR_MAT = 0x48,
       F_LIB_ENGINE = 0x280, F_LIB_READY = 0x298, F_LIB_CTX = 0x2A0, F_LIB_CUR = 0x310, F_VIEW_PREP = 0x1D0 };
/* 0.2 offsets (1.069): tree icon map 0x1D8, icon tick box 0x1C8 / ticked 0x178, cost 0x2BC, resources 0x2CC, view session
   0x1D8 + army 0xA0 + string 0x40, notify list 0xC8, button frame flag 0x180 / text 0x78, panel layout 0x110, share map
   0x18 / child 0x20 / share 0x30, research IconGap 8 */

static void *fake_vt_icon[100], *fake_vt_other[100], *fake_vt_tree[100], *fake_vt_line[100], *fake_vt_anim[8], *fake_vt_pane[100],
            *fake_vt_lib[100], *fake_vt_view[100], *fake_vt_fbtn[100], *fake_vt_ppanel[100], *fake_vt_playout[8],
            *fake_vt_pic[100], *fake_vt_panel[100], *fake_vt_stext[100];      /* 0.3: ePictureDialog, GUI2::ePanel, eStaticText */

static void set_fake_layout(void)
{
    O_DLG_PARENT = F_PARENT; O_DLG_CHILD = F_CHILD; O_DLG_NAME = F_NAME; O_DLG_POS = F_POS; O_DLG_SIZE = F_SIZE;
    O_DLG_PREF = F_PREF; O_DLG_MIN = F_MIN; O_DLG_MAX = F_MAX; O_TREE_OWNER = F_OWNER; O_TREE_PANE = F_PANE;
    O_TREE_LINES = F_LINES; O_TREE_UNITS = F_UNITS; O_ICON_NODE = F_NODE; O_ICON_STATE = F_STATE; O_VAL_PREREQ = F_PREREQ;
    O_LINE_A = F_LA; O_LINE_B = F_LB; O_LINE_FX = F_FX; O_ANIM_COLOR = F_COLOR; O_SPR_ANIM = F_SPR_ANIM; O_SPR_BUILT = F_SPR_BUILT;
    O_SPR_MAT = F_SPR_MAT; O_LIB_ENGINE = F_LIB_ENGINE; O_LIB_READY = F_LIB_READY; O_LIB_CTX = F_LIB_CTX; O_LIB_CUR = F_LIB_CUR;
    O_VIEW_PREP = F_VIEW_PREP;
    O_TREE_MAP = 0x1D8; O_ICON_TICKBOX = 0x1C8; O_TICK_BYTE = 0x178; O_ICON_COST = 0x2BC; O_ICON_RES = 0x2CC;
    O_VIEW_SESSION = 0x1D8; O_SES_ARMY = 0xA0; O_NAME_STR = 0x40; O_DLG_NOTIFY = 0xC8; O_FBTN_FRAME = 0x180; O_BTN_TEXT = 0x78;
    O_PANEL_LAYOUT = 0x110; O_PL_MAP = 0x18; O_PL_KEY = 0x20; O_PL_PCT = 0x30; O_RESEARCH_GAP = 8;
    V_FBTN = fake_vt_fbtn; V_PPANEL = fake_vt_ppanel; V_PLAYOUT = fake_vt_playout;
    V_ICON = fake_vt_icon; V_TREE = fake_vt_tree; V_LINE = fake_vt_line; V_ANIM = fake_vt_anim; V_PANE = fake_vt_pane;
    V_LIB = fake_vt_lib; V_VIEW = fake_vt_view;
    /* 0.3 (1.069): dialog mouse-target byte 0x4C; reader lexer stack 0x18 / 0x20; lexer cursor 0x40, text 0x98, file name 0xC0 */
    V_PICTURE = fake_vt_pic; V_PANEL = fake_vt_panel; V_STEXT = fake_vt_stext; O_DLG_HIT = 0x4C;
    O_RD_STACK = 0x18; O_RD_STACKEND = 0x20; O_LX_CURSOR = 0x40; O_LX_TEXT = 0x98; O_LX_NAME = 0xC0;
    O_DLG_STYLE = 0;                                    /* the "LayoutInit has run" check is off unless a test sets F_STYLE */
    memset(g_on, 0, sizeof g_on);
}
static void *fk_any(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; return NULL; }

/* ==================================================================================== */
/* zoom                                                                                 */
/* ==================================================================================== */
#define NI 6
static uint8_t *z_tree, *z_pane, *z_units, *z_lines, *z_other, *z_icons[NI], *z_lineObj[NI - 1];
static Pt z_scroll, z_cursor, z_origin = { 100, 100 }, z_view = { 400, 300 }, z_range;
static int z_setsizes, z_poschanges, z_invalidates, z_linesetups, z_foreignWheel, z_arranges;
enum { L_CENTRE = 0x1C0 };

static void zf_setsize(void *d, unsigned long long v)
{
    Pt s = { (int32_t)(uint32_t)v, (int32_t)(v >> 32) }, mn = PT(d, F_MIN), mx = PT(d, F_MAX);
    if (mn.x && s.x < mn.x) s.x = mn.x;
    if (mn.y && s.y < mn.y) s.y = mn.y;
    if (mx.x && s.x > mx.x) s.x = mx.x;
    if (mx.y && s.y > mx.y) s.y = mx.y;
    PT(d, F_SIZE) = s; z_setsizes++;
}
static void zf_poschanged(void *d) { (void)d; z_poschanges++; }
static void zf_invalidate(void *d) { (void)d; z_invalidates++; }
static void zf_linesetup(void *l, void *a, void *b)
{
    PTR(l, F_LA) = a; PTR(l, F_LB) = b;
    Pt c = { PT(a, F_POS).x + PT(a, F_SIZE).x / 2, PT(a, F_POS).y + PT(a, F_SIZE).y / 2 };
    PT(l, L_CENTRE) = c; z_linesetups++;
}
static Pt z_content(void)          /* what the canvas measures: max(pos + preferred-or-size) */
{
    Pt m = { 0, 0 };
    for (int i = 0; i < NI; i++) {
        Pt p = PT(z_icons[i], F_POS), s = PT(z_icons[i], F_PREF);
        if (!s.x && !s.y) s = PT(z_icons[i], F_SIZE);
        if (p.x + s.x > m.x) m.x = p.x + s.x;
        if (p.y + s.y > m.y) m.y = p.y + s.y;
    }
    return m;
}
static void z_clamp(void)
{
    if (z_scroll.x > z_range.x) z_scroll.x = z_range.x;
    if (z_scroll.y > z_range.y) z_scroll.y = z_range.y;
    if (z_scroll.x < 0) z_scroll.x = 0;
    if (z_scroll.y < 0) z_scroll.y = 0;
}
static Pt *zf_getscroll(void *p, Pt *o) { (void)p; *o = z_scroll; return o; }
static void zf_setscroll(void *p, const Pt *pos, int flag) { (void)p; (void)flag; z_scroll = *pos; z_clamp(); }
static Pt *zf_cursor(Pt *o) { *o = z_cursor; return o; }
static Pt *zf_tolocal(void *d, Pt *o, const Pt *g) { (void)d; o->x = g->x - z_origin.x + z_scroll.x; o->y = g->y - z_origin.y + z_scroll.y; return o; }
static void *zf_arrange(void *lm, void *p, void *a3, void *a4)
{
    (void)lm; (void)p; (void)a3; (void)a4;
    Pt c = z_content(); z_range.x = c.x > z_view.x ? c.x - z_view.x : 0; z_range.y = c.y > z_view.y ? c.y - z_view.y : 0;
    z_clamp(); z_arranges++; return NULL;
}
static void *zf_wheel(void *p, void *n, void *a3, void *a4) { (void)p; (void)n; (void)a3; (void)a4; z_foreignWheel++; return NULL; }
static void z_layout_pass(void) { hk_pane_arrange(NULL, z_pane, NULL, NULL); }

static const Pt z_basePos[NI] = { { 0, 0 }, { 136, 0 }, { 272, 0 }, { 136, 164 }, { 272, 164 }, { 408, 328 } };
static void z_check(double z, const char *tag)
{
    int bad = g_fail;
    for (int i = 0; i < NI; i++) {
        Pt p = PT(z_icons[i], F_POS), s = PT(z_icons[i], F_SIZE);
        CHECK(p.x == zscale(z_basePos[i].x, z) && p.y == zscale(z_basePos[i].y, z));
        CHECK(s.x == zscale(116, z) && s.y == zscale(144, z));
    }
    for (int i = 0; i < NI - 1; i++) {   /* every line rebuilt from its icon's current centre */
        uint8_t *a = PTR(z_lineObj[i], F_LA);
        Pt c = PT(z_lineObj[i], L_CENTRE);
        CHECK(c.x == PT(a, F_POS).x + PT(a, F_SIZE).x / 2 && c.y == PT(a, F_POS).y + PT(a, F_SIZE).y / 2);
    }
    CHECK(PT(z_other, F_POS).x == 777 && PT(z_other, F_SIZE).x == 50);   /* a non-icon child is never touched */
    printf("  %s: %s (zoom %d%%, scroll %d,%d)\n", bad == g_fail ? "ok" : "FAIL", tag, (int)(g_zoom * 100 + 0.5), z_scroll.x, z_scroll.y);
}
static Pt z_local_at_cursor(void) { Pt l; zf_tolocal(z_units, &l, &z_cursor); return l; }
static void z_fresh_icons(void)
{
    for (int i = 0; i < NI; i++) {
        PT(z_icons[i], F_POS) = z_basePos[i]; PT(z_icons[i], F_SIZE) = (Pt){ 116, 144 };
        PT(z_icons[i], F_PREF) = i == 0 ? (Pt){ 0, 0 } : (Pt){ 116, 144 };   /* icon 0: preferred size unset */
        PT(z_icons[i], F_MIN) = i == 1 ? (Pt){ 100, 120 } : (Pt){ 0, 0 };    /* icon 1: a min size that must scale too */
        PT(z_icons[i], F_MAX) = (Pt){ 0, 0 };
    }
    for (int i = 0; i < NI - 1; i++) if (z_lineObj[i]) zf_linesetup(z_lineObj[i], z_icons[i], z_icons[i + 1]);   /* LayoutInit builds the lines */
}

static void zoom_test(void)
{
    printf("== zoom ==\n");
    set_fake_layout(); g_on[FE_ZOOM] = 1; g_verbose = 0;
    fake_vt_icon[SL_SETSIZE] = (void *)zf_setsize; fake_vt_icon[SL_POSCHANGED] = (void *)zf_poschanged;
    fake_vt_other[SL_INVALIDATE] = (void *)zf_invalidate;
    g_lineSetup = zf_linesetup; g_getScroll = zf_getscroll; g_setScroll = zf_setscroll; g_cursor = zf_cursor; g_toLocal = zf_tolocal;
    o_paneArrange = zf_arrange; o_paneWheel = zf_wheel; o_treeLayoutInit = fk_any; o_treeClose = fk_any;
    g_zoom = 1.0; g_zoomMin = 0.4; g_zoomMax = 1.5; g_zoomStep = 1.15; g_zoomDelayMs = 0; g_zoomKey = 0; g_zoomRemember = 1;

    /* pure maths first */
    g_zoomStep = 1.2;
    CHECK(fabs(zm_next(1.0, -1) - 1.2) < 1e-12 && fabs(zm_next(1.0, 1) - 1.0 / 1.2) < 1e-12);
    CHECK(zm_next(1.2, 1) == 1.0);                         /* lands within 0.98-1.02: forced to exactly 100% */
    CHECK(zm_next(0.9, -1) == 1.0 && zm_next(1.1, 1) == 1.0);   /* crossing 100% stops there */
    CHECK(zm_next(1.0, -50) == g_zoomMax && zm_next(1.0, 50) == g_zoomMin);   /* clamps (and at most 10 steps) */
    CHECK(zm_next(1.0, 0) == 1.0);
    CHECK(zscale(100, 1.5) == 150 && zscale(-7, 0.5) == -4 && zscale(7, 0.5) == 4 && pt_pack((Pt){ 3, 5 }) == 0x500000003ULL);
    printf("  ok: zoom level maths (step, 100%% stop, limits, rounding)\n");
    g_zoomStep = 1.15;

    z_tree = calloc(1, 0x400); z_pane = calloc(1, 0x400); z_units = calloc(1, 0x400); z_lines = calloc(1, 0x400); z_other = calloc(1, 0x400);
    static uint8_t *ukids[NI + 1], *lkids[NI - 1];
    VT(z_tree) = fake_vt_tree; VT(z_pane) = fake_vt_pane; VT(z_units) = fake_vt_other; VT(z_lines) = fake_vt_other; VT(z_other) = fake_vt_other;
    PTR(z_tree, F_UNITS) = z_units; PTR(z_tree, F_LINES) = z_lines; PTR(z_tree, F_PANE) = z_pane;
    for (int i = 0; i < NI; i++) { z_icons[i] = calloc(1, 0x400); VT(z_icons[i]) = fake_vt_icon; PTR(z_icons[i], F_PARENT) = z_units; ukids[i] = z_icons[i]; }
    z_fresh_icons();
    PTR(z_other, F_PARENT) = z_units; PT(z_other, F_POS) = (Pt){ 777, 0 }; PT(z_other, F_SIZE) = (Pt){ 50, 50 }; ukids[NI] = z_other;
    PTR(z_units, F_CHILD) = (uint8_t *)ukids; PTR(z_units, F_CHILD + 8) = (uint8_t *)(ukids + NI + 1);
    for (int i = 0; i < NI - 1; i++) {
        z_lineObj[i] = calloc(1, 0x400); VT(z_lineObj[i]) = fake_vt_line; PTR(z_lineObj[i], F_PARENT) = z_lines;
        zf_linesetup(z_lineObj[i], z_icons[i], z_icons[i + 1]); lkids[i] = z_lineObj[i];
    }
    PTR(z_lines, F_CHILD) = (uint8_t *)lkids; PTR(z_lines, F_CHILD + 8) = (uint8_t *)(lkids + NI - 1);

    hk_tree_layoutinit(z_tree, NULL, NULL, NULL);
    CHECK(g_zm.tree == z_tree && g_zm.n == NI);
    z_layout_pass(); z_check(1.0, "tree opens at 100%: captured, nothing changed");
    CHECK(z_setsizes == 0 && z_poschanges == 0);

    hk_pane_wheel(z_other, (void *)(intptr_t)-1, NULL, NULL);
    CHECK(z_foreignWheel == 1 && g_zoom == 1.0); printf("  ok: wheel over another scroll pane goes to the game\n");

    z_cursor = (Pt){ 100 + 200, 100 + 150 };
    Pt before = z_local_at_cursor();
    hk_pane_wheel(z_pane, (void *)(intptr_t)-2, NULL, NULL);          /* two notches up */
    double r = g_zoom / 1.0;
    CHECK(fabs(g_zoom - 1.15 * 1.15) < 1e-9);
    z_layout_pass(); z_layout_pass();
    z_check(g_zoom, "two notches in");
    Pt after = z_local_at_cursor();
    CHECK(abs(after.x - zscale(before.x, r)) <= 1 && abs(after.y - zscale(before.y, r)) <= 1);
    printf("  ok: the point under the mouse stayed under it (%d,%d -> %d,%d)\n", before.x, before.y, after.x, after.y);
    CHECK(PT(z_icons[0], F_PREF).x == PT(z_icons[0], F_SIZE).x);         /* unset preferred size follows the zoom */
    CHECK(PT(z_icons[1], F_MIN).x == zscale(100, g_zoom));
    CHECK(g_zm.pending == 0);                                            /* the two layout passes used the pending scroll */

    hk_pane_wheel(z_pane, (void *)(intptr_t)-9, NULL, NULL); z_layout_pass(); z_layout_pass();
    CHECK(g_zoom == g_zoomMax); z_check(g_zoom, "clamped at the maximum");
    hk_pane_wheel(z_pane, (void *)(intptr_t)20, NULL, NULL); z_layout_pass(); z_layout_pass();
    CHECK(g_zoom == g_zoomMin); z_check(g_zoom, "clamped at the minimum");
    CHECK(PT(z_icons[1], F_SIZE).x == zscale(116, g_zoomMin));           /* the scaled min size did not block it */

    while (g_zoom < 1.0) { hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL); z_layout_pass(); z_layout_pass(); }
    CHECK(g_zoom == 1.0); z_check(1.0, "exactly 100% again");
    CHECK(PT(z_icons[0], F_PREF).x == 0 && PT(z_icons[1], F_MIN).x == 100);   /* zoom-1 values restored exactly */

    g_zoomKey = 0x11; z_foreignWheel = 0; g_testKeyHeld = 0;
    hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL);
    CHECK(z_foreignWheel == 1 && g_zoom == 1.0); printf("  ok: modifier required and not held = vanilla scrolling\n");
    g_testKeyHeld = 1;
    hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL); z_layout_pass(); z_layout_pass();
    CHECK(z_foreignWheel == 1 && g_zoom > 1.0); printf("  ok: modifier held = zoom\n");
    g_zoomKey = 0; g_testKeyHeld = 0;

    double kept = g_zoom;
    hk_tree_close(z_tree, NULL, NULL, NULL);
    CHECK(!g_zm.tree);
    z_fresh_icons();                                                      /* a fresh tree */
    hk_tree_layoutinit(z_tree, NULL, NULL, NULL);
    CHECK(g_zoom == kept); z_check(kept, "reopened tree comes up at the kept zoom (zoom_remember=1)");
    hk_tree_close(z_tree, NULL, NULL, NULL); z_fresh_icons(); g_zoomRemember = 0;
    hk_tree_layoutinit(z_tree, NULL, NULL, NULL);
    CHECK(g_zoom == 1.0); z_check(1.0, "zoom_remember=0: reopened at 100%");
    g_zoomRemember = 1;

    g_zoomDelayMs = 150; g_testNow = 10000;
    double z0 = g_zoom;
    hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL); z_layout_pass();
    double z1 = g_zoom; CHECK(z1 > z0);
    g_testNow += 60; z_foreignWheel = 0;
    hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL);          /* too soon: dropped, not passed to the game */
    CHECK(g_zoom == z1 && z_foreignWheel == 0);
    g_testNow += 100;
    hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL); z_layout_pass();
    CHECK(g_zoom > z1); z_check(g_zoom, "a notch 60 ms later was dropped, one 160 ms later applied");

    g_on[FE_ZOOM] = 0; z_foreignWheel = 0; double zoff = g_zoom;
    hk_pane_wheel(z_pane, (void *)(intptr_t)-1, NULL, NULL);
    CHECK(z_foreignWheel == 1 && g_zoom == zoff); printf("  ok: feature off = the hook passes the wheel through\n");
    hk_tree_dtor(z_tree, NULL, NULL, NULL);                               /* o_treeDtor set below for all tests */
    CHECK(!g_zm.tree);
    g_zoom = 1.0; g_zoomDelayMs = 150; g_zm.lastStep = 0;
}

/* ==================================================================================== */
/* path highlight, glow, lines, tooltip (after rp_test_main.c --logic)                  */
/* ==================================================================================== */
static int dirty_calls;
static void fake_mark_dirty(void *self) { (void)self; dirty_calls++; }
enum { F_GLOW = 0x300, F_SPR_TEX = 0x80 };
#define SELCOLOR 0xFFFFFFFE      /* the test's line_color (white would equal the vanilla color) */

/* a research line: FX holder with entry {id 7 (other), id 0 -> animator} */
static uint8_t *mk_line(uint8_t *a, uint8_t *b)
{
    uint8_t *l = calloc(1, 0x200), *entries = calloc(2, FX_STRIDE), *anim = calloc(1, 0x68), *spr = calloc(1, 0x110);
    VT(l) = fake_vt_line; VT(anim) = fake_vt_anim;
    U32(anim, F_COLOR) = 0xFFFFFFFF;
    PTR(spr, F_SPR_ANIM) = anim; U8(spr, F_SPR_BUILT) = 1;                 /* quad already built */
    PTR(spr, F_SPR_MAT) = spr; strcpy((char *)spr + F_SPR_TEX, "/interface/pages/main/dynamic_campaign/progress_line");
    U32(entries, FX_ID) = 7; U32(entries + FX_STRIDE, FX_ID) = 0; PTR(entries + FX_STRIDE, FX_ANIM) = anim;
    PTR(entries + FX_STRIDE, FX_SPRITE) = spr;
    PTR(l, F_FX + FX_VEC) = entries; PTR(l, F_FX + FX_VEC + 8) = entries + 2 * FX_STRIDE;
    PTR(l, F_LA) = a; PTR(l, F_LB) = b;
    return l;
}
static uint8_t *anim_of(uint8_t *l) { return PTR(PTR(l, F_FX + FX_VEC) + FX_STRIDE, FX_ANIM); }
static uint32_t color_of(uint8_t *l) { return U32(anim_of(l), F_COLOR); }
static uint8_t *sprite_of(uint8_t *l) { return PTR(PTR(l, F_FX + FX_VEC) + FX_STRIDE, FX_SPRITE); }
static const char *tex_of(uint8_t *l) { return (const char *)sprite_of(l) + F_SPR_TEX; }
/* fake texture load: the sprite remembers the path at +0x80 */
static int set_state_calls, bad_tex_args;
static void fk_path_ctor(void *p) { memset(p, 0, 0x28); ((MsString *)p)->cap = 15; }
static void fk_noop(void *p) { (void)p; }
static void fk_sprite_load(void *sp, void *path, int flags, int extra)
{
    (void)extra; if (flags != 0x11) bad_tex_args++;
    const MsString *s = path; snprintf((char *)sp + F_SPR_TEX, 0x60, "%.*s", (int)s->size, ms_data(s));
}
static int fk_state_bits(int st) { if (st != 0x40000) bad_tex_args++; return 3; }
static void fk_set_state(void *mat, int bits) { (void)mat; if (bits != 3) bad_tex_args++; set_state_calls++; }
static void fk_finalize(void *sp) { U8(sp, F_SPR_BUILT) = 0; }
/* fake glow: an icon's glow child pointer at +0x300; SetActive writes the state into byte 0x10 of the glow */
static uint8_t *fk_find_child(void *dlg, const MsString *name) { return strcmp(ms_data(name), "rp_glow") ? NULL : PTR(dlg, F_GLOW); }
static void fk_set_active(void *dlg, int on) { U8(dlg, 0x10) = (uint8_t)on; }
static int glow_on(uint8_t *icon) { uint8_t *g = PTR(icon, F_GLOW); return g && U8(g, 0x10); }

static void ms_set(MsString *s, const char *c)      /* engine-style string owned by the test (malloc) */
{
    size_t n = strlen(c);
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, c, n + 1); s->cap = 15; }
    else { char *p = malloc(n + 1); memcpy(p, c, n + 1); s->u.ptr = p; s->cap = n; }
    s->size = n;
}

typedef struct { uint8_t *icon, *node; MsString pre[8]; } FakeIcon;
static uint8_t *mk_icon(FakeIcon *f, uint8_t *units, const char *key, int state, int unit, const char **pre, int npre)
{
    f->icon = calloc(1, 0x400); f->node = calloc(1, 0x100);
    VT(f->icon) = fake_vt_icon;
    ms_set((MsString *)(f->icon + F_NAME), key);
    PTR(f->icon, F_PARENT) = units; U32(f->icon, F_STATE) = (uint32_t)state; PTR(f->icon, F_NODE) = f->node;
    f->node[0] = unit ? 0 : 1;
    if (strcmp(key, "u_y")) PTR(f->icon, F_GLOW) = calloc(1, 0x40);       /* u_y: no glow widget */
    for (int i = 0; i < npre; i++) ms_set(&f->pre[i], pre[i]);
    PTR(f->node, F_PREREQ) = (uint8_t *)f->pre; PTR(f->node, F_PREREQ + 8) = (uint8_t *)(f->pre + npre);
    return f->icon;
}

/* fake engine functions */
static void fk_tag(void *tag, const MsString *s) { memcpy(tag, ms_data(s), s->size); ((char *)tag)[s->size] = 0; }
static void fk_tagdtor(void *tag) { (void)tag; }
static void *fk_lookup(const void *tag) { return ((const char *)tag)[0] == 'u' ? (void *)tag : NULL; }
/* a template that outlives the caller's tag buffer: one static name per unit */
static void *pf_lookup(const void *tag)
{
    static char store[8][64]; const char *t = tag;
    if (t[0] != 'u') return NULL;
    for (int i = 0; i < 8; i++) {
        if (!store[i][0]) snprintf(store[i], sizeof store[i], "%s", t);
        if (!strcmp(store[i], t)) return store[i];
    }
    return NULL;
}
static int live_engine_strings;
static MsString *fk_unitname(void *tpl, MsString *out, int flag)
{
    (void)flag; char b[128]; snprintf(b, sizeof b, "Unit %s with a long display name", (const char *)tpl);
    ms_set(out, b); live_engine_strings++; return out;
}
static void fk_delete(void *p, size_t n) { (void)n; free(p); live_engine_strings--; }
static MsString loc_out;
static void *fk_locstr(const MsString *k) { char b[256]; snprintf(b, sizeof b, "Loc[%.*s]", (int)k->size, ms_data(k)); ms_set(&loc_out, b); return &loc_out; }
static const MsString *fk_loctext(void *e) { return (const MsString *)e; }
static void fk_assign(MsString *s, const char *p, size_t n) { char *b = malloc(n + 1); memcpy(b, p, n); b[n] = 0; s->u.ptr = b; s->size = n; s->cap = n < 16 ? 16 : n; }
static void *fk_frames(void *icon, void *out, void *c, void *d) { (void)icon; (void)c; (void)d; uint32_t *o = out; o[0] = 4; o[1] = 1; o[2] = 2; o[3] = 0; return (void *)1; }
static void *fk_hint(void *icon, void *out, void *c, void *d)
{
    (void)c; (void)d;
    if (U32(icon, F_STATE) != ST_LOCKED) return (void *)0x1234500;     /* al = 0 with garbage above */
    ms_set(out, "Research previous unit to unlock"); return (void *)1;
}
static int hl_count(void) { int hl = 0; for (int i = 0; i < g_b.n; i++) hl += g_b.e[i].hl; return hl; }

/* 0.6 limit frames: two distinct child widgets per icon; SetActive writes byte 0x10 */
static uint8_t lf_kids[3][2][0x20];
static uint8_t *lf_find(void *dlg, const MsString *name)
{
    int i = (int)(((uint8_t *)dlg)[0]);
    return !strcmp(ms_data(name), "uc_limited") ? lf_kids[i][0] : !strcmp(ms_data(name), "uc_rare") ? lf_kids[i][1] : NULL;
}
static int lf_kind(const char *e) { return !strcmp(e, "knight") ? 2 : !strcmp(e, "landraider") ? 1 : 0; }
static void limit_test(void)
{
    printf("== limit frames (0.6) ==\n");
    void *of = (void *)g_findChild, *os = (void *)g_setActive; int on = g_b.n;
    g_findChild = lf_find; g_setActive = fk_set_active; g_uhKind = lf_kind; g_limitFrames = 1;
    static uint8_t icons[3][0x20]; static char *keys[3] = { "knight", "landraider", "tac" };
    Ent save[3]; memcpy(save, g_b.e, sizeof save);
    for (int i = 0; i < 3; i++) { icons[i][0] = (uint8_t)i; g_b.e[i].icon = icons[i]; g_b.e[i].key = keys[i]; lf_kids[i][0][0x10] = lf_kids[i][1][0x10] = 7; }
    g_b.n = 3;
    limit_frames();
    int ok = lf_kids[0][0][0x10] == 0 && lf_kids[0][1][0x10] == 1 && lf_kids[1][0][0x10] == 1 && lf_kids[1][1][0x10] == 0 && lf_kids[2][0][0x10] == 0 && lf_kids[2][1][0x10] == 0;
    printf("  knight (rare) purple, land raider (limited) gold, tactical none: %s\n", ok ? "OK" : "FAIL"); CHECK(ok);
    memcpy(g_b.e, save, sizeof save); g_b.n = on; g_findChild = (void *)of; g_setActive = (void *)os; g_uhKind = NULL;
}

static void path_test(void)
{
    printf("== path highlight / glow / lines / tooltip ==\n");
    set_fake_layout();
    g_on[FE_HIGHLIGHT] = g_on[FE_GLOW] = g_on[FE_LINES] = g_on[FE_LINETEX] = g_on[FE_TOOLTIP] = 1; g_verbose = 0;
    g_useLineTex = 1; g_loadFlags = 0x11; g_matState = 0x40000;
    g_pathCtor = fk_path_ctor; g_pathNorm = fk_noop; g_pathDtor = fk_noop; g_spriteLoad = fk_sprite_load;
    g_stateBits = fk_state_bits; g_setState = fk_set_state; g_spriteFinalize = fk_finalize;
    strcpy(g_lineTexVanilla, "/interface/pages/main/dynamic_campaign/progress_line"); g_lineTexVanillaLen = strlen(g_lineTexVanilla);
    strcpy(g_lineTexSel, "/interface/pages/main/dynamic_campaign/progress_line_selected"); g_lineTexSelLen = strlen(g_lineTexSel);
    g_lineColor = SELCOLOR; g_hlFrame = 1; g_lineToResearched = 1; g_maxNames = 4;
    strcpy(g_glowName, "rp_glow"); strcpy(g_reqPrefix, "\nRequires: "); strcpy(g_reqSep, ", "); strcpy(g_reqMore, ", +%d more");
    g_findChild = fk_find_child; g_setActive = fk_set_active;
    fake_vt_icon[SL_MARKDIRTY] = (void *)fake_mark_dirty; fake_vt_line[SL_MARKDIRTY] = (void *)fake_mark_dirty;
    g_tagFromStr = fk_tag; g_tagDtor = fk_tagdtor; g_configLookup = fk_lookup; g_unitName = fk_unitname; g_delete = fk_delete;
    g_locStr = fk_locstr; g_locText = fk_loctext; g_assign = fk_assign;
    strcpy(g_locPrefix, "main_menu2/dynamic_campaign/"); g_locPrefixLen = strlen(g_locPrefix);
    o_treeDraw = fk_any; o_iconStateMap = fk_frames; o_iconHint = fk_hint; o_treeLayoutInit = fk_any; o_treeClose = fk_any;

    uint8_t *tree = calloc(1, 0x400), *units = calloc(1, 0x400);
    VT(tree) = fake_vt_tree; VT(units) = fake_vt_other;
    PTR(tree, F_UNITS) = units;
    static FakeIcon fi[16]; int k = 0;
    const char *p_root[] = { 0 }, *p_a[] = { "u_root" }, *p_b[] = { "u_a" }, *p_c[] = { "u_b", "u_x" }, *p_x[] = { "u_root" },
               *p_d[] = { "u_c" }, *p_y[] = { "u_nowhere" }, *p_up[] = { "u_a" };
    uint8_t *ic[16];
    ic[k] = mk_icon(&fi[k], units, "u_root", ST_RESEARCHED, 1, p_root, 0); k++;
    ic[k] = mk_icon(&fi[k], units, "u_a", ST_RESEARCHABLE, 1, p_a, 1); k++;
    ic[k] = mk_icon(&fi[k], units, "u_b", ST_LOCKED, 1, p_b, 1); k++;
    ic[k] = mk_icon(&fi[k], units, "u_c", ST_LOCKED, 1, p_c, 2); k++;
    ic[k] = mk_icon(&fi[k], units, "u_x", ST_RESEARCHABLE, 1, p_x, 1); k++;
    ic[k] = mk_icon(&fi[k], units, "u_d", ST_LOCKED, 1, p_d, 1); k++;
    ic[k] = mk_icon(&fi[k], units, "u_y", ST_LOCKED, 1, p_y, 1); k++;
    ic[k] = mk_icon(&fi[k], units, "upgrade_armour_with_a_long_key", ST_LOCKED, 0, p_up, 1); k++;
    uint8_t *other = calloc(1, 0x400); VT(other) = fake_vt_other;          /* a non-icon child of the container */
    uint8_t **kids = calloc((size_t)k + 1, sizeof *kids);
    for (int i = 0; i < k; i++) kids[i] = ic[i];
    kids[k] = other;
    PTR(units, F_CHILD) = (uint8_t *)kids; PTR(units, F_CHILD + 8) = (uint8_t *)(kids + k + 1);
    /* lines as LayoutInit makes them: (node icon, prerequisite icon) for each prerequisite that has an icon */
    uint8_t *linesC = calloc(1, 0x400); VT(linesC) = fake_vt_other; PTR(tree, F_LINES) = linesC;
    enum { L_A_ROOT, L_B_A, L_C_B, L_C_X, L_X_ROOT, L_D_C, L_UP_A, NL };
    uint8_t *ln[NL];
    ln[L_A_ROOT] = mk_line(ic[1], ic[0]); ln[L_B_A] = mk_line(ic[2], ic[1]); ln[L_C_B] = mk_line(ic[3], ic[2]);
    ln[L_C_X] = mk_line(ic[3], ic[4]); ln[L_X_ROOT] = mk_line(ic[4], ic[0]); ln[L_D_C] = mk_line(ic[5], ic[3]);
    ln[L_UP_A] = mk_line(ic[7], ic[1]);
    uint8_t **lk = calloc(NL, sizeof *lk); for (int i = 0; i < NL; i++) lk[i] = ln[i];
    PTR(linesC, F_CHILD) = (uint8_t *)lk; PTR(linesC, F_CHILD + 8) = (uint8_t *)(lk + NL);

    hk_tree_layoutinit(tree, 0, 0, 0);                                     /* the merged hook binds the tree */
    CHECK(g_b.nl == NL);
    CHECK(g_b.n == k && g_b.tree == tree);
    for (int i = 0; i < k; i++) CHECK(ent_of_icon(ic[i]) && ent_of_icon(ic[i])->icon == ic[i]);
    CHECK(!ent_of_icon(other));

    /* path of u_d: deepest first, the hovered one last */
    Ent *chain[16]; int n = missing_chain(ent_of_icon(ic[5]), 1, chain, 16);
    const char *want[] = { "u_a", "u_b", "u_x", "u_c", "u_d" };
    CHECK(n == 5);
    for (int i = 0; i < n && i < 5; i++) { if (strcmp(chain[i]->key, want[i])) { printf("  FAIL chain[%d] = %s, want %s\n", i, chain[i]->key, want[i]); g_fail++; } }
    CHECK(missing_chain(ent_of_icon(ic[1]), 0, chain, 16) == 0);                 /* researchable: nothing missing */
    CHECK(missing_chain(ent_of_icon(ic[6]), 0, chain, 16) == 0);                 /* prerequisite without an icon */
    printf("  path walk of u_d: u_a, u_b, u_x, u_c, u_d (deepest first; researched root ends it; icon-less prerequisite skipped)\n");

    /* hover: the GUI hovers a child of the icon */
    uint8_t *hoveredRef = NULL; g_hovered = &hoveredRef;
    uint8_t *btn = calloc(1, 0x400); VT(btn) = fake_vt_other; PTR(btn, F_PARENT) = ic[5];
    hoveredRef = btn; dirty_calls = 0;
    hk_tree_draw(tree, 0, 0, 0);
    CHECK(hl_count() == 5 && dirty_calls == 5 + 6);                                 /* 5 icons + 6 lines */
    for (int i = 0; i < k; i++) CHECK(glow_on(ic[i]) == ent_of_icon(ic[i])->hl);    /* glow = on the path */
    CHECK(glow_on(ic[5]) && glow_on(ic[3]) && !glow_on(ic[0]));
    /* path of u_d: d-c, c-b, c-x, b-a + to the researched root: a-root, x-root; not the upgrade's line */
    for (int i = 0; i < NL; i++) CHECK((color_of(ln[i]) == SELCOLOR) == (i != L_UP_A));
    for (int i = 0; i < NL; i++) CHECK((U8(sprite_of(ln[i]), F_SPR_BUILT) == 0) == (i != L_UP_A));   /* quad rebuilt */
    for (int i = 0; i < NL; i++) CHECK(!strcmp(tex_of(ln[i]), i != L_UP_A ? g_lineTexSel : g_lineTexVanilla));
    CHECK(set_state_calls == 6 && bad_tex_args == 0);
    for (int i = 0; i < NL; i++) U8(sprite_of(ln[i]), F_SPR_BUILT) = 1;
    /* the zoom rebuilds a line as a vanilla one (new sprite + animator): switched again on the next frame */
    uint8_t *e1 = PTR(ln[L_C_B], F_FX + FX_VEC) + FX_STRIDE, *fresh = calloc(1, 0x68);
    VT(fresh) = fake_vt_anim; U32(fresh, F_COLOR) = 0xFFFFFFFF; PTR(e1, FX_ANIM) = fresh;
    uint8_t *fspr = calloc(1, 0x110); PTR(fspr, F_SPR_ANIM) = fresh; U8(fspr, F_SPR_BUILT) = 1; PTR(fspr, F_SPR_MAT) = fspr;
    strcpy((char *)fspr + F_SPR_TEX, g_lineTexVanilla); PTR(e1, FX_SPRITE) = fspr;
    hk_tree_draw(tree, 0, 0, 0);
    CHECK(color_of(ln[L_C_B]) == SELCOLOR && !strcmp(tex_of(ln[L_C_B]), g_lineTexSel));
    g_lineToResearched = 0;                                                        /* re-evaluated at the next hover change */
    uint32_t fr[4];
    hk_icon_statemap(ic[3], fr, 0, 0); CHECK(fr[0] == 1);                          /* u_c on the path: hover frame */
    hk_icon_statemap(ic[0], fr, 0, 0); CHECK(fr[0] == 4);                          /* researched root, no preview bound: untouched */
    dirty_calls = 0; hk_tree_draw(tree, 0, 0, 0); CHECK(dirty_calls == 0);         /* same hover: nothing to do */
    hoveredRef = ic[2];                                                            /* u_b: path u_a, u_b */
    hk_tree_draw(tree, 0, 0, 0); CHECK(dirty_calls == 3 + 5);                      /* u_x, u_c, u_d cleared; 5 lines restored (b-a stays) */
    for (int i = 0; i < NL; i++) CHECK((color_of(ln[i]) == SELCOLOR) == (i == L_B_A));
    for (int i = 0; i < NL; i++) CHECK(!strcmp(tex_of(ln[i]), i == L_B_A ? g_lineTexSel : g_lineTexVanilla));
    g_lineToResearched = 1;
    hoveredRef = units; dirty_calls = 0;
    hk_tree_draw(tree, 0, 0, 0); CHECK(dirty_calls == 2 + 1);                      /* off the icons: all cleared */
    CHECK(!hl_count());
    for (int i = 0; i < k; i++) CHECK(!glow_on(ic[i]));
    for (int i = 0; i < NL; i++) CHECK(color_of(ln[i]) == 0xFFFFFFFF && (i == L_UP_A || U8(sprite_of(ln[i]), F_SPR_BUILT) == 0));
    for (int i = 0; i < NL; i++) CHECK(!strcmp(tex_of(ln[i]), g_lineTexVanilla));
    hoveredRef = ic[0]; hk_tree_draw(tree, 0, 0, 0);                               /* researched unit: nothing */
    CHECK(!hl_count());
    printf("  highlight, glow and line switching checked (path of u_d: 5 icons, 6 lines; rebuilt line re-switched; texture and colour restored)\n");

    /* tooltip */
    MsString s;
    memset(&s, 0, sizeof s); hk_icon_hint(ic[5], &s, 0, 0);
    printf("  tooltip u_d: [%s]\n", log_text(ms_data(&s)));
    CHECK(!strcmp(ms_data(&s), "Research previous unit to unlock\nRequires: Unit u_a with a long display name, Unit u_b with a long display name, "
                                "Unit u_x with a long display name, Unit u_c with a long display name"));
    CHECK(live_engine_strings == 0);                                               /* every GetUnitName result freed */
    g_maxNames = 2;
    memset(&s, 0, sizeof s); hk_icon_hint(ic[5], &s, 0, 0);
    printf("  tooltip u_d, max 2: [%s]\n", log_text(ms_data(&s)));
    CHECK(strstr(ms_data(&s), ", +2 more") != NULL);
    g_maxNames = 10;
    Ent *ex = ent_of_icon(ic[4]); free(ex->name); ex->name = dup_n("Unit u_b with a long display name", 33);   /* same name as u_b */
    memset(&s, 0, sizeof s); hk_icon_hint(ic[5], &s, 0, 0);
    printf("  tooltip u_d, duplicate name: [%s]\n", log_text(ms_data(&s)));
    const char *rq = strstr(ms_data(&s), "Requires: ");
    CHECK(rq && !strcmp(rq, "Requires: Unit u_a with a long display name, Unit u_b with a long display name, Unit u_c with a long display name"));
    memset(&s, 0, sizeof s); hk_icon_hint(ic[7], &s, 0, 0);                        /* non-unit node, its prereq is a unit */
    printf("  tooltip upgrade: [%s]\n", log_text(ms_data(&s)));
    CHECK(strstr(ms_data(&s), "Requires: Unit u_a") != NULL);
    CHECK(!strcmp(ent_name(ent_of_icon(ic[7])), "Loc[main_menu2/dynamic_campaign/upgrade_armour_with_a_long_key]"));
    memset(&s, 0, sizeof s); void *r = hk_icon_hint(ic[1], &s, 0, 0);              /* researchable: untouched, al = 0 */
    CHECK(!al_true(r) && s.size == 0);
    memset(&s, 0, sizeof s); hk_icon_hint(ic[6], &s, 0, 0);                        /* only an icon-less prerequisite */
    CHECK(!strcmp(ms_data(&s), "Research previous unit to unlock"));
    g_on[FE_TOOLTIP] = 0;
    memset(&s, 0, sizeof s); hk_icon_hint(ic[5], &s, 0, 0);                        /* feature off: the engine's text only */
    CHECK(!strcmp(ms_data(&s), "Research previous unit to unlock"));
    g_on[FE_TOOLTIP] = 1;
    char big[64]; g_maxNames = 4; strcpy(g_reqPrefix, "\\nNeeds:\\s"); unescape(g_reqPrefix);
    CHECK(!strcmp(g_reqPrefix, "\nNeeds: "));
    CHECK(requires_text(ent_of_icon(ic[2]), big, sizeof big) > 0 && !strncmp(big, "\nNeeds: Unit u_a", 16));
    printf("  tooltip text checked (max names, duplicate names, non-unit node, icon-less prerequisite, engine strings freed)\n");
    {   /* 0.7: tooltip words from the language files; a "more" text without exactly one %d is refused */
        LocEntryFn le0 = g_locEntry; LocTextFn lt0 = g_locEntryText;
        char p0[128], a0[128], m0[64];
        strcpy(p0, g_reqPrefix); strcpy(a0, g_anyPrefix); strcpy(m0, g_reqMore);
        strcpy(g_reqPrefix, "\nRequires: "); strcpy(g_anyPrefix, "\nRequires any of: "); strcpy(g_reqMore, ", +%d more");
        g_locEntry = uf_loc_entry; g_locEntryText = fk_loctext;
        u_reqLoc = 1; g_reqLoc = 0; g_maxNames = 1;
        CHECK(requires_text(ent_of_icon(ic[2]), big, sizeof big) > 0 && !strncmp(big, "\nBraucht: Unit u_a", 18));
        CHECK(!strcmp(g_anyPrefix, "\nBraucht eins von: ") && !strcmp(g_reqMore, ", +%d mehr"));
        strcpy(g_reqMore, ", +%d more"); u_reqLoc = 2; g_reqLoc = 0;
        requires_text(ent_of_icon(ic[2]), big, sizeof big);
        CHECK(!strcmp(g_reqMore, ", +%d more"));
        u_reqLoc = 0; g_reqLoc = 0; strcpy(g_reqPrefix, "\nRequires: "); strcpy(g_anyPrefix, "\nRequires any of: ");
        requires_text(ent_of_icon(ic[2]), big, sizeof big);
        CHECK(!strncmp(big, "\nRequires: Unit u_a", 19));                        /* no text in the game: the ini's */
        g_locEntry = le0; g_locEntryText = lt0; g_reqLoc = 0; g_maxNames = 4;
        strcpy(g_reqPrefix, p0); strcpy(g_anyPrefix, a0); strcpy(g_reqMore, m0);
        printf("  tooltip words from the language files (0.7): checked\n");
    }

    hoveredRef = btn; hk_tree_draw(tree, 0, 0, 0); CHECK(hl_count() > 0);
    hk_tree_close(tree, 0, 0, 0);                                                  /* closing clears the highlight and unbinds */
    CHECK(!g_b.tree);
    for (int i = 0; i < NL; i++) CHECK(color_of(ln[i]) == 0xFFFFFFFF && !strcmp(tex_of(ln[i]), g_lineTexVanilla));
    for (int i = 0; i < k; i++) CHECK(!glow_on(ic[i]));
    g_on[FE_HIGHLIGHT] = g_on[FE_TOOLTIP] = 0;
    hk_tree_layoutinit(tree, 0, 0, 0); CHECK(!g_b.tree);                           /* both off: the tree is not even recorded */
    g_hovered = NULL;
}

/* ==================================================================================== */
/* preview state machine + library guard + merged icon hooks                            */
/* ==================================================================================== */
static int p_starts, p_clears, p_shows, p_setchecked, p_origNotify, p_origEvent, p_dialogEvent;
static const void *p_ctx; static void *p_lastTpl; static uint8_t *p_insp;
static uint8_t p_engine[16];
static void pf_start(void *lib) { PTR(lib, F_LIB_ENGINE) = p_engine; p_starts++; }
static void pf_clear(void *lib) { PTR(lib, F_LIB_CUR) = NULL; p_clears++; }
static void pf_ctx(void *lib, const void *c) { (void)lib; p_ctx = c; }
static void pf_show(void *lib, void *tpl) { PTR(lib, F_LIB_CUR) = tpl; p_lastTpl = tpl; p_shows++; }
static void pf_setchecked(void *icon, int checked, int suspend) { (void)icon; if (checked == 0 && suspend == 1) p_setchecked++; }
static uint8_t *pf_find_child(void *dlg, const MsString *name) { (void)dlg; return strcmp(ms_data(name), "inspector") ? NULL : p_insp; }
static void *pf_notify(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; p_origNotify++; return (void *)0x77; }
static void *pf_event(void *lib, void *ev, void *c, void *d)
{
    (void)c; (void)d; p_origEvent++;
    if (U32(ev, EV_ID) == EV_SCENE_READY && U32(ev, EV_ARG) == 1) U8(lib, F_LIB_READY) = 1;
    if (U32(ev, EV_ID) == EV_SCENE_UNLOAD) U8(lib, F_LIB_READY) = 0;
    return NULL;
}
static void *pf_dialog_event(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; p_dialogEvent++; return NULL; }
static void *pf_disabled(void *icon, void *b, void *c, void *d) { (void)b; (void)c; (void)d; return (void *)(size_t)(0xAB00 | (U32(icon, F_STATE) == ST_RESEARCHED)); }

static void preview_test(void)
{
    printf("== preview + library guard ==\n");
    set_fake_layout(); g_on[FE_PREVIEW] = g_on[FE_GUARD] = 1; g_verbose = 0;
    static const uint32_t ev1069[4] = { 0x46A, 0xFB8, 0xFD4, 0x101F };
    memcpy(g_libEngineEvents, ev1069, sizeof ev1069); EV_SCENE_UNLOAD = 0xFB8; EV_SCENE_READY = 0x101F;
    g_libStart = pf_start; g_libClear = pf_clear; g_libCtx = pf_ctx; g_showTemplate = pf_show; g_setChecked = pf_setchecked;
    g_findChild = pf_find_child; g_tagFromStr = fk_tag; g_tagDtor = fk_tagdtor; g_configLookup = pf_lookup; g_dialogOnEvent = pf_dialog_event;
    o_treeBind = fk_any; o_treeNotify = pf_notify; o_libEvent = pf_event; o_iconDisabled = pf_disabled; o_iconStateMap = fk_frames;
    o_treeClose = fk_any; o_treeDtor = fk_any;
    strcpy(g_inspectorName, "inspector");

    uint8_t *tree = calloc(1, 0x400), *units = calloc(1, 0x400), *view = calloc(1, 0x400), *prep = calloc(1, 0x400), *insp = calloc(1, 0x400);
    VT(tree) = fake_vt_tree; VT(units) = fake_vt_other; VT(view) = fake_vt_view; VT(prep) = fake_vt_lib; VT(insp) = fake_vt_lib;
    PTR(tree, F_UNITS) = units; PTR(tree, F_OWNER) = view; PTR(view, F_VIEW_PREP) = prep; p_insp = insp;
    static FakeIcon fi[4]; const char *none[] = { 0 };
    uint8_t *iu = mk_icon(&fi[0], units, "u_tank", ST_RESEARCHABLE, 1, none, 0);
    uint8_t *ir = mk_icon(&fi[1], units, "u_done", ST_RESEARCHED, 1, none, 0);
    uint8_t *it = mk_icon(&fi[2], units, "tech_x", ST_LOCKED, 0, none, 0);
    uint8_t *foreign = mk_icon(&fi[3], view, "u_else", ST_RESEARCHED, 1, none, 0);   /* an icon of another container */
    uint8_t ev[0x40]; memset(ev, 0, sizeof ev);

    /* guard: the inspector before anybody started it */
    U32(ev, EV_ID) = 0xFB8; hk_lib_event(insp, ev, 0, 0);
    CHECK(p_dialogEvent == 1 && p_origEvent == 0);
    U32(ev, EV_ID) = 0x123; hk_lib_event(insp, ev, 0, 0);                 /* an event that does not use the engine */
    CHECK(p_dialogEvent == 1 && p_origEvent == 1);
    g_on[FE_GUARD] = 0; U32(ev, EV_ID) = 0xFB8; hk_lib_event(insp, ev, 0, 0);
    CHECK(p_origEvent == 2); g_on[FE_GUARD] = 1;                           /* guard off: passed on (as the engine would) */
    printf("  ok: guard keeps the 4 engine events (0x46A 0xFB8 0xFD4 0x101F) away from an unstarted library only\n");

    /* Bind: the inspector is started and gets the campaign page's context */
    hk_tree_bind(tree, 0, 0, 0);
    CHECK(g_pv.bound && g_pv.tree == tree && g_pv.lib == insp && p_starts == 1 && p_ctx == prep + F_LIB_CTX);
    U32(ev, EV_ID) = 0xFD4; p_origEvent = 0; hk_lib_event(insp, ev, 0, 0);
    CHECK(p_origEvent == 1 && p_dialogEvent == 1);                         /* started now: the library handles its events */

    /* click a unit while the scene is not ready: remembered, shown on "scene ready" */
    uint8_t click[0x40]; memset(click, 0, sizeof click);
    U32(click, EV_ID) = TREE_ICON_TOGGLE; PTR(click, EV_SENDER) = iu;
    void *r = hk_tree_notify(tree, click, 0, 0);
    CHECK(r == (void *)0x77 && p_origNotify == 1 && p_shows == 0 && g_pv.pending == 1);
    U32(ev, EV_ID) = 0x101F; U32(ev, EV_ARG) = 1; hk_lib_event(insp, ev, 0, 0);
    CHECK(p_shows == 1 && p_lastTpl && !strcmp((const char *)p_lastTpl, "u_tank") && g_pv.pending == 0);
    printf("  ok: click before the scene is ready is shown when it becomes ready\n");

    /* a researched icon: preview only, the tree's own handler is not run */
    PTR(click, EV_SENDER) = ir; p_origNotify = 0;
    hk_tree_notify(tree, click, 0, 0);
    CHECK(p_origNotify == 0 && p_setchecked == 1 && p_shows == 2 && !strcmp((const char *)p_lastTpl, "u_done"));
    /* a non-unit node clears the preview */
    PTR(click, EV_SENDER) = it; int cl = p_clears;
    hk_tree_notify(tree, click, 0, 0);
    CHECK(p_origNotify == 1 && p_clears == cl + 1 && PTR(insp, F_LIB_CUR) == NULL);
    /* other notifications and other senders go straight to the engine */
    U32(click, EV_ID) = 9; p_origNotify = 0; hk_tree_notify(tree, click, 0, 0); CHECK(p_origNotify == 1);
    U32(click, EV_ID) = TREE_ICON_DESELECT; PTR(click, EV_SENDER) = foreign; int sh = p_shows;
    hk_tree_notify(tree, click, 0, 0); CHECK(p_origNotify == 2 && p_shows == sh);
    printf("  ok: researched icon = preview only; non-unit node clears; foreign senders untouched\n");

    /* scene unload / reload: the clicked unit comes back */
    PTR(click, EV_SENDER) = iu; U32(click, EV_ID) = TREE_ICON_TOGGLE; hk_tree_notify(tree, click, 0, 0);
    U32(ev, EV_ID) = 0xFB8; hk_lib_event(insp, ev, 0, 0);
    CHECK(g_pv.pending == 1 && U8(insp, F_LIB_READY) == 0);
    sh = p_shows; U32(ev, EV_ID) = 0x101F; U32(ev, EV_ARG) = 1; hk_lib_event(insp, ev, 0, 0);
    CHECK(p_shows == sh + 1 && !strcmp((const char *)p_lastTpl, "u_tank"));

    /* icon hooks: researched tree icons are clickable and keep their researched look */
    CHECK(!al_true(hk_icon_disabled(ir, 0, 0, 0)) && al_true(hk_icon_disabled(foreign, 0, 0, 0)) && !al_true(hk_icon_disabled(iu, 0, 0, 0)));
    uint32_t fr[4];
    hk_icon_statemap(ir, fr, 0, 0); CHECK(fr[0] == 0);
    hk_icon_statemap(iu, fr, 0, 0); CHECK(fr[0] == 4);
    hk_icon_statemap(foreign, fr, 0, 0); CHECK(fr[0] == 4);
    g_on[FE_PREVIEW] = 0;
    CHECK(al_true(hk_icon_disabled(ir, 0, 0, 0)));
    hk_icon_statemap(ir, fr, 0, 0); CHECK(fr[0] == 4);
    p_origNotify = 0; sh = p_shows; PTR(click, EV_SENDER) = ir; hk_tree_notify(tree, click, 0, 0);
    CHECK(p_origNotify == 1 && p_shows == sh);                              /* feature off: plain pass-through */
    g_on[FE_PREVIEW] = 1;
    printf("  ok: IsDisabled / StateMap hooks; feature off = pass-through\n");

    /* merged StateMap order: researched look first, then the highlight frame on top */
    g_on[FE_HIGHLIGHT] = 1; o_treeLayoutInit = fk_any;
    static uint8_t *kids[3]; kids[0] = iu; kids[1] = ir; kids[2] = it;
    PTR(units, F_CHILD) = (uint8_t *)kids; PTR(units, F_CHILD + 8) = (uint8_t *)(kids + 3);
    hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(g_b.tree == tree && g_b.n == 3);
    ent_of_icon(ir)->hl = 1; g_hlFrame = 2;
    hk_icon_statemap(ir, fr, 0, 0); CHECK(fr[0] == 2);                     /* original {4,1,2,0} -> preview 0 -> highlight frame 2 */
    ent_of_icon(ir)->hl = 0; g_hlFrame = 1;
    printf("  ok: merged StateMap hook: original, researched look, highlight\n");

    /* Close: path, preview (inspector cleared), zoom, original */
    cl = p_clears;
    hk_tree_close(tree, 0, 0, 0);
    CHECK(!g_pv.tree && !g_pv.bound && p_clears == cl + 1 && !g_b.tree);
    hk_tree_bind(tree, 0, 0, 0); CHECK(g_pv.bound && p_starts == 2);
    hk_tree_dtor(tree, 0, 0, 0); CHECK(!g_pv.tree);
    /* a layout without the inspector: nothing bound, nothing started */
    p_insp = NULL; hk_tree_bind(tree, 0, 0, 0); CHECK(!g_pv.bound && p_starts == 2);
    g_on[FE_HIGHLIGHT] = 0;
}

/* ==================================================================================== */
/* 0.2: [tabs] / [anyof] parsing, tab scroll maths                                      */
/* ==================================================================================== */
static void lists_test(void)
{
    printf("== 0.2: [tabs] / [anyof] lines, tab row -> scroll ==\n");
    g_quiet = 1; g_nTabLists = g_nAnyLists = 0;
    CHECK(tabs_add_line("ig=Command:0,Support:11,Specialists:15,Squads:37,Emplacements:60,Vehicles:86") == 6);
    const TabList *ig = tablist_of("ig");
    CHECK(ig && ig->n == 6 && !ig->dropped && !strcmp(ig->t[0].label, "Command") && ig->t[0].row == 0 && !strcmp(ig->t[5].label, "Vehicles") && ig->t[5].row == 86);
    /* malformed items are skipped one by one, the good ones stay */
    CHECK(tabs_add_line("TG = Command:0, Squads : 33.5 ,Bad,NoRow:,:5,Neg:-1,Nan:nan,Inf:inf,Exp:1e3,Hex:0x10,Two:1.2.3,main_menu2/x/tab:colon:7, ,Big:100001,Dot:.") == 3);
    const TabList *tg = tablist_of("tg");
    CHECK(tg && tg->n == 3 && tg->dropped == 11 && !strcmp(tg->t[1].label, "Squads") && tg->t[1].row == 33.5 && !strcmp(tg->t[2].label, "main_menu2/x/tab:colon") && tg->t[2].row == 7);
    CHECK(tabs_add_line("sm=A:1,B:2,C:3,D:4,E:5,F:6,G:7,H:8,I:9,J:10") == 8 && tablist_of("sm")->dropped == 2);   /* at most 8 */
    CHECK(tabs_add_line("no equals sign") == -1 && tabs_add_line("bad army!=A:1") == -1 && tabs_add_line("=A:1") == -1);
    CHECK(tabs_add_line("an_army_name_longer_than_23=A:1") == -1);
    CHECK(tabs_add_line("ig=Other:5") == -1 && tablist_of("ig")->n == 6);                 /* a second line for an army */
    CHECK(tabs_add_line("csm=") == 0 && tablist_of("csm") && !tablist_of("xx"));          /* empty value: an army with no tabs */
    char longl[200]; snprintf(longl, sizeof longl, "a1=%0100d:3,Ok:4", 0);                  /* a 100-character label */
    CHECK(tabs_add_line(longl) == 1 && !strcmp(tablist_of("a1")->t[0].label, "Ok"));
    CHECK(tabs_add_line("a2=X:1") == 1 && tabs_add_line("a3=X:1") == 1 && tabs_add_line("a4=X:1") == 1);
    CHECK(g_nTabLists == MAX_ARMIES && tabs_add_line("a5=X:1") == -1);                    /* at most 8 armies */
    double row;
    CHECK(parse_row("33.5", 4, &row) && row == 33.5 && parse_row("0", 1, &row) && row == 0 && parse_row("100000", 6, &row));
    CHECK(!parse_row("", 0, &row) && !parse_row(".", 1, &row) && !parse_row("-1", 2, &row) && !parse_row("1e3", 3, &row) && !parse_row("nan", 3, &row) &&
          !parse_row("100000.5", 8, &row) && !parse_row("12345678901234567890123456", 26, &row) && !parse_row("1 2", 3, &row));
    printf("  ok: [tabs] lines: the shipped ig line, decimals, 11 malformed items skipped (no row, no label, negative, nan, inf, exponent, hex...), 8-tab and 8-army limits, duplicate army\n");

    char many[4096]; size_t mn;
    snprintf(many, sizeof many, "ig= u_b , u_a,,u_b, c=d, %070d, u_z ", 0);
    CHECK(anyof_add_line(many) == 3);
    const AnyList *al = anylist_of("ig");
    CHECK(al && al->n == 3 && al->dropped == 2 && !strcmp(al->name[0], "u_a") && !strcmp(al->name[1], "u_b") && !strcmp(al->name[2], "u_z"));
    CHECK(anylist_has(al, "u_b", 3) && !anylist_has(al, "u_", 2) && !anylist_has(al, "u_bb", 4) && !anylist_has(al, "", 0));
    CHECK(anyof_add_line("tg=") == 0 && anyof_add_line("garbage") == -1 && anyof_add_line("ig=u_q") == -1 && anyof_total() == 3);
    mn = (size_t)snprintf(many, sizeof many, "sm=");
    for (int i = 0; i < MAX_ANYOF + 5; i++) mn += (size_t)snprintf(many + mn, sizeof many - mn, "%sunit_%03d", i ? "," : "", MAX_ANYOF + 4 - i);
    CHECK(anyof_add_line(many) == MAX_ANYOF && anylist_of("sm")->dropped == 5 && anyof_total() == 3 + MAX_ANYOF);
    const AnyList *sm = anylist_of("sm"); int sorted = 1;
    for (int i = 1; i < sm->n; i++) sorted &= strcmp(sm->name[i - 1], sm->name[i]) < 0;
    CHECK(sorted && anylist_has(sm, "unit_132", 8) && !anylist_has(sm, "unit_004", 8));       /* the last 5 of the line were dropped */
    printf("  ok: [anyof] lines: trimmed, sorted, a duplicate once, bad names skipped, %d-name limit, an empty list = nothing, garbage refused\n", MAX_ANYOF);
    g_quiet = 0; g_nTabLists = g_nAnyLists = 0;

    /* row -> scroll: LayoutInit's trunc(pitch * row), then the zoom's rounding */
    CHECK(tab_scroll_y(0, 164, 1.0) == 0 && tab_scroll_y(11, 164, 1.0) == 1804 && tab_scroll_y(86, 164, 1.0) == 14104);
    CHECK(tab_scroll_y(33.5, 164, 1.0) == 5494 && tab_scroll_y(33.5, 163, 1.0) == 5460);            /* 5460.5 truncated */
    CHECK(tab_scroll_y(11, 164, 0.4) == 722 && tab_scroll_y(11, 164, 1.5) == 2706 && tab_scroll_y(33.5, 164, 1.2) == 6593);
    CHECK(tab_scroll_y(47, 164, 0.5) == 3854 && tab_scroll_y(7, 164, 1.2 * 1.2) == zscale(1148, 1.44));
    printf("  ok: tab row -> scroll y (pitch 164): row 11 -> 722 at 40%%, 1804 at 100%%, 2706 at 150%%; row 33.5 -> 5494, 6593 at 120%%; row 47 -> 3854 at 50%%\n");
}

/* fake localisation for buttons: one known key; an unknown key comes back as an entry whose text is the key */
static MsString u_locOut;
static void *uf_loc_entry(const char *key)
{
    if (!strcmp(key, "main_menu2/dynamic_campaign/none")) return NULL;
    if (u_reqLoc) {
        static const char *const w[] = { "main_menu2/dynamic_campaign/gem_rt_requires", "Braucht:",
                                         "main_menu2/dynamic_campaign/gem_rt_requires_any", "Braucht eins von:",
                                         "main_menu2/dynamic_campaign/gem_rt_more", "+%d mehr", NULL };
        for (int i = 0; w[i]; i += 2)
            if (!strcmp(key, w[i])) { ms_set(&u_locOut, i == 4 && u_reqLoc == 2 ? "%d mehr %d" : w[i + 1]); return &u_locOut; }
    }
    ms_set(&u_locOut, !strcmp(key, "main_menu2/dynamic_campaign/gem_rt_tab_command") ? "Kommando" : key);
    return &u_locOut;
}

/* ==================================================================================== */
/* 0.2: tabs, preview toggle, background on fake widgets                                */
/* ==================================================================================== */
enum { F_TEXT = 0x300, F_NOTIFY = 0xC8, F_FRAME = 0x180, F_FLAGS = 0x48, F_ARMY = 0x1D8 + 0xA0 + 0x40, F_STYLE = 0x100 };
static int u_vis, u_inval, u_maps, u_origNotify, u_libDraws;
static struct { const char *name; uint8_t *d; } u_kids[64];
static int u_nKids;
static uint8_t *uf_find_child(void *dlg, const MsString *name)
{
    (void)dlg;
    for (int i = 0; i < u_nKids; i++) if (!strcmp(u_kids[i].name, ms_data(name))) return u_kids[i].d;
    return NULL;
}
static void u_add(const char *name, uint8_t *d) { u_kids[u_nKids].name = name; u_kids[u_nKids].d = d; u_nKids++; }
static void u_del(const char *name) { for (int i = 0; i < u_nKids; i++) if (!strcmp(u_kids[i].name, name)) u_kids[i].name = "-"; }
static void uf_vis(void *d) { (void)d; u_vis++; }
static void uf_inval(void *d) { if (U32(d, 0x48) & 1) return; u_inval++; }   /* as eDialog slot 4 (exe+0xAC24E0): nothing while the layout-valid bit is set */
static void uf_settext(void *d, const MsString *s) { snprintf((char *)d + F_TEXT, 0x80, "%.*s", (int)s->size, ms_data(s)); }
static void uf_notify_map(void *src, void *dst, int cmd, int code)     /* appends {next, prev, cmd, code, dst} to the button's list */
{
    uint8_t *head = PTR(src, F_NOTIFY), *n = calloc(1, 0x30), *last = head;
    while (PTR(last, 0) != head) last = PTR(last, 0);
    PTR(n, 0) = head; PTR(last, 0) = n; *(int64_t *)(n + NM_CMD) = cmd; U32(n, NM_CODE) = (uint32_t)code; PTR(n, NM_DST) = dst;
    u_maps++;
}
static int u_map_count(uint8_t *btn) { int c = 0; for (uint8_t *n = PTR(PTR(btn, F_NOTIFY), 0); n != PTR(btn, F_NOTIFY); n = PTR(n, 0)) c++; return c; }
static uint8_t *mk_btn(void)
{
    uint8_t *b = calloc(1, 0x400), *head = calloc(1, 0x30);
    VT(b) = fake_vt_fbtn; PTR(head, 0) = head; PTR(b, F_NOTIFY) = head;
    return b;                                                         /* flags 0: hidden, as <Visible value="false"/> */
}
static const char *btn_txt(uint8_t *b) { return (const char *)b + F_TEXT; }
static void *uf_notify(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; u_origNotify++; return (void *)0x77; }
static void *uf_libdraw(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; u_libDraws++; return NULL; }
static void set_army(uint8_t *view, const char *army)
{
    MsString *s = (MsString *)(view + F_ARMY);
    memset(s, 0, sizeof *s); strcpy(s->u.buf, army); s->size = strlen(army); s->cap = 15;
}
/* a percent layout's share map: head + two nodes {left, parent, right, .., isnil +0x19, child +0x20, share +0x30} */
static uint8_t *u_ndA, *u_ndB;
static uint8_t *mk_pct_layout(uint8_t *a, float pa, uint8_t *b, float pb)
{
    uint8_t *lay = calloc(1, 0x40), *head = calloc(1, 0x40), *n1 = calloc(1, 0x40), *n2 = calloc(1, 0x40);
    uint8_t *lo = a < b ? a : b, *hi = a < b ? b : a;
    VT(lay) = fake_vt_playout; PTR(lay, 0x18) = head; U8(head, 0x19) = 1; PTR(head, 8) = n1;
    PTR(n1, 0x20) = lo; PTR(n1, 0) = head; PTR(n1, 0x10) = n2; PTR(n1, 8) = head;
    PTR(n2, 0x20) = hi; PTR(n2, 0) = head; PTR(n2, 0x10) = head; PTR(n2, 8) = n1;
    *(float *)(n1 + 0x30) = lo == a ? pa : pb; *(float *)(n2 + 0x30) = hi == a ? pa : pb;
    u_ndA = lo == a ? n1 : n2; u_ndB = lo == a ? n2 : n1;
    return lay;
}
static int feq(float a, float b) { return fabs((double)a - (double)b) < 1e-6; }

static void ui_test(void)
{
    printf("== 0.2: tabs / preview toggle / background ==\n");
    set_fake_layout(); g_verbose = 0;
    g_on[FE_TABS] = g_on[FE_TOGGLE] = g_on[FE_BG] = 1;
    fake_vt_fbtn[SL_VISCHANGED] = (void *)uf_vis; fake_vt_fbtn[SL_BTN_SETTEXT] = (void *)uf_settext;
    fake_vt_lib[SL_VISCHANGED] = (void *)uf_vis; fake_vt_other[SL_VISCHANGED] = (void *)uf_vis; fake_vt_ppanel[SL_INVALIDATE] = (void *)uf_inval;
    g_findChild = uf_find_child; g_notifyMap = uf_notify_map; g_locEntry = uf_loc_entry; g_locEntryText = fk_loctext;
    g_getScroll = zf_getscroll; g_setScroll = zf_setscroll; z_range = (Pt){ 100000, 100000 }; z_scroll = (Pt){ 37, 5 };
    o_treeBind = fk_any; o_treeNotify = uf_notify; o_treeLayoutInit = fk_any; o_treeClose = fk_any; o_treeDtor = fk_any; o_libDraw = uf_libdraw;
    g_zoom = 1.0; g_libMinIsField = 1; g_tabPitchIni = 0; g_pvHidden = 0;
    strcpy(g_inspectorName, "inspector"); strcpy(g_bgPrefix, "rt_bg_");
    strcpy(g_tgHideLabel, "main_menu2/dynamic_campaign/gem_rt_preview_hide"); strcpy(g_tgHideText, "Hide preview");
    strcpy(g_tgShowLabel, "main_menu2/dynamic_campaign/gem_rt_preview_show"); strcpy(g_tgShowText, "Show preview");

    /* labels (ConquestUI's rule) */
    char lb[64];
    ui_label("Command", NULL, lb, sizeof lb); CHECK(!strcmp(lb, "Command"));
    ui_label("Heavy support / tanks", NULL, lb, sizeof lb); CHECK(!strcmp(lb, "Heavy support / tanks"));   /* a space: plain text */
    ui_label("main_menu2/dynamic_campaign/gem_rt_tab_command", NULL, lb, sizeof lb); CHECK(!strcmp(lb, "Kommando"));
    ui_label("main_menu2/dynamic_campaign/gem_rt_preview_hide", "Hide preview", lb, sizeof lb); CHECK(!strcmp(lb, "Hide preview"));   /* key comes back as itself */
    ui_label("main_menu2/dynamic_campaign/none", "", lb, sizeof lb); CHECK(!strcmp(lb, "none"));          /* no entry, no fallback: the key's last part */
    printf("  ok: labels: plain text, localisation key, English fallback when the game has no text for the key\n");

    g_quiet = 1; g_nTabLists = 0;
    tabs_add_line("ig=Command:0,Support:11,Specialists:15,Squads:37,Emplacements:60,Vehicles:86");
    tabs_add_line("tg=main_menu2/dynamic_campaign/gem_rt_tab_command:0,Support:7,Specialists:11,Squads:24,Emplacements:33.5,Vehicles:47");
    g_quiet = 0;

    uint8_t *tree = calloc(1, 0x400), *view = calloc(1, 0x400), *units = calloc(1, 0x400), *pane = calloc(1, 0x400), *panel = calloc(1, 0x400),
            *side = calloc(1, 0x400), *insp = calloc(1, 0x400), *bgTg = calloc(1, 0x400), *bgIg = calloc(1, 0x400), *research = calloc(1, 0x40),
            *bar = calloc(1, 0x400);
    VT(bar) = fake_vt_other;                                              /* rt_bar: hidden in the XML */
    VT(tree) = fake_vt_tree; VT(view) = fake_vt_view; VT(units) = fake_vt_other; VT(pane) = fake_vt_pane; VT(panel) = fake_vt_ppanel;
    VT(side) = fake_vt_other; VT(insp) = fake_vt_lib; VT(bgTg) = fake_vt_other; VT(bgIg) = fake_vt_other;
    PTR(tree, F_OWNER) = view; PTR(tree, F_UNITS) = units; PTR(tree, F_PANE) = pane; set_army(view, "tg");
    U32(insp, F_FLAGS) = 2; PT(insp, F_MIN) = (Pt){ 300, 200 }; PTR(insp, F_PARENT) = panel;
    static uint8_t *pkids[2]; pkids[0] = side; pkids[1] = insp;
    PTR(panel, F_CHILD) = (uint8_t *)pkids; PTR(panel, F_CHILD + 8) = (uint8_t *)(pkids + 2);
    PTR(panel, 0x110) = mk_pct_layout(side, 0.7f, insp, 0.3f);
    uint8_t *ndSide = u_ndA, *ndInsp = u_ndB;
    U32(research, 8) = 20; g_research = research;
    static FakeIcon fi[2]; const char *none[] = { 0 };
    static uint8_t *ik[2];
    ik[0] = mk_icon(&fi[0], units, "u_one", ST_RESEARCHABLE, 1, none, 0); ik[1] = mk_icon(&fi[1], units, "u_two", ST_LOCKED, 1, none, 0);
    PT(ik[0], F_SIZE) = (Pt){ 116, 144 }; PT(ik[1], F_SIZE) = (Pt){ 116, 144 };
    PTR(units, F_CHILD) = (uint8_t *)ik; PTR(units, F_CHILD + 8) = (uint8_t *)(ik + 2);
    uint8_t *tab[8], *tgl = mk_btn(); U32(tgl, F_FLAGS) = 2;              /* inside the hidden rt_bar the buttons are visible */
    static const char *tabId[8] = { "rt_tab_1", "rt_tab_2", "rt_tab_3", "rt_tab_4", "rt_tab_5", "rt_tab_6", "rt_tab_7", "rt_tab_8" };
    u_nKids = 0;
    for (int i = 0; i < 8; i++) { tab[i] = mk_btn(); U32(tab[i], F_FLAGS) = 2; u_add(tabId[i], tab[i]); }
    u_add("rt_bar", bar); u_add("rt_preview_toggle", tgl); u_add("inspector", insp); u_add("rt_bg_tg", bgTg); u_add("rt_bg_ig", bgIg);

    hk_tree_bind(tree, 0, 0, 0);
    CHECK(g_ui.tree == tree && !strcmp(g_ui.army, "tg") && g_ui.nTabs == 6);
    for (int i = 0; i < 8; i++) CHECK(dlg_visible(tab[i]) == (i < 6) && u_map_count(tab[i]) == (i < 6) && (U8(tab[i], F_FRAME) & 1) == (i < 6));
    CHECK(!strcmp(btn_txt(tab[0]), "Kommando") && !strcmp(btn_txt(tab[1]), "Support") && !strcmp(btn_txt(tab[5]), "Vehicles") && !btn_txt(tab[6])[0]);
    CHECK(U32(PTR(PTR(tab[3], F_NOTIFY), 0), NM_CODE) == RT_CODE_TAB + 3 && PTR(PTR(PTR(tab[3], F_NOTIFY), 0), NM_DST) == tree &&
          *(int64_t *)(PTR(PTR(tab[3], F_NOTIFY), 0) + NM_CMD) == 7);
    CHECK(dlg_visible(tgl) && u_map_count(tgl) == 1 && !strcmp(btn_txt(tgl), "Hide preview") && g_ui.tgBtn == tgl);
    CHECK(dlg_visible(bgTg) && !dlg_visible(bgIg) && g_ui.bg == bgTg && dlg_visible(bar));
    printf("  ok: Bind for army \"tg\": rt_bar shown, 6 tabs labelled + mapped (click -> codes 0x47540010..15), 2 spare buttons hidden, toggle shown, rt_bg_tg shown\n");
    hk_tree_bind(tree, 0, 0, 0);                                           /* a second Bind of the same tree: nothing doubled */
    CHECK(u_map_count(tab[0]) == 1 && u_map_count(tgl) == 1);

    hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(g_ui.iconH == 144 && g_ui.pitch == 164);
    uint8_t ev[0x40]; memset(ev, 0, sizeof ev);
    U32(ev, EV_ID) = RT_CODE_TAB + 1; PTR(ev, EV_SENDER) = tab[1];
    void *r = hk_tree_notify(tree, ev, 0, 0);
    CHECK(r == NULL && u_origNotify == 0 && z_scroll.x == 37 && z_scroll.y == 164 * 7);
    g_on[FE_ZOOM] = 1; g_zoom = 1.2;
    U32(ev, EV_ID) = RT_CODE_TAB + 4; PTR(ev, EV_SENDER) = tab[4]; hk_tree_notify(tree, ev, 0, 0);
    CHECK(z_scroll.y == 6593 && z_scroll.x == 37);                         /* Emplacements:33.5 at 120% */
    g_on[FE_ZOOM] = 0; g_zoom = 1.0; PT(ik[0], F_SIZE) = (Pt){ 58, 72 };  /* another dll zoomed the icons to 50% */
    U32(ev, EV_ID) = RT_CODE_TAB + 5; PTR(ev, EV_SENDER) = tab[5]; hk_tree_notify(tree, ev, 0, 0);
    CHECK(z_scroll.y == 3854);                                             /* Vehicles:47 at 50% */
    PT(ik[0], F_SIZE) = (Pt){ 116, 144 };
    U32(ev, EV_ID) = RT_CODE_TAB + 0; PTR(ev, EV_SENDER) = tab[0]; hk_tree_notify(tree, ev, 0, 0); CHECK(z_scroll.y == 0);
    z_scroll.y = 55; PTR(ev, EV_SENDER) = ik[0]; hk_tree_notify(tree, ev, 0, 0);                       /* our code from a stranger: swallowed, no scroll */
    U32(ev, EV_ID) = RT_CODE_TAB + 6; PTR(ev, EV_SENDER) = tab[6]; hk_tree_notify(tree, ev, 0, 0);   /* a spare button */
    CHECK(z_scroll.y == 55 && u_origNotify == 0);
    U32(ev, EV_ID) = 9; PTR(ev, EV_SENDER) = tab[0]; r = hk_tree_notify(tree, ev, 0, 0);
    CHECK(r == (void *)0x77 && u_origNotify == 1);                         /* the engine's own codes pass */
    printf("  ok: tab clicks scroll to trunc(164 * row) * zoom, x kept (row 7 -> 1148; row 33.5 at 120%% -> 6593; row 47 at a foreign 50%% -> 3854); engine codes pass\n");

    /* preview toggle */
    u_inval = 0; u_origNotify = 0; U32(panel, F_FLAGS) |= 1;              /* the panel's layout is valid, as in game */
    U32(ev, EV_ID) = RT_CODE_TOGGLE; PTR(ev, EV_SENDER) = tgl; hk_tree_notify(tree, ev, 0, 0);
    CHECK(!(U32(panel, F_FLAGS) & 1));                                     /* layout-valid bit cleared before slot 4 */
    CHECK(g_pvHidden && !dlg_visible(insp) && feq(*(float *)(ndInsp + 0x30), 0.0f) && feq(*(float *)(ndSide + 0x30), 1.0f));
    CHECK(PT(insp, F_MIN).x == 0 && PT(insp, F_MIN).y == 0 && u_inval == 1 && !strcmp(btn_txt(tgl), "Show preview") && u_origNotify == 0);
    hk_lib_draw(insp, 0, 0, 0); CHECK(u_libDraws == 0);                    /* the hidden inspector draws nothing */
    hk_lib_draw(side, 0, 0, 0); CHECK(u_libDraws == 1);                    /* any other library draws */
    /* the inspector's visibility does not change (already hidden): the panel is still arranged again */
    { int v0 = u_vis; U32(panel, F_FLAGS) |= 1; tg_apply(); CHECK(u_vis == v0 && u_inval == 2 && !(U32(panel, F_FLAGS) & 1)); u_inval = 1; }
    U32(panel, F_FLAGS) |= 1;
    hk_tree_notify(tree, ev, 0, 0);
    CHECK(!(U32(panel, F_FLAGS) & 1));
    CHECK(!g_pvHidden && dlg_visible(insp) && feq(*(float *)(ndInsp + 0x30), 0.3f) && feq(*(float *)(ndSide + 0x30), 0.7f));
    CHECK(PT(insp, F_MIN).x == 300 && PT(insp, F_MIN).y == 200 && u_inval == 2 && !strcmp(btn_txt(tgl), "Hide preview"));
    hk_lib_draw(insp, 0, 0, 0); CHECK(u_libDraws == 2);
    printf("  ok: toggle: shares 0.70/0.30 -> 1.00/0.00 and back, inspector min size 0 and back, hidden flag, label, draw skipped; the panel's layout-valid bit is cleared and slot 4 called, also when the inspector's visibility did not change\n");

    /* with the preview bound to the same inspector: a click while hidden is kept and shown when the preview comes back */
    g_on[FE_PREVIEW] = 1; g_libStart = pf_start; g_libClear = pf_clear; g_libCtx = pf_ctx; g_showTemplate = pf_show; g_setChecked = pf_setchecked;
    g_tagFromStr = fk_tag; g_tagDtor = fk_tagdtor; g_configLookup = pf_lookup;
    uint8_t *prep = calloc(1, 0x400); VT(prep) = fake_vt_lib; PTR(view, F_VIEW_PREP) = prep; U8(insp, F_LIB_READY) = 1;
    pv_bind(tree); CHECK(g_pv.bound && g_pv.lib == insp);
    hk_tree_notify(tree, ev, 0, 0); CHECK(g_pvHidden);                     /* hide */
    uint8_t click[0x40]; memset(click, 0, sizeof click);
    U32(click, EV_ID) = TREE_ICON_TOGGLE; PTR(click, EV_SENDER) = ik[0];
    int sh = p_shows; hk_tree_notify(tree, click, 0, 0);
    CHECK(p_shows == sh && g_pv.pending == 1);
    hk_tree_notify(tree, ev, 0, 0);                                        /* show */
    CHECK(!g_pvHidden && p_shows == sh + 1 && !strcmp((const char *)p_lastTpl, "u_one"));
    printf("  ok: a unit clicked while the preview is hidden is shown when it comes back\n");

    /* the hidden state is kept for the session: a new tree comes up hidden */
    hk_tree_notify(tree, ev, 0, 0); CHECK(g_pvHidden);
    hk_tree_close(tree, 0, 0, 0); CHECK(!g_ui.tree && g_pvHidden);
    for (int i = 0; i < 8; i++) U32(tab[i], F_FLAGS) = 2;
    U32(tgl, F_FLAGS) = 2; U32(bar, F_FLAGS) = 0; U32(insp, F_FLAGS) = 2; U32(bgTg, F_FLAGS) = 0; PT(insp, F_MIN) = (Pt){ 300, 200 };
    *(float *)(ndInsp + 0x30) = 0.3f; *(float *)(ndSide + 0x30) = 0.7f;   /* a freshly loaded layout */
    set_army(view, "ig");
    hk_tree_bind(tree, 0, 0, 0);
    CHECK(!dlg_visible(insp) && feq(*(float *)(ndInsp + 0x30), 0.0f) && feq(*(float *)(ndSide + 0x30), 1.0f) && !strcmp(btn_txt(tgl), "Show preview"));
    CHECK(g_ui.nTabs == 6 && !strcmp(btn_txt(tab[0]), "Command") && dlg_visible(bgIg) && !dlg_visible(bgTg));
    printf("  ok: reopened tree (army \"ig\"): preview still hidden, ig tabs and rt_bg_ig\n");
    hk_tree_notify(tree, ev, 0, 0); CHECK(!g_pvHidden);

    /* the percent layout only exists after LayoutInit: the toggle binds there */
    hk_tree_close(tree, 0, 0, 0);
    uint8_t *lay = PTR(panel, 0x110); PTR(panel, 0x110) = NULL; U32(tgl, F_FLAGS) = 2;
    hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.tgBtn && !dlg_visible(tgl));
    PTR(panel, 0x110) = lay; hk_tree_layoutinit(tree, 0, 0, 0); CHECK(g_ui.tgBtn == tgl && dlg_visible(tgl));
    printf("  ok: a panel whose percent layout is made after Bind: the toggle binds after LayoutInit\n");

    /* layouts / armies that do not fit: nothing shown, nothing crashes */
    g_quiet = 1;
    hk_tree_close(tree, 0, 0, 0); for (int i = 0; i < 8; i++) U32(tab[i], F_FLAGS) = 2;
    set_army(view, "sm"); hk_tree_bind(tree, 0, 0, 0);
    for (int i = 0; i < 8; i++) CHECK(!dlg_visible(tab[i]));
    CHECK(dlg_visible(bar) && dlg_visible(tgl));                           /* the bar stays for the toggle alone */
    /* one feature off in the ini: its buttons are hidden, the other one works; both idle: the bar stays hidden */
    hk_tree_close(tree, 0, 0, 0); for (int i = 0; i < 8; i++) U32(tab[i], F_FLAGS) = 2;
    U32(tgl, F_FLAGS) = 2; U32(bar, F_FLAGS) = 0; set_army(view, "tg"); g_on[FE_TOGGLE] = 0;
    hk_tree_bind(tree, 0, 0, 0); hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(g_ui.nTabs == 6 && dlg_visible(tab[0]) && !dlg_visible(tgl) && !g_ui.tgBtn && dlg_visible(bar));
    hk_tree_close(tree, 0, 0, 0); for (int i = 0; i < 8; i++) U32(tab[i], F_FLAGS) = 2;
    U32(tgl, F_FLAGS) = 2; U32(bar, F_FLAGS) = 0; g_on[FE_TOGGLE] = 1; g_on[FE_TABS] = 0;
    hk_tree_bind(tree, 0, 0, 0); hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(g_ui.nTabs == 0 && !dlg_visible(tab[0]) && !dlg_visible(tab[7]) && dlg_visible(tgl) && dlg_visible(bar) && u_map_count(tab[0]) == 1);
    hk_tree_close(tree, 0, 0, 0); for (int i = 0; i < 8; i++) U32(tab[i], F_FLAGS) = 2;
    U32(tgl, F_FLAGS) = 2; U32(bar, F_FLAGS) = 0; g_on[FE_TOGGLE] = 0;      /* only the background feature on */
    hk_tree_bind(tree, 0, 0, 0); hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(!dlg_visible(bar) && !g_ui.nTabs && !g_ui.tgBtn && g_ui.bg == bgTg);
    g_on[FE_TOGGLE] = g_on[FE_TABS] = 1; set_army(view, "sm"); hk_tree_close(tree, 0, 0, 0);
    hk_tree_bind(tree, 0, 0, 0);
    CHECK(g_ui.nTabs == 0 && g_ui.bg == NULL);                             /* no [tabs] line, no rt_bg_sm */
    hk_tree_close(tree, 0, 0, 0);
    ((MsString *)(view + F_ARMY))->cap = 31; hk_tree_bind(tree, 0, 0, 0);  /* capacity 31 and no readable pointer behind it: army unknown */
    CHECK(!g_ui.army[0] && g_ui.nTabs == 0 && g_ui.tgBtn == tgl);          /* the toggle does not need the army */
    hk_tree_close(tree, 0, 0, 0); set_army(view, "Bad Army"); hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]);
    hk_tree_close(tree, 0, 0, 0);
    {
        /* the army name as the GAME holds it (0.2 run of Dec 12 2026, log: "size 2, capacity 31"): a heap std::string */
        MsString *as = (MsString *)(view + F_ARMY);
        char *heap = calloc(1, 64);
        uint8_t *noacc = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
        memset(as, 0, sizeof *as); strcpy(heap, "tg"); as->u.ptr = heap; as->size = 2; as->cap = 31;
        for (int i = 0; i < 8; i++) U32(tab[i], F_FLAGS) = 2;
        hk_tree_bind(tree, 0, 0, 0);
        CHECK(!strcmp(g_ui.army, "tg") && g_ui.nTabs == 6 && g_ui.bg == bgTg && !strcmp(btn_txt(tab[1]), "Support"));
        printf("  heap army string (size 2, capacity 31, as in the game): read as \"%s\", tabs %d\n", g_ui.army, g_ui.nTabs);
        hk_tree_close(tree, 0, 0, 0);
        strcpy(heap, "IG"); hk_tree_bind(tree, 0, 0, 0); CHECK(!strcmp(g_ui.army, "ig") && g_ui.nTabs == 6); hk_tree_close(tree, 0, 0, 0);   /* case folded */
        strcpy(heap, "abcdefghijklmnopqrstuvw"); as->size = 23; as->cap = 47;
        hk_tree_bind(tree, 0, 0, 0); CHECK(strlen(g_ui.army) == 23 && g_ui.nTabs == 0); hk_tree_close(tree, 0, 0, 0);                        /* the longest name an ini line can hold */
        strcpy(heap, "abcdefghijklmnopqrstuvwx"); as->size = 24;
        hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]); hk_tree_close(tree, 0, 0, 0);
        strcpy(heap, "t g"); as->size = 3; as->cap = 31; hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]); hk_tree_close(tree, 0, 0, 0);
        strcpy(heap, "tg"); as->size = 40; hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]); hk_tree_close(tree, 0, 0, 0);                  /* size > capacity */
        as->size = 2; as->cap = 5000; hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]); hk_tree_close(tree, 0, 0, 0);                       /* a capacity that is no army name's */
        as->cap = 31; as->u.ptr = NULL; hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]); hk_tree_close(tree, 0, 0, 0);
        as->u.ptr = (char *)noacc; hk_tree_bind(tree, 0, 0, 0); CHECK(noacc && !g_ui.army[0] && g_ui.tgBtn == tgl); hk_tree_close(tree, 0, 0, 0);   /* unreadable memory: no fault */
        as->u.ptr = (char *)noacc + 0xFFF; as->size = 2; hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0]); hk_tree_close(tree, 0, 0, 0);
        snprintf(g_mk.army, sizeof g_mk.army, "ig");                      /* the research file last read is a hint in the log, never the army */
        hk_tree_bind(tree, 0, 0, 0); CHECK(!g_ui.army[0] && !g_ui.nTabs); hk_tree_close(tree, 0, 0, 0);
        g_mk.army[0] = 0;
        free(heap); VirtualFree(noacc, 0, MEM_RELEASE);
    }
    {
        /* buttons whose own LayoutInit has not run at Bind (no text style object): no SetText before it has */
        O_DLG_STYLE = F_STYLE; set_army(view, "tg");
        for (int i = 0; i < 8; i++) { U32(tab[i], F_FLAGS) = 2; ((char *)tab[i] + F_TEXT)[0] = 0; PTR(tab[i], F_STYLE) = NULL; }
        ((char *)tgl + F_TEXT)[0] = 0; PTR(tgl, F_STYLE) = NULL; U32(tgl, F_FLAGS) = 2; U32(bar, F_FLAGS) = 0;
        hk_tree_bind(tree, 0, 0, 0);
        CHECK(g_ui.nTabs == 6 && g_ui.lateText == (0x3Fu | LATE_TOGGLE) && !btn_txt(tab[0])[0] && !btn_txt(tgl)[0] && g_ui.tgBtn == tgl);
        for (int i = 0; i < 8; i++) CHECK(!dlg_visible(tab[i]) && u_map_count(tab[i]) == 1 + (i < 6 ? 0 : -1));
        for (int i = 0; i < 8; i++) if (i != 2) PTR(tab[i], F_STYLE) = (uint8_t *)tab[i];
        PTR(tgl, F_STYLE) = (uint8_t *)tgl;
        hk_tree_layoutinit(tree, 0, 0, 0);
        CHECK(g_ui.lateText == (1u << 2) && !strcmp(btn_txt(tab[0]), "Kommando") && !strcmp(btn_txt(tab[5]), "Vehicles") && !btn_txt(tab[2])[0] && !strcmp(btn_txt(tgl), "Hide preview"));
        for (int i = 0; i < 8; i++) CHECK(dlg_visible(tab[i]) == (i < 6 && i != 2));
        hk_tree_close(tree, 0, 0, 0);
        for (int i = 0; i < 8; i++) { U32(tab[i], F_FLAGS) = 2; ((char *)tab[i] + F_TEXT)[0] = 0; PTR(tab[i], F_STYLE) = (uint8_t *)tab[i]; }
        hk_tree_bind(tree, 0, 0, 0);                                      /* initialised at Bind (what the 0.2 game run showed for the toggle): as before */
        CHECK(!g_ui.lateText && !strcmp(btn_txt(tab[2]), "Specialists") && dlg_visible(tab[2]) && !strcmp(btn_txt(tgl), "Hide preview"));
        hk_tree_close(tree, 0, 0, 0);
        O_DLG_STYLE = 0;
    }
    set_army(view, "tg");
    u_del("rt_tab_1"); u_del("rt_preview_toggle"); U32(bar, F_FLAGS) = 0;
    hk_tree_bind(tree, 0, 0, 0); hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(g_ui.nTabs == 0 && !g_ui.tgBtn && !dlg_visible(bar));           /* no rt_tab_1 = no tabs; no toggle button: the bar stays hidden */
    hk_tree_close(tree, 0, 0, 0);
    u_add("rt_preview_toggle", tgl);
    static uint8_t *pk3[3]; pk3[0] = side; pk3[1] = insp; pk3[2] = bgTg;
    PTR(panel, F_CHILD) = (uint8_t *)pk3; PTR(panel, F_CHILD + 8) = (uint8_t *)(pk3 + 3);
    hk_tree_bind(tree, 0, 0, 0); hk_tree_layoutinit(tree, 0, 0, 0); CHECK(!g_ui.tgBtn && !dlg_visible(tgl) && !dlg_visible(bar));   /* three children: refused */
    hk_tree_dtor(tree, 0, 0, 0); CHECK(!g_ui.tree);
    g_quiet = 0;
    printf("  ok: no [tabs] line / unknown army / missing buttons / a panel with three children / a feature off in the ini: idle, its buttons hidden, rt_bar only shown when something in it works\n");
    printf("  ok: the army name as a HEAP std::string (the game's: size 2, capacity 31) is read; upper case folds; 23 characters is the limit; a null / unreadable pointer,\n"
           "      size > capacity, a blank in the name = army unknown, no fault; the research file last read is only named in the log\n");
    printf("  ok: buttons with no text style object at Bind (their LayoutInit has not run): no SetText, tabs hidden; set after the tree's LayoutInit; one that never gets it stays hidden\n");
    g_on[FE_TABS] = g_on[FE_TOGGLE] = g_on[FE_BG] = g_on[FE_PREVIEW] = 0; g_pvHidden = 0; g_research = NULL; g_nTabLists = 0;
    memset(&g_pv, 0, sizeof g_pv);
}

/* ==================================================================================== */
/* 0.2: any-of                                                                          */
/* ==================================================================================== */
/* the tree's icon map: std::map<std::string, icon*> {left, parent, right, .., isnil +0x19, key +0x20, icon +0x40} */
static uint8_t *a_mapHead;
static int a_icon_cmp(const void *x, const void *y)
{
    const MsString *a = (const MsString *)(*(uint8_t *const *)x + F_NAME), *b = (const MsString *)(*(uint8_t *const *)y + F_NAME);
    return key_cmp(ms_data(a), a->size, ms_data(b), b->size);
}
static uint8_t *a_build(uint8_t **sorted, int lo, int hi)
{
    if (lo >= hi) return a_mapHead;
    int m = (lo + hi) / 2;
    uint8_t *n = calloc(1, 0x48);
    memcpy(n + 0x20, sorted[m] + F_NAME, sizeof(MsString)); PTR(n, 0x40) = sorted[m];
    PTR(n, 0) = a_build(sorted, lo, m); PTR(n, 0x10) = a_build(sorted, m + 1, hi);
    return n;
}
static void mk_icon_map(uint8_t *tree, uint8_t **icons, int n)
{
    static uint8_t *sorted[32];
    memcpy(sorted, icons, (size_t)n * sizeof *icons); qsort(sorted, (size_t)n, sizeof *sorted, a_icon_cmp);
    a_mapHead = calloc(1, 0x48); U8(a_mapHead, 0x19) = 1;
    PTR(a_mapHead, 8) = a_build(sorted, 0, n);
    PTR(tree, 0x1D8) = a_mapHead;
}
static unsigned char af_afford(const float *have, const float *cost) { for (int i = 0; i < 4; i++) if (!(have[i] >= cost[i])) return 0; return 1; }
static int a_engineCalls;
static unsigned char af_engine_pred(void *t, void *i) { (void)t; (void)i; a_engineCalls++; return 0x55; }
static void a_tick(uint8_t *icon, int on) { if (!PTR(icon, 0x1C8)) PTR(icon, 0x1C8) = calloc(1, 0x200); U8(PTR(icon, 0x1C8), 0x178) = (uint8_t)on; }
static void a_cost(uint8_t *icon, float rp) { float *c = (float *)(icon + 0x2BC), *h = (float *)(icon + 0x2CC); c[0] = rp; c[1] = c[2] = c[3] = 0; h[0] = 100; h[1] = h[2] = h[3] = 0; }

static void anyof_test(void)
{
    printf("== 0.2: any-of prerequisites ==\n");
    set_fake_layout(); g_verbose = 0; g_on[FE_ANYOF] = 1;
    g_afford = af_afford; o_prereqsMet = af_engine_pred; o_canResearch = af_engine_pred;
    fake_vt_icon[SL_MARKDIRTY] = (void *)fake_mark_dirty;
    o_treeLayoutInit = fk_any; o_treeClose = fk_any; o_treeDtor = fk_any;
    g_quiet = 1; g_nAnyLists = 0;
    anyof_add_line("ig=u_any2,u_any_bl,u_free,u_dlc,u_done,u_ghost,u_tick,u_not_in_tree,u_x,u_one");
    anyeff_reset();                                                     /* 0.3: the list in use = the ini list (+ file marks: none here) */
    g_quiet = 0;

    uint8_t *tree = calloc(1, 0x400), *view = calloc(1, 0x400), *units = calloc(1, 0x400);
    VT(tree) = fake_vt_tree; VT(view) = fake_vt_view; VT(units) = fake_vt_other;
    PTR(tree, F_OWNER) = view; PTR(tree, F_UNITS) = units; set_army(view, "ig");
    static FakeIcon fi[20]; uint8_t *ic[20]; int k = 0;
    const char *none[] = { 0 }, *p_ab[] = { "u_a", "u_b" }, *p_be[] = { "u_b", "u_e" }, *p_a[] = { "u_a" }, *p_b[] = { "u_b" }, *p_gh[] = { "u_nowhere" },
               *p_p2[] = { "u_q" }, *p_x[] = { "u_p1", "u_p2" };
    enum { A, B, E, ANY2, ANYBL, ALLOF, FREE, DLC, DONE, GHOST, TICK, P1, Q, P2, X, ONE, NI_ };
    ic[A]     = mk_icon(&fi[k], units, "u_a", ST_RESEARCHED, 1, none, 0); k++;
    ic[B]     = mk_icon(&fi[k], units, "u_b", ST_RESEARCHABLE, 1, p_a, 1); k++;
    ic[E]     = mk_icon(&fi[k], units, "u_e", ST_LOCKED, 1, p_b, 1); k++;
    ic[ANY2]  = mk_icon(&fi[k], units, "u_any2", ST_LOCKED, 1, p_ab, 2); k++;       /* listed: A researched, B not */
    ic[ANYBL] = mk_icon(&fi[k], units, "u_any_bl", ST_LOCKED, 1, p_be, 2); k++;     /* listed: neither researched */
    ic[ALLOF] = mk_icon(&fi[k], units, "u_allof", ST_LOCKED, 1, p_ab, 2); k++;      /* NOT listed */
    ic[FREE]  = mk_icon(&fi[k], units, "u_free", ST_RESEARCHABLE, 1, none, 0); k++; /* listed, no prerequisites */
    ic[DLC]   = mk_icon(&fi[k], units, "u_dlc", ST_DLC, 1, p_a, 1); k++;            /* listed, state 4 */
    ic[DONE]  = mk_icon(&fi[k], units, "u_done", ST_RESEARCHED, 1, p_a, 1); k++;    /* listed, already researched */
    ic[GHOST] = mk_icon(&fi[k], units, "u_ghost", ST_LOCKED, 1, p_gh, 1); k++;      /* listed, its prerequisite has no icon */
    ic[TICK]  = mk_icon(&fi[k], units, "u_tick", ST_LOCKED, 1, p_be, 2); k++;       /* listed: B gets ticked below */
    ic[P1]    = mk_icon(&fi[k], units, "u_p1", ST_RESEARCHABLE, 1, p_a, 1); k++;
    ic[Q]     = mk_icon(&fi[k], units, "u_q", ST_RESEARCHABLE, 1, p_a, 1); k++;
    ic[P2]    = mk_icon(&fi[k], units, "u_p2", ST_LOCKED, 1, p_p2, 1); k++;
    ic[X]     = mk_icon(&fi[k], units, "u_x", ST_LOCKED, 1, p_x, 2); k++;           /* listed: P1 or P2 */
    ic[ONE]   = mk_icon(&fi[k], units, "u_one", ST_LOCKED, 1, p_b, 1); k++;         /* listed, a single prerequisite */
    CHECK(k == NI_);
    for (int i = 0; i < k; i++) a_cost(ic[i], 10);
    mk_icon_map(tree, ic, k);
    static uint8_t *kids[20]; for (int i = 0; i < k; i++) kids[i] = ic[i];
    PTR(units, F_CHILD) = (uint8_t *)kids; PTR(units, F_CHILD + 8) = (uint8_t *)(kids + k);

    for (int i = 0; i < k; i++) { const MsString *nm = (const MsString *)(ic[i] + F_NAME); CHECK(ao_icon_of(tree, ms_data(nm), nm->size) == ic[i]); }
    CHECK(!ao_icon_of(tree, "u_", 2) && !ao_icon_of(tree, "u_zzz", 5) && !ao_icon_of(tree, "", 0));
    CHECK(ao_icon_listed(tree, ic[ANY2]) && !ao_icon_listed(tree, ic[ALLOF]) && !ao_icon_listed(tree, ic[A]));
    printf("  ok: the tree's icon map (std::map walk): all %d icons found by name, unknown names not\n", k);

    /* truth table. -1 = the engine's own function answers (the fake trampoline returns 0x55) */
    struct { int i; int pm, cr; const char *what; } tt[] = {
        { ANY2,  1,  1, "listed, one of two prerequisites researched" },
        { ANYBL, 0,  0, "listed, no prerequisite researched or ticked" },
        { ALLOF, -1, -1, "not listed: the engine (all-of)" },
        { FREE,  1,  1, "listed, no prerequisites" },
        { DLC,   0,  1, "listed, state 4 (DLC lock): never selectable (CanResearchNow has no own-state check, as the engine's)" },
        { DONE,  0,  1, "listed, already researched: not selectable" },
        { GHOST, -1, -1, "listed, but no prerequisite has an icon: the engine" },
        { A,     -1, -1, "not listed (the researched root): the engine" },
    };
    printf("    icon      PrereqsMet CanResearchNow\n");
    for (size_t t = 0; t < sizeof tt / sizeof tt[0]; t++) {
        int pm = ao_prereqs_met(tree, ic[tt[t].i]), cr = ao_can_research(tree, ic[tt[t].i]);
        printf("    %-9s %10d %14d   %s\n", ms_data((const MsString *)(ic[tt[t].i] + F_NAME)), pm, cr, tt[t].what);
        CHECK(pm == tt[t].pm && cr == tt[t].cr);
        a_engineCalls = 0;
        unsigned char h1 = hk_prereqs_met(tree, ic[tt[t].i]), h2 = hk_can_research(tree, ic[tt[t].i]);
        CHECK(h1 == (tt[t].pm < 0 ? 0x55 : tt[t].pm) && h2 == (tt[t].cr < 0 ? 0x55 : tt[t].cr) && a_engineCalls == (tt[t].pm < 0) + (tt[t].cr < 0));
    }
    /* a ticked prerequisite counts for PrereqsMet (selection chain), not for CanResearchNow */
    CHECK(ao_prereqs_met(tree, ic[TICK]) == 0);
    a_tick(ic[B], 1); CHECK(ao_prereqs_met(tree, ic[TICK]) == 1 && ao_can_research(tree, ic[TICK]) == 0);
    a_tick(ic[B], 0); CHECK(ao_prereqs_met(tree, ic[TICK]) == 0);
    /* not affordable: CanResearchNow false whatever the prerequisites */
    ((float *)(ic[ANY2] + 0x2BC))[2] = 5; CHECK(ao_can_research(tree, ic[ANY2]) == 0 && ao_prereqs_met(tree, ic[ANY2]) == 1);
    ((float *)(ic[ANY2] + 0x2BC))[2] = 0; ((float *)(ic[ANY2] + 0x2BC))[0] = 100; CHECK(ao_can_research(tree, ic[ANY2]) == 1);   /* cost == resources */
    ((float *)(ic[ANY2] + 0x2BC))[0] = 100.5f; CHECK(ao_can_research(tree, ic[ANY2]) == 0);
    a_cost(ic[ANY2], 10);
    /* feature off / another army / a tree that is not a tree / bad data: always the engine */
    g_on[FE_ANYOF] = 0; a_engineCalls = 0; CHECK(hk_prereqs_met(tree, ic[ANY2]) == 0x55 && a_engineCalls == 1); g_on[FE_ANYOF] = 1;
    ao_unbind(); set_army(view, "tg"); CHECK(ao_prereqs_met(tree, ic[ANY2]) == AO_ENGINE);
    ao_unbind(); set_army(view, "ig"); CHECK(ao_prereqs_met(units, ic[ANY2]) == AO_ENGINE && ao_prereqs_met(tree, NULL) == AO_ENGINE);
    PTR(fi[ANY2].node, F_PREREQ + 8) = (uint8_t *)(fi[ANY2].pre) - 1; CHECK(ao_prereqs_met(tree, ic[ANY2]) == AO_ENGINE);   /* a vector that is not one */
    PTR(fi[ANY2].node, F_PREREQ + 8) = (uint8_t *)(fi[ANY2].pre + 2);
    printf("  ok: predicates: ticked counts for PrereqsMet only, not affordable = false, feature off / other army / not listed / bad data -> the engine's answer\n");

    /* first paint: LayoutInit left the any-of icons locked (all-of); the hook opens the ones whose rule is met */
    dirty_calls = 0; g_quiet = 1;
    hk_tree_layoutinit(tree, 0, 0, 0);
    g_quiet = 0;
    CHECK(U32(ic[ANY2], F_STATE) == ST_RESEARCHABLE && dirty_calls == 1);
    CHECK(U32(ic[ANYBL], F_STATE) == ST_LOCKED && U32(ic[ALLOF], F_STATE) == ST_LOCKED && U32(ic[DLC], F_STATE) == ST_DLC &&
          U32(ic[DONE], F_STATE) == ST_RESEARCHED && U32(ic[GHOST], F_STATE) == ST_LOCKED && U32(ic[X], F_STATE) == ST_LOCKED);
    printf("  ok: first paint: only the listed, locked icon with a researched prerequisite goes 3 -> 2 (state 4, researched and all-of icons untouched)\n");

    /* path walk + tooltip (path features on for this tree) */
    g_on[FE_HIGHLIGHT] = g_on[FE_TOOLTIP] = 1; g_maxNames = 4;
    strcpy(g_reqPrefix, "\nRequires: "); strcpy(g_anyPrefix, "\nRequires any of: "); strcpy(g_reqSep, ", "); strcpy(g_reqMore, ", +%d more");
    g_findChild = fk_find_child; g_tagFromStr = fk_tag; g_tagDtor = fk_tagdtor; g_configLookup = fk_lookup; g_unitName = fk_unitname; g_delete = fk_delete;
    g_assign = fk_assign; o_iconHint = fk_hint;
    U32(ic[P1], F_STATE) = ST_LOCKED; U32(ic[Q], F_STATE) = ST_LOCKED; U32(ic[A], F_STATE) = ST_LOCKED;   /* nothing researched on u_x's routes */
    a_cost(ic[A], 5); a_cost(ic[P1], 100); a_cost(ic[P2], 50); a_cost(ic[Q], 30);
    hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(g_b.tree == tree && ent_of_icon(ic[X])->anyof && ent_of_icon(ic[ONE])->anyof && !ent_of_icon(ic[ALLOF])->anyof);
    Ent *chain[16]; int n = missing_chain(ent_of_icon(ic[X]), 1, chain, 16);
    CHECK(n == 4 && chain[0]->icon == ic[A] && chain[1]->icon == ic[Q] && chain[2]->icon == ic[P2] && chain[3]->icon == ic[X]);   /* 50+30+5 < 100+5 */
    printf("  path of u_x (any of u_p1 [100 + u_a 5 = 105], u_p2 [50 + u_q 30 + u_a 5 = 85]): u_a, u_q, u_p2, u_x - only the cheaper parent\n");
    a_cost(ic[Q], 60); n = missing_chain(ent_of_icon(ic[X]), 1, chain, 16);
    CHECK(n == 3 && chain[0]->icon == ic[A] && chain[1]->icon == ic[P1] && chain[2]->icon == ic[X]);            /* now 115 > 105 */
    a_cost(ic[Q], 50); n = missing_chain(ent_of_icon(ic[X]), 1, chain, 16);
    CHECK(n == 3 && chain[1]->icon == ic[P1]);                                                                   /* a tie: the first listed */
    U32(ic[P2], F_STATE) = ST_RESEARCHED; n = missing_chain(ent_of_icon(ic[X]), 1, chain, 16);
    CHECK(n == 1 && chain[0]->icon == ic[X]);                                                                    /* one parent researched: nothing else to do */
    U32(ic[P2], F_STATE) = ST_LOCKED;
    n = missing_chain(ent_of_icon(ic[ALLOF]), 1, chain, 16); CHECK(n == 3);                                      /* all-of unit: u_a, u_b, itself */
    printf("  ok: any-of walk: cheapest missing parent, a tie = the first listed, a researched parent ends it; all-of units unchanged\n");
    MsString s; memset(&s, 0, sizeof s); hk_icon_hint(ic[X], &s, 0, 0);
    printf("  tooltip u_x: [%s]\n", log_text(ms_data(&s)));
    CHECK(!strcmp(ms_data(&s), "Research previous unit to unlock\nRequires any of: Unit u_p1 with a long display name, Unit u_p2 with a long display name"));
    memset(&s, 0, sizeof s); hk_icon_hint(ic[ONE], &s, 0, 0);                    /* any-of with a single parent: the normal text */
    printf("  tooltip u_one: [%s]\n", log_text(ms_data(&s)));
    CHECK(!strcmp(ms_data(&s), "Research previous unit to unlock\nRequires: Unit u_a with a long display name, Unit u_b with a long display name"));
    U32(ic[P1], F_STATE) = ST_RESEARCHED; memset(&s, 0, sizeof s); hk_icon_hint(ic[X], &s, 0, 0);
    CHECK(!strcmp(ms_data(&s), "Research previous unit to unlock"));              /* (a stale locked state) one parent researched: nothing to add */
    CHECK(live_engine_strings == 0);
    hk_tree_close(tree, 0, 0, 0); CHECK(!g_b.tree && !g_ao.tree);
    g_on[FE_ANYOF] = g_on[FE_HIGHLIGHT] = g_on[FE_TOOLTIP] = 0; g_nAnyLists = 0; anyeff_reset();
}

/* ==================================================================================== */
/* 0.3: ";any" marks                                                                    */
/* ==================================================================================== */
static Marks t_m;
static const Marks *mr(const char *s) { marks_read(s, strlen(s), &t_m); return &t_m; }
static int mhas(const char *name) { for (int i = 0; i < t_m.n; i++) if (!strcmp(t_m.name[i], name)) return 1; return 0; }
static int mwarn(int kind) { int c = 0; for (int i = 0; i < t_m.nWarn; i++) c += t_m.warn[i].kind == kind; return c; }
#define ROW(nm) "{\"" nm "\" requires \"p q\" costs 1 position 1 2}"

static void marks_test(void)
{
    printf("== 0.3: \";any\" marks - the mark reader (marks_read) ==\n");
    static const char *const eol[] = { "\r\n", "\n", "\r", "" };
    static const char *const yes[] = { ";any", "; any", ";//any", ";ANY", ";any_of", ";anyof", ";any ;//14", ";//14 ;any", ";  Any_Of  ", "\t;any\t;//14 ;x", ";// any ;", ";;any",
                                       ";any of", ";any one", ";any one of", ";any:", ";any.", ";ANY ONE OF: ;//14", ";//any\tof ;//3", ";any_of: ", "; any  one .", ";//17-20 ;any" };
    static const int yesAfter[] = { 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };   /* the mark after a total: taken, with a note */
    static const char *const no[] = { ";//14 any", ";anyone", ";//many", ";//14", "", ";any2", ";an y", ";company ;//any1", ";//14 ;x any_of y",
                                      ";any of these", ";any two", ";any one of us", ";of any", ";any,", ";anyof one" };
    static const int noNear[] = { 1, 0, 0, 0, 0, 0, 0, 0, 1,  1, 1, 1, 1, 1, 1 };
    static char b[20000]; const Marks *m;
    for (size_t e = 0; e < 4; e++) {
        for (size_t y = 0; y < sizeof yes / sizeof yes[0]; y++) {
            if (e < 3) snprintf(b, sizeof b, ";// head%s" ROW("u_a") "   %s%s\t" ROW("u_b") " ;//3%s", eol[e], yes[y], eol[e], eol[e]);
            else snprintf(b, sizeof b, ROW("u_b") " " ROW("u_a") "   %s", yes[y]);                      /* no line end at all */
            m = mr(b);
            CHECK(m->n == 1 && mhas("u_a") && m->rows == 2 && m->nWarn == yesAfter[y] && m->after == yesAfter[y] && !m->dropped && !m->stop);
        }
        for (size_t y = 0; y < sizeof no / sizeof no[0]; y++) {
            snprintf(b, sizeof b, ROW("u_a") "   %s%s" ROW("u_b") " ;//3%s", no[y], eol[e], eol[e]);
            m = mr(b);
            CHECK(m->n == 0 && m->nearMiss == noNear[y] && !m->orphan && mwarn(MK_NEAR) == noNear[y]);
        }
        if (e < 3) {                                                    /* the line number of a warning, for every kind of line end */
            snprintf(b, sizeof b, ";h%s" ROW("u_a") "%s" ROW("u_b") " ;//1 any%s", eol[e], eol[e], eol[e]);
            m = mr(b);
            CHECK(m->nWarn == 1 && m->warn[0].line == 3 && m->warn[0].kind == MK_NEAR && !strcmp(m->warn[0].name, "u_b"));
        }
    }
    m = mr("a\r\nb\nc\rd"); CHECK(m->crlf == 1 && m->lf == 1 && m->crOnly == 1 && !m->rows);
    CHECK(sizeof yes / sizeof yes[0] == sizeof yesAfter / sizeof yesAfter[0] && sizeof no / sizeof no[0] == sizeof noNear / sizeof noNear[0]);
    printf("  ok: the mark in %d spellings (any / any_of / anyof / any of / any one / any one of, a ':' or '.' behind) x CRLF / LF / CR / no line end;\n"
           "      %d comments that are not the mark (\";//14 any\", \";any of these\" = near miss, logged)\n",
           (int)(sizeof yes / sizeof yes[0]), (int)(sizeof no / sizeof no[0]));
    m = mr(ROW("a") " ;//14 ;any\n" ROW("b") " ;any ;//14\n" ROW("c") " ;//14 ;any ;//14\n" ROW("d") " ;//40-43 ;any\n" ROW("e") " ;//14 ;x ;any\n" ROW("f") " ;14 ;any\n");
    CHECK(m->n == 6 && m->after == 2 && m->nWarn == 2 && m->warn[0].kind == MK_AFTER && m->warn[0].line == 1 && !strcmp(m->warn[0].name, "a") && m->warn[1].line == 5);
    printf("  ok: a mark AFTER the planner's total (\";//14 ;any\") is taken and gets a note (the planner stops updating that total); before it, or after a range comment: no note\n");

    m = mr("{tech \"prog_x\" requires \"a b(ig)\" costs 2 position 2 41} ;any\r\n"); CHECK(m->rows == 1 && m->n == 1 && mhas("prog_x") && !m->nWarn);
    m = mr("{TECH \"prog_y\" requires \"a b\" costs 2} ;any"); CHECK(m->n == 1 && mhas("prog_y"));
    m = mr("{\"squad_pdf_lasgun(ig)\" requires \"a b\" costs 1 position 0 1}\t;any"); CHECK(m->n == 1 && mhas("squad_pdf_lasgun(ig)"));
    m = mr("{\"a\\\"b\" requires \"x y\" costs 1} ;any\n{\"c\" requires \"x;y z\" costs 1} ;any\n{\"d\" requires=\"p q\" costs=1} ;any");
    CHECK(m->rows == 3 && m->n == 3 && mhas("a\\\"b") && mhas("c") && mhas("d") && !m->nWarn);   /* an escaped quote, a ; inside a string, = is a blank */
    m = mr("{\"a\" requires \"p q\n costs 1} ;any\n"); CHECK(m->rows == 1 && m->n == 1 && mhas("a"));   /* a string ends at the line end */
    printf("  ok: tech entries, a name with (ig), an escaped quote, ; inside a string, = as a blank, an unclosed string\n");

    /* what the GAME does not read: Research::Load takes only `{` outside a block, and an entry ends after its position */
    {
        static const char *const stopper[] = { "any ;//14", "//any", ":any", ",any", "'any", "#any ;x", "ANY_OF", "x", "12", "\"any\"", "}", "} ;any", "\xEF\xBB\xBF", "-" };
        static const char *const word[]    = { "any",       "//any", ":any", ",any", "'any", "#any",    "ANY_OF", "x", "12", "\"any\"", "}", "}",      "???",          "-" };
        char wb[280];
        for (size_t e = 0; e < 3; e++)
            for (size_t k = 0; k < sizeof stopper / sizeof stopper[0]; k++) {
                snprintf(b, sizeof b, ";h%s" ROW("u_a") " ;any%s" ROW("u_b") "   %s%s" ROW("u_c") " ;any%s{positions {\"u_c\" 1 2}}%s" ROW("u_d") "%s",
                         eol[e], eol[e], stopper[k], eol[e], eol[e], eol[e], eol[e]);
                m = mr(b);
                CHECK(m->rows == 2 && m->n == 1 && mhas("u_a") && !mhas("u_c") && m->stop == MK_STOP && m->stopLine == 3 && !strcmp(m->stopWord, word[k]) && m->lost == 2 && !m->nWarn);
                CHECK(strstr(mk_stop_text(m, wb, sizeof wb), "the game stops reading the file here, 2 entries below are NOT loaded") != NULL);
            }
        m = mr(ROW("u_a") "\n" ROW("u_b") " any\n" ROW("u_c") "\n");
        CHECK(m->rows == 2 && m->lost == 1 && !strcmp(mk_stop_text(m, wb, sizeof wb), "text outside a block (\"any\") - the game stops reading the file here, 1 entry below is NOT loaded"));
        m = mr("} } " ROW("a") " ;any"); CHECK(m->rows == 0 && m->n == 0 && m->stop == MK_STOP && m->stopLine == 1 && !strcmp(m->stopWord, "}") && m->lost == 1);   /* a stray closing brace */
        m = mr("\xEF\xBB\xBF;h\r\n" ROW("a") " ;any\r\n" ROW("b") "\r\n");
        CHECK(m->bom && m->rows == 0 && m->n == 0 && m->stop == MK_STOP && m->stopLine == 1 && m->lost == 2 && strstr(mk_stop_text(m, wb, sizeof wb), "UTF-8 BOM") && strstr(wb, "NONE of its 2 entries"));
        m = mr("word\n"); CHECK(m->stop == MK_STOP && !m->lost && !m->rows);
        /* not a stop: a ( ) directive, a lone ), =, a {#..} block, comments, blank lines */
        m = mr("(include \"x.set\")\r\n(define \"a\" {b \"c\"} (d))\r\n ) = \t\r\n{#off \"x\"}\r\n;c\r\n\r\n" ROW("a") " ;any\r\n{IconGap 28} {GridWidth 5}\r\n" ROW("b") "\r\n");
        CHECK(m->rows == 2 && m->n == 1 && !m->stop && !m->lost && !m->nWarn && m->crlf == 9);
        printf("  ok: text outside a block (%d cases: a mark typed without its \";\", //any, :any, a string, a number, a stray }, a UTF-8 BOM ..) = the game stops reading there:\n"
               "      the entries above count, no mark is taken below, the lost entries are counted, the word and the line are kept; ( ) directives, =, {#..} are not a stop\n",
               (int)(sizeof stopper / sizeof stopper[0]) + 3);

        /* a ";" typed in front of the closing brace hides the brace */
        m = mr(ROW("u_a") " ;any\r\n{\"u_b\" requires \"p q\" costs 1 position 1 2 ;any}   ;//14\r\n" ROW("u_c") " ;any\r\n" ROW("u_d") "\r\n");
        CHECK(m->rows == 2 && m->n == 1 && mhas("u_a") && m->stop == MK_BROKEN && m->stopLine == 2 && !strcmp(m->stopWord, "u_b") && m->lost == 2 && m->nearMiss == 1 && m->warn[0].line == 2);
        CHECK(strstr(mk_stop_text(m, wb, sizeof wb), "entry \"u_b\" is not closed") && strstr(wb, "FAILS on this file here, 2 entries below it not read"));
        m = mr("{tech \"t_a\" requires \"p q\" costs 1 ;x\r\n\r\n;c\r\n" ROW("u_c") "\r\n");
        CHECK(m->rows == 1 && m->stop == MK_BROKEN && m->stopLine == 1 && !strcmp(m->stopWord, "t_a") && m->lost == 1);
        m = mr(ROW("u_a") "\n{\"u_b\" requires \"p q\"\n costs 1 position 1 2\n{IconGap 28}\n" ROW("u_c") "\n");            /* no comment at all: the line the entry opened on */
        CHECK(m->rows == 2 && m->stop == MK_BROKEN && m->stopLine == 2 && m->lost == 1);
        m = mr(ROW("u_a") "\n{\"u_b\" requires \"p q\" costs 1 ;any}");                                                     /* the file ends inside the entry */
        CHECK(m->rows == 2 && m->stop == MK_BROKEN && m->stopLine == 2 && !m->lost && m->n == 0);
        m = mr(ROW("u_a") "\n{\"u_b\" requires \"p q\" costs 1 ;x}\n{\"u_c\" requires \"p q\" costs 1 ;y}\n" ROW("u_d") "\n");   /* a second one below: still counted as lost */
        CHECK(m->rows == 2 && m->stop == MK_BROKEN && m->stopLine == 2 && m->lost == 2);
        m = mr("{\"u_a\" ;note\r\n requires \"p q\" ;note 2\r\n costs 1 position 1 2} ;any\r\n" ROW("u_b") "\r\n");         /* comments inside an entry that DOES close: fine */
        CHECK(m->rows == 2 && m->n == 1 && !m->stop && !m->lost);
        m = mr("{positions ;x\n {\"a\" 1 2}\n}\n{\"u_a\" requires \"p q\" {#x {y}} costs 1}\n"); CHECK(m->rows == 1 && !m->stop);   /* not entries: blocks inside are fine */
        /* the mark word bare inside an entry (no ";"): no word of the row grammar, the reader fails in that entry */
        static const char *const in[] = { "{\"u_b\" requires \"p q\" costs 1 position 1 2 any}", "{\"u_b\" requires \"p q\" costs 1 position 1 2 ANY_OF }   ;//3",
                                          "{\"u_b\" any requires \"p q\" costs 1 position 1 2}", "{tech \"u_b\" requires \"p q\" costs 1 anyof}", "{\"u_b\" requires \"p q\" costs 1 position 1 2 any ;x}" };
        for (size_t k = 0; k < sizeof in / sizeof in[0]; k++) {
            snprintf(b, sizeof b, ROW("u_a") " ;any\r\n%s\r\n" ROW("u_c") " ;any\r\n" ROW("u_d") "\r\n", in[k]);
            m = mr(b);
            CHECK(m->rows == 2 && m->n == 1 && mhas("u_a") && m->stop == MK_INROW && m->stopLine == 2 && !strcmp(m->stopWord, "u_b") && m->lost == 2);
            CHECK(strstr(mk_stop_text(m, wb, sizeof wb), "entry \"u_b\" has the mark word inside its braces") && strstr(wb, "FAILS on this file here, 2 entries below it not read"));
        }
        m = mr("{\"u_a\" requires \"any anyof\" costs 1 position 1 2}\n{\"any\" requires \"p q\" costs 1}\n{positions {\"any\" 1 2} any}\n{any}\n{\"u_b\" requires \"p q\" costs 1 many anyone}\n");
        CHECK(m->rows == 3 && !m->stop);                           /* the word in a string, in a block that is no entry, as part of another word: fine */
        printf("  ok: an entry whose closing brace is hidden by a \";\" in front of it (\"... 86 ;any}\") or missing = the game's reader fails there: reported with the entry's name and\n"
               "      line, the entries below counted as lost; a comment inside an entry that closes later is fine\n");
        printf("  ok: the mark word bare inside an entry's braces (\"... 86 any}\", %d places) = the reader fails in that entry: reported the same way; the word inside a string is fine\n",
               (int)(sizeof in / sizeof in[0]));
    }

    m = mr("{positions\r\n\t{\"a\" 1 2} ;any\r\n}\r\n" ROW("b") "\r\n");
    CHECK(m->rows == 1 && m->n == 0 && m->orphan == 1 && mwarn(MK_INSIDE) == 1 && m->warn[0].line == 2);
    m = mr("{positions {\"a\" 1 2}} ;any\n"); CHECK(m->rows == 0 && m->n == 0 && mwarn(MK_ORPHAN) == 1);
    m = mr("{IconGap 28} ;any\n{GridWidth 5}\n"); CHECK(m->rows == 0 && m->orphan == 1);
    m = mr(";//---- any unit ----\r\n;any\r\n" ROW("a") "\r\n");
    CHECK(m->rows == 1 && m->n == 0 && m->nearMiss == 0 && m->orphan == 1 && m->warn[0].line == 2 && m->warn[0].kind == MK_ORPHAN);
    m = mr(ROW("a") " " ROW("b") " ;any\n"); CHECK(m->rows == 2 && m->n == 1 && mhas("b"));       /* two entries on a line: the last one */
    m = mr("{\"a\"\r\n\trequires \"p q\"\r\n\tcosts 1 position 1 2} ;any\r\n"); CHECK(m->rows == 1 && m->n == 1 && mhas("a"));
    m = mr("{\"a\" ;any\r\n requires \"p q\" costs 1}\r\n"); CHECK(m->rows == 1 && m->n == 0 && mwarn(MK_INSIDE) == 1);
    m = mr(ROW("a") "\r\n;any\r\n"); CHECK(m->n == 0 && m->orphan == 1 && m->warn[0].line == 2);     /* on the next line */
    m = mr("{\"a\" ;//any of these\n requires \"p q\" costs 1}\n"); CHECK(m->n == 0 && m->nearMiss == 1);   /* inside the entry's block */
    printf("  ok: a mark on a {positions} entry / a header line / the next line / inside the block = ignored + logged; two entries on a line; an entry over several lines\n");

    m = mr("{#off\n" ROW("a") " ;any\n}\n{\"b\" requires \"p q\" {#x \"y\" (z)} costs 1} ;any\n{##c \"d\"} ;any\n");
    CHECK(m->rows == 1 && m->n == 1 && mhas("b") && m->orphan == 1 && m->warn[0].line == 5);
    m = mr(ROW("a") " ;any ;//\x93" "caf\xE9\x94 \x80 14\r\n" ROW("b") " ;\xE9" "any\r\n");
    CHECK(m->rows == 2 && m->n == 1 && mhas("a") && m->nearMiss == 1);
    printf("  ok: entries inside a {#...} block are not entries (as the engine's reader); cp1252 bytes in comments\n");

    m = mr("{\"a\" requires \"p\" costs 1} ;any\n{\"b\" requires \"\" costs 1} ;any\n{\"c\" requires \"p  q\" costs 1} ;any\n");
    CHECK(m->n == 3 && m->single == 2 && m->warn[0].kind == MK_SINGLE && m->warn[0].nreq == 1 && !strcmp(m->warn[0].name, "a") && m->warn[1].nreq == 0);
    {
        char nm63[64], nm64[65]; memset(nm63, 'x', 63); nm63[63] = 0; memset(nm64, 'y', 64); nm64[64] = 0;
        snprintf(b, sizeof b, "{\"%s\" requires \"p q\" costs 1} ;any\n{\"%s\" requires \"p q\" costs 1} ;any\n", nm64, nm63);
        m = mr(b); CHECK(m->rows == 2 && m->n == 1 && mhas(nm63) && m->dropped == 1 && mwarn(MK_LONG) == 1);
        size_t n = 0;
        for (int i = 0; i < MAX_ANYOF + 2; i++) n += (size_t)snprintf(b + n, sizeof b - n, "{\"u_%03d\" requires \"p q\" costs 1} ;any\r\n", i);
        m = mr(b); CHECK(m->rows == MAX_ANYOF + 2 && m->n == MAX_ANYOF && m->dropped == 2 && mwarn(MK_MANY) == 2 && mhas("u_127") && !mhas("u_128"));
        m = mr(ROW("a") " ;any\n" ROW("a") " ;any\n"); CHECK(m->rows == 2 && m->n == 1 && !m->dropped);
        n = 0;
        for (int i = 0; i < 30; i++) n += (size_t)snprintf(b + n, sizeof b - n, "{\"w_%02d\" requires \"p q\" costs 1} ;//1 any\n", i);
        m = mr(b); CHECK(m->nearMiss == 30 && m->nWarn == MK_MAX_WARN && m->warnLost == 30 - MK_MAX_WARN);
    }
    {
        static const char s[] = ";c\r\n{IconGap 28}\r\n" ROW("a") " ;any\r\n" ROW("b") "\r\n";
        m = mr(s); CHECK(m->firstRowEnd == (size_t)(strstr(s, "1 2}") - s) + 4);
        static const char z[] = ROW("a") " ;any\n\0" ROW("b") " ;any\n";
        marks_read(z, sizeof z - 1, &t_m); CHECK(t_m.rows == 1 && t_m.n == 1);                          /* the text ends at a NUL */
    }
    printf("  ok: one prerequisite = listed + a note; a name over 63 characters and the %dth mark are dropped + logged; a name marked twice counts once\n", MAX_ANYOF + 1);

    char army[24];
    CHECK(mk_army_of("set/dynamic_campaign/unit_research_ig.set", 41, army) && !strcmp(army, "ig"));
    CHECK(mk_army_of("/SET/DYNAMIC_CAMPAIGN/UNIT_RESEARCH_TG.SET", 42, army) && !strcmp(army, "tg"));
    CHECK(mk_army_of("x/unit_research_a/unit_research_sm.set", 38, army) && !strcmp(army, "sm"));
    CHECK(!mk_army_of("unit_research_.set", 18, army) && !mk_army_of("unit_research_ig.set.bak", 24, army) && !mk_army_of("unit_research_ig.txt", 20, army));
    CHECK(!mk_army_of("unit_research_bad army.set", 26, army) && !mk_army_of("research_ig.set", 15, army) && !mk_army_of("unit_research_abcdefghijklmnopqrstuvwx.set", 42, army));
    CHECK(mk_army_of("unit_research_abcdefghijklmnopqrstuvw.set", 41, army) && strlen(army) == 23);
    printf("  ok: the army comes from the file name ...unit_research_<army>.set (any case, any folder)\n");
}

/* a fake eSDLReader with its lexer stack, as the row parser's ctx = {reader*, .., research*} */
typedef struct { uint8_t *ctx[3]; uint8_t *reader, *lex, *lex2, *stack[4]; } FakeRd;
static int rd_stubCalls;
static void *rd_stub(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; rd_stubCalls++; return (void *)0x99; }
static AnyFn rd_entry;                                              /* what a "row parser call" calls: the hook, or the patched engine entry */
static void ms_setn(MsString *s, const char *c, size_t n)
{
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, c, n); s->cap = 15; }
    else { char *p = malloc(n + 1); memcpy(p, c, n); p[n] = 0; s->u.ptr = p; s->cap = n; }
    s->size = n;
}
static MsString *rd_text(FakeRd *r) { return (MsString *)(r->lex + O_LX_TEXT); }
static void rd_make(FakeRd *r, const char *text, size_t n, const char *name, void *research)
{
    memset(r, 0, sizeof *r);
    r->reader = calloc(1, 0x100); r->lex = calloc(1, 0x200); r->lex2 = calloc(1, 0x200);
    r->stack[0] = r->lex; r->stack[1] = r->lex2;
    PTR(r->reader, O_RD_STACK) = (uint8_t *)r->stack; PTR(r->reader, O_RD_STACKEND) = (uint8_t *)(r->stack + 1);
    ms_setn(rd_text(r), text, n); ms_set((MsString *)(r->lex + O_LX_NAME), name);
    PTR(r->lex, O_LX_CURSOR) = (uint8_t *)ms_data(rd_text(r));
    r->ctx[0] = r->reader; r->ctx[2] = research;
}
static void *rd_row(FakeRd *r, size_t cursor)
{
    PTR(r->lex, O_LX_CURSOR) = (uint8_t *)ms_data(rd_text(r)) + cursor;
    return rd_entry(r->ctx, 0, 0, 0);
}
/* a whole load as the engine does it: one row parser call per entry, the cursor inside the first entry, then further on */
static int rd_load(FakeRd *r)
{
    Marks *m = malloc(sizeof *m); const MsString *t = rd_text(r);
    marks_read(ms_data(t), t->size, m);
    int rows = m->rows; size_t fe = m->firstRowEnd; free(m);
    for (int k = 0; k < rows; k++) { size_t c = k ? fe + (size_t)k : fe - 1; rd_row(r, c > t->size ? t->size : c); }
    return rows;
}
static int eff_n(const char *army) { const AnyList *L = anyeff_of(army); return L ? L->n : -1; }
static int eff_has(const char *army, const char *nm) { const AnyList *L = anyeff_of(army); return L && anylist_has(L, nm, strlen(nm)); }
/* the good file's marks are in (3 names for ig), then ONE row parser call for a file that is no research file by its
   name: passed through once, nothing read, the marks stay */
static int rd_kept(FakeRd *good, void *ctx)
{
    rd_load(good);
    if (eff_n("ig") != 3) return 0;
    int sc = rd_stubCalls, ps = g_mk.parses;
    void *ret = rd_entry(ctx, 0, 0, 0);
    return ret == (void *)0x99 && rd_stubCalls == sc + 1 && g_mk.parses == ps && eff_n("ig") == 3 && eff_has("ig", "u_a");
}
/* the good file's marks are in (3 names for ig), then ONE row parser call with ctx: passed through once, the marks of
   the army read last (ig) taken out */
static int rd_badCases;
static int rd_bad(FakeRd *good, void *ctx)
{
    rd_badCases++;
    rd_load(good);
    if (eff_n("ig") != 3) return 0;
    int sc = rd_stubCalls;
    void *ret = rd_entry(ctx, 0, 0, 0);
    return ret == (void *)0x99 && rd_stubCalls == sc + 1 && eff_n("ig") == 2 && !eff_has("ig", "u_a");
}

static void marks_hook_test(void)
{
    printf("== 0.3: \";any\" marks - the row parser hook on a fake reader ==\n");
    set_fake_layout(); g_verbose = 0; g_on[FE_ANYOF] = g_on[FE_MARKS] = 1;
    o_rowParse = rd_stub; rd_entry = hk_row_parse; rd_stubCalls = 0; memset(&g_mk, 0, sizeof g_mk);
    g_aoPage = (uint8_t *)16;                                         /* as if the predicates were hooked: no lazy install in this part */
    g_quiet = 1; g_nAnyLists = 0; anyof_add_line("ig=zz_ini,u_b"); anyeff_reset();
    static const char T1[] = ";// test\r\n{IconGap 28}\r\n\t" ROW("u_a") "   ;any ;//3\r\n\t" ROW("u_b") "   ;//3 ;any\r\n\t" ROW("u_c") "   ;//3\r\n";
    static const char T2[] = ";// test\r\n{IconGap 28}\r\n\t" ROW("u_a") "   ;//3\r\n\t" ROW("u_b") "   ;//3\r\n\t" ROW("u_c") "   ;//3\r\n";
    static const char T3[] = ROW("t_a") " ;any\n" ROW("t_b") "\n";
    const size_t c1 = (size_t)(strstr(T1, "\"u_a\"") - T1) + 5, c2 = (size_t)(strstr(T1, "\"u_b\"") - T1) + 5, c3 = (size_t)(strstr(T1, "\"u_c\"") - T1) + 5;
    static int research, research2;
    FakeRd r; rd_make(&r, T1, sizeof T1 - 1, "set/dynamic_campaign/unit_research_ig.set", &research);
    int l0 = g_logLines;
    void *ret = rd_row(&r, c1);
    CHECK(ret == (void *)0x99 && rd_stubCalls == 1 && g_mk.parses == 1 && g_mk.loads == 1 && g_logLines == l0 + 1);
    CHECK(eff_n("ig") == 3 && eff_has("ig", "u_a") && eff_has("ig", "u_b") && eff_has("ig", "zz_ini") && !eff_has("ig", "u_c") && !strcmp(mk_last_army(), "ig"));
    CHECK(!strcmp(g_lastLog, "any-of: unit_research_ig.set: 3 entries, 2 marked \";any\" (u_a, u_b) + 2 from ini [anyof] = 3 any-of unit(s) for army \"ig\""));
    printf("  log: %s\n", g_lastLog);
    CHECK(anylist_of("ig")->n == 2);                                  /* the ini list itself never changes */
    rd_row(&r, c2); rd_row(&r, c3);
    CHECK(rd_stubCalls == 3 && g_mk.parses == 1 && g_mk.loads == 1 && g_logLines == l0 + 1);
    printf("  ok: first entry of a load: the file text is read once, marks UNION the ini names; the later entries of that load only pass through\n");
    rd_row(&r, c1); rd_row(&r, c2); rd_row(&r, c3);                   /* the same file loaded again: read again, nothing new to say */
    CHECK(g_mk.parses == 2 && g_mk.loads == 2 && eff_n("ig") == 3 && g_logLines == l0 + 1);
    FakeRd r2; rd_make(&r2, T2, sizeof T2 - 1, "set/dynamic_campaign/unit_research_ig.set", &research);
    int sc = rd_stubCalls; rd_load(&r2);                              /* the file without its marks */
    CHECK(rd_stubCalls == sc + 3 && g_mk.parses == 3 && eff_n("ig") == 2 && eff_has("ig", "zz_ini") && eff_has("ig", "u_b") && !eff_has("ig", "u_a") && g_logLines == l0 + 2);
    CHECK(strstr(g_lastLog, "3 entries, 0 marked \";any\" + 2 from ini [anyof] = 2 any-of unit(s) for army \"ig\"") != NULL);
    printf("  log: %s\n", g_lastLog);
    FakeRd r3; rd_make(&r3, T3, sizeof T3 - 1, "/SET/DYNAMIC_CAMPAIGN/UNIT_RESEARCH_TG.SET", &research2);
    rd_load(&r3);
    CHECK(eff_n("tg") == 1 && eff_has("tg", "t_a") && eff_n("ig") == 2 && !strcmp(mk_last_army(), "tg") && !anylist_of("tg"));
    rd_load(&r); CHECK(eff_n("ig") == 3 && eff_n("tg") == 1);
    FakeRd r3b; rd_make(&r3b, T2, sizeof T2 - 1, "set/dynamic_campaign/unit_research_tg.set", &research2);
    rd_load(&r3b); CHECK(eff_n("tg") == -1 && eff_n("ig") == 3);       /* no mark left and no ini line: the army's list is gone */
    printf("  ok: a load without the marks takes them out again, the ini names stay; each army's file only changes its own list\n");

    rd_load(&r); int ps = g_mk.parses;
    rd_row(&r, c3 + 1); CHECK(g_mk.parses == ps);                     /* further on in the same load */
    r.ctx[2] = (uint8_t *)&research2; rd_row(&r, c3 + 2); CHECK(g_mk.parses == ps + 1);   /* the same text for another Research object = another load */
    r.ctx[2] = (uint8_t *)&research;
    PTR(r.reader, O_RD_STACKEND) = (uint8_t *)(r.stack + 2);          /* entries of an (include)d file: two lexers, the outer cursor stands still */
    ps = g_mk.parses; rd_row(&r, c1); CHECK(g_mk.parses == ps + 1 && eff_n("ig") == 3);
    rd_row(&r, c1); rd_row(&r, c1); CHECK(g_mk.parses == ps + 1);
    PTR(r.reader, O_RD_STACKEND) = (uint8_t *)(r.stack + 1);
    printf("  ok: a new load = another text / Research object, or the cursor back at the first entry; (include)d entries do not re-read the outer file\n");

    /* nothing readable where the engine's objects should be: no crash, the engine's parser is still called once, the file marks are dropped */
    uint8_t *resv = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS), *noacc = VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
    CHECK(resv && noacc);
    CHECK(rd_bad(&r, NULL)); CHECK(rd_bad(&r, (void *)8)); CHECK(rd_bad(&r, resv)); CHECK(rd_bad(&r, noacc));
    static uint8_t *ctx2[3]; ctx2[2] = (uint8_t *)&research;
    CHECK(rd_bad(&r, ctx2));                                          /* no reader */
    ctx2[0] = resv; CHECK(rd_bad(&r, ctx2)); ctx2[0] = noacc + 0x100; CHECK(rd_bad(&r, ctx2));
    uint8_t *rdr = calloc(1, 0x100); ctx2[0] = rdr;
    CHECK(rd_bad(&r, ctx2));                                          /* a reader with no lexer stack */
    static uint8_t *stk[80];
    PTR(rdr, O_RD_STACK) = (uint8_t *)stk; PTR(rdr, O_RD_STACKEND) = (uint8_t *)stk; CHECK(rd_bad(&r, ctx2));               /* empty */
    PTR(rdr, O_RD_STACKEND) = (uint8_t *)(stk + 70); CHECK(rd_bad(&r, ctx2));                                               /* 70 lexers */
    PTR(rdr, O_RD_STACK) = (uint8_t *)stk + 1; PTR(rdr, O_RD_STACKEND) = (uint8_t *)(stk + 1) + 1; CHECK(rd_bad(&r, ctx2));   /* not aligned */
    PTR(rdr, O_RD_STACK) = resv; PTR(rdr, O_RD_STACKEND) = resv + 8; CHECK(rd_bad(&r, ctx2));
    PTR(rdr, O_RD_STACK) = (uint8_t *)stk; PTR(rdr, O_RD_STACKEND) = (uint8_t *)(stk + 1);
    stk[0] = NULL; CHECK(rd_bad(&r, ctx2));                           /* no lexer */
    stk[0] = resv; CHECK(rd_bad(&r, ctx2)); stk[0] = noacc; CHECK(rd_bad(&r, ctx2));
    uint8_t *lx = calloc(1, 0x200); stk[0] = lx;
    MsString *ts = (MsString *)(lx + O_LX_TEXT), *ns = (MsString *)(lx + O_LX_NAME);
    ms_set(ns, "set/dynamic_campaign/unit_research_ig.set");
    CHECK(rd_bad(&r, ctx2));                                          /* the text string is all zero */
    ms_setn(ts, T1, sizeof T1 - 1); const char *keep = ts->u.ptr; size_t cap = ts->cap;
    PTR(lx, O_LX_CURSOR) = (uint8_t *)keep + c1;
    rd_load(&r2); rd_entry(ctx2, 0, 0, 0); CHECK(eff_n("ig") == 3);    /* this hand-made reader is a good one */
    ts->size = cap + 1; CHECK(rd_bad(&r, ctx2)); ts->size = sizeof T1 - 1;                     /* size > capacity */
    ts->cap = 7; CHECK(rd_bad(&r, ctx2)); ts->cap = cap;
    ts->size = 0; CHECK(rd_bad(&r, ctx2)); ts->size = sizeof T1 - 1;
    ts->u.ptr = NULL; CHECK(rd_bad(&r, ctx2)); ts->u.ptr = (char *)resv; CHECK(rd_bad(&r, ctx2)); ts->u.ptr = (char *)noacc; CHECK(rd_bad(&r, ctx2));
    ts->u.ptr = keep;
    PTR(lx, O_LX_CURSOR) = (uint8_t *)keep - 1; CHECK(rd_bad(&r, ctx2));                        /* the cursor outside the text */
    PTR(lx, O_LX_CURSOR) = (uint8_t *)keep + sizeof T1; CHECK(rd_bad(&r, ctx2));
    PTR(lx, O_LX_CURSOR) = NULL; CHECK(rd_bad(&r, ctx2));
    {
        size_t big = 5u << 20; char *bigText = malloc(big + 1); memset(bigText, ' ', big); memcpy(bigText, T1, sizeof T1 - 1); bigText[big] = 0;
        ts->u.ptr = bigText; ts->size = big; ts->cap = big; PTR(lx, O_LX_CURSOR) = (uint8_t *)bigText + c1;
        CHECK(rd_bad(&r, ctx2));                                      /* 5 MB of text */
        ts->u.ptr = keep; ts->size = sizeof T1 - 1; ts->cap = cap; free(bigText);
    }
    PTR(lx, O_LX_CURSOR) = (uint8_t *)keep + c1;
    ms_set(ns, "set/dynamic_campaign/research.set");                  /* not a research file by its name */
    CHECK(rd_kept(&r, ctx2));
    int ld = g_mk.loads; ps = g_mk.parses;
    PTR(lx, O_LX_CURSOR) = (uint8_t *)keep + c2; rd_entry(ctx2, 0, 0, 0); CHECK(g_mk.loads == ld && g_mk.parses == ps);   /* not asked again for every entry */
    ns->size = ns->cap + 5; CHECK(rd_kept(&r, ctx2));                 /* a name that is not a string */
    printf("  ok: %d broken readers (NULL / unreadable / reserved memory, a bad stack, a bad string, the cursor outside the text, 5 MB of text):\n"
           "      no crash, the engine's parser called exactly once each time, the file marks of the army read last taken out (ini names stay);\n"
           "      a file with another name: passed through, nothing read, no army's marks changed\n", rd_badCases);

    /* one unreadable call costs only the army read last its file marks */
    rd_load(&r); rd_load(&r3);
    CHECK(eff_n("ig") == 3 && eff_n("tg") == 1 && !strcmp(mk_last_army(), "tg"));
    sc = rd_stubCalls; rd_entry(NULL, 0, 0, 0);
    CHECK(rd_stubCalls == sc + 1 && eff_n("ig") == 3 && eff_has("ig", "u_a") && eff_n("tg") == -1);
    rd_entry(NULL, 0, 0, 0); rd_entry((void *)8, 0, 0, 0); CHECK(eff_n("ig") == 3);          /* more of them: nothing else goes */
    int lg = g_logLines; rd_load(&r3);
    CHECK(eff_n("tg") == 1 && eff_n("ig") == 3 && g_logLines == lg + 1 && strstr(g_lastLog, "1 marked \";any\" (t_a)"));   /* its next good load brings them back, logged again */
    rd_load(&r); rd_entry(NULL, 0, 0, 0);
    CHECK(eff_n("ig") == 2 && eff_has("ig", "zz_ini") && eff_has("ig", "u_b") && !eff_has("ig", "u_a") && eff_n("tg") == 1);
    printf("  ok: ig and tg loaded with marks, then one unreadable row parser call: only the army read last loses its file marks (ini names stay), the other army keeps them\n");

    /* the engine's own entry count of a load (= its row parser calls) against the dll's count of the file */
    rd_load(&r); g_mk.nMismatch = 0;
    rd_row(&r, c1); rd_row(&r, c2);                                   /* a load of 2 calls on a file of 3 entries */
    lg = g_logLines; rd_load(&r3);
    CHECK(g_logLines == lg + 1 && strstr(g_lastLog, "unit_research_ig.set: the game parsed 2 entries, the dll counts 3 in the file (the next load started)") && strstr(g_lastLog, "check_marks.py"));
    printf("  log: %s\n", g_lastLog);
    lg = g_logLines; mk_calls_check("the research tree opened"); mk_calls_check("the research tree opened");
    CHECK(g_logLines == lg && g_mk.checked);                         /* tg: 2 calls, 2 entries: nothing to say */
    rd_row(&r, c1); lg = g_logLines;
    mk_calls_check("the research tree opened"); mk_calls_check("the research tree opened");
    CHECK(g_logLines == lg + 1 && strstr(g_lastLog, "the game parsed 1 entries, the dll counts 3 in the file (the research tree opened)"));   /* once per load */
    PTR(r.reader, O_RD_STACKEND) = (uint8_t *)(r.stack + 2);
    rd_load(&r3); rd_row(&r, c1); rd_row(&r, c1); lg = g_logLines; rd_load(&r3);
    CHECK(g_logLines == lg);                                          /* entries of an (include)d file are not in the outer text: not compared */
    PTR(r.reader, O_RD_STACKEND) = (uint8_t *)(r.stack + 1);
    printf("  ok: a load that made fewer row parser calls than the file has entries is logged once (when the next load starts or the tree opens); an equal count says nothing\n");

    /* a file the game does not read to its end: the marks above the stop count, the log says where and how many are lost */
    {
        static const char T6[] = ROW("s_a") " ;any\r\n" ROW("s_b") "   any ;//3\r\n" ROW("s_c") " ;any\r\n";
        static const char T7[] = ROW("s_a") " ;any\r\n{\"s_b\" requires \"p q\" costs 1 position 1 2 ;any}   ;//3\r\n" ROW("s_c") " ;any\r\n";
        FakeRd r6, r7; rd_make(&r6, T6, sizeof T6 - 1, "unit_research_st.set", &research); rd_make(&r7, T7, sizeof T7 - 1, "unit_research_st.set", &research);
        int calls6 = rd_load(&r6);
        CHECK(calls6 == 2 && eff_n("st") == 1 && eff_has("st", "s_a") && !eff_has("st", "s_c"));
        CHECK(!strcmp(g_lastLog, "any-of: unit_research_st.set line 2: text outside a block (\"any\") - the game stops reading the file here, 1 entry below is NOT loaded"));
        printf("  log: %s\n", g_lastLog);
        lg = g_logLines; int calls7 = rd_load(&r7);
        CHECK(calls7 == 2 && eff_n("st") == 1 && g_logLines == lg + 3 && strstr(g_lastLog, "line 2: comment mentions \"any\""));   /* summary, the broken line, the near miss */
        lg = g_logLines; rd_load(&r6); CHECK(g_logLines == lg + 2);   /* 2 calls each time, as the dll counts: no "parsed" line */
    }
    printf("  ok: a mark typed without its \";\" / in front of the closing brace: the load is logged with the line, what the game does there and how many entries are lost\n");
    anyeff_reset(); g_mk.nLogged = 0;

    rd_load(&r); ps = g_mk.parses; sc = rd_stubCalls;
    g_on[FE_MARKS] = 0; rd_row(&r, c1); CHECK(g_mk.parses == ps && rd_stubCalls == sc + 1 && eff_n("ig") == 3); g_on[FE_MARKS] = 1;
    g_mk.busy = 1; rd_row(&r, c1); CHECK(g_mk.parses == ps && rd_stubCalls == sc + 2); g_mk.busy = 0;
    for (int i = 0; i < 8; i++) { char nm[64]; snprintf(nm, sizeof nm, "unit_research_x%d.set", i); FakeRd q; rd_make(&q, T3, sizeof T3 - 1, nm, &research); rd_load(&q); }
    CHECK(eff_n("x6") == 1 && eff_n("x7") == -1 && strstr(g_lastLog, "NOT used") && eff_n("ig") == 3);   /* ig + x0..x6 = 8 armies */
    printf("  ok: feature off / a second thread inside the hook = plain pass-through; a ninth army with marks is refused + logged\n");

    /* lazy install: [anyof] names nothing, so the predicates are not hooked until a mark shows up */
    g_nAnyLists = 0; anyeff_reset(); memset(&g_mk, 0, sizeof g_mk); g_aoPage = NULL; E_PREREQS_MET = E_CAN_RESEARCH = NULL;
    rd_load(&r2);                                                     /* a file without marks */
    CHECK(!g_mk.lazyTried && g_on[FE_ANYOF] && g_on[FE_MARKS] && eff_n("ig") == -1);
    rd_load(&r);                                                      /* the first mark; in this test there are no predicates to hook */
    CHECK(g_mk.lazyTried && !g_on[FE_ANYOF] && !g_on[FE_MARKS] && strstr(g_lastLog, "stay without effect"));
    sc = rd_stubCalls; rd_row(&r, c1); CHECK(rd_stubCalls == sc + 1);
    printf("  ok: no [anyof] name: a file without marks leaves the predicates alone; the first mark asks for their hooks once (a failure = any-of off, logged)\n");

    /* the marks feed 0.2's rule: predicates and first paint follow the file */
    g_on[FE_ANYOF] = g_on[FE_MARKS] = 1; g_aoPage = (uint8_t *)16; memset(&g_mk, 0, sizeof g_mk); anyeff_reset();
    g_afford = af_afford; o_prereqsMet = af_engine_pred; o_canResearch = af_engine_pred;
    fake_vt_icon[SL_MARKDIRTY] = (void *)fake_mark_dirty; o_treeLayoutInit = fk_any; o_treeClose = fk_any; o_treeDtor = fk_any;
    uint8_t *tree = calloc(1, 0x400), *view = calloc(1, 0x400), *units = calloc(1, 0x400);
    VT(tree) = fake_vt_tree; VT(view) = fake_vt_view; VT(units) = fake_vt_other;
    PTR(tree, F_OWNER) = view; PTR(tree, F_UNITS) = units; set_army(view, "ig");
    static FakeIcon fi[3]; static uint8_t *ic[3]; const char *none[] = { 0 }, *p_m[] = { "u_pa", "u_pb" };
    ic[0] = mk_icon(&fi[0], units, "u_pa", ST_RESEARCHED, 1, none, 0); ic[1] = mk_icon(&fi[1], units, "u_pb", ST_LOCKED, 1, none, 0);
    ic[2] = mk_icon(&fi[2], units, "u_m", ST_LOCKED, 1, p_m, 2);
    for (int i = 0; i < 3; i++) a_cost(ic[i], 10);
    mk_icon_map(tree, ic, 3);
    PTR(units, F_CHILD) = (uint8_t *)ic; PTR(units, F_CHILD + 8) = (uint8_t *)(ic + 3);
    ao_unbind();
    CHECK(ao_prereqs_met(tree, ic[2]) == AO_ENGINE && !ao_icon_listed(tree, ic[2]));
    static const char T4[] = "{\"u_m\" requires \"u_pa u_pb\" costs 1 position 0 2} ;any\r\n", T5[] = "{\"u_m\" requires \"u_pa u_pb\" costs 1 position 0 2} ;//2\r\n";
    FakeRd r4, r5; rd_make(&r4, T4, sizeof T4 - 1, "unit_research_ig.set", &research); rd_make(&r5, T5, sizeof T5 - 1, "unit_research_ig.set", &research);
    rd_load(&r4);
    CHECK(ao_prereqs_met(tree, ic[2]) == 1 && ao_can_research(tree, ic[2]) == 1 && ao_icon_listed(tree, ic[2]));
    rd_load(&r5);
    CHECK(ao_prereqs_met(tree, ic[2]) == AO_ENGINE && !ao_icon_listed(tree, ic[2]));
    rd_load(&r4); dirty_calls = 0;
    hk_tree_layoutinit(tree, 0, 0, 0);
    CHECK(U32(ic[2], F_STATE) == ST_RESEARCHABLE && dirty_calls == 1);
    hk_tree_close(tree, 0, 0, 0);
    g_quiet = 0;
    printf("  ok: a marked entry answers with ANY (PrereqsMet / CanResearchNow 1 with one of two prerequisites researched) and opens at first paint;\n"
           "      the same entry loaded without its mark is the engine's again (the tree's cached list follows every load)\n");
    g_on[FE_ANYOF] = g_on[FE_MARKS] = 0; g_aoPage = NULL; g_nAnyLists = 0; anyeff_reset(); memset(&g_mk, 0, sizeof g_mk);
}

/* ---- the real research files (copies in tests\sets; tests\make_sets.py) ---- */
static char *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)sz + 1); *n = fread(b, 1, (size_t)sz, f); b[*n] = 0; fclose(f);
    return b;
}
static void marks_print(const Marks *m)
{
    printf("    %d entries, %d marked \";any\"", m->rows, m->n);
    for (int i = 0; i < m->n; i++) printf("%s%s", i ? ", " : ": ", m->name[i]);
    printf("\n    line ends: %d CRLF, %d LF only, %d CR only; first entry ends at byte %u\n", m->crlf, m->lf, m->crOnly, (unsigned)m->firstRowEnd);
    char wb[280];
    if (m->stop) printf("    line %d: %s\n", m->stopLine, mk_stop_text(m, wb, sizeof wb));
    for (int i = 0; i < m->nWarn; i++) printf("    line %d: %s\n", m->warn[i].line, mk_warn_text(&m->warn[i], wb, sizeof wb));
    if (m->warnLost) printf("    %d more such line(s)\n", m->warnLost);
    if (m->dropped) printf("    %d marked entr%s not taken\n", m->dropped, m->dropped == 1 ? "y" : "ies");
}
static int set_mode(const char *file)                                /* rt_test.exe set <file>: by hand */
{
    size_t n; char *t = read_file(file, &n);
    if (!t) { printf("%s: cannot read\n", file); return 1; }
    static Marks m; marks_read(t, n, &m);
    printf("%s (%u bytes), as the dll reads it:\n", file, (unsigned)n);
    marks_print(&m);
    return 0;
}
/* rt_test.exe raw <file..>: the reader's whole result per file in a form a script can compare with mod\check_marks.py
   (names as hex). The text ends exactly at a no-access page with no 0 behind it: a read past the end faults. */
static int raw_mode(int nf, char **files)
{
    static Marks m;
    for (int k = 0; k < nf; k++) {
        size_t n; char *t = read_file(files[k], &n);
        if (!t) { printf("F cannot read %s\n", files[k]); return 1; }
        size_t room = (n + 0xFFF) & ~(size_t)0xFFF; if (!room) room = 0x1000;
        uint8_t *pg = VirtualAlloc(NULL, room + 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        DWORD old;
        if (!pg || !VirtualProtect(pg + room, 0x1000, PAGE_NOACCESS, &old)) { printf("F no memory\n"); return 1; }
        char *at = (char *)pg + room - n; memcpy(at, t, n); free(t);
        marks_read(at, n, &m);
        printf("F rows=%d n=%d near=%d orphan=%d single=%d after=%d dropped=%d warn=%d lf=%d crlf=%d cr=%d first=%u stop=%d line=%d lost=%d bom=%d\n",
               m.rows, m.n, m.nearMiss, m.orphan, m.single, m.after, m.dropped, m.nWarn + m.warnLost, m.lf, m.crlf, m.crOnly, (unsigned)m.firstRowEnd,
               m.stop == MK_BROKEN ? 2 : m.stop == MK_INROW ? 3 : m.stop ? 1 : 0, m.stopLine, m.lost, m.bom);
        for (int i = 0; i < m.n; i++) { printf("M "); for (const char *c = m.name[i]; *c; c++) printf("%02x", (unsigned char)*c); printf("\n"); }
        for (int i = 0; i < m.nBtn; i++) printf("B %d %g %s\n", m.btn[i].line, m.btn[i].row, m.btn[i].text);
        for (int i = 0; i < m.nWarn; i++) printf("W %d %d\n", m.warn[i].kind, m.warn[i].line);
        if (m.stop) { printf("S "); for (const char *c = m.stopWord; *c; c++) printf("%02x", (unsigned char)*c); printf("\n"); }
        VirtualFree(pg, 0, MEM_RELEASE);
    }
    return 0;
}
/* what mod\check_marks.py (the Python port) found in the same file: the line of expect.txt */
static void expect_line(const Marks *m, const char *rel, char *out, size_t n)
{
    char names[MAX_ANYOF * 64 + 8]; size_t nn = 0; names[0] = 0;
    for (int i = 0; i < m->n; i++) nn += (size_t)snprintf(names + nn, sizeof names - nn, "%s%s", i ? "," : "", m->name[i]);
    char lines[400]; size_t ln = 0; lines[0] = 0;
    for (int i = 0; i < m->nWarn && ln + 16 < sizeof lines; i++) ln += (size_t)snprintf(lines + ln, sizeof lines - ln, "%s%d", i ? "," : "", m->warn[i].line);
    char stop[128]; snprintf(stop, sizeof stop, "-");
    char btn[MK_MAX_BTN * 80 + 8]; size_t bn = 0; strcpy(btn, "-");
    for (int i = 0; i < m->nBtn; i++) bn += (size_t)snprintf(btn + bn, sizeof btn - bn, "%s%s@%g", i ? "," : "", m->btn[i].text, m->btn[i].row);
    if (m->stop) snprintf(stop, sizeof stop, "%s:%d:%d:%s", m->stop == MK_BROKEN ? "broken" : m->stop == MK_INROW ? "inrow" : "stop", m->stopLine, m->lost, m->stopWord);
    snprintf(out, n, "%s rows=%d marks=%s near=%d orphan=%d single=%d after=%d dropped=%d warnlines=%s lf=%d crlf=%d cr=%d first=%u buttons=%s stop=%s", rel, m->rows, m->n ? names : "-",
             m->nearMiss, m->orphan, m->single, m->after, m->dropped, m->nWarn ? lines : "-", m->lf, m->crlf, m->crOnly, (unsigned)m->firstRowEnd, btn, stop);
}
/* a whole line of expect.txt equals `line` */
static int expect_has(const char *expect, const char *line)
{
    for (const char *p = expect; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        size_t l = strcspn(p, "\r\n");
        if (l == strlen(line) && !memcmp(p, line, l)) return 1;
    }
    return 0;
}
/* rt_test.exe buttons <ini> <file..>: the tabs and regiment buttons each research file gives, with that ini read first */
static int buttons_mode(int nf, char **a)
{
    wchar_t w[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, a[0], -1, w, MAX_PATH); GetFullPathNameW(w, MAX_PATH, g_ini, NULL);
    set_fake_layout(); g_quiet = 1; read_ini(); g_quiet = 0; g_verbose = 0;
    g_on[FE_ANYOF] = g_on[FE_MARKS] = 1; g_aoPage = (uint8_t *)16; o_rowParse = rd_stub; rd_entry = hk_row_parse; memset(&g_mk, 0, sizeof g_mk);
    for (int k = 1; k < nf; k++) {
        size_t n; char *t = read_file(a[k], &n); if (!t) { printf("F cannot read %s\n", a[k]); return 1; }
        static int research; FakeRd r; rd_make(&r, t, n, a[k], &research); rd_load(&r);
        const char *army = mk_last_army(); const TabList *T = tablist_of(army); const DocList *L = doclist_of(army);
        printf("F %s %s\n", army, btn_place(army) >= 0 ? "file" : "ini");
        for (int i = 0; T && i < T->n; i++) printf("T %s:%g\n", T->t[i].label, T->t[i].row);
        for (int d = 0; L && d < L->n; d++) { printf("D %s", L->d[d].label); for (int i = 0; i < T->n; i++) if (L->d[d].has >> i & 1) printf(";%s:%g", T->t[i].label, L->d[d].row[i]); printf("\n"); }
        free(t);
    }
    return 0;
}
static int sets_test(const char *dir)
{
    printf("== 0.3: the research files (copies of the mod's, %s) as the dll reads them ==\n", dir);
    set_fake_layout(); g_verbose = 0; o_rowParse = rd_stub; rd_entry = hk_row_parse;
    char path[MAX_PATH]; size_t en = 0;
    snprintf(path, sizeof path, "%s\\expect.txt", dir);
    char *expect = read_file(path, &en);
    if (!expect) { printf("FAIL: %s not found (run tests\\make_sets.py)\n", path); return 1; }
    static const struct { const char *army; int must; } A[] = { { "ig", 1 }, { "tg", 1 }, { "sm", 1 }, { "csm", 0 } };
    static Marks m; int bad = 0; char line[MAX_ANYOF * 64 + 600], name[96], rel[64];
    for (int a = 0; a < 4; a++) {
        snprintf(rel, sizeof rel, "unit_research_%s.set", A[a].army);
        snprintf(path, sizeof path, "%s\\%s", dir, rel);
        size_t n; char *t = read_file(path, &n);
        if (!t) {
            snprintf(line, sizeof line, "%s missing", rel);
            int exp = strstr(expect, line) != NULL;
            printf("  %s: no such file in the mod%s\n", rel, A[a].must ? " - FAIL" : exp ? " (no research file for this army: nothing to read, as 0.2)" : " - FAIL: expect.txt has it");
            if (A[a].must || !exp) bad++;
            continue;
        }
        marks_read(t, n, &m);
        printf("  %s (%u bytes):\n", rel, (unsigned)n);
        marks_print(&m);
        expect_line(&m, rel, line, sizeof line);
        int same = expect_has(expect, line);
        printf("    same result as mod\\check_marks.py (expect.txt): %s\n", same ? "yes" : "NO");
        int zero = !m.n && !m.nWarn && !m.dropped && !m.stop && !m.lost && !m.bom;
        printf("    no \";any\" mark, nothing to warn about and read to its end today: %s\n", zero ? "yes" : "NO");
        if (!same || !zero) bad++;
        /* through the hook: with [anyof] names the list is exactly the ini's (= 0.2); with none there is no list and no predicate hook */
        snprintf(name, sizeof name, "set/dynamic_campaign/%s", rel);
        g_on[FE_ANYOF] = g_on[FE_MARKS] = 1; g_aoPage = NULL; E_PREREQS_MET = E_CAN_RESEARCH = NULL; memset(&g_mk, 0, sizeof g_mk);
        g_quiet = 1; g_nAnyLists = 0; anyof_add_line("ig=zz_one,zz_two"); anyof_add_line("tg=zz_three"); anyof_add_line("sm=zz_four"); anyeff_reset(); g_quiet = 0;
        static int research; FakeRd r; rd_make(&r, t, n, name, &research);
        rd_stubCalls = 0; int l0 = g_logLines;
        g_quiet = 1; int calls = rd_load(&r); g_quiet = 0;
        const AnyList *ini = anylist_of(A[a].army), *eff = anyeff_of(A[a].army);
        int asIni = ini && eff && eff->n == ini->n && !memcmp(eff->name, ini->name, sizeof ini->name[0] * (size_t)ini->n);
        int once = calls == m.rows && rd_stubCalls == calls && g_mk.parses == (calls ? 1 : 0) && g_logLines == l0 + (calls ? 1 : 0);
        if (calls) printf("    log: %s\n", g_lastLog);
        g_nAnyLists = 0; anyeff_reset(); memset(&g_mk, 0, sizeof g_mk);
        g_quiet = 1; rd_load(&r); g_quiet = 0;
        int idle = eff_n(A[a].army) == -1 && !g_mk.lazyTried && g_on[FE_ANYOF] && !g_aoPage;
        printf("    through the hook: %d row parser calls passed on, text read %s; any-of list = the ini [anyof] list (as 0.2): %s; empty [anyof]: no list, predicates not hooked: %s\n",
               calls, calls ? "once" : "never (no entry)", asIni && once ? "yes" : "NO", idle ? "yes" : "NO");
        if (!asIni || !once || !idle) bad++;
        free(t);
    }
    /* the marked scratch copy */
    snprintf(path, sizeof path, "%s\\marked\\unit_research_ig.set", dir);
    size_t n; char *t = read_file(path, &n);
    if (!t) { printf("  FAIL: %s not found\n", path); bad++; }
    else {
        marks_read(t, n, &m);
        printf("  marked\\unit_research_ig.set (%u bytes; the ig copy with test marks):\n", (unsigned)n);
        marks_print(&m);
        expect_line(&m, "marked\\unit_research_ig.set", line, sizeof line);
        int same = expect_has(expect, line);
        static const char *const mk8[8] = { "krieg_wave_reinforcements", "griffon_airburst_barrage", "ig_marauder_bomb", "prog_sq_cad_doctrine", "hellhound", "baneblade", "dk_hellhammer", "ely_sentinel_custom" };
        int want = m.rows == 524 && m.n == 8 && m.nearMiss == 1 && m.orphan == 1 && m.after == 2 && !m.single && !m.dropped && !m.stop && m.nWarn == 4 &&
                   m.warn[0].line == 13 && m.warn[0].kind == MK_ORPHAN && m.warn[1].line == 64 && m.warn[1].kind == MK_AFTER && m.warn[2].line == 541 && m.warn[2].kind == MK_AFTER &&
                   !strcmp(m.warn[2].name, "baneblade") && m.warn[3].line == 587 && m.warn[3].kind == MK_NEAR && !strcmp(m.warn[3].name, "dk_taurox_gat");
        for (int i = 0; i < 8 && want; i++) want = !strcmp(m.name[i], mk8[i]);
        printf("    same result as mod\\check_marks.py (expect.txt): %s; the 8 marked entries (8 spellings), the near miss (line 587), the stray mark (line 13), the 2 marks after a total (lines 64, 541): %s\n",
               same ? "yes" : "NO", want ? "yes" : "NO");
        if (!same || !want) bad++;
        g_on[FE_ANYOF] = g_on[FE_MARKS] = 1; g_aoPage = (uint8_t *)16; memset(&g_mk, 0, sizeof g_mk);
        g_quiet = 1; g_nAnyLists = 0; anyof_add_line("ig=zz_one,hellhound"); anyeff_reset(); g_quiet = 0;
        static int research; FakeRd r; rd_make(&r, t, n, "set/dynamic_campaign/unit_research_ig.set", &research);
        printf("    the dll's log lines for this load ([anyof] ig=zz_one,hellhound):\n");
        rd_stubCalls = 0; int calls = rd_load(&r);
        int ok = calls == 524 && rd_stubCalls == 524 && g_mk.parses == 1 && eff_n("ig") == 9 && eff_has("ig", "hellhound") && eff_has("ig", "baneblade") &&
                 eff_has("ig", "dk_hellhammer") && eff_has("ig", "prog_sq_cad_doctrine") && eff_has("ig", "zz_one") && !eff_has("ig", "dk_taurox_gat") &&
                 eff_has("ig", "krieg_wave_reinforcements") && eff_has("ig", "griffon_airburst_barrage") && eff_has("ig", "ig_marauder_bomb") && eff_has("ig", "ely_sentinel_custom");
        printf("    through the hook: 524 row parser calls passed on, text read once, any-of list = 8 marks + zz_one (hellhound once): %s\n", ok ? "yes" : "NO");
        if (!ok) bad++;
        free(t);
    }
    /* the copies the GAME does not read to its end (one change each to hellhound's line 519 of the ig file) */
    static const struct { const char *sub, *what; int kind, rows, line, lost; const char *word; } V[] = {
        { "stop",   "hellhound's mark typed without its \";\"  (}        any ;//14)",       MK_STOP,   371, 519, 153, "any" },
        { "broken", "hellhound's mark typed in front of the closing brace  (86 ;any})",   MK_BROKEN, 371, 519, 153, "hellhound" },
        { "inrow",  "the same without its \";\"  (86 any})",                                 MK_INROW,  371, 519, 153, "hellhound" },
        { "bom",    "the file saved with a UTF-8 BOM",                                    MK_STOP,   0,   1,   524, "???" },
    };
    for (size_t v = 0; v < sizeof V / sizeof V[0]; v++) {
        snprintf(rel, sizeof rel, "%s\\unit_research_ig.set", V[v].sub);
        snprintf(path, sizeof path, "%s\\%s", dir, rel);
        t = read_file(path, &n);
        if (!t) { printf("  FAIL: %s not found\n", path); bad++; continue; }
        marks_read(t, n, &m);
        printf("  %s (%u bytes; %s):\n", rel, (unsigned)n, V[v].what);
        marks_print(&m);
        expect_line(&m, rel, line, sizeof line);
        int same = expect_has(expect, line);
        int want = m.stop == V[v].kind && m.rows == V[v].rows && m.stopLine == V[v].line && m.lost == V[v].lost && !strcmp(m.stopWord, V[v].word) && !m.n && m.rows + m.lost == 524;
        g_on[FE_ANYOF] = g_on[FE_MARKS] = 1; g_aoPage = (uint8_t *)16; memset(&g_mk, 0, sizeof g_mk);
        g_quiet = 1; g_nAnyLists = 0; anyeff_reset(); g_quiet = 0;
        static int research; FakeRd r; rd_make(&r, t, n, "set/dynamic_campaign/unit_research_ig.set", &research);
        if (m.rows) printf("    the dll's log lines for this load (one row parser call per entry the game reads = %d):\n", m.rows);
        rd_stubCalls = 0; int l0 = g_logLines; int calls = rd_load(&r);
        g_quiet = 1; mk_calls_check("the research tree opened"); g_quiet = 0;
        int hook = calls == V[v].rows && rd_stubCalls == calls && g_logLines == l0 + (calls ? 2 + m.nWarn : 0) && !g_mk.nMismatch;
        printf("    same result as mod\\check_marks.py (expect.txt): %s; stops at line %d with %d of 524 entries read: %s; the dll's log names the line (no row parser call = no log line at all): %s\n",
               same ? "yes" : "NO", V[v].line, V[v].rows, want ? "yes" : "NO", hook ? "yes" : "NO");
        if (!same || !want || !hook) bad++;
        free(t);
    }
    g_on[FE_ANYOF] = g_on[FE_MARKS] = 0; g_aoPage = NULL; g_nAnyLists = 0; anyeff_reset(); memset(&g_mk, 0, sizeof g_mk);
    printf(bad ? "FAIL: %d problem(s)\n" : "OK: every research file reads as today (no marks = 0.2's result); the marked copy gives its marks; the four copies the game would not read\n"
                                           "    to the end are reported with the line, the reason and the number of entries lost\n", bad);
    return bad != 0;
}

/* ==================================================================================== */
/* 0.3: section bands, section labels, active tab mark                                  */
/* ==================================================================================== */
static int s_vis, s_pos, s_size, s_text, s_btnText, s_draws, s_pref;
static void sf_vis(void *d) { (void)d; s_vis++; }
static void sf_pos(void *d) { (void)d; s_pos++; }
static void sf_setsize(void *d, unsigned long long v) { PT(d, F_SIZE) = (Pt){ (int32_t)(uint32_t)v, (int32_t)(v >> 32) }; s_size++; }
static void sf_settext(void *d, const MsString *s) { snprintf((char *)d + F_TEXT, 0x80, "%.*s", (int)s->size, ms_data(s)); s_text++; }
static Pt *sf_getpref(void *d, Pt *o) { o->x = 10 * (int)strlen((const char *)d + F_TEXT); o->y = 30; s_pref++; return o; }   /* "the text's measure" */
static void sf_btntext(void *d, const MsString *s) { snprintf((char *)d + F_TEXT, 0x80, "%.*s", (int)s->size, ms_data(s)); s_btnText++; }
static void *sf_draw(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; s_draws++; return (void *)0x33; }
static const char *lab_txt(const uint8_t *l) { return (const char *)l + F_TEXT; }

enum { F_HIT = 0x4C, F_PLAYOUT = 0x110 };
static const char *const s_picId[8] = { "rt_sec_1", "rt_sec_2", "rt_sec_3", "rt_sec_4", "rt_sec_5", "rt_sec_6", "rt_sec_7", "rt_sec_8" };
static const char *const s_labId[8] = { "rt_sec_label_1", "rt_sec_label_2", "rt_sec_label_3", "rt_sec_label_4", "rt_sec_label_5", "rt_sec_label_6", "rt_sec_label_7", "rt_sec_label_8" };
static const char *const s_bgId[8] = { "rt_secbg_1", "rt_secbg_2", "rt_secbg_3", "rt_secbg_4", "rt_secbg_5", "rt_secbg_6", "rt_secbg_7", "rt_secbg_8" };
static const char *const s_tabId[8] = { "rt_tab_1", "rt_tab_2", "rt_tab_3", "rt_tab_4", "rt_tab_5", "rt_tab_6", "rt_tab_7", "rt_tab_8" };
/* the research tree as the staged layout builds it: content {rt_sec_canvas, linesContainer, unitsContainer}, the canvas
   holding 8 hidden pictures + 8 hidden labels, 8 hidden backdrop pictures, the tab buttons; two icons 116 x 140 */
static struct {
    uint8_t *tree, *view, *units, *lines, *content, *pane, *holder, *research, *bar;
    uint8_t *pic[8], *lab[8], *bg[8], *tab[8], *ik[2], *kids[3];
} W;
static void sw_new(void)
{
    static FakeIcon fi[2]; const char *none[] = { 0 };
    memset(&W, 0, sizeof W); u_nKids = 0;
    W.tree = calloc(1, 0x400); W.view = calloc(1, 0x400); W.units = calloc(1, 0x400); W.lines = calloc(1, 0x400); W.content = calloc(1, 0x400);
    W.pane = calloc(1, 0x400); W.holder = calloc(1, 0x400); W.research = calloc(1, 0x40); W.bar = calloc(1, 0x400);
    VT(W.tree) = fake_vt_tree; VT(W.view) = fake_vt_view; VT(W.units) = fake_vt_other; VT(W.lines) = fake_vt_other; VT(W.content) = fake_vt_other;
    VT(W.pane) = fake_vt_pane; VT(W.holder) = fake_vt_panel; VT(W.bar) = fake_vt_other;
    PTR(W.tree, F_OWNER) = W.view; PTR(W.tree, F_UNITS) = W.units; PTR(W.tree, F_LINES) = W.lines; PTR(W.tree, F_PANE) = W.pane;
    W.kids[0] = W.holder; W.kids[1] = W.lines; W.kids[2] = W.units;
    PTR(W.content, F_CHILD) = (uint8_t *)W.kids; PTR(W.content, F_CHILD + 8) = (uint8_t *)(W.kids + 3);
    PTR(W.holder, F_PARENT) = W.content; PTR(W.lines, F_PARENT) = W.content; PTR(W.units, F_PARENT) = W.content;
    PT(W.holder, F_SIZE) = (Pt){ 2000, 20300 }; PT(W.units, F_SIZE) = (Pt){ 2000, 20300 }; PT(W.pane, F_SIZE) = (Pt){ 1000, 800 };
    U32(W.holder, F_FLAGS) = 2; U8(W.holder, F_HIT) = 0x40;
    W.ik[0] = mk_icon(&fi[0], W.units, "u_one", ST_RESEARCHABLE, 1, none, 0); W.ik[1] = mk_icon(&fi[1], W.units, "u_two", ST_LOCKED, 1, none, 0);
    PT(W.ik[0], F_SIZE) = (Pt){ 116, 140 }; PT(W.ik[1], F_SIZE) = (Pt){ 116, 140 }; PT(W.ik[1], F_POS) = (Pt){ 1700, 20160 };
    PT(W.ik[0], F_POS) = (Pt){ 490, 0 };                              /* column 3.5: where the live ig file has its first entry */
    PTR(W.units, F_CHILD) = (uint8_t *)W.ik; PTR(W.units, F_CHILD + 8) = (uint8_t *)(W.ik + 2);
    for (int i = 0; i < 8; i++) {
        W.pic[i] = calloc(1, 0x400); VT(W.pic[i]) = fake_vt_pic; PTR(W.pic[i], F_PARENT) = W.holder; U8(W.pic[i], F_HIT) = 0x44; u_add(s_picId[i], W.pic[i]);
        W.lab[i] = calloc(1, 0x400); VT(W.lab[i]) = fake_vt_stext; PTR(W.lab[i], F_PARENT) = W.holder; U8(W.lab[i], F_HIT) = 0x40; u_add(s_labId[i], W.lab[i]);
        W.bg[i] = calloc(1, 0x400); VT(W.bg[i]) = fake_vt_pic; U8(W.bg[i], F_HIT) = 0x44; u_add(s_bgId[i], W.bg[i]);
        W.tab[i] = mk_btn(); U32(W.tab[i], F_FLAGS) = 2; u_add(s_tabId[i], W.tab[i]);
    }
    u_add("rt_sec_canvas", W.holder); u_add("rt_bar", W.bar);
    U32(W.research, 8) = 28; g_research = W.research;
    set_army(W.view, "ig");
    z_scroll = (Pt){ 0, 0 }; z_range = (Pt){ 100000, 100000 };
}
static void sw_draw(void) { hk_tree_draw(W.tree, 0, 0, 0); }
static void sw_open(void)
{
    s_vis = s_pos = s_size = s_text = 0;
    hk_tree_bind(W.tree, 0, 0, 0); hk_tree_layoutinit(W.tree, 0, 0, 0); sw_draw();
}
static void sw_close(void) { hk_tree_close(W.tree, 0, 0, 0); }
static int sw_bands(void) { int c = 0; for (int i = 0; i < 8; i++) c += dlg_visible(W.pic[i]); return c; }
static int sw_labels(void) { int c = 0; for (int i = 0; i < 8; i++) c += dlg_visible(W.lab[i]); return c; }
/* no band widget was touched: hidden, mouse-target bit as the engine made it, no text, no engine call */
static int sw_untouched(void)
{
    for (int i = 0; i < 8; i++) if (dlg_visible(W.pic[i]) || U8(W.pic[i], F_HIT) != 0x44 || dlg_visible(W.lab[i]) || lab_txt(W.lab[i])[0]) return 0;
    return !s_vis && !s_pos && !s_size && !s_text && !PT(W.holder, F_PREF).x;
}
static int all_dd(const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) if (p[i] != 0xDD) return 0; return 1; }
static const TabList *tl_of(const char *line)                     /* one [tabs] line, alone */
{
    g_quiet = 1; g_nTabLists = 0; tabs_add_line(line); g_quiet = 0;
    return &g_tabLists[0];
}

static void sec_test(void)
{
    printf("== 0.3: section bands / labels / active tab ==\n");
    set_fake_layout(); g_verbose = 0;
    fake_vt_pic[SL_VISCHANGED] = (void *)sf_vis; fake_vt_stext[SL_VISCHANGED] = (void *)sf_vis; fake_vt_panel[SL_VISCHANGED] = (void *)sf_vis;
    fake_vt_pic[SL_POSCHANGED] = (void *)sf_pos; fake_vt_stext[SL_POSCHANGED] = (void *)sf_pos;
    fake_vt_pic[SL_SETSIZE] = (void *)sf_setsize; fake_vt_stext[SL_SETSIZE] = (void *)sf_setsize;
    fake_vt_other[SL_VISCHANGED] = (void *)uf_vis; fake_vt_fbtn[SL_VISCHANGED] = (void *)uf_vis; fake_vt_fbtn[SL_BTN_SETTEXT] = (void *)sf_btntext;
    g_stSetText = sf_settext; g_getPref = sf_getpref;
    g_findChild = uf_find_child; g_notifyMap = uf_notify_map; g_locEntry = uf_loc_entry; g_locEntryText = fk_loctext;
    g_getScroll = zf_getscroll; g_setScroll = zf_setscroll;
    o_treeBind = fk_any; o_treeNotify = uf_notify; o_treeLayoutInit = fk_any; o_treeClose = fk_any; o_treeDtor = fk_any; o_treeDraw = sf_draw;
    g_zoom = 1.0; g_tabPitchIni = 0; g_secMode = 1; g_secMargin = -1; g_secLabX = 12; g_secLabY = 4; g_tabLine = 25;
    strcpy(g_secCanvas, "rt_sec_canvas"); strcpy(g_secPrefix, "rt_sec_"); strcpy(g_secBgPrefix, "rt_secbg_"); strcpy(g_secLabPrefix, "rt_sec_label_");
    strcpy(g_tabFmt, "<c(ffd24a)>%s");

    /* ---- 1 / 2: the geometry alone ---- */
    static const int igTop[6] = { 0, 1834, 2506, 6202, 10066, 14434 };
    static const double igRow[6] = { 0, 11, 15, 37, 60, 86 };
    static const char *const igName[6] = { "Command", "Support", "Specialists", "Squads", "Emplacements", "Vehicles" };
    int order[8], top[8], bot[8];
    const TabList *tl = tl_of("ig=Command:0,Support:11,Specialists:15,Squads:37,Emplacements:60,Vehicles:86");
    sec_sort(tl, order); sec_layout(tl, order, 6, 168, 14, 1.0, 0, 20300, top, bot);
    for (int i = 0; i < 6; i++) CHECK(order[i] == i && top[i] == igTop[i] && bot[i] == (i < 5 ? igTop[i + 1] : 20300));
    printf("  ig at 100%% (pitch 168 = icon 140 + IconGap 28, margin 14): band tops %d, %d, %d, %d, %d, %d; each ends where the next starts, the last at the sheet's bottom\n",
           top[0], top[1], top[2], top[3], top[4], top[5]);
    static const double ladder[] = { 0.4, 0.48, 0.576, 0.6912, 0.82944, 1.0, 1.2, 1.44, 1.5 };
    for (size_t zi = 0; zi < sizeof ladder / sizeof ladder[0]; zi++) {
        double z = ladder[zi]; int H = zscale(20300, z);
        sec_layout(tl, order, 6, 168, 14, z, 0, H, top, bot);
        for (int i = 0; i < 6; i++) {
            int y = tab_scroll_y(igRow[i], 168, z);
            CHECK(top[i] < bot[i] && bot[i] == (i < 5 ? top[i + 1] : H) && top[i] <= y && y < bot[i] && y - top[i] <= zscale(14, z));
        }
    }
    printf("  ok: every zoom step 40%% .. 150%%: no gap, no overlap, a tab click (row x pitch x zoom) lands inside its own band, at most the margin below its top\n");
    tl = tl_of("tg=Command:0,Support:7,Specialists:11,Squads:24,Emplacements:33.5,Vehicles:47");
    sec_sort(tl, order); sec_layout(tl, order, 6, 168, 14, 1.0, 0, 11000, top, bot);
    CHECK(top[1] == 1162 && top[2] == 1834 && top[3] == 4018 && top[4] == 5614 && top[5] == 7882 && bot[5] == 11000);   /* row 33.5 -> trunc(5628) - 14 */
    tl = tl_of("x=B:20,A:0,C:10"); sec_sort(tl, order); sec_layout(tl, order, 3, 168, 14, 1.0, 0, 9000, top, bot);
    CHECK(order[0] == 1 && order[1] == 2 && order[2] == 0 && top[0] == 0 && bot[0] == 1666 && top[1] == 1666 && bot[1] == 3346 && top[2] == 3346 && bot[2] == 9000);
    tl = tl_of("x=A:0,B:5,C:5,D:9"); sec_sort(tl, order); sec_layout(tl, order, 4, 168, 14, 1.0, 0, 9000, top, bot);
    CHECK(order[1] == 1 && order[2] == 2 && top[1] == top[2] && bot[1] == top[1] && bot[2] == top[3]);                    /* B has no height: no band; C has the rows */
    tl = tl_of("x=A:3"); sec_sort(tl, order); sec_layout(tl, order, 1, 168, 14, 1.0, 0, 9000, top, bot);
    CHECK(top[0] == 490 && bot[0] == 9000);                                                                               /* the rows above the first section get no band */
    tl = tl_of("x=A:0"); sec_layout(tl, order, 1, 168, 14, 1.0, 0, 9000, top, bot); CHECK(top[0] == 0 && bot[0] == 9000);
    tl = tl_of("x=A:0,B:1,C:2,D:3,E:4,F:5,G:6,H:7"); sec_sort(tl, order); sec_layout(tl, order, 8, 168, 14, 1.0, 0, 9000, top, bot);
    for (int i = 0; i < 8; i++) CHECK(top[i] == (i ? 168 * i - 14 : 0) && bot[i] == (i < 7 ? 168 * (i + 1) - 14 : 9000));
    tl = tl_of("x=A:0,B:500"); sec_sort(tl, order); sec_layout(tl, order, 2, 168, 14, 1.0, 0, 9000, top, bot);
    CHECK(top[0] == 0 && bot[0] == 9000 && bot[1] <= top[1]);                                                             /* a row past the sheet: no band, the one before runs to the bottom */
    tl = tl_of("x=A:0,B:11"); sec_sort(tl, order);
    sec_layout(tl, order, 2, 168, 0, 1.0, 0, 9000, top, bot); CHECK(top[1] == 1848);
    sec_layout(tl, order, 2, 168, 40, 1.0, 0, 9000, top, bot); CHECK(top[1] == 1808);
    sec_layout(tl, order, 2, 168, 14, 1.0, 50, 9050, top, bot); CHECK(top[0] == 50 && top[1] == 1884 && bot[1] == 9050);  /* the icons' container offset */
    printf("  ok: tg (row 33.5), unsorted rows, two sections on one row, first row > 0, 1 and 8 sections, a row past the sheet, margin 0 / 40, a container offset\n");

    /* ---- 3: bind + first fit on the fake tree ---- */
    g_on[FE_SECTIONS] = g_on[FE_SECLABELS] = g_on[FE_TABMARK] = g_on[FE_TABS] = 1;
    g_quiet = 1; g_nTabLists = 0;
    tabs_add_line("ig=Command:0,Support:11,Specialists:15,Squads:37,Emplacements:60,Vehicles:86");
    tabs_add_line("tg=A:0,B:5,C:5,D:9");
    sw_new(); s_vis = s_pos = s_size = s_text = s_btnText = s_draws = 0;
    hk_tree_bind(W.tree, 0, 0, 0);
    CHECK(g_sec.holder == W.holder && g_sec.nPic == 8 && g_sec.nLab == 8 && g_sec.nBg == 0 && g_sec.n == 6);
    CHECK(PT(W.holder, F_PREF).x == 1 && PT(W.holder, F_PREF).y == 1);
    for (int i = 0; i < 8; i++)
        CHECK(!dlg_visible(W.pic[i]) && U8(W.pic[i], F_HIT) == 0x40 && !dlg_visible(W.lab[i]) && U8(W.lab[i], F_HIT) == 0x40 && !dlg_visible(W.bg[i]) && U8(W.bg[i], F_HIT) == 0x44);
    CHECK(!strcmp(lab_txt(W.lab[0]), "Command") && !strcmp(lab_txt(W.lab[5]), "Vehicles") && !lab_txt(W.lab[6])[0] && s_text == 6);
    CHECK(!s_vis && !s_pos && !s_size && s_btnText == 6);             /* nothing is placed before the icons exist */
    hk_tree_layoutinit(W.tree, 0, 0, 0);
    CHECK(g_ui.pitch == 168 && g_ui.iconH == 140 && g_sec.fitted);
    for (int i = 0; i < 6; i++) {
        Pt p = PT(W.pic[i], F_POS), s = PT(W.pic[i], F_SIZE), lp = PT(W.lab[i], F_POS), ls = PT(W.lab[i], F_SIZE);
        CHECK(dlg_visible(W.pic[i]) && p.x == 0 && p.y == igTop[i] && s.x == 2000 && s.y == (i < 5 ? igTop[i + 1] : 20300) - igTop[i]);
        CHECK(dlg_visible(W.lab[i]) && lp.x == 12 && lp.y == (int)(168 * igRow[i]) + 4 && ls.x == 10 * (int)strlen(igName[i]) && ls.y == 30);
    }
    CHECK(sw_bands() == 6 && sw_labels() == 6 && s_size == 12 && s_pos == 11 && s_vis == 12 && s_text == 6);
    printf("  ok: Bind: canvas preferred size pinned 1 x 1, 8 pictures / 8 labels kept hidden with the mouse-target bit cleared (the mode-2 backdrops untouched), label texts set;\n"
           "      LayoutInit: 6 bands + 6 labels placed and shown with 12 SetSize, 11 position and 12 visibility calls (band 1 is already at 0,0)\n");
    int v0 = s_vis, p0 = s_pos, z0 = s_size, t0 = s_text;
    void *dr = hk_tree_draw(W.tree, 0, 0, 0); sw_draw(); sw_draw();
    CHECK(dr == (void *)0x33 && s_draws == 3 && s_vis == v0 && s_pos == p0 && s_size == z0 && s_text == t0);
    printf("  ok: frames with nothing changed: no engine call at all, the engine's Draw runs each time\n");

    /* ---- 5: what makes a refit ---- */
    g_on[FE_ZOOM] = 1; g_zoom = 1.2; PT(W.holder, F_SIZE) = (Pt){ 2400, 24360 }; PT(W.units, F_SIZE) = (Pt){ 2400, 24360 };
    sw_draw();
    for (int i = 0; i < 6; i++) {
        int t = tab_scroll_y(igRow[i], 168, 1.2) - zscale(14, 1.2); if (t < 0) t = 0;
        int nx = i < 5 ? tab_scroll_y(igRow[i + 1], 168, 1.2) - zscale(14, 1.2) : 24360;
        CHECK(PT(W.pic[i], F_POS).y == t && PT(W.pic[i], F_SIZE).y == nx - t && PT(W.pic[i], F_SIZE).x == 2400 && PT(W.lab[i], F_POS).y == tab_scroll_y(igRow[i], 168, 1.2) + 4);
    }
    CHECK(PT(W.pic[1], F_POS).y == 2201);                              /* round(1848 * 1.2) - round(14 * 1.2) */
    v0 = s_vis; p0 = s_pos; z0 = s_size; sw_draw(); CHECK(s_vis == v0 && s_pos == p0 && s_size == z0);
    g_on[FE_ZOOM] = 0; g_zoom = 1.0; PT(W.holder, F_SIZE) = (Pt){ 2000, 20300 }; PT(W.units, F_SIZE) = (Pt){ 2000, 20300 };
    sw_draw(); for (int i = 0; i < 6; i++) CHECK(PT(W.pic[i], F_POS).y == igTop[i] && PT(W.pic[i], F_SIZE).x == 2000);
    PT(W.ik[0], F_SIZE) = (Pt){ 58, 70 };                              /* another dll zoomed the icons to 50% */
    sw_draw(); CHECK(PT(W.pic[1], F_POS).y == 924 - 7 && PT(W.pic[5], F_POS).y == tab_scroll_y(86, 168, 0.5) - 7);
    PT(W.ik[0], F_SIZE) = (Pt){ 116, 140 };
    PT(W.holder, F_SIZE) = (Pt){ 3000, 21000 };                        /* the sheet grew (pane arranged again / the preview hidden) */
    sw_draw(); CHECK(PT(W.pic[0], F_SIZE).x == 3000 && PT(W.pic[5], F_SIZE).x == 3000 && PT(W.pic[5], F_SIZE).y == 21000 - igTop[5] && PT(W.pic[1], F_POS).y == igTop[1]);
    PT(W.holder, F_SIZE) = (Pt){ 2000, 20300 };
    PT(W.holder, F_POS) = (Pt){ 10, 20 }; PT(W.units, F_POS) = (Pt){ 30, 50 };   /* the icons' container is not where the canvas is */
    sw_draw();
    CHECK(PT(W.pic[0], F_POS).y == 30 && PT(W.pic[1], F_POS).y == igTop[1] + 30 && PT(W.pic[0], F_SIZE).x == 2020 && PT(W.pic[5], F_SIZE).y == 20330 - (igTop[5] + 30) &&
          PT(W.lab[1], F_POS).y == 1848 + 30 + 4 && PT(W.pic[1], F_POS).x == 0);
    PT(W.holder, F_POS) = (Pt){ 0, 0 }; PT(W.units, F_POS) = (Pt){ 0, 0 };
    sw_draw(); v0 = s_vis; p0 = s_pos; z0 = s_size; sw_draw();
    CHECK(PT(W.pic[1], F_POS).y == igTop[1] && s_vis == v0 && s_pos == p0 && s_size == z0);
    printf("  ok: refit on a zoom step (band 2 top 1834 -> 2201 at 120%%), another dll's zoom, a sheet that grew, a container offset; then quiet again\n");

    /* ---- 7: the active section ---- */
    CHECK(g_sec.active == 0 && !strcmp(btn_txt(W.tab[0]), "<c(ffd24a)>Command") && !strcmp(btn_txt(W.tab[1]), "Support"));
    int bt = s_btnText;
    z_scroll.y = 1647; sw_draw(); CHECK(g_sec.active == 0 && s_btnText == bt);          /* line at 25% of 800 = +200: 1847 */
    z_scroll.y = 1648; sw_draw();
    CHECK(g_sec.active == 1 && s_btnText == bt + 2 && !strcmp(btn_txt(W.tab[0]), "Command") && !strcmp(btn_txt(W.tab[1]), "<c(ffd24a)>Support"));
    z_scroll.y = 14248; sw_draw(); CHECK(g_sec.active == 5 && !strcmp(btn_txt(W.tab[5]), "<c(ffd24a)>Vehicles") && !strcmp(btn_txt(W.tab[1]), "Support"));
    z_scroll.y = 14247; sw_draw(); CHECK(g_sec.active == 4 && s_btnText == bt + 6);
    uint8_t ev[0x40]; memset(ev, 0, sizeof ev);
    z_range.y = 13000;                                                  /* the sheet's bottom: the pane can not scroll the last section to the top */
    U32(ev, EV_ID) = RT_CODE_TAB + 5; PTR(ev, EV_SENDER) = W.tab[5]; hk_tree_notify(W.tree, ev, 0, 0);
    CHECK(z_scroll.y == 13000);
    sw_draw(); sw_draw(); CHECK(g_sec.active == 5 && !strcmp(btn_txt(W.tab[5]), "<c(ffd24a)>Vehicles"));   /* the tab clicked, though the line is in Emplacements */
    z_scroll.y = 12999; sw_draw(); CHECK(g_sec.active == 4 && g_sec.forced == -1);
    z_scroll.y = 13000; sw_draw(); CHECK(g_sec.active == 4);
    z_range.y = 100000;
    U32(ev, EV_ID) = RT_CODE_TAB + 2; PTR(ev, EV_SENDER) = W.tab[2]; hk_tree_notify(W.tree, ev, 0, 0); sw_draw();
    CHECK(z_scroll.y == 2520 && g_sec.active == 2 && !strcmp(btn_txt(W.tab[2]), "<c(ffd24a)>Specialists") && !strcmp(btn_txt(W.tab[4]), "Emplacements"));
    CHECK(fmt_one_s("<c(ffd24a)>%s") && fmt_one_s("[ %s ]") && !fmt_one_s("%s%s") && !fmt_one_s("abc") && !fmt_one_s("%d %s") && !fmt_one_s("100%% %s") && !fmt_one_s("%"));
    printf("  ok: active section = the one at the line 25%% down the view; its tab shows \"<c(ffd24a)>Name\", the one before its plain text (2 SetText per change);\n"
           "      a clicked tab stays active while the clamped scroll does not move\n");
    sw_close(); CHECK(!g_sec.holder && !g_ui.tree && g_sec.active == -1);
    v0 = s_vis; p0 = s_pos; z0 = s_size; bt = s_btnText; sw_draw(); CHECK(s_vis == v0 && s_pos == p0 && s_size == z0 && s_btnText == bt);   /* closed: nothing */
    g_on[FE_TABMARK] = 0; sw_new(); sw_open(); bt = s_btnText;
    z_scroll.y = 5000; sw_draw(); z_scroll.y = 9000; sw_draw();
    CHECK(s_btnText == bt && !strcmp(btn_txt(W.tab[0]), "Command") && sw_bands() == 6);
    sw_close(); g_on[FE_TABMARK] = 1;
    printf("  ok: tab_active=0 leaves the tab texts alone (bands still on); a closed tree is not touched\n");

    /* ---- 4: refusals: the tree is then exactly 0.2's ---- */
    sw_new(); u_del("rt_sec_canvas"); sw_open(); CHECK(sw_untouched() && !g_sec.holder); sw_close();
    sw_new(); VT(W.holder) = fake_vt_other; sw_open(); CHECK(sw_untouched() && !g_sec.holder); sw_close();              /* a StackPanel, not a plain Panel */
    sw_new(); W.kids[0] = W.lines; W.kids[1] = W.holder; sw_open(); CHECK(sw_untouched() && !g_sec.holder); sw_close();  /* after linesContainer */
    sw_new(); W.kids[0] = W.lines; W.kids[1] = W.units; W.kids[2] = W.holder; sw_open(); CHECK(sw_untouched()); sw_close();
    sw_new(); PTR(W.holder, F_PARENT) = W.bar; sw_open(); CHECK(sw_untouched()); sw_close();                             /* not inside the scroll content */
    sw_new(); PTR(W.holder, F_PLAYOUT) = W.bar; sw_open();                                                               /* a canvas with a layout manager */
    CHECK(g_sec.holder == W.holder && !sw_bands() && !sw_labels() && !s_pos && !s_size); sw_close();
    sw_new(); VT(W.pic[2]) = fake_vt_other; sw_open();                                                                   /* the third picture is something else */
    CHECK(g_sec.nPic == 2 && sw_bands() == 2 && sw_labels() == 2 && U8(W.pic[3], F_HIT) == 0x44 && dlg_visible(W.pic[1])); sw_close();
    sw_new(); u_del("rt_sec_5"); sw_open(); CHECK(g_sec.nPic == 4 && sw_bands() == 4 && dlg_visible(W.pic[3]) && !dlg_visible(W.pic[5])); sw_close();
    sw_new(); set_army(W.view, "sm"); sw_open(); CHECK(g_sec.holder == W.holder && !g_sec.n && !sw_bands() && !sw_labels() && !s_size); sw_close();   /* no [tabs] line */
    sw_new(); ((MsString *)(W.view + F_ARMY))->cap = 31; sw_open(); CHECK(!g_sec.n && !sw_bands()); sw_close();           /* army unknown */
    sw_new(); U32(W.research, 8) = 5000; sw_open(); CHECK(!g_ui.pitch && !sw_bands() && !sw_labels() && !s_size);        /* row pitch unknown */
    sw_close(); g_tabPitchIni = 168; sw_open(); CHECK(sw_bands() == 6 && PT(W.pic[1], F_POS).y == 1834);                /* tab_row_pitch from the ini (margin = (168 - icon 140) / 2) */
    sw_close(); g_tabPitchIni = 0;
    g_on[FE_SECTIONS] = g_on[FE_SECLABELS] = 0; sw_new(); sw_open(); CHECK(sw_untouched() && !g_sec.holder && !g_sec.nBg);
    for (int i = 0; i < 8; i++) CHECK(U8(W.bg[i], F_HIT) == 0x44);
    sw_close(); g_on[FE_SECTIONS] = g_on[FE_SECLABELS] = 1;
    {
        uint8_t *alt = calloc(1, 0x400); VT(alt) = fake_vt_pic; U8(alt, F_HIT) = 0x44;
        sw_new(); PTR(alt, F_PARENT) = W.holder; u_add("rt_sec_ig_1", alt); sw_open();
        CHECK(g_sec.pic[0] == alt && dlg_visible(alt) && !dlg_visible(W.pic[0]) && U8(W.pic[0], F_HIT) == 0x44 && sw_bands() == 5); sw_close();   /* per-army art first */
    }
    printf("  ok: no canvas / not a plain Panel / after linesContainer / outside the content / with a layout manager / a wrong picture / army without [tabs] /\n"
           "      unknown army / unknown row pitch / feature off: no band shown, and a refused canvas leaves every widget untouched; rt_sec_<army>_N is taken first\n");

    /* ---- 9: labels ---- */
    g_on[FE_SECLABELS] = 0; sw_new(); sw_open();
    CHECK(sw_bands() == 6 && !sw_labels() && !s_text && !lab_txt(W.lab[0])[0] && U8(W.lab[0], F_HIT) == 0x40 && s_size == 6); sw_close();
    g_on[FE_SECLABELS] = 1;
    sw_new(); set_army(W.view, "tg"); sw_open();                       /* tg=A:0,B:5,C:5,D:9: B has no rows */
    CHECK(g_sec.n == 4 && dlg_visible(W.pic[0]) && !dlg_visible(W.pic[1]) && dlg_visible(W.pic[2]) && dlg_visible(W.pic[3]) && !dlg_visible(W.lab[1]) && dlg_visible(W.lab[2]) &&
          PT(W.pic[2], F_POS).y == 826 && PT(W.pic[2], F_SIZE).y == 1498 - 826);
    sw_close();
    printf("  ok: section_labels=0: bands without labels; a section with no rows of its own has neither band nor label\n");

    /* a label is drawn BEHIND the icons: one that stands on the label's place pushes the label to its right */
    sw_new(); PT(W.ik[0], F_POS) = (Pt){ 40, 0 }; sw_open();           /* "Command" (70 x 30 at 12,4) under an icon at x 40..156 */
    CHECK(PT(W.lab[0], F_POS).x == 156 + 12 && PT(W.lab[0], F_POS).y == 4 && dlg_visible(W.lab[0]));
    for (int i = 1; i < 6; i++) CHECK(PT(W.lab[i], F_POS).x == 12);
    sw_close();
    sw_new(); PT(W.ik[0], F_POS) = (Pt){ 90, 0 }; sw_open(); CHECK(PT(W.lab[0], F_POS).x == 12); sw_close();                 /* 8 px clear of the text: stays */
    sw_new(); PT(W.ik[0], F_POS) = (Pt){ 89, 0 }; sw_open(); CHECK(PT(W.lab[0], F_POS).x == 89 + 116 + 12); sw_close();
    sw_new(); PT(W.ik[0], F_POS) = (Pt){ 0, 40 }; sw_open(); CHECK(PT(W.lab[0], F_POS).x == 12); sw_close();                 /* an icon below the label's rows: stays */
    sw_new(); PT(W.ik[0], F_POS) = (Pt){ 0, 0 }; PT(W.ik[1], F_POS) = (Pt){ 130, 20 }; sw_open();                            /* two in a row: right of the second */
    CHECK(PT(W.lab[0], F_POS).x == 130 + 116 + 12); sw_close();
    sw_new(); PT(W.ik[0], F_POS) = (Pt){ 0, 1848 }; PT(W.ik[1], F_POS) = (Pt){ 0, 0 }; PT(W.ik[1], F_SIZE) = (Pt){ 1990, 140 }; sw_open();   /* no free place on the sheet: the default */
    CHECK(PT(W.lab[0], F_POS).x == 12 && PT(W.lab[1], F_POS).x == 128 && PT(W.lab[1], F_POS).y == 1852); sw_close();
    printf("  ok: a label whose place is under an icon (tg \"Squads\": an entry in column 1) moves right of it (+12 px); 8 px clear, another row, or no room = the ini position\n");

    /* a sheet narrower than the view (the lower zoom steps): the bands cover the view's width too */
    sw_new(); PTR(W.content, F_PARENT) = W.pane; PT(W.ik[1], F_POS) = (Pt){ 400, 20160 };
    PT(W.holder, F_SIZE) = (Pt){ 600, 20300 }; PT(W.units, F_SIZE) = (Pt){ 600, 20300 }; PT(W.pane, F_SIZE) = (Pt){ 1000, 800 };
    sw_open();
    for (int i = 0; i < 6; i++) CHECK(PT(W.pic[i], F_POS).x == 0 && PT(W.pic[i], F_SIZE).x == 1000 && PT(W.pic[i], F_POS).y == igTop[i]);
    PT(W.content, F_POS) = (Pt){ 200, 0 }; sw_draw();                  /* the engine centres the narrow sheet: the view starts 200 px left of it */
    for (int i = 0; i < 6; i++) CHECK(PT(W.pic[i], F_POS).x == -200 && PT(W.pic[i], F_SIZE).x == 1000);
    CHECK(PT(W.lab[0], F_POS).x == 12);
    PT(W.pane, F_SIZE) = (Pt){ 1400, 800 }; sw_draw(); CHECK(PT(W.pic[0], F_POS).x == -200 && PT(W.pic[0], F_SIZE).x == 1400);   /* the window got wider */
    PT(W.content, F_POS) = (Pt){ 0, 0 }; PT(W.pane, F_SIZE) = (Pt){ 1000, 800 };
    PT(W.holder, F_SIZE) = (Pt){ 2000, 20300 }; PT(W.units, F_SIZE) = (Pt){ 2000, 20300 }; sw_draw();
    CHECK(PT(W.pic[0], F_POS).x == 0 && PT(W.pic[0], F_SIZE).x == 2000);                                                      /* a sheet wider than the view: the sheet */
    v0 = s_vis; p0 = s_pos; z0 = s_size;
    PT(W.content, F_POS) = (Pt){ -500, -3000 }; sw_draw(); PT(W.content, F_POS) = (Pt){ -1000, -9000 }; sw_draw();            /* scrolling it (if the engine scrolls by position) */
    CHECK(s_vis == v0 && s_pos == p0 && s_size == z0 && PT(W.pic[0], F_POS).x == 0 && PT(W.pic[0], F_SIZE).x == 2000);
    PT(W.content, F_POS) = (Pt){ 0, 0 }; PT(W.pane, F_SIZE) = (Pt){ 40000, 800 }; sw_draw(); CHECK(PT(W.pic[0], F_SIZE).x == 2000);   /* a pane width that is not sane: the sheet alone */
    sw_close();
    printf("  ok: sheet 600 px in a 1000 px view: bands 1000 px wide; a centred sheet: bands start left of it and still span the view; a wider window refits;\n"
           "      a sheet wider than the view keeps the sheet's width and scrolling it refits nothing\n");

    /* a label whose own LayoutInit has not run (no text style object): not measured, not shown, until it has one */
    O_DLG_STYLE = F_STYLE;
    sw_new(); for (int i = 0; i < 8; i++) PTR(W.tab[i], F_STYLE) = W.tab[i];
    for (int i = 0; i < 8; i++) if (i != 1) PTR(W.lab[i], F_STYLE) = W.lab[i];
    s_pref = 0; sw_open();
    CHECK(sw_bands() == 6 && sw_labels() == 5 && !dlg_visible(W.lab[1]) && s_pref == 5 && dlg_visible(W.lab[0]) && !PT(W.lab[1], F_SIZE).x);
    v0 = s_vis; p0 = s_pos; z0 = s_size;
    sw_draw(); sw_draw(); CHECK(s_vis == v0 && s_pos == p0 && s_size == z0 && s_pref == 5 && g_sec.waitLab == 2u);            /* still none: frames cost nothing */
    PTR(W.lab[1], F_STYLE) = W.lab[1]; sw_draw();                                                                             /* it has one now: fitted again at the next frame */
    CHECK(sw_labels() == 6 && s_pref == 6 && PT(W.lab[1], F_SIZE).x == 70 && PT(W.lab[1], F_POS).y == 1852 && !g_sec.waitLab);
    v0 = s_vis; p0 = s_pos; z0 = s_size; sw_draw(); CHECK(s_vis == v0 && s_pos == p0 && s_size == z0 && s_pref == 6);
    sw_close(); O_DLG_STYLE = 0;
    printf("  ok: a label with no text style object is not measured (the engine's measure would read a null pointer) and stays hidden; measured and shown at the first frame after it has one\n");

    /* ---- 8: mode 2, the fixed backdrop ---- */
    g_secMode = 2; g_on[FE_SECLABELS] = 0; sw_new(); sw_open();
    int shown = 0; for (int i = 0; i < 8; i++) shown += dlg_visible(W.bg[i]);
    CHECK(!g_sec.holder && g_sec.nBg == 8 && !sw_bands() && U8(W.pic[0], F_HIT) == 0x44 && !PT(W.holder, F_PREF).x && shown == 1 && dlg_visible(W.bg[0]) && g_sec.active == 0);
    z_scroll.y = 6016; sw_draw(); shown = 0; for (int i = 0; i < 8; i++) shown += dlg_visible(W.bg[i]);
    CHECK(shown == 1 && dlg_visible(W.bg[3]) && !strcmp(btn_txt(W.tab[3]), "<c(ffd24a)>Squads"));
    z_scroll.y = 6015; sw_draw(); CHECK(dlg_visible(W.bg[2]) && !dlg_visible(W.bg[3]));
    sw_close(); g_secMode = 1; g_on[FE_SECLABELS] = 1;
    printf("  ok: sections=2: only rt_secbg_<active section> is shown and it changes as the scroll crosses a section row; the scrolling bands are not touched\n");

    /* ---- 6: lifetime ---- */
    sw_new(); sw_open(); CHECK(sw_bands() == 6);
    uint8_t *tree = W.tree, *view = W.view, *oldPic[8], *oldLab[8], *oldHolder = W.holder, *oldTab[8];
    memcpy(oldPic, W.pic, sizeof oldPic); memcpy(oldLab, W.lab, sizeof oldLab); memcpy(oldTab, W.tab, sizeof oldTab);
    sw_new();                                                          /* the layout was built again: new widgets under the same tree */
    PTR(tree, F_UNITS) = W.units; PTR(tree, F_LINES) = W.lines; PTR(tree, F_PANE) = W.pane; W.tree = tree; W.view = view;
    for (int i = 0; i < 8; i++) { memset(oldPic[i], 0xDD, 0x400); memset(oldLab[i], 0xDD, 0x400); memset(oldTab[i], 0xDD, 0x400); }
    memset(oldHolder, 0xDD, 0x400);
    sw_open(); z_scroll.y = 3000; sw_draw();
    int clean = all_dd(oldHolder, 0x400);
    for (int i = 0; i < 8; i++) clean &= all_dd(oldPic[i], 0x400) && all_dd(oldLab[i], 0x400) && all_dd(oldTab[i], 0x400);
    CHECK(clean && g_sec.holder == W.holder && sw_bands() == 6 && g_sec.active == 2);
    hk_tree_bind(W.tree, 0, 0, 0); CHECK(g_sec.fitted && g_sec.holder == W.holder);   /* Bind again with the same widgets: nothing is redone */
    sw_close(); CHECK(!g_sec.holder && !g_sec.tl && g_sec.marked == -1);
    sw_open(); hk_tree_dtor(W.tree, 0, 0, 0); CHECK(!g_sec.holder && !g_ui.tree);
    g_quiet = 0;
    printf("  ok: a rebuilt layout binds its new widgets and never touches the old ones; Close / the destructor let go of everything\n");
    g_on[FE_SECTIONS] = g_on[FE_SECLABELS] = g_on[FE_TABMARK] = g_on[FE_TABS] = 0; g_nTabLists = 0; g_research = NULL;
}

static void ini03_test(void)
{
    printf("== 0.3: ini values (clamps, bad values) ==\n");
    wchar_t save[MAX_PATH], tmp[MAX_PATH]; wcscpy(save, g_ini);
    GetModuleFileNameW(NULL, tmp, MAX_PATH);
    wchar_t *bs = wcsrchr(tmp, L'\\'); wcscpy(bs ? bs + 1 : tmp, L"rt_test_tmp.ini"); wcscpy(g_ini, tmp);
    FILE *f = _wfopen(g_ini, L"wb");
    if (!f) { printf("  FAIL: cannot write the temporary ini next to rt_test.exe\n"); g_fail++; wcscpy(g_ini, save); return; }
    fputs("[researchtree]\r\nsections=7\r\nsection_labels=1\r\ntab_active_line=400\r\nsection_top_margin=99999\r\nsection_label_x=-99999\r\nsection_label_y=abc\r\n"
          "tab_active_format=%d %s\r\nsection_canvas=bad id\r\nsection_prefix=my_sec_\r\nany_of_marks=0\r\n[tabs]\r\nig=A:0,B:5\r\n", f);
    fclose(f);
    g_quiet = 1;
    for (int k = 0; k < FE_N; k++) { g_feat[k].want = 1; g_feat[k].why = NULL; }
    read_ini();
    CHECK(g_secMode == 2 && g_tabLine == 90 && g_secMargin == 4096 && g_secLabX == -4096 && g_secLabY == 4 && !strcmp(g_tabFmt, "<c(ffd24a)>%s"));
    CHECK(!strcmp(g_secCanvas, "rt_sec_canvas") && !strcmp(g_secPrefix, "my_sec_") && !strcmp(g_secBgPrefix, "rt_secbg_") && !strcmp(g_secLabPrefix, "rt_sec_label_"));
    CHECK(!g_feat[FE_MARKS].want && !g_feat[FE_ANYOF].want && g_feat[FE_ANYOF].why && strstr(g_feat[FE_ANYOF].why, "any_of_marks=0"));
    CHECK(g_feat[FE_SECTIONS].want && !g_feat[FE_SECLABELS].want && g_feat[FE_SECLABELS].why && strstr(g_feat[FE_SECLABELS].why, "sections=2") && g_feat[FE_TABMARK].want);
    f = _wfopen(g_ini, L"wb");
    fputs("[researchtree]\r\nsections=1\r\nsection_top_margin=-5\r\nsection_label_x= 30 \r\ntab_active_format=[ %s ]\r\ntab_active=0\r\nsection_labels=0\r\n[anyof]\r\nig=u_x\r\n", f);
    fclose(f);
    WritePrivateProfileStringW(NULL, NULL, NULL, g_ini);              /* drop the cached copy of the first file */
    for (int k = 0; k < FE_N; k++) { g_feat[k].want = 1; g_feat[k].why = NULL; }
    read_ini();
    CHECK(g_secMode == 1 && g_secMargin == -1 && g_secLabX == 30 && g_tabLine == 25 && !strcmp(g_tabFmt, "[ %s ]") && !strcmp(g_secPrefix, "rt_sec_"));
    CHECK(!g_feat[FE_SECTIONS].want && g_feat[FE_SECTIONS].why && strstr(g_feat[FE_SECTIONS].why, "[tabs]") && !g_feat[FE_TABMARK].want && !g_feat[FE_SECLABELS].want);
    CHECK(g_feat[FE_MARKS].want && g_feat[FE_ANYOF].want && anyof_total() == 1 && eff_has("ig", "u_x"));   /* the effective list starts as the ini's */
    /* 0.4: no sections= / section_labels= key = both OFF; the active tab mark and the doctrines are on; [doctrines] is read after [tabs] */
    f = _wfopen(g_ini, L"wb");
    fputs("[researchtree]\r\n[doctrines]\r\nig=Krieg;B:7;Nope:3\r\nig=Elysian;b:9.5;A:2\r\ntg=X;A:1\r\n[tabs]\r\nig=A:0,B:5\r\n", f);
    fclose(f);
    WritePrivateProfileStringW(NULL, NULL, NULL, g_ini);
    for (int k = 0; k < FE_N; k++) { g_feat[k].want = 1; g_feat[k].why = NULL; }
    g_docSel[0] = 3; read_ini();
    CHECK(!g_feat[FE_SECTIONS].want && !g_feat[FE_SECLABELS].want && g_secMode == 0 && g_feat[FE_TABS].want && g_feat[FE_TABMARK].want && g_feat[FE_DOCS].want && g_hintFit == 1);
    CHECK(g_nDocLists == 1 && docs_total() == 2 && doclist_of("ig")->dropped == 1 && doclist_of("ig")->d[0].row[1] == 7 && doclist_of("ig")->d[1].row[1] == 9.5 &&
          doclist_of("ig")->d[1].row[0] == 2 && g_docSel[0] == -1);
    { unsigned on4 = 0; for (int d = 0; d < FD_N; d++) g_ok[d] = 1; on4 = features_resolve();
      CHECK((on4 & (BIT(FE_TABS) | BIT(FE_TABMARK) | BIT(FE_DOCS) | BIT(FE_SECTIONS) | BIT(FE_SECLABELS))) == (BIT(FE_TABS) | BIT(FE_TABMARK) | BIT(FE_DOCS))); }
    f = _wfopen(g_ini, L"wb");
    fputs("[researchtree]\r\ndoctrines=0\r\nzoom_hint_fit=0\r\nsections=1\r\n[tabs]\r\nig=A:0,B:5\r\n[doctrines]\r\nig=Krieg;B:7\r\n", f);
    fclose(f);
    WritePrivateProfileStringW(NULL, NULL, NULL, g_ini);
    for (int k = 0; k < FE_N; k++) { g_feat[k].want = 1; g_feat[k].why = NULL; }
    read_ini();
    CHECK(!g_feat[FE_DOCS].want && !g_feat[FE_DOCS].why && g_hintFit == 0 && g_feat[FE_SECTIONS].want && g_secMode == 1 && !g_feat[FE_SECLABELS].want);   /* labels need their own key now */
    f = _wfopen(g_ini, L"wb");
    fputs("[researchtree]\r\n[tabs]\r\nig=A:0,B:5\r\n[doctrines]\r\nig=Krieg;Nope:7\r\n", f);
    fclose(f);
    WritePrivateProfileStringW(NULL, NULL, NULL, g_ini);
    for (int k = 0; k < FE_N; k++) { g_feat[k].want = 1; g_feat[k].why = NULL; }
    read_ini();
    CHECK(!g_feat[FE_DOCS].want && g_feat[FE_DOCS].why && strstr(g_feat[FE_DOCS].why, "[doctrines]") && g_feat[FE_TABS].want && g_hintFit == 1);
    printf("  ok: 0.4 defaults: no sections / section_labels key = bands and labels OFF, tabs + active tab mark + doctrines ON; [doctrines] is read whatever its place in the file;\n"
           "      doctrines=0 / no usable [doctrines] line = doctrine buttons off, the tabs stay; a new ini read forgets the selections\n");
    g_quiet = 0;
    DeleteFileW(g_ini); wcscpy(g_ini, save);
    g_hintFit = 1; g_nDocLists = 0;
    g_secMode = 1; g_secMargin = -1; g_secLabX = 12; g_secLabY = 4; g_tabLine = 25; strcpy(g_tabFmt, "<c(ffd24a)>%s"); strcpy(g_secPrefix, "rt_sec_");
    g_nTabLists = g_nAnyLists = 0; anyeff_reset();
    printf("  ok: sections 0..2, tab_active_line 0..90, margin -1..4096, label offsets +-4096; a bad number / widget id / format = the default (logged);\n"
           "      any_of_marks=0 with an empty [anyof] = any-of off; sections=2 = no labels; sections without a [tabs] line = off\n");
}

/* ==================================================================================== */
/* 0.4: [doctrines], doctrine buttons, the active tab mark without band widgets, zoom hint */
/* ==================================================================================== */
static const char *const IG_TABS = "ig=Command:0,Support:10,Specialists:15,Squads:37,Emplacements:60,Vehicles:86";
static const char *const TG_TABS = "tg=Command:0,Support:6,Specialists:11,Squads:24,Emplacements:33.5,Vehicles:47";
static const char *const SHIP_DOCS[6] = {
    "ig=Cadian;Specialists:17;Squads:39;Emplacements:60;Vehicles:86",
    "ig=Krieg;Specialists:22;Squads:45;Emplacements:68;Vehicles:95",
    "ig=Elysian;Specialists:27;Squads:51;Emplacements:74;Vehicles:103",
    "ig=Steel Legion;Specialists:32;Squads:55;Emplacements:80;Vehicles:113",
    "tg=Blood Pact;Specialists:13;Squads:24;Emplacements:33.5;Vehicles:47",
    "tg=Death Guard;Specialists:18;Squads:28;Emplacements:40;Vehicles:58",
};
static const char *const s_docId[6] = { "rt_doc_1", "rt_doc_2", "rt_doc_3", "rt_doc_4", "rt_doc_5", "rt_doc_6" };
static struct { uint8_t *doc[6], *row, *hint, *grp, *tabs, *r1; } D4;
/* the 0.4 strip on top of the fake tree: 6 doctrine buttons (visible inside the hidden rt_doc_row), the row panel,
   row 1 = {hint panel {rt_zoom_hint, toggle}, tabs panel {rt_tab_1..8}}; no band widget at all */
static void d4_new(int withHint)
{
    sw_new();
    for (int i = 0; i < 8; i++) { u_del(s_picId[i]); u_del(s_labId[i]); u_del(s_bgId[i]); }
    u_del("rt_sec_canvas");
    memset(&D4, 0, sizeof D4);
    for (int i = 0; i < 6; i++) { D4.doc[i] = mk_btn(); U32(D4.doc[i], F_FLAGS) = 2; u_add(s_docId[i], D4.doc[i]); }
    D4.row = calloc(1, 0x400); VT(D4.row) = fake_vt_other; u_add("rt_doc_row", D4.row);
    if (!withHint) return;
    D4.hint = calloc(1, 0x400); D4.grp = calloc(1, 0x400); D4.tabs = calloc(1, 0x400); D4.r1 = calloc(1, 0x400);
    VT(D4.hint) = fake_vt_stext; VT(D4.grp) = fake_vt_other; VT(D4.tabs) = fake_vt_other; VT(D4.r1) = fake_vt_other;
    U32(D4.hint, F_FLAGS) = 2; PTR(D4.hint, F_PARENT) = D4.grp; PTR(D4.grp, F_PARENT) = D4.r1; PTR(D4.tabs, F_PARENT) = D4.r1;
    for (int i = 0; i < 8; i++) PTR(W.tab[i], F_PARENT) = D4.tabs;
    u_add("rt_zoom_hint", D4.hint);
}
static void d4_click(uint32_t code, uint8_t *sender)
{
    uint8_t ev[0x40]; memset(ev, 0, sizeof ev);
    U32(ev, EV_ID) = code; PTR(ev, EV_SENDER) = sender; hk_tree_notify(W.tree, ev, 0, 0);
}
static void d4_lists(void)
{
    g_quiet = 1; g_nTabLists = g_nDocLists = 0; for (int i = 0; i < MAX_ARMIES; i++) g_docSel[i] = -1;
    tabs_add_line(IG_TABS); tabs_add_line(TG_TABS);
    for (int i = 0; i < 6; i++) docs_add_line(SHIP_DOCS[i]);
    g_quiet = 0;
}

static void doc_test(void)
{
    printf("== 0.4: [doctrines] / doctrine buttons / active tab without bands / zoom hint ==\n");
    set_fake_layout(); g_verbose = 0;
    fake_vt_other[SL_VISCHANGED] = (void *)uf_vis; fake_vt_stext[SL_VISCHANGED] = (void *)uf_vis;
    fake_vt_fbtn[SL_VISCHANGED] = (void *)uf_vis; fake_vt_fbtn[SL_BTN_SETTEXT] = (void *)sf_btntext;
    g_findChild = uf_find_child; g_notifyMap = uf_notify_map; g_locEntry = uf_loc_entry; g_locEntryText = fk_loctext;
    g_getScroll = zf_getscroll; g_setScroll = zf_setscroll;
    o_treeBind = fk_any; o_treeNotify = uf_notify; o_treeLayoutInit = fk_any; o_treeClose = fk_any; o_treeDtor = fk_any; o_treeDraw = sf_draw;
    g_zoom = 1.0; g_tabPitchIni = 0; g_secMode = 0; g_tabLine = 25; g_hintFit = 1; strcpy(g_tabFmt, "<c(ffd24a)>%s");

    /* ---- 1: the parser ---- */
    g_quiet = 1; g_nTabLists = g_nDocLists = 0;
    CHECK(docs_add_line(SHIP_DOCS[0]) == -1 && g_nDocLists == 0);                       /* no [tabs] line for the army yet */
    CHECK(tabs_add_line(IG_TABS) == 6 && tabs_add_line(TG_TABS) == 6);
    for (int i = 0; i < 6; i++) CHECK(docs_add_line(SHIP_DOCS[i]) == 4);
    const DocList *ig = doclist_of("ig"), *tg = doclist_of("tg");
    CHECK(g_nDocLists == 2 && ig && tg && ig->n == 4 && tg->n == 2 && !ig->dropped && !tg->dropped && docs_total() == 6 && !doclist_of("sm"));
    static const double igD[4][4] = { { 17, 39, 60, 86 }, { 22, 45, 68, 95 }, { 27, 51, 74, 103 }, { 32, 55, 80, 113 } };
    static const double tgD[2][4] = { { 13, 24, 33.5, 47 }, { 18, 28, 40, 58 } };
    static const char *const igN[4] = { "Cadian", "Krieg", "Elysian", "Steel Legion" };
    for (int d = 0; d < 4; d++) {
        CHECK(!strcmp(ig->d[d].label, igN[d]) && ig->d[d].has == 0x3Cu && ig->d[d].n == 4);   /* tabs 2..5; Command and Support keep their own rows */
        for (int t = 0; t < 4; t++) CHECK(ig->d[d].row[t + 2] == igD[d][t]);
    }
    for (int d = 0; d < 2; d++) for (int t = 0; t < 4; t++) CHECK(tg->d[d].has == 0x3Cu && tg->d[d].row[t + 2] == tgD[d][t]);
    CHECK(!strcmp(tg->d[0].label, "Blood Pact") && !strcmp(tg->d[1].label, "Death Guard"));
    const TabList *igT = tablist_of("ig");
    CHECK(tab_target_row(igT, NULL, 5) == 86 && tab_target_row(igT, &ig->d[2], 5) == 103 && tab_target_row(igT, &ig->d[2], 1) == 10 && tab_target_row(igT, &ig->d[2], 0) == 0);
    printf("  ok: the shipped lines: ig 4 doctrines, tg 2, four Tab:row items each; a tab a doctrine does not list (Command, Support) keeps its [tabs] row\n");
    /* bad lines and items */
    g_nDocLists = 0;
    CHECK(docs_add_line("ig= Steel Legion ; vehicles : 113 ;SQUADS:55; Emplacements:80.5 ") == 3);   /* blanks, case of the tab names */
    ig = doclist_of("ig");
    CHECK(ig && !strcmp(ig->d[0].label, "Steel Legion") && ig->d[0].has == 0x38u && ig->d[0].row[5] == 113 && ig->d[0].row[3] == 55 && ig->d[0].row[4] == 80.5);
    CHECK(docs_add_line("ig=Krieg;Tanks:5;Squads;Squads:-1;Squads:x;:7;Vehicles:95;Vehicles:96;;Command:4") == 2 && ig->dropped == 6);
    CHECK(ig->d[1].has == 0x21u && ig->d[1].row[5] == 95 && ig->d[1].row[0] == 4);       /* unknown tab, no row, bad rows, no tab, a second row for a tab: skipped */
    CHECK(docs_add_line("ig=KRIEG;Vehicles:1") == -1 && ig->n == 2 && ig->dropped == 7); /* the same doctrine twice */
    CHECK(docs_add_line("ig=;Vehicles:1") == -1 && docs_add_line("ig=Empty") == -1 && docs_add_line("ig=Empty;Tanks:1") == -1 && ig->n == 2);
    CHECK(docs_add_line("no equals sign") == -1 && docs_add_line("sm=Ultramarines;Vehicles:3") == -1 && docs_add_line("Bad Army=X;Vehicles:3") == -1 && g_nDocLists == 1);
    CHECK(docs_add_line("ig=D3;Vehicles:1") == 1 && docs_add_line("ig=D4;Vehicles:1") == 1 && docs_add_line("ig=D5;Vehicles:1") == 1 && docs_add_line("ig=D6;Vehicles:1") == 1);
    CHECK(docs_add_line("ig=D7;Vehicles:1") == -1 && ig->n == MAX_DOCS);                 /* at most 6 per army */
    CHECK(docs_add_line("tg=main_menu2/dynamic_campaign/gem_rt_tab_command;Emplacements:33.5") == 1 && doclist_of("tg")->d[0].row[4] == 33.5);
    g_nTabLists = 0; tabs_add_line("x=Fire: support:3,Tanks:9");                         /* a tab label that holds a ':' */
    CHECK(docs_add_line("x=Doc;fire: support:4.5;Tanks:12") == 2 && doclist_of("x")->d[0].row[0] == 4.5 && doclist_of("x")->d[0].row[1] == 12);
    g_quiet = 0;
    printf("  ok: tab names match whatever their case, blanks are trimmed; an unknown tab, an item that is not Tab:row, a bad row and a second row for a tab are skipped\n"
           "      and counted; no label / no usable item / a doctrine named twice / a 7th doctrine / an army without a [tabs] line = the line is refused\n");

    /* ---- 2: row / scroll arithmetic with the real numbers (pitch 168 = icon 140 + IconGap 28, as the 0.3 game log has it) ---- */
    d4_lists(); ig = doclist_of("ig"); tg = doclist_of("tg"); igT = tablist_of("ig"); const TabList *tgT = tablist_of("tg");
    int order[8]; sec_sort(igT, order);
    CHECK(tab_scroll_y(tab_target_row(igT, &ig->d[2], 5), 168, 1.0) == 17304 && tab_scroll_y(103, 168, 1.2) == 20765 && tab_scroll_y(103, 168, 0.4) == 6922);
    CHECK(tab_scroll_y(10, 168, 1.0) == 1680 && tab_scroll_y(6, 168, 1.0) == 1008 && tab_scroll_y(33.5, 168, 1.0) == 5628 && tab_scroll_y(tgD[1][2], 168, 1.0) == 6720);
    static const double ladder[] = { 0.4, 0.48, 0.576, 0.6912, 0.82944, 1.0, 1.2, 1.44, 1.5 };
    int flips = 0, cases = 0;
    for (size_t zi = 0; zi < sizeof ladder / sizeof ladder[0]; zi++)
        for (int pass = 0; pass < 2; pass++) {
            const TabList *T = pass ? tgT : igT; const DocList *L = pass ? tg : ig; int o2[8]; sec_sort(T, o2);
            for (int d = 0; d < L->n; d++) for (int t = 0; t < T->n; t++) {
                if (!(L->d[d].has >> t & 1)) continue;
                int y = tab_scroll_y(L->d[d].row[t], 168, ladder[zi]);
                cases++;
                CHECK(sec_at(T, o2, T->n, 168, ladder[zi], y, 0, 25) == t);            /* the row itself is inside its own section */
                if (sec_at(T, o2, T->n, 168, ladder[zi], y, 1300, 25) != t) flips++;   /* a 1300 px view: the line 325 px further down */
            }
        }
    CHECK(cases == 9 * 24);
    printf("  doctrine rows whose jump puts the 25%% line of a 1300 px view into the NEXT section: %d of %d (the clicked-tab rule keeps the tab for those, tested below)\n", flips, cases);
    CHECK(sec_at(igT, order, 6, 168, 1.0, 17304, 1300, 25) == 5 && sec_at(igT, order, 6, 168, 1.0, 9240, 1300, 25) == 3 && sec_at(igT, order, 6, 168, 1.0, 13440, 1300, 25) == 4);
    CHECK(sec_at(igT, order, 6, 168, 1.0, 9240, 3400, 25) == 4);                         /* at 100% only a view taller than 3360 px puts the line into the next section */
    CHECK(sec_at(igT, order, 6, 168, 1.0, 1479, 800, 25) == 0 && sec_at(igT, order, 6, 168, 1.0, 1480, 800, 25) == 1);   /* Support starts at row 10 = 1680 */
    printf("  ok: every doctrine row of the shipped ini lies inside its own [tabs] section at every zoom step 40%% .. 150%% (%d cases);\n"
           "      Elysian Vehicles = row 103 -> scroll y 17304 at 100%%, 20765 at 120%%\n", cases);

    /* ---- 3: the buttons on the fake tree; no band widget in the layout, sections off ---- */
    g_on[FE_TABS] = g_on[FE_TABMARK] = g_on[FE_DOCS] = 1; g_on[FE_SECTIONS] = g_on[FE_SECLABELS] = 0;
    d4_new(0); s_vis = s_pos = s_size = s_text = 0; u_origNotify = 0;
    sw_open();
    CHECK(g_ui.nTabs == 6 && g_ui.nDocs == 4 && g_ui.dl == ig && g_ui.docRow == D4.row && dlg_visible(D4.row) && dlg_visible(W.bar) && g_sec.n == 6 && !g_sec.holder);
    for (int i = 0; i < 6; i++) CHECK(dlg_visible(D4.doc[i]) == (i < 4) && u_map_count(D4.doc[i]) == (i < 4) && (i >= 4 || !strcmp(btn_txt(D4.doc[i]), igN[i])));
    CHECK(U32(PTR(PTR(D4.doc[3], F_NOTIFY), 0), NM_CODE) == RT_CODE_DOC + 3 && PTR(PTR(PTR(D4.doc[3], F_NOTIFY), 0), NM_DST) == W.tree);
    CHECK(g_sec.active == 0 && !strcmp(btn_txt(W.tab[0]), "<c(ffd24a)>Command") && !s_pos && !s_size && !s_text);
    z_scroll.y = 1480; sw_draw(); CHECK(g_sec.active == 1 && !strcmp(btn_txt(W.tab[1]), "<c(ffd24a)>Support") && !strcmp(btn_txt(W.tab[0]), "Command"));
    printf("  ok: Bind (army ig): 4 doctrine buttons labelled + mapped (codes 0x47540020..23), 2 spare ones hidden, rt_doc_row shown;\n"
           "      the active tab is marked with sections=0 and no rt_sec_* widget in the layout\n");
    z_scroll.x = 37;
    d4_click(RT_CODE_TAB + 5, W.tab[5]); CHECK(z_scroll.y == 14448 && z_scroll.x == 37);                 /* no doctrine: the tab's own row 86 */
    sw_draw(); CHECK(g_sec.active == 5);
    d4_click(RT_CODE_DOC + 2, D4.doc[2]);                                                                /* Elysian, with Vehicles in view */
    CHECK(g_docSel[ig - g_docLists] == 2 && !strcmp(btn_txt(D4.doc[2]), "<c(ffd24a)>Elysian") && !strcmp(btn_txt(D4.doc[0]), "Cadian"));
    CHECK(z_scroll.y == 17304 && z_scroll.x == 37 && u_origNotify == 0);                                 /* at once to its Vehicles row 103 */
    sw_draw(); sw_draw(); CHECK(g_sec.active == 5 && !strcmp(btn_txt(W.tab[5]), "<c(ffd24a)>Vehicles"));
    d4_click(RT_CODE_TAB + 3, W.tab[3]); CHECK(z_scroll.y == 51 * 168 && z_scroll.x == 37);              /* Squads -> the Elysian squads */
    sw_draw(); CHECK(g_sec.active == 3 && !strcmp(btn_txt(W.tab[3]), "<c(ffd24a)>Squads") && !strcmp(btn_txt(W.tab[5]), "Vehicles"));
    d4_click(RT_CODE_TAB + 1, W.tab[1]); CHECK(z_scroll.y == 1680);                                      /* Support is not in the doctrine: its own row 10 */
    d4_click(RT_CODE_TAB + 0, W.tab[0]); CHECK(z_scroll.y == 0); sw_draw(); CHECK(g_sec.active == 0);
    d4_click(RT_CODE_DOC + 1, D4.doc[1]);                                                                /* Krieg while Command is in view: selected, no scroll */
    CHECK(g_docSel[ig - g_docLists] == 1 && z_scroll.y == 0 && !strcmp(btn_txt(D4.doc[1]), "<c(ffd24a)>Krieg") && !strcmp(btn_txt(D4.doc[2]), "Elysian"));
    d4_click(RT_CODE_TAB + 4, W.tab[4]); CHECK(z_scroll.y == 68 * 168);
    d4_click(RT_CODE_DOC + 1, D4.doc[1]);                                                                /* Krieg again: deselected, the scroll stays */
    CHECK(g_docSel[ig - g_docLists] == -1 && z_scroll.y == 68 * 168 && !strcmp(btn_txt(D4.doc[1]), "Krieg"));
    d4_click(RT_CODE_TAB + 4, W.tab[4]); CHECK(z_scroll.y == 60 * 168 && z_scroll.x == 37);              /* the tabs' own rows again */
    printf("  ok: a doctrine button is a switch: selecting marks it (\"<c(ffd24a)>Elysian\"), unmarks the one before and jumps to its row of the section in view (Vehicles: 14448 -> 17304);\n"
           "      tabs then go to the doctrine's rows (Squads 8568), an unlisted tab to its own (Support 1680); no row for the section in view = no scroll; clicking it again\n"
           "      deselects without scrolling; the horizontal scroll never changes\n");
    /* the section in view found from the scroll position; the jump must not flip the active tab */
    z_scroll.y = 6300; sw_draw(); CHECK(g_sec.active == 3 && g_sec.forced == -1);
    PT(W.pane, F_SIZE) = (Pt){ 1000, 4000 };                                                             /* a view so tall that the line (25% = 1000 px) is past the section's end */
    d4_click(RT_CODE_DOC + 3, D4.doc[3]); CHECK(z_scroll.y == 55 * 168);                                 /* Steel Legion squads */
    sw_draw(); sw_draw(); CHECK(g_sec.active == 3 && !strcmp(btn_txt(W.tab[3]), "<c(ffd24a)>Squads"));  /* 9240 + 1000 is in Emplacements: the section jumped to stays */
    z_scroll.y = 9241; sw_draw(); CHECK(g_sec.active == 4);                                              /* the player scrolled: the line decides again */
    PT(W.pane, F_SIZE) = (Pt){ 1000, 800 };
    z_range.y = 16000;                                                                                   /* the sheet's bottom */
    d4_click(RT_CODE_TAB + 5, W.tab[5]); CHECK(z_scroll.y == 16000);                                     /* Steel Legion vehicles, row 113 = 18984: clamped */
    sw_draw(); CHECK(g_sec.active == 5);
    d4_click(RT_CODE_DOC + 2, D4.doc[2]); CHECK(z_scroll.y == 16000 && g_docSel[ig - g_docLists] == 2);  /* Elysian from there: 17304, clamped too */
    sw_draw(); CHECK(g_sec.active == 5 && !strcmp(btn_txt(D4.doc[2]), "<c(ffd24a)>Elysian") && !strcmp(btn_txt(D4.doc[3]), "Steel Legion"));
    z_range.y = 100000;
    g_on[FE_ZOOM] = 1; g_zoom = 1.2; d4_click(RT_CODE_TAB + 5, W.tab[5]); CHECK(z_scroll.y == 20765); g_on[FE_ZOOM] = 0; g_zoom = 1.0;
    printf("  ok: the section a doctrine jump went to stays the active tab while the scroll stays (a view of 4000 px, a scroll clamped at the sheet's bottom); zoom 120%%: 20765\n");
    /* events that are not ours to act on */
    int y0 = z_scroll.y;
    d4_click(RT_CODE_DOC + 0, W.tab[0]); d4_click(RT_CODE_DOC + 5, D4.doc[5]); d4_click(RT_CODE_DOC + 4, D4.doc[4]);
    CHECK(g_docSel[ig - g_docLists] == 2 && z_scroll.y == y0 && u_origNotify == 0);                      /* a stranger / a spare button: swallowed, nothing happens */
    /* remembered per army while the game runs */
    hk_tree_bind(W.tree, 0, 0, 0); CHECK(u_map_count(D4.doc[0]) == 1);                                   /* Bind again, same widgets: nothing doubled */
    sw_close(); CHECK(!g_ui.nDocs && !g_ui.dl && !g_ui.doc[0] && g_docSel[ig - g_docLists] == 2);
    d4_new(0); set_army(W.view, "tg"); sw_open();
    CHECK(g_ui.nDocs == 2 && g_ui.dl == tg && g_docSel[tg - g_docLists] == -1 && dlg_visible(D4.row));
    CHECK(!strcmp(btn_txt(D4.doc[0]), "Blood Pact") && !strcmp(btn_txt(D4.doc[1]), "Death Guard") && !dlg_visible(D4.doc[2]) && !dlg_visible(D4.doc[5]));
    d4_click(RT_CODE_TAB + 4, W.tab[4]); CHECK(z_scroll.y == 5628);                                      /* Emplacements:33.5 */
    d4_click(RT_CODE_DOC + 1, D4.doc[1]); CHECK(z_scroll.y == 6720 && !strcmp(btn_txt(D4.doc[1]), "<c(ffd24a)>Death Guard"));
    sw_draw(); CHECK(g_sec.active == 4);
    sw_close(); d4_new(0); sw_open();                                                                    /* ig again */
    CHECK(g_ui.nDocs == 4 && !strcmp(btn_txt(D4.doc[2]), "<c(ffd24a)>Elysian") && !strcmp(btn_txt(D4.doc[0]), "Cadian"));
    d4_click(RT_CODE_TAB + 2, W.tab[2]); CHECK(z_scroll.y == 27 * 168);
    sw_close(); d4_new(0); set_army(W.view, "tg"); sw_open();
    CHECK(!strcmp(btn_txt(D4.doc[1]), "<c(ffd24a)>Death Guard") && g_docSel[tg - g_docLists] == 1);
    d4_click(RT_CODE_TAB + 5, W.tab[5]); CHECK(z_scroll.y == 58 * 168);
    sw_close();
    printf("  ok: the selection is kept per army over Close / a rebuilt layout (ig Elysian, tg Death Guard) and marked again at Bind\n");

    /* ---- 4: off / missing / late ---- */
    g_quiet = 1;
    d4_new(0); g_on[FE_DOCS] = 0; sw_open();                                                             /* doctrines=0 */
    CHECK(g_ui.nDocs == 0 && !dlg_visible(D4.row) && !dlg_visible(D4.doc[0]) && !u_map_count(D4.doc[0]) && g_ui.nTabs == 6 && dlg_visible(W.bar));
    d4_click(RT_CODE_TAB + 5, W.tab[5]); CHECK(z_scroll.y == 14448);                                     /* the remembered Elysian does not count */
    d4_click(RT_CODE_DOC + 0, D4.doc[0]); CHECK(z_scroll.y == 14448 && g_docSel[ig - g_docLists] == 2);
    sw_close(); g_on[FE_DOCS] = 1;
    d4_new(0); u_del("rt_doc_1"); U32(D4.row, F_FLAGS) = 2; sw_open();                                   /* a layout without the buttons (0.3's) */
    CHECK(g_ui.nDocs == 0 && !g_ui.doc[0] && !dlg_visible(D4.row) && g_ui.nTabs == 6);
    d4_click(RT_CODE_TAB + 5, W.tab[5]); CHECK(z_scroll.y == 14448);
    sw_draw(); CHECK(g_sec.active == 5); sw_close();
    d4_new(0); u_del("rt_doc_row"); u_del("rt_doc_3"); sw_open();                                        /* no row panel, two buttons only */
    CHECK(g_ui.nDocs == 2 && !g_ui.docRow && dlg_visible(D4.doc[0]) && dlg_visible(D4.doc[1]) && g_docSel[ig - g_docLists] == -1);   /* Elysian's button is not there: nothing selected */
    sw_close();
    d4_new(0); set_army(W.view, "sm"); sw_open();                                                        /* an army with no lines */
    CHECK(!g_ui.nDocs && !g_ui.nTabs && !dlg_visible(D4.row) && !dlg_visible(D4.doc[0])); sw_close();
    d4_new(0); g_on[FE_TABS] = 0; g_on[FE_DOCS] = 0; g_on[FE_TABMARK] = 0; g_on[FE_BG] = 1; sw_open();    /* tabs=0 takes the doctrines along (the feature table); the background feature alone binds */
    CHECK(!g_ui.nDocs && !dlg_visible(D4.doc[0]) && !dlg_visible(D4.row) && !dlg_visible(W.bar)); sw_close();
    g_on[FE_BG] = 0; g_on[FE_TABS] = g_on[FE_DOCS] = 1;                                                                   /* tab_active=0: the doctrine buttons work the same */
    d4_new(0); sw_open(); CHECK(!strcmp(btn_txt(W.tab[0]), "Command"));
    z_scroll.y = 10200; sw_draw(); CHECK(!strcmp(btn_txt(W.tab[4]), "Emplacements"));
    d4_click(RT_CODE_DOC + 3, D4.doc[3]); CHECK(z_scroll.y == 80 * 168 && !strcmp(btn_txt(D4.doc[3]), "<c(ffd24a)>Steel Legion"));
    d4_click(RT_CODE_DOC + 3, D4.doc[3]); CHECK(z_scroll.y == 80 * 168 && !strcmp(btn_txt(D4.doc[3]), "Steel Legion"));
    sw_close(); g_on[FE_TABMARK] = 1;
    {
        /* buttons with no text style object at Bind: no SetText before the tree's LayoutInit, hidden until then */
        O_DLG_STYLE = F_STYLE; d4_new(0);
        for (int i = 0; i < 8; i++) PTR(W.tab[i], F_STYLE) = W.tab[i];
        g_docSel[ig - g_docLists] = 1;
        hk_tree_bind(W.tree, 0, 0, 0);
        CHECK(g_ui.nDocs == 4 && g_ui.lateText == (LATE_DOC(0) | LATE_DOC(1) | LATE_DOC(2) | LATE_DOC(3)) && !btn_txt(D4.doc[0])[0] && !dlg_visible(D4.doc[0]) && dlg_visible(D4.row));
        d4_click(RT_CODE_DOC + 1, D4.doc[1]); CHECK(g_docSel[ig - g_docLists] == -1 && !btn_txt(D4.doc[1])[0]);   /* a click before it has its text: no SetText */
        d4_click(RT_CODE_DOC + 1, D4.doc[1]);
        for (int i = 0; i < 6; i++) if (i != 3) PTR(D4.doc[i], F_STYLE) = D4.doc[i];
        hk_tree_layoutinit(W.tree, 0, 0, 0);
        CHECK(g_ui.lateText == LATE_DOC(3) && !strcmp(btn_txt(D4.doc[0]), "Cadian") && !strcmp(btn_txt(D4.doc[1]), "<c(ffd24a)>Krieg") && dlg_visible(D4.doc[2]) && !dlg_visible(D4.doc[3]));
        sw_close(); O_DLG_STYLE = 0; g_docSel[ig - g_docLists] = -1;
    }
    g_quiet = 0;
    printf("  ok: doctrines=0 / tabs=0 / no rt_doc_1 in the layout / no rt_doc_row / fewer buttons than doctrines / an army without lines: idle, buttons and row hidden, tabs as in 0.3;\n"
           "      tab_active=0 keeps the doctrine mark; a button without its text style at Bind gets its text after the tree's LayoutInit\n");

    /* ---- 5: the zoom hint gives way ---- */
    CHECK(hint_wanted(1790, 666, 370, 217, 1) && !hint_wanted(894, 666, 370, 217, 1) && !hint_wanted(894, 666, 153, 217, 0));
    CHECK(!hint_wanted(1051, 666, 153, 217, 0) && hint_wanted(1052, 666, 153, 217, 0) && hint_wanted(1036, 666, 370, 217, 1) && !hint_wanted(1035, 666, 370, 217, 1));
    d4_new(1); PT(D4.r1, F_SIZE) = (Pt){ 1790, 32 }; PT(D4.tabs, F_SIZE) = (Pt){ 666, 32 }; PT(D4.grp, F_SIZE) = (Pt){ 370, 32 }; PT(D4.hint, F_SIZE) = (Pt){ 217, 20 };
    sw_open(); CHECK(g_ui.hint == D4.hint && g_ui.hintGrp == D4.grp && g_ui.tabGrp == D4.tabs && g_ui.hintRow == D4.r1);
    int v0 = u_vis; sw_draw(); sw_draw(); CHECK(dlg_visible(D4.hint) && u_vis == v0 && g_ui.hintW == 217);   /* 2560 x 1440: room for everything, no engine call */
    PT(D4.r1, F_SIZE).x = 894; sw_draw(); CHECK(!dlg_visible(D4.hint) && u_vis == v0 + 1);              /* 1280 x 720: 666 + 370 > 894 */
    PT(D4.grp, F_SIZE).x = 153; sw_draw(); sw_draw(); CHECK(!dlg_visible(D4.hint) && u_vis == v0 + 1);  /* the engine arranged the row again: toggle alone; still no room */
    PT(D4.r1, F_SIZE).x = 1051; sw_draw(); CHECK(!dlg_visible(D4.hint));
    PT(D4.r1, F_SIZE).x = 1252; sw_draw(); CHECK(dlg_visible(D4.hint) && u_vis == v0 + 2);              /* the preview hidden: the tree is wider */
    PT(D4.grp, F_SIZE).x = 370; sw_draw(); CHECK(dlg_visible(D4.hint) && u_vis == v0 + 2);
    PT(D4.r1, F_SIZE).x = 0; sw_draw(); CHECK(dlg_visible(D4.hint));                                     /* not arranged yet: left alone */
    sw_close(); CHECK(!g_ui.hint);
    g_quiet = 1;
    d4_new(1); PT(D4.r1, F_SIZE) = (Pt){ 894, 32 }; PT(D4.tabs, F_SIZE) = (Pt){ 666, 32 }; PT(D4.grp, F_SIZE) = (Pt){ 370, 32 }; PT(D4.hint, F_SIZE) = (Pt){ 217, 20 };
    g_hintFit = 0; sw_open(); sw_draw(); CHECK(!g_ui.hint && dlg_visible(D4.hint)); sw_close(); g_hintFit = 1;   /* zoom_hint_fit=0 */
    d4_new(1); PTR(D4.tabs, F_PARENT) = W.bar; PT(D4.r1, F_SIZE) = (Pt){ 894, 32 }; PT(D4.tabs, F_SIZE) = (Pt){ 666, 32 }; PT(D4.grp, F_SIZE) = (Pt){ 370, 32 };
    sw_open(); sw_draw(); CHECK(!g_ui.hint && dlg_visible(D4.hint)); sw_close();                         /* another strip structure (0.3's): left as the layout has it */
    d4_new(1); u_del("rt_zoom_hint"); sw_open(); sw_draw(); CHECK(!g_ui.hint); sw_close();
    g_quiet = 0;
    printf("  ok: rt_zoom_hint is hidden while tabs + (hint, toggle) are wider than their row (894 px at 1280 x 720) and shown again when it fits with 16 px to spare;\n"
           "      frames with nothing changed make no engine call; zoom_hint_fit=0, no hint, or another strip structure = not touched\n");
    hk_tree_dtor(W.tree, 0, 0, 0);
    g_on[FE_TABS] = g_on[FE_TABMARK] = g_on[FE_DOCS] = 0; g_nTabLists = g_nDocLists = 0; g_research = NULL; g_secMode = 1;
    for (int i = 0; i < MAX_ARMIES; i++) g_docSel[i] = -1;
}

/* ==================================================================================== */
/* small pure pieces                                                                    */
/* ==================================================================================== */
static void misc_test(void)
{
    printf("== exe gate, Guga clash rule, feature table, ini helpers ==\n");
    CHECK(exe_kind(L"call_to_arms.exe") == EXE_GAME && exe_kind(L"call_to_arms_ed.exe") == EXE_EDITOR &&
          exe_kind(L"call_to_arms_server.exe") == EXE_SERVER && exe_kind(L"notepad.exe") == EXE_OTHER && exe_kind(L"CALL_TO_ARMS.EXE") == EXE_GAME);

    Guga g; Clash c;
    memset(&g, 0, sizeof g); c = guga_clash(&g);
    CHECK(!c.preview && !c.zoom && !c.highlight && !c.tooltip);                       /* neither dll loaded */
    /* decided by the slots alone: its ini saying on, without its hooks in the slots, is no clash (nobody would do the feature) */
    g.cuLoaded = 1; g.cuEnabledIni = 1; g.cuPreviewIni = 1; g.cuZoomIni = 1; c = guga_clash(&g);
    CHECK(!c.preview && !c.zoom && !c.highlight && !c.tooltip);                       /* ini on, its finder / VirtualProtect failed */
    g.cuPreviewSlot = 1; g.cuZoomSlot = 1; c = guga_clash(&g);
    CHECK(c.preview && c.zoom && !c.highlight && !c.tooltip);                         /* today's payload: ini on and hooked */
    g.cuPreviewIni = 0; g.cuZoomIni = 0; g.cuPreviewSlot = 0; g.cuZoomSlot = 0; c = guga_clash(&g);
    CHECK(!c.preview && !c.zoom);                                                     /* the planned ini: army page only */
    g.cuZoomIni = 1; g.cuZoomSlot = 1; c = guga_clash(&g); CHECK(!c.preview && c.zoom);
    g.cuZoomIni = 0; g.cuZoomSlot = 0; g.cuPreviewSlot = 1; c = guga_clash(&g); CHECK(c.preview && !c.zoom);   /* ini says 0 but its hook is there */
    g.cuPreviewSlot = 0; g.cuEnabledIni = 0; g.cuPreviewIni = 1; g.cuZoomIni = 1; c = guga_clash(&g);
    CHECK(!c.preview && !c.zoom);                                                     /* its enabled=0: it hooks nothing */
    g.cuLoaded = 0; g.cuPreviewSlot = 1; g.cuZoomSlot = 1; c = guga_clash(&g); CHECK(!c.preview && !c.zoom);
    memset(&g, 0, sizeof g);
    g.rpLoaded = 1; g.rpEnabledIni = 1; g.rpHighlightIni = 1; g.rpTooltipIni = 1; c = guga_clash(&g);
    CHECK(!c.highlight && !c.tooltip && !c.preview && !c.zoom);                       /* ini on, it installed nothing */
    g.rpSlot = 1; c = guga_clash(&g); CHECK(c.highlight && c.tooltip && !c.preview && !c.zoom);
    g.rpTooltipIni = 0; c = guga_clash(&g); CHECK(c.highlight && !c.tooltip);
    g.rpHighlightIni = 0; g.rpTooltipIni = 1; c = guga_clash(&g); CHECK(!c.highlight && c.tooltip);
    g.rpEnabledIni = 0; g.rpHighlightIni = 1; g.rpTooltipIni = 0; c = guga_clash(&g); CHECK(c.highlight && !c.tooltip);   /* its hooks are in the tree after all */
    g.rpSlot = 0; c = guga_clash(&g); CHECK(!c.highlight && !c.tooltip);
    printf("  ok: Guga clash rule: only a hook of his in a feature's own slot switches ours off (ini on without hooks = ours stays ON)\n");

    /* the clash switches OUR feature off; children follow their parent */
    for (int d = 0; d < FD_N; d++) g_ok[d] = 1;
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    unsigned on = features_resolve();
    CHECK(on == (1u << FE_N) - 1);
    Clash all = { 1, 1, 1, 1 }; clash_apply(&all); on = features_resolve();
    const unsigned NEW3 = BIT(FE_MARKS) | BIT(FE_SECTIONS) | BIT(FE_SECLABELS) | BIT(FE_TABMARK);       /* 0.3 */
    const unsigned NEWF = BIT(FE_ANYOF) | BIT(FE_TABS) | BIT(FE_TOGGLE) | BIT(FE_BG) | NEW3 | BIT(FE_DOCS), ALLF = (1u << FE_N) - 1;
    CHECK(on == (BIT(FE_GUARD) | NEWF));                                              /* the guard and the 0.2 features (Guga's dlls have none of them) stay */
    CHECK(strstr(g_feat[FE_ZOOM].why, "gem_conquestui") && strstr(g_feat[FE_TOOLTIP].why, "gem_researchpath") && strstr(g_feat[FE_GLOW].why, "parent"));
    printf("  ok: Guga's dll still active -> our overlapping feature OFF (preview / zoom / highlight+glow+lines / tooltip)\n");

    /* a failed finder switches off only the features that need it */
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    g_ok[FD_HOVER] = 0; on = features_resolve();
    CHECK(on == (BIT(FE_GUARD) | BIT(FE_PREVIEW) | BIT(FE_ZOOM) | BIT(FE_TOOLTIP) | NEWF | BIT(FE_COST)));
    g_ok[FD_HOVER] = 1; g_ok[FD_MOUSE] = 0; on = features_resolve();
    CHECK(on == (((1u << FE_N) - 1) & ~BIT(FE_ZOOM)));
    g_ok[FD_MOUSE] = 1; g_ok[FD_LINETEX] = 0; on = features_resolve();
    CHECK(on == (((1u << FE_N) - 1) & ~BIT(FE_LINETEX)));
    g_ok[FD_LINETEX] = 1; g_ok[FD_LIB] = 0; on = features_resolve();
    CHECK(on == (((1u << FE_N) - 1) & ~(BIT(FE_PREVIEW) | BIT(FE_COST))));            /* the guard does not need it; 0.8: the cost line rides on the preview */
    g_ok[FD_LIB] = 1;
    /* 0.2: each new feature hangs on its own finder units only */
    g_ok[FD_ANYOF] = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_ANYOF) | BIT(FE_MARKS)))); g_ok[FD_ANYOF] = 1;   /* the marks feed the any-of rule */
    g_ok[FD_ARMY] = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_ANYOF) | BIT(FE_TABS) | BIT(FE_BG) | NEW3 | BIT(FE_DOCS)))); g_ok[FD_ARMY] = 1;
    g_ok[FD_BUTTON] = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_TABS) | BIT(FE_TOGGLE) | BIT(FE_TABMARK) | BIT(FE_SECLABELS) | BIT(FE_DOCS)))); g_ok[FD_BUTTON] = 1;
    g_ok[FD_RESEARCH] = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_TABS) | BIT(FE_TABMARK) | BIT(FE_SECTIONS) | BIT(FE_SECLABELS) | BIT(FE_DOCS)))); g_ok[FD_RESEARCH] = 1;
    /* 0.3: the new finder units */
    g_ok[FD_ROWPARSE] = 0; CHECK(features_resolve() == (ALLF & ~BIT(FE_MARKS))); g_ok[FD_ROWPARSE] = 1;               /* the ini [anyof] list keeps working */
    g_ok[FD_SECTION] = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_SECTIONS) | BIT(FE_SECLABELS)))); g_ok[FD_SECTION] = 1;
    g_ok[FD_SECLABEL] = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_SECLABELS) | BIT(FE_COST)))); g_ok[FD_SECLABEL] = 1;   /* bands without labels; 0.8: the cost line sets its texts the same way */
    /* 0.8 */
    g_ok[FD_COST] = 0; CHECK(features_resolve() == (ALLF & ~BIT(FE_COST))); g_ok[FD_COST] = 1;                         /* the preview keeps working */
    g_feat[FE_COST].want = 0; CHECK(features_resolve() == (ALLF & ~BIT(FE_COST))); g_feat[FE_COST].want = 1;
    g_feat[FE_PREVIEW].want = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_PREVIEW) | BIT(FE_COST)))); g_feat[FE_PREVIEW].want = 1;
    g_feat[FE_TABS].want = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_TABS) | BIT(FE_TABMARK) | BIT(FE_DOCS)))); g_feat[FE_TABS].want = 1;   /* tabs=0: the bands stay; mark + doctrines go */
    g_feat[FE_DOCS].want = 0; CHECK(features_resolve() == (ALLF & ~BIT(FE_DOCS))); g_feat[FE_DOCS].want = 1;                    /* 0.4: doctrines=0 takes nothing else along */
    g_feat[FE_SECTIONS].want = g_feat[FE_SECLABELS].want = 0; CHECK((features_resolve() & (BIT(FE_TABS) | BIT(FE_TABMARK) | BIT(FE_DOCS))) == (BIT(FE_TABS) | BIT(FE_TABMARK) | BIT(FE_DOCS)));
    g_feat[FE_SECTIONS].want = g_feat[FE_SECLABELS].want = 1;                                                                   /* 0.4 default: bands off, tabs + mark + doctrines on */
    g_feat[FE_SECTIONS].want = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_SECTIONS) | BIT(FE_SECLABELS)))); g_feat[FE_SECTIONS].want = 1;
    g_feat[FE_ANYOF].want = 0; CHECK(features_resolve() == (ALLF & ~(BIT(FE_ANYOF) | BIT(FE_MARKS)))); g_feat[FE_ANYOF].want = 1;
    /* any-of with nothing to do installs nothing: no [anyof] name and no file marks */
    g_nAnyLists = 0; anyeff_reset();
    CHECK(anyof_gate(ALLF) == ALLF);                                                    /* armed by the marks */
    g_feat[FE_MARKS].want = 0; CHECK(anyof_gate(ALLF & ~BIT(FE_MARKS)) == (ALLF & ~(BIT(FE_MARKS) | BIT(FE_ANYOF))) && strstr(g_feat[FE_ANYOF].why, "any_of_marks=0"));
    g_feat[FE_MARKS].want = 1; g_feat[FE_ANYOF].why = NULL;
    CHECK(anyof_gate(ALLF & ~BIT(FE_MARKS)) == (ALLF & ~(BIT(FE_MARKS) | BIT(FE_ANYOF))) && strstr(g_feat[FE_ANYOF].why, "can not be read"));
    g_quiet = 1; anyof_add_line("ig=u_x"); g_quiet = 0; g_feat[FE_ANYOF].why = NULL;
    CHECK(anyof_gate(ALLF & ~BIT(FE_MARKS)) == (ALLF & ~BIT(FE_MARKS)) && !g_feat[FE_ANYOF].why);   /* an ini name alone keeps it on */
    g_nAnyLists = 0; anyeff_reset();
    g_ok[FD_PERCENT] = 0; CHECK(features_resolve() == (ALLF & ~BIT(FE_TOGGLE))); g_ok[FD_PERCENT] = 1;
    g_ok[FD_LIBDRAW] = 0; CHECK(features_resolve() == (ALLF & ~BIT(FE_TOGGLE))); g_ok[FD_LIBDRAW] = 1;
    g_ok[FD_HINT] = 0; CHECK((features_resolve() & NEWF) == NEWF); g_ok[FD_HINT] = 1;   /* a stage-1 finder does not take them down */
    g_feat[FE_HIGHLIGHT].want = 0; on = features_resolve();
    CHECK(on == (BIT(FE_GUARD) | BIT(FE_PREVIEW) | BIT(FE_ZOOM) | BIT(FE_TOOLTIP) | NEWF | BIT(FE_COST)));  /* ini highlight=0 takes glow / lines along */
    /* every slot's features are known features and every feature with hooks has a lifetime hook */
    for (int i = 0; i < N_HOOKS; i++) CHECK(g_hooks[i].feats && !(g_hooks[i].feats >> FE_N));
    printf("  ok: a failed finder disables only the features that need it (stage 1, the six 0.2 finder units, the three 0.3 units); any-of with no name and no marks = off\n");

    uint32_t col = 0;
    CHECK(parse_color("FFFFFFFF", &col) && col == 0xFFFFFFFF);
    CHECK(parse_color("#FF8000", &col) && col == 0xFFFF8000);
    CHECK(parse_color("0x80FF8000", &col) && col == 0x80FF8000);
    CHECK(!parse_color("red", &col) && !parse_color("", &col) && !parse_color("123456789", &col));
    CHECK(more_ok(", +%d more") && !more_ok("more") && !more_ok("%s") && !more_ok("%d %d") && !more_ok("%d%%"));
    char t[32]; strcpy(t, "\\nA\\sB\\x"); unescape(t); CHECK(!strcmp(t, "\nA B\\x"));
    CHECK(clampi(500, 20, 100) == 100 && clampi(-3, 20, 100) == 20);
    printf("  ok: line_color / tooltip_more / escapes\n");
}

/* ==================================================================================== */
/* finders on the real exe                                                              */
/* ==================================================================================== */
typedef struct { const char *name; unsigned long long v; } Ref;
static const Ref g_ref1069[] = {   /* call_to_arms.exe 1.069, PE timestamp 6AFC6D57 (the port spec's tables) */
    { "vtable ResearchTree", 0x1029E10 }, { "vtable ResearchIcon", 0x1029828 }, { "vtable ResearchLine", 0x1029B50 },
    { "vtable MultiplayerLibrary", 0x103D798 }, { "vtable DynamicCampaignView", 0x102F6E0 }, { "vtable ScrollPane", 0x106FD90 },
    { "vtable ScrollPaneLayout", 0x1070028 }, { "vtable eDialog", 0x112A658 }, { "vtable eFXAnimator", 0x102A0C0 },
    { "eDialog::InvalidateLayout", 0xAC24E0 }, { "eDialog::OnVisibilityChanged", 0xAC2510 }, { "eDialog::AddChild", 0xABDC70 },
    { "eDialog::FindChild", 0xABD890 }, { "eDialog::MarkForUpdate", 0xABD730 }, { "eDialog::Draw", 0xAC0DF0 },
    { "ResearchTree::Close", 0xE1160 }, { "ResearchTree::Notify", 0xE1280 }, { "ResearchTree::Bind", 0xDFD60 },
    { "ResearchTree::dtor", 0xE3E90 }, { "ResearchTree::LayoutInit", 0xE06D0 },
    { "ResearchIcon::IsDisabled", 0xDF280 }, { "ResearchIcon::StateMap", 0xDF530 },
    { "Research::GetState", 0xDD3D0 }, { "GetState call site (read only)", 0xE0C55 },
    { "MultiplayerLibrary::Start", 0x181230 }, { "MultiplayerLibrary::ShowTemplate", 0x180730 }, { "MultiplayerLibrary::Clear", 0x181260 },
    { "MultiplayerLibrary::SetContext", 0x181F50 }, { "ShowTemplate caller", 0x112A44 }, { "MultiplayerLibrary::OnEvent", 0x28AE10 },
    { "eDialog::OnEvent", 0xAC38E0 }, { "Tag(std::string)", 0x564F30 }, { "ConfigLookup(Tag)", 0xD50D20 }, { "Tag::~Tag", 0x565010 },
    { "ResearchIcon::SetChecked", 0x1946F0 }, { "eDialog::OnPositionChanged", 0xAC0BD0 }, { "eDialog::SetSize", 0xAC0CD0 },
    { "eDialog::SetPreferredSize", 0xABD710 }, { "eDialog::GetMinSize", 0xD3F30 }, { "eDialog::GetMaxSize", 0xD3F20 },
    { "ResearchLine::Setup", 0xDF550 }, { "LineSetup call site", 0xE0F9A }, { "ScrollPane::GetScroll", 0x309A60 },
    { "ScrollPane::SetScroll", 0x3099D0 }, { "ScrollPane::OnMouseWheel", 0x309AA0 }, { "ScrollPaneLayout::Arrange", 0x309E80 },
    { "tree drag code", 0xE12C5 }, { "GUI::MousePosition", 0xA98A50 }, { "eDialog::ToLocal", 0xABCD80 }, { "mouse position global", 0x1575868 },
    { "ResearchIcon::LockedHint", 0xDF2A0 }, { "ResearchIcon::Refresh", 0x194CB0 }, { "Localization::Text", 0x506DF0 },
    { "operator delete", 0xDA1E38 }, { "std::string::assign", 0xA6400 }, { "GetUnitName", 0xD4FFC0 }, { "Localize(std::string)", 0x485D90 },
    { "label SetDescription", 0x194820 }, { "hovered dialog global", 0x15CA950 }, { "eDialog::SetActive", 0xED4F0 },
    { "FxHolder::Entry", 0xAC6190 }, { "eFXAnimator::SetColorAlpha", 0x64DAB0 }, { "Sprite::Draw", 0x64B2A0 },
    { "ResourcePath::ctor", 0x686CD0 }, { "ResourcePath::Normalize", 0x6874C0 }, { "ResourcePath::dtor", 0x686D30 },
    { "Sprite::Load", 0x6497F0 }, { "Material::StateBits", 0x6533B0 }, { "Material::SetState", 0x6544C0 }, { "Sprite::Finalize", 0x649EB0 },
    { "dlg.parent", 0xF0 }, { "dlg.children", 0xD8 }, { "dlg.name", 0x58 }, { "dlg.pos", 0x98 }, { "dlg.size", 0xA0 }, { "dlg.pref", 0x120 },
    { "dlg.min", 0x128 }, { "dlg.max", 0x130 }, { "tree.owner", 0x1E8 }, { "tree.unitsContainer", 0x230 }, { "tree.linesContainer", 0x220 },
    { "tree.scrollPane", 0x210 }, { "tree.iconMap", 0x1D8 }, { "icon.node", 0x2E0 }, { "icon.state", 0x2E8 }, { "icon.state(GetState)", 0x2E8 },
    { "node.value", 0x40 }, { "node.key", 0x20 }, { "node.prereq.begin", 0x60 }, { "value.prereq", 0x20 },
    { "lib.engine", 0x280 }, { "lib.shown", 0x310 }, { "lib.ready", 0x298 }, { "lib.ready(OnEvent)", 0x298 }, { "lib.context", 0x2A0 },
    { "view.inspector", 0x1D0 }, { "lib.event0", 0x46A }, { "lib.event.unload", 0xFB8 }, { "lib.event.tick", 0xFD4 }, { "lib.event.ready", 0x101F },
    { "line.iconA", 0x1A0 }, { "line.iconB", 0x1A8 }, { "line.fx", 0x148 }, { "anim.color", 0x60 }, { "sprite.animator", 0xF0 },
    { "sprite.built", 0x14 }, { "sprite.material", 0x48 }, { "sprite load flags", 0x11 }, { "material state", 0x40000 },
    { "line texture name length", 52 }, { "loc prefix length", 28 },
    /* 0.2 (SPEC newfeat + own disassembly of 1.069) */
    { "ResearchTree::PrereqsMet", 0xE2480 }, { "ResearchTree::CanResearchNow", 0xE2210 }, { "ResearchIcon::IsTicked", 0x194BE0 },
    { "Research::Afford", 0xE4DF0 }, { "Research::GetRequirements", 0xDD7B0 }, { "Research singleton getter", 0xE4020 },
    { "tree.iconMap(PrereqsMet)", 0x1D8 }, { "icon.tickBox", 0x1C8 }, { "tickBox.ticked", 0x178 }, { "icon.cost", 0x2BC }, { "icon.resources", 0x2CC },
    { "PrereqsMet call sites", 6 }, { "CanResearchNow call sites", 1 },
    { "campaign view research buy", 0x112554 }, { "research load call site", 0x431FEC }, { "Research::Load", 0xDC980 },
    { "research file name reference", 0xDC9CE },
    { "view.session", 0x1D8 }, { "session.army", 0xA0 }, { "name.string", 0x40 },
    { "vtable eFrameButton", 0x10396B8 }, { "eDialog::AddNotifyMapping", 0xAC2C50 }, { "eFrameButton::SetText", 0x16DAA0 },
    { "Localization::Entry", 0x485CD0 }, { "Localization::Text(buttons)", 0x506DF0 },
    { "dlg.notifyList", 0xC8 }, { "button.frameFlag", 0x180 }, { "button.text", 0x78 }, { "tree Bind button bindings", 2 },
    { "Research singleton getter(LayoutInit)", 0xE4020 }, { "research singleton", 0x1551730 }, { "Research::IconGap", 0xDDA00 }, { "research.iconGap", 8 },
    { "vtable ePercentPanel", 0x1075848 }, { "vtable ePercentLayout", 0x1080808 }, { "ePercentPanel::LayoutInit", 0x266680 },
    { "ePercentLayout::Arrange", 0x37B500 }, { "ePercentLayout arrange worker", 0x37B820 },
    { "panel.layout", 0x110 }, { "percentLayout.map", 0x18 }, { "percentNode.child", 0x20 }, { "percentNode.share", 0x30 },
    { "library min size is the dialog field", 1 },
    { "MultiplayerLibrary::Draw", 0x289960 }, { "lib.ready(Draw)", 0x298 }, { "lib.busyWidget(Draw)", 0x248 },
    /* 0.3 (own disassembly of 1.069; designs A and B) */
    { "Research row parser", 0xDE440 }, { "row parser \"requires\" read", 0x5E }, { "Reader::ReadString", 0x67F3A0 }, { "Reader::NextToken", 0x680F10 },
    { "Lexer::Next", 0x67D2C0 }, { "Lexer::ctor", 0x67CD80 }, { "reader.lexerStack", 0x18 }, { "reader.lexerStackEnd", 0x20 },
    { "lexer.cursor", 0x40 }, { "lexer.text", 0x98 }, { "lexer.fileName", 0xC0 },
    { "vtable ePictureDialog", 0x10279B0 }, { "vtable ePanel", 0x10597B8 }, { "eDialog::DialogAt", 0xABCAF0 }, { "ePanel::LayoutInit", 0x266680 },
    { "dlg.hitFlags", 0x4C }, { "panel.layout(ePanel)", 0x110 },
    { "vtable eStaticText", 0x105E568 }, { "eStaticText::SetText", 0xD4240 }, { "eDialog::GetPreferredSize", 0xABD600 }, { "staticText.text", 0x78 },
    { "eDialog::LayoutInit", 0xABC660 }, { "dlg.textStyle", 0x100 },          /* fix round of Dec 12 2026: own disassembly (eDialog vtable slot 19) */
    /* 0.8 (own disassembly of 1.069: GetCost, the cost / cp keyword parser exe+0xD4F450, the unit totals exe+0xD4FC40, the buy card ctor exe+0xEED10) */
    { "eUnit::GetCost", 0xD50820 }, { "unit.cost", 0x910 }, { "unit CP read (buy card ctor)", 0xEEE43 }, { "unit.cpTotal", 0x3C0 },
};
#define N_REF ((int)(sizeof g_ref1069 / sizeof g_ref1069[0]))

static void *foreign_hook(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; return NULL; }   /* "another dll's hook" */

static int poke(void **vt, int slot, void *v)
{
    DWORD old;
    if (!VirtualProtect(vt + slot, 8, PAGE_READWRITE, &old)) return 0;
    vt[slot] = v;
    VirtualProtect(vt + slot, 8, old, &old);
    return 1;
}

static unsigned long long found_v(const char *name)
{
    for (int i = 0; i < g_nFound; i++) if (!strcmp(g_found[i].name, name)) return g_found[i].v;
    return 0;
}
static void wr8(uint8_t *at, const uint8_t *src)
{
    DWORD prot;
    if (VirtualProtect(at, 8, PAGE_EXECUTE_READWRITE, &prot)) { memcpy(at, src, 8); VirtualProtect(at, 8, prot, &prot); }
}
static uint8_t mut(uint8_t *at, uint8_t v)                           /* one byte of the mapped image; returns what was there */
{
    DWORD prot; uint8_t was = *at;
    if (VirtualProtect(at, 1, PAGE_EXECUTE_READWRITE, &prot)) { *at = v; VirtualProtect(at, 1, prot, &prot); }
    return was;
}
/* the finders with one thing wrong: only unit `fd` fails and exactly the features `off` go off */
static int only_fails(int fd, unsigned off, const char *what)
{
    g_quiet = 1; find_all(); g_quiet = 0;
    int only = !g_ok[fd];
    for (int d = 0; d < FD_N; d++) if (d != fd && !g_ok[d]) only = 0;
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    unsigned all = (1u << FE_N) - 1, on = features_resolve();
    int ok = only && on == (all & ~off);
    printf("    %-58s only \"%s\" fails, features off 0x%X: %s\n", what, g_finders[fd].name, all & ~on, ok ? "yes" : "NO");
    return ok;
}

static int finder_test(const char *path, int expectNone)
{
    HMODULE m = LoadLibraryExA(path, NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\nFAIL\n", path, GetLastError()); return 1; }
    const char *bn = strrchr(path, '\\'); bn = bn ? bn + 1 : path;
    wchar_t wbn[128]; MultiByteToWideChar(CP_ACP, 0, bn, -1, wbn, 128);
    if (!get_sections((uint8_t *)m)) { printf("%s: not a PE I understand\nFAIL\n", path); return 1; }
    printf("== %s (timestamp %08X, mapped at %p) ==\n", bn, g_timestamp, (void *)m);
    int found = find_all();
    if (expectNone) {
        int kind = exe_kind(wbn), bad = 0;
        printf("  exe name gate: %s\n", kind == EXE_EDITOR ? "editor -> one log line, nothing patched" : kind == EXE_SERVER ? "server -> one log line, nothing patched" : "NOT REFUSED");
        printf("  research tree classes: %s\n", found ? "PRESENT" : "none (tree / icon RTTI missing): the finders stop before any signature scan");
        if (kind != EXE_EDITOR && kind != EXE_SERVER) bad = 1;
        if (found) bad = 1;
        printf(bad ? "FAIL: this exe is not refused cleanly\n" : "OK: refused cleanly (inert)\n");
        return bad;
    }
    if (!found) { printf("FAIL: no research tree classes\n"); return 1; }
    int bad = 0, is1069 = g_timestamp == 0x6AFC6D57;
    printf("  finder units:\n");
    for (int d = 0; d < FD_N; d++) { printf("    %-30s %s\n", g_finders[d].name, g_ok[d] ? "ok" : "FAILED"); if (!g_ok[d]) bad++; }
    printf("  found (%d values)%s:\n", g_nFound, is1069 ? ", checked against the 1.069 reference" : " - unknown game build, NOT checked against a reference");
    for (int i = 0; i < g_nFound; i++) {
        const Ref *r = NULL;
        for (int k = 0; k < N_REF; k++) if (!strcmp(g_ref1069[k].name, g_found[i].name)) r = &g_ref1069[k];
        const char *verdict = !is1069 ? "" : !r ? "(no reference)" : r->v == g_found[i].v ? "= spec" : "MISMATCH";
        if (is1069 && r && r->v != g_found[i].v) bad++;
        printf(g_found[i].isRva ? "    %-34s exe+0x%-8llX %s\n" : "    %-34s 0x%-12llX %s\n", g_found[i].name, g_found[i].v, verdict);
    }
    if (is1069) for (int k = 0; k < N_REF; k++) {
        int have = 0;
        for (int i = 0; i < g_nFound; i++) if (!strcmp(g_ref1069[k].name, g_found[i].name)) have = 1;
        if (!have) { printf("    MISSING: %s\n", g_ref1069[k].name); bad++; }
    }
    printf("  texts: loc prefix \"%s\", vanilla line texture \"%s\"\n", g_locPrefix, g_lineTexVanilla);
    if (strcmp(g_locPrefix, "main_menu2/dynamic_campaign/") || strcmp(g_lineTexVanilla, "/interface/pages/main/dynamic_campaign/progress_line")) { printf("  FAIL: texts\n"); bad++; }
    for (int i = 0; i < g_nFound; i++) if (!strcmp(g_found[i].name, "locked hint key")) {
        const char *k = (const char *)(g_base + g_found[i].v);
        printf("  locked hint key: \"%s\"\n", k);
        if (is1069 && strcmp(k, "main_menu2/dynamic_campaign/noAdjacent")) { printf("  FAIL: hint key\n"); bad++; }
    }
    int eng = 0; for (int i = 0; i < g_nSlotNotes; i++) eng += g_slotNotes[i].state == SLOT_ENGINE;
    printf("  vtable slots compared with the signature matches: %d, all holding the engine function: %s\n", g_nSlotNotes, eng == g_nSlotNotes ? "yes" : "NO");
    if (eng != g_nSlotNotes) bad++;
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    unsigned on = features_resolve();
    printf("  features that would be ON: 0x%X of 0x%X\n", on, (1u << FE_N) - 1);
    if (on != (1u << FE_N) - 1) bad++;

    /* ---- pass 2: the slots we hook (and icon[59]) already swapped by "another dll" ---- */
    static Found first[sizeof g_found / sizeof g_found[0]]; int nFirst = g_nFound; memcpy(first, g_found, sizeof first);
    struct { void **vt; int slot; void *save; } pk[] = {
        { V_TREE, SL_DTOR, 0 }, { V_TREE, SL_LAYOUTINIT, 0 }, { V_TREE, SL_DRAW, 0 }, { V_TREE, SL_NOTIFY, 0 }, { V_TREE, SL_CLOSE, 0 }, { V_TREE, SL_BIND, 0 },
        { V_ICON, SL_ICON_DISABLED, 0 }, { V_ICON, SL_ICON_HINT, 0 }, { V_ICON, SL_ICON_STATEMAP, 0 }, { V_ICON, SL_REFRESH, 0 },
        { V_LIB, SL_ONEVENT, 0 }, { V_PANE, SL_WHEEL, 0 }, { V_PANELAYOUT, SL_LM_ARRANGE, 0 },
        { V_LIB, SL_DRAW, 0 },                                   /* 0.2 (kept last: pk[11] is used by index below) */
    };
    int npk = (int)(sizeof pk / sizeof pk[0]);
    for (int i = 0; i < npk; i++) { pk[i].save = pk[i].vt[pk[i].slot]; if (!poke(pk[i].vt, pk[i].slot, (void *)foreign_hook)) { printf("  FAIL: cannot write the mapped vtable\n"); return 1; } }
    g_quiet = 1; found = find_all(); g_quiet = 0;
    int same = found && nFirst == g_nFound, allok = 1, foreign = 0;
    for (int i = 0; same && i < g_nFound; i++) same = !strcmp(first[i].name, g_found[i].name) && first[i].v == g_found[i].v;
    for (int d = 0; d < FD_N; d++) allok &= g_ok[d];
    for (int i = 0; i < g_nSlotNotes; i++) foreign += g_slotNotes[i].state == SLOT_FOREIGN;
    printf("  pre-hooked pass (%d slots swapped by a foreign pointer before the finders ran): every unit ok: %s, same %d values: %s, slots seen as foreign: %d\n",
           npk, allok ? "yes" : "NO", g_nFound, same ? "yes" : "NO", foreign);
    if (!allok || !same || foreign != npk) bad++;

    /* ---- pass 3: install the hooks into the mapped vtables: engine slots and foreign slots are chained ---- */
    for (int i = 0; i < npk; i++) if (pk[i].vt != V_LIB) poke(pk[i].vt, pk[i].slot, pk[i].save);   /* only library[1] stays "ConquestUI's" */
    for (int i = 0; i < N_HOOKS; i++) { g_hooks[i].installed = 0; *g_hooks[i].orig = NULL; }
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    unsigned act = install_hooks(features_resolve());
    int hooksOk = act == (1u << FE_N) - 1;
    for (int i = 0; i < N_HOOKS; i++) {
        HookSlot *h = &g_hooks[i]; void **vt = *h->vt;
        void *expectOrig = vt == V_LIB ? (void *)foreign_hook : (void *)*h->engine;
        if (!h->installed || vt[h->slot] != h->hook || (void *)*h->orig != expectOrig) { printf("  FAIL: hook %s not installed / not chained as expected\n", h->name); hooksOk = 0; }
    }
    printf("  hook install on the mapped vtables: %d slots swapped, originals = the engine functions (library[1] and library[30] = the foreign hook): %s\n", N_HOOKS, hooksOk ? "yes" : "NO");
    if (!hooksOk) bad++;
    /* a slot that holds OTHER engine code is refused, and only the features that need it go off */
    for (int i = 0; i < N_HOOKS; i++) { poke(*g_hooks[i].vt, g_hooks[i].slot, (void *)*g_hooks[i].orig); g_hooks[i].installed = 0; }
    poke(V_PANE, SL_WHEEL, (void *)E_TREE_CLOSE);
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    g_quiet = 1; act = install_hooks(features_resolve()); g_quiet = 0;
    int refused = act == (((1u << FE_N) - 1) & ~BIT(FE_ZOOM)) && V_PANE[SL_WHEEL] == (void *)E_TREE_CLOSE;
    printf("  a slot holding other engine code is refused, only the zoom goes off: %s\n", refused ? "yes" : "NO");
    if (!refused) bad++;
    for (int i = 0; i < N_HOOKS; i++) if (g_hooks[i].installed) { poke(*g_hooks[i].vt, g_hooks[i].slot, (void *)*g_hooks[i].orig); g_hooks[i].installed = 0; }
    for (int i = 0; i < npk; i++) poke(pk[i].vt, pk[i].slot, pk[i].save);
    /* and the finder-level version of the same: fd_scroll fails, the rest stands */
    poke(V_PANE, SL_WHEEL, (void *)E_TREE_CLOSE);
    g_quiet = 1; find_all(); g_quiet = 0;
    int only = !g_ok[FD_SCROLL];
    for (int d = 0; d < FD_N; d++) if (d != FD_SCROLL && !g_ok[d]) only = 0;
    poke(V_PANE, SL_WHEEL, pk[11].save);
    printf("  finders with that slot wrong: only \"%s\" fails: %s\n", g_finders[FD_SCROLL].name, only ? "yes" : "NO");
    if (!only) bad++;

    /* ---- the research load call already repointed by "another dll" (gem_campaignlink loads before us and rewrites
       exactly this rel32 to a page outside the exe) ---- */
    {
        uint8_t *site = NULL; DWORD old;
        for (int i = 0; i < nFirst; i++) if (!strcmp(first[i].name, "research load call site")) site = g_base + first[i].v;
        if (!site || !VirtualProtect(site + 19, 4, PAGE_EXECUTE_READWRITE, &old)) { printf("  FAIL: cannot write the mapped research load call\n"); return 1; }
        int32_t saveRel; memcpy(&saveRel, site + 19, 4);
        int32_t rel = (int32_t)((g_base - 0x10000) - (site + 23)); memcpy(site + 19, &rel, 4);          /* below the image */
        g_quiet = 1; found = find_all(); g_quiet = 0;
        int rsame = found && nFirst == g_nFound, rok = 1;
        for (int i = 0; rsame && i < g_nFound; i++) rsame = !strcmp(first[i].name, g_found[i].name) && first[i].v == g_found[i].v;
        for (int d = 0; d < FD_N; d++) rok &= g_ok[d];
        for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
        unsigned ron = features_resolve();
        printf("  research load call exe+0x%llX repointed outside the exe before the finders ran (as gem_campaignlink does): every unit ok: %s, same %d values: %s, features 0x%X\n",
               EXE_OFF(site) + 18, rok ? "yes" : "NO", g_nFound, rsame ? "yes" : "NO", ron);
        if (!rok || !rsame || ron != (1u << FE_N) - 1) bad++;
        /* repointed to OTHER engine code: not our call site any more, only that unit fails */
        rel = (int32_t)(E_TREE_CLOSE - (site + 23)); memcpy(site + 19, &rel, 4);
        g_quiet = 1; find_all(); g_quiet = 0;
        int aonly = !g_ok[FD_ARMY];
        for (int d = 0; d < FD_N; d++) if (d != FD_ARMY && !g_ok[d]) aonly = 0;
        printf("  that call pointing at other engine code: only \"%s\" fails: %s\n", g_finders[FD_ARMY].name, aonly ? "yes" : "NO");
        if (!aonly) bad++;
        memcpy(site + 19, &saveRel, 4); VirtualProtect(site + 19, 4, old, &old);
        g_quiet = 1; find_all(); g_quiet = 0;
        for (int d = 0; d < FD_N; d++) if (!g_ok[d]) { printf("  FAIL: finders after the restore\n"); bad++; break; }
    }

    /* ---- 0.2: Research::Afford is a leaf (four float compares): the real one is called ---- */
    {
        static const struct { float have[4], cost[4]; int want; } af[] = {
            { { 100, 0, 0, 0 }, { 10, 0, 0, 0 }, 1 }, { { 100, 0, 0, 0 }, { 100, 0, 0, 0 }, 1 }, { { 100, 0, 0, 0 }, { 100.5f, 0, 0, 0 }, 0 },
            { { 5, 5, 5, 5 }, { 5, 5, 5, 6 }, 0 }, { { 5, 5, 5, 5 }, { 5, 5, 6, 5 }, 0 }, { { 5, 5, 5, 5 }, { 5, 6, 5, 5 }, 0 }, { { 5, 5, 5, 5 }, { 6, 5, 5, 5 }, 0 },
            { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 1 }, { { 1, 2, 3, 4 }, { 1, 2, 3, 4 }, 1 }, { { 9, 9, 9, 9 }, { 1, 2, 3, 4 }, 1 },
        };
        int afOk = g_ok[FD_ANYOF] && g_afford != NULL, nAf = (int)(sizeof af / sizeof af[0]);
        for (int i = 0; afOk && i < nAf; i++) afOk = (g_afford(af[i].have, af[i].cost) != 0) == af[i].want && af_afford(af[i].have, af[i].cost) == af[i].want;
        float nanHave[4] = { nanf(""), 0, 0, 0 }, zero[4] = { 0, 0, 0, 0 };
        if (afOk) afOk = !g_afford(nanHave, zero) && !af_afford(nanHave, zero);
        printf("  Research::Afford(resources, cost) called on %d cases + NaN: resources >= cost for all four values: %s\n", nAf, afOk ? "yes" : "NO");
        if (!afOk) bad++;
    }

    /* ---- 0.2: the any-of entry hooks, on the mapped image ---- */
    if (g_ok[FD_ANYOF] && g_ok[FD_ARMY]) {
        uint8_t *pm = E_PREREQS_MET, *cr = E_CAN_RESEARCH, save1[8], save2[8];
        memcpy(save1, pm, 8); memcpy(save2, cr, 8);
        g_quiet = 1; const char *err = ao_install(); g_quiet = 0;
        int pOk = !err && g_aoPage && pm[0] == 0xE9 && rel32_target(pm, 1, 5) == g_aoPage + PG_PM && cr[0] == 0xE9 && rel32_target(cr, 1, 5) == g_aoPage + PG_CR &&
                  !memcmp(pm + 5, save1 + 5, 3) && !memcmp(cr + 5, save2 + 5, 3);
        if (pOk) {
            const uint8_t *t1 = g_aoPage + PG_PM_TRAMP, *t2 = g_aoPage + PG_CR_TRAMP; void *d1, *d2, *h1, *h2;
            memcpy(&d1, t1 + 11, 8); memcpy(&d2, t2 + 11, 8); memcpy(&h1, g_aoPage + PG_PM + 6, 8); memcpy(&h2, g_aoPage + PG_CR + 6, 8);
            pOk = !memcmp(t1, AO_FIRST, 5) && t1[5] == 0xFF && t1[6] == 0x25 && !rd32(t1 + 7) && d1 == (void *)(pm + 5) &&
                  !memcmp(t2, AO_FIRST, 5) && t2[5] == 0xFF && t2[6] == 0x25 && !rd32(t2 + 7) && d2 == (void *)(cr + 5) &&
                  h1 == (void *)hk_prereqs_met && h2 == (void *)hk_can_research && (void *)o_prereqsMet == (void *)t1 && (void *)o_canResearch == (void *)t2;
        }
        printf("  any-of entry hooks on the mapped image: PrereqsMet exe+0x%llX and CanResearchNow exe+0x%llX start with jmp -> thunk page %p; trampolines = mov [rsp+8],rbx + jmp entry+5: %s%s%s\n",
               EXE_OFF(pm), EXE_OFF(cr), (void *)g_aoPage, pOk ? "yes" : "NO", err ? " - " : "", err ? err : "");
        if (!pOk) bad++;
        g_quiet = 1; const char *again = ao_install(); g_quiet = 0;
        int refusedAgain = again != NULL && pm[0] == 0xE9 && rel32_target(pm, 1, 5) == g_aoPage + PG_PM;
        printf("  a second patch of the same entries is refused (first bytes are no longer the engine's): %s (%s)\n", refusedAgain ? "yes" : "NO", again ? again : "-");
        if (!refusedAgain) bad++;
        /* a real call THROUGH the patched engine entries, for a listed fake icon (answered here, the engine code is not run) */
        if (pOk && is1069 && !bad) {
            int v = g_verbose; g_verbose = 0; g_quiet = 1; g_nAnyLists = 0; anyof_add_line("ig=u_any"); anyeff_reset(); g_quiet = 0;
            uint8_t *tree = calloc(1, 0x400), *view = calloc(1, 0x400), *units = calloc(1, 0x400);
            static FakeIcon fi[2]; const char *none[] = { 0 }, *p_p[] = { "u_p" }; uint8_t *ic[2];
            ic[0] = mk_icon(&fi[0], units, "u_p", ST_RESEARCHED, 1, none, 0); ic[1] = mk_icon(&fi[1], units, "u_any", ST_LOCKED, 1, p_p, 1);
            VT(tree) = V_TREE; VT(view) = V_VIEW; VT(ic[0]) = V_ICON; VT(ic[1]) = V_ICON;
            PTR(tree, F_OWNER) = view; set_army(view, "ig"); mk_icon_map(tree, ic, 2); a_cost(ic[1], 10);
            g_on[FE_ANYOF] = 1; ao_unbind();
            PredFn epm = (PredFn)(void *)pm, ecr = (PredFn)(void *)cr;
            int c1 = epm(tree, ic[1]) == 1 && ecr(tree, ic[1]) == 1;                       /* prerequisite researched, affordable */
            U32(ic[0], F_STATE) = ST_LOCKED;
            int c2 = epm(tree, ic[1]) == 0 && ecr(tree, ic[1]) == 0;
            U32(ic[0], F_STATE) = ST_RESEARCHED; a_cost(ic[1], 500);
            int c3 = epm(tree, ic[1]) == 1 && ecr(tree, ic[1]) == 0;                       /* not affordable (the real Afford) */
            g_on[FE_ANYOF] = 0; ao_unbind(); g_nAnyLists = 0; anyeff_reset(); g_verbose = v;
            printf("  calls through the patched entries (listed icon: prerequisite researched 1/1, locked 0/0, too expensive 1/0): %s\n", c1 && c2 && c3 ? "yes" : "NO");
            if (!(c1 && c2 && c3)) bad++;
        }
        /* put the engine's bytes back and release the page: the image is as loaded again */
        DWORD prot; int restored = 0;
        if (VirtualProtect(pm, 8, PAGE_EXECUTE_READWRITE, &prot)) { memcpy(pm, save1, 8); VirtualProtect(pm, 8, prot, &prot); restored++; }
        if (VirtualProtect(cr, 8, PAGE_EXECUTE_READWRITE, &prot)) { memcpy(cr, save2, 8); VirtualProtect(cr, 8, prot, &prot); restored++; }
        if (g_aoPage) { VirtualFree(g_aoPage, 0, MEM_RELEASE); g_aoPage = NULL; }
        g_quiet = 1; find_all(); g_quiet = 0;
        int back = restored == 2;
        for (int d = 0; d < FD_N; d++) back &= g_ok[d];
        printf("  entries restored, every finder unit ok again: %s\n", back ? "yes" : "NO");
        if (!back) bad++;
    } else { printf("  FAIL: any-of entry hook pass skipped (finder failed)\n"); bad++; }

    /* ---- 0.3: the row parser entry hook, the lazy predicate hooks, the install policy - all on the mapped image ---- */
    if (g_ok[FD_ROWPARSE] && g_ok[FD_ANYOF] && g_ok[FD_ARMY]) {
        uint8_t *rp = E_ROW_PARSE, *pm = E_PREREQS_MET, *cr = E_CAN_RESEARCH, s0[8], s1[8], s2[8];
        memcpy(s0, rp, 8); memcpy(s1, pm, 8); memcpy(s2, cr, 8);
#define ENTRIES_BACK() do { wr8(rp, s0); wr8(pm, s1); wr8(cr, s2); \
            if (g_aoPage) { VirtualFree(g_aoPage, 0, MEM_RELEASE); g_aoPage = NULL; } \
            if (g_rpPage) { VirtualFree(g_rpPage, 0, MEM_RELEASE); g_rpPage = NULL; } o_rowParse = NULL; } while (0)
        g_quiet = 1; const char *err = rp_install(); g_quiet = 0;
        int rOk = !err && g_rpPage && rp[0] == 0xE9 && rel32_target(rp, 1, 5) == g_rpPage + RP_THUNK && !memcmp(rp + 5, s0 + 5, 3);
        if (rOk) {
            const uint8_t *t = g_rpPage + RP_TRAMP; void *d, *h; memcpy(&d, t + 11, 8); memcpy(&h, g_rpPage + RP_THUNK + 6, 8);
            rOk = !memcmp(t, RP_FIRST, 5) && !memcmp(t, s0, 5) && t[5] == 0xFF && t[6] == 0x25 && !rd32(t + 7) && d == (void *)(rp + 5) &&
                  h == (void *)hk_row_parse && (void *)o_rowParse == (void *)t;
        }
        printf("  row parser entry hook on the mapped image: exe+0x%llX starts with jmp -> thunk page %p; trampoline = mov [rsp+10],dl + push rbp + jmp entry+5: %s%s%s\n",
               EXE_OFF(rp), (void *)g_rpPage, rOk ? "yes" : "NO", err ? " - " : "", err ? err : "");
        if (!rOk) bad++;
        g_quiet = 1; const char *again = rp_install(); g_quiet = 0;
        int refusedAgain = again != NULL && rOk && rp[0] == 0xE9 && rel32_target(rp, 1, 5) == g_rpPage + RP_THUNK;
        printf("  a second patch of that entry is refused (first bytes are no longer the engine's): %s (%s)\n", refusedAgain ? "yes" : "NO", again ? again : "-");
        if (!refusedAgain) bad++;
        if (rOk && is1069 && !bad) {
            /* calls THROUGH the patched engine entry with a fake reader. The trampoline is swapped for a stub first: the engine's parser body does not run. */
            int v = g_verbose; g_verbose = 0; g_quiet = 1;
            o_rowParse = rd_stub; rd_entry = (AnyFn)(void *)rp; rd_stubCalls = 0;
            g_nAnyLists = 0; anyeff_reset(); memset(&g_mk, 0, sizeof g_mk); g_aoPage = NULL; g_on[FE_ANYOF] = g_on[FE_MARKS] = 1;
            static const char U0[] = "{\"u_any\" requires \"u_p u_q\" costs 1 position 0 2} ;//2\r\n{\"u_z\" requires \"u_p u_q\" costs 1 position 1 2}\r\n";
            static const char U1[] = "{\"u_any\" requires \"u_p u_q\" costs 1 position 0 2} ;any ;//2\r\n{\"u_z\" requires \"u_p u_q\" costs 1 position 1 2}\r\n";
            static const char U2[] = "{\"u_any\" requires \"u_p u_q\" costs 1 position 0 2} ;//2 ;any\r\n{\"u_z\" requires \"u_p u_q\" costs 1 position 1 2} ;any\r\n";
            static int research; FakeRd r0, r1, r2;
            rd_make(&r0, U0, sizeof U0 - 1, "set/dynamic_campaign/unit_research_ig.set", &research);
            rd_make(&r1, U1, sizeof U1 - 1, "set/dynamic_campaign/unit_research_ig.set", &research);
            rd_make(&r2, U2, sizeof U2 - 1, "set/dynamic_campaign/unit_research_ig.set", &research);
            int n0 = rd_load(&r0);
            int c0 = n0 == 2 && rd_stubCalls == 2 && g_mk.parses == 1 && !memcmp(pm, s1, 8) && !memcmp(cr, s2, 8) && !g_aoPage && !g_mk.lazyTried;
            rd_load(&r1);
            uint8_t *page = g_aoPage;
            int c1 = page && pm[0] == 0xE9 && cr[0] == 0xE9 && rel32_target(pm, 1, 5) == page + PG_PM && rel32_target(cr, 1, 5) == page + PG_CR &&
                     !memcmp(pm + 5, s1 + 5, 3) && !memcmp(cr + 5, s2 + 5, 3) && eff_has("ig", "u_any") && !eff_has("ig", "u_z") && g_on[FE_ANYOF] && g_mk.lazyTried;
            rd_load(&r2);
            int c2 = c1 && g_aoPage == page && rd_stubCalls == 6 && g_mk.parses == 3 && eff_n("ig") == 2;
            int c3 = 0;
            if (c1) {                                                /* the real predicates through their patched entries, for the marked unit */
                uint8_t *tree = calloc(1, 0x400), *view = calloc(1, 0x400), *units = calloc(1, 0x400);
                static FakeIcon fi[3]; const char *none[] = { 0 }, *p_pq[] = { "u_p", "u_q" }; uint8_t *ic[3];
                ic[0] = mk_icon(&fi[0], units, "u_p", ST_RESEARCHED, 1, none, 0); ic[1] = mk_icon(&fi[1], units, "u_q", ST_LOCKED, 1, none, 0);
                ic[2] = mk_icon(&fi[2], units, "u_any", ST_LOCKED, 1, p_pq, 2);
                VT(tree) = V_TREE; VT(view) = V_VIEW; for (int i = 0; i < 3; i++) VT(ic[i]) = V_ICON;
                PTR(tree, F_OWNER) = view; set_army(view, "ig"); mk_icon_map(tree, ic, 3); a_cost(ic[2], 10);
                ao_unbind();
                PredFn epm = (PredFn)(void *)pm, ecr = (PredFn)(void *)cr;
                c3 = epm(tree, ic[2]) == 1 && ecr(tree, ic[2]) == 1;                       /* one of two prerequisites researched */
                U32(ic[0], F_STATE) = ST_LOCKED;
                c3 = c3 && epm(tree, ic[2]) == 0 && ecr(tree, ic[2]) == 0;                 /* none */
                ao_unbind();
            }
            g_on[FE_ANYOF] = g_on[FE_MARKS] = 0; g_nAnyLists = 0; anyeff_reset(); memset(&g_mk, 0, sizeof g_mk); g_verbose = v; g_quiet = 0;
            printf("  calls through the patched row parser entry (fake reader, the engine's parser body not run), no [anyof] name:\n"
                   "    a file without marks: both entries passed on, the predicates' bytes untouched: %s\n"
                   "    the first \";any\" mark entry-hooks PrereqsMet and CanResearchNow (lazy install): %s; a later load does not patch again: %s\n"
                   "    the marked unit through the patched predicates (one of two prerequisites researched 1/1, none 0/0): %s\n",
                   c0 ? "yes" : "NO", c1 ? "yes" : "NO", c2 ? "yes" : "NO", c3 ? "yes" : "NO");
            if (!(c0 && c1 && c2 && c3)) bad++;
        }
        /* the install policy: which entries are patched at dll start */
        static const struct { const char *ini; int marksWant, preRp, prePm; unsigned on; int ao, rpHooked, pmHooked; const char *what; } pol[] = {
            { "ig=u_x", 1, 0, 0, BIT(FE_ANYOF) | BIT(FE_MARKS), 1, 1, 1, "[anyof] names a unit, any_of_marks=1: all three entries hooked at start" },
            { NULL,     1, 0, 0, BIT(FE_ANYOF) | BIT(FE_MARKS), 0, 1, 0, "no [anyof] name (shipped ini): ARMED - row parser hooked, predicates untouched" },
            { NULL,     0, 0, 0, 0,                             0, 0, 0, "no [anyof] name, any_of_marks=0: nothing patched (as 0.2)" },
            { "ig=u_x", 0, 0, 0, BIT(FE_ANYOF),                 1, 0, 1, "[anyof] name, any_of_marks=0: 0.2's two hooks only" },
            { "ig=u_x", 1, 1, 0, BIT(FE_ANYOF),                 1, 0, 1, "row parser entry already patched by another dll: marks OFF, the ini list still ON" },
            { NULL,     1, 1, 0, 0,                             0, 0, 0, "the same with no [anyof] name: any-of off, nothing patched" },
            { "ig=u_x", 1, 0, 1, 0,                             0, 0, 0, "a predicate entry already patched: any-of and marks off, row parser untouched" },
        };
        printf("  install policy (entry hooks at dll start):\n");
        for (size_t k = 0; k < sizeof pol / sizeof pol[0]; k++) {
            ENTRIES_BACK();
            g_quiet = 1; g_nAnyLists = 0; if (pol[k].ini) anyof_add_line(pol[k].ini); anyeff_reset();
            for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
            g_feat[FE_MARKS].want = pol[k].marksWant;
            unsigned active = features_resolve();
            if (pol[k].preRp) mut(rp, 0xE9);
            if (pol[k].prePm) mut(pm, 0xE9);
            int ao = -1; unsigned act = install_entry_hooks(active, &ao);
            g_quiet = 0;
            int rpH = g_rpPage && rp[0] == 0xE9 && rel32_target(rp, 1, 5) == g_rpPage + RP_THUNK;
            int pmH = g_aoPage && pm[0] == 0xE9 && rel32_target(pm, 1, 5) == g_aoPage + PG_PM && cr[0] == 0xE9 && rel32_target(cr, 1, 5) == g_aoPage + PG_CR;
            int rpSame = !memcmp(rp + 1, s0 + 1, 7) && (pol[k].preRp ? rp[0] == 0xE9 : rp[0] == s0[0]);
            int pmSame = !memcmp(pm + 1, s1 + 1, 7) && (pol[k].prePm ? pm[0] == 0xE9 : pm[0] == s1[0]) && !memcmp(cr, s2, 8);
            int ok = (act & (BIT(FE_ANYOF) | BIT(FE_MARKS))) == pol[k].on && ao == pol[k].ao && rpH == pol[k].rpHooked && pmH == pol[k].pmHooked &&
                     (pol[k].rpHooked || rpSame) && (pol[k].pmHooked || pmSame) && ((act ^ active) & ~(BIT(FE_ANYOF) | BIT(FE_MARKS))) == 0;
            printf("    %-84s %s\n", pol[k].what, ok ? "yes" : "NO");
            if (!ok) bad++;
        }
        ENTRIES_BACK();
#undef ENTRIES_BACK
        g_nAnyLists = 0; anyeff_reset();

        /* the 0.3 finder units with one thing wrong each */
        printf("  0.3 finder units, one thing wrong at a time:\n");
        int mOk = 1; uint8_t was; void *sv;
        /* where to change a byte: taken from this (clean) run of the finders */
        uint8_t *rq = rp + found_v("row parser \"requires\" read"), *gp = g_base + found_v("eDialog::GetPreferredSize");
        uint8_t *hit = scan(g_base + found_v("eDialog::DialogAt"), 0x100, "41 8B 46 48 C1 E8 02 A8 01 74 ?? 41 0F B6 46 ?? C0 E8 02 A8 01", NULL);
        if (rq == rp || gp == g_base || !hit) { printf("    FAIL: a 0.3 value is missing from the finder report\n"); mOk = 0; hit = NULL; }
        was = mut(rp + 4, 0x56); mOk &= only_fails(FD_ROWPARSE, BIT(FE_MARKS), "row parser entry, one byte changed:"); mut(rp + 4, was);
        g_quiet = 1; uint8_t *cs = sig_unique("4C 8B 46 ?? 49 0F BE 10 84 D2", "lexer next (cursor)"); g_quiet = 0;
        if (cs) { was = mut(cs + 4, 0x48); mOk &= only_fails(FD_ROWPARSE, BIT(FE_MARKS), "lexer cursor read, one byte changed:"); mut(cs + 4, was); } else mOk = 0;
        if (mOk) { was = mut(rq + 4, rq[4] ^ 0x10); mOk &= only_fails(FD_ROWPARSE, BIT(FE_MARKS), "the row parser's \"requires\" read pointing elsewhere:"); mut(rq + 4, was); }
        sv = V_PICTURE[SL_SETSIZE]; poke(V_PICTURE, SL_SETSIZE, (void *)E_TREE_CLOSE);
        mOk &= only_fails(FD_SECTION, BIT(FE_SECTIONS) | BIT(FE_SECLABELS), "ePictureDialog[16] holding other engine code:"); poke(V_PICTURE, SL_SETSIZE, sv);
        sv = V_PANEL[SL_DRAW]; poke(V_PANEL, SL_DRAW, (void *)foreign_hook);
        mOk &= only_fails(FD_SECTION, BIT(FE_SECTIONS) | BIT(FE_SECLABELS), "ePanel[30] hooked by another dll:"); poke(V_PANEL, SL_DRAW, sv);
        if (hit) { was = mut(hit + 8, 0x02); mOk &= only_fails(FD_SECTION, BIT(FE_SECTIONS) | BIT(FE_SECLABELS), "eDialog::DialogAt mouse-target test, one byte changed:"); mut(hit + 8, was); } else mOk = 0;
        sv = V_STEXT[SL_SETTEXT]; poke(V_STEXT, SL_SETTEXT, (void *)E_TREE_CLOSE);
        mOk &= only_fails(FD_SECLABEL, BIT(FE_SECLABELS) | BIT(FE_COST), "eStaticText[25] holding other engine code:"); poke(V_STEXT, SL_SETTEXT, sv);
        if (mOk) { was = mut(gp + 15, 0x28); mOk &= only_fails(FD_SECLABEL, BIT(FE_SECLABELS) | BIT(FE_COST), "eDialog::GetPreferredSize reading another field:"); mut(gp + 15, was); }
        /* the soft finder of the text style field: wrong = the check is off (0), no finder unit and no feature goes */
        {
            uint8_t *li = g_base + found_v("eDialog::LayoutInit");
            g_quiet = 1; uint8_t *use = sig_unique("48 8B 8B ?? ?? ?? ?? 48 8B 01 48 83 C4 20 5B 48 FF 60 08", "text style use"); g_quiet = 0;
            static const struct { int where, at; uint8_t v; const char *what; } S[] = {
                { 0, 0x2A + 32, 0x08, "eDialog::LayoutInit storing the style in another field:" },
                { 0, 0x2A + 10, 0x08, "eDialog::LayoutInit testing another field:" },
                { 1, 3,         0x08, "the text refresh reading another field:" },
                { 1, 17,        0x10, "the text refresh calling another slot:" },
                { 0, 0,         0xCC, "eDialog::LayoutInit not starting where eDialog[19] points:" },
            };
            int sOk = li != g_base && use && O_DLG_STYLE == 0x100;
            for (size_t k = 0; sOk && k < sizeof S / sizeof S[0]; k++) {
                uint8_t *at = (S[k].where ? use : li) + S[k].at;
                void *svs = NULL;
                if (S[k].where == 0 && S[k].at == 0) { svs = V_DIALOG[SL_LAYOUTINIT]; poke(V_DIALOG, SL_LAYOUTINIT, (void *)E_TREE_CLOSE); } else was = mut(at, S[k].v);
                g_quiet = 1; find_all(); g_quiet = 0;
                int all = 1; for (int d = 0; d < FD_N; d++) all &= g_ok[d];
                for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
                int ok = !O_DLG_STYLE && (svs ? !g_ok[FD_DIALOG] || all : all) && (svs || features_resolve() == (1u << FE_N) - 1) && !found_v("dlg.textStyle");
                if (svs) poke(V_DIALOG, SL_LAYOUTINIT, svs); else mut(at, was);
                printf("    %-58s the \"LayoutInit has run\" check is off (0), nothing else changes: %s\n", S[k].what, ok ? "yes" : "NO");
                sOk &= ok;
            }
            mOk &= sOk;
        }
        g_quiet = 1; find_all(); g_quiet = 0;
        if (O_DLG_STYLE != 0x100 && g_timestamp == 0x6AFC6D57) mOk = 0;
        int back = !memcmp(rp, s0, 8) && !memcmp(pm, s1, 8) && !memcmp(cr, s2, 8);
        for (int d = 0; d < FD_N; d++) back &= g_ok[d];
        printf("  every case switched off only its own feature: %s; image restored, every finder unit ok again: %s\n", mOk ? "yes" : "NO", back ? "yes" : "NO");
        if (!mOk || !back) bad++;
    } else { printf("  FAIL: row parser entry hook pass skipped (finder failed)\n"); bad++; }

    /* the selected-line texture, looked up the way the dll does (read only) */
    wchar_t root[MAX_PATH], foundFile[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, path, -1, root, MAX_PATH);
    for (int up = 0; up < 3; up++) { wchar_t *b = wcsrchr(root, L'\\'); if (b) *b = 0; }
    strcpy(g_lineTexName, "progress_line_selected"); g_lineTexCheck = 1;
    const char *tex = setup_line_texture(root);
    printf("  line texture \"%s\": %s\n", g_lineTexSel, tex);
    if (g_useLineTex && mod_has_resource(root, g_lineTexSel, foundFile, MAX_PATH)) printf("    file: %ls\n", foundFile);

    printf(bad ? "FAIL: %d problem(s)\n" : "ALL FOUND, all values as in the spec\n", bad);
    return bad != 0;
}

static int ini_test(const char *file)
{
    wchar_t w[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, file, -1, w, MAX_PATH);
    if (!GetFullPathNameW(w, MAX_PATH, g_ini, NULL) || GetFileAttributesW(g_ini) == INVALID_FILE_ATTRIBUTES) { printf("ini: %s not found\nFAIL\n", file); return 1; }
    printf("== ini as the dll reads it: %s ==\n", file);
    FILE *f = _wfopen(g_ini, L"rb"); char first[128] = ""; if (f) { if (!fgets(first, sizeof first, f)) first[0] = 0; fclose(f); }
    int hdr = strstr(first, "; " RT_NAME " " RT_VERSION) != NULL;
    printf("  first line names \"; " RT_NAME " " RT_VERSION "\": %s\n", hdr ? "yes" : "NO");
    printf("  enabled=%d log=%d console=%d verbose=%d\n", ini_int("enabled", 1), ini_int("log", 1), ini_int("console", 0), ini_int("verbose", 1));
    for (int f2 = 0; f2 < FE_N; f2++) { g_feat[f2].want = 1; g_feat[f2].why = NULL; }
    read_ini();
    for (int f2 = 0; f2 < FE_N; f2++) printf("  %-24s %-18s want=%d\n", g_feat[f2].name, g_feat[f2].key, g_feat[f2].want);
    printf("  inspector=\"%s\"\n", g_inspectorName);
    printf("  unit_cost=%d cost_panel=\"%s\" cost_mp=\"%s\" cost_cp=\"%s\"\n", ini_int("unit_cost", -1), g_costPanel, g_costMp, g_costCp);   /* 0.8 */
    printf("  zoom: modifier %s, min %d%% max %d%% step %d%% delay %u ms remember %d\n", g_zoomKeyLabel, (int)(g_zoomMin * 100 + 0.5), (int)(g_zoomMax * 100 + 0.5),
           (int)((g_zoomStep - 1) * 100 + 0.5), g_zoomDelayMs, g_zoomRemember);
    printf("  highlight_frame=%d glow_widget=\"%s\" line_texture=\"%s\" line_texture_check=%d line_color=%08X line_to_researched=%d\n",
           g_hlFrame, g_glowName, g_lineTexName, g_lineTexCheck, g_lineColor, g_lineToResearched);
    printf("  tooltip_prefix=\"%s\"", log_text(g_reqPrefix)); printf(" tooltip_separator=\"%s\"", log_text(g_reqSep));
    printf(" tooltip_max_names=%d tooltip_more=\"%s\"\n", g_maxNames, log_text(g_reqMore));
    printf("  tooltip_anyof_prefix=\"%s\"\n", log_text(g_anyPrefix));
    printf("  any_of=%d any_of_marks=%d: [anyof] %d army line(s), %d unit name(s) in all%s\n", ini_int("any_of", -1), ini_int("any_of_marks", -1), g_nAnyLists, anyof_total(),
           anyof_total() ? "" : " -> at start only the row parser is hooked; the predicates when the first \";any\" mark is read");
    for (int i = 0; i < g_nAnyLists; i++) printf("    [anyof] %s: %d name(s), %d skipped\n", g_anyLists[i].army, g_anyLists[i].n, g_anyLists[i].dropped);
    printf("  tabs=%d tab_row_pitch=%d: [tabs] %d army line(s)\n", ini_int("tabs", -1), g_tabPitchIni, g_nTabLists);
    for (int i = 0; i < g_nTabLists; i++) {
        printf("    [tabs] %s:", g_tabLists[i].army);
        for (int j = 0; j < g_tabLists[i].n; j++) printf(" %s=%g", g_tabLists[i].t[j].label, g_tabLists[i].t[j].row);
        printf(" (%d skipped)\n", g_tabLists[i].dropped);
    }
    printf("  preview_toggle=%d preview_start_hidden=%d hide label \"%s\" / \"%s\", show label \"%s\" / \"%s\"\n", ini_int("preview_toggle", -1), g_pvHidden,
           g_tgHideLabel, g_tgHideText, g_tgShowLabel, g_tgShowText);
    printf("  background=%d background_prefix=\"%s\"\n", ini_int("background", -1), g_bgPrefix);
    printf("  sections=%d (mode %d) canvas \"%s\" bands \"%s<n>\" backdrops \"%s<n>\" top margin %d; section_labels=%d \"%s<n>\" at +%d,+%d\n", ini_int("sections", -1), g_secMode,
           g_secCanvas, g_secPrefix, g_secBgPrefix, g_secMargin, ini_int("section_labels", -1), g_secLabPrefix, g_secLabX, g_secLabY);
    printf("  tab_active=%d tab_active_format=\"%s\" tab_active_line=%d\n", ini_int("tab_active", -1), g_tabFmt, g_tabLine);
    printf("  doctrines=%d zoom_hint_fit=%d: [doctrines] %d army/armies, %d doctrine(s)\n", ini_int("doctrines", -1), ini_int("zoom_hint_fit", -1), g_nDocLists, docs_total());
    for (int i = 0; i < g_nDocLists; i++)
        for (int d = 0; d < g_docLists[i].n; d++) {
            const TabList *T = tablist_of(g_docLists[i].army);
            printf("    [doctrines] %s \"%s\":", g_docLists[i].army, g_docLists[i].d[d].label);
            for (int t = 0; T && t < T->n; t++) if (g_docLists[i].d[d].has >> t & 1) printf(" %s=%g", T->t[t].label, g_docLists[i].d[d].row[t]);
            printf("%s\n", d == g_docLists[i].n - 1 && g_docLists[i].dropped ? " (items / lines skipped for this army!)" : "");
        }
    int ok = hdr && ini_int("enabled", 0) == 1 && g_zoomKey == 0x11 && fabs(g_zoomMin - 0.4) < 1e-9 && fabs(g_zoomMax - 1.5) < 1e-9 && fabs(g_zoomStep - 1.2) < 1e-9 &&
             g_zoomDelayMs == 150 && g_zoomRemember == 1 && g_hlFrame == 1 && !strcmp(g_glowName, "rp_glow") && !strcmp(g_lineTexName, "progress_line_selected") &&
             g_lineColor == 0xFFFFFFFF && g_maxNames == 4 && !strcmp(g_reqPrefix, "\nRequires: ") && !strcmp(g_reqSep, ", ") && !strcmp(g_reqMore, ", +%d more") &&
             !strcmp(g_inspectorName, "inspector") &&
             ini_int("unit_cost", 0) == 1 && !strcmp(g_costPanel, "unit_cost") && !strcmp(g_costMp, "unit_cost_mp") && !strcmp(g_costCp, "unit_cost_cp") &&   /* 0.8 */
             g_nNoLines == 2 && no_lines_key("sm_squad_tac_pod(sm)") && no_lines_key("sm_predator_thunderhawk") && !no_lines_key("sm_deepstrike_term_tac_sb") &&
             !no_lines_key("sm_landspeeder_hb_rocketpods") && !no_lines_key("sm_squad_tac(sm)");   /* 0.5 */
    for (int f2 = 0; f2 < FE_N; f2++) ok = ok && (g_feat[f2].want || f2 == FE_SECTIONS || f2 == FE_SECLABELS);
    /* 0.2 - 0.4: every switch on but the bands; [anyof] empty (the rule is armed by the file marks); the ig / tg sections
       (0.4: Support starts at the firesupport row: ig 10, tg 6) */
    static const double igRows[6] = { 0, 10, 15, 37, 60, 86 }, tgRows[6] = { 0, 6, 11, 24, 33.5, 47 };
    /* 0.7: the shipped labels are text keys */
    static const char *const bandNames[6] = { "main_menu2/dynamic_campaign/gem_rt_tab_command", "main_menu2/dynamic_campaign/gem_rt_tab_support", "main_menu2/dynamic_campaign/gem_rt_tab_specialists",
                                              "main_menu2/dynamic_campaign/gem_rt_tab_squads", "main_menu2/dynamic_campaign/gem_rt_tab_emplacements", "main_menu2/dynamic_campaign/gem_rt_tab_vehicles" };
    const TabList *ig = tablist_of("ig"), *tg = tablist_of("tg");
    int ok2 = ini_int("any_of", 0) == 1 && ini_int("tabs", 0) == 1 && ini_int("preview_toggle", 0) == 1 && ini_int("background", 0) == 1 &&
              g_feat[FE_ANYOF].want && g_feat[FE_MARKS].want && ini_int("any_of_marks", 0) == 1 && anyof_total() == 0 && g_nAnyEff[(int)g_anyEffIdx & 1] == g_nAnyLists &&
              ig && tg && ig->n == 6 && tg->n == 6 && !ig->dropped && !tg->dropped && g_tabPitchIni == 0 && !g_pvHidden &&
              !strcmp(g_anyPrefix, "\nRequires any of: ") && !strcmp(g_bgPrefix, "rt_bg_") &&
              !strcmp(g_tgHideLabel, "main_menu2/dynamic_campaign/gem_rt_preview_hide") && !strcmp(g_tgShowLabel, "main_menu2/dynamic_campaign/gem_rt_preview_show") &&
              !strcmp(g_tgHideText, "Hide preview") && !strcmp(g_tgShowText, "Show preview");
    for (int j = 0; ok2 && j < 6; j++) ok2 = ig->t[j].row == igRows[j] && tg->t[j].row == tgRows[j] && !strcmp(ig->t[j].label, bandNames[j]) && !strcmp(tg->t[j].label, bandNames[j]);
    /* 0.4: the bands and their labels are OFF in the shipped ini; their other keys keep the 0.3 values */
    int ok3 = ini_int("sections", 1) == 0 && g_secMode == 0 && !g_feat[FE_SECTIONS].want && !g_feat[FE_SECLABELS].want && !strcmp(g_secCanvas, "rt_sec_canvas") && !strcmp(g_secPrefix, "rt_sec_") && !strcmp(g_secBgPrefix, "rt_secbg_") &&
              g_secMargin == -1 && ini_int("section_labels", 1) == 0 && !strcmp(g_secLabPrefix, "rt_sec_label_") && g_secLabX == 12 && g_secLabY == 4 &&
              ini_int("tab_active", 0) == 1 && !strcmp(g_tabFmt, "<c(80fc90)>%s") && g_tabLine == 25;   /* 0.7: the shipped colour (green since 0.6) */
    /* 0.4: the shipped doctrines; every row inside its own section */
    static const char *const docN[6] = { "main_menu2/dynamic_campaign/gem_rt_doc_cadian", "main_menu2/dynamic_campaign/gem_rt_doc_krieg", "main_menu2/dynamic_campaign/gem_rt_doc_elysian",
                                         "main_menu2/dynamic_campaign/gem_rt_doc_steel_legion", "main_menu2/dynamic_campaign/gem_rt_doc_blood_pact", "main_menu2/dynamic_campaign/gem_rt_doc_death_guard" };
    static const double docR[6][4] = { { 17, 39, 60, 86 }, { 22, 45, 68, 95 }, { 27, 51, 74, 103 }, { 32, 55, 80, 113 }, { 13, 24, 33.5, 47 }, { 18, 28, 40, 58 } };
    const DocList *igd = doclist_of("ig"), *tgd = doclist_of("tg");
    int ok4 = ini_int("doctrines", 0) == 1 && g_feat[FE_DOCS].want && ini_int("zoom_hint_fit", 0) == 1 && g_nDocLists == 2 && igd && tgd && igd->n == 4 && tgd->n == 2 &&
              !igd->dropped && !tgd->dropped;
    for (int d = 0; ok4 && d < 6; d++) {
        const Doc *D = d < 4 ? &igd->d[d] : &tgd->d[d - 4]; const TabList *T = d < 4 ? ig : tg;
        ok4 = !strcmp(D->label, docN[d]) && D->has == 0x3Cu;
        for (int t = 2; ok4 && t < 6; t++) ok4 = D->row[t] == docR[d][t - 2] && D->row[t] >= T->t[t].row && (t == 5 || D->row[t] < T->t[t + 1].row);
    }
    ok = ok && ok2 && ok3 && ok4;
    printf(ok ? "OK: the shipped ini gives Guga's defaults for the stage 1 features, every switch on except the section bands + labels (0.4), [anyof] empty (any-of armed: the \";any\" "
                "marks of the research file), the ig / tg sections with Support at the firesupport row, 4 ig + 2 tg doctrines with every row inside its own section\n"
              : "FAIL: the shipped ini does not give the documented defaults\n");
    if (!ok) printf("      parts: header %d, tabs %d, sections %d, doctrines %d\n", hdr, ok2, ok3, ok4);   /* 0.7 */
    return !ok;
}

/* ==================================================================================== */
/* 0.8: unit cost line                                                                  */
/* ==================================================================================== */
static int c_vis;
static void cf_vis(void *d) { (void)d; c_vis++; }
static void cf_settext(void *d, const MsString *s) { snprintf((char *)d + F_TEXT, 0x80, "%.*s", (int)s->size, ms_data(s)); }
static float cf_getcost(void *unit, void *squad)
{
    if (squad) return -1.0f;                                   /* the line asks for the card price: squad NULL */
    const char *n = unit;
    return !strcmp(n, "u_tank") ? 850.0f : !strcmp(n, "u_done") ? 212.5f : 0.0f;
}
static const char *c_txt(const uint8_t *t) { return (const char *)t + F_TEXT; }

static void cost_test(void)
{
    printf("== 0.8: unit cost line ==\n");
    set_fake_layout(); g_on[FE_PREVIEW] = g_on[FE_COST] = 1; g_verbose = 0;
    static const uint32_t ev1069[4] = { 0x46A, 0xFB8, 0xFD4, 0x101F };
    memcpy(g_libEngineEvents, ev1069, sizeof ev1069); EV_SCENE_UNLOAD = 0xFB8; EV_SCENE_READY = 0x101F;
    g_libStart = pf_start; g_libClear = pf_clear; g_libCtx = pf_ctx; g_showTemplate = pf_show; g_setChecked = pf_setchecked;
    g_findChild = uf_find_child; g_tagFromStr = fk_tag; g_tagDtor = fk_tagdtor; g_configLookup = pf_lookup; g_dialogOnEvent = pf_dialog_event;
    o_treeBind = fk_any; o_treeNotify = pf_notify; o_libEvent = pf_event; o_iconDisabled = pf_disabled; o_iconStateMap = fk_frames;
    o_treeClose = fk_any; o_treeDtor = fk_any;
    g_stSetText = cf_settext; g_getCost = cf_getcost; O_UNIT_CP = 48;
    fake_vt_other[SL_VISCHANGED] = (void *)cf_vis; fake_vt_stext[SL_VISCHANGED] = (void *)cf_vis;
    strcpy(g_inspectorName, "inspector"); strcpy(g_costPanel, "unit_cost"); strcpy(g_costMp, "unit_cost_mp"); strcpy(g_costCp, "unit_cost_cp");
    char k[64];
    strcpy(k, "u_tank"); *(float *)((uint8_t *)pf_lookup(k) + 48) = 12.0f;     /* the templates' total CP */
    strcpy(k, "u_done"); *(float *)((uint8_t *)pf_lookup(k) + 48) = -5.0f;     /* an officer giving CP */

    uint8_t *tree = calloc(1, 0x400), *units = calloc(1, 0x400), *view = calloc(1, 0x400), *prep = calloc(1, 0x400), *insp = calloc(1, 0x400);
    uint8_t *pn = calloc(1, 0x400), *mp = calloc(1, 0x400), *cp = calloc(1, 0x400);
    VT(tree) = fake_vt_tree; VT(units) = fake_vt_other; VT(view) = fake_vt_view; VT(prep) = fake_vt_lib; VT(insp) = fake_vt_lib;
    VT(pn) = fake_vt_other; VT(mp) = fake_vt_stext; VT(cp) = fake_vt_stext;
    PTR(tree, F_UNITS) = units; PTR(tree, F_OWNER) = view; PTR(view, F_VIEW_PREP) = prep; U8(insp, F_LIB_READY) = 1;
    u_nKids = 0; u_add("inspector", insp); u_add("unit_cost", pn); u_add("unit_cost_mp", mp); u_add("unit_cost_cp", cp);
    U32(pn, F_FLAGS) = 2;                                                    /* shown, as a layout without <Visible false> has it */
    static FakeIcon fi[3]; const char *none[] = { 0 };
    uint8_t *iu = mk_icon(&fi[0], units, "u_tank", ST_LOCKED, 1, none, 0);
    uint8_t *ir = mk_icon(&fi[1], units, "u_done", ST_RESEARCHED, 1, none, 0);
    uint8_t *it = mk_icon(&fi[2], units, "tech_x", ST_LOCKED, 0, none, 0);

    hk_tree_bind(tree, 0, 0, 0);
    CHECK(g_pv.bound && g_cost.panel == pn && g_cost.mp == mp && g_cost.cp == cp && !dlg_visible(pn));
    uint8_t click[0x40]; memset(click, 0, sizeof click); U32(click, EV_ID) = TREE_ICON_TOGGLE;
    PTR(click, EV_SENDER) = iu; hk_tree_notify(tree, click, 0, 0);
    CHECK(dlg_visible(pn) && !strcmp(c_txt(mp), "850") && !strcmp(c_txt(cp), "12"));
    PTR(click, EV_SENDER) = ir; hk_tree_notify(tree, click, 0, 0);
    CHECK(dlg_visible(pn) && !strcmp(c_txt(mp), "212.5") && !strcmp(c_txt(cp), "-5"));
    int v0 = c_vis; PTR(click, EV_SENDER) = iu; hk_tree_notify(tree, click, 0, 0);
    CHECK(dlg_visible(pn) && c_vis == v0 + 2);                               /* hidden + shown again: the strip is laid out for the new texts */
    PTR(click, EV_SENDER) = it; hk_tree_notify(tree, click, 0, 0);
    CHECK(!dlg_visible(pn));                                                 /* a tech node: no line */
    printf("  ok: locked unit -> \"850\" MP / \"12\" CP; researched -> \"212.5\" / \"-5\"; tech node hides the line; the strip is hidden + shown on each change\n");

    /* a text whose LayoutInit has not run: no SetText, the line stays hidden */
    O_DLG_STYLE = F_STYLE; PTR(mp, F_STYLE) = NULL; PTR(cp, F_STYLE) = (uint8_t *)cp; g_quiet = 1;
    PTR(click, EV_SENDER) = iu; hk_tree_notify(tree, click, 0, 0);
    CHECK(!dlg_visible(pn)); g_quiet = 0; O_DLG_STYLE = 0;
    /* the switch off: nothing touched */
    g_on[FE_COST] = 0; U32(pn, F_FLAGS) = 0; v0 = c_vis;
    PTR(click, EV_SENDER) = ir; hk_tree_notify(tree, click, 0, 0);
    CHECK(!dlg_visible(pn) && c_vis == v0);
    g_on[FE_COST] = 1;
    /* a layout without the strip (or with a picture where a text should be): one log line, the preview unaffected */
    hk_tree_close(tree, 0, 0, 0); CHECK(!g_cost.panel);
    VT(cp) = fake_vt_pic; g_quiet = 1; hk_tree_bind(tree, 0, 0, 0); g_quiet = 0;
    CHECK(g_pv.bound && !g_cost.panel);
    int sh = p_shows; PTR(click, EV_SENDER) = iu; hk_tree_notify(tree, click, 0, 0);
    CHECK(p_shows == sh + 1 && !dlg_visible(pn));
    hk_tree_close(tree, 0, 0, 0); VT(cp) = fake_vt_stext;
    u_del("unit_cost"); g_quiet = 1; hk_tree_bind(tree, 0, 0, 0); g_quiet = 0; CHECK(g_pv.bound && !g_cost.panel);
    hk_tree_close(tree, 0, 0, 0);
    /* number format */
    char b[24];
    cost_fmt(0.0f, b, sizeof b); CHECK(!strcmp(b, "0")); cost_fmt(1249.96f, b, sizeof b); CHECK(!strcmp(b, "1250"));
    cost_fmt(-0.5f, b, sizeof b); CHECK(!strcmp(b, "-0.5")); cost_fmt(2.26f, b, sizeof b); CHECK(!strcmp(b, "2.3"));
    volatile float zero = 0.0f; float nan = zero / zero; cost_fmt(nan, b, sizeof b); CHECK(!strcmp(b, "?")); cost_fmt(3.0e9f, b, sizeof b); CHECK(!strcmp(b, "?"));
    printf("  ok: texts not initialised = line hidden; unit_cost=0 touches nothing; a layout without the strip keeps the preview; number format\n");
    g_on[FE_PREVIEW] = g_on[FE_COST] = 0;
}

/* ==================================================================================== */
/* 0.9: ";button" marks                                                                 */
/* ==================================================================================== */
#define BR(n, y) "{\"" n "\" requires \"a b\" costs 2 position 4 " y "}"
/* a row above 0 = the top */
static int bt_warns(const Marks *m, int kind) { int c = 0; for (int i = 0; i < m->nWarn; i++) c += m->warn[i].kind == kind; return c; }
static void bt_load(const char *txt, const char *army)
{
    static int research; char nm[64]; snprintf(nm, sizeof nm, "set/dynamic_campaign/unit_research_%s.set", army);
    FakeRd r; rd_make(&r, txt, strlen(txt), nm, &research); rd_load(&r);
}
static void buttons_test(void)
{
    printf("== 0.9: \";button\" marks ==\n");
    const Marks *m = mr(BR("u1", "83") "  ;button Krieg Emplacements ;//5\r\n" BR("u2", "47.5") " ;Button:  Squads.  ;any ;button cadian_squads;//5\r\n{tech \"t\" requires \"a\" costs 0 position -3 0} ;//button Command\r\n");
    CHECK(m->rows == 3 && m->nBtn == 4 && !m->nWarn && m->n == 1 && !strcmp(m->name[0], "u2"));
    CHECK(!strcmp(m->btn[0].text, "Krieg Emplacements") && m->btn[0].row == 83 && m->btn[0].line == 1 && !strcmp(m->btn[1].text, "Squads") && m->btn[1].row == 47.5);
    CHECK(!strcmp(m->btn[2].text, "cadian_squads") && !strcmp(m->btn[3].text, "Command") && m->btn[3].row == 0);
    CHECK(!mr(BR("u", "5") " ;buttons Squads ;a button Squads ;buttonSquads")->nBtn && !t_m.nWarn);   /* other words are plain comments */
    m = mr(";button Squads\n" BR("u", "5") " ;button\n" BR("v", "5") " ;button ( )\n" BR("w", "-x") " ;button Squads\n{\"x\" requires \"\" ;button Squads\n costs 1 position 1 2}\n" BR("y", "5") " ;button any one ;any\n");
    CHECK(m->nBtn == 1 && bt_warns(m, MK_BPLACE) == 2 && bt_warns(m, MK_BNAME) == 2 && bt_warns(m, MK_BROW) == 1 && m->nWarn == 5 && m->n == 1 && !m->stop && m->rows == 5);
    CHECK(mr("{\"u\" requires \"\" costs 1 position 1} ;button Squads\n")->nBtn == 0 && bt_warns(&t_m, MK_BROW) == 1);
    CHECK(mr(BR("u", "-0.5") " ;button Command\n")->nBtn == 1 && t_m.btn[0].row == 0 && !t_m.nWarn);
    {   char big[8192]; size_t n = 0; for (int i = 0; i < 70; i++) n += (size_t)sprintf(big + n, BR("u%d", "5") " ;button Squads\n", i);
        CHECK(mr(big)->nBtn == MK_MAX_BTN && bt_warns(&t_m, MK_BMANY) == 6);
        char l63[200], l64[200]; sprintf(l63, BR("u", "5") " ;button %063d", 1); sprintf(l64, BR("u", "5") " ;button %064d", 1);
        CHECK(mr(l63)->nBtn == 1 && strlen(t_m.btn[0].text) == 63 && !mr(l64)->nBtn && t_m.nWarn == 1); }
    printf("  ok: reader: name, row, several per entry, beside ;any and the total; no name / wrong place / no row / too many are reported, other words are not marks\n");

    d4_lists(); g_quiet = 1; tabs_add_line("sm=Drop Pods:3"); g_verbose = 0; g_nBtnArmy = 0; g_btnMarks = 1; g_nAnyLists = 0; anyeff_reset();
    g_on[FE_ANYOF] = g_on[FE_MARKS] = g_on[FE_TABS] = g_on[FE_DOCS] = 1; g_aoPage = (uint8_t *)16; o_rowParse = rd_stub; rd_entry = hk_row_parse; memset(&g_mk, 0, sizeof g_mk);
    const TabList *ini = tablist_of("ig"); const DocList *inid = doclist_of("ig"); CHECK(ini && inid && ini - g_tabLists < MAX_ARMIES);
    static const char F1[] = BR("a", "0") " ;button Command\n" BR("b", "20") " ;button Heavy_Weapons\n" BR("c", "23") " ;button Steel Legion Squads\n" BR("d", "21") " ;button Squads\n"
                             BR("e", "40") " ;button SteelLegion Vehicles\n" BR("f", "30") " ;button Valhallan Vehicles ;button Krieg Squads\n" BR("g", "99") " ;button KRIEG squads\n" BR("h", "25") " ;button Krieg Heavy_Weapons\n";
    bt_load(F1, "ig");
    const TabList *T = tablist_of("ig"); const DocList *L = doclist_of("ig");
    CHECK(T != ini && T->n == 4 && L && L->n == 3 && tablist_of("tg") - g_tabLists < MAX_ARMIES);
    CHECK(bn_same(T->t[0].label, "command") && !strcmp(T->t[0].label, ini->t[0].label) && T->t[1].row == 20 && !strcmp(T->t[1].text, "Heavy Weapons") && !strcmp(T->t[1].label, "main_menu2/dynamic_campaign/gem_rt_tab_heavy_weapons"));
    CHECK(bn_same(T->t[2].text, "Squads") && T->t[2].row == 21 && bn_same(T->t[3].text, "Vehicles") && T->t[3].row == 30);   /* no mark of its own: the topmost regiment row */
    CHECK(bn_same(L->d[0].label, "Steel Legion") && L->d[0].has == 0xC && L->d[0].row[2] == 23 && L->d[0].row[3] == 40);
    CHECK(bn_same(L->d[1].label, "Krieg") && L->d[1].has == 0x6 && L->d[1].row[1] == 25 && L->d[1].row[2] == 30);            /* the second "Krieg Squads" is left out */
    CHECK(!strcmp(L->d[2].text, "Valhallan") && L->d[2].has == 0x8);
    {   char out[128]; void *(*was)(const char *) = (void *(*)(const char *))g_locEntry; g_locEntry = uf_loc_entry; g_locEntryText = fk_loctext;
        ui_label(T->t[1].label, T->t[1].text, out, sizeof out); CHECK(!strcmp(out, "Heavy Weapons")); (void)was; }               /* the game has no text for it: the words as typed */
    int l0 = g_logLines; bt_load(F1, "ig"); CHECK(tablist_of("ig") == T && g_logLines == l0);                                    /* the same file again: nothing moves under an open tree */
    static const char F2[] = BR("a", "0") " ;button Command\n" BR("c", "24") " ;button Krieg Squads\n";
    bt_load(F2, "ig"); CHECK(tablist_of("ig") != T && tablist_of("ig")->n == 2 && T->n == 4 && doclist_of("ig")->d[0].row[1] == 24 && g_docSel[doclist_of("ig") - g_docLists] == -1);
    static const char F3[] = BR("a", "0") " ;button Command\n"; bt_load(F3, "ig"); CHECK(tablist_of("ig")->n == 1 && !doclist_of("ig"));   /* no regiment: no second row of buttons */
    static const char F4[] = BR("a", "0") " ;//3\n"; bt_load(F4, "ig"); CHECK(tablist_of("ig") == ini && doclist_of("ig") == inid);          /* no mark: the ini's lines */
    bt_load(BR("a", "0") " ;button Drop Pods\n" BR("b", "3") " ;button Heavy Weapons\n", "zz");
    CHECK(tablist_of("zz") && tablist_of("zz")->n == 2 && bn_same(tablist_of("zz")->t[1].text, "Weapons") && doclist_of("zz")->n == 1);      /* an army without ini lines; an unknown last word = the category */
    g_btnMarks = 0; bt_load(F1, "ig"); CHECK(tablist_of("ig") == ini); g_btnMarks = 1;                                                        /* button_marks=0 */
    {   char big[2048]; size_t n = 0; for (int i = 0; i < 10; i++) n += (size_t)sprintf(big + n, BR("u", "%d") " ;button C%d\n", i, i);
        for (int i = 0; i < 8; i++) n += (size_t)sprintf(big + n, BR("v", "%d") " ;button R%d C%d\n", 20 + i, i, i == 7 ? 9 : 0);
        bt_load(big, "ig"); CHECK(tablist_of("ig")->n == MAX_TABS && tablist_of("ig")->dropped == 2 && doclist_of("ig")->n == MAX_DOCS && doclist_of("ig")->dropped == 2); }
    printf("  ok: lists: regiment / category split, ini labels kept, new names as typed, topmost row, two on one name, limits, same file again, no marks = ini, button_marks=0\n");

    /* through the tree: open, select a regiment, click a category */
    bt_load(F1, "ig"); L = doclist_of("ig"); T = tablist_of("ig");
    g_research = calloc(1, 0x400); U32(g_research, O_RESEARCH_GAP) = 28; g_tabPitchIni = 168; g_zoom = 1.0;
    d4_new(1); sw_open();
    CHECK(g_ui.nTabs == 4 && g_ui.nDocs == 3 && g_ui.tl == T && g_ui.dl == L);
    CHECK(strstr(btn_txt(D4.doc[2]), "Valhallan") != NULL && !dlg_visible(D4.doc[3]));
    d4_click(RT_CODE_TAB + 2, g_ui.tab[2]); CHECK(z_scroll.y == 21 * 168);
    d4_click(RT_CODE_DOC + 1, D4.doc[1]); CHECK(z_scroll.y == 30 * 168 && g_docSel[L - g_docLists] == 1);   /* Krieg: its Squads */
    d4_click(RT_CODE_TAB + 1, g_ui.tab[1]); CHECK(z_scroll.y == 25 * 168);
    d4_click(RT_CODE_TAB + 3, g_ui.tab[3]); CHECK(z_scroll.y == 30 * 168);                                     /* Krieg has no Vehicles: the category's own row */
    sw_close(); hk_tree_dtor(W.tree, 0, 0, 0);
    printf("  ok: the tree shows the file's buttons; a category click goes to the selected regiment's unit, else to the category's top row\n");
    g_quiet = 0; g_on[FE_ANYOF] = g_on[FE_MARKS] = g_on[FE_TABS] = g_on[FE_DOCS] = 0; g_aoPage = NULL; g_nTabLists = g_nDocLists = g_nBtnArmy = 0; g_research = NULL; g_tabPitchIni = 0;
    anyeff_reset(); memset(&g_mk, 0, sizeof g_mk); for (int i = 0; i < MAX_LISTS; i++) g_docSel[i] = -1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc >= 3 && !strcmp(argv[1], "ini")) return ini_test(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "set")) return set_mode(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "sets")) return sets_test(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "raw")) return raw_mode(argc - 2, argv + 2);
    if (argc >= 4 && !strcmp(argv[1], "buttons")) return buttons_mode(argc - 2, argv + 2);
    if (argc >= 2) return finder_test(argv[1], argc >= 3 && !strcmp(argv[2], "none"));
    printf(RT_NAME " " RT_VERSION " offline logic test (fake objects, no engine code)\n");
    o_treeDtor = fk_any;
    zoom_test();
    path_test();
    limit_test();
    preview_test();
    lists_test();
    ui_test();
    anyof_test();
    marks_test();
    marks_hook_test();
    sec_test();
    doc_test();
    buttons_test();
    misc_test();
    ini03_test();
    cost_test();
    printf(g_fail ? "LOGIC FAILED: %d check(s)\n" : "LOGIC OK\n", g_fail);
    return g_fail != 0;
}
