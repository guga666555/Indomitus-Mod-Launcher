/*
 * GEM ResearchTree 0.3 - features: section bands, section labels, active tab mark.
 * 0.4: the bands and labels are OFF by default (sections=0, section_labels=0) and the staged layout no longer has
 * their widgets (Alex, Dec 13 2026: back to the plain background). The code stays: with sections=1 and no rt_sec_canvas
 * in the layout it logs that and does nothing. The ACTIVE TAB MARK does not depend on any of it: it needs the [tabs]
 * rows, the row pitch and the scroll position only (sec_which), and so do the doctrine buttons (rt_ui.c).
 *
 * Sections = the [tabs] lines of the ini (<army>=Label:row,...): section i runs from its row to the next section's
 * row. Each gets a tinted band BEHIND the icons and lines that scrolls and zooms with the tree, its label at the
 * band's top-left, and the tab of the section at the top of the view is marked.
 *
 * Layout widgets (DynamicCampaignResearchTree.xml, staged under mod\; all hidden in the XML, so a game without this
 * dll shows none of it):
 *   rt_sec_canvas            a <Panel> with NO layout attribute, the FIRST child of <ScrollableContent> (before
 *                            linesContainer): the content's stack layout stretches it over the whole sheet and it is
 *                            drawn first = behind lines and icons. A Panel without a layout never moves its children.
 *     rt_sec_1 .. rt_sec_8         PictureDialogs inside it (zoomMode="stretch"): band N = the N-th [tabs] entry.
 *                                  rt_sec_<army>_N is looked up first (per-army art).
 *     rt_sec_label_1 .. _8         StaticTexts inside it: the section names
 *   rt_secbg_1 .. rt_secbg_8 PictureDialogs behind the scroll pane: the fixed backdrop of mode 2 (sections=2), one
 *                            shown at a time
 * No hook of its own: tree[69] Bind finds the widgets (ui_bind), tree[19] LayoutInit does the first fit, tree[30]
 * Draw compares a few values per frame and refits only when one changed (zoom step, pane resize, preview toggle,
 * another dll's zoom) and looks at the scroll position for the active section; tree[0] / [62] release everything.
 * Only the 0.2 primitives touch a widget: position field + vt[14], SetSize vt[16], visible flag + vt[5], SetText.
 * Two things are set that the XML cannot say: the holder's preferred size is pinned to 1 x 1 (else the bands would
 * feed back into the scroll range: eDialog::GetPreferredSize of a layout-less panel = the box of its children), and
 * the bands' mouse-target bit is cleared (eDialog::DialogAt would otherwise return a band for a click on an empty
 * spot of the tree; panels and static texts have it cleared by the engine).
 * Any check that fails leaves every picture hidden as the XML declares it: the tree is then exactly 0.2's.
 */
#define MAX_SEC MAX_TABS
static int g_secMode = 0;                               /* sections=: 0 off (0.4 default), 1 scrolling bands, 2 fixed backdrop per section */
static char g_secCanvas[48] = "rt_sec_canvas", g_secPrefix[32] = "rt_sec_", g_secBgPrefix[32] = "rt_secbg_", g_secLabPrefix[32] = "rt_sec_label_";
static int g_secMargin = -1;                            /* band top above its first row, px at 100 %; -1 = IconGap / 2 */
static int g_secLabX = 12, g_secLabY = 4;               /* label offset from the band's left edge / its first row */
static int g_tabLine = 25;                              /* the active section is the one at this % of the view height */
static char g_tabFmt[64] = "<c(ffd24a)>%s";             /* text of the active tab */

