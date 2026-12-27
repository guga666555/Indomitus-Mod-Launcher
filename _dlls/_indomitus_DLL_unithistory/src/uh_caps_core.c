/* GEM UnitHistory 0.24: unit caps on the Conquest army page (Alex, Dec 14 2026: "the restriction only on the player",
 * "only three Chapter Masters available for the entire campaign and if you lose all three, it just goes permanently greyed out").
 *
 * Included by gem_unithistory.c (this part is built into the dll AND the offline test): the pools of the ini, the counting
 * rules, the per-campaign purchase file, and the finder of the buy card's "locked" virtual. The live part (army walk,
 * tags, card hook) is uh_caps_live.c.
 *
 * Per pool (ini [UnitCaps], one line each: <pool>=<cap>,<limit>,<unit set entries, * = any run of characters>):
 *   cap   = at most this many squads of the pool in the army at once (0 = no cap)
 *   limit = at most this many bought in the whole campaign; a squad lost or dismissed after a battle still counts (0 = none)
 * A squad counts once, from the moment it is in the army; one bought and sold back (or undone by loading an older save)
 * before any battle does not count.
 *
 * Identity across saves: squad ids are a process-wide counter (engine exe+0x1495398 on 1.069, not saved), so every counted
 * squad's men / vehicles carry the entity tag uc_<serial>; tags are saved with the army. The purchase file
 * <launcher data>\unit_caps\<campaign name>.txt keeps one line per counted squad: serial, played games when it was
 * first counted, unit set entry. Rules each time the army has fully loaded on the army page:
 *   a squad with no uc_ tag            -> new serial, line written, members tagged
 *   a tagged squad with no line        -> line written again (a save loaded whose line was dropped)
 *   a line with games >= the campaign's played games and no squad with that serial in the army -> line dropped
 *     (sold back the same turn, or an older save loaded); lines of earlier turns stay for good.
 *
 * Engine (game 1.069, static read Dec 14 2026; found by signature at startup):
 *   eGUI_ReinforcementsPortrait (the buy cards) "can buy" exe+0x194C00 = !vt[74](card, &reason) && !vt[75](card, &reason).
 *   vt[74] exe+0x195C10 = not researched (card +0x2E0), vt[75] exe+0x195D00 = DLC locked (entry = card +0x2E8, entry +0x50E),
 *   each returns true + the localized reason in the std::string. Every buy path asks "can buy": the panel's double click
 *   (exe+0xEE4D0, notify 8), drag start (card vt[72] exe+0x195BD0), the view's BUY button (exe+0x113E71). Card vt[59]
 *   (exe+0x194CB0) shows child "is_locked_dlc" (card +0x200) when vt[75] says true, else "is_locked" (+0x1F0) when vt[74]
 *   says true, and writes the reason into the card's hint (tooltip). The hook takes vt[75]: the mod has no DLC units.
 *   Card entry +0x48 = the unit set entry name (the same object as a squad record's +0x70).
 */

#define UC_SECT       "UnitCaps"
#define UC_MAXPOOL    256
/* pool bit set (0.28: 64 -> 256 pools) */
typedef struct { uint64_t w[UC_MAXPOOL / 64]; } UcMask;
#define UC_HAS(m, p) (((m).w[(p) >> 6] >> ((p) & 63)) & 1)
static uint64_t uc_mlo(UcMask m) { for (int i = 1; i < UC_MAXPOOL / 64; i++) if (m.w[i]) return ~0ull; return m.w[0]; }   /* tests */
static UcMask uc_m1(int p) { UcMask m; memset(&m, 0, sizeof m); m.w[p >> 6] |= 1ull << (p & 63); return m; }   /* tests */
static int uc_many(UcMask m) { for (int i = 0; i < UC_MAXPOOL / 64; i++) if (m.w[i]) return 1; return 0; }
#define UC_MAXBUY     4096
#define UC_ENTRY_MAX  80
#define UC_PATS_MAX   400

typedef struct { char name[32]; int cap, limit; char pats[UC_PATS_MAX]; } UcPool;
typedef struct { int serial, games; char entry[UC_ENTRY_MAX]; } UcBuy;
typedef struct { char entry[UC_ENTRY_MAX]; UcMask mask; int serial; int fresh; } UcSq;   /* fresh = serial given just now */

