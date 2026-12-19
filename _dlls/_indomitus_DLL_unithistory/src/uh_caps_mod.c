/* GEM UnitHistory 0.25: unit limits written in the mod's conquest rosters, and the count on a rare unit's buy card.
 * Alex, Dec 14 2026: "how do players know how many they get? and can we set limits in a mod file"
 *
 * Mod file: a row of resource\set\multiplayer\units\conquest\units_*.set carries the limit in its comment (the engine never
 * reads comments, so nothing in the game changes):
 *     ("squad_with9types_conquest" side(sm) ... name(sm_squad_chapter_command) ...) ; 1805 ; LIMIT army 1 campaign 3
 *   army N      at most N of it in the army at once                (left out = no cap)
 *   campaign N  at most N bought in the whole campaign              (left out = no limit)
 *   pool NAME   rows with the same pool share one count (the numbers of its first row)
 * LIMIT in capitals, after a ';'. A row commented out (";//(...") is not read. The ini [UnitCaps] lines still work and win:
 * a row whose unit an ini pool already holds is skipped (logged).
 * Which mods: the ones game.log says the game switched on ("Mod: activate mod <name>" -> <game>\mods\<name>, or
 * mod_<id> -> <steamapps>\workshop\content\400750\<id>). Loose files only: a mod whose set folder is packed into a .pak is
 * not read (logged). Read once, on the first army page event (game.log has the mod lines by then).
 *
 * Card count: the hint (tooltip) of a card that can be bought is empty (card vt[59] exe+0x194CB0 sets it to "" through
 * SetHint exe+0x196D50 on 1.069; a locked card gets its reason there). After vt[59], a card of a pool whose hint is empty
 * gets "Rare: x of y in your army" / "z of w left this campaign".
 *
 * 0.26 rare border (Alex, Dec 14 2026: "can rare units have a special border for their unitcards"): UnitPortraitView.xml
 * has a hidden picture "uc_rare" (frame_rare.png) over the frame; after vt[59] of a buy card (entry +0x2E8) or of an army
 * card (veterans / stage: squad id -> record -> entry; the two classes share vt[59] exe+0x194CB0) the dll sets it active
 * when the unit is in a pool, through the engine's SetActive exe+0xED4F0 (what vt[59] uses for "is_locked").
 * 0.30 (Alex: "limited unit just gets a thin gold border, rare (1 or 2) gets a thin purple border"): "uc_limited" (gold) for
 * any limited unit, "uc_rare" (purple) instead when one of its pools has an army or campaign number of 1..RareMax.
 */

#define UC_INFOCAP_DEF "Rare: %d of %d in your army"
#define UC_INFOLIM_DEF "%d of %d left this campaign"
#define UC_ROSTERS     "resource\\set\\multiplayer\\units\\conquest\\units_*.set"
#define UC_APPID       "400750"
static int  cfg_ucMod = 1, cfg_ucInfo = 1;
static char cfg_ucInfoCap[200] = UC_INFOCAP_DEF, cfg_ucInfoLim[200] = UC_INFOLIM_DEF;
static char cfg_ucInfoCapA[4][200], cfg_ucInfoLimA[4][200], g_ucInfoCapBase[200] = UC_INFOCAP_DEF, g_ucInfoLimBase[200] = UC_INFOLIM_DEF;
/* 0.32: number of %d in a text, -1 = another % conversion (such a text is never used) */
static int uc_pctd(const char *t)
{
    int n = 0;
    for (; t && *t; t++)
        if (*t == '%') { if (t[1] == 'd') n++; else if (t[1] != '%') return -1; t++; if (!*t) break; }
    return n;
}
/* 0.32: gem_cm_uc_<what>_<army> of the language files, the ini's <Key>_<army>, gem_cm_uc_<what>, the ini's <Key>.
   A language text is used only with as many %d as the ini text it stands in for. */