typedef struct { double zoom; int pitch, iconH, n; Pt hpos, hsize, upos, usize; int vx0, vx1; } SecKey;   /* what a fit depends on */
static struct {
    uint8_t *holder, *seen;                             /* rt_sec_canvas accepted / as found at Bind (accepted or not) */
    uint8_t *pic[MAX_SEC], *lab[MAX_SEC], *bgp[MAX_SEC]; int nPic, nLab, nBg;
    int labSized[MAX_SEC];
    const TabList *tl; int n, order[MAX_SEC];           /* the army's sections; their indices by row */
    int ready, fitted; SecKey key;                      /* LayoutInit seen; the values of the last fit */
    unsigned waitLab;                                   /* labels the last fit could not measure yet (bit per label) */
    int active, forced, forcedY, marked;                /* active section; the tab clicked + the scroll y it gave; tab that carries the mark */
} g_sec = { .active = -1, .forced = -1, .marked = -1 };

static void sec_unbind(void)
{
    memset(&g_sec, 0, sizeof g_sec);
    g_sec.active = g_sec.forced = g_sec.marked = -1;
}

static int sec_wants_pitch(void) { return g_on[FE_SECTIONS] && g_sec.n > 0; }

/* Bind again on the same tree: are the layout's section widgets still the objects that were bound? */
static int sec_same_widgets(uint8_t *tree)
{
    if (!g_on[FE_SECTIONS] || g_secMode != 1) return 1;
    uint8_t *h = find_child(tree, g_secCanvas);
    return (h == tree ? NULL : h) == g_sec.seen;
}

/* the sections' indices by row (stable: two on one row keep the ini order) */
static void sec_sort(const TabList *tl, int *order)
{
    for (int i = 0; tl && i < tl->n; i++) {
        int k = i;
        while (k > 0 && tl->t[order[k - 1]].row > tl->t[i].row) { order[k] = order[k - 1]; k--; }
        order[k] = i;
    }
}

/* a band / label / backdrop: never the mouse target, hidden until placed */
static void sec_quiet(uint8_t *d)
{
    U8(d, O_DLG_HIT) &= (uint8_t)~DLG_HIT_BIT;
    dlg_set_visible(d, 0);
}

