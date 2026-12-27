/* GEM UnitHistory 0.24: unit caps, live part (dll only; see uh_caps_core.c). Included inside the dll-only block of
 * gem_unithistory.c, after the page hooks' helpers.
 *
 * The army is walked on the army page's own events (bind, update, notify, the panels' clicks and drops); only there are
 * tags written and the purchase file changed. The buy card hook reads the counts that walk left; when it runs on the
 * page's thread and the army's squad count moved since, it walks again first (read only), so a second buy right after
 * the first is already refused.
 */
static CRITICAL_SECTION g_ucLock;
static int      g_ucOn, g_ucLimitsOn;
static int      g_ucValid, g_ucPresent[UC_MAXPOOL], g_ucUsed[UC_MAXPOOL], g_ucRecs;
static DWORD    g_ucThread;
static ULONGLONG g_ucAt;
static int      g_ucWarnedIncomplete;
static char     g_ucRoot[MAX_PATH], g_ucGameLog[MAX_PATH];   /* 0.25: game folder, game.log (set at install) */
static volatile LONG g_ucModDone;
static LONG     g_ucInfoSets;
static ULONGLONG g_ucInfoAt;

/* number of squad records (any state): a cheap "did the army change" probe */
static int uc_rec_count(void)
{
    uint8_t *b = PTR(g_squads, SQ_VEC), *e = PTR(g_squads, SQ_VEC + 8);
    if (!b && !e) return 0;                                               /* 0.39 */
    if (!b || e < b || (size_t)(e - b) % O_REC_SIZE || (size_t)(e - b) / O_REC_SIZE > 4096) return -1;
    return (int)((size_t)(e - b) / O_REC_SIZE);
}

/* walks the army. write = 1: the purchase file follows the army and new squads get their tag (page events only).
   Returns 1 when the counts were published. */
static int uc_scan(void *view, int write)
{
    static UcSq sq[1024];
    static uint8_t *recs[1024];
    if (!g_ucOn || !view || VT(view) != V_VIEW || !squads_ready()) return 0;
    const uint8_t *ses = (const uint8_t *)view + O_VIEW_SESSION;
    int games = I32(ses, O_SES_GAMES);
    if (games < 0 || games > 100000) return 0;
    if (PTR(ses, O_SES_POINTS) == PTR(ses, O_SES_POINTS + 8)) return 0;      /* the empty session a page starts with */
    char camp[UH_CAMP_MAX] = "";
    if (g_okFields) ses_text(ses + O_SES_NAME, camp, sizeof camp);
    if (!camp[0]) return 0;
    {   char army[16] = ""; ses_text(ses + O_SES_ARMY + NAMEOBJ_STR, army, sizeof army); uc_set_army(army); }   /* 0.31 */
    uint8_t *b = PTR(g_squads, SQ_VEC), *e = PTR(g_squads, SQ_VEC + 8);
    if ((!b && !squads_none(games)) || e < b || (size_t)(e - b) % O_REC_SIZE || (size_t)(e - b) / O_REC_SIZE > 4096) return 0;
    int n = 0, complete = 1, nrec = (int)((size_t)(e - b) / O_REC_SIZE);
    for (uint8_t *r = b; r < e && n < 1024; r += O_REC_SIZE) {
        uint32_t *mb, *me;
        if (!members_of(r, &mb, &me)) continue;
        int any = 0, unres = 0, serial = 0;
        for (uint32_t *m = mb; m < me; m++) {
            if (*m == 0xFFFFFFFFu) continue;
            any = 1;
            uint8_t *a = actor_by_id(m);
            if (!a) { unres = 1; continue; }
            if (g_okTags) { int s = uc_serial_of_container(a + o_tags); if (s > 0 && (!serial || s < serial)) serial = s; }
        }
        if (!any) continue;                                               /* an emptied record: lost, not saved by the engine */
        char un[UC_ENTRY_MAX]; rec_unit_name(r, un, sizeof un);
        UcMask mask = uc_mask(un);
        if (!uc_many(mask)) continue;
        if (unres) complete = 0;
        memset(&sq[n], 0, sizeof sq[n]);
        snprintf(sq[n].entry, sizeof sq[n].entry, "%s", un);
        sq[n].mask = mask; sq[n].serial = serial; recs[n] = r;
        n++;
    }
    static int held;                                                      /* 0.51: the purchase file can not be read now: nothing is counted or written until it can */
    static int dirty; static ULONGLONG tried;                             /* 0.51: the last write failed */
    if (strcmp(camp, g_ucCamp) || held) {
        if (dirty && !held) uc_save();
        dirty = 0; held = !uc_load(camp);
        if (held) LOG_CAPPED(3, "unit caps: the purchase file of \"%s\" is there but can not be read now", camp);
        else VLOG(20, "unit caps: campaign \"%s\": %d counted squads on file", camp, g_nucb);
    }
    if (write && complete && g_ucLimitsOn && !held) {
        int added, healed, dropped;
        int ch = uc_reconcile(sq, n, games, &added, &healed, &dropped);
        if (ch || (dirty && GetTickCount64() - tried > 3000)) { tried = GetTickCount64(); dirty = !uc_save(); }
        if (ch) {
            if (dirty) LOG_CAPPED(3, "unit caps: could not write the purchase file in %s - tried again at the next looks", g_ucDir);
            if (added || dropped) VLOG(200, "unit caps: \"%s\" played %d: %d squad(s) counted, %d line(s) back from tags, %d line(s) dropped (sold back / older save) - %d on file",
                                         camp, games, added, healed, dropped, g_nucb);
        }
        /* every unit of a counted squad carries its tag (new squads, and men who joined a squad later) */
        char tag[32];
        for (int i = 0; i < n; i++) {
            if (sq[i].serial <= 0) continue;
            snprintf(tag, sizeof tag, "%s%d", cfg_ucTag, sq[i].serial);
            uint32_t *mb, *me;
            if (!members_of(recs[i], &mb, &me)) continue;
            int tagged = 0;
            for (uint32_t *m = mb; m < me; m++) {
                uint8_t *a = actor_by_id(m);
                if (!a || uc_serial_of_container(a + o_tags) > 0) continue;
                if (tags_replace(a, NULL, tag, 1)) tagged++;
            }
            if (sq[i].fresh) VLOG(200, "unit caps: %s counted as %s (%d unit(s) tagged)", sq[i].entry, tag, tagged);
        }
    } else if (write && !complete && !g_ucWarnedIncomplete) {
        g_ucWarnedIncomplete = 1;
        VLOG(20, "unit caps: the army is still loading (members not there yet) - nothing counted until it is");
    }
    int present[UC_MAXPOOL], used[UC_MAXPOOL];
    uc_counts(sq, n, present, used);
    EnterCriticalSection(&g_ucLock);
    memcpy(g_ucPresent, present, sizeof present); memcpy(g_ucUsed, used, sizeof used);
    g_ucRecs = nrec; g_ucValid = 1;
    LeaveCriticalSection(&g_ucLock);
    g_ucThread = GetCurrentThreadId();
    return 1;
}

