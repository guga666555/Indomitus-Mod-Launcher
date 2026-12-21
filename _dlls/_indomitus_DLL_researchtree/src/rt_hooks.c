/*
 * GEM ResearchTree - hook module: the feature table, ONE hook per vtable slot that dispatches to the features, the
 * check for Guga's dlls, and the installer.
 *
 * Adding a feature (stage 2): add an FE_* id (gem_researchtree.c), a row in g_feat[] with the finder units it needs,
 * its bit in the g_hooks[] rows of the slots it uses, and its call inside those hk_* functions guarded by g_on[FE_x].
 *
 * Order inside each merged hook = the chain order the two old dlls had (gem_researchpath outermost):
 *   LayoutInit: original, [0.2: toggle retry + tab pitch, any-of first paint], zoom, path bind.
 *   Close / dtor: path, preview, zoom, [0.2: tabs / toggle / background, any-of], original.
 *   StateMap: original, researched look (preview), highlight.
 *   Bind: original, preview, [0.2: tabs / toggle / background].   Notify: [0.2: our buttons], preview, original.
 * 0.2 also has code patches: the two entry hooks of the any-of rule (rt_anyof.c), installed after the vtable hooks
 * when [anyof] names a unit.
 * 0.3: a third entry hook, on the research file's row parser (rt_marks.c, the ";any" marks), installed at start; with
 * no [anyof] name the two predicate hooks go in when the first mark is found. The section bands / labels / active tab
 * mark (rt_sec.c) add no slot: LayoutInit: .., zoom, [0.3: band fit], path bind.  Draw: [0.3: band refit / active
 * section], path, original.
 * 0.4: the doctrine buttons (rt_ui.c) add no slot and no finder unit: their clicks come through tree[34] Notify like the
 * tabs'. The zoom hint's fit check runs in tree[30] Draw, which is now also installed for the tabs alone.
 */
typedef struct {
    const char *name;            /* log name */
    const char *key;             /* ini key under [researchtree] */
    unsigned needs;              /* finder units (BIT(FD_*)) */
    int parent;                  /* feature that must be ON too, -1 = none */
    int want, found;
    const char *why;             /* why it is not ON (NULL = no reason yet) */
} Feature;

static Feature g_feat[FE_N] = {
    [FE_GUARD]     = { "library guard",         "library_guard",    BIT(FD_LIBSTART) | BIT(FD_EVENTS) | BIT(FD_GUARD), -1, 1, 0, NULL },
    [FE_PREVIEW]   = { "research tree preview", "research_preview", BIT(FD_DIALOG) | BIT(FD_TREE) | BIT(FD_ICONSTATE) | BIT(FD_LIBSTART) | BIT(FD_LIB) | BIT(FD_EVENTS) | BIT(FD_TEMPLATE) | BIT(FD_SETCHECKED), -1, 1, 0, NULL },
    [FE_ZOOM]      = { "research tree zoom",    "research_zoom",    BIT(FD_DIALOG) | BIT(FD_TREE) | BIT(FD_GEOM) | BIT(FD_LINESETUP) | BIT(FD_SCROLL) | BIT(FD_MOUSE), -1, 1, 0, NULL },
    [FE_HIGHLIGHT] = { "path highlight",        "highlight",        BIT(FD_DIALOG) | BIT(FD_MARK) | BIT(FD_TREE) | BIT(FD_ICONSTATE) | BIT(FD_NODE) | BIT(FD_HOVER), -1, 1, 0, NULL },
    [FE_GLOW]      = { "path glow",             "glow",             BIT(FD_ACTIVE), FE_HIGHLIGHT, 1, 0, NULL },
    [FE_LINES]     = { "path lines",            "lines",            BIT(FD_LINESETUP) | BIT(FD_LINEFX), FE_HIGHLIGHT, 1, 0, NULL },
    [FE_LINETEX]   = { "path line texture",     "line_texture",     BIT(FD_HINT) | BIT(FD_LINETEX), FE_LINES, 1, 0, NULL },
    [FE_TOOLTIP]   = { "requires tooltip",      "tooltip",          BIT(FD_DIALOG) | BIT(FD_TREE) | BIT(FD_NODE) | BIT(FD_HINT) | BIT(FD_NAMES) | BIT(FD_TEMPLATE), -1, 1, 0, NULL },
    /* 0.2: each with its own switch and its own finder units */
    [FE_ANYOF]     = { "any-of prerequisites",  "any_of",           BIT(FD_DIALOG) | BIT(FD_MARK) | BIT(FD_TREE) | BIT(FD_ICONSTATE) | BIT(FD_NODE) | BIT(FD_ANYOF) | BIT(FD_ARMY), -1, 1, 0, NULL },
    [FE_TABS]      = { "section tabs",          "tabs",             BIT(FD_DIALOG) | BIT(FD_TREE) | BIT(FD_GEOM) | BIT(FD_SCROLL) | BIT(FD_BUTTON) | BIT(FD_ARMY) | BIT(FD_RESEARCH), -1, 1, 0, NULL },
    [FE_TOGGLE]    = { "preview toggle",        "preview_toggle",   BIT(FD_DIALOG) | BIT(FD_TREE) | BIT(FD_GEOM) | BIT(FD_BUTTON) | BIT(FD_PERCENT) | BIT(FD_LIBDRAW), -1, 1, 0, NULL },
    [FE_BG]        = { "army background",       "background",       BIT(FD_DIALOG) | BIT(FD_TREE) | BIT(FD_ARMY), -1, 1, 0, NULL },
    /* 0.3 */
    [FE_MARKS]     = { "any-of file marks",     "any_of_marks",     BIT(FD_ROWPARSE), FE_ANYOF, 1, 0, NULL },
    [FE_SECTIONS]  = { "section bands",         "sections",         BIT(FD_DIALOG) | BIT(FD_MARK) | BIT(FD_TREE) | BIT(FD_GEOM) | BIT(FD_LINESETUP) | BIT(FD_SCROLL) | BIT(FD_ARMY) | BIT(FD_RESEARCH) | BIT(FD_SECTION), -1, 1, 0, NULL },
    [FE_SECLABELS] = { "section labels",        "section_labels",   BIT(FD_SECLABEL) | BIT(FD_BUTTON), FE_SECTIONS, 1, 0, NULL },
    [FE_TABMARK]   = { "active tab mark",       "tab_active",       0, FE_TABS, 1, 0, NULL },
    /* 0.4: nothing new from the engine (buttons, scroll and sizes are the tabs' finder units) */
    [FE_DOCS]      = { "doctrine buttons",      "doctrines",        0, FE_TABS, 1, 0, NULL },
    /* 0.8: rides on the preview's click; texts set with the section labels' eStaticText::SetText */
    [FE_COST]      = { "unit cost line",        "unit_cost",        BIT(FD_DIALOG) | BIT(FD_SECLABEL) | BIT(FD_COST), FE_PREVIEW, 1, 0, NULL },
};

