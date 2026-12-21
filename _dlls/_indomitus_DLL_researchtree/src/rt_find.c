/*
 * GEM ResearchTree - finder module. Every engine address / offset the features use is derived here, at start-up,
 * from RTTI and byte signatures. One finder unit per group of facts (FD_*); a feature lists the units it needs
 * (rt_hooks.c), so a unit that fails switches off only those features, and the log names the unit.
 *
 * Ported from Guga's gem_conquestui.c 0.4.3 (CU) and gem_researchpath.c 0.4.0 (RP): the patterns inside the
 * functions are his. Changed: how a function's start is obtained. He read it out of the vtable slot (CU) or out of
 * the exe file on disk when the slot was hooked (RP slot_orig). Here it is found by signature in .text (find_fn) and
 * the slot is only compared with it (slot_check).
 */

/* vtables (RTTI) */
static void **V_TREE, **V_ICON, **V_LINE, **V_LIB, **V_VIEW, **V_PANE, **V_PANELAYOUT, **V_DIALOG, **V_ANIM;
static void **V_FBTN, **V_PPANEL, **V_PLAYOUT;                    /* 0.2: eFrameButton, ePercentPanel, ePercentLayout */
static void **V_PICTURE, **V_PANEL, **V_STEXT;                    /* 0.3: ePictureDialog, GUI2::ePanel, eStaticText */

/* vtable slots (indices) */
enum {
    SL_DTOR = 0, SL_ONEVENT = 1, SL_INVALIDATE = 4, SL_VISCHANGED = 5, SL_POSCHANGED = 14, SL_SETSIZE = 16,
    SL_LAYOUTINIT = 19, SL_GETMIN = 22, SL_GETMAX = 23, SL_DRAW = 30, SL_NOTIFY = 34, SL_WHEEL = 51, SL_SETPREF = 57,
    SL_MARKDIRTY = 58, SL_REFRESH = 59, SL_FINDCHILD = 60, SL_CLOSE = 62, SL_BIND = 69,
    SL_LM_ARRANGE = 4,                                           /* eScrollPaneLayout */
    SL_LIB_START = 73, SL_LIB_CLEAR = 74, SL_LIB_CTX = 75,       /* eGUI_MultiplayerLibrary */
    SL_ICON_DISABLED = 73, SL_ICON_HINT = 74, SL_ICON_STATEMAP = 86,   /* eGUI_CampaignResearchIcon */
    SL_ANIM_COLOR = 3,                                           /* Sprite::eFXAnimator */
    SL_BTN_SETTEXT = 25,                                         /* eFrameButton */
    SL_DIALOGAT = 21, SL_SETTEXT = 25, SL_GETPREF = 56,          /* 0.3: eDialog::DialogAt, SetText, GetPreferredSize */
};

/* engine event / notification fields */
enum { EV_ID = 0x08, EV_SENDER = 0x10, EV_ARG = 0x38 };
enum { TREE_ICON_TOGGLE = 7, TREE_ICON_DESELECT = 8 };            /* research tree Notify codes of its icons */
enum { ST_RESEARCHED = 1, ST_RESEARCHABLE = 2, ST_LOCKED = 3, ST_DLC = 4 };
#define STR_STRIDE 0x20                                           /* sizeof(std::string) */
/* line FX holder (layout checked byte-exact by fd_linefx): entries vector +0x20/+0x28 of 0x28-byte
   {sprite +0x00, id +0x08, animator +0x10, ...} */
enum { FX_VEC = 0x20, FX_STRIDE = 0x28, FX_SPRITE = 0x00, FX_ID = 0x08, FX_ANIM = 0x10 };

/* library scene events: renumbered from one game build to the next, so read from the library's own OnEvent */
static uint32_t EV_SCENE_UNLOAD, EV_SCENE_READY, g_libEngineEvents[4];

/* offsets; O_DLG_FLAGS is fixed because every finder pattern hard-codes it */
enum { O_DLG_FLAGS = 0x48 };
static uint32_t O_DLG_NAME, O_DLG_CHILD, O_DLG_PARENT, O_DLG_POS, O_DLG_SIZE, O_DLG_PREF, O_DLG_MIN, O_DLG_MAX;
static uint32_t O_TREE_OWNER, O_TREE_UNITS, O_TREE_LINES, O_TREE_PANE, O_ICON_NODE, O_ICON_STATE, O_VAL_PREREQ;
static uint32_t O_LIB_ENGINE, O_LIB_CTX, O_LIB_READY, O_LIB_CUR, O_VIEW_PREP;
static uint32_t O_LINE_A, O_LINE_B, O_LINE_FX, O_ANIM_COLOR, O_SPR_BUILT, O_SPR_ANIM, O_SPR_MAT;

/* engine code of the slots the hook module swaps (compared with the slot before a swap, never called directly) */
static uint8_t *E_TREE_DTOR, *E_TREE_CLOSE, *E_TREE_LAYOUTINIT, *E_TREE_BIND, *E_TREE_NOTIFY, *E_DLG_DRAW;
static uint8_t *E_ICON_DISABLED, *E_ICON_STATEMAP, *E_ICON_HINT, *E_ICON_REFRESH, *E_LIB_ONEVENT, *E_PANE_WHEEL, *E_PANE_ARRANGE;

/* engine functions the features call */
static FindChildFn g_findChild;
static SetCheckedFn g_setChecked;
static ShowTemplateFn g_showTemplate;
static ConfigLookupFn g_configLookup;
static TagFromStrFn g_tagFromStr;
static ThisFn g_tagDtor, g_libStart, g_libClear;
static ThisPtrFn g_libCtx;
static AnyFn g_dialogOnEvent;
static LineSetupFn g_lineSetup;
static GetScrollFn g_getScroll;
static SetScrollFn g_setScroll;
static CursorFn g_cursor;                               /* mouse position in GUI coordinates */
static ToLocalFn g_toLocal;                             /* GUI position -> dialog-local position */
static UnitNameFn g_unitName;
static LocStrFn g_locStr;
static LocTextFn g_locText;
static AssignFn g_assign;
static DeleteFn g_delete;
static SetActiveFn g_setActive;                         /* what a layout's <Active value=".."/> does */
static uint8_t **g_hovered;                             /* GUI hovered dialog (weak reference: first qword = pointer) */
static ThisFn g_pathCtor, g_pathNorm, g_pathDtor, g_spriteFinalize;
static SpriteLoadFn g_spriteLoad;
static StateBitsFn g_stateBits;
static SetStateFn g_setState;
static int g_loadFlags, g_matState;                     /* 0x11, 0x40000 */
static char g_locPrefix[64];                            /* "main_menu2/dynamic_campaign/" read from the exe */
static size_t g_locPrefixLen;
static char g_lineTexVanilla[128];                      /* full resource path of the vanilla line texture */
static size_t g_lineTexVanillaLen;

/* ---- 0.2 ---- */
/* MSVC std::map node: left +0, parent +8, right +0x10, is-nil byte +0x19, key +0x20 (checked by the finder patterns) */
enum { MAP_LEFT = 0x00, MAP_RIGHT = 0x10, MAP_ISNIL = 0x19, MAP_KEY = 0x20, ICONMAP_ICON = 0x40 };
/* notify mapping list node (std::list): next +0, command (int64) +0x10, code +0x18, destination dialog +0x20 */
enum { NM_CMD = 0x10, NM_CODE = 0x18, NM_DST = 0x20, NOTIFY_ON_CLICK = 7 };
typedef unsigned char (*AffordFn)(const float *have, const float *cost);   /* bool in al */
typedef void  (*NotifyMapFn)(void *src, void *dst, int cmd, int code);
typedef void  (*SetTextFn)(void *dlg, const MsString *s);
typedef void *(*LocEntryFn)(const char *key);
static uint32_t O_TREE_MAP, O_ICON_TICKBOX, O_TICK_BYTE, O_ICON_COST, O_ICON_RES;       /* any-of */
static uint32_t O_VIEW_SESSION, O_SES_ARMY, O_NAME_STR;                                 /* army played */
static uint32_t O_DLG_NOTIFY, O_FBTN_FRAME, O_BTN_TEXT, O_RESEARCH_GAP;                 /* buttons, row pitch */
static uint32_t O_PANEL_LAYOUT, O_PL_MAP, O_PL_KEY, O_PL_PCT;                           /* percent panel */
static uint8_t *E_PREREQS_MET, *E_CAN_RESEARCH;        /* entry-hooked engine functions (any-of) */
static uint8_t *E_LIB_DRAW, *E_GETMIN;
static uint8_t *g_research;                            /* research data singleton (IconGap at +O_RESEARCH_GAP) */
static uint32_t g_iconMapLines;                        /* the tree's icon map as the line loop addresses it */
static int g_libMinIsField;                            /* the library's GetMinSize is the base getter: writing dlg.min works */
static AffordFn g_afford;
static NotifyMapFn g_notifyMap;
static SetTextFn g_btnSetText;
static LocEntryFn g_locEntry;
static LocTextFn g_locEntryText;

/* ---- 0.3 ---- */
typedef Pt *(*GetPrefFn)(void *dlg, Pt *out);
enum { DLG_HIT_BIT = 4 };                              /* byte dlg+O_DLG_HIT: the dialog itself can be the mouse target */
static uint8_t *E_VISCHANGED, *E_POSCHANGED, *E_SETSIZE;   /* the eDialog functions of slots 5 / 14 / 16 */
static uint32_t O_DLG_HIT;                             /* section bands */
static GetPrefFn g_getPref;                            /* eDialog::GetPreferredSize (section labels) */
static SetTextFn g_stSetText;                          /* eStaticText's SetText */
static uint8_t *E_ROW_PARSE;                           /* research row parser: entry-hooked (";any" marks) */
static uint32_t O_RD_STACK, O_RD_STACKEND;             /* eSDLReader: lexer stack begin / end (top = end[-8]) */
static uint32_t O_LX_CURSOR, O_LX_TEXT, O_LX_NAME;     /* lexer: read cursor, whole file text, file name (std::strings) */
static uint32_t O_DLG_STYLE;                           /* dialog's text style object; 0 = not found (soft: no feature needs it) */

/* ---- 0.8 ---- */
typedef float (*GetCostFn)(void *unit, void *squad);   /* float in xmm0 */
static GetCostFn g_getCost;                            /* eUnit::GetCost: what a buy card shows in MP */
static uint32_t O_UNIT_CP;                             /* eUnit: total CP (own cp, or the squad content's), what a buy card shows */

/* finder units */
enum {
    FD_DIALOG, FD_MARK, FD_TREE, FD_ICONSTATE, FD_NODE, FD_LIBSTART, FD_LIB, FD_EVENTS, FD_GUARD, FD_TEMPLATE,
    FD_SETCHECKED, FD_GEOM, FD_LINESETUP, FD_SCROLL, FD_MOUSE, FD_HINT, FD_NAMES, FD_HOVER, FD_ACTIVE, FD_LINEFX,
    FD_LINETEX,
    FD_ANYOF, FD_ARMY, FD_BUTTON, FD_RESEARCH, FD_PERCENT, FD_LIBDRAW,       /* 0.2 */
    FD_ROWPARSE, FD_SECTION, FD_SECLABEL,                                    /* 0.3 */
    FD_COST,                                                                 /* 0.8 */
    FD_N
};
static int g_ok[FD_N];
#define BIT(x) (1u << (x))

/* ---- shared eDialog facts: parent, child vector, visibility convention, FindChild (CU:438, RP:376) ---- */
static int fd_dialog(void)
{
    if (!V_DIALOG) { logf_("  class eDialog not found"); return 0; }
    /* vt[4] InvalidateLayout: test byte [rcx+48],1 ; jne ; mov rcx,[rcx+PARENT] ; test rcx,rcx */
    uint8_t *inv = find_slot_fn("eDialog::InvalidateLayout", "F6 41 48 01 75 ?? 48 8B 89 ?? ?? ?? ?? 48 85 C9", NULL, "eDialog", V_DIALOG, SL_INVALIDATE);
    if (!inv) return 0;
    O_DLG_PARENT = rd32(inv + 9);
    uint8_t *vis = find_slot_fn("eDialog::OnVisibilityChanged", "48 89 5C 24 18 57 48 83 EC 20 48 8B F9", NULL, "eDialog", V_DIALOG, SL_VISCHANGED);
    if (!vis) return 0;
    if (!slot_check("ResearchIcon", V_ICON, SL_INVALIDATE, inv) || !slot_check("ResearchIcon", V_ICON, SL_VISCHANGED, vis) ||
        !slot_check("ResearchTree", V_TREE, SL_INVALIDATE, inv) || !slot_check("ResearchTree", V_TREE, SL_VISCHANGED, vis)) return 0;
    /* the engine hides/shows dialogs inline: mov eax,[rbx+48] ; test al,2 ; jne ; or eax,2 ; mov rcx,rbx ; mov [rbx+48],eax ; mov rax,[rbx] ; call [rax+28] */
    if (!scan(g_text.p, g_text.n, "8B 43 48 A8 02 75 ?? 83 C8 02 48 8B CB 89 43 48 48 8B 03 FF 50 28", NULL)) { logf_("  visibility convention (flags bit1 + vt[5]) not seen in the engine"); return 0; }
    /* eDialog::AddChild: mov rbx,[rsi+END] ; lea rdi,[rsi+BEGIN] */
    uint8_t *add = sig_unique("48 89 5C 24 08 48 89 6C 24 18 48 89 54 24 10 56 57 41 56 48 83 EC 20 41 0F B6 E8 4C 8B F2 48 8B F1 48 3B D1", "eDialog::AddChild");
    if (!add) return 0;
    uint8_t *v = scan(add, 0x80, "48 8B 9E ?? ?? ?? ?? 48 8D BE ?? ?? ?? ??", NULL);
    if (!v || rd32(v + 3) != rd32(v + 10) + 8) { logf_("  eDialog child vector not recognised"); return 0; }
    O_DLG_CHILD = rd32(v + 10);
    uint8_t *par = scan(add, 0x120, "49 89 B6 ?? ?? ?? ??", NULL);              /* mov [r14+PARENT],rsi */
    if (!par || rd32(par + 3) != O_DLG_PARENT) { logf_("  eDialog parent field mismatch"); return 0; }
    /* FindChild(dlg, name) = vt[60]: mov r8d,-1 ; jmp FindChild(dlg, name, depth) */
    uint8_t *fc = find_slot_fn("eDialog::FindChild", "41 B8 FF FF FF FF E9", NULL, "eDialog", V_DIALOG, SL_FINDCHILD);
    if (!fc || !slot_check("ResearchTree", V_TREE, SL_FINDCHILD, fc) || !slot_check("ResearchIcon", V_ICON, SL_FINDCHILD, fc)) return 0;
    g_findChild = (FindChildFn)(void *)fc;
    E_VISCHANGED = vis;
    REP_FN("eDialog::InvalidateLayout", inv); REP_FN("eDialog::OnVisibilityChanged", vis); REP_FN("eDialog::AddChild", add);
    REP_FN("eDialog::FindChild", fc); REP_OFF("dlg.parent", O_DLG_PARENT); REP_OFF("dlg.children", O_DLG_CHILD);
    return 1;
}