static UcPool g_ucp[UC_MAXPOOL];
static int    g_nucp;
static int    cfg_uc = 1, cfg_ucLimits = 1;
static char   cfg_ucTag[16] = "uc_";
#define UC_CAPTEXT_DEF "Limit reached: %d of %d in your army"
#define UC_LIMTEXT_DEF "No more available this campaign: all %d used"
static char   cfg_ucCapText[200] = UC_CAPTEXT_DEF, cfg_ucLimText[200] = UC_LIMTEXT_DEF;
/* 0.31 (Alex, Dec 15 2026: "make it flavored per faction"): CapText_<army> / LimitText_<army>, else the plain keys */
static const char *const UC_ARMIES[4] = { "ig", "tg", "sm", "csm" };
static char   cfg_ucCapA[4][200], cfg_ucLimA[4][200], g_ucCapBase[200] = UC_CAPTEXT_DEF, g_ucLimBase[200] = UC_LIMTEXT_DEF;
static int    g_ucArmyIdx = -2;     /* uc_set_army is in uh_caps_mod.c (it also sets the Info texts) */

static UcBuy  g_ucb[UC_MAXBUY];
static int    g_nucb, g_ucNext = 1;
#define UH_CAMP_MAX 160                           /* 0.35: a campaign name in UTF-8 (was 64: longer names, 32 Cyrillic letters, got no record) */
static char   g_ucCamp[UH_CAMP_MAX];                      /* campaign whose purchase file is loaded ("" = none) */
static char   g_ucDir[MAX_PATH];                  /* <launcher data>\unit_caps */

/* ---- pools ---- */
static int uc_key_reserved(const char *k)
{
    static const char *const r[] = { "Enabled", "Limits", "Tag", "CapText", "LimitText", "ModFiles", "Info", "InfoCap", "InfoLimit", "Border", "BorderRare", "RareMax" };
    for (size_t i = 0; i < sizeof r / sizeof *r; i++) if (!_stricmp(k, r[i])) return 1;
    if (!_strnicmp(k, "CapText_", 8) || !_strnicmp(k, "LimitText_", 10) || !_strnicmp(k, "InfoCap_", 8) || !_strnicmp(k, "InfoLimit_", 10)) return 1;     /* 0.31 per army texts */
    return 0;
}
/* one "<pool>=<cap>,<limit>,<patterns>" line; 0 = not a pool line, -1 = a pool line that is wrong */
static int uc_parse_line(const char *line, UcPool *p)
{
    const char *eq = strchr(line, '=');
    if (!eq || line[0] == ';') return 0;
    size_t kl = (size_t)(eq - line);
    while (kl && line[kl - 1] == ' ') kl--;
    if (!kl || kl >= sizeof p->name) return kl ? -1 : 0;
    memset(p, 0, sizeof *p);
    memcpy(p->name, line, kl);
    if (uc_key_reserved(p->name)) return 0;
    const char *v = eq + 1;
    char *end;
    long cap = strtol(v, &end, 10);
    if (end == v || *end != ',') return -1;
    v = end + 1;
    long lim = strtol(v, &end, 10);
    if (end == v || *end != ',') return -1;
    v = end + 1;
    while (*v == ' ') v++;
    size_t pl = strlen(v);
    while (pl && (v[pl - 1] == ' ' || v[pl - 1] == '\r' || v[pl - 1] == '\n')) pl--;
    if (cap < 0 || lim < 0 || cap > 999 || lim > 999 || (!cap && !lim) || !pl || pl >= sizeof p->pats) return -1;
    memcpy(p->pats, v, pl); p->pats[pl] = 0;
    p->cap = (int)cap; p->limit = (int)lim;
    return 1;
}
/* the section text GetPrivateProfileSectionA gives: lines separated by NUL, ended by a second NUL */
static void uc_parse_section(const char *sec)
{
    g_nucp = 0;
    for (const char *l = sec; *l && g_nucp < UC_MAXPOOL; l += strlen(l) + 1) {
        UcPool p;
        int r = uc_parse_line(l, &p);
        if (r > 0) g_ucp[g_nucp++] = p;
        else if (r < 0) logf_("unit caps: line \"%.80s\" not understood (wanted <pool>=<cap>,<limit>,<unit set entries>; cap and limit 0-999, not both 0) - ignored", l);
    }
}