static const char *uc_loc(const char *what, int i, const char *iniA, const char *base)
{
    char k[48];
    const char *t, *ini = i >= 0 && iniA[0] ? iniA : base;
    int want = uc_pctd(ini);
    if (i >= 0) {
        snprintf(k, sizeof k, "gem_cm_uc_%s_%s", what, UC_ARMIES[i]);
        if ((t = loc_word(k, NULL)) && t[0] && uc_pctd(t) == want) return t;
        if (iniA[0]) return iniA;
    }
    snprintf(k, sizeof k, "gem_cm_uc_%s", what);
    if ((t = loc_word(k, NULL)) && t[0] && uc_pctd(t) == want) return t;
    return base;
}
static void uc_set_army(const char *army)       /* 0.31: <key>_<army>, else the plain key; 0.32: the language files first */
{
    int i = -1;
    for (int k = 0; k < 4; k++) if (!strcmp(army, UC_ARMIES[k])) i = k;
    if (i == g_ucArmyIdx) return;
    g_ucArmyIdx = i;
    snprintf(cfg_ucCapText, sizeof cfg_ucCapText, "%s", uc_loc("cap", i, i >= 0 ? cfg_ucCapA[i] : "", g_ucCapBase));
    snprintf(cfg_ucLimText, sizeof cfg_ucLimText, "%s", uc_loc("limit", i, i >= 0 ? cfg_ucLimA[i] : "", g_ucLimBase));
    snprintf(cfg_ucInfoCap, sizeof cfg_ucInfoCap, "%s", uc_loc("infocap", i, i >= 0 ? cfg_ucInfoCapA[i] : "", g_ucInfoCapBase));
    snprintf(cfg_ucInfoLim, sizeof cfg_ucInfoLim, "%s", uc_loc("infolimit", i, i >= 0 ? cfg_ucInfoLimA[i] : "", g_ucInfoLimBase));
}
static int  g_ucIniPools;                        /* pools 0 .. g_ucIniPools-1 come from the ini */
static char cfg_ucBorder[32] = "uc_limited";     /* 0.26 / 0.30: frame widget of a limited unit ("" = none) */
static char cfg_ucBorder1[32] = "uc_rare";       /* 0.29 / 0.30: frame of a rare unit, a limit of 1..RareMax ("" = the Border frame) */

/* ---- one roster row ---- */
static int uc_word(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    while (s[n] && (isalnum((unsigned char)s[n]) || s[n] == '_' || s[n] == '-' || s[n] == '.')) n++;
    if (!n || n >= cap) return 0;
    memcpy(out, s, n); out[n] = 0;
    return (int)n;
}
/* "key(value)" in the code part of a row */
static int uc_arg(const char *code, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    for (const char *p = code; (p = strstr(p, key)) != NULL; p += kl) {
        if (p > code && (isalnum((unsigned char)p[-1]) || p[-1] == '_')) continue;
        if (p[kl] != '(') continue;
        int n = uc_word(p + kl + 1, out, cap);
        if (n && p[kl + 1 + n] == ')') return 1;
    }
    return 0;
}
/* a block header {"ENTRY" (vehicles, guns): the entry name; 0 = not one */
static int uc_block_name(const char *s, char *out, size_t cap)
{
    while (*s == ' ' || *s == '\t') s++;
    if (s[0] != '{' || s[1] != '"') return 0;
    size_t n = strcspn(s + 2, "\"\r\n");
    if (!n || n >= cap || s[2 + n] != '"') return 0;
    memcpy(out, s + 2, n); out[n] = 0;
    return 1;
}
/* 1 = a LIMIT line (entry, numbers, pool), 0 = no LIMIT on it, -1 = a LIMIT that is not understood.
   A one-line squad row: the entry = name(X)(side). In a vehicle / gun block {"X" ... }: the entry = X (block = X, or the
   header line itself). */
/* nth = which LIMIT of the line (0.27: a line may carry several, e.g. a family cap and its own campaign total) */
static int uc_row_n(const char *line, const char *block, int nth, char *entry, size_t ecap, int *army, int *camp, char *pool, size_t pcap)
{
    char ln[1024];
    size_t n = strcspn(line, "\r\n");
    if (n >= sizeof ln) n = sizeof ln - 1;
    memcpy(ln, line, n); ln[n] = 0;
    const char *s = ln;
    while (*s == ' ' || *s == '\t') s++;
    char hdr[64];
    int isHdr = uc_block_name(s, hdr, sizeof hdr);
    if (s[0] == ';' || !s[0]) return 0;                             /* comment lines: ";//(" rows are commented out */
    if (!isHdr && !(s[0] == '(' && s[1] == '"') && !(block && block[0])) return 0;
    const char *lim = NULL;
    for (const char *p = strchr(s, ';'); p; p = strchr(p + 1, ';')) {
        const char *q = p + 1;
        while (*q == ' ' || *q == '\t') q++;
        if (!strncmp(q, "LIMIT", 5) && (q[5] == ' ' || q[5] == '\t' || !q[5] || q[5] == ';')) { if (nth-- == 0) { lim = q + 5; break; } }
    }
    if (!lim) return 0;
    char code[1024];
    size_t cl = strcspn(s, ";");
    memcpy(code, s, cl); code[cl] = 0;
    char name[64], side[16];
    int hasSide = 0;
    if (uc_arg(code, "name", name, sizeof name)) hasSide = uc_arg(code, "side", side, sizeof side);
    else if (isHdr) snprintf(name, sizeof name, "%s", hdr);
    else if (block && block[0]) snprintf(name, sizeof name, "%s", block);
    else return -1;
    *army = 0; *camp = 0; pool[0] = 0;
    int got = 0;
    for (const char *t = lim; ; ) {
        while (*t == ' ' || *t == '\t') t++;
        if (!*t || *t == ';') break;
        char w[32];
        int wl = uc_word(t, w, sizeof w);
        if (!wl) return -1;
        t += wl;
        while (*t == ' ' || *t == '\t') t++;
        if (!strcmp(w, "army") || !strcmp(w, "campaign")) {
            char *end; long v = strtol(t, &end, 10);
            if (end == t || v < 0 || v > 999) return -1;
            if (w[0] == 'a') *army = (int)v; else *camp = (int)v;
            t = end; got = 1;
        } else if (!strcmp(w, "pool")) {
            int pl = uc_word(t, pool, pcap);
            if (!pl) return -1;
            t += pl;
        } else return -1;
    }
    if (!got || (!*army && !*camp)) return -1;
    if (hasSide) snprintf(entry, ecap, "%s(%s)", name, side); else snprintf(entry, ecap, "%s", name);
    if (!pool[0]) snprintf(pool, pcap, "%s", name);
    return 1;
}

