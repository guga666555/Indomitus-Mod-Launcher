/*
 * GEM ResearchTree 0.2 - features: section tabs, preview toggle, per-army background; 0.4: doctrine buttons, zoom hint.
 * Shared by them and by the any-of rule (rt_anyof.c): the army played, the [tabs] / [anyof] ini sections, button
 * labels, button click mapping.
 * 0.3: the effective any-of lists ([anyof] names + the ";any" marks of the research file, rt_marks.c); the tab texts
 * and the row pitch are also used by the section bands (rt_sec.c), which bind and unbind with the rest here.
 * 0.4: doctrine buttons ([doctrines]: a toggle per doctrine, a tab click then goes to that doctrine's row of the
 * section); the zoom hint text gives way when the strip's first row has no room for it.
 *
 * All of them work on widgets the tree LAYOUT must have (DynamicCampaignResearchTree.xml, staged under mod\):
 *   rt_bar                 the panel that holds the buttons below, hidden in the XML (<Visible value="false"/>):
 *                          shown when a tab or the toggle is in use, so a game without this dll shows none of it
 *   rt_tab_1 .. rt_tab_8   FrameButtons: labelled from [tabs] <army>=Label:row,...; the ones not used are hidden
 *   rt_preview_toggle      FrameButton: hides / shows the unit preview ("inspector"); hidden when not usable
 *   rt_bg_<army>           any dialog, hidden in the XML: shown for the army played
 *   rt_doc_1 .. rt_doc_6   0.4 FrameButtons: labelled from [doctrines] <army>=Label;Tab:row;...; the ones not used hidden
 *   rt_doc_row             0.4 the panel that holds them (optional), hidden in the XML: shown while the army has a doctrine
 *   rt_zoom_hint           0.4 the "Ctrl + mouse wheel: zoom" StaticText (optional; the layout shows it): hidden while
 *                          its panel and the tabs' panel do not fit side by side in their row
 * A widget that is not in the layout = that feature does nothing for the tree (one log line). rt_bar is optional
 * (a layout can hide the buttons one by one instead).
 * Button clicks reach the tree's Notify (the engine's AddNotifyMapping, as its own btn_clear / btn_research) with the
 * codes below; the merged Notify hook handles them and does not pass them to the engine.
 */
#define MAX_ARMIES 8
#define MAX_TABS   8
#define MAX_ANYOF  128
#define RT_CODE_TOGGLE 0x47540001u
#define RT_CODE_TAB    0x47540010u                      /* + tab index 0..7 */
#define MAX_DOCS   6
#define RT_CODE_DOC    0x47540020u                      /* 0.4: + doctrine index 0..5 */

/* rt_sec.c (0.3) */
static void sec_unbind(void);
static void sec_bind(uint8_t *tree, int haveArmy);
static int  sec_same_widgets(uint8_t *tree);
static int  sec_wants_pitch(void);
static void sec_tab_clicked(int tab, int scrollY);
static int  sec_which(uint8_t *tree, int *scrollY);     /* 0.4: the section in view (index into [tabs]), -1 = unknown */
static void sec_fmt(char *out, size_t n, const char *text);   /* 0.4: `text` in tab_active_format */
/* rt_marks.c (0.3): army of the research file last read ("" = none yet); the engine's entry count of that load */
static const char *mk_last_army(void);
static void mk_calls_check(const char *when);

static int key_cmp(const char *a, size_t an, const char *b, size_t bn)
{
    int c = memcmp(a, b, an < bn ? an : bn);
    return c ? c : (an < bn ? -1 : an > bn);
}

/* ------------------------------------------------------------------------------------ */
/* [tabs] and [anyof]: one line per army, "<army>=item,item,..."                        */
/* ------------------------------------------------------------------------------------ */
typedef struct { char label[64]; double row; char text[64]; } Tab;   /* text: 0.9, the words of a ";button" mark, shown when the game has no text for label */
typedef struct { char army[24]; int n, dropped; Tab t[MAX_TABS]; } TabList;
typedef struct { char army[24]; int n, dropped; char name[MAX_ANYOF][64]; } AnyList;   /* names sorted */
/* 0.9: places 0..7 = the ini lines; from 8 on two banks per army that has ";button" marks in its research file (rt_marks.c) */
#define MAX_LISTS (MAX_ARMIES * 3)
static TabList g_tabLists[MAX_LISTS];
static char g_btnArmy[MAX_ARMIES][24]; static int g_nBtnArmy;
static volatile LONG g_btnBank[MAX_ARMIES];             /* the bank in use, -1 = the file has no such mark (now): the ini lines count */
static int g_btnMarks = 1;                              /* button_marks */
static AnyList g_anyLists[MAX_ARMIES];
static int g_nTabLists, g_nAnyLists;

static void trim(const char **s, size_t *n)
{
    while (*n && (**s == ' ' || **s == '\t')) { (*s)++; (*n)--; }
    while (*n && ((*s)[*n - 1] == ' ' || (*s)[*n - 1] == '\t' || (*s)[*n - 1] == '\r')) (*n)--;
}

/* "<army>=value": the army (lower case, a-z 0-9 _, at most 23) and the value. 0 = not such a line. */
static int line_army(const char *line, char *army, const char **val)
{
    const char *eq = strchr(line, '=');
    if (!eq) return 0;
    const char *a = line; size_t n = (size_t)(eq - line); trim(&a, &n);
    if (!n || n > 23) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = a[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return 0;
        army[i] = c;
    }
    army[n] = 0; *val = eq + 1;
    return 1;
}

/* the place of the army's file buttons in g_tabLists / g_docLists, -1 = none */
static int btn_place(const char *army)
{
    for (int i = 0; i < g_nBtnArmy; i++)
        if (!strcmp(g_btnArmy[i], army)) { LONG k = g_btnBank[i]; return k < 0 ? -1 : MAX_ARMIES + 2 * i + (int)k; }
    return -1;
}

static const TabList *tablist_of(const char *army)
{
    int k = btn_place(army);
    if (k >= 0) return &g_tabLists[k];
    for (int i = 0; i < g_nTabLists; i++) if (!strcmp(g_tabLists[i].army, army)) return &g_tabLists[i];
    return NULL;
}
static const AnyList *anylist_of(const char *army)
{
    for (int i = 0; i < g_nAnyLists; i++) if (!strcmp(g_anyLists[i].army, army)) return &g_anyLists[i];
    return NULL;
}

/* a row number: digits with at most one '.', 0 .. 100000 (no sign, no exponent, no nan / inf) */
static int parse_row(const char *s, size_t n, double *out)
{
    char b[24]; int dots = 0, digits = 0;
    if (!n || n >= sizeof b) return 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '.') dots++;
        else if (s[i] >= '0' && s[i] <= '9') digits++;
        else return 0;
    }
    if (dots > 1 || !digits) return 0;
    memcpy(b, s, n); b[n] = 0;
    double v = strtod(b, NULL);
    if (!(v >= 0 && v <= 100000)) return 0;
    *out = v;
    return 1;
}