/* after the tree's Bind (from ui_bind; g_sec was just zeroed) */
static void sec_bind(uint8_t *tree, int haveArmy)
{
    sec_unbind();
    g_sec.tl = haveArmy ? tablist_of(g_ui.army) : NULL;            /* the sections themselves: the active tab mark and the doctrine buttons use them too */
    g_sec.n = g_sec.tl ? g_sec.tl->n : 0;
    sec_sort(g_sec.tl, g_sec.order);
    if (!g_on[FE_SECTIONS]) return;                                /* bands off: no widget is looked up or touched */
    char id[112];
    for (int i = 0; g_secMode == 2 && i < MAX_SEC; i++) {            /* the fixed backdrop's pictures: only in that mode */
        snprintf(id, sizeof id, "%s%d", g_secBgPrefix, i + 1);
        uint8_t *p = find_child(tree, id);
        if (!p || p == tree || VT(p) != V_PICTURE) break;
        sec_quiet(p); g_sec.bgp[g_sec.nBg++] = p;
    }
    if (g_secMode != 1) {
        if (!g_sec.nBg) LOG_CAPPED(3, "sections: the tree layout has no \"%s1\" PictureDialog (DynamicCampaignResearchTree.xml) - no backdrop", g_secBgPrefix);
        else VLOG(6, "sections: %d backdrop picture(s), %d section(s) for army \"%s\"", g_sec.nBg, g_sec.n, g_ui.army);
        return;
    }
    uint8_t *h = find_child(tree, g_secCanvas);
    if (h == tree) h = NULL;
    g_sec.seen = h;
    if (!h) { LOG_CAPPED(3, "sections: the tree layout has no \"%s\" Panel (DynamicCampaignResearchTree.xml) - no bands", g_secCanvas); return; }
    if (VT(h) != V_PANEL) {
        LOG_CAPPED(3, "sections: \"%s\" is not a plain Panel (vtable exe+0x%llX) - no bands", g_secCanvas, in_image(VT(h)) ? EXE_OFF(VT(h)) : 0ULL);
        return;
    }
    /* same parent as the icons' container, and before both it and the lines' container = drawn behind them */
    uint8_t *units = PTR(tree, O_TREE_UNITS), *lines = PTR(tree, O_TREE_LINES), *par = PTR(h, O_DLG_PARENT), **b, **e;
    int ih = -1, iu = -1, il = -1;
    if (par && units && child_vec(par, &b, &e))
        for (int i = 0; b + i < e; i++) { if (b[i] == h) ih = i; else if (b[i] == units) iu = i; else if (b[i] == lines) il = i; }
    if (ih < 0 || iu < 0 || il < 0 || ih > iu || ih > il) {
        LOG_CAPPED(3, "sections: \"%s\" is not the first thing inside the scroll content (it must come before linesContainer) - no bands", g_secCanvas);
        return;
    }
    PT(h, O_DLG_PREF) = (Pt){ 1, 1 };                              /* pinned: the bands must not count for the sheet size */
    g_sec.holder = h;
    for (int i = 0; i < MAX_SEC; i++) {
        uint8_t *p = NULL;
        if (haveArmy) { snprintf(id, sizeof id, "%s%s_%d", g_secPrefix, g_ui.army, i + 1); p = find_child(h, id); }
        if (!p || p == h) { snprintf(id, sizeof id, "%s%d", g_secPrefix, i + 1); p = find_child(h, id); }
        if (!p || p == h || VT(p) != V_PICTURE || PTR(p, O_DLG_PARENT) != h) break;
        sec_quiet(p); g_sec.pic[g_sec.nPic++] = p;
    }
    for (int i = 0; g_on[FE_SECLABELS] && i < MAX_SEC; i++) {
        snprintf(id, sizeof id, "%s%d", g_secLabPrefix, i + 1);
        uint8_t *l = find_child(h, id);
        if (!l || l == h || VT(l) != V_STEXT || PTR(l, O_DLG_PARENT) != h) break;
        sec_quiet(l); g_sec.lab[g_sec.nLab++] = l;
        if (i < g_sec.n) {
            char text[128]; ui_label(g_sec.tl->t[i].label, NULL, text, sizeof text);
            MsString s; ms_view(&s, text, strlen(text));
            g_stSetText(l, &s);                                    /* copies the text */
        }
    }
    if (!g_sec.nPic) LOG_CAPPED(3, "sections: \"%s\" holds no \"%s1\" PictureDialog - no bands", g_secCanvas, g_secPrefix);
    VLOG(6, "sections: %d band picture(s), %d label(s) for army \"%s\" (%d section(s))", g_sec.nPic, g_sec.nLab, g_ui.army, g_sec.n);
}

static void sec_hide_bands(void)
{
    for (int i = 0; i < g_sec.nPic; i++) dlg_set_visible(g_sec.pic[i], 0);
    for (int i = 0; i < g_sec.nLab; i++) dlg_set_visible(g_sec.lab[i], 0);
}

/* The view (the tree's scroll pane) in the holder's coordinates: left and right edge. 0 = the pane is not one of the
   holder's parents, or its numbers are not sane: then only the sheet counts. */
static int sec_viewport(uint8_t *h, uint8_t *pane, int *x0, int *x1)
{
    if (!h || !pane || VT(pane) != V_PANE) return 0;
    long long x = 0; uint8_t *d = h;
    for (int i = 0; i < 8 && d && d != pane; i++) { x += PT(d, O_DLG_POS).x; d = PTR(d, O_DLG_PARENT); }
    int w = PT(pane, O_DLG_SIZE).x;
    if (d != pane || w < 1 || w > 16384 || x < -1000000 || x > 16384) return 0;
    *x0 = (int)-x; *x1 = (int)-x + w;
    return 1;
}

