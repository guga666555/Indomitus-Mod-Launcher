/* GEM KillReward 0.3.1 - conquest: kills earn points, the campaign page trades them for ammo, manpower and research
 * (Call to Arms: Gates of Hell, GEM 2, 1.069; game exe only - the editor and the server have no campaign page)
 *
 * What it does
 *   Battle   the user's kills are read from the engine's own battle statistics (the numbers of the multiplayer stats
 *            tabs): enemy infantry killed x HumanPoints + enemy vehicles destroyed x VehiclePoints (ini). GEM Fauna
 *            books small fauna (size 1-3) as infantry there, so they count +1.
 *   Save     when the engine writes the campaign's save (<profile>\campaign\<name>.sav) the points of the battle just
 *            fought are booked as "pending", and the bank is written next to it: <launcher data>\killreward\*.txt.
 *            The bank belongs to the save: loading an older save brings back the bank that was saved with it.
 *   Page     the campaign page (eGUI_DynamicCampaignView) pays the pending points out when it is built after the battle
 *            (won, or lost with PayOnLoss=1), and shows the store: the faction's logo, its points, three rows (ammo,
 *            manpower, research) with a "+" each, and a Confirm button. "+" puts one trade step in the order (Shift +
 *            Confirm clears it), Confirm pays for the whole order: points off the bank, the resources onto the
 *            campaign (the same numbers the engine's own buy takes from). "+" is greyed out when the points left do
 *            not cover another step, Confirm when nothing is ordered.
 *
 * Mod side (mod_side\): DynamicCampaignOverview.xml with the store window (widgets kr_*), the texts in
 * localizations\default\interface\text\dlg_gem_killreward.pot, logos /interface/pages/main/dynamic_campaign/kc_<army>.
 *
 * Engine, game 1.069 (exe 6AFC6D57; everything found by signature or RTTI at start, nothing patched unless found):
 *   statistics  Scene::Stats::eCasualtyProcessor slot 4 Process(record, event), exe+0xA75450: one record per player,
 *               [record+8] = its player; event kind [evt] 3 = destroy, unit [evt+0x10]; block = vehicle +0x30 / man
 *               +0x0C by the unit's class bits [unit+0x30]; inside a block: +0 kills of enemies, +4 of allies, +8 own,
 *               +0xC losses. GEM Fauna swaps the same slot (small fauna -> man block); ours wraps whatever is there
 *               and only reads the record's counters after the call.
 *   local       GetLocalPlayer exe+0xA65060 = movzx eax,byte [rip+g] ; mov [rcx],al ; mov rax,rcx ; ret
 *   page        eGUI_DynamicCampaignView vt 0x102F6E0: vt[69] Bind 0x10E5C0, vt[20] Update 0x110A60, vt[34] Notify
 *               0x1101E0 (event id [ev+8]), vt[60] FindChild. The page's own buy (exe+0x1125B0) reads the resources
 *               at page+0x3E0 = session+0x208 (mp, sp, ap, rp floats): session = page+0x1D8. Session: +0x80 name
 *               (the save's file name), +0xA0 / +0x100 army / enemy army name objects (string +0x40), +0x270 won,
 *               +0x274 played.
 *   buttons     Bind: or byte [btn+0x180],1 ; AddNotifyMapping(btn, page, 7 = click, code) exe+0xAC2C50 (list +0xC8).
 *               eFrameButton (GUI2) SetText vt[25] (text +0x78), eStaticText SetText vt[25].
 *               eDialog flags +0x48: bit1 visible (vt[5] after a change), bit2 enabled (vt[6]) - the layout's
 *               "Active" property sets both this way.
 *   pictures    SetImage(picture+0x148, 0, path, 0), path assign / normalise / dtor and the texture check, as in GEM
 *               CampaignLink; sounds: the interface sound call ("gui/<folder>/<name>").
 *   files       KERNEL32!CreateFileW in the exe's import table (exe+0x100D198): the campaign save is written and read
 *               through it (path ...\campaign\<name>.sav).
 * 0.1.1: the finders read the exe file from disk (mapped like the loader does), not the loaded exe: GEM CampaignLink loads
 * first and repoints the battle end call (exe+0x43345D) and the map layout's path call, so 0.1.0 found its thunk there and
 * did not install ("the session's won / played counters ... are not recognised", Dec 21 2026 00:44).
 * 0.1.2: "+" is the button, the rows are labels: one step's price ("Ammo +25 for 10 pts") while nothing is ordered, then the
 * order ("Ammo +75 for 30 pts (x3)"). Shift + Confirm clears the order (Gustavo, Dec 21 01:01). The logo box is gone from the
 * layout (01:03); kr_logo is still filled if a layout has one. Ork points: "WAAAGH!" (no "Meter"). A "?" button (kr_info) in
 * the corner: its tooltip (the dialog's hint, set as GEM CampaignLink sets hints: string +0xA8, then vt[17]) says what the
 * store is, what kills give and what each trade costs, with the ini's numbers.
 * 0.1.3: the window of Gustavo's second mockup (Dec 21 01:13): a header with the faction's name (kr_title), the points as a
 * number beside it (kr_points), rows in columns - name (kr_row_*), amount (kr_amt_*), cost (kr_cost_*) - and "+" as
 * picture buttons (ePicturebutton, the mod's window_add tiles). A picture button is disabled only if its picture set has a
 * frame _03 (mod_side ships window_add_03); without one the engine would show its hover picture, so it stays on and a
 * click that the points do not cover does nothing. Layouts without kr_title / kr_amt_* get the 0.1.2 texts.
 * 0.1.4: campaign names are compared without case. The session keeps the name as it was typed ("Conquest 126"), the engine
 * writes the save in lower case ("conquest 126.sav"); 0.1.3 compared the two exactly, so the save after a battle was "not
 * the campaign the page showed last" and its points were never booked (Gustavo's log, Dec 21 01:34 / 01:39: 15 points
 * counted, none paid). Every name is folded to lower case where it is read (name_fold), so the bank's key and its file
 * name are lower case too.
 * 0.2.0 (Gustavo's table, Dec 21 20:52): a kill is worth what died. Until now the points were the record's two counters
 * (infantry x HumanPoints + vehicles x VehiclePoints). Now every destroy event the engine credits to the user (the record's
 * kill counters go up across the engine's own call) is valued on its own: the dead unit's def props ({props ...} of its
 * .def and of the files it includes; read as text from the def's Tag vector: entity -> def from the {if prop} condition, a
 * Tag is 0x60 bytes with its name, a std::string, at +0x40) are looked up in the ini's class lines (Class1..Class12 =
 * "points: prop prop ..."; the mod's minimap props tank_l_mm / tank_m_mm / tank_h_mm / tank_sh_mm mark the tank weights),
 * then: infantry = HumanPoints, a fauna (prop fauna_main or a fauna_size<N> prop) = FaunaSizePoints by its size, any other
 * vehicle-class unit (cars, guns, aircraft) = VehiclePoints. The unit is read before the engine's call: GEM Fauna, wrapped
 * by us, hands the engine a stand-in unit during it (its "kill as man"). If the props cannot be read (finder), only the
 * class decides. Store prices of the same table: ammo 1 point each, manpower 2, research 300 (steps of 25 / 25 / 1).
 * 0.3.2 (Gustavo, Dec 28 19:09): fauna size 2 is worth 3 (table 1,1,3,5,10,25,50,100; built-in default and ini).
 * 0.2.1 (Gustavo, Dec 21 21:07): a RESET button under CONFIRM (kr_reset): it clears the order, is greyed out while nothing
 * is ordered, its text is gem_kr_reset. Shift + CONFIRM still clears too. The layout's "+" are text buttons again
 * (eFrameButton, the skin's own font) instead of the window_add picture tiles; the dll takes either kind, as before.
 * 0.2.2 (Gustavo, Dec 21 21:16): a "-" under each "+" (kr_sub_ammo / kr_sub_mp / kr_sub_rp): one step off that row's
 * order; greyed out while nothing of the row is ordered. The layout's rows are 42 px now (two 20 px buttons), their texts
 * centred in the row (TextStyle "y.").
 * 0.2.3 (Gustavo, Dec 21 22:42): a line of its own per faction as the tooltip's second line ("a cool quote for each
 * faction"): the text gem_kr_quote_<army> (army = the campaign's army id: ig, sm, tg, csm, tyr, ork, sob ...), put where
 * the tooltip template has %3%. No such text, or an empty one: no line. The dll has no built-in quotes: they are the
 * .pot's. The template no longer uses \" (written [+] and [-]); a written \" in any text is read as " all the same.
 * 0.3.0 (Gustavo, Dec 28 02:46: "After a battle in conquest coop, the game only rewards kill credits based on the host's
 * performance, the other coop partners are not counted"): the engine keeps one statistics record per player and 0.2.3 read the
 * local player's only, so a partner's kills (in the partner's record) were never counted. Now every destroy event is looked at
 * for the players whose kills count: the local player and, with CountCoop=1 (default), every other HUMAN player on the local
 * player's team - read from the battle's game object (Multiplayer::GamePlay::eGame, the getter the engine's "bless actor to
 * player" calls): players vector +0x160..+0x168, number +4, name +8, team +0x28 (SetupDiplomacy compares that id), bot byte
 * +0x1E1. Bots on the team (Defender AI, GEM HiveSwarm's Hive Fleet, call-in bots) still give nothing. One slot per player
 * number keeps the record and its counters; a new battle is told by a record that changed, counters back at zero, another game
 * object, or the campaign page shown in between (store_sync resets the slots). The log names the players counted at the first
 * kill of a battle ("battle: counted: #2 ... (you), #4 ... | not counted: ...") and says who made each kill. The bank is still
 * the one on the PC that writes the campaign save (the host's); a partner running the dll counts the same kills on his side.
 * 0.3.1 (Gustavo, Dec 28 18:57): the store's prices follow the campaign's Resources setting. The session keeps it as an
 * int at +0x21C, right after "duration" at +0x218 (the save writer, exe+0xF6F20, writes both by name); the create page
 * and /set/dynamic_campaign/resources_<x>.set name the four values low, standard, high, very_high = 0..3 (the order of
 * the engine's table; NOT yet seen in a log - the campaign line prints the number). Ini PricesLow / PricesStandard /
 * PricesHigh / PricesVeryHigh = "ammo:pts, manpower:pts, research:pts"; EconomyPrices=0 or a value outside 0..3 = the
 * plain AmmoStep.. keys. An order made at other prices is cleared.
 * Load order: the page's slots are swapped from a worker thread once GEM ConquestUI has loaded (it checks the code
 * behind them when it starts) + 5 s, like GEM CampaignLink does; the statistics slot at the same time, long after GEM
 * Fauna has swapped it in its DllMain.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#ifndef KR_TEST
#include <windows.h>
#endif

#define KR_VERSION "0.3.2"
#define KR_SECT    "KillReward"

/* ---------------------------------------------------------------- engine strings */
typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
static int ms_ok(const MsString *s, size_t max) { return s->size <= max && s->cap >= s->size && s->cap < 0x100000 && (s->cap <= 15 || s->u.ptr); }
static void ms_set(MsString *s, const char *text)            /* a view of text: never freed by the engine (callee copies) */
{
    size_t n = strlen(text);
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, text, n + 1); s->cap = 15; }
    else { s->u.ptr = (char *)text; s->cap = n; }
    s->size = n;
}

/* ---------------------------------------------------------------- config */
enum { TR_AMMO, TR_MP, TR_RP, TR_N };
static const int TR_RES[TR_N] = { 2, 0, 3 };                     /* index into the resources: mp sp ap rp */
static int cfg_enabled = 1, cfg_log = 1, cfg_human = 1, cfg_vehicle = 5, cfg_cap = 0, cfg_payloss = 1, cfg_logkills = 40;
static int cfg_coop = 1;                                        /* 0.3.0: the kills of the other human players on your team count too */
static int cfg_step[TR_N] = { 25, 25, 1 }, cfg_cost[TR_N] = { 25, 50, 300 };
/* 0.3.1: prices by the campaign's Resources setting (0 low "Scarce", 1 standard "Average", 2 high "Abundant", 3 very high
   "Rich"). cfg_bstep / cfg_bcost keep the ini's plain prices, used when the table is off or the setting is unknown. */
enum { KR_ECON = 4 };
static int cfg_econ = 1, cfg_bstep[TR_N] = { 25, 25, 1 }, cfg_bcost[TR_N] = { 25, 50, 300 }, g_econ = -2;
static int cfg_estep[KR_ECON][TR_N] = { { 50, 25, 1 }, { 75, 50, 1 }, { 100, 75, 1 }, { 125, 100, 1 } };
static int cfg_ecost[KR_ECON][TR_N] = { { 25, 25, 400 }, { 25, 25, 350 }, { 25, 25, 300 }, { 25, 25, 250 } };
static const char *const ECON_NAME[KR_ECON] = { "low (Scarce)", "standard (Average)", "high (Abundant)", "very high (Rich)" };
/* "125:25, 100:25, 1:250" -> one row of the table; 0 unless three amount:points pairs with points >= 1 */
static int econ_parse(const char *s, int *step, int *cost)
{
    int v[6], n = 0;
    while (n < 6) {
        while (*s == ' ' || *s == '\t' || *s == ',' || *s == ':' || *s == '/') s++;
        if (*s < '0' || *s > '9') break;
        char *e; long x = strtol(s, &e, 10); v[n++] = x > 1000000 ? 1000000 : (int)x; s = e;
    }
    if (n != 6 || v[1] < 1 || v[3] < 1 || v[5] < 1) return 0;
    for (int i = 0; i < TR_N; i++) { step[i] = v[2 * i]; cost[i] = v[2 * i + 1]; }
    return 1;
}
/* the prices for a Resources setting; 1 = they changed */
static int econ_apply(int res)
{
    int use = cfg_econ && res >= 0 && res < KR_ECON, ch = 0;
    for (int i = 0; i < TR_N; i++) {
        int st = use ? cfg_estep[res][i] : cfg_bstep[i], co = use ? cfg_ecost[res][i] : cfg_bcost[i];
        if (st != cfg_step[i] || co != cfg_cost[i]) ch = 1;
        cfg_step[i] = st; cfg_cost[i] = co;
    }
    return ch;
}

/* 0.2.0 income: what a kill is worth, by what died. The victim's def props are looked up in the class lines first, top
   to bottom; then infantry, a fauna by its size, any other vehicle-class unit. */
enum { KR_CLASSES = 12, KR_CPROPS = 8, KR_FSIZES = 12, KR_PROPLEN = 40, KR_MAXPROPS = 96 };
typedef struct { int pts, n; char prop[KR_CPROPS][KR_PROPLEN]; } KrClass;
static KrClass cfg_class[KR_CLASSES] = {
    { 125, 2, { "tank_sh_mm", "superheavy" } }, { 80, 1, { "tank_h_mm" } }, { 40, 1, { "tank_m_mm" } }, { 20, 1, { "tank_l_mm" } } };
static int cfg_nclass = 4;
static int cfg_fauna[KR_FSIZES] = { 1, 1, 3, 5, 10, 25, 50, 100 }, cfg_nfauna = 8;      /* 0.3.2: size 2 = 3 */      /* by size: 0 (no size prop), 1, 2 ... */
static char cfg_faunaProp[KR_PROPLEN] = "fauna_main", cfg_sizeProp[KR_PROPLEN] = "fauna_size";

static int ci_lo(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ci_eq(const char *a, const char *b) { for (;; a++, b++) { if (ci_lo((unsigned char)*a) != ci_lo((unsigned char)*b)) return 0; if (!*a) return 1; } }
static int ci_pre(const char *s, const char *pre) { for (; *pre; s++, pre++) if (ci_lo((unsigned char)*s) != ci_lo((unsigned char)*pre)) return 0; return 1; }
static int is_sp(int c) { return c == ' ' || c == '\t' || c == ',' || c == ':'; }

/* "125: tank_sh_mm superheavy" -> a class line; 0 if it has no number or no prop. A ';' ends the line. */
static int class_parse(const char *s, KrClass *c)
{
    memset(c, 0, sizeof *c);
    while (*s == ' ' || *s == '\t') s++;
    if (*s < '0' || *s > '9') return 0;
    char *e; long v = strtol(s, &e, 10);
    c->pts = v > 100000 ? 100000 : (int)v;
    for (s = e; *s && *s != ';' && c->n < KR_CPROPS; ) {
        while (is_sp((unsigned char)*s)) s++;
        size_t k = 0;
        while (*s && *s != ';' && !is_sp((unsigned char)*s)) { if (k + 1 < KR_PROPLEN) c->prop[c->n][k++] = *s; s++; }
        c->prop[c->n][k] = 0;
        if (k) c->n++;
    }
    return c->n > 0;
}
/* "1,1,3,5,10,25,50,100" -> points by fauna size, size 0 first; returns how many */
static int sizes_parse(const char *s, int *out, int cap)
{
    int n = 0;
    while (n < cap) {
        while (is_sp((unsigned char)*s)) s++;
        if (*s < '0' || *s > '9') break;
        char *e; long v = strtol(s, &e, 10);
        out[n++] = v > 100000 ? 100000 : (int)v;
        s = e;
    }
    return n;
}
/* points for one kill. props = the names of the victim's def props, cls = its class bits (4 infantry, 8 vehicle class);
   why = the rule that gave the value (log) */
static int kill_value(const char *const *props, int n, unsigned cls, char *why, size_t wcap)
{
    for (int c = 0; c < cfg_nclass; c++)
        for (int k = 0; k < cfg_class[c].n; k++)
            for (int i = 0; i < n; i++)
                if (ci_eq(props[i], cfg_class[c].prop[k])) { if (why) snprintf(why, wcap, "prop %s", cfg_class[c].prop[k]); return cfg_class[c].pts; }
    if (cls & 4) { if (why) snprintf(why, wcap, "infantry"); return cfg_human; }
    if (!(cls & 8)) { if (why) snprintf(why, wcap, "not a unit"); return 0; }
    int fauna = 0, size = -1;
    size_t pl = strlen(cfg_sizeProp);
    for (int i = 0; i < n; i++) {
        if (cfg_faunaProp[0] && ci_eq(props[i], cfg_faunaProp)) fauna = 1;
        const char *d = props[i] + pl;
        if (pl && ci_pre(props[i], cfg_sizeProp) && *d >= '0' && *d <= '9') {
            char *e; long v = strtol(d, &e, 10);
            if (!*e && v < 1000 && (int)v > size) size = (int)v;
        }
    }
    if ((fauna || size >= 0) && cfg_nfauna > 0) {
        int ix = size < 0 ? 0 : size >= cfg_nfauna ? cfg_nfauna - 1 : size;
        if (why) snprintf(why, wcap, size < 0 ? "fauna, no size prop" : "fauna size %d", size);
        return cfg_fauna[ix];
    }
    if (why) snprintf(why, wcap, "vehicle");
    return cfg_vehicle;
}
static int cfg_voices = 3, cfg_maxorder = 99;

/* ---------------------------------------------------------------- log */
static FILE *g_log;
static int g_lines;
#ifndef KR_TEST
static wchar_t g_logpath[520];
static CRITICAL_SECTION g_logcs;
static int g_logcs_ok;
#endif
static void logf_(const char *fmt, ...)
{
    if (!cfg_log || g_lines > 4000) return;
#ifndef KR_TEST
    if (g_logcs_ok) EnterCriticalSection(&g_logcs);
    if (!g_log && g_logpath[0]) g_log = _wfopen(g_logpath, L"w");
    FILE *out = g_log;
    if (out) {
        SYSTEMTIME t; GetLocalTime(&t);
        fprintf(out, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
#else
    FILE *out = stdout;
    {
#endif
        va_list ap; va_start(ap, fmt);
        vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
        va_end(ap);
        g_lines++;
    }
#ifndef KR_TEST
    if (g_logcs_ok) LeaveCriticalSection(&g_logcs);
#endif
}

/* ---------------------------------------------------------------- the mapped exe */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data, g_pdata;
static uint8_t *g_base;
static uint32_t g_imgsize;
static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = g_data.p = g_pdata.p = NULL;
    if (base[0] != 'M' || base[1] != 'Z') return 0;
    uint8_t *nt = base + *(int32_t *)(base + 0x3C);
    if (memcmp(nt, "PE\0\0", 4)) return 0;
    uint16_t nsec = *(uint16_t *)(nt + 6), opt = *(uint16_t *)(nt + 20);
    g_imgsize = *(uint32_t *)(nt + 24 + 56);
    uint8_t *sh = nt + 24 + opt;
    for (int i = 0; i < nsec; i++, sh += 40) {
        Sec s = { base + *(uint32_t *)(sh + 12), *(uint32_t *)(sh + 8) };
        if (!strncmp((char *)sh, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh, ".data", 8)) g_data = s;
        else if (!strncmp((char *)sh, ".pdata", 8)) g_pdata = s;
    }
    return g_text.p && g_rdata.p && g_data.p;
}
static int in_text(const void *a) { return (const uint8_t *)a >= g_text.p && (const uint8_t *)a < g_text.p + g_text.n; }
static int in_image(const void *a) { return (const uint8_t *)a >= g_base && (const uint8_t *)a < g_base + g_imgsize; }
#define OFF(a) ((unsigned long long)((const uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { int32_t d; memcpy(&d, at + len - 4, 4); return at + len + d; }
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

typedef struct { uint8_t b[240], m[240]; size_t n; } Pat;
static void pat_parse(Pat *p, const char *s)
{
    p->n = 0;
    while (*s && p->n < sizeof p->b) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { p->b[p->n] = 0; p->m[p->n] = 0; }
        else { p->b[p->n] = (uint8_t)strtoul((char[]){ s[0], s[1], 0 }, NULL, 16); p->m[p->n] = 1; }
        p->n++; s += 2;
    }
}
static int pat_at(const Pat *p, const uint8_t *q)
{
    for (size_t i = 0; i < p->n; i++) if (p->m[i] && q[i] != p->b[i]) return 0;
    return 1;
}
static int pat_find(const char *text, uint8_t *lo, size_t n, uint8_t **first)
{
    Pat p; pat_parse(&p, text);
    int hits = 0; size_t k = 0;
    while (k < p.n && !p.m[k]) k++;
    if (k == p.n || p.n > n) return 0;
    for (size_t i = 0; i + p.n <= n; i++)
        if (lo[i + k] == p.b[k] && pat_at(&p, lo + i)) { if (!hits && first) *first = lo + i; hits++; }
    return hits;
}
static int fn_is(const void *fn, const char *sig)
{
    Pat p; pat_parse(&p, sig);
    return in_text(fn) && (size_t)(g_text.p + g_text.n - (const uint8_t *)fn) >= p.n && pat_at(&p, fn);
}
static uint8_t *find_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    const uint8_t *q = pat;
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == q[0] && !memcmp(p + i, q, m)) return p + i;
    return NULL;
}
static void **find_vtable_rtti(const char *decorated)
{
    size_t m = strlen(decorated) + 1;
    uint8_t *td = NULL;
    for (uint8_t *p = g_data.p; (p = find_bytes(p, (size_t)(g_data.p + g_data.n - p), decorated, m)); p++)
        if (p - g_data.p >= 16 && p[-1] == 0) { td = p - 16; break; }
    if (!td) return NULL;
    uint32_t tdRva = (uint32_t)(td - g_base);
    for (size_t i = 0; i + 24 <= g_rdata.n; i += 4) {
        uint8_t *col = g_rdata.p + i;
        if (rd32(col) != 1 || rd32(col + 12) != tdRva || rd32(col + 4) != 0) continue;
        if (g_base + rd32(col + 20) != col) continue;
        for (size_t j = 0; j + 16 <= g_rdata.n; j += 8)
            if (*(uint8_t **)(g_rdata.p + j) == col) return (void **)(g_rdata.p + j + 8);
    }
    return NULL;
}
static uint8_t *find_cstr(const char *s)
{
    size_t m = strlen(s) + 1;
    for (uint8_t *p = g_rdata.p; (p = find_bytes(p, (size_t)(g_rdata.p + g_rdata.n - p), s, m)); p++)
        if (p == g_rdata.p || p[-1] == 0) return p;
    return NULL;
}

