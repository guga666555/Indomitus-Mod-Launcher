/*
 * GEM ResearchTree 0.3 - feature: any-of written in the research file (";any" marks).
 *
 * In set\dynamic_campaign\unit_research_<army>.set an entry needs ALL its `requires` (the engine's rule). A comment
 * mark after the entry's closing brace, on the same line, makes ONE of them enough:
 *     {"hellhound"  requires "sentinel_fl_rl sentinel_mm_rl"  costs 2  position 6 86}   ;any ;//14
 * The mark is a `;` comment: the engine's lexer drops everything from `;` to the end of the line, so the file loads
 * exactly as without it. Read as the mark: `;any`, `; any`, `;//any`, `;ANY`, `;any_of`, `;anyof`, `;any of`,
 * `;any one`, `;any one of`, each also with a `:` or `.` at its end, before or after another comment piece
 * (`;any ;//14`, `;//14 ;any`). `;//14 any` is not a mark (logged).
 *
 * What is NOT harmless, and what the reader therefore reports (the dll log, mod\check_marks.py):
 *   - a mark typed WITHOUT its `;` (`} any ;//14`, `} //any`, `:any`), a UTF-8 BOM, any other text or a stray `}`
 *     outside a block: Research::Load goes on only while the next token is `{` (1.069: exe+0xDCA86 / 0xDD2EA), so the
 *     game stops reading the file there without a word. MK_STOP: the entries below are not loaded.
 *   - a `;` typed BEFORE the closing brace (`... position 6 86 ;any}`): the comment hides the brace, the entry is
 *     still open when the next `{` comes, and the engine's block reader wants `}` there (Leave exe+0x6822D0).
 *     MK_BROKEN: the game fails on the file.
 *   - the mark word bare inside an entry (`... position 6 86 any}`): no word of the row grammar; the row parser /
 *     the block's Leave fails in that entry. MK_INROW.
 * From any of these points on no entry is counted and no mark is taken (lost = the entries below).
 * rows = the entries the engine's row parser is called for (the entry it fails in is one of them).
 * Not checked: the rest of an entry's grammar. The hook's own call count per load, compared with rows, catches
 * what the reader does not know (mk_calls_check).
 *
 * How the dll gets the text: ONE pass-through entry hook on the research row parser (found by fd_rowparse), which
 * Research::Load calls once per entry with ctx = {reader*, ..}. On the first entry of a load the hook reads the
 * engine's own reader: its outermost lexer holds the whole file text (std::string), the file name (the army) and the
 * read cursor. No file is opened, no engine function is called, nothing of the engine is written; every pointer is
 * checked with VirtualQuery before it is read. Then the engine's parser runs unchanged (the trampoline).
 * The marked names become the file part of that army's effective any-of list (rt_ui.c: [anyof] names UNION marks),
 * replaced at every load of that army's file. The any-of rule itself is 0.2's (rt_anyof.c).
 * The hook also counts its calls per load: the engine's own entry count, compared with the reader's (logged when
 * they differ).
 *
 * The entry's first 5 bytes are two instructions (mov [rsp+10],dl ; push rbp), so the patch goes in at dll start only
 * (no research file can be loading then). The two predicate hooks of rt_anyof.c go in at start when [anyof] names a
 * unit, else when the first mark is found.
 */
/*
 * 0.9: the tab and regiment buttons of the tree, written in the same file. A comment after the entry a button goes to:
 *     {"dk_mortar"  requires "..."  costs 2  position 4 83}   ;button Krieg Emplacements ;//5
 *     {"kasrkin"    requires "..."  costs 2  position 4 47}   ;button Squads ;//5
 * `;button <Category>` = the category's own button; `;button <Regiment> <Category>` = where that category goes while the
 * regiment's button is on. The row is the entry's own, so a button follows its unit. An entry may carry several.
 * One such mark in a file = ALL buttons of that army come from the file; none = the ini's [tabs] / [doctrines].
 * The category is the longest ending that is a category already ([tabs] of any army, or another mark's whole text), else
 * the last word ("Heavy_Weapons" = one word, shown with a space). Capitals, blanks, _ and - do not matter for a match.
 * A category without its own mark starts at its topmost regiment row. Buttons stand in the order of their rows.
 * The words shown: the game's text gem_rt_tab_<category> / gem_rt_doc_<regiment>, else the words as typed.
 */
enum { MK_NEAR = 1, MK_ORPHAN, MK_INSIDE, MK_SINGLE, MK_LONG, MK_MANY, MK_AFTER, MK_STOP, MK_BROKEN, MK_INROW,
       MK_BNAME, MK_BPLACE, MK_BROW, MK_BMANY };       /* 0.9: a ";button" that is not taken */
#define MK_MAX_BTN 64
typedef struct { char text[64]; double row; int line; } MkBtn;
#define MK_MAX_WARN 24
#define MK_MAX_TEXT (4u << 20)                          /* a research file larger than 4 MB is not read */
typedef struct { int kind, line, nreq; char name[64]; } MkWarn;
typedef struct {
    int rows;                                           /* research entries the game's row parser gets: depth-1 blocks that start with a name, up to the stop */
    int n;                                              /* distinct marked entries taken */
    char name[MAX_ANYOF][64];                           /* in file order */
    int dropped;                                        /* marked but not taken: name too long / more than MAX_ANYOF */
    int nearMiss, orphan, single, after;                /* how often each warning came up (all, not only the stored) */
    size_t firstRowEnd;                                 /* offset just past the first entry's closing brace; 0 = none */
    int lf, crlf, crOnly;                               /* line ends seen */
    int stop, stopLine, lost, bom;                      /* MK_STOP / MK_BROKEN / MK_INROW (0 = the file reads to its end), its line, entries after it, file starts with a UTF-8 BOM */
    char stopWord[64];                                  /* MK_STOP: the text found outside a block; MK_BROKEN: the entry left open; MK_INROW: the entry with the bare mark word */
    MkWarn warn[MK_MAX_WARN]; int nWarn, warnLost;
    MkBtn btn[MK_MAX_BTN]; int nBtn;                    /* 0.9: the ";button" marks in file order */
} Marks;

typedef struct { int valid; const char *name; size_t nlen; int nreq, hasRow; double row; } MkRow;