static SecKey sec_key(void)
{
    SecKey k; memset(&k, 0, sizeof k);
    uint8_t *units = PTR(g_ui.tree, O_TREE_UNITS);
    k.zoom = tab_zoom(); k.pitch = g_ui.pitch; k.iconH = g_ui.iconH; k.n = g_sec.n;
    k.hpos = PT(g_sec.holder, O_DLG_POS); k.hsize = PT(g_sec.holder, O_DLG_SIZE);
    if (units) { k.upos = PT(units, O_DLG_POS); k.usize = PT(units, O_DLG_SIZE); }
    /* A sheet narrower than the view (the lower zoom steps): the bands cover the view's width too. Kept as "how far
       the view reaches past the holder" on each side, 0 = not past it, so scrolling a wide sheet changes nothing. */
    int v0, v1;
    if (sec_viewport(g_sec.holder, PTR(g_ui.tree, O_TREE_PANE), &v0, &v1)) { k.vx0 = v0 < 0 ? v0 : 0; k.vx1 = v1 > k.hsize.x ? v1 : 0; }
    return k;
}

/* Band tops / bottoms in the holder's coordinates, sections in row order. A band starts `margin` (px at 100 %) above
   its first row - where a tab click scrolls to (tab_scroll_y) - and ends where the next one starts; the last ends
   at the sheet's bottom H, and none goes past it. bottom <= top = no band (two sections on one row, a row past the
   sheet). */
static void sec_layout(const TabList *tl, const int *order, int n, int pitch, int margin, double z, int offY, int H, int *top, int *bottom)
{
    for (int k = 0; k < n; k++) {
        int t = tab_scroll_y(tl->t[order[k]].row, pitch, z) - zscale(margin, z);
        top[k] = (t < 0 ? 0 : t) + offY;
    }
    for (int k = 0; k < n; k++) bottom[k] = k + 1 < n && top[k + 1] < H ? top[k + 1] : H;
}

/* position / size written only when different: a fit of an unchanged tree calls nothing */
static void sec_move(uint8_t *d, int x, int y)
{
    Pt p = { x, y };
    if (!pt_eq(PT(d, O_DLG_POS), p)) { PT(d, O_DLG_POS) = p; vcall(d, SL_POSCHANGED); }
}
static void sec_size(uint8_t *d, int w, int h)
{
    Pt s = { w, h };
    if (!pt_eq(PT(d, O_DLG_SIZE), s)) ((SetSizeFn)VT(d)[SL_SETSIZE])(d, pt_pack(s));
}

/* a label takes the size its text needs (eDialog::GetPreferredSize: no preferred size set = the text's measure).
   0 = the label's own LayoutInit has not run (no text style object: the engine's measure would read a null pointer):
   it is not measured and stays hidden; asked again at the next fit. */
static int sec_label_size(int i)
{
    if (g_sec.labSized[i]) return 1;
    if (!dlg_text_ready(g_sec.lab[i])) {
        g_sec.waitLab |= 1u << i;                       /* the Draw hook fits again once it is */
        LOG_CAPPED(3, "sections: label %d is not initialised yet (no text style) - not shown until it is", i + 1);
        return 0;
    }
    g_sec.labSized[i] = 1;
    Pt pr = { 0, 0 };
    g_getPref(g_sec.lab[i], &pr);
    if (pr.x < 1 || pr.x > 4096 || pr.y < 1 || pr.y > 1024) { LOG_CAPPED(3, "sections: label %d measures %d x %d - 400 x 40 used", i + 1, pr.x, pr.y); pr = (Pt){ 400, 40 }; }
    sec_size(g_sec.lab[i], pr.x, pr.y);
    return 1;
}

/* The label's x: `x0`, or right of the icons that stand in its way. The labels are drawn BEHIND the icons, so an icon
   on the label's rows that starts near the left edge (tg "Squads": an entry in column 1) would cover the text.
   Holder coordinates; `off` = the icons' container in the holder. No free place on the sheet = x0. */
