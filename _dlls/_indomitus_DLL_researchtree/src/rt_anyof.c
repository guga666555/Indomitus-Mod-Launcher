/*
 * GEM ResearchTree 0.2 - feature: any-of prerequisites.
 *
 * The engine's rule is all-of: a unit can be researched when EVERY prerequisite is researched. A unit listed in the
 * ini section [anyof] (<army>=name,name,...) needs only ONE of them. Three places decide it in the engine:
 *   ResearchTree::PrereqsMet(tree, icon)       may the icon be ticked for research (a ticked or researched
 *                                              prerequisite counts)                              -> entry hook
 *   ResearchTree::CanResearchNow(tree, icon)   affordable and every prerequisite researched      -> entry hook
 *   LayoutInit                                 writes each icon's state (3 = locked) from the research data -> the
 *                                              merged tree[19] hook rewrites 3 to 2 where the any-of rule is met
 * Entry hooks, because the two predicates are plain functions (no vtable slot): rules\dll_dev.md - the 16-aligned
 * entry's first instruction (5 bytes, position independent `mov [rsp+8],rbx`) is replaced by `jmp rel32` in ONE aligned
 * 8-byte compare-exchange; the trampoline is that instruction + a jump to entry+5. Refused when the first 5 bytes are
 * not that instruction (another dll got there first). Nothing is patched when [anyof] holds no name.
 * An icon that is not listed, or whose data does not look as expected, gets the engine's own answer (the trampoline).
 * 0.3: "listed" = named in [anyof] OR marked ";any" in unit_research_<army>.set (rt_marks.c; the effective lists are
 * in rt_ui.c). With no [anyof] name the two entry hooks go in when the first mark is found (ao_install from rt_marks.c).
 * The engine's own lookups (0xE38C0 / 0xE4D10 in 1.069) are never called: the tree's icon map is walked here.
 */
typedef unsigned char (*PredFn)(void *tree, void *icon);
static PredFn o_prereqsMet, o_canResearch;              /* the trampolines */

static struct { uint8_t *tree; const AnyList *list; LONG gen; } g_ao;   /* the list of the tree last asked about */

static void ao_unbind(void) { g_ao.tree = NULL; g_ao.list = NULL; }

static const AnyList *ao_list(uint8_t *tree)
{
    if (tree && tree == g_ao.tree && g_ao.gen == g_anyGen) return g_ao.list;
    if (!tree || VT(tree) != V_TREE) return NULL;
    char army[24];
    g_ao.tree = tree; g_ao.gen = g_anyGen;              /* a research file load since then = a new list */
    g_ao.list = tree_army(tree, army) ? anyeff_of(army) : NULL;
    if (g_ao.list && !g_ao.list->n) g_ao.list = NULL;
    return g_ao.list;
}

/* is this icon of this tree an any-of unit? */
static int ao_icon_listed(uint8_t *tree, uint8_t *icon)
{
    const AnyList *L = ao_list(tree);
    if (!L || !icon) return 0;
    const MsString *nm = (const MsString *)(icon + O_DLG_NAME);
    return ms_ok(nm, 63) && nm->size && anylist_has(L, ms_data(nm), nm->size);
}

/* the tree's icon of a research name: std::map<std::string, icon*> at tree+MAP (head; root = head->parent) */
static uint8_t *ao_icon_of(uint8_t *tree, const char *k, size_t n)
{
    uint8_t *head = PTR(tree, O_TREE_MAP);
    if (!head) return NULL;
    uint8_t *node = PTR(head, 8), *best = NULL;
    for (int g = 0; node && node != head && !U8(node, MAP_ISNIL) && g < 64; g++) {
        const MsString *nk = (const MsString *)(node + MAP_KEY);
        if (!ms_ok(nk, 4096)) return NULL;
        if (key_cmp(ms_data(nk), nk->size, k, n) < 0) node = PTR(node, MAP_RIGHT);
        else { best = node; node = PTR(node, MAP_LEFT); }
    }
    if (!best) return NULL;
    const MsString *bk = (const MsString *)(best + MAP_KEY);
    if (key_cmp(ms_data(bk), bk->size, k, n)) return NULL;
    uint8_t *icon = PTR(best, ICONMAP_ICON);
    return icon && VT(icon) == V_ICON ? icon : NULL;
}

/* ResearchIcon::IsTicked: mov rax,[rcx+BOX] ; movzx eax,byte [rax+TICKED] */
static int ao_ticked(const uint8_t *icon)
{
    const uint8_t *box = PTR(icon, O_ICON_TICKBOX);
    return box && U8(box, O_TICK_BYTE);
}

enum { AO_ENGINE = -1 };                                /* not ours / not understood: the engine's own answer */

/* any-of PrereqsMet. Engine: false for a researched (1) or DLC-locked (4) icon, else every prerequisite ticked or
   researched. Here: ... else ANY prerequisite ticked or researched. No prerequisites = true (as the engine). */