/* the exe as it is on disk, mapped like the loader does (sections at their RVAs, relocations applied for this buffer):
   the finders read this clean copy, so code other dlls have already patched (GEM CampaignLink repoints the battle end and
   the map layout calls) cannot hide what they look for. NULL = not readable. */
static uint8_t *map_exe(FILE *f, uint32_t *size_out)
{
    if (fseek(f, 0, SEEK_END)) return NULL;
    long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0x400 || sz > 0x10000000) return NULL;
    uint8_t *file = malloc((size_t)sz), *img = NULL;
    if (!file || fread(file, 1, (size_t)sz, f) != (size_t)sz) { free(file); return NULL; }
    int32_t lfa = *(int32_t *)(file + 0x3C);
    if (file[0] != 'M' || file[1] != 'Z' || lfa < 0 || lfa > sz - 0x200 || memcmp(file + lfa, "PE\0\0", 4)) { free(file); return NULL; }
    uint8_t *nt = file + lfa;
    uint32_t isz = *(uint32_t *)(nt + 24 + 56), hdr = *(uint32_t *)(nt + 24 + 60);
    uint16_t nsec = *(uint16_t *)(nt + 6), opt = *(uint16_t *)(nt + 20);
    uint64_t imgbase = *(uint64_t *)(nt + 24 + 24);
    if (isz < 0x1000 || isz > 0x10000000 || hdr > (uint32_t)sz || hdr > isz || !(img = calloc(1, isz))) { free(file); return NULL; }
    memcpy(img, file, hdr);
    for (int i = 0; i < nsec; i++) {
        uint8_t *sh = nt + 24 + opt + 40 * i;
        uint32_t va = *(uint32_t *)(sh + 12), rs = *(uint32_t *)(sh + 16), rp = *(uint32_t *)(sh + 20), vs = *(uint32_t *)(sh + 8);
        if (rs > vs && vs) rs = vs;
        if (rs && (uint64_t)va + rs <= isz && (uint64_t)rp + rs <= (uint64_t)sz) memcpy(img + va, file + rp, rs);
    }
    uint32_t rva = *(uint32_t *)(nt + 24 + 112 + 5 * 8), rsz = *(uint32_t *)(nt + 24 + 112 + 5 * 8 + 4);
    int64_t delta = (int64_t)((uintptr_t)img - imgbase);
    for (uint8_t *b = img + rva; rsz && b + 8 <= img + rva + rsz && (uint64_t)rva + rsz <= isz; ) {
        uint32_t page = *(uint32_t *)b, bs = *(uint32_t *)(b + 4);
        if (bs < 8 || b + bs > img + rva + rsz) break;
        for (uint16_t *e = (uint16_t *)(b + 8); (uint8_t *)e + 2 <= b + bs; e++)
            if ((*e >> 12) == 10 && (uint64_t)page + (*e & 0xFFF) + 8 <= isz) *(uint64_t *)(img + page + (*e & 0xFFF)) += (uint64_t)delta;
        b += bs;
    }
    free(file);
    if (size_out) *size_out = isz;
    return img;
}

/* ---------------------------------------------------------------- engine bindings */
#define VT(o)        (*(void ***)(o))
#define PTR(o, off)  (*(uint8_t **)((uint8_t *)(o) + (off)))
#define U32(o, off)  (*(uint32_t *)((uint8_t *)(o) + (off)))
#define I32(o, off)  (*(int32_t *)((uint8_t *)(o) + (off)))
enum { SL_VISCHANGED = 5, SL_ENCHANGED = 6, SL_UPDATE = 20, SL_SETTEXT = 25, SL_NOTIFY = 34, SL_FINDCHILD = 60, SL_BIND = 69, SL_CAS = 4 };
enum { O_DLG_FLAGS = 0x48, EV_ID = 0x08, NOTIFY_ON_CLICK = 7, CAS_DESTROY = 3 };
enum { S_NAME = 0x80, S_ARMY = 0xA0, S_ENEMY = 0x100, NAME_STR = 0x40, S_RES = 0x208, S_ECON = 0x21C, S_WON = 0x270, S_GAMES = 0x274 };
enum { BLK_MAN = 0x0C, BLK_VEH = 0x30 };                    /* +0 inside a block: kills of enemy units */
#define KR_CODE_ADD   0x4B520001u                           /* our notification codes: 'KR' + n (the engine's are small) */
#define KR_CODE_CLEAR 0x4B520011u
#define KR_CODE_OK    0x4B520021u
#define KR_CODE_RESET 0x4B520022u
#define KR_CODE_SUB   0x4B520031u

typedef void *(*AnyFn)(void *, void *, void *, void *);
typedef uint8_t (*CasFn)(void *rec, void *evt);
typedef void *(*FindChildFn)(void *dlg, const MsString *name);
typedef void  (*NotifyMapFn)(void *src, void *dst, int cmd, int code);
typedef void  (*ThisFn)(void *self);
typedef void  (*SetTextFn)(void *dlg, const MsString *s);
typedef void *(*LocEntryFn)(const char *key);
typedef const MsString *(*LocTextFn)(void *entry);
typedef void  (*SetImageFn)(void *layers, int layer, const void *path, int flags);
typedef void *(*PathAssignFn)(void *path, const char *text, size_t len);
typedef void  (*PathFn)(void *path);
typedef unsigned char (*TexExistsFn)(const void *path, void *a, void *b);
typedef struct { MsString s; void *wide; } GPath;             /* engine path: std::string + a cached wide copy */
typedef void *(*SndObjFn)(void *obj);
typedef void *(*SndAssignFn)(void *obj, const char *text, size_t len);
typedef void *(*SndPlayFn)(void *out, void *name);

static void **V_VIEW, **V_STEXT, **V_FBTN, **V_PIC, **V_CAS, **V_PBTN;
static uint32_t O_PBTN_LAYERS;                                  /* ePicturebutton: its pictures, one layer per state */
static int g_okPbtnLayers;
static uint32_t O_VIEW_SES, O_VIEW_RES, O_DLG_NOTIFY, O_DLG_TEXT, O_BTN_FRAME, O_PIC_IMG, O_REC_PLAYER;
static uint8_t *f_cas;                                          /* the engine's casualty Process (slot 4 before anyone) */
static volatile uint8_t *g_local;                               /* the local player's byte */
static FindChildFn  g_findChild;
static NotifyMapFn  g_notifyMap;
static SetTextFn    g_setTextS, g_setTextB;                    /* eStaticText / eFrameButton */
static LocEntryFn   g_locEntry;
static LocTextFn    g_locText;
static SetImageFn   g_setImage;
static PathAssignFn g_pathAssign;
static PathFn       g_pathNorm, g_pathDtor;
static TexExistsFn  g_texExists;
static SndObjFn     g_sndCtor, g_sndFin, g_sndDtor;
static SndAssignFn  g_sndAssign;
static SndPlayFn    g_sndPlay;
static int g_okEnable;                                          /* the enabled-bit convention was seen */
typedef void (*SendNotifyFn)(void *dlg, int code);
static uint32_t O_DLG_LOC, O_DLG_HINT;                          /* a dialog's location, and its hint (tooltip) string */
static int SL_HINTED, g_okHint;                                 /* vt[] the engine calls after it changed the hint */
static SendNotifyFn g_sendNotify;                               /* what the page's own buy sends after its Update (0x12) */

/* the session: resources at page+RES (the page's buy), the session itself RES - 0x208 before */
static const char SIG_BUY[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 50 48 8B EA 48 8B D9 48 8D 91 ?? ?? ?? ?? 41 8B F0 48 8B CD E8 ?? ?? ?? ?? "
    "84 C0 0F 84 ?? ?? ?? ?? 0F 10 83 ?? ?? ?? ?? 4C 8D 83 ?? ?? ?? ?? 48 8B D5 48 8D 4C 24 30 0F 11 44 24 20 E8 ?? ?? ?? ?? "
    "48 8D 54 24 38 48 8D 8B ?? ?? ?? ?? E8";
static const char SIG_FINISH_SITE[] = "48 8B 8D 58 04 00 00 0F B6 D0 E8 ?? ?? ?? ?? E8 ?? ?? ?? ??";
static const char SIG_FINISH_TAIL[] =   /* resources: session+0x1F8 last gains, +0x208 totals */
    "48 8B 8D 58 04 00 00 48 8D 91 F8 01 00 00 48 81 C1 08 02 00 00 E8 ?? ?? ?? ??";
static const char SIG_FINISH_COUNT[] = "40 84 F6 74 06 FF 87 70 02 00 00 FF 87 74 02 00 00";   /* won ? ++won ; ++played */
static const char SIG_RES_ADD[] =       /* resources object +0x48 mp, +0x4C sp, +0x50 ap, +0x54 rp */
    "F3 0F 10 46 48 F3 0F 58 46 08 F3 0F 11 46 48 F3 0F 10 46 4C F3 0F 58 46 0C F3 0F 11 46 4C F3 0F 10 46 10 "
    "F3 0F 58 46 50 F3 0F 11 46 50 F3 0F 10 46 54 F3 0F 58 46 14 F3 0F 11 46 54";
static const char SIG_SAVE_NAME[] =     /* the save path: cmp [session+0x90],0 (name size) ; ... ".sav" ; ... lea r8,[session+0x80] */
    "48 83 BA 90 00 00 00 00";
/* the statistics: mov eax,[rdx] ; mov rbx,rdx ; mov rdi,rcx ; cmp eax,3 ; jne ; mov rsi,[rdx+10] ; ... ; block by class
   bits: test al,8 ; je ; mov ebp,30 ; jmp ; test al,4 ; je ; mov ebp,C ; movzx eax,byte [rdi+PLAYER] */
static const char SIG_CAS[] =
    "48 89 5C 24 08 55 56 57 48 81 EC ?? ?? ?? ?? 8B 02 48 8B DA 48 8B F9 83 F8 03 0F 85 ?? ?? ?? ?? 48 8B 72 10 "
    "48 8D 4C 24 ?? 48 81 C2 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 85 F6 0F 84 ?? ?? ?? ?? 0F B6 46 30 A8 08 74 07 "
    "BD 30 00 00 00 EB 0D A8 04 0F 84 ?? ?? ?? ?? BD 0C 00 00 00 0F B6 47 ??";
static const char SIG_CAS_KILL[] = "FF 04 2F";                 /* inc dword [rdi+rbp] - the kill counter of the block */
static const char SIG_LOCAL[]    = "0F B6 05 ?? ?? ?? ?? 88 01 48 8B C1 C3";
static const char SIG_NOTIFYMAP[] =
    "48 89 5C 24 10 44 89 4C 24 20 44 89 44 24 18 55 56 57 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 4C 8B 91 ?? ?? ?? ?? "
    "48 8B FA 4C 8B F9 49 8B 02 49 3B C2";
static const char SIG_NOTIFYLIST[] = "48 8B 50 20 48 8D 58 20 48 85 D2 74 ?? 48 3B D7 75 ?? 49 63 C8 48 39 48 10 75 ?? 44 3B 48 18";
static const char SIG_SETTEXT[]  = "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 83 7A 18 0F 48 8D 79";
static const char SIG_BUY_DONE[] = "48 8B CB FF 90 A0 00 00 00 BA 12 00 00 00 48 8B CB E8";   /* page->vt[20]() ; SendNotify(page, 0x12) */
static const char SIG_VISIBLE[]  = "8B 43 48 A8 02 75 ?? 83 C8 02 48 8B CB 89 43 48 48 8B 03 FF 50 28";
static const char SIG_ENABLE[]   =      /* the "Active" property and the engine's own enable/disable: bit2 of +0x48, then vt[6] */
    "8B 4B 48 8B C1 C1 E8 02 83 E0 01 3B C7 74 ?? 8D 04 BD 00 00 00 00 33 C1 83 E0 04 33 C1 48 8B CB 89 43 48 48 8B 03 FF 50 30";
static const char SIG_LOC_USE[]   = "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D0";
static const char SIG_LOC_ENTRY[] = "40 53 48 81 EC A0 00 00 00";
static const char SIG_LOC_TEXT[]  = "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 43 50 48 83 C4 20 5B C3";
#define LAY_DEFAULT "/interface/layout/views/DynamicCampaignMap.xml"
static const char SIG_LAY_SITE[]    =
    "48 8D 4C 24 40 4C 8B FA E8 ?? ?? ?? ?? 41 B8 2E 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 40 E8 ?? ?? ?? ?? 48 8D 4C 24 40 E8 ?? ?? ?? ??";
static const char SIG_PATH_CTOR[]   = "33 C0 0F 57 C0 0F 11 01 48 89 41 10 48 C7 41 18 0F 00 00 00 88 01 48 89 41 20 48 8B C1 C3";
static const char SIG_PATH_ASSIGN[] = "48 89 5C 24 10 48 89 6C 24 18 56 57 41 57 48 83 EC 20 48 8B 69 18 49 8B F0 4C 8B FA 48 8B D9 4C 3B C5 77";
static const char SIG_PATH_NORM[]   = "40 53 48 81 EC 20 04 00 00 48 8B 41 18 48 8B D9 48 83 F8 0F";
static const char SIG_PATH_DTOR[]   = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 79 20 33 F6 48 8B D9 48 85 FF 74";
static const char SIG_TEX_EXISTS[]  =
    "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 48 8D 6C 24 90 48 81 EC 70 01 00 00 48 8B D9 49 8B F0 48 8D 4C 24 30 48 8B FA E8";
static const char SIG_SETIMAGE[]    =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 50 41 8B F9 49 8B E8 44 8B F2 48 8B F1 41 0F BA E1 17";
static const char SIG_SND_PLAY[] =     /* category 5 (2D interface) passed on the stack */
    "40 53 48 83 EC ?? F3 0F 10 05 ?? ?? ?? ?? 48 8D 44 24 ?? F3 0F 10 0D ?? ?? ?? ?? 4C 8B C2 F3 0F 11 44 24 ?? 48 8B D9 "
    "F3 0F 10 05 ?? ?? ?? ?? 48 8B D1 48 C7 44 24 30 00 00 00 00 48 8D 0D ?? ?? ?? ?? 48 89 44 24 28 45 33 C9 F3 0F 11 44 24 ?? "
    "F3 0F 11 4C 24 ?? C7 44 24 20 05 00 00 00 E8";
static const char SIG_SND_CTOR[] = "33 C0 0F 57 C0 0F 11 01 48 89 41 10 48 C7 41 18 0F 00 00 00 88 01 48 89 41 20 48 8B C1 C3";
static const char *const SIG_SND_SITE[2] = {   /* ctor ; mov r8d,len ; lea rdx,text ; assign ; finish ; play ; dtor */
    "E8 ?? ?? ?? ?? 41 B8 ?? 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? "
    "48 8D 54 24 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 4C 24 ?? E8",
    "E8 ?? ?? ?? ?? 90 41 B8 ?? 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 "
    "48 8D 54 24 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 48 8D 4C 24 ?? E8" };

/* ---- 1. the statistics and the local player (needed for the points); NULL = found */
static const char *find_stats(void)
{
    uint8_t *p = NULL, *q = NULL;
    f_cas = NULL; g_local = NULL; V_CAS = NULL; O_REC_PLAYER = 0;
    if (!(V_CAS = find_vtable_rtti(".?AVeCasualtyProcessor@Stats@Scene@@"))) return "the battle statistics class is not in this exe";
    if (pat_find(SIG_CAS, g_text.p, g_text.n, &p) != 1) return "the battle statistics' Process is not recognised";
    Pat cp; pat_parse(&cp, SIG_CAS);
    uint32_t pl = p[cp.n - 1];
    if (pat_find(SIG_CAS_KILL, p + cp.n, 0x60, NULL) < 1) return "the statistics' kill counter is not where expected";
    uint8_t *slot = (uint8_t *)V_CAS[SL_CAS];
    if (slot != p && in_image(slot)) return "the statistics' vtable slot 4 is another engine function";
    if (!pl || pl > 0x40) return "the statistics record's player field is not recognised";
    if (pat_find(SIG_LOCAL, g_text.p, g_text.n, &q) != 1) return "GetLocalPlayer is not recognised";
    f_cas = p; O_REC_PLAYER = pl; g_local = rel32(q, 7);
    return NULL;
}

/* ---- 1c. the match's players (0.3.0, co-op): Multiplayer::GamePlay::eGame of the running battle, from the GetGame getter the
   engine's "bless actor to player" calls (found through its error string, as GEM UserControl / HiveSwarm do); its players are
   a vector of pointers at game+0x160..+0x168 (GetPlayerByNumber walks it: number byte +4). A player record: +8 name
   (std::string), +0x28 team (the engine's interned string, 0x60 bytes: +0 id - SetupDiplomacy compares only that qword, +0x40
   text), +0x1E1 bot byte (1 = AI). Optional: not found = only the local player's kills count, as before. NULL = found */
static void **g_gameslot;                                       /* [g_gameslot] = the game object, NULL between battles */
static uint32_t O_PL_BEG = 0x160, O_PL_END = 0x168, O_PL_BOT = 0x1E1;
enum { O_PL_NUM = 4, O_PL_NAME = 8, O_PL_TEAM = 0x28, PL_MAX = 0x12, PL_SLOTS = 32 };
static const char SIG_GETPL[] =                                 /* movzx r8d,[rdx] ; mov r9,rcx ; cmp r8b,12h ; jae ; mov rax,[rcx+BEG] ; mov rdx,[rcx+END] ; ... cmp [rcx+4],r8b */
    "44 0F B6 02 4C 8B C9 41 80 F8 12 73 ?? 48 8B 81 ?? ?? ?? ?? 48 8B 91 ?? ?? ?? ?? 48 3B C2 74 ?? 48 8B 08 44 38 41 04";
static const char *find_players(void)
{
    g_gameslot = NULL;
    uint8_t *str = find_cstr("ERROR: An attempt of bless brainless actor %1% to player %2%");
    if (!str) return "the bless string is not in this exe";
    uint8_t *lea = NULL;
    for (size_t i = 0; i + 7 <= g_text.n && !lea; i++) {        /* lea r64,[rip+disp] that lands on the string */
        uint8_t *q = g_text.p + i;
        if ((q[0] == 0x48 || q[0] == 0x4C) && q[1] == 0x8D && (q[2] & 0xC7) == 0x05 && rel32(q, 7) == str) lea = q;
    }
    if (!lea || lea - g_text.p < 0x180) return "the bless string is not referenced";
    uint8_t *bot = NULL; uint32_t botOff = 0;
    for (uint8_t *q = lea - 0x180; q < lea && !bot; q++)        /* cmp byte [reg+BOT],0 */
        if (q[0] == 0x80 && (q[1] & 0xF8) == 0xB8 && (q[1] & 7) != 4 && q[6] == 0) {
            uint32_t d = rd32(q + 2);
            if (d >= 0x20 && d < 0x1000) { botOff = d; bot = q; }
        }
    if (!bot) return "the player's bot byte is not recognised";
    void **slot = NULL;
    for (uint8_t *q = bot; q < lea && !slot; q++)               /* call GetGame = mov rax,[rip+g] ; ret */
        if (q[0] == 0xE8) {
            uint8_t *t = rel32(q, 5);
            if (in_text(t) && t[0] == 0x48 && t[1] == 0x8B && t[2] == 0x05 && t[7] == 0xC3 && rel32(t, 7) >= g_data.p && rel32(t, 7) + 8 <= g_data.p + g_data.n)
                slot = (void **)rel32(t, 7);
        }
    if (!slot) return "the game object's getter is not recognised";
    uint8_t *gp = NULL;
    int n = pat_find(SIG_GETPL, g_text.p, g_text.n, &gp);
    if (n != 1) return n ? "GetPlayerByNumber is ambiguous" : "GetPlayerByNumber is not recognised";
    uint32_t beg = rd32(gp + 16), end = rd32(gp + 23);
    if (end != beg + 8 || beg < 0x40 || beg > 0x800) return "the players vector is not where expected";
    O_PL_BEG = beg; O_PL_END = end; O_PL_BOT = botOff; g_gameslot = slot;
    return NULL;
}

/* ---- 1b. a unit's def props (0.2.0): entity -> def, and the def's props, a vector of Tags (0x60 bytes each, the name a
   std::string at +0x40: Tag::Tag(const char*) exe+0x564E40 fills it, then hashes it into the id at +0). Found in the
   {if prop "x"} condition, as GEM Fauna finds it: the condition table's {"prop", ctor} entry in .data, the ctor's vtable,
   its eval:  mov rax,[rdx] ; mov rbx,[rax+DEF] ; mov rdi,[rbx+END] ; mov rbx,[rbx+BEG].  NULL = found */
static uint32_t O_ENT_DEF, O_DEF_PBEG, O_DEF_PEND;
enum { TAG_SIZE = 0x60, TAG_NAME = 0x40 };
static int in_sec(const Sec *s, const void *a) { return (const uint8_t *)a >= s->p && (const uint8_t *)a < s->p + s->n; }
static const char *find_props(void)
{
    O_ENT_DEF = O_DEF_PBEG = O_DEF_PEND = 0;
    uint8_t *ctor = NULL; int hits = 0;
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *f = *(uint8_t **)(g_data.p + i + 8);
        if (!in_sec(&g_rdata, str) || str == g_rdata.p || !in_text(f) || memcmp(str, "prop", 5) || str[-1]) continue;
        ctor = f; hits++;
    }
    if (hits != 1) return "the {if prop} condition is not in this exe";
    void **vt = NULL;
    for (uint8_t *p = ctor; p < ctor + 0x80 && !vt; p++)
        if ((p[0] & 0xF8) == 0x48 && p[1] == 0x8D && (p[2] & 0xC7) == 0x05) {
            uint8_t *t = rel32(p, 7);
            if (in_sec(&g_rdata, t) && t + 24 <= g_rdata.p + g_rdata.n && in_text(*(uint8_t **)t) && in_text(*(uint8_t **)(t + 8)) && in_text(*(uint8_t **)(t + 16)))
                vt = (void **)t;
        }
    if (!vt) return "the {if prop} condition's class is not recognised";
    uint8_t *ev = (uint8_t *)vt[1];
    uint32_t defOff = 0, o1 = 0, o2 = 0; int reg = -1;
    for (uint8_t *p = ev; p < ev + 0x80; p++) {
        if (p[0] == 0x48 && p[1] == 0x8B && (p[2] & 0xC7) == 0x80 && !defOff) { defOff = rd32(p + 3); reg = (p[2] >> 3) & 7; continue; }
        if (defOff && p[0] == 0x48 && p[1] == 0x8B && (p[2] & 0xC0) == 0x80 && (p[2] & 7) == reg) {
            uint32_t o = rd32(p + 3);
            if (!o1) o1 = o; else if (!o2) { o2 = o; break; }
        }
    }
    if (defOff < 0x100 || defOff > 0x4000 || !o1 || !o2 || (o1 != o2 + 8 && o2 != o1 + 8)) return "the {if prop} condition does not read the props as expected";
    O_ENT_DEF = defOff; O_DEF_PBEG = o1 < o2 ? o1 : o2; O_DEF_PEND = O_DEF_PBEG + 8;
    return NULL;
}
/* the names of a unit's def props; pointers into the engine's own strings, good while the unit lives. 0 = none readable */
static int unit_props(const uint8_t *u, const char **out, int cap)
{
    if (!u || !O_ENT_DEF) return 0;
    const uint8_t *def = *(const uint8_t *const *)(u + O_ENT_DEF);
    if ((uintptr_t)def < 0x10000) return 0;
    const uint8_t *b = *(const uint8_t *const *)(def + O_DEF_PBEG), *e = *(const uint8_t *const *)(def + O_DEF_PEND);
    if ((uintptr_t)b < 0x10000 || e < b || (size_t)(e - b) > (size_t)TAG_SIZE * 512 || (size_t)(e - b) % TAG_SIZE) return 0;
    int n = 0;
    for (; b + TAG_SIZE <= e && n < cap; b += TAG_SIZE) {
        const MsString *s = (const MsString *)(b + TAG_NAME);
        if (ms_ok(s, 79) && s->size && (s->cap <= 15 || (uintptr_t)s->u.ptr >= 0x10000) && !ms_cstr(s)[s->size]) out[n++] = ms_cstr(s);
    }
    return n;
}
typedef struct { int pts; unsigned cls; char why[56], props[220]; } KillInfo;
static void kill_classify(const uint8_t *u, KillInfo *k)
{
    memset(k, 0, sizeof *k);
    if (!u) { snprintf(k->why, sizeof k->why, "no unit"); return; }
    const char *pr[KR_MAXPROPS];
    k->cls = u[0x30] & 0x0Cu;
    if (!k->cls) { snprintf(k->why, sizeof k->why, "not a unit"); snprintf(k->props, sizeof k->props, "(not read)"); return; }   /* the engine counts infantry and vehicle class only */
    int n = unit_props(u, pr, KR_MAXPROPS);
    k->pts = kill_value(pr, n, k->cls, k->why, sizeof k->why);
    size_t o = 0;
    for (int i = 0; i < n && o + 1 < sizeof k->props; i++) {
        int w = snprintf(k->props + o, sizeof k->props - o, "%s%s", i ? " " : "", pr[i]);
        if (w < 0 || (size_t)w >= sizeof k->props - o) { o = sizeof k->props - 1; break; }
        o += (size_t)w;
    }
    if (!n) snprintf(k->props, sizeof k->props, "%s", O_ENT_DEF ? "(none)" : "(not read)");
}