static int sec_label_x(uint8_t *units, Pt off, int x0, int y, Pt size, int W)
{
    uint8_t **b, **e;
    if (!units || !child_vec(units, &b, &e)) return x0;
    int x = x0;
    for (int pass = 0; pass < 64; pass++) {
        int moved = 0;
        for (uint8_t **c = b; c < e; c++) {
            if (!*c || VT(*c) != V_ICON) continue;
            Pt p = PT(*c, O_DLG_POS), s = PT(*c, O_DLG_SIZE);
            int ix = p.x + off.x, iy = p.y + off.y;
            if (iy >= y + size.y || iy + s.y <= y) continue;               /* not on the label's rows */
            if (ix >= x + size.x + 8 || ix + s.x <= x) continue;           /* clear of it */
            x = ix + s.x + 12; moved = 1;
        }
        if (!moved) return x + size.x <= W ? x : x0;
    }
    return x0;
}

static void sec_fit(const char *why)
{
    uint8_t *h = g_sec.holder, *tree = g_ui.tree;
    if (!h || !tree) return;
    g_sec.key = sec_key(); g_sec.fitted = 1; g_sec.waitLab = 0;
    const TabList *tl = g_sec.tl; int n = g_sec.n;
    if (!tl || !n || !g_sec.nPic) { sec_hide_bands(); return; }
    if (g_ui.pitch <= 0) { LOG_CAPPED(3, "sections: row pitch unknown - bands hidden; set tab_row_pitch in the ini"); sec_hide_bands(); return; }
    if (PTR(h, O_PANEL_LAYOUT)) { LOG_CAPPED(3, "sections: \"%s\" has a layout manager - no bands", g_secCanvas); sec_hide_bands(); return; }
    const SecKey *k = &g_sec.key;
    int gap = g_ui.iconH > 0 && g_ui.pitch > g_ui.iconH ? g_ui.pitch - g_ui.iconH : 0;
    int m = g_secMargin < 0 ? gap / 2 : g_secMargin;
    Pt off = { k->upos.x - k->hpos.x, k->upos.y - k->hpos.y };
    int W = k->hsize.x, H = k->hsize.y;                            /* the sheet: the holder, the icons' container, the icons */
    if (k->usize.x + off.x > W) W = k->usize.x + off.x;
    if (k->usize.y + off.y > H) H = k->usize.y + off.y;
    uint8_t *units = PTR(tree, O_TREE_UNITS), **cb, **ce;
    if (units && child_vec(units, &cb, &ce))
        for (; cb < ce; cb++) {
            if (!*cb || VT(*cb) != V_ICON) continue;
            Pt p = PT(*cb, O_DLG_POS), s = PT(*cb, O_DLG_SIZE);
            if (p.x + s.x + off.x > W) W = p.x + s.x + off.x;
            if (p.y + s.y + off.y > H) H = p.y + s.y + off.y;
        }
    int X = k->vx0, R = k->vx1 > W ? k->vx1 : W;                   /* the bands' left / right edge: the sheet and the view */
    int top[MAX_SEC], bot[MAX_SEC], shown = 0;
    sec_layout(tl, g_sec.order, n, g_ui.pitch, m, k->zoom, off.y, H, top, bot);
    char tops[160]; size_t tn = 0; tops[0] = 0;
    for (int q = 0; q < n; q++) {
        int i = g_sec.order[q];
        uint8_t *p = i < g_sec.nPic ? g_sec.pic[i] : NULL, *l = i < g_sec.nLab ? g_sec.lab[i] : NULL;
        int vis = p && R > X && bot[q] > top[q];
        if (vis) {
            sec_move(p, X, top[q]); sec_size(p, R - X, bot[q] - top[q]);
            Pt got = PT(p, O_DLG_SIZE);
            if (got.x != R - X || got.y != bot[q] - top[q]) LOG_CAPPED(3, "sections: band %d kept size %dx%d (asked %dx%d)", i + 1, got.x, got.y, R - X, bot[q] - top[q]);
            shown++;
            if (tn + 16 < sizeof tops) tn += (size_t)snprintf(tops + tn, sizeof tops - tn, "%s%d", tn ? ", " : "", top[q]);
        }
        if (p) dlg_set_visible(p, vis);
        if (l) {
            int lv = vis && sec_label_size(i);
            if (lv) {
                int ly = tab_scroll_y(tl->t[i].row, g_ui.pitch, k->zoom) + off.y + g_secLabY;
                int lx = sec_label_x(units, off, g_secLabX, ly, PT(l, O_DLG_SIZE), R);
                if (lx != g_secLabX) VLOG(16, "sections: label %d moved right to x %d (an icon stands on its place at x %d)", i + 1, lx, g_secLabX);
                sec_move(l, lx, ly);
            }
            dlg_set_visible(l, lv);
        }
    }
    for (int i = n; i < g_sec.nPic; i++) dlg_set_visible(g_sec.pic[i], 0);
    for (int i = n; i < g_sec.nLab; i++) dlg_set_visible(g_sec.lab[i], 0);
    if (n > g_sec.nPic) LOG_CAPPED(3, "sections: [tabs] %s has %d sections, the layout only %d band pictures - the rest gets no band", g_ui.army, n, g_sec.nPic);
    VLOG(40, "sections: %d band(s) fitted (%s): zoom %d%%, pitch %d, sheet %dx%d, bands x %d..%d, tops %s", shown, why, (int)(k->zoom * 100 + 0.5), g_ui.pitch,
         W, H, X, R, tops);
}