/* ------------------------------------------------------------------------------------ */
/* the merged hooks                                                                     */
/* ------------------------------------------------------------------------------------ */
static AnyFn o_treeDtor, o_treeClose, o_treeLayoutInit, o_treeBind, o_treeNotify, o_treeDraw;
static AnyFn o_iconDisabled, o_iconStateMap, o_iconHint, o_libEvent, o_paneWheel, o_paneArrange, o_libDraw;

#define PATH_BOUND_FEATURES (g_on[FE_HIGHLIGHT] || g_on[FE_TOOLTIP])
#define UI_FEATURES (g_on[FE_TABS] || g_on[FE_TOGGLE] || g_on[FE_BG] || g_on[FE_SECTIONS])

/* tree vt[0] (scalar deleting destructor) */
static void *hk_tree_dtor(void *tree, void *flags, void *a3, void *a4)
{
    if (tree && tree == g_b.tree) tree_unbind("tree destroyed");
    if (tree && tree == g_pv.tree) pv_unbind("tree destroyed");
    if (tree && tree == g_zm.tree) zm_unbind("tree destroyed");
    if (tree && tree == g_ui.tree) ui_unbind("tree destroyed");
    if (tree && tree == g_ao.tree) ao_unbind();
    return o_treeDtor(tree, flags, a3, a4);
}

/* tree vt[62] Close */
static void *hk_tree_close(void *tree, void *a2, void *a3, void *a4)
{
    path_tree_closing(tree);
    pv_tree_closing(tree);
    if (tree && tree == g_zm.tree) zm_unbind("tree closed");
    if (tree && tree == g_ui.tree) ui_unbind("tree closed");
    if (tree && tree == g_ao.tree) ao_unbind();
    return o_treeClose(tree, a2, a3, a4);
}

/* tree vt[19] LayoutInit: the icons and lines exist once the original returns */
static void *hk_tree_layoutinit(void *tree, void *a2, void *a3, void *a4)
{
    void *r = o_treeLayoutInit(tree, a2, a3, a4);
    if (UI_FEATURES) ui_layoutinit(tree);              /* before the zoom: the icons still have their zoom-1 size */
    if (g_on[FE_ANYOF]) ao_layoutinit(tree);           /* before the path bind: it asks which icons are any-of */
    if (g_on[FE_ZOOM]) zm_layoutinit(tree);
    if (g_on[FE_SECTIONS] || g_on[FE_TABMARK]) sec_layoutinit(tree);   /* after the zoom: the bands fit the zoomed sheet */
    if (PATH_BOUND_FEATURES && tree && VT(tree) == V_TREE) tree_bind(tree);
    return r;
}

/* tree vt[69] Bind */
static void *hk_tree_bind(void *tree, void *a2, void *a3, void *a4)
{
    void *r = o_treeBind(tree, a2, a3, a4);
    if (g_on[FE_PREVIEW]) pv_bind(tree);
    if (UI_FEATURES) ui_bind(tree);
    return r;
}

/* tree vt[34] Notify */
static void *hk_tree_notify(void *tree, void *ev, void *a3, void *a4)
{
    void *r;
    if ((g_on[FE_TABS] || g_on[FE_TOGGLE]) && ui_notify(tree, ev)) return NULL;   /* our buttons: not for the engine */
    if (g_on[FE_PREVIEW] && pv_notify(tree, ev, a3, a4, o_treeNotify, &r)) return r;
    return o_treeNotify(tree, ev, a3, a4);
}

/* tree vt[30] Draw (every frame while shown) */
static void *hk_tree_draw(void *tree, void *a2, void *a3, void *a4)
{
    if (g_on[FE_SECTIONS] || g_on[FE_TABMARK]) sec_frame(tree);
    if (g_on[FE_TABS] && tree && tree == g_ui.tree) hint_frame();   /* 0.4: the zoom hint gives way in a narrow strip */
    if (g_on[FE_HIGHLIGHT]) path_tree_draw(tree);
    return o_treeDraw(tree, a2, a3, a4);
}