/* ---- MarkForUpdate (vt[58]) and the tree's draw (vt[30] = eDialog's) (RP:388-393) ---- */
static int fd_mark(void)
{
    if (!V_DIALOG) return 0;
    /* cmp byte [rcx+X],0 ; jne ; and dword [rcx+48],~0x20000 ; mov rcx,[rcx+PARENT] ; ... jmp [rax+1D0] */
    uint8_t *md = find_slot_fn("eDialog::MarkForUpdate", "80 B9 ?? ?? ?? ?? 00 75 ?? 81 61 48 FF FF FD FF 48 8B 89 ?? ?? ?? ?? 48 85 C9 74 ?? 48 8B 01 48 FF A0 D0 01 00 00", NULL, "eDialog", V_DIALOG, SL_MARKDIRTY);
    if (!md || !slot_check("ResearchIcon", V_ICON, SL_MARKDIRTY, md)) return 0;
    if (V_LINE && !slot_check("ResearchLine", V_LINE, SL_MARKDIRTY, md)) return 0;
    if (!g_ok[FD_DIALOG] || rd32(md + 19) != O_DLG_PARENT) { logf_("  MarkForUpdate: parent field mismatch"); return 0; }
    /* visible? then "updated" bit 17 clear -> vt[59] update */
    uint8_t *dr = find_slot_fn("eDialog::Draw", "48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 30 48 8B F9 41 0F B6 E8 8B 49 48 48 8B F2 8B C1 D1 E8 A8 01 0F 84 ?? ?? ?? ?? 48 89 5C 24 48 0F BA E1 11 72 ?? 48 8B 07 48 8B CF FF 90 D8 01 00 00", NULL, "ResearchTree", V_TREE, SL_DRAW);
    if (!dr || !slot_check("eDialog", V_DIALOG, SL_DRAW, dr)) return 0;
    E_DLG_DRAW = dr;
    REP_FN("eDialog::MarkForUpdate", md); REP_FN("eDialog::Draw", dr);
    return 1;
}

/* ---- research tree: Close (owner, dialog name), Notify, Bind (unitsContainer), dtor, LayoutInit (icon node) (CU:506, RP:398) ---- */
static uint8_t *g_csUnits;

/* tree Bind: movsd xmm0,["unitsContainer"] ; lea rdx,[r14+UNITS] ; ... FindChild into the member -> UNITS, or 0 */
static uint32_t bind_units_off(uint8_t *bind)
{
    if (!g_csUnits) return 0;
    for (uint8_t *p = bind; (p = scan(p, (size_t)(bind + 0x1400 - p), "F2 0F 10 05 ?? ?? ?? ?? 49 8D 96 ?? ?? ?? ??", NULL)); p++)
        if (rel32_target(p, 4, 8) == g_csUnits) return rd32(p + 11);
    return 0;
}
static int flt_bind(uint8_t *f) { return bind_units_off(f) != 0; }
/* the scalar deleting destructor destroys the members: lea rcx,[rsi+UNITS] ; call */
static int flt_dtor(uint8_t *f)
{
    char pat[48]; snprintf(pat, sizeof pat, "48 8D 8E %02X %02X %02X %02X E8", O_TREE_UNITS & 0xFF, (O_TREE_UNITS >> 8) & 0xFF, (O_TREE_UNITS >> 16) & 0xFF, O_TREE_UNITS >> 24);
    return scan(f, 0x80, pat, NULL) != NULL;
}
/* LayoutInit creates the icons: mov rax,[r14] ; mov rcx,r14 ; mov [r14+NODE],rsi ; call [rax+98] */
#define PAT_ICON_NODE "49 8B 06 49 8B CE 49 89 B6 ?? ?? ?? ?? FF 90 98 00 00 00"
static int flt_layoutinit(uint8_t *f) { return scan(f, 0xC00, PAT_ICON_NODE, NULL) != NULL; }

static int fd_tree(void)
{
    /* Close: mov [rsp+10],rbx ; push rdi ; sub rsp,N ; cmp byte [rcx+X],0 ; mov rdi,rcx ; je ; mov rcx,[rcx+OWNER] ; call view refresh */
    uint8_t *close = find_slot_fn("ResearchTree::Close", "48 89 5C 24 10 57 48 81 EC ?? ?? ?? ?? 80 B9 ?? ?? ?? ?? 00 48 8B F9 74 ?? 48 8B 89 ?? ?? ?? ?? E8", NULL, "ResearchTree", V_TREE, SL_CLOSE);
    if (!close) return 0;
    O_TREE_OWNER = rd32(close + 28);
    uint8_t *nm = scan(close, 0xA0, "48 83 7F ?? 0F 48 8D 4F ??", NULL);           /* cmp [rdi+NAME+18],0F ; lea rcx,[rdi+NAME] */
    if (!nm || nm[3] != (uint8_t)(nm[8] + 0x18)) { logf_("  dialog name field not recognised"); return 0; }
    O_DLG_NAME = nm[8];
    uint8_t *notify = find_slot_fn("ResearchTree::Notify", "40 55 53 57 41 56 48 8B EC 48 83 EC ?? 44 8B 42 08", NULL, "ResearchTree", V_TREE, SL_NOTIFY);
    if (!notify) return 0;
    g_csUnits = find_cstr(g_rdata, "unitsContainer");
    uint8_t *bind = find_slot_fn("ResearchTree::Bind", "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 64 24 20 55 41 56 41 57", flt_bind, "ResearchTree", V_TREE, SL_BIND);
    if (!bind) return 0;
    O_TREE_UNITS = bind_units_off(bind);
    uint8_t *dtor = find_slot_fn("ResearchTree::~ResearchTree", "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F1 8B FA", flt_dtor, "ResearchTree", V_TREE, SL_DTOR);
    if (!dtor) return 0;
    uint8_t *li = find_slot_fn("ResearchTree::LayoutInit", "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24", flt_layoutinit, "ResearchTree", V_TREE, SL_LAYOUTINIT);
    if (!li) return 0;
    O_ICON_NODE = rd32(scan(li, 0xC00, PAT_ICON_NODE, NULL) + 9);
    E_TREE_CLOSE = close; E_TREE_NOTIFY = notify; E_TREE_BIND = bind; E_TREE_DTOR = dtor; E_TREE_LAYOUTINIT = li;
    REP_FN("ResearchTree::Close", close); REP_FN("ResearchTree::Notify", notify); REP_FN("ResearchTree::Bind", bind);
    REP_FN("ResearchTree::dtor", dtor); REP_FN("ResearchTree::LayoutInit", li);
    REP_OFF("tree.owner", O_TREE_OWNER); REP_OFF("dlg.name", O_DLG_NAME); REP_OFF("tree.unitsContainer", O_TREE_UNITS); REP_OFF("icon.node", O_ICON_NODE);
    return 1;
}

/* ---- icon state: the field, IsDisabled (vt[73]), the frame map (vt[86]) (CU:539-545) ---- */
static int fd_iconstate(void)
{
    if (!g_ok[FD_TREE]) return 0;
    /* icon ctor tail in LayoutInit: mov [r14+STATE],eax ; jmp ; xor r14d,r14d */
    uint8_t *sst = scan(E_TREE_LAYOUTINIT, 0xC00, "41 89 86 ?? ?? ?? ?? EB ?? 45 33 F6", NULL);
    if (!sst) { logf_("  ResearchIcon state field not found in LayoutInit"); return 0; }
    uint32_t st = rd32(sst + 3);
    /* cmp dword [rcx+STATE],1 ; sete al ; ret */
    char pat[64]; snprintf(pat, sizeof pat, "83 B9 %02X %02X %02X %02X 01 0F 94 C0 C3", st & 0xFF, (st >> 8) & 0xFF, (st >> 16) & 0xFF, st >> 24);
    uint8_t *dis = find_slot_fn("ResearchIcon::IsDisabled", pat, NULL, "ResearchIcon", V_ICON, SL_ICON_DISABLED);
    /* {normal, hover, pressed, disabled} = {4, 1, 2, 0} */
    uint8_t *sm = find_slot_fn("ResearchIcon::StateMap", "C7 02 04 00 00 00 B0 01 C7 42 04 01 00 00 00 48 C7 42 08 02 00 00 00 C3", NULL, "ResearchIcon", V_ICON, SL_ICON_STATEMAP);
    if (!dis || !sm) return 0;
    O_ICON_STATE = st; E_ICON_DISABLED = dis; E_ICON_STATEMAP = sm;
    REP_FN("ResearchIcon::IsDisabled", dis); REP_FN("ResearchIcon::StateMap", sm); REP_OFF("icon.state", O_ICON_STATE);
    return 1;
}

/* ---- research node: the prerequisite vector of an icon's node, cross-checked through GetState (RP:421-435) ---- */
static int fd_node(void)
{
    if (!g_ok[FD_TREE]) return 0;
    uint8_t *li = E_TREE_LAYOUTINIT;
    /* lea rsi,[rbx+VALUE] ; mov rcx,r13 ; mov r8,rsi   -> the icon node is the map node's value */
    uint8_t *vl = scan(li, 0x200, "48 8D 73 ?? 49 8B CD 4C 8B C6", NULL);
    /* line loop: mov r12,[rbx+END] ; lea r13,[rbx+KEY] ; mov r14,[r13+BEGIN-KEY] ; cmp r14,r12 */
    uint8_t *ll = scan(li, 0xC00, "4C 8B 63 ?? 4C 8D 6B ?? 4D 8B 75 ?? 4D 3B F4", NULL);
    if (!vl || !ll) { logf_("  research node layout not recognised (LayoutInit)"); return 0; }
    uint32_t val = vl[3], key = ll[7], beg = (uint32_t)ll[7] + ll[11], end = ll[3];
    if (end != beg + 8 || beg <= val) { logf_("  research node prerequisite vector not recognised"); return 0; }
    /* GetState(research, key): ... cmp [rdi+41],al ; jne ; mov rbx,[rdi+BEGIN] ; mov rbp,[rdi+END];
       right after the call: mov ecx,[r14+STATE] (the icon's state). Read only: this call site is never patched. */
    uint8_t *gc = scan(li, 0xC00, "48 8D 53 ?? 49 8B CD E8 ?? ?? ?? ?? 41 8B 8E", NULL);
    uint8_t *gs = gc ? rel32_target(gc + 7, 1, 5) : NULL;
    uint8_t *pq = gs && in_text(gs) ? scan(gs, 0x100, "38 47 ?? 0F 85 ?? ?? ?? ?? 48 8B 5F ?? 48 8B 6F ?? 48 3B DD", NULL) : NULL;
    if (!gc || gc[3] != key || !pq || pq[12] != beg || pq[16] != end) { logf_("  GetState does not confirm the prerequisite vector"); return 0; }
    uint32_t st = rd32(gc + 15);
    if (g_ok[FD_ICONSTATE] && st != O_ICON_STATE) { logf_("  icon state field: LayoutInit says +0x%X, the GetState call +0x%X", O_ICON_STATE, st); return 0; }
    O_ICON_STATE = st;
    O_VAL_PREREQ = beg - val;
    REP_FN("Research::GetState", gs); REP_FN("GetState call site (read only)", gc + 7);
    REP_OFF("node.value", val); REP_OFF("node.key", key); REP_OFF("node.prereq.begin", beg); REP_OFF("value.prereq", O_VAL_PREREQ);
    REP_OFF("icon.state(GetState)", st);
    return 1;
}

/* ---- library Start (vt[73]): creates the render engine OnEvent uses. Proves the library vtable when another dll
   holds its slot 1: ... mov rax,[rbx+ENGINE] ; mov byte [rax+10],1 (CU:429) ---- */
static int fd_libstart(void)
{
    if (!V_LIB) { logf_("  class eGUI_MultiplayerLibrary not found"); return 0; }
    uint8_t *st = find_slot_fn("MultiplayerLibrary::Start", "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 83 ?? ?? ?? ?? C6 40 10 01", NULL, "MultiplayerLibrary", V_LIB, SL_LIB_START);
    if (!st) return 0;
    O_LIB_ENGINE = rd32(st + 17);
    g_libStart = (ThisFn)(void *)st;
    REP_FN("MultiplayerLibrary::Start", st); REP_OFF("lib.engine", O_LIB_ENGINE);
    return 1;
}

