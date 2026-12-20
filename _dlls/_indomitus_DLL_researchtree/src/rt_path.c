/*
 * GEM ResearchTree - features: path highlight, glow widget, path lines (retexture + colour), "Requires:" tooltip.
 * Port of gem_researchpath.c 0.4.0 (Guga), lines 619-1086 and 1127-1223: the research graph of the bound tree,
 * missing_chain, display names, requires_text, line_on / line_off / lines_recheck, hovered_ent / set_target and the
 * bodies of its draw / frame map / hint hooks. Same behaviour; what is switched by g_on[] here was g_want* / g_ok* there.
 *
 * Hovering a unit highlights it and every prerequisite still to research (a researched unit ends the walk). The
 * tooltip of a locked unit gets those units appended, deepest first.
 * The walk is all-of, as the engine's rule is: every prerequisite is followed.
 * 0.2: a unit listed in [anyof] (rt_anyof.c) needs only ONE of its prerequisites: the walk follows only the cheapest
 * one still missing (nothing when one of them is researched), and its tooltip reads "Requires any of: A, B".
 */
static int ao_icon_listed(uint8_t *tree, uint8_t *icon);   /* rt_anyof.c */
#define MAX_ICONS 2048
#define MAX_PREREQ 64
#define MAX_LINES 4096

typedef struct {
    uint8_t *icon;
    uint8_t *glow;               /* its glow widget (a child of the icon), NULL = none */
    char *key; size_t klen;      /* research key (= icon name), own copy */
    char *name;                  /* display name, computed on first use */
    int hl;                      /* on the hovered path now */
    unsigned seen;               /* walk generation */
    int anyof;                   /* listed in [anyof]: one prerequisite is enough */
    float cost; unsigned costGen;   /* research points still to spend to get it (memo of one evaluation) */
} Ent;

typedef struct {
    uint8_t *line;
    Ent *a, *b;                  /* dependent unit, its prerequisite (NULL = no icon) */
    int on;                      /* drawn as a path line now */
    uint8_t *sprite, *anim;      /* the sprite / animator we changed (compared only, never dereferenced once replaced) */
    int tex;                     /* our texture is on that sprite */
    uint32_t orig;               /* the animator's color before */
} Line;

static struct {
    uint8_t *tree, *units, *lines;
    int n; Ent e[MAX_ICONS];     /* sorted by key */
    int hash[MAX_ICONS * 2];     /* icon pointer -> index + 1 */
    int nl; Line l[MAX_LINES];
    unsigned gen;
    uint8_t *lastHover; Ent *target;
} g_b;

/* settings */
static int g_hlFrame = 1, g_lineToResearched = 1, g_useLineTex;
static uint32_t g_lineColor = 0xFFFFFFFF;               /* 0xAARRGGBB; white = the texture as drawn */
static char g_glowName[32] = "rp_glow";
/* 0.6: limit frames on research icons (asks GEM UnitHistory's GemUH_LimitKind: 0 none, 1 limited, 2 rare) */
typedef int (*UhKindFn)(const char *entry);
static UhKindFn g_uhKind;
static int g_limitFrames = 1;
static char g_limName[32] = "uc_limited", g_rareName[32] = "uc_rare";
static int limit_frame_icon(uint8_t *icon, int kind)
{
    MsString a, b; ms_view(&a, g_limName, strlen(g_limName)); ms_view(&b, g_rareName, strlen(g_rareName));
    uint8_t *l = g_limName[0] ? g_findChild(icon, &a) : NULL, *r = g_rareName[0] ? g_findChild(icon, &b) : NULL;
    if (l == icon) l = NULL;
    if (r == icon) r = NULL;
    if (r) g_setActive(r, kind == 2);
    if (l) g_setActive(l, kind == 1 || (kind == 2 && !r));
    return l || r;
}
static void limit_frames(void)
{
    if (!g_limitFrames || !g_findChild || !g_setActive) return;
    if (!g_uhKind) {
        HMODULE uh = GetModuleHandleA("gem_unithistory.dll");
        if (uh) g_uhKind = (UhKindFn)(void *)GetProcAddress(uh, "GemUH_LimitKind");
        if (!g_uhKind) { LOG_CAPPED(3, "limit frames: GEM UnitHistory 0.31+ (GemUH_LimitKind) not loaded - research icons show no limit"); return; }
    }
    int lim = 0, rare = 0, nowidget = 0;
    for (int i = 0; i < g_b.n; i++) {
        int k = g_uhKind(g_b.e[i].key);
        if (!limit_frame_icon(g_b.e[i].icon, k)) { if (k) nowidget++; continue; }
        if (k == 1) lim++; else if (k == 2) rare++;
    }
    VLOG(20, "limit frames: %d limited, %d rare of %d research icons%s", lim, rare, g_b.n,
         nowidget ? " - some limited icons have no uc_limited / uc_rare widget (UnitPortraitView.xml)" : "");
}
static int g_maxNames = 4;
static char g_reqPrefix[128] = "\nRequires: ", g_reqSep[16] = ", ", g_reqMore[64] = ", +%d more";
static char g_anyPrefix[128] = "\nRequires any of: ";
static char g_lineTexName[64] = "progress_line_selected", g_lineTexSel[192];   /* ini name, full resource path */
static size_t g_lineTexSelLen;
static int g_lineTexCheck = 1;
/* 0.5 no_lines: a unit whose research key holds one of these texts gets no link drawn to its prerequisites */
#define MAX_NOLINES 16
static char g_noLines[MAX_NOLINES][32]; static int g_nNoLines;
static int no_lines_key(const char *key)
{
    for (int i = 0; i < g_nNoLines; i++) if (strstr(key, g_noLines[i])) return 1;
    return 0;
}