static int uc_row(const char *line, const char *block, char *entry, size_t ecap, int *army, int *camp, char *pool, size_t pcap)
{
    return uc_row_n(line, block, 0, entry, ecap, army, camp, pool, pcap);
}

/* rows into pools, built in `out` (copies of the ini pools first); returns the rows taken */
static int uc_mod_text(const char *text, const char *file, UcPool *out, int *nout)
{
    int rows = 0, lineNo = 0;
    char block[64] = "";
    for (const char *l = text; *l; ) {
        lineNo++;
        char entry[UC_ENTRY_MAX], pool[32]; int army, camp;
        if (!uc_block_name(l, block, sizeof block)) {
            const char *s = l; while (*s == ' ' || *s == '\t') s++;
            if (*s == '}') block[0] = 0;
        }
        for (int nth = 0; nth < 8; nth++) {
        int r = uc_row_n(l, block, nth, entry, sizeof entry, &army, &camp, pool, sizeof pool);
        if (!r) break;
        if (r < 0) logf_("unit caps: %s line %d: LIMIT not understood (wanted: ; LIMIT army N campaign N [pool NAME], N 0-999, not both 0) - ignored", file, lineNo);
        if (r > 0) {
            int iniHit = -1;
            for (int i = 0; i < g_ucIniPools && iniHit < 0; i++) if (uc_pool_has(&out[i], entry)) iniHit = i;
            if (iniHit >= 0) logf_("unit caps: %s line %d: %s is in the ini pool %s - the ini numbers are used", file, lineNo, entry, out[iniHit].name);
            else {
                int k = -1;
                for (int i = g_ucIniPools; i < *nout; i++) if (!_stricmp(out[i].name, pool)) { k = i; break; }
                if (k < 0 && *nout >= UC_MAXPOOL) logf_("unit caps: %s line %d: more than %d pools - %s not read", file, lineNo, UC_MAXPOOL, entry);
                else if (k < 0) {
                    UcPool *p = &out[(*nout)++];
                    memset(p, 0, sizeof *p);
                    snprintf(p->name, sizeof p->name, "%s", pool);
                    p->cap = army; p->limit = camp;
                    snprintf(p->pats, sizeof p->pats, "%s", entry);
                    rows++;
                } else {
                    UcPool *p = &out[k];
                    if (in_list(p->pats, entry)) { /* the same row twice: nothing to add */ }
                    else if (strlen(p->pats) + 2 + strlen(entry) >= sizeof p->pats) logf_("unit caps: %s line %d: pool %s is full - %s not added", file, lineNo, pool, entry);
                    else { strcat(p->pats, ", "); strcat(p->pats, entry); rows++; }
                    if (p->cap != army || p->limit != camp)
                        logf_("unit caps: %s line %d: %s has other numbers than the first row of pool %s (army %d campaign %d) - those are used", file, lineNo, entry, pool, p->cap, p->limit);
                }
            }
        }
        }
        l += strcspn(l, "\n");
        if (*l) l++;
    }
    return rows;
}

/* whole file (max 8 MB), NUL-ended; free() it */
static char *uc_read_file(const char *path, size_t *len)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    DWORD sz = GetFileSize(h, NULL), got = 0;
    if (sz == INVALID_FILE_SIZE || sz > 8u << 20) { CloseHandle(h); return NULL; }
    char *b = (char *)malloc(sz + 1);
    if (b && !ReadFile(h, b, sz, &got, NULL)) got = 0;
    CloseHandle(h);
    if (!b) return NULL;
    b[got] = 0;
    for (DWORD i = 0; i < got; i++) if (!b[i]) b[i] = ' ';
    if (len) *len = got;
    return b;
}

