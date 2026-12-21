/*
 * GEM ResearchTree - feature: research tree unit preview + library guard.
 * Port of gem_conquestui.c 0.4.3 section 1 (Guga): rp_apply / rp_unbind / rp_preview / hk_tree_bind / hk_tree_notify /
 * hk_lib_event / hk_icon_disabled / hk_icon_statemap, lines 803-946. Same state machine; the hooks themselves are the
 * merged ones in rt_hooks.c, which call the pv_* parts below.
 *
 * Clicking a unit node shows that unit in the tree layout's "inspector" (an eGUI_MultiplayerLibrary). Researched nodes
 * become clickable for the preview but can not be (de)selected for research.
 * Library guard: a multiplayer library nobody started crashes the game on its first scene event (OnEvent uses the
 * render engine created by Start without a null check). The guard passes the 4 engine-using events of an engine-less
 * library to eDialog::OnEvent only.
 * 0.8 unit cost line: a unit click also fills the layout's "unit_cost" strip (MP + CP, as the army page's buy card shows
 * them; the card hides both while the unit is not researched). A node with no unit hides it.
 */
static char g_inspectorName[64] = "inspector";

static struct {
    uint8_t *tree, *lib, *units;   /* bound research tree, its inspector, its unitsContainer */
    void *tpl;                     /* template to show (NULL = clear) */
    int bound, clicked, pending, busy;
} g_pv;

static void vcall(void *o, int slot) { ((ThisFn)VT(o)[slot])(o); }
static int tg_hides(const uint8_t *lib);               /* rt_ui.c: the preview toggle has this library hidden */
static void dlg_set_visible(uint8_t *d, int v);        /* rt_ui.c */
static int dlg_text_ready(const uint8_t *d);           /* rt_ui.c */

/* ---- 0.8 unit cost line ---- */
static char g_costPanel[64] = "unit_cost", g_costMp[64] = "unit_cost_mp", g_costCp[64] = "unit_cost_cp";
static struct { uint8_t *panel, *mp, *cp; } g_cost;

/* a price as the cards print it: whole number, one decimal only when there is one */
static void cost_fmt(float v, char *out, size_t n)
{
    if (!(v > -1.0e7f && v < 1.0e7f)) { snprintf(out, n, "?"); return; }   /* NaN / absurd */
    int t = (int)(v * 10.0f + (v < 0 ? -0.5f : 0.5f));
    if (t % 10 == 0) snprintf(out, n, "%d", t / 10);
    else snprintf(out, n, "%s%d.%d", t < 0 ? "-" : "", (t < 0 ? -t : t) / 10, (t < 0 ? -t : t) % 10);
}

static uint8_t *find_child(void *dlg, const char *name)
{
    MsString s; ms_view(&s, name, strlen(name));
    return g_findChild(dlg, &s);
}

/* the strip and its two texts (eStaticText) in the tree layout; none = no cost line (one log line) */
static void cost_bind(uint8_t *tree)
{
    memset(&g_cost, 0, sizeof g_cost);
    if (!g_on[FE_COST]) return;
    uint8_t *pn = find_child(tree, g_costPanel), *mp = find_child(tree, g_costMp), *cp = find_child(tree, g_costCp);
    if (!pn || pn == tree || !mp || !cp || VT(mp) != V_STEXT || VT(cp) != V_STEXT) {
        LOG_CAPPED(2, "unit cost: the tree layout has no \"%s\" strip with the texts \"%s\" / \"%s\" - no cost line", g_costPanel, g_costMp, g_costCp);
        return;
    }
    g_cost.panel = pn; g_cost.mp = mp; g_cost.cp = cp;
    dlg_set_visible(pn, 0);                            /* nothing clicked yet */
    VLOG(4, "unit cost: line bound (%s)", g_costPanel);
}

static int cost_text(uint8_t *t, const char *s)
{
    if (!dlg_text_ready(t)) return 0;
    MsString m; ms_view(&m, s, strlen(s));
    g_stSetText(t, &m);                                /* copies the text */
    return 1;
}

/* a unit clicked: its MP and CP on the strip; no unit (a tech node, a key with no roster entry): strip hidden */
static void cost_show(void *tpl)
{
    if (!g_on[FE_COST] || !g_cost.panel) return;
    dlg_set_visible(g_cost.panel, 0);                  /* hidden while the texts change: showing it again relays the strip out */
    if (!tpl) return;
    char mp[24], cp[24];
    float m = g_getCost(tpl, NULL), c = *(const float *)((const uint8_t *)tpl + O_UNIT_CP);
    cost_fmt(m, mp, sizeof mp); cost_fmt(c, cp, sizeof cp);
    if (!cost_text(g_cost.mp, mp) || !cost_text(g_cost.cp, cp)) { LOG_CAPPED(2, "unit cost: texts not initialised yet - line left hidden"); return; }
    dlg_set_visible(g_cost.panel, 1);
    VLOG(40, "unit cost: %s MP, %s CP", mp, cp);
}

static void pv_apply(void)
{
    if (!g_pv.bound || !g_pv.pending || g_pv.busy) return;
    uint8_t *lib = g_pv.lib;
    if (g_on[FE_TOGGLE] && tg_hides(lib)) return;      /* hidden by the toggle: kept pending, shown when it comes back */
    if (!U8(lib, O_LIB_READY)) return;                 /* 3D scene not ready: retried on its "ready" event */
    g_pv.pending = 0; g_pv.busy = 1;
    if (g_pv.tpl) {
        if (PTR(lib, O_LIB_CUR) != g_pv.tpl) g_libClear(lib);
        g_showTemplate(lib, g_pv.tpl);
        VLOG(40, "research preview: showing template %p", g_pv.tpl);
    } else {
        g_libClear(lib);
        VLOG(40, "research preview: node has no unit template - cleared");
    }
    g_pv.busy = 0;
}