static size_t hslot(const void *p) { unsigned long long v = (unsigned long long)(size_t)p; v ^= v >> 17; v *= 0x9E3779B97F4A7C15ull; return (size_t)(v >> 40) % (MAX_ICONS * 2); }

static Ent *ent_of_icon(const void *icon)
{
    if (!icon || !g_b.tree) return NULL;
    for (size_t h = hslot(icon), k = 0; k < MAX_ICONS * 2; k++, h = (h + 1) % (MAX_ICONS * 2)) {
        int i = g_b.hash[h];
        if (!i) return NULL;
        if (g_b.e[i - 1].icon == icon) return &g_b.e[i - 1];
    }
    return NULL;
}

static int ent_cmp(const void *x, const void *y)
{
    const Ent *a = x, *b = y;
    return key_cmp(a->key, a->klen, b->key, b->klen);
}

static Ent *ent_of_key(const char *k, size_t n)
{
    int lo = 0, hi = g_b.n;
    while (lo < hi) {
        int m = (lo + hi) / 2, c = key_cmp(g_b.e[m].key, g_b.e[m].klen, k, n);
        if (!c) return &g_b.e[m];
        if (c < 0) lo = m + 1; else hi = m;
    }
    return NULL;
}

static int icon_state(const Ent *e) { return (int)U32(e->icon, O_ICON_STATE); }

/* prerequisite keys of an icon's research node: vector<std::string>. -1 = no node / not a plausible vector */
static int icon_prereqs(const uint8_t *icon, MsString **b)
{
    uint8_t *node = PTR(icon, O_ICON_NODE);
    if (!node) return -1;
    MsString *pb = (MsString *)PTR(node, O_VAL_PREREQ), *pe = (MsString *)PTR(node, O_VAL_PREREQ + 8);
    if (!pb && !pe) return 0;
    if (!pb || pe < pb) return -1;
    size_t bytes = (size_t)((uint8_t *)pe - (uint8_t *)pb);
    if (bytes % STR_STRIDE || bytes / STR_STRIDE > MAX_PREREQ) return -1;
    *b = pb;
    return (int)(bytes / STR_STRIDE);
}
static int prereqs(const Ent *e, MsString **b) { int n = icon_prereqs(e->icon, b); return n < 0 ? 0 : n; }

static void tree_unbind(const char *why)
{
    if (!g_b.tree) return;
    for (int i = 0; i < g_b.n; i++) { free(g_b.e[i].key); free(g_b.e[i].name); }
    memset(&g_b, 0, sizeof g_b);
    VLOG(20, "research path: tree released (%s)", why);
}

/* children of a container, if its vector looks sane */
static int children(uint8_t *dlg, uint8_t ***b, uint8_t ***e, ptrdiff_t max)
{
    *b = (uint8_t **)PTR(dlg, O_DLG_CHILD); *e = (uint8_t **)PTR(dlg, O_DLG_CHILD + 8);
    return *b && *e >= *b && *e - *b <= max;
}