/* ---- 2. the campaign page, its session and the dialog basics; NULL = found */
static const char *find_page(void)
{
    uint8_t *p = NULL, *nm = NULL;
    O_VIEW_SES = O_VIEW_RES = O_DLG_NOTIFY = O_DLG_TEXT = O_BTN_FRAME = 0;
    g_findChild = NULL; g_notifyMap = NULL; g_setTextS = g_setTextB = NULL;
    if (!(V_VIEW = find_vtable_rtti(".?AVeGUI_DynamicCampaignView@GUI2@@"))) return "no campaign page in this exe";
    if (!(V_STEXT = find_vtable_rtti(".?AVeStaticText@@")) || !(V_FBTN = find_vtable_rtti(".?AVeFrameButton@GUI2@@")))
        return "the text / button classes are not found";
    if (pat_find(SIG_BUY, g_text.p, g_text.n, &p) != 1) return "the campaign page's buy is not recognised";
    uint32_t res = rd32(p + 29);
    if (rd32(p + 55) != res || rd32(p + 92) != res || res < S_RES + 0x100 || res > 0x2000) return "the buy's resources offset is not recognised";
    if (pat_find(SIG_FINISH_SITE, g_text.p, g_text.n, &p) != 1) return "the battle end is not found (session layout unknown)";
    if (pat_find(SIG_FINISH_TAIL, p, 0x100, NULL) != 1) return "the session's resources (+0x208) are not recognised";
    uint8_t *fin = rel32(p + 10, 5);
    if (!in_text(fin) || pat_find(SIG_FINISH_COUNT, fin, 0x100, NULL) != 1) return "the session's won / played counters (+0x270 / +0x274) are not recognised";
    if (pat_find(SIG_RES_ADD, g_text.p, g_text.n, NULL) != 1) return "the resource order (mp sp ap rp) is not recognised";
    /* session fields: the status writer names them ("enemyArmy" = +0x100, near it +0xA0 army and +0x80 name) */
    uint8_t *str = find_cstr("enemyArmy"), *site = NULL; int n = 0;
    if (!str) return "the campaign status field names are not found";
    for (uint8_t *q = g_text.p; q + 7 <= g_text.p + g_text.n; q++)
        if (q[0] == 0x48 && q[1] == 0x8D && q[2] == 0x15 && rel32(q, 7) == str) { site = q; n++; }
    if (n != 1 || site - 0x400 < g_text.p || site + 0x400 > g_text.p + g_text.n) return "the campaign status writer is not found";
    uint32_t enemy = 0; int seen = 0;
    for (uint8_t *q = site - 7; q > site - 0x60 && !enemy; q--)
        if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) enemy = rd32(q + 3);
    for (uint8_t *q = site - 0x400; q < site + 0x400; q++)
        if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) {
            uint32_t d = rd32(q + 3);
            if (d == S_ARMY) seen |= 1; else if (d == S_NAME) seen |= 2;
        }
    if (enemy != S_ENEMY || seen != 3) return "the session's name / army fields (+0x80 / +0xA0 / +0x100) are not recognised";
    /* the save file is named after the session's name (+0x80): ".sav" next to cmp [session+0x90],0 */
    uint8_t *sav = find_cstr(".sav"); int named = 0;
    for (uint8_t *q = g_text.p; sav && q + 7 <= g_text.p + g_text.n; q++)
        if (q[0] == 0x48 && q[1] == 0x8D && q[2] == 0x15 && rel32(q, 7) == sav && pat_find(SIG_SAVE_NAME, q - 0x40, 0x40, NULL) == 1) named++;
    if (named != 1) return "the save file name (the session's name + \".sav\") is not recognised";
    /* dialogs */
    if (!fn_is(V_VIEW[SL_FINDCHILD], "41 B8 FF FF FF FF E9") || V_STEXT[SL_FINDCHILD] != V_VIEW[SL_FINDCHILD]) return "FindChild is not recognised";
    if (pat_find(SIG_VISIBLE, g_text.p, g_text.n, NULL) < 1) return "the visibility convention is not seen";
    if (pat_find(SIG_NOTIFYMAP, g_text.p, g_text.n, &nm) != 1) return "AddNotifyMapping is not found";
    if (pat_find(SIG_NOTIFYLIST, nm, 0x70, NULL) < 1) return "the notify mapping list is not recognised";
    uint8_t *ts = (uint8_t *)V_STEXT[SL_SETTEXT], *tb = (uint8_t *)V_FBTN[SL_SETTEXT];
    if (!fn_is(ts, SIG_SETTEXT) || !fn_is(tb, SIG_SETTEXT) || ts[29] != tb[29]) return "SetText is not recognised";
    /* the button flag the engine sets before it maps a click: or byte [rax+X],1 ; ... call AddNotifyMapping */
    uint32_t off[4]; int cnt[4], k = 0;
    for (uint8_t *q = g_text.p; q + 48 <= g_text.p + g_text.n; q++) {
        if (q[0] != 0x80 || q[1] != 0x88 || q[6] != 0x01) continue;
        for (uint8_t *c = q + 7; c < q + 40; c++)
            if (c[0] == 0xE8 && rel32(c, 5) == nm) {
                uint32_t v = rd32(q + 2); int j;
                for (j = 0; j < k && off[j] != v; j++) ;
                if (j == k) { if (k == 4) return "the button flag is ambiguous"; off[k] = v; cnt[k++] = 0; }
                cnt[j]++; break;
            }
    }
    int best = -1;
    for (int j = 0; j < k; j++) if (best < 0 || cnt[j] > cnt[best]) best = j;
    if (best < 0 || cnt[best] < 3 || off[best] < 0x100 || off[best] > 0x400) return "the button flag set before a click mapping is not found";
    g_okEnable = pat_find(SIG_ENABLE, g_text.p, g_text.n, NULL) >= 1;
    /* after its buy the page refreshes itself (vt[20]) and sends 0x12: the same after ours (all call sites agree) */
    g_sendNotify = NULL;
    {
        Pat bp; pat_parse(&bp, SIG_BUY_DONE); int sites = 0; uint8_t *tg = NULL;
        for (uint8_t *q = g_text.p; q + bp.n + 4 <= g_text.p + g_text.n; q++) {
            if (q[0] != 0x48 || !pat_at(&bp, q)) continue;
            uint8_t *t = rel32(q + bp.n - 1, 5);
            if (!sites) tg = t; else if (t != tg) return "the page's refresh after a buy differs between call sites";
            sites++;
        }
        if (sites < 2 || !in_text(tg)) return "the page's refresh after a buy is not recognised";
        g_sendNotify = (SendNotifyFn)tg;
    }
    O_VIEW_RES = res; O_VIEW_SES = res - S_RES; O_DLG_NOTIFY = rd32(nm + 37); O_DLG_TEXT = ts[29]; O_BTN_FRAME = off[best];
    g_findChild = (FindChildFn)V_VIEW[SL_FINDCHILD]; g_notifyMap = (NotifyMapFn)nm;
    g_setTextS = (SetTextFn)ts; g_setTextB = (SetTextFn)tb;
    return NULL;
}

/* ---- 3. optional: texts, pictures, sounds; each NULL = found */
static const char *find_loc(void)
{
    uint8_t *cr = find_cstr("main_menu2/dynamic_campaign/clearResearch");
    g_locEntry = NULL; g_locText = NULL;
    if (!cr) return "the research tree's text key is not in this exe";
    Pat lp; pat_parse(&lp, SIG_LOC_USE);
    for (size_t i = 0; i + lp.n <= g_text.n; i++) {
        uint8_t *q = g_text.p + i;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x0D || !pat_at(&lp, q) || rel32(q, 7) != cr) continue;
        uint8_t *le = rel32(q + 7, 5), *lt = rel32(q + 15, 5);
        if (!fn_is(le, SIG_LOC_ENTRY) || !fn_is(lt, SIG_LOC_TEXT)) return "the text lookup is not recognised";
        g_locEntry = (LocEntryFn)le; g_locText = (LocTextFn)lt;
        return NULL;
    }
    return "the text lookup is not found";
}
static const char *find_pics(void)
{
    uint8_t *s = NULL, *si = NULL, *dt = NULL, *ex = NULL, *str = find_cstr(LAY_DEFAULT);
    g_setImage = NULL; g_pathAssign = NULL; g_pathNorm = NULL; g_pathDtor = NULL; g_texExists = NULL; O_PIC_IMG = 0;
    if (!str || pat_find(SIG_LAY_SITE, g_text.p, g_text.n, &s) != 1 || rel32(s + 19, 7) != str) return "the path functions' call site is not recognised";
    uint8_t *ct = rel32(s + 8, 5), *as = rel32(s + 31, 5), *nr = rel32(s + 41, 5);
    if (!fn_is(ct, SIG_PATH_CTOR) || !fn_is(as, SIG_PATH_ASSIGN) || !fn_is(nr, SIG_PATH_NORM)) return "the path functions are not recognised";
    if (!(V_PIC = find_vtable_rtti(".?AVePictureDialog@@"))) return "the picture class is not found";
    if (pat_find(SIG_SETIMAGE, g_text.p, g_text.n, &si) != 1) return "SetImage is not found";
    if (pat_find(SIG_PATH_DTOR, g_text.p, g_text.n, &dt) != 1) return "the path destructor is not found";
    if (pat_find(SIG_TEX_EXISTS, g_text.p, g_text.n, &ex) != 1) return "the texture check is not found";
    static const char *const forms[2] = { "48 81 C1 ?? ?? ?? ?? 45 33 C9 33 D2 E8", "48 8D 8B ?? ?? ?? ?? 45 33 C9 33 D2 E8" };
    uint32_t off[8]; int cnt[8], k = 0;
    for (int f = 0; f < 2; f++) {
        Pat p; pat_parse(&p, forms[f]);
        for (uint8_t *q = g_text.p; q + p.n + 4 <= g_text.p + g_text.n; q++) {
            if (q[0] != p.b[0] || !pat_at(&p, q) || rel32(q + 12, 5) != si) continue;
            uint32_t v = rd32(q + 3); int j;
            for (j = 0; j < k && off[j] != v; j++) ;
            if (j == k) { if (k == 8) return "the picture's image member is ambiguous"; off[k] = v; cnt[k++] = 0; }
            cnt[j]++;
        }
    }
    int best = -1, second = 0;
    for (int j = 0; j < k; j++) if (best < 0 || cnt[j] > cnt[best]) best = j;
    for (int j = 0; j < k; j++) if (j != best && cnt[j] > second) second = cnt[j];
    if (best < 0 || cnt[best] < 10 || second * 5 > cnt[best] || off[best] < 0x40 || off[best] > 0x800) return "the picture's image member is not found";
    O_PIC_IMG = off[best];
    g_pathAssign = (PathAssignFn)as; g_pathNorm = (PathFn)nr;
    g_setImage = (SetImageFn)si; g_pathDtor = (PathFn)dt; g_texExists = (TexExistsFn)ex;
    return NULL;
}
static const char *find_snd(void)
{
    uint8_t *pl = NULL, *f[5] = { 0 }; int sites = 0;
    g_sndCtor = g_sndFin = g_sndDtor = NULL; g_sndAssign = NULL; g_sndPlay = NULL;
    if (pat_find(SIG_SND_PLAY, g_text.p, g_text.n, &pl) != 1) return "the interface sound call is not recognised";
    for (int v = 0; v < 2; v++) {
        Pat p; pat_parse(&p, SIG_SND_SITE[v]);
        int at[5], k = 0;
        for (size_t i = 0; i < p.n && k < 5; i++) if (p.m[i] && p.b[i] == 0xE8 && (i + 1 == p.n || !p.m[i + 1])) at[k++] = (int)i;
        if (k != 5) return "bad site pattern";
        for (size_t i = 0; i + p.n + 4 <= g_text.n; i++) {
            if (g_text.p[i] != 0xE8 || !pat_at(&p, g_text.p + i)) continue;
            uint8_t *t[5];
            for (int j = 0; j < 5; j++) t[j] = rel32(g_text.p + i + at[j], 5);
            if (t[3] != pl) continue;
            if (!sites) memcpy(f, t, sizeof f);
            else for (int j = 0; j < 5; j++) if (t[j] != f[j]) return "the sound name helpers differ between call sites";
            sites++;
        }
    }
    if (sites < 2) return "fewer than two call sites build a sound name";
    if (!fn_is(f[0], SIG_SND_CTOR)) return "the sound name constructor is not recognised";
    for (int j = 1; j < 5; j++) if (!in_text(f[j]) || f[j] == f[0]) return "a sound name helper is outside the code";
    g_sndCtor = (SndObjFn)f[0]; g_sndAssign = (SndAssignFn)f[1]; g_sndFin = (SndObjFn)f[2]; g_sndPlay = (SndPlayFn)pl; g_sndDtor = (SndObjFn)f[4];
    return NULL;
}

/* ---- optional: ePicturebutton (the layout's <PictureButton>, e.g. the "+" tiles). Its click is the frame button's
   (vt[70] = Notify 7). Its pictures are layers by state: SetResource loads frame _00 into layer 0, _01 into 2, _02 into 1,
   _03 into 4 (disabled), _04 into 3, each only if the picture set has that frame; the state setter (vt[72]) shows the
   state's layer, or layer 2 (the hover picture) when the set has none. So a picture set without frame _03 must not be
   disabled: it would light up. NULL = found */
enum { SL_BTN_CLICK = 70, SL_PBTN_STATE = 72, SL_PBTN_RES = 73, PBTN_LAYER_DISABLED = 4 };
static const char SIG_PBTN_RES[]   = "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 8B B9 ?? ?? ?? ?? 4C 8B F1 48 81 C1 ?? ?? ?? ?? 48 8B DA E8";
static const char SIG_PBTN_STATE[] = "48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9 E8 ?? ?? ?? ?? 8B D7 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 48 8D 8B ?? ?? ?? ?? BA 02 00 00 00 0F 45 D7";
static const char SIG_HASLAYER[]   = "48 8B 41 20 48 8B 49 28 48 3B C1 74 ?? ?? ?? ?? 39 50 08 74 ?? 48 83 C0 28 48 3B C1 75 ?? 48 8B C1 48 3B C1 0F 95 C0 C3";
static const char *find_pbtn(void)
{
    O_PBTN_LAYERS = 0; g_okPbtnLayers = 0;
    if (!(V_PBTN = find_vtable_rtti(".?AVePicturebutton@@"))) return "the picture button class is not found";
    if (V_PBTN[SL_BTN_CLICK] != V_FBTN[SL_BTN_CLICK] || !fn_is(V_PBTN[SL_BTN_CLICK], "BA 07 00 00 00 E9")) { V_PBTN = NULL; return "the picture button's click is not the frame button's"; }
    if (V_PBTN[SL_ENCHANGED] != V_FBTN[SL_ENCHANGED]) { V_PBTN = NULL; return "the picture button's enable differs from the frame button's"; }
    uint8_t *res = (uint8_t *)V_PBTN[SL_PBTN_RES], *st = (uint8_t *)V_PBTN[SL_PBTN_STATE];
    if (!fn_is(res, SIG_PBTN_RES) || !fn_is(st, SIG_PBTN_STATE)) return "found; its picture layers are not recognised (a \"+\" picture is never disabled)";
    uint32_t lay = rd32(res + 33);
    if (rd32(st + 25) != lay || rd32(st + 39) != lay || lay < 0x100 || lay > 0x400 || !fn_is(rel32(st + 29, 5), SIG_HASLAYER))
        return "found; its picture layers are not recognised (a \"+\" picture is never disabled)";
    O_PBTN_LAYERS = lay; g_okPbtnLayers = 1;
    return NULL;
}