/* one [tabs] line. Returns the tabs taken (0..8), -1 = line refused. Bad items are skipped and counted (dropped). */
static int tabs_add_line(const char *line)
{
    char army[24]; const char *v;
    if (!line_army(line, army, &v)) { logf_("ini [tabs]: \"%.60s\" is not <army>=Label:row,... - ignored", line); return -1; }
    if (tablist_of(army)) { logf_("ini [tabs]: a second line for army \"%s\" - ignored", army); return -1; }
    if (g_nTabLists >= MAX_ARMIES) { logf_("ini [tabs]: more than %d armies - \"%s\" ignored", MAX_ARMIES, army); return -1; }
    TabList *T = &g_tabLists[g_nTabLists];
    memset(T, 0, sizeof *T); strcpy(T->army, army);
    for (const char *p = v;;) {
        const char *e = strchr(p, ','); size_t n = e ? (size_t)(e - p) : strlen(p);
        const char *it = p; trim(&it, &n);
        if (n) {
            const char *c = NULL;
            for (size_t i = n; i-- > 0;) if (it[i] == ':') { c = it + i; break; }   /* the last ':' (a label may hold one) */
            const char *lb = it, *num = c ? c + 1 : NULL; size_t ln = c ? (size_t)(c - it) : 0, nn = c ? (size_t)(it + n - num) : 0;
            double row = 0;
            if (c) { trim(&lb, &ln); trim(&num, &nn); }
            if (!c || !ln || ln > 63 || !parse_row(num, nn, &row)) {
                logf_("ini [tabs] %s: \"%.*s\" is not Label:row (row = a number from 0, decimals allowed) - skipped", army, (int)(n > 80 ? 80 : n), it);
                T->dropped++;
            } else if (T->n >= MAX_TABS) {
                logf_("ini [tabs] %s: more than %d tabs - \"%.*s\" skipped", army, MAX_TABS, (int)ln, lb);
                T->dropped++;
            } else {
                memcpy(T->t[T->n].label, lb, ln); T->t[T->n].label[ln] = 0; T->t[T->n].row = row; T->n++;
            }
        }
        if (!e) break;
        p = e + 1;
    }
    g_nTabLists++;
    return T->n;
}

static int name_cmp(const void *a, const void *b) { return key_cmp(a, strlen(a), b, strlen(b)); }

/* one [anyof] line. Returns the names taken, -1 = line refused. */
static int anyof_add_line(const char *line)
{
    char army[24]; const char *v;
    if (!line_army(line, army, &v)) { logf_("ini [anyof]: \"%.60s\" is not <army>=name,name,... - ignored", line); return -1; }
    if (anylist_of(army)) { logf_("ini [anyof]: a second line for army \"%s\" - ignored", army); return -1; }
    if (g_nAnyLists >= MAX_ARMIES) { logf_("ini [anyof]: more than %d armies - \"%s\" ignored", MAX_ARMIES, army); return -1; }
    AnyList *L = &g_anyLists[g_nAnyLists];
    memset(L, 0, sizeof *L); strcpy(L->army, army);
    for (const char *p = v;;) {
        const char *e = strchr(p, ','); size_t n = e ? (size_t)(e - p) : strlen(p);
        const char *it = p; trim(&it, &n);
        if (n) {
            int ok = n <= 63, dup = 0;
            for (size_t i = 0; ok && i < n; i++) if ((unsigned char)it[i] < 0x20 || it[i] == '=') ok = 0;
            for (int i = 0; ok && i < L->n && !dup; i++) dup = strlen(L->name[i]) == n && !memcmp(L->name[i], it, n);
            if (!ok) { logf_("ini [anyof] %s: \"%.*s\" is not a research name (1-63 characters) - skipped", army, (int)(n > 80 ? 80 : n), it); L->dropped++; }
            else if (dup) { /* listed twice: once is enough */ }
            else if (L->n >= MAX_ANYOF) { logf_("ini [anyof] %s: more than %d names - \"%.*s\" skipped", army, MAX_ANYOF, (int)n, it); L->dropped++; }
            else { memcpy(L->name[L->n], it, n); L->name[L->n][n] = 0; L->n++; }
        }
        if (!e) break;
        p = e + 1;
    }
    qsort(L->name, (size_t)L->n, sizeof L->name[0], name_cmp);
    g_nAnyLists++;
    return L->n;
}

static int anylist_has(const AnyList *L, const char *k, size_t n)
{
    int lo = 0, hi = L->n;
    while (lo < hi) {
        int m = (lo + hi) / 2, c = key_cmp(L->name[m], strlen(L->name[m]), k, n);
        if (!c) return 1;
        if (c < 0) lo = m + 1; else hi = m;
    }
    return 0;
}

/* total [anyof] names over all armies */
static int anyof_total(void) { int t = 0; for (int i = 0; i < g_nAnyLists; i++) t += g_anyLists[i].n; return t; }

/* ------------------------------------------------------------------------------------ */
/* 0.4 [doctrines]: several lines per army, one doctrine each, "<army>=Label;Tab:row;Tab:row;..." */
/* ------------------------------------------------------------------------------------ */
/* row[t] counts when bit t of `has` is set; t = the tab's index in the army's [tabs] line */
typedef struct { char label[64]; int n; unsigned has; double row[MAX_TABS]; char text[64]; } Doc;
typedef struct { char army[24]; int n, dropped; Doc d[MAX_DOCS]; } DocList;
static DocList g_docLists[MAX_LISTS];
static int g_nDocLists;
static int g_docSel[MAX_LISTS] = { [0 ... MAX_LISTS - 1] = -1 };   /* the doctrine selected per army (index into its list), -1 = none: kept while the game runs */

static const DocList *doclist_of(const char *army)
{
    int k = btn_place(army);
    if (k >= 0) return g_docLists[k].n ? &g_docLists[k] : NULL;
    for (int i = 0; i < g_nDocLists; i++) if (!strcmp(g_docLists[i].army, army)) return &g_docLists[i];
    return NULL;
}
static int docs_total(void) { int t = 0; for (int i = 0; i < g_nDocLists; i++) t += g_docLists[i].n; return t; }