/* after the tree's LayoutInit and the zoom's: the icons exist, the row pitch is known */
static void sec_layoutinit(uint8_t *tree)
{
    if (!tree || tree != g_ui.tree) return;
    g_sec.ready = 1;
    if (g_on[FE_SECTIONS] && g_secMode == 1 && g_sec.holder) sec_fit("layout");
}

/* `text` as the active tab / the selected doctrine button shows it */
static void sec_fmt(char *out, size_t n, const char *text) { snprintf(out, n, g_tabFmt, text); }

/* the active tab: its button shows tab_active_format, the one before its plain text again */
static void sec_mark(int act)
{
    if (!g_on[FE_TABMARK]) return;
    if (g_sec.marked >= 0 && g_sec.marked < g_ui.nTabs) btn_text(g_ui.tab[g_sec.marked], g_ui.tabText[g_sec.marked]);
    g_sec.marked = -1;
    if (act < 0 || act >= g_ui.nTabs) return;
    char b[224]; sec_fmt(b, sizeof b, g_ui.tabText[act]);
    btn_text(g_ui.tab[act], b);
    g_sec.marked = act;
}

/* The section at a scroll position: the last one (by row) that starts at or above the reference line, which is
   tab_active_line percent down the view. Sections = the [tabs] rows alone, whatever doctrine is selected. */
static int sec_at(const TabList *tl, const int *order, int n, int pitch, double z, int scrollY, int viewH, int linePct)
{
    int ref = scrollY + (int)((long long)viewH * linePct / 100);
    int act = order[0];
    for (int q = 1; q < n; q++) if (tab_scroll_y(tl->t[order[q]].row, pitch, z) <= ref) act = order[q];
    return act;
}

/* which section is in view (index into the army's [tabs] line; -1 = not known); a tab just clicked - or the section a
   doctrine jump went to - stays the one while the scroll has not moved (the pane clamps the scroll at the sheet's
   bottom: the last sections can not reach the line; a doctrine's row may sit near its section's end) */
static int sec_which(uint8_t *tree, int *scrollY)
{
    const TabList *tl = g_sec.tl; int n = g_sec.n;
    uint8_t *pane = tree ? PTR(tree, O_TREE_PANE) : NULL;
    if (!tl || !n || g_ui.pitch <= 0 || !pane || VT(pane) != V_PANE) return -1;
    Pt sc; g_getScroll(pane, &sc);
    if (scrollY) *scrollY = sc.y;
    if (g_sec.forced >= 0 && sc.y == g_sec.forcedY) return g_sec.forced;
    g_sec.forced = -1;
    return sec_at(tl, g_sec.order, n, g_ui.pitch, tab_zoom(), sc.y, PT(pane, O_DLG_SIZE).y, g_tabLine);
}