/* icon vt[73] IsDisabled: researched icons are "disabled" (not clickable) in vanilla; keep them clickable for the preview */
static void *hk_icon_disabled(void *icon, void *a2, void *a3, void *a4)
{
    void *r = o_iconDisabled(icon, a2, a3, a4);
    if (g_on[FE_PREVIEW] && al_true(r) && pv_is_tree_icon(icon)) return (void *)0;
    return r;
}

/* icon vt[86]: the frame used for the button states {normal, hover, pressed, disabled} = {4, 1, 2, 0} */
static void *hk_icon_statemap(void *icon, void *out, void *a3, void *a4)
{
    void *r = o_iconStateMap(icon, out, a3, a4);
    if (!al_true(r) || !out) return r;
    uint32_t *f = out;
    /* a researched icon is no longer drawn "disabled" (preview), so its normal state gets the disabled frame */
    if (g_on[FE_PREVIEW] && pv_is_tree_icon(icon) && U32(icon, O_ICON_STATE) == ST_RESEARCHED) f[0] = f[3];
    if (g_on[FE_HIGHLIGHT]) path_icon_frames(icon, f);
    return r;
}

/* icon vt[74] LockedHint */
static void *hk_icon_hint(void *icon, void *out, void *a3, void *a4)
{
    void *r = o_iconHint(icon, out, a3, a4);
    if (g_on[FE_TOOLTIP] && al_true(r) && out) path_icon_hint(icon, out);
    return r;
}

/* library vt[1] OnEvent: the guard, then the preview's scene events */
static void *hk_lib_event(void *lib, void *ev, void *a3, void *a4)
{
    if (g_on[FE_GUARD] && guard_blocks(lib, ev)) {
        LOG_CAPPED(5, "library guard: library %p was never started - event 0x%X not passed to it (would have crashed)", lib, U32(ev, EV_ID));
        return g_dialogOnEvent(lib, ev, a3, a4);
    }
    void *r = o_libEvent(lib, ev, a3, a4);
    if (g_on[FE_PREVIEW]) pv_lib_event(lib, ev);
    return r;
}

/* library vt[30] Draw: the inspector the preview toggle hid draws nothing (no 3D scene render for a hidden preview) */
static void *hk_lib_draw(void *lib, void *a2, void *a3, void *a4)
{
    if (g_on[FE_TOGGLE] && tg_hides(lib)) return NULL;
    return o_libDraw(lib, a2, a3, a4);
}

/* scroll pane vt[51] OnMouseWheel(notches: an int in edx) */
static void *hk_pane_wheel(void *pane, void *notches, void *a3, void *a4)
{
    if (g_on[FE_ZOOM] && zm_pane_wheel(pane, (int)(long long)notches)) return NULL;
    return o_paneWheel(pane, notches, a3, a4);
}

/* eScrollPaneLayout vt[4] Arrange(pane) */
static void *hk_pane_arrange(void *lm, void *pane, void *a3, void *a4)
{
    void *r = o_paneArrange(lm, pane, a3, a4);
    if (g_on[FE_ZOOM]) zm_pane_arranged(pane);
    return r;
}

/* ------------------------------------------------------------------------------------ */
/* slot table. Order = install order: lifetime hooks first, the triggers last.          */
/* ------------------------------------------------------------------------------------ */
#define FB_UI (BIT(FE_TABS) | BIT(FE_TOGGLE) | BIT(FE_BG) | BIT(FE_SECTIONS))
#define FB_TREE_USERS (BIT(FE_PREVIEW) | BIT(FE_ZOOM) | BIT(FE_HIGHLIGHT) | BIT(FE_TOOLTIP) | BIT(FE_ANYOF) | FB_UI)
typedef struct {
    const char *name; void ***vt; int slot; void *hook; AnyFn *orig; uint8_t **engine;
    unsigned feats;              /* features that need this slot */
    int installed;
} HookSlot;