/* a unit set entry name as the army holds it ("sm_squad_chapter_command(sm)") or without its "(side)" suffix */
static int uc_pool_has(const UcPool *p, const char *entry)
{
    if (in_list(p->pats, entry)) return 1;
    const char *par = strrchr(entry, '(');
    if (par && par > entry && entry[strlen(entry) - 1] == ')') {
        char base[UC_ENTRY_MAX]; size_t n = (size_t)(par - entry);
        if (n >= sizeof base) return 0;
        memcpy(base, entry, n); base[n] = 0;
        return in_list(p->pats, base);
    }
    return 0;
}
static UcMask uc_mask(const char *entry)
{
    UcMask m; memset(&m, 0, sizeof m);
    if (!entry || !entry[0] || !strcmp(entry, "-")) return m;
    for (int i = 0; i < g_nucp; i++) if (uc_pool_has(&g_ucp[i], entry)) m.w[i >> 6] |= 1ull << (i & 63);
    return m;
}
static int cfg_ucRareMax = 2;                    /* 0.30 ini RareMax */
/* 0.30: a rare unit = in a pool whose army or campaign number is 1..RareMax */
static int uc_unique(UcMask m)
{
    for (int p = 0; p < g_nucp; p++)
        if (UC_HAS(m, p) && ((g_ucp[p].cap > 0 && g_ucp[p].cap <= cfg_ucRareMax) || (g_ucp[p].limit > 0 && g_ucp[p].limit <= cfg_ucRareMax))) return 1;
    return 0;
}

/* text with up to two %d filled in; %% = %, any other % stays as it is */
static void uc_fmt(char *out, size_t cap, const char *t, int a, int b)
{
    size_t o = 0; int k = 0;
    if (!cap) return;
    for (; *t && o + 1 < cap; t++) {
        if (t[0] == '%' && t[1] == 'd' && k < 2) {
            char num[16]; int n = snprintf(num, sizeof num, "%d", k++ ? b : a);
            for (int i = 0; i < n && o + 1 < cap; i++) out[o++] = num[i];
            t++;
        } else if (t[0] == '%' && t[1] == '%') { out[o++] = '%'; t++; }
        else out[o++] = *t;
    }
    out[o] = 0;
}

/* ---- purchase file ---- */
static int uc_find_buy(int serial) { for (int i = 0; i < g_nucb; i++) if (g_ucb[i].serial == serial) return i; return -1; }
static int uc_add_buy(int serial, int games, const char *entry)
{
    if (g_nucb >= UC_MAXBUY || serial <= 0) return 0;
    UcBuy *b = &g_ucb[g_nucb++];
    b->serial = serial; b->games = games;
    snprintf(b->entry, sizeof b->entry, "%s", entry && entry[0] ? entry : "-");
    if (serial >= g_ucNext) g_ucNext = serial + 1;
    return 1;
}
/* 0.35: the store file of a campaign. Every byte that is no plain letter, digit, '-', '_' or space becomes '_', so all Cyrillic names of
   one length shared ONE file (and its record and unit limits). A name changed or cut by that gets its own hash behind it; plain names
   keep the file they had. old = 1: the name up to 0.34. Returns 1 when the two differ. */
static int uh_store_path(const char *dir, const char *campaign, char *out, size_t cap, int old)
{
    char nm[64]; size_t o = 0, n = strlen(campaign);
    uint32_t h = 2166136261u;
    int odd = n >= sizeof nm;
    for (size_t i = 0; i < n; i++) {
        char c = campaign[i];
        int plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ' ';
        h = (h ^ (uint8_t)c) * 16777619u;
        if (!plain) odd = 1;
        if (o + 1 < sizeof nm) nm[o++] = plain ? c : '_';
    }
    while (o && nm[o - 1] == ' ') o--;
    nm[o] = 0;
    if (odd && !old) snprintf(out, cap, "%s\\%s_%08x.txt", dir, o ? nm : "campaign", (unsigned)h);
    else snprintf(out, cap, "%s\\%s.txt", dir, o ? nm : "campaign");
    return odd;
}
/* opens the store file for reading; a file under the old name is taken over by the first campaign that asks (renamed: one owner).
   0.37: an old name with letters in it ("Test_ A" for "Test: A") can be a plain campaign's own file: copied then, never taken away */