static int mk_blank(unsigned char c) { return c == ' ' || c == '\t'; }
static int mk_wordc(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
static int mk_ieq(const char *s, size_t n, const char *w)
{
    if (n != strlen(w)) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        if (c != (unsigned char)w[i]) return 0;
    }
    return 1;
}
static int mk_markword(const char *s, size_t n) { return mk_ieq(s, n, "any") || mk_ieq(s, n, "any_of") || mk_ieq(s, n, "anyof"); }

/* a comment piece (already without its leading / and blanks) that is the mark: any | any_of | anyof | any of |
   any one | any one of, a ':' or '.' at the end allowed */
static int mk_is_mark(const char *s, size_t n)
{
    while (n && (mk_blank((unsigned char)s[n - 1]) || s[n - 1] == ':' || s[n - 1] == '.')) n--;
    const char *w[3]; size_t wl[3]; int k = 0;
    for (size_t i = 0; i < n;) {
        while (i < n && mk_blank((unsigned char)s[i])) i++;
        if (i >= n) break;
        size_t j = i;
        while (j < n && !mk_blank((unsigned char)s[j])) j++;
        if (k == 3) return 0;
        w[k] = s + i; wl[k] = j - i; k++; i = j;
    }
    if (k == 1) return mk_markword(w[0], wl[0]);
    if (k < 2 || !mk_ieq(w[0], wl[0], "any")) return 0;
    if (k == 2) return mk_ieq(w[1], wl[1], "of") || mk_ieq(w[1], wl[1], "one");
    return mk_ieq(w[1], wl[1], "one") && mk_ieq(w[2], wl[2], "of");
}

/* a whole word any / any_of / anyof somewhere in s ("many", "anyone" are not) */
static int mk_mentions(const char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        if (!mk_wordc((unsigned char)s[i])) { i++; continue; }
        size_t j = i;
        while (j < n && mk_wordc((unsigned char)s[j])) j++;
        if (mk_markword(s + i, j - i)) return 1;
        i = j;
    }
    return 0;
}

/* a comment piece (after its "//") that is the planner's total as its TOTAL_RE takes it: one number ("14", "3.5";
   a range "17-20" is not one) */
static int mk_is_total(const char *s, size_t n)
{
    size_t i = 0, d = 0;
    if (i < n && s[i] == '-') i++;
    for (; i < n && s[i] >= '0' && s[i] <= '9'; i++) d++;
    if (!d) return 0;
    if (i < n && s[i] == '.') {
        for (i++, d = 0; i < n && s[i] >= '0' && s[i] <= '9'; i++) d++;
        if (!d) return 0;
    }
    return i == n;
}

static void mk_warn(Marks *m, int kind, int line, const MkRow *row)
{
    if (kind == MK_NEAR) m->nearMiss++;
    else if (kind == MK_ORPHAN || kind == MK_INSIDE) m->orphan++;
    else if (kind == MK_SINGLE) m->single++;
    else if (kind == MK_AFTER) m->after++;
    if (m->nWarn >= MK_MAX_WARN) { m->warnLost++; return; }
    MkWarn *w = &m->warn[m->nWarn++];
    w->kind = kind; w->line = line; w->nreq = row ? row->nreq : 0; w->name[0] = 0;
    if (row && row->valid) snprintf(w->name, sizeof w->name, "%.*s", (int)(row->nlen > 63 ? 63 : row->nlen), row->name);
}

/* the game does not read past this point (kept outside warn[]: never lost when that is full) */
static void mk_stop(Marks *m, int kind, int line, const char *w, size_t n)
{
    m->stop = kind; m->stopLine = line;
    if (n > sizeof m->stopWord - 1) n = sizeof m->stopWord - 1;
    for (size_t i = 0; i < n; i++) { unsigned char c = (unsigned char)w[i]; m->stopWord[i] = c >= 0x20 && c < 0x7F ? (char)c : '?'; }
    m->stopWord[n] = 0;
}

static void mk_take(Marks *m, const MkRow *row, int line)
{
    if (!row->nlen || row->nlen > 63) { m->dropped++; mk_warn(m, MK_LONG, line, row); return; }
    for (int i = 0; i < m->n; i++) if (strlen(m->name[i]) == row->nlen && !memcmp(m->name[i], row->name, row->nlen)) return;   /* marked twice */
    if (m->n >= MAX_ANYOF) { m->dropped++; mk_warn(m, MK_MANY, line, row); return; }
    memcpy(m->name[m->n], row->name, row->nlen); m->name[m->n][row->nlen] = 0; m->n++;
    if (row->nreq < 2) mk_warn(m, MK_SINGLE, line, row);   /* still listed: harmless, and right again when a second prerequisite is added */
}

/* 0.9: a comment piece that starts with the word "button": 1, *s / *n = the name behind it */
static int mk_is_button(const char **s, size_t *n)
{
    if (*n < 6 || !mk_ieq(*s, 6, "button") || (*n > 6 && !mk_blank((unsigned char)(*s)[6]) && (*s)[6] != ':')) return 0;
    const char *p = *s + 6; size_t l = *n - 6;
    while (l && (mk_blank((unsigned char)*p) || *p == ':')) { p++; l--; }
    while (l && (mk_blank((unsigned char)p[l - 1]) || p[l - 1] == ':' || p[l - 1] == '.')) l--;
    *s = p; *n = l;
    return 1;
}

static void mk_button(Marks *m, const char *s, size_t n, int line, int depth, const MkRow *row)
{
    if (depth > 0 || !row->valid) { mk_warn(m, MK_BPLACE, line, NULL); return; }
    char b[64]; size_t k = 0; int ok = n > 0, alnum = 0;
    for (size_t i = 0; ok && i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (mk_blank(c)) { if (k && b[k - 1] == ' ') continue; c = ' '; }
        else if (c != '_' && c != '-' && c != '\'' && c != '.' && c != '&') { if (mk_wordc(c)) alnum = 1; else ok = 0; }
        if (k >= sizeof b - 1) ok = 0; else b[k++] = (char)c;
    }
    b[k] = 0;
    if (!ok || !alnum) { mk_warn(m, MK_BNAME, line, row); return; }
    if (!row->hasRow) { mk_warn(m, MK_BROW, line, row); return; }
    if (m->nBtn >= MK_MAX_BTN) { mk_warn(m, MK_BMANY, line, row); return; }
    MkBtn *B = &m->btn[m->nBtn++];
    memset(B, 0, sizeof *B); memcpy(B->text, b, k); B->row = row->row; B->line = line;
}