/* records the icons and lines of a tree right after LayoutInit created them */
static void tree_bind(uint8_t *tree)
{
    tree_unbind("replaced by a new research tree");
    uint8_t *units = PTR(tree, O_TREE_UNITS), **cb, **ce;
    if (!units || !children(units, &cb, &ce, 4 * MAX_ICONS)) { LOG_CAPPED(3, "research path: research tree icons not found - inactive for this tree"); return; }
    int skipped = 0;
    for (; cb < ce; cb++) {
        uint8_t *c = *cb;
        if (!c || VT(c) != V_ICON) continue;
        const MsString *nm = (const MsString *)(c + O_DLG_NAME);
        if (g_b.n >= MAX_ICONS || !ms_ok(nm, 256) || !nm->size) { skipped++; continue; }
        Ent *e = &g_b.e[g_b.n];
        if (!(e->key = malloc(nm->size + 1))) { skipped++; continue; }
        memcpy(e->key, ms_data(nm), nm->size); e->key[nm->size] = 0; e->klen = nm->size;
        e->icon = c; e->glow = NULL; e->name = NULL; e->hl = 0; e->seen = 0;
        e->anyof = g_on[FE_ANYOF] && ao_icon_listed(tree, c); e->cost = 0; e->costGen = 0;
        g_b.n++;
    }
    qsort(g_b.e, (size_t)g_b.n, sizeof(Ent), ent_cmp);
    for (int i = 0; i < g_b.n; i++) {
        size_t h = hslot(g_b.e[i].icon);
        while (g_b.hash[h]) h = (h + 1) % (MAX_ICONS * 2);
        g_b.hash[h] = i + 1;
    }
    g_b.tree = tree; g_b.units = units; g_b.lastHover = (uint8_t *)1;

    int glows = 0;
    if (g_on[FE_GLOW]) {
        MsString gn; ms_view(&gn, g_glowName, strlen(g_glowName));
        for (int i = 0; i < g_b.n; i++) {
            uint8_t *g = g_findChild(g_b.e[i].icon, &gn);
            if (g && g != g_b.e[i].icon) { g_b.e[i].glow = g; glows++; }
        }
        if (!glows) LOG_CAPPED(3, "research path: no \"%s\" widget in the research icons (UnitPortraitView.xml) - no glow", g_glowName);
    }

    int links = 0, noIcon = 0;
    for (int i = 0; i < g_b.n; i++) {
        MsString *pb; int np = prereqs(&g_b.e[i], &pb);
        for (int j = 0; j < np; j++)
            if (ms_ok(&pb[j], 256)) { if (ent_of_key(ms_data(&pb[j]), pb[j].size)) links++; else noIcon++; }
    }
    int linesOk = 0, noLines = 0;
    uint8_t **lb, **le;
    if (g_on[FE_LINES] && (g_b.lines = PTR(tree, O_TREE_LINES)) && children(g_b.lines, &lb, &le, 4 * MAX_LINES)) {
        for (; lb < le && g_b.nl < MAX_LINES; lb++) {
            uint8_t *l = *lb;
            if (!l || VT(l) != V_LINE) continue;
            Line *L = &g_b.l[g_b.nl++];
            memset(L, 0, sizeof *L);
            L->line = l; L->a = ent_of_icon(PTR(l, O_LINE_A)); L->b = ent_of_icon(PTR(l, O_LINE_B));
            if (L->a && L->b) linesOk++;
            if (g_nNoLines && L->a && no_lines_key(L->a->key)) { dlg_set_visible(l, 0); noLines++; }
        }
    }
    VLOG(20, "research path: tree bound: %d icons (%d with a glow widget), %d prerequisite links (%d to units without an icon), %d lines (%d between two icons)%s",
         g_b.n, glows, links, noIcon, g_b.nl, linesOk, skipped ? " - some icons skipped" : "");
    if (noLines) VLOG(20, "research path: no_lines: %d link(s) hidden", noLines);
    limit_frames();
}

/* ---- any-of: which single prerequisite the walk follows ---- */
static unsigned g_costGen;

/* a unit's own price: the sum of its four cost values */
static float own_cost(const Ent *e)
{
    const float *c = (const float *)(e->icon + O_ICON_COST); float s = 0;
    for (int i = 0; i < 4; i++) if (c[i] > 0 && c[i] < 1e9f) s += c[i];   /* NaN fails both compares */
    return s;
}

/* what is still to pay to get e: its own price + its missing prerequisites (all of them, or the cheapest one for an
   any-of unit; nothing when one of an any-of unit's prerequisites is researched). Memo per evaluation (g_costGen); a
   unit being evaluated counts 0, which ends a cycle. Shared ancestors are counted once per route (an estimate). */
static float path_cost(Ent *e, int depth)
{
    if (icon_state(e) == ST_RESEARCHED) return 0;
    if (e->costGen == g_costGen) return e->cost;
    e->costGen = g_costGen; e->cost = 0;
    float sum = own_cost(e), best = -1; int researched = 0;
    MsString *pb; int np = depth < 64 ? prereqs(e, &pb) : 0;
    for (int j = 0; j < np; j++) {
        if (!ms_ok(&pb[j], 256)) continue;
        Ent *p = ent_of_key(ms_data(&pb[j]), pb[j].size);
        if (!p) continue;
        if (icon_state(p) == ST_RESEARCHED) { researched = 1; continue; }
        float c = path_cost(p, depth + 1);
        if (!e->anyof) sum += c;
        else if (best < 0 || c < best) best = c;
    }
    if (e->anyof && !researched && best > 0) sum += best;
    return e->cost = sum;
}

/* index of the one prerequisite an any-of unit's walk follows: the cheapest missing one (the first listed wins a
   tie); -1 = none (one of them is researched, or none has an icon) */
