/*
 * GEM ResearchTree - feature: research tree zoom.
 * Port of gem_conquestui.c 0.4.3 section 2 (Guga), lines 954-1114: zm_find / zm_capture / zm_apply / zm_wheel and the
 * zoom parts of hk_tree_layoutinit / hk_pane_wheel / hk_pane_arrange. Same maths, same limits.
 *
 * LayoutInit places each icon at (size + spacing) * grid and builds each line once from its icons' centres. A zoom
 * step scales the icons from that zoom-1 layout (their pictures use zoomMode="fit"), rebuilds the lines with the
 * engine's LineSetup and keeps the point under the mouse in place. Text on the icons keeps its size.
 */
static int g_zoomKey = 0x11, g_zoomRemember = 1;                   /* g_zoomKey: virtual key that must be held, 0 = none */
static const char *g_zoomKeyLabel = "ctrl+wheel";
static double g_zoom = 1.0, g_zoomMin = 0.4, g_zoomMax = 1.5, g_zoomStep = 1.2;
static unsigned g_zoomDelayMs = 150;                               /* least time between two zoom levels */

#define MAX_ZOOM_ICONS 1024
typedef struct { uint8_t *icon; Pt pos, size, pref, min, max; int live; } ZoomIcon;
static struct {
    uint8_t *tree, *pane, *units, *lines;   /* bound research tree and its containers */
    int n; ZoomIcon it[MAX_ZOOM_ICONS];     /* zoom-1 geometry of its icons */
    int pending; Pt target;                 /* scroll position to set after the next layout passes */
    unsigned long long lastStep;            /* tick of the last zoom level */
} g_zm;

static int32_t iround(double r) { return (int32_t)(r < 0 ? r - 0.5 : r + 0.5); }
static int32_t zscale(int32_t v, double z) { return iround(v * z); }
static Pt pt_scale(Pt p, double z) { Pt r = { zscale(p.x, z), zscale(p.y, z) }; return r; }
static int pt_eq(Pt a, Pt b) { return a.x == b.x && a.y == b.y; }
static unsigned long long pt_pack(Pt p) { return (uint32_t)p.x | (unsigned long long)(uint32_t)p.y << 32; }

/* plausible std::vector [b, e) of at most max elements */
static int vec_ok(void *b, void *e, size_t stride, size_t max)
{
    if (!b || !e) return b == e;
    if ((uint8_t *)e < (uint8_t *)b) return 0;
    size_t n = (size_t)((uint8_t *)e - (uint8_t *)b);
    return n % stride == 0 && n / stride <= max;
}

/* the containers keep their order, so the search starts after the previous hit (one compare in the usual case) */
static ZoomIcon *zm_find(const uint8_t *icon)
{
    static int hint;
    for (int k = 0; k < g_zm.n; k++) {
        int i = (hint + k) % g_zm.n;
        if (g_zm.it[i].icon == icon) { hint = i + 1; return &g_zm.it[i]; }
    }
    return NULL;
}

/* children of a container, if its vector looks sane */
static int child_vec(uint8_t *dlg, uint8_t ***b, uint8_t ***e)
{
    *b = (uint8_t **)PTR(dlg, O_DLG_CHILD); *e = (uint8_t **)PTR(dlg, O_DLG_CHILD + 8);
    return vec_ok(*b, *e, sizeof(void *), 4 * MAX_ZOOM_ICONS);
}

static void zm_unbind(const char *why)
{
    if (!g_zm.tree) return;
    g_zm.tree = g_zm.pane = g_zm.units = g_zm.lines = NULL; g_zm.n = 0; g_zm.pending = 0;
    VLOG(20, "research zoom: tree released (%s)", why);
}