static HookSlot g_hooks[] = {
    { "tree[0] dtor",          &V_TREE,       SL_DTOR,          (void *)hk_tree_dtor,       &o_treeDtor,       &E_TREE_DTOR,       FB_TREE_USERS, 0 },
    { "tree[62] Close",        &V_TREE,       SL_CLOSE,         (void *)hk_tree_close,      &o_treeClose,      &E_TREE_CLOSE,      FB_TREE_USERS, 0 },
    { "icon[73] IsDisabled",   &V_ICON,       SL_ICON_DISABLED, (void *)hk_icon_disabled,   &o_iconDisabled,   &E_ICON_DISABLED,   BIT(FE_PREVIEW), 0 },
    { "icon[86] StateMap",     &V_ICON,       SL_ICON_STATEMAP, (void *)hk_icon_statemap,   &o_iconStateMap,   &E_ICON_STATEMAP,   BIT(FE_PREVIEW) | BIT(FE_HIGHLIGHT), 0 },
    { "icon[74] LockedHint",   &V_ICON,       SL_ICON_HINT,     (void *)hk_icon_hint,       &o_iconHint,       &E_ICON_HINT,       BIT(FE_TOOLTIP), 0 },
    { "library[1] OnEvent",    &V_LIB,        SL_ONEVENT,       (void *)hk_lib_event,       &o_libEvent,       &E_LIB_ONEVENT,     BIT(FE_GUARD) | BIT(FE_PREVIEW), 0 },
    { "panelayout[4] Arrange", &V_PANELAYOUT, SL_LM_ARRANGE,    (void *)hk_pane_arrange,    &o_paneArrange,    &E_PANE_ARRANGE,    BIT(FE_ZOOM), 0 },
    { "library[30] Draw",      &V_LIB,        SL_DRAW,          (void *)hk_lib_draw,        &o_libDraw,        &E_LIB_DRAW,        BIT(FE_TOGGLE), 0 },
    { "tree[34] Notify",       &V_TREE,       SL_NOTIFY,        (void *)hk_tree_notify,     &o_treeNotify,     &E_TREE_NOTIFY,     BIT(FE_PREVIEW) | BIT(FE_TABS) | BIT(FE_TOGGLE), 0 },
    { "tree[30] Draw",         &V_TREE,       SL_DRAW,          (void *)hk_tree_draw,       &o_treeDraw,       &E_DLG_DRAW,        BIT(FE_HIGHLIGHT) | BIT(FE_SECTIONS) | BIT(FE_TABMARK) | BIT(FE_TABS), 0 },
    { "tree[69] Bind",         &V_TREE,       SL_BIND,          (void *)hk_tree_bind,       &o_treeBind,       &E_TREE_BIND,       BIT(FE_PREVIEW) | FB_UI, 0 },
    { "pane[51] OnMouseWheel", &V_PANE,       SL_WHEEL,         (void *)hk_pane_wheel,      &o_paneWheel,      &E_PANE_WHEEL,      BIT(FE_ZOOM), 0 },
    { "tree[19] LayoutInit",   &V_TREE,       SL_LAYOUTINIT,    (void *)hk_tree_layoutinit, &o_treeLayoutInit, &E_TREE_LAYOUTINIT, BIT(FE_ZOOM) | BIT(FE_HIGHLIGHT) | BIT(FE_TOOLTIP) | BIT(FE_ANYOF) | BIT(FE_TABS) | BIT(FE_TOGGLE) | BIT(FE_SECTIONS), 0 },
};
#define N_HOOKS ((int)(sizeof g_hooks / sizeof g_hooks[0]))

/* ------------------------------------------------------------------------------------ */
/* Guga's dlls: is one of them still doing a tree feature?                              */
/* ------------------------------------------------------------------------------------ */
typedef struct {
    int cuLoaded, cuEnabledIni, cuPreviewIni, cuZoomIni;   /* gem_conquestui.dll + its ini next to it */
    int cuPreviewSlot, cuZoomSlot;                         /* its hook sits in a preview-only / zoom-only slot now */
    int rpLoaded, rpEnabledIni, rpHighlightIni, rpTooltipIni;   /* gem_researchpath.dll + its ini */
    int rpSlot;                                            /* its hook sits in tree[30] / icon[74] now */
} Guga;
typedef struct { int preview, zoom, highlight, tooltip; } Clash;

/* which of OUR features must stay off: decided by the slots alone. We load after both dlls and nothing between
   them and us swaps these slots, so "its hook is in a slot only that feature uses" is exact; its ini saying on is
   not (its finder or VirtualProtect may have failed: then nobody would do the feature). ResearchPath installs the
   same hooks for highlight and tooltip, so which of the two it runs is read from its ini. */
static Clash guga_clash(const Guga *g)
{
    Clash c;
    c.preview = g->cuLoaded && g->cuPreviewSlot;
    c.zoom    = g->cuLoaded && g->cuZoomSlot;
    int rp = g->rpLoaded && g->rpSlot;
    c.highlight = rp && g->rpHighlightIni;
    c.tooltip   = rp && g->rpTooltipIni;
    return c;
}

/* apply a clash to the feature table (pure: used by the test too) */
static void clash_apply(const Clash *c)
{
    static const char *cu = "OFF (gem_conquestui.dll still does this: set it to 0 in gem_conquestui.ini)";
    static const char *rp = "OFF (gem_researchpath.dll still does this: remove it from the payload)";
    if (c->preview && g_feat[FE_PREVIEW].want) { g_feat[FE_PREVIEW].want = 0; g_feat[FE_PREVIEW].why = cu; }
    if (c->zoom && g_feat[FE_ZOOM].want) { g_feat[FE_ZOOM].want = 0; g_feat[FE_ZOOM].why = cu; }
    if (c->highlight && g_feat[FE_HIGHLIGHT].want) { g_feat[FE_HIGHLIGHT].want = 0; g_feat[FE_HIGHLIGHT].why = rp; }
    if (c->tooltip && g_feat[FE_TOOLTIP].want) { g_feat[FE_TOOLTIP].want = 0; g_feat[FE_TOOLTIP].why = rp; }
}

/* feature states from want / finders / parents; returns the mask of features that would be ON */
static unsigned features_resolve(void)
{
    unsigned on = 0;
    for (int f = 0; f < FE_N; f++) {
        Feature *F = &g_feat[f];
        F->found = 1;
        for (int d = 0; d < FD_N; d++) if ((F->needs & BIT(d)) && !g_ok[d]) F->found = 0;
        if (!F->want) { if (!F->why) F->why = "off (ini)"; continue; }
        if (F->parent >= 0 && !(on & BIT(F->parent))) { F->why = "off (needs its parent feature, see above)"; continue; }
        if (!F->found) { F->why = "OFF (engine code not recognised)"; continue; }
        F->why = NULL; on |= BIT(f);
    }
    return on;
}