static FILE *uh_store_open(const char *dir, const char *campaign)
{
    char path[MAX_PATH + 80], was[MAX_PATH + 88], end[5];
    int odd = uh_store_path(dir, campaign, path, sizeof path, 0);
    snprintf(was, sizeof was, "%s.new", path);                            /* 0.51: newer than the file, if it is whole: its last line is "e" */
    FILE *w = fopen(was, "rb");
    if (w) {
        int whole = !fseek(w, -5, SEEK_END) && fread(end, 1, 5, w) == 5 && !memcmp(end, "\r\ne\r\n", 5);
        fclose(w);
        if (!whole) DeleteFileA(was);                                     /* the game ended while it was written: never the record */
        else if (!MoveFileExA(was, path, MOVEFILE_REPLACE_EXISTING)) return fopen(was, "r");
    } else if (GetFileAttributesA(was) != INVALID_FILE_ATTRIBUTES) return NULL;      /* it is there but can not be read now: the older file is not the record */
    FILE *f = fopen(path, "r");
    if (f || !odd) return f;
    uh_store_path(dir, campaign, was, sizeof was, 1);
    int letters = 0;
    for (const char *c = strrchr(was, '\\') + 1; *c && strcmp(c, ".txt"); c++) letters |= (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z');
    return (letters ? CopyFileA(was, path, TRUE) : MoveFileExA(was, path, 0)) ? fopen(path, "r") : NULL;
}
/* 0.51: is there a file of this campaign (uh_store_open could not open it: another program has it) */
static int uh_store_there(const char *dir, const char *campaign)
{
    char p[MAX_PATH + 80];
    int odd = uh_store_path(dir, campaign, p, sizeof p, 0);
    char q[MAX_PATH + 88]; snprintf(q, sizeof q, "%s.new", p);
    if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES || GetFileAttributesA(q) != INVALID_FILE_ATTRIBUTES) return 1;
    if (!odd) return 0;
    uh_store_path(dir, campaign, p, sizeof p, 1);
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}
/* 0.51: only a file that is whole and on the disk takes the place of the old one (a full drive shows first when it is flushed or closed) */
static int uh_store_close(FILE *f, const char *tmp, const char *path)
{
    int ok = fputs("e\n", f) >= 0 && !fflush(f) && !ferror(f) && !_commit(_fileno(f));
    if (fclose(f)) ok = 0;
    if (!ok) { DeleteFileA(tmp); return 0; }
    return MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;        /* whole, but another program has the old one: it stays for uh_store_open */
}
static void uc_path(const char *campaign, char *out, size_t cap) { uh_store_path(g_ucDir, campaign, out, cap, 0); }
static int uc_load(const char *campaign)                                  /* 0 = the file is there but can not be read now (0.51) */
{
    char line[256];
    g_nucb = 0; g_ucNext = 1;
    snprintf(g_ucCamp, sizeof g_ucCamp, "%s", campaign);
    FILE *f = uh_store_open(g_ucDir, campaign);
    if (!f) return !uh_store_there(g_ucDir, campaign);
    while (fgets(line, sizeof line, f)) {
        int s, g; char e[UC_ENTRY_MAX];
        if (line[0] == 'n' && sscanf(line, "n\t%d", &s) == 1) { if (s > g_ucNext && s < 100000000) g_ucNext = s; }
        else if (line[0] == 'p' && sscanf(line, "p\t%d\t%d\t%79s", &s, &g, e) == 3 && s > 0 && g >= 0 && uc_find_buy(s) < 0) uc_add_buy(s, g, e);
    }
    int bad = ferror(f);
    fclose(f);
    return !bad;
}
static int uc_save(void)
{
    char path[MAX_PATH + 80], tmp[MAX_PATH + 88];
    if (!g_ucCamp[0] || !g_ucDir[0]) return 0;
    CreateDirectoryA(g_ucDir, NULL);
    uc_path(g_ucCamp, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "v\t1\tGEM UnitHistory unit caps: n = next serial, p = a counted squad (serial, played games when counted, unit set entry); its men carry the tag %s<serial>\n", cfg_ucTag);
    fprintf(f, "n\t%d\n", g_ucNext);
    for (int i = 0; i < g_nucb; i++) fprintf(f, "p\t%d\t%d\t%s\n", g_ucb[i].serial, g_ucb[i].games, g_ucb[i].entry);
    return uh_store_close(f, tmp, path);
}

/* the rules of the header on a fully loaded army; sq[i].serial 0 = no uc_ tag on any of its units.
   Returns the number of lines added + dropped (0 = the file is unchanged). New serials are written into sq[i] (fresh = 1). */
static int uc_reconcile(UcSq *sq, int n, int games, int *added, int *healed, int *dropped)
{
    int ch = 0; *added = *healed = *dropped = 0;
    for (int i = 0; i < n; i++) {                                   /* tagged squads the file lacks */
        sq[i].fresh = 0;
        if (sq[i].serial > 0) {
            if (uc_find_buy(sq[i].serial) < 0 && uc_add_buy(sq[i].serial, games, sq[i].entry)) { (*healed)++; ch++; }
            else if (sq[i].serial >= g_ucNext) g_ucNext = sq[i].serial + 1;
        }
    }
    for (int j = g_nucb - 1; j >= 0; j--) {                          /* this turn's (or a later turn's) lines with no squad */
        if (g_ucb[j].games < games) continue;
        int here = 0;
        for (int i = 0; i < n && !here; i++) here = sq[i].serial == g_ucb[j].serial;
        if (here) continue;
        memmove(&g_ucb[j], &g_ucb[j + 1], sizeof g_ucb[0] * (size_t)(g_nucb - j - 1));
        g_nucb--; (*dropped)++; ch++;
    }
    for (int i = 0; i < n; i++)                                      /* untagged squads: counted now */
        if (sq[i].serial <= 0 && g_nucb < UC_MAXBUY) {
            sq[i].serial = g_ucNext++;
            sq[i].fresh = 1;
            uc_add_buy(sq[i].serial, games, sq[i].entry);
            (*added)++; ch++;
        }
    return ch;
}