/* the mods game.log says are switched on now (activate / disable lines in order) */
static int uc_active_mods(const char *gamelog, char names[][64], int max)
{
    char *t = uc_read_file(gamelog, NULL);
    if (!t) return -1;
    int n = 0;
    for (const char *p = t; (p = strstr(p, "Mod: ")) != NULL; p += 5) {
        int act = !strncmp(p + 5, "activate mod ", 13), dis = !strncmp(p + 5, "disable mod ", 12);
        if (!act && !dis) continue;
        const char *nm = p + 5 + (act ? 13 : 12);
        char w[64]; size_t l = strcspn(nm, "\r\n");
        while (l && nm[l - 1] == ' ') l--;
        if (!l || l >= sizeof w) continue;
        memcpy(w, nm, l); w[l] = 0;
        int k = -1;
        for (int i = 0; i < n; i++) if (!_stricmp(names[i], w)) { k = i; break; }
        if (act && k < 0 && n < max) strcpy(names[n++], w);
        if (dis && k >= 0) { for (int i = k; i < n - 1; i++) strcpy(names[i], names[i + 1]); n--; }
    }
    free(t);
    return n;
}

static int uc_is_dir(const char *p) { DWORD a = GetFileAttributesA(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }

/* the folder of a mod by its game name; 0 = not found */
static int uc_mod_dir(const char *root, const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s\\mods\\%s", root, name);
    if (uc_is_dir(out)) return 1;
    if (!_strnicmp(name, "mod_", 4)) {
        char lib[MAX_PATH]; snprintf(lib, sizeof lib, "%s", root);       /* <steamapps>\common\<game> -> <steamapps> */
        for (int i = 0; i < 2; i++) { char *s = strrchr(lib, '\\'); if (!s) return 0; *s = 0; }
        snprintf(out, cap, "%s\\workshop\\content\\" UC_APPID "\\%s", lib, name + 4);
        if (uc_is_dir(out)) return 1;
    }
    return 0;
}

/* reads the LIMIT rows of the switched-on mods into the pools. root = the game folder, gamelog = game.log */
static void uc_mod_load(const char *root, const char *gamelog)
{
    if (!cfg_ucMod) return;
    static char names[16][64];
    int nm = uc_active_mods(gamelog, names, 16);
    if (nm < 0) { logf_("unit caps: mod files not read: %s could not be read", gamelog); return; }
    if (!nm) { logf_("unit caps: mod files not read: no \"Mod: activate mod\" line in %s", gamelog); return; }
    static UcPool out[UC_MAXPOOL];
    int nout = g_nucp;
    memcpy(out, g_ucp, sizeof(UcPool) * (size_t)g_nucp);
    for (int m = 0; m < nm; m++) {
        char dir[MAX_PATH];
        if (!uc_mod_dir(root, names[m], dir, sizeof dir)) { logf_("unit caps: mod %s: folder not found", names[m]); continue; }
        char pat[MAX_PATH + 64]; snprintf(pat, sizeof pat, "%s\\" UC_ROSTERS, dir);
        WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
        int files = 0, rows = 0;
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                char fp[MAX_PATH * 2]; snprintf(fp, sizeof fp, "%.*s%s", (int)(strrchr(pat, '\\') - pat + 1), pat, fd.cFileName);
                char *t = uc_read_file(fp, NULL);
                if (!t) { logf_("unit caps: %s could not be read", fp); continue; }
                files++;
                rows += uc_mod_text(t, fd.cFileName, out, &nout);
                free(t);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        if (!files) {
            char pak[MAX_PATH + 32]; snprintf(pak, sizeof pak, "%s\\resource\\gamelogic.pak", dir);
            if (GetFileAttributesA(pak) != INVALID_FILE_ATTRIBUTES) logf_("unit caps: mod %s: its set folder is packed (gamelogic.pak) - LIMIT rows are read from loose files only", names[m]);
            else VLOG(20, "unit caps: mod %s: no conquest roster (units_*.set)", names[m]);
        } else logf_("unit caps: mod %s: %d LIMIT row(s) in %d roster file(s)", names[m], rows, files);
    }
    for (int i = g_nucp; i < nout; i++) logf_("  pool %-20s in the army at once %d, per campaign %d (0 = no rule): %s (mod file)", out[i].name, out[i].cap, out[i].limit, out[i].pats);
    /* publish: new pools are written before the count that makes them visible (the card hooks read without a lock) */
    for (int i = g_nucp; i < nout; i++) g_ucp[i] = out[i];
    MemoryBarrier();
    g_nucp = nout;
}

/* ---- the count on a card that can be bought ---- */
static int uc_info(UcMask mask, const int *present, const int *used, int limitsOn, char *out, size_t cap)
{
    size_t o = 0; int lines = 0;
    out[0] = 0;
    for (int p = 0; p < g_nucp && lines < 4; p++) {
        if (!UC_HAS(mask, p)) continue;
        char l[220];
        if (g_ucp[p].cap) {
            uc_fmt(l, sizeof l, cfg_ucInfoCap, present[p], g_ucp[p].cap);
            o += (size_t)snprintf(out + o, o < cap ? cap - o : 0, "%s%s", lines++ ? "\n" : "", l);
        }
        if (limitsOn && g_ucp[p].limit) {
            int left = g_ucp[p].limit - used[p]; if (left < 0) left = 0;
            uc_fmt(l, sizeof l, cfg_ucInfoLim, left, g_ucp[p].limit);
            o += (size_t)snprintf(out + o, o < cap ? cap - o : 0, "%s%s", lines++ ? "\n" : "", l);
        }
        if (o >= cap) { out[cap - 1] = 0; break; }
    }
    return lines;
}

/* ---- finder: the card's hint setter, the virtual that fills the hint, the hint's offsets ---- */
typedef void (*SetHintFn)(void *hint, const MsString *s);
typedef void (*SetActiveFn)(void *dlg, int on);
static SetActiveFn g_ucSetActive;                /* 0.26 */
static SetHintFn g_ucSetHint;
static uint8_t  *g_ucInfoFn;
static int       g_ucInfoSlot = -1, g_okUcInfo;
static uint32_t  O_CARD_HINT, O_HINT_STR;
static const char *uc_find_info(void)
{
    g_okUcInfo = 0; g_ucInfoSlot = -1;
    if (!g_okUc) return "needs the lock virtual";
    /* SetHint(hint, std::string&): compare with hint+STR, assign, hint->vt[17]. The engine has four such setters (other
       offsets): the card's is the one its hint virtual calls, so it is taken from there */
    Sig ss;
    if (!sig_parse("48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 83 7A 18 0F 48 8D B9 ?? ?? ?? ?? 48 8B DA 48 8B F1", &ss)) return "pattern";
    /* the card virtual that asks the lock slot and calls SetHint(card->hint, "") */
    uint8_t lockCall[6] = { 0xFF, 0x90 }; uint32_t ls = (uint32_t)g_ucSlot * 8; memcpy(lockCall + 2, &ls, 4);
    int slot = -1, foreign = 0; uint32_t ch = 0, hs = 0; uint8_t *fn = NULL, *sh = NULL;
    for (int i = 0; i < 100 && slot < 0; i++) {
        uint8_t *f = (uint8_t *)V_REINP[i];
        if (!in_text(f)) { if (f) foreign++; continue; }
        if (!in_text(f + 0x400)) continue;
        int hasLock = 0;
        for (int k = 0; k < 0x200 && !hasLock; k++) if (!memcmp(f + k, lockCall, 6)) hasLock = 1;
        if (!hasLock) continue;
        for (int k = 0x40; k < 0x400; k++) {
            if (f[k] != 0xE8) continue;
            uint8_t *t = rel32_target(f + k, 1, 5);
            if (!in_text(t) || !in_text(t + ss.n) || !sig_match(t, &ss)) continue;
            for (int b = k - 7; b >= k - 0x40; b--)                     /* mov rcx,[rsi+disp32] before it */
                if (f[b] == 0x48 && f[b + 1] == 0x8B && f[b + 2] == 0x8E) { ch = rd32(f + b + 3); break; }
            if (ch) { slot = i; fn = f; sh = t; hs = rd32(t + 29); }
            break;
        }
    }
    if (slot < 0) return foreign ? "hint virtual not found (another dll holds a slot of the buy card)" : "hint virtual not found";
    if (ch < 0x100 || ch > 0x400 || (ch & 7)) return "card hint offset odd";
    if (hs < 0x20 || hs > 0x400 || (hs & 7)) return "hint string offset odd";
    /* 0.26: SetActive = what it calls for its "is_locked" overlay: mov rcx,[rsi+X] ; test al,al ; je ; mov dl,1 ; call */
    g_ucSetActive = NULL;
    {
        uint8_t *c = scan(fn, 0x400, "48 8B 8E ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? B2 01 E8", NULL);
        uint8_t *sa = c ? rel32_target(c + 17, 1, 5) : NULL;
        Sig as;
        if (sa && in_text(sa) && sig_parse("48 89 5C 24 08 57 48 83 EC 20 48 8B D9 0F B6 FA 8B 49 48 8B C1 D1 E8 83 E0 01 3B C7 74 ?? 83 E1 FD 8D 04 3F 0B C1 48 8B CB 89 43 48 48 8B 03 FF 50 28", &as) &&
            sig_match(sa, &as)) g_ucSetActive = (SetActiveFn)(void *)sa;
        else logf_("  unit caps: SetActive not found in the card refresh - no rare border");
    }
    g_ucSetHint = (SetHintFn)sh; g_ucInfoFn = fn; g_ucInfoSlot = slot; O_CARD_HINT = ch; O_HINT_STR = hs;
    g_okUcInfo = 1;
    return NULL;
}

#ifdef UH_TEST
static int uc_selftest_mod_exe(const char *exePath)
{
    int bad = 0;
    const char *e = uc_find_info();
    printf("  card count (0.25): %s | SetHint %llX hint virtual slot %d (%llX) card hint +%X string +%X | rare border (0.26): SetActive %llX, veterans / stage cards share the virtual: %s / %s\n",
           e ? e : "found", g_ucSetHint ? EXE_OFF(g_ucSetHint) : 0ULL, g_ucInfoSlot, g_ucInfoFn ? EXE_OFF(g_ucInfoFn) : 0ULL, O_CARD_HINT, O_HINT_STR,
           g_ucSetActive ? EXE_OFF(g_ucSetActive) : 0ULL, g_ucInfoSlot >= 0 && V_VETP && V_VETP[g_ucInfoSlot] == (void *)g_ucInfoFn ? "yes" : "NO",
           g_ucInfoSlot >= 0 && V_STAGEP && V_STAGEP[g_ucInfoSlot] == (void *)g_ucInfoFn ? "yes" : "NO");
    if (g_timestamp == 0x6AFC6D57 && !(g_ucSetActive && EXE_OFF(g_ucSetActive) == 0xED4F0 && V_VETP[g_ucInfoSlot] == (void *)g_ucInfoFn &&
                                        V_STAGEP[g_ucInfoSlot] == (void *)g_ucInfoFn)) { printf("  FAIL: 0.26 rare border differs from the 1.069 read\n"); bad = 1; }
    if (e) bad = 1;
    if (g_timestamp == 0x6AFC6D57 && !(g_okUcInfo && EXE_OFF(g_ucSetHint) == 0x196D50 && g_ucInfoSlot == 59 && EXE_OFF(g_ucInfoFn) == 0x194CB0 &&
                                        O_CARD_HINT == 0x1C8 && O_HINT_STR == 0xA8)) { printf("  FAIL: 0.25 card hint differs from the 1.069 read\n"); bad = 1; }
    /* the real mod: game.log of this PC + the switched-on mods' rosters */
    char root[MAX_PATH]; snprintf(root, sizeof root, "%s", exePath);
    for (int i = 0; i < 3; i++) { char *s = strrchr(root, '\\'); if (!s) s = strrchr(root, '/'); if (s) *s = 0; }
    char gl[MAX_PATH]; DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", gl, sizeof gl);
    if (n && n < sizeof gl - 40) {
        strcat(gl, "\\digitalmindsoft\\gates of hell\\log\\game.log");
        g_nucp = 0; g_ucIniPools = 0;
        uc_mod_load(root, gl);
        UcMask m = uc_mask("sm_squad_chapter_command(sm)");
        int k = -1; for (int i = 0; i < g_nucp; i++) if UC_HAS(m, i) { k = i; break; }
        printf("  mod files on this PC: %d pool(s); chapter command %s\n", g_nucp, k < 0 ? "has no LIMIT row" : "");
        if (k >= 0) printf("    -> pool %s army %d campaign %d\n", g_ucp[k].name, g_ucp[k].cap, g_ucp[k].limit);
        {   /* 0.28: every pool past 64 still matches its own entry, and only it */
            int hi = 0, okh = 1;
            for (int i = 64; i < g_nucp; i++) {
                char e1[UC_ENTRY_MAX]; size_t L = strcspn(g_ucp[i].pats, ",");
                snprintf(e1, sizeof e1, "%.*s", (int)L, g_ucp[i].pats);
                UcMask m = uc_mask(e1); hi++;
                if (!UC_HAS(m, i)) okh = 0;
            }
            printf("    pools past 64 (0.28): %d, each matches its unit: %s\n", hi, okh ? "OK" : "FAIL");
            int u1 = uc_unique(uc_mask("sm_knight_errant")), u2 = uc_unique(uc_mask("sm_landraider_phobos")), u3 = uc_unique(uc_mask("sm_squad_chapter_command(sm)")),
                u4 = uc_unique(uc_mask("sm_dreadnought_venerable_assaultcannon_pod")), u5 = uc_unique(uc_mask("minotaur"));
            int uok = u1 == 1 && u2 == 0 && u3 == 1 && u4 == 1 && u5 == 0;
            printf("    rare frame (0.30, 1..%d): knight %d, land raider (4) %d, chapter command %d, venerable pod (2) %d, minotaur (3) %d: %s\n", cfg_ucRareMax, u1, u2, u3, u4, u5, uok ? "OK" : "FAIL");
            if (!uok) bad++;
            {   /* 0.31 per army texts */
                char sc[200], sl[200], sb[200]; memcpy(sc, cfg_ucLimA[2], 200); memcpy(sl, cfg_ucLimA[0], 200); memcpy(sb, g_ucLimBase, 200);
                strcpy(cfg_ucLimA[2], "SM %d"); cfg_ucLimA[0][0] = 0; strcpy(g_ucLimBase, "base %d");
                g_ucArmyIdx = -2; uc_set_army("sm"); int a1 = !strcmp(cfg_ucLimText, "SM %d");
                uc_set_army("ig"); int a2 = !strcmp(cfg_ucLimText, "base %d");
                uc_set_army("xx"); int a3 = !strcmp(cfg_ucLimText, "base %d") && uc_key_reserved("LimitText_sm") && uc_key_reserved("CapText_csm") && uc_key_reserved("InfoLimit_tg") && uc_key_reserved("InfoCap_ig");
                printf("    per army texts (0.31): sm own, ig falls back, unknown army falls back, keys not pools: %s\n", a1 && a2 && a3 ? "OK" : "FAIL");
                if (!(a1 && a2 && a3)) bad++;
                memcpy(cfg_ucLimA[2], sc, 200); memcpy(cfg_ucLimA[0], sl, 200); memcpy(g_ucLimBase, sb, 200); g_ucArmyIdx = -2; uc_set_army("");
            }
            if (!okh) bad++;
        }
        g_nucp = 0;
    }
    return bad;
}
static int uc_selftest_mod(void)
{
    int bad = 0;
    char en[UC_ENTRY_MAX], po[32]; int ar, ca;
    int r1 = uc_row("(\"squad_with9types_conquest\" side(sm) period(warhammer) name(sm_squad_chapter_command)\tc1(um_chaptermaster:1)) ; 1805 ; LIMIT army 1 campaign 3\r\n", NULL,
                    en, sizeof en, &ar, &ca, po, sizeof po);
    int k1 = r1 == 1 && !strcmp(en, "sm_squad_chapter_command(sm)") && ar == 1 && ca == 3 && !strcmp(po, "sm_squad_chapter_command");
    int r2 = uc_row("  (\"squad_x\" name(a_dp) side(sm)) ;LIMIT campaign 2 pool chaptermaster", NULL, en, sizeof en, &ar, &ca, po, sizeof po);
    int k2 = r2 == 1 && !strcmp(en, "a_dp(sm)") && ar == 0 && ca == 2 && !strcmp(po, "chaptermaster");
    int k3 = uc_row(";//(\"squad_x\" name(a) side(sm)) ; LIMIT army 1", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == 0 &&
             uc_row("(\"squad_x\" name(a) side(sm)) ; 1805 ; limit 2 per army", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == 0 &&
             uc_row("(\"squad_x\" name(a) side(sm)) ; 1805", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == 0 &&
             uc_row("(\"squad_x\" name(a) side(sm)) ; LIMIT army two", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == -1 &&
             uc_row("(\"squad_x\" name(a) side(sm)) ; LIMIT army 0", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == -1 &&
             uc_row("(\"squad_x\" side(sm)) ; LIMIT army 1", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == -1 &&
             uc_row("(\"squad_x\" nickname(b) name(a)) ; LIMIT army 1", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == 1 && !strcmp(en, "a");
    int k10 = uc_row("{\"sm_knight_paladin\" ; LIMIT army 1 campaign 2", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == 1 && !strcmp(en, "sm_knight_paladin") && ar == 1 && ca == 2 &&
              uc_row("\t(\"vehicle\" side(sm) period(warhammer) cw(0) cp(8) crew(um_tankcrew:0)) ; LIMIT campaign 4", "sm_baneblade", en, sizeof en, &ar, &ca, po, sizeof po) == 1 &&
              !strcmp(en, "sm_baneblade") && ca == 4 && uc_row("\t{cost 205} ; LIMIT army 2", "sm_x", en, sizeof en, &ar, &ca, po, sizeof po) == 1 && !strcmp(en, "sm_x") &&
              uc_row("\t{cost 205} ; LIMIT army 2", NULL, en, sizeof en, &ar, &ca, po, sizeof po) == 0;
    k3 = k3 && k10;
    printf("  unit caps mod rows (0.25): row %s | shared pool %s | not a LIMIT / wrong %s\n", k1 ? "OK" : "FAIL", k2 ? "OK" : "FAIL", k3 ? "OK" : "FAIL");
    if (!k1 || !k2 || !k3) bad = 1;
    /* rows into pools: an ini pool wins; two rows share a pool; other rows make their own */
    static const char sec[] = "Knights=0,2,ig_knight_*\0\0";
    uc_parse_section(sec); g_ucIniPools = g_nucp;
    static const char txt[] =
        "; roster\r\n"
        "(\"squad_with9types_conquest\" side(sm) period(warhammer) name(sm_squad_chapter_command) c1(um_chaptermaster:1)) ; 1805 ; LIMIT army 1 campaign 3 pool cm\r\n"
        "(\"squad_dp\" side(sm) name(sm_squad_chapter_command_dp)) ; 1900 ; LIMIT army 1 campaign 3 pool cm\r\n"
        "(\"vehicle\" side(ig) name(ig_knight_paladin)) ; LIMIT army 1\r\n"
        "(\"vehicle\" side(sm) name(sm_landraider)) ; 400 ; LIMIT campaign 5\r\n"
        ";//(\"vehicle\" side(sm) name(sm_old)) ; LIMIT army 1\r\n"
        "{\"sm_knight_errant\"\r\n\t(\"vehicle\" side(sm) period(warhammer) cw(0) cp(8) crew(um_tankcrew:0)) ; LIMIT army 1 campaign 2\r\n\t{cost 900}\r\n}\r\n"
        "\t{cost 5} ; LIMIT army 1\r\n"
        "{\"sm_vulcan\" ; LIMIT army 4 pool fam ; LIMIT campaign 1 pool vulcan\r\n}\r\n";
    static UcPool out[UC_MAXPOOL]; int nout = g_nucp;
    memcpy(out, g_ucp, sizeof(UcPool) * (size_t)g_nucp);
    int rows = uc_mod_text(txt, "units_test.set", out, &nout);
    for (int i = g_nucp; i < nout; i++) g_ucp[i] = out[i];
    g_nucp = nout;
    int k4 = rows == 6 && g_nucp == 6 && uc_mlo(uc_mask("sm_vulcan")) == (16 | 32) && g_ucp[4].cap == 4 && g_ucp[5].limit == 1 && g_ucp[5].cap == 0 && !strcmp(g_ucp[3].pats, "sm_knight_errant") && g_ucp[3].cap == 1 && g_ucp[3].limit == 2 && uc_mlo(uc_mask("sm_knight_errant(sm)")) == 8 && !strcmp(g_ucp[1].name, "cm") && g_ucp[1].cap == 1 && g_ucp[1].limit == 3 &&
             !strcmp(g_ucp[1].pats, "sm_squad_chapter_command(sm), sm_squad_chapter_command_dp(sm)") && g_ucp[2].cap == 0 && g_ucp[2].limit == 5 &&
             uc_mlo(uc_mask("sm_squad_chapter_command_dp(sm)")) == 2 && uc_mlo(uc_mask("ig_knight_paladin(ig)")) == 1 && uc_mlo(uc_mask("sm_old(sm)")) == 0;
    /* the count text */
    int pr[UC_MAXPOOL] = { 0, 0, 0 }, us[UC_MAXPOOL] = { 0, 1, 2 }; char t[400];
    int l1 = uc_info(uc_m1(1), pr, us, 1, t, sizeof t);
    int k5 = l1 == 2 && !strcmp(t, "Rare: 0 of 1 in your army\n2 of 3 left this campaign");
    int l2 = uc_info(uc_m1(2), pr, us, 1, t, sizeof t), k6 = l2 == 1 && !strcmp(t, "3 of 5 left this campaign");
    int l3 = uc_info(uc_m1(2), pr, us, 0, t, sizeof t), k7 = l3 == 0 && !t[0];
    us[1] = 9; uc_info(uc_m1(1), pr, us, 1, t, sizeof t); int k8 = !strcmp(t, "Rare: 0 of 1 in your army\n0 of 3 left this campaign");
    printf("  unit caps mod rows (0.25): pools from rows, ini wins %s | card text %s / %s / %s / %s\n", k4 ? "OK" : "FAIL", k5 ? "OK" : "FAIL", k6 ? "OK" : "FAIL",
           k7 ? "OK" : "FAIL", k8 ? "OK" : "FAIL");
    if (!k4 || !k5 || !k6 || !k7 || !k8) bad = 1;
    /* game.log mod lines */
    char tmpd[MAX_PATH], gl[MAX_PATH + 40]; GetTempPathA(sizeof tmpd, tmpd);
    snprintf(gl, sizeof gl, "%suh_caps_gamelog.txt", tmpd);
    FILE *f = fopen(gl, "wb");
    if (f) {
        fputs("[00:00:05] Mod: disable mod invictus_dev\r\n[00:00:05] Mod: activate mod invictus_dev\r\n[00:00:05] Mod: activate mod mod_123\r\n"
              "[00:00:06] Mod: disable mod mod_123\r\n[00:00:07] Mod: activate mod other\r\n", f);
        fclose(f);
    }
    char nm[4][64]; int nn = uc_active_mods(gl, nm, 4);
    int k9 = nn == 2 && !strcmp(nm[0], "invictus_dev") && !strcmp(nm[1], "other");
    DeleteFileA(gl);
    printf("  unit caps mod rows (0.25): switched-on mods from game.log %s\n", k9 ? "OK" : "FAIL");
    if (!k9) bad = 1;
    g_nucp = 0; g_ucIniPools = 0;
    return bad;
}
#endif