static int anyof_choice(Ent *e)
{
    MsString *pb; int np = prereqs(e, &pb), bi = -1; float bc = 0;
    for (int j = 0; j < np; j++) {
        if (!ms_ok(&pb[j], 256)) continue;
        Ent *p = ent_of_key(ms_data(&pb[j]), pb[j].size);
        if (!p) continue;
        if (icon_state(p) == ST_RESEARCHED) return -1;
        float c = path_cost(p, 0);
        if (bi < 0 || c < bc) { bi = j; bc = c; }
    }
    return bi;
}
enum { WALK_ALL = -2 };
static int walk_only(Ent *e) { return e->anyof ? anyof_choice(e) : WALK_ALL; }

/* the units still to research for e: its not-researched prerequisites, transitively (a researched one ends the walk),
   deepest first; e itself last when included. Returns the count written to out (at most max). */
static int missing_chain(Ent *e, int include_self, Ent **out, int max)
{
    static struct { Ent *e; int next, only; } st[MAX_ICONS];   /* UI thread only, never nested */
    int sp = 0, n = 0;
    unsigned gen = ++g_b.gen;
    if (!gen) { for (int i = 0; i < g_b.n; i++) g_b.e[i].seen = 0; gen = g_b.gen = 1; }
    if (!++g_costGen) { for (int i = 0; i < g_b.n; i++) g_b.e[i].costGen = 0; g_costGen = 1; }
    e->seen = gen;
    st[sp].e = e; st[sp].next = 0; st[sp].only = walk_only(e); sp++;
    while (sp) {
        Ent *c = st[sp - 1].e;
        MsString *pb; int np = prereqs(c, &pb);
        Ent *child = NULL;
        while (st[sp - 1].next < np) {
            int j = st[sp - 1].next++;
            if (st[sp - 1].only != WALK_ALL && j != st[sp - 1].only) continue;   /* any-of: one prerequisite only */
            MsString *k = &pb[j];
            if (!ms_ok(k, 256)) continue;
            Ent *p = ent_of_key(ms_data(k), k->size);
            if (!p || p->seen == gen) continue;
            p->seen = gen;
            if (icon_state(p) == ST_RESEARCHED) continue;
            child = p; break;
        }
        if (child && sp < MAX_ICONS) { st[sp].e = child; st[sp].next = 0; st[sp].only = walk_only(child); sp++; continue; }
        sp--;                                           /* post-order: every prerequisite before its dependent */
        if ((c != e || include_self) && n < max) out[n++] = c;
    }
    return n;
}

/* ------------------------------------------------------------------------------------ */
/* display names                                                                        */
/* ------------------------------------------------------------------------------------ */
/* frees an engine-allocated std::string the way MSVC inlines it */
static void ms_free(MsString *s)
{
    if (s->cap <= 15) return;
    size_t sz = s->cap + 1; void *p = (void *)s->u.ptr;
    if (sz >= 0x1000) { p = ((void **)p)[-1]; sz += 0x27; }
    g_delete(p, sz);
}

static char *dup_n(const char *s, size_t n)
{
    char *r = malloc(n + 1);
    if (r) { memcpy(r, s, n); r[n] = 0; }
    return r;
}

static const char *ent_name(Ent *e)
{
    if (e->name) return e->name;
    uint8_t *node = PTR(e->icon, O_ICON_NODE);
    if (node && node[0] == 0) {                          /* unit: the template's display name */
        _Alignas(16) uint8_t tag[0x80];
        MsString k; ms_view(&k, e->key, e->klen);
        memset(tag, 0, sizeof tag);
        g_tagFromStr(tag, &k);
        void *tpl = g_configLookup(tag);
        g_tagDtor(tag);
        if (tpl) {
            MsString s; memset(&s, 0, sizeof s);
            g_unitName(tpl, &s, 1);
            if (ms_ok(&s, 4096) && s.size) e->name = dup_n(ms_data(&s), s.size);
            ms_free(&s);
        }
    } else if (node) {                                   /* other research node: localized "<prefix><key>" */
        char buf[512];
        if (g_locPrefixLen + e->klen < sizeof buf) {
            memcpy(buf, g_locPrefix, g_locPrefixLen); memcpy(buf + g_locPrefixLen, e->key, e->klen);
            MsString k; ms_view(&k, buf, g_locPrefixLen + e->klen);
            void *ent = g_locStr(&k);
            const MsString *t = ent ? g_locText(ent) : NULL;
            if (t && ms_ok(t, 4096) && t->size) e->name = dup_n(ms_data(t), t->size);
        }
    }
    if (!e->name) e->name = dup_n(e->key, e->klen);       /* fallback: the research key */
    return e->name ? e->name : "?";
}