/* per pool: in the army now, and used in the campaign (the file's lines + squads in the army the file does not hold yet) */
static void uc_counts(const UcSq *sq, int n, int *present, int *used)
{
    for (int p = 0; p < g_nucp; p++) { present[p] = used[p] = 0; }
    for (int j = 0; j < g_nucb; j++) {
        UcMask m = uc_mask(g_ucb[j].entry);
        for (int p = 0; p < g_nucp; p++) if UC_HAS(m, p) used[p]++;
    }
    for (int i = 0; i < n; i++) {
        int inFile = sq[i].serial > 0 && uc_find_buy(sq[i].serial) >= 0;
        for (int p = 0; p < g_nucp; p++) if UC_HAS(sq[i].mask, p) { present[p]++; if (!inFile) used[p]++; }
    }
}

/* the first pool that refuses one more of this entry; 0 = none. Writes the reason. */
static int uc_block(const char *entry, const int *present, const int *used, int limitsOn, char *why, size_t cap)
{
    UcMask m = uc_mask(entry);
    for (int p = 0; p < g_nucp; p++) {
        if (!UC_HAS(m, p)) continue;
        if (g_ucp[p].cap && present[p] >= g_ucp[p].cap) { uc_fmt(why, cap, cfg_ucCapText, present[p], g_ucp[p].cap); return p + 1; }
        if (limitsOn && g_ucp[p].limit && used[p] >= g_ucp[p].limit) { uc_fmt(why, cap, cfg_ucLimText, g_ucp[p].limit, used[p]); return p + 1; }
    }
    return 0;
}

/* a tag text "uc_<digits>" -> serial, 0 = not one */
static int uc_tag_serial(const char *t, size_t n)
{
    size_t pl = strlen(cfg_ucTag);
    if (n <= pl || memcmp(t, cfg_ucTag, pl) || !all_digits(t + pl, n - pl)) return 0;
    return to_int(t + pl, n - pl);
}
static int uc_serial_of_container(const uint8_t *c)
{
    if (!container_ok(c)) return 0;
    const uint8_t *b = *(uint8_t *const *)(c + TC_VEC_BEG), *e = *(uint8_t *const *)(c + TC_VEC_END);
    if (!b || e < b || (size_t)(e - b) > 4096 * TAG_SIZE || (size_t)(e - b) % TAG_SIZE) return 0;
    int best = 0;
    for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        const char *txt = ms_text(s, 64);
        if (!txt) continue;
        int v = uc_tag_serial(txt, s->size);
        if (v > 0 && (!best || v < best)) best = v;
    }
    return best;
}