/* one comment (the text after its first ';' up to the line end). row = the entry closed before it on this line. */
static void mk_comment(Marks *m, const char *s, size_t n, int line, int depth, const MkRow *row, int inRowBlock)
{
    int marked = 0, miss = 0, total = 0, totalBefore = 0, lastTotal = 0;
    for (size_t a = 0; a <= n;) {
        size_t b = a;
        while (b < n && s[b] != ';') b++;
        const char *p = s + a; size_t l = b - a;
        while (l && (*p == '/' || mk_blank((unsigned char)*p))) { p++; l--; }
        while (l && mk_blank((unsigned char)p[l - 1])) l--;
        if (l) lastTotal = 0;
        if (mk_is_button(&p, &l)) { mk_button(m, p, l, line, depth, row); a = b + 1; continue; }
        if (mk_is_mark(p, l)) { if (!marked && total) totalBefore = 1; marked = 1; }
        else if (b - a >= 2 && s[a] == '/' && s[a + 1] == '/' && mk_is_total(p, l)) { total = 1; lastTotal = 1; }
        else if (mk_mentions(p, l)) miss = 1;
        a = b + 1;
    }
    if (marked) {
        if (depth > 0) mk_warn(m, MK_INSIDE, line, NULL);
        else if (!row->valid) mk_warn(m, MK_ORPHAN, line, NULL);
        else {
            mk_take(m, row, line);
            if (totalBefore && !lastTotal) mk_warn(m, MK_AFTER, line, row);   /* a note: the planner no longer updates this total */
        }
    } else if (miss && (row->valid || inRowBlock)) mk_warn(m, MK_NEAR, line, row->valid ? row : NULL);
}

static int mk_words(const char *s, size_t n)
{
    int w = 0;
    for (size_t i = 0; i < n;) {
        while (i < n && s[i] == ' ') i++;
        if (i < n) w++;
        while (i < n && s[i] != ' ') i++;
    }
    return w;
}

/* The mark reader: a small copy of what the engine's lexer and Research::Load do with the bytes (lexer state table
   exe+0x14A4FA0 in 1.069). `;` starts a comment that ends at CR, LF or NUL; a string runs to the next `"` (a backslash
   keeps the next character) or the line end; `{` `}` nest; `{#...}` is a block the engine's reader skips whole, and so
   is a `(...)` directive outside a block; blank = space, tab, `=`; a lone `)` is dropped. A depth-1 block whose first
   token is a string, or `tech` + a string, is a research entry with that name (`{positions ..}`, `{IconGap ..}` are
   not). A line ends at LF, or at CR not followed by LF.
   Outside a block the loader takes `{` only: anything else there ends the load (MK_STOP). An entry holds nothing after
   its position, so a `{` inside one, or the end of the file, means its closing brace is missing (MK_BROKEN). After
   either, the entries are only counted as lost (a `{` inside an entry then starts the next one). */