/* 0.7: the tooltip words from the language files, once the game's texts are there: gem_rt_requires ("Requires:"),
   gem_rt_requires_any ("Requires any of:"), gem_rt_more ("+%d more", exactly one %d). A key the game has no text for
   (nothing, or the key itself) keeps the ini's text. They win over the ini's tooltip_prefix / _anyof_prefix / _more. */
static int g_reqLoc;
static int more_ok(const char *more);
static int rt_loc_text(const char *key, char *out, size_t n)
{
    void *e = g_locEntry ? g_locEntry(key) : NULL;
    const MsString *t = e ? g_locEntryText(e) : NULL;
    size_t kl = strlen(key);
    if (!t || !ms_ok(t, 400) || !t->size || t->size >= n || (t->size == kl && !memcmp(ms_data(t), key, kl))) return 0;
    snprintf(out, n, "%.*s", (int)t->size, ms_data(t));
    return 1;
}
static void req_loc(void)
{
    char t[100];
    int a = 0, b = 0, c = 0;
    if (g_reqLoc || !g_locEntry || !g_locEntryText) return;
    g_reqLoc = 1;
    if ((a = rt_loc_text("main_menu2/dynamic_campaign/gem_rt_requires", t, sizeof t))) snprintf(g_reqPrefix, sizeof g_reqPrefix, "\n%s ", t);
    if ((b = rt_loc_text("main_menu2/dynamic_campaign/gem_rt_requires_any", t, sizeof t))) snprintf(g_anyPrefix, sizeof g_anyPrefix, "\n%s ", t);
    if (rt_loc_text("main_menu2/dynamic_campaign/gem_rt_more", t, sizeof t)) {
        if ((c = more_ok(t))) snprintf(g_reqMore, sizeof g_reqMore, ", %s", t);
        else logf_("tooltip: gem_rt_more must hold exactly one %%d - the ini's text is used");
    }
    logf_("tooltip: language texts: requires %s, any-of %s, more %s", a ? "yes" : "no (ini)", b ? "yes" : "no (ini)", c ? "yes" : "no (ini)");
}
/* "<prefix>A, B, C[, +N more]" for e (distinct names) into buf; returns its length (0 = nothing missing) */
static size_t requires_text(Ent *e, char *buf, size_t cap)
{
    static Ent *chain[MAX_ICONS];
    static const char *names[MAX_ICONS];
    req_loc();                                           /* 0.7 */
    const char *prefix = g_reqPrefix;
    int n = 0, un = 0;
    if (e->anyof) {                                      /* any-of with a real choice: its direct prerequisites */
        MsString *pb; int np = prereqs(e, &pb), researched = 0;
        for (int j = 0; j < np && !researched; j++) {
            Ent *p = ms_ok(&pb[j], 256) ? ent_of_key(ms_data(&pb[j]), pb[j].size) : NULL;
            if (!p) continue;
            if (icon_state(p) == ST_RESEARCHED) researched = 1;
            else if (n < MAX_ICONS) chain[n++] = p;
        }
        if (researched) return 0;
        if (n >= 2) prefix = g_anyPrefix; else n = 0;
    }
    if (!n) n = missing_chain(e, 0, chain, MAX_ICONS);
    if (!n) return 0;
    for (int i = 0; i < n; i++) {                        /* some research nodes share a display name */
        const char *nm = ent_name(chain[i]);
        int dup = 0;
        for (int j = 0; j < un && !dup; j++) dup = !strcmp(names[j], nm);
        if (!dup) names[un++] = nm;
    }
    size_t len = 0;
#define PUT(s) do { size_t l_ = strlen(s); if (len + l_ >= cap) goto full; memcpy(buf + len, (s), l_); len += l_; } while (0)
    PUT(prefix);
    int shown = 0;
    for (; shown < un && shown < g_maxNames; shown++) {
        if (shown) PUT(g_reqSep);
        PUT(names[shown]);
    }
    if (shown < un) { char more[80]; snprintf(more, sizeof more, g_reqMore, un - shown); PUT(more); }
full:
#undef PUT
    buf[len < cap ? len : cap - 1] = 0;
    return len;
}

/* ------------------------------------------------------------------------------------ */
/* path lines                                                                           */
/* ------------------------------------------------------------------------------------ */
static void mark_dirty(uint8_t *dlg) { ((ThisFn)VT(dlg)[SL_MARKDIRTY])(dlg); }

/* the line's sprite and its animator: FX entry 0 (the sprite must have that animator bound) */
static uint8_t *line_anim(const Line *L, uint8_t **sprite)
{
    uint8_t *h = L->line + O_LINE_FX, *b = PTR(h, FX_VEC), *e = PTR(h, FX_VEC + 8);
    if (!b || e < b || (size_t)(e - b) % FX_STRIDE || (size_t)(e - b) / FX_STRIDE > 16) return NULL;
    for (; b < e; b += FX_STRIDE)
        if (U32(b, FX_ID) == 0) {
            uint8_t *an = PTR(b, FX_ANIM), *sp = PTR(b, FX_SPRITE);
            if (!an || VT(an) != V_ANIM || !sp || PTR(sp, O_SPR_ANIM) != an) return NULL;
            *sprite = sp;
            return an;
        }
    return NULL;
}