/* the same text, A-Z = a-z */
static int label_eq(const char *a, size_t an, const char *b)
{
    if (strlen(b) != an) return 0;
    for (size_t i = 0; i < an; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

/* one [doctrines] line = one doctrine. Returns the rows taken (1..8), -1 = line refused. Tab = the label of a [tabs]
   entry of that army as written there (case ignored); bad items are skipped and counted (dropped). [tabs] is read first. */
static int docs_add_line(const char *line)
{
    char army[24]; const char *v;
    if (!line_army(line, army, &v)) { logf_("ini [doctrines]: \"%.60s\" is not <army>=Label;Tab:row;Tab:row;... - ignored", line); return -1; }
    const TabList *tl = tablist_of(army);
    if (!tl || !tl->n) { logf_("ini [doctrines]: army \"%s\" has no [tabs] line - \"%.60s\" ignored", army, line); return -1; }
    DocList *L = NULL;
    for (int i = 0; i < g_nDocLists; i++) if (!strcmp(g_docLists[i].army, army)) L = &g_docLists[i];
    if (!L) {
        if (g_nDocLists >= MAX_ARMIES) { logf_("ini [doctrines]: more than %d armies - \"%s\" ignored", MAX_ARMIES, army); return -1; }
        L = &g_docLists[g_nDocLists++];
        memset(L, 0, sizeof *L); strcpy(L->army, army);
    }
    const char *e = strchr(v, ';'), *lb = v; size_t ln = e ? (size_t)(e - v) : strlen(v);
    trim(&lb, &ln);
    if (!ln || ln > 63) { logf_("ini [doctrines] %s: \"%.60s\" has no label (1-63 characters before the first ;) - ignored", army, v); L->dropped++; return -1; }
    for (int i = 0; i < L->n; i++)
        if (label_eq(lb, ln, L->d[i].label)) { logf_("ini [doctrines] %s: a second line for doctrine \"%s\" - ignored", army, L->d[i].label); L->dropped++; return -1; }
    if (L->n >= MAX_DOCS) { logf_("ini [doctrines] %s: more than %d doctrines - \"%.*s\" ignored", army, MAX_DOCS, (int)ln, lb); L->dropped++; return -1; }
    Doc D; memset(&D, 0, sizeof D); memcpy(D.label, lb, ln);
    for (const char *p = e ? e + 1 : NULL; p;) {
        const char *q = strchr(p, ';'); size_t n = q ? (size_t)(q - p) : strlen(p);
        const char *it = p; trim(&it, &n);
        if (n) {
            const char *c = NULL;
            for (size_t i = n; i-- > 0;) if (it[i] == ':') { c = it + i; break; }   /* the last ':' (a tab label may hold one) */
            const char *tb = it, *num = c ? c + 1 : NULL; size_t tn = c ? (size_t)(c - it) : 0, nn = c ? (size_t)(it + n - num) : 0;
            double row = 0; int t = -1;
            if (c) { trim(&tb, &tn); trim(&num, &nn); }
            for (int i = 0; c && tn && i < tl->n && t < 0; i++) if (label_eq(tb, tn, tl->t[i].label)) t = i;
            if (!c || !tn || !parse_row(num, nn, &row)) {
                logf_("ini [doctrines] %s \"%s\": \"%.*s\" is not Tab:row (row = a number from 0, decimals allowed) - skipped", army, D.label, (int)(n > 80 ? 80 : n), it);
                L->dropped++;
            } else if (t < 0) {
                logf_("ini [doctrines] %s \"%s\": \"%.*s\" is not a tab of [tabs] %s - skipped", army, D.label, (int)(tn > 80 ? 80 : tn), tb, army);
                L->dropped++;
            } else if (D.has >> t & 1) {
                logf_("ini [doctrines] %s \"%s\": a second row for tab \"%s\" - skipped", army, D.label, tl->t[t].label);
                L->dropped++;
            } else { D.has |= 1u << t; D.row[t] = row; D.n++; }
        }
        p = q ? q + 1 : NULL;
    }
    if (!D.n) { logf_("ini [doctrines] %s: doctrine \"%s\" has no usable Tab:row item - ignored", army, D.label); L->dropped++; return -1; }
    L->d[L->n++] = D;
    return D.n;
}

/* ---- 0.3: the effective any-of list of an army = its [anyof] line (g_anyLists, fixed after the ini is read) UNION
   the ";any" marks of its research file (replaced at every load of that file). Two copies: a new state is built in
   the copy not in use, then the index is switched and the generation raised (ao_list drops its cache). ---- */
static AnyList g_anyEff[2][MAX_ARMIES];
static int g_nAnyEff[2];
static volatile LONG g_anyEffIdx, g_anyGen;

static const AnyList *anyeff_of(const char *army)
{
    int k = (int)g_anyEffIdx & 1;
    for (int i = 0; i < g_nAnyEff[k]; i++) if (!strcmp(g_anyEff[k][i].army, army)) return &g_anyEff[k][i];
    return NULL;
}

/* the ini lists alone: at start, and when the file marks are dropped */
static void anyeff_reset(void)
{
    int nx = 1 - ((int)g_anyEffIdx & 1);
    memcpy(g_anyEff[nx], g_anyLists, sizeof g_anyLists); g_nAnyEff[nx] = g_nAnyLists;
    InterlockedExchange(&g_anyEffIdx, nx); InterlockedIncrement(&g_anyGen);
}

/* the file marks of `army` become names[0..n) (any order). Returns the size of the army's list (-1 = no room for
   another army); *added = marks that are in it and not in the ini line, *dropped = marks that did not fit. */
static int anyeff_set_marks(const char *army, const char (*names)[64], int n, int *added, int *dropped)
{
    int cur = (int)g_anyEffIdx & 1, nx = 1 - cur;
    *added = 0; *dropped = 0;
    memcpy(g_anyEff[nx], g_anyEff[cur], sizeof g_anyEff[0]); g_nAnyEff[nx] = g_nAnyEff[cur];
    AnyList *L = NULL;
    for (int i = 0; i < g_nAnyEff[nx]; i++) if (!strcmp(g_anyEff[nx][i].army, army)) L = &g_anyEff[nx][i];
    if (!L) {
        if (!n) return 0;                               /* nothing listed for this army, nothing to add */
        if (g_nAnyEff[nx] >= MAX_ARMIES) { *dropped = n; return -1; }
        L = &g_anyEff[nx][g_nAnyEff[nx]++];
        memset(L, 0, sizeof *L); snprintf(L->army, sizeof L->army, "%s", army);
    }
    const AnyList *ini = anylist_of(army);
    L->n = 0; L->dropped = 0;
    if (ini) { memcpy(L->name, ini->name, sizeof ini->name[0] * (size_t)ini->n); L->n = ini->n; }
    for (int i = 0; i < n; i++) {
        int dup = 0;
        for (int j = 0; j < L->n && !dup; j++) dup = !strcmp(L->name[j], names[i]);
        if (dup) continue;
        if (L->n >= MAX_ANYOF) { (*dropped)++; continue; }
        snprintf(L->name[L->n++], sizeof L->name[0], "%s", names[i]); (*added)++;
    }
    qsort(L->name, (size_t)L->n, sizeof L->name[0], name_cmp);
    int total = L->n;
    if (!total && !ini) {                               /* no ini line and no mark left: the army gives its place back (there are MAX_ARMIES) */
        *L = g_anyEff[nx][g_nAnyEff[nx] - 1]; g_nAnyEff[nx]--;
    }
    InterlockedExchange(&g_anyEffIdx, nx); InterlockedIncrement(&g_anyGen);
    return total;
}

/* every "key=value" line of an ini section, as UTF-8 */
static void ini_section(const wchar_t *sect, int (*add)(const char *line))
{
    static wchar_t wb[32767]; static char line[8192];
    DWORD n = GetPrivateProfileSectionW(sect, wb, 32767, g_ini);
    if (n >= 32765) logf_("ini: section [%ls] is too long (cut at 32765 characters)", sect);
    for (wchar_t *p = wb; *p; p += wcslen(p) + 1) {
        if (!WideCharToMultiByte(CP_UTF8, 0, p, -1, line, sizeof line, NULL, NULL)) { logf_("ini [%ls]: a line is too long - skipped", sect); continue; }
        add(line);
    }
}

/* ------------------------------------------------------------------------------------ */
/* the army played                                                                      */
/* ------------------------------------------------------------------------------------ */
/* The text that fills "unit_research_%1%.set": tree -> owner (campaign view) -> its session -> army name, a
   std::string of 1..23 characters a-z 0-9 _ (the rule of the ini lines). In the game it is heap-allocated (0.2 run of
   Dec 12 2026: size 2, capacity 31; the engine tests the capacity itself, Research::Load exe+0xDC9EC), so the pointer
   is followed after VirtualQuery says the bytes are readable; an in-place string (capacity 15) is read as it stands.
   Anything else = unknown, logged. */
static int rd_ok(const void *p, size_t n);              /* rt_marks.c */
static int army_text(const char *d, size_t n, char *out)
{
    if (!d || n < 1 || n > 23) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = d[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) { out[0] = 0; return 0; }
        out[i] = c;
    }
    out[n] = 0;
    return 1;
}
static int tree_army(uint8_t *tree, char *out)
{
    out[0] = 0;
    uint8_t *owner = tree ? PTR(tree, O_TREE_OWNER) : NULL;
    if (!owner || VT(owner) != V_VIEW) { LOG_CAPPED(3, "army: the research tree's owner is not the campaign view - army unknown"); return 0; }
    const MsString *s = (const MsString *)(owner + O_VIEW_SESSION + O_SES_ARMY + O_NAME_STR);
    const char *d = NULL;
    if (s->size >= 1 && s->size <= 23 && s->size <= s->cap) {
        if (s->cap == 15) d = s->u.buf;
        else if (s->cap > 15 && s->cap < 4096 && rd_ok(s->u.ptr, s->size)) d = s->u.ptr;
    }
    if (army_text(d, d ? s->size : 0, out)) return 1;
    /* the research file last read is NOT used instead: it may be another army's (logged as a hint only) */
    LOG_CAPPED(3, "army: no army name at view+0x%X (size %llu, capacity %llu%s) - army unknown: tabs, backgrounds, sections and any-of do nothing%s%s",
               O_VIEW_SESSION + O_SES_ARMY + O_NAME_STR, (unsigned long long)s->size, (unsigned long long)s->cap,
               s->cap > 15 && !d ? ", text not readable or not a-z 0-9 _" : "",
               mk_last_army()[0] ? "; research file last read: unit_research_" : "", mk_last_army()[0] ? mk_last_army() : "");
    return 0;
}

/* ------------------------------------------------------------------------------------ */
/* widgets                                                                              */
/* ------------------------------------------------------------------------------------ */
static int dlg_visible(const uint8_t *d) { return (U32(d, O_DLG_FLAGS) & 2) != 0; }
static void dlg_set_visible(uint8_t *d, int v)
{
    if (dlg_visible(d) == (v != 0)) return;
    U32(d, O_DLG_FLAGS) = (U32(d, O_DLG_FLAGS) & ~2u) | (v ? 2u : 0u);
    vcall(d, SL_VISCHANGED);
}

/* ConquestUI's label rule (CU 0.4.3:1242-1262): a text with a '/' and no space is a localisation key. A key the game
   has no text for (nothing, or the key itself comes back) gives `fallback`, or the part after the key's last '/'. */
static int label_is_key(const char *text) { return strchr(text, '/') && !strchr(text, ' '); }
static void ui_label(const char *text, const char *fallback, char *out, size_t n)
{
    if (!label_is_key(text)) { snprintf(out, n, "%s", text); return; }
    void *e = g_locEntry(text);
    const MsString *t = e ? g_locEntryText(e) : NULL;
    size_t kl = strlen(text);
    if (t && ms_ok(t, 400) && t->size && !(t->size == kl && !memcmp(ms_data(t), text, kl))) { snprintf(out, n, "%.*s", (int)t->size, ms_data(t)); return; }
    if (!fallback || !fallback[0]) fallback = strrchr(text, '/') + 1;
    snprintf(out, n, "%s", fallback);
}

/* The widget's own LayoutInit has run: its text style object exists. The engine's text refresh (a FrameButton's
   SetText, a StaticText's measure) reads through that pointer with no null test. Field not found = no check. */
static int dlg_text_ready(const uint8_t *d) { return !O_DLG_STYLE || PTR(d, O_DLG_STYLE) != NULL; }

static int btn_is(const uint8_t *b) { return b && VT(b) == V_FBTN; }
/* 0 = not set: the button is not initialised yet (asked again after the tree's LayoutInit) */
static int btn_text(uint8_t *b, const char *t)
{
    if (!dlg_text_ready(b)) return 0;
    MsString s; ms_view(&s, t, strlen(t));
    ((SetTextFn)VT(b)[SL_BTN_SETTEXT])(b, &s);         /* copies the text */
    return 1;
}

/* the button already sends `code` to `dst` on a click? (its notify list: std::list of {.., command, code, destination}) */
static int btn_mapped(uint8_t *btn, const void *dst, uint32_t code)
{
    uint8_t *head = PTR(btn, O_DLG_NOTIFY);
    if (!head) return 0;
    int n = 0;
    for (uint8_t *node = PTR(head, 0); node && node != head && n < 256; node = PTR(node, 0), n++) {
        const void *d = PTR(node, NM_DST);
        if ((!d || d == dst) && *(int64_t *)(node + NM_CMD) == NOTIFY_ON_CLICK && U32(node, NM_CODE) == code) return 1;
    }
    return 0;
}
/* as the tree's Bind does for btn_clear: or byte [btn+FRAME],1 ; AddNotifyMapping(btn, tree, 7, code) */
static void btn_map(uint8_t *btn, void *tree, uint32_t code)
{
    if (btn_mapped(btn, tree, code)) return;
    U8(btn, O_FBTN_FRAME) |= 1;
    g_notifyMap(btn, tree, NOTIFY_ON_CLICK, (int)code);
}

/* ------------------------------------------------------------------------------------ */
/* state of the bound tree                                                              */
/* ------------------------------------------------------------------------------------ */
static struct {
    uint8_t *tree; char army[24];
    /* tabs */
    uint8_t *tab[MAX_TABS]; int nTabs; const TabList *tl;
    char tabText[MAX_TABS][128];                       /* each tab's plain text (0.3: the active tab mark rewrites the button) */
    int iconH, pitch;                                  /* zoom-1 icon height, row pitch (pixels per grid row at zoom 1) */
    /* preview toggle */
    uint8_t *tgBtn, *insp, *panel, *ndInsp, *ndTree;   /* button, inspector, their PercentPanel, the two share nodes */
    uint8_t *tgSeen;                                   /* the layout's rt_preview_toggle, bound or not */
    float pctInsp, pctTree; Pt minInsp;                /* the layout's own values */
    /* background */
    uint8_t *bg;
    uint8_t *bar;                                      /* rt_bar: the buttons' panel (optional) */
    unsigned lateText;                                 /* buttons whose text could not be set at Bind: bit i = tab i, LATE_TOGGLE, LATE_DOC(i) */
    /* 0.4 doctrine buttons */
    uint8_t *doc[MAX_DOCS], *docRow; int nDocs; const DocList *dl;
    char docText[MAX_DOCS][128];                       /* each button's plain text (the selected one shows tab_active_format) */
    /* 0.4 zoom hint: the text, its panel, the tabs' panel, the row both panels sit in; the text's width when last shown */
    uint8_t *hint, *hintGrp, *tabGrp, *hintRow; int hintW;
} g_ui;
#define LATE_TOGGLE (1u << MAX_TABS)
#define LATE_DOC(i) (1u << (MAX_TABS + 1 + (i)))
static int g_pvHidden;                                  /* preview hidden: kept for the game session */
static int g_tabPitchIni;                               /* tab_row_pitch: 0 = icon height + the research set's IconGap */
static char g_tgHideLabel[96] = "main_menu2/dynamic_campaign/gem_rt_preview_hide", g_tgHideText[64] = "Hide preview";
static char g_tgShowLabel[96] = "main_menu2/dynamic_campaign/gem_rt_preview_show", g_tgShowText[64] = "Show preview";
static char g_bgPrefix[24] = "rt_bg_";
static int g_hintFit = 1;                               /* zoom_hint_fit: hide rt_zoom_hint while the row is too narrow for it */

/* ------------------------------------------------------------------------------------ */
/* tabs                                                                                 */
/* ------------------------------------------------------------------------------------ */
/* the scroll position of a grid row: LayoutInit puts an icon at trunc(pitch * row), the zoom at round(that * zoom) */
static int32_t tab_scroll_y(double row, int pitch, double zoom) { return zscale((int32_t)(pitch * row), zoom); }

static uint8_t *first_icon(uint8_t *tree)
{
    uint8_t *units = PTR(tree, O_TREE_UNITS), **b, **e;
    if (!units || !child_vec(units, &b, &e)) return NULL;
    for (; b < e; b++) if (*b && VT(*b) == V_ICON) return *b;
    return NULL;
}

static void tabs_bind(uint8_t *tree, int haveArmy)
{
    int nb = 0; char id[16];
    for (int i = 0; i < MAX_TABS; i++) {
        snprintf(id, sizeof id, "rt_tab_%d", i + 1);
        uint8_t *b = find_child(tree, id);
        if (!btn_is(b)) break;
        g_ui.tab[nb++] = b;
    }
    if (!nb) { if (g_on[FE_TABS]) LOG_CAPPED(3, "tabs: the tree layout has no rt_tab_1 FrameButton (DynamicCampaignResearchTree.xml) - no tabs"); return; }
    const TabList *tl = haveArmy && g_on[FE_TABS] ? tablist_of(g_ui.army) : NULL;   /* feature off: the buttons are only hidden */
    int n = tl ? tl->n : 0;
    if (n > nb) { LOG_CAPPED(3, "tabs: [tabs] %s has %d tabs, the layout only %d buttons (rt_tab_1..) - the rest is left out", g_ui.army, n, nb); n = nb; }
    for (int i = 0; i < nb; i++) {
        if (i < n) {
            char *text = g_ui.tabText[i]; ui_label(tl->t[i].label, tl->t[i].text, text, sizeof g_ui.tabText[i]);
            if (!btn_text(g_ui.tab[i], text)) g_ui.lateText |= 1u << i;
            btn_map(g_ui.tab[i], tree, RT_CODE_TAB + (uint32_t)i);
        }
        dlg_set_visible(g_ui.tab[i], i < n && !(g_ui.lateText & (1u << i)));   /* spare buttons stay / go hidden; one without its text too */
    }
    g_ui.nTabs = n; g_ui.tl = tl;
    if (!g_on[FE_TABS]) return;
    if (!n) VLOG(6, "tabs: no [tabs] line for army \"%s\" - the %d tab buttons stay hidden", g_ui.army, nb);
    else VLOG(6, "tabs: %d tab(s) for army \"%s\" on %d layout buttons", n, g_ui.army, nb);
}

/* after the tree's LayoutInit, before the zoom is re-applied: the icons have their zoom-1 size */
static void tabs_layoutinit(uint8_t *tree)
{
    if (tree != g_ui.tree || !(g_ui.nTabs || sec_wants_pitch())) return;   /* 0.3: the section bands use the pitch too */
    uint8_t *ic = first_icon(tree);
    g_ui.iconH = ic ? PT(ic, O_DLG_SIZE).y : 0;
    int gap = g_research ? (int)U32(g_research, O_RESEARCH_GAP) : -1;
    if (g_tabPitchIni > 0) g_ui.pitch = g_tabPitchIni;
    else if (g_ui.iconH > 0 && g_ui.iconH <= 4096 && gap >= 0 && gap <= 1024) g_ui.pitch = g_ui.iconH + gap;
    else g_ui.pitch = 0;
    if (g_ui.pitch > 0) VLOG(6, "tabs: row pitch %d px (icon height %d + IconGap %d%s)", g_ui.pitch, g_ui.iconH, gap, g_tabPitchIni > 0 ? "; tab_row_pitch from the ini used" : "");
    else LOG_CAPPED(3, "tabs: row pitch unknown (icon height %d, IconGap %d) - the tabs do nothing; set tab_row_pitch in the ini", g_ui.iconH, gap);
}

/* the zoom now: ours when our zoom runs, else the first icon's height against its zoom-1 height (another dll zooms) */
static double tab_zoom(void)
{
    if (g_on[FE_ZOOM]) return g_zoom;
    uint8_t *ic = first_icon(g_ui.tree);
    if (!ic || g_ui.iconH <= 0) return 1.0;
    double z = (double)PT(ic, O_DLG_SIZE).y / g_ui.iconH;
    return z < 0.1 ? 0.1 : z > 10 ? 10 : z;
}

/* scrolls to `row` for tab i (the horizontal scroll is kept); `doc` = the doctrine whose row it is, NULL = the tab's own */
static void tab_goto(int i, double row, const char *doc)
{
    uint8_t *pane = PTR(g_ui.tree, O_TREE_PANE);
    if (!pane || VT(pane) != V_PANE || g_ui.pitch <= 0) { LOG_CAPPED(3, "tabs: no scroll pane / row pitch - click ignored"); return; }
    double z = tab_zoom();
    Pt sc; g_getScroll(pane, &sc);
    Pt t = { sc.x, tab_scroll_y(row, g_ui.pitch, z) };
    if (g_zm.pane == pane) g_zm.pending = 0;            /* a zoom's pending scroll would undo this one */
    g_setScroll(pane, &t, 0);                           /* the pane clamps it to its range */
    Pt now; g_getScroll(pane, &now);
    sec_tab_clicked(i, now.y);                          /* 0.3: this tab is the active one while the scroll stays there */
    VLOG(20, "tabs: \"%s\"%s%s%s -> row %g, scroll y %d (zoom %d%%, was %d)", g_ui.tl->t[i].label, doc ? " of doctrine \"" : "", doc ? doc : "", doc ? "\"" : "",
         row, t.y, (int)(z * 100 + 0.5), sc.y);
}

/* 0.4: the doctrine selected for the army of the bound tree, NULL = none */
static const Doc *doc_selected(void)
{
    if (!g_on[FE_DOCS] || !g_ui.dl || !g_ui.nDocs) return NULL;
    int sel = g_docSel[g_ui.dl - g_docLists];
    return sel >= 0 && sel < g_ui.nDocs ? &g_ui.dl->d[sel] : NULL;
}

/* the row a click on tab i goes to: the selected doctrine's row for that tab when it has one, else the tab's own */
static double tab_target_row(const TabList *tl, const Doc *D, int i) { return D && (D->has >> i & 1) ? D->row[i] : tl->t[i].row; }

static void tab_click(int i)
{
    if (i < 0 || i >= g_ui.nTabs || !g_ui.tl) return;
    const Doc *D = doc_selected();
    tab_goto(i, tab_target_row(g_ui.tl, D, i), D && (D->has >> i & 1) ? D->label : NULL);
}

/* ------------------------------------------------------------------------------------ */
/* 0.4 doctrine buttons                                                                 */
/* ------------------------------------------------------------------------------------ */
/* button i shows its plain text, or tab_active_format when it is the selected one. 0 = not initialised yet. */
static int doc_text(int i, int marked)
{
    char b[224];
    if (marked) sec_fmt(b, sizeof b, g_ui.docText[i]); else snprintf(b, sizeof b, "%s", g_ui.docText[i]);
    return btn_text(g_ui.doc[i], b);
}

static void docs_bind(uint8_t *tree, int haveArmy)
{
    int nb = 0; char id[16];
    for (int i = 0; i < MAX_DOCS; i++) {
        snprintf(id, sizeof id, "rt_doc_%d", i + 1);
        uint8_t *b = find_child(tree, id);
        if (!btn_is(b)) break;
        g_ui.doc[nb++] = b;
    }
    uint8_t *row = find_child(tree, "rt_doc_row");
    g_ui.docRow = row && row != tree ? row : NULL;
    if (!nb) {
        if (g_on[FE_DOCS]) LOG_CAPPED(1, "doctrines: the tree layout has no rt_doc_1 FrameButton (DynamicCampaignResearchTree.xml) - no doctrine buttons");
        if (g_ui.docRow) dlg_set_visible(g_ui.docRow, 0);
        return;
    }
    const DocList *dl = haveArmy && g_on[FE_DOCS] && g_ui.nTabs > 0 ? doclist_of(g_ui.army) : NULL;   /* feature off / no tabs: the buttons are only hidden */
    int n = dl ? dl->n : 0;
    if (n > nb) { LOG_CAPPED(3, "doctrines: [doctrines] %s has %d doctrines, the layout only %d buttons (rt_doc_1..) - the rest is left out", g_ui.army, n, nb); n = nb; }
    int sel = dl ? g_docSel[dl - g_docLists] : -1;
    if (dl && sel >= n) sel = g_docSel[dl - g_docLists] = -1;
    for (int i = 0; i < nb; i++) {
        if (i < n) {
            ui_label(dl->d[i].label, dl->d[i].text, g_ui.docText[i], sizeof g_ui.docText[i]);
            if (!doc_text(i, i == sel)) g_ui.lateText |= LATE_DOC(i);
            btn_map(g_ui.doc[i], tree, RT_CODE_DOC + (uint32_t)i);
        }
        dlg_set_visible(g_ui.doc[i], i < n && !(g_ui.lateText & LATE_DOC(i)));   /* spare buttons stay / go hidden; one without its text too */
    }
    g_ui.nDocs = n; g_ui.dl = dl;
    if (g_ui.docRow) dlg_set_visible(g_ui.docRow, n > 0);   /* the second row takes no room without a doctrine */
    if (!g_on[FE_DOCS]) return;
    if (!n) VLOG(6, "doctrines: no [doctrines] line for army \"%s\"%s - the %d doctrine buttons stay hidden", g_ui.army, g_ui.nTabs > 0 ? "" : " (or no tabs)", nb);
    else VLOG(6, "doctrines: %d doctrine(s) for army \"%s\" on %d layout buttons%s%s%s", n, g_ui.army, nb, sel >= 0 ? ", selected: \"" : ", none selected",
              sel >= 0 ? dl->d[sel].label : "", sel >= 0 ? "\"" : "");
}

/* a toggle: at most one selected per army; the selected one again = none. Selecting scrolls at once to that
   doctrine's row of the section in view, when it has one; deselecting never scrolls. */
static void doc_click(int i)
{
    if (i < 0 || i >= g_ui.nDocs || !g_ui.dl) return;
    int *sel = &g_docSel[g_ui.dl - g_docLists], was = *sel;
    *sel = was == i ? -1 : i;
    if (was >= 0 && was < g_ui.nDocs && !(g_ui.lateText & LATE_DOC(was))) doc_text(was, 0);
    if (*sel >= 0 && !(g_ui.lateText & LATE_DOC(i))) doc_text(i, 1);
    const Doc *D = &g_ui.dl->d[i];
    if (*sel < 0) { VLOG(20, "doctrines: \"%s\" deselected - the tabs go to their own rows", D->label); return; }
    int act = sec_which(g_ui.tree, NULL);
    if (act < 0 || act >= g_ui.nTabs || !(D->has >> act & 1)) {
        VLOG(20, "doctrines: \"%s\" selected (no row of it for the section in view: no scroll)", D->label);
        return;
    }
    VLOG(20, "doctrines: \"%s\" selected", D->label);
    tab_goto(act, D->row[act], D->label);
}

/* ------------------------------------------------------------------------------------ */
/* 0.4 zoom hint                                                                        */
/* ------------------------------------------------------------------------------------ */
/* The strip's first row is a DockPanel: the tabs' panel docked left, the hint's panel (hint + preview toggle) docked
   right. eDockLayout::Arrange (exe+0x328CA0, 1.069) gives each its preferred width and never clamps, so in a row
   narrower than both the two would overlap. The hint is the part that can go: it is hidden while it does not fit and
   shown again when it does (with 16 px to spare, so the two states can not alternate). OnVisibilityChanged (vt[5])
   invalidates the layout of the dialog's parents itself. */
#define HINT_SPARE 16
static int hint_wanted(int rowW, int tabsW, int grpW, int hintW, int shown)
{
    return shown ? tabsW + grpW <= rowW : tabsW + grpW + hintW + HINT_SPARE <= rowW;
}

static void hint_bind(uint8_t *tree)
{
    if (!g_hintFit || !g_on[FE_TABS] || !g_ui.tab[0]) return;
    uint8_t *h = find_child(tree, "rt_zoom_hint");
    if (!h || h == tree) return;                        /* optional: a layout without the hint */
    uint8_t *grp = PTR(h, O_DLG_PARENT), *tabs = PTR(g_ui.tab[0], O_DLG_PARENT), *row = grp ? PTR(grp, O_DLG_PARENT) : NULL;
    if (!grp || !tabs || !row || grp == tabs || PTR(tabs, O_DLG_PARENT) != row) {
        LOG_CAPPED(1, "zoom hint: rt_zoom_hint's panel and the tabs' panel are not two children of one row - the hint is left as the layout has it");
        return;
    }
    g_ui.hint = h; g_ui.hintGrp = grp; g_ui.tabGrp = tabs; g_ui.hintRow = row;
}

/* every frame the tree is drawn: four numbers compared, an engine call only when the answer changes */
static void hint_frame(void)
{
    uint8_t *h = g_ui.hint;
    if (!h) return;
    int rowW = PT(g_ui.hintRow, O_DLG_SIZE).x, tabsW = PT(g_ui.tabGrp, O_DLG_SIZE).x, grpW = PT(g_ui.hintGrp, O_DLG_SIZE).x, shown = dlg_visible(h);
    if (rowW <= 0 || tabsW <= 0 || grpW < 0 || rowW > 16384 || tabsW > 16384 || grpW > 16384) return;   /* not arranged yet / not sane */
    if (shown && PT(h, O_DLG_SIZE).x > 0 && PT(h, O_DLG_SIZE).x <= 4096) g_ui.hintW = PT(h, O_DLG_SIZE).x;
    int want = hint_wanted(rowW, tabsW, grpW, g_ui.hintW, shown);
    if (want == shown) return;
    dlg_set_visible(h, want);
    VLOG(12, "zoom hint: %s (row %d px, tabs %d px, hint + toggle panel %d px, hint %d px)", want ? "shown again" : "hidden: no room beside the tabs", rowW, tabsW, grpW, g_ui.hintW);
}

/* ------------------------------------------------------------------------------------ */
/* preview toggle                                                                       */
/* ------------------------------------------------------------------------------------ */
/* the share node of `child` in a percent layout: std::map keyed by the child dialog */
static uint8_t *pct_node(uint8_t *layout, const uint8_t *child)
{
    uint8_t *head = PTR(layout, O_PL_MAP);
    if (!head) return NULL;
    uint8_t *node = PTR(head, 8), *best = NULL;
    for (int g = 0; node && node != head && !U8(node, MAP_ISNIL) && g < 64; g++) {
        if (PTR(node, O_PL_KEY) < child) node = PTR(node, MAP_RIGHT);
        else { best = node; node = PTR(node, MAP_LEFT); }
    }
    return best && PTR(best, O_PL_KEY) == child ? best : NULL;
}
static float *pct_of(uint8_t *node) { return (float *)(node + O_PL_PCT); }

static int tg_hides(const uint8_t *lib) { return g_pvHidden && lib && lib == g_ui.insp; }

static void tg_label(void)
{
    char text[128];
    if (g_pvHidden) ui_label(g_tgShowLabel, g_tgShowText, text, sizeof text);
    else ui_label(g_tgHideLabel, g_tgHideText, text, sizeof text);
    if (btn_text(g_ui.tgBtn, text)) g_ui.lateText &= ~LATE_TOGGLE; else g_ui.lateText |= LATE_TOGGLE;
}

/* hidden: the inspector's share goes to the tree side (the percent layout does not skip an invisible child), its
   minimum size to 0, and it is made invisible. shown: the layout's own values back. */
static void tg_apply(void)
{
    if (!g_ui.tgBtn) return;
    int hide = g_pvHidden;
    *pct_of(g_ui.ndInsp) = hide ? 0.0f : g_ui.pctInsp;
    *pct_of(g_ui.ndTree) = hide ? g_ui.pctInsp + g_ui.pctTree : g_ui.pctTree;
    PT(g_ui.insp, O_DLG_MIN) = hide ? (Pt){ 0, 0 } : g_ui.minInsp;
    dlg_set_visible(g_ui.insp, !hide);
    /* eDialog slot 4 returns at once while the dialog's own layout-valid bit is set (exe+0xAC24E0): clear it first,
       as the engine's slot 5 does (exe+0xAC257F); then the panel and its parents are arranged again */
    U32(g_ui.panel, O_DLG_FLAGS) &= ~1u;
    vcall(g_ui.panel, SL_INVALIDATE);
    tg_label();
    VLOG(20, "preview toggle: preview %s (shares: tree side %.2f, inspector %.2f)", hide ? "hidden" : "shown", *pct_of(g_ui.ndTree), *pct_of(g_ui.ndInsp));
}

/* `last` = the last chance for this tree (after LayoutInit): only then a failure is logged */
static void tg_bind(uint8_t *tree, int last)
{
    uint8_t *btn = find_child(tree, "rt_preview_toggle");
    g_ui.tgSeen = btn_is(btn) ? btn : NULL;
    if (btn_is(btn) && !last) dlg_set_visible(btn, 0);  /* hidden until it is known to work */
    if (!g_on[FE_TOGGLE]) return;
    if (!btn_is(btn)) { if (last) LOG_CAPPED(3, "preview toggle: the tree layout has no rt_preview_toggle FrameButton (DynamicCampaignResearchTree.xml) - no toggle"); return; }
    uint8_t *insp = find_child(tree, g_inspectorName), *panel = insp ? PTR(insp, O_DLG_PARENT) : NULL, **b, **e;
    const char *why = NULL; uint8_t *other = NULL, *lay = NULL;
    if (!insp || insp == tree) why = "the layout has no inspector";
    else if (!panel || VT(panel) != V_PPANEL) why = "the inspector's parent is not a PercentPanel";
    else if (!g_libMinIsField && VT(insp) == V_LIB) why = "the library's minimum size is not a plain field";
    else if (!child_vec(panel, &b, &e) || e - b != 2) why = "the PercentPanel does not have exactly two children";
    else {
        other = b[0] == insp ? b[1] : b[0];
        lay = PTR(panel, O_PANEL_LAYOUT);
        if (!lay || VT(lay) != V_PLAYOUT) why = "the panel has no percent layout yet";
        else if (!(g_ui.ndInsp = pct_node(lay, insp)) || !(g_ui.ndTree = pct_node(lay, other))) why = "a child has no share in the percent layout";
    }
    if (!why) {
        g_ui.pctInsp = *pct_of(g_ui.ndInsp); g_ui.pctTree = *pct_of(g_ui.ndTree);
        if (!(g_ui.pctInsp > 0.01f && g_ui.pctInsp < 0.99f && g_ui.pctTree > 0.01f && g_ui.pctTree < 0.99f)) why = "the shares are not two percents between 0 and 1";
    }
    if (why) { if (last) LOG_CAPPED(3, "preview toggle: %s - no toggle (button stays hidden)", why); g_ui.ndInsp = g_ui.ndTree = NULL; return; }
    g_ui.tgBtn = btn; g_ui.insp = insp; g_ui.panel = panel; g_ui.minInsp = PT(insp, O_DLG_MIN);
    btn_map(btn, tree, RT_CODE_TOGGLE);
    dlg_set_visible(btn, 1);
    VLOG(6, "preview toggle: bound (inspector share %.2f, tree side %.2f, inspector min size %d x %d)", g_ui.pctInsp, g_ui.pctTree, g_ui.minInsp.x, g_ui.minInsp.y);
    if (g_pvHidden) tg_apply(); else tg_label();
}

static void tg_click(void)
{
    if (!g_ui.tgBtn) return;
    g_pvHidden = !g_pvHidden;
    tg_apply();
    if (!g_pvHidden && g_pv.bound && g_pv.lib == g_ui.insp && g_pv.clicked) { g_pv.pending = 1; pv_apply(); }   /* the last clicked unit */
}

/* ------------------------------------------------------------------------------------ */
/* background                                                                           */
/* ------------------------------------------------------------------------------------ */
static void bg_bind(uint8_t *tree)
{
    char id[64]; snprintf(id, sizeof id, "%s%s", g_bgPrefix, g_ui.army);
    uint8_t *bg = find_child(tree, id);
    if (!bg || bg == tree) { VLOG(6, "background: the tree layout has no \"%s\" - nothing shown", id); return; }
    dlg_set_visible(bg, 1);
    g_ui.bg = bg;
    VLOG(6, "background: \"%s\" shown", id);
}

/* ------------------------------------------------------------------------------------ */
/* bind / unbind / clicks                                                               */
/* ------------------------------------------------------------------------------------ */
static void ui_unbind(const char *why)
{
    if (!g_ui.tree) return;
    sec_unbind();
    memset(&g_ui, 0, sizeof g_ui);
    VLOG(20, "tabs / doctrines / toggle / background: tree released (%s)", why);
}

/* the buttons' panel is visible while a tab or the toggle is in use */
static void bar_update(void)
{
    if (g_ui.bar) dlg_set_visible(g_ui.bar, g_ui.nTabs > 0 || g_ui.tgBtn != NULL);
}

/* after the tree's Bind: the layout's widgets exist, the icons not yet */
static void ui_bind(uint8_t *tree)
{
    if (!tree || VT(tree) != V_TREE) return;
    if (tree == g_ui.tree) {                            /* Bind again: nothing to do while the layout's widgets are the same objects */
        uint8_t *t1 = find_child(tree, "rt_tab_1"), *tb = find_child(tree, "rt_preview_toggle"), *d1 = find_child(tree, "rt_doc_1");
        if ((btn_is(t1) ? t1 : NULL) == g_ui.tab[0] && (btn_is(tb) ? tb : NULL) == g_ui.tgSeen && (btn_is(d1) ? d1 : NULL) == g_ui.doc[0] &&
            sec_same_widgets(tree)) return;
    }
    ui_unbind("replaced by a new research tree / layout");
    g_ui.tree = tree;
    int haveArmy = tree_army(tree, g_ui.army);
    if (haveArmy) VLOG(6, "army played: \"%s\"", g_ui.army);
    if (haveArmy && mk_last_army()[0])                  /* 0.3: the research file's name is a second source for the army */
        VLOG(6, "army played: the research file last read is unit_research_%s.set (%s)", mk_last_army(), strcmp(mk_last_army(), g_ui.army) ? "a DIFFERENT army" : "the same army");
    if (g_on[FE_MARKS]) mk_calls_check("the research tree opened");   /* that load is over by now */
    uint8_t *bar = find_child(tree, "rt_bar");
    g_ui.bar = bar && bar != tree ? bar : NULL;
    tabs_bind(tree, haveArmy);                          /* all three also hide the buttons of a feature that is off */
    docs_bind(tree, haveArmy);                          /* 0.4: after the tabs (a doctrine is rows of them) */
    tg_bind(tree, 0);
    hint_bind(tree);
    bar_update();
    if (g_on[FE_BG] && haveArmy) bg_bind(tree);
    sec_bind(tree, haveArmy);                           /* 0.3: section bands / labels / active tab mark */
}

/* Buttons that were not initialised at Bind (no text style object yet) get their text now. One that still is not
   stays hidden (a tab) / without text (the toggle): never a call into the engine's text refresh with a null style. */
static void ui_late_texts(void)
{
    int set = 0, dead = 0;
    for (int i = 0; i < g_ui.nTabs; i++) {
        if (!(g_ui.lateText & (1u << i))) continue;
        if (btn_text(g_ui.tab[i], g_ui.tabText[i])) { g_ui.lateText &= ~(1u << i); dlg_set_visible(g_ui.tab[i], 1); set++; }
        else dead++;
    }
    if ((g_ui.lateText & LATE_TOGGLE) && g_ui.tgBtn) { tg_label(); if (g_ui.lateText & LATE_TOGGLE) dead++; else set++; }
    for (int i = 0; i < g_ui.nDocs; i++) {
        if (!(g_ui.lateText & LATE_DOC(i))) continue;
        if (doc_text(i, doc_selected() == &g_ui.dl->d[i])) { g_ui.lateText &= ~LATE_DOC(i); dlg_set_visible(g_ui.doc[i], 1); set++; }
        else dead++;
    }
    if (set) VLOG(6, "buttons: %d text(s) set after the tree's LayoutInit (the buttons were not initialised at Bind)", set);
    if (dead) LOG_CAPPED(3, "buttons: %d button(s) have no text style after the tree's LayoutInit - a tab / doctrine button stays hidden, the toggle without text", dead);
}

/* after the tree's LayoutInit (the original returned): everything of the layout is built */
static void ui_layoutinit(uint8_t *tree)
{
    if (!tree || tree != g_ui.tree) return;
    if (g_on[FE_TOGGLE] && !g_ui.tgBtn) { tg_bind(tree, 1); bar_update(); }   /* the panel's percent layout may not exist at Bind */
    if (g_ui.lateText) ui_late_texts();
    if (g_on[FE_TABS] || g_on[FE_SECTIONS]) tabs_layoutinit(tree);
}

/* tree Notify: 1 = one of our buttons (handled, not for the engine) */
static int ui_notify(uint8_t *tree, uint8_t *ev)
{
    if (!ev || tree != g_ui.tree || !tree) return 0;
    uint32_t code = U32(ev, EV_ID);
    const uint8_t *sender = PTR(ev, EV_SENDER);
    if (code == RT_CODE_TOGGLE) {
        if (g_on[FE_TOGGLE] && sender == g_ui.tgBtn) tg_click();
        return 1;
    }
    if (code >= RT_CODE_TAB && code < RT_CODE_TAB + MAX_TABS) {
        int i = (int)(code - RT_CODE_TAB);
        if (g_on[FE_TABS] && i < g_ui.nTabs && sender == g_ui.tab[i]) tab_click(i);
        return 1;
    }
    if (code >= RT_CODE_DOC && code < RT_CODE_DOC + MAX_DOCS) {
        int i = (int)(code - RT_CODE_DOC);
        if (g_on[FE_DOCS] && i < g_ui.nDocs && sender == g_ui.doc[i]) doc_click(i);
        return 1;
    }
    return 0;
}

static void ui_read_ini(void)
{
    g_tabPitchIni = clampi(ini_int("tab_row_pitch", 0), 0, 4096);
    ini_str("preview_hide_label", "main_menu2/dynamic_campaign/gem_rt_preview_hide", g_tgHideLabel, sizeof g_tgHideLabel);
    ini_str("preview_show_label", "main_menu2/dynamic_campaign/gem_rt_preview_show", g_tgShowLabel, sizeof g_tgShowLabel);
    ini_str("preview_hide_text", "Hide preview", g_tgHideText, sizeof g_tgHideText);
    ini_str("preview_show_text", "Show preview", g_tgShowText, sizeof g_tgShowText);
    if (!g_tgHideLabel[0]) strcpy(g_tgHideLabel, "Hide preview");
    if (!g_tgShowLabel[0]) strcpy(g_tgShowLabel, "Show preview");
    g_pvHidden = ini_int("preview_start_hidden", 0) != 0;
    ini_str("background_prefix", "rt_bg_", g_bgPrefix, sizeof g_bgPrefix);
    if (!g_bgPrefix[0]) strcpy(g_bgPrefix, "rt_bg_");
    g_hintFit = ini_int("zoom_hint_fit", 1) != 0;
    g_nTabLists = g_nAnyLists = g_nDocLists = 0;
    g_nBtnArmy = 0; g_btnMarks = ini_int("button_marks", 1) != 0;
    for (int i = 0; i < MAX_LISTS; i++) g_docSel[i] = -1;
    ini_section(L"tabs", tabs_add_line);
    ini_section(L"doctrines", docs_add_line);          /* after [tabs]: a doctrine names tabs */
    ini_section(L"anyof", anyof_add_line);
    anyeff_reset();
}