/* page events: at most every 100 ms unless forced (a click / drop that may have bought or dismissed) */
static void uc_observe(void *view, int force)
{
    if (!g_ucOn) return;
    if (!g_ucModDone && !InterlockedExchange(&g_ucModDone, 1)) uc_mod_load(g_ucRoot, g_ucGameLog);   /* 0.25: once, game.log has the mods by now */
    ULONGLONG t = GetTickCount64();
    if (!force && t - g_ucAt < 100) return;
    g_ucAt = t;
    uc_scan(view, 1);
}

/* 0.31 (Alex, Dec 15 2026: "there is nothing in the research tree that tells you its limited"): asked by GEM ResearchTree
   for each research icon. 0 = no limit, 1 = limited (gold frame), 2 = rare, a number of 1..RareMax (purple frame).
   Reads the mod rosters on the first call if the army page has not done it yet (UI thread, like uc_observe). */
__declspec(dllexport) int GemUH_LimitKind(const char *entry)
{
    if (!g_ucOn || !entry || !entry[0] || IsBadStringPtrA(entry, UC_ENTRY_MAX)) return 0;
    if (!g_ucModDone && !InterlockedExchange(&g_ucModDone, 1)) uc_mod_load(g_ucRoot, g_ucGameLog);
    UcMask m = uc_mask(entry);
    return !uc_many(m) ? 0 : uc_unique(m) ? 2 : 1;
}

/* the unit set entry name of a buy card; 0 = none */
static int uc_card_entry(void *card, char *entry)
{
    const uint8_t *ent = PTR(card, O_CARD_ENTRY);
    if (!ent || IsBadReadPtr(ent + O_UNIT_NAME, sizeof(MsString))) return 0;
    const MsString *ns = (const MsString *)(ent + O_UNIT_NAME);
    const char *t = ms_text(ns, UC_ENTRY_MAX - 1);
    if (!t || !ns->size || (ns->cap > 15 && IsBadReadPtr(t, ns->size + 1))) return 0;
    memcpy(entry, t, ns->size); entry[ns->size] = 0;
    return 1;
}