/* new color into the animator; the sprite rebuilds its cached quad on the next draw */
static void set_line_color(uint8_t *an, uint8_t *sp, uint32_t c)
{
    U32(an, O_ANIM_COLOR) = c;
    U8(sp, O_SPR_BUILT) = 0;
}

/* LineSetup's texture load on an existing line sprite (Finalize also clears its "built" byte) */
static void set_line_texture(uint8_t *sp, const char *name, size_t n)
{
    _Alignas(16) uint8_t path[0x40];
    memset(path, 0, sizeof path);
    g_pathCtor(path);
    g_assign((MsString *)path, name, n);
    g_pathNorm(path);
    g_spriteLoad(sp, path, g_loadFlags, 0);
    uint8_t *mat = PTR(sp, O_SPR_MAT);
    if (mat) g_setState(mat, g_stateBits(g_matState));
    g_spriteFinalize(sp);
    g_pathDtor(path);
}

static void line_on(Line *L)
{
    uint8_t *sp, *an = line_anim(L, &sp);
    if (!an) return;
    if (!L->on || L->anim != an || L->sprite != sp) {   /* first time, or LineSetup built a new sprite */
        L->orig = U32(an, O_ANIM_COLOR); L->anim = an; L->sprite = sp; L->tex = 0;
    }
    if (g_useLineTex && !L->tex) { set_line_texture(sp, g_lineTexSel, g_lineTexSelLen); L->tex = 1; }
    set_line_color(an, sp, g_lineColor);
    L->on = 1;
    mark_dirty(L->line);
}

static void line_off(Line *L)
{
    uint8_t *sp, *an = line_anim(L, &sp);
    if (an && sp == L->sprite && L->tex) set_line_texture(sp, g_lineTexVanilla, g_lineTexVanillaLen);
    if (an && an == L->anim && U32(an, O_ANIM_COLOR) == g_lineColor) set_line_color(an, sp, L->orig);
    L->on = 0; L->anim = NULL; L->sprite = NULL; L->tex = 0;
    mark_dirty(L->line);
}

static int line_on_path(const Line *L)
{
    return L->a && L->b && L->a->hl && (L->b->hl || (g_lineToResearched && icon_state(L->b) == ST_RESEARCHED));
}

/* a path line can be rebuilt as a vanilla one (the zoom calls LineSetup): switch it again */
static void lines_recheck(void)
{
    for (int i = 0; i < g_b.nl; i++) {
        Line *L = &g_b.l[i];
        if (!L->on) continue;
        uint8_t *sp, *an = line_anim(L, &sp);
        if (an && (an != L->anim || sp != L->sprite || U32(an, O_ANIM_COLOR) != g_lineColor)) line_on(L);
    }
}

/* ------------------------------------------------------------------------------------ */
/* hover -> path                                                                        */
/* ------------------------------------------------------------------------------------ */
/* hovered dialog -> research icon of the bound tree (the hovered one can be the icon or one of its children) */
static Ent *hovered_ent(uint8_t *h)
{
    for (int k = 0; h && k < 8; k++, h = PTR(h, O_DLG_PARENT)) {
        if (VT(h) == V_ICON) return PTR(h, O_DLG_PARENT) == g_b.units ? ent_of_icon(h) : NULL;
        if (h == g_b.units || h == g_b.tree) return NULL;
    }
    return NULL;
}

static void set_target(Ent *t)
{
    static Ent *chain[MAX_ICONS];
    int n = t && icon_state(t) != ST_RESEARCHED ? missing_chain(t, 1, chain, MAX_ICONS) : 0;   /* researched: nothing */
    unsigned gen = ++g_b.gen;
    for (int i = 0; i < n; i++) chain[i]->seen = gen;
    int iconsOn = 0, iconsOff = 0, linesOn = 0, linesOff = 0;
    for (int i = 0; i < g_b.n; i++) {
        Ent *e = &g_b.e[i];
        int want = e->seen == gen;
        if (want == e->hl) continue;
        e->hl = want;
        if (e->glow) g_setActive(e->glow, want);
        mark_dirty(e->icon);
        if (want) iconsOn++; else iconsOff++;
    }
    for (int i = 0; i < g_b.nl; i++) {
        Line *L = &g_b.l[i];
        int want = line_on_path(L);
        if (want && !L->on) { line_on(L); linesOn += L->on; }
        else if (!want && L->on) { line_off(L); linesOff++; }
    }
    g_b.target = t;
    if (t) VLOG(10, "research path: hover %s (state %d): %d unit(s) on the path - icons %d on / %d off, lines %d on / %d off",
                t->key, icon_state(t), n, iconsOn, iconsOff, linesOn, linesOff);
}