/* ---- 4. optional: the tooltip (hint) of a dialog, as GEM CampaignLink sets it; NULL = found */
static const char SIG_LOC_SET[]  =      /* the Location property: cmp both ints ; mov [dlg+loc],new ; jmp vt[moved] */
    "48 8B 0A 8B 81 ?? ?? 00 00 41 39 00 75 0C 8B 81 ?? ?? 00 00 41 39 40 04 74 11 49 8B 00 48 89 81 ?? ?? 00 00 48 8B 01 48 FF 60 ??";
static const char SIG_HINT_SET[] =      /* the Hint property: compare the new text with the string at dlg+hint */
    "48 8B D8 49 8D BE ?? ?? 00 00 48 8B D0 48 83 78 18 0F 76 03 48 8B 10 48 83 7F 18 0F 48 8B CF 76 03 48 8B 0F 4C 8B 47 10 48 8B 70 10";
static const char SIG_HINT_CB[]  = "49 8B 06 49 8B CE FF 90 ?? ?? 00 00";                  /* dlg->vt[hint changed]() */
static const char *find_hint(void)
{
    uint8_t *s = NULL; Pat p;
    int n = 0, slot = 0; uint32_t off = 0;
    O_DLG_LOC = O_DLG_HINT = 0; SL_HINTED = 0; g_okHint = 0;
    if (!g_pathAssign) return "the string assign is not known";
    if (pat_find(SIG_LOC_SET, g_text.p, g_text.n, &s) != 1) return "the location setter is not recognised";
    uint32_t x = rd32(s + 5);
    if (rd32(s + 16) != x + 4 || rd32(s + 32) != x || x <= O_DLG_FLAGS || x > 0x400) return "the location setter reads other fields";
    pat_parse(&p, SIG_HINT_SET);
    for (uint8_t *q = g_text.p; q + p.n + 0x90 <= g_text.p + g_text.n; q++) {
        if (q[0] != p.b[0] || !pat_at(&p, q)) continue;
        uint32_t o = rd32(q + 6);
        uint8_t *c = NULL;
        if (o < x + 0x10 || o > x + 0x30) continue;
        if (pat_find(SIG_HINT_CB, q, 0x90, &c) != 1) continue;
        uint32_t d = rd32(c + 8);
        if ((d & 7) || d > 0x200) continue;
        n++; off = o; slot = (int)(d / 8);
    }
    if (n != 1) return n ? "the hint setter is ambiguous" : "the hint setter is not recognised";
    O_DLG_LOC = x; O_DLG_HINT = off; SL_HINTED = slot; g_okHint = 1;
    return NULL;
}

/* ---------------------------------------------------------------- points (pure logic, also in the offline test) */
static int cap_pts(long long p)
{
    if (p < 0) p = 0;
    if (cfg_cap > 0 && p > cfg_cap) p = cfg_cap;
    return p > 100000000 ? 100000000 : (int)p;
}

/* the bank of the campaign on the page; persisted per save (see "the bank file") */
typedef struct {
    char name[128], army[16], enemy[16];
    int  games, won, bank;
    int  pending, pend_won, pend_men, pend_veh;                 /* booked at the save after a battle, paid on the page */
    int  last_men, last_veh, last_pts, last_paid;               /* the last battle paid out (log) */
} Bank;
static Bank g_bank;                                             /* live */
static int  g_cart[TR_N];                                       /* the order on the page, in steps */

static int cart_cost(const int *cart) { long long c = 0; for (int i = 0; i < TR_N; i++) c += (long long)cart[i] * cfg_cost[i]; return c > 1000000000 ? 1000000000 : (int)c; }
static int cart_left(void) { return g_bank.bank - cart_cost(g_cart); }
static void cart_take(int i) { if (i >= 0 && i < TR_N && g_cart[i] > 0) g_cart[i]--; }             /* "-": one step off a row */
static int can_add(int i) { return i >= 0 && i < TR_N && g_cart[i] < cfg_maxorder && cfg_cost[i] > 0 && cart_left() >= cfg_cost[i]; }

/* the battle: the statistics records of the players whose kills count and their counters, written by the statistics hook
   (simulation thread). g_men / g_veh: the kills of all of them together; g_pts: the points of this battle's kills, uncapped.
   0.3.0: one slot per player number (the record's +8), not one record: in co-op the partner's kills land in the partner's
   record, and 0.2.3 only read the local player's ("the game only rewards ... the host's performance", Gustavo, Dec 28). */
static volatile int32_t g_men, g_veh, g_gen, g_pts;
static int g_bat_gen = -1, g_bat_booked;                        /* the battle generation booked so far, its points booked */
typedef struct { void *rec; int32_t men, veh; } BatSlot;
static BatSlot g_slot[PL_SLOTS];                                /* by player number; rec NULL = not seen in this battle */
static volatile int g_bat_open;                                 /* a battle's events have been seen since the last page */
#ifndef KR_TEST
#define GEN_NEXT() InterlockedIncrement((volatile LONG *)&g_gen)
#else
#define GEN_NEXT() (g_gen++)
#endif
/* a new battle starts (or the last one is over): nothing counted yet */
static void battle_reset(void)
{
    memset(g_slot, 0, sizeof g_slot);
    g_pts = 0; g_men = 0; g_veh = 0; g_bat_open = 0;
    GEN_NEXT();
}
/* a destroy event reached player pl's record, whose kill counters read m0 / v0 before the engine's call. 1 = this is another
   battle than the slots know (the record is not the one the slot had, or its counters went back to zero): everything is
   reset first. A player seen for the first time in an open battle (a partner's first kill) only takes a slot. */
static void *g_lastGame;                                        /* the game object the last event belonged to */
static int battle_note(int pl, void *rec, int32_t m0, int32_t v0, void *game)
{
    BatSlot *s = &g_slot[pl];
    int fresh = (s->rec && (rec != s->rec || m0 < s->men || v0 < s->veh)) || (!s->rec && !g_bat_open) || game != g_lastGame;
    if (fresh) { battle_reset(); s = &g_slot[pl]; }
    g_bat_open = 1; g_lastGame = game;
    s->rec = rec; s->men = m0; s->veh = v0;
    return fresh;
}
/* ... and after the engine's call its counters read m1 / v1; the kill (if any) is worth pts. Returns the kills credited (0/1). */
static int battle_add(int pl, int32_t m1, int32_t v1, int pts)
{
    BatSlot *s = &g_slot[pl];
    int got = (m1 - s->men) + (v1 - s->veh);
    s->men = m1; s->veh = v1;
    int32_t men = 0, veh = 0;
    for (int i = 0; i < PL_SLOTS; i++) if (g_slot[i].rec) { men += g_slot[i].men; veh += g_slot[i].veh; }
    g_men = men; g_veh = veh;
    if (got > 0) {
        long long p = (long long)g_pts + (long long)pts * got;
        g_pts = p > 100000000 ? 100000000 : (int32_t)p;
    }
    return got > 0;
}

/* ---- the players whose kills count (0.3.0): the local player, and with CountCoop=1 every other HUMAN player on the local
   player's team (the same team id at +0x28: that is what the engine's SetupDiplomacy makes allies of). Bots on the team (the
   "Defender AI", GEM HiveSwarm's Hive Fleet, call-in bots) never count: their kills are not the players' work. Read from the
   game object's players vector; a game without a players table, or a local player not in it: the local player alone. */
typedef struct { uint32_t mask; int n; uint8_t num[PL_MAX]; char name[PL_MAX][24]; uint8_t human[PL_MAX], ally[PL_MAX]; int local_in; } Roster;
#ifndef KR_TEST
static int rd_ok(const void *p, size_t n)                       /* committed, readable memory */
{
    MEMORY_BASIC_INFORMATION mi;
    if (!p || !VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (const uint8_t *)p + n <= (const uint8_t *)mi.BaseAddress + mi.RegionSize;
}
#else
static int rd_ok(const void *p, size_t n) { (void)n; return p != NULL; }
#endif
static void pl_name(const uint8_t *rec, char *out, size_t cap)
{
    const MsString *s = (const MsString *)(rec + O_PL_NAME);
    out[0] = 0;
    if (!ms_ok(s, 64) || (s->cap > 15 && !rd_ok(s->u.ptr, s->size + 1))) return;
    snprintf(out, cap, "%s", ms_cstr(s));
}
static void roster_read(const uint8_t *game, int local, Roster *r)
{
    memset(r, 0, sizeof *r);
    r->mask = local >= 0 && local < PL_SLOTS ? 1u << local : 0;
    if (!game || !rd_ok(game, O_PL_END + 8)) return;
    uint8_t *const *beg = *(uint8_t *const *const *)(game + O_PL_BEG), *const *end = *(uint8_t *const *const *)(game + O_PL_END);
    if (!beg || end < beg || (size_t)(end - beg) > PL_MAX || !rd_ok(beg, (size_t)(end - beg) * sizeof *beg)) return;
    uint64_t myTeam = 0; int have = 0;
    for (uint8_t *const *p = beg; p < end; p++) {              /* the local player's team first */
        const uint8_t *q = *p;
        if (!rd_ok(q, O_PL_BOT + 1)) return;
        if (q[O_PL_NUM] == local) { myTeam = *(const uint64_t *)(q + O_PL_TEAM); have = 1; }
    }
    r->local_in = have;
    for (uint8_t *const *p = beg; p < end && r->n < PL_MAX; p++) {
        const uint8_t *q = *p; int i = r->n++;
        r->num[i] = q[O_PL_NUM]; r->human[i] = q[O_PL_BOT] == 0; r->ally[i] = have && *(const uint64_t *)(q + O_PL_TEAM) == myTeam;
        pl_name(q, r->name[i], sizeof r->name[i]);
        if (cfg_coop && have && r->human[i] && r->ally[i] && r->num[i] < PL_SLOTS) r->mask |= 1u << r->num[i];
    }
}
/* "counted: #2 guga (you), #4 penguin (co-op) | not counted: #1 AI Bot (enemy, bot), #3 Defender AI (ally, bot)" */
static void roster_text(const Roster *r, int local, char *out, size_t cap)
{
    size_t o = 0; int first;
    o += (size_t)snprintf(out + o, cap - o, "counted:");
    for (int pass = 0, n = 0; pass < 2; pass++) {
        first = 1;
        if (pass) { o += (size_t)snprintf(out + o, cap > o ? cap - o : 0, " | not counted:"); }
        for (int i = 0; i < r->n && o + 48 < cap; i++) {
            int in = r->num[i] < PL_SLOTS && ((r->mask >> r->num[i]) & 1);
            if (in != !pass) continue;
            o += (size_t)snprintf(out + o, cap - o, "%s #%d %s (%s%s)", first ? "" : ",", r->num[i], r->name[i][0] ? r->name[i] : "?",
                                  r->num[i] == local ? "you" : r->ally[i] ? "ally" : "enemy", r->num[i] == local ? "" : r->human[i] ? ", human" : ", bot");
            first = 0; n++;
        }
        if (first) o += (size_t)snprintf(out + o, cap > o ? cap - o : 0, " none");
        (void)n;
    }
    if (!r->local_in && o + 40 < cap) snprintf(out + o, cap - o, " | you (#%d) are not in the players table", local);
}

/* the save is written: the battle's points not booked yet become pending (paid when the page is built) */
static int book_battle(void)
{
    int gen = g_gen, men = g_men, veh = g_veh;
    if (gen != g_bat_gen) { g_bat_gen = gen; g_bat_booked = 0; }
    int pts = cap_pts(g_pts), d = pts - g_bat_booked;
    if (d <= 0) return 0;
    if (!g_bank.pending) { g_bank.pend_won = g_bank.won; g_bank.pend_men = 0; g_bank.pend_veh = 0; }
    g_bank.pending += d; g_bank.pend_men = men; g_bank.pend_veh = veh;
    g_bat_booked = pts;
    return d;
}
/* the page is built after a battle: pay what is pending; won = the session's won count went up */
static int pay_pending(int won_now)
{
    if (g_bank.pending <= 0) return 0;
    int won = won_now > g_bank.pend_won, pay = won || cfg_payloss;
    g_bank.last_men = g_bank.pend_men; g_bank.last_veh = g_bank.pend_veh; g_bank.last_pts = g_bank.pending; g_bank.last_paid = pay;
    if (pay) g_bank.bank += g_bank.pending;
    if (g_bank.bank > 100000000) g_bank.bank = 100000000;
    g_bank.pending = 0; g_bank.pend_men = g_bank.pend_veh = 0;
    return won ? 1 : 2;
}

/* ---- the bank file: text, one key per line */
static int nicmp(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
        if (x != y || !x) return x - y;
    }
    return 0;
}
/* a campaign's name as the bank knows it: lower case. The session has it as typed, the save's path as the engine wrote it
 * (lower case), and a file system does not tell the two apart. ASCII always; other letters too when the text is UTF-8. */
static void name_fold(char *s, size_t cap)
{
    int hi = 0;
    for (char *c = s; *c; c++) { if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32); hi |= *c & 0x80; }
#ifndef KR_TEST
    if (hi) {
        wchar_t w[136], l[136]; char u[512];
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, 136);
        if (n > 1 && LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, w, n, l, 136) == n) {
            int m = WideCharToMultiByte(CP_UTF8, 0, l, n, u, sizeof u, NULL, NULL);
            if (m > 1 && (size_t)m <= cap) memcpy(s, u, (size_t)m);
        }
    }
#else
    (void)hi; (void)cap;
#endif
}
static uint32_t fnv32(const char *s) { uint32_t h = 2166136261u; for (; *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; } return h; }
static void bank_format(const Bank *b, char *out, size_t cap)
{
    snprintf(out, cap, "GEM KillReward bank 1\nname=%s\narmy=%s\nenemy=%s\ngames=%d\nwon=%d\nbank=%d\npending=%d\npend_won=%d\n"
             "pend_men=%d\npend_veh=%d\nlast=%d %d %d %d\n", b->name, b->army, b->enemy, b->games, b->won, b->bank, b->pending,
             b->pend_won, b->pend_men, b->pend_veh, b->last_men, b->last_veh, b->last_pts, b->last_paid);
}
static int bank_parse(const char *text, Bank *b)
{
    memset(b, 0, sizeof *b);
    if (strncmp(text, "GEM KillReward bank 1\n", 22)) return 0;
    for (const char *l = text; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
        char key[16]; const char *eq = strchr(l, '='), *nl = strchr(l, '\n');
        if (!eq || (nl && eq > nl) || eq - l >= (int)sizeof key) continue;
        memcpy(key, l, (size_t)(eq - l)); key[eq - l] = 0;
        const char *v = eq + 1; size_t vn = nl ? (size_t)(nl - v) : strlen(v);
        if (vn && v[vn - 1] == '\r') vn--;
        char val[128]; if (vn >= sizeof val) vn = sizeof val - 1; memcpy(val, v, vn); val[vn] = 0;
        if (!strcmp(key, "name")) snprintf(b->name, sizeof b->name, "%.127s", val);
        else if (!strcmp(key, "army")) snprintf(b->army, sizeof b->army, "%.15s", val);
        else if (!strcmp(key, "enemy")) snprintf(b->enemy, sizeof b->enemy, "%.15s", val);
        else if (!strcmp(key, "games")) b->games = atoi(val);
        else if (!strcmp(key, "won")) b->won = atoi(val);
        else if (!strcmp(key, "bank")) b->bank = atoi(val);
        else if (!strcmp(key, "pending")) b->pending = atoi(val);
        else if (!strcmp(key, "pend_won")) b->pend_won = atoi(val);
        else if (!strcmp(key, "pend_men")) b->pend_men = atoi(val);
        else if (!strcmp(key, "pend_veh")) b->pend_veh = atoi(val);
        else if (!strcmp(key, "last")) sscanf(val, "%d %d %d %d", &b->last_men, &b->last_veh, &b->last_pts, &b->last_paid);
    }
    if (b->bank < 0) b->bank = 0;
    if (b->pending < 0) b->pending = 0;
    return b->name[0] != 0;
}
/* the file's name: <profile>_<name, letters and digits>_<hash of the name>.txt */
static void bank_file_name(const char *profile, const char *name, char *out, size_t cap)
{
    char s[48]; size_t n = 0;
    for (const char *c = name; *c && n < 40; c++) s[n++] = isalnum((unsigned char)*c) || *c == '-' ? *c : '_';
    s[n] = 0;
    snprintf(out, cap, "%s_%s_%08x.txt", profile[0] ? profile : "profile", s, (unsigned)fnv32(name));
}
/* "...\profiles\<id>\campaign\<name>.sav" (either slash, any case): 1 = a campaign save; name / profile in UTF-8 */
static int sav_path(const char *path, char *name, size_t ncap, char *profile, size_t pcap)
{
    size_t n = strlen(path);
    if (n < 5 || nicmp(path + n - 4, ".sav", 4)) return 0;
    const char *fn = path + n - 4;
    while (fn > path && fn[-1] != '\\' && fn[-1] != '/') fn--;
    if (fn - path < 10 || nicmp(fn - 9, "campaign", 8) || (fn[-1] != '\\' && fn[-1] != '/') || (fn[-10] != '\\' && fn[-10] != '/')) return 0;
    size_t len = (size_t)(path + n - 4 - fn);
    if (!len || len >= ncap) return 0;
    memcpy(name, fn, len); name[len] = 0;
    name_fold(name, ncap);
    profile[0] = 0;
    const char *pe = fn - 10, *ps = pe;                           /* the folder above campaign\ */
    while (ps > path && ps[-1] != '\\' && ps[-1] != '/') ps--;
    size_t pl = (size_t)(pe - ps);
    if (pl && pl < pcap) {
        size_t k = 0;
        for (size_t i = 0; i < pl; i++) profile[k++] = isalnum((unsigned char)ps[i]) ? ps[i] : '_';
        profile[k] = 0;
    }
    return 1;
}

/* the faction's name and the texts */
static const struct { const char *army, *name; } NAMES[] = {
    { "ig", "Requisition" }, { "sm", "Requisition" }, { "tg", "Skulls" }, { "csm", "Skulls" }, { "tyr", "Biomass" },
    { "ork", "WAAAGH!" }, { "sob", "Zeal" }, { "as", "Zeal" }, { "sisters", "Zeal" },
};
static const char *army_default_name(const char *army)
{
    for (size_t i = 0; i < sizeof NAMES / sizeof NAMES[0]; i++) if (!strcmp(NAMES[i].army, army)) return NAMES[i].name;
    return "Points";
}
/* "%1%" .. "%4%" in a text template */
static void fmtn(const char *tpl, const char *const *arg, int n, char *out, size_t cap)
{
    size_t k = 0;
    for (const char *t = tpl; *t && k + 1 < cap; ) {
        if (t[0] == '%' && t[1] >= '1' && t[1] < '1' + n && t[2] == '%') {
            for (const char *s = arg[t[1] - '1']; *s && k + 1 < cap; s++) out[k++] = *s;
            t += 3;
        } else out[k++] = *t++;
    }
    out[k] = 0;
}
static void fmt12(const char *tpl, const char *a, const char *b, char *out, size_t cap) { const char *v[2] = { a, b }; fmtn(tpl, v, 2, out, cap); }
/* a store row: one step's price while nothing is ordered, else what the order gives and costs */
static void row_text(const char *tpl0, const char *tpln, const char *label, int i, int steps, char *out, size_t cap)
{
    char a[16], b[16], c[16];
    int n = steps > 0 ? steps : 1;
    snprintf(a, sizeof a, "%d", n * cfg_step[i]); snprintf(b, sizeof b, "%d", n * cfg_cost[i]); snprintf(c, sizeof c, "%d", steps);
    const char *v[4] = { label, a, b, c };
    fmtn(steps > 0 ? tpln : tpl0, v, 4, out, cap);
}

/* the income lines of the tooltip, from the ini's table: infantry and plain vehicles, the class lines' range, the fauna
   sizes' range. base / cls / fauna are the (localized) templates, %1% and %2% their two numbers */
static void income_text(const char *base, const char *clsT, const char *faunaT, char *out, size_t cap)
{
    char a[16], b[16], line[200];
    const char *v[2] = { a, b };
    snprintf(a, sizeof a, "%d", cfg_human); snprintf(b, sizeof b, "%d", cfg_vehicle);
    fmtn(base, v, 2, out, cap);
    int lo = 0, hi = 0, flo = 0, fhi = 0;
    for (int c = 0; c < cfg_nclass; c++) { if (!c || cfg_class[c].pts < lo) lo = cfg_class[c].pts; if (cfg_class[c].pts > hi) hi = cfg_class[c].pts; }
    for (int i = 1; i < cfg_nfauna; i++)
        if (cfg_fauna[i] > cfg_fauna[0]) { if (!flo || cfg_fauna[i] < flo) flo = cfg_fauna[i]; if (cfg_fauna[i] > fhi) fhi = cfg_fauna[i]; }
    size_t k;
    if (cfg_nclass > 0) {
        snprintf(a, sizeof a, "%d", lo); snprintf(b, sizeof b, "%d", hi); fmtn(clsT, v, 2, line, sizeof line);
        k = strlen(out); snprintf(out + k, cap - k, "\n%s", line);
    }
    if (fhi) {
        snprintf(a, sizeof a, "%d", flo); snprintf(b, sizeof b, "%d", fhi); fmtn(faunaT, v, 2, line, sizeof line);
        k = strlen(out); snprintf(out + k, cap - k, "\n%s", line);
    }
}
/* the info button's tooltip, from the ini's numbers; tpl / paid / cap / trade are the (localized) templates, income the
   lines made by income_text, quote the faction's own line (gem_kr_quote_<army>; "" = none): the template's %3% */