/* 0.3: the any-of rule has work only with an [anyof] name or with the file marks; else nothing of it is installed */
static unsigned anyof_gate(unsigned active)
{
    if ((active & BIT(FE_ANYOF)) && !anyof_total() && !(active & BIT(FE_MARKS))) {
        active &= ~BIT(FE_ANYOF);
        g_feat[FE_ANYOF].why = g_feat[FE_MARKS].want ? "off ([anyof] names no unit and the \";any\" marks can not be read: nothing patched)"
                                                     : "off ([anyof] names no unit, any_of_marks=0: nothing patched)";
    }
    return active;
}

/* ------------------------------------------------------------------------------------ */
/* install                                                                              */
/* ------------------------------------------------------------------------------------ */
static int vt_set(void **vt, int slot, void *fn)
{
    DWORD old;
    if (!VirtualProtect(vt + slot, 8, PAGE_READWRITE, &old)) return 0;
    InterlockedExchangePointer(vt + slot, fn);
    VirtualProtect(vt + slot, 8, old, &old);
    return 1;
}

/* file name of the module that holds address p ("?" = none) */
static const char *module_of(const void *p, char *buf, size_t n)
{
    HMODULE m = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &m) || !m) return "?";
    char path[MAX_PATH];
    if (!GetModuleFileNameA(m, path, MAX_PATH)) return "?";
    const char *b = strrchr(path, '\\');
    snprintf(buf, n, "%s", b ? b + 1 : path);
    return buf;
}

/* swap every slot an active feature needs. A slot that cannot be taken switches off the features that need it (the
   slots already swapped stay: their hooks pass through for a feature that is off). Returns the mask still active. */
static unsigned install_hooks(unsigned active)
{
    char owners[1024]; size_t on = 0; owners[0] = 0;
    for (int i = 0; i < N_HOOKS; i++) {
        HookSlot *h = &g_hooks[i];
        if (!(h->feats & active)) continue;
        void **vt = *h->vt; uint8_t *eng = *h->engine;
        const char *bad = NULL; char mod[64] = "engine";
        if (!vt || !eng) bad = "OFF (slot not found)";
        else {
            void *cur = vt[h->slot];
            if (cur != (void *)eng) {
                if (in_image(cur)) bad = "OFF (vtable slot holds other engine code)";
                else module_of(cur, mod, sizeof mod);          /* another dll's hook: chained */
            }
            if (!bad) {
                *h->orig = (AnyFn)cur;                         /* stored before the slot is swapped */
                __atomic_thread_fence(__ATOMIC_SEQ_CST);
                if (!vt_set(vt, h->slot, h->hook)) bad = "OFF (VirtualProtect failed)";
            }
        }
        if (bad) {
            logf_("hook %s NOT installed: %s", h->name, bad);
            for (int f = 0; f < FE_N; f++) if ((h->feats & active & BIT(f))) { g_feat[f].why = bad; active &= ~BIT(f); }
            continue;
        }
        h->installed = 1;
        if (on + 80 < sizeof owners) on += (size_t)snprintf(owners + on, sizeof owners - on, "%s%s <- %s", on ? ", " : "", h->name, mod);
    }
    /* a feature whose parent went off goes off too */
    for (int f = 0; f < FE_N; f++)
        if ((active & BIT(f)) && g_feat[f].parent >= 0 && !(active & BIT(g_feat[f].parent))) { g_feat[f].why = "off (needs its parent feature, see above)"; active &= ~BIT(f); }
    if (owners[0]) logf_("hooks (slot <- what it held, chained): %s", owners);
    return active;
}