/* the buy card's "DLC locked" virtual: the engine's answer first; then the pools */
static AnyFn o_ucLock;
static void *hk_uc_lock(void *card, void *out, void *a3, void *a4)
{
    void *r = o_ucLock(card, out, a3, a4);
    if ((uint8_t)(uintptr_t)r || !g_ucOn || !card || VT(card) != V_REINP) return r;
    if (g_ucThread == GetCurrentThreadId() && g_ucRecs != uc_rec_count()) {
        void *view = g_view;
        if (view && !IsBadReadPtr(view, O_VIEW_SESSION + 0x300)) uc_scan(view, 0);
    }
    char entry[UC_ENTRY_MAX];
    if (!uc_card_entry(card, entry)) return r;
    int present[UC_MAXPOOL], used[UC_MAXPOOL], valid;
    EnterCriticalSection(&g_ucLock);
    valid = g_ucValid; memcpy(present, g_ucPresent, sizeof present); memcpy(used, g_ucUsed, sizeof used);
    LeaveCriticalSection(&g_ucLock);
    if (!valid) return r;
    char why[200];
    int p = uc_block(entry, present, used, g_ucLimitsOn, why, sizeof why);
    if (!p) return r;
    MsString *o = (MsString *)out;
    if (o && !IsBadWritePtr(o, sizeof *o) && o->size == 0 && o->cap == 15) {    /* the callers pass a fresh empty string: filled the engine's way */
        MsString src; ms_view(&src, why);
        g_ucStrCopy(o, &src);
    }
    VLOG(60, "unit caps: %s refused (pool %s: %s)", entry, g_ucp[p - 1].name, why);
    return (void *)1;
}

/* 0.25: the card virtual that fills the hint; after it, a card of a pool that can be bought (empty hint) shows its count */
/* 0.26: the card's rare frame on / off (SetActive does nothing when it already is) */
/* kind 0 = no frame, 1 = rare frame, 2 = unique frame (the rare one when the layout has no unique picture) */
static void uc_border(void *card, int kind)
{
    if (!cfg_ucBorder[0] || !g_ucSetActive) return;
    void *b = find_child(card, cfg_ucBorder);
    void *u = cfg_ucBorder1[0] ? find_child(card, cfg_ucBorder1) : NULL;
    if (!b && kind) LOG_CAPPED(1, "unit caps: no \"%s\" picture in the unit cards (interface\\layout\\views\\UnitPortraitView.xml) - no limited frame", cfg_ucBorder);
    if (!u && kind == 2 && cfg_ucBorder1[0]) LOG_CAPPED(1, "unit caps: no \"%s\" picture in the unit cards - rare units get the limited frame", cfg_ucBorder1);
    if (u) g_ucSetActive(u, kind == 2);
    if (b) g_ucSetActive(b, kind == 1 || (kind == 2 && !u));
}
static AnyFn o_ucInfo[3];
static void *uc_info_hook(int k, void *card, void *a2, void *a3, void *a4)
{
    void *r = o_ucInfo[k](card, a2, a3, a4);
    if (!g_ucOn || !card) return r;
    void **vt = VT(card);
    char entry[UC_ENTRY_MAX]; int have = 0;
    if (vt == V_REINP) have = uc_card_entry(card, entry);
    else if ((vt == V_VETP || vt == V_STAGEP) && squads_ready()) {
        uint8_t *rec = squad_record(I32(card, O_PORTRAIT_SQUAD));
        if (rec) { rec_unit_name(rec, entry, sizeof entry); have = entry[0] && strcmp(entry, "-"); }
    } else return r;
    UcMask m; if (have) m = uc_mask(entry); else memset(&m, 0, sizeof m);
    uc_border(card, !uc_many(m) ? 0 : uc_unique(m) ? 2 : 1);
    if (!uc_many(m) || vt != V_REINP || !cfg_ucInfo || !g_ucSetHint) return r;
    uint8_t *hint = PTR(card, O_CARD_HINT);
    if (!hint || IsBadReadPtr(hint + O_HINT_STR, sizeof(MsString))) return r;
    if (((const MsString *)(hint + O_HINT_STR))->size) return r;           /* a lock reason is shown */
    int present[UC_MAXPOOL], used[UC_MAXPOOL], valid;
    EnterCriticalSection(&g_ucLock);
    valid = g_ucValid; memcpy(present, g_ucPresent, sizeof present); memcpy(used, g_ucUsed, sizeof used);
    LeaveCriticalSection(&g_ucLock);
    if (!valid) return r;
    char txt[600];
    if (!uc_info(m, present, used, g_ucLimitsOn, txt, sizeof txt)) return r;
    MsString src; ms_view(&src, txt);
    g_ucSetHint(hint, &src);
    /* how often the engine runs this (each run sets the hint twice: its "" and the count): one log line per 10 s, three times */
    LONG c = InterlockedIncrement(&g_ucInfoSets);
    ULONGLONG now = GetTickCount64();
    if (!g_ucInfoAt) g_ucInfoAt = now;
    else if (now - g_ucInfoAt >= 10000) { VLOG(3, "unit caps: card count set %ld times in %llu s (e.g. %s: %s)", c, (now - g_ucInfoAt) / 1000, entry, txt); g_ucInfoAt = now; g_ucInfoSets = 0; }
    return r;
}