static void info_text(const char *tpl, const char *name, const char *quote, const char *income, const char *paid, const char *capt,
                      const char *tradeTpl, const char *const *labels, char *out, size_t cap)
{
    char pay[256], tr[400], line[96], c[16], ql[340];
    snprintf(ql, sizeof ql, "%s%s", quote ? quote : "", quote && quote[0] ? "\n" : "");   /* the faction's line, with its line end; nothing without one */
    snprintf(c, sizeof c, "%d", cfg_cap);
    const char *cv[1] = { c };
    char capline[128] = ""; if (cfg_cap > 0) fmtn(capt, cv, 1, capline, sizeof capline);
    snprintf(pay, sizeof pay, "%s%s%s", paid, capline[0] ? " " : "", capline);
    tr[0] = 0;
    for (int i = 0; i < TR_N; i++) {
        row_text(tradeTpl, tradeTpl, labels[i], i, 0, line, sizeof line);
        size_t k = strlen(tr);
        snprintf(tr + k, sizeof tr - k, "%s%s", i ? "\n" : "", line);
    }
    const char *a[5] = { name, income, ql, pay, tr };
    fmtn(tpl, a, 5, out, cap);
}
#define INFO_TPL "%1% - kill rewards\n%3%\nEvery enemy your army kills in a conquest battle earns %1%, by what it was:\n%2%\n" \
                 "Your own and allied losses give nothing.\n%4%\n\nSpend them here: [+] adds one trade to your order, [-] takes one off, CONFIRM buys it, RESET clears it.\n%5%\n\n" \
                 "The points are kept with your campaign save, like everything else on this page."
#define INC_BASE  "infantry and small creatures +%1%; cars, guns and aircraft +%2%"
#define INC_CLASS "tanks, by weight: +%1% to +%2%"
#define INC_FAUNA "large creatures, by size: +%1% to +%2%"
#define INFO_PAID_ALL "They are added when you come back to this page after a battle, won or lost."
#define INFO_PAID_WON "They are added when you come back to this page after a battle you won."
#define INFO_CAP      "One battle gives at most %1%."

/* ---- strings of the campaign session (page+0x1D8) */
static void ses_str(const uint8_t *ses, uint32_t off, char *out, size_t cap, int lower)
{
    const MsString *s = (const MsString *)(ses + off);
    size_t n = s->size < cap - 1 ? s->size : cap - 1;
    memcpy(out, ms_cstr(s), n); out[n] = 0;
    if (lower) for (char *c = out; *c; c++) *c = (char)tolower((unsigned char)*c);
}
/* the campaign's name, folded like the name taken from its save's path */
static void ses_name(const uint8_t *ses, char *out, size_t cap) { ses_str(ses, S_NAME, out, cap, 0); name_fold(out, cap); }

#ifndef KR_TEST
/* ================================================================ the DLL */
static CRITICAL_SECTION g_cs;                                   /* g_bank, g_cart, the read marks, the bank file */
static wchar_t g_dataDir[520];                                  /* <launcher data>\killreward */
static char g_profile[64];                                      /* the profile folder of the last campaign save seen */
static char g_readName[128];                                    /* the last campaign save opened for reading */
static volatile LONG g_readSeq;
static LONG g_readSeen;
static int g_haveBank;                                          /* g_bank belongs to a campaign the page showed */
static struct { int games, won; float res[4]; int ok; } g_snap; /* the session as the page last showed it */

static int ses_ok(const uint8_t *ses)
{
    const MsString *nm = (const MsString *)(ses + S_NAME), *a = (const MsString *)(ses + S_ARMY + NAME_STR),
                   *e = (const MsString *)(ses + S_ENEMY + NAME_STR);
    if (!ms_ok(nm, 120) || !nm->size || !ms_ok(a, 15) || !a->size || !ms_ok(e, 15)) return 0;
    int g = I32(ses, S_GAMES), w = I32(ses, S_WON);
    if (g < 0 || g > 1000000 || w < 0 || w > g) return 0;
    const float *r = (const float *)(ses + S_RES);
    for (int i = 0; i < 4; i++) if (!(r[i] == r[i]) || r[i] < -1e6f || r[i] > 1e9f) return 0;
    return 1;
}
static int f2i(float f) { return f < 0 ? (int)(f - 0.5f) : (int)(f + 0.5f); }

/* ---- the bank file */
static int bank_path(const char *name, wchar_t *out, size_t cap)
{
    char fn[160]; wchar_t wfn[160];
    if (!g_dataDir[0] || !name[0]) return 0;
    bank_file_name(g_profile, name, fn, sizeof fn);
    if (!MultiByteToWideChar(CP_UTF8, 0, fn, -1, wfn, 160)) return 0;
    _snwprintf(out, cap, L"%ls\\%ls", g_dataDir, wfn); out[cap - 1] = 0;
    return 1;
}
static int bank_save(const Bank *b)
{
    wchar_t p[600], tmp[610]; char text[1024];
    if (!bank_path(b->name, p, 600)) return 0;
    CreateDirectoryW(g_dataDir, NULL);
    _snwprintf(tmp, 610, L"%ls.tmp", p); tmp[609] = 0;
    bank_format(b, text, sizeof text);
    FILE *f = _wfopen(tmp, L"wb");
    if (!f) return 0;
    int ok = fwrite(text, 1, strlen(text), f) == strlen(text);
    ok &= fclose(f) == 0;
    return ok && MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING);
}
static int bank_load(const char *name, Bank *b)
{
    wchar_t p[600]; char text[1100];
    if (!bank_path(name, p, 600)) return 0;
    FILE *f = _wfopen(p, L"rb");
    if (!f) return 0;
    size_t n = fread(text, 1, sizeof text - 1, f); fclose(f);
    text[n] = 0;
    if (!bank_parse(text, b)) return 0;
    name_fold(b->name, sizeof b->name);
    return !strcmp(b->name, name);
}

/* ---- statistics hook (simulation thread): every destroy event the engine hands to the user's record.
   The engine decides whose kill it is (the record's kill counters go up across its own call); we add what the dead unit
   is worth. The unit is read before the call: GEM Fauna, which we wrap, swaps a stand-in unit in during it. */
static CasFn o_cas;
static volatile LONG g_klog, g_nolog;
static Roster g_roster;                                         /* the players of the running battle, as last read (simulation thread) */
static void *g_rosterGame; static const void *g_rosterBeg, *g_rosterEnd; static ULONGLONG g_rosterTick;
static volatile LONG g_lastEvtTick;                             /* GetTickCount of the last destroy event (the page's reset keeps off a running battle) */
/* the players counted, re-read when the game object or its players vector changed, else at most once a second */
static const Roster *roster_now(void *game, int local)
{
    const void *beg = NULL, *end = NULL;
    if (game && rd_ok(game, O_PL_END + 8)) { beg = *(void **)((uint8_t *)game + O_PL_BEG); end = *(void **)((uint8_t *)game + O_PL_END); }
    ULONGLONG now = GetTickCount64();
    if (game == g_rosterGame && beg == g_rosterBeg && end == g_rosterEnd && g_rosterTick && now - g_rosterTick < 1000) return &g_roster;
    roster_read(game, local, &g_roster);
    g_rosterGame = game; g_rosterBeg = beg; g_rosterEnd = end; g_rosterTick = now ? now : 1;
    return &g_roster;
}
static uint8_t hk_cas(void *rec, void *evt)
{
    if (!rec || !evt || !g_local || *(const uint32_t *)evt != CAS_DESTROY) return o_cas(rec, evt);
    int local = *g_local, pl = ((const uint8_t *)rec)[O_REC_PLAYER];
    void *game = g_gameslot ? *g_gameslot : NULL;
    const Roster *ro = (pl == local && !cfg_coop) ? NULL : roster_now(game, local);
    int counted = pl < PL_SLOTS && (pl == local || (ro && ((ro->mask >> pl) & 1)));
    if (!counted) {
        if (cfg_logkills > 0 && g_nolog < 5 && ro) {             /* the first few kills of others: whose they were */
            const uint8_t *u = *(const uint8_t *const *)((const uint8_t *)evt + 0x10);
            int32_t m0 = I32(rec, BLK_MAN), v0 = I32(rec, BLK_VEH);
            uint8_t r = o_cas(rec, evt);
            if (I32(rec, BLK_MAN) + I32(rec, BLK_VEH) > m0 + v0 && InterlockedIncrement(&g_nolog) <= 5) {
                KillInfo k; kill_classify(u, &k);
                int i = 0; while (i < ro->n && ro->num[i] != pl) i++;
                logf_("kill not counted: by player #%d %s (%s): %s +%d | props: %s", pl, i < ro->n && ro->name[i][0] ? ro->name[i] : "?",
                      i >= ro->n ? "not in the players table" : !ro->ally[i] ? "enemy" : !ro->human[i] ? "a bot on your team" : "co-op partner, CountCoop=0",
                      (k.cls & 8) ? "vehicle class" : (k.cls & 4) ? "infantry" : "other", k.pts, k.props);
            }
            return r;
        }
        return o_cas(rec, evt);
    }
    const uint8_t *u = *(const uint8_t *const *)((const uint8_t *)evt + 0x10);
    KillInfo k; kill_classify(u, &k);
    int32_t m0 = I32(rec, BLK_MAN), v0 = I32(rec, BLK_VEH);
    InterlockedExchange(&g_lastEvtTick, (LONG)GetTickCount());
    if (battle_note(pl, rec, m0, v0, game)) {                   /* a new battle */
        g_klog = 0; g_nolog = 0;
        if (cfg_logkills > 0) {
            char t[900];
            if (ro) { roster_text(ro, local, t, sizeof t); logf_("battle: %s", t); }
            else logf_("battle: only your own kills count (CountCoop=0)");
        }
    }
    uint8_t r = o_cas(rec, evt);
    int32_t m1 = I32(rec, BLK_MAN), v1 = I32(rec, BLK_VEH);
    int got = battle_add(pl, m1, v1, k.pts);                    /* 1 = credited to that player as a kill of an enemy */
    const char *cls = (k.cls & 8) ? "vehicle class" : (k.cls & 4) ? "infantry" : "other";
    if (got) {
        if (cfg_logkills > 0 && InterlockedIncrement(&g_klog) <= cfg_logkills) {
            char who[40] = "you";
            if (pl != local && ro) { int i = 0; while (i < ro->n && ro->num[i] != pl) i++; snprintf(who, sizeof who, "#%d %s (co-op)", pl, i < ro->n && ro->name[i][0] ? ro->name[i] : "?"); }
            logf_("kill by %s: %s, +%d (%s) | props: %s | this battle: %d points from %d infantry + %d vehicle-class kills",
                  who, cls, k.pts, k.why, k.props, (int)g_pts, (int)g_men, (int)g_veh);
        }
    } else if (cfg_logkills > 0 && InterlockedIncrement(&g_nolog) <= 5)
        logf_("death not credited to %s (a loss, a bot's kill, or no killer): %s | props: %s", pl == local ? "you" : "your team", cls, k.props);
    return r;
}

/* the campaign page is shown (between battles, after the save that booked the last one): the battle's slots are over. A page
   while destroy events still come in (not expected) keeps them, and the hook's own rules tell the next battle apart. */
static void battle_close(void)
{
    if (!g_bat_open) return;
    DWORD ago = GetTickCount() - (DWORD)g_lastEvtTick;
    if (ago < 3000) { logf_("battle counters kept at the page: a destroy event came %u ms ago", (unsigned)ago); return; }
    logf_("battle over at the page: %d points from %d infantry + %d vehicle-class kills by your team", (int)g_pts, (int)g_men, (int)g_veh);
    battle_reset();
}

/* ---- CreateFileW in the exe's import table: the campaign save written / read */
typedef HANDLE (WINAPI *CreateFileWFn)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static CreateFileWFn o_createFileW;
static void **g_iatSlot;
static void on_save_file(LPCWSTR path, int write)
{
    char u8[1024], name[128], prof[64];
    if (!WideCharToMultiByte(CP_UTF8, 0, path, -1, u8, sizeof u8, NULL, NULL)) return;
    if (!sav_path(u8, name, sizeof name, prof, sizeof prof)) return;
    EnterCriticalSection(&g_cs);
    if (prof[0]) snprintf(g_profile, sizeof g_profile, "%s", prof);
    if (!write) {
        snprintf(g_readName, sizeof g_readName, "%s", name);
        InterlockedIncrement(&g_readSeq);
    } else if (!g_haveBank || strcmp(g_bank.name, name)) {
        static int n;
        if (n++ < 20) logf_("save written: \"%s\" - not the campaign the page showed last (\"%s\"): no bank file for it", name, g_haveBank ? g_bank.name : "none");
    } else {
        g_readSeen = g_readSeq;                                         /* a read before this write was not the load the next page shows */
        int d = book_battle();
        int ok = bank_save(&g_bank);
        logf_("save written: \"%s\"%s | bank %d, pending %d%s", name,
              d ? "" : " (no new battle points)", g_bank.bank, g_bank.pending, ok ? "" : " | the bank file could NOT be written");
        if (d) logf_("battle points booked: %d (%d infantry + %d vehicle-class kills so far%s), paid when the campaign page opens",
                     d, g_bank.pend_men, g_bank.pend_veh, cfg_cap > 0 ? "; MaxPerBattle applies" : "");
    }
    LeaveCriticalSection(&g_cs);
}
static HANDLE WINAPI hk_createFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tpl)
{
    HANDLE h = o_createFileW(path, access, share, sa, disp, flags, tpl);
    if (path && h != INVALID_HANDLE_VALUE) {
        size_t n = wcslen(path);
        if (n > 13 && (path[n - 4] == L'.') && (path[n - 3] | 0x20) == L's' && (path[n - 2] | 0x20) == L'a' && (path[n - 1] | 0x20) == L'v') {
            int write = (access & (GENERIC_WRITE | FILE_WRITE_DATA)) != 0 && (disp == CREATE_ALWAYS || disp == TRUNCATE_EXISTING || disp == OPEN_ALWAYS || disp == CREATE_NEW);
            int read = !write && (access & (GENERIC_READ | FILE_READ_DATA)) != 0;
            if (write || read) on_save_file(path, write);
        }
    }
    return h;
}
static void **iat_find(HMODULE m, const char *dll, const char *fn)
{
    uint8_t *b = (uint8_t *)m;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return NULL;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dir.VirtualAddress); d->Name; d++) {
        if (_stricmp((const char *)(b + d->Name), dll) || !d->OriginalFirstThunk) continue;
        uint64_t *names = (uint64_t *)(b + d->OriginalFirstThunk);
        void **iat = (void **)(b + d->FirstThunk);
        for (int i = 0; names[i]; i++)
            if (!(names[i] & IMAGE_ORDINAL_FLAG64) && !strcmp((const char *)(b + (uint32_t)names[i] + 2), fn)) return iat + i;
    }
    return NULL;
}

/* ---- dialogs */
static uint8_t *ui_child(void *dlg, const char *name) { MsString s; ms_set(&s, name); return (uint8_t *)g_findChild(dlg, &s); }
static void ui_set_text(uint8_t *d, const char *text)
{
    SetTextFn f = VT(d) == V_STEXT ? g_setTextS : VT(d) == V_FBTN ? g_setTextB : NULL;
    if (!f) return;
    const MsString *cur = (const MsString *)(d + O_DLG_TEXT);
    if (ms_ok(cur, 4096) && cur->size == strlen(text) && !memcmp(ms_cstr(cur), text, cur->size)) return;   /* unchanged: no relayout */
    MsString s; ms_set(&s, text);
    f(d, &s);
}
static void ui_enable(uint8_t *d, int on)
{
    if (!g_okEnable || ((U32(d, O_DLG_FLAGS) >> 2) & 1u) == (uint32_t)(on != 0)) return;
    U32(d, O_DLG_FLAGS) = (U32(d, O_DLG_FLAGS) & ~4u) | (on ? 4u : 0u);
    ((ThisFn)VT(d)[SL_ENCHANGED])(d);
}
static void ui_hint(uint8_t *d, const char *text)
{
    if (!g_okHint) return;
    MsString *cur = (MsString *)(d + O_DLG_HINT);
    if (!ms_ok(cur, 8192)) return;
    size_t n = strlen(text);
    if (cur->size == n && !memcmp(ms_cstr(cur), text, n)) return;
    g_pathAssign(cur, text, n);
    ((ThisFn)VT(d)[SL_HINTED])(d);
}
static int ui_mapped(uint8_t *btn, void *view, uint32_t code)
{
    uint8_t *head = PTR(btn, O_DLG_NOTIFY);
    if (!head) return 0;
    int n = 0;
    for (uint8_t *node = PTR(head, 0); node && node != head && n < 256; node = PTR(node, 0), n++) {
        void *dst = PTR(node, 0x20);
        if ((!dst || dst == view) && *(int64_t *)(node + 0x10) == NOTIFY_ON_CLICK && U32(node, 0x18) == code) return 1;
    }
    return 0;
}
/* localized text of main_menu2/dynamic_campaign/gem_kr_<key>, else the English one given */
static void L(const char *key, const char *fallback, char *out, size_t cap)
{
    char k[96]; const char *t = fallback;
    snprintf(k, sizeof k, "main_menu2/dynamic_campaign/gem_kr_%s", key);
    if (g_locEntry) {
        void *e = g_locEntry(k);
        const MsString *s = e ? g_locText(e) : NULL;
        if (s && ms_ok(s, 2000) && s->size && strcmp(ms_cstr(s), k)) t = ms_cstr(s);
    }
    size_t n = 0;                                                       /* a written "\n" is a line break too */
    for (const char *c = t; *c && n + 1 < cap; c++) {
        if (c[0] == '\\' && c[1] == 'n') { out[n++] = '\n'; c++; }
        else if (c[0] == '\\' && c[1] == '"') { out[n++] = '"'; c++; }       /* 0.2.3: and a written \" a quotation mark */
        else out[n++] = *c;
    }
    out[n] = 0;
}
static int tex_exists(const char *path)
{
    if (!g_texExists) return 0;
    GPath p; memset(&p, 0, sizeof p); p.s.cap = 15;
    g_pathAssign(&p, path, strlen(path)); g_pathNorm(&p);
    int r = g_texExists(&p, NULL, NULL) != 0;
    g_pathDtor(&p);
    return r;
}
static void pic_set(uint8_t *d, const char *path)
{
    GPath p; memset(&p, 0, sizeof p); p.s.cap = 15;
    g_pathAssign(&p, path, strlen(path)); g_pathNorm(&p);
    g_setImage(d + O_PIC_IMG, 0, &p, 0);
    g_pathDtor(&p);
}
static int snd_play(const char *name)
{
    if (!g_sndPlay || !name || !*name) return -2;
    __attribute__((aligned(16))) uint8_t nm[0x40], out[0x40];
    memset(nm, 0, sizeof nm); memset(out, 0xFF, sizeof out);
    g_sndCtor(nm); g_sndAssign(nm, name, strlen(name)); g_sndFin(nm);
    g_sndPlay(out, nm);
    g_sndDtor(nm);
    int h; memcpy(&h, out, 4);
    return h;
}
/* the order is bought: gui/kr/confirm_<army>_<n>, else GEM CampaignLink's gui/cl/confirm_<army>_<n>, else gui/kr/confirm_fx_1 */
static void snd_confirm(const char *army)
{
    char a[64], b[64]; int n = cfg_voices > 0 ? 1 + (int)(GetTickCount() % (DWORD)cfg_voices) : 0, h = -2, hb = -2;
    if (n) { snprintf(a, sizeof a, "gui/kr/confirm_%s_%d", army, n); h = snd_play(a); }
    if (h == -1 || !n) { snprintf(b, sizeof b, "gui/cl/confirm_%s_%d", army, n ? n : 1); hb = snd_play(b); }
    if (h == -1 && hb == -1) snd_play("gui/kr/confirm_fx_1");
    static int logged;
    if (logged++ < 6) logf_("store sound: %s -> %d%s%s", n ? a : "(no voice)", h, hb != -2 ? " | " : "", hb != -2 ? b : "");
}

/* 1 = frame button, 2 = picture button */
static int btn_kind(const uint8_t *b) { return !b ? 0 : VT(b) == V_FBTN ? 1 : V_PBTN && VT(b) == V_PBTN ? 2 : 0; }
static void btn_map(void *view, uint8_t *b, uint32_t code)
{
    int k = btn_kind(b);
    if (!k || ui_mapped(b, view, code)) return;
    if (k == 1) b[O_BTN_FRAME] |= 1;                                    /* the engine does this for its frame buttons only */
    g_notifyMap(b, view, NOTIFY_ON_CLICK, (int)code);
}
/* does this picture button have a picture for "disabled" (frame _03 of its set)? */
static int pbtn_has_disabled(const uint8_t *b)
{
    if (!g_okPbtnLayers) return 0;
    const uint8_t *lay = b + O_PBTN_LAYERS, *p = PTR(lay, 0x20), *e = PTR(lay, 0x28);
    if (!p || !e || e < p || (size_t)(e - p) > 0x28 * 16) return 0;
    for (; p < e; p += 0x28) if (U32(p, 8) == PBTN_LAYER_DISABLED) return 1;
    return 0;
}
/* a button on or off; a picture button without a "disabled" picture stays on (off, the engine shows its hover picture) */
static void btn_enable(uint8_t *b, int on)
{
    if (btn_kind(b) == 2 && !pbtn_has_disabled(b)) on = 1;
    ui_enable(b, on);
}