/* ---- finder: the buy card's "DLC locked" virtual ---- */
typedef void (*StrCopyFn)(MsString *dst, const MsString *src);
static int       g_ucSlot = -1, g_okUc;
static uint32_t  O_CARD_ENTRY;
static uint8_t  *g_ucCanBuy, *g_ucDlcFn;
static StrCopyFn g_ucStrCopy;
static const char *uc_find(void)
{
    g_okUc = 0; g_ucSlot = -1;
    if (!V_REINP) V_REINP = find_vtable_rtti(".?AVeGUI_ReinforcementsPortrait@GUI2@@");
    if (!V_REINP) return "buy card class not found";
    /* can buy: mov rax,[rcx] ; lea rdx,[rsp+X] ; (empty std::string) ; call [rax+SLOT_A] ; test al,al ; jne ; mov rax,[rbx] ; lea rdx ; mov rcx,rbx ; call [rax+SLOT_B] ; test al,al ; jne */
    uint8_t *cb = sig_unique("40 53 48 83 EC 40 48 8B 01 48 8D 54 24 ?? 0F 57 C0 48 C7 44 24 ?? 00 00 00 00 0F 11 44 24 ?? 48 8B D9 48 C7 44 24 ?? 0F 00 00 00 "
                             "C6 44 24 ?? 00 FF 90 ?? ?? ?? ?? 84 C0 75 ?? 48 8B 03 48 8D 54 24 ?? 48 8B CB FF 90 ?? ?? ?? ?? 84 C0 75", "buy card can-buy");
    if (!cb) return "can-buy check not found";
    uint32_t sa = rd32(cb + 50), sb = rd32(cb + 71);
    if ((sa & 7) || (sb & 7) || sa < 0x200 || sb < 0x200 || sa > 0x400 || sb > 0x400 || sa == sb) return "can-buy slots odd";
    /* DLC locked: mov rax,[rcx+ENTRY] ; mov rbx,rdx ; cmp byte [rax+OWNED],0 ; je ; xor al,al ; ret | lea rcx,[key] ; call LocEntry ; mov rcx,rax ; call LocText ; mov rdx,rax ; lea rcx,[rsp+20] ; call string copy */
    uint8_t *dl = sig_unique("40 53 48 83 EC 40 48 8B 81 ?? ?? ?? ?? 48 8B DA 80 B8 ?? ?? ?? ?? 00 74 ?? 32 C0 48 83 C4 40 5B C3 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D0 48 8D 4C 24 20 E8",
                             "buy card DLC lock");
    if (!dl) return "DLC lock virtual not found";
    uint8_t *key = rel32_target(dl + 33, 3, 7), *dlcKey = find_cstr("main_menu2/dynamic_campaign/dlc_locked_hint");
    if (!dlcKey || key != dlcKey) return "DLC lock virtual: not the DLC hint";
    uint32_t ent = rd32(dl + 9);
    if (ent < 0x200 || ent > 0x800 || (ent & 7)) return "card entry offset odd";
    uint8_t *cp = rel32_target(dl + 61, 1, 5);
    if (!fn_is(cp, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 33 C0 0F 57 C0 0F 11 01 48 89 41 10 48 8B D9 48 89 41 18 48 8B EA 48 83 7A 18 0F", "std::string copy"))
        return "string copy not recognised";
    /* the slot: the can-buy's second slot must hold the DLC function in the card class (or another dll's hook in front of it) */
    int slot = -1;
    for (int i = 0; i < 100; i++) if (V_REINP[i] == (void *)dl) { slot = i; break; }
    if (slot >= 0 && (uint32_t)slot * 8 != sb && (uint32_t)slot * 8 != sa) return "DLC lock virtual sits in another slot than the can-buy asks";
    if (slot < 0) {
        if (in_text(V_REINP[sb / 8])) return "the can-buy's slot holds other engine code";
        slot = (int)(sb / 8);
        logf_("  unit caps: slot %d of the buy card already holds another dll's hook - chained", slot);
    }
    g_ucCanBuy = cb; g_ucDlcFn = dl; g_ucSlot = slot; O_CARD_ENTRY = ent; g_ucStrCopy = (StrCopyFn)cp;
    g_okUc = 1;
    return NULL;
}

#ifdef UH_TEST
/* offline: the finder on the mapped exe */
static int uc_selftest_exe(void)
{
    int bad = 0;
    const char *e = uc_find();
    printf("  unit caps (0.24): %s | can-buy %llX locked virtual slot %d (%llX) entry +%X string copy %llX\n", e ? e : "found", g_ucCanBuy ? EXE_OFF(g_ucCanBuy) : 0ULL,
           g_ucSlot, g_ucDlcFn ? EXE_OFF(g_ucDlcFn) : 0ULL, O_CARD_ENTRY, g_ucStrCopy ? EXE_OFF(g_ucStrCopy) : 0ULL);
    if (e) bad = 1;
    if (g_timestamp == 0x6AFC6D57 && !(g_okUc && EXE_OFF(g_ucCanBuy) == 0x194C00 && EXE_OFF(g_ucDlcFn) == 0x195D00 && g_ucSlot == 75 && O_CARD_ENTRY == 0x2E8 &&
          EXE_OFF(g_ucStrCopy) == 0xB8BA0)) { printf("  FAIL: 0.24 unit caps differ from the 1.069 notes\n"); bad = 1; }
    return bad;
}

static void uc_t_army(UcSq *sq, int *n, const char *entry, int serial)
{
    memset(&sq[*n], 0, sizeof sq[*n]);
    snprintf(sq[*n].entry, sizeof sq[*n].entry, "%s", entry);
    sq[*n].mask = uc_mask(entry); sq[*n].serial = serial;
    (*n)++;
}
/* offline: pools, texts, the counting rules through a campaign, the file */
static int uc_selftest_logic(void)
{
    int bad = 0;
    static const char sec[] = "Enabled=1\0Limits=1\0ChapterMaster=1,3,sm_squad_chapter_command\0Bad=x\0Zero=0,0,a\0Knights=0,2,ig_knight_*, tg_knight_*\0"
                              "Neg=-1,2,a\0; note=1,1,a\0\0";
    uc_parse_section(sec);
    int p1 = g_nucp == 2 && !strcmp(g_ucp[0].name, "ChapterMaster") && g_ucp[0].cap == 1 && g_ucp[0].limit == 3 && !strcmp(g_ucp[1].name, "Knights") &&
             g_ucp[1].cap == 0 && g_ucp[1].limit == 2 && !strcmp(g_ucp[1].pats, "ig_knight_*, tg_knight_*");
    int p2 = uc_mlo(uc_mask("sm_squad_chapter_command(sm)")) == 1 && uc_mlo(uc_mask("sm_squad_chapter_command")) == 1 && uc_mlo(uc_mask("SM_SQUAD_CHAPTER_COMMAND(sm)")) == 1 &&
             uc_mlo(uc_mask("sm_squad_chapter_command_lr(sm)")) == 0 && uc_mlo(uc_mask("tg_knight_lancer(tg)")) == 2 && uc_mlo(uc_mask("ig_knight_paladin")) == 2 && uc_mlo(uc_mask("-")) == 0 &&
             uc_mlo(uc_mask("")) == 0 && uc_mlo(uc_mask("sm_squad_banner(sm)")) == 0 && uc_mlo(uc_mask("(sm)")) == 0;
    char t1[80], t2[80], t3[12];
    uc_fmt(t1, sizeof t1, "Limit reached: %d of %d in your army", 1, 1); uc_fmt(t2, sizeof t2, "%d%% %s %d %d %d", 7, 9); uc_fmt(t3, sizeof t3, "abcdefghijklmnop", 0, 0);
    int p3 = !strcmp(t1, "Limit reached: 1 of 1 in your army") && !strcmp(t2, "7% %s 9 %d %d") && !strcmp(t3, "abcdefghijk");
    int p4 = uc_tag_serial("uc_12", 5) == 12 && !uc_tag_serial("uc_", 3) && !uc_tag_serial("uc_x1", 5) && !uc_tag_serial("uh_3", 4) && !uc_tag_serial("uc_123456789", 12);
    printf("  unit caps (0.24): pools from the ini %s | army names with and without (side) %s | texts %s | tags %s\n", p1 ? "OK" : "FAIL", p2 ? "OK" : "FAIL", p3 ? "OK" : "FAIL", p4 ? "OK" : "FAIL");
    if (!p1 || !p2 || !p3 || !p4) bad = 1;

    UcSq sq[16]; int n, a, h, d, pr[UC_MAXPOOL], us[UC_MAXPOOL]; char why[200];
    const char *cm = "sm_squad_chapter_command(sm)";
    g_nucb = 0; g_ucNext = 1; snprintf(g_ucCamp, sizeof g_ucCamp, "uc test");
    /* turn 4: one bought (not yet tagged): counted, the cap refuses a second, the limit not yet */
    n = 0; uc_t_army(sq, &n, cm, 0); uc_t_army(sq, &n, "sm_squad_scout(sm)", 0);
    int ch = uc_reconcile(sq, n, 4, &a, &h, &d); uc_counts(sq, n, pr, us);
    int c1 = ch && a == 2 && sq[0].serial == 1 && sq[0].fresh && sq[1].serial == 1 + 1 && pr[0] == 1 && us[0] == 1 && uc_block(cm, pr, us, 1, why, sizeof why) == 1 &&
             !strcmp(why, "Limit reached: 1 of 1 in your army");
    /* note: the scout is not in a pool: uc_scan never passes it; here it only shows a squad of no pool is harmless */
    g_nucb = 0; g_ucNext = 1;
    n = 0; uc_t_army(sq, &n, cm, 0);
    uc_reconcile(sq, n, 4, &a, &h, &d);
    /* sold back the same turn: the line goes, nothing used */
    n = 0; ch = uc_reconcile(sq, n, 4, &a, &h, &d); uc_counts(sq, n, pr, us);
    int c2 = ch && d == 1 && g_nucb == 0 && us[0] == 0 && pr[0] == 0 && !uc_block(cm, pr, us, 1, why, sizeof why);
    /* bought again (serial 2), fought, lost in turn 4 -> turn 5: stays used */
    n = 0; uc_t_army(sq, &n, cm, 0); uc_reconcile(sq, n, 4, &a, &h, &d);
    n = 0; ch = uc_reconcile(sq, n, 5, &a, &h, &d); uc_counts(sq, n, pr, us);
    int c3 = !ch && g_nucb == 1 && g_ucb[0].serial == 2 && us[0] == 1 && pr[0] == 0 && !uc_block(cm, pr, us, 1, why, sizeof why);
    /* turn 5: a third bought (serial 3); turn 6: it is alive, a fourth bought (serial 4) and dismissed later: 3 used -> the limit refuses */
    n = 0; uc_t_army(sq, &n, cm, 0); uc_reconcile(sq, n, 5, &a, &h, &d);
    int s3 = sq[0].serial;
    n = 0; uc_t_army(sq, &n, cm, s3); uc_reconcile(sq, n, 6, &a, &h, &d);           /* turn 6, still alive */
    n = 0; uc_t_army(sq, &n, cm, s3); uc_t_army(sq, &n, cm, 0); uc_reconcile(sq, n, 6, &a, &h, &d);
    int s4 = sq[1].serial;
    n = 0; uc_t_army(sq, &n, cm, s3); uc_t_army(sq, &n, cm, s4); uc_reconcile(sq, n, 7, &a, &h, &d);   /* both fought in turn 6 */
    n = 0; uc_t_army(sq, &n, cm, s3); ch = uc_reconcile(sq, n, 7, &a, &h, &d); uc_counts(sq, n, pr, us);   /* serial 4 dismissed in turn 7: still used */
    int c4 = s3 == 3 && s4 == 4 && !ch && g_nucb == 3 && us[0] == 3 && pr[0] == 1 && uc_block(cm, pr, us, 1, why, sizeof why) == 1;
    pr[0] = 0; int blk = uc_block(cm, pr, us, 1, why, sizeof why);
    int c5 = blk == 1 && !strcmp(why, "No more available this campaign: all 3 used") && !uc_block(cm, pr, us, 0, why, sizeof why);
    /* the file */
    char tmpd[MAX_PATH]; GetTempPathA(sizeof tmpd, tmpd);
    snprintf(g_ucDir, sizeof g_ucDir, "%suh_caps_test", tmpd);
    int saved = uc_save(); int nb = g_nucb, nx = g_ucNext;
    g_nucb = 0; g_ucNext = 1; uc_load("uc test");
    int c6 = saved && g_nucb == nb && g_ucNext == nx && g_ucb[2].serial == 4 && g_ucb[2].games == 6 && !strcmp(g_ucb[2].entry, cm) && !strcmp(g_ucCamp, "uc test");
    /* an older save (turn 5, holding serial 3 only): what was bought from turn 5 on and is not in it goes; serial 2 (turn 4) stays */
    n = 0; uc_t_army(sq, &n, cm, s3); ch = uc_reconcile(sq, n, 5, &a, &h, &d); uc_counts(sq, n, pr, us);
    int c7 = ch && d == 1 && g_nucb == 2 && uc_find_buy(4) < 0 && uc_find_buy(2) >= 0 && uc_find_buy(3) >= 0 && us[0] == 2;
    /* back on the later save: serial 4's squad is in it again (alive there) -> its line comes back from the tag; new serials stay above it */
    n = 0; uc_t_army(sq, &n, cm, s3); uc_t_army(sq, &n, cm, s4); ch = uc_reconcile(sq, n, 7, &a, &h, &d);
    int h1 = h, g4 = uc_find_buy(4) >= 0 ? g_ucb[uc_find_buy(4)].games : -1;
    n = 0; uc_t_army(sq, &n, cm, s3); uc_t_army(sq, &n, cm, s4); uc_t_army(sq, &n, cm, 0); uc_reconcile(sq, n, 7, &a, &h, &d);
    int c8 = ch && h1 == 1 && g4 == 7 && g_nucb == 4 && uc_find_buy(4) >= 0 && sq[2].serial == 5;
    char path[MAX_PATH + 80]; uc_path("uc test", path, sizeof path); DeleteFileA(path); RemoveDirectoryA(g_ucDir);
    printf("  unit caps (0.24): bought + cap %s | sold back %s | lost in battle stays %s | limit reached %s | limit text %s | file %s | older save %s | tag brings a line back %s\n",
           c1 ? "OK" : "FAIL", c2 ? "OK" : "FAIL", c3 ? "OK" : "FAIL", c4 ? "OK" : "FAIL", c5 ? "OK" : "FAIL", c6 ? "OK" : "FAIL", c7 ? "OK" : "FAIL", c8 ? "OK" : "FAIL");
    if (!c1 || !c2 || !c3 || !c4 || !c5 || !c6 || !c7 || !c8) bad = 1;
    g_nucp = 0; g_nucb = 0; g_ucNext = 1; g_ucCamp[0] = 0; g_ucDir[0] = 0;
    return bad;
}
#endif