static void sec_active(uint8_t *tree)
{
    const TabList *tl = g_sec.tl;
    Pt sc = { 0, 0 };
    int act = sec_which(tree, &sc.y);
    if (act < 0) return;
    if (act == g_sec.active) return;
    g_sec.active = act;
    sec_mark(act);
    if (g_on[FE_SECTIONS] && g_secMode == 2)
        for (int i = 0; i < g_sec.nBg; i++) dlg_set_visible(g_sec.bgp[i], i == act);
    VLOG(20, "tabs: active section \"%s\" (scroll y %d)", tl->t[act].label, sc.y);
}

static void sec_tab_clicked(int tab, int scrollY)
{
    if (tab < 0 || tab >= g_sec.n) return;
    g_sec.forced = tab; g_sec.forcedY = scrollY;
}

/* every frame the tree is drawn (merged tree[30] hook), before the engine draws */
static void sec_frame(uint8_t *tree)
{
    if (!tree || tree != g_ui.tree || !g_sec.ready) return;
    if (g_on[FE_SECTIONS] && g_secMode == 1 && g_sec.holder) {
        SecKey k = sec_key();
        int late = 0;                                   /* a label that had no text style at the last fit has one now */
        for (int i = 0; g_sec.waitLab && i < g_sec.nLab; i++) late |= (g_sec.waitLab >> i & 1) && dlg_text_ready(g_sec.lab[i]);
        if (!g_sec.fitted || late || memcmp(&k, &g_sec.key, sizeof k)) sec_fit(late ? "label ready" : "frame");
    }
    if ((g_on[FE_TABMARK] && g_ui.nTabs > 0) || (g_on[FE_SECTIONS] && g_secMode == 2 && g_sec.nBg)) sec_active(tree);
}

/* exactly one %s and no other % */
static int fmt_one_s(const char *f)
{
    int n = 0;
    for (; *f; f++) if (*f == '%') { if (f[1] != 's') return 0; n++; f++; }
    return n == 1;
}

/* a signed ini number (GetPrivateProfileInt is documented for unsigned values only) */
static int ini_sint(const char *key, int def)
{
    char b[32], d[16]; snprintf(d, sizeof d, "%d", def);
    ini_str(key, d, b, sizeof b);
    char *e; long v = strtol(b, &e, 10);
    while (*e == ' ' || *e == '\t') e++;
    return e == b || *e ? def : v < -100000 ? -100000 : v > 100000 ? 100000 : (int)v;
}

static void sec_name(const char *key, const char *def, char *out, size_t n)
{
    ini_str(key, def, out, n);
    int ok = out[0] != 0;
    for (const char *c = out; ok && *c; c++) ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_';
    if (!ok) { logf_("ini: %s must be a widget id (letters, digits, _) - \"%s\" used", key, def); snprintf(out, n, "%s", def); }
}

static void sec_read_ini(void)
{
    g_secMode = clampi(ini_int("sections", 0), 0, 2);
    sec_name("section_canvas", "rt_sec_canvas", g_secCanvas, sizeof g_secCanvas);
    sec_name("section_prefix", "rt_sec_", g_secPrefix, sizeof g_secPrefix);
    sec_name("section_backdrop_prefix", "rt_secbg_", g_secBgPrefix, sizeof g_secBgPrefix);
    sec_name("section_label_prefix", "rt_sec_label_", g_secLabPrefix, sizeof g_secLabPrefix);
    g_secMargin = clampi(ini_sint("section_top_margin", -1), -1, 4096);
    g_secLabX = clampi(ini_sint("section_label_x", 12), -4096, 4096);
    g_secLabY = clampi(ini_sint("section_label_y", 4), -4096, 4096);
    g_tabLine = clampi(ini_int("tab_active_line", 25), 0, 90);
    ini_str("tab_active_format", "<c(ffd24a)>%s", g_tabFmt, sizeof g_tabFmt);
    if (!fmt_one_s(g_tabFmt)) { logf_("ini: tab_active_format must hold exactly one %%s and no other %% - the default is used"); strcpy(g_tabFmt, "<c(ffd24a)>%s"); }
}