static void marks_read(const char *t, size_t n, Marks *m)
{
    memset(m, 0, sizeof *m);
    int depth = 0, line = 1;
    MkRow lineRow; memset(&lineRow, 0, sizeof lineRow);          /* the last entry closed on this line */
    int tok = 0, isRow = 0, tech = 0, wantReq = 0, nreq = 0; const char *name = NULL; size_t nlen = 0;   /* the depth-1 block */
    int posN = 0, hasRow = 0; double row = 0;                    /* 0.9: .. words read after `position`; its second one = the row */
    int rowLine = 0, cmtLine = 0;                                /* .. the line it opened on; the line of the first ';' comment after its last token (0 = none) */
    int failRow = 0;                                             /* .. it is the entry the game's reader fails in (parsed, so counted) */
    size_t i = 0;
    m->bom = n >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3);
    while (i < n && t[i]) {
        unsigned char c = (unsigned char)t[i];
        if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < n && t[i + 1] == '\n') { i++; m->crlf++; }
            else if (c == '\r') m->crOnly++;
            else m->lf++;
            i++; line++; lineRow.valid = 0;
            continue;
        }
        if (c == ';') {
            size_t j = i + 1;
            while (j < n && t[j] && t[j] != '\n' && t[j] != '\r') j++;
            if (!m->stop) mk_comment(m, t + i + 1, j - i - 1, line, depth, &lineRow, depth == 1 && isRow);
            if (depth == 1 && isRow && !cmtLine) cmtLine = line;
            i = j;
            continue;
        }
        if ((c == '{' && i + 1 < n && t[i + 1] == '#') || (c == '(' && depth == 0)) {   /* skipped by the engine's reader: not an entry, no token */
            int d = 0; size_t j = i + 1;
            for (; j < n && t[j]; j++) {
                unsigned char h = (unsigned char)t[j];
                if (h == '\n' || h == '\r') {
                    if (h == '\r' && j + 1 < n && t[j + 1] == '\n') { j++; m->crlf++; } else if (h == '\r') m->crOnly++; else m->lf++;
                    line++; lineRow.valid = 0;
                } else if (h == ';') {
                    while (j + 1 < n && t[j + 1] && t[j + 1] != '\n' && t[j + 1] != '\r') j++;
                } else if (h == '"') {
                    j++;
                    while (j < n && t[j] && t[j] != '"' && t[j] != '\n' && t[j] != '\r') { if (t[j] == '\\' && j + 1 < n && t[j + 1] && t[j + 1] != '\n' && t[j + 1] != '\r') j++; j++; }
                    if (!(j < n && t[j] == '"')) j--;            /* the line end is looked at again */
                } else if (h == '{' || h == '(') d++;
                else if (h == '}' || h == ')') { if (!d) { j++; break; } d--; }
            }
            i = j;
            continue;
        }
        if (c == '(' || c == ')' || mk_blank(c) || c == '=') { i++; continue; }
        if (depth == 0 && !m->stop && c != '{') {                  /* the loader takes only `{` here: the game stops reading */
            size_t j = i + 1;
            if (c == '"') { while (j < n && t[j] && t[j] != '"' && t[j] != '\n' && t[j] != '\r') j++; if (j < n && t[j] == '"') j++; }
            else if (c != '}') while (j < n && t[j] && !strchr(" \t\r\n={}();\"", t[j])) j++;
            mk_stop(m, MK_STOP, line, t + i, j - i);
        }
        if (c == '"') {
            size_t j = i + 1;
            while (j < n && t[j] && t[j] != '"' && t[j] != '\n' && t[j] != '\r') {
                if (t[j] == '\\' && j + 1 < n && t[j + 1] && t[j + 1] != '\n' && t[j + 1] != '\r') j++;
                j++;
            }
            if (depth == 1) {
                tok++; cmtLine = 0;
                if (wantReq) { nreq = mk_words(t + i + 1, j - i - 1); wantReq = 0; }
                else if (tok == 1 || (tok == 2 && tech)) { isRow = 1; name = t + i + 1; nlen = j - i - 1; }
            }
            if (j < n && t[j] == '"') j++;
            i = j;
            continue;
        }
        if (c == '{') {
            if (depth == 1 && isRow) {                             /* the entry before was never closed */
                if (!m->stop) { mk_stop(m, MK_BROKEN, cmtLine ? cmtLine : rowLine, name, nlen); m->rows++; }   /* the engine parsed it, then fails */
                else if (failRow) m->rows++;
                else m->lost++;
                depth = 0;                                         /* counted on as if it had closed here */
            }
            if (depth == 1) tok++;                                 /* a nested block is a token of the depth-1 block */
            depth++;
            if (depth == 1) { tok = 0; isRow = 0; tech = 0; wantReq = 0; nreq = 0; name = NULL; nlen = 0; posN = 0; hasRow = 0; row = 0; rowLine = line; cmtLine = 0; failRow = 0; }
            i++;
            continue;
        }
        if (c == '}') {
            if (depth == 1) {
                if (isRow && failRow) m->rows++;
                else if (isRow && m->stop) m->lost++;
                else if (isRow) {
                    m->rows++;
                    lineRow.valid = 1; lineRow.name = name; lineRow.nlen = nlen; lineRow.nreq = nreq;
                    lineRow.hasRow = hasRow; lineRow.row = row;
                    if (!m->firstRowEnd) m->firstRowEnd = i + 1;
                }
                isRow = 0;
            }
            if (depth > 0) depth--;
            i++;
            continue;
        }
        size_t j = i;                                               /* a word */
        while (j < n && t[j] && !strchr(" \t\r\n={}();\"", t[j])) j++;
        if (depth == 1) {
            tok++; cmtLine = 0;
            if (tok == 1 && mk_ieq(t + i, j - i, "tech")) tech = 1;
            else if (isRow && mk_ieq(t + i, j - i, "requires")) wantReq = 1;
            else if (isRow && mk_ieq(t + i, j - i, "position")) posN = 1;
            else if (posN == 1) posN = 2;
            else if (posN == 2) { int neg = t[i] == '-'; hasRow = parse_row(t + i + neg, j - i - (size_t)neg, &row); if (neg) row = 0; posN = 0; }   /* above row 0 = the top */
            else if (isRow && !m->stop && mk_markword(t + i, j - i)) {   /* the mark as a bare word inside the entry: no word of the row grammar */
                mk_stop(m, MK_INROW, line, name, nlen); failRow = 1;
            }
        }
        i = j;
    }
    if (depth == 1 && isRow) {                                      /* the file ends inside an entry */
        if (!m->stop) { mk_stop(m, MK_BROKEN, cmtLine ? cmtLine : rowLine, name, nlen); m->rows++; }
        else if (failRow) m->rows++;
        else m->lost++;
    }
}

/* ------------------------------------------------------------------------------------ */
/* the row parser hook                                                                  */
/* ------------------------------------------------------------------------------------ */
static AnyFn o_rowParse;                                /* the trampoline */
static uint8_t *g_rpPage;
static Marks g_mkMarks;
static struct {
    volatile LONG busy;
    const uint8_t *text; size_t size, cur, firstEnd; const void *research; int have;   /* the load last parsed */
    char army[24], file[64];                            /* army / file name of that load */
    struct { char army[24]; unsigned long long sig; } logged[MAX_ARMIES]; int nLogged;  /* what the log last said per army */
    int lazyTried;                                      /* the predicate hooks were tried at run time */
    int loads, parses;
    int calls, rows, incl, checked, nMismatch;          /* row parser calls of that load; its entries as read (-1 = not read); (include)d; compared; lines logged */
} g_mk;

static const char *mk_last_army(void) { return g_mk.army; }

/* [p, p+n) is committed, readable memory */
static int rd_ok(const void *p, size_t n)
{
    const uint8_t *a = p, *end = a + n;
    if (!p || !n || end < a) return 0;
    while (a < end) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(a, &mi, sizeof mi)) return 0;
        if (mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(mi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
        a = (const uint8_t *)mi.BaseAddress + mi.RegionSize;
    }
    return 1;
}