static int ao_prereqs_met(uint8_t *tree, uint8_t *icon)
{
    if (!ao_icon_listed(tree, icon)) return AO_ENGINE;
    uint32_t st = U32(icon, O_ICON_STATE);
    if (st == ST_RESEARCHED || st == ST_DLC) return 0;
    MsString *pb = NULL; int np = icon_prereqs(icon, &pb), icons = 0;
    if (np < 0) return AO_ENGINE;
    if (!np) return 1;
    for (int j = 0; j < np; j++) {
        if (!ms_ok(&pb[j], 256)) return AO_ENGINE;
        uint8_t *p = ao_icon_of(tree, ms_data(&pb[j]), pb[j].size);
        if (!p) continue;                               /* a prerequisite without an icon can not be met here */
        icons++;
        if (ao_ticked(p) || U32(p, O_ICON_STATE) == ST_RESEARCHED) return 1;
    }
    return icons ? 0 : AO_ENGINE;
}

/* any-of CanResearchNow. Engine: affordable (resources >= cost, four values) and every prerequisite researched.
   Here: affordable and ANY prerequisite researched (a ticked one does not count, as in the engine). */
static int ao_can_research(uint8_t *tree, uint8_t *icon)
{
    if (!ao_icon_listed(tree, icon)) return AO_ENGINE;
    if (!g_afford((const float *)(icon + O_ICON_RES), (const float *)(icon + O_ICON_COST))) return 0;
    MsString *pb = NULL; int np = icon_prereqs(icon, &pb), icons = 0;
    if (np < 0) return AO_ENGINE;
    if (!np) return 1;
    for (int j = 0; j < np; j++) {
        if (!ms_ok(&pb[j], 256)) return AO_ENGINE;
        uint8_t *p = ao_icon_of(tree, ms_data(&pb[j]), pb[j].size);
        if (!p) continue;
        icons++;
        if (U32(p, O_ICON_STATE) == ST_RESEARCHED) return 1;
    }
    return icons ? 0 : AO_ENGINE;
}

/* the entry hooks (bool in al) */
static unsigned char hk_prereqs_met(void *tree, void *icon)
{
    int r = g_on[FE_ANYOF] ? ao_prereqs_met(tree, icon) : AO_ENGINE;
    if (r == AO_ENGINE) return o_prereqsMet(tree, icon);
    VLOG(30, "any-of: PrereqsMet(%.*s) = %d", (int)((const MsString *)((uint8_t *)icon + O_DLG_NAME))->size, ms_data((const MsString *)((uint8_t *)icon + O_DLG_NAME)), r);
    return (unsigned char)r;
}
static unsigned char hk_can_research(void *tree, void *icon)
{
    int r = g_on[FE_ANYOF] ? ao_can_research(tree, icon) : AO_ENGINE;
    if (r == AO_ENGINE) return o_canResearch(tree, icon);
    VLOG(30, "any-of: CanResearchNow(%.*s) = %d", (int)((const MsString *)((uint8_t *)icon + O_DLG_NAME))->size, ms_data((const MsString *)((uint8_t *)icon + O_DLG_NAME)), r);
    return (unsigned char)r;
}

/* first paint, after the tree's LayoutInit: a listed icon the engine left locked (3) with a researched prerequisite
   becomes researchable (2), the way LayoutInit writes a state (the field, then the icon's vt[58]). 4 is never touched. */
static void ao_layoutinit(uint8_t *tree)
{
    ao_unbind();                                        /* a new tree object can reuse the address */
    const AnyList *L = ao_list(tree);
    if (!L) return;
    int found = 0, opened = 0; char missing[200]; size_t mn = 0; missing[0] = 0;
    for (int i = 0; i < L->n; i++) {
        uint8_t *icon = ao_icon_of(tree, L->name[i], strlen(L->name[i]));
        if (!icon) { if (mn + 70 < sizeof missing) mn += (size_t)snprintf(missing + mn, sizeof missing - mn, "%s%s", mn ? ", " : "", L->name[i]); continue; }
        found++;
        if (U32(icon, O_ICON_STATE) != ST_LOCKED) continue;
        MsString *pb = NULL; int np = icon_prereqs(icon, &pb), met = 0;
        for (int j = 0; j < np && !met; j++) {
            uint8_t *p = ms_ok(&pb[j], 256) ? ao_icon_of(tree, ms_data(&pb[j]), pb[j].size) : NULL;
            met = p && U32(p, O_ICON_STATE) == ST_RESEARCHED;
        }
        if (met) { U32(icon, O_ICON_STATE) = ST_RESEARCHABLE; vcall(icon, SL_MARKDIRTY); opened++; }
    }
    VLOG(20, "any-of: army \"%s\": %d of %d listed units are in this tree, %d switched from locked to researchable", L->army, found, L->n, opened);
    if (missing[0]) LOG_CAPPED(6, "any-of: %s names with no icon in the tree (ignored): %s", L->army, missing);
}