/* ---- the store on the campaign page */
static const char *const W_ADD[TR_N] = { "kr_add_ammo", "kr_add_mp", "kr_add_rp" };
static const char *const W_SUB[TR_N] = { "kr_sub_ammo", "kr_sub_mp", "kr_sub_rp" };
static const char *const W_ROW[TR_N] = { "kr_row_ammo", "kr_row_mp", "kr_row_rp" };
static void *g_synced;                                          /* the page whose campaign was looked at (identity only) */
static int g_inUpdate, g_logoLogged;
static char g_logoArmy[16];
static void *g_logoPage;

static void store_fill(uint8_t *view)
{
    uint8_t *ses = view + O_VIEW_SES, *d;
    int cart[TR_N], bank, adds[TR_N];
    EnterCriticalSection(&g_cs);
    int ok = ses_ok(ses) && g_haveBank && g_synced == view;
    memcpy(cart, g_cart, sizeof cart); bank = g_bank.bank;
    for (int i = 0; i < TR_N; i++) adds[i] = can_add(i);
    LeaveCriticalSection(&g_cs);
    int cost = cart_cost(cart), left = bank - cost;
    char army[16] = "", word[96], tpl[96], num[32], line[160];
    if (ok) ses_str(ses, S_ARMY + NAME_STR, army, sizeof army, 1);
    /* the logo: /interface/pages/main/dynamic_campaign/kc_<army>, set once per page and army */
    if ((d = ui_child(view, "kr_logo")) && VT(d) == V_PIC && g_setImage && army[0] && (d != g_logoPage || strcmp(g_logoArmy, army))) {
        char path[128]; snprintf(path, sizeof path, "/interface/pages/main/dynamic_campaign/kc_%s", army);
        int have = tex_exists(path);
        if (have) pic_set(d, path);
        if (g_logoLogged++ < 8) logf_("store: logo %s %s", path, have ? "shown" : "NOT found (.tga / .dds): the layout's own picture stays");
        snprintf(g_logoArmy, sizeof g_logoArmy, "%s", army); g_logoPage = d;
    }
    static const char *const LBL[TR_N] = { "Ammo", "Manpower", "Research" }, *const LKEY[TR_N] = { "ammo", "manpower", "research" };
    static const char *const W_AMT[TR_N] = { "kr_amt_ammo", "kr_amt_mp", "kr_amt_rp" }, *const W_COST[TR_N] = { "kr_cost_ammo", "kr_cost_mp", "kr_cost_rp" };
    char name[96], key[40];
    snprintf(key, sizeof key, "name_%s", army[0] ? army : "none");
    L(key, army_default_name(army), name, sizeof name);
    /* the title (0.1.3): the faction's name for its points; then kr_points is the number alone */
    uint8_t *title = ui_child(view, "kr_title");
    if (title) ui_set_text(title, name);
    /* points: "<left>", with an order "<left> (-<cost>)"; without a title "<name>: <left>" */
    if ((d = ui_child(view, "kr_points"))) {
        snprintf(num, sizeof num, ok ? (cost ? "%d (-%d)" : "%d") : "-", ok ? left : 0, cost);
        if (title) L("points_num", "%2%", tpl, sizeof tpl); else L("points", "%1%: %2%", tpl, sizeof tpl);
        fmt12(tpl, name, num, line, sizeof line);
        ui_set_text(d, line);
    }
    for (int i = 0; i < TR_N; i++) {
        uint8_t *amt = ui_child(view, W_AMT[i]), *cst = ui_child(view, W_COST[i]);
        L(LKEY[i], LBL[i], word, sizeof word);
        if ((d = ui_child(view, W_ROW[i]))) {
            char tpln[96];
            if (amt || cst) {                                           /* 0.1.3: the row in columns: name | amount | cost */
                L("col_name", "%1%", tpl, sizeof tpl);
                L("col_name_order", "%1% x%4%", tpln, sizeof tpln);
            } else {
                L("row_price", "%1% +%2% for %3% pts", tpl, sizeof tpl);
                L("row_order", "%1% +%2% for %3% pts (x%4%)", tpln, sizeof tpln);
            }
            row_text(tpl, tpln, word, i, cart[i], line, sizeof line);
            ui_set_text(d, line);
        }
        if (amt) { L("col_amount", "+%2%", tpl, sizeof tpl); row_text(tpl, tpl, word, i, cart[i], line, sizeof line); ui_set_text(amt, line); }
        if (cst) { L("col_cost", "%3% pts", tpl, sizeof tpl); row_text(tpl, tpl, word, i, cart[i], line, sizeof line); ui_set_text(cst, line); }
        if ((d = ui_child(view, W_ADD[i]))) btn_enable(d, ok && adds[i]);
        if ((d = ui_child(view, W_SUB[i]))) btn_enable(d, ok && cart[i] > 0);
    }
    if ((d = ui_child(view, "kr_confirm"))) {
        L("confirm", "CONFIRM", word, sizeof word);
        ui_set_text(d, word);
        btn_enable(d, ok && cost > 0 && left >= 0);
    }
    if ((d = ui_child(view, "kr_reset"))) {                             /* 0.2.1: clears the order */
        L("reset", "RESET", word, sizeof word);
        ui_set_text(d, word);
        btn_enable(d, ok && cost > 0);
    }
    if ((d = ui_child(view, "kr_info"))) {                              /* the "?" in the corner: its tooltip */
        char info[2000], itpl[700], paid[200], capt[120], ttpl[96], lb[TR_N][48], inc[480], t1[160], t2[160], t3[160], quote[320] = "", qk[40];
        const char *labels[TR_N];
        if (army[0]) { snprintf(qk, sizeof qk, "quote_%s", army); L(qk, "", quote, sizeof quote); }   /* 0.2.3: the faction's own line */
        L("info", INFO_TPL, itpl, sizeof itpl);
        L("inc_base", INC_BASE, t1, sizeof t1); L("inc_class", INC_CLASS, t2, sizeof t2); L("inc_fauna", INC_FAUNA, t3, sizeof t3);
        income_text(t1, t2, t3, inc, sizeof inc);
        L(cfg_payloss ? "info_paid_all" : "info_paid_won", cfg_payloss ? INFO_PAID_ALL : INFO_PAID_WON, paid, sizeof paid);
        L("info_cap", INFO_CAP, capt, sizeof capt);
        L("row_price", "%1% +%2% for %3% pts", ttpl, sizeof ttpl);
        for (int i = 0; i < TR_N; i++) { L(LKEY[i], LBL[i], lb[i], sizeof lb[i]); labels[i] = lb[i]; }
        info_text(itpl, name, quote, inc, paid, capt, ttpl, labels, info, sizeof info);
        ui_hint(d, info);
    }
}
static void snap_take(const uint8_t *ses)
{
    g_snap.games = I32(ses, S_GAMES); g_snap.won = I32(ses, S_WON);
    memcpy(g_snap.res, ses + S_RES, sizeof g_snap.res); g_snap.ok = 1;
}
static int snap_differs(const uint8_t *ses)
{
    return !g_snap.ok || g_snap.games != I32(ses, S_GAMES) || g_snap.won != I32(ses, S_WON) || memcmp(g_snap.res, ses + S_RES, sizeof g_snap.res);
}
/* once per page, as soon as its session reads right: whose campaign is it, pay pending battle points */
static void store_sync(uint8_t *view)
{
    uint8_t *ses = view + O_VIEW_SES;
    if (g_synced == view || !ses_ok(ses)) return;
    char name[128], army[16], enemy[16];
    ses_name(ses, name, sizeof name); ses_str(ses, S_ARMY + NAME_STR, army, sizeof army, 1); ses_str(ses, S_ENEMY + NAME_STR, enemy, sizeof enemy, 1);
    int games = I32(ses, S_GAMES), won = I32(ses, S_WON);
    EnterCriticalSection(&g_cs);
    {   /* 0.3.1: this campaign's Resources setting picks the prices */
        int res = I32(ses, S_ECON), ch = econ_apply(res);
        if (ch) memset(g_cart, 0, sizeof g_cart);
        if (ch || res != g_econ)
            logf_("prices: campaign Resources setting %d = %s%s: ammo +%d for %d, manpower +%d for %d, research +%d for %d", res,
                  res >= 0 && res < KR_ECON ? ECON_NAME[res] : "not one of 0..3", cfg_econ && res >= 0 && res < KR_ECON ? "" : " -> the ini's plain prices",
                  cfg_step[0], cfg_cost[0], cfg_step[1], cfg_cost[1], cfg_step[2], cfg_cost[2]);
        g_econ = res;
    }
    LONG seq = g_readSeq;
    int readHit = seq != g_readSeen && !strcmp(g_readName, name);
    g_readSeen = seq;
    Bank f;
    if (!g_haveBank || strcmp(g_bank.name, name)) {                   /* another campaign: loaded, or new */
        int have = bank_load(name, &f) && !strcmp(f.army, army) && !strcmp(f.enemy, enemy) && (readHit || (f.games == games && f.won == won));
        if (have) { g_bank = f; logf_("campaign \"%s\" (%s vs %s, %d played, %d won): bank %d, pending %d - from the file saved with it", name, army, enemy, games, won, f.bank, f.pending); }
        else {
            memset(&g_bank, 0, sizeof g_bank);
            snprintf(g_bank.name, sizeof g_bank.name, "%s", name);
            logf_("campaign \"%s\" (%s vs %s, %d played, %d won): bank 0 (%s)", name, army, enemy, games, won,
                  readHit ? "loaded, but no bank file was saved with it" : "a new campaign, or none saved with this name");
        }
        g_bat_gen = g_gen; g_bat_booked = cap_pts(g_pts);       /* battle counters seen so far belong to no save of it */
    } else if (readHit && snap_differs(ses)) {                        /* the same campaign loaded again: the bank saved with it */
        if (bank_load(name, &f) && !strcmp(f.army, army) && !strcmp(f.enemy, enemy)) {
            logf_("campaign \"%s\" loaded again (%d played, %d won): bank %d -> %d (the one saved with it), pending %d", name, games, won, g_bank.bank, f.bank, f.pending);
            g_bank = f;
        } else logf_("campaign \"%s\" loaded again: no bank file saved with it - bank %d kept", name, g_bank.bank);
        g_bat_gen = g_gen; g_bat_booked = cap_pts(g_pts);
    }
    g_haveBank = 1;
    snprintf(g_bank.army, sizeof g_bank.army, "%s", army); snprintf(g_bank.enemy, sizeof g_bank.enemy, "%s", enemy);
    int pend = g_bank.pending, pr = pay_pending(won);
    if (pr) logf_("battle paid out: infantry %d, vehicles %d -> %d points %s | bank %d (written with the next save)", g_bank.last_men, g_bank.last_veh, pend,
                  pr == 1 ? "(won)" : g_bank.last_paid ? "(lost, PayOnLoss=1)" : "NOT paid (lost, PayOnLoss=0)", g_bank.bank);
    g_bank.games = games; g_bank.won = won;
    memset(g_cart, 0, sizeof g_cart);
    g_synced = view;
    snap_take(ses);
    battle_close();
    LeaveCriticalSection(&g_cs);
}
/* the page is built: map the store's buttons to our notification codes */
static void store_bind(uint8_t *view)
{
    for (int i = 0; i < TR_N; i++) {
        btn_map(view, ui_child(view, W_ADD[i]), KR_CODE_ADD + i);
        btn_map(view, ui_child(view, W_SUB[i]), KR_CODE_SUB + i);
        btn_map(view, ui_child(view, W_ROW[i]), KR_CODE_CLEAR + i);        /* a 0.1.1 layout: the row is a button that clears it */
    }
    uint8_t *c = ui_child(view, "kr_confirm");
    btn_map(view, c, KR_CODE_OK);
    btn_map(view, ui_child(view, "kr_reset"), KR_CODE_RESET);
    static int nowidgets;
    if (!ui_child(view, "kr_points") && !c && nowidgets++ < 3) logf_("store: the campaign page has no kr_points / kr_confirm - install mod_side\\DynamicCampaignOverview.xml");
    g_synced = NULL;                                                    /* a new page: look at its campaign again */
}
static void store_buy(uint8_t *view)
{
    uint8_t *ses = view + O_VIEW_SES;
    if (!ses_ok(ses) || !g_haveBank || g_synced != view) return;
    char name[128], army[16]; ses_name(ses, name, sizeof name);
    EnterCriticalSection(&g_cs);
    int cost = cart_cost(g_cart);
    if (!cost || cost > g_bank.bank || strcmp(name, g_bank.name)) { LeaveCriticalSection(&g_cs); return; }
    float *r = (float *)(view + O_VIEW_RES), before[4];
    memcpy(before, r, sizeof before);
    for (int i = 0; i < TR_N; i++) r[TR_RES[i]] += (float)(g_cart[i] * cfg_step[i]);
    g_bank.bank -= cost;
    logf_("store: bought ammo +%d, manpower +%d, research +%d for %d points | bank %d (written with the next save) | mp %d -> %d, ap %d -> %d, rp %d -> %d",
          g_cart[TR_AMMO] * cfg_step[TR_AMMO], g_cart[TR_MP] * cfg_step[TR_MP], g_cart[TR_RP] * cfg_step[TR_RP], cost, g_bank.bank,
          f2i(before[0]), f2i(r[0]), f2i(before[2]), f2i(r[2]), f2i(before[3]), f2i(r[3]));
    memset(g_cart, 0, sizeof g_cart);
    snap_take(ses);
    snprintf(army, sizeof army, "%s", g_bank.army);
    LeaveCriticalSection(&g_cs);
    snd_confirm(army);
}

static AnyFn o_bind, o_update, o_notify;
static void *hk_bind(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_bind(view, a2, a3, a4);
    if (cfg_enabled && view && VT(view) == V_VIEW) { store_bind((uint8_t *)view); store_sync((uint8_t *)view); store_fill((uint8_t *)view); }
    return r;
}
static void *hk_update(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_update(view, a2, a3, a4);
    if (!cfg_enabled || !view || VT(view) != V_VIEW || g_inUpdate) return r;
    uint8_t *ses = (uint8_t *)view + O_VIEW_SES;
    store_sync((uint8_t *)view);
    if (g_synced == view && ses_ok(ses)) {
        char name[128]; ses_name(ses, name, sizeof name);
        EnterCriticalSection(&g_cs);
        if (strcmp(name, g_bank.name)) {                                /* saved under another name on this page: the bank goes with it */
            logf_("campaign \"%s\" is now \"%s\": the bank (%d) goes with the new name", g_bank.name, name, g_bank.bank);
            snprintf(g_bank.name, sizeof g_bank.name, "%s", name);
        }
        snap_take(ses);
        LeaveCriticalSection(&g_cs);
    }
    store_fill((uint8_t *)view);
    return r;
}
static void *hk_notify(void *view, void *ev, void *a3, void *a4)
{
    uint32_t id = ev ? U32(ev, EV_ID) : 0;
    if (!cfg_enabled || !view || VT(view) != V_VIEW || (id & 0xFFFF0000u) != 0x4B520000u) return o_notify(view, ev, a3, a4);
    EnterCriticalSection(&g_cs);
    int buy = 0;
    if (g_synced != view) ;                                             /* the page's campaign is not known: nothing to order */
    else if (id >= KR_CODE_ADD && id < KR_CODE_ADD + TR_N) { if (can_add((int)(id - KR_CODE_ADD))) g_cart[id - KR_CODE_ADD]++; }
    else if (id >= KR_CODE_SUB && id < KR_CODE_SUB + TR_N) cart_take((int)(id - KR_CODE_SUB));
    else if (id >= KR_CODE_CLEAR && id < KR_CODE_CLEAR + TR_N) g_cart[id - KR_CODE_CLEAR] = 0;
    else if (id == KR_CODE_RESET) { memset(g_cart, 0, sizeof g_cart); logf_("store: order cleared (Reset)"); }
    else if (id == KR_CODE_OK) {
        if (GetAsyncKeyState(VK_SHIFT) & 0x8000) { memset(g_cart, 0, sizeof g_cart); logf_("store: order cleared (Shift + Confirm)"); }
        else buy = 1;
    }
    LeaveCriticalSection(&g_cs);
    if (buy) {
        store_buy((uint8_t *)view);
        g_inUpdate = 1;                                                 /* as the engine's own buy: refresh the page, send 0x12 */
        ((AnyFn)VT(view)[SL_UPDATE])(view, NULL, NULL, NULL);
        g_inUpdate = 0;
        g_sendNotify(view, 0x12);
    }
    store_fill((uint8_t *)view);
    return (void *)1;
}