/* ---- library: ShowTemplate, Clear, SetContext, the campaign view's own inspector (CU:550-569) ---- */
#define PAT_LIB_CUR "48 C7 83 ?? ?? ?? ?? 00 00 00 00 C7 83 ?? ?? ?? ?? FF FF FF FF"
static int flt_clear(uint8_t *f)
{
    uint8_t *cur = scan(f, 0xA0, PAT_LIB_CUR, NULL);
    return cur && rd32(cur + 3) == O_LIB_CUR;
}
static int fd_lib(void)
{
    if (!g_ok[FD_LIBSTART]) return 0;
    if (!V_VIEW) { logf_("  class eGUI_DynamicCampaignView not found"); return 0; }
    /* ShowTemplate(lib, template): returns early if template == shown or the scene is not ready */
    uint8_t *sh = sig_unique("48 89 4C 24 08 55 56 41 54 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 45 33 E4 4C 8B F9", "MultiplayerLibrary::ShowTemplate");
    if (!sh) return 0;
    uint8_t *rc = scan(sh, 0x180, "49 3B B7 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? 45 38 A7 ?? ?? ?? ??", NULL);
    if (!rc) { logf_("  ShowTemplate: shown/ready members not recognised"); return 0; }
    O_LIB_CUR = rd32(rc + 3); O_LIB_READY = rd32(rc + 16);
    uint8_t *cl = find_slot_fn("MultiplayerLibrary::Clear", "40 53 48 83 EC 40 48 8B D9 E8", flt_clear, "MultiplayerLibrary", V_LIB, SL_LIB_CLEAR);
    if (!cl) return 0;
    uint8_t *cx = find_slot_fn("MultiplayerLibrary::SetContext", "48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 E8 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? 48 8B D7", NULL, "MultiplayerLibrary", V_LIB, SL_LIB_CTX);
    if (!cx) return 0;
    O_LIB_CTX = rd32(cx + 24);
    /* the view previews its reinforcement portraits the same way: mov rcx,[rbx+PREP] ; call ShowTemplate (single caller) */
    uint8_t *site = NULL;
    if (callers(sh, &site) != 1 || site[-7] != 0x48 || site[-6] != 0x8B || site[-5] != 0x8B) { logf_("  view preparation inspector not found"); return 0; }
    O_VIEW_PREP = rd32(site - 4);
    g_showTemplate = (ShowTemplateFn)(void *)sh; g_libClear = (ThisFn)(void *)cl; g_libCtx = (ThisPtrFn)(void *)cx;
    REP_FN("MultiplayerLibrary::ShowTemplate", sh); REP_FN("MultiplayerLibrary::Clear", cl); REP_FN("MultiplayerLibrary::SetContext", cx);
    REP_FN("ShowTemplate caller", site);
    REP_OFF("lib.shown", O_LIB_CUR); REP_OFF("lib.ready", O_LIB_READY); REP_OFF("lib.context", O_LIB_CTX); REP_OFF("view.inspector", O_VIEW_PREP);
    return 1;
}

/* ---- the 4 events of MultiplayerLibrary::OnEvent that use its render engine, and which are "scene unload" and
   "scene ready". Told apart by what their handlers do, not by their numbers (CU 0.4.3:709) ---- */
static int fd_events(void)
{
    if (!V_LIB) return 0;
    /* mov [rsp+8],rbx ; push rdi ; sub rsp,20 ; mov rbx,rcx ; mov rdi,rdx ; mov ecx,[rdx+8] ; sub ecx,A ; je ; sub ecx,B ; je ;
       sub ecx,C ; je ; cmp ecx,D ; jne ; cmp dword [rdx+38],1 ; jne ; xor r8d,r8d ; mov edx,A+B+C+D */
    uint8_t *f = find_slot_fn("MultiplayerLibrary::OnEvent", "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 8B FA 8B 4A 08 81 E9 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? 81 E9 ?? ?? ?? ?? 0F 84 ?? ?? ?? ?? 83 E9 ?? 0F 84 ?? ?? ?? ?? 83 F9 ?? 0F 85 ?? ?? ?? ?? 83 7A 38 01 0F 85 ?? ?? ?? ?? 45 33 C0 BA", NULL, "MultiplayerLibrary", V_LIB, SL_ONEVENT);
    if (!f) return 0;
    uint32_t a = rd32(f + 21), b = rd32(f + 33); uint8_t c = f[45], d = f[54];
    uint32_t ev[4] = { a, a + b, a + b + c, a + b + c + d };
    if (rd32(f + 75) != ev[3]) { logf_("  library OnEvent: the 4th event is not the scene-ready one"); return 0; }
    /* the 2nd event's handler clears the ready flag: C6 83 <disp32> 00 within its first bytes; the 4th sets it */
    uint8_t *h = rel32_target(f + 37, 2, 6), *z = in_text(h) ? scan(h, 0x20, "C6 83 ?? ?? ?? ?? 00", NULL) : NULL;
    uint8_t *o = scan(f + 79, 0x30, "C6 83 ?? ?? ?? ?? 01", NULL);
    if (!z || !o || rd32(z + 2) != rd32(o + 2)) { logf_("  library OnEvent: the scene unload / ready handlers are not the expected ones"); return 0; }
    if (g_ok[FD_LIB] && rd32(z + 2) != O_LIB_READY) { logf_("  library OnEvent: ready flag +0x%X is not ShowTemplate's +0x%X", rd32(z + 2), O_LIB_READY); return 0; }
    memcpy(g_libEngineEvents, ev, sizeof ev);
    EV_SCENE_UNLOAD = ev[1]; EV_SCENE_READY = ev[3];
    E_LIB_ONEVENT = f;
    REP_FN("MultiplayerLibrary::OnEvent", f);
    REP_OFF("lib.event0", ev[0]); REP_OFF("lib.event.unload", ev[1]); REP_OFF("lib.event.tick", ev[2]); REP_OFF("lib.event.ready", ev[3]);
    REP_OFF("lib.ready(OnEvent)", rd32(z + 2));
    return 1;
}

/* ---- library guard: OnEvent forwards to eDialog::OnEvent (CU:727) ---- */
static int fd_guard(void)
{
    if (!g_ok[FD_EVENTS] || !V_DIALOG) return 0;
    /* tail: mov rdx,rdi ; mov rcx,rbx ; ... ; pop rdi ; jmp eDialog::OnEvent */
    uint8_t *t = scan(E_LIB_ONEVENT, 0x200, "48 8B D7 48 8B CB 48 8B 5C 24 30 48 83 C4 20 5F E9", NULL);
    uint8_t *de = t ? rel32_target(t + 16, 1, 5) : NULL;
    if (!de || !fn_is(de, "48 8B C4 55 56 57 48 8B EC 48 83 EC", "eDialog::OnEvent") || !slot_check("eDialog", V_DIALOG, SL_ONEVENT, de)) {
        logf_("  library OnEvent does not forward to eDialog::OnEvent"); return 0;
    }
    g_dialogOnEvent = (AnyFn)(void *)de;
    REP_FN("eDialog::OnEvent", de);
    return 1;
}

/* ---- unit template by name: Tag(std::string) -> ConfigLookup(Tag) -> ~Tag (CU:577-581) ---- */
static int fd_template(void)
{
    uint8_t *ts = sig_unique("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 33 ED 48 8D 41 08 48 89 29 0F 57 C0 40 88 69 28 48 8B FA", "Tag(std::string)");
    uint8_t *lk = sig_unique("48 83 EC 68 48 83 79 58 0F 48 8D 51 40 76 03 48 8B 12 4C 8B 41 50 0F 57 C0", "ConfigLookup(Tag)");
    uint8_t *td = find_tag_dtor_via("bandage");
    if (!ts || !lk || !td || !fn_is(td, "48 83 C1 38 E9", "Tag::~Tag")) return 0;
    g_tagFromStr = (TagFromStrFn)(void *)ts; g_configLookup = (ConfigLookupFn)(void *)lk; g_tagDtor = (ThisFn)(void *)td;
    REP_FN("Tag(std::string)", ts); REP_FN("ConfigLookup(Tag)", lk); REP_FN("Tag::~Tag", td);
    return 1;
}

/* ---- SetChecked(icon, checked, suspendLayout) (CU:583) ---- */
static int fd_setchecked(void)
{
    uint8_t *sc = sig_unique("48 89 5C 24 08 57 48 83 EC 20 48 8B 99 ?? ?? ?? ?? 0F B6 FA 45 84 C0 74 ?? 8B 43 48 A8 10", "ResearchIcon::SetChecked");
    if (!sc) return 0;
    g_setChecked = (SetCheckedFn)(void *)sc;
    REP_FN("ResearchIcon::SetChecked", sc);
    return 1;
}

/* ---- dialog geometry: position, size, preferred / min / max size (CU:638-657) ---- */
static int fd_geom(void)
{
    if (!g_ok[FD_DIALOG] || !g_ok[FD_TREE]) return 0;
    /* vt[14] OnPositionChanged: push rbx ; sub rsp,20 ; mov r8,[rcx+PARENT] ; mov rbx,rcx ; mov ecx,[rcx+POS] */
    uint8_t *pc = find_slot_fn("eDialog::OnPositionChanged", "40 53 48 83 EC 20 4C 8B 81 ?? ?? ?? ?? 48 8B D9 8B 89 ?? ?? ?? ??", NULL, "eDialog", V_DIALOG, SL_POSCHANGED);
    if (!pc || !slot_check("ResearchIcon", V_ICON, SL_POSCHANGED, pc)) return 0;
    if (rd32(pc + 9) != O_DLG_PARENT) { logf_("  OnPositionChanged: parent field mismatch"); return 0; }
    O_DLG_POS = rd32(pc + 18);
    /* vt[16] SetSize(size by value): mov [rsp+10],rdx ; push rbx ; sub rsp,20 ; mov rbx,rcx ; mov ecx,[rsp+38] ; cmp [rbx+SIZE],ecx */
    uint8_t *ss = find_slot_fn("eDialog::SetSize", "48 89 54 24 10 53 48 83 EC 20 48 8B D9 8B 4C 24 38 39 8B ?? ?? ?? ?? 75", NULL, "eDialog", V_DIALOG, SL_SETSIZE);
    if (!ss || !slot_check("ResearchIcon", V_ICON, SL_SETSIZE, ss)) return 0;
    O_DLG_SIZE = rd32(ss + 19);
    /* vt[57] SetPreferredSize: mov rax,[rdx] ; mov [rcx+PREF],rax ; ret.  vt[22]/vt[23] Get{Min,Max}Size: mov rax,[rcx+X] ; mov [rdx],rax */
    uint8_t *sp = find_slot_fn("eDialog::SetPreferredSize", "48 8B 02 48 89 81 ?? ?? ?? ?? C3", NULL, "ResearchIcon", V_ICON, SL_SETPREF);
    const char *mm = "48 8B 81 ?? ?? ?? ?? 48 89 02 48 8B C2 C3";
    uint8_t *gmin = find_slot_fn("eDialog::GetMinSize", mm, NULL, "ResearchIcon", V_ICON, SL_GETMIN);
    uint8_t *gmax = find_slot_fn("eDialog::GetMaxSize", mm, NULL, "ResearchIcon", V_ICON, SL_GETMAX);
    if (!sp || !gmin || !gmax) return 0;
    O_DLG_PREF = rd32(sp + 6); O_DLG_MIN = rd32(gmin + 3); O_DLG_MAX = rd32(gmax + 3);
    E_GETMIN = gmin; E_POSCHANGED = pc; E_SETSIZE = ss;
    /* LayoutInit places each icon at (size + spacing) * grid: movsxd rcx,[r14+SIZE] ; xorps xmm0,xmm0 ; add rcx,rdi */
    uint8_t *ip = scan(E_TREE_LAYOUTINIT, 0xC00, "49 63 8E ?? ?? ?? ?? 0F 57 C0 48 03 CF", NULL);
    if (!ip || rd32(ip + 3) != O_DLG_SIZE) { logf_("  ResearchTree::LayoutInit: icon placement not recognised"); return 0; }
    REP_FN("eDialog::OnPositionChanged", pc); REP_FN("eDialog::SetSize", ss); REP_FN("eDialog::SetPreferredSize", sp);
    REP_FN("eDialog::GetMinSize", gmin); REP_FN("eDialog::GetMaxSize", gmax);
    REP_OFF("dlg.pos", O_DLG_POS); REP_OFF("dlg.size", O_DLG_SIZE); REP_OFF("dlg.pref", O_DLG_PREF); REP_OFF("dlg.min", O_DLG_MIN); REP_OFF("dlg.max", O_DLG_MAX);
    return 1;
}

/* ---- research lines: linesContainer, LineSetup(line, icon of the node, icon of its prerequisite) (RP:523, CU:659-668).
   LayoutInit's per-prerequisite loop: mov rdx,[rbx+LINES] ; mov rcx,rsi ; call SetParent ; mov rdx,r14 ; lea rcx,[rbx+MAP] ;
   call map[] ; mov rdx,r13 ; lea rcx,[rbx+MAP] ; mov rdi,[rax] ; call map[] ; mov r8,rdi ; mov rcx,rsi ; mov rdx,[rax] ; call LineSetup ---- */
static int fd_linesetup(void)
{
    if (!g_ok[FD_TREE]) return 0;
    if (!V_LINE) { logf_("  class eGUI_CampaginResearchLine not found"); return 0; }
    uint8_t *ln = scan(E_TREE_LAYOUTINIT, 0xC00, "48 8B 93 ?? ?? ?? ?? 48 8B CE E8 ?? ?? ?? ?? 49 8B D6 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 49 8B D5 48 8D 8B ?? ?? ?? ?? 48 8B 38 E8 ?? ?? ?? ?? 4C 8B C7 48 8B CE 48 8B 10 E8", NULL);
    if (!ln) { logf_("  ResearchTree::LayoutInit: research lines not recognised"); return 0; }
    uint8_t *ls = call_at(ln, 57);
    /* LineSetup: ... mov r15,rcx ; mov [rcx+A],rdx ; mov [rcx+B],r8 */
    if (!fn_is(ls, "48 8B C4 48 89 58 18 55 56 57 41 54 41 55 41 56 41 57 48 8D 68 ?? 48 81 EC ?? ?? ?? ?? 4C 8B F9 48 89 91 ?? ?? ?? ?? 4C 89 81", "ResearchLine::Setup")) return 0;
    O_TREE_LINES = rd32(ln + 3); O_LINE_A = rd32(ls + 35); O_LINE_B = rd32(ls + 42); g_iconMapLines = rd32(ln + 21);
    g_lineSetup = (LineSetupFn)(void *)ls;
    REP_FN("ResearchLine::Setup", ls); REP_FN("LineSetup call site", ln + 57);
    REP_OFF("tree.linesContainer", O_TREE_LINES); REP_OFF("tree.iconMap", rd32(ln + 21)); REP_OFF("line.iconA", O_LINE_A); REP_OFF("line.iconB", O_LINE_B);
    return 1;
}

/* ---- the tree's scroll pane: GetScroll / SetScroll from the tree's drag code, the pane's wheel handler and its
   layout manager's Arrange (CU:670-682) ---- */