/* "...unit_research_<army>.set" -> the army (lower case; a-z 0-9 _; 1..23, the rule of the ini lines). 0 = no */
static int mk_army_of(const char *nm, size_t n, char *army)
{
    static const char key[] = "unit_research_";
    const size_t kl = sizeof key - 1;
    const char *hit = NULL;
    for (size_t i = 0; i + kl <= n; i++) if (mk_ieq(nm + i, kl, key)) hit = nm + i;   /* the last one: a folder may hold the words too */
    if (!hit) return 0;
    const char *a = hit + kl, *e = nm + n; size_t l = 0;
    while (a + l < e && a[l] != '.') l++;
    if (!l || l > 23 || a + l + 4 != e || !mk_ieq(a + l, 4, ".set")) return 0;
    for (size_t i = 0; i < l; i++) {
        char c = a[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return 0;
        army[i] = c;
    }
    army[l] = 0;
    return 1;
}

/* the outermost lexer of the reader in ctx[0]: its text, the cursor's offset in it, the number of lexers on the
   reader's stack. NULL = read; else which check failed. */
static const char *mk_reader(void *ctxv, const uint8_t **lexOut, const uint8_t **text, size_t *size, size_t *cur, int *depth)
{
    uint8_t **ctx = ctxv;
    if (!rd_ok(ctx, 3 * sizeof(void *))) return "the parser context is not readable";
    uint8_t *reader = ctx[0];
    if (!rd_ok(reader, O_RD_STACKEND + 8)) return "the parser context holds no reader";
    uint8_t **sb = (uint8_t **)PTR(reader, O_RD_STACK), **se = (uint8_t **)PTR(reader, O_RD_STACKEND);
    if (!sb || ((uintptr_t)sb & 7) || ((uintptr_t)se & 7) || se <= sb || se - sb > 64 || !rd_ok(sb, (size_t)((uint8_t *)se - (uint8_t *)sb)))
        return "the reader's lexer stack is not a vector of 1 to 64 lexers";
    const uint8_t *lex = sb[0];
    if (!rd_ok(lex, O_LX_NAME + sizeof(MsString))) return "the lexer is not readable";
    const MsString *ts = (const MsString *)(lex + O_LX_TEXT);
    if (!ms_ok(ts, MK_MAX_TEXT) || !ts->size) return "the lexer's text is not a string of 1 byte to 4 MB";
    const uint8_t *data = (const uint8_t *)ms_data(ts);
    if (!rd_ok(data, ts->size)) return "the lexer's text bytes are not readable";
    const uint8_t *c = PTR(lex, O_LX_CURSOR);
    if (c < data || c > data + ts->size) return "the lexer's cursor is outside its text";
    *lexOut = lex; *text = data; *size = ts->size; *cur = (size_t)(c - data); *depth = (int)(se - sb);
    return NULL;
}

/* A row parser call whose reader can not be read: that load gets no marks. Which army it is for is not known; the
   file marks of the army read last are taken out (the call most likely belongs to its file being loaded), every
   other army keeps its marks. The ini [anyof] names always stay. Returns that army ("" = none read yet). */
static const char *mk_drop_last(void)
{
    g_mk.have = 0; g_mk.rows = -1;
    if (!g_mk.army[0]) return "";
    int added, dropped;
    anyeff_set_marks(g_mk.army, NULL, 0, &added, &dropped);
    for (int i = 0; i < g_mk.nLogged; i++) if (!strcmp(g_mk.logged[i].army, g_mk.army)) g_mk.logged[i].sig = 0;   /* its next good load is logged again */
    return g_mk.army;
}

/* The engine's own entry count of the load last read = the row parser calls it made. Compared with the reader's count
   once that load is over: when the next load starts, or when the research tree opens. They differ when the game
   stopped early / failed in a way the reader does not know, or when the reader is wrong: either way worth a line. */
static void mk_calls_check(const char *when)
{
    if (!g_mk.have || g_mk.rows < 0 || g_mk.checked) return;
    g_mk.checked = 1;
    if (g_mk.incl) return;                              /* entries of an (include)d file are not in the outer text */
    if (g_mk.calls == g_mk.rows) { VLOG(8, "any-of: %s: the game parsed %d entries, the same as the dll counts in the file (%s)", g_mk.file, g_mk.calls, when); return; }
    if (g_mk.nMismatch++ >= 6) return;
    logf_("any-of: %s: the game parsed %d entries, the dll counts %d in the file (%s) - %s", g_mk.file, g_mk.calls, g_mk.rows, when,
          g_mk.calls < g_mk.rows ? "the game did not read the whole file: run mod\\check_marks.py on it" : "the dll's reader misses entries: its marks may be incomplete");
}

static const char *mk_warn_text(const MkWarn *w, char *b, size_t n)
{
    switch (w->kind) {
    case MK_NEAR:   snprintf(b, n, "comment mentions \"any\" but is not the mark \";any\" - ignored"); break;
    case MK_ORPHAN: snprintf(b, n, "\";any\" with no research entry before it on that line - ignored"); break;
    case MK_INSIDE: snprintf(b, n, "\";any\" inside a block (it goes after the entry's closing brace) - ignored"); break;
    case MK_SINGLE: snprintf(b, n, "\"%s\" is marked \";any\" but has %d prerequisite%s - no effect", w->name, w->nreq, w->nreq == 1 ? "" : "s"); break;
    case MK_LONG:   snprintf(b, n, "the marked entry \"%s...\" has a name longer than 63 characters - not taken", w->name); break;
    case MK_AFTER:  snprintf(b, n, "note: \"%s\" has its \";any\" after the total - works, but the planner no longer updates that total: put the mark before it", w->name); break;
    case MK_BNAME:  snprintf(b, n, "\"%s\": \";button\" needs a name behind it, letters and digits, at most 63 (;button Krieg Squads) - ignored", w->name); break;
    case MK_BPLACE: snprintf(b, n, "\";button\" with no research entry before it on that line - ignored"); break;
    case MK_BROW:   snprintf(b, n, "\"%s\": \";button\" on an entry whose row is not a number - ignored", w->name); break;
    case MK_BMANY:  snprintf(b, n, "more than %d \";button\" marks - \"%s\" not taken", MK_MAX_BTN, w->name); break;
    default:        snprintf(b, n, "more than %d marked entries - \"%s\" not taken", MAX_ANYOF, w->name); break;
    }
    return b;
}

/* the line for a file the game does not read to its end (m->stop set) */
static const char *mk_stop_text(const Marks *m, char *b, size_t n)
{
    if (m->stop == MK_BROKEN)
        snprintf(b, n, "entry \"%s\" is not closed (a \";\" in front of its closing brace hides the brace) - the game's reader FAILS on this file here, %d entr%s below it not read",
                 m->stopWord, m->lost, m->lost == 1 ? "y" : "ies");
    else if (m->stop == MK_INROW)
        snprintf(b, n, "entry \"%s\" has the mark word inside its braces with no \";\" in front (the mark goes AFTER the closing brace, as \";any\") - the game's reader FAILS on this file here, %d entr%s below it not read",
                 m->stopWord, m->lost, m->lost == 1 ? "y" : "ies");
    else if (m->bom)
        snprintf(b, n, "the file starts with a UTF-8 BOM - the game stops reading at once, NONE of its %d entr%s loaded (save the file as ANSI / cp1252)", m->lost, m->lost == 1 ? "y is" : "ies are");
    else
        snprintf(b, n, "text outside a block (\"%s\") - the game stops reading the file here, %d entr%s below %s NOT loaded", m->stopWord, m->lost, m->lost == 1 ? "y" : "ies", m->lost == 1 ? "is" : "are");
    return b;
}

/* the marks of g_mkMarks become the file part of `army`'s list; one log line (always when it changed) */
static void mk_publish(const char *army, const char *file)
{
    const Marks *m = &g_mkMarks;
    int added = 0, dropped = 0;
    int total = anyeff_set_marks(army, m->name, m->n, &added, &dropped);
    unsigned long long sig = 1469598103934665603ULL;               /* FNV-1a over what the line says */
    for (int i = 0; i < m->n; i++) for (const char *c = m->name[i]; ; c++) { sig = (sig ^ (unsigned char)*c) * 1099511628211ULL; if (!*c) break; }
    sig = (sig ^ (unsigned)m->rows) * 1099511628211ULL; sig = (sig ^ (unsigned)(total + 1)) * 1099511628211ULL;
    sig = (sig ^ (unsigned)m->nWarn) * 1099511628211ULL;
    sig = (sig ^ (unsigned)(m->stop * 100000 + m->stopLine)) * 1099511628211ULL; sig = (sig ^ (unsigned)m->lost) * 1099511628211ULL; sig |= 1;
    int slot = -1;
    for (int i = 0; i < g_mk.nLogged; i++) if (!strcmp(g_mk.logged[i].army, army)) slot = i;
    int changed = slot < 0 || g_mk.logged[slot].sig != sig;
    if (slot < 0 && g_mk.nLogged < MAX_ARMIES) { slot = g_mk.nLogged++; snprintf(g_mk.logged[slot].army, sizeof g_mk.logged[slot].army, "%s", army); }
    if (slot >= 0) g_mk.logged[slot].sig = sig;
    char names[400]; size_t nn = 0; names[0] = 0;
    for (int i = 0; i < m->n; i++) {
        if (nn + 80 >= sizeof names) { nn += (size_t)snprintf(names + nn, sizeof names - nn, ", ..."); break; }
        nn += (size_t)snprintf(names + nn, sizeof names - nn, "%s%s", i ? ", " : "", m->name[i]);
    }
    char line[700];
    if (total < 0) snprintf(line, sizeof line, "any-of: %s: %d entries, %d marked \";any\" - NOT used: more than %d armies have any-of units", file, m->rows, m->n, MAX_ARMIES);
    else snprintf(line, sizeof line, "any-of: %s: %d entries, %d marked \";any\"%s%s%s + %d from ini [anyof] = %d any-of unit(s) for army \"%s\"",
                  file, m->rows, m->n, m->n ? " (" : "", names, m->n ? ")" : "", total - added, total, army);
    if (changed) logf_("%s", line); else VLOG(6, "%s", line);
    if (!changed) return;
    char wb[280];
    if (m->stop) logf_("any-of: %s line %d: %s", file, m->stopLine, mk_stop_text(m, wb, sizeof wb));
    for (int i = 0; i < m->nWarn; i++)
        if (m->warn[i].kind != MK_AFTER)                           /* a note for the planner: mod\check_marks.py prints it */
            logf_("any-of: %s line %d: %s", file, m->warn[i].line, mk_warn_text(&m->warn[i], wb, sizeof wb));
    if (m->warnLost) logf_("any-of: %s: %d more such line(s) not listed", file, m->warnLost);
    if (dropped && total >= 0) logf_("any-of: %s: %d marked entr%s did not fit the list of %d", file, dropped, dropped == 1 ? "y" : "ies", MAX_ANYOF);
}

/* ---- 0.9: the ";button" marks become the army's tabs and regiment buttons ---- */
/* letters and digits only, lower case: "Steel Legion" = "SteelLegion" = "steel_legion"; a text key counts by its end */
static void bn_key(const char *s, char *out)
{
    static const char *const pre[2] = { "gem_rt_tab_", "gem_rt_doc_" };
    for (int i = 0; i < 2; i++) { const char *h = strstr(s, pre[i]); if (h) s = h + strlen(pre[i]); }
    size_t k = 0;
    for (; *s && k < 63; s++) { char c = *s; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); if (mk_wordc((unsigned char)c) && c != '_') out[k++] = c; }
    out[k] = 0;
}
static int bn_same(const char *a, const char *b) { char x[64], y[64]; bn_key(a, x); bn_key(b, y); return x[0] && !strcmp(x, y); }