/* ---- install */
static int vt_set(void **vt, int slot, void *fn)
{
    DWORD old;
    if (!VirtualProtect(vt + slot, 8, PAGE_READWRITE, &old)) return 0;
    InterlockedExchangePointer(vt + slot, fn);
    VirtualProtect(vt + slot, 8, old, &old);
    return 1;
}
static const char *mod_of(const void *a)
{
    static char nm[MAX_PATH]; HMODULE m = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) || !m) return "?";
    char full[MAX_PATH]; GetModuleFileNameA(m, full, MAX_PATH);
    const char *s = strrchr(full, '\\'); snprintf(nm, sizeof nm, "%s", s ? s + 1 : full);
    return nm;
}
/* the vtable slots: once GEM ConquestUI has looked at the page's code (it refuses a page whose slots point elsewhere) */
static void install_slots(void)
{
    int waited = 0;
    while (!GetModuleHandleA("gem_conquestui.dll") && waited < 20000) { Sleep(100); waited += 100; }
    Sleep(5000);
    /* statistics: whatever is in the slot (GEM Fauna's wrapper, or the engine) is called first */
    void *cur = V_CAS[SL_CAS];
    o_cas = (CasFn)cur;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    int okCas = vt_set(V_CAS, SL_CAS, (void *)hk_cas);
    logf_("battle points        %s (statistics slot exe+0x%llX was %s%s)", okCas ? "ON" : "OFF (the slot is not writable)", OFF(V_CAS + SL_CAS),
          (uint8_t *)cur == f_cas ? "the engine's" : "wrapped by ", (uint8_t *)cur == f_cas ? "" : mod_of(cur));
    /* the page */
    o_bind = (AnyFn)V_VIEW[SL_BIND]; o_update = (AnyFn)V_VIEW[SL_UPDATE]; o_notify = (AnyFn)V_VIEW[SL_NOTIFY];
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    int okPage = vt_set(V_VIEW, SL_NOTIFY, (void *)hk_notify) && vt_set(V_VIEW, SL_UPDATE, (void *)hk_update) && vt_set(V_VIEW, SL_BIND, (void *)hk_bind);
    if (!okPage) { vt_set(V_VIEW, SL_NOTIFY, (void *)o_notify); vt_set(V_VIEW, SL_UPDATE, (void *)o_update); }
    logf_("store on the page    %s (after %s; Bind %s, Update %s, Notify %s)", okPage ? "ON" : "OFF (the page's slots are not writable)",
          GetModuleHandleA("gem_conquestui.dll") ? "GEM ConquestUI" : "20 s, no GEM ConquestUI",
          in_image(o_bind) ? "engine" : mod_of(o_bind), in_image(o_update) ? "engine" : mod_of(o_update), in_image(o_notify) ? "engine" : mod_of(o_notify));
}
/* everything off DllMain: the finders scan the whole exe */
static DWORD WINAPI install(LPVOID unused)
{
    (void)unused;
    const char *e1, *e2, *e3 = NULL, *e4 = NULL, *e5 = NULL;
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL), *clean = NULL;
    /* the finders read the exe from disk: other dlls have patched the loaded one already */
    wchar_t exe[520]; uint32_t csz = 0;
    if (GetModuleFileNameW(NULL, exe, 520)) {
        FILE *f = _wfopen(exe, L"rb");
        if (f) { clean = map_exe(f, &csz); fclose(f); }
    }
    uint8_t *lnt = base + *(int32_t *)(base + 0x3C), *cnt = clean ? clean + *(int32_t *)(clean + 0x3C) : NULL;
    if (clean && (*(uint32_t *)(cnt + 8) != *(uint32_t *)(lnt + 8) || *(uint32_t *)(cnt + 24 + 56) != *(uint32_t *)(lnt + 24 + 56))) {
        logf_("the exe on disk is not the one running (timestamp / size differ): reading the loaded one");
        free(clean); clean = NULL; csz = 0;
    }
    if (!clean) logf_("the exe on disk could not be read: reading the loaded one (code other dlls patched may not be recognised)");
    if (!get_sections(clean ? clean : base)) { logf_("[GEM KillReward %s] NOT installed: the exe's sections are not readable", KR_VERSION); free(clean); return 0; }
    e1 = find_page();
    e2 = e1 ? "skipped" : find_stats();
    const char *e8 = find_props();                                      /* offsets only: nothing to move to the loaded exe */
    const char *e9 = (e1 || e2) ? "skipped" : find_players();           /* 0.3.0 co-op: optional */
    const char *e6 = NULL;
    const char *e7 = NULL;
    if (!e1 && !e2) { e3 = find_loc(); e4 = find_pics(); e5 = find_snd(); e6 = find_hint(); e7 = find_pbtn(); }
    if (clean) {                                                        /* every pointer found: from the copy to the loaded exe */
        intptr_t d = (intptr_t)(base - clean);
        #define LV(x) do { if (x) x = (void *)((uint8_t *)(x) + d); } while (0)
        LV(V_VIEW); LV(V_STEXT); LV(V_FBTN); LV(V_PIC); LV(V_CAS); LV(V_PBTN); LV(f_cas); LV(g_local); LV(g_gameslot);
        LV(g_findChild); LV(g_notifyMap); LV(g_setTextS); LV(g_setTextB); LV(g_sendNotify); LV(g_locEntry); LV(g_locText);
        LV(g_setImage); LV(g_pathAssign); LV(g_pathNorm); LV(g_pathDtor); LV(g_texExists);
        LV(g_sndCtor); LV(g_sndAssign); LV(g_sndFin); LV(g_sndPlay); LV(g_sndDtor);
        #undef LV
        free(clean);
        get_sections(base);
    }
    if (e1) { logf_("[GEM KillReward %s] NOT installed: %s", KR_VERSION, e1); return 0; }
    if (e2) { logf_("[GEM KillReward %s] NOT installed: %s", KR_VERSION, e2); return 0; }
    g_iatSlot = iat_find((HMODULE)base, "KERNEL32.dll", "CreateFileW");
    if (!g_iatSlot) { logf_("[GEM KillReward %s] NOT installed: CreateFileW is not in the exe's import table", KR_VERSION); return 0; }
    logf_("[GEM KillReward %s] exe 0x%08X | statistics exe+0x%llX (record: player +0x%X, kills infantry +0x%X / vehicles +0x%X), local player exe+0x%llX",
          KR_VERSION, *(uint32_t *)(base + *(int32_t *)(base + 0x3C) + 8), OFF(f_cas), O_REC_PLAYER, BLK_MAN, BLK_VEH, OFF(g_local));
    logf_("  page vtable exe+0x%llX | session = page+0x%X (resources +0x%X) | buttons: flag +0x%X, mapping list +0x%X, text +0x%X | enable bit %s | after a buy: exe+0x%llX",
          OFF(V_VIEW), O_VIEW_SES, O_VIEW_RES, O_BTN_FRAME, O_DLG_NOTIFY, O_DLG_TEXT, g_okEnable ? "found" : "NOT found (buttons are never greyed out)", OFF(g_sendNotify));
    logf_("  texts %s | logo %s | sounds %s | info tooltip %s (hint +0x%X, vt[%d]) | picture buttons %s | CreateFileW import exe+0x%llX | code read from %s",
          e3 ? e3 : "found", e4 ? e4 : "found", e5 ? e5 : "found", e6 ? e6 : "found", O_DLG_HINT, SL_HINTED, e7 ? e7 : "found",
          OFF(g_iatSlot), csz ? "the exe on disk" : "the loaded exe");
    if (e8) logf_("  unit classes: def props NOT readable (%s): every infantry kill is HumanPoints, every vehicle-class kill VehiclePoints", e8);
    else logf_("  unit classes: def props readable (unit +0x%X -> def, props = Tags at def+0x%X..+0x%X)", O_ENT_DEF, O_DEF_PBEG, O_DEF_PEND);
    if (e9) logf_("  co-op: the players table is NOT readable (%s): only your own kills count%s", e9, cfg_coop ? "" : " (CountCoop=0 anyway)");
    else logf_("  co-op: CountCoop=%d - %s (players table: game object exe+0x%llX, vector +0x%X..+0x%X, number +0x%X, team +0x%X, bot byte +0x%X)",
               cfg_coop, cfg_coop ? "the kills of every human player on your team count" : "only your own kills count",
               OFF(g_gameslot), O_PL_BEG, O_PL_END, O_PL_NUM, O_PL_TEAM, O_PL_BOT);
    {
        char t[700]; size_t o = 0;
        for (int c = 0; c < cfg_nclass && o + 60 < sizeof t; c++) {
            o += (size_t)snprintf(t + o, sizeof t - o, "%s%d:", c ? "; " : "", cfg_class[c].pts);
            for (int k2 = 0; k2 < cfg_class[c].n && o + 44 < sizeof t; k2++) o += (size_t)snprintf(t + o, sizeof t - o, " %s", cfg_class[c].prop[k2]);
        }
        if (!cfg_nclass) snprintf(t, sizeof t, "none");
        char f[160]; size_t fo = 0;
        for (int i = 0; i < cfg_nfauna && fo + 12 < sizeof f; i++) fo += (size_t)snprintf(f + fo, sizeof f - fo, "%s%d", i ? " " : "", cfg_fauna[i]);
        logf_("  income: infantry %d | vehicle class %d | fauna (prop %s) by size %s<0..%d>: %s | class lines, first match wins: %s",
              cfg_human, cfg_vehicle, cfg_faunaProp, cfg_sizeProp, cfg_nfauna - 1, f, t);
    }
    logf_("  rules: cap %d per battle (0 = none), pay on loss %d | ammo +%d for %d, manpower +%d for %d, research +%d for %d",
          cfg_cap, cfg_payloss, cfg_step[0], cfg_cost[0], cfg_step[1], cfg_cost[1], cfg_step[2], cfg_cost[2]);
    if (!cfg_econ) logf_("  prices by Resources setting: OFF (EconomyPrices=0)");
    else for (int e = 0; e < KR_ECON; e++)
        logf_("  prices, Resources %d %s: ammo +%d for %d, manpower +%d for %d, research +%d for %d", e, ECON_NAME[e],
              cfg_estep[e][0], cfg_ecost[e][0], cfg_estep[e][1], cfg_ecost[e][1], cfg_estep[e][2], cfg_ecost[e][2]);
    logf_("  bank files: %ls", g_dataDir);
    if (!cfg_enabled) { logf_("Enabled=0: nothing installed"); return 0; }
    DWORD old;
    o_createFileW = (CreateFileWFn)*g_iatSlot;
    if (!VirtualProtect(g_iatSlot, 8, PAGE_READWRITE, &old)) { logf_("campaign saves       OFF (the import table is not writable): NOT installed"); return 0; }
    InterlockedExchangePointer(g_iatSlot, (void *)hk_createFileW);
    VirtualProtect(g_iatSlot, 8, old, &old);
    logf_("campaign saves       ON (CreateFileW: %s)", mod_of((void *)o_createFileW));
    install_slots();
    return 0;
}