static void pv_unbind(const char *why)
{
    if (!g_pv.tree) return;
    memset(&g_pv, 0, sizeof g_pv);
    memset(&g_cost, 0, sizeof g_cost);
    VLOG(40, "research preview: inspector detached (%s)", why);
}

/* an icon was clicked: its unit's template (by the icon's name = the research key), or NULL for a non-unit node */
static void pv_click(uint8_t *icon)
{
    void *tpl = NULL;
    uint8_t *node = PTR(icon, O_ICON_NODE);
    if (node && node[0] == 0) {                        /* unit node */
        _Alignas(16) uint8_t tag[0x80];
        memset(tag, 0, sizeof tag);
        g_tagFromStr(tag, (const MsString *)(icon + O_DLG_NAME));
        tpl = g_configLookup(tag);
        g_tagDtor(tag);
    }
    g_pv.tpl = tpl; g_pv.clicked = 1; g_pv.pending = 1;
    cost_show(tpl);                                    /* 0.8: shown at once, also while the preview is hidden or loading */
    pv_apply();
}

/* after the tree's Bind. Tree vt[19] (layout init) runs the base layout init, which loads the XML and calls Bind; the
   icons are created afterwards, so the binding is complete before the first icon exists. */
static void pv_bind(uint8_t *tree)
{
    if (!tree || VT(tree) != V_TREE) return;
    uint8_t *insp = find_child(tree, g_inspectorName);
    if (!insp || VT(insp) != V_LIB) {
        LOG_CAPPED(3, "research preview: the tree layout has no \"%s\" multiplayer library (DynamicCampaignResearchTree.xml)", g_inspectorName);
        return;
    }
    if (g_pv.bound && g_pv.tree == tree && g_pv.lib == insp) return;
    uint8_t *owner = PTR(tree, O_TREE_OWNER);
    if (!owner || VT(owner) != V_VIEW) { LOG_CAPPED(3, "research preview: research tree owner is not the campaign view"); return; }
    uint8_t *prep = PTR(owner, O_VIEW_PREP);
    if (!prep || VT(prep) != V_LIB || prep == insp) { LOG_CAPPED(3, "research preview: campaign view inspector not found"); return; }
    if (g_pv.tree) pv_unbind("replaced by a new research tree");
    g_pv.tree = tree; g_pv.lib = insp; g_pv.units = PTR(tree, O_TREE_UNITS);
    g_libStart(insp);                                  /* allocates the inspector scene that SetContext/Clear use */
    g_libCtx(insp, prep + O_LIB_CTX);                  /* same faction/army context as the campaign page inspector */
    g_pv.bound = 1;
    VLOG(40, "research preview: inspector bound (tree %p, library %p, scene ready %u)", (void *)tree, (void *)insp, U8(insp, O_LIB_READY));
    cost_bind(tree);
    pv_apply();
}

static int pv_is_tree_icon(uint8_t *icon)
{
    return icon && g_pv.tree && VT(icon) == V_ICON && g_pv.units && PTR(icon, O_DLG_PARENT) == g_pv.units;
}

/* tree Notify. 1 = handled here (*r is the result), 0 = not ours: the caller runs the original. */
static int pv_notify(uint8_t *tree, uint8_t *ev, void *a3, void *a4, AnyFn orig, void **r)
{
    if (!g_pv.bound || tree != g_pv.tree || !ev) return 0;
    uint32_t code = U32(ev, EV_ID);
    uint8_t *icon = PTR(ev, EV_SENDER);
    if ((code != TREE_ICON_TOGGLE && code != TREE_ICON_DESELECT) || !pv_is_tree_icon(icon)) return 0;
    *r = NULL;
    if (U32(icon, O_ICON_STATE) == ST_RESEARCHED) g_setChecked(icon, 0, 1);   /* researched: preview only, no research (de)selection */
    else *r = orig(tree, ev, a3, a4);
    if (g_pv.bound && tree == g_pv.tree) pv_click(icon);
    return 1;
}

static int is_engine_event(uint32_t id)
{
    for (int i = 0; i < 4; i++) if (id == g_libEngineEvents[i]) return 1;
    return 0;
}

/* library guard: 1 = this event must not reach the library's own OnEvent */
static int guard_blocks(uint8_t *lib, uint8_t *ev)
{
    return lib && ev && !PTR(lib, O_LIB_ENGINE) && is_engine_event(U32(ev, EV_ID));
}

/* the bound inspector's scene events, after the library handled them */
static void pv_lib_event(uint8_t *lib, uint8_t *ev)
{
    if (!g_pv.bound || lib != g_pv.lib || !ev) return;
    uint32_t id = U32(ev, EV_ID);
    if (id == EV_SCENE_UNLOAD) g_pv.pending = g_pv.clicked;
    else if (id == EV_SCENE_READY && U32(ev, EV_ARG) == 1) {
        if (g_pv.clicked) { g_libClear(lib); g_pv.pending = 1; }
        VLOG(10, "research preview: inspector scene ready");
        pv_apply();
    }
}

static void pv_tree_closing(uint8_t *tree)
{
    if (tree && tree == g_pv.tree) {
        uint8_t *lib = g_pv.lib;
        pv_unbind("tree closed");
        if (lib && PTR(lib, O_LIB_ENGINE)) g_libClear(lib);
    }
}