static void read_ini(void)
{
    for (int f = 0; f < FE_N; f++) { g_feat[f].want = 1; g_feat[f].why = NULL; }
    g_feat[FE_GUARD].want     = ini_int("library_guard", 1) != 0;
    g_feat[FE_PREVIEW].want   = ini_int("research_preview", 1) != 0;
    g_feat[FE_ZOOM].want      = ini_int("research_zoom", 1) != 0;
    g_feat[FE_HIGHLIGHT].want = ini_int("highlight", 1) != 0;
    g_feat[FE_GLOW].want      = ini_int("glow", 1) != 0;
    g_feat[FE_LINES].want     = ini_int("lines", 1) != 0;
    g_feat[FE_TOOLTIP].want   = ini_int("tooltip", 1) != 0;
    g_feat[FE_ANYOF].want     = ini_int("any_of", 1) != 0;
    g_feat[FE_TABS].want      = ini_int("tabs", 1) != 0;
    g_feat[FE_TOGGLE].want    = ini_int("preview_toggle", 1) != 0;
    g_feat[FE_BG].want        = ini_int("background", 1) != 0;
    g_feat[FE_MARKS].want     = ini_int("any_of_marks", 1) != 0;
    g_feat[FE_SECTIONS].want  = ini_int("sections", 0) != 0;       /* 0.4: the bands are off unless the ini asks for them */
    g_feat[FE_SECLABELS].want = ini_int("section_labels", 0) != 0;
    g_feat[FE_TABMARK].want   = ini_int("tab_active", 1) != 0;
    g_feat[FE_DOCS].want      = ini_int("doctrines", 1) != 0;
    g_feat[FE_COST].want      = ini_int("unit_cost", 1) != 0;
    ini_str("cost_panel", "unit_cost", g_costPanel, sizeof g_costPanel); if (!g_costPanel[0]) strcpy(g_costPanel, "unit_cost");
    ini_str("cost_mp", "unit_cost_mp", g_costMp, sizeof g_costMp); if (!g_costMp[0]) strcpy(g_costMp, "unit_cost_mp");
    ini_str("cost_cp", "unit_cost_cp", g_costCp, sizeof g_costCp); if (!g_costCp[0]) strcpy(g_costCp, "unit_cost_cp");
    ini_str("inspector", "inspector", g_inspectorName, sizeof g_inspectorName);
    if (!g_inspectorName[0]) strcpy(g_inspectorName, "inspector");
    zm_read_ini();
    path_read_ini();
    ui_read_ini();                                              /* also the [tabs], [doctrines] and [anyof] sections */
    sec_read_ini();
    if (g_feat[FE_ANYOF].want && !anyof_total() && !g_feat[FE_MARKS].want) { g_feat[FE_ANYOF].want = 0; g_feat[FE_ANYOF].why = "off ([anyof] names no unit, any_of_marks=0: nothing patched)"; }
    if (g_feat[FE_TABS].want && !g_nTabLists) { g_feat[FE_TABS].want = 0; g_feat[FE_TABS].why = "off ([tabs] has no army line)"; }
    if (g_feat[FE_SECTIONS].want && !g_nTabLists) { g_feat[FE_SECTIONS].want = 0; g_feat[FE_SECTIONS].why = "off ([tabs] has no army line)"; }
    if (g_feat[FE_DOCS].want && !docs_total()) { g_feat[FE_DOCS].want = 0; g_feat[FE_DOCS].why = "off ([doctrines] has no usable line)"; }
    if (g_feat[FE_SECLABELS].want && g_secMode == 2) { g_feat[FE_SECLABELS].want = 0; g_feat[FE_SECLABELS].why = "off (sections=2: fixed backdrop, no labels)"; }
    if (!g_glowName[0]) { g_feat[FE_GLOW].want = 0; g_feat[FE_GLOW].why = "off (ini: glow_widget empty)"; }
    g_feat[FE_LINETEX].want = g_lineTexName[0] != 0;            /* line_texture empty = keep the vanilla texture */
    if (!g_feat[FE_LINETEX].want) g_feat[FE_LINETEX].why = "vanilla (line_texture empty)";
}

/* The entry hooks (code patches), after the vtable hooks. The two predicates now when [anyof] names a unit, else when
   the first ";any" mark is found (rt_marks.c); the row parser now (its first 5 bytes are two instructions: only safe
   while no research file can be loading). Returns the mask still active. */
static unsigned install_entry_hooks(unsigned active, int *aoHooked)
{
    *aoHooked = 0;
    active = anyof_gate(active);
    if ((active & BIT(FE_ANYOF)) && anyof_total()) {
        const char *err = ao_install();
        if (err) { active &= ~(BIT(FE_ANYOF) | BIT(FE_MARKS)); g_feat[FE_ANYOF].why = err; g_feat[FE_MARKS].why = "off (needs its parent feature, see above)"; }
        else *aoHooked = 1;
    }
    if (active & BIT(FE_MARKS)) {
        const char *err = rp_install();
        if (err) {
            active &= ~BIT(FE_MARKS); g_feat[FE_MARKS].why = err;
            logf_("any-of file marks: %s - only the ini [anyof] list is used", err);
            active = anyof_gate(active);
        }
    } else if (g_feat[FE_MARKS].want && (active & BIT(FE_ANYOF)))
        logf_("any-of file marks: OFF (research file row parser not recognised) - only the ini [anyof] list is used");
    return active;
}

#ifndef RT_TEST
static int in_module(const void *p, HMODULE m)
{
    if (!m) return 0;
    const uint8_t *b = (const uint8_t *)m;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
    return (const uint8_t *)p >= b && (const uint8_t *)p < b + nt->OptionalHeader.SizeOfImage;
}