static int ini_int(const wchar_t *ini, const wchar_t *key, int def, int lo, int hi)
{
    int v = (int)GetPrivateProfileIntW(L"KillReward", key, def, ini);
    return v < lo ? lo : v > hi ? hi : v;
}
static void ini_str(const wchar_t *ini, const wchar_t *key, const wchar_t *def, char *out, size_t cap)
{
    wchar_t w[400];
    GetPrivateProfileStringW(L"KillReward", key, def, w, 400, ini);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL)) out[0] = 0;
    out[cap - 1] = 0;
}
static void load_ini(const wchar_t *ini)
{
    cfg_enabled = ini_int(ini, L"Enabled", 1, 0, 1);
    cfg_log = ini_int(ini, L"Log", 1, 0, 1);
    cfg_human = ini_int(ini, L"HumanPoints", 1, 0, 100000);
    cfg_vehicle = ini_int(ini, L"VehiclePoints", 5, 0, 100000);
    {   /* 0.2.0: the income table */
        char t[400], word[KR_PROPLEN];
        ini_str(ini, L"FaunaProp", L"fauna_main", t, sizeof t);
        if (sscanf(t, "%39s", word) == 1) snprintf(cfg_faunaProp, sizeof cfg_faunaProp, "%s", word); else cfg_faunaProp[0] = 0;
        ini_str(ini, L"FaunaSizeProp", L"fauna_size", t, sizeof t);
        if (sscanf(t, "%39s", word) == 1) snprintf(cfg_sizeProp, sizeof cfg_sizeProp, "%s", word); else cfg_sizeProp[0] = 0;
        ini_str(ini, L"FaunaSizePoints", L"", t, sizeof t);
        int fs[KR_FSIZES], fn = sizes_parse(t, fs, KR_FSIZES);
        if (fn > 0) { memcpy(cfg_fauna, fs, sizeof(int) * (size_t)fn); cfg_nfauna = fn; }
        KrClass cl[KR_CLASSES]; int nc = 0, any = 0;                    /* any Class<N> key in the ini replaces the built-in lines */
        for (int i = 1; i <= KR_CLASSES; i++) {
            wchar_t key[16]; _snwprintf(key, 16, L"Class%d", i); key[15] = 0;
            ini_str(ini, key, L"\x01", t, sizeof t);
            if (t[0] == 1) continue;
            any = 1;
            if (class_parse(t, &cl[nc])) nc++;
        }
        if (any) { memcpy(cfg_class, cl, sizeof(KrClass) * (size_t)nc); cfg_nclass = nc; }
    }
    cfg_cap = ini_int(ini, L"MaxPerBattle", 0, 0, 100000000);
    cfg_payloss = ini_int(ini, L"PayOnLoss", 1, 0, 1);
    cfg_logkills = ini_int(ini, L"LogKills", 40, 0, 100000);
    cfg_coop = ini_int(ini, L"CountCoop", 1, 0, 1);
    cfg_voices = ini_int(ini, L"ConfirmVoices", 3, 0, 9);
    cfg_maxorder = ini_int(ini, L"MaxStepsPerRow", 99, 1, 9999);
    static const wchar_t *const ST[TR_N] = { L"AmmoStep", L"ManpowerStep", L"ResearchStep" }, *const CO[TR_N] = { L"AmmoCost", L"ManpowerCost", L"ResearchCost" };
    static const int DS[TR_N] = { 25, 25, 1 }, DC[TR_N] = { 25, 50, 300 };
    for (int i = 0; i < TR_N; i++) { cfg_step[i] = ini_int(ini, ST[i], DS[i], 0, 1000000); cfg_cost[i] = ini_int(ini, CO[i], DC[i], 1, 1000000); cfg_bstep[i] = cfg_step[i]; cfg_bcost[i] = cfg_cost[i]; }
    cfg_econ = ini_int(ini, L"EconomyPrices", 1, 0, 1);
    {
        static const wchar_t *const EK[KR_ECON] = { L"PricesLow", L"PricesStandard", L"PricesHigh", L"PricesVeryHigh" };
        char t[400]; int st[TR_N], co[TR_N];
        for (int e = 0; e < KR_ECON; e++) {
            ini_str(ini, EK[e], L"", t, sizeof t);
            if (econ_parse(t, st, co)) { memcpy(cfg_estep[e], st, sizeof st); memcpy(cfg_ecost[e], co, sizeof co); }
        }
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    wchar_t path[520], exe[520], ini[540], *nm;
    DWORD n = GetModuleFileNameW(inst, path, 520);
    if (n == 0 || n >= 500) return TRUE;
    GetModuleFileNameW(NULL, exe, 520);
    nm = wcsrchr(exe, L'\\'); nm = nm ? nm + 1 : exe;
    if (wcsstr(nm, L"_ed") || wcsstr(nm, L"_server")) return TRUE;   /* no campaign page in the editor or the server */
    wchar_t *dot = wcsrchr(path, L'.'); if (dot) *dot = 0;
    _snwprintf(ini, 540, L"%ls.ini", path); ini[539] = 0;
    _snwprintf(g_logpath, 520, L"%ls.log", path); g_logpath[519] = 0;
    InitializeCriticalSection(&g_logcs); g_logcs_ok = 1;
    InitializeCriticalSection(&g_cs);
    load_ini(ini);
    {   /* <launcher data>\payload\<fingerprint>\gem_killreward.dll -> <launcher data>\killreward (outlives a new launcher build) */
        wchar_t d[520]; wcsncpy(d, path, 519); d[519] = 0;
        wchar_t *p1 = wcsrchr(d, L'\\'); if (p1) *p1 = 0;
        wchar_t *p2 = wcsrchr(d, L'\\'), *p3 = NULL;
        if (p2) { *p2 = 0; p3 = wcsrchr(d, L'\\'); }
        if (p2 && p3 && !_wcsicmp(p3 + 1, L"payload")) *p3 = 0;
        else if (p2) *p2 = L'\\';
        _snwprintf(g_dataDir, 520, L"%ls\\killreward", d); g_dataDir[519] = 0;
    }
    HANDLE th = CreateThread(NULL, 0, install, NULL, 0, NULL);
    if (th) CloseHandle(th);
    return TRUE;
}

#else
/* ================================================================ offline test (Linux / any host): kr_test <exe> | kr_test logic */
static int t_fail;
#define T(c, what) do { if (c) printf("  ok   %s\n", what); else { printf("  FAIL %s\n", what); t_fail++; } } while (0)
static int logic(void)
{
    char buf[1024], name[128], prof[64];
    printf("--- points\n");
    cfg_cap = 0;
    T(cap_pts(59) == 59, "no cap: 59 stays 59");
    cfg_cap = 50; T(cap_pts(59) == 50, "MaxPerBattle=50 caps 59 at 50"); cfg_cap = 0;
    T(cap_pts(-3) == 0, "never negative");
    printf("--- what a kill is worth (the ini's defaults = Gustavo's table of Dec 21)\n");
    {
        char why[56];
        #define KV(cls, ...) kill_value((const char *const[]){ __VA_ARGS__ }, (int)(sizeof((const char *const[]){ __VA_ARGS__ }) / sizeof(char *)), cls, why, sizeof why)
        T(KV(4, "human") == 1 && !strcmp(why, "infantry"), "infantry: 1");
        T(KV(8, "fauna_main") == 1, "fauna without a size prop (size 0): 1");
        T(KV(8, "fauna_main", "fauna_size1") == 1 && KV(8, "fauna_main", "fauna_size2") == 3, "fauna size 1: 1, size 2: 3 (0.3.2)");
        T(KV(8, "fauna_main", "fauna_size3") == 5 && !strcmp(why, "fauna size 3"), "fauna size 3 (Terminators, Ogryns): 5");
        T(KV(8, "fauna_main", "fauna_size4") == 10 && KV(8, "fauna_size5", "fauna_main") == 25, "fauna size 4: 10, size 5: 25");
        T(KV(8, "fauna_main", "fauna_size6") == 50 && KV(8, "fauna_main", "fauna_size7") == 100, "fauna size 6: 50, size 7: 100");
        T(KV(8, "fauna_main", "fauna_size9") == 100, "a size past the table: the last value");
        T(KV(8, "fauna_size4") == 10, "a size prop alone is enough");
        T(KV(8, "fauna_main", "fauna_size_big", "fauna_size") == 1, "fauna_size_big / fauna_size are not sizes");
        T(KV(8, "multi_board", "truck", "vision_lev02", "tractor", "tractor_light", "Captor", "icon_ig_car") == 5 && !strcmp(why, "vehicle"), "ig_truck's props: 5");
        T(KV(8, "iv_emp_how", "wheeled", "trailer", "detect_artillery", "c_how_lite") == 5, "ig_howitzer's props: 5");
        T(KV(8, "wheeled", "marauder", "marauder_bomber", "airborne_mm", "vo_marauder_ig") == 5, "ig_marauder's props: 5");
        T(KV(8, "vision_lev03", "muzzle_multilas", "sq_armor_light", "tank_l_mm") == 20 && !strcmp(why, "prop tank_l_mm"), "chimera's props (tank_l_mm): 20");
        T(KV(8, "vision_lev04", "sq_armor_medium", "tank_m_mm", "detect_tank_heavy", "heavy", "lemanruss") == 40, "leman russ's props (tank_m_mm, also \"heavy\"): 40");
        T(KV(8, "muzzle_122mm_128mm", "tank_h_mm", "iconheight_160") == 80, "malcador's props (tank_h_mm): 80");
        T(KV(8, "iv_guard_tear", "muzzle_baneblade", "bane_family", "sq_armor_super_heavy", "superheavy", "tank_sh_mm") == 125, "baneblade's props (tank_sh_mm): 125");
        T(KV(8, "Tank_H_MM") == 80, "prop names without case");
        T(KV(8, "muzzle_lascannon", "td", "sq_at_light", "td_mm") == 5 && KV(8, "spg", "medium", "spg_mm") == 5, "sentinel (td_mm) and basilisk (spg_mm): no class line, 5");
        T(KV(8, "tank_l_mm", "tank_sh_mm") == 125, "two class props: the line higher up wins");
        T(KV(4, "tank_h_mm") == 80, "a class prop counts on infantry too");
        T(KV(0, "x") == 0 && kill_value(NULL, 0, 8, why, sizeof why) == 5 && kill_value(NULL, 0, 4, NULL, 0) == 1, "no class: 0; no props read: the class alone");
        #undef KV
        KrClass c;
        T(class_parse("125: tank_sh_mm superheavy", &c) && c.pts == 125 && c.n == 2 && !strcmp(c.prop[1], "superheavy"), "ini line \"125: tank_sh_mm superheavy\"");
        T(class_parse(" 80:tank_h_mm ; heavy tanks", &c) && c.pts == 80 && c.n == 1 && !strcmp(c.prop[0], "tank_h_mm"), "a ; comment ends the line");
        T(!class_parse("tank_h_mm", &c) && !class_parse("40", &c) && !class_parse("", &c), "no number / no prop: not a class");
        int fs[KR_FSIZES];
        T(sizes_parse("1,1,3,5,10,25,50,100", fs, KR_FSIZES) == 8 && fs[2] == 3 && fs[3] == 5 && fs[7] == 100 && sizes_parse(" 2 4", fs, KR_FSIZES) == 2 && !sizes_parse("x", fs, KR_FSIZES), "FaunaSizePoints list");
    }
    {   /* the props as the engine keeps them: unit -> def -> a vector of Tags, the name a std::string at +0x40 */
        static uint8_t unit[0x400], def[0x200], tags[4 * TAG_SIZE];
        static char longname[] = "muzzle_122mm_128mm";
        uint32_t so = O_ENT_DEF, sb = O_DEF_PBEG, se = O_DEF_PEND;
        O_ENT_DEF = 0x1B8; O_DEF_PBEG = 0x60; O_DEF_PEND = 0x68;
        memset(unit, 0, sizeof unit); memset(def, 0, sizeof def); memset(tags, 0, sizeof tags);
        MsString *n0 = (MsString *)(tags + TAG_NAME), *n1 = (MsString *)(tags + TAG_SIZE + TAG_NAME), *n2 = (MsString *)(tags + 2 * TAG_SIZE + TAG_NAME),
                 *n3 = (MsString *)(tags + 3 * TAG_SIZE + TAG_NAME);
        n0->u.ptr = longname; n0->size = strlen(longname); n0->cap = 31;
        memcpy(n1->u.buf, "tank_h_mm", 10); n1->size = 9; n1->cap = 15;
        n2->size = 0; n2->cap = 15;                                     /* an empty tag is skipped */
        memcpy(n3->u.buf, "iconheight_160", 15); n3->size = 14; n3->cap = 15;
        *(uint8_t **)(unit + O_ENT_DEF) = def; *(uint8_t **)(def + O_DEF_PBEG) = tags; *(uint8_t **)(def + O_DEF_PEND) = tags + sizeof tags;
        unit[0x30] = 0x0A;                                              /* in scene + vehicle class */
        const char *pr[8]; int n = unit_props(unit, pr, 8);
        T(n == 3 && !strcmp(pr[0], longname) && !strcmp(pr[1], "tank_h_mm") && !strcmp(pr[2], "iconheight_160"), "props read from a unit: long name, short name, the empty one skipped");
        KillInfo k; kill_classify(unit, &k);
        T(k.pts == 80 && k.cls == 8 && !strcmp(k.why, "prop tank_h_mm") && !strcmp(k.props, "muzzle_122mm_128mm tank_h_mm iconheight_160"), "that unit: +80, by tank_h_mm");
        *(uint8_t **)(def + O_DEF_PEND) = tags + 5;                     /* a vector that is not whole Tags */
        kill_classify(unit, &k); T(k.pts == 5 && !strcmp(k.props, "(none)"), "a broken props vector: read as none, the class decides (5)");
        *(uint8_t **)(unit + O_ENT_DEF) = NULL; unit[0x30] = 0x06;
        kill_classify(unit, &k); T(k.pts == 1, "no def (GEM Fauna's stand-in unit): infantry by its class bits, 1");
        kill_classify(NULL, &k); T(k.pts == 0, "no unit: 0");
        *(uint8_t **)(unit + O_ENT_DEF) = (uint8_t *)(uintptr_t)0xDEAD0000u; unit[0x30] = 0x02;      /* neither infantry nor vehicle class: its memory is not read */
        kill_classify(unit, &k); T(k.pts == 0 && !strcmp(k.why, "not a unit"), "an object that is no unit: 0, its def is not touched");
        O_ENT_DEF = so; O_DEF_PBEG = sb; O_DEF_PEND = se;
    }
    printf("--- co-op (0.3.0): whose kills count, and the battle's slots\n");
    {   /* a game object with five players, as the engine lays them out: number +4, name +8, team +0x28 (id qword), bot +0x1E1 */
        static uint8_t game[0x200], pl[5][0x268]; static uint8_t *vec[5];
        static const struct { int num, bot; uint64_t team; const char *name; } P[5] = {
            { 1, 1, 0xB, "AI Bot" }, { 2, 0, 0xA, "guga666555" }, { 3, 1, 0xA, "Defender AI" }, { 4, 0, 0xA, "penguin" }, { 5, 0, 0xB, "enemy human" } };
        memset(game, 0, sizeof game); memset(pl, 0, sizeof pl);
        for (int i = 0; i < 5; i++) {
            pl[i][O_PL_NUM] = (uint8_t)P[i].num; pl[i][O_PL_BOT] = (uint8_t)P[i].bot; *(uint64_t *)(pl[i] + O_PL_TEAM) = P[i].team;
            MsString *nm = (MsString *)(pl[i] + O_PL_NAME); memcpy(nm->u.buf, P[i].name, strlen(P[i].name) + 1); nm->size = strlen(P[i].name); nm->cap = 15;
            vec[i] = pl[i];
        }
        *(uint8_t ***)(game + O_PL_BEG) = vec; *(uint8_t ***)(game + O_PL_END) = vec + 5;
        Roster r; char t[900];
        cfg_coop = 1; roster_read(game, 2, &r);
        T(r.mask == ((1u << 2) | (1u << 4)) && r.n == 5 && r.local_in, "local #2 on team a: #2 and the human team-mate #4 count; bots and the enemy human do not");
        roster_text(&r, 2, t, sizeof t); printf("  %s\n", t);
        T(!strcmp(t, "counted: #2 guga666555 (you), #4 penguin (ally, human) | not counted: #1 AI Bot (enemy, bot), #3 Defender AI (ally, bot), #5 enemy human (enemy, human)"), "the battle line");
        roster_read(game, 4, &r); T(r.mask == ((1u << 2) | (1u << 4)), "seen from the partner's PC (#4 local): the same two");
        roster_read(game, 5, &r); T(r.mask == (1u << 5), "a human alone on his team: himself only");
        cfg_coop = 0; roster_read(game, 2, &r); T(r.mask == (1u << 2), "CountCoop=0: the local player only"); cfg_coop = 1;
        roster_read(game, 7, &r); T(r.mask == (1u << 7) && !r.local_in, "a local player not in the table: himself only");
        roster_read(NULL, 2, &r); T(r.mask == (1u << 2) && r.n == 0, "no game object (no finder, no battle): the local player only");
        *(uint8_t ***)(game + O_PL_END) = vec + 40; roster_read(game, 2, &r); T(r.mask == (1u << 2) && r.n == 0, "a players vector too long to be one: not read");
        *(uint8_t ***)(game + O_PL_END) = vec + 5;
        /* the slots: host #2 and partner #4 kill in one battle; the next battle is told apart */
        static uint8_t recA[0x40], recB[0x40], recC[0x40], recD[0x40]; void *g1 = game, *g2 = game + 8;
        battle_reset(); int gen0 = g_gen;
        T(battle_note(2, recA, 0, 0, g1) == 1 && g_gen == gen0 + 1, "the first event of a battle: a new battle");
        T(battle_add(2, 1, 0, 1) == 1 && g_pts == 1 && g_men == 1, "host's infantry kill: +1");
        T(battle_note(4, recB, 0, 0, g1) == 0, "the partner's first kill: joins the battle, no reset");
        T(battle_add(4, 0, 1, 40) == 1 && g_pts == 41 && g_men == 1 && g_veh == 1, "partner's medium tank: +40, team 1 infantry + 1 vehicle");
        T(battle_note(2, recA, 1, 0, g1) == 0 && battle_add(2, 1, 0, 5) == 0 && g_pts == 41, "an enemy death not credited to the host: nothing");
        T(battle_note(2, recA, 1, 0, g1) == 0 && battle_add(2, 2, 0, 1) == 1 && g_pts == 42 && g_men == 2, "host again: +1 (team 2 + 1)");
        g_gen = 20; g_bat_gen = -1; g_bat_booked = 0; memset(&g_bank, 0, sizeof g_bank);
        T(book_battle() == 42 && g_bank.pend_men == 2 && g_bank.pend_veh == 1, "the save books the team's 42 (2 infantry + 1 vehicle)");
        T(battle_note(4, recC, 0, 0, g1) == 1 && g_pts == 0 && !g_slot[2].rec, "next battle, the partner first, another record: a new battle (the page reset was missed)");
        T(battle_add(4, 1, 0, 1) == 1 && g_pts == 1, "partner's kill in the new battle: 1");
        T(battle_note(2, recD, 0, 0, g1) == 0 && battle_add(2, 1, 0, 1) == 1 && g_pts == 2, "host's first kill of it: joins, 2");
        T(battle_note(2, recD, 0, 0, g2) == 1 && g_pts == 0, "another game object: a new battle");
        battle_add(2, 1, 0, 1);
        battle_reset(); T(g_pts == 0 && !g_bat_open && !g_slot[2].rec && !g_slot[4].rec, "the page's reset: slots empty, battle closed");
        T(battle_note(4, recD, 0, 0, g2) == 1 && battle_add(4, 1, 0, 1) == 1 && g_pts == 1, "after the page the partner's first kill opens the next battle");
        T(battle_note(4, recD, 0, 0, g2) == 1 && g_pts == 0, "the same record with counters back at zero: a new battle");
        memset(g_slot, 0, sizeof g_slot); g_bat_open = 0; g_pts = 0; g_men = g_veh = 0; g_lastGame = NULL;
    }
    printf("--- booking at the save, paying on the page\n");
    memset(&g_bank, 0, sizeof g_bank); g_bank.won = 2; g_bat_gen = -1; g_bat_booked = 0;
    g_gen = 7; g_men = 10; g_veh = 2; g_pts = 16;
    T(book_battle() == 16 && g_bank.pending == 16 && g_bank.pend_won == 2, "first save after kills worth 16: 16 pending, won-before 2");
    T(book_battle() == 0 && g_bank.pending == 16, "a second save of the same battle books nothing more");
    g_men = 11; g_pts = 96; T(book_battle() == 80 && g_bank.pending == 96, "a heavy tank more (+80), saved again: +80");
    cfg_payloss = 0; T(pay_pending(2) == 2 && g_bank.bank == 0 && g_bank.pending == 0, "lost with PayOnLoss=0: not paid, pending cleared");
    g_gen = 8; g_men = 5; g_veh = 0; g_pts = 5; g_bank.won = 2;
    T(book_battle() == 5 && pay_pending(3) == 1 && g_bank.bank == 5, "new battle (generation 8): 5 booked, won (2 -> 3): paid");
    cfg_cap = 100; g_gen = 10; g_pts = 340; g_bank.won = 3;
    T(book_battle() == 100 && g_bank.pending == 100, "MaxPerBattle=100: a battle worth 340 books 100"); cfg_cap = 0; g_bank.pending = 0;
    cfg_payloss = 1; g_bank.won = 3; g_gen = 9; g_men = 1; g_veh = 0; g_pts = 1; book_battle();
    T(pay_pending(3) == 2 && g_bank.bank == 6, "lost with PayOnLoss=1: paid");
    printf("--- the order\n");
    g_bank.bank = 360; memset(g_cart, 0, sizeof g_cart);              /* the default prices: ammo 25 for 25, manpower 25 for 50, research 1 for 300 */
    T(can_add(TR_RP) && (g_cart[TR_RP]++, cart_left() == 60), "research step: 360 - 300 = 60 left");
    T(can_add(TR_AMMO) && can_add(TR_MP) && !can_add(TR_RP), "60 left: ammo (25) and manpower (50) yes, research (300) no");
    g_cart[TR_AMMO] = 2; T(cart_left() == 10 && !can_add(TR_AMMO) && !can_add(TR_MP), "two ammo steps: 10 left, nothing more fits");
    g_cart[TR_RP] = 0; T(cart_left() == 310 && can_add(TR_MP) && can_add(TR_RP), "research row cleared: 310 left");
    cart_take(TR_AMMO); T(g_cart[TR_AMMO] == 1 && cart_left() == 335, "\"-\" on ammo: one step off, 335 left");
    cart_take(TR_AMMO); cart_take(TR_AMMO); cart_take(TR_MP); cart_take(7);
    T(!g_cart[TR_AMMO] && !g_cart[TR_MP] && !g_cart[TR_RP] && cart_left() == 360, "\"-\" on an empty row (or no row) does nothing");
    printf("--- the bank file\n");
    Bank a, b; memset(&a, 0, sizeof a);
    snprintf(a.name, sizeof a.name, "conquest 119"); snprintf(a.army, sizeof a.army, "ork"); snprintf(a.enemy, sizeof a.enemy, "ig");
    a.games = 5; a.won = 3; a.bank = 184; a.pending = 12; a.pend_won = 3; a.pend_men = 9; a.pend_veh = 1; a.last_men = 41; a.last_veh = 6; a.last_pts = 59; a.last_paid = 1;
    bank_format(&a, buf, sizeof buf);
    T(bank_parse(buf, &b) && !memcmp(&a, &b, sizeof a), "written and read back the same");
    T(!bank_parse("GEM CampaignLink garrisons 1\nname=x\n", &b), "another file is refused");
    bank_file_name("884448889", "conquest 119", buf, sizeof buf); printf("  file name: %s\n", buf);
    T(!strncmp(buf, "884448889_conquest_119_", 23), "file name from profile and campaign name");
    printf("--- save paths\n");
    T(sav_path("C:\\Users\\G\\Documents\\my games\\gates of hell\\profiles\\884448889\\campaign\\conquest 119.sav", name, sizeof name, prof, sizeof prof)
      && !strcmp(name, "conquest 119") && !strcmp(prof, "884448889"), "Documents profile");
    T(sav_path("c:/x/profiles/77/CAMPAIGN/My Orks.SAV", name, sizeof name, prof, sizeof prof) && !strcmp(name, "my orks") && !strcmp(prof, "77"), "slashes and case: the name comes back in lower case");
    {   /* Dec 21 01:34: the page's campaign was "Conquest 126", the engine wrote ...\campaign\conquest 126.sav */
        char page[128] = "Conquest 126", f1[160], f2[160];
        name_fold(page, sizeof page);
        T(sav_path("C:\\Users\\G\\Documents\\my games\\gates of hell\\profiles\\884448889\\campaign\\conquest 126.sav", name, sizeof name, prof, sizeof prof)
          && !strcmp(name, page), "the page's \"Conquest 126\" is the save \"conquest 126.sav\"");
        bank_file_name(prof, name, f1, sizeof f1); bank_file_name(prof, page, f2, sizeof f2);
        T(!strcmp(f1, f2), "and both name the same bank file");
        uint8_t ses[0x280]; memset(ses, 0, sizeof ses);                  /* the session as the page holds it: the name as typed */
        MsString *nm = (MsString *)(ses + S_NAME); memcpy(nm->u.buf, "Conquest 126", 13); nm->size = 12; nm->cap = 15;
        char shown[128]; ses_name(ses, shown, sizeof shown);
        T(!strcmp(shown, name), "the name read from the session matches the name read from the save's path");
        char other[128] = "Conquest 127"; name_fold(other, sizeof other);
        T(strcmp(name, other) != 0, "another campaign is still another campaign");
    }
    T(!sav_path("C:\\x\\profiles\\1\\multiplayer\\a.sav", name, sizeof name, prof, sizeof prof), "not a campaign save");
    T(!sav_path("C:\\x\\campaign\\a.sav.tmp", name, sizeof name, prof, sizeof prof), "not .sav");
    printf("--- texts\n");
    fmt12("%1%: %2%", "WAAAGH!", "90 (-35)", buf, sizeof buf); T(!strcmp(buf, "WAAAGH!: 90 (-35)"), buf);
    T(!strcmp(army_default_name("tyr"), "Biomass") && !strcmp(army_default_name("xx"), "Points"), "default names");
    {
        static char info[1600]; const char *lb[TR_N] = { "Ammo", "Manpower", "Research" };
        static char inc[480];
        cfg_cap = 0; cfg_step[TR_AMMO] = 25; cfg_cost[TR_AMMO] = 25; cfg_step[TR_MP] = 25; cfg_cost[TR_MP] = 50; cfg_step[TR_RP] = 1; cfg_cost[TR_RP] = 300;
        income_text(INC_BASE, INC_CLASS, INC_FAUNA, inc, sizeof inc);
        T(!strcmp(inc, "infantry and small creatures +1; cars, guns and aircraft +5\ntanks, by weight: +20 to +125\nlarge creatures, by size: +3 to +100"), "income lines of the tooltip, from the table (0.3.2: creatures above the base start at size 2 = 3)");
        info_text(INFO_TPL, "Requisition", "", inc, INFO_PAID_ALL, INFO_CAP, "%1% +%2% for %3% pts", lb, info, sizeof info);
        T(!strncmp(info, "Requisition - kill rewards\n\nEvery enemy", 39), "no faction line: the title, an empty line, the text");
        info_text(INFO_TPL, "Available Biomass", "Nothing is wasted. Everything is reclaimed.", inc, INFO_PAID_ALL, INFO_CAP, "%1% +%2% for %3% pts", lb, info, sizeof info);
        T(!strncmp(info, "Available Biomass - kill rewards\nNothing is wasted. Everything is reclaimed.\n\nEvery enemy", 89), "the faction's line is the second line, then an empty line");
        printf("  info tooltip:\n----\n%s\n----\n", info);
        T(strstr(info, "tanks, by weight: +20 to +125") && strstr(info, "Ammo +25 for 25 pts") && strstr(info, "Manpower +25 for 50 pts") && strstr(info, "Research +1 for 300 pts") && !strstr(info, "%"), "info tooltip: the ini's numbers, no placeholder left");
        { int nc = cfg_nclass, nf = cfg_nfauna; cfg_nclass = 0; cfg_nfauna = 1; income_text(INC_BASE, INC_CLASS, INC_FAUNA, inc, sizeof inc);
          T(!strcmp(inc, "infantry and small creatures +1; cars, guns and aircraft +5"), "no class lines, one fauna value: only the first line"); cfg_nclass = nc; cfg_nfauna = nf; }
        income_text(INC_BASE, INC_CLASS, INC_FAUNA, inc, sizeof inc);
        cfg_cap = 200; info_text(INFO_TPL, "Biomass", NULL, inc, INFO_PAID_WON, INFO_CAP, "%1% +%2% for %3% pts", lb, info, sizeof info);
        T(strstr(info, "after a battle you won. One battle gives at most 200.") != NULL, "info tooltip: won only, with the cap"); cfg_cap = 0;
    }
    printf("--- prices by the campaign's Resources setting (0.3.1)\n");
    {
        int st[TR_N], co[TR_N];
        T(econ_parse("125:25, 100:25, 1:250", st, co) && st[0] == 125 && co[0] == 25 && st[1] == 100 && co[2] == 250, "ini row \"125:25, 100:25, 1:250\"");
        T(!econ_parse("125:25, 100:25", st, co) && !econ_parse("", st, co) && !econ_parse("1:0, 1:1, 1:1", st, co), "two pairs / empty / a price of 0: not a row");
        cfg_econ = 1; cfg_bstep[0] = 25; cfg_bcost[0] = 25; cfg_bstep[1] = 25; cfg_bcost[1] = 50; cfg_bstep[2] = 1; cfg_bcost[2] = 300;
        econ_apply(3); T(cfg_step[0] == 125 && cfg_step[1] == 100 && cfg_step[2] == 1 && cfg_cost[0] == 25 && cfg_cost[1] == 25 && cfg_cost[2] == 250, "very high (Rich): 125 ammo / 100 mp for 25, research 250");
        T(econ_apply(2) == 1 && cfg_step[0] == 100 && cfg_step[1] == 75 && cfg_cost[2] == 300, "high (Abundant): 100 / 75 for 25, research 300");
        econ_apply(1); T(cfg_step[0] == 75 && cfg_step[1] == 50 && cfg_cost[2] == 350, "standard (Average): 75 / 50 for 25, research 350");
        econ_apply(0); T(cfg_step[0] == 50 && cfg_step[1] == 25 && cfg_cost[2] == 400 && econ_apply(0) == 0, "low (Scarce): 50 / 25 for 25, research 400; the same setting again changes nothing");
        g_bank.bank = 400; memset(g_cart, 0, sizeof g_cart); T(can_add(TR_RP) && (g_cart[TR_RP]++, cart_left() == 0), "Scarce: 400 points buy one research, nothing left");
        memset(g_cart, 0, sizeof g_cart);
        T(econ_apply(7) == 1 && cfg_step[0] == 25 && cfg_cost[1] == 50 && cfg_cost[2] == 300, "a setting outside 0..3: the ini's plain prices");
        cfg_econ = 0; econ_apply(3); T(cfg_step[0] == 25 && cfg_cost[2] == 300, "EconomyPrices=0: the plain prices whatever the setting"); cfg_econ = 1;
    }
    cfg_step[TR_AMMO] = 25; cfg_cost[TR_AMMO] = 10;
    row_text("%1% +%2% for %3% pts", "%1% +%2% for %3% pts (x%4%)", "Ammo", TR_AMMO, 0, buf, sizeof buf); T(!strcmp(buf, "Ammo +25 for 10 pts"), buf);
    row_text("%1% +%2% for %3% pts", "%1% +%2% for %3% pts (x%4%)", "Ammo", TR_AMMO, 3, buf, sizeof buf); T(!strcmp(buf, "Ammo +75 for 30 pts (x3)"), buf);
    {   /* 0.1.3: the row in columns */
        char a[32], b[32], c[32];
        row_text("%1%", "%1% x%4%", "Ammo", TR_AMMO, 0, a, sizeof a); row_text("+%2%", "+%2%", "Ammo", TR_AMMO, 0, b, sizeof b); row_text("%3% pts", "%3% pts", "Ammo", TR_AMMO, 0, c, sizeof c);
        T(!strcmp(a, "Ammo") && !strcmp(b, "+25") && !strcmp(c, "10 pts"), "columns, nothing ordered: Ammo | +25 | 10 pts");
        row_text("%1%", "%1% x%4%", "Ammo", TR_AMMO, 2, a, sizeof a); row_text("+%2%", "+%2%", "Ammo", TR_AMMO, 2, b, sizeof b); row_text("%3% pts", "%3% pts", "Ammo", TR_AMMO, 2, c, sizeof c);
        T(!strcmp(a, "Ammo x2") && !strcmp(b, "+50") && !strcmp(c, "20 pts"), "columns, two ordered: Ammo x2 | +50 | 20 pts");
        fmt12("%2%", "Biomass", "90 (-35)", buf, sizeof buf); T(!strcmp(buf, "90 (-35)"), "the points beside the title: the number alone");
    }
    return t_fail;
}
int main(int argc, char **argv)
{
    if (argc < 2) { printf("kr_test logic | kr_test <exe> [none]\n"); return 2; }
    if (!strcmp(argv[1], "logic")) { int f = logic(); printf(f ? "LOGIC: %d FAILED\n" : "LOGIC: ALL OK\n", f); return f != 0; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
    uint8_t *img = map_exe(f, NULL); fclose(f);
    if (!img) { printf("cannot map %s\n", argv[1]); return 2; }
    int none = argc > 2 && !strcmp(argv[2], "none");
    if (!get_sections(img)) { printf("no sections\n"); return 2; }
    const char *e1 = find_page(), *e2 = e1 ? "skipped" : find_stats(), *e8 = find_props();
    printf("%s: %s\n", argv[1], none ? "expect nothing" : "expect everything");
    printf("  unit props: %s", e8 ? e8 : "found"); if (!e8) printf(" (unit +0x%X -> def, props = Tags at def+0x%X..+0x%X)", O_ENT_DEF, O_DEF_PBEG, O_DEF_PEND); printf("\n");
    if (e8 && !none) t_fail++;
    printf("  page:       %s\n", e1 ? e1 : "found");
    if (!e1) printf("    vtable exe+0x%llX Bind exe+0x%llX Update exe+0x%llX Notify exe+0x%llX | session page+0x%X resources +0x%X | flag +0x%X list +0x%X text +0x%X | enable %s | after a buy: SendNotify exe+0x%llX\n",
                    OFF(V_VIEW), OFF(V_VIEW[SL_BIND]), OFF(V_VIEW[SL_UPDATE]), OFF(V_VIEW[SL_NOTIFY]), O_VIEW_SES, O_VIEW_RES, O_BTN_FRAME, O_DLG_NOTIFY, O_DLG_TEXT,
                    g_okEnable ? "found" : "NOT found", OFF(g_sendNotify));
    printf("  statistics: %s\n", e2 ? e2 : "found");
    if (!e2) printf("    Process exe+0x%llX (vtable exe+0x%llX slot 4) record player +0x%X | local player byte exe+0x%llX\n", OFF(f_cas), OFF(V_CAS), O_REC_PLAYER, OFF(g_local));
    if (!e1 && !e2) {
        const char *e9 = find_players();
        printf("  players:    %s", e9 ? e9 : "found"); if (!e9) printf(" (game object exe+0x%llX, vector +0x%X..+0x%X, bot byte +0x%X)", OFF(g_gameslot), O_PL_BEG, O_PL_END, O_PL_BOT); printf("\n");
        if (e9) t_fail++;
    }
    if (!e1 && !e2) {
        const char *e3 = find_loc(), *e4 = find_pics(), *e5 = find_snd(), *e6 = find_hint();
        printf("  texts:      %s\n  pictures:   %s%s\n  sounds:     %s\n", e3 ? e3 : "found", e4 ? e4 : "found", e4 ? "" : "", e5 ? e5 : "found");
        printf("  tooltip:    %s", e6 ? e6 : "found"); if (!e6) printf(" (location +0x%X, hint +0x%X, changed vt[%d])", O_DLG_LOC, O_DLG_HINT, SL_HINTED); printf("\n");
        if (e6) t_fail++;
        const char *e7 = find_pbtn();
        printf("  picture button: %s", e7 ? e7 : "found"); if (!e7) printf(" (vtable exe+0x%llX, click exe+0x%llX, layers +0x%X)", OFF(V_PBTN), OFF(V_PBTN[SL_BTN_CLICK]), O_PBTN_LAYERS); printf("\n");
        if (e7) t_fail++;
        if (!e4) printf("    image member +0x%X SetImage exe+0x%llX\n", O_PIC_IMG, OFF(g_setImage));
        if (e3 || e4 || e5) t_fail++;
    }
    int found = !e1 && !e2;
    printf(found != !none || t_fail ? "RESULT: FAIL\n" : "RESULT: OK\n");
    return found != !none || t_fail;
}
#endif