/* tree draw (every frame while shown): follow the hover before the icons are drawn */
static void path_tree_draw(uint8_t *tree)
{
    if (!tree || tree != g_b.tree || !g_hovered) return;
    uint8_t *h = *g_hovered;
    if (h != g_b.lastHover) {
        g_b.lastHover = h;
        Ent *t = hovered_ent(h);
        if (t != g_b.target) set_target(t);
    }
    if (g_b.target && g_b.nl) lines_recheck();
}

static void path_tree_closing(uint8_t *tree)
{
    if (tree && tree == g_b.tree) {
        if (g_b.target) set_target(NULL);                /* icons and lines are still alive: back to vanilla */
        tree_unbind("tree closed");
    }
}

/* icon frame map, after the original filled it: an icon on the path gets another frame of its button as "normal" */
static void path_icon_frames(uint8_t *icon, uint32_t *out)
{
    Ent *e = ent_of_icon(icon);
    if (e && e->hl) out[0] = out[g_hlFrame];
}

/* icon locked hint, after the original returned true: "Research previous unit to unlock" + the missing units */
static void path_icon_hint(uint8_t *icon, MsString *s)
{
    Ent *e = ent_of_icon(icon);
    if (!e || icon_state(e) != ST_LOCKED || !ms_ok(s, 4096)) return;
    static char buf[4096];
    size_t base = s->size;
    if (base >= sizeof buf / 2) return;
    memcpy(buf, ms_data(s), base);
    size_t add = requires_text(e, buf + base, sizeof buf - base);
    if (!add) return;
    g_assign(s, buf, base + add);
    VLOG(10, "research path: tooltip %s: %s", e->key, log_text(buf + base));
}

/* ------------------------------------------------------------------------------------ */
/* settings                                                                             */
/* ------------------------------------------------------------------------------------ */
/* <root>\mods\<mod>\resource\[40k_]<res>.* exists?  (40k_ = the first folder gem_vfs_redirect serves)
   -> 1 and that file, game-relative, in `found`. root = the game folder. */
static int mod_has_resource(const wchar_t *root, const char *res, wchar_t *found, size_t nfound)
{
    wchar_t wres[192]; MultiByteToWideChar(CP_UTF8, 0, res[0] == '/' ? res + 1 : res, -1, wres, 192);
    for (wchar_t *c = wres; *c; c++) if (*c == L'/') *c = L'\\';
    wchar_t wdir[192]; wcscpy(wdir, wres);                /* folder part of the resource, for the report */
    wchar_t *ls = wcsrchr(wdir, L'\\'); if (ls) ls[1] = 0; else wdir[0] = 0;
    wchar_t pat[MAX_PATH]; _snwprintf(pat, MAX_PATH, L"%ls\\mods\\*", root); pat[MAX_PATH - 1] = 0;
    WIN32_FIND_DATAW md; HANDLE hm = FindFirstFileW(pat, &md);
    if (hm == INVALID_HANDLE_VALUE) return 0;
    int ok = 0;
    do {
        if (!(md.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || md.cFileName[0] == L'.') continue;
        for (int pre = 0; pre < 2 && !ok; pre++) {
            const wchar_t *px = pre ? L"40k_" : L"";
            wchar_t fp[MAX_PATH];
            _snwprintf(fp, MAX_PATH, L"%ls\\mods\\%ls\\resource\\%ls%ls.*", root, md.cFileName, px, wres); fp[MAX_PATH - 1] = 0;
            WIN32_FIND_DATAW fd; HANDLE hf = FindFirstFileW(fp, &fd);
            if (hf == INVALID_HANDLE_VALUE) continue;
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                _snwprintf(found, nfound, L"mods\\%ls\\resource\\%ls%ls%ls", md.cFileName, px, wdir, fd.cFileName);
                found[nfound - 1] = 0;
                ok = 1;
            } while (!ok && FindNextFileW(hf, &fd));
            FindClose(hf);
        }
    } while (!ok && FindNextFileW(hm, &md));
    FindClose(hm);
    return ok;
}

/* ini text: \n = new line, \s = a space (keeps spaces at the start/end of a value) */
static void unescape(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++) {
        if (r[0] == '\\' && r[1] == 'n') { *w++ = '\n'; r++; }
        else if (r[0] == '\\' && r[1] == 's') { *w++ = ' '; r++; }
        else *w++ = *r;
    }
    *w = 0;
}