static int fd_scroll(void)
{
    if (!g_ok[FD_TREE]) return 0;
    if (!V_PANE || !V_PANELAYOUT) { logf_("  class eScrollPane / eScrollPaneLayout not found"); return 0; }
    /* tree Notify, drag (code 11): GetScroll(pane) - delta -> SetScroll(pane, pos, 0) */
    uint8_t *dn = scan(E_TREE_NOTIFY, 0x100, "48 8B 5A 20 48 8D 55 ?? 48 8B 89 ?? ?? ?? ?? E8 ?? ?? ?? ?? 45 33 C0 48 8D 55 ?? 8B 48 04 8B 00 2B 4B 04 2B 03 89 4D ?? 49 8B 8E ?? ?? ?? ?? 89 45 ?? E8", NULL);
    if (!dn || rd32(dn + 11) != rd32(dn + 43)) { logf_("  ResearchTree::Notify: drag scrolling not recognised"); return 0; }
    uint8_t *gs = rel32_target(dn + 15, 1, 5), *st = rel32_target(dn + 50, 1, 5);
    if (!fn_is(gs, "48 8B 05 ?? ?? ?? ?? 48 89 02 48 8B 81 ?? ?? ?? ?? 48 85 C0 74", "ScrollPane::GetScroll")) return 0;
    if (!fn_is(st, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 41 0F B6 F8 48 8B F2 48 8B D9", "ScrollPane::SetScroll")) return 0;
    uint8_t *wh = find_slot_fn("ScrollPane::OnMouseWheel", "80 B9 ?? ?? ?? ?? 00 74 ?? 83 B9 ?? ?? ?? ?? 00 74 ?? 0F AF 91", NULL, "ScrollPane", V_PANE, SL_WHEEL);
    uint8_t *ar = find_slot_fn("ScrollPaneLayout::Arrange", "4C 8B DC 56 48 81 EC ?? ?? ?? ?? 48 8B 82", NULL, "ScrollPaneLayout", V_PANELAYOUT, SL_LM_ARRANGE);
    if (!wh || !ar) return 0;
    O_TREE_PANE = rd32(dn + 11);
    g_getScroll = (GetScrollFn)(void *)gs; g_setScroll = (SetScrollFn)(void *)st;
    E_PANE_WHEEL = wh; E_PANE_ARRANGE = ar;
    REP_FN("ScrollPane::GetScroll", gs); REP_FN("ScrollPane::SetScroll", st); REP_FN("ScrollPane::OnMouseWheel", wh);
    REP_FN("ScrollPaneLayout::Arrange", ar); REP_FN("tree drag code", dn); REP_OFF("tree.scrollPane", O_TREE_PANE);
    return 1;
}

/* ---- GUI mouse position and eDialog::ToLocal. CU read them out of eScrollBar vt[39]; here ToLocal is found by its
   own signature and MousePosition as the call in front of it:
   lea rcx,[rsp+X] ; call MousePosition ; mov r8,rax ; lea rdx,[rsp+Y] ; mov rcx,rbx ; call ToLocal ---- */
static int fd_mouse(void)
{
    uint8_t *tl = sig_unique("40 53 48 83 EC 20 49 8B 00 48 8B DA 48 89 02 48 85 C9 74", "eDialog::ToLocal");
    if (!tl) return 0;
    Sig s, mp; sig_parse("48 8D 4C 24 ?? E8 ?? ?? ?? ?? 4C 8B C0 48 8D 54 24 ?? 48 8B CB E8", &s);
    sig_parse("48 8B 05 ?? ?? ?? ?? 48 89 01 48 8B C1 C3", &mp);
    uint8_t *cf = NULL, *site = NULL; int sites = 0;
    for (uint8_t *p = g_text.p, *end = g_text.p + g_text.n; (p = sig_next(p, end, &s)); p++) {
        if (rel32_target(p + 21, 1, 5) != tl) continue;
        uint8_t *c = rel32_target(p + 5, 1, 5);
        if (!in_text(c) || !sig_match(c, &mp)) continue;
        if (cf && c != cf) { logf_("  GUI mouse position: two different functions in front of ToLocal"); return 0; }
        cf = c; if (!site) site = p; sites++;
    }
    if (!cf) { logf_("  GUI mouse position not found"); return 0; }
    uint8_t *glob = rel32_target(cf, 3, 7);
    if (!in_sec(g_data, glob, 8)) { logf_("  GUI mouse position global not in .data"); return 0; }
    g_cursor = (CursorFn)(void *)cf; g_toLocal = (ToLocalFn)(void *)tl;
    REP_FN("GUI::MousePosition", cf); REP_FN("eDialog::ToLocal", tl); REP_FN("mouse position global", glob); REP_OFF("mouse+ToLocal sites", sites);
    return 1;
}

/* ---- icon: the locked hint (vt[74]), the refresh using it (vt[59]), LocText, operator delete, std::string::assign (RP:440-461) ---- */
static int fd_hint(void)
{
    if (!g_ok[FD_NODE] && !g_ok[FD_ICONSTATE]) return 0;
    /* push rbx ; sub rsp,40 ; cmp dword [rcx+STATE],3 ; mov rbx,rdx ; jne ; lea rcx,[key] ; call Loc(cstr) ; mov rcx,rax ; call LocText */
    uint8_t *h = find_slot_fn("ResearchIcon::LockedHint", "40 53 48 83 EC 40 83 B9 ?? ?? ?? ?? 03 48 8B DA 0F 85 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8", NULL, "ResearchIcon", V_ICON, SL_ICON_HINT);
    if (!h) return 0;
    if (rd32(h + 8) != O_ICON_STATE) { logf_("  LockedHint: state field mismatch"); return 0; }
    uint8_t *locText = rel32_target(h + 37, 1, 5);
    if (!fn_is(locText, "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 43 ?? 48 83 C4 20 5B C3", "Localization text")) return 0;
    /* the std::string free MSVC inlines: inc rdx ; cmp rdx,1000 ; jb ; mov r8,[rcx-8] ; add rdx,27 ; ... ; mov rcx,r8 ; call operator delete(p, n) */
    uint8_t *df = scan(h, 0x100, "48 FF C2 48 81 FA 00 10 00 00 72 ?? 4C 8B 41 F8 48 83 C2 27 49 2B C8 48 8D 41 F8 48 83 F8 1F 77 ?? 49 8B C8 E8", NULL);
    uint8_t *del = call_at(df, 36);
    if (!del || !in_text(del) || del[0] != 0xE9) { logf_("  operator delete not recognised"); return 0; }
    /* vt[59] refresh: mov rax,[rsi] ; lea rdx,[rsp+X] ; mov rcx,rsi ; call [rax+250] ... assign(tooltip, p, n) ... call [rax+2B0] */
    uint8_t *rf = find_slot_fn("ResearchIcon::Refresh", "48 89 4C 24 08 55 56 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 48 8B 01 48 8B F1 FF 90", NULL, "ResearchIcon", V_ICON, SL_REFRESH);
    if (!rf) return 0;
    if (!scan(rf, 0x200, "48 8B 06 48 8D 54 24 ?? 48 8B CE FF 90 50 02 00 00", NULL) || !scan(rf, 0xD00, "FF 90 B0 02 00 00", NULL)) {
        logf_("  Refresh does not use the hint / frame map slots"); return 0;
    }
    uint8_t *as = call_at(scan(rf, 0x300, "4D 8B C6 48 8B CB 49 0F 47 D7 E8", NULL), 10);
    if (!fn_is(as, "48 89 5C 24 10 48 89 6C 24 18 56 57 41 57 48 83 EC 20 48 8B 69 18 49 8B F0 4C 8B FA 48 8B D9 4C 3B C5", "std::string::assign")) return 0;
    uint8_t *key = rel32_target(h + 22, 3, 7);
    E_ICON_HINT = h; E_ICON_REFRESH = rf;
    g_locText = (LocTextFn)(void *)locText; g_delete = (DeleteFn)(void *)del; g_assign = (AssignFn)(void *)as;
    REP_FN("ResearchIcon::LockedHint", h); REP_FN("ResearchIcon::Refresh", rf); REP_FN("Localization::Text", locText);
    REP_FN("operator delete", del); REP_FN("std::string::assign", as); REP_FN("locked hint key", key);
    return 1;
}

/* ---- display names, as LayoutInit puts them on the label: GetUnitName, Localize(std::string), the key prefix (RP:465-481) ---- */
static int fd_names(void)
{
    if (!g_ok[FD_TREE] || !g_ok[FD_HINT]) return 0;
    uint8_t *li = E_TREE_LAYOUTINIT;
    uint8_t *un = scan(li, 0xC00, "41 B0 01 48 8D 54 24 ?? 48 8B CF E8 ?? ?? ?? ?? 48 8B D0 49 8B CE E8", NULL);
    uint8_t *lc = scan(li, 0xC00, "E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D0 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 54 24 ?? 49 8B CE E8", NULL);
    /* both branches end in the same SetDescription call and use the tooltip's LocText */
    if (!un || !lc || call_at(un, 22) != call_at(lc, 34) || call_at(lc, 8) != (uint8_t *)(void *)g_locText) { logf_("  label name functions not recognised"); return 0; }
    uint8_t *gun = call_at(un, 11), *ls = call_at(lc, 0);
    if (!fn_is(gun, "48 89 5C 24 18 48 89 74 24 20 48 89 4C 24 08 55 57 41 54 41 55 41 56", "GetUnitName")) return 0;
    if (!fn_is(ls, "48 89 5C 24 08 57 48 81 EC 80 00 00 00 48 8B F9 48 8B D1 48 8D 4C 24 20 E8", "Localize(std::string)")) return 0;
    /* the key prefix: movups xmm0,[prefix] ... mov qword [rsp+X],1C (its length) */
    uint8_t *pf = scan(li, 0x400, "0F 10 05 ?? ?? ?? ?? 48 89 44 24 ?? 48 8D 53 20 48 C7 44 24 ?? ?? 00 00 00", NULL);
    if (!pf) { logf_("  label key prefix not found"); return 0; }
    size_t pl = pf[21];
    uint8_t *pt = rel32_target(pf, 3, 7);
    if (pl < 4 || pl >= sizeof g_locPrefix || !in_sec(g_rdata, pt, pl)) { logf_("  label key prefix not recognised"); return 0; }
    for (size_t i = 0; i < pl; i++) if (pt[i] < 0x20 || pt[i] > 0x7E) { logf_("  label key prefix not text"); return 0; }
    memcpy(g_locPrefix, pt, pl); g_locPrefix[pl] = 0; g_locPrefixLen = pl;
    g_unitName = (UnitNameFn)(void *)gun; g_locStr = (LocStrFn)(void *)ls;
    REP_FN("GetUnitName", gun); REP_FN("Localize(std::string)", ls); REP_FN("label SetDescription", call_at(un, 22)); REP_OFF("loc prefix length", pl);
    return 1;
}

/* ---- the GUI's hovered dialog: mov rbx,[rip+H] ; lea rcx,[rip+H] ; mov rdx,rdi ; call WeakRef::Set ; test rbx,rbx ; je ; mov edx,2 (RP:496) ---- */
static int fd_hover(void)
{
    uint8_t *p = sig_unique("48 8B 1D ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? 48 8B D7 E8 ?? ?? ?? ?? 48 85 DB 74 ?? BA 02 00 00 00", "GUI hover update");
    if (!p) return 0;
    uint8_t *a = rel32_target(p, 3, 7), *b = rel32_target(p + 7, 3, 7);
    if (a != b || !in_sec(g_data, a, 8)) { logf_("  hovered dialog global not recognised"); return 0; }
    g_hovered = (uint8_t **)a;
    REP_FN("hovered dialog global", a);
    return 1;
}

/* ---- SetActive(dlg, on): ... mov ecx,[rcx+48] ; bit1 -> vt[5] ; bit2 -> vt[6]; the icon refresh uses it for its own
   overlays: mov rcx,[rsi+OVERLAY] ; test al,al ; je ; mov dl,1 ; call SetActive (RP:508) ---- */
static int fd_active(void)
{
    uint8_t *sa = find_fn("eDialog::SetActive", "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 0F B6 FA 8B 49 48 8B C1 D1 E8 83 E0 01 3B C7 74 ?? 83 E1 FD 8D 04 3F 0B C1 48 8B CB 89 43 48 48 8B 03 FF 50 28", NULL, NULL, 0);
    if (!sa) return 0;
    if (g_ok[FD_HINT]) {
        uint8_t *c = call_at(scan(E_ICON_REFRESH, 0x200, "48 8B 8E ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? B2 01 E8", NULL), 17);
        if (c != sa) { logf_("  SetActive is not what the icon refresh calls for its overlays"); return 0; }
    }
    g_setActive = (SetActiveFn)(void *)sa;
    REP_FN("eDialog::SetActive", sa);
    return 1;
}

/* ---- research line sprite: FX entry, the animator's colour, the sprite's quad cache (RP:533-563) ---- */
static int fd_linefx(void)
{
    if (!g_ok[FD_LINESETUP]) return 0;
    if (!V_ANIM) { logf_("  class Sprite::eFXAnimator not found"); return 0; }
    uint8_t *ls = (uint8_t *)(void *)g_lineSetup;
    /* xor r8d,r8d ; lea rdx,[rbp+X] ; lea rcx,[r15+FX] ; call FxHolder::Entry(holder, &out, id 0) */
    uint8_t *fe = scan(ls, 0x400, "45 33 C0 48 8D 55 ?? 49 8D 8F ?? ?? ?? ?? E8", NULL);
    if (!fe || !fn_is(call_at(fe, 14), "48 8B 41 20 48 8B 49 28 48 3B C1 74 ?? 0F 1F 00 44 39 40 08 74 ?? 48 83 C0 28 48 3B C1 75 ?? 48 89 0A 48 8B C2 C3", "FxHolder::Entry")) return 0;
    /* the new animator goes to entry+0x10: mov rax,[rbp+X] ; ... ; mov [rax+10],r9 ; call Commit */
    if (!scan(ls, 0x400, "48 8B 45 ?? 48 8D 55 ?? 45 0F B6 C6 49 8B C9 4C 89 48 10 E8", NULL)) { logf_("  ResearchLine::Setup: animator store not recognised"); return 0; }
    /* eFXAnimator vt[3] (the FX parser's "color" setter tail): or byte [rcx+40],2 ; mov byte [rcx+COLOR+3],FF ; ret */
    uint8_t *v3 = find_slot_fn("eFXAnimator::SetColorAlpha", "80 49 40 02 C6 41 ?? FF C3", NULL, "eFXAnimator", V_ANIM, SL_ANIM_COLOR);
    if (!v3) return 0;
    uint32_t color = (uint32_t)v3[6] - 3;
    /* LineSetup creates it white: mov dword [r9+COLOR],FFFFFFFF */
    char pat[64]; snprintf(pat, sizeof pat, "41 C7 41 %02X FF FF FF FF", color);
    if (color > 0x7F || !scan(ls, 0x400, pat, NULL)) { logf_("  line sprite color not recognised"); return 0; }
    /* the sprite caches its quad (color baked in); Sprite::Draw rebuilds it only while byte +BUILT is 0:
       mov rax,[rcx+ANIM] ; ... test byte [rax+40],1 ; jne ; mov byte [rcx+BUILT],0 ; cmp byte [rcx+BUILT],0 */
    uint8_t *sd = sig_unique("48 89 5C 24 10 48 89 6C 24 18 57 48 83 EC 30 48 8B 81 ?? ?? ?? ?? 49 8B E8 48 8B DA 48 8B F9 48 85 C0 74 ?? F6 40 40 01 75 ?? C6 41 ?? 00 80 79 ?? 00", "Sprite::Draw");
    if (!sd || sd[44] != sd[48]) { logf_("  sprite quad cache not recognised"); return 0; }
    /* LineSetup: mov rcx,[rbp+X] ; call FxEntry::Commit (binds the animator) ; mov eax,[rdi+8] ; mov byte [rdi+BUILT],r13b */
    snprintf(pat, sizeof pat, "E8 ?? ?? ?? ?? 8B 47 08 44 88 6F %02X", sd[44]);
    if (!scan(ls, 0x500, pat, NULL)) { logf_("  LineSetup does not reset the sprite cache as expected"); return 0; }
    O_LINE_FX = rd32(fe + 10); O_ANIM_COLOR = color; O_SPR_ANIM = rd32(sd + 18); O_SPR_BUILT = sd[44];
    REP_FN("FxHolder::Entry", call_at(fe, 14)); REP_FN("eFXAnimator::SetColorAlpha", v3); REP_FN("Sprite::Draw", sd);
    REP_OFF("line.fx", O_LINE_FX); REP_OFF("anim.color", O_ANIM_COLOR); REP_OFF("sprite.animator", O_SPR_ANIM); REP_OFF("sprite.built", O_SPR_BUILT);
    return 1;
}

/* ---- the line texture load, as LineSetup does it (RP:567-599) ---- */
static int fd_linetex(void)
{
    if (!g_ok[FD_LINEFX] || !g_ok[FD_HINT]) return 0;
    uint8_t *ls = (uint8_t *)(void *)g_lineSetup;
    /* call PathCtor ; mov r8d,LEN ; lea rdx,[literal] ; lea rcx,[rbp+P] ; call assign ; lea rcx,[rbp+P] ; call Normalize */
    uint8_t *pb = scan(ls, 0x80, "E8 ?? ?? ?? ?? 41 B8 ?? 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4D ?? E8 ?? ?? ?? ?? 48 8D 4D ?? E8", NULL);
    /* xor r9d,r9d ; lea rdx,[rbp+P] ; mov r8d,FLAGS ; mov rcx,rdi ; call Load ; mov rbx,[rdi+MAT] ; mov ecx,STATE ;
       call StateBits ; mov edx,eax ; mov rcx,rbx ; call SetState ; mov rcx,rdi ; call Finalize */
    uint8_t *lq = scan(ls, 0x300, "45 33 C9 48 8D 55 ?? 41 B8 ?? ?? ?? ?? 48 8B CF E8 ?? ?? ?? ?? 48 8B 5F ?? B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B D0 48 8B CB E8 ?? ?? ?? ?? 48 8B CF E8", NULL);
    /* lea rcx,[rbp+P] ; call PathDtor ; lea r11,[rsp+..]   (end of LineSetup) */
    uint8_t *pd = scan(ls, 0x500, "48 8D 4D ?? E8 ?? ?? ?? ?? 4C 8D 9C 24", NULL);
    /* one and the same path local everywhere, and the same assign the tooltip uses */
    if (!pb || !lq || !pd || pb[21] != pb[30] || lq[6] != pb[21] || pd[3] != pb[21] || call_at(pb, 22) != (uint8_t *)(void *)g_assign) {
        logf_("  line texture load not recognised"); return 0;
    }
    uint8_t *lit = rel32_target(pb + 11, 3, 7);
    size_t litLen = pb[7];
    if (litLen < 8 || litLen >= sizeof g_lineTexVanilla || !in_sec(g_rdata, lit, litLen) || !memchr(lit, '/', litLen)) {
        logf_("  line texture name not recognised"); return 0;
    }
    uint8_t *pc = call_at(pb, 0), *pn = call_at(pb, 31), *pdt = call_at(pd, 4), *sl = call_at(lq, 16), *sb = call_at(lq, 30), *ss = call_at(lq, 40), *sf = call_at(lq, 48);
    if (!fn_is(pc, "33 C0 0F 57 C0 0F 11 01 48 89 41 10 48 C7 41 18 0F 00 00 00 88 01 48 89 41 20", "ResourcePath::ctor") ||
        !fn_is(pdt, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 79 20", "ResourcePath::dtor") ||
        !fn_is(sl, "48 89 5C 24 08 48 89 6C 24 10 56 57 41 56 48 83 EC 70 48 8B EA 41 8B C1", "Sprite::Load") ||
        !fn_is(sf, "8B 41 2C 2B 41 24 99 2B C2 D1 F8", "Sprite::Finalize") || !pn || !in_text(pn) || !sb || !in_text(sb) || !ss || !in_text(ss)) return 0;
    char lp[32]; snprintf(lp, sizeof lp, "48 8B 4B %02X", lq[24]);   /* Load releases the old material: mov rcx,[rbx+MAT] */
    if (!scan(sl, 0x80, lp, NULL)) { logf_("  sprite material field mismatch"); return 0; }
    g_pathCtor = (ThisFn)(void *)pc; g_pathNorm = (ThisFn)(void *)pn; g_pathDtor = (ThisFn)(void *)pdt;
    g_spriteLoad = (SpriteLoadFn)(void *)sl; g_stateBits = (StateBitsFn)(void *)sb; g_setState = (SetStateFn)(void *)ss; g_spriteFinalize = (ThisFn)(void *)sf;
    g_loadFlags = (int)rd32(lq + 9); O_SPR_MAT = lq[24]; g_matState = (int)rd32(lq + 26);
    memcpy(g_lineTexVanilla, lit, litLen); g_lineTexVanilla[litLen] = 0; g_lineTexVanillaLen = litLen;
    REP_FN("ResourcePath::ctor", pc); REP_FN("ResourcePath::Normalize", pn); REP_FN("ResourcePath::dtor", pdt); REP_FN("Sprite::Load", sl);
    REP_FN("Material::StateBits", sb); REP_FN("Material::SetState", ss); REP_FN("Sprite::Finalize", sf);
    REP_OFF("sprite.material", O_SPR_MAT); REP_OFF("sprite load flags", g_loadFlags); REP_OFF("material state", g_matState); REP_OFF("line texture name length", litLen);
    return 1;
}

/* ==================================================================================== */
/* stage 2 (0.2) finders: one unit per new feature's own facts                          */
/* ==================================================================================== */

/* ---- any-of: the two predicates of the research screen, the icon map they walk, the tick box, the cost check.
   PrereqsMet(tree, icon) and CanResearchNow(tree, icon) are entry-hooked (rt_hooks.c): both entries must be
   16-aligned and start with the 5-byte, position independent `mov [rsp+8],rbx`. ---- */
static int fd_anyof(void)
{
    if (!g_ok[FD_TREE] || !g_ok[FD_NODE]) return 0;
    /* mov [rsp+8],rbx ; mov [rsp+10],rbp ; mov [rsp+18],rsi ; mov [rsp+20],rdi ; push r14 ; sub rsp,N ; mov eax,[rdx+STATE] ;
       mov r14,rcx ; cmp eax,1 ; je ; cmp eax,4 ; je ; lea rbx,[rdx+NAME] ; call Research() ; mov rcx,rax ; lea rdx,[rsp+X] ;
       mov r8,rbx ; call GetRequirements */
    uint8_t *pm = sig_unique("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC ?? 8B 82 ?? ?? ?? ?? 4C 8B F1 83 F8 01 0F 84 ?? ?? ?? ?? 83 F8 04 0F 84 ?? ?? ?? ?? 48 8D 5A ?? E8 ?? ?? ?? ?? 48 8B C8 48 8D 54 24 ?? 4C 8B C3 E8", "ResearchTree::PrereqsMet");
    /* ... push rdi,r12-r15 ; sub rsp,N ; mov rbx,rdx ; mov rsi,rcx ; add rdx,COST ; lea rcx,[rbx+RESOURCES] ; call Afford ; test al,al */
    uint8_t *cr = sig_unique("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55 41 56 41 57 48 83 EC ?? 48 8B DA 48 8B F1 48 81 C2 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0", "ResearchTree::CanResearchNow");
    if (!pm || !cr) return 0;
    if ((EXE_OFF(pm) & 15) || (EXE_OFF(cr) & 15)) { logf_("  any-of: a predicate entry is not 16-aligned"); return 0; }
    if (rd32(pm + 28) != O_ICON_STATE || pm[56] != O_DLG_NAME) { logf_("  PrereqsMet: icon state / name fields are not the known ones"); return 0; }
    uint8_t *getter = call_at(pm, 57), *greq = call_at(pm, 73);
    if (!fn_is(getter, "48 83 EC 28 8B 0D ?? ?? ?? ?? 65 48 8B 04 25 58 00 00 00", "Research singleton getter") ||
        !fn_is(greq, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC ?? 48 8D 79 10", "Research::GetRequirements")) return 0;
    /* the std::map<string, icon*> walk: mov rsi,[r14+MAP] ; mov rbx,[rsi+8] ; cmp byte [rbx+19],0 ; jne ; lea rcx,[rbx+20] */
    uint8_t *mp = scan(pm, 0x100, "49 8B B6 ?? ?? ?? ?? 48 8B 5E 08 80 7B 19 00 75 ?? 48 8D 4B 20", NULL);
    /* mov rbx,[rsi+40] ; mov rcx,rbx ; call IsTicked ; test al,al ; jne ; cmp dword [rbx+STATE],1 */
    uint8_t *tk = scan(pm, 0x100, "48 8B 5E 40 48 8B CB E8 ?? ?? ?? ?? 84 C0 75 ?? 83 BB ?? ?? ?? ?? 01", NULL);
    if (!mp || !tk || rd32(tk + 18) != O_ICON_STATE) { logf_("  PrereqsMet: icon map walk not recognised"); return 0; }
    uint8_t *it = call_at(tk, 7);
    if (!fn_is(it, "48 8B 81 ?? ?? ?? ?? 0F B6 80 ?? ?? ?? ?? C3", "ResearchIcon::IsTicked")) return 0;
    uint8_t *af = call_at(cr, 48);
    if (!fn_is(af, "F3 0F 10 01 0F 2F 02 72 ?? F3 0F 10 41 04 0F 2F 42 04 72 ?? F3 0F 10 41 08 0F 2F 42 08 72 ?? F3 0F 10 41 0C 0F 2F 42 0C 72 ?? B0 01 C3 32 C0 C3", "Research::Afford")) return 0;
    /* call Research() ; mov rcx,rax ; lea r8,[rbx+NAME] ; lea rdx,[rsp+X] ; call GetRequirements */
    uint8_t *g2 = scan(cr, 0x60, "E8 ?? ?? ?? ?? 48 8B C8 4C 8D 43 ?? 48 8D 54 24 ?? E8", NULL);
    uint8_t *mp2 = scan(cr, 0x100, "4C 8B BE ?? ?? ?? ?? 4D 8B 6F 08", NULL);          /* mov r15,[rsi+MAP] ; mov r13,[r15+8] */
    uint8_t *st2 = scan(cr, 0x100, "48 8B 46 40 83 B8 ?? ?? ?? ?? 01", NULL);          /* mov rax,[rsi+40] ; cmp dword [rax+STATE],1 */
    if (!g2 || !mp2 || !st2 || call_at(g2, 0) != getter || call_at(g2, 17) != greq || g2[11] != O_DLG_NAME ||
        rd32(mp2 + 3) != rd32(mp + 3) || rd32(st2 + 6) != O_ICON_STATE) { logf_("  CanResearchNow does not agree with PrereqsMet"); return 0; }
    uint32_t map = rd32(mp + 3), cost = rd32(cr + 37), res = rd32(cr + 44);
    if (g_ok[FD_LINESETUP] && map != g_iconMapLines) { logf_("  icon map: PrereqsMet says +0x%X, the line loop +0x%X", map, g_iconMapLines); return 0; }
    if (cost > 0x1000 || res > 0x1000 || (cost < res ? res - cost : cost - res) < 16) { logf_("  icon cost / resources fields not plausible"); return 0; }
    O_TREE_MAP = map; O_ICON_TICKBOX = rd32(it + 3); O_TICK_BYTE = rd32(it + 10); O_ICON_COST = cost; O_ICON_RES = res;
    E_PREREQS_MET = pm; E_CAN_RESEARCH = cr; g_afford = (AffordFn)(void *)af;
    REP_FN("ResearchTree::PrereqsMet", pm); REP_FN("ResearchTree::CanResearchNow", cr); REP_FN("ResearchIcon::IsTicked", it);
    REP_FN("Research::Afford", af); REP_FN("Research::GetRequirements", greq); REP_FN("Research singleton getter", getter);
    REP_OFF("tree.iconMap(PrereqsMet)", map); REP_OFF("icon.tickBox", O_ICON_TICKBOX); REP_OFF("tickBox.ticked", O_TICK_BYTE);
    REP_OFF("icon.cost", cost); REP_OFF("icon.resources", res);
    REP_OFF("PrereqsMet call sites", callers(pm, NULL)); REP_OFF("CanResearchNow call sites", callers(cr, NULL));
    return 1;
}

/* ---- the army played, as the text that fills "unit_research_%1%.set": the campaign session is embedded in the
   campaign view (the view's research buy: lea rcx,[rbx+SESSION]), the session's army name object is what the research
   loader is given (lea rdx,[rdi+ARMY]) and the loader reads its std::string (add rdi,STR). ---- */
static int fd_army(void)
{
    if (!V_VIEW) { logf_("  class eGUI_DynamicCampaignView not found"); return 0; }
    /* lea rsi,[rdx+4] ; mov rbx,rcx ; lea rdx,[rcx+RES] ; mov rbp,r8 ; mov rcx,rsi ; call afford ; test al,al ; je ; mov rdx,rsi ;
       lea rcx,[rbx+RES] ; call subtract ; lea rcx,[rbx+SESSION] ; mov rdx,rbp ; call addUnlocked */
    uint8_t *rb = sig_unique("48 8D 72 04 48 8B D9 48 8D 91 ?? ?? ?? ?? 49 8B E8 48 8B CE E8 ?? ?? ?? ?? 84 C0 74 ?? 48 8B D6 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? 48 8B D5 E8", "campaign view research buy");
    if (!rb) return 0;
    uint32_t res = rd32(rb + 10), ses = rd32(rb + 47);
    if (rd32(rb + 35) != res || res <= ses || res - ses > 0x400 || ses < 0x100 || ses > 0x1000) { logf_("  session inside the view: offset not plausible"); return 0; }
    uint8_t *lit = find_cstr(g_rdata, "/set/dynamic_campaign/unit_research_%1%.set");
    if (!lit) { logf_("  research file name literal not found"); return 0; }
    /* Research::Load, from the literal's own reference (never through a call: gem_campaignlink, which loads before
       us, repoints the battle-start call to its own page):
       Load(research, armyName, x): ... mov rdi,rdx ... lea rdx,[file name literal] ... add rdi,STR ; cmp qword [rdi+18],0F */
    uint8_t *lr = NULL, *load = NULL; int refs = 0;
    for (uint8_t *q = g_text.p; (q = scan(q, (size_t)(g_text.p + g_text.n - q), "48 8D 15 ?? ?? ?? ??", NULL)); q++)
        if (rel32_target(q, 3, 7) == lit) { lr = q; refs++; }
    uint8_t *sq = refs == 1 ? scan(lr, 0x40, "48 83 C7 ?? 48 83 7F 18 0F", NULL) : NULL;
    if (!sq) { logf_("  research file name: %d reference(s) in the code / the army string read not recognised", refs); return 0; }
    /* its entry: the nearest 16-aligned address before the reference that follows int3 padding or a ret */
    for (uint8_t *f = lr - ((size_t)lr & 15); !load && f > g_text.p && lr - f <= 0x80; f -= 16)
        if (f[-1] == 0xCC || f[-1] == 0xC3) load = f;
    if (!load || !scan(load, (size_t)(lr - load), "48 8B FA", NULL)) { logf_("  Research::Load entry not recognised"); return 0; }
    /* call Research() ; mov rcx,rax ; lea rdx,[rdi+ARMY] ; mov r8,rbx ; call Research::Load
       the site is known by its FIRST call (the research getter); the second goes to Load or, repointed by another
       dll, to a page outside the exe (that dll chains to Load) */
    Sig s, gs; sig_parse("E8 ?? ?? ?? ?? 48 8B C8 48 8D 97 ?? ?? ?? ?? 4C 8B C3 E8", &s);
    sig_parse("48 83 EC 28 8B 0D ?? ?? ?? ?? 65 48 8B 04 25 58 00 00 00", &gs);
    uint8_t *site = NULL; uint32_t army = 0, str = sq[3]; int sites = 0, foreign = 0;
    for (uint8_t *p = g_text.p, *end = g_text.p + g_text.n; (p = sig_next(p, end, &s)); p++) {
        uint8_t *g = rel32_target(p, 1, 5), *l = rel32_target(p + 18, 1, 5);
        if (!in_text(g) || !sig_match(g, &gs)) continue;
        if (in_image(l) && l != load) continue;                                /* a call to other engine code */
        if (sites && rd32(p + 11) != army) { logf_("  research load: two call sites disagree on the army field"); return 0; }
        if (!site) site = p;
        army = rd32(p + 11); sites++; foreign += !in_image(l);
    }
    if (!site || army > 0x1000 || !str || str > 0x58) { logf_("  research load call (the army name) not found"); return 0; }
    if (foreign) logf_("  research load call at exe+0x%llX is repointed by another dll (gem_campaignlink does that): fine, only its army operand is read", EXE_OFF(site) + 18);
    O_VIEW_SESSION = ses; O_SES_ARMY = army; O_NAME_STR = str;
    REP_FN("campaign view research buy", rb); REP_FN("research load call site", site); REP_FN("Research::Load", load);
    REP_FN("research file name reference", lr);
    REP_OFF("view.session", ses); REP_OFF("session.army", army); REP_OFF("name.string", str);
    return 1;
}

/* ---- buttons: AddNotifyMapping (a click -> the tree's Notify with our code), the frame flag the tree's own Bind
   sets on btn_clear / btn_research, eFrameButton::SetText, localized texts (CU:466, gem_unithistory find_gui) ---- */
static int fd_button(void)
{
    if (!g_ok[FD_TREE]) return 0;
    if (!V_FBTN) { logf_("  class eFrameButton not found"); return 0; }
    uint8_t *nm = sig_unique("48 89 5C 24 10 44 89 4C 24 20 44 89 44 24 18 55 56 57 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 4C 8B 91 ?? ?? ?? ?? 48 8B FA 4C 8B F9 49 8B 02 49 3B C2", "eDialog::AddNotifyMapping");
    if (!nm) return 0;
    /* its duplicate check: mov rdx,[rax+20] ; lea rbx,[rax+20] ; test rdx,rdx ; je ; cmp rdx,rdi ; jne ; movsxd rcx,r8d ;
       cmp [rax+10],rcx ; jne ; cmp r9d,[rax+18]   -> list node {next, prev, cmd +0x10, code +0x18, destination +0x20} */
    if (!scan(nm, 0x70, "48 8B 50 20 48 8D 58 20 48 85 D2 74 ?? 48 3B D7 75 ?? 49 63 C8 48 39 48 10 75 ?? 44 3B 48 18", NULL)) { logf_("  AddNotifyMapping: mapping list not recognised"); return 0; }
    /* tree Bind: mov rax,[r14+BTN] ; mov r9d,CODE ; mov r8d,7 ; mov rdx,r14 ; or byte [rax+FRAME],1 ; mov rcx,[r14+BTN] ; call AddNotifyMapping */
    uint32_t frame = 0; int stores = 0;
    for (uint8_t *p = E_TREE_BIND; (p = scan(p, (size_t)(E_TREE_BIND + 0x1400 - p), "41 B8 07 00 00 00 49 8B D6 80 88 ?? ?? ?? ?? 01 49 8B 8E ?? ?? ?? ?? E8", NULL)); p++) {
        if (rel32_target(p + 23, 1, 5) != nm) continue;
        if (stores && rd32(p + 11) != frame) { logf_("  tree Bind: two different button frame flags"); return 0; }
        frame = rd32(p + 11); stores++;
    }
    if (!stores || frame > 0x1000) { logf_("  tree Bind: button binding (frame flag + AddNotifyMapping) not recognised"); return 0; }
    /* eFrameButton::SetText(const std::string&) = vt[25]: cmp qword [rdx+18],0F ; lea rdi,[rcx+TEXT]. The engine has
       byte-identical copies of it: the one in the button's slot is taken. */
    uint8_t *stx = find_slot_fn("eFrameButton::SetText", "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 83 7A 18 0F 48 8D 79 ?? 48 8B DA 48 8B F1", NULL, "eFrameButton", V_FBTN, SL_BTN_SETTEXT);
    if (!stx) return 0;
    /* localized text of a key, as the tree labels btn_clear: lea rcx,[key] ; call LocEntry ; mov rcx,rax ; call LocText ; mov rdx,rax */
    uint8_t *cr = find_cstr(g_rdata, "main_menu2/dynamic_campaign/clearResearch"), *le = NULL, *lt = NULL;
    for (uint8_t *p = g_text.p; cr && (p = scan(p, (size_t)(g_text.p + g_text.n - p), "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D0", NULL)); p++)
        if (rel32_target(p, 3, 7) == cr) { le = rel32_target(p + 7, 1, 5); lt = rel32_target(p + 15, 1, 5); break; }
    if (!le || !fn_is(le, "40 53 48 81 EC ?? ?? ?? ?? 33 C0", "Localization::Entry") ||
        !fn_is(lt, "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 43 ?? 48 83 C4 20 5B C3", "Localization::Text")) return 0;
    if (g_ok[FD_HINT] && lt != (uint8_t *)(void *)g_locText) { logf_("  button texts: LocText is not the tooltip's"); return 0; }
    O_DLG_NOTIFY = rd32(nm + 37); O_FBTN_FRAME = frame; O_BTN_TEXT = stx[29];
    g_notifyMap = (NotifyMapFn)(void *)nm; g_btnSetText = (SetTextFn)(void *)stx; g_locEntry = (LocEntryFn)(void *)le; g_locEntryText = (LocTextFn)(void *)lt;
    REP_FN("vtable eFrameButton", V_FBTN); REP_FN("eDialog::AddNotifyMapping", nm); REP_FN("eFrameButton::SetText", stx);
    REP_FN("Localization::Entry", le); REP_FN("Localization::Text(buttons)", lt);
    REP_OFF("dlg.notifyList", O_DLG_NOTIFY); REP_OFF("button.frameFlag", frame); REP_OFF("button.text", O_BTN_TEXT); REP_OFF("tree Bind button bindings", stores);
    return 1;
}

/* ---- research data singleton and its IconGap (row pitch = icon height + IconGap). LayoutInit:
   call Research() ; mov rcx,rax ; mov [rbp+X],rax ; mov r13,rax ; call IconGap(research) ; mov rcx,r13 ; mov [rbp+Y],rax ; mov rdi,rax ; call
   and rdi is what the icon placement adds to the icon size (fd_geom's pattern). ---- */
static int fd_research(void)
{
    if (!g_ok[FD_TREE]) return 0;
    uint8_t *p = scan(E_TREE_LAYOUTINIT, 0x80, "E8 ?? ?? ?? ?? 48 8B C8 48 89 85 ?? ?? ?? ?? 4C 8B E8 E8 ?? ?? ?? ?? 49 8B CD 48 89 85 ?? ?? ?? ?? 48 8B F8 E8", NULL);
    if (!p) { logf_("  LayoutInit: research data / IconGap read not recognised"); return 0; }
    uint8_t *getter = call_at(p, 0), *gap = call_at(p, 18);
    if (!fn_is(getter, "48 83 EC 28 8B 0D ?? ?? ?? ?? 65 48 8B 04 25 58 00 00 00", "Research singleton getter") ||
        !fn_is(gap, "48 8B 41 ?? C3", "Research::IconGap")) return 0;
    /* the getter's normal exit: jg init ; lea rax,[singleton] ; add rsp,28 ; ret */
    uint8_t *lea = scan(getter, 0x40, "7F ?? 48 8D 05 ?? ?? ?? ?? 48 83 C4 28 C3", NULL);
    uint8_t *obj = lea ? rel32_target(lea + 2, 3, 7) : NULL;
    if (!obj || !in_sec(g_data, obj, 0x20) || gap[3] > 0x40) { logf_("  research singleton not recognised"); return 0; }
    /* the icon placement uses that value: movsxd rcx,[r14+SIZE] ; xorps xmm0,xmm0 ; add rcx,rdi */
    if (!scan(E_TREE_LAYOUTINIT, 0xC00, "49 63 8E ?? ?? ?? ?? 0F 57 C0 48 03 CF", NULL)) { logf_("  LayoutInit: icon placement does not add the gap as expected"); return 0; }
    g_research = obj; O_RESEARCH_GAP = gap[3];
    REP_FN("Research singleton getter(LayoutInit)", getter); REP_FN("research singleton", obj); REP_FN("Research::IconGap", gap); REP_OFF("research.iconGap", O_RESEARCH_GAP);
    return 1;
}

/* ---- ePercentPanel / ePercentLayout: where the "percent" shares of a PercentPanel's children live.
   panel+LAYOUT = the layout object; layout+MAP = std::map<child, float>: node key +KEY (the child), share +PCT. ---- */
static int fd_percent(void)
{
    if (!g_ok[FD_DIALOG] || !g_ok[FD_GEOM]) return 0;
    if (!V_PPANEL || !V_PLAYOUT) { logf_("  class ePercentPanel / ePercentLayout not found"); return 0; }
    /* panel vt[19]: push rbx ; sub rsp,30 ; mov rbx,rcx ; call base ; cmp qword [rbx+LAYOUT],0 ; jne   (creates its layout once) */
    uint8_t *pli = find_slot_fn("ePercentPanel::LayoutInit", "40 53 48 83 EC ?? 48 8B D9 E8 ?? ?? ?? ?? 48 83 BB ?? ?? ?? ?? 00 75 ?? 48 8B 03 48 8D 54 24 ?? 48 8B CB FF 90", NULL, "ePercentPanel", V_PPANEL, SL_LAYOUTINIT);
    if (!pli) return 0;
    /* layout vt[4] Arrange(layout, panel): mov eax,[rdx+SIZE] ; lea r8,[rdx+INSETS] ; sub eax,[r8+8] ; sub eax,[r8] */
    uint8_t *ar = find_slot_fn("ePercentLayout::Arrange", "48 89 5C 24 10 55 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 8B 82 ?? ?? ?? ?? 4C 8D 82 ?? ?? ?? ?? 41 2B 40 08 41 2B 00", NULL, "ePercentLayout", V_PLAYOUT, SL_LM_ARRANGE);
    if (!ar) return 0;
    if (rd32(ar + 23) != O_DLG_SIZE) { logf_("  ePercentLayout::Arrange: panel size field mismatch"); return 0; }
    /* the worker it calls: ... mov rbx,[rdx+CHILD+8] ; xor r12d,r12d ; sub rbx,[rdx+CHILD] */
    uint8_t *in = sig_unique("48 8B C4 4C 89 48 20 48 89 50 10 48 89 48 08 55 53 41 54 41 55 41 56 41 57 48 8D 68 ?? 48 81 EC ?? ?? ?? ?? 48 8B 9A ?? ?? ?? ?? 45 33 E4 48 2B 9A ?? ?? ?? ??", "ePercentLayout arrange worker");
    if (!in) return 0;
    int called = 0;
    for (uint8_t *q = ar; q < ar + 0x400 && !called; q++) if (q[0] == 0xE8 && rel32_target(q, 1, 5) == in) called = 1;
    if (!called || rd32(in + 39) != O_DLG_CHILD + 8 || rd32(in + 49) != O_DLG_CHILD) { logf_("  ePercentLayout: arrange worker not tied to the layout / child vector"); return 0; }
    /* mov rdi,[r13+MAP] ; mov r12,rdi ; mov rax,[rdi+8] ; cmp byte [rax+19],0 ; jne ; nop ; cmp [rax+KEY],r15 */
    uint8_t *mp = scan(in, 0x800, "49 8B 7D ?? 4C 8B E7 48 8B 47 08 80 78 19 00", NULL);
    uint8_t *ky = mp ? scan(mp, 0x20, "4C 39 78 ?? 73", NULL) : NULL;
    /* cvtdq2ps xmm0,xmm0 ; mulss xmm0,[r13+PCT] ; cvttss2si esi,xmm0   (share of the free size, truncated) */
    uint8_t *pc = scan(in, 0x800, "0F 5B C0 F3 41 0F 59 45 ?? F3 0F 2C F0", NULL);
    if (!mp || !ky || !pc || ky[3] != MAP_KEY || pc[8] <= ky[3] || pc[8] > 0x40) { logf_("  ePercentLayout: share map not recognised"); return 0; }
    O_PANEL_LAYOUT = rd32(pli + 17); O_PL_MAP = mp[3]; O_PL_KEY = ky[3]; O_PL_PCT = pc[8];
    /* the layout clamps a child through its vt[22] / vt[23]: a library that uses the base getters has its min size in the field */
    g_libMinIsField = V_LIB && E_GETMIN && V_LIB[SL_GETMIN] == (void *)E_GETMIN;
    REP_FN("vtable ePercentPanel", V_PPANEL); REP_FN("vtable ePercentLayout", V_PLAYOUT); REP_FN("ePercentPanel::LayoutInit", pli);
    REP_FN("ePercentLayout::Arrange", ar); REP_FN("ePercentLayout arrange worker", in);
    REP_OFF("panel.layout", O_PANEL_LAYOUT); REP_OFF("percentLayout.map", O_PL_MAP); REP_OFF("percentNode.child", O_PL_KEY); REP_OFF("percentNode.share", O_PL_PCT);
    REP_OFF("library min size is the dialog field", g_libMinIsField);
    return 1;
}

/* ---- the library's draw (vt[30]): eDialog::Draw, a child widget shown while the scene is not ready, then (ready)
   the 3D scene is rendered through the library's engine. Skipped for the inspector the preview toggle hid.
   mov [rsp+10],rbx ; mov [rsp+18],rsi ; push rdi ; sub rsp,N ; mov rbx,rcx ; call eDialog::Draw ; mov rdi,[rbx+WIDGET] ;
   xor esi,esi ; cmp [rbx+READY],sil ; sete sil ---- */
static int fd_libdraw(void)
{
    if (!V_LIB) { logf_("  class eGUI_MultiplayerLibrary not found"); return 0; }
    uint8_t *f = find_slot_fn("MultiplayerLibrary::Draw", "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC ?? 48 8B D9 E8 ?? ?? ?? ?? 48 8B BB ?? ?? ?? ?? 33 F6 40 38 B3 ?? ?? ?? ?? 40 0F 94 C6", NULL, "MultiplayerLibrary", V_LIB, SL_DRAW);
    if (!f) return 0;
    if (g_ok[FD_MARK] && call_at(f, 18) != E_DLG_DRAW) { logf_("  library draw does not start with eDialog::Draw"); return 0; }
    if (g_ok[FD_LIB] && rd32(f + 35) != O_LIB_READY) { logf_("  library draw: ready flag +0x%X is not ShowTemplate's +0x%X", rd32(f + 35), O_LIB_READY); return 0; }
    E_LIB_DRAW = f;
    REP_FN("MultiplayerLibrary::Draw", f); REP_OFF("lib.busyWidget(Draw)", rd32(f + 26)); REP_OFF("lib.ready(Draw)", rd32(f + 35));
    return 1;
}

/* ---- 0.3: the research file's row parser and the reader / lexer fields its hook reads (";any" marks, rt_marks.c).
   Research::Load calls the row parser once per research entry with ctx = {reader*, ..}. Everything is found by a
   unique signature; the call chain row parser -> ReadString -> next token -> lexer next is only a cross-check, used
   where the calls still point into the exe (rules\dll_dev.md: a call another dll repointed is not followed).
     row parser   mov [rsp+10],dl ; push rbp ; push rbx ; push rsi ; push r12 ; lea rbp,[rsp+X] ; sub rsp,N ; mov r12,rcx ;
                  mov byte [rbp+Y],0 ; mov rcx,[rcx]            (ctx[0] = the reader)
     reader       next token: mov rax,[rcx+END] ; .. ; mov rbx,[rax-8]   (top lexer = end[-8])
                  end of file: sub rax,[rdi+BEGIN] ; sar rax,3 ; cmp rax,1  (an included file is popped while more than one)
     lexer        next: mov r8,[rsi+CURSOR] ; movsx rdx,byte [r8] ; test dl,dl   (NUL = end of text)
                  ctor: lea rdi,[rbx+TEXT] (std::string, the whole file) ; lea rcx,[rbx+NAME] (file name)
                  start: lea r12,[rcx+TEXT] ; data pointer ; mov [rax+CURSOR],r12   (the cursor starts at the text) ---- */
static int fd_rowparse(void)
{
    uint8_t *rp = sig_unique("88 54 24 10 55 53 56 41 54 48 8D 6C 24 ?? 48 81 EC ?? ?? 00 00 4C 8B E1 C6 45 ?? 00 48 8B 09", "research row parser");
    if (!rp) return 0;
    if ((uintptr_t)rp & 15) { logf_("  research row parser: entry exe+0x%llX is not 16-aligned", EXE_OFF(rp)); return 0; }
    /* it is the function that asks for the word "requires": lea rdx,["requires"] */
    uint8_t *rq = NULL;
    for (uint8_t *p = rp; !rq && (p = scan(p, (size_t)(rp + 0x100 - p), "48 8D 15 ?? ?? ?? ??", NULL)); p++) {
        uint8_t *t = rel32_target(p, 3, 7);
        if (in_sec(g_rdata, t, 9) && !memcmp(t, "requires", 9)) rq = p;
    }
    if (!rq) { logf_("  research row parser: no \"requires\" keyword read in its first 0x100 bytes"); return 0; }
    uint8_t *top = sig_unique("48 8B 41 ?? 48 8B F9 48 8D 4C 24 ?? 0F 29 74 24 ?? 48 8B 58 F8 8B 03", "reader next token (top lexer)");
    uint8_t *beg = sig_unique("48 2B 47 ?? 48 C1 F8 03 48 83 F8 01", "reader end of file (lexer stack)");
    uint8_t *cur = sig_unique("4C 8B 46 ?? 49 0F BE 10 84 D2", "lexer next (cursor)");
    uint8_t *lc = sig_unique("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 20 48 8B D9 4C 8D 72 10 33 C9", "lexer constructor");
    uint8_t *st = sig_unique("4C 8D A1 ?? ?? ?? ?? 49 83 7C 24 18 0F 76 04 4D 8B 24 24 48 8B 9C 24 ?? ?? ?? ?? 4C 89 60 ??", "lexer start (cursor = text)");
    if (!top || !beg || !cur || !lc || !st) return 0;
    uint8_t *tx = scan(lc, 0x80, "48 8D BB ?? ?? 00 00 0F 11 43 08 48 89 4B 18 48 C7 43 20 0F 00 00 00", NULL);
    uint8_t *nm = scan(lc, 0x100, "48 8D 8B ?? ?? 00 00 4C 89 8B ?? ?? 00 00 E8", NULL);
    if (!tx || !nm) { logf_("  lexer constructor: text / file name strings not recognised"); return 0; }
    uint32_t oEnd = top[3], oBeg = beg[3], oCur = cur[3], oText = rd32(tx + 3), oName = rd32(nm + 3);
    if (oEnd != oBeg + 8 || oBeg > 0x70) { logf_("  reader: lexer stack begin +0x%X / end +0x%X are not one vector", oBeg, oEnd); return 0; }
    if (rd32(st + 3) != oText || st[30] != oCur) { logf_("  lexer: the cursor (+0x%X) does not start at the text string (+0x%X)", oCur, oText); return 0; }
    if (oName < oText + 0x20 || oName > 0x400 || oCur >= oText) { logf_("  lexer: field order cursor +0x%X / text +0x%X / name +0x%X not as expected", oCur, oText, oName); return 0; }
    /* cross-check through the calls that are still the engine's: row parser +0x2B -> ReadString, +9 -> next token,
       +0x6D -> lexer next */
    uint8_t *rs = call_at(rp, 0x2B), *nt = rs && in_text(rs) ? call_at(rs, 9) : NULL, *ln = nt && in_text(nt) ? call_at(nt, 0x6D) : NULL;
    if (!rs) { logf_("  research row parser: no call where it reads the entry name (+0x2B)"); return 0; }
    if (nt && in_text(nt) && (top < nt || top > nt + 0x40 || beg < nt || beg > nt + 0x400)) { logf_("  reader: the row parser's ReadString does not lead to the next-token code found"); return 0; }
    if (ln && in_text(ln) && (cur < ln || cur > ln + 0x200)) { logf_("  lexer: the reader's next token does not lead to the lexer code found"); return 0; }
    int chain = (in_text(rs) ? 1 : 0) + (nt && in_text(nt) ? 1 : 0) + (ln && in_text(ln) ? 1 : 0);
    if (chain < 3) logf_("  research row parser: a call on the way to the lexer no longer points into the exe (another dll's hook) - signatures alone used");
    E_ROW_PARSE = rp; O_RD_STACK = oBeg; O_RD_STACKEND = oEnd; O_LX_CURSOR = oCur; O_LX_TEXT = oText; O_LX_NAME = oName;
    REP_FN("Research row parser", rp); REP_OFF("row parser \"requires\" read", (unsigned long long)(rq - rp));
    REP_FN("Reader::ReadString", in_text(rs) ? rs : NULL); REP_FN("Reader::NextToken", nt && in_text(nt) ? nt : NULL);
    REP_FN("Lexer::Next", ln && in_text(ln) ? ln : NULL); REP_FN("Lexer::ctor", lc);
    REP_OFF("reader.lexerStack", oBeg); REP_OFF("reader.lexerStackEnd", oEnd); REP_OFF("lexer.cursor", oCur);
    REP_OFF("lexer.text", oText); REP_OFF("lexer.fileName", oName);
    return 1;
}

/* a slot that must hold exactly this engine function (another dll's hook there = not usable for the bands) */
static int slot_is(const char *cls, void **vt, int slot, uint8_t *fn, const char *fnName)
{
    if (slot_check(cls, vt, slot, fn) == SLOT_ENGINE) return 1;
    logf_("  %s[%d] is not %s", cls, slot, fnName);
    return 0;
}

/* ---- 0.3 section bands: the classes of the layout's band widgets and the facts the placing rests on.
   ePictureDialog / GUI2::ePanel use eDialog's own slots 5 / 14 / 16 / 21 / 30 (pointer equality with what fd_dialog /
   fd_geom / fd_mark found), so the 0.2 primitives apply to them. ePanel::LayoutInit makes a layout only when
   [panel+LAYOUT] is empty and its CreateLayout gives one. eDialog::DialogAt (slot 21) returns the dialog itself only
   when flags bit 2 and byte [dlg+HIT] bit 2 are set:
     mov eax,[r14+48] ; shr eax,2 ; test al,1 ; je ; movzx eax,byte [r14+HIT] ; shr al,2 ; test al,1 ---- */
static int fd_section(void)
{
    if (!g_ok[FD_DIALOG] || !g_ok[FD_GEOM] || !g_ok[FD_MARK] || !g_ok[FD_TREE]) return 0;
    if (!V_PICTURE || !V_PANEL) { logf_("  class ePictureDialog / ePanel not found"); return 0; }
    uint8_t *at = find_slot_fn("eDialog::DialogAt", "48 89 5C 24 10 48 89 74 24 18 57 41 56 41 57 48 83 EC 20 4C 8B FA 4C 8B F1 E8", NULL, "eDialog", V_DIALOG, SL_DIALOGAT);
    if (!at) return 0;
    uint8_t *hit = scan(at, 0x100, "41 8B 46 48 C1 E8 02 A8 01 74 ?? 41 0F B6 46 ?? C0 E8 02 A8 01", NULL);
    if (!hit || hit[15] < O_DLG_FLAGS + 4 || hit[15] > 0x7F) { logf_("  eDialog::DialogAt: mouse-target test not recognised"); return 0; }
    static const struct { int slot; uint8_t **fn; const char *name; } same[] = {
        { SL_VISCHANGED, &E_VISCHANGED, "eDialog::OnVisibilityChanged" }, { SL_POSCHANGED, &E_POSCHANGED, "eDialog::OnPositionChanged" },
        { SL_SETSIZE, &E_SETSIZE, "eDialog::SetSize" }, { SL_DRAW, &E_DLG_DRAW, "eDialog::Draw" },
    };
    for (size_t i = 0; i < sizeof same / sizeof same[0]; i++)
        if (!slot_is("ePictureDialog", V_PICTURE, same[i].slot, *same[i].fn, same[i].name) || !slot_is("ePanel", V_PANEL, same[i].slot, *same[i].fn, same[i].name)) return 0;
    if (!slot_is("ePictureDialog", V_PICTURE, SL_DIALOGAT, at, "eDialog::DialogAt") || !slot_is("ePanel", V_PANEL, SL_DIALOGAT, at, "eDialog::DialogAt")) return 0;
    /* panel vt[19]: push rbx ; sub rsp,30 ; mov rbx,rcx ; call base ; cmp qword [rbx+LAYOUT],0 ; jne ; .. call [rax+CreateLayout] */
    uint8_t *pli = find_slot_fn("ePanel::LayoutInit", "40 53 48 83 EC ?? 48 8B D9 E8 ?? ?? ?? ?? 48 83 BB ?? ?? ?? ?? 00 75 ?? 48 8B 03 48 8D 54 24 ?? 48 8B CB FF 90", NULL, "ePanel", V_PANEL, SL_LAYOUTINIT);
    if (!pli) return 0;
    if (g_ok[FD_PERCENT] && rd32(pli + 17) != O_PANEL_LAYOUT) { logf_("  ePanel::LayoutInit: layout field mismatch"); return 0; }
    if (!g_ok[FD_PERCENT]) O_PANEL_LAYOUT = rd32(pli + 17);
    if (O_PANEL_LAYOUT < 0x100 || O_PANEL_LAYOUT > 0x400) { logf_("  ePanel::LayoutInit: layout field +0x%X not plausible", O_PANEL_LAYOUT); return 0; }
    O_DLG_HIT = hit[15];
    REP_FN("vtable ePictureDialog", V_PICTURE); REP_FN("vtable ePanel", V_PANEL); REP_FN("eDialog::DialogAt", at);
    REP_FN("ePanel::LayoutInit", pli); REP_OFF("dlg.hitFlags", O_DLG_HIT); REP_OFF("panel.layout(ePanel)", rd32(pli + 17));
    return 1;
}

/* ---- 0.3 section labels: eStaticText. SetText(const std::string&) = vt[25] (the engine has byte-identical copies:
   the one in the slot is taken). eDialog::GetPreferredSize(dlg, out) = vt[56]:
     cmp dword [rcx+PREF],0 ; mov rbx,rdx ; mov rdi,rcx ; je ; cmp dword [rcx+PREF+4],0 ; je ; lea r8,[rcx+PREF] ; call clamp
   (a preferred size that is set wins, else the dialog measures itself: a static text its text). ---- */
static int fd_seclabel(void)
{
    if (!g_ok[FD_DIALOG] || !g_ok[FD_GEOM]) return 0;
    if (!V_STEXT) { logf_("  class eStaticText not found"); return 0; }
    uint8_t *stx = find_slot_fn("eStaticText::SetText", "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 83 7A 18 0F 48 8D 79 ?? 48 8B DA 48 8B F1", NULL, "eStaticText", V_STEXT, SL_SETTEXT);
    if (!stx) { logf_("  eStaticText::SetText not recognised"); return 0; }
    uint8_t *gp = find_slot_fn("eDialog::GetPreferredSize", "48 89 5C 24 10 56 57 41 56 48 83 EC 20 83 B9 ?? ?? ?? ?? 00 48 8B DA 48 8B F9 74 ?? 83 B9 ?? ?? ?? ?? 00 74 ?? 4C 8D 81", NULL, "eDialog", V_DIALOG, SL_GETPREF);
    if (!gp) return 0;
    if (rd32(gp + 15) != O_DLG_PREF || rd32(gp + 30) != O_DLG_PREF + 4 || rd32(gp + 40) != O_DLG_PREF) { logf_("  eDialog::GetPreferredSize: preferred size field mismatch"); return 0; }
    if (!slot_is("eStaticText", V_STEXT, SL_GETPREF, gp, "eDialog::GetPreferredSize") || !slot_is("eStaticText", V_STEXT, SL_VISCHANGED, E_VISCHANGED, "eDialog::OnVisibilityChanged") ||
        !slot_is("eStaticText", V_STEXT, SL_POSCHANGED, E_POSCHANGED, "eDialog::OnPositionChanged") || !slot_is("eStaticText", V_STEXT, SL_SETSIZE, E_SETSIZE, "eDialog::SetSize")) return 0;
    g_stSetText = (SetTextFn)(void *)stx; g_getPref = (GetPrefFn)(void *)gp;
    REP_FN("vtable eStaticText", V_STEXT); REP_FN("eStaticText::SetText", stx); REP_FN("eDialog::GetPreferredSize", gp);
    REP_OFF("staticText.text", stx[29]);
    return 1;
}

/* Soft value, no feature depends on it: the dialog's text style object. eDialog::LayoutInit (vt[19]) makes it:
     or dword [rbx+48],200000h ; cmp qword [rbx+STYLE],0 ; jne ; mov rax,[rbx] ; mov rcx,rbx ; call [rax+210h] ; mov [rbx+STYLE],rax
   and the text refresh that a FrameButton's SetText and a StaticText's measure end in reads it with no null test:
     mov rcx,[rbx+STYLE] ; mov rax,[rcx] ; .. ; jmp [rax+8]
   Both places must name the same field. Not found = 0 = the "its LayoutInit has run" check of button texts / label
   sizes is off (0.2's behaviour), logged. */
static void find_textstyle(void)
{
    O_DLG_STYLE = 0;
    if (!g_ok[FD_DIALOG]) return;
    uint8_t *li = sig_unique("81 4B 48 00 00 20 00 48 83 BB ?? ?? ?? ?? 00 75 13 48 8B 03 48 8B CB FF 90 ?? ?? ?? ?? 48 89 83 ?? ?? ?? ?? 48 83 C4 20 5B C3", "eDialog::LayoutInit (text style made)");
    uint8_t *use = sig_unique("74 1F 48 8B 43 28 0F BA F1 0D 89 4B 48 48 8D 4B 28 FF 50 08 81 4B 48 00 20 00 00 48 83 C4 20 5B C3 48 8B 8B ?? ?? ?? ?? 48 8B 01 48 83 C4 20 5B 48 FF 60 08", "dialog text refresh (text style used)");
    uint32_t o = li ? rd32(li + 10) : 0;
    if (!li || !use || o != rd32(li + 32) || o != rd32(use + 36) || o < 0x50 || o > 0x400 || (o & 7) ||
        slot_check("eDialog", V_DIALOG, SL_LAYOUTINIT, li - 0x2A) == SLOT_BAD) {
        logf_("  dialog text style field not recognised - button texts / label sizes are set without the \"its LayoutInit has run\" check");
        return;
    }
    O_DLG_STYLE = o;
    REP_FN("eDialog::LayoutInit", li - 0x2A); REP_OFF("dlg.textStyle", o);
}

/* ---- 0.8 unit price, as a buy card on the army page shows it.
   MP = eUnit::GetCost(unit, NULL) = [unit+C+4] + [unit+C] + [unit+C-4] (own `cost` + the squad content's totals);
   CP = the unit's total CP float, read from the buy card's constructor (eGUI_ReinforcementsPortrait):
     movss xmm1,[rsi+CP] ; mov rcx,rbx ; call SetCP      SetCP: mov rax,[rcx] ; movss [rcx+CARD],xmm1 ; jmp [rax+..]
   The site must be unique; the card's own field (CARD) is not needed here. ---- */
static int fd_cost(void)
{
    uint8_t *gc = sig_unique("48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 48 85 D2 74 ?? 48 83 C2 08 48 83 C1 08 E8 ?? ?? ?? ?? F3 0F 10 83 ?? ?? ?? ?? 84 C0 74 ?? F3 0F 58 83 ?? ?? ?? ?? 48 8B 5C 24 30 48 83 C4 20 5F C3 F3 0F 59 87", "eUnit::GetCost");
    if (!gc) return 0;
    uint32_t c = rd32(gc + 38);
    uint8_t *tail = scan(gc + 60, 0x40, "F3 0F 10 81 ?? ?? ?? ?? F3 0F 58 81 ?? ?? ?? ??", NULL);
    if (!tail || rd32(tail + 4) != c + 4 || rd32(tail + 12) != c || c < 0x100 || c > 0x2000) { logf_("  eUnit::GetCost not recognised"); return 0; }
    Sig s; uint8_t *p = g_text.p, *end = g_text.p + g_text.n, *site = NULL; int n = 0;
    if (!sig_parse("F3 0F 10 8E ?? ?? ?? ?? 48 8B CB E8", &s)) return 0;
    while ((p = sig_next(p, end, &s))) {
        uint8_t *f = call_at(p, 11);
        if (f && in_text(f) && scan(f, 16, "48 8B 01 F3 0F 11 89 ?? ?? ?? ?? 48 FF A0", NULL) == f) { if (!n) site = p; n++; }
        p++;
    }
    if (n != 1) { logf_("  unit CP read (buy card constructor): %d sites (need exactly 1)", n); return 0; }
    uint32_t cp = rd32(site + 4);
    if (cp < 0x100 || cp > 0x2000 || (cp & 3)) { logf_("  unit CP field +0x%X not plausible", cp); return 0; }
    g_getCost = (GetCostFn)(void *)gc; O_UNIT_CP = cp;
    REP_FN("eUnit::GetCost", gc); REP_OFF("unit.cost", c); REP_FN("unit CP read (buy card ctor)", site); REP_OFF("unit.cpTotal", cp);
    return 1;
}

static const struct { const char *name; int (*fn)(void); } g_finders[FD_N] = {
    [FD_DIALOG]     = { "dialog basics", fd_dialog },
    [FD_MARK]       = { "dialog update / tree draw", fd_mark },
    [FD_TREE]       = { "research tree", fd_tree },
    [FD_ICONSTATE]  = { "icon state / frame map", fd_iconstate },
    [FD_NODE]       = { "research node prerequisites", fd_node },
    [FD_LIBSTART]   = { "library start", fd_libstart },
    [FD_LIB]        = { "library preview calls", fd_lib },
    [FD_EVENTS]     = { "library scene events", fd_events },
    [FD_GUARD]      = { "library guard target", fd_guard },
    [FD_TEMPLATE]   = { "unit template lookup", fd_template },
    [FD_SETCHECKED] = { "icon SetChecked", fd_setchecked },
    [FD_GEOM]       = { "dialog geometry", fd_geom },
    [FD_LINESETUP]  = { "research line setup", fd_linesetup },
    [FD_SCROLL]     = { "tree scroll pane", fd_scroll },
    [FD_MOUSE]      = { "mouse position", fd_mouse },
    [FD_HINT]       = { "icon locked hint", fd_hint },
    [FD_NAMES]      = { "display names", fd_names },
    [FD_HOVER]      = { "hovered dialog", fd_hover },
    [FD_ACTIVE]     = { "dialog SetActive", fd_active },
    [FD_LINEFX]     = { "line sprite", fd_linefx },
    [FD_LINETEX]    = { "line texture load", fd_linetex },
    [FD_ANYOF]      = { "any-of predicates", fd_anyof },
    [FD_ARMY]       = { "army played", fd_army },
    [FD_BUTTON]     = { "buttons + texts", fd_button },
    [FD_RESEARCH]   = { "research data (IconGap)", fd_research },
    [FD_PERCENT]    = { "percent panel shares", fd_percent },
    [FD_LIBDRAW]    = { "library draw", fd_libdraw },
    [FD_ROWPARSE]   = { "research file row parser", fd_rowparse },
    [FD_SECTION]    = { "section band widgets", fd_section },
    [FD_SECLABEL]   = { "section label widgets", fd_seclabel },
    [FD_COST]       = { "unit price", fd_cost },
};

/* 0 = this exe has no research tree (editor, dedicated server); else every unit was run and g_ok[] says which passed.
   The order matters: a unit may use what an earlier one found (it checks g_ok[] itself). */
static int find_all(void)
{
    g_nSlotNotes = 0; g_nFound = 0; g_libMinIsField = 0;
    memset(g_ok, 0, sizeof g_ok);
    V_TREE = find_vtable_rtti(".?AVeGUI_CampaignResearchTree@GUI2@@");
    V_ICON = find_vtable_rtti(".?AVeGUI_CampaignResearchIcon@GUI2@@");
    if (!V_TREE || !V_ICON) return 0;
    V_LINE = find_vtable_rtti(".?AVeGUI_CampaginResearchLine@GUI2@@");      /* engine typo */
    V_LIB = find_vtable_rtti(".?AVeGUI_MultiplayerLibrary@GUI2@@");
    V_VIEW = find_vtable_rtti(".?AVeGUI_DynamicCampaignView@GUI2@@");
    V_PANE = find_vtable_rtti(".?AVeScrollPane@GUI2@@");
    V_PANELAYOUT = find_vtable_rtti(".?AVeScrollPaneLayout@GUI2@@");
    V_DIALOG = find_vtable_rtti(".?AVeDialog@@");
    V_ANIM = find_vtable_rtti(".?AVeFXAnimator@Sprite@@");
    V_FBTN = find_vtable_rtti(".?AVeFrameButton@GUI2@@");
    V_PPANEL = find_vtable_rtti(".?AVePercentPanel@GUI2@@");
    V_PLAYOUT = find_vtable_rtti(".?AVePercentLayout@GUI@@");
    V_PICTURE = find_vtable_rtti(".?AVePictureDialog@@");
    V_PANEL = find_vtable_rtti(".?AVePanel@GUI2@@");
    V_STEXT = find_vtable_rtti(".?AVeStaticText@@");
    REP_FN("vtable ResearchTree", V_TREE); REP_FN("vtable ResearchIcon", V_ICON); REP_FN("vtable ResearchLine", V_LINE);
    REP_FN("vtable MultiplayerLibrary", V_LIB); REP_FN("vtable DynamicCampaignView", V_VIEW); REP_FN("vtable ScrollPane", V_PANE);
    REP_FN("vtable ScrollPaneLayout", V_PANELAYOUT); REP_FN("vtable eDialog", V_DIALOG); REP_FN("vtable eFXAnimator", V_ANIM);
    for (int i = 0; i < FD_N; i++) {
        g_ok[i] = g_finders[i].fn();
        if (!g_ok[i]) logf_("finder \"%s\" FAILED", g_finders[i].name);
    }
    find_textstyle();
    return 1;
}