/* records the zoom-1 geometry right after LayoutInit placed the icons */
static void zm_capture(uint8_t *tree)
{
    zm_unbind("replaced by a new research tree");
    uint8_t *units = PTR(tree, O_TREE_UNITS), *lines = PTR(tree, O_TREE_LINES), *pane = PTR(tree, O_TREE_PANE), **b, **e;
    if (!units || !lines || !pane || VT(pane) != V_PANE || !child_vec(units, &b, &e)) {
        LOG_CAPPED(3, "research zoom: research tree containers not found - no zoom for this tree"); return;
    }
    int skipped = 0;
    for (; b < e; b++) {
        uint8_t *c = *b;
        if (!c || VT(c) != V_ICON) continue;
        if (g_zm.n >= MAX_ZOOM_ICONS) { skipped++; continue; }
        ZoomIcon *t = &g_zm.it[g_zm.n++];
        t->icon = c; t->pos = PT(c, O_DLG_POS); t->size = PT(c, O_DLG_SIZE);
        t->pref = PT(c, O_DLG_PREF); t->min = PT(c, O_DLG_MIN); t->max = PT(c, O_DLG_MAX); t->live = 0;
    }
    g_zm.tree = tree; g_zm.pane = pane; g_zm.units = units; g_zm.lines = lines;
    if (skipped) LOG_CAPPED(3, "research zoom: %d icons over the limit of %d do not zoom", skipped, MAX_ZOOM_ICONS);
    VLOG(20, "research zoom: tree bound (%d icons)", g_zm.n);
}

/* sets every live icon of the bound tree to zoom z (from its zoom-1 geometry) and rebuilds the lines */
static void zm_apply(double z)
{
    uint8_t **b, **e;
    if (!g_zm.tree || !child_vec(g_zm.units, &b, &e)) return;
    int one = z == 1.0, moved = 0, lines = 0;
    for (int i = 0; i < g_zm.n; i++) g_zm.it[i].live = 0;
    for (; b < e; b++) {                    /* only the container's current children are touched */
        uint8_t *ic = *b;
        ZoomIcon *t = zm_find(ic);
        if (!t || VT(ic) != V_ICON) continue;
        t->live = 1;
        Pt sz = pt_scale(t->size, z);
        if (sz.x < 4) sz.x = 4;
        if (sz.y < 4) sz.y = 4;
        /* the canvas measures its content with the preferred size: an unset one (0) follows the zoomed size */
        PT(ic, O_DLG_PREF) = one ? t->pref : (t->pref.x || t->pref.y) ? pt_scale(t->pref, z) : sz;
        PT(ic, O_DLG_MIN) = one ? t->min : pt_scale(t->min, z);
        PT(ic, O_DLG_MAX) = one ? t->max : pt_scale(t->max, z);
        if (!pt_eq(PT(ic, O_DLG_SIZE), sz)) ((SetSizeFn)VT(ic)[SL_SETSIZE])(ic, pt_pack(sz));
        Pt pos = pt_scale(t->pos, z);
        if (!pt_eq(PT(ic, O_DLG_POS), pos)) { PT(ic, O_DLG_POS) = pos; vcall(ic, SL_POSCHANGED); moved++; }
    }
    if (child_vec(g_zm.lines, &b, &e))
        for (; b < e; b++) {
            uint8_t *l = *b;
            if (!l || VT(l) != V_LINE) continue;
            ZoomIcon *ia = zm_find(PTR(l, O_LINE_A)), *ib = zm_find(PTR(l, O_LINE_B));
            if (ia && ib && ia->live && ib->live) { g_lineSetup(l, ia->icon, ib->icon); lines++; }
        }
    vcall(g_zm.units, SL_INVALIDATE);
    vcall(g_zm.lines, SL_INVALIDATE);
    VLOG(8, "research zoom: %d%% (%d icons moved, %d lines rebuilt)", (int)(z * 100 + 0.5), moved, lines);
}