/* <module path>.dll -> .ini */
static int sibling_ini(HMODULE m, wchar_t *out)
{
    DWORD n = GetModuleFileNameW(m, out, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    wchar_t *dot = wcsrchr(out, L'.');
    if (!dot || dot + 5 > out + MAX_PATH) return 0;
    wcscpy(dot, L".ini");
    return 1;
}

static void detect_guga(Guga *g)
{
    memset(g, 0, sizeof *g);
    HMODULE cu = GetModuleHandleA("gem_conquestui.dll"), rp = GetModuleHandleA("gem_researchpath.dll");
    wchar_t ini[MAX_PATH];
    if (cu) {
        g->cuLoaded = 1; g->cuEnabledIni = g->cuPreviewIni = g->cuZoomIni = 1;      /* its defaults when the ini is missing */
        if (sibling_ini(cu, ini)) {
            g->cuEnabledIni = ini_int_file(ini, L"conquestui", "enabled", 1) != 0;
            g->cuPreviewIni = ini_int_file(ini, L"conquestui", "research_preview", 1) != 0;
            g->cuZoomIni    = ini_int_file(ini, L"conquestui", "research_zoom", 1) != 0;
        }
        /* slots only its preview / only its zoom swaps (CU install_preview / install_zoom) */
        g->cuPreviewSlot = in_module(V_TREE[SL_BIND], cu) || in_module(V_TREE[SL_NOTIFY], cu) || in_module(V_ICON[SL_ICON_DISABLED], cu);
        g->cuZoomSlot = (V_PANE && in_module(V_PANE[SL_WHEEL], cu)) || (V_PANELAYOUT && in_module(V_PANELAYOUT[SL_LM_ARRANGE], cu));
    }
    if (rp) {
        g->rpLoaded = 1; g->rpEnabledIni = g->rpHighlightIni = g->rpTooltipIni = 1;
        if (sibling_ini(rp, ini)) {
            g->rpEnabledIni   = ini_int_file(ini, L"researchpath", "enabled", 1) != 0;
            g->rpHighlightIni = ini_int_file(ini, L"researchpath", "highlight", 1) != 0;
            g->rpTooltipIni   = ini_int_file(ini, L"researchpath", "tooltip", 1) != 0;
        }
        g->rpSlot = in_module(V_TREE[SL_DRAW], rp) || in_module(V_ICON[SL_ICON_HINT], rp);   /* slots only it swaps */
    }
    if (cu) logf_("gem_conquestui.dll is loaded: ini enabled=%d research_preview=%d research_zoom=%d; its hooks in preview slots: %s, in zoom slots: %s",
                  g->cuEnabledIni, g->cuPreviewIni, g->cuZoomIni, g->cuPreviewSlot ? "YES" : "no", g->cuZoomSlot ? "YES" : "no");
    if (rp) logf_("gem_researchpath.dll is loaded: ini enabled=%d highlight=%d tooltip=%d; its hooks in the tree: %s",
                  g->rpEnabledIni, g->rpHighlightIni, g->rpTooltipIni, g->rpSlot ? "YES" : "no");
    Clash c = guga_clash(g);
    if (cu && g->cuEnabledIni && g->cuPreviewIni && !c.preview) logf_("gem_conquestui.ini says research_preview on but its hooks are not in the slots: ours stays ON");
    if (cu && g->cuEnabledIni && g->cuZoomIni && !c.zoom)       logf_("gem_conquestui.ini says research_zoom on but its hooks are not in the slots: ours stays ON");
    if (rp && g->rpEnabledIni && (g->rpHighlightIni || g->rpTooltipIni) && !g->rpSlot) logf_("gem_researchpath.ini says enabled but its hooks are not in the slots: ours stay ON");
    if (c.preview)   logf_("!!! gem_conquestui.dll still runs the research tree PREVIEW: ours stays OFF (no double preview). Set research_preview=0 in gem_conquestui.ini.");
    if (c.zoom)      logf_("!!! gem_conquestui.dll still runs the research tree ZOOM: ours stays OFF (no double zoom). Set research_zoom=0 in gem_conquestui.ini.");
    if (c.highlight) logf_("!!! gem_researchpath.dll still runs the path HIGHLIGHT / glow / lines: ours stay OFF. Remove gem_researchpath.dll + .ini from the payload.");
    if (c.tooltip)   logf_("!!! gem_researchpath.dll still runs the \"Requires:\" TOOLTIP: ours stays OFF. Remove gem_researchpath.dll + .ini from the payload.");
}

static void log_failed_finders(int f)
{
    char s[400]; size_t n = 0; s[0] = 0;
    for (int d = 0; d < FD_N; d++)
        if ((g_feat[f].needs & BIT(d)) && !g_ok[d] && n + 48 < sizeof s) n += (size_t)snprintf(s + n, sizeof s - n, "%s\"%s\"", n ? ", " : "", g_finders[d].name);
    if (s[0]) logf_("  %s: finder(s) that failed: %s", g_feat[f].name, s);
}

static void log_engine(void)
{
    char line[900]; size_t n = 0;
    for (int i = 0; i < g_nFound; i++) {
        char one[96];
        if (g_found[i].isRva) snprintf(one, sizeof one, "%s exe+0x%llX", g_found[i].name, g_found[i].v);
        else snprintf(one, sizeof one, "%s 0x%llX", g_found[i].name, g_found[i].v);
        if (n + strlen(one) + 4 >= sizeof line) { logf_("engine: %s", line); n = 0; }
        n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", n ? " | " : "", one);
    }
    if (n) logf_("engine: %s", line);
}

static void install(const wchar_t *exeName, const wchar_t *exePath)
{
    if (_wcsnicmp(exeName, L"call_to_arms", 12)) return;
    if (!ini_int("enabled", 1)) { logf_(RT_NAME " " RT_VERSION ": enabled=0, nothing installed"); return; }
    if (exe_kind(exeName) != EXE_GAME) {
        logf_(RT_NAME " " RT_VERSION " loaded into %ls: no campaign research tree in this exe - inert, nothing patched", exeName);
        return;
    }
    if (!get_sections((uint8_t *)GetModuleHandleW(NULL))) { logf_(RT_NAME " " RT_VERSION ": not a PE I understand - inert"); return; }
    logf_(RT_NAME " " RT_VERSION " loaded into %ls (timestamp %08X)", exeName, g_timestamp);
    read_ini();
    if (!find_all()) { logf_("no research tree classes in this exe - inert, nothing patched"); return; }
    log_engine();

    Guga g; detect_guga(&g);
    Clash c = guga_clash(&g);
    clash_apply(&c);

    unsigned active = features_resolve();
    /* the selected-line texture needs its file: decided before the hooks go in */
    const char *tex = NULL;
    if (active & BIT(FE_LINETEX)) {
        wchar_t root[MAX_PATH]; wcsncpy(root, exePath, MAX_PATH - 1); root[MAX_PATH - 1] = 0;
        int ok = 1;
        for (int up = 0; up < 3 && ok; up++) { wchar_t *b = wcsrchr(root, L'\\'); if (b) *b = 0; else ok = 0; }   /* <game>\binaries\x64\<exe> */
        tex = setup_line_texture(ok ? root : NULL);
        if (!g_useLineTex) { active &= ~BIT(FE_LINETEX); g_feat[FE_LINETEX].why = tex; }
    }
    active = anyof_gate(active);                                /* any-of with nothing to do: none of its hooks go in */
    active = install_hooks(active);
    if (!(active & BIT(FE_LINETEX))) g_useLineTex = 0;
    int aoHooked = 0;
    active = install_entry_hooks(active, &aoHooked);
    for (int f = 0; f < FE_N; f++) g_on[f] = (active >> f) & 1;

    static const char *const frames[4] = { "normal frame = no visible change", "hover frame", "pressed frame", "disabled frame" };
    for (int f = 0; f < FE_N; f++) {
        char st[224];
        if (!g_on[f]) snprintf(st, sizeof st, "%s", g_feat[f].why ? g_feat[f].why : "off");
        else if (f == FE_ZOOM) snprintf(st, sizeof st, "ON (%s, %d%%-%d%%, step %d%%, %u ms between levels, %s)", g_zoomKeyLabel, (int)(g_zoomMin * 100 + 0.5),
                                        (int)(g_zoomMax * 100 + 0.5), (int)((g_zoomStep - 1.0) * 100 + 0.5), g_zoomDelayMs, g_zoomRemember ? "remembered" : "reset on open");
        else if (f == FE_PREVIEW) snprintf(st, sizeof st, "ON (inspector \"%s\")", g_inspectorName);
        else if (f == FE_HIGHLIGHT) snprintf(st, sizeof st, "ON (%s)", frames[g_hlFrame]);
        else if (f == FE_GLOW) snprintf(st, sizeof st, "ON (widget \"%s\")", g_glowName);
        else if (f == FE_LINES) snprintf(st, sizeof st, "ON (color %08X%s)", g_lineColor, g_lineToResearched ? ", + links to researched units" : "");
        else if (f == FE_LINETEX) snprintf(st, sizeof st, "%s", tex ? tex : "ON");
        else if (f == FE_ANYOF && aoHooked) snprintf(st, sizeof st, "ON (%d ini name(s) for %d army/armies%s; PrereqsMet exe+0x%llX and CanResearchNow exe+0x%llX entry-hooked)",
                                         anyof_total(), g_nAnyLists, g_on[FE_MARKS] ? " + the \";any\" marks" : "", EXE_OFF(E_PREREQS_MET), EXE_OFF(E_CAN_RESEARCH));
        else if (f == FE_ANYOF) snprintf(st, sizeof st, "ARMED (no [anyof] name; the predicates are entry-hooked when the first \";any\" mark is found)");
        else if (f == FE_MARKS) snprintf(st, sizeof st, "ON (\";any\" marks of unit_research_<army>.set read at load; row parser exe+0x%llX entry-hooked)", EXE_OFF(E_ROW_PARSE));
        else if (f == FE_SECTIONS && g_secMode == 2) snprintf(st, sizeof st, "ON (fixed backdrop %s1..%d)", g_secBgPrefix, MAX_SEC);
        else if (f == FE_SECTIONS) snprintf(st, sizeof st, "ON (scrolling bands; \"%s\" + %s1..%d; top margin %s)", g_secCanvas, g_secPrefix, MAX_SEC, g_secMargin < 0 ? "IconGap/2" : "from the ini");
        else if (f == FE_SECLABELS) snprintf(st, sizeof st, "ON (%s1..%d at +%d,+%d)", g_secLabPrefix, MAX_SEC, g_secLabX, g_secLabY);
        else if (f == FE_TABMARK) snprintf(st, sizeof st, "ON (format \"%s\", line %d%%)", g_tabFmt, g_tabLine);
        else if (f == FE_DOCS) snprintf(st, sizeof st, "ON (%d doctrine(s) for %d army/armies; buttons rt_doc_1..rt_doc_%d, row panel rt_doc_row)", docs_total(), g_nDocLists, MAX_DOCS);
        else if (f == FE_TABS) snprintf(st, sizeof st, "ON (%d army line(s); buttons rt_tab_1..rt_tab_%d; row pitch %s)", g_nTabLists, MAX_TABS, g_tabPitchIni ? "from the ini" : "icon height + IconGap");
        else if (f == FE_TOGGLE) snprintf(st, sizeof st, "ON (button rt_preview_toggle; starts %s)", g_pvHidden ? "hidden" : "shown");
        else if (f == FE_BG) snprintf(st, sizeof st, "ON (widget %s<army>)", g_bgPrefix);
        else if (f == FE_COST) snprintf(st, sizeof st, "ON (strip \"%s\", texts \"%s\" / \"%s\"; unit CP field +0x%X)", g_costPanel, g_costMp, g_costCp, O_UNIT_CP);
        else snprintf(st, sizeof st, "ON");
        logf_("%-28s %s", g_feat[f].name, st);
        if (!g_on[f] && g_feat[f].want && !g_feat[f].found) log_failed_finders(f);
    }
}
#endif /* !RT_TEST */