static void *hk_uc_info0(void *c, void *a2, void *a3, void *a4) { return uc_info_hook(0, c, a2, a3, a4); }
static void *hk_uc_info1(void *c, void *a2, void *a3, void *a4) { return uc_info_hook(1, c, a2, a3, a4); }
static void *hk_uc_info2(void *c, void *a2, void *a3, void *a4) { return uc_info_hook(2, c, a2, a3, a4); }

/* a card dropped on the veterans / stage panel (the drag way of buying): count again at once */
static AnyFn o_ucDrop[2];
static void *uc_drop(int i, void *panel, void *a2, void *a3, void *a4)
{
    void *r = o_ucDrop[i](panel, a2, a3, a4);
    if (g_ucOn && panel && (VT(panel) == V_PANELVET || VT(panel) == V_PANELSTAGE)) {
        uint8_t *view = PTR(panel, O_PANEL_OWNER);
        if (view && VT(view) == V_VIEW) uc_observe(view, 1);
    }
    return r;
}
static void *hk_uc_drop0(void *p, void *a2, void *a3, void *a4) { return uc_drop(0, p, a2, a3, a4); }
static void *hk_uc_drop1(void *p, void *a2, void *a3, void *a4) { return uc_drop(1, p, a2, a3, a4); }

/* install: after the page hooks (needs them for the walk); returns a state line */
static const char *uc_install(int page, int panels)
{
    static char st[420];
    g_ucOn = 0;
    if (!cfg_uc) return "off (ini)";
    if (!g_nucp && !cfg_ucMod) return "off (no pool in [UnitCaps], ModFiles=0)";
    if (!g_okUc) return "OFF (buy card code not recognised)";
    if (!page || !g_okRec || !g_okSession) return "OFF (army page hooks or squad records missing)";
    InitializeCriticalSection(&g_ucLock);
    Hook h[] = { { V_REINP, g_ucSlot, (void *)hk_uc_lock, &o_ucLock } };
    if (!install_set(h, 1)) return "OFF (VirtualProtect failed)";
    int info = 0, army = 0;
    if ((cfg_ucInfo || cfg_ucBorder[0]) && g_okUcInfo) {
        Hook c[] = { { V_REINP, g_ucInfoSlot, (void *)hk_uc_info0, &o_ucInfo[0] } };
        info = install_set(c, 1);
        /* army cards: only where the class still holds the same engine refresh */
        if (info && cfg_ucBorder[0] && g_ucSetActive && g_okRec) {
            if (V_VETP && V_VETP[g_ucInfoSlot] == (void *)g_ucInfoFn) { Hook v[] = { { V_VETP, g_ucInfoSlot, (void *)hk_uc_info1, &o_ucInfo[1] } }; army += install_set(v, 1); }
            if (V_STAGEP && V_STAGEP[g_ucInfoSlot] == (void *)g_ucInfoFn) { Hook v[] = { { V_STAGEP, g_ucInfoSlot, (void *)hk_uc_info2, &o_ucInfo[2] } }; army += install_set(v, 1); }
        }
    }
    int drops = 0;
    if (panels) {
        Hook d[] = { { V_PANELVET, SL_PANEL_DROP, (void *)hk_uc_drop0, &o_ucDrop[0] }, { V_PANELSTAGE, SL_PANEL_DROP, (void *)hk_uc_drop1, &o_ucDrop[1] } };
        drops = install_set(d, 2);
    }
    g_ucLimitsOn = cfg_ucLimits && g_okTags && g_okFields;
    g_ucOn = 1;
    snprintf(st, sizeof st, "ON: %d ini pool(s) + mod rosters %s, campaign limits %s, drag-buy recount %s, count on the card %s", g_nucp,
             cfg_ucMod ? "(read on the first army page event)" : "off (ini)",
             !cfg_ucLimits ? "off (ini)" : g_ucLimitsOn ? "on" : "OFF (entity tags or campaign name not found)", drops ? "on" : "off (panel drops not hooked)",
             !cfg_ucInfo ? "off (ini)" : info ? "on" : "OFF (card hint not found)");
    {   /* 0.26 */
        size_t l = strlen(st);
        snprintf(st + l, sizeof st - l, ", rare border %s", !cfg_ucBorder[0] ? "off (ini)" : !info || !g_ucSetActive ? "OFF (card refresh / SetActive not found)" :
                 army == 2 ? "on (buy, veterans and stage cards)" : "on (buy cards; army cards not hooked)");
    }
    return st;
}