/* the ini's label with this name (any army), NULL = none */
static const char *bn_ini(const char *name, int doc)
{
    if (doc) { for (int i = 0; i < g_nDocLists; i++) for (int d = 0; d < g_docLists[i].n; d++) if (bn_same(g_docLists[i].d[d].label, name)) return g_docLists[i].d[d].label; }
    else for (int i = 0; i < g_nTabLists; i++) for (int t = 0; t < g_tabLists[i].n; t++) if (bn_same(g_tabLists[i].t[t].label, name)) return g_tabLists[i].t[t].label;
    return NULL;
}

/* label = the ini's one, else the text key of that name; text = the words as typed (_ = blank) */
static void bn_label(const char *name, int doc, char label[64], char text[64])
{
    snprintf(text, 64, "%s", name);
    for (char *c = text; *c; c++) if (*c == '_') *c = ' ';
    const char *ini = bn_ini(name, doc);
    if (ini) { snprintf(label, 64, "%s", ini); return; }
    char slug[64]; size_t k = 0;
    for (const char *s = name; *s; s++) {
        char c = *s; if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (mk_wordc((unsigned char)c) && c != '_') slug[k++] = c; else if (k && slug[k - 1] != '_') slug[k++] = '_';
    }
    while (k && slug[k - 1] == '_') k--;
    slug[k] = 0;
    if (snprintf(label, 64, "main_menu2/dynamic_campaign/gem_rt_%s_%s", doc ? "doc" : "tab", slug) > 63) snprintf(label, 64, "%s", text);
}