/* ------------------------------------------------------------------------------------ */
/* entry patches (after gem_forcefield.c: entry_patch_bytes / put_jmp / alloc_near / patch_entry) */
/* ------------------------------------------------------------------------------------ */
static const uint8_t AO_FIRST[5] = { 0x48, 0x89, 0x5C, 0x24, 0x08 };   /* mov [rsp+8],rbx: position independent */
enum { PG_PM = 0x00, PG_CR = 0x10, PG_PM_TRAMP = 0x20, PG_CR_TRAMP = 0x40, PG_SIZE = 0x60 };
static uint8_t *g_aoPage;

static void put_jmp(uint8_t *at, const void *to)
{
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };            /* jmp [rip+0] */
    memcpy(at, jmp, 6); memcpy(at + 6, &to, 8);
}

/* a page within rel32 reach of the exe's code */
static uint8_t *alloc_near(uint8_t *lo, uint8_t *hi)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, reach = 0x70000000;
    uintptr_t from = (uintptr_t)hi > reach ? ((uintptr_t)hi - reach + g) & ~(g - 1) : g;
    uintptr_t to = (uintptr_t)lo + reach;
    for (uintptr_t a = (uintptr_t)lo & ~(g - 1); a >= from && a >= g; a -= g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    for (uintptr_t a = ((uintptr_t)hi + g) & ~(g - 1); a < to; a += g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

/* E9 rel32 to `to` over the entry's first 5 bytes, as the 8 bytes to store */
static int entry_patch_bytes(const uint8_t *entry, const uint8_t *to, uint64_t *out)
{
    int64_t d = (int64_t)(to - (entry + 5));
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return 0;
    uint8_t b[8]; memcpy(b, entry, 8);
    int32_t d32 = (int32_t)d;
    b[0] = 0xE9; memcpy(b + 1, &d32, 4);
    memcpy(out, b, 8);
    return 1;
}

/* NULL = patched. first5 = the engine's first 5 bytes (whole instructions, position independent), now in the trampoline */
static const char *patch_entry(uint8_t *entry, uint8_t *to, const uint8_t *first5)
{
    if ((uintptr_t)entry & 7) return "entry not 8-byte aligned";
    if (memcmp(entry, first5, 5)) return "the first 5 bytes are not the expected instruction (patched by another dll?)";
    uint64_t old8, new8; memcpy(&old8, entry, 8);
    if (!entry_patch_bytes(entry, to, &new8)) return "thunk out of jmp range";
    DWORD prot;
    if (!VirtualProtect(entry, 8, PAGE_EXECUTE_READWRITE, &prot)) return "entry not writable";
    LONG64 was = InterlockedCompareExchange64((volatile LONG64 *)(void *)entry, (LONG64)new8, (LONG64)old8);
    VirtualProtect(entry, 8, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), entry, 8);
    return (uint64_t)was == old8 ? NULL : "entry changed while patching";
}

/* both predicates or neither. NULL = installed. */
static const char *ao_install(void)
{
    uint8_t *pm = E_PREREQS_MET, *cr = E_CAN_RESEARCH;
    if (!pm || !cr) return "OFF (predicates not found)";
    if (memcmp(pm, AO_FIRST, 5) || memcmp(cr, AO_FIRST, 5)) return "OFF (a predicate's entry is already patched by another dll)";
    uint8_t *page = alloc_near(g_text.p, g_text.p + g_text.n);
    if (!page) return "OFF (no memory near the exe for the thunks)";
    put_jmp(page + PG_PM, (const void *)hk_prereqs_met);
    put_jmp(page + PG_CR, (const void *)hk_can_research);
    memcpy(page + PG_PM_TRAMP, AO_FIRST, 5); put_jmp(page + PG_PM_TRAMP + 5, pm + 5);
    memcpy(page + PG_CR_TRAMP, AO_FIRST, 5); put_jmp(page + PG_CR_TRAMP + 5, cr + 5);
    uint64_t t8;
    DWORD old;
    if (!entry_patch_bytes(pm, page + PG_PM, &t8) || !entry_patch_bytes(cr, page + PG_CR, &t8) || !VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old)) {
        VirtualFree(page, 0, MEM_RELEASE);
        return "OFF (thunk page out of reach / not executable)";
    }
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    o_prereqsMet = (PredFn)(void *)(page + PG_PM_TRAMP);
    o_canResearch = (PredFn)(void *)(page + PG_CR_TRAMP);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);            /* the trampolines are set before an entry points at us */
    g_aoPage = page;
    const char *e1 = patch_entry(pm, page + PG_PM, AO_FIRST);
    if (e1) { logf_("any-of: PrereqsMet entry NOT patched: %s", e1); VirtualFree(page, 0, MEM_RELEASE); g_aoPage = NULL; return "OFF (entry patch failed)"; }
    const char *e2 = patch_entry(cr, page + PG_CR, AO_FIRST);
    if (e2) {                                           /* PrereqsMet stays hooked; with the feature off it only passes through */
        logf_("any-of: CanResearchNow entry NOT patched: %s (PrereqsMet's hook stays and passes through)", e2);
        return "OFF (entry patch failed)";
    }
    return NULL;
}