/* "FFFFFFFF", "#RRGGBB", "0xAARRGGBB" -> 1 and the colour (RRGGBB = opaque) */
static int parse_color(const char *lc, uint32_t *out)
{
    const char *q = lc[0] == '#' ? lc + 1 : (lc[0] == '0' && (lc[1] == 'x' || lc[1] == 'X')) ? lc + 2 : lc;
    char *e; unsigned long long v = strtoull(q, &e, 16);
    if (e == q || *e || strlen(q) > 8) return 0;
    *out = (uint32_t)(strlen(q) <= 6 ? (v | 0xFF000000ull) : v);
    return 1;
}

/* exactly one %d and no other conversion */
static int more_ok(const char *more)
{
    const char *pc = strchr(more, '%');
    return pc && pc[1] == 'd' && !strchr(pc + 2, '%');
}

static void path_read_ini(void)
{
    g_hlFrame          = ini_int("highlight_frame", 1);
    if (g_hlFrame < 0 || g_hlFrame > 3) g_hlFrame = 1;
    ini_str("glow_widget", "rp_glow", g_glowName, sizeof g_glowName);
    g_lineToResearched = ini_int("line_to_researched", 1);
    g_limitFrames = ini_int("limit_frames", 1);                                  /* 0.6 */
    ini_str("limit_widget", "uc_limited", g_limName, sizeof g_limName);
    ini_str("rare_widget", "uc_rare", g_rareName, sizeof g_rareName);
    ini_str("line_texture", "progress_line_selected", g_lineTexName, sizeof g_lineTexName);
    g_lineTexCheck     = ini_int("line_texture_check", 1);
    char lc[32]; ini_str("line_color", "FFFFFFFF", lc, sizeof lc);
    g_lineColor = 0xFFFFFFFF;
    if (!parse_color(lc, &g_lineColor)) logf_("ini: line_color=%s is not AARRGGBB / RRGGBB - FFFFFFFF used", lc);
    char nlb[400]; ini_str("no_lines", "", nlb, sizeof nlb);
    g_nNoLines = 0;
    for (char *p = nlb; *p && g_nNoLines < MAX_NOLINES;) {
        char *e = strchr(p, ','); size_t n = e ? (size_t)(e - p) : strlen(p);
        while (n && (*p == ' ' || *p == '\t')) { p++; n--; }
        while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
        if (n >= 3 && n < 32) { memcpy(g_noLines[g_nNoLines], p, n); g_noLines[g_nNoLines++][n] = 0; }
        else if (n) logf_("ini: no_lines item \"%.*s\" must be 3-31 characters - ignored", (int)n, p);
        if (!e) break;
        p = e + 1;
    }
    g_maxNames         = clampi(ini_int("tooltip_max_names", 4), 1, 64);
    g_reqLoc = 0;                                        /* 0.7: the language texts are looked up again */
    ini_str("tooltip_prefix", "\\nRequires:\\s", g_reqPrefix, sizeof g_reqPrefix); unescape(g_reqPrefix);
    ini_str("tooltip_separator", ",\\s", g_reqSep, sizeof g_reqSep); unescape(g_reqSep);
    ini_str("tooltip_anyof_prefix", "\\nRequires any of:\\s", g_anyPrefix, sizeof g_anyPrefix); unescape(g_anyPrefix);
    char more[64]; ini_str("tooltip_more", ",\\s+%d more", more, sizeof more); unescape(more);
    strcpy(g_reqMore, ", +%d more");
    if (more_ok(more)) strcpy(g_reqMore, more);
    else logf_("ini: tooltip_more must hold exactly one %%d - the default is used");
}

/* the selected-line texture: <folder of the vanilla line>/<line_texture>, used only if a mod ships it.
   Returns the state text for the log and sets g_useLineTex. */
static const char *setup_line_texture(const wchar_t *gameRoot)
{
    g_useLineTex = 0;
    if (!g_lineTexName[0]) return "vanilla (line_texture empty)";
    for (const char *c = g_lineTexName; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
            return "vanilla (line_texture: only letters, digits, _ and -; no folder, no extension)";
    const char *slash = strrchr(g_lineTexVanilla, '/');
    if (!slash) return "vanilla (engine texture name has no folder)";
    snprintf(g_lineTexSel, sizeof g_lineTexSel, "%.*s%s", (int)(slash + 1 - g_lineTexVanilla), g_lineTexVanilla, g_lineTexName);
    g_lineTexSelLen = strlen(g_lineTexSel);
    if (!g_lineTexCheck) { g_useLineTex = 1; return "ON (not checked: line_texture_check=0)"; }
    wchar_t found[MAX_PATH];
    if (!gameRoot || !mod_has_resource(gameRoot, g_lineTexSel, found, MAX_PATH)) {
        logf_("selected-line texture %s.* not found under mods\\*\\resource\\ - path lines keep the vanilla texture", g_lineTexSel);
        return "vanilla (file not found in any mod)";
    }
    g_useLineTex = 1;
    logf_("selected-line texture %s = %ls", g_lineTexSel, found);
    return "ON";
}