/* "Steel Legion Squads" -> where the category starts in it (0 = the whole text is one) */
static size_t bn_split(const Marks *m, const char *s)
{
    size_t last = 0;
    for (size_t i = 0; s[i]; i++) {
        if (i && s[i - 1] != ' ') continue;
        last = i;
        if (bn_ini(s + i, 0)) return i;
        for (int k = 0; i && k < m->nBtn; k++) if (bn_same(m->btn[k].text, s + i)) return i;
    }
    return last;
}

/* the marks as lists; say = log what is left out */
static void btn_build(const Marks *m, const char *army, const char *file, TabList *T, DocList *L, int say)
{
    struct { char name[64]; double row; int own; } tab[MK_MAX_BTN];
    struct { char name[64]; double top; } doc[MK_MAX_BTN];
    struct { int t, d; double row; } use[MK_MAX_BTN]; int nTab = 0, nDoc = 0, nUse = 0;
    memset(T, 0, sizeof *T); memset(L, 0, sizeof *L); snprintf(T->army, sizeof T->army, "%s", army); snprintf(L->army, sizeof L->army, "%s", army);
    for (int i = 0; i < m->nBtn; i++) {
        const MkBtn *B = &m->btn[i]; size_t at = bn_split(m, B->text), dl = at;
        int t = 0, d = -1, dup = 0;
        while (t < nTab && !bn_same(tab[t].name, B->text + at)) t++;
        if (t == nTab) { snprintf(tab[t].name, 64, "%s", B->text + at); tab[t].row = B->row; tab[t].own = 0; nTab++; }
        if (at) {
            char nm[64]; while (dl && B->text[dl - 1] == ' ') dl--;
            snprintf(nm, sizeof nm, "%.*s", (int)dl, B->text);
            for (d = 0; d < nDoc && !bn_same(doc[d].name, nm); d++) ;
            if (d == nDoc) { snprintf(doc[d].name, 64, "%s", nm); doc[d].top = B->row; nDoc++; }
        }
        for (int k = 0; k < nUse && !dup; k++) dup = use[k].t == t && use[k].d == d;
        if (dup) { if (say) logf_("buttons: %s line %d: a second unit for \"%s\" - the first one in the file counts", file, B->line, B->text); continue; }
        use[nUse].t = t; use[nUse].d = d; use[nUse++].row = B->row;
        if (d < 0) { tab[t].row = B->row; tab[t].own = 1; }
        else { if (!tab[t].own && B->row < tab[t].row) tab[t].row = B->row; if (B->row < doc[d].top) doc[d].top = B->row; }
    }
    int to[MK_MAX_BTN], ord[MK_MAX_BTN];                          /* by row, two on one row in file order */
    for (int i = 0; i < nTab; i++) { int k = i; while (k > 0 && tab[ord[k - 1]].row > tab[i].row) { ord[k] = ord[k - 1]; k--; } ord[k] = i; }
    for (int q = 0; q < nTab; q++) {
        int i = ord[q]; to[i] = q < MAX_TABS ? q : -1;
        if (q >= MAX_TABS) { T->dropped++; if (say) logf_("buttons: %s: more than %d categories - \"%s\" left out", file, MAX_TABS, tab[i].name); continue; }
        bn_label(tab[i].name, 0, T->t[q].label, T->t[q].text); T->t[q].row = tab[i].row; T->n++;
    }
    for (int i = 0; i < nDoc; i++) { int k = i; while (k > 0 && doc[ord[k - 1]].top > doc[i].top) { ord[k] = ord[k - 1]; k--; } ord[k] = i; }
    for (int q = 0; q < nDoc; q++) {
        int i = ord[q];
        if (L->n >= MAX_DOCS) { L->dropped++; if (say) logf_("buttons: %s: more than %d regiments - \"%s\" left out", file, MAX_DOCS, doc[i].name); continue; }
        Doc *D = &L->d[L->n];
        for (int k = 0; k < nUse; k++) if (use[k].d == i && to[use[k].t] >= 0) { D->has |= 1u << to[use[k].t]; D->row[to[use[k].t]] = use[k].row; D->n++; }
        if (D->n) { bn_label(doc[i].name, 1, D->label, D->text); L->n++; }
    }
}

/* The lists of `army` from the file just read. The same marks again change nothing (an open tree points into the bank
   in use); other marks go into the other bank, then the bank is switched. */
static void btn_publish(const char *army, const char *file)
{
    static TabList T; static DocList L;
    const Marks *m = &g_mkMarks; int s = 0;
    if (!g_btnMarks) return;
    while (s < g_nBtnArmy && strcmp(g_btnArmy[s], army)) s++;
    if (s == g_nBtnArmy) {
        if (!m->nBtn) return;
        if (s >= MAX_ARMIES) { LOG_CAPPED(2, "buttons: more than %d armies with \";button\" marks - %s not used", MAX_ARMIES, file); return; }
        snprintf(g_btnArmy[s], sizeof g_btnArmy[s], "%s", army); g_btnBank[s] = -1; g_nBtnArmy = s + 1;
    }
    LONG was = g_btnBank[s];
    if (!m->nBtn) {
        if (was >= 0) { InterlockedExchange(&g_btnBank[s], -1); logf_("buttons: %s: no \";button\" mark any more - the ini's rows are used", file); }
        return;
    }
    btn_build(m, army, file, &T, &L, 0);
    int k = MAX_ARMIES + 2 * s + (int)was;
    if (was >= 0 && !memcmp(&g_tabLists[k], &T, sizeof T) && !memcmp(&g_docLists[k], &L, sizeof L)) return;
    btn_build(m, army, file, &T, &L, 1);
    LONG nx = was == 0; k = MAX_ARMIES + 2 * s + (int)nx;
    g_tabLists[k] = T; g_docLists[k] = L; g_docSel[k] = -1;
    InterlockedExchange(&g_btnBank[s], nx);
    char b[600]; size_t n = 0; b[0] = 0;
    for (int i = 0; i < T.n && n < sizeof b; i++) n += (size_t)snprintf(b + n, sizeof b - n, "%s%s %g", i ? ", " : "", T.t[i].text, T.t[i].row);
    logf_("buttons: %s: %d categories from the file (%s)", file, T.n, b);
    for (int d = 0; d < L.n; d++) {
        for (int i = (int)(n = 0); i < T.n && n < sizeof b; i++) if (L.d[d].has >> i & 1) n += (size_t)snprintf(b + n, sizeof b - n, "%s%s %g", n ? ", " : "", T.t[i].text, L.d[d].row[i]);
        logf_("buttons: %s:   %s: %s", file, L.d[d].text, b);
    }
}