/* the zoom level after `notches` wheel notches from z (notches < 0 = wheel up = in). 100% is always a stop. */
static double zm_next(double z, int notches)
{
    int steps = notches < 0 ? -notches : notches;
    if (steps > 10) steps = 10;
    for (int i = 0; i < steps; i++) {
        double n = notches < 0 ? z * g_zoomStep : z / g_zoomStep;
        if ((z - 1.0) * (n - 1.0) < 0 || (n > 0.98 && n < 1.02)) n = 1.0;   /* never skipped */
        z = n;
    }
    if (z < g_zoomMin) z = g_zoomMin;
    if (z > g_zoomMax) z = g_zoomMax;
    return z;
}

/* one wheel event, anchored at the mouse. Each level moves every icon and rebuilds every line, so notches arriving
   within zoom_delay ms of the last level are dropped. */
static void zm_wheel(int notches)
{
    unsigned long long now = rt_now();
    if (g_zm.lastStep && now - g_zm.lastStep < g_zoomDelayMs) return;
    double z = zm_next(g_zoom, notches);
    if (z == g_zoom) return;
    /* the content point P under the mouse moves to P * r: scrolling by P * (r - 1) keeps it under the mouse */
    Pt cur, loc, sc;
    g_cursor(&cur);
    g_toLocal(g_zm.units, &loc, &cur);      /* unitsContainer coordinates (scroll included) */
    g_getScroll(g_zm.pane, &sc);
    double r = z / g_zoom;
    g_zm.target.x = sc.x + zscale(loc.x, r - 1.0);
    g_zm.target.y = sc.y + zscale(loc.y, r - 1.0);
    g_zoom = z;
    zm_apply(z);
    g_setScroll(g_zm.pane, &g_zm.target, 0);   /* clamped to the old ranges; set again after the next layout passes */
    g_zm.pending = 2;
    g_zm.lastStep = now ? now : 1;
}

/* after the tree's LayoutInit: the icons and lines exist */
static void zm_layoutinit(uint8_t *tree)
{
    if (!tree || VT(tree) != V_TREE) return;
    zm_capture(tree);
    if (!g_zoomRemember) g_zoom = 1.0;
    if (g_zoom != 1.0) { zm_apply(g_zoom); VLOG(20, "research zoom: reopened at %d%%", (int)(g_zoom * 100 + 0.5)); }
}

/* scroll pane OnMouseWheel(notches), shared by every scroll pane: only the bound tree's pane zooms. 1 = swallowed. */
static int zm_pane_wheel(uint8_t *pane, int notches)
{
    if (!pane || pane != g_zm.pane || (g_zoomKey && !rt_key_held(g_zoomKey))) return 0;
    zm_wheel(notches);
    return 1;
}

/* after eScrollPaneLayout::Arrange(pane): the scroll ranges are set, so a pending scroll position fits now */
static void zm_pane_arranged(uint8_t *pane)
{
    if (g_zm.pending && pane && pane == g_zm.pane) { g_zm.pending--; g_setScroll(pane, &g_zm.target, 0); }
}

/* zoom settings; the percentages and the delay are clamped to sane ranges */
static void zm_read_ini(void)
{
    static const struct { const char *name; int vk; const char *label; } keys[] = {
        { "ctrl", 0x11, "ctrl+wheel" }, { "shift", 0x10, "shift+wheel" }, { "alt", 0x12, "alt+wheel" },   /* VK_* */
    };
    g_zoomRemember = ini_int("zoom_remember", 1);
    g_zoomMin      = clampi(ini_int("zoom_min", 40), 20, 100) / 100.0;
    g_zoomMax      = clampi(ini_int("zoom_max", 150), 100, 300) / 100.0;
    g_zoomStep     = 1.0 + clampi(ini_int("zoom_step", 20), 2, 100) / 100.0;
    g_zoomDelayMs  = (unsigned)clampi(ini_int("zoom_delay", 150), 0, 1000);
    char key[16]; ini_str("zoom_modifier", "ctrl", key, sizeof key);
    g_zoomKey = 0; g_zoomKeyLabel = "wheel";
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
        if (!_stricmp(key, keys[i].name)) { g_zoomKey = keys[i].vk; g_zoomKeyLabel = keys[i].label; }
}