static const char *ao_install(void);

/* first mark and the ini named no unit: the two predicate hooks go in now (one aligned 8-byte store each) */
static void mk_lazy_install(void)
{
    if (g_aoPage || g_mk.lazyTried) return;
    g_mk.lazyTried = 1;
    const char *err = ao_install();
    if (err) {
        logf_("any-of prerequisites: %s - the \";any\" marks stay without effect (every entry needs all its prerequisites)", err);
        g_on[FE_ANYOF] = 0; g_on[FE_MARKS] = 0;
        return;
    }
    logf_("any-of prerequisites: ON (first \";any\" mark; PrereqsMet exe+0x%llX and CanResearchNow exe+0x%llX entry-hooked)", EXE_OFF(E_PREREQS_MET), EXE_OFF(E_CAN_RESEARCH));
}

/* called for every research entry the engine is about to parse */
static void mk_on_row(void *ctx)
{
    if (InterlockedCompareExchange(&g_mk.busy, 1, 0)) return;       /* another thread is in here: its load is the one read */
    const uint8_t *lex = NULL, *text = NULL; size_t size = 0, cur = 0; int depth = 0;
    const char *why = mk_reader(ctx, &lex, &text, &size, &cur, &depth);
    if (why) {
        const char *a = mk_drop_last();
        LOG_CAPPED(5, "any-of marks: the reader's text could not be read (%s) - no marks for this load%s%s%s", why,
                   a[0] ? "; the file marks of army \"" : "", a, a[0] ? "\" (read last) are taken out, other armies keep theirs" : "");
        goto out;
    }
    const void *research = ((void **)ctx)[2];
    int same = g_mk.have && g_mk.text == text && g_mk.size == size && g_mk.research == research;
    /* the first entry of a load: another text, or the cursor is back inside / before the first entry. Entries that
       come out of an (include)d file leave the outer cursor where it is: then only another text counts. */
    int fresh = !same || (depth == 1 && (cur <= g_mk.cur || cur <= g_mk.firstEnd));
    g_mk.cur = cur;
    if (!fresh) { g_mk.calls++; goto out; }
    mk_calls_check("the next load started");                        /* the load before this one is over */
    g_mk.loads++; g_mk.calls = 1; g_mk.rows = -1; g_mk.incl = depth != 1; g_mk.checked = 0;
    const MsString *fn = (const MsString *)(lex + O_LX_NAME);
    char army[24]; army[0] = 0;
    int nameOk = ms_ok(fn, 1024) && fn->size && rd_ok(ms_data(fn), fn->size) && mk_army_of(ms_data(fn), fn->size, army);
    g_mk.text = text; g_mk.size = size; g_mk.research = research; g_mk.have = 1; g_mk.firstEnd = 0;
    if (!nameOk) {                                                  /* no army's file: nothing is read, no army's marks change; not asked again for every entry */
        LOG_CAPPED(5, "any-of marks: the file being parsed is not ...unit_research_<army>.set by its name - not read for marks, no army's marks changed");
        goto out;
    }
    marks_read((const char *)text, size, &g_mkMarks);
    g_mk.parses++;
    g_mk.firstEnd = g_mkMarks.firstRowEnd; g_mk.rows = g_mkMarks.rows;
    snprintf(g_mk.army, sizeof g_mk.army, "%s", army);
    snprintf(g_mk.file, sizeof g_mk.file, "unit_research_%s.set", army);
    if (depth != 1) LOG_CAPPED(2, "any-of marks: %s: entries come from an (include)d file - only the marks of the outer file are read", g_mk.file);
    mk_publish(army, g_mk.file);
    btn_publish(army, g_mk.file);
    if (g_mkMarks.n) mk_lazy_install();
out:
    InterlockedExchange(&g_mk.busy, 0);
}

static void *hk_row_parse(void *ctx, void *tech, void *a3, void *a4)
{
    if (g_on[FE_MARKS]) mk_on_row(ctx);
    return o_rowParse(ctx, tech, a3, a4);
}

/* ------------------------------------------------------------------------------------ */
/* the entry patch (helpers in rt_anyof.c)                                              */
/* ------------------------------------------------------------------------------------ */
static const uint8_t RP_FIRST[5] = { 0x88, 0x54, 0x24, 0x10, 0x55 };   /* mov [rsp+10],dl ; push rbp: position independent */
enum { RP_THUNK = 0x00, RP_TRAMP = 0x20 };

/* NULL = installed */
static const char *rp_install(void)
{
    uint8_t *rp = E_ROW_PARSE;
    if (!rp) return "OFF (row parser not found)";
    if (memcmp(rp, RP_FIRST, 5)) return "OFF (row parser entry already patched by another dll)";
    uint8_t *page = alloc_near(g_text.p, g_text.p + g_text.n);
    if (!page) return "OFF (no memory near the exe for the thunk)";
    put_jmp(page + RP_THUNK, (const void *)hk_row_parse);
    memcpy(page + RP_TRAMP, RP_FIRST, 5); put_jmp(page + RP_TRAMP + 5, rp + 5);
    uint64_t t8; DWORD old;
    if (!entry_patch_bytes(rp, page + RP_THUNK, &t8) || !VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old)) {
        VirtualFree(page, 0, MEM_RELEASE);
        return "OFF (thunk page out of reach / not executable)";
    }
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    o_rowParse = (AnyFn)(void *)(page + RP_TRAMP);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);            /* the trampoline is set before the entry points at us */
    const char *e = patch_entry(rp, page + RP_THUNK, RP_FIRST);
    if (e) { logf_("any-of marks: row parser entry NOT patched: %s", e); o_rowParse = NULL; VirtualFree(page, 0, MEM_RELEASE); return "OFF (row parser entry patch failed)"; }
    g_rpPage = page;
    return NULL;
}
