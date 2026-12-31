/*
 * GEM UnitHistory 0.54  -  Call to Arms: Gates of Hell (GEM 2, game 1.069), Dynamic Campaign ("Conquest")
 *
 * A unit history panel on the Conquest army page, for the unit selected in Veterans or in a stage:
 *   battles fought, infantry kills, vehicle kills, most expensive kill.
 *
 * Where the numbers come from
 *   Kills            the engine's own per-unit counters (InfantryKills / TankKills, saved in the army file and
 *                    carried from battle to battle). Nothing is tracked here; old campaigns show their kills at once.
 *   Battles fought   entity tag "uh_b_<n>". A conquest trigger (dcg_indomitus.inc "dcg/unit_history") tags every unit
 *                    the player has on the map with "uh_dep"; the next time the army page is open this dll turns
 *                    the marker into n + 1. Counts from the first battle played with the trigger and the dll.
 *   Most expensive   entity tag "uh_k_<cost>_<h|v>_<name>" on the killer, written by a hook on the engine's kill credit
 *   kill             (eActor vt[63], the function that bumps the two kill counters). Cost = the victim's price in the
 *                    loaded unit sets: ConfigLookup(Tag(breed path | def name)) -> Multiplayer::eUnit -> GetCost.
 *                    Only units that carry the conquest tag "_user" (the player's units on the map) are tracked, and
 *                    a victim that carries it (own unit) is ignored.
 *   A squad shows the sum of its members' kills and the best "battles" / "kill" among them. Tags live on the men and
 *   vehicles, so a man's history dies with him.
 *
 * Mod side: interface/layout/views/DynamicCampaignOverview.xml ("btn_unit_history", "unit_history" + "uh_*" texts,
 * both hidden in the XML: without this dll nothing shows), the trigger above, localization keys
 * main_menu2/dynamic_campaign/gem_uh_*.
 *
 * Game exe only (the campaign page and a single-player conquest battle both run there). In the editor and the
 * dedicated server it stays inert, so a battle simulated by a server process records no "most expensive kill".
 *
 * Engine facts (game 1.069 call_to_arms.exe, timestamp 6AFC6D57; every address / offset is re-derived at startup from
 * RTTI, vtable slots and byte patterns, and a part that is not recognised stays OFF with a log line):
 *   eActor vt[63] exe+0x805FB0 (killer, victim): victim flags +0x30 (2 actor, 4 human, 8 vehicle);
 *     stats = [killer+0x1178]: +4 infantry kills, +8 vehicle kills. eHuman shares the slot.
 *   entity def name std::string +0xF0 (getter exe+0x716D20), eHuman breed path std::string +0x1370.
 *   Tags: entity TagContainer +0x1D0 (self pointers +0x308/+0x310, vector<Tag 0x60> +0x318/+0x320, text +0x40 of a
 *     Tag); ctor / copy / add_all / remove_all / FromString / Entity::SetTags / dtor from the {tags} action
 *     (same derivation as GEM TeamTags, which is live on 1.069).
 *   Unit sets: Tag(std::string) exe+0x564F30, ConfigLookup(Tag) exe+0xD50D20 -> eUnit*, ~Tag exe+0x565010,
 *     eUnit::GetCost(unit, squad = NULL) exe+0xD50820 (float).
 *   Campaign page: eGUI_DynamicCampaignView vt[69] Bind, vt[34] Notify, vt[20] Update; selected portrait view+0x9E0
 *     (SelectPortrait exe+0x112990); eGUI_VeteransPortrait / eGUI_StagePortrait squad id +0x2F4; the squad inspector
 *     exe+0x17F9F0 gives the eCampaignSquads object exe+0x1551688 (vector +0x18/+0x20 of 0x108-byte records, id +0,
 *     member entity ids vector<uint32> +0x90/+0x98, -1 = empty), EntityById exe+0xA7E740. The veterans / stage /
 *     reinforcement panels' Notify (vt[34]) select portraits without going through the view's Notify; their view is
 *     panel+0x1E8.
 *   GUI2: eDialog flags +0x48 bit1 = visible (+ vt[5]), FindChild vt[60], SetText vt[25] (text std::string +0x78),
 *     AddNotifyMapping(button, view, 7 = click, code), LocEntry / LocText.
 *
 * Hooks are vtable slot swaps only (chained with whatever another dll put in the slot); no code is patched.
 * Build: build.bat   Offline finder + logic test: build.bat test <binaries\x64>
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <ctype.h>
#include <io.h>
#include "uh_wide.h"

#define UH_VERSION "0.55"
#define UH_NAME    "GEM UnitHistory"
#define UH_SECT    "UnitHistory"

/* ------------------------------------------------------------------------------------ */
/* config / log                                                                         */
/* ------------------------------------------------------------------------------------ */
static int  cfg_guide = 1;                       /* 0.36 */
static int  cfg_enabled = 1, cfg_page = 1, cfg_battles = 1, cfg_bestkill = 1, cfg_open = 0, cfg_log = 1, cfg_record = 1, cfg_colour = 1, cfg_hidemain = 1,
            cfg_portraits = 1, cfg_select = 1, cfg_layout = 0, cfg_flyin = 0, cfg_names = 1;   /* 0.6: pictures, squad pick on the page, 0 auto / 1 wide / 2 compact */
static char cfg_usertag[32] = "_user", cfg_marker[32] = "uh_dep";
static int  cfg_cost = 1;                        /* 0.48: price line of the selected buy card */
static char cfg_costPanel[48] = "unit_cost", cfg_costMp[48] = "unit_cost_mp", cfg_costCp[48] = "unit_cost_cp";
#define SPAWNERS_DEF "*_barrage*,*_spawner*,spawner_*,*_reinforcements,transport_chaos_*,transport_ig_ogryn,conq_summon_*,bot_spawn_*,sm_deepstrike_*,kinetic_projectile_*,build_ig*,conquest_blank,*ammo_crate*,*ammo_trailer*,inf_crate_*,*supply_crate*,*infernus_trailer*"
static char cfg_emptag[32] = "cannon";          /* 0.16: entity tag of an emplacement (the mod's "cannon" props set it on spawn) */
#define NOTEMP_DEF "*ammo_crate*,*ammo_trailer*,inf_crate_*,*supply_crate*,*infernus_trailer*"
static char cfg_posstag[32] = "possessed";      /* 0.18: vehicle tag set by dcg/possession_activate: turned on the player, no unit of his any more */
static char cfg_posscrew[32] = "possessed_talk"; /* 0.18: tag the possession handler puts on the crew */
static char cfg_notemp[300] = NOTEMP_DEF;       /* 0.17: carry the emplacement tag but are supply, not guns: counted as vehicles */
static char cfg_spawners[600] = SPAWNERS_DEF;   /* 0.16: unit set entries / defs that are call-ins, not vehicles ("*" = any run of characters) */
#define ASMEN_DEF "sm_terminator_*,gk_terminator_*,ig_ogryn_*,bp_ogryn_*,plague_ogryn,bloodcrusher,bloodletter,bloodletter_elite"
#define NOTLOST_DEF "*pilot*"
static char cfg_notlost[300] = NOTLOST_DEF;     /* 0.45: men the game takes off by script (pilots leave with their aircraft): never lost by the army check */
static int  cfg_armycheck = 1;                  /* 0.45: men gone from the army after a battle are lost, kill log or not */
static int  cfg_lostveh = 1;                    /* 0.52: a vehicle of the army the game counts as lost is lost, also when nobody gets the kill */
#define USEDUP_DEF "*cyclops*"
static char cfg_usedtag[32] = "pod_spent";       /* 0.52: tag of a unit that has used itself up (a drop pod whose men are out): the game counts it as lost, it is only a loss if somebody gets the kill */
static char cfg_usedup[300] = USEDUP_DEF;        /* 0.52: the same by name: they blow themselves up */
static char cfg_asmen[300] = ASMEN_DEF;         /* 0.44: vehicle-class defs that are men on the log (Terminators, Ogryns), whatever squad they ride in */
static char cfg_button[48] = "btn_unit_history", cfg_panel[48] = "unit_history", cfg_main[48] = "cm_main";

static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;

static void logf_(const char *fmt, ...)
{
    if (g_lines > 4000) return;
#ifndef UH_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
    FILE *out = g_log;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(out, "%02d:%02d:%02d.%03d [" UH_NAME "] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
#else
    FILE *out = stdout;
#endif
    va_list ap; va_start(ap, fmt);
    vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
    va_end(ap);
    g_lines++;
}
#define LOG_CAPPED(max, ...) do { static int n_; if (n_ < (max)) { n_++; logf_(__VA_ARGS__); } } while (0)
#define VLOG(max, ...)       do { if (cfg_log) LOG_CAPPED(max, __VA_ARGS__); } while (0)

/* ------------------------------------------------------------------------------------ */
/* PE / pattern helpers                                                                 */
/* ------------------------------------------------------------------------------------ */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base;
static uint32_t g_timestamp;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = g_data.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    g_timestamp = nt->FileHeader.TimeDateStamp;
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
    }
    return g_text.p && g_rdata.p && g_data.p;
}

static int in_text(const void *a)  { return (const uint8_t *)a >= g_text.p  && (const uint8_t *)a < g_text.p + g_text.n; }
static int in_rdata(const void *a) { return (const uint8_t *)a >= g_rdata.p && (const uint8_t *)a < g_rdata.p + g_rdata.n; }
static int in_data(const void *a)  { return (const uint8_t *)a >= g_data.p  && (const uint8_t *)a < g_data.p + g_data.n; }

static uint8_t *find_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    const uint8_t *q = pat;
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == q[0] && !memcmp(p + i, q, m)) return p + i;
    return NULL;
}

/* masked byte pattern: "48 8B ?? 05" */
typedef struct { uint8_t b[160], m[160]; int n; } Sig;

static int sig_parse(const char *s, Sig *o)
{
    o->n = 0;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (o->n >= (int)sizeof o->b) return 0;
        if (s[0] == '?') { o->b[o->n] = 0; o->m[o->n] = 0; s += (s[1] == '?') ? 2 : 1; }
        else {
            char h[3] = { s[0], s[1], 0 }; char *e;
            unsigned long v = strtoul(h, &e, 16);
            if (e != h + 2) return 0;
            o->b[o->n] = (uint8_t)v; o->m[o->n] = 0xFF; s += 2;
        }
        o->n++;
    }
    return o->n > 0;
}

static int sig_match(const uint8_t *p, const Sig *s)
{
    for (int i = 0; i < s->n; i++) if ((p[i] & s->m[i]) != s->b[i]) return 0;
    return 1;
}

/* first match of pat inside [from, from+n); *count (optional) = number of matches */
static uint8_t *scan(const void *from, size_t n, const char *pat, int *count)
{
    Sig s; if (!sig_parse(pat, &s)) return NULL;
    uint8_t *p = (uint8_t *)from, *first = NULL; int c = 0;
    if (in_text(p) && p + n > g_text.p + g_text.n) n = (size_t)(g_text.p + g_text.n - p);
    if ((size_t)s.n > n) return NULL;
    for (size_t i = 0; i + s.n <= n; i++)
        if (sig_match(p + i, &s)) { if (!first) first = p + i; c++; if (!count) break; }
    if (count) *count = c;
    return first;
}

static uint8_t *sig_unique(const char *pat, const char *what)
{
    int c = 0; uint8_t *p = scan(g_text.p, g_text.n, pat, &c);
    if (c != 1) { logf_("  %s: pattern matched %d times (need exactly 1)", what, c); return NULL; }
    return p;
}

static int fn_is(const void *f, const char *pat, const char *what)
{
    Sig s;
    if (!f || !in_text(f) || !sig_parse(pat, &s) || !sig_match((const uint8_t *)f, &s)) {
        logf_("  %s: code at %s0x%llX not recognised", what, f && in_text(f) ? "exe+" : "", f && in_text(f) ? EXE_OFF(f) : (unsigned long long)(uintptr_t)f);
        return 0;
    }
    return 1;
}

static uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* 0.48: a price as the card writes it: whole number, one decimal when it has one; "?" for nonsense */
static void cost_fmt(float v, char *b, size_t n)
{
    if (v != v || v >= 1e7f || v <= -1e7f) { snprintf(b, n, "?"); return; }
    float r = (float)(int)(v < 0 ? v - 0.5f : v + 0.5f);
    float d = v - r; if (d < 0) d = -d;
    if (d < 0.05f) snprintf(b, n, "%d", (int)r); else snprintf(b, n, "%.1f", v);
}
static uint8_t *rel32_target(const uint8_t *ins, int disp_at, int ins_len) { return (uint8_t *)ins + ins_len + (int32_t)rd32(ins + disp_at); }

/* next E8 call within window whose target is in .text */
static uint8_t *next_call(uint8_t *p, size_t window, uint8_t **site)
{
    for (size_t i = 0; i < window; i++)
        if (p[i] == 0xE8) {
            uint8_t *t = rel32_target(p + i, 1, 5);
            if (in_text(t)) { if (site) *site = p + i; return t; }
        }
    return NULL;
}

/* RTTI: primary vtable of a class by its decorated name */
static void **find_vtable_rtti(const char *decorated)
{
    size_t m = strlen(decorated) + 1;
    uint8_t *td = NULL;
    for (uint8_t *p = g_data.p; (p = find_bytes(p, g_data.p + g_data.n - p, decorated, m)); p++)
        if (p == g_data.p || p[-1] == 0) { td = p - 16; break; }
    if (!td) return NULL;
    uint32_t tdRva = (uint32_t)(td - g_base);
    for (size_t i = 0; i + 24 <= g_rdata.n; i += 4) {
        uint8_t *col = g_rdata.p + i;
        if (rd32(col) != 1 || rd32(col + 12) != tdRva || rd32(col + 4) != 0) continue;
        if (g_base + rd32(col + 20) != col) continue;
        for (size_t j = 0; j + 8 <= g_rdata.n; j += 8)
            if (*(uint8_t **)(g_rdata.p + j) == col) return (void **)(g_rdata.p + j + 8);
    }
    return NULL;
}

static uint8_t *find_cstr(const char *s)
{
    size_t m = strlen(s) + 1;
    for (uint8_t *p = g_rdata.p; (p = find_bytes(p, g_rdata.p + g_rdata.n - p, s, m)); p++)
        if (p == g_rdata.p || p[-1] == 0) return p;
    return NULL;
}

/* "name" -> static Tag initialiser (lea rdx,[str] ; lea rcx,[tag] ; call Tag::Tag ; lea rcx,[thunk] ; jmp atexit),
   thunk: lea rcx,[tag] ; jmp ~Tag   -> returns ~Tag */
static uint8_t *find_tag_dtor_via(const char *name)
{
    uint8_t *s = find_cstr(name);
    if (!s) return NULL;
    for (size_t i = 0; i + 26 <= g_text.n; i++) {
        uint8_t *q = g_text.p + i;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x15 || rel32_target(q, 3, 7) != s) continue;
        if (q[7] != 0x48 || q[8] != 0x8D || q[9] != 0x0D || q[14] != 0xE8) continue;
        uint8_t *tag = rel32_target(q + 7, 3, 7), *t = q + 19;
        if (t[0] != 0x48 || t[1] != 0x8D || t[2] != 0x0D) continue;
        uint8_t *thunk = rel32_target(t, 3, 7);
        if (!in_text(thunk) || thunk[0] != 0x48 || thunk[1] != 0x8D || thunk[2] != 0x0D || thunk[7] != 0xE9) continue;
        if (rel32_target(thunk, 3, 7) != tag) continue;
        return rel32_target(thunk + 7, 1, 5);
    }
    return NULL;
}

/* ------------------------------------------------------------------------------------ */
/* engine types                                                                         */
/* ------------------------------------------------------------------------------------ */
typedef struct { union { char buf[16]; const char *ptr; } u; size_t size, cap; } MsString;   /* MSVC std::string */

/* read-only std::string view of a C string (the engine only reads / copies it) */
static void ms_view(MsString *s, const char *c)
{
    size_t n = strlen(c);
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, c, n); s->cap = 15; }
    else { s->u.ptr = c; s->cap = n; }
    s->size = n;
}
/* text of an engine string, NULL when it does not look like one */
static const char *ms_text(const MsString *s, size_t maxlen)
{
    if (s->size > maxlen || s->cap < s->size || s->cap < 15) return NULL;
    const char *t = s->cap > 15 ? s->u.ptr : s->u.buf;
    return t;
}

#define VT(o)        (*(void ***)(o))
#define PTR(o, off)  (*(uint8_t **)((uint8_t *)(o) + (off)))
#define U32(o, off)  (*(uint32_t *)((uint8_t *)(o) + (off)))
#define I32(o, off)  (*(int32_t *)((uint8_t *)(o) + (off)))
#define U8(o, off)   (*(uint8_t *)((uint8_t *)(o) + (off)))

typedef void *(*AnyFn)(void *, void *, void *, void *);   /* pass-through: all four argument registers + rax */
typedef void *(*FindChildFn)(void *dlg, const MsString *name);
typedef void  (*NotifyMapFn)(void *src, void *dst, int cmd, int code);
typedef void  (*ThisFn)(void *self);
typedef void  (*SetTextFn)(void *dlg, const MsString *s);
typedef void *(*LocEntryFn)(const char *key);
typedef const MsString *(*LocTextFn)(void *entry);
typedef void *(*EntityByIdFn)(const uint32_t *id);
typedef void *(*ConfigLookupFn)(const void *tag);
typedef void  (*TagFromStrFn)(void *tag, const MsString *s);
typedef void  (*TagDtorFn)(void *tag);
typedef float (*GetCostFn)(void *unit, void *squad);
typedef void *(*TcCtorFn)(void *c);
typedef void *(*TcCopyFn)(void *dst, const void *src);
typedef void  (*TcAllFn)(void *dst, const void *src);
typedef void  (*TcFromStrFn)(void *c, const MsString *s, char sep);
typedef void  (*SetTagsFn)(void *e, const void *c);
typedef void  (*TcDtorFn)(void *c);
/* 0.6 */
typedef void  (*SetImageFn)(void *layers, int layer, const void *path, int flags);
typedef void *(*PathAssignFn)(void *path, const char *text, size_t len);
typedef void  (*PathFn)(void *path);
typedef unsigned char (*PathExistsFn)(const void *path);
typedef void *(*SquadPicFn)(void *unused, void *outPath, const void *entry);
typedef void  (*SelectPortraitFn)(void *view, void *portrait, int select);
typedef void  (*ShowSquadFn)(void *inspector, const int32_t *squadId);

enum { SL_EVENT = 1, SL_VISCHANGED = 5, SL_VIEW_UPDATE = 20, SL_SETTEXT = 25, SL_NOTIFY = 34, SL_FINDCHILD = 60, SL_BIND = 69, SL_PANEL_DROP = 72 };
enum { EV_ID = 0x08, EV_VALUE = 0x38, EV_ARMY = 0x101F };    /* 0.51: event 0x101F, value 1: the army has been loaded */
enum { NOTIFY_ON_CLICK = 7 };
enum { O_DLG_FLAGS = 0x48 };                            /* fixed: the visibility pattern hard-codes it */
enum { ENT_ACTOR = 2, ENT_HUMAN = 4, ENT_VEHICLE = 8 }; /* entity flag byte */
enum { STAT_INF = 4, STAT_VEH = 8 };                    /* kill counters in the stats object (kill credit pattern) */
enum { SQ_VEC = 0x18 };                                 /* eCampaignSquads record vector (lookup pattern) */
#define UH_CODE 0x47480001                              /* our notification code: 'GH' 1 (engine codes are small) */
#define UH_CODE_PREV 0x47480002                         /* 0.4: squad table, previous / next page */
#define UH_CODE_NEXT 0x47480003
#define UH_CODE_BPREV 0x47480004                        /* 0.5: battle log, the fallen, close */
#define UH_CODE_BNEXT 0x47480005
#define UH_CODE_FPREV 0x47480006
#define UH_CODE_FNEXT 0x47480007
#define UH_CODE_CLOSE 0x47480008
#define UH_CODE_SORT  0x47480009                        /* 0.8: squad cards, next sort order */
#define UH_CODE_FSORT 0x4748000A                        /* 0.23: the fallen, next sort order */
#define UH_CODE_BSORT 0x4748000B                        /* 0.34: battle log, next sort order */
#define UH_CODE_GUIDE 0x4748000C                        /* 0.36: new campaign page, feature guide open / close */
#define UH_CODE_GCLOSE 0x4748000D
#define UH_CODE_SEL   0x47480100                        /* 0.6: + card index on the page: select that squad */
#define CM_MAXCARDS   32                                /* cards / rows a layout variant may have */

/* TagContainer layout (GEM TeamTags / BreedTags) */
#define TC_SELF_A  0x308
#define TC_SELF_B  0x310
#define TC_VEC_BEG 0x318
#define TC_VEC_END 0x320
#define TC_SIZE    0x330
#define TAG_SIZE   0x60
#define TAG_STR    0x40

/* vtables */
static void **V_CREATE;                                 /* 0.36: new campaign page */
static void **V_VIEW, **V_FBTN, **V_STEXT, **V_VETP, **V_STAGEP, **V_PUP, **V_PANELVET, **V_PANELSTAGE, **V_PANELR[3];
static void **V_SQUADS, **V_ACTOR, **V_HUMAN, **V_ITEMID, **V_INSP;
static void **V_PIC, **V_BREED;
static void **V_REINP;                                  /* 0.11: eGUI_ReinforcementsPortrait (buy list cards) */
static uint32_t O_RP_UNIT, O_UNIT_CPT; static int g_okRpCost;   /* 0.48: buy card -> its unit set entry; the entry's CP total */
static int g_flySlot = -1, O_PORT_ANIM, g_okFly, g_flyClasses;
static uint8_t *g_portInit;
static uint32_t O_SES_RES; static int g_okRes;         /* 0.13: the campaign's resources level (0 low, 1 standard, 2 high, 3 very high) */
static void **V_CPIC;                                   /* eClickablePictureDialog: a picture whose click is notify 7, as a button's (0.8) */                         /* 0.6: ePictureDialog, Human::eBreed */
/* is this vtable ePictureDialog's or that of a class built on it (single inheritance, the picture at offset 0)?
   Read from the class's RTTI base list; the last answer is remembered. */
static int vt_is_picture(void **vt)
{
    static void **last; static int lastOk;
    if (!V_PIC || !vt) return 0;
    if (vt == V_PIC) return 1;
    if (vt == last) return lastOk;
    int ok = 0;
    if (in_rdata(vt - 1)) {
        const uint8_t *col = (const uint8_t *)vt[-1], *pcol = (const uint8_t *)V_PIC[-1];
        if (in_rdata(col) && in_rdata(col + 20) && rd32(col) == 1 && rd32(col + 4) == 0) {
            uint32_t want = rd32(pcol + 12);
            const uint8_t *chd = g_base + rd32(col + 16);
            if (in_rdata(chd) && in_rdata(chd + 12)) {
                uint32_t n = rd32(chd + 8);
                const uint8_t *arr = g_base + rd32(chd + 12);
                if (n <= 64 && in_rdata(arr) && in_rdata(arr + 4 * n))
                    for (uint32_t i = 0; i < n && !ok; i++) {
                        const uint8_t *bcd = g_base + rd32(arr + 4 * i);
                        if (!in_rdata(bcd) || !in_rdata(bcd + 16)) break;
                        ok = rd32(bcd) == want && rd32(bcd + 8) == 0 && rd32(bcd + 12) == 0xFFFFFFFFu;
                    }
            }
        }
    }
    last = vt; lastOk = ok;
    return ok;
}

/* offsets (re-derived) */
/* 0.34: ePicturebutton (KIBER's CLOSE / SORT buttons): its click is the frame button's (notify 7); vt[73] = SetResource(path) */
typedef void (*PbResFn)(void *btn, const void *path);
static void **V_PBTN; static PbResFn g_pbRes;
#define SL_BTN_CLICK 70
#define SL_PBTN_RES  73
static uint32_t O_DLG_NOTIFY, O_DLG_TEXT, O_FBTN_FRAME, O_VIEW_SEL, O_PORTRAIT_SQUAD, O_PANEL_OWNER;
static uint32_t O_REC_SIZE, O_REC_MEMB, O_ENT_FLAGS, O_ENT_NAME, O_HUMAN_BREED, O_STATS, o_tags;
static uint32_t O_VIEW_INSP, O_INSP_LIST, O_LB_ITEMS, O_LB_SEL, O_ITEM_ID, O_ITEM_LABEL;
static int      g_killSlot = -1;
/* 0.4: the campaign session embedded in the view, its counters and map points; the squad record's stage and unit set entry */
static uint32_t O_VIEW_SESSION, O_SES_WON, O_SES_GAMES, O_SES_POINTS, O_PT_SIZE, O_PT_OWNER, O_REC_STAGE, O_REC_UNIT, O_UNIT_NAME;
static uint32_t O_SES_ATTACK; static int g_okAttack;       /* 0.23: the session's "attacking" flag (a byte): the user attacks in the chosen battle */
static uint32_t O_SES_NAME, O_SES_ARMY, O_SES_ENEMY, O_SES_DIFF;   /* 0.5: campaign name (std::string), army / enemy / difficulty name objects */
static uint32_t O_PIC_IMG, O_DLG_KIDS, O_HUMAN_BREEDOBJ, O_BREED_PIC;   /* 0.6: picture layers, dialog children, human -> breed object -> portrait name */
enum { NAMEOBJ_STR = 0x40 };                            /* std::string of an engine name object (GEM CampaignLink, live on 1.069) */

/* engine functions / objects */
static FindChildFn    g_findChild;
static NotifyMapFn    g_notifyMap;
static SetTextFn      g_setText;
static LocEntryFn     g_locEntry;
static LocTextFn      g_locText;
static EntityByIdFn   g_entityById;
static ConfigLookupFn g_configLookup;
static TagFromStrFn   g_tagFromStr;
static TagDtorFn      g_tagDtor;
static GetCostFn      g_getCost;
static TcCtorFn       f_tcctor;
static TcCopyFn       f_tccopy;
static TcAllFn        f_addall, f_rmall;
static TcFromStrFn    f_fromstr;
static SetTagsFn      f_settags;
static TcDtorFn       f_tcdtor;
static uint8_t       *g_squads, *g_selectPortrait, *g_showSquad, *g_killFn;
static SetImageFn     g_setImage;
static PathAssignFn   g_pathAssign;
static PathFn         g_pathNorm, g_pathDtor;
static PathExistsFn   g_pathExists;
static SquadPicFn     g_squadPic;

static int g_okGuide;
static uint32_t O_DLG_UP;                                /* 0.38: a dialog's parent */
static int g_okEvent;                                   /* 0.51 */
static int g_okDead; static uint32_t O_ENT_BODY, O_BODY_LIFE, O_LIFE_FLAGS;                   /* 0.51: a man's dead flag */
/* 0.52: the game's own count of the losses, whose unit somebody is and what he sits in (find_count) */
typedef int (*RelationFn)(const uint8_t *a, const uint8_t *b);               /* of two player numbers: 1 = enemies, 2 = the same or allies, 0 = nothing */
static int g_okCount, g_countSlot; static void **V_COUNT; static uint8_t *g_countFn; static RelationFn g_relation; static const uint8_t *g_localNo;
static uint32_t O_EV_UNIT, O_OWNER, O_CNT_PLAYER, O_LINK_FLAGS, O_LINK;
enum { SL_COUNT = 4, EV_LOST = 3, EV_LEFT = 6, PLAYERS = 18, O_LINK_TO = 8 };
/* 0.52: the player's number, -1 = not known. On the page all units are player 0's, in a battle those that were sent in are the player's own: 2, the enemy is 1, player 0 is neutral. The engine's "local player" */
static int my_no(void) { int n = g_okCount ? *(const volatile uint8_t *)g_localNo : 0; return n && n < PLAYERS ? n : -1; }
static int g_okUi, g_okPanels, g_okSquads, g_okTags, g_okStats, g_okKill, g_okCost, g_okMember, g_okSession, g_okRec, g_okFields;
static int g_okPics, g_okKids, g_okBreedPic;

/* eActor has exactly one derived class, eHuman (RTTI, 1.069): anything else is not read as a unit */
static int is_unit(const void *e) { return e && (VT(e) == V_ACTOR || VT(e) == V_HUMAN); }

/* ------------------------------------------------------------------------------------ */
/* finders                                                                              */
/* ------------------------------------------------------------------------------------ */
/* the {tags add|remove} action (table entry {"tags", ctor} in .data): TagContainer functions, Entity::SetTags and the
   entity's container offset. Same derivation as GEM TeamTags. */
static const char *find_tags(void)
{
    uint8_t *ctor = NULL; int hits = 0;
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
        if (!in_rdata(str) || !in_text(fn)) continue;
        if (memcmp(str, "tags", 5) || str[-1] != 0) continue;
        ctor = fn; hits++;
    }
    if (hits != 1) return hits ? "tags action entry ambiguous" : "tags action entry not found";
    uint8_t *vt = NULL, *after = NULL;
    for (uint8_t *p = ctor; p < ctor + 0x80; p++)
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && in_rdata(rel32_target(p, 3, 7))) { vt = rel32_target(p, 3, 7); after = p + 7; break; }
    if (!vt) return "tags action vtable not found";
    static const uint8_t ctor_sig[] = { 0xC6, 0x81, 0x00, 0x03, 0x00, 0x00, 0x00 };            /* mov byte [rcx+0x300],0 */
    uint8_t *cc = next_call(after, 0x20, NULL);
    if (!cc || !find_bytes(cc, 0x20, ctor_sig, sizeof ctor_sig)) return "TagContainer ctor not recognised";
    f_tcctor = (TcCtorFn)cc;

    uint8_t *ev = ((uint8_t **)vt)[1], *p = NULL, *site = NULL;
    if (!in_text(ev)) return "tags action execute not in .text";
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { o_tags = rd32(q + 3); p = q + 7; break; }
    if (!p || o_tags < 0x100 || o_tags > 0x400) return "entity tag container offset not found";
    uint8_t *cp = next_call(p, 0x20, &site);
    if (!cp || !find_bytes(cp, 0x40, ctor_sig, sizeof ctor_sig)) return "TagContainer copy not recognised";
    f_tccopy = (TcCopyFn)cp;
    uint8_t *rmv = NULL; p = NULL;
    for (uint8_t *q = site; q < ev + 0x200 && !p; q++)
        if (q[0] == 0x80 && (q[1] & 0xF8) == 0xB8 && q[6] == 0x00)
            for (uint8_t *j = q + 7; j < q + 0x20; j++)
                if (j[0] == 0x74) { p = j + 2; rmv = j + 2 + (int8_t)j[1]; break; }
    if (!p) return "tags add/remove switch not found";
    static const uint8_t aa_sig[] = { 0x48, 0x8B, 0x9A, 0x18, 0x03, 0x00, 0x00 };             /* mov rbx,[rdx+0x318] */
    uint8_t *aa = next_call(p, 0x10, &site);
    if (!aa || !find_bytes(aa, 0x20, aa_sig, sizeof aa_sig)) return "add_all not recognised";
    f_addall = (TcAllFn)aa;
    uint8_t *ra = (rmv && in_text(rmv) && rmv[0] == 0xE8) ? rel32_target(rmv, 1, 5) : NULL;
    if (!ra || ra == aa || !in_text(ra) || !find_bytes(ra, 0x20, aa_sig, sizeof aa_sig)) return "remove_all not recognised";
    f_rmall = (TcAllFn)ra;
    static const uint8_t lea_rdx[] = { 0x48, 0x8D, 0x54, 0x24, 0x20 }, lea_rcx[] = { 0x48, 0x8D, 0x4C, 0x24, 0x20 };
    p = find_bytes(site + 5, 0x80, lea_rdx, sizeof lea_rdx);
    uint8_t *st = p ? next_call(p + 5, 0x10, &site) : NULL;
    static const uint8_t st_sig[] = { 0xE8, 0x04, 0x00, 0x00 };                                /* [rcx+0x4e8] */
    if (!st || !find_bytes(st, 0x30, st_sig, sizeof st_sig)) return "SetTags not recognised";
    f_settags = (SetTagsFn)st;
    p = find_bytes(site + 5, 0x40, lea_rcx, sizeof lea_rcx);
    uint8_t *dt = p ? next_call(p + 5, 0x10, NULL) : NULL;
    static const uint8_t dt_sig[] = { 0x48, 0x81, 0xC1, 0x10, 0x03, 0x00, 0x00 };             /* add rcx,0x310 */
    if (!dt || memcmp(dt, dt_sig, sizeof dt_sig)) return "TagContainer dtor not recognised";
    f_tcdtor = (TcDtorFn)dt;

    uint8_t *ps = ((uint8_t **)vt)[5], *fs = NULL;
    if (!in_text(ps)) return "tags action parse not in .text";
    for (uint8_t *q = ps; q < ps + 0x180 && !fs; q++)
        if (q[0] == 0x41 && q[1] == 0xB0 && q[2] == 0x20) fs = next_call(q + 3, 0x10, NULL);
    if (!fs) return "FromString not found";
    int clears = 0;
    for (uint8_t *q = fs; q < fs + 0x40; q++)
        if ((q[0] & 0xFB) == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81 && rd32(q + 3) == TC_VEC_BEG) clears = 1;
    if (!clears) return "FromString not recognised";
    f_fromstr = (TcFromStrFn)fs;
    return NULL;
}

/* kill credit = the eActor virtual that bumps the two kill counters:
   movzx eax,[rdx+FLAGS] ; ... test al,8 ; je ; mov rax,[rcx+STATS] ; inc [rax+8] ; jmp ; test al,4 ; je ; mov rax,[rcx+STATS] ; inc [rax+4] */
#define KILL_SIG "48 89 74 24 20 57 48 83 EC 20 0F B6 42 ?? 48 8B F2 48 8B F9 A8 08 74 ?? 48 8B 81 ?? ?? ?? ?? FF 40 08 EB ?? A8 04 74 ?? 48 8B 81 ?? ?? ?? ?? FF 40 04"
/* 0.47: GEM Fauna 0.15+ (kill as man) hooks the entry with a 5-byte jmp; the rest of the function stays */
#define KILL_SIG_JMP "E9 ?? ?? ?? ?? 57 48 83 EC 20 0F B6 42 ?? 48 8B F2 48 8B F9 A8 08 74 ?? 48 8B 81 ?? ?? ?? ?? FF 40 08 EB ?? A8 04 74 ?? 48 8B 81 ?? ?? ?? ?? FF 40 04"
/* the function itself, found by its code (not through a vtable slot: another dll may have hooked the slot): gives the
   entity flag byte and the kill counters, which the page needs too */
static const char *find_stats(void)
{
    g_killFn = NULL;
    int c = 0;
    uint8_t *kf = scan(g_text.p, g_text.n, KILL_SIG, &c);
    if (c != 1) {
        int cj = 0;
        uint8_t *kj = scan(g_text.p, g_text.n, KILL_SIG_JMP, &cj);
        if (c == 0 && cj == 1) { kf = kj; logf_("  kill credit: entry hooked by another dll (5-byte jmp, GEM Fauna kill as man), found by its body"); }
        else { logf_("  kill credit: pattern matched %d times, hooked form %d (need exactly 1)", c, cj); return "kill credit function not found"; }
    }
    O_ENT_FLAGS = kf[13];
    O_STATS = rd32(kf + 27);
    if (rd32(kf + 43) != O_STATS || O_STATS < 0x400 || O_STATS > 0x4000 || O_ENT_FLAGS < 0x10) return "kill counters not recognised";
    g_killFn = kf;
    return NULL;
}

/* its virtual slot (eActor and eHuman share the function; a slot another dll hooked is found through the other class)
   and the entity def name */
static const char *find_kill(void)
{
    g_killSlot = -1;
    if (!g_killFn) return "no kill credit function";
    for (int i = 8; i < 200 && g_killSlot < 0; i++)
        if ((uint8_t *)V_ACTOR[i] == g_killFn || (uint8_t *)V_HUMAN[i] == g_killFn) g_killSlot = i;
    if (g_killSlot < 0) return "kill credit is in neither the eActor nor the eHuman vtable (hooked by another dll?)";
    /* entity def name: test rdx,rdx ; je ; add rdx,NAME ; cmp qword [rdx+18],0F ; ... lea rdx,["NULL!"] */
    uint8_t *nm = sig_unique("40 53 48 83 EC 20 48 8B D9 48 85 D2 74 13 48 81 C2 ?? ?? ?? ?? 48 83 7A 18 0F 76 0C 48 8B 12 EB 07 48 8D 15", "entity name getter");
    if (!nm) return "entity name getter not found";
    uint8_t *nul = rel32_target(nm + 33, 3, 7);
    if (!in_rdata(nul) || memcmp(nul, "NULL!", 6)) return "entity name getter not recognised";
    O_ENT_NAME = rd32(nm + 17);
    return NULL;
}

/* unit sets: Tag(std::string) -> ConfigLookup(Tag) -> eUnit ; eUnit::GetCost(unit, squad) */
static const char *find_cost(void)
{
    uint8_t *ts = sig_unique("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 33 ED 48 8D 41 08 48 89 29 0F 57 C0 40 88 69 28 48 8B FA", "Tag(std::string)");
    uint8_t *lk = sig_unique("48 83 EC 68 48 83 79 58 0F 48 8D 51 40 76 03 48 8B 12 4C 8B 41 50 0F 57 C0", "ConfigLookup(Tag)");
    uint8_t *td = find_tag_dtor_via("bandage");
    if (!ts || !lk) return "Tag / ConfigLookup not found";
    if (!td || !fn_is(td, "48 83 C1 38 E9", "Tag::~Tag")) return "~Tag not found";
    /* GetCost(unit, squad): squad == NULL -> [rcx+C+4] + [rcx+C] + [rcx+C-4] */
    uint8_t *gc = sig_unique("48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 48 85 D2 74 ?? 48 83 C2 08 48 83 C1 08 E8 ?? ?? ?? ?? F3 0F 10 83 ?? ?? ?? ?? 84 C0 74 ?? F3 0F 58 83 ?? ?? ?? ?? 48 8B 5C 24 30 48 83 C4 20 5F C3 F3 0F 59 87", "eUnit::GetCost");
    if (!gc) return "eUnit::GetCost not found";
    uint32_t c = rd32(gc + 38);
    uint8_t *tail = scan(gc + 60, 0x40, "F3 0F 10 81 ?? ?? ?? ?? F3 0F 58 81 ?? ?? ?? ??", NULL);
    if (!tail || rd32(tail + 4) != c + 4 || rd32(tail + 12) != c) return "eUnit::GetCost not recognised";
    g_tagFromStr = (TagFromStrFn)ts; g_configLookup = (ConfigLookupFn)lk; g_tagDtor = (TagDtorFn)td; g_getCost = (GetCostFn)gc;
    return NULL;
}

/* campaign page: dialog basics, the selected portrait, the squad inspector's data access */
static const char *find_ui(void)
{
    static const struct { void ***vt; const char *name; } classes[] = {
        { &V_VIEW, ".?AVeGUI_DynamicCampaignView@GUI2@@" }, { &V_FBTN, ".?AVeFrameButton@GUI2@@" },
        { &V_STEXT, ".?AVeStaticText@@" }, { &V_VETP, ".?AVeGUI_VeteransPortrait@GUI2@@" },
        { &V_STAGEP, ".?AVeGUI_StagePortrait@GUI2@@" }, { &V_PUP, ".?AVeGUI_PurchasedUnitPortrait@GUI2@@" },
        { &V_PANELVET, ".?AVeCampaignVeteransPanel@GUI2@@" }, { &V_PANELSTAGE, ".?AVeCampaignStagePanel@GUI2@@" },
        { &V_PANELR[0], ".?AVeCampaignReinforcementsPanel@GUI2@@" }, { &V_PANELR[1], ".?AVeCampaignAirstrikesPanel@GUI2@@" },
        { &V_PANELR[2], ".?AVeCampaignEmplacementsPanel@GUI2@@" }, { &V_SQUADS, ".?AVeCampaignSquads@@" },
        { &V_ACTOR, ".?AVeActor@@" }, { &V_HUMAN, ".?AVeHuman@@" },
    };
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++)
        if (!(*classes[i].vt = find_vtable_rtti(classes[i].name))) return i ? "a campaign UI class is missing" : "no campaign view";
    /* 0.34, optional: without it a picture button of the page stays dead, frame buttons work as before */
    V_PBTN = find_vtable_rtti(".?AVePicturebutton@@");
    if (V_PBTN && (!in_text(V_PBTN[SL_BTN_CLICK]) || memcmp(V_PBTN[SL_BTN_CLICK], "\xBA\x07\x00\x00\x00\xE9", 6))) V_PBTN = NULL;
    if (V_PBTN && fn_is(V_PBTN[SL_PBTN_RES], "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 8B B9 ?? ?? ?? ?? 4C 8B F1 48 81 C1 ?? ?? ?? ?? 48 8B DA E8", "ePicturebutton::SetResource"))
        g_pbRes = (PbResFn)V_PBTN[SL_PBTN_RES];
    if (!V_PBTN || !g_pbRes) logf_("  picture button %s", V_PBTN ? "found, its SetResource not recognised: the sort icons do not change" : "not recognised: picture buttons of the page do not work");
    /* FindChild(dlg, name) = vt[60]: mov r8d,-1 ; jmp FindChild(dlg, name, depth) */
    if (!fn_is(V_VIEW[SL_FINDCHILD], "41 B8 FF FF FF FF E9", "eDialog::FindChild")) return "FindChild not recognised";
    g_findChild = (FindChildFn)V_VIEW[SL_FINDCHILD];
    /* the engine shows dialogs inline: mov eax,[rbx+48] ; test al,2 ; jne ; or eax,2 ; mov rcx,rbx ; mov [rbx+48],eax ; mov rax,[rbx] ; call [rax+28] */
    if (!scan(g_text.p, g_text.n, "8B 43 48 A8 02 75 ?? 83 C8 02 48 8B CB 89 43 48 48 8B 03 FF 50 28", NULL)) return "visibility convention not seen";
    /* AddNotifyMapping(src, dst, cmd, code) */
    uint8_t *nm = sig_unique("48 89 5C 24 10 44 89 4C 24 20 44 89 44 24 18 55 56 57 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 4C 8B 91 ?? ?? ?? ?? 48 8B FA 4C 8B F9 49 8B 02 49 3B C2", "AddNotifyMapping");
    if (!nm) return "AddNotifyMapping not found";
    if (!scan(nm, 0x70, "48 8B 50 20 48 8D 58 20 48 85 D2 74 ?? 48 3B D7 75 ?? 49 63 C8 48 39 48 10 75 ?? 44 3B 48 18", NULL)) return "notify mapping list not recognised";
    O_DLG_NOTIFY = rd32(nm + 37);
    g_notifyMap = (NotifyMapFn)nm;
    /* frame buttons are bound as: or byte [rax+FRAME],1 ; ... call AddNotifyMapping. Counted over the whole exe (the view's
       Bind slot may already hold another dll's hook): 1.069 has 10 stores at +0x180 in the two campaign views and one
       other class at +0x189. The clear majority wins and, when the Bind slot is still engine code, must be what Bind uses. */
    uint32_t fo[8]; int fc[8], fk = 0;
    for (uint8_t *p = g_text.p; (p = scan(p, g_text.p + g_text.n - p, "80 88 ?? ?? ?? ?? 01", NULL)); p++) {
        int hit = 0, j;
        for (uint8_t *q = p + 7; q < p + 0x28 && !hit; q++)
            if (*q == 0xE8 && rel32_target(q, 1, 5) == nm) hit = 1;
        if (!hit) continue;
        uint32_t v = rd32(p + 2);
        for (j = 0; j < fk && fo[j] != v; j++) ;
        if (j == fk) { if (fk == 8) return "button frame flag ambiguous"; fo[fk] = v; fc[fk++] = 0; }
        fc[j]++;
    }
    int best = -1, second = 0;
    for (int j = 0; j < fk; j++) if (best < 0 || fc[j] > fc[best]) best = j;
    for (int j = 0; j < fk; j++) if (j != best && fc[j] > second) second = fc[j];
    if (best < 0 || fc[best] < 3 || second * 3 > fc[best] || fo[best] > 0x1000) return "button frame flag not found";
    O_FBTN_FRAME = fo[best];
    uint8_t *bind = (uint8_t *)V_VIEW[SL_BIND];
    if (in_text(bind)) {
        uint8_t *o = scan(bind, 0x2000, "80 88 ?? ?? ?? ?? 01", NULL);
        if (!o || rd32(o + 2) != O_FBTN_FRAME) return "button frame flag: the view's Bind uses another offset";
    }
    /* SetText(const std::string&) of a static text: cmp qword [rdx+18],0F ; lea rdi,[rcx+TEXT] */
    uint8_t *stx = (uint8_t *)V_STEXT[SL_SETTEXT];
    if (!fn_is(stx, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 83 7A 18 0F 48 8D 79", "eStaticText::SetText")) return "SetText not recognised";
    O_DLG_TEXT = stx[29];
    g_setText = (SetTextFn)stx;
    /* localized texts (optional): lea rcx,[key] ; call LocEntry ; mov rcx,rax ; call LocText ; mov rdx,rax */
    uint8_t *cr = find_cstr("main_menu2/dynamic_campaign/clearResearch");
    for (uint8_t *p = g_text.p; cr && (p = scan(p, g_text.p + g_text.n - p, "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D0", NULL)); p++) {
        if (rel32_target(p, 3, 7) != cr) continue;
        uint8_t *le = rel32_target(p + 7, 1, 5), *lt = rel32_target(p + 15, 1, 5);
        if (fn_is(le, "40 53 48 81 EC A0 00 00 00", "Localization::Entry") && fn_is(lt, "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 43 50 48 83 C4 20 5B C3", "Localization::Text"))
            { g_locEntry = (LocEntryFn)le; g_locText = (LocTextFn)lt; }
        break;
    }
    if (!g_locEntry) logf_("  localized texts not found: unit names are shown as written in the files");
    /* SelectPortrait(view, portrait, flag): mov rbx,rcx ; mov rdi,rdx ; mov rcx,[rcx+SELECTED] */
    uint8_t *sp = sig_unique("48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30 48 8B D9 48 8B FA 48 8B 89 ?? ?? ?? ?? 48 85 C9", "DynamicCampaignView::SelectPortrait");
    if (!sp) return "SelectPortrait not found";
    O_VIEW_SEL = rd32(sp + 30); g_selectPortrait = sp;
    /* ... mov ecx,[rax+SQUAD] ; lea rdx,[rsp+X] ; mov [rsp+X],ecx ; mov rcx,[rbx+INSPECTOR] ; call ShowSquad */
    uint8_t *sq = scan(sp, 0x150, "8B 88 ?? ?? ?? ?? 48 8D 54 24 ?? 89 4C 24 ?? 48 8B 8B ?? ?? ?? ?? E8", NULL);
    if (!sq) return "purchased portrait squad id not found";
    O_PORTRAIT_SQUAD = rd32(sq + 2); O_VIEW_INSP = rd32(sq + 18);
    uint8_t *ss = rel32_target(sq + 22, 1, 5);
    if (!in_text(ss) || O_PORTRAIT_SQUAD > 0x1000) return "squad inspector not found";
    g_showSquad = ss;
    return NULL;
}

/* 0.36: the new campaign page (eCampaignCreate): own Bind vt[69] / Notify vt[34], FindChild shared with the campaign view */
static const char *find_guide(void)
{
    if (!(V_CREATE = find_vtable_rtti(".?AVeCampaignCreate@GUI2@@"))) return "page class not found";
    if (V_CREATE[SL_FINDCHILD] != V_VIEW[SL_FINDCHILD]) return "page FindChild differs from the campaign view's";
    if (!fn_is(V_CREATE[SL_BIND], "40 55 56 41 54 41 55 41 56 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ??", "CampaignCreate::Bind")) return "page Bind not recognised";
    /* Notify: ... mov eax,[rdx+8] ; mov r15,rdx ; add eax,-7 (engine codes 7..17, anything else to the base) */
    if (!fn_is(V_CREATE[SL_NOTIFY], "48 89 5C 24 18 55 56 57 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 8B 42 08 4C 8B FA 83 C0 F9", "CampaignCreate::Notify"))
        return "page Notify not recognised";
    /* 0.38: parent pointer, from the location resolver: mov r8,[rcx+PARENT] ; ... mov ecx,[rcx+LOC] ... mov eax,[r8+LOC+8] ; sub eax,[rbx+LOC+8] */
    uint8_t *r = sig_unique("40 53 48 83 EC 20 4C 8B 81 ?? ?? 00 00 48 8B D9 8B 89 ?? ?? 00 00 4D 85 C0 74 ?? 81 E9 00 00 00 10 74 ?? 83 F9 01 75 ?? "
                            "41 8B 80 ?? ?? 00 00 2B 83 ?? ?? 00 00", "dialog location resolver");
    if (!r) return "dialog parent not found";
    uint32_t par = rd32(r + 9), x = rd32(r + 18);
    if (rd32(r + 43) != x + 8 || rd32(r + 49) != x + 8 || x <= O_DLG_FLAGS || par <= x + 0x10 || par > 0x400) return "dialog parent not recognised";
    O_DLG_UP = par;
    return NULL;
}

/* the squad inspector's own data access: squads object + lookup, member ids, EntityById, breed path */
static const char *find_squads(void)
{
    uint8_t *ss = g_showSquad; size_t span = 0xD00;
    /* mov rdx,rsi ; lea rcx,[squads] ; call Lookup(squads, &id) */
    uint8_t *lk = scan(ss, span, "48 8B D6 48 8D 0D ?? ?? ?? ?? E8", NULL);
    if (!lk) return "squads object not found";
    g_squads = rel32_target(lk + 3, 3, 7);
    uint8_t *lf = rel32_target(lk + 10, 1, 5);
    /* mov r8,[rcx+20] ; mov rax,[rcx+18] ; cmp rax,r8 ; je ; mov ecx,[rdx] ; nop ; cmp [rax],ecx ; je ; add rax,REC ; cmp rax,r8 ; jne ; ret */
    if (!in_data(g_squads) || !fn_is(lf, "4C 8B 41 20 48 8B 41 18 49 3B C0 74 ?? 8B 0A 90 39 08 74 ?? 48 05 ?? ?? ?? ?? 49 3B C0 75 ?? C3", "CampaignSquads::Find")) return "squad lookup not recognised";
    O_REC_SIZE = rd32(lf + 22);
    if (O_REC_SIZE < 0xA0 || O_REC_SIZE > 0x400) return "squad record size not plausible";
    /* mov rax,[r14+MEMB+8] ; mov r12,[r14+MEMB] */
    uint8_t *mb = scan(ss, span, "49 8B 86 ?? ?? ?? ?? 4D 8B A6 ?? ?? ?? ??", NULL);
    if (!mb || rd32(mb + 3) != rd32(mb + 10) + 8 || rd32(mb + 10) + 16 > O_REC_SIZE) return "squad member list not recognised";
    O_REC_MEMB = rd32(mb + 10);
    /* cmp dword [r12],-1 ; je ; mov rcx,r12 ; call EntityById ; ... test byte [rax+FLAGS],2 */
    uint8_t *eb = scan(mb, 0x80, "41 83 3C 24 FF 0F 84 ?? ?? ?? ?? 49 8B CC E8", NULL);
    if (!eb) return "EntityById call not found";
    uint8_t *ef = rel32_target(eb + 14, 1, 5);
    if (!fn_is(ef, "4C 8B 05 ?? ?? ?? ?? 49 8B D0 49 8B 40 08 80 78 19 00 75 ?? 44 8B 09 44 39 48 20", "EntityById")) return "EntityById not recognised";
    g_entityById = (EntityByIdFn)ef;
    /* lea rdx,[r8+BREED] ; cmp qword [rdx+18],0F ; jbe ; mov rdx,[rdx] ; mov r8,[r8+BREED+10] */
    uint8_t *bp = scan(ss, span, "49 8D 90 ?? ?? ?? ?? 48 83 7A 18 0F 76 03 48 8B 12 4D 8B 80 ?? ?? ?? ??", NULL);
    if (!bp || rd32(bp + 20) != rd32(bp + 3) + 0x10) return "human breed path not recognised";
    O_HUMAN_BREED = rd32(bp + 3);
    return NULL;
}

/* the inspector's member list (0.2): a list box of rows, one per squad member, each row holding the member's entity id */
static const char *find_member(void)
{
    uint8_t *ss = g_showSquad; size_t span = 0xD00;
    V_ITEMID = find_vtable_rtti(".?AV?$eTypedListboxItem@V?$eObjectId@I$0PPPPPPPP@$00@@@@");
    V_INSP = find_vtable_rtti(".?AVeGUI_MultiplayerLibrary@GUI2@@");
    if (!V_ITEMID || !V_INSP) return "member row / inspector class not found";
    /* mov dword [r15+ID],-1 (row constructed) */
    uint8_t *id = scan(ss, span, "41 C7 87 ?? ?? ?? ?? FF FF FF FF", NULL);
    /* mov rcx,[r13+LIST] ; mov r8d,-1 ; mov rdx,r15 ; call ListBox::Add */
    uint8_t *ad = scan(ss, span, "49 8B 8D ?? ?? ?? ?? 41 B8 FF FF FF FF 49 8B D7 E8", NULL);
    /* lea rcx,[r15+LABEL] ; lea rax,[rsp+X] ; cmp rcx,rax */
    uint8_t *lb = scan(ss, span, "49 8D 4F ?? 48 8D 44 24 ?? 48 3B C8", NULL);
    if (!id || !ad || !lb) return "member rows not recognised";
    /* ListBox::Select(list, index, notify): movsxd rcx,[rcx+SEL] ; ... mov rdx,[rbx+ITEMS] */
    uint8_t *sl = sig_unique("40 53 48 83 EC 20 48 89 6C 24 30 48 8B D9 48 63 89 ?? ?? ?? ?? 41 0F B6 E8 48 89 7C 24 40 48 63 FA 3B CF 0F 84 ?? ?? ?? ?? 48 8B 93 ?? ?? ?? ??", "ListBox::Select");
    if (!sl) return "list box selection not found";
    O_ITEM_ID = rd32(id + 3); O_INSP_LIST = rd32(ad + 3); O_ITEM_LABEL = lb[3]; O_LB_SEL = rd32(sl + 17); O_LB_ITEMS = rd32(sl + 44);
    if (O_ITEM_ID > 0x400 || O_INSP_LIST > 0x1000 || O_LB_SEL > 0x1000 || O_LB_ITEMS > 0x1000 || O_VIEW_INSP > 0x2000 || O_ITEM_LABEL + 0x20 > O_ITEM_ID)
        return "member list offsets not plausible";
    return NULL;
}

/* the veterans / stage panels keep their view at +OWNER: vt[72] (portrait dropped): mov rcx,[rbx+OWNER] ; call view fn */
static const char *find_panels(void)
{
    uint32_t off[2] = { 0, 0 };
    void **vts[2] = { V_PANELVET, V_PANELSTAGE };
    for (int i = 0; i < 2; i++) {
        uint8_t *f = (uint8_t *)vts[i][SL_PANEL_DROP];
        if (!in_text(f)) return "panel drop handler is not engine code";
        uint8_t *p = scan(f, 0x100, "48 8B 8B ?? ?? ?? ?? E8", NULL);
        if (!p) return "panel owner not found";
        off[i] = rd32(p + 3);
    }
    if (off[0] != off[1] || off[0] < 0x100 || off[0] > 0x800) return "panel owner offset not plausible";
    O_PANEL_OWNER = off[0];
    return NULL;
}

/* 0.4: the campaign session is embedded in the campaign view. Found through the view's research buy
   (view, cost, name): lea rdx,[rcx+RES] ; ... lea rcx,[rbx+RES] ; call subtract ; lea rcx,[rbx+SESSION] ; mov rdx,rbp ; call addUnlocked
   and the session's own functions: finish(session, won) (won / played counters, the point's owner) and point-by-name
   (points vector, point size). */
static const char *find_session(void)
{
    uint8_t *rb = sig_unique("48 8D 72 04 48 8B D9 48 8D 91 ?? ?? ?? ?? 49 8B E8 48 8B CE E8 ?? ?? ?? ?? 84 C0 74 ?? 48 8B D6 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? 48 8B D5 E8", "campaign view research buy");
    if (!rb) return "session inside the view not found";
    uint32_t res = rd32(rb + 10), ses = rd32(rb + 47);
    if (rd32(rb + 35) != res || res <= ses || res - ses > 0x400 || ses < 0x100 || ses > 0x1000) return "session offset not plausible";
    /* test sil,sil ; je ; inc [rdi+WON] ; inc [rdi+GAMES] ; mov ebx,[rbp+RISK] */
    uint8_t *fi = sig_unique("40 84 F6 74 06 FF 87 ?? ?? ?? ?? FF 87 ?? ?? ?? ?? 8B 9D ?? ?? ?? ?? E8", "session finish counters");
    if (!fi) return "won / played counters not found";
    /* lea rcx,[rbp+OWNER] ; call assign   (just before, in the same function) */
    uint8_t *ow = NULL;
    for (uint8_t *q = fi - 0x40; q < fi && !ow; q++) if (q[0] == 0x48 && q[1] == 0x8D && q[2] == 0x8D && q[7] == 0xE8) ow = q;
    if (!ow) return "map point owner not found";
    /* mov rbx,[rcx+POINTS] ; mov rdi,rdx ; mov rsi,[rcx+POINTS+8] ; cmp rbx,rsi ; je ... add rbx,SIZE ; cmp rbx,rsi ; jne */
    uint8_t *pf = sig_unique("48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B 99 ?? ?? ?? ?? 48 8B FA 48 8B B1 ?? ?? ?? ?? 48 3B DE 74", "session point by name");
    uint8_t *ps = pf ? scan(pf, 0xA0, "48 81 C3 ?? ?? ?? ?? 48 3B DE 75", NULL) : NULL;
    if (!ps || rd32(pf + 28) != rd32(pf + 18) + 8) return "map points not recognised";
    O_VIEW_SESSION = ses; O_SES_WON = rd32(fi + 7); O_SES_GAMES = rd32(fi + 13);
    O_SES_POINTS = rd32(pf + 18); O_PT_SIZE = rd32(ps + 3); O_PT_OWNER = rd32(ow + 3);
    if (O_SES_GAMES != O_SES_WON + 4 || O_SES_WON > 0x1000 || O_SES_POINTS > 0x1000 || O_PT_SIZE < 0x100 || O_PT_SIZE > 0x800 || O_PT_OWNER + NAMEOBJ_STR + 0x20 > O_PT_SIZE)
        return "session layout not plausible";
    return NULL;
}

/* 0.5: campaign name, army, enemy, difficulty: the campaign status writer loads each field's address (lea r,[r15+X]) just
   before the lea of its name. "enemyArmy" has one reference in the exe; the three name objects are 0x60 apart and the
   name std::string sits 0x20 before the first: all four displacements must be seen around that reference. */
static const char *find_fields(void)
{
    uint8_t *str = find_cstr("enemyArmy"), *site = NULL; int n = 0;
    if (!str) return "status field names not found";
    for (uint8_t *p = g_text.p; p + 7 <= g_text.p + g_text.n; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && rel32_target(p, 3, 7) == str) { site = p; n++; }
    if (n != 1) return "status writer not found";
    if (site - 0x400 < g_text.p || site + 0x400 > g_text.p + g_text.n) return "status writer not found";
    uint32_t enemy = 0;
    for (uint8_t *q = site - 7; q > site - 0x60 && !enemy; q--)                    /* nearest lea r,[r15+disp32] before it */
        if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) enemy = rd32(q + 3);
    if (enemy < 0xC0 || enemy > 0x400) return "enemyArmy field not recognised";
    int seen = 0;
    for (uint8_t *q = site - 0x400; q < site + 0x400; q++)
        if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) {
            uint32_t d = rd32(q + 3);
            if (d == enemy - 0x60) seen |= 1; else if (d == enemy + 0x60) seen |= 2; else if (d == enemy - 0x80) seen |= 4;
        }
    if (seen != 7) return "campaign name / army / difficulty fields not recognised";
    O_SES_ENEMY = enemy; O_SES_ARMY = enemy - 0x60; O_SES_DIFF = enemy + 0x60; O_SES_NAME = enemy - 0x80;
    return NULL;
}

/* 0.23: the "attacking" flag, from the status reader / writer: lea rcx,[r15+ATTACK] ... cmp byte [rcx],r12b ... lea rdx,["attacking"].
   It sits a little under the won / played counters. Saves written as a battle ended: {attacking 0} after a defence, {attacking} after an attack. */
static const char *find_attack(void)
{
    uint8_t *str = find_cstr("attacking"); uint32_t off = 0; int n = 0;
    if (!str) return "keyword not found";
    for (uint8_t *p = g_text.p + 0x100; p + 7 <= g_text.p + g_text.n; p++) {
        if (!(p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && rel32_target(p, 3, 7) == str)) continue;
        for (uint8_t *q = p - 7; q > p - 0x100; q--)                              /* nearest lea r,[r15+disp32] before it */
            if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) {
                uint32_t dd = rd32(q + 3);
                if (dd < O_SES_WON && dd + 0x80 > O_SES_WON) { off = dd; n++; }
                break;
            }
    }
    if (n != 1) return "field not recognised";
    O_SES_ATTACK = off;
    return NULL;
}

/* 0.4: the squad record's stage and unit set entry, from the army writer ({"<entry>" "stage_N" ids}):
   mov eax,[rbp+STAGE] ; test eax,eax ; je ; cmp eax,1 ; jne ; lea rdx,["stage_1"] ... mov rdx,[rbp+UNIT] ; add rdx,NAME ; cmp qword [rdx+18],0F */
static const char *find_rec(void)
{
    uint8_t *s1 = find_cstr("stage_1"), *hit = NULL; int n = 0;
    if (!s1) return "stage names not found";
    for (uint8_t *p = g_text.p; (p = scan(p, g_text.p + g_text.n - p, "8B 45 ?? 85 C0 0F 84 ?? ?? ?? ?? 83 F8 01 75 ?? 48 8D 15 ?? ?? ?? ??", NULL)); p++)
        if (rel32_target(p + 16, 3, 7) == s1) { hit = p; n++; }
    if (n != 1) return "army writer not found";
    uint8_t *nm = scan(hit, 0x140, "48 8B 55 ?? 48 83 C2 ?? 48 83 7A 18 0F 76 03 48 8B 12", NULL);
    if (!nm) return "squad entry name not found";
    O_REC_STAGE = hit[2]; O_REC_UNIT = nm[3]; O_UNIT_NAME = nm[7];
    if (!O_REC_SIZE || O_REC_STAGE + 4 > O_REC_SIZE || O_REC_UNIT + 8 > O_REC_SIZE || O_REC_STAGE < 8 || O_REC_UNIT < 8) return "squad record fields not plausible";
    return NULL;
}

/* 0.6: pictures, the dialog tree, a soldier's portrait.
   - eDialog children: FindChild's walk pushes [node+KIDS .. node+KIDS+8) (vector of dialog pointers).
   - a soldier's portrait name: the HUD's path getter, mov rcx,[human+BREED] ; ... call PortraitPath(breed, out), which reads
     the std::string at breed+PORTRAIT ("/interface/scene/portrait/" + name).
   - SetImage(picture + IMG, 0, &path, 0): path = std::string + a cached wide copy (0x28 bytes). 59 of the 60 callers in
     1.069 pass picture + 0x148 (the campaign view's flag, the squad portraits, the HUD portrait).
   - SquadPortraitPath(_, out, unit set entry): ".../portrait_squad/<entry name>", or ".../placeholder" when the game has no
     such picture. Its code also gives the path helpers (assign, normalise, exists, destroy). */
/* 0.19: a soldier's own name. eHumanNamer: GetName(human, std::string *out) = first + " " + last from his nationality's lists
   (localization names/<nationality>/first|last), picked by the two NameId ints kept on the human; -1 = no name */
typedef void *(*HumanNameFn)(const uint8_t *human, MsString *out);
typedef void (*OpDeleteFn)(void *p, size_t n);
static HumanNameFn g_humanName; static OpDeleteFn g_opDelete; static uint32_t O_HUMAN_NAMEID; static int g_okPName;
static const char *find_pname(void)
{
    g_okPName = 0;
    uint8_t *f = sig_unique("4C 8B DC 55 56 41 57 49 8D 6B ?? 48 81 EC ?? ?? 00 00 F2 0F 10 81 ?? ?? 00 00 48 8B F2 F2 0F 11 44 24 ?? 83 7C 24 ?? FF 0F 84", "soldier name");
    if (!f) return "name function not found";
    uint32_t o = rd32(f + 22);
    if (o < 0x100 || o >= 0x4000) return "name id offset out of range";
    uint8_t *dl = scan(f, 0x400, "48 83 F8 1F 0F 87 ?? ?? ?? ?? E8", NULL);                /* the sized delete of a std::string buffer */
    uint8_t *del = dl ? rel32_target(dl + 10, 1, 5) : NULL;
    if (!del || !in_text(del)) return "string free not found";
    O_HUMAN_NAMEID = o; g_humanName = (HumanNameFn)f; g_opDelete = (OpDeleteFn)del; g_okPName = 1;
    return NULL;
}
/* 0.51: is a man dead, as the homecoming asks it of every man of the army (exe+0x106C5F): mov rcx,[man+BODY] ; mov rax,[rcx+LIFE] ; test byte [rax+FLAGS],1 = dead ;
   bit 2 = down */
static const char *find_dead(void)
{
    g_okDead = 0;
    uint8_t *p = sig_unique("48 8B 88 ?? ?? 00 00 48 8B 41 ?? 48 85 C0 74 ?? F6 80 ?? ?? 00 00 01 75 ?? 8B 80 ?? ?? 00 00 C1 E8 02 A8 01", "dead flag");
    if (!p) return "not recognised";
    uint32_t b = rd32(p + 3), f = rd32(p + 18);
    if (b < 0x100 || b >= 0x4000 || p[10] > 0x78 || f < 0x20 || f >= 0x1000 || f != rd32(p + 27)) return "offsets not plausible";
    O_ENT_BODY = b; O_BODY_LIFE = p[10]; O_LIFE_FLAGS = f; g_okDead = 1;
    return NULL;
}

/* 0.52: the game counts its losses in Scene::Stats::eCasualtyProcessor, one for each of the players 0 to 17, and every one of them gets every event of a battle (exe+0xA75450). Event 3 = a unit is
   lost, whoever did it: a man or a monster dies (eVitalityExtender::Die), a vehicle's hull breaks, burns or sinks ({stat_notify break} in vehicle-main.inc, once for a vehicle) ; event 6 = its crew
   has blown it up ({stat_notify leave}). The function compares the owner of the unit with its player, and two players with each other. What a man sits in is read as the homecoming reads it
   (exe+0x106DDC). All of that or nothing of it */
static const char *find_count(void)
{
    g_okCount = 0;
    if (!(V_COUNT = find_vtable_rtti(".?AVeCasualtyProcessor@Stats@Scene@@"))) return "class not found";
    uint8_t *p = sig_unique("8B 02 48 8B DA 48 8B F9 83 F8 03 0F 85 ?? ?? ?? ?? 48 8B 72 ?? 48 8D 4C 24 20 48 81 C2 ?? ?? 00 00 E8", "loss counter");
    if (!p) return "function not recognised";
    uint8_t *f = p - 15, *a = scan(f, 0x130, "0F B6 8E ?? ?? 00 00 3A C1 74", NULL), *b = scan(f, 0x130, "0F B6 86 ?? ?? 00 00 38 47 ?? 75 04 FF 44 2F 0C", NULL);
    uint8_t *c = scan(f, 0x130, "E8 ?? ?? ?? ?? 83 F8 01 75", NULL), *r = c ? rel32_target(c, 1, 5) : NULL;
    if (!a || !b || rd32(a + 3) != rd32(b + 3) || rd32(a + 3) < 0x100 || rd32(a + 3) >= 0x4000 || b[9] > 0x40) return "owner of a unit not recognised";
    if (!fn_is(r, "0F B6 01 44 0F B6 02 41 3A C0 75 ?? B8 02 00 00 00 C3", "relation of two players")) return "relation of two players not recognised";
    int slot = -1;                                                        /* another dll's hook (GEM Fauna) may be in the slot */
    for (int i = 0; i < 8 && slot < 0; i++) if (V_COUNT[i] == (void *)f) slot = i;
    if (slot < 0 && !in_text(V_COUNT[SL_COUNT])) slot = SL_COUNT;
    if (slot < 0) return "the function is not in its class";
    uint8_t *l = sig_unique("41 8B 87 ?? ?? 00 00 C1 E8 1C A8 01 74 ?? 49 8B 87 ?? ?? 00 00 48 8B 48 08 F6 41 ?? 08 74", "what a man sits in");
    if (!l || l[27] != O_ENT_FLAGS || rd32(l + 3) < 0x40 || rd32(l + 17) < 0x100) return "what a man sits in not recognised";
    uint8_t *n = sig_unique("0F B6 05 ?? ?? ?? ?? 88 01 48 8B C1 C3", "the player's number"); const uint8_t *no = n ? rel32_target(n, 3, 7) : NULL;
    if (!no || !in_data(no)) return "the player's number not recognised";
    O_EV_UNIT = p[20]; O_OWNER = rd32(a + 3); O_CNT_PLAYER = b[9]; O_LINK_FLAGS = rd32(l + 3); O_LINK = rd32(l + 17);
    g_countFn = f; g_countSlot = slot; g_relation = (RelationFn)r; g_localNo = no; g_okCount = 1;
    return NULL;
}

static const char *find_pics(void)
{
    g_okKids = g_okBreedPic = 0;
    uint8_t *fc = (uint8_t *)V_VIEW[SL_FINDCHILD];
    fc = rel32_target(fc + 6, 1, 5);
    uint8_t *kd = in_text(fc) ? scan(fc, 0x400, "4C 8B 85 ?? ?? ?? ?? 4C 3B 85 ?? ?? ?? ?? 74", NULL) : NULL;
    if (kd && rd32(kd + 10) == rd32(kd + 3) + 8 && rd32(kd + 3) >= 0x40 && rd32(kd + 3) < 0x400) { O_DLG_KIDS = rd32(kd + 3); g_okKids = 1; }
    else logf_("  dialog child list not found: a squad picked on the combat log page is shown without its portrait being selected");

    V_BREED = find_vtable_rtti(".?AVeBreed@Human@@");
    uint8_t *hp = sig_unique("40 53 48 83 EC 50 48 8B 89 ?? ?? ?? ?? 48 8B DA 48 85 C9 74 ?? 48 8D 54 24 20 E8", "human portrait path");
    uint8_t *pp = hp ? rel32_target(hp + 26, 1, 5) : NULL;
    uint8_t *ps = (pp && in_text(pp)) ? scan(pp, 0x100, "48 8D 97 ?? ?? ?? ?? 48 83 BF ?? ?? ?? ?? 0F", NULL) : NULL;
    if (V_BREED && ps && rd32(ps + 10) == rd32(ps + 3) + 0x18 && rd32(ps + 3) < 0x2000 && rd32(hp + 9) >= 0x100 && rd32(hp + 9) < 0x4000) {
        O_HUMAN_BREEDOBJ = rd32(hp + 9); O_BREED_PIC = rd32(ps + 3); g_okBreedPic = 1;
    } else logf_("  soldier portrait name not found: the fallen and the selected man are shown without their own portrait");

    if (!(V_PIC = find_vtable_rtti(".?AVePictureDialog@@"))) return "picture class not found";
    V_CPIC = find_vtable_rtti(".?AVeClickablePictureDialog@@");            /* optional: without it the portraits are not clickable */
    /* its click handler (slot 46) must be "mov edx, 7 ; jmp Notify": the notify the page buttons send */
    if (V_CPIC && (!in_text(V_CPIC[46]) || memcmp(V_CPIC[46], "\xBA\x07\x00\x00\x00\xE9", 6))) V_CPIC = NULL;
    uint8_t *si = sig_unique("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 50 41 8B F9 49 8B E8 44 8B F2 48 8B F1 41 0F BA E1 17", "picture SetImage");
    if (!si) return "SetImage not found";
    /* callers: add rcx,IMG | lea rcx,[rbx+IMG] ; xor r9d,r9d ; xor edx,edx ; call SetImage */
    static const char *forms[2] = { "48 81 C1 ?? ?? ?? ?? 45 33 C9 33 D2 E8", "48 8D 8B ?? ?? ?? ?? 45 33 C9 33 D2 E8" };
    uint32_t off[8]; int cnt[8], k = 0;
    for (int f = 0; f < 2; f++)
        for (uint8_t *p = g_text.p; (p = scan(p, g_text.p + g_text.n - p, forms[f], NULL)); p++) {
            if (rel32_target(p + 12, 1, 5) != si) continue;
            uint32_t v = rd32(p + 3); int j;
            for (j = 0; j < k && off[j] != v; j++) ;
            if (j == k) { if (k == 8) return "picture image member ambiguous"; off[k] = v; cnt[k++] = 0; }
            cnt[j]++;
        }
    int best = -1, second = 0;
    for (int j = 0; j < k; j++) if (best < 0 || cnt[j] > cnt[best]) best = j;
    for (int j = 0; j < k; j++) if (j != best && cnt[j] > second) second = cnt[j];
    if (best < 0 || cnt[best] < 10 || second * 5 > cnt[best] || off[best] < 0x40 || off[best] > 0x800) return "picture image member not found";

    if (!g_okRec) return "squad records not known";
    uint8_t *ph = find_cstr("/interface/scene/portrait_squad/placeholder"), *site = NULL; int n = 0;
    if (!ph) return "placeholder portrait name not found";
    for (uint8_t *p = g_text.p + 8; p + 24 <= g_text.p + g_text.n; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && rel32_target(p, 3, 7) == ph) { site = p; n++; }
    if (n != 1 || site - 0x400 < g_text.p) return "squad portrait function not found";
    /* mov r8d,2B ; lea rdx,[placeholder] ; mov rcx,rbx ; call assign ; mov rcx,rbx ; call normalise */
    static const uint8_t pre[] = { 0x41, 0xB8, 0x2B, 0x00, 0x00, 0x00 }, mid[] = { 0x48, 0x8B, 0xCB, 0xE8 };
    if (memcmp(site - 6, pre, 6) || memcmp(site + 7, mid, 4) || memcmp(site + 15, mid, 4)) return "squad portrait function not recognised";
    uint8_t *as = rel32_target(site + 10, 1, 5), *nr = rel32_target(site + 18, 1, 5);
    if (!fn_is(as, "48 89 5C 24 10 48 89 6C 24 18 56 57 41 57 48 83 EC 20 48 8B 69 18 49 8B F0 4C 8B FA 48 8B D9 4C 3B C5 77", "string assign") ||
        !fn_is(nr, "40 53 48 81 EC 20 04 00 00 48 8B 41 18 48 8B D9 48 83 F8 0F", "path normalise")) return "path functions not recognised";
    /* its start: ... mov rbx,rdx ; test r8,r8 ; je ; cmp qword [r8+NAME+18],0F ; lea rdx,[r8+NAME] */
    int c = 0;
    uint8_t *fn = scan(site - 0x400, 0x400, "48 89 5C 24 08 55 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 48 8B DA 4D 85 C0 0F 84 ?? ?? ?? ?? 49 83 78 ?? 0F 49 8D 50 ??", &c);
    if (!fn || c != 1 || fn[38] != O_UNIT_NAME || fn[33] != O_UNIT_NAME + 0x18) return "squad portrait function start not recognised";
    /* lea rcx,[path] ; call Exists ; test al,al ; je */
    uint8_t *ex = scan(fn, (size_t)(site - fn), "48 8D 4D ?? E8 ?? ?? ?? ?? 84 C0 74", &c);
    uint8_t *ef = (ex && c == 1) ? rel32_target(ex + 4, 1, 5) : NULL;
    if (!ef || !fn_is(ef, "45 33 C0 33 D2 E9", "resource exists")) return "resource check not recognised";
    /* lea rcx,[path] ; call ~Path ; jmp ; lea rcx,[path] ; call ~Path */
    uint8_t *dd = scan(fn, (size_t)(site - fn), "48 8D 4D ?? E8 ?? ?? ?? ?? EB ?? 48 8D 4D ?? E8 ?? ?? ?? ??", &c);
    uint8_t *dt = (dd && c == 1) ? rel32_target(dd + 4, 1, 5) : NULL;
    if (!dt || dt != rel32_target(dd + 15, 1, 5) ||
        !fn_is(dt, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 79 20 33 F6 48 8B D9 48 85 FF 74", "path destructor")) return "path destructor not recognised";
    O_PIC_IMG = off[best];
    g_setImage = (SetImageFn)si; g_pathAssign = (PathAssignFn)as; g_pathNorm = (PathFn)nr; g_pathDtor = (PathFn)dt;
    g_pathExists = (PathExistsFn)ef; g_squadPic = (SquadPicFn)fn;
    return NULL;
}

/* 0.13: the session's resources level. The loader of /set/dynamic_campaign/resources_<level>.set is called with it:
   sub rsp,38 ; mov r8,rdx ; lea rax,[rdx+X] ; add rdx,DIFFICULTY ; mov [rsp+20],rax ; mov r9d,[r8+DURATION] ; mov r8d,[r8+RESOURCES] ; call
   (its switch: 0 low, 1 standard, 2 high, 3 very_high) */
static const char *find_res(void)
{
    uint8_t *p = sig_unique("48 83 EC 38 4C 8B C2 48 8D 82 ?? ?? ?? ?? 48 81 C2 ?? ?? ?? ?? 48 89 44 24 20 45 8B 88 ?? ?? ?? ?? 45 8B 80 ?? ?? ?? ?? E8", "resources level");
    if (!p) return "the read of the resources level was not found";
    uint32_t dur = rd32(p + 29), res = rd32(p + 36), diff = rd32(p + 17);
    if (res != dur + 4 || res > 0x1000 || (g_okFields && diff != O_SES_DIFF)) return "odd offsets";
    O_SES_RES = res;
    return NULL;
}

/* 0.11: the cards of the army page (buy lists, veterans, stage) are dealt in one at a time: the portrait's init asks its
   own virtual "do I fly in" (1 -> state 0 = hidden until the wrap panel starts its slide, 0 -> state 2 = shown) and the
   wrap panel starts the next card only when the one before has landed. Answering 0 shows every card at once.
   init: ... call base ; mov rax,[rbx] ; mov rcx,rbx ; call [rax+SLOT*8] ; xor edx,edx ; mov ecx,2 ; test al,al ; cmove edx,ecx ; mov [rbx+STATE],edx */
static char hk_no_flyin(void *self) { (void)self; return 0; }

static int fly_engine(void **vt)       /* the class still answers with engine code "mov al,1 ; ret" */
{
    return vt && g_flySlot >= 0 && in_text(vt[g_flySlot]) && !memcmp(vt[g_flySlot], "\xB0\x01\xC3", 3);
}

static const char *find_flyin(void)
{
    g_flySlot = -1; g_flyClasses = 0;
    V_REINP = find_vtable_rtti(".?AVeGUI_ReinforcementsPortrait@GUI2@@");
    if (!V_REINP) return "buy list card class not found";
    uint8_t *f = sig_unique("40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 03 48 8B CB FF 90 ?? ?? ?? ?? 33 D2 B9 02 00 00 00 84 C0 0F 44 D1 89 93 ?? ?? ?? ?? 48 83 C4 20 5B C3",
                            "card init");
    if (!f) return "card init not found";
    uint32_t disp = rd32(f + 22), st = rd32(f + 40);
    if ((disp & 7) || disp < 0x200 || disp > 0x400 || st < 0x100 || st > 0x1000) return "card init: odd slot / state offset";
    int own = 0;                                        /* the init must be a virtual of these classes (a slot another dll swapped does not count against it) */
    void **vts[3] = { V_REINP, V_VETP, V_STAGEP };
    for (int c = 0; c < 3; c++) for (int i = 0; i < 64; i++) if (vts[c][i] == (void *)f) { own++; break; }
    if (!own) return "card init is not a virtual of the card classes";
    g_portInit = f; g_flySlot = (int)(disp / 8); O_PORT_ANIM = (int)st;
    for (int c = 0; c < 3; c++) if (fly_engine(vts[c])) g_flyClasses |= 1 << c;
    if (!g_flyClasses) return "no card class answers with the known code";
    return NULL;
}

/* 0.48: the buy card's unit set entry and the entry's CP total, both from the card's constructor:
     mov [rbx+UNIT],rsi ; call ... ; movss xmm1,[rsi+CPT] ; mov rcx,rbx ; call SetCP   (SetCP: mov rax,[rcx] ; movss [rcx+X],xmm1 ; jmp [rax+Y])
   SelectPortrait reads the same card field for the preview: mov rdx,[rax+UNIT] ; mov rcx,[rbx+...] ; call */
static const char *find_rpcost(void)
{
    O_RP_UNIT = O_UNIT_CPT = 0;
    if (!V_REINP) return "buy list card class not found";
    if (!g_getCost) return "eUnit::GetCost not found";
    if (!g_selectPortrait) return "SelectPortrait not found";
    uint8_t *site = NULL; int n = 0;
    for (uint8_t *p = g_text.p; (p = scan(p, g_text.p + g_text.n - p, "F3 0F 10 8E ?? ?? ?? ?? 48 8B CB E8", NULL)); p++) {
        uint8_t *f = rel32_target(p + 11, 1, 5);
        Sig sg;
        if (!in_text(f) || !sig_parse("48 8B 01 F3 0F 11 89 ?? ?? ?? ?? 48 FF A0", &sg) || !sig_match(f, &sg)) continue;
        site = p; n++;
    }
    if (n != 1) { logf_("  card CP read: pattern matched %d times (need exactly 1)", n); return "card CP read not found"; }
    uint32_t cpt = rd32(site + 4);
    if (cpt < 0x100 || cpt > 0x2000 || (cpt & 3)) return "card CP read: odd offset";
    uint8_t *st = NULL;
    for (uint8_t *q = site - 0x90; q < site; q++)
        if (q[0] == 0x48 && q[1] == 0x89 && q[2] == 0xB3 && q[7] == 0xE8) st = q;
    if (!st) return "card unit store not found";
    uint32_t uo = rd32(st + 3);
    if (uo < 0x200 || uo > 0x1000 || (uo & 7)) return "card unit store: odd offset";
    uint8_t *sp = g_selectPortrait, *rd = NULL;
    for (uint8_t *q = sp; q < sp + 0x150 && !rd; q++) {
        q = scan(q, sp + 0x150 - q, "48 8B 90 ?? ?? ?? ?? 48 8B 8B ?? ?? ?? ?? E8", NULL);
        if (!q) break;
        if (rd32(q + 3) == uo) rd = q;
    }
    if (!rd) return "SelectPortrait does not read the card's unit at that offset";
    O_RP_UNIT = uo; O_UNIT_CPT = cpt;
    return NULL;
}

static int find_all(uint8_t *base)
{
    const char *e;
    if (!get_sections(base)) { logf_("not a PE I understand"); return 0; }
    g_okUi = g_okPanels = g_okSquads = g_okTags = g_okStats = g_okKill = g_okCost = g_okMember = g_okSession = g_okRec = g_okFields = g_okPics = g_okKids = g_okBreedPic = g_okFly = 0;
    g_okAttack = 0;
    if ((e = find_ui())) { logf_("campaign page: %s", e); return 0; }
    g_okUi = 1;
    g_okGuide = 0;
    if ((e = find_guide())) logf_("new campaign page: %s (no feature guide button there)", e); else g_okGuide = 1;
    if ((e = find_stats())) logf_("kill counters: %s", e); else g_okStats = 1;
    if ((e = find_squads())) logf_("campaign squads: %s", e); else g_okSquads = 1;
    if (g_okSquads) { if ((e = find_member())) logf_("member list: %s (the panel then shows the whole squad only)", e); else g_okMember = 1; }
    if ((e = find_session())) logf_("campaign session: %s (the page then shows no campaign totals)", e); else g_okSession = 1;
    if (g_okSession) { if ((e = find_fields())) logf_("campaign name: %s (the page then shows no campaign name and keeps one record for every campaign)", e); else g_okFields = 1; }
    if (g_okSession) { if ((e = find_attack())) logf_("attack / defence: %s (the battle log then shows no mission type)", e); else g_okAttack = 1; }
    if (g_okSquads) { if ((e = find_rec())) logf_("squad records: %s (the page then shows no squad names / slots)", e); else g_okRec = 1; }
    if ((e = find_pics())) logf_("pictures: %s (the page then shows no portraits or flags)", e); else g_okPics = 1;
    {   /* 0.51: the view's Event: cmp dword [rdx+8],101F ... cmp dword [rdx+38],1. Another dll's hook may be in the slot */
        uint8_t *ev = g_okUi ? sig_unique("40 57 48 83 EC 20 81 7A 08 1F 10 00 00 48 8B F9 74 ?? 48 83 C4 20 5F E9 ?? ?? ?? ?? 83 7A 38 01 0F 85", "campaign view event") : NULL;
        g_okEvent = ev && ((uint8_t *)V_VIEW[SL_EVENT] == ev || !in_text(V_VIEW[SL_EVENT]));
        if (!g_okEvent) logf_("campaign view event: not recognised (the army check waits until the army stands still)");
    }
    if ((e = find_panels())) logf_("campaign panels: %s (the panel then follows the selection only on page events)", e); else g_okPanels = 1;
    if ((e = find_tags())) logf_("entity tags: %s", e); else g_okTags = 1;
    if ((e = find_kill())) logf_("kill credit: %s", e); else g_okKill = 1;
    if ((e = find_cost())) logf_("unit costs: %s", e); else g_okCost = 1;
    g_okRes = 0;
    if ((e = find_res())) logf_("resources level: %s (the page then shows no tithe grade)", e); else g_okRes = 1;
    if ((e = find_flyin())) logf_("card fly-in: %s (the cards are then dealt in one at a time, as the game does)", e); else g_okFly = 1;
    g_okRpCost = 0;                                     /* 0.48 */
    if (g_okCost) { if ((e = find_rpcost())) logf_("unit price line: %s (the army page then shows no price for the selected card)", e); else g_okRpCost = 1; }
    if ((e = find_pname())) logf_("soldier names: %s (the fallen are then shown without their own name)", e);
    if ((e = find_dead())) logf_("dead flag: %s (a man who died in his seat before his vehicle was possessed is then not on the list)", e);
    if ((e = find_count())) logf_("loss counter: %s (a vehicle lost without a kill is then listed when its wreck is seen, and only the tags say who went over to the enemy)", e);   /* 0.52 */
    return 1;
}

/* ------------------------------------------------------------------------------------ */
/* history tags                                                                         */
/* ------------------------------------------------------------------------------------ */
#define NAME_MAX_ 96
typedef struct {
    int  battles, marked, krieg_wave;
    int  kcost; char ktype; char kname[NAME_MAX_];   /* best kill: cost, 'h' / 'v', breed path / def name */
    char rm[512];                                    /* every history tag found on the unit, space separated */
} Hist;

static int all_digits(const char *s, size_t n) { if (!n || n > 8) return 0; for (size_t i = 0; i < n; i++) if (s[i] < '0' || s[i] > '9') return 0; return 1; }
static int to_int(const char *s, size_t n) { int v = 0; for (size_t i = 0; i < n; i++) v = v * 10 + (s[i] - '0'); return v; }

/* name <-> tag text: '/' is written as '+' (both seen in vanilla tags: "+mobilegun", "_no-recrew") */
static int name_encode(const char *name, char *out, size_t cap)
{
    size_t n = strlen(name);
    if (!n || n >= cap || n >= NAME_MAX_) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = name[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c == '/') c = '+';
        else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return 0;
        out[i] = c;
    }
    out[n] = 0;
    return 1;
}
static void name_decode(const char *enc, size_t n, char *out)
{
    if (n >= NAME_MAX_) n = NAME_MAX_ - 1;
    for (size_t i = 0; i < n; i++) out[i] = enc[i] == '+' ? '/' : enc[i];
    out[n] = 0;
}

static void hist_add_rm(Hist *h, const char *t, size_t n)
{
    size_t l = strlen(h->rm);
    if (l + n + 2 > sizeof h->rm) return;
    if (l) h->rm[l++] = ' ';
    memcpy(h->rm + l, t, n); h->rm[l + n] = 0;
}

/* one tag text into the history */
static void hist_tag(Hist *h, const char *t, size_t n)
{
    /* Temporary Krieg call-ins, from clone to deployed wave. Ownership and kill credit stay intact. */
    if ((n == sizeof("dk_wave") - 1 && !memcmp(t, "dk_wave", n)) ||
        (n == sizeof("dk_wave_new") - 1 && !memcmp(t, "dk_wave_new", n)) ||
        (n == sizeof("support_ig_dk") - 1 && !memcmp(t, "support_ig_dk", n))) {
        h->krieg_wave = 1;
        return;
    }
    size_t ml = strlen(cfg_marker);
    if (n == ml && !memcmp(t, cfg_marker, ml)) { h->marked = 1; hist_add_rm(h, t, n); return; }
    if (n > 5 && !memcmp(t, "uh_b_", 5) && all_digits(t + 5, n - 5)) {
        int v = to_int(t + 5, n - 5);
        if (v > h->battles) h->battles = v;
        hist_add_rm(h, t, n);
        return;
    }
    if (n > 9 && !memcmp(t, "uh_k_", 5)) {
        size_t i = 5;
        while (i < n && t[i] >= '0' && t[i] <= '9') i++;
        if (!all_digits(t + 5, i - 5) || i + 3 >= n || t[i] != '_' || (t[i + 1] != 'h' && t[i + 1] != 'v') || t[i + 2] != '_') return;
        hist_add_rm(h, t, n);
        int c = to_int(t + 5, i - 5);
        if (c > h->kcost) { h->kcost = c; h->ktype = t[i + 1]; name_decode(t + i + 3, n - i - 3, h->kname); }
    }
}

static int container_ok(const uint8_t *c) { return *(const uint8_t *const *)(c + TC_SELF_A) == c && *(const uint8_t *const *)(c + TC_SELF_B) == c; }

static int container_range(const uint8_t *c, const uint8_t **b, const uint8_t **e)       /* 0 = not readable */
{
    if (!container_ok(c)) return 0;
    *b = *(uint8_t *const *)(c + TC_VEC_BEG); *e = *(uint8_t *const *)(c + TC_VEC_END);
    return *b && *e >= *b && (size_t)(*e - *b) <= 4096 * TAG_SIZE && (size_t)(*e - *b) % TAG_SIZE == 0;
}
/* walks a TagContainer; *has (optional) = it holds the tag `want` */
static void container_hist(const uint8_t *c, Hist *h, const char *want, int *has)
{
    const uint8_t *b, *e;
    if (h) memset(h, 0, sizeof *h);
    if (has) *has = 0;
    if (!container_range(c, &b, &e)) return;
    size_t wl = want ? strlen(want) : 0;
    for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        const char *txt = ms_text(s, 200);
        if (!txt) continue;
        if (has && s->size == wl && !memcmp(txt, want, wl)) *has = 1;
        if (h) hist_tag(h, txt, s->size);
    }
}

/* 0.16: a unit carries this entity tag */
static int has_tag(const uint8_t *unit, const char *tag)
{
    int has = 0;
    if (g_okTags && unit && tag[0]) container_hist(unit + o_tags, NULL, tag, &has);
    return has;
}

/* 0.51: whose unit is it, by its tags, in one walk */
enum { TG_USER = 1, TG_POSS = 2, TG_CREW = 4, TG_WRECK = 8, TG_SUNK = 16, TG_USED = 32, TG_MARKS = 6 };   /* the player's, a possessed vehicle, one of its crew, destroyed ; 0.52: burning or sunk, never brought home (the homecoming empties its place, exe+0x106CA5) ; has used itself up */
static int side_tags(const uint8_t *unit)
{
    const char *const w[6] = { cfg_usertag, cfg_posstag, cfg_posscrew, "destroyed", "no_scavenge", cfg_usedtag };
    const uint8_t *b, *e; int r = 0;
    if (!g_okTags || !unit || !container_range(unit + o_tags, &b, &e)) return 0;
    for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR); const char *x = ms_text(s, 200);
        for (int i = 0; x && s->size && i < 6; i++) if (s->size == strlen(w[i]) && !memcmp(x, w[i], s->size)) r |= 1 << i;
    }
    return r;
}

static size_t tag_count(const uint8_t *c) { return (size_t)(*(uint8_t *const *)(c + TC_VEC_END) - *(uint8_t *const *)(c + TC_VEC_BEG)) / TAG_SIZE; }

/* out := the tags of list (space separated) that are best-kill tags (kills = 1) or the others (kills = 0) */
static void pick_tags(const char *list, int kills, char *out, size_t cap)
{
    out[0] = 0;
    size_t l = 0;
    for (const char *t = list; *t; ) {
        while (*t == ' ') t++;
        size_t n = strcspn(t, " ");
        if (!n) break;
        int isKill = n > 5 && !memcmp(t, "uh_k_", 5);
        if (isKill == (kills != 0) && l + n + 2 <= cap) {
            if (l) out[l++] = ' ';
            memcpy(out + l, t, n); l += n; out[l] = 0;
        }
        t += n;
    }
}

#ifndef UH_TEST
static volatile LONG g_tagsBroken;

/* entity tags := tags - remove + add (both space separated, either may be empty); the engine's own {tags} sequence */
static int tags_replace(uint8_t *e, const char *remove, const char *add, size_t addCount)
{
    if (g_tagsBroken || !g_okTags) return 0;
    uint8_t *c = e + o_tags;
    if (!container_ok(c)) return 0;
    _Alignas(16) uint8_t tmp[TC_SIZE + 16], one[TC_SIZE + 16];
    MsString s;
    f_tccopy(tmp, c);
    if (remove && remove[0]) {
        ms_view(&s, remove);
        f_tcctor(one); f_fromstr(one, &s, ' ');
        if (container_ok(one)) f_rmall(tmp, one);
        f_tcdtor(one);
    }
    int ok = 1;
    if (add && add[0]) {
        ms_view(&s, add);
        f_tcctor(one); f_fromstr(one, &s, ' ');
        if (container_ok(one) && tag_count(one) == addCount) f_addall(tmp, one);
        else { ok = 0; InterlockedExchange(&g_tagsBroken, 1); logf_("tags: built \"%.60s\" has %zu tags, expected %zu - history writing disabled", add, tag_count(one), addCount); }
        f_tcdtor(one);
    }
    if (ok) f_settags(e, tmp);
    f_tcdtor(tmp);
    return ok;
}
#endif

/* 0.16 (Alex, Dec 10 2026): call-ins sit in the army as vehicles (a barrage = a crewless Basilisk, a strike = a spawner entity).
   They are no vehicles of the army and no losses: names matching the Spawners list are left out of both. */
static int glob_ci(const char *p, const char *s)
{
    const char *star = NULL, *ss = NULL;
#define LC_(c) (((c) >= 'A' && (c) <= 'Z') ? (c) + 32 : (c))
    while (*s) {
        if (*p == '*') { star = p++; ss = s; }
        else if (*p && LC_(*p) == LC_(*s)) { p++; s++; }
        else if (star) { p = star + 1; s = ++ss; }
        else return 0;
    }
#undef LC_
    while (*p == '*') p++;
    return !*p;
}
static int in_list(const char *list, const char *name)
{
    if (!name || !name[0] || !strcmp(name, "-")) return 0;
    char pat[64];
    for (const char *c = list; *c; ) {
        while (*c == ' ' || *c == ',') c++;
        size_t n = strcspn(c, ",");
        size_t m = n;
        while (m && c[m - 1] == ' ') m--;
        if (m && m < sizeof pat) { memcpy(pat, c, m); pat[m] = 0; if (glob_ci(pat, name)) return 1; }
        c += n;
    }
    return 0;
}
static int is_spawner(const char *name) { return in_list(cfg_spawners, name); }
/* 0.17 (Alex, Dec 10 2026): ammo crates and ammo trailers are no emplacements, whatever tag they carry */
static int not_emp(const char *name) { return in_list(cfg_notemp, name); }
static int is_asman(const char *name) { return in_list(cfg_asmen, name); }

/* 0.24: unit caps on the army page (pools, counting rules, purchase file, buy card finder) */
static const char *loc_word(const char *key, const char *fallback);   /* 0.32: the language files (below) */
static const char *lore(const char *text);
#include "uh_caps_core.c"
#include "uh_caps_mod.c"          /* 0.25: LIMIT rows in the mod's rosters, count on the card */

/* ------------------------------------------------------------------------------------ */
/* 0.5: battle record. The engine keeps no history, so the dll keeps one file per campaign */
/* ------------------------------------------------------------------------------------ */
#define MAX_BAT  256
#define MAX_FALL 8192                                        /* 0.51: was 1024: a long campaign lost its first dead */
#define ACC_FALL 1024                                        /* 0.51: was 160 */
#define SQD_MAX  1024                                        /* squads in an army */
#define PLC_MAX  8192                                        /* the places in them */
#define NOBODY   0xFFFFFFFFu                                 /* a place with nobody in it */
#define EMPTIED  0xFFFFFFFEu                                 /* 0.51: a place the engine has emptied in the battle */
#define WORLD_MAX_ 48
typedef struct { int n, won, check, men0, men1, veh0, veh1, kinf, kveh, ground0, ground1, bestCost; char bestType; char bestName[NAME_MAX_]; long long at;
                 char world[WORLD_MAX_]; int fm, fv, fe; char kind; } Battle;   /* 0.23: kind = 'a' the user attacked, 'd' defended, 0 not known */
/* 0.10: the world it was fought on ("" = not known); 0.16: men / vehicles / emplacements lost by the kill log (-1 = not on file: count the f lines) */
#define PNAME_MAX_ 64                                        /* 0.19: a soldier's own name ("" = not known) */
typedef struct { short sq, pl, nsq; uint32_t id; int no; short np; } Seat;   /* 0.51: place in the army: number of the squad in the list, place in it ; squads in the list, 0 = not known ; the id in the battle ; no = the place in the list of all places, np = the places of his squad (kill hook only) */
typedef struct { int n, kills, battles; char type, ktype; char name[NAME_MAX_], killer[NAME_MAX_];
                 char squad[NAME_MAX_], pic[64], pname[PNAME_MAX_]; uint32_t mid; Seat seat; } Fallen;   /* 0.21: mid = a lost vehicle's member id in its squad while the army has not been looked at since (0 = settled) */
/* 0.6: squad = unit set entry of his squad, pic = his breed's portrait name ("-" = not known) ; 0.51: seat = as the kill hook saw it, not in the file */
typedef struct { int valid, games, won, men, veh, ground, points, kinf, kveh; char name[UH_CAMP_MAX];
                 int squads, unres, emp; char kind; } Snap;      /* 0.23: kind = 'a' / 'd' from the session's attacking flag, 0 not known */
/* Snap: the army and campaign as last seen on the page; 0.15: squads, and members listed whose unit is not there (yet); neither is kept in the file */
typedef struct { int calls, kinf, kveh, bestCost; char bestType; char bestName[NAME_MAX_]; int nf; Fallen f[ACC_FALL];
                 char owner[UH_CAMP_MAX]; int games, lm, lv, le;      /* collected by the kill hook during a battle; 0.15: owner = the campaign it was fought in ; 0.51: games = the battles fought before it */
                 int nsq, npl; char off[PLC_MAX]; uint32_t bid[PLC_MAX];      /* 0.51: the army of nsq squads with npl places: off = who stood in this place went over to the enemy (possessed) ; bid = his id in the battle, NOBODY = not known, EMPTIED */
                 char via[PLC_MAX], mark[PLC_MAX], done[PLC_MAX]; uint32_t seen[PLC_MAX]; } Acc;   /* 0.52: via = a man of the army
                     turned in this vehicle ; mark = it has the possessed tag while it is the player's: 1 since seen, 2 = for a second and more: from an earlier time ; done = it has its card, or never needs one */

static Battle g_bat[MAX_BAT];   static int g_nbat;
static Fallen g_fall[MAX_FALL]; static int g_nfall;
static Snap   g_last;
static Acc    g_acc;
static CRITICAL_SECTION g_accLock;
static char   g_storeDir[MAX_PATH];
static char   g_storeName[UH_CAMP_MAX];                              /* the campaign whose record is loaded; written under g_accLock */

/* a name as one token of a record line ("-" when it is empty or holds white space) */
static void tok_cap(const char *in, char *out, size_t cap)
{
    size_t n = in ? strlen(in) : 0;
    if (!n || n >= cap || strpbrk(in, " \t\r\n")) { strcpy(out, "-"); return; }
    memcpy(out, in, n + 1);
}
static void tok_name(const char *in, char *out) { tok_cap(in, out, NAME_MAX_); }
/* 0.10: a world's name as one token of a record line: white space as '~', "-" when there is none */
static void world_tok(const char *in, char *out)
{
    size_t n = in ? strlen(in) : 0;
    if (!n || n >= WORLD_MAX_) { strcpy(out, "-"); return; }
    for (size_t i = 0; i <= n; i++) out[i] = (in[i] == ' ' || in[i] == '\t' || in[i] == '\r' || in[i] == '\n') ? '~' : in[i];
}
static void world_untok(const char *in, char *out)
{
    size_t n = strlen(in);
    if (!n || n >= WORLD_MAX_ || !strcmp(in, "-")) { out[0] = 0; return; }
    for (size_t i = 0; i <= n; i++) out[i] = in[i] == '~' ? ' ' : in[i];
}
/* 0.19: a soldier's name as one token of a record line: white space as '~', "-" when there is none */
static void pname_tok(const char *in, char *out)
{
    size_t n = in ? strlen(in) : 0;
    if (!n || n >= PNAME_MAX_) { strcpy(out, "-"); return; }
    for (size_t i = 0; i <= n; i++) out[i] = (in[i] == ' ' || in[i] == '\t' || in[i] == '\r' || in[i] == '\n') ? '~' : in[i];
}
static void pname_untok(const char *in, char *out)
{
    size_t n = strlen(in);
    if (!n || n >= PNAME_MAX_ || !strcmp(in, "-")) { out[0] = 0; return; }
    for (size_t i = 0; i <= n; i++) out[i] = in[i] == '~' ? ' ' : in[i];
}
static void store_path(const char *campaign, char *out, size_t cap) { uh_store_path(g_storeDir, campaign, out, cap, 0); }   /* 0.35: uh_caps_core.c */
static void bat_push(const Battle *b)
{
    if (g_nbat == MAX_BAT) { memmove(g_bat, g_bat + 1, sizeof g_bat[0] * (MAX_BAT - 1)); g_nbat--; }
    g_bat[g_nbat++] = *b;
}
static void fall_push(const Fallen *f)
{
    if (g_nfall == MAX_FALL) { memmove(g_fall, g_fall + 1, sizeof g_fall[0] * (MAX_FALL - 1)); g_nfall--; }
    g_fall[g_nfall++] = *f;
}
/* 0.51: what a battle was, by the ground: a victory that takes some was an attack, a defeat that costs some a defence. For the battles written up
   to 0.50: they had it the wrong way round (observe_core), 17 of 17 in the records of Dec 22 2026 */
static char kind_by_ground(const Battle *b)
{
    if (b->won < 0 || (b->ground0 <= 0 && b->ground1 <= 0)) return 0;
    return b->won ? (b->ground1 > b->ground0 ? 'a' : 'd') : b->ground1 < b->ground0 ? 'd' : 'a';
}
/* the campaign's record: battles, the fallen and the army as last seen; an unreadable line is skipped.
   0 = the file is there but can not be read now (0.51: it was taken for a new campaign, and the next write took all of it away) */
static int g_rdOf;                                                        /* 0.51: the battle whose army had not been seen yet when the record was written, 0 = none (pend_line) */
static void pend_line(const char *line);
static void pend_save(FILE *f, const char *campaign);
static int g_recOld;                                                      /* 0.50: the record was written by 0.45 to 0.49 (cards_fix) */
static int store_load(const char *campaign)
{
    char line[512]; int ver = 0, major = 0;
    g_nbat = g_nfall = g_recOld = g_rdOf = 0; memset(&g_last, 0, sizeof g_last);
    FILE *f = uh_store_open(g_storeDir, campaign);
    if (!f) return !uh_store_there(g_storeDir, campaign);
    while (fgets(line, sizeof line, f)) {
        Battle b; Fallen fl; Snap sn; char wtok[WORLD_MAX_];
        memset(&b, 0, sizeof b); memset(&fl, 0, sizeof fl); memset(&sn, 0, sizeof sn); wtok[0] = 0; b.fm = b.fv = b.fe = -1;
        if (line[0] == 'v' && sscanf(line, "v\t%*d\t" UH_NAME " %d.%d", &major, &ver) == 2) { if (major) ver = 1000; g_recOld = ver >= 45 && ver <= 49; }
        else if (line[0] == 'o' && line[1] == '\t') g_recOld = 1;          /* 0.51 */
        else if (line[0] == 's' && sscanf(line, "s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d", &sn.games, &sn.won, &sn.men, &sn.veh, &sn.ground, &sn.points, &sn.kinf, &sn.kveh) == 8) {
            sn.valid = 1; strncpy(sn.name, campaign, sizeof sn.name - 1); g_last = sn;
        } else if (line[0] == 'b' && sscanf(line, "b\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%lld\t%d\t%c\t%95s\t%47s\t%d\t%d\t%d\t%c", &b.n, &b.won, &b.check, &b.men0, &b.men1, &b.veh0,
                   &b.veh1, &b.kinf, &b.kveh, &b.ground0, &b.ground1, &b.at, &b.bestCost, &b.bestType, b.bestName, wtok, &b.fm, &b.fv, &b.fe, &b.kind) >= 15) {
            if (b.kind != 'a' && b.kind != 'd') b.kind = 0;                /* lines up to 0.22 end after the losses */
            if (ver < 51) b.kind = kind_by_ground(&b);                    /* 0.51 */
            world_untok(wtok, b.world);                                   /* lines up to 0.9 end after the best kill, up to 0.15 after the world */
            if (b.fm < 0 || b.fv < 0 || b.fe < 0) b.fm = b.fv = b.fe = -1;
            bat_push(&b);
        } else if (line[0] == 'f') {                                      /* 0.5 lines end after the killer */
            char ptok[PNAME_MAX_]; ptok[0] = 0;                           /* lines up to 0.18 end after the portrait */
            strcpy(fl.squad, "-"); strcpy(fl.pic, "-");
            if (sscanf(line, "f\t%d\t%c\t%95s\t%d\t%d\t%c\t%95s\t%95s\t%63s\t%63s\t%x", &fl.n, &fl.type, fl.name, &fl.kills, &fl.battles, &fl.ktype, fl.killer, fl.squad, fl.pic, ptok, &fl.mid) >= 7) {
                if (fl.type == 'h') fl.mid = 0;
                pname_untok(ptok, fl.pname);
                fall_push(&fl);
            }
        } else pend_line(line);
    }
    int bad = ferror(f);
    fclose(f);
    if (bad) { g_nbat = g_nfall = g_recOld = g_rdOf = 0; memset(&g_last, 0, sizeof g_last); }
    return !bad;
}
static int store_save(const char *campaign)
{
    char path[MAX_PATH + 80], tmp[MAX_PATH + 88], a[NAME_MAX_], b2[NAME_MAX_], c3[NAME_MAX_], d4[64], w5[WORLD_MAX_];
    CreateDirectoryA(g_storeDir, NULL);
    store_path(campaign, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "v\t1\t" UH_NAME " %s battle record: s = the army as last seen, b = a battle, f = a man or vehicle lost\n", UH_VERSION);
    if (g_recOld) fputs("o\tthe fallen are from an older version and still to be looked at\n", f);   /* 0.51: cards_fix is still to come */
    fprintf(f, "s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", g_last.games, g_last.won, g_last.men, g_last.veh, g_last.ground, g_last.points, g_last.kinf, g_last.kveh);
    for (int i = 0; i < g_nbat; i++) {
        const Battle *b = &g_bat[i];
        tok_name(b->bestName, a); world_tok(b->world, w5);
        fprintf(f, "b\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%lld\t%d\t%c\t%s\t%s", b->n, b->won, b->check, b->men0, b->men1, b->veh0, b->veh1, b->kinf, b->kveh,
                b->ground0, b->ground1, b->at, b->bestCost, (b->bestType == 'h' || b->bestType == 'v') ? b->bestType : '-', a, w5);
        int counted = b->fm >= 0 && b->fv >= 0 && b->fe >= 0;
        if (counted || b->kind) fprintf(f, "\t%d\t%d\t%d", counted ? b->fm : -1, counted ? b->fv : -1, counted ? b->fe : -1);
        if (b->kind) fprintf(f, "\t%c", b->kind);
        fputc('\n', f);
    }
    for (int i = 0; i < g_nfall; i++) {
        const Fallen *fl = &g_fall[i];
        tok_name(fl->name, a); tok_name(fl->killer, b2); tok_name(fl->squad, c3); tok_cap(fl->pic, d4, sizeof d4);
        char p6[PNAME_MAX_]; pname_tok(fl->pname, p6);
        fprintf(f, "f\t%d\t%c\t%s\t%d\t%d\t%c\t%s\t%s\t%s\t%s", fl->n, (fl->type == 'v' || fl->type == 'e') ? fl->type : 'h', a, fl->kills, fl->battles,
                (fl->ktype == 'h' || fl->ktype == 'v') ? fl->ktype : '-', b2, c3, d4, p6);
        if (fl->mid) fprintf(f, "\t%x", fl->mid);                        /* 0.21: only while the hull check is still to come */
        fputc('\n', f);
    }
    pend_save(f, campaign);
    return uh_store_close(f, tmp, path);
}

/* kill hook side. 0.15: what it collects belongs to the campaign open when the battle began; data left from another one is dropped here,
   not when the page looks at a campaign (that look threw a whole battle's losses away: the page comes back from a battle with an
   empty session first). 0.51: and to the battle after so many */
static void acc_begin(void)                                               /* g_accLock held */
{
    if (g_acc.calls && g_acc.games == g_last.games && !strcmp(g_acc.owner, g_storeName)) return;
    memset(&g_acc, 0, sizeof g_acc);
    memcpy(g_acc.owner, g_storeName, sizeof g_acc.owner); g_acc.games = g_last.games;
}
static void acc_kill(char type, int cost, const char *name)
{
    EnterCriticalSection(&g_accLock);
    acc_begin();
    g_acc.calls++;
    if (type == 'v') g_acc.kveh++; else if (type == 'h') g_acc.kinf++;
    if (cost > g_acc.bestCost) { g_acc.bestCost = cost; g_acc.bestType = type; strncpy(g_acc.bestName, name, NAME_MAX_ - 1); g_acc.bestName[NAME_MAX_ - 1] = 0; }
    LeaveCriticalSection(&g_accLock);
}
/* 0.51: a look at the army in the battle: under which id everybody is there (a place that is empty once stays empty: the engine empties a
   place as the unit is deleted: nobody comes home there, and somebody else can have the id one day), and who went over to the enemy. side: 0 = the player's, 1 = went over, 2 = nobody can say (he is
   dead, or not there): as it was ; 0.52, when the owners are known (side_by_owner): 3 = a vehicle of the player's with the possessed tag, 4 = one with it that is the enemy's, 5 = the same, and it had
   the tag before the battle. The tag stays for good, so it can be from an earlier time, and then it is not enough: it turned if a man of the army turned in it, else the enemy has boarded it.
   hull = the place of the vehicle where the man of this place sits and has turned, -1 = none, NULL = the owners are not known.
   Another number of squads or places: the battle is over (the homecoming gives a captured vehicle a squad of its own), nothing changes any more */
static void acc_look(int nsq, int npl, const uint32_t *id, const char *side, const short *hull, uint32_t now)
{
    EnterCriticalSection(&g_accLock);
    acc_begin();
    g_acc.calls++;
    if (!g_acc.nsq) { g_acc.nsq = nsq; g_acc.npl = npl; memset(g_acc.off, 0, sizeof g_acc.off); memset(g_acc.bid, 0xFF, sizeof g_acc.bid); }
    if (g_acc.nsq == nsq && g_acc.npl == npl) {
        for (int i = 0; i < npl; i++) { if (side[i] < 2) g_acc.off[i] = side[i]; if (g_acc.bid[i] == NOBODY) g_acc.bid[i] = id[i]; else if (id[i] == NOBODY) g_acc.bid[i] = EMPTIED; }
        for (int i = 0; i < npl; i++) if (hull && hull[i] >= 0) {         /* 0.52 */
            char *m = &g_acc.mark[i];
            if (side[hull[i]] != 3) { if (*m != 2) g_acc.via[hull[i]] = 1; }
            else if (!*m) { *m = 1; g_acc.seen[i] = now; } else if (now - g_acc.seen[i] >= 1000) *m = 2;       /* the vehicle was taken back, he is dead in it: he says nothing more */
        }
        for (int i = 0; i < npl; i++) {
            char *m = &g_acc.mark[i];
            if (side[i] == 0) g_acc.via[i] = *m = 0;
            else if (side[i] == 3) { g_acc.off[i] = g_acc.via[i] = 0; if (!*m) { *m = 1; g_acc.seen[i] = now; } else if (now - g_acc.seen[i] >= 1000) *m = 2; }
            else if (side[i] > 3) g_acc.off[i] = g_acc.via[i] || (side[i] == 4 && *m != 2);
        }
    }
    LeaveCriticalSection(&g_accLock);
}
static void acc_over(const Seat *s, const char *name)
{
    EnterCriticalSection(&g_accLock);
    if (s->nsq && s->nsq == g_acc.nsq && s->no < g_acc.npl) g_acc.off[s->no] = 1;      /* his card goes with that when the battle is written (observe_core) */
    for (int i = g_acc.nf - 1; i >= 0 && !s->nsq && s->id; i--) {         /* a captured vehicle has no place: by its id */
        Fallen *f = &g_acc.f[i];
        if (f->seat.nsq || f->seat.id != s->id || strcmp(f->name, name)) continue;
        if (f->type == 'v') g_acc.lv--; else if (f->type == 'e') g_acc.le--; else g_acc.lm--;
        memmove(f, f + 1, sizeof *f * (size_t)(--g_acc.nf - i));
    }
    LeaveCriticalSection(&g_accLock);
}
static int acc_is_over(const Seat *s)                                     /* 0.52: as the last look has it */
{
    EnterCriticalSection(&g_accLock);
    int r = s->nsq && s->nsq == g_acc.nsq && s->no < g_acc.npl && g_acc.off[s->no];
    LeaveCriticalSection(&g_accLock);
    return r;
}
static int acc_done(int no, int set)                                      /* 0.52: this vehicle needs no card: it has one, went over, is a call-in */
{
    EnterCriticalSection(&g_accLock);
    int r = no >= g_acc.npl || g_acc.done[no] || g_acc.off[no];
    if (set && no < g_acc.npl) g_acc.done[no] = 1;
    LeaveCriticalSection(&g_accLock);
    return r;
}
static void acc_seen(void) { EnterCriticalSection(&g_accLock); acc_begin(); g_acc.calls++; LeaveCriticalSection(&g_accLock); }
static void acc_fallen_n(char type, const char *name, int kills, int battles, char ktype, const char *killer, const char *squad, const char *pic, const char *pname, uint32_t mid, const Seat *seat)
{
    EnterCriticalSection(&g_accLock);
    acc_begin();
    g_acc.calls++;
    if (type == 'h') mid = 0;
    static const Seat none;
    if (!seat) seat = &none;
    if (seat->nsq && g_acc.nsq && seat->nsq != g_acc.nsq) { LeaveCriticalSection(&g_accLock); return; }     /* 0.51: the battle is over (acc_look): he is home already */
    if (seat->nsq && seat->no < g_acc.npl) { g_acc.off[seat->no] = 0; g_acc.done[seat->no] = 1; }      /* 0.51: he is a loss, so he is the player's */
    /* 0.21: one hull is one loss, however often it is killed in a battle ; 0.51: by the last one, as with the men ; the same one = the same place and id,
       in no squad the same id and breed: a captured one can have the id of a wreck that is gone (after 60000 steps of the simulation, some 20 minutes,
       the engine gives it again) */
    for (int i = 0; mid && i < g_acc.nf; i++)
        if (g_acc.f[i].mid == mid && !g_acc.f[i].seat.nsq == !seat->nsq && g_acc.f[i].seat.sq == seat->sq && g_acc.f[i].seat.pl == seat->pl && (seat->nsq || !strcmp(g_acc.f[i].name, name))) {
            Fallen *f = &g_acc.f[i];
            if (ktype != '-') { f->kills = kills; f->ktype = ktype; memset(f->killer, 0, sizeof f->killer); strncpy(f->killer, killer, NAME_MAX_ - 1); }      /* 0.52: a loss without a killer says nothing new */
            LeaveCriticalSection(&g_accLock);
            return;
        }
    if (type == 'v') g_acc.lv++; else if (type == 'e') g_acc.le++; else g_acc.lm++;                         /* 0.16: counted past the cap of the cards */
    if (g_acc.nf < ACC_FALL) {
        Fallen *f = &g_acc.f[g_acc.nf++];
        memset(f, 0, sizeof *f);
        f->type = type; f->kills = kills; f->battles = battles; f->ktype = ktype;
        strncpy(f->name, name, NAME_MAX_ - 1); strncpy(f->killer, killer, NAME_MAX_ - 1);
        strncpy(f->squad, squad, NAME_MAX_ - 1); strncpy(f->pic, pic, sizeof f->pic - 1); strncpy(f->pname, pname, sizeof f->pname - 1);
        f->mid = mid; f->seat = *seat;                                    /* 0.51 */
    }
    LeaveCriticalSection(&g_accLock);
}
static void acc_fallen(char type, const char *name, int kills, int battles, char ktype, const char *killer, const char *squad, const char *pic)
{
    acc_fallen_n(type, name, kills, battles, ktype, killer, squad, pic, "", 0, NULL);
}

/* the page side: compares the army / campaign now with the last look. Returns 0 = nothing new, 1 = the record changed,
   3 = a battle was added, 4 = kill hook data of a battle left without a result was dropped (page bound again, same battle count).
   atBind: the page was just (re)bound. */
static int g_nOff, g_nBid; static char g_off[PLC_MAX]; static uint32_t g_bid[PLC_MAX];   /* 0.51: Acc's nsq, npl, off and bid of the last battle, for the army check */
static int acc_drop(const char *campaign)                                 /* 1 = there was something of this campaign */
{
    int any;
    EnterCriticalSection(&g_accLock);
    any = g_acc.calls && !strcmp(g_acc.owner, campaign);
    if (any) memset(&g_acc, 0, sizeof g_acc);
    LeaveCriticalSection(&g_accLock);
    return any;
}
static Acc g_hAcc;                                                        /* the kill log of the battle that came back while the record could not be read: the next battle empties g_acc */
static int observe_core(const Snap *cur, long long now, int atBind)
{
    int ch = 0;
    if (!g_last.valid) ch = 1;                                            /* first look at this campaign: the baseline */
    else if (cur->games < g_last.games) {                                 /* an older save or a restart under the same name */
        int k = 0;
        for (int i = 0; i < g_nbat; i++) if (g_bat[i].n <= cur->games) g_bat[k++] = g_bat[i];
        g_nbat = k; k = 0;
        for (int i = 0; i < g_nfall; i++) if (g_fall[i].n <= cur->games) g_fall[k++] = g_fall[i];
        g_nfall = k; ch = acc_drop(cur->name) ? 5 : 1;                    /* 0.51: a battle that was left before it: its dead were on the next one's list */
    } else if (cur->games > g_last.games) {
        static Acc a;                                                     /* page side only (one thread) */
        if (g_hAcc.calls && g_hAcc.games == cur->games - 1 && !strcmp(g_hAcc.owner, cur->name)) { a = g_hAcc; g_hAcc.calls = 0; acc_drop(cur->name); }
        else { EnterCriticalSection(&g_accLock); a = g_acc; memset(&g_acc, 0, sizeof g_acc); LeaveCriticalSection(&g_accLock); }
        if (strcmp(a.owner, cur->name) || a.games != cur->games - 1) memset(&a, 0, sizeof a);          /* 0.15: collected in another campaign ; 0.51: in another battle */
        g_nOff = a.nsq; memcpy(g_off, a.off, sizeof g_off); g_nBid = a.npl; memcpy(g_bid, a.bid, sizeof g_bid);
        Battle b; memset(&b, 0, sizeof b);
        int gap = cur->games - g_last.games, w = cur->won - g_last.won;   /* 0.51: the record can be battles behind (the saves are in the Steam cloud, it is on this PC) */
        b.n = cur->games; b.won = w <= 0 ? 0 : w >= gap ? 1 : -1; b.at = now;     /* -1 = some of them won, some lost: not known */
        b.men0 = g_last.men; b.men1 = cur->men; b.veh0 = g_last.veh; b.veh1 = cur->veh; b.ground0 = g_last.ground; b.ground1 = cur->ground;
        b.check = a.calls ? 2 : 4;                                        /* 2 = seen live by the kill hook, 4 = worked out from the counters */
        b.kinf = a.calls ? a.kinf : (cur->kinf > g_last.kinf ? cur->kinf - g_last.kinf : 0);
        b.kveh = a.calls ? a.kveh : (cur->kveh > g_last.kveh ? cur->kveh - g_last.kveh : 0);
        b.bestCost = a.bestCost; b.bestType = a.bestType; memcpy(b.bestName, a.bestName, NAME_MAX_);
        b.fm = a.lm; b.fv = a.lv; b.fe = a.le;                                         /* who was seen to be lost ; the army check comes after it */
        /* 0.51: as a battle ends the engine counts it and turns the flag round (exe+0xF87C1): what the page reads now is the next one's */
        b.kind = cur->kind == 'a' ? 'd' : cur->kind == 'd' ? 'a' : kind_by_ground(&b);
        for (int i = 0; i < a.nf; i++) {
            Fallen *f = &a.f[i];
            if (f->seat.nsq && f->seat.nsq == a.nsq && f->seat.no < a.npl && a.off[f->seat.no]) {     /* 0.51: he went down, was up again and then went over to the enemy: a loss after that takes the mark off */
                if (f->type == 'v') b.fv--; else if (f->type == 'e') b.fe--; else b.fm--;
                continue;
            }
            f->n = b.n; fall_push(f);
        }
        bat_push(&b);
        ch = 3;
    } else if (atBind && acc_drop(cur->name)) ch = 4;
    if (!(ch & 1) && (cur->won != g_last.won || cur->men != g_last.men || cur->veh != g_last.veh || cur->ground != g_last.ground || cur->points != g_last.points ||
                      cur->kinf != g_last.kinf || cur->kveh != g_last.kveh)) ch |= 1;
    g_last = *cur; g_last.valid = 1;
    return ch;
}
/* 0.16 (Alex, Dec 10 2026): a loss is a death seen in the battle. A unit the army no longer has and nobody saw die was deleted
   by script (a call-in used up, an aircraft back at base) and is no loss: the army's size before / after is not compared any more
   (it also read wrong: the game refills the army on the way back). 0.45: men who are gone are lost (army check) ; 0.52: a vehicle needs
   no killer, only the game's word that it is lost. Battles written before 0.16 count their f lines. */
static void lost_in(const Battle *b, int *men, int *veh, int *emp)
{
    if (b->fm >= 0 && b->fv >= 0 && b->fe >= 0) { *men = b->fm; *veh = b->fv; *emp = b->fe; return; }
    *men = *veh = *emp = 0;
    for (int k = 0; k < g_nfall; k++) if (g_fall[k].n == b->n) { if (g_fall[k].type == 'v') (*veh)++; else if (g_fall[k].type == 'e') (*emp)++; else (*men)++; }
}
static int lost_men(const Battle *b) { int m, v, e; lost_in(b, &m, &v, &e); return m; }
static int lost_veh(const Battle *b) { int m, v, e; lost_in(b, &m, &v, &e); return v; }
static int lost_emp(const Battle *b) { int m, v, e; lost_in(b, &m, &v, &e); return e; }
static void lost_total(int *men, int *veh, int *emp)
{
    *men = *veh = *emp = 0;
    for (int i = 0; i < g_nbat; i++) { int m, v, e; lost_in(&g_bat[i], &m, &v, &e); *men += m; *veh += v; *emp += e; }
}

/* 0.45 (Alex, Dec 19 2026: "IF THEY DIED, THEY GO ON"): a man who was in the army before a battle and is not in it after it is lost,
   also when the kill hook did not see him die (fire, the world and the own side give no kill credit; left behind in a retreat). Men only:
   a vehicle needs the game's word that it is lost (0.52, before that a kill), and its hull must be gone (0.21). Seen Dec 19 2026: a Terminator Apothecary, a Tactical Terminator and a
   Stormtrooper (world burn) died, the kill log held none.
   0.51: who is gone is read off the places. The engine keeps the order of the squads and every unit's place in its squad: the place of a dead
   man is empty, a squad lost as a whole is not in the list, captured vehicles come at the end (exe+0x106B60, 0x107690, 0x108FB0 ; the same in
   the saves of 5 battles, Dec 22 2026). Ids and names do not tell who somebody is (0.45 to 0.49 went by the id, 0.50 by the name): when a battle
   starts, a unit whose id the map has already gets another one, often one that somebody else had on the page (22 of 116 there, 2 of the 13 vehicles),
   and a man another name if one of his nation there has it ; and the new men of RESUPPLY often get the ids and names of the dead. On the way home
   nobody's id changes (109 of 109): so the kill log notes the ids of all places in the battle, and the place of everybody who goes down, and the
   army is read the moment the engine has loaded it, before any click (hk_view_event). */
#define PRE_MAX 1024
typedef struct { uint32_t id; int kills, battles, sq; char name[NAME_MAX_], squad[NAME_MAX_], pic[64], pname[PNAME_MAX_]; } PreMan;   /* sq = his squad's number in the list */
typedef struct { uint32_t id; int battles; short man; char kind, off; } Plc;   /* a place in a squad: NOBODY = empty ; man = his number in the list of men, -1 = none the check knows ; kind 'h' a man, 'v' anything else, 0 = the unit is not there ; off = it, or he, has a mark of possession */
typedef struct { char unit[NAME_MAX_]; int p0, np; } Sqd;                 /* the unit set entry's own name ; its places in the list of places */
typedef struct { int men, sq, pl; PreMan m[PRE_MAX]; Sqd s[SQD_MAX]; Plc p[PLC_MAX]; } Army;
static Army g_pre, g_aft;                                                 /* before the battle ; as it came back */
static int g_preGames = -1; static char g_preCamp[UH_CAMP_MAX];
static int not_lost(const char *name) { return in_list(cfg_notlost, name); }

/* how much says that squad j of the army now is squad i of before, place by place, for everybody who is there now. The id of the battle is as good as
   proof, both ways (after RESUPPLY only for somebody with a battle more) ; without it (no kill in the battle: nobody looked) it is the odds: the
   page's id is kept by 8 of 10, a name by 19 of 20. In a place that was emptied in the battle nobody can be.
   card = the number + 1 of a place's card in the kill log, 0 = none ; it has the id of the battle, too.
   SQ_BAD = it can not be: another kind, a man of another breed in a man's place. Much less for somebody in an empty place or a battle count that
   does not go on (only when no new men can be there: !refill): a hull without a crew never outweighs that, so it is a captured one */
#define SQ_BAD (-32000)
#define SQ_ODD 10000
static int has_men(const Army *n, int j) { int r = 0; for (int k = 0; k < n->s[j].np; k++) r |= n->p[n->s[j].p0 + k].kind == 'h'; return r; }
static int sq_proof(const Army *a, int i, const Army *n, int j, int refill, const short *card)
{
    const Sqd *s = &a->s[i], *t = &n->s[j]; int r = 0, odd = 0, ids = g_nOff == a->sq && g_nBid == a->pl;
    if (s->np != t->np || strcmp(s->unit, t->unit)) return SQ_BAD;
    for (int k = 0; k < s->np; k++) {
        const Plc *p = &a->p[s->p0 + k], *q = &n->p[t->p0 + k]; int d = card[s->p0 + k];
        if (q->id == NOBODY) continue;
        if (p->id == NOBODY) { odd |= !refill; continue; }
        if (p->kind && q->kind && p->kind != q->kind) return SQ_BAD;
        uint32_t bid = refill && q->battles != p->battles + 1 ? NOBODY : ids && g_bid[s->p0 + k] != NOBODY ? g_bid[s->p0 + k] : d ? g_fall[d - 1].seat.id : NOBODY;
        r += bid != NOBODY ? (bid == q->id ? 60 : -60) : p->id == q->id ? 9 : -5;
        odd |= !refill && q->kind && (q->battles < p->battles || q->battles > p->battles + 1);
        if (p->man < 0 || q->man < 0) continue;
        const PreMan *x = &a->m[p->man], *y = &n->m[q->man];
        if (strcmp(x->name, y->name)) return SQ_BAD;
        if (x->pname[0] && y->pname[0]) r += !strcmp(x->pname, y->pname) ? 11 : -10;
    }
    return (r > 5000 ? 5000 : r < -5000 ? -5000 : r) - (odd ? SQ_ODD : 0);
}
/* to[i] = the squad of now that squad i of before is (-1 = lost as a whole), of[j] the other way round (-1 = new). The order is kept, so of all ways
   to pair the two lists in order it is the one with the most squads with men that have a partner (nobody else can have men), and of these the
   one for which most says ; a hull without a crew is more likely one of before than a captured one (SQ_HULL). v[i][j] = the best for the squads
   from i and from j on */
#define SQ_HULL 14
static void sq_match(const Army *a, const Army *n, int refill, const short *card, short *to, short *of)
{
    static short pf[SQD_MAX][SQD_MAX]; static unsigned char way[SQD_MAX][SQD_MAX]; static long long v[2][SQD_MAX + 1]; static char men[SQD_MAX];
    for (int i = 0; i < a->sq; i++) to[i] = -1;
    for (int j = 0; j < n->sq; j++) { of[j] = -1; men[j] = (char)has_men(n, j); }
    memset(v, 0, sizeof v);
    for (int i = a->sq - 1; i >= 0; i--) {
        long long *w = v[i & 1], *u = v[~i & 1];
        for (int j = n->sq - 1; j >= 0; j--) {
            int p = pf[i][j] = (short)sq_proof(a, i, n, j, refill, card);
            w[j] = u[j]; way[i][j] = 1;
            if (w[j + 1] > w[j]) { w[j] = w[j + 1]; way[i][j] = 2; }
            long long m = u[j + 1] + (men[j] ? 1LL << 42 : SQ_HULL) + p;
            if (p != SQ_BAD && m >= w[j]) { w[j] = m; way[i][j] = 0; }
        }
    }
    for (int i = 0, j = 0; i < a->sq && j < n->sq; ) {
        if (!way[i][j]) { to[i] = (short)j; of[j] = (short)i; }
        int k = way[i][j]; i += k != 2; j += k != 1;
    }
    for (int j = 0; j < n->sq; j++) {                                     /* men who are known, but not where the order has them: not seen so far */
        int hit = -1;
        for (int i = 0; men[j] && of[j] < 0 && i < a->sq; i++) if (to[i] < 0 && pf[i][j] > 8 && (hit < 0 || pf[i][j] > pf[hit][j])) hit = i;
        if (hit >= 0) { to[hit] = (short)j; of[j] = (short)hit; }
    }
}
/* the place in the army of before that the kill log noted for this card, -1 = not known */
static int seat_of(const Army *a, const Fallen *f)
{
    if (!f->seat.nsq || f->seat.nsq != a->sq || f->seat.sq >= a->sq || f->seat.pl >= a->s[f->seat.sq].np) return -1;
    int k = a->s[f->seat.sq].p0 + f->seat.pl; const Plc *p = &a->p[k];
    if (p->id == NOBODY || p->kind != (f->type == 'h' ? 'h' : 'v')) return -1;
    return p->man >= 0 && strcmp(a->m[p->man].name, f->name) ? -1 : k;
}

/* the army before battle b (g_pre) against the army that came back (g_aft). Afterwards every man of before whose place is empty has one card,
   under the name he had in the army, and nobody else of the army has one: lost men the kill log does not hold get a card, cards of men who live
   (they went down and were bandaged) and second cards of one man go (*back). Cards of men who were in no squad (call-ins) stay. Who went over to the
   enemy (g_off) is no loss. A lost vehicle's member id becomes the one its place has now (hulls_core).
   refill = the army was not read as it was loaded, new men may stand in the places of the dead: a battle count never falls, and in a squad that
   was in the battle everybody who lives has one more. *byname = cards without a place, matched by the name.
   Returns the cards added; -1 = this is not the army of before: nothing changed */
static int g_idSame, g_idOther, g_over;                                   /* 0.51: for the log: who came home under his id of the battle, and who under another one or to an emptied place (nobody, by all that is known) ; who went over to the enemy and did not come home */
static int army_lost_core(Battle *b, int refill, int *back, int *byname)
{
    static short to[SQD_MAX], of[SQD_MAX], his[PRE_MAX], card[MAX_FALL]; static int now[PRE_MAX]; static uint32_t at[PLC_MAX]; static unsigned char gone[MAX_FALL], had[PLC_MAX]; static short dead[PLC_MAX];
    const Army *a = &g_pre, *n = &g_aft; const int marks = g_nOff == a->sq && g_nBid == a->pl;
    int nc = 0, known = 0, strange = 0, added = 0, cards = 0, m = 0;
    *back = *byname = 0;
    memset(dead, 0, sizeof dead);                                         /* the places the kill log has a card for */
    for (int k = 0; k < g_nfall; k++) if (g_fall[k].n == b->n) { int st = seat_of(a, &g_fall[k]); if (st >= 0) dead[st] = (short)(k + 1); }
    sq_match(a, n, refill, dead, to, of);
    for (int j = 0; j < n->sq; j++) {
        int men = 0;
        for (int k = 0; k < n->s[j].np; k++) men |= n->p[n->s[j].p0 + k].man >= 0;
        if (men) { if (of[j] >= 0) known++; else strange++; }
    }
    if (strange && !known) return -1;
    g_idSame = g_idOther = g_over = 0;
    for (int i = 0; i < a->sq && marks; i++) for (int k = 0; to[i] >= 0 && k < a->s[i].np; k++) {
        uint32_t x = g_bid[a->s[i].p0 + k], y = n->p[n->s[to[i]].p0 + k].id;
        if (x != NOBODY && y != NOBODY) { if (x == y) g_idSame++; else g_idOther++; }
    }
    for (int i = 0; i < a->sq; i++) {                                     /* at: the id at his place now, NOBODY = gone ; now: his number in the army now, -1 = there, his unit not, -2 = gone, -3 = went over to the enemy */
        const Sqd *s = &a->s[i]; const Plc *p = &a->p[s->p0], *q = to[i] >= 0 ? &n->p[n->s[to[i]].p0] : NULL; int fought = 0;
        for (int k = 0; q && refill && k < s->np; k++) fought |= dead[s->p0 + k] || (p[k].id != NOBODY && q[k].id != NOBODY && q[k].kind && q[k].battles == p[k].battles + 1);
        for (int k = 0; k < s->np; k++) {
            uint32_t id = q && p[k].id != NOBODY ? q[k].id : NOBODY;
            if (id != NOBODY && refill && q[k].kind && (q[k].battles < p[k].battles || (fought && q[k].battles != p[k].battles + 1))) id = NOBODY;
            at[s->p0 + k] = id;
            int over = id == NOBODY && p[k].id != NOBODY && marks && g_off[s->p0 + k];
            g_over += over;
            if (p[k].man >= 0) now[p[k].man] = over ? -3 : id == NOBODY ? -2 : q[k].man;
        }
    }
    memset(gone, 0, sizeof gone); memset(had, 0, sizeof had);
    for (int i = 0; i < a->men; i++) his[i] = -1;
    for (int k = 0; k < g_nfall; k++) {
        if (g_fall[k].n != b->n) continue;
        if (g_fall[k].type == 'h') { card[nc++] = (short)k; continue; }
        int st = g_fall[k].mid ? seat_of(a, &g_fall[k]) : -1;
        if (st >= 0) g_fall[k].mid = at[st];
    }
    int over = b->fm - nc;                                                /* the kill log counts past the cap of its cards */
    for (int c = nc - 1; c >= 0; c--) {                                   /* whose card is it? By the place: he lives, or he went down before and this is not his last card - or it is his */
        int st = seat_of(a, &g_fall[card[c]]);
        if (st < 0) { *byname += strcmp(g_fall[card[c]].squad, "-") != 0; continue; }
        if (at[st] != NOBODY || had[st]) gone[card[c]] = 1;
        else if (a->p[st].man >= 0) his[a->p[st].man] = card[c];
        had[st] = 1; card[c] = -1;
    }
    /* without a place: 0 a second card of one man (his name and his id), 1 a dead man's name and squad, 2 the name of a man who
       was in the battle and lives, 3 a dead man's name, 4 his breed, squad and battles, 5 breed and squad, 6 breed and battles, 7 his breed */
    for (int step = 0; step < 8; step++)
        for (int c = 0; c < nc; c++) {
            if (card[c] < 0) continue;
            const Fallen *f = &g_fall[card[c]]; int hit = -1, off = 0, in = strcmp(f->squad, "-") != 0;
            if (step && !in) continue;                                    /* in no squad: a call-in */
            if (step == 0) {
                /* by the id if it is known: a body is deleted and its name is free again, the next man of a call-in gets it ; and a man without a name
                   (his nation's list was used up) went down twice as well. Terminators and daemons go down once */
                for (int d = c + 1; d < nc && (f->pname[0] || (f->seat.id && !is_asman(f->name))) && !off; d++) {
                    const Fallen *g = card[d] >= 0 ? &g_fall[card[d]] : NULL;
                    off = g && !strcmp(f->pname, g->pname) && !strcmp(f->name, g->name) && in == (strcmp(g->squad, "-") != 0)
                       && ((f->pname[0] && (!f->seat.id || !g->seat.id)) || f->seat.id == g->seat.id);
                }
            } else for (int i = 0; i < a->men && hit < 0 && !off; i++) {
                const PreMan *p = &a->m[i];
                if (strcmp(p->name, f->name)) continue;
                if (step == 2) { off = in && now[i] >= 0 && f->pname[0] && !strcmp(f->pname, n->m[now[i]].pname) && n->m[now[i]].battles != p->battles; continue; }
                if (now[i] != -2 || his[i] >= 0) continue;
                int nm = f->pname[0] && !strcmp(f->pname, p->pname), sq = in && !strcmp(f->squad, p->squad), bt = in && f->battles == p->battles;
                if (step == 1 ? nm && sq : step == 3 ? nm : step == 4 ? sq && bt : step == 5 ? sq : step == 6 ? bt : in) hit = i;
            }
            if (off) gone[card[c]] = 1;
            if (hit >= 0) his[hit] = card[c];
            if (off || hit >= 0) card[c] = -1;
        }
    for (int c = 0; c < nc; c++)                                          /* nobody of the army is missing for it: he lives */
        if (card[c] >= 0 && strcmp(g_fall[card[c]].squad, "-") && !not_lost(g_fall[card[c]].name) && !is_spawner(g_fall[card[c]].name)) gone[card[c]] = 1;
    for (int i = 0; i < a->men; i++)
        if (his[i] >= 0) {
            if (a->m[i].pname[0]) memcpy(g_fall[his[i]].pname, a->m[i].pname, PNAME_MAX_);
            if (strcmp(a->m[i].squad, "-")) memcpy(g_fall[his[i]].squad, a->m[i].squad, NAME_MAX_);
        }
    for (int k = 0; k < g_nfall; k++) {
        const Fallen *f = &g_fall[k];
        if (gone[k]) {
            VLOG(200, "record: battle %d: man %s \"%s\" (squad %s) went down but lives, or is on the list twice - card taken off", b->n, f->name, f->pname, f->squad);
            (*back)++;
            continue;
        }
        cards += f->n == b->n && f->type == 'h';
        if (k != m) g_fall[m] = *f;
        m++;
    }
    g_nfall = m;
    for (int i = 0; i < a->men; i++) {
        const PreMan *p = &a->m[i];
        if (now[i] != -2 || his[i] >= 0) continue;
        Fallen fl; memset(&fl, 0, sizeof fl);
        fl.n = b->n; fl.type = 'h'; fl.kills = p->kills; fl.battles = p->battles; fl.ktype = '-'; strcpy(fl.killer, "-");
        memcpy(fl.name, p->name, NAME_MAX_); memcpy(fl.squad, p->squad, NAME_MAX_); memcpy(fl.pic, p->pic, sizeof fl.pic); memcpy(fl.pname, p->pname, PNAME_MAX_);
        fall_push(&fl); added++;
    }
    if (b->fm >= 0) b->fm = cards + added + (over > added ? over - added : 0);
    return added;
}
/* 0.50: records written by 0.45 to 0.49 can hold living men and dead ones twice (see above). Once per such record: the army check's cards
   (no killer) go if the man has a card with a killer from the same battle, or if a man of his name in the army now, or one who died later, has been
   in more battles than were fought since: he was there, so he lived (0.51: a new man of his name can not have so many) */
static int cards_fix(const PreMan *now, int nnow)
{
    int n = 0, out = 0;
    for (int k = 0; k < g_nfall; k++) {
        Fallen f = g_fall[k]; int bad = 0;
        if (f.type == 'h' && f.ktype == '-' && f.pname[0]) {
            for (int i = 0; i < nnow && !bad; i++)
                bad = !strcmp(f.name, now[i].name) && !strcmp(f.pname, now[i].pname) && now[i].battles > f.battles && now[i].battles > g_last.games - f.n;
            for (int i = 0; i < g_nfall && !bad; i++) {
                const Fallen *o = &g_fall[i];
                if (o->type != 'h' || strcmp(f.name, o->name) || strcmp(f.pname, o->pname)) continue;
                bad = o->n == f.n ? o->ktype != '-' : o->n > f.n && o->battles > f.battles && o->battles >= o->n - f.n;
            }
        }
        if (bad) {
            VLOG(200, "record: battle %d: man %s \"%s\" (squad %s) was put on the fallen by mistake - taken off", f.n, f.name, f.pname, f.squad);
            for (int i = 0; i < g_nbat; i++) if (g_bat[i].n == f.n && g_bat[i].fm > 0) g_bat[i].fm--;
            out++;
            continue;
        }
        g_fall[n++] = f;
    }
    g_nfall = n;
    return out;
}

/* 0.21 (Alex, Dec 11 2026): a vehicle or emplacement the kill log holds whose hull is still in the army after the battle is no loss
   ("be taken off until its actually gone"): the engine brings knocked-out hulls back, crewless and broken. Seen in a save: of 5 vehicles
   and a mortar killed in one battle, 4 hulls and the mortar were still in their squads, one squad was gone. A lost vehicle keeps its
   member id until the army has been looked at once after its battle; army = the member ids of the vehicles in it now. */
static int hull_pending(int games)
{
    for (int i = g_nfall - 1; i >= 0 && g_fall[i].n >= games; i--) if (g_fall[i].n == games && g_fall[i].mid) return 1;
    return 0;
}
static int hulls_core(int n, const uint32_t *army, int narmy)
{
    Battle *b = NULL;
    int k = 0, ch = 0, backV = 0, backE = 0, goneV = 0, goneE = 0;
    for (int i = 0; i < g_nbat; i++) if (g_bat[i].n == n) b = &g_bat[i];
    for (int i = 0; i < g_nfall; i++) {
        Fallen *f = &g_fall[i];
        if (f->n == n && f->mid) {
            int back = 0;
            for (int j = 0; j < narmy && !back; j++) back = army[j] == f->mid;
            ch = 1;
            if (back) {
                if (f->type == 'e') { backE++; if (b && b->fe > 0) b->fe--; } else { backV++; if (b && b->fv > 0) b->fv--; }
                logf_("record: battle %d: %s %s (squad %s, id 0x%x) is still in the army as a hull - taken off the fallen", n, f->type == 'e' ? "emplacement" : "vehicle", f->name, f->squad, f->mid);
                continue;
            }
            if (f->type == 'e') goneE++; else goneV++;
            f->mid = 0;
        }
        if (k != i) g_fall[k] = *f;
        k++;
    }
    g_nfall = k;
    if (ch) logf_("record: battle %d: hulls back in the army: %d vehicles, %d emplacements | gone for good: %d vehicles, %d emplacements", n, backV, backE, goneV, goneE);
    return ch;
}

/* 0.15: a battle's result comes back before the army does. Seen Dec 9 2026: the page read "battle 25 fought" while the army still read
   0 men and 0 vehicles, and the record took the whole army for lost. A new battle is written only when the army has read the same for
   SETTLE_MS with every listed member there; an army that stays empty or incomplete is believed after SETTLE_MAX_MS. 1 = write it now. */
#define SETTLE_MS     2000
#define SETTLE_MAX_MS 15000
typedef struct { Snap s; unsigned long long since, first; } Settle;
static int settle_step(Settle *st, const Snap *cur, unsigned long long now)
{
    int same = st->s.valid && st->s.games == cur->games && st->s.men == cur->men && st->s.veh == cur->veh && st->s.squads == cur->squads &&
               st->s.unres == cur->unres && st->s.kinf == cur->kinf && st->s.kveh == cur->kveh;
    if (!st->s.valid || st->s.games != cur->games) st->first = now;
    if (!same) { st->s = *cur; st->s.valid = 1; st->since = now; return 0; }
    if (now - st->since < SETTLE_MS) return 0;
    if ((cur->unres || !cur->squads) && now - st->first < SETTLE_MAX_MS) return 0;
    return 1;
}

/* 0.10: the world a battle was fought on. GEM CampaignLink 0.7+ names the campaign's worlds and keeps which one every
   battle was fought on; its export gives the name by the played-games count as the battle began (= battle number - 1).
   The name is copied into the record, so it stays when that dll's own store is lost. Without that dll, with an older
   one, or for a battle it has no record of (fought before CampaignLink 0.7), the World cell shows "-". */
typedef int (*ClBattleWorld)(const uint8_t *session, int game, char *out, int cap, int *won);
static ClBattleWorld g_clWorld;
static int g_clTried;
typedef int (*ClWorldName)(const uint8_t *session, const char *point, char *out, int cap);   /* 0.12: point NULL = the point chosen on the map */
static ClWorldName g_clName;
#ifdef UH_TEST
static int t_cl_world(const uint8_t *session, int game, char *out, int cap, int *won)
{
    (void)session; (void)won;
    if (game != 3) { out[0] = 0; return 0; }
    snprintf(out, (size_t)cap, "Saint Orla");
    return (int)strlen(out);
}
static int t_cl_shown(const char *name, char *out, int cap)     /* 0.33: CampaignLink's cl_world_shown */
{
    snprintf(out, (size_t)cap, "%s", !strcmp(name, "Saint Orla") ? "Sviataya Orla" : !strcmp(name, "Ferrox IX") ? "Ferrox Nine" : name);
    return (int)strlen(out);
}
#endif
/* names the battles of the record that have no world yet; returns how many got one */
static int worlds_fill(const uint8_t *ses)
{
    if (!g_clTried) {
        HMODULE m = GetModuleHandleA("gem_campaignlink.dll");
        g_clWorld = m ? (ClBattleWorld)(void *)GetProcAddress(m, "cl_battle_world") : NULL;
        g_clName = m ? (ClWorldName)(void *)GetProcAddress(m, "cl_world_name") : NULL;
        g_clTried = 1;
        logf_("worlds: %s", g_clWorld ? "GEM CampaignLink's cl_battle_world found - the battle log names the world of each battle"
                          : m ? "this GEM CampaignLink has no cl_battle_world (older than 0.7) - the World column stays empty"
                              : "GEM CampaignLink is not loaded - the World column stays empty");
    }
    int n = 0;
    if (!g_clWorld || !ses) return 0;
    for (int i = 0; i < g_nbat; i++) {
        char w[WORLD_MAX_];
        if (g_bat[i].world[0] || g_bat[i].n < 1) continue;
        w[0] = 0;
        if (g_clWorld(ses, g_bat[i].n - 1, w, (int)sizeof w, NULL) > 0 && w[0]) { w[WORLD_MAX_ - 1] = 0; strcpy(g_bat[i].world, w); n++; }
    }
    return n;
}

/* 0.15: the day the battle was fought as month.day.year of M42: "12.09.2026.M42" (Alex, Dec 9 2026; it was the Combat Monitor's
   "check number, year fraction, year" date before) */
static void battle_date(long long at, char *out, size_t cap)
{
    time_t t = (time_t)at; struct tm *tm = at > 0 ? localtime(&t) : NULL;
    if (!tm) { snprintf(out, cap, "-"); return; }
    snprintf(out, cap, "%02d.%02d.%04d.M42", tm->tm_mon + 1, tm->tm_mday, tm->tm_year + 1900);
}
/* the campaign's theatre of war, named from its name (the same name gives the same world) */
static void world_of(const char *campaign, char *world, size_t wcap, char *sector, size_t scap, char *grade, size_t gcap)
{
    static const char *a[] = { "Varn", "Kor", "Thess", "Hadr", "Mor", "Cael", "Drav", "Ost", "Vel", "Sarn", "Tyr", "Aqu", "Bren", "Ghal", "Nov", "Orr" };
    static const char *b[] = { "ax", "ion", "eth", "ara", "um", "is", "or", "ane" };
    static const char *o[] = { "Prime", "Secundus", "Tertius", "Quartus", "Quintus", "Minor", "Majoris", "IX" };
    static const char *c[] = { "Hive World", "Forge World", "Agri World", "Fortress World", "Mining World", "Feudal World", "Shrine World", "Civilised World" };
    static const char *se[] = { "Kallex Sector", "Orvane Reach", "Thelemar Sector", "Drusk Expanse", "Halcyr Sector", "Vostrane Marches", "Cinder Stars", "Morrow Gulf" };
    static const char *sg[] = { "Segmentum Obscurus", "Segmentum Pacificus", "Segmentum Tempestus", "Ultima Segmentum", "Segmentum Solar" };
    static const char *g[] = { "Exactis Prima", "Exactis Secundus", "Exactis Tertius", "Decuma Prima", "Decuma Tertius", "Solutio Extremis" };
    uint32_t h = 2166136261u;
    for (const char *p = campaign; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    h ^= h >> 15;
    snprintf(world, wcap, "%s%s %s, %s", a[h % 16], b[(h >> 4) % 8], o[(h >> 7) % 8], c[(h >> 10) % 8]);
    snprintf(sector, scap, "%s, %s", lore(se[(h >> 13) % 8]), lore(sg[(h >> 16) % 5]));     /* 0.32: lore() */
    snprintf(grade, gcap, "%s", g[(h >> 19) % 6]);
}

/* 0.12: the THEATRE box names a real world of the campaign (GEM CampaignLink 0.7+ names every map point's world; the
   point's "landscape" is its type) instead of one made up from the campaign's name. */
/* 0.32: a word of the language files (main_menu2/dynamic_campaign/<key>), else the English given */
#ifdef UH_TEST
static const char *const *t_loc;                        /* test: key, text, ..., NULL */
static const char *loc_word(const char *key, const char *fallback)
{
    for (const char *const *p = t_loc; p && *p; p += 2) if (!strcmp(p[0], key)) return p[1];
    return fallback;
}
#else
static const char *loc_or(const char *key, const char *fallback);
static const char *loc_word(const char *key, const char *fallback)
{
    char k[128];
    snprintf(k, sizeof k, "main_menu2/dynamic_campaign/%s", key);
    return loc_or(k, fallback);
}
#endif
/* 0.32: the name a world is SHOWN by: gem_cl_world_<lower-case letters and digits, any other run one '_'> (the key
   GEM CampaignLink 0.25 makes), else the name as CampaignLink gives it (English; the record keeps that) */
static size_t uh_slug(const char *name, char *slug, size_t cap)
{
    size_t n = 0; int gap = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && n + 2 < cap; p++) {
        if (*p < 0x80 && isalnum(*p)) { if (gap && n) slug[n++] = '_'; slug[n++] = (char)tolower(*p); gap = 0; }
        else gap = 1;
    }
    slug[n] = 0;
    return n;
}
/* 0.33: GEM CampaignLink 0.26 keeps the shown names (one list per world type, gem_cl_world_names_<type>) and gives
   them by cl_world_shown; no CampaignLink, or an older one = the name as recorded */
typedef int (*ClWorldShown)(const char *name, char *out, int cap);
#ifdef UH_TEST
static ClWorldShown t_clShown;
static ClWorldShown cl_shown_fn(void) { return t_clShown; }
#else
static ClWorldShown cl_shown_fn(void)
{
    static ClWorldShown f; static int said;
    if (f) return f;
    HMODULE m = GetModuleHandleA("gem_campaignlink.dll");
    f = m ? (ClWorldShown)(void *)GetProcAddress(m, "cl_world_shown") : NULL;
    if (m && !said) { said = 1; logf_("worlds: %s", f ? "GEM CampaignLink's cl_world_shown found - world names in the game's language"
                                                      : "this GEM CampaignLink has no cl_world_shown (older than 0.26) - world names as recorded"); }
    return f;
}
#endif
#define WORLD_SHOWN_ 96
static const char *world_shown(const char *name)
{
    static char buf[4][WORLD_SHOWN_]; static unsigned k;
    ClWorldShown f;
    if (!name || !name[0] || !(f = cl_shown_fn())) return name;
    char *b = buf[k++ & 3];
    return f(name, b, WORLD_SHOWN_) > 0 ? b : name;
}
/* 0.32: a made-up lore name of the THEATRE box (sector, segmentum, tithe grade): gem_cm_lore_<slug>, else as written */
static const char *lore(const char *text)
{
    char slug[64], key[96];
    if (!text || !text[0] || !uh_slug(text, slug, sizeof slug)) return text;
    snprintf(key, sizeof key, "gem_cm_lore_%s", slug);
    return loc_word(key, text);
}
static const char *land_text(const char *land)
{
    if (!_stricmp(land, "agri")) return loc_word("gem_cm_land_agri", "Agri World");
    if (!_stricmp(land, "forge")) return loc_word("gem_cm_land_forge", "Forge World");
    if (!_stricmp(land, "hive")) return loc_word("gem_cm_land_hive", "Hive World");
    return NULL;                                        /* a type this dll has no words for: the name alone */
}
static void theatre_text(const char *name, const char *land, char *out, size_t cap)
{
    const char *lt = land && land[0] ? land_text(land) : NULL;
    name = world_shown(name);
    if (!name || !name[0]) snprintf(out, cap, "-");
    else if (lt) snprintf(out, cap, "%s, %s", name, lt);
    else snprintf(out, cap, "%s", name);
}
/* the player's headquarters among n points ("point_<column>_<row>"): the point he owns in the first or the last
   column (the two headquarters never change hands, so only one of the two can be his); -1 = none */
static int hq_index(int n, const int *col, const char *mine)
{
    int lo = 0, hi = 0;
    for (int i = 0; i < n; i++) { if (!i || col[i] < lo) lo = col[i]; if (!i || col[i] > hi) hi = col[i]; }
    if (n < 2 || lo == hi) return -1;
    for (int i = 0; i < n; i++) if (mine[i] && col[i] == lo) return i;
    for (int i = 0; i < n; i++) if (mine[i] && col[i] == hi) return i;
    return -1;
}

/* 0.13: the tithe grade IS the economy level the player set for the campaign (Alex, Dec 8 2026): the richer the
   campaign, the heavier the tithe. level = the game's own word for it ("Rich"), may be NULL.
   0.14: the game's word leads, the lore grade is the aside (Alex, Dec 9 2026: readable without the lore). */
static void tithe_text(int res, const char *level, char *out, size_t cap)
{
    static const char *const g[] = { "Solutio Tertius", "Decuma Secundus", "Exactis Tertius", "Exactis Extremis" };
    if (res < 0 || res > 3) snprintf(out, cap, "-");
    else if (level && level[0]) snprintf(out, cap, "%s (%s)", level, lore(g[res]));
    else snprintf(out, cap, "%s", lore(g[res]));
}

/* ------------------------------------------------------------------------------------ */
/* most expensive kill (simulation side)                                                */
/* ------------------------------------------------------------------------------------ */
#define COST_SLOTS 512
static struct { char name[NAME_MAX_]; int cost; } g_costs[COST_SLOTS];   /* cost -1 = no entry in the unit sets */

static uint32_t str_hash(const char *s) { uint32_t h = 2166136261u; for (; *s; s++) { h ^= (uint8_t)*s; h *= 16777619u; } return h; }

/* slot of name in the cost cache (found or free), -1 when the cache is full */
static int cost_slot(const char *name)
{
    uint32_t i = str_hash(name) % COST_SLOTS;
    for (int k = 0; k < COST_SLOTS; k++, i = (i + 1) % COST_SLOTS) {
        if (!g_costs[i].name[0] || !strcmp(g_costs[i].name, name)) return (int)i;
    }
    return -1;
}

#ifndef UH_TEST
/* price of a unit set entry (breed path / def name), 0 when there is none */
static int unit_cost(const char *name)
{
    int i = cost_slot(name);
    if (i >= 0 && g_costs[i].name[0]) return g_costs[i].cost > 0 ? g_costs[i].cost : 0;
    _Alignas(16) uint8_t tag[0x80];
    MsString s; ms_view(&s, name);
    memset(tag, 0, sizeof tag);
    g_tagFromStr(tag, &s);
    void *u = g_configLookup(tag);
    g_tagDtor(tag);
    int cost = -1;
    if (u) {
        float c = g_getCost(u, NULL);
        if (c >= 0.5f && c < 1.0e7f) cost = (int)(c + 0.5f);
    }
    if (i >= 0) { strncpy(g_costs[i].name, name, NAME_MAX_ - 1); g_costs[i].cost = cost; }
    if (cost < 0) VLOG(60, "kill: \"%s\" has no priced entry in the unit sets - not counted as an expensive kill", name);
    return cost > 0 ? cost : 0;
}

/* def / breed name of a unit as a record token ("-" when it has none) */
static void unit_token(const uint8_t *e, char *type, char *out)
{
    *type = (U8(e, O_ENT_FLAGS) & ENT_HUMAN) ? 'h' : 'v';
    const char *name = ms_text((const MsString *)(e + (*type == 'h' ? O_HUMAN_BREED : O_ENT_NAME)), NAME_MAX_ - 1);
    char enc[NAME_MAX_];
    if (name && name_encode(name, enc, sizeof enc)) name_decode(enc, strlen(enc), out); else strcpy(out, "-");
}

/* 0.6: portrait name of a soldier's breed ("-" when not known): plain file-name characters only */
static void breed_pic(const uint8_t *human, char *out, size_t cap)
{
    strcpy(out, "-");
    if (!g_okBreedPic || VT(human) != V_HUMAN) return;
    const uint8_t *br = PTR(human, O_HUMAN_BREEDOBJ);
    if (!br || IsBadReadPtr(br, O_BREED_PIC + sizeof(MsString)) || VT(br) != V_BREED) return;
    const MsString *ms = (const MsString *)(br + O_BREED_PIC);
    const char *t = ms_text(ms, cap - 1);
    if (!t || !ms->size || (ms->cap > 15 && IsBadReadPtr(t, ms->size + 1))) return;
    for (size_t i = 0; i < ms->size; i++) {
        char c = t[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '/')) return;
    }
    memcpy(out, t, ms->size); out[ms->size] = 0;
}
static void squad_token_of(const uint8_t *unit, char *out, size_t cap, uint32_t *mid, Seat *seat);
/* 0.19: the soldier's own name through the engine ("" when he has none): plain text, no control characters, cut at a whole character */
static void soldier_name(const uint8_t *human, char *out, size_t cap)
{
    out[0] = 0;
    if (!g_okPName || !cfg_names || VT(human) != V_HUMAN) return;
    int32_t a = I32(human, O_HUMAN_NAMEID), b = I32(human, O_HUMAN_NAMEID + 4);
    if (a < 0 || b < 0 || a > 100000 || b > 100000) return;               /* -1 = no name assigned */
    MsString s; memset(&s, 0, sizeof s); s.cap = 15;
    g_humanName(human, &s);
    const char *t = s.cap > 15 ? s.u.ptr : s.u.buf;
    if (t && s.size && s.size < 200 && !(s.cap > 15 && IsBadReadPtr(t, s.size + 1))) {
        size_t o = 0, i = 0;
        while (i < s.size && (uint8_t)t[i] <= ' ') i++;
        while (i < s.size) {
            uint8_t c = (uint8_t)t[i];
            size_t l = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (i + l > s.size || o + l + 1 > cap) break;
            if (c < ' ' || c == '<' || c == '>' || c == '~') { out[o++] = ' '; i++; continue; }
            memcpy(out + o, t + i, l); o += l; i += l;
        }
        while (o && out[o - 1] == ' ') o--;
        out[o] = 0;
    }
    if (s.cap > 15 && s.cap < 0xFF0 && s.u.ptr && !IsBadReadPtr(s.u.ptr, 1)) g_opDelete((void *)s.u.ptr, s.cap + 1);
}
static int side_of(const uint8_t *a, int sq, int pl, int nsq, int alive);
static void squads_look(int now);
/* 0.52: the number of its owner says whose unit it is: it is the enemy's from the moment somebody turns or a vehicle is boarded. me = the player's number */
static int is_foe(const uint8_t *u, int me)
{
    uint8_t a = (uint8_t)me, b = U8(u, O_OWNER);
    return b < PLAYERS && g_relation(&a, &b) == 1;
}
/* did this unit go over to the enemy ? (0.18, Alex, Dec 10 2026: a possessed vehicle and its crew are off the page: no loss; killing them is a kill like any other.) A vehicle of the army that is the
   enemy's can have been boarded as well (dcg/user_error then takes the player's tag): a loss of his army, and his kill, too. The player's tag alone says nothing: the men who turned get it back
   (0.52 ; dcg/players_units gives it to everybody who is not the computer's). look = the army is looked at first */
static int went_over(const uint8_t *u, const Seat *s, int look)
{
    int t = side_tags(u), me = my_no();
    if (s->nsq && look && (me < 0 || is_foe(u, me))) squads_look(1);
    if (me < 0) return side_of(u, s->sq, s->pl, s->nsq, 0) == 1;
    if (!is_foe(u, me)) return 0;
    if (!s->nsq) return (t & TG_MARKS) != 0;                              /* in no squad: a captured one, else just an enemy */
    return (U8(u, O_ENT_FLAGS) & ENT_HUMAN) || acc_is_over(s);            /* nothing else makes a man the enemy's */
}
/* one of the player's units went down: its card. killer NULL = nobody gets the kill, or not yet (0.52) */
static void loss_card(const uint8_t *victim, const uint8_t *killer, char ty, const char *low, const char *sq, uint32_t mid, const Seat *seat, int battles, int foe)
{
    char kt = '-', kn[NAME_MAX_] = "-", pic[64];
    if (killer) unit_token(killer, &kt, kn);
    breed_pic(victim, pic, sizeof pic);
    if (ty == 'v' && is_asman(low)) ty = 'h';                             /* 0.44: a Terminator is a man, also in a deep strike squad */
    if (ty == 'h' && !killer) { if (seat->nsq) acc_done(seat->no, 1); return; }        /* 0.52: the army check finds the men */
    if (ty == 'v' && (is_spawner(low) || is_spawner(sq))) {               /* 0.16: a call-in, not a vehicle */
        acc_seen();
        if (seat->nsq) acc_done(seat->no, 1);
        VLOG(60, "loss: %s (squad %s) is a spawner - not counted", low, sq);
        return;
    }
    if (ty == 'v' && has_tag(victim, cfg_emptag) && !not_emp(low) && !not_emp(sq)) ty = 'e';            /* 0.16: a gun, mortar or weapon stand; 0.17: not a crate / trailer */
    const uint8_t *st = PTR(victim, O_STATS);
    char pn[PNAME_MAX_]; pn[0] = 0;
    if (ty == 'h' && (U8(victim, O_ENT_FLAGS) & ENT_HUMAN)) soldier_name(victim, pn, sizeof pn);       /* 0.44: never on a vehicle-class man */
    acc_fallen_n(ty, low, st ? I32(st, STAT_INF) + I32(st, STAT_VEH) : 0, battles, kt, kn, sq, pic, pn, mid, seat);
    VLOG(200, "loss: %s %s \"%s\" (squad %s, %d of %d, place %d, portrait %s%s), %s%s", ty == 'h' ? "man" : ty == 'e' ? "emplacement" : "vehicle", low, pn, sq,
         seat->nsq ? seat->sq + 1 : 0, seat->nsq, seat->nsq ? seat->pl + 1 : 0, pic, foe ? ", in the enemy's hands" : "", killer ? "killed by " : "no kill so far", killer ? kn : "");
}
/* 0.52: a drop pod whose men are out and a Cyclops that blows itself up are lost for the game, too: they have done their job, that is no loss (0.16). It is one if somebody gets the kill: only an
   enemy does, never the unit itself */
static int used_up(const uint8_t *u, const char *low) { return (side_tags(u) & TG_USED) || in_list(cfg_usedup, low); }
/* 0.52: a unit of the army is lost for the game, whoever did it: own fire, fire, water, its crew. The kill, if somebody gets it, comes right after that, in the same event (on_kill). In no squad: only
   with a kill (0.16: a call-in that is done is lost for the game, too). The army check finds the men, here it is only noted who had turned. look = 0: from the look itself, a wreck or a burning or
   sunk one that has no card */
static void on_lost(const uint8_t *u, int look)
{
    char type, low[NAME_MAX_], sq[NAME_MAX_] = "-"; uint32_t mid = 0; Seat seat; Hist h;
    if (!is_unit(u) || !(U8(u, O_ENT_FLAGS) & (ENT_HUMAN | ENT_VEHICLE)) || (VT(u) == V_HUMAN && !(side_tags(u) & TG_CREW))) return;
    memset(&seat, 0, sizeof seat);
    squad_token_of(u, sq, sizeof sq, &mid, &seat);
    if (!seat.nsq) return;
    unit_token(u, &type, low);
    if (went_over(u, &seat, look)) { acc_over(&seat, low); VLOG(60, "possessed: %s %s is not counted as a loss", VT(u) == V_HUMAN ? "man" : "vehicle", low); return; }
    if (VT(u) == V_HUMAN || !cfg_lostveh) return;
    if (used_up(u, low)) { acc_done(seat.no, 1); VLOG(60, "loss: %s (squad %s) has used itself up - only a loss if somebody gets the kill", low, sq); return; }
    int me = my_no();
    container_hist(u + o_tags, &h, NULL, NULL);
    loss_card(u, NULL, type, low, sq, mid, &seat, h.battles, me >= 0 && is_foe(u, me));
}

static void on_kill(uint8_t *killer, uint8_t *victim)
{
    if (!is_unit(killer) || !is_unit(victim)) return;
    uint8_t vf = U8(victim, O_ENT_FLAGS);
    if (!(vf & (ENT_HUMAN | ENT_VEHICLE))) return;
    if (((vf & ENT_HUMAN) != 0) != (VT(victim) == V_HUMAN)) return;        /* flag and class must agree */
    Hist h, vh; int mine = 0, own = 0, over = 0;
    container_hist(killer + o_tags, &h, cfg_usertag, &mine);
    container_hist(victim + o_tags, &vh, cfg_usertag, &own);
    char type, low[NAME_MAX_];
    unit_token(victim, &type, low);
    char sq[NAME_MAX_] = "-"; uint32_t mid = 0; Seat seat; memset(&seat, 0, sizeof seat);
    if (cfg_record) { squad_token_of(victim, sq, sizeof sq, &mid, &seat); over = went_over(victim, &seat, 1); }
    int me = cfg_record ? my_no() : -1;                                   /* 0.52: whoever turned, or a vehicle that was just boarded, can have the player's tag */
    if (over || (me >= 0 && is_foe(victim, me))) own = 0;
    if (me >= 0 && is_foe(killer, me)) mine = 0;
    VLOG(16, "kill credit: killer %s, victim %s %s", mine ? "player's" : "other", own ? "player's" : "other", (vf & ENT_HUMAN) ? "man" : "vehicle");
    if (over) { acc_over(&seat, low); VLOG(60, "possessed: %s %s is not counted as a loss", (vf & ENT_HUMAN) ? "man" : "vehicle", low); }
    else if (cfg_record && (own || seat.nsq)) {
        if ((vf & ENT_HUMAN) && vh.krieg_wave) acc_seen();
        else loss_card(victim, killer, type, low, sq, mid, &seat, vh.battles, !own);
    }
    if (own) return;
    if (!mine) { if (cfg_record) acc_seen(); return; }                    /* not one of the player's units on the map */
    if (!strcmp(low, "-")) { if (cfg_record) acc_kill(type, 0, ""); return; }
    int cost = unit_cost(low);
    if (cfg_record) acc_kill(type, cost, low);
    if (!cfg_bestkill || cost <= h.kcost) return;
    char enc[NAME_MAX_], rm[512], add[160];
    if (!name_encode(low, enc, sizeof enc)) return;
    pick_tags(h.rm, 1, rm, sizeof rm);                                    /* old best-kill tags only: battles / marker stay */
    snprintf(add, sizeof add, "uh_k_%d_%c_%s", cost, type, enc);
    if (tags_replace(killer, rm, add, 1))
        VLOG(200, "kill: unit %p best kill -> %s (%d), was %d", (void *)killer, low, cost, h.kcost);
}

/* 0.52: every event of a battle goes to the loss counters of all players, 0 first, and to nobody else before that. On the page all units are player 0's: only somebody else's loss opens a battle here.
   Any other event is a clock: who went over to the enemy, or sank, is seen without another loss */
static AnyFn o_count;
static void *hk_count(void *self, void *ev, void *a3, void *a4)
{
    void *r = o_count(self, ev, a3, a4);
    if (!self || !ev || U8(self, O_CNT_PLAYER) || !cfg_record) return r;
    int kind = I32(ev, 0);
    if (kind == EV_LOST || kind == EV_LEFT) {
        const uint8_t *u = PTR(ev, O_EV_UNIT);
        if (is_unit(u) && (g_acc.nsq || U8(u, O_OWNER))) { squads_look(0); on_lost(u, 1); }
    } else if (g_acc.nsq) squads_look(0);
    return r;
}

static AnyFn o_killActor, o_killHuman;
static void *hk_kill_actor(void *killer, void *victim, void *a3, void *a4)
{
    void *r = o_killActor(killer, victim, a3, a4);
    if (killer && victim) { squads_look(0); on_kill(killer, victim); }
    return r;
}
static void *hk_kill_human(void *killer, void *victim, void *a3, void *a4)
{
    void *r = o_killHuman(killer, victim, a3, a4);
    if (killer && victim) { squads_look(0); on_kill(killer, victim); }
    return r;
}
#endif

/* ------------------------------------------------------------------------------------ */
/* campaign page                                                                        */
/* ------------------------------------------------------------------------------------ */
typedef struct { int members, alive, inf, veh, battles, kcost; char ktype; char kname[NAME_MAX_]; } SquadHist;

/* shown name of a kill without localization: last path part, '_' -> ' ' */
static void plain_name(const char *name, char *out, size_t cap)
{
    const char *p = strrchr(name, '/'); p = p ? p + 1 : name;
    size_t n = strlen(p); if (n >= cap) n = cap - 1;
    for (size_t i = 0; i < n; i++) out[i] = p[i] == '_' ? ' ' : p[i];
    out[n] = 0;
}

/* ---- 0.4: the combat log page (campaign totals, army totals, squad table) ---- */
#define CM_ROWS 16
#define BL_ROWS 8
#define FL_ROWS 8
#define CM_MAXSQ 256
typedef struct { const uint8_t *rec; int id, stage, order, places, men, veh, inf, vk, battles, emp; } CmRow;

/* stage enum of a squad record (engine: 0 none, 1-5 stage_N, 6 specials, 7 emplacements) */
static const char *slot_label(int stage)
{
    static const char *n[] = { "VET", "I", "II", "III", "IV", "V", "SP", "EMP" };
    return (stage >= 0 && stage < 8) ? n[stage] : "?";
}
static int g_sort;                                      /* 0.8: 0 army order, 1 most kills, 2 most battles, 3 under strength first */
/* 0.23 (Alex, Dec 12 2026): the fallen sorted: 0 newest first, 1 most kills, 2 most battles; ties newest first */
static int g_fsort;
static int g_ford[MAX_FALL];
/* 0.34 (KIBER, Dec 16 2026): the battle log sorted: 0 newest first, 1 by date = oldest first, 2 victories first, 3 attacks first,
   4 by the world's shown name; ties newest first, an unknown mission / world last */
static int g_bsort;
static int g_bord[MAX_BAT];
static int bl_cmp(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b, d = 0;
    const Battle *p = &g_bat[x], *q = &g_bat[y];
    if (g_bsort == 1) return x - y;
    if (g_bsort == 2) d = (q->won > 0) - (p->won > 0);
    if (g_bsort == 3) d = (p->kind == 'a' ? 0 : p->kind == 'd' ? 1 : 2) - (q->kind == 'a' ? 0 : q->kind == 'd' ? 1 : 2);
    if (g_bsort == 4) {
        if (!p->world[0] || !q->world[0]) d = !p->world[0] - !q->world[0];
        else { const char *pw = world_shown(p->world), *qw = world_shown(q->world); d = _stricmp(pw, qw); }
    }
    return d ? d : y - x;
}
static void bl_order(void)
{
    for (int i = 0; i < g_nbat; i++) g_bord[i] = g_nbat - 1 - i;
    if (g_bsort && g_nbat > 1) qsort(g_bord, (size_t)g_nbat, sizeof g_bord[0], bl_cmp);
}
static int fl_cmp(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    int d = g_fsort == 1 ? g_fall[y].kills - g_fall[x].kills : g_fsort == 2 ? g_fall[y].battles - g_fall[x].battles : 0;
    return d ? d : y - x;
}
static int cm_cmp(const void *a, const void *b)
{
    const CmRow *x = a, *y = b;
    int d = g_sort == 1 ? (y->inf + y->vk) - (x->inf + x->vk) : g_sort == 2 ? y->battles - x->battles
          : g_sort == 3 ? (y->places - y->men) - (x->places - x->men) : 0;
    if (d) return d;
    int sx = x->stage > 0 ? x->stage : 99, sy = y->stage > 0 ? y->stage : 99;      /* stages first, veterans last */
    return sx != sy ? sx - sy : x->order - y->order;
}
/* shown text of a localized unit name: colour / style tags and a leading "(1)" marker dropped, cut to maxc characters
   (UTF-8 aware; "..." when cut) */
static void clean_name(const char *in, char *out, size_t cap, size_t maxc)
{
    size_t o = 0, chars = 0; int cut = 0;
    if (in[0] == '(') { const char *q = in + 1; while ((*q >= '0' && *q <= '9') || *q == '+') q++; if (q > in + 1 && *q == ')') { in = q + 1; while (*in == ' ') in++; } }
    for (const char *p = in; *p; ) {
        if (*p == '<') { const char *q = strchr(p, '>'); if (q) { p = q + 1; continue; } }
        size_t l = ((uint8_t)*p >= 0xF0) ? 4 : ((uint8_t)*p >= 0xE0) ? 3 : ((uint8_t)*p >= 0xC0) ? 2 : 1;
        if (chars >= maxc) { cut = 1; break; }
        if (o + l + 4 >= cap) { cut = 1; break; }
        for (size_t i = 0; i < l && *p; i++) out[o++] = *p++;
        chars++;
    }
    while (o && out[o - 1] == ' ') o--;
    if (cut && o + 4 <= cap) { memcpy(out + o, "...", 3); o += 3; }
    out[o] = 0;
}
/* 0.46: BMFont xadvance from techno_narrow_15 and _18, ASCII 32..126 and Cyrillic U+0400..045F.
   Keep the text intact when a name needs a second line. */
static int fallen_advance(const char **cursor, int small)
{
    static const unsigned char narrow15[] = {
        2, 3, 4, 8, 6, 5, 7, 2, 3, 3, 5, 7, 2, 4, 2, 4,
        6, 4, 6, 5, 6, 6, 6, 6, 6, 6, 2, 2, 7, 7, 7, 5,
        8, 6, 6, 5, 6, 5, 5, 6, 6, 4, 6, 6, 5, 7, 6, 6,
        6, 6, 6, 6, 5, 6, 6, 8, 6, 6, 5, 3, 4, 3, 5, 6,
        4, 6, 6, 5, 6, 6, 4, 6, 6, 2, 2, 6, 2, 9, 6, 6,
        6, 6, 4, 5, 4, 6, 6, 8, 6, 6, 5, 4, 3, 4, 5, 5,
        5, 7, 5, 5, 6, 4, 4, 6, 9, 9, 7, 6, 6, 6, 6, 6,
        6, 6, 5, 7, 5, 9, 5, 6, 6, 6, 6, 7, 6, 6, 6, 6,
        5, 5, 6, 8, 6, 6, 6, 9, 9, 7, 8, 6, 5, 9, 6, 6,
        6, 6, 4, 6, 6, 9, 5, 6, 6, 6, 6, 7, 6, 6, 6, 6,
        5, 5, 6, 8, 6, 6, 6, 9, 9, 7, 8, 6, 5, 8, 6, 6,
        6, 6, 4, 5, 5, 2, 2, 2, 9, 9, 6, 6, 6, 6, 6
    }, narrow18[] = {
        3, 3, 5, 9, 7, 7, 8, 3, 4, 4, 6, 9, 3, 4, 3, 5,
        7, 5, 7, 6, 7, 7, 7, 7, 7, 7, 3, 3, 9, 9, 9, 6,
        9, 7, 7, 6, 7, 6, 6, 7, 7, 5, 7, 7, 7, 8, 8, 7,
        7, 7, 7, 7, 6, 7, 7, 10, 7, 7, 6, 4, 5, 4, 6, 7,
        5, 7, 7, 6, 7, 7, 5, 7, 7, 3, 3, 7, 3, 10, 7, 7,
        7, 7, 5, 6, 5, 7, 7, 10, 7, 7, 6, 5, 3, 5, 6, 6,
        6, 9, 5, 6, 7, 5, 5, 7, 11, 11, 9, 7, 8, 7, 7, 7,
        7, 7, 5, 8, 6, 10, 7, 8, 8, 7, 7, 8, 7, 7, 7, 7,
        6, 6, 7, 9, 7, 7, 7, 11, 11, 8, 10, 7, 6, 11, 7, 7,
        7, 7, 5, 7, 7, 10, 6, 7, 7, 7, 7, 8, 7, 7, 7, 7,
        6, 6, 7, 9, 7, 7, 7, 10, 10, 8, 10, 7, 6, 10, 7, 7,
        7, 7, 5, 6, 6, 3, 3, 3, 11, 11, 7, 7, 7, 7, 7
    };
    const unsigned char *p = (const unsigned char *)*cursor;
    unsigned cp = *p++;
    if (cp >= 0xc0) {
        unsigned n = cp < 0xe0 ? 1 : cp < 0xf0 ? 2 : 3;
        cp &= 0x7f >> (n+1);
        while (n-- && (*p & 0xc0) == 0x80) cp = (cp << 6) | (*p++ & 63);
    }
    *cursor = (const char *)p;
    unsigned idx = cp >= 32 && cp <= 126 ? cp - 32 : cp >= 0x400 && cp < 0x460 ? 95 + cp - 0x400 : 191;
    if (idx >= sizeof narrow15) return 12;
    return small ? narrow15[idx] : narrow18[idx];
}
static int fallen_width(const char *s, int small)
{
    int w = 0;
    while (*s) w += fallen_advance(&s, small);
    return w;
}
static void fallen_fit(char *out, size_t cap, const char *s, int width, int small)
{
    int reduce = !small && fallen_width(s, 0) > width;
    size_t used = 0;
    if (reduce) used = (size_t)snprintf(out, cap, "<f(techno_narrow)s(15)>");
    while (*s && used + 1 < cap) {
        const char *p = s, *space = NULL;
        int w = 0;
        while (*p) {
            const char *start = p;
            if (*p == ' ') space = p;
            w += fallen_advance(&p, small || reduce);
            if (w > width) { p = space && space > s ? space : start; break; }
        }
        size_t n = (size_t)(p - s);
        if (!n || n >= cap - used) break;
        memcpy(out + used, s, n); used += n;
        s = p;
        while (*s == ' ') s++;
        if (*s && used + 1 < cap) out[used++] = '\n';
    }
    out[used] = 0;
}
static void fallen_title(char *out, size_t cap, const char *role, const char *name, int small)
{
    char a[512], b[112];
    int overWidth = *name && fallen_width(role, small) + fallen_width("  ", small) + fallen_width(name, small) > 220;
    int smaller = overWidth && !small && fallen_width(role, 1) + fallen_width("  ", 1) + fallen_width(name, 1) <= 220;
    fallen_fit(a, sizeof a, role, 220, small || smaller);
    fallen_fit(b, sizeof b, name, 220, small || smaller);
    snprintf(out, cap, "%s%s%s%s%s%s%s%s", smaller ? "<f(techno_narrow)s(15)>" : "",
             cfg_colour ? "<c(FF5A4A)>" : "", a, cfg_colour ? "</c>" : "",
             !*name ? "" : overWidth && !smaller ? "\n" : "  ", *name && cfg_colour ? "<c(B8FFD8)>" : "", b, *name && cfg_colour ? "</c>" : "");
}

static int pg_pages(int rows, int per) { return rows > 0 ? (rows + per - 1) / per : 1; }
static int pg_clamp(int page, int rows, int per) { int n = pg_pages(rows, per); return page < 0 ? 0 : page >= n ? n - 1 : page; }
static int cm_pages(int rows) { return pg_pages(rows, CM_ROWS); }
static int cm_clamp(int page, int rows) { return pg_clamp(page, rows, CM_ROWS); }

/* an army code as a file-name part ("ig" -> "ig"); 0 = not usable */
static int pic_code(const char *in, char *out, size_t cap)
{
    size_t n = strlen(in);
    if (!n || n >= cap) return 0;
    for (size_t i = 0; i < n; i++) {
        char c = in[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return 0;
        out[i] = c;
    }
    out[n] = 0;
    return 1;
}

static void result_flag_path(const char *army, char *path, size_t cap)
{
    char code[20];
    path[0] = 0;
    if (pic_code(army, code, sizeof code))
        snprintf(path, cap, "/interface/pages/main/dynamic_campaign/flag_result_%s", code);
}

#ifndef UH_TEST
static int g_open = 0;

static int dlg_visible(const void *d) { return (U32(d, O_DLG_FLAGS) >> 1) & 1u; }
static void dlg_set_visible(void *d, int v)
{
    if (dlg_visible(d) == (v != 0)) return;
    U32(d, O_DLG_FLAGS) = (U32(d, O_DLG_FLAGS) & ~2u) | (v ? 2u : 0u);
    ((ThisFn)VT(d)[SL_VISCHANGED])(d);
}
static void *find_child(void *dlg, const char *name)
{
    MsString s; ms_view(&s, name);
    return g_findChild(dlg, &s);
}
/* 0.6: the page root of the layout variant in use and its id suffix ("" wide, "_s" compact) */
static void *g_page;
static char g_sfx[4];
/* children of the page by id, remembered (a page has some 900 dialogs and is filled with some 400 texts): the table is
   dropped when the page root changes and at every bind */
#define CHILD_SLOTS 2048
static struct { char id[24]; void *d; } g_kids[CHILD_SLOTS];
static void *g_kidsPage;
static void *page_child(const char *id)
{
    char n[56];
    if (!g_page) return NULL;
    if (g_kidsPage != g_page) { memset(g_kids, 0, sizeof g_kids); g_kidsPage = g_page; }
    uint32_t h = 2166136261u, i;
    for (const char *p = id; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    i = h % CHILD_SLOTS;
    for (int k = 0; k < CHILD_SLOTS && g_kids[i].id[0]; k++, i = (i + 1) % CHILD_SLOTS)
        if (!strcmp(g_kids[i].id, id)) return g_kids[i].d;
    snprintf(n, sizeof n, "%s%s", id, g_sfx);
    void *d = find_child(g_page, n);
    if (!g_kids[i].id[0] && strlen(id) < sizeof g_kids[i].id) { strcpy(g_kids[i].id, id); g_kids[i].d = d; }   /* a missing id is remembered too */
    return d;
}
static void set_text(void *view, const char *child, const char *text)
{
    uint8_t *d = g_page ? page_child(child) : find_child(view, child);
    if (!d || VT(d) != V_STEXT) return;
    const MsString *cur = (const MsString *)(d + O_DLG_TEXT);
    const char *ct = ms_text(cur, 4096);
    if (ct && cur->size == strlen(text) && !memcmp(ct, text, cur->size)) return;      /* unchanged: no relayout */
    MsString s; ms_view(&s, text);
    g_setText(d, &s);
}
/* text of a localization key, NULL when the game has none */
static const char *loc(const char *key)
{
    if (!g_locEntry) return NULL;
    void *e = g_locEntry(key);
    const MsString *t = e ? g_locText(e) : NULL;
    const char *tc = t ? ms_text(t, 400) : NULL;
    return (tc && t->size && strcmp(tc, key)) ? tc : NULL;
}
static const char *loc_or(const char *key, const char *fallback) { const char *t = loc(key); return t ? t : fallback; }

static int squads_ready(void) { return g_okSquads && g_okStats && *(void ***)g_squads == V_SQUADS; }

/* squad record by id, NULL when unknown */
static uint8_t *squad_record(int32_t id)
{
    uint8_t *b = PTR(g_squads, SQ_VEC), *e = PTR(g_squads, SQ_VEC + 8);
    if (!b || e < b || (size_t)(e - b) % O_REC_SIZE || (size_t)(e - b) / O_REC_SIZE > 4096) return NULL;
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) if (I32(r, 0) == id) return r;
    return NULL;
}
static int members_of(uint8_t *rec, uint32_t **b, uint32_t **e)
{
    *b = (uint32_t *)PTR(rec, O_REC_MEMB); *e = (uint32_t *)PTR(rec, O_REC_MEMB + 8);
    return *b && *e >= *b && (size_t)(*e - *b) <= 512;
}
static uint8_t *actor_by_id(const uint32_t *id)
{
    if (*id == 0xFFFFFFFFu) return NULL;
    uint8_t *e = g_entityById(id);
    return (is_unit(e) && (U8(e, O_ENT_FLAGS) & ENT_ACTOR)) ? e : NULL;
}

/* 0.16: unit set entry name of a squad record ("-" when not readable) */
static void rec_entry_name(const uint8_t *r, char *out, size_t cap)
{
    strcpy(out, "-");
    if (!g_okRec) return;
    const uint8_t *u = PTR(r, O_REC_UNIT);
    if (!u || IsBadReadPtr(u + O_UNIT_NAME, sizeof(MsString))) return;
    const MsString *ns = (const MsString *)(u + O_UNIT_NAME);
    const char *t = ms_text(ns, cap - 1);
    if (t && ns->size && !(ns->cap > 15 && IsBadReadPtr(t, ns->size + 1)) && !memchr(t, ' ', ns->size)) { memcpy(out, t, ns->size); out[ns->size] = 0; }
}
/* and as the page calls it */
static void rec_unit_name(const uint8_t *r, char *out, size_t cap)
{
    rec_entry_name(r, out, cap);
}

/* 0.6: unit set entry name of the squad that holds this unit ("-" when none does): the squads' member ids are looked up
   one by one, as the inspector does ; 0.21: its member id ; 0.51: its place ; and the id of a vehicle in no squad (captured): it is knocked out twice,
   or repaired and brought home, like any other */
#define O_ENT_ID 0xC0                                                     /* the engine's answer to the id is asked for every time */
static int squads_range(uint8_t **b, uint8_t **e)
{
    if (!g_okRec || !squads_ready()) return 0;
    *b = PTR(g_squads, SQ_VEC); *e = PTR(g_squads, SQ_VEC + 8);
    return *b && *e >= *b && (size_t)(*e - *b) % O_REC_SIZE == 0 && (size_t)(*e - *b) / O_REC_SIZE <= 4096;
}
static void squad_token_of(const uint8_t *unit, char *out, size_t cap, uint32_t *mid, Seat *seat)
{
    uint8_t *b, *e, *rec = NULL; uint32_t *mb, *me, own = U32(unit, O_ENT_ID); int n = 0, no = 0;
    strcpy(out, "-");
    if (!squads_range(&b, &e)) return;
    int known = own && own != NOBODY && (const uint8_t *)g_entityById(&own) == unit;      /* 0.51: asked for every unit that dies */
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) {
        if (!members_of(r, &mb, &me)) continue;
        for (uint32_t *id = mb; id < me && !rec; id++)
            if (known ? *id == own : *id != NOBODY && (const uint8_t *)g_entityById(id) == unit) {
                rec = r; *mid = *id; seat->sq = (short)n; seat->pl = (short)(id - mb); seat->np = (short)(me - mb); seat->no = no + seat->pl;
            }
        no += (int)(me - mb); n++;
    }
    if (!rec) { if (known) *mid = seat->id = own; return; }
    if (n <= SQD_MAX) { seat->nsq = (short)n; seat->id = *mid; }
    rec_unit_name(rec, out, cap);
}

/* 0.51: this vehicle of the army had the possessed tag before the battle: possessed in an earlier one and taken back, nothing takes the tag off */
static int poss_old(int sq, int pl, int nsq) { return g_preGames >= 0 && nsq && nsq == g_pre.sq && pl < g_pre.s[sq].np && g_pre.p[g_pre.s[sq].p0 + pl].off; }
static int unit_dead(const uint8_t *a, int tags)
{
    if (!(U8(a, O_ENT_FLAGS) & ENT_HUMAN)) return (tags & TG_WRECK) != 0;
    const uint8_t *b = g_okDead ? PTR(a, O_ENT_BODY) : NULL, *l = b && !IsBadReadPtr(b, O_BODY_LIFE + 8) ? PTR(b, O_BODY_LIFE) : NULL;
    return l && !IsBadReadPtr(l, O_LIFE_FLAGS + 4) && (U32(l, O_LIFE_FLAGS) & 1);
}
/* 0.51: on whose side is a unit of the army (acc_look has the answers). The possession handler ("possessed_vehicle" in 40k_vehicle_main.inc) marks the vehicle and everybody in it, passengers and the
   dead in their seats, too, takes the player's tag off them and makes them the enemy's. The marks are never taken off, and whoever lives gets the player's tag back (dcg/players_units).
   By the tags alone (0.52: only when the owners are not known): a mark that was not there before the battle ; alive = whoever is dead keeps what he was */
static int side_of(const uint8_t *a, int sq, int pl, int nsq, int alive)
{
    int t = a ? side_tags(a) : 0;
    if (!a || (alive && unit_dead(a, t))) return 2;
    if (!(t & TG_MARKS)) return t & TG_USER ? 0 : 2;
    return !poss_old(sq, pl, nsq);
}
/* 0.52: by the owner. Only a vehicle with a living crew turns: one that is destroyed and the enemy's with the tag had it when it was destroyed */
static int side_by_owner(const uint8_t *u, int t, int me, int sq, int pl, int nsq)
{
    int foe = u && is_foe(u, me), man = u && ((U8(u, O_ENT_FLAGS) & ENT_HUMAN) || (t & TG_CREW));       /* or a Terminator who rode in it */
    if (!u || (unit_dead(u, t) && (man || !foe || !(t & TG_POSS)))) return 2;
    return man ? foe : !(t & TG_POSS) ? 0 : !foe ? 3 : poss_old(sq, pl, nsq) ? 5 : 4;                   /* nothing else makes a man the enemy's ; a vehicle without the tag: the player's, or boarded */
}
/* the vehicle a man sits in, NULL = none */
static const uint8_t *sits_in(const uint8_t *u)
{
    const uint8_t *l = U32(u, O_LINK_FLAGS) >> 28 & 1 ? PTR(u, O_LINK) : NULL, *v = l ? PTR(l, O_LINK_TO) : NULL;
    return v && is_unit(v) && (U8(v, O_ENT_FLAGS) & ENT_VEHICLE) ? v : NULL;
}

/* 0.51: the army in the battle, once a second (now = at once) */
static void squads_look(int now)
{
    static ULONGLONG at; static char side[PLC_MAX]; static uint8_t tg[PLC_MAX]; static short sqn[PLC_MAX], hull[PLC_MAX]; static uint32_t ids[PLC_MAX]; static uint8_t *un[PLC_MAX];
    ULONGLONG t = GetTickCount64(); uint8_t *b, *e; uint32_t *mb, *me; int all = 0, n = 0, np = 0, own[PLAYERS + 1] = { 0 }, in = !g_okCount, who = my_no(), r0 = -1;
    if (!cfg_record || (!now && t - at < 1000) || !squads_range(&b, &e)) return;
    at = t;
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) if (members_of(r, &mb, &me)) { all++; np += (int)(me - mb); }
    if (!all || all > SQD_MAX || np > PLC_MAX) return;
    np = 0;
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) {
        if (!members_of(r, &mb, &me)) continue;
        for (uint32_t *id = mb; id < me; id++, np++) {
            uint8_t *u = un[np] = actor_by_id(id); tg[np] = (uint8_t)side_tags(u); ids[np] = *id; sqn[np] = (short)n; hull[np] = -1;
            if (u && g_okCount) { int o = U8(u, O_OWNER); own[o < PLAYERS ? o : PLAYERS]++; in |= o > 0; }
        }
        n++;
    }
    if (!in) { if (!g_acc.nsq) at = 0; return; }                          /* 0.52: nobody is in the battle: the map is loading, or they are home already: all of them are player 0's ; somebody can be there a moment later */
    for (int i = 0, p0 = 0; i < np; i++) {
        if (i && sqn[i] != sqn[i - 1]) p0 = i;
        side[i] = (char)(who < 0 ? side_of(un[i], sqn[i], i - p0, all, 1) : side_by_owner(un[i], tg[i], who, sqn[i], i - p0, all));
        const uint8_t *car = who >= 0 && (tg[i] & TG_CREW) && is_foe(un[i], who) ? sits_in(un[i]) : NULL;      /* the dead in their seats, too: they turned with it */
        for (int k = 0; car && k < np; k++) if (un[k] == car) hull[i] = (short)k;
    }
    if (g_okCount && !g_acc.nsq) {
        char l[200] = ""; size_t o = 0;
        for (int i = 0; i <= PLAYERS; i++) if (own[i] && o < sizeof l - 24) o += (size_t)snprintf(l + o, sizeof l - o, " %d of player %d", own[i], i);
        if (who >= 0) { uint8_t a = (uint8_t)who, zero = 0; r0 = g_relation(&a, &zero); }
        VLOG(20, "battle: first look at the army: %d squads, %d places, units by owner:%s ; the player is %d (relation to player 0: %d)", all, np, l, who, r0);
    }
    acc_look(all, np, ids, side, who < 0 ? NULL : hull, (uint32_t)t);
    EnterCriticalSection(&g_accLock);
    for (int i = g_acc.nf - 1; i >= 0; i--) {                             /* the cards of captured vehicles in no squad */
        if (i >= g_acc.nf) continue;
        Fallen *f = &g_acc.f[i]; uint32_t x = f->mid; if (!x || x == NOBODY || f->seat.nsq) continue;
        if (!g_entityById(&x)) { f->mid = NOBODY; continue; }             /* the wreck is gone: its id can be another one's one day */
        const uint8_t *u = actor_by_id(&x); int g = side_tags(u); char ty, low[NAME_MAX_]; Seat st = f->seat;
        if (!(g & TG_POSS) || (who < 0 ? (g & TG_USER) || unit_dead(u, g) : !is_foe(u, who))) continue;
        unit_token(u, &ty, low); if (!strcmp(low, f->name)) acc_over(&st, low);                         /* 0.52: knocked out, repaired, and now it has turned: no loss */
    }
    int same = g_acc.nsq == all && g_acc.npl == np;
    LeaveCriticalSection(&g_accLock);
    for (int i = 0; i < np && same && cfg_lostveh; i++)                   /* 0.52: lost without an event that says so */
        if (un[i] && (tg[i] & (TG_WRECK | TG_SUNK)) && !(U8(un[i], O_ENT_FLAGS) & ENT_HUMAN) && !acc_done(i, 0)) on_lost(un[i], 0);
}

static void hist_add(uint8_t *a, SquadHist *sh)
{
    sh->alive++;
    uint8_t *st = PTR(a, O_STATS);
    if (st) { sh->inf += I32(st, STAT_INF); sh->veh += I32(st, STAT_VEH); }
    if (!g_okTags) return;
    Hist h; container_hist(a + o_tags, &h, NULL, NULL);
    if (h.battles > sh->battles) sh->battles = h.battles;
    if (h.kcost > sh->kcost) { sh->kcost = h.kcost; sh->ktype = h.ktype; memcpy(sh->kname, h.kname, NAME_MAX_); }
}

static void squad_hist(uint8_t *rec, SquadHist *sh)
{
    memset(sh, 0, sizeof *sh);
    uint32_t *b, *e;
    if (!members_of(rec, &b, &e)) return;
    for (uint32_t *id = b; id < e; id++) {
        sh->members++;
        uint8_t *a = actor_by_id(id);
        if (a) hist_add(a, sh);
    }
}

/* the row selected in the inspector's member list: its entity id and text; 0 = no member row selected */
static int selected_row(void *view, uint32_t *id, const char **label)
{
    if (!g_okMember) return 0;
    uint8_t *insp = PTR(view, O_VIEW_INSP);
    uint8_t *list = insp ? PTR(insp, O_INSP_LIST) : NULL;
    if (!list) return 0;
    uint8_t **b = (uint8_t **)PTR(list, O_LB_ITEMS), **e = (uint8_t **)PTR(list, O_LB_ITEMS + 8);
    int32_t i = I32(list, O_LB_SEL);
    if (!b || e < b || (size_t)(e - b) > 1024 || i < 0 || (size_t)i >= (size_t)(e - b)) return 0;
    uint8_t *it = b[i];
    if (!it || VT(it) != V_ITEMID || U32(it, O_ITEM_ID) == 0xFFFFFFFFu) return 0;
    *id = U32(it, O_ITEM_ID);
    *label = ms_text((const MsString *)(it + O_ITEM_LABEL), 200);
    return 1;
}

/* "uh_dep" (deployed in the last battle) -> battles + 1, for every unit of the army */
static void convert_battles(void)
{
    if (!cfg_battles || !g_okTags || g_tagsBroken || !squads_ready()) return;
    uint8_t *b = PTR(g_squads, SQ_VEC), *e = PTR(g_squads, SQ_VEC + 8);
    if (!b || e < b || (size_t)(e - b) % O_REC_SIZE || (size_t)(e - b) / O_REC_SIZE > 4096) return;
    int done = 0;
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) {
        uint32_t *mb, *me;
        if (!members_of(r, &mb, &me)) continue;
        for (uint32_t *id = mb; id < me; id++) {
            uint8_t *a = actor_by_id(id);
            if (!a) continue;
            Hist h; container_hist(a + o_tags, &h, NULL, NULL);
            if (!h.marked) continue;
            char rm[512], add[24];
            pick_tags(h.rm, 0, rm, sizeof rm);                             /* the marker and the old count go, the best kill stays */
            snprintf(add, sizeof add, "uh_b_%d", h.battles + 1);
            if (!tags_replace(a, rm, add, 1)) return;
            done++;
        }
    }
    if (done) VLOG(50, "battles: %d units were on the map in the last battle - battle count raised", done);
}

/* ---- 0.6: the page (two layout variants: wide, and compact "_s" for a 1080p screen) ---- */
static int g_cmPage, g_blPage, g_flPage;
static int g_sqRows = CM_ROWS, g_blRows = BL_ROWS, g_flRows = FL_ROWS;     /* cards / rows of the variant in use (counted at bind) */
static CmRow g_rows[CM_MAXSQ]; static int g_nrows;
static ULONGLONG g_observedAt;
static void *g_layoutView; static int g_small;         /* the view the variant was chosen for; 1 = compact */
static int g_pickSquad = -1;                           /* squad shown through the inspector alone (its portrait widget was not found) */

static void set_int(void *view, const char *child, int v) { char b[24]; snprintf(b, sizeof b, "%d", v); set_text(view, child, b); }
static void set_row(void *view, const char *prefix, int row, const char *text) { char id[24]; snprintf(id, sizeof id, "%s%02d", prefix, row); set_text(view, id, text); }
/* text in a colour (the engine's own text tag); Colour=0 writes it plain */
static const char *col(char *out, size_t cap, const char *hex, const char *text)
{
    if (cfg_colour) snprintf(out, cap, "<c(%s)>%s</c>", hex, text); else snprintf(out, cap, "%s", text);
    return out;
}
#define C_RED    "FF5A4A"
#define C_ORANGE "FFA040"
#define C_YELLOW "E6E05A"
#define C_PALE   "B8FFD8"
#define LK "main_menu2/dynamic_campaign/"
/* 0.7: marker bar of a squad card ("cm_sxNN"): bright on the selected squad's card, dim on the others */
#define MARK_ON  "/interface/pages/main/dynamic_campaign/cm_mark_on"
#define MARK_OFF "/interface/pages/main/dynamic_campaign/cm_mark_off"

/* ---- pictures ---- */
typedef struct { MsString s; void *wide; } GPath;      /* engine path: std::string + cached wide copy */
#define PIC_SLOTS 128
static struct { char id[24]; char path[160]; } g_picShown[PIC_SLOTS]; static int g_npic;
static struct { const uint8_t *unit; char path[160]; } g_sqPic[96]; static int g_nsqPic;
static void pics_forget(void) { g_npic = 0; g_nsqPic = 0; }
static void path_zero(GPath *p) { memset(p, 0, sizeof *p); p->s.cap = 15; }

/* image of a picture of the page: path (no extension, as the engine writes them), else the fallback, else none.
   A path the game's files do not have is never handed to the picture. */
static void set_pic(const char *id, const char *path, const char *fallback)
{
    if (!g_okPics || !cfg_portraits || !g_page) return;
    if (!path) path = "";
    int i;
    for (i = 0; i < g_npic && strcmp(g_picShown[i].id, id); i++) ;
    if (i < g_npic && !strcmp(g_picShown[i].path, path)) return;          /* shown already */
    uint8_t *d = page_child(id);
    if (!d) return;
    if (!vt_is_picture(VT(d))) { LOG_CAPPED(3, "page: \"%s\" is not a picture - no image set", id); return; }
    GPath p; path_zero(&p);
    const char *use[2] = { path, fallback ? fallback : "" };
    int shown = 0;
    for (int k = 0; k < 2 && !shown; k++) {
        if (!use[k][0] || strlen(use[k]) >= 160) continue;
        g_pathAssign(&p, use[k], strlen(use[k])); g_pathNorm(&p);
        if (g_pathExists(&p)) shown = 1;
        else { VLOG(16, "page: no picture \"%s\" in the game's files", use[k]); g_pathDtor(&p); path_zero(&p); }
    }
    g_setImage(d + O_PIC_IMG, 0, &p, 0);                                  /* an empty path clears the picture */
    g_pathDtor(&p);
    if (strncmp(id, "cm_sx", 5)) VLOG(24, "page: picture %s%s = \"%s\"%s", id, g_sfx, path, shown ? "" : " (not shown)");
    if (i == g_npic && g_npic < PIC_SLOTS) { snprintf(g_picShown[i].id, sizeof g_picShown[i].id, "%s", id); g_npic++; }
    if (i < g_npic) snprintf(g_picShown[i].path, sizeof g_picShown[i].path, "%s", path);
}

/* 0.34: the icon of a sort button shows the order in use (KIBER's btn_sort_<name>_00..02.tga); a frame button keeps its skin */
static struct { void *btn; const char *name; } g_sortPic[3];
static void sort_pic(int which, const char *id, const char *name)
{
    uint8_t *d = page_child(id);
    if (!d || !V_PBTN || VT(d) != V_PBTN || !g_pbRes || !g_okPics) return;
    if (g_sortPic[which].btn == d && g_sortPic[which].name == name) return;
    char base[120], probe[128];
    snprintf(base, sizeof base, "/interface/skin/game/button/dynamic_campaign/btn_sort_%s", name);
    snprintf(probe, sizeof probe, "%s_00", base);
    g_sortPic[which].btn = d; g_sortPic[which].name = name;
    GPath p; path_zero(&p);
    g_pathAssign(&p, probe, strlen(probe)); g_pathNorm(&p);
    int there = g_pathExists(&p);
    g_pathDtor(&p);
    if (!there) { LOG_CAPPED(3, "page: no sort icon \"%s\"", probe); return; }
    path_zero(&p);
    g_pathAssign(&p, base, strlen(base)); g_pathNorm(&p);
    g_pbRes(d, &p);
    g_pathDtor(&p);
    VLOG(20, "page: %s shows \"%s\"", id, name);
}

/* the engine's own portrait path of a squad record's unit set entry (the placeholder when the mod has no picture for it) */
static void squad_pic(const uint8_t *rec, char *out, size_t cap)
{
    out[0] = 0;
    if (!g_okPics || !cfg_portraits || !g_okRec || !rec) return;
    const uint8_t *unit = PTR(rec, O_REC_UNIT);
    if (!unit || IsBadReadPtr(unit + O_UNIT_NAME, sizeof(MsString))) return;
    for (int i = 0; i < g_nsqPic; i++) if (g_sqPic[i].unit == unit) { snprintf(out, cap, "%s", g_sqPic[i].path); return; }
    GPath p; path_zero(&p);
    g_squadPic(NULL, &p, unit);
    const char *t = ms_text(&p.s, cap - 1);
    if (t && (p.s.cap <= 15 || !IsBadReadPtr(t, p.s.size + 1))) { memcpy(out, t, p.s.size); out[p.s.size] = 0; }
    g_pathDtor(&p);
    if (g_nsqPic < 96) { g_sqPic[g_nsqPic].unit = unit; snprintf(g_sqPic[g_nsqPic].path, sizeof g_sqPic[0].path, "%s", out); g_nsqPic++; }
}

/* localized name of a unit set entry name (squad or vehicle), cut for the table */
static void entry_text(const char *name, char *out, size_t cap, size_t maxc)
{
    char key[160], plain[NAME_MAX_];
    const char *t;
    snprintf(key, sizeof key, "desc/squad/%s", name);
    if (!(t = loc(key))) { snprintf(key, sizeof key, "desc/entity/%s", name); t = loc(key); }
    if (!t) { plain_name(name, plain, sizeof plain); t = plain; }
    clean_name(t, out, cap, maxc);
}
static void entry_name(const uint8_t *rec, char *out, size_t cap, size_t maxc)
{
    out[0] = 0;
    if (!g_okRec) return;
    const uint8_t *unit = PTR(rec, O_REC_UNIT);
    if (!unit || IsBadReadPtr(unit + O_UNIT_NAME, sizeof(MsString))) return;
    const MsString *ns = (const MsString *)(unit + O_UNIT_NAME);
    const char *name = ms_text(ns, NAME_MAX_ - 1);
    if (!name || !ns->size || (ns->cap > 15 && IsBadReadPtr(name, ns->size + 1))) return;
    entry_text(name, out, cap, maxc);
}
/* shown name of a recorded man / vehicle type */
static void unit_text(char type, const char *name, char *out, size_t cap, size_t maxc)
{
    if (!name[0] || !strcmp(name, "-")) { snprintf(out, cap, "-"); return; }
    char key[160], plain[NAME_MAX_];
    snprintf(key, sizeof key, "%s%s", type == 'h' ? "desc/human/" : "desc/entity/", name);
    plain_name(name, plain, sizeof plain);
    const char *t = loc(key);
    if (!t && type == 'h') { snprintf(key, sizeof key, "desc/entity/%s", name); t = loc(key); }   /* 0.44: a man by def name (Terminator) */
    clean_name(t ? t : plain, out, cap, maxc);
}
static const char *army_text(const char *code)
{
    static const struct { const char *c, *n; } a[] = { { "ig", "IMPERIAL GUARD" }, { "tg", "TRAITOR GUARD" }, { "sm", "SPACE MARINES" }, { "csm", "CHAOS SPACE MARINES" } };
    char k[32];
    for (size_t i = 0; i < sizeof a / sizeof a[0]; i++)
        if (!_stricmp(code, a[i].c)) { snprintf(k, sizeof k, "gem_cm_army_%s", a[i].c); return loc_word(k, a[i].n); }   /* 0.32 */
    return code[0] ? code : "-";
}
/* text of a session string, "" when it does not look like one */
static void ses_text(const uint8_t *s, char *out, size_t cap)
{
    const MsString *m = (const MsString *)s;
    const char *t = ms_text(m, cap - 1);
    out[0] = 0;
    if (!t || !m->size || m->size >= cap || (m->cap > 15 && IsBadReadPtr(t, m->size + 1))) return;
    memcpy(out, t, m->size); out[m->size] = 0;
}

/* map point (exe 1.069; every read is checked: a name that is not "point_<c>_<r>" is not used) */
#define O_PT_NAME 0x08                                  /* std::string */
#define O_PT_LAND 0x28                                  /* name object: the world type */
#define TH_MAXPTS 128
static struct { const uint8_t *ses; int games, how; char name[WORLD_MAX_], text[96]; } g_th;

/* The world the THEATRE box names: 1 the point chosen on the map (the world about to be fought over, or the last one),
   2 the last battle on record, 3 the player's headquarters; 0 = GEM CampaignLink gives no names (the box shows "-").
   The points are walked only when the answer changes. */
static int theatre_world(const uint8_t *ses, int games, char *out, size_t cap)
{
    char w[WORLD_MAX_] = "", land[16] = "", nm[32], t[WORLD_MAX_];
    int how = 0;
    if (!g_clTried) worlds_fill(NULL);
    snprintf(out, cap, "-");
    if (!g_clName || !ses) return 0;
    if (g_clName(ses, NULL, w, (int)sizeof w) > 0 && w[0]) how = 1;
    else if (g_clWorld && g_clWorld(ses, -1, w, (int)sizeof w, NULL) > 0 && w[0]) how = 2;
    else if (g_nbat > 0 && g_bat[g_nbat - 1].world[0]) { snprintf(w, sizeof w, "%s", g_bat[g_nbat - 1].world); how = 2; }
    w[WORLD_MAX_ - 1] = 0;
    if (g_th.ses == ses && g_th.how && ((how && g_th.how == how && !strcmp(g_th.name, w)) || (!how && g_th.how == 3 && g_th.games == games))) {
        snprintf(out, cap, "%s", g_th.text);
        return g_th.how;
    }
    const uint8_t *pb = PTR(ses, O_SES_POINTS), *pe = PTR(ses, O_SES_POINTS + 8), *at = NULL;
    if (pb && pe >= pb && O_PT_SIZE && (size_t)(pe - pb) % O_PT_SIZE == 0 && (size_t)(pe - pb) <= 512 * (size_t)O_PT_SIZE) {
        static int col[TH_MAXPTS]; static char mine[TH_MAXPTS]; static const uint8_t *pt[TH_MAXPTS];
        int n = 0, row;
        for (; pb < pe && n < TH_MAXPTS; pb += O_PT_SIZE) {
            ses_text(pb + O_PT_NAME, nm, sizeof nm);
            if (sscanf(nm, "point_%d_%d", &col[n], &row) != 2) continue;
            if (how) {                                  /* which point carries that name */
                t[0] = 0;
                if (g_clName(ses, nm, t, (int)sizeof t) > 0 && !strcmp(t, w)) { at = pb; break; }
                continue;
            }
            const MsString *o = (const MsString *)(pb + O_PT_OWNER + NAMEOBJ_STR);
            const char *ot = ms_text(o, 64);
            mine[n] = ot && o->size == 1 && ot[0] == 'a';
            pt[n++] = pb;
        }
        if (!how) {
            int h = hq_index(n, col, mine);
            if (h >= 0) {
                ses_text(pt[h] + O_PT_NAME, nm, sizeof nm);
                if (g_clName(ses, nm, w, (int)sizeof w) > 0 && w[0]) { at = pt[h]; how = 3; }
            }
        }
    }
    if (!how) return 0;
    if (at) {
        ses_text(at + O_PT_LAND + NAMEOBJ_STR, land, sizeof land);
        for (char *p = land; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '_')) { land[0] = 0; break; }
    }
    g_th.ses = ses; g_th.games = games; g_th.how = how;
    snprintf(g_th.name, sizeof g_th.name, "%s", w);
    theatre_text(w, land, g_th.text, sizeof g_th.text);
    logf_("page: theatre world \"%s\" (%s%s)", g_th.text, how == 1 ? "the point chosen on the map" : how == 2 ? "the last battle on record" : "the headquarters",
          at ? "" : "; its map point was not found, no world type");
    snprintf(out, cap, "%s", g_th.text);
    return how;
}

/* 0.39: a new campaign before the first purchase: the engine has made no squad list yet (no battle played, both pointers NULL).
   That is an army of 0 squads, not "not readable": the page showed ground held 0 and the buy cards no limits until a unit was bought */
static int g_armyIn, g_none = -1;                          /* 0.51: 1 = the engine has just loaded the army (hk_view_event) ; the campaign with this many battles was loaded with nobody in it */
static int squads_none(int games) { return (games == 0 || g_armyIn || g_none == games) && !PTR(g_squads, SQ_VEC) && !PTR(g_squads, SQ_VEC + 8); }
/* the army and the campaign counters now; with rows = 1 also the squad table (g_rows) and the tag history. 0 = not readable yet */
static int snap_now(void *view, Snap *sn, int rows, int *nrowsOut, int *squadsOut, int *emptyOut, int *bestCostOut, char *bestType, char *bestName)
{
    memset(sn, 0, sizeof *sn);
    if (!g_okSession || !squads_ready()) return 0;
    const uint8_t *ses = (const uint8_t *)view + O_VIEW_SESSION;
    sn->games = I32(ses, O_SES_GAMES); sn->won = I32(ses, O_SES_WON);
    sn->kind = g_okAttack ? (U8(ses, O_SES_ATTACK) ? 'a' : 'd') : 0;
    if (sn->games < 0 || sn->games > 100000 || sn->won < 0 || sn->won > sn->games) return 0;
    const uint8_t *pb = PTR(ses, O_SES_POINTS), *pe = PTR(ses, O_SES_POINTS + 8);
    if (pb && pe >= pb && (size_t)(pe - pb) % O_PT_SIZE == 0 && (size_t)(pe - pb) <= 512 * (size_t)O_PT_SIZE)
        for (; pb < pe; pb += O_PT_SIZE) {
            const MsString *o = (const MsString *)(pb + O_PT_OWNER + NAMEOBJ_STR);
            const char *ot = ms_text(o, 64);
            sn->points++;
            if (ot && o->size == 1 && ot[0] == 'a') sn->ground++;                    /* team "a" = the player */
        }
    if (!sn->points) return 0;                                            /* 0.15: no map yet = the empty session a page starts with, not a campaign */
    if (g_okFields) { ses_text(ses + O_SES_NAME, sn->name, sizeof sn->name); if (!sn->name[0]) return 0; }
    if (!sn->name[0]) strcpy(sn->name, "campaign");
    int nrows = 0, squads = 0, empty = 0, bestCost = 0;
    uint8_t *b = PTR(g_squads, SQ_VEC), *e = PTR(g_squads, SQ_VEC + 8);
    if ((!b && !squads_none(sn->games)) || e < b || (size_t)(e - b) % O_REC_SIZE || (size_t)(e - b) / O_REC_SIZE > 4096) return 0;
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) {
        uint32_t *mb, *me;
        if (!members_of(r, &mb, &me)) continue;
        CmRow row; memset(&row, 0, sizeof row);
        row.rec = r; row.id = I32(r, 0); row.order = (int)((r - b) / O_REC_SIZE); row.stage = g_okRec ? I32(r, O_REC_STAGE) : 0;
        int any = 0;
        char un[NAME_MAX_]; rec_unit_name(r, un, sizeof un);
        int ne = not_emp(un);                                             /* 0.17: an ammo crate / trailer is no emplacement */
        for (uint32_t *m = mb; m < me; m++) {
            if (*m == 0xFFFFFFFFu) { row.places++; continue; }             /* an empty place: a man lost and not replaced */
            any = 1;
            uint8_t *a = actor_by_id(m);
            if (!a) { sn->unres++; continue; }
            uint8_t f = U8(a, O_ENT_FLAGS);
            if (f & ENT_VEHICLE) {
                int em = !ne && has_tag(a, cfg_emptag);
                char ty, nm[NAME_MAX_]; unit_token(a, &ty, nm);
                if (em && not_emp(nm)) em = 0;
                if (is_asman(nm)) row.men++;                               /* 0.44: a Terminator counts with the men */
                else if (is_spawner(nm)) ;                                 /* 0.18: a crate / trailer / spawner body inside a real squad: not counted */
                else if (em) row.emp++; else row.veh++;
            } else if (f & ENT_HUMAN) row.men++;
            uint8_t *st = PTR(a, O_STATS);
            if (st) { row.inf += I32(st, STAT_INF); row.vk += I32(st, STAT_VEH); }
            if (rows && g_okTags) {
                Hist h; container_hist(a + o_tags, &h, NULL, NULL);
                if (h.battles > row.battles) row.battles = h.battles;
                if (h.kcost > bestCost) { bestCost = h.kcost; *bestType = h.ktype; memcpy(bestName, h.kname, NAME_MAX_); }
            }
        }
        if (!any) continue;                                               /* an emptied record: the engine does not save it either */
        empty += row.places;
        row.places += row.men;                                            /* places for men = living men + empty places */
        int sp = is_spawner(un);                                          /* 0.16: a call-in is no vehicle */
        squads++; sn->men += row.men; sn->veh += sp ? 0 : row.veh; sn->emp += sp ? 0 : row.emp; sn->kinf += row.inf; sn->kveh += row.vk;
        if (rows && nrows < CM_MAXSQ) g_rows[nrows++] = row;
    }
    if (rows) { *nrowsOut = nrows; *squadsOut = squads; *emptyOut = empty; *bestCostOut = bestCost; }
    sn->squads = squads;
    sn->valid = 1;
    return 1;
}

/* 0.45: the army as the page has it: the squads, their places and the men in them (0.51). 0 = not readable: *out is as before */
static int army_read(Army *out)
{
    static Army t;
    if (!g_okRec || !squads_ready()) return 0;
    uint8_t *b = PTR(g_squads, SQ_VEC), *e = PTR(g_squads, SQ_VEC + 8);
    if (e < b || (!b && e) || (size_t)(e - b) % O_REC_SIZE || (size_t)(e - b) / O_REC_SIZE > 4096) return 0;
    t.men = t.sq = t.pl = 0;
    for (uint8_t *r = b; r < e; r += O_REC_SIZE) {
        uint32_t *mb, *me; int any = 0;
        if (!members_of(r, &mb, &me)) continue;
        for (uint32_t *m = mb; m < me; m++) any |= *m != NOBODY;
        if (!any) continue;                                               /* an emptied record: the engine does not save it either */
        if (t.sq == SQD_MAX || t.pl + (int)(me - mb) > PLC_MAX) return 0;
        Sqd *s = &t.s[t.sq]; s->p0 = t.pl; s->np = (int)(me - mb);
        char sq[NAME_MAX_]; rec_unit_name(r, sq, sizeof sq); rec_entry_name(r, s->unit, sizeof s->unit);
        for (uint32_t *m = mb; m < me; m++) {
            Plc *p = &t.p[t.pl++]; uint8_t *a = actor_by_id(m);
            p->id = *m; p->battles = 0; p->man = -1; p->kind = p->off = 0;
            if (!a) continue;
            uint8_t vf = U8(a, O_ENT_FLAGS);
            char type, low[NAME_MAX_];
            unit_token(a, &type, low);
            int asman = is_asman(low);                                    /* men only (Terminators and Ogryns are men) */
            p->kind = (vf & ENT_HUMAN) || asman ? 'h' : 'v';
            p->off = (side_tags(a) & TG_MARKS) != 0;                      /* 0.52: the men's too */
            if (g_okTags) {
                Hist h;
                container_hist(a + o_tags, &h, NULL, NULL);
                p->battles = h.battles + h.marked;                        /* + the last battle, not counted yet */
                if ((vf & ENT_HUMAN) && h.krieg_wave) continue;           /* no missing-man loss for a temporary wave */
            }
            if (p->kind != 'h' || !strcmp(low, "-") || not_lost(low) || is_spawner(low)) continue;
            if (t.men == PRE_MAX) return 0;
            PreMan *q = &t.m[t.men]; const uint8_t *st = PTR(a, O_STATS);
            memset(q, 0, sizeof *q);
            q->id = *m; q->sq = t.sq; q->battles = p->battles; q->kills = st ? I32(st, STAT_INF) + I32(st, STAT_VEH) : 0;
            memcpy(q->name, low, NAME_MAX_); memcpy(q->squad, sq, NAME_MAX_); strcpy(q->pic, "-");
            if (vf & ENT_HUMAN) { breed_pic(a, q->pic, sizeof q->pic); soldier_name(a, q->pname, sizeof q->pname); }
            p->man = (short)t.men++;
        }
        t.sq++;
    }
    out->men = t.men; out->sq = t.sq; out->pl = t.pl;
    memcpy(out->m, t.m, sizeof t.m[0] * (size_t)t.men); memcpy(out->s, t.s, sizeof t.s[0] * (size_t)t.sq); memcpy(out->p, t.p, sizeof t.p[0] * (size_t)t.pl);
    return 1;
}
/* the army before a battle */
static void pre_capture(const Snap *cur)
{
    if (!army_read(&g_pre)) return;
    g_preGames = cur->games; memcpy(g_preCamp, cur->name, sizeof g_preCamp);
}
/* and the check after it */
static int army_lost(Battle *nb, int refill, int *back, int *byname)
{
    int na = army_lost_core(nb, refill, back, byname);
    for (int i = na > 0 ? g_nfall - na : g_nfall; i < g_nfall; i++)
        VLOG(200, "loss (army check): man %s \"%s\" (squad %s, portrait %s) is gone from the army", g_fall[i].name, g_fall[i].pname, g_fall[i].squad, g_fall[i].pic);
    return na;
}
/* 0.21: the vehicles in the army that came back, against the lost vehicles of battle n: after army_lost, which gives them the ids of now. 1 = the
   record changed */
static int hulls_back(int n)
{
    static uint32_t id[PLC_MAX]; int k = 0;
    for (int i = 0; i < g_aft.pl; i++) if (g_aft.p[i].id != NOBODY && g_aft.p[i].kind != 'h') id[k++] = g_aft.p[i].id;
    return hulls_core(n, id, k);
}

/* looks at the army on page events (at most 5 times a second): this is what notices a fought battle and writes the record */
static Settle g_settle, g_oldSettle;
static int g_bindSeen, g_armyOf;                           /* 0.20: g_armyOf = the battle whose army numbers are still to come */
static int g_seen, g_aftOk;                                /* 0.51: the army that came back was 0 not seen, 1 seen on the page, 2 read as it was loaded ; g_aft holds it */
static Snap g_armyBase, g_firstLook;                        /* 0.50: g_firstLook = its numbers then, before a click */
static int g_held, g_dirty, g_heldAt = -1; static ULONGLONG g_savedAt;    /* 0.51: the record's file can not be read now, nothing is written ; something is still to be written ; the battles fought when g_aft was read with the file still held */
/* 0.51: the army that came back is read seconds after the battle is written: the game can end, or the page be left for another campaign, before that. Until
   then the record holds what the check needs: a = the battle, q = a squad of before it, p = its places, k = the places of the battle's cards */
static Army g_rdA; static char g_rdO[PLC_MAX]; static uint32_t g_rdB[PLC_MAX]; static int g_rdNo, g_rdNb, g_rdKi, g_rdKv, g_rdK;
static void pend_save(FILE *f, const char *campaign)
{
    const Army *a = &g_pre; char s1[NAME_MAX_], s2[NAME_MAX_], s3[64], s4[PNAME_MAX_];
    if (!g_armyOf || g_preGames != g_armyOf - 1 || strcmp(g_preCamp, campaign) || !g_nbat || g_bat[g_nbat - 1].n != g_armyOf) return;
    fprintf(f, "a\t%d\t%d\t%d\t%d\t%d\n", g_armyOf, g_nOff, g_nBid, g_armyBase.kinf, g_armyBase.kveh);
    for (int i = 0; i < a->sq; i++) {
        tok_name(a->s[i].unit, s1);
        fprintf(f, "q\t%s\n", s1);
        for (int k = a->s[i].p0; k < a->s[i].p0 + a->s[i].np; k++) {
            const Plc *p = &a->p[k];
            fprintf(f, "p\t%x\t%x\t%d\t%c\t%d\t%d", p->id, k < g_nBid ? g_bid[k] : NOBODY, p->battles, p->kind ? p->kind : '-', p->off, k < g_nBid && g_off[k]);
            if (p->man >= 0) {
                const PreMan *m = &a->m[p->man];
                tok_name(m->name, s1); tok_name(m->squad, s2); tok_cap(m->pic, s3, sizeof s3); pname_tok(m->pname, s4);
                fprintf(f, "\t%d\t%s\t%s\t%s\t%s", m->kills, s1, s2, s3, s4);
            }
            fputc('\n', f);
        }
    }
    for (int k = 0; k < g_nfall; k++) if (g_fall[k].n == g_armyOf) fprintf(f, "k\t%d\t%d\t%d\t%x\n", g_fall[k].seat.sq, g_fall[k].seat.pl, g_fall[k].seat.nsq, g_fall[k].seat.id);
}
static void pend_line(const char *line)
{
    Army *a = &g_rdA; int of, old, off; char pn[PNAME_MAX_];
    if (line[0] == 'a' && sscanf(line, "a\t%d\t%d\t%d\t%d\t%d", &of, &g_rdNo, &g_rdNb, &g_rdKi, &g_rdKv) == 5) {
        a->sq = a->pl = a->men = g_rdK = 0; g_rdOf = of; memset(g_rdO, 0, sizeof g_rdO); memset(g_rdB, 0xFF, sizeof g_rdB);
    } else if (!g_rdOf) return;
    else if (line[0] == 'q' && a->sq < SQD_MAX) {
        Sqd *s = &a->s[a->sq++]; memset(s, 0, sizeof *s); s->p0 = a->pl;
        if (sscanf(line, "q\t%95s", s->unit) != 1) g_rdOf = 0;
    } else if (line[0] == 'p' && a->sq && a->pl < PLC_MAX) {
        Plc *p = &a->p[a->pl]; PreMan m; memset(&m, 0, sizeof m); memset(p, 0, sizeof *p); p->man = -1;
        int n = sscanf(line, "p\t%x\t%x\t%d\t%c\t%d\t%d\t%d\t%95s\t%95s\t%63s\t%63s", &p->id, &g_rdB[a->pl], &p->battles, &p->kind, &old, &off, &m.kills, m.name, m.squad, m.pic, pn);
        if (n != 6 && n != 11) { g_rdOf = 0; return; }
        if (p->kind == '-') p->kind = 0;
        p->off = (char)old; g_rdO[a->pl] = (char)off;
        if (n == 11 && a->men < PRE_MAX) { pname_untok(pn, m.pname); m.id = p->id; m.battles = p->battles; m.sq = a->sq - 1; p->man = (short)a->men; a->m[a->men++] = m; }
        a->pl++; a->s[a->sq - 1].np++;
    } else if (line[0] == 'k') {
        while (g_rdK < g_nfall && g_fall[g_rdK].n != g_rdOf) g_rdK++;
        if (g_rdK < g_nfall) { Seat *t = &g_fall[g_rdK++].seat; if (sscanf(line, "k\t%hd\t%hd\t%hd\t%x", &t->sq, &t->pl, &t->nsq, &t->id) != 4) memset(t, 0, sizeof *t); }
    }
}
/* the record says that the army of its newest battle is still to come: on as if this were the session it was fought in */
static int g_late;                                                        /* 1 = the check comes from the file: the campaign can have been opened somewhere else since */
static void pend_take(const Snap *cur)
{
    if (!g_rdOf || g_rdOf != cur->games || !g_last.valid || g_last.games != cur->games || !g_nbat || g_bat[g_nbat - 1].n != g_rdOf) return;
    g_pre = g_rdA; g_preGames = cur->games - 1; memcpy(g_preCamp, cur->name, sizeof g_preCamp);
    g_nOff = g_rdNo; g_nBid = g_rdNb; memcpy(g_off, g_rdO, sizeof g_off); memcpy(g_bid, g_rdB, sizeof g_bid);
    g_armyOf = cur->games; g_armyBase = g_last; g_armyBase.kinf = g_rdKi; g_armyBase.kveh = g_rdKv; g_seen = g_heldAt == cur->games ? 2 : 0; g_late = 1;
}
/* while the record is held: g_heldLow = the fewest battles seen (what the file has beyond them is another campaign's or a later save's), g_heldBase = the
   last look before the newest battle, g_preHeld = the army on the page, for the next battle (g_pre is still needed for the one before) */
static int g_heldLow = -1, g_preHeldGames = -1; static Snap g_heldBase; static Army g_preHeld;
static void held_battle(const Snap *cur, const Snap *prev)                /* a look with a battle more than the last one, the record was held at that one */
{
    g_heldBase = *prev;
    EnterCriticalSection(&g_accLock);
    g_hAcc.calls = 0;
    if (g_acc.calls && g_acc.games == prev->games && !strcmp(g_acc.owner, cur->name)) { g_hAcc = g_acc; memset(&g_acc, 0, sizeof g_acc); }
    LeaveCriticalSection(&g_accLock);
    if (g_preGames != prev->games && g_preHeldGames == prev->games) { g_pre = g_preHeld; g_preGames = prev->games; }
    g_preHeldGames = -1;
}
/* the record can be read again */
static void held_over(const Snap *cur, const Snap *prev)
{
    int old = g_heldLow >= 0 && g_last.valid && g_last.games > g_heldLow;
    if (old) {                                                            /* as an older save, seen while it was held */
        int k = 0;
        for (int i = 0; i < g_nbat; i++) if (g_bat[i].n <= g_heldLow) g_bat[k++] = g_bat[i];
        g_nbat = k; k = 0;
        for (int i = 0; i < g_nfall; i++) if (g_fall[i].n <= g_heldLow) g_fall[k++] = g_fall[i];
        g_nfall = k; g_rdOf = 0; g_last = *prev;
    }
    if (g_heldBase.valid && g_heldBase.games == cur->games - 1 && (old || !g_last.valid || g_last.games <= g_heldBase.games)) g_last = g_heldBase;      /* the numbers before the battle that is still to be written */
}
/* another campaign is opened while a battle of this one is still to be written: what it needs waits here */
static struct { int on, preGames, aftOk, at, low; Snap last, base, first; Army pre, aft; } g_st;
static void held_put(void)
{
    if (!g_held || !g_heldBase.valid || g_heldBase.games != g_last.games - 1) return;
    g_st.on = 1; g_st.preGames = g_preGames; g_st.aftOk = g_aftOk; g_st.at = g_heldAt; g_st.low = g_heldLow; g_st.last = g_last; g_st.base = g_heldBase; g_st.first = g_firstLook; g_st.pre = g_pre; g_st.aft = g_aft;
}
static int held_get(const Snap *cur, Snap *prev)
{
    if (!g_st.on || strcmp(g_st.last.name, cur->name)) return 0;
    g_st.on = 0; if (g_st.last.games != cur->games) return 0;
    g_preGames = g_st.preGames; memcpy(g_preCamp, cur->name, sizeof g_preCamp); g_aftOk = g_st.aftOk; g_heldAt = g_st.at; g_heldLow = g_st.low; *prev = g_st.last; g_heldBase = g_st.base; g_firstLook = g_st.first; g_pre = g_st.pre; g_aft = g_st.aft;
    return 1;
}
/* new men stand beside men who were in a battle: RESUPPLY since the army came back */
static int late_new(int bn)
{
    static short to[SQD_MAX], of[SQD_MAX], dead[PLC_MAX]; const Army *a = &g_pre, *n = &g_aft; const int marks = g_nOff == a->sq && g_nBid == a->pl;
    memset(dead, 0, sizeof dead);
    for (int k = 0; k < g_nfall; k++) if (g_fall[k].n == bn) { int st = seat_of(a, &g_fall[k]); if (st >= 0) dead[st] = (short)(k + 1); }
    sq_match(a, n, 0, dead, to, of);
    for (int i = 0; i < a->sq; i++) {
        int was = 0, not = 0;
        for (int k = 0; to[i] >= 0 && k < a->s[i].np; k++) {
            const Plc *p = &a->p[a->s[i].p0 + k], *q = &n->p[n->s[to[i]].p0 + k];
            if (q->id == NOBODY) continue;
            if (p->id == NOBODY || (marks && g_bid[a->s[i].p0 + k] != NOBODY && g_bid[a->s[i].p0 + k] != q->id)) return 1;
            if (q->kind) { was |= q->battles == p->battles + 1; not |= q->battles != p->battles + 1; }
        }
        if (was && not) return 1;
    }
    return 0;
}
static void observe(void *view, int atBind)
{
    Snap cur;
    int loaded = 0;
    ULONGLONG t = GetTickCount64();
    if (atBind) g_bindSeen = 1;                                           /* 0.15: a page is bound before its campaign is loaded: the bind is remembered */
    static size_t was; size_t len = squads_ready() ? (size_t)(PTR(g_squads, SQ_VEC + 8) - PTR(g_squads, SQ_VEC)) : 0;   /* 0.51: a squad more or less is looked at at once */
    if (!cfg_record || (!atBind && !g_armyIn && len == was && t - g_observedAt < 200)) return;
    g_observedAt = t; was = len;
    if (!snap_now(view, &cur, 0, NULL, NULL, NULL, NULL, NULL, NULL)) return;
    if (g_armyIn && !cur.squads) g_none = cur.games;
    if (strcmp(cur.name, g_storeName) || g_held) {                        /* another campaign (or the first look) */
        if (g_dirty && !g_held) store_save(g_storeName);
        int same = !strcmp(cur.name, g_storeName) && g_held; Snap prev = g_last;
        if (!same) { held_put(); g_heldAt = g_heldLow = g_preHeldGames = -1; g_heldBase.valid = 0; same = held_get(&cur, &prev); }
        else if (prev.valid && cur.games == prev.games + 1) held_battle(&cur, &prev);
        g_dirty = 0; g_held = !store_load(cur.name);
        if (!g_held && same) held_over(&cur, &prev);
        if (g_hAcc.calls && !strcmp(g_hAcc.owner, cur.name) && g_hAcc.games >= cur.games) g_hAcc.calls = 0;      /* an older save since */
        EnterCriticalSection(&g_accLock);                                 /* 0.15: the kill hook's data stays: it knows its campaign */
        memset(g_storeName, 0, sizeof g_storeName); strncpy(g_storeName, cur.name, sizeof g_storeName - 1);
        LeaveCriticalSection(&g_accLock);
        g_blPage = g_flPage = 0; loaded = 1; memset(&g_settle, 0, sizeof g_settle); memset(&g_oldSettle, 0, sizeof g_oldSettle); g_armyOf = g_seen = 0;
        if (g_held) {                                                     /* 0.51: another program has it: again at the next look */
            LOG_CAPPED(3, "record: the record file of \"%s\" is there but can not be read now - nothing is written until it can", cur.name);
            if (g_bindSeen && g_acc.games == cur.games) acc_drop(cur.name);                                  /* a battle that was left */
            if (g_heldLow < 0 || cur.games < g_heldLow) g_heldLow = cur.games;
            if (g_heldAt != cur.games) g_heldAt = -1;                     /* an older save since: that army is not this battle's */
            if (g_armyIn && g_heldAt < 0) { g_heldAt = cur.games; g_aftOk = army_read(&g_aft); g_firstLook = cur; }          /* the army as it was loaded: for the check, once the record can be read */
            g_last = cur;                                                 /* the kill hook asks which battle it is */
            if (!cfg_armycheck || !cur.squads || cur.unres) return;
            if (g_preGames != cur.games - 1 || strcmp(g_preCamp, cur.name)) pre_capture(&cur); else if (army_read(&g_preHeld)) g_preHeldGames = cur.games;   /* not over the army of a battle that is still to be written */
            return;
        }
        VLOG(20, "record: campaign \"%s\": %d battles and %d losses on file", cur.name, g_nbat, g_nfall);
        pend_take(&cur);
    }
    if (g_last.valid && cur.games > g_last.games) {                       /* a battle is back */
        /* 0.20: written at once. Its losses and kills are the kill hook's and need no army. Waiting for the army (0.15) lost a whole
           battle when the player left the campaign before the page had looked again (Alex, Dec 11 2026). The army's numbers follow below. */
        if (cur.unres || !cur.squads) logf_("record: battle %d is back before the army (it reads %d squads, %d men, %d vehicles, %d members not there yet) - written now, the army's numbers follow",
                                            cur.games, cur.squads, cur.men, cur.veh, cur.unres);
        g_armyOf = cur.games; g_armyBase = g_last; memset(&g_settle, 0, sizeof g_settle); g_seen = g_heldAt == cur.games ? 2 : 0; g_late = 0;
    }
    g_heldAt = -1;
    int ab = g_bindSeen;
    g_bindSeen = 0;
    int ch = observe_core(&cur, (long long)time(NULL), ab);
    Battle *nb = g_nbat ? &g_bat[g_nbat - 1] : NULL;
    if (g_armyOf && (!nb || nb->n != g_armyOf || cur.games != g_armyOf)) g_armyOf = 0;
    int hp = hull_pending(cur.games);                                     /* 0.21: lost vehicles not yet checked against the army (also from an earlier session) */
    if ((g_armyOf || hp) && g_seen != 2 && (g_armyIn || (cur.squads && (!g_seen || (g_seen == 1 && g_firstLook.unres))))) { g_aftOk = army_read(&g_aft); g_firstLook = cur; g_seen = 1 + g_armyIn; }
    /* the engine says that it has loaded, or (it never said so) it stands still. An army of 0 squads is believed at the engine's word only */
    if ((g_armyOf || hp) && g_seen && (g_seen == 2 || settle_step(&g_settle, &cur, t))) {
        if (g_armyOf) {                                                   /* 0.20: the newest battle's army */
            int kinf = nb->kinf, kveh = nb->kveh;
            const Snap *a = &g_firstLook;                                 /* 0.50 */
            if (nb->check == 4) {                                         /* a battle the kill hook did not see: its kills are the counters' */
                kinf = a->kinf > g_armyBase.kinf ? a->kinf - g_armyBase.kinf : 0;
                kveh = a->kveh > g_armyBase.kveh ? a->kveh - g_armyBase.kveh : 0;
            }
            if (nb->men1 != a->men || nb->veh1 != a->veh || nb->kinf != kinf || nb->kveh != kveh) { nb->men1 = a->men; nb->veh1 = a->veh; nb->kinf = kinf; nb->kveh = kveh; ch |= 1; }
            VLOG(20, "record: battle %d: the army has loaded (men %d -> %d, vehicles %d -> %d ; %s)", nb->n, nb->men0, nb->men1, nb->veh0, nb->veh1, g_seen == 2 ? "read as the engine loaded it" : "first look on the page");
            int other = g_nOff && (g_nOff != g_pre.sq || g_nBid != g_pre.pl);                               /* 0.51: a squad came or went after the last look on the page */
            if (cfg_armycheck && g_preGames == g_armyOf - 1 && !strcmp(g_preCamp, cur.name) && g_aftOk && !other) {   /* 0.45 */
                int back, byname, na = army_lost(nb, g_seen == 1 || (g_late && late_new(nb->n)), &back, &byname);
                if (na >= 0) ch |= 1;                                     /* names and ids of the cards may be others now */
                if (na > 0 || back) { ch |= 3; g_flPage = 0; }
                logf_("record: battle %d: army check: %d men in %d squads before it, %d in %d after it, %d lost that the kill log did not hold, %d on the kill log but alive (or twice), %d matched by the name only, %d went over to the enemy, %d back under the id of the battle, %d under another%s", nb->n, g_pre.men, g_pre.sq,
                      g_aft.men, g_aft.sq, na > 0 ? na : 0, back, byname, g_over, g_idSame, g_idOther, na < 0 ? " (this is not the army of before: nothing changed)" : "");
            } else if (cfg_armycheck) logf_("record: battle %d: army check skipped (%s ; %d squads with %d places in the battle, %d with %d before it)", nb->n, !g_aftOk ? "the army could not be read" :
                                            other && g_preGames == g_armyOf - 1 ? "the army is not the one of the last look" : "no look at the army before it in this session", g_nOff, g_nBid, g_pre.sq, g_pre.pl);
            g_preGames = -1;
            g_armyOf = 0;
        }
        if (hp && g_aftOk && hulls_back(cur.games)) { ch |= 1; g_flPage = 0; }
        g_seen = 0;
    }
    if (cfg_armycheck && !g_armyOf && cur.squads && !cur.unres && cur.games == g_last.games) {
        pre_capture(&cur);                                                /* 0.45: the men before the next battle */
        if (g_recOld && g_preGames == cur.games && (g_armyIn || settle_step(&g_oldSettle, &cur, t))) {   /* 0.50 */
            int out = cards_fix(g_pre.m, g_pre.men);
            g_recOld = 0;
            ch |= 1;                                                      /* 0.51: also without a wrong card: looked at once is enough */
            if (out) g_flPage = 0;
            logf_("record: written by an older version: %d card(s) of the fallen were wrong and are gone", out);
        }
    }
    atBind = ab;
    if (atBind || loaded || (ch & 3) == 3) {                              /* 0.10: battles without a world ask GEM CampaignLink */
        int nw = worlds_fill((const uint8_t *)view + O_VIEW_SESSION);
        if (nw) { ch |= 1; VLOG(40, "worlds: %d battle(s) of the record got their world from GEM CampaignLink", nw); }
    }
    if ((ch & 3) == 3) {
        const Battle *b = &g_bat[g_nbat - 1];
        int named = 0, withSquad = 0, withPic = 0;
        for (int i = g_nfall - 1; i >= 0 && g_fall[i].n == b->n; i--) { named++; withSquad += strcmp(g_fall[i].squad, "-") != 0; withPic += strcmp(g_fall[i].pic, "-") != 0; }
        logf_("record: battle %d %s | %s | world %s | lost: %d men, %d vehicles, %d emplacements | army (not used for losses, spawners left out) men %d -> %d, vehicles %d -> %d | ground %d -> %d | kills %d / %d (from the %s) | %d cards of the fallen (%d with their squad, %d with a portrait)",
              b->n, b->won < 0 ? "(result not known)" : b->won ? "won" : "lost", b->kind == 'a' ? "attack" : b->kind == 'd' ? "defence" : "attack / defence not known", b->world[0] ? b->world : "not known", lost_men(b), lost_veh(b), lost_emp(b), b->men0, b->men1, b->veh0, b->veh1, b->ground0, b->ground1, b->kinf, b->kveh,
              b->check == 2 ? "kill hook" : "counters", named, withSquad, withPic);
        g_blPage = g_flPage = 0;
    }
    if (ch & 4) VLOG(20, "record: kill hook data dropped - the page came back with no new battle result");
    if (ch & 1) g_dirty = 1;
    if (g_dirty && ((ch & 1) || t - g_savedAt > 3000)) {                  /* 0.51: tried again until it is written */
        g_savedAt = t;
        if (store_save(cur.name)) g_dirty = 0; else LOG_CAPPED(3, "record: could not write the record file in %s - tried again at the next looks", g_storeDir);
    }
}

/* ---- layout variant ---- */
static BOOL CALLBACK enum_win(HWND w, LPARAM lp)
{
    DWORD pid = 0; RECT r; int *best = (int *)lp;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(w) || !GetClientRect(w, &r)) return TRUE;
    int cw = r.right - r.left, ch = r.bottom - r.top;
    if ((long long)cw * ch > (long long)best[0] * best[1]) { best[0] = cw; best[1] = ch; }
    return TRUE;
}
/* the wide page needs the campaign view of a 2560 x 1440 screen (about 2510 x 765); anything smaller gets the compact one,
   made for 1920 x 1080 (about 1870 x 550) */
static void choose_layout(void *view)
{
    char small[56]; snprintf(small, sizeof small, "%s_s", cfg_panel);
    uint8_t *wide = find_child(view, cfg_panel), *cmp = find_child(view, small);
    int sz[2] = { 0, 0 };
    EnumWindows(enum_win, (LPARAM)sz);
    int useSmall = cfg_layout == 2 || (cfg_layout != 1 && sz[0] > 0 && (sz[0] < 2480 || sz[1] < 1390));
    if (useSmall && !cmp) useSmall = 0;
    if (!useSmall && !wide && cmp) useSmall = 1;
    g_layoutView = view; g_small = useSmall;
    strcpy(g_sfx, useSmall ? "_s" : "");
    g_page = useSmall ? cmp : wide;
    pics_forget();
    g_sqRows = g_blRows = g_flRows = 0;
    if (g_page) {
        char id[24];
        for (int i = 1; i <= CM_MAXCARDS; i++) {
            snprintf(id, sizeof id, "cm_sc%02d", i); if (g_sqRows == i - 1 && page_child(id)) g_sqRows = i;
            snprintf(id, sizeof id, "cm_bn%02d", i); if (g_blRows == i - 1 && page_child(id)) g_blRows = i;
            snprintf(id, sizeof id, "cm_fc%02d", i); if (g_flRows == i - 1 && page_child(id)) g_flRows = i;
        }
    }
    if (!g_sqRows) g_sqRows = 1;
    if (!g_blRows) g_blRows = 1;
    if (!g_flRows) g_flRows = 1;
    VLOG(12, "page: game window %d x %d -> %s layout (Layout=%d): %d squad cards, %d battle rows, %d cards of the fallen%s", sz[0], sz[1],
         useSmall ? "compact" : "wide", cfg_layout, g_sqRows, g_blRows, g_flRows, g_page ? "" : " | NO page of that name in the layout");
}

/* ---- squad pick ---- */
static uint8_t *find_portrait(uint8_t *dlg, int squad, int depth, int *budget)
{
    if (!dlg || depth > 32 || --*budget < 0) return NULL;
    void **vt = VT(dlg);
    if ((vt == V_VETP || vt == V_STAGEP) && I32(dlg, O_PORTRAIT_SQUAD) == squad) return dlg;
    uint8_t **b = (uint8_t **)PTR(dlg, O_DLG_KIDS), **e = (uint8_t **)PTR(dlg, O_DLG_KIDS + 8);
    if (!b || e < b || (size_t)(e - b) > 4096) return NULL;
    for (; b < e; b++) { uint8_t *r = find_portrait(*b, squad, depth + 1, budget); if (r) return r; }
    return NULL;
}
/* selects a squad as a click on its portrait would: SelectPortrait(view, portrait, 1). A squad whose portrait widget is not in
   the page's tree is shown in the inspector alone (ShowSquad), with nothing selected on the army page. */
static void select_squad(void *view, int squad)
{
    if (!cfg_select || squad < 0 || !squads_ready() || !squad_record(squad)) return;
    int budget = 40000;
    LARGE_INTEGER t0, t1, fq; QueryPerformanceCounter(&t0);
    uint8_t *mainp = find_child(view, cfg_main);
    uint8_t *p = (g_okKids && mainp) ? find_portrait(mainp, squad, 0, &budget) : NULL;
    if (!p && g_okKids) p = find_portrait(view, squad, 0, &budget);
    QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&fq);
    if (p) {
        ((SelectPortraitFn)g_selectPortrait)(view, p, 1);
        g_pickSquad = -1;
        VLOG(40, "select: squad %d through its portrait (%d dialogs walked, %lld microseconds)", squad, 40000 - budget,
             fq.QuadPart ? (long long)((t1.QuadPart - t0.QuadPart) * 1000000 / fq.QuadPart) : -1LL);
        return;
    }
    uint8_t *insp = PTR(view, O_VIEW_INSP);
    if (!insp || !g_okMember || VT(insp) != V_INSP) { LOG_CAPPED(3, "select: squad %d has no portrait on the army page and the inspector is not the known one - not selected", squad); return; }
    if (PTR(view, O_VIEW_SEL)) ((SelectPortraitFn)g_selectPortrait)(view, NULL, 0);
    int32_t id = squad;
    ((ShowSquadFn)g_showSquad)(insp, &id);
    g_pickSquad = squad;
    VLOG(40, "select: squad %d has no portrait widget (%s) - shown in the inspector alone", squad, g_okKids ? "not in the page's tree" : "child list not known");
}

static void fill_page(void *view, int selSquad)
{
    char buf[256], nm[96], t[64], id[24], path[200];
    int nrows = 0, squads = 0, empty = 0, bestCost = 0, top = -1; char bestType = 0, bestName[NAME_MAX_] = "";
    Snap sn;
    int ok = snap_now(view, &sn, 1, &nrows, &squads, &empty, &bestCost, &bestType, bestName);
    /* header and theatre */
    if (g_okSession && g_okFields) {
        const uint8_t *ses = (const uint8_t *)view + O_VIEW_SESSION;
        char name[UH_CAMP_MAX], army[64], enemy[64], diff[64], world[160], sector[160], grade[160];     /* 0.39: room for Russian / Ukrainian, two bytes a letter */
        ses_text(ses + O_SES_NAME, name, sizeof name);
        ses_text(ses + O_SES_ARMY + NAMEOBJ_STR, army, sizeof army);
        ses_text(ses + O_SES_ENEMY + NAMEOBJ_STR, enemy, sizeof enemy);
        ses_text(ses + O_SES_DIFF + NAMEOBJ_STR, diff, sizeof diff);
        world_of(name, world, sizeof world, sector, sizeof sector, grade, sizeof grade);
        theatre_world(ses, I32(ses, O_SES_GAMES), world, sizeof world);     /* 0.12: a real world, or "-"; the sector stays made up */
        {   /* 0.13: tithe grade = the economy level of the campaign */
            static const char *const lk[] = { "resources/low", "resources/standard", "resources/high", "resources/very_high" };
            static int lastRes = -2;
            int res = g_okRes ? I32(ses, O_SES_RES) : -1;
            tithe_text(res, res >= 0 && res <= 3 ? loc(lk[res]) : NULL, grade, sizeof grade);
            if (res != lastRes) { lastRes = res; logf_("page: tithe grade \"%s\" (resources level %d)", grade, res); }
        }
        for (char *p = name; *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
        for (char *p = diff; *p; p++) if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
        set_text(view, "cm_h_name", name[0] ? name : "-");
        snprintf(buf, sizeof buf, "%s  //  %s  //  %s", army_text(army), army_text(enemy), diff[0] ? diff : "-");
        set_text(view, "cm_h_sides", buf);
        set_text(view, "cm_d_world", world); set_text(view, "cm_d_sector", sector); set_text(view, "cm_d_grade", grade);
        set_text(view, "cm_d_garrison", army_text(army)); set_text(view, "cm_d_threat", col(buf, sizeof buf, C_ORANGE, army_text(enemy)));
        result_flag_path(army, path, sizeof path);
        set_pic("cm_flag_a", path, NULL);
        result_flag_path(enemy, path, sizeof path);
        set_pic("cm_flag_e", path, NULL);
    }
    /* tiles */
    int fallen = 0, vlost = 0, elost = 0;
    lost_total(&fallen, &vlost, &elost);
    if (ok) {
        set_int(view, "cm_t_battles", sn.games); set_int(view, "cm_t_won", sn.won); set_int(view, "cm_t_lost", sn.games - sn.won);
        if (sn.points) snprintf(buf, sizeof buf, "%d/%d", sn.ground, sn.points); else strcpy(buf, "-");
        set_text(view, "cm_t_ground", buf);
        set_int(view, "cm_t_kills", sn.kinf + sn.kveh); set_int(view, "cm_t_service", sn.men);
    }
    set_int(view, "cm_t_fallen", fallen); set_int(view, "cm_t_vehlost", vlost); set_int(view, "cm_t_emplost", elost);
    /* force */
    for (int i = 0; i < nrows; i++) if (g_rows[i].inf + g_rows[i].vk > 0 && (top < 0 || g_rows[i].inf + g_rows[i].vk > g_rows[top].inf + g_rows[top].vk)) top = i;
    set_int(view, "cm_army_squads", squads); set_int(view, "cm_army_men", sn.men); set_int(view, "cm_army_veh", sn.veh); set_int(view, "cm_army_emp", sn.emp);
    set_int(view, "cm_army_empty", empty); set_int(view, "cm_army_inf", sn.kinf); set_int(view, "cm_army_vehk", sn.kveh);
    if (top >= 0) {
        entry_name(g_rows[top].rec, nm, sizeof nm, 30);
        snprintf(buf, sizeof buf, "%s (%d)", nm[0] ? nm : "?", g_rows[top].inf + g_rows[top].vk);
        set_text(view, "cm_army_top", buf);
    } else set_text(view, "cm_army_top", "-");
    if (bestCost > 0) { unit_text(bestType, bestName, nm, sizeof nm, 30); snprintf(buf, sizeof buf, "%s (%d)", nm, bestCost); set_text(view, "cm_army_best", buf); }
    else set_text(view, "cm_army_best", "-");
    /* battle log, newest first */
    g_blPage = pg_clamp(g_blPage, g_nbat, g_blRows);
    bl_order();
    {
        static const char *bk[5] = { LK "gem_cm_fsort0", LK "gem_cm_bsort1", LK "gem_cm_bsort2", LK "gem_cm_bsort3", LK "gem_cm_bsort4" };
        static const char *bf[5] = { "Newest first", "By date", "By result", "By mission", "By world" };
        static const char *bp[5] = { "number", "date", "result", "mission", "world" };
        set_text(view, "cm_bsort", loc_or(bk[g_bsort % 5], bf[g_bsort % 5]));
        sort_pic(0, "btn_cm_bsort", bp[g_bsort % 5]);
    }
    for (int i = 0; i < g_blRows; i++) {
        int k = g_blPage * g_blRows + i;
        const Battle *b = k < g_nbat ? &g_bat[g_bord[k]] : NULL;
        /* 0.15: number, date, result, world and nothing else (Alex, Dec 9 2026: "battle log is too congested") */
        if (!b) { static const char *c[] = { "cm_bn", "cm_bd", "cm_br", "cm_bw", "cm_bx" }; for (int j = 0; j < 5; j++) set_row(view, c[j], i + 1, " "); continue; }
        snprintf(buf, sizeof buf, "%d", b->n); set_row(view, "cm_bn", i + 1, buf);
        battle_date(b->at, buf, sizeof buf); set_row(view, "cm_bd", i + 1, buf);
        if (b->won < 0) set_row(view, "cm_br", i + 1, "-");               /* 0.51 */
        else set_row(view, "cm_br", i + 1, col(buf, sizeof buf, b->won ? C_YELLOW : C_RED, b->won ? loc_or(LK "gem_cm_victory", "VICTORY") : loc_or(LK "gem_cm_defeat", "DEFEAT")));
        set_row(view, "cm_bw", i + 1, b->world[0] ? world_shown(b->world) : "-");   /* 0.32 */
        set_row(view, "cm_bx", i + 1, b->kind == 'a' ? loc_or(LK "gem_cm_b_attack", "Attack") : b->kind == 'd' ? loc_or(LK "gem_cm_b_defence", "Defence") : "-");   /* 0.23 */
    }
    snprintf(buf, sizeof buf, "%d / %d", g_blPage + 1, pg_pages(g_nbat, g_blRows)); set_text(view, "cm_bpage", buf);
    set_text(view, "cm_bnote", g_nbat ? " " : loc_or(LK "gem_cm_nolog", "No battle on record yet. Battles are recorded from the first one fought with this version."));
    /* the fallen: one card each, newest first */
    g_flPage = pg_clamp(g_flPage, g_nfall, g_flRows);
    for (int i = 0; i < g_nfall; i++) g_ford[i] = g_nfall - 1 - i;
    if (g_fsort && g_nfall > 1) qsort(g_ford, (size_t)g_nfall, sizeof g_ford[0], fl_cmp);
    {
        static const char *fk[3] = { LK "gem_cm_fsort0", LK "gem_cm_sort1", LK "gem_cm_sort2" };
        static const char *ff[3] = { "Newest first", "Most kills", "Most battles" };
        static const char *fp[3] = { "new", "kills", "battles" };
        set_text(view, "cm_fsort", loc_or(fk[g_fsort % 3], ff[g_fsort % 3]));
        sort_pic(1, "btn_cm_fsort", fp[g_fsort % 3]);
    }
    for (int i = 0; i < g_flRows; i++) {
        int at = g_flPage * g_flRows + i;
        const Fallen *f = at < g_nfall ? &g_fall[g_ford[at]] : NULL;
        snprintf(id, sizeof id, "cm_fc%02d", i + 1);
        uint8_t *card = page_child(id);
        if (card) dlg_set_visible(card, f != NULL);
        snprintf(id, sizeof id, "cm_fp%02d", i + 1);
        if (!f) { set_pic(id, "", NULL); continue; }
        int hasSquad = f->squad[0] && strcmp(f->squad, "-");
        /* 0.46: measure clean labels before adding colour tags. Both layouts have >=220 px for text. */
        char label[408], fitted[512], personal[PNAME_MAX_ + 8] = "";
        unit_text(f->type, f->name, label, sizeof label, 400);
        if (cfg_names && f->pname[0]) clean_name(f->pname, personal, sizeof personal, PNAME_MAX_);
        char title[720];
        fallen_title(title, sizeof title, label, personal, g_small);
        set_row(view, "cm_fu", i + 1, title);
        if (hasSquad) entry_text(f->squad, label, sizeof label, 400);
        else snprintf(label, sizeof label, "%s", f->type == 'v' ? loc_or(LK "gem_cm_f_vehicle", "Vehicle") : f->type == 'e' ? loc_or(LK "gem_cm_f_emplacement", "Emplacement")
                                                              : loc_or(LK "gem_cm_f_man", "Infantry"));
        fallen_fit(fitted, sizeof fitted, label, 220, g_small);
        set_row(view, "cm_fq", i + 1, fitted);
        snprintf(buf, sizeof buf, "%d", f->kills); set_row(view, "cm_fk", i + 1, buf);
        snprintf(buf, sizeof buf, "%d", f->battles); set_row(view, "cm_fs", i + 1, buf);
        snprintf(buf, sizeof buf, "%d", f->n); set_row(view, "cm_fb", i + 1, buf);
        unit_text(f->ktype, f->killer, label, sizeof label, 400);
        fallen_fit(fitted, sizeof fitted, label, 132, g_small);  /* leave room for Battle N by */
        set_row(view, "cm_fy", i + 1, fitted);
        /* his own portrait, else his squad's, else the game's placeholder */
        path[0] = 0;
        if (f->type == 'h' && f->pic[0] && strcmp(f->pic, "-")) snprintf(path, sizeof path, "/interface/scene/portrait/%s", f->pic);
        else if (hasSquad) snprintf(path, sizeof path, "/interface/scene/portrait_squad/%s", f->squad);
        set_pic(id, path[0] ? path : "/interface/scene/portrait_squad/placeholder", "/interface/scene/portrait_squad/placeholder");
    }
    snprintf(buf, sizeof buf, "%d / %d", g_flPage + 1, pg_pages(g_nfall, g_flRows)); set_text(view, "cm_fpage", buf);
    set_text(view, "cm_fnote", g_nfall ? " " : loc_or(LK "gem_cm_nofallen", "No loss on record."));
    /* squads: one card each, one page */
    qsort(g_rows, (size_t)nrows, sizeof g_rows[0], cm_cmp);
    g_nrows = nrows;
    g_cmPage = pg_clamp(g_cmPage, nrows, g_sqRows);
    for (int i = 0; i < g_sqRows; i++) {
        int k = g_cmPage * g_sqRows + i;
        const CmRow *r = k < nrows ? &g_rows[k] : NULL;
        snprintf(id, sizeof id, "cm_sc%02d", i + 1);
        uint8_t *card = page_child(id);
        if (card) dlg_set_visible(card, r != NULL);
        snprintf(id, sizeof id, "cm_sp%02d", i + 1);
        char mk[24]; snprintf(mk, sizeof mk, "cm_sx%02d", i + 1);
        if (!r) { set_pic(id, "", NULL); set_pic(mk, "", NULL); continue; }
        set_pic(mk, r->id == selSquad ? MARK_ON : MARK_OFF, NULL);
        entry_name(r->rec, nm, sizeof nm, 32); if (!nm[0]) snprintf(nm, sizeof nm, "#%d", r->id);     /* 0.9: 32, the SELECT button's width went to the name */
        set_row(view, "cm_n", i + 1, r->id == selSquad ? col(buf, sizeof buf, C_YELLOW, nm) : nm);
        set_row(view, "cm_s", i + 1, slot_label(r->stage));
        snprintf(t, sizeof t, "%d/%d", r->men, r->places);
        set_row(view, "cm_m", i + 1, r->men < r->places ? col(buf, sizeof buf, C_ORANGE, t) : t);
        snprintf(buf, sizeof buf, "%d", r->battles); set_row(view, "cm_b", i + 1, buf);
        snprintf(buf, sizeof buf, "%d / %d", r->inf, r->vk); set_row(view, "cm_k", i + 1, buf);
        squad_pic(r->rec, path, sizeof path); set_pic(id, path, NULL);
    }
    snprintf(buf, sizeof buf, "%d / %d", g_cmPage + 1, pg_pages(nrows, g_sqRows)); set_text(view, "cm_page", buf);
    {
        static const char *sk[4] = { LK "gem_cm_sort0", LK "gem_cm_sort1", LK "gem_cm_sort2", LK "gem_cm_sort3" };
        static const char *sf[4] = { "Army order", "Most kills", "Most battles", "Under strength first" };
        static const char *sp[4] = { "order", "kills", "battles", "under_strength" };
        set_text(view, "cm_sort", loc_or(sk[g_sort & 3], sf[g_sort & 3]));
        sort_pic(2, "btn_cm_sort", sp[g_sort & 3]);
    }
    VLOG(40, "page: campaign \"%s\" | army: %d squads %d men %d vehicles %d emplacements %d empty places, kills %d / %d | record: %d battles, %d losses | pages %d / %d / %d",
         ok ? sn.name : "not readable", squads, sn.men, sn.veh, sn.emp, empty, sn.kinf, sn.kveh, g_nbat, g_nfall, g_cmPage + 1, g_blPage + 1, g_flPage + 1);
}

static uint8_t *g_shownSel; static int g_shownSquad = -2; static uint32_t g_shownMember; static ULONGLONG g_shownAt;

/* shows / hides the page and fills it for the view's selected portrait */
static void refresh(void *view, int force)
{
    if (!cfg_page || !view || VT(view) != V_VIEW) return;
    observe(view, 0);
    if (g_layoutView != view) choose_layout(view);
    char small[56]; snprintf(small, sizeof small, "%s_s", cfg_panel);
    uint8_t *panel = find_child(view, g_small ? small : cfg_panel), *other = find_child(view, g_small ? cfg_panel : small);
    if (!panel) { g_page = NULL; LOG_CAPPED(2, "page: no \"%s\" panel on the campaign page - the mod's DynamicCampaignOverview.xml is not the one with the combat log", g_small ? small : cfg_panel); return; }
    if (g_page != panel) { g_page = panel; pics_forget(); }
    if (other) dlg_set_visible(other, 0);
    dlg_set_visible(panel, g_open);
    if (cfg_hidemain) {                                 /* the army page is hidden while the log is open: nothing behind it to click */
        uint8_t *mainp = find_child(view, cfg_main);
        if (!mainp) LOG_CAPPED(2, "page: no \"%s\" panel - the army page stays under the combat log", cfg_main);
        else if (dlg_visible(mainp) == (g_open != 0)) { dlg_set_visible(mainp, !g_open); VLOG(20, "page: army page %s", g_open ? "hidden" : "shown again"); }
    }
    if (!g_open) return;
    uint8_t *sel = PTR(view, O_VIEW_SEL);
    int squad = -1;
    if (sel) g_pickSquad = -1;
    if (sel && (VT(sel) == V_VETP || VT(sel) == V_STAGEP || VT(sel) == V_PUP)) squad = I32(sel, O_PORTRAIT_SQUAD);
    else if (!sel && g_pickSquad >= 0) squad = g_pickSquad;
    uint32_t member = 0xFFFFFFFFu; const char *mlabel = NULL;
    if (squad >= 0 && !selected_row(view, &member, &mlabel)) member = 0xFFFFFFFFu;
    ULONGLONG now = GetTickCount64();
    if (!force && sel == g_shownSel && squad == g_shownSquad && member == g_shownMember && now - g_shownAt < 1000) return;
    g_shownSel = sel; g_shownSquad = squad; g_shownMember = member; g_shownAt = now;
    fill_page(view, squad);

    uint8_t *rec = (squad >= 0 && squads_ready()) ? squad_record(squad) : NULL;
    if (!rec) {
        set_text(view, "uh_title", loc_or(sel ? LK "gem_uh_new" : LK "gem_uh_none", sel ? "No history yet" : "Select a unit"));
        set_text(view, "uh_battles", "-"); set_text(view, "uh_kills_inf", "-"); set_text(view, "uh_kills_veh", "-"); set_text(view, "uh_best", "-");
        set_text(view, "uh_strength", "-"); set_text(view, "uh_slot", "-");
        set_pic("cm_sel_pic", "", NULL); set_pic("cm_sel_man", "", NULL);
        return;
    }
    SquadHist sh; squad_hist(rec, &sh);
    char buf[256], path[200], nm[96];
    /* 0.7: the squad's strength and stage, as on its card */
    const CmRow *crow = NULL;
    for (int i = 0; i < g_nrows && !crow; i++) if (g_rows[i].id == squad) crow = &g_rows[i];
    if (crow) {
        snprintf(buf, sizeof buf, "%d/%d", crow->men, crow->places);
        set_text(view, "uh_strength", crow->men < crow->places ? col(nm, sizeof nm, C_ORANGE, buf) : buf);
        set_text(view, "uh_slot", slot_label(crow->stage));
    } else { set_text(view, "uh_strength", "-"); set_text(view, "uh_slot", "-"); }
    /* a member row is selected and it is a living member of this squad: that man / vehicle alone */
    uint8_t *one = NULL;
    if (member != 0xFFFFFFFFu) {
        uint32_t *mb, *me;
        if (members_of(rec, &mb, &me)) for (uint32_t *id = mb; id < me && !one; id++) if (*id == member) one = actor_by_id(id);
        if (one) { int n = sh.members; memset(&sh, 0, sizeof sh); sh.members = n; hist_add(one, &sh); }
    }
    /* title = the member row's text, or the name the portrait shows, or the squad's unit set name */
    const char *title = one ? mlabel : NULL;
    uint8_t *desc = (title && title[0]) || !sel ? NULL : find_child(sel, "description");
    if (desc && VT(desc) == V_STEXT) title = ms_text((const MsString *)(desc + O_DLG_TEXT), 200);
    if (!(title && title[0])) { entry_name(rec, nm, sizeof nm, 40); if (nm[0]) title = nm; }
    set_text(view, "uh_title", title && title[0] ? title : loc_or(LK "gem_uh_title", "Unit history"));
    snprintf(buf, sizeof buf, "%d", sh.battles); set_text(view, "uh_battles", buf);
    snprintf(buf, sizeof buf, "%d", sh.inf);     set_text(view, "uh_kills_inf", buf);
    snprintf(buf, sizeof buf, "%d", sh.veh);     set_text(view, "uh_kills_veh", buf);
    if (sh.kcost > 0) {
        char key[160], plain[NAME_MAX_];
        snprintf(key, sizeof key, "%s%s", sh.ktype == 'h' ? "desc/human/" : "desc/entity/", sh.kname);
        plain_name(sh.kname, plain, sizeof plain);
        snprintf(buf, sizeof buf, "%s (%d)", loc_or(key, plain), sh.kcost);
        set_text(view, "uh_best", buf);
    } else set_text(view, "uh_best", "-");
    /* the squad's portrait, and the selected man's own */
    squad_pic(rec, path, sizeof path); set_pic("cm_sel_pic", path, NULL);
    path[0] = 0;
    if (one && VT(one) == V_HUMAN) { char pic[64]; breed_pic(one, pic, sizeof pic); if (strcmp(pic, "-")) snprintf(path, sizeof path, "/interface/scene/portrait/%s", pic); }
    set_pic("cm_sel_man", path, NULL);
    VLOG(60, "page: squad %d member %d (%d of %d members found) battles %d kills %d / %d best kill %s %d", squad, one ? (int)member : -1, sh.alive, sh.members, sh.battles, sh.inf, sh.veh,
         sh.kcost > 0 ? sh.kname : "-", sh.kcost);
}

/* MSVC std::list node: next, prev, value ; notify-mapping value: command (int64), code, destination dialog */
#define LIST_NEXT(node) (*(uint8_t **)(node))
enum { NM_CMD = 0x10, NM_CODE = 0x18, NM_DST = 0x20 };
static int notify_mapped_code(uint8_t *btn, void *view, uint32_t code)
{
    uint8_t *head = PTR(btn, O_DLG_NOTIFY);
    if (!head) return 0;
    int n = 0;
    for (uint8_t *node = LIST_NEXT(head); node && node != head && n < 256; node = LIST_NEXT(node), n++) {
        void *dst = PTR(node, NM_DST);
        if ((!dst || dst == view) && *(int64_t *)(node + NM_CMD) == NOTIFY_ON_CLICK && U32(node, NM_CODE) == code) return 1;
    }
    return 0;
}

static int notify_mapped(uint8_t *btn, void *view) { return notify_mapped_code(btn, view, UH_CODE); }

/* a page button's click -> the view's Notify with our code; 1 = the button is there */
static int map_button_ptr(void *view, uint8_t *pb, uint32_t code)
{
    int frame = pb && VT(pb) == V_FBTN;
    /* 0.34: or a picture button; 0.38: or any button class that kept the picture button's click (LargeFrameButton ...) */
    if (!pb || (!frame && (!V_PBTN || (VT(pb) != V_PBTN && VT(pb)[SL_BTN_CLICK] != V_PBTN[SL_BTN_CLICK])))) return 0;
    if (!notify_mapped_code(pb, view, code)) { if (frame) U8(pb, O_FBTN_FRAME) |= 1; g_notifyMap(pb, view, NOTIFY_ON_CLICK, code); }
    return 1;
}
static int map_button(void *view, const char *id, uint32_t code) { return map_button_ptr(view, find_child(view, id), code); }

static AnyFn o_viewBind, o_viewNotify, o_viewUpdate, o_panelNotify[5], o_inspNotify;
/* 0.8: a clickable picture of the page sends the code on a click (its class calls Notify(this, 7) itself) */
static int map_click(void *view, const char *id, uint32_t code)
{
    uint8_t *d = find_child(view, id);
    if (!d || !V_CPIC || VT(d) != V_CPIC) return 0;
    if (!notify_mapped_code(d, view, code)) g_notifyMap(d, view, NOTIFY_ON_CLICK, code);
    return 1;
}

static void *volatile g_view;                         /* the bound campaign view, for the inspector's clicks */
static ULONGLONG g_convertAt;
static void uc_observe(void *view, int force);          /* 0.24: unit caps (uh_caps_live.c) */

static void *hk_view_bind(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_viewBind(view, a2, a3, a4);
    if (!cfg_page || !view || VT(view) != V_VIEW) return r;
    uint8_t *btn = find_child(view, cfg_button);
    if (!btn || VT(btn) != V_FBTN) {
        LOG_CAPPED(2, "page: no \"%s\" button on the campaign page - the mod's DynamicCampaignOverview.xml is not the one with the unit history", cfg_button);
        return r;
    }
    if (!notify_mapped(btn, view)) {
        U8(btn, O_FBTN_FRAME) |= 1;                     /* the engine does the same for its own buttons */
        g_notifyMap(btn, view, NOTIFY_ON_CLICK, UH_CODE);
        VLOG(10, "page: \"%s\" bound", cfg_button);
    }
    dlg_set_visible(btn, 1);
    static const struct { const char *id; int code; } pager[] = { { "btn_cm_prev", UH_CODE_PREV }, { "btn_cm_next", UH_CODE_NEXT },
        { "btn_cm_bprev", UH_CODE_BPREV }, { "btn_cm_bnext", UH_CODE_BNEXT }, { "btn_cm_fprev", UH_CODE_FPREV }, { "btn_cm_fnext", UH_CODE_FNEXT }, { "btn_cm_close", UH_CODE_CLOSE } };
    static const char *sfx[2] = { "", "_s" };
    char id[48];
    for (int v = 0; v < 2; v++) {                       /* both layout variants: the same codes */
        int pagers = 0, picks = 0, clicks = 0, cards = 0, sorts, fsorts, bsorts;
        for (int i = 0; i < 7; i++) { snprintf(id, sizeof id, "%s%s", pager[i].id, sfx[v]); pagers += map_button(view, id, (uint32_t)pager[i].code); }
        for (int i = 0; i < CM_MAXCARDS; i++) { snprintf(id, sizeof id, "btn_cm_sel%02d%s", i + 1, sfx[v]); picks += map_button(view, id, UH_CODE_SEL + (uint32_t)i); }
        for (int i = 0; i < CM_MAXCARDS; i++) { snprintf(id, sizeof id, "cm_sp%02d%s", i + 1, sfx[v]); clicks += map_click(view, id, UH_CODE_SEL + (uint32_t)i); }
        /* 0.9: the card itself (an image-less clickable picture over it); the layout has no SELECT buttons any more */
        for (int i = 0; i < CM_MAXCARDS; i++) { snprintf(id, sizeof id, "cm_sk%02d%s", i + 1, sfx[v]); cards += map_click(view, id, UH_CODE_SEL + (uint32_t)i); }
        snprintf(id, sizeof id, "btn_cm_sort%s", sfx[v]); sorts = map_button(view, id, UH_CODE_SORT);
        snprintf(id, sizeof id, "btn_cm_fsort%s", sfx[v]); fsorts = map_button(view, id, UH_CODE_FSORT);
        snprintf(id, sizeof id, "btn_cm_bsort%s", sfx[v]); bsorts = map_button(view, id, UH_CODE_BSORT);
        VLOG(10, "page: %s layout: %d of 7 page buttons, %d clickable cards, %d clickable portraits, %d pick buttons, sort button %s, sort button of the fallen %s, of the battle log %s", v ? "compact" : "wide", pagers,
             cards, clicks, picks, sorts ? "bound" : "not in the layout", fsorts ? "bound" : "not in the layout", bsorts ? "bound" : "not in the layout");
        if (!v && !cards && !clicks && !picks) LOG_CAPPED(2, "page: nothing on the squad cards takes a click - no squad can be picked on the page");
        if (!v && pagers < 7) LOG_CAPPED(2, "page: the mod's DynamicCampaignOverview.xml is older than this dll (page buttons missing)");
    }
    g_view = view;
    memset(g_sortPic, 0, sizeof g_sortPic);
    g_layoutView = NULL; g_page = NULL; g_kidsPage = NULL; g_pickSquad = -1;   /* a new page: the variant is chosen again, the pictures set again */
    convert_battles(); g_convertAt = GetTickCount64();
    g_none = -1;
    observe(view, 1);
    uc_observe(view, 1);
    refresh(view, 1);
    return r;
}

static void *hk_view_notify(void *view, void *ev, void *a3, void *a4)
{
    if (!cfg_page || !ev || !view || VT(view) != V_VIEW) return o_viewNotify(view, ev, a3, a4);
    uint32_t code = U32(ev, EV_ID);
    if (code == UH_CODE || code == UH_CODE_CLOSE) {
        g_open = code == UH_CODE ? !g_open : 0;
        VLOG(20, "page: panel %s", g_open ? "opened" : "closed");
        refresh(view, 1);
        return (void *)1;
    }
    if (code >= UH_CODE_PREV && code <= UH_CODE_FNEXT) {   /* a pager: the ends are clamped when the tables are built */
        switch (code) {
        case UH_CODE_PREV: g_cmPage--; break;   case UH_CODE_NEXT: g_cmPage++; break;
        case UH_CODE_BPREV: g_blPage--; break;  case UH_CODE_BNEXT: g_blPage++; break;
        case UH_CODE_FPREV: g_flPage--; break;  case UH_CODE_FNEXT: g_flPage++; break;
        }
        refresh(view, 1);
        return (void *)1;
    }
    if (code == UH_CODE_FSORT) {
        g_fsort = (g_fsort + 1) % 3; g_flPage = 0;
        VLOG(20, "page: the fallen sorted by %d", g_fsort);
        refresh(view, 1);
        return (void *)1;
    }
    if (code == UH_CODE_BSORT) {
        g_bsort = (g_bsort + 1) % 5; g_blPage = 0;
        VLOG(20, "page: the battle log sorted by %d", g_bsort);
        refresh(view, 1);
        return (void *)1;
    }
    if (code == UH_CODE_SORT) {
        g_sort = (g_sort + 1) & 3; g_cmPage = 0;
        VLOG(20, "page: squad cards sorted by %d", g_sort);
        refresh(view, 1);
        return (void *)1;
    }
    if (code >= UH_CODE_SEL && code < UH_CODE_SEL + CM_MAXCARDS) {   /* a squad card: its click catcher, its portrait or a pick button */
        int k = g_cmPage * g_sqRows + (int)(code - UH_CODE_SEL);
        VLOG(40, "page: click on squad card %d (row %d of %d)", (int)(code - UH_CODE_SEL) + 1, k, g_nrows);
        if (g_open && k >= 0 && k < g_nrows) select_squad(view, g_rows[k].id);
        refresh(view, 1);
        return (void *)1;
    }
    void *r = o_viewNotify(view, ev, a3, a4);
    g_observedAt = 0;                                   /* 0.51: the look after a click is never left out: the next click can be START */
    uc_observe(view, 1);                                /* 0.24: a BUY / DISMISS click */
    refresh(view, 0);
    return r;
}

/* 0.36: feature guide window on the new campaign page: button + close bound at Bind, the window toggled in Notify.
   0.38: both sit in the popup around the page (MenuPopupDialogView.xml): look them up from the page's ancestors, up to
   the first one that holds the id; only through dialogs that use eDialog::FindChild. The popup is built for each
   dialog and owns the page, so the button's notify target (the page) dies with it. */
static AnyFn o_createBind, o_createNotify, o_createUpdate;
static void *g_guideWait, *g_guideDone; static int g_guideTries;  /* 0.40: page waiting for its popup / page set up */
static void *guide_find(void *view, const char *id, int *depth)
{
    uint8_t *a = view;
    for (int d = 0; a && d < 12; d++, a = PTR(a, O_DLG_UP)) {
        if (!in_rdata(VT(a)) || VT(a)[SL_FINDCHILD] != (void *)g_findChild) break;
        void *c = find_child(a, id);
        if (c) { if (depth) *depth = d; return c; }
    }
    return NULL;
}
/* 1 = row, button, close and window all found and bound */
static int guide_setup(void *view, int final)
{
    int dr = -1, dw = -1;
    uint8_t *row = guide_find(view, "fg_row", &dr), *win = guide_find(view, "feature_guide", &dw);
    if (!row && !win && !final) return 0;                                   /* not in its popup yet: try next frame */
    uint8_t *btn = guide_find(view, "btn_feature_guide", NULL);
    uint8_t *cl = guide_find(view, "btn_fg_close", NULL);                   /* 0.41: clicks come through hk_btn_click */
    int b = btn && (VT(btn) == V_FBTN || VT(btn) == V_PBTN), c = cl && (VT(cl) == V_FBTN || VT(cl) == V_PBTN);
    if (win) dlg_set_visible(win, 0);
    if (row && b && c && win) dlg_set_visible(row, 1);
    LOG_CAPPED(6, "new campaign page %p (frame %d): guide row %s (level %d) button %s (class exe+0x%llX) close %s window %s (level %d)", view, g_guideTries,
               row ? "found" : "MISSING", dr, b ? "bound" : btn ? "NOT A BUTTON" : "MISSING", btn ? EXE_OFF(VT(btn)) : 0ULL, c ? "bound" : "MISSING",
               win ? "found" : "MISSING", dw);
    if (!(row && win)) {                                                    /* say where the walk stopped */
        uint8_t *a = view;
        for (int d = 0; a && d < 12; d++, a = PTR(a, O_DLG_UP)) {
            int ok = in_rdata(VT(a)) && VT(a)[SL_FINDCHILD] == (void *)g_findChild;
            LOG_CAPPED(24, "  level %d: %p class %s0x%llX%s", d, a, in_rdata(VT(a)) ? "exe+" : "", in_rdata(VT(a)) ? EXE_OFF(VT(a)) : (unsigned long long)(uintptr_t)VT(a),
                       ok ? "" : " (not an eDialog: walk stops)");
            if (!ok) break;
        }
    }
    return 1;
}
static void *hk_create_bind(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_createBind(view, a2, a3, a4);
    if (!view || VT(view) != V_CREATE) return r;
    g_guideTries = 0; g_guideDone = NULL; g_guideWait = view;
    if (guide_setup(view, 0)) { g_guideWait = NULL; g_guideDone = view; }
    return r;
}
/* 0.41: a click on the guide or close button: walk up from the button to the ancestor that holds both ids */
static AnyFn o_fbtnClick, o_pbtnClick;
/* 0.43: one row per guide window: open button, close button, window, 1 = only once a new conquest page is set up */
static const struct { const char *open, *close, *win, *name; int create; } GUIDES[] = {
    { "btn_feature_guide", "btn_fg_close", "feature_guide", "feature guide", 1 },   /* new conquest page */
    { "btn_gp_guide", "btn_gp_close", "gp_guide", "abilities guide", 0 },           /* main menu */
};

/* Main menu encyclopedia. Resolve only within the current guide, never cache GUI pointers. */
static void *enc_part(void *root, const char *part, int n)
{
    char key[40];
    snprintf(key,sizeof key,"enc_%s_%d",part,n);
    return find_child(root,key);
}
static void enc_show(void *root,const char *part,int n,int on)
{
    void *d=enc_part(root,part,n);
    if (d) dlg_set_visible(d,on);
}
static int enc_select(void *root,void *btn)
{
    static const int first[]={0,2,4,19};
    int cat=-1, topic=-1;
    for (int c=0;c<3 && cat<0;c++) {
        if (enc_part(root,"category",c)==btn) { cat=c; topic=first[c]; break; }
        for (int t=first[c];t<first[c+1];t++)
            if (enc_part(root,"topic",t)==btn) { cat=c; topic=t; break; }
    }
    if (cat<0) return 0;
    for (int c=0;c<3;c++) {
        enc_show(root,"list",c,c==cat);
        enc_show(root,"catmark",c,c==cat);
    }
    for (int t=0;t<19;t++) {
        enc_show(root,"article",t,t==topic);
        enc_show(root,"mark",t,t==topic);
    }
    LOG_CAPPED(50,"encyclopedia category %d topic %d",cat,topic);
    return 1;
}
static int guide_click_one(void *btn, int g)
{
    uint8_t *a = PTR(btn, O_DLG_UP);
    for (int d = 1; a && d < 12; d++, a = PTR(a, O_DLG_UP)) {
        if (!in_rdata(VT(a)) || VT(a)[SL_FINDCHILD] != (void *)g_findChild) return 0;
        void *b = find_child(a, GUIDES[g].open), *c = find_child(a, GUIDES[g].close);
        if (c && !GUIDES[g].create && c != btn && b != btn) {
            void *root=find_child(a,"enc_root");
            if (root && enc_select(root,btn)) return 1;
        }
        if (b != btn && c != btn) { if (b || c) return 0; continue; }
        void *win = NULL;                                                   /* 0.42: the window may sit further up */
        for (uint8_t *w = a; w && d < 16 && !win; d++, w = PTR(w, O_DLG_UP)) {
            if (!in_rdata(VT(w)) || VT(w)[SL_FINDCHILD] != (void *)g_findChild) break;
            win = find_child(w, GUIDES[g].win);
        }
        int open = b == btn && win && !dlg_visible(win);
        if (win) dlg_set_visible(win, open);
        LOG_CAPPED(40, "%s %s (button level %d, window %s)", GUIDES[g].name, open ? "opened" : "closed", d, win ? "found" : "MISSING");
        return 1;
    }
    return 0;
}
static int guide_click(void *btn)
{
    if (!btn) return 0;
    for (int g = 0; g < (int)(sizeof GUIDES / sizeof GUIDES[0]); g++)
        if ((!GUIDES[g].create || g_guideDone) && guide_click_one(btn, g)) return 1;
    return 0;
}
static void *hk_fbtn_click(void *btn, void *a2, void *a3, void *a4) { void *r = o_fbtnClick(btn, a2, a3, a4); guide_click(btn); return r; }
static void *hk_pbtn_click(void *btn, void *a2, void *a3, void *a4) { void *r = o_pbtnClick(btn, a2, a3, a4); guide_click(btn); return r; }

/* 0.40: the page joins its popup after Bind: retry each frame, give up (and log) after 300 frames */
static void *hk_create_update(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_createUpdate(view, a2, a3, a4);
    if (view && view == g_guideWait && VT(view) == V_CREATE) {
        g_guideTries++;
        if (guide_setup(view, g_guideTries >= 300)) { g_guideWait = NULL; g_guideDone = view; }
    }
    return r;
}

static void *hk_create_notify(void *view, void *ev, void *a3, void *a4)
{
    if (ev && view && VT(view) == V_CREATE) {
        uint32_t code = U32(ev, EV_ID);
        if (code == UH_CODE_GUIDE || code == UH_CODE_GCLOSE) {
            void *win = guide_find(view, "feature_guide", NULL);
            int open = code == UH_CODE_GUIDE && win && !dlg_visible(win);
            if (win) dlg_set_visible(win, open);
            VLOG(20, "new campaign page: feature guide %s", open ? "opened" : "closed");
            return (void *)1;
        }
    }
    return o_createNotify(view, ev, a3, a4);
}

/* 0.48: price line in the preview (top right of the 3D view): MP + CP of the selected buy card (locked or not); hidden for any other selection */
static void stext_set(uint8_t *d, const char *text)
{
    if (!d || VT(d) != V_STEXT) return;
    const MsString *cur = (const MsString *)(d + O_DLG_TEXT);
    const char *ct = ms_text(cur, 4096);
    if (ct && cur->size == strlen(text) && !memcmp(ct, text, cur->size)) return;
    MsString s; ms_view(&s, text);
    g_setText(d, &s);
}
static void cost_line(void *view)
{
    if (!cfg_cost || !g_okRpCost || !view || VT(view) != V_VIEW) return;
    uint8_t *insp = PTR(view, O_VIEW_INSP);           /* the strip sits in the preview (MultiplayerLibraryView.xml), outside the view */
    uint8_t *strip = insp ? find_child(insp, cfg_costPanel) : NULL;
    if (!strip) strip = find_child(view, cfg_costPanel);
    if (!strip) { LOG_CAPPED(2, "price line: no \"%s\" in the army page preview - the mod's MultiplayerLibraryView.xml is not the one with the price line", cfg_costPanel); return; }
    uint8_t *sel = PTR(view, O_VIEW_SEL);
    uint8_t *unit = sel && VT(sel) == V_REINP ? PTR(sel, O_RP_UNIT) : NULL;
    if (!unit) { dlg_set_visible(strip, 0); return; }
    uint8_t *mp = find_child(strip, cfg_costMp), *cp = find_child(strip, cfg_costCp);
    if (!mp || !cp) { LOG_CAPPED(2, "price line: \"%s\" / \"%s\" missing in \"%s\"", cfg_costMp, cfg_costCp, cfg_costPanel); dlg_set_visible(strip, 0); return; }
    char a[24], b[24];
    cost_fmt(g_getCost(unit, NULL), a, sizeof a);
    cost_fmt(*(const float *)(unit + O_UNIT_CPT), b, sizeof b);
    stext_set(mp, a); stext_set(cp, b);
    dlg_set_visible(strip, 1);
    static uint8_t *lastUnit;
    if (unit != lastUnit) { lastUnit = unit; VLOG(30, "price line: %s MP, %s CP", a, b); }
}

/* 0.51: the look at the army as the engine loaded it: once, as the page updates itself for it, before anybody else's update (GEM CampaignLink gives
   the free squad of a relic there) */
static void army_in(void *view) { if (g_armyIn) { observe(view, 0); g_armyIn = 0; g_observedAt = 0; } }
static void *hk_view_update(void *view, void *a2, void *a3, void *a4)
{
    if (g_armyIn && view && VT(view) == V_VIEW) army_in(view);
    void *r = o_viewUpdate(view, a2, a3, a4);
    if (!cfg_page || !view || VT(view) != V_VIEW) return r;
    ULONGLONG now = GetTickCount64();
    if (now - g_convertAt >= 1000) { g_convertAt = now; convert_battles(); }
    uc_observe(view, 0);
    refresh(view, 0);
    cost_line(view);
    return r;
}

/* 0.51: the engine raises event 0x101F twice for every load: 0 = it begins, 1 = the army is there. On 1 the view takes the dead out of the squads
   (exe+0x107690) and updates itself, all in this one call: as it does (army_in) the army is as the battle left it, also with nobody in it */
static AnyFn o_viewEvent;
static void *hk_view_event(void *view, void *ev, void *a3, void *a4)
{
    int in = cfg_page && view && ev && VT(view) == V_VIEW && U32(ev, EV_ID) == EV_ARMY && U32(ev, EV_VALUE) == 1;
    if (in) g_armyIn = 1;
    void *r = o_viewEvent(view, ev, a3, a4);
    if (in) army_in(view);                              /* when it did not update itself */
    return r;
}

/* a panel handled a portrait click / drop: the selection may have changed */
static void *panel_notify(int i, void *panel, void *ev, void *a3, void *a4)
{
    void *r = o_panelNotify[i](panel, ev, a3, a4);
    if (cfg_page && panel) {
        void **vt = VT(panel);
        if (vt == V_PANELVET || vt == V_PANELSTAGE || vt == V_PANELR[0] || vt == V_PANELR[1] || vt == V_PANELR[2]) {
            uint8_t *view = PTR(panel, O_PANEL_OWNER);
            if (view && VT(view) == V_VIEW) { g_observedAt = 0; uc_observe(view, 1); refresh(view, 0); cost_line(view); }   /* 0.24: a double click buys */
        }
    }
    return r;
}
/* the squad inspector handled a click (member row, 3D model): the selected member may have changed.
   The view's Update does not run every frame (seen in game, 0.2), so this is what makes the panel follow the row. */
static void *hk_insp_notify(void *insp, void *ev, void *a3, void *a4)
{
    void *r = o_inspNotify(insp, ev, a3, a4);
    uint8_t *view = (uint8_t *)g_view;
    if (cfg_page && insp && view && !IsBadReadPtr(view, O_VIEW_SEL + 8) && VT(view) == V_VIEW && PTR(view, O_VIEW_INSP) == (uint8_t *)insp)
        { g_observedAt = 0; refresh(view, 0); }
    return r;
}
static void *hk_panel_notify0(void *p, void *ev, void *a3, void *a4) { return panel_notify(0, p, ev, a3, a4); }
static void *hk_panel_notify1(void *p, void *ev, void *a3, void *a4) { return panel_notify(1, p, ev, a3, a4); }
static void *hk_panel_notify2(void *p, void *ev, void *a3, void *a4) { return panel_notify(2, p, ev, a3, a4); }
static void *hk_panel_notify3(void *p, void *ev, void *a3, void *a4) { return panel_notify(3, p, ev, a3, a4); }
static void *hk_panel_notify4(void *p, void *ev, void *a3, void *a4) { return panel_notify(4, p, ev, a3, a4); }

/* ------------------------------------------------------------------------------------ */
/* install                                                                              */
/* ------------------------------------------------------------------------------------ */
typedef struct { void **vt; int slot; void *fn; AnyFn *orig; } Hook;

static int vt_set(void **vt, int slot, void *fn)
{
    DWORD old;
    if (!VirtualProtect(vt + slot, 8, PAGE_READWRITE, &old)) return 0;
    InterlockedExchangePointer(vt + slot, fn);
    VirtualProtect(vt + slot, 8, old, &old);
    return 1;
}

/* all hooks of a feature or none; each original (engine code or another dll's hook) is stored before its slot is swapped */
static int install_set(Hook *h, int n)
{
    for (int i = 0; i < n; i++) {
        *h[i].orig = (AnyFn)h[i].vt[h[i].slot];
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (!vt_set(h[i].vt, h[i].slot, h[i].fn)) {
            while (--i >= 0) vt_set(h[i].vt, h[i].slot, (void *)*h[i].orig);
            return 0;
        }
    }
    return 1;
}

/* 0.24: unit caps, live part (army walk, tags, buy card hook) */
#include "uh_caps_live.c"

static void load_ini(const char *ini)
{
    cfg_enabled  = GetPrivateProfileIntA(UH_SECT, "Enabled", 1, ini);
    cfg_page     = GetPrivateProfileIntA(UH_SECT, "Page", 1, ini);
    cfg_guide    = GetPrivateProfileIntA(UH_SECT, "Guide", 1, ini);    /* 0.36 */
    cfg_battles  = GetPrivateProfileIntA(UH_SECT, "Battles", 1, ini);
    cfg_bestkill = GetPrivateProfileIntA(UH_SECT, "BestKill", 1, ini);
    cfg_open     = GetPrivateProfileIntA(UH_SECT, "Open", 0, ini);
    cfg_record   = GetPrivateProfileIntA(UH_SECT, "Record", 1, ini);
    cfg_colour   = GetPrivateProfileIntA(UH_SECT, "Colour", 1, ini);
    cfg_hidemain = GetPrivateProfileIntA(UH_SECT, "HideMain", 1, ini);
    cfg_portraits = GetPrivateProfileIntA(UH_SECT, "Portraits", 1, ini);
    cfg_names    = GetPrivateProfileIntA(UH_SECT, "Names", 1, ini);
    cfg_select   = GetPrivateProfileIntA(UH_SECT, "Select", 1, ini);
    cfg_layout   = GetPrivateProfileIntA(UH_SECT, "Layout", 0, ini);
    cfg_flyin    = GetPrivateProfileIntA(UH_SECT, "CardFlyIn", 0, ini);
    cfg_log      = GetPrivateProfileIntA(UH_SECT, "Log", 1, ini);
    cfg_cost     = GetPrivateProfileIntA(UH_SECT, "PriceLine", 1, ini);   /* 0.48 */
    GetPrivateProfileStringA(UH_SECT, "PricePanel", "unit_cost", cfg_costPanel, sizeof cfg_costPanel, ini);
    GetPrivateProfileStringA(UH_SECT, "PriceMp", "unit_cost_mp", cfg_costMp, sizeof cfg_costMp, ini);
    GetPrivateProfileStringA(UH_SECT, "PriceCp", "unit_cost_cp", cfg_costCp, sizeof cfg_costCp, ini);
    GetPrivateProfileStringA(UH_SECT, "Spawners", SPAWNERS_DEF, cfg_spawners, sizeof cfg_spawners, ini);
    GetPrivateProfileStringA(UH_SECT, "NotEmplacements", NOTEMP_DEF, cfg_notemp, sizeof cfg_notemp, ini);
    GetPrivateProfileStringA(UH_SECT, "AsMen", ASMEN_DEF, cfg_asmen, sizeof cfg_asmen, ini);
    GetPrivateProfileStringA(UH_SECT, "NotLost", NOTLOST_DEF, cfg_notlost, sizeof cfg_notlost, ini);
    cfg_armycheck = GetPrivateProfileIntA(UH_SECT, "ArmyCheck", 1, ini);
    cfg_lostveh   = GetPrivateProfileIntA(UH_SECT, "LostVehicles", 1, ini);            /* 0.52 */
    GetPrivateProfileStringA(UH_SECT, "UsedUpTag", "pod_spent", cfg_usedtag, sizeof cfg_usedtag, ini);
    GetPrivateProfileStringA(UH_SECT, "UsedUp", USEDUP_DEF, cfg_usedup, sizeof cfg_usedup, ini);
    GetPrivateProfileStringA(UH_SECT, "PossessedTag", "possessed", cfg_posstag, sizeof cfg_posstag, ini);
    GetPrivateProfileStringA(UH_SECT, "PossessedCrewTag", "possessed_talk", cfg_posscrew, sizeof cfg_posscrew, ini);
    GetPrivateProfileStringA(UH_SECT, "EmplacementTag", "cannon", cfg_emptag, sizeof cfg_emptag, ini);
    g_open = cfg_open != 0;
    /* 0.24: unit caps */
    cfg_uc       = GetPrivateProfileIntA(UC_SECT, "Enabled", 1, ini);
    cfg_ucLimits = GetPrivateProfileIntA(UC_SECT, "Limits", 1, ini);
    GetPrivateProfileStringA(UC_SECT, "Tag", "uc_", cfg_ucTag, sizeof cfg_ucTag, ini);
    GetPrivateProfileStringA(UC_SECT, "CapText", UC_CAPTEXT_DEF, cfg_ucCapText, sizeof cfg_ucCapText, ini);
    GetPrivateProfileStringA(UC_SECT, "LimitText", UC_LIMTEXT_DEF, cfg_ucLimText, sizeof cfg_ucLimText, ini);
    snprintf(g_ucCapBase, sizeof g_ucCapBase, "%s", cfg_ucCapText); snprintf(g_ucLimBase, sizeof g_ucLimBase, "%s", cfg_ucLimText);
    for (int k = 0; k < 4; k++) {       /* 0.31: per army */
        char key[32];
        snprintf(key, sizeof key, "CapText_%s", UC_ARMIES[k]);   GetPrivateProfileStringA(UC_SECT, key, "", cfg_ucCapA[k], sizeof cfg_ucCapA[k], ini);
        snprintf(key, sizeof key, "LimitText_%s", UC_ARMIES[k]); GetPrivateProfileStringA(UC_SECT, key, "", cfg_ucLimA[k], sizeof cfg_ucLimA[k], ini);
    }
    {   /* a tag prefix the engine keeps as one word, and not the unit history's own */
        int ok = cfg_ucTag[0] != 0 && _strnicmp(cfg_ucTag, "uh_", 3);
        for (const char *c = cfg_ucTag; *c && ok; c++) ok = (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_';
        if (!ok) { logf_("unit caps: Tag=\"%s\" is not a plain lower case word - uc_ used", cfg_ucTag); strcpy(cfg_ucTag, "uc_"); }
    }
    static char sec[16384];
    DWORD sl = GetPrivateProfileSectionA(UC_SECT, sec, sizeof sec, ini);
    if (sl >= sizeof sec - 2) logf_("unit caps: [UnitCaps] longer than %u characters - the rest is not read", (unsigned)sizeof sec);
    uc_parse_section(sec);
    g_ucIniPools = g_nucp;                                                  /* 0.25 */
    cfg_ucMod  = GetPrivateProfileIntA(UC_SECT, "ModFiles", 1, ini);
    cfg_ucInfo = GetPrivateProfileIntA(UC_SECT, "Info", 1, ini);
    GetPrivateProfileStringA(UC_SECT, "InfoCap", UC_INFOCAP_DEF, cfg_ucInfoCap, sizeof cfg_ucInfoCap, ini);
    GetPrivateProfileStringA(UC_SECT, "InfoLimit", UC_INFOLIM_DEF, cfg_ucInfoLim, sizeof cfg_ucInfoLim, ini);
    snprintf(g_ucInfoCapBase, sizeof g_ucInfoCapBase, "%s", cfg_ucInfoCap); snprintf(g_ucInfoLimBase, sizeof g_ucInfoLimBase, "%s", cfg_ucInfoLim);
    for (int k = 0; k < 4; k++) {       /* 0.31: per army */
        char key[32];
        snprintf(key, sizeof key, "InfoCap_%s", UC_ARMIES[k]);   GetPrivateProfileStringA(UC_SECT, key, "", cfg_ucInfoCapA[k], sizeof cfg_ucInfoCapA[k], ini);
        snprintf(key, sizeof key, "InfoLimit_%s", UC_ARMIES[k]); GetPrivateProfileStringA(UC_SECT, key, "", cfg_ucInfoLimA[k], sizeof cfg_ucInfoLimA[k], ini);
    }
    g_ucArmyIdx = -2;
    GetPrivateProfileStringA(UC_SECT, "Border", "uc_limited", cfg_ucBorder, sizeof cfg_ucBorder, ini);    /* 0.26 */
    GetPrivateProfileStringA(UC_SECT, "BorderRare", "uc_rare", cfg_ucBorder1, sizeof cfg_ucBorder1, ini);    /* 0.29 / 0.30 */
    cfg_ucRareMax = GetPrivateProfileIntA(UC_SECT, "RareMax", 2, ini); if (cfg_ucRareMax < 1 || cfg_ucRareMax > 999) cfg_ucRareMax = 2;
}

static const char *state(int want, int found, int installed)
{
    return !want ? "off (ini)" : !found ? "OFF (engine code not recognised)" : installed ? "ON" : "OFF (VirtualProtect failed)";
}

static void install(const char *exe)
{
    if (_strnicmp(exe, "call_to_arms", 12)) return;
    if (!cfg_enabled) { logf_(UH_NAME " " UH_VERSION ": Enabled=0, not installed"); return; }
    if (strstr(exe, "_ed") || strstr(exe, "_server")) {
        logf_(UH_NAME " " UH_VERSION " loaded into %s: nothing to do here (the campaign page and its battles run in the game exe) - inert", exe);
        return;
    }
    uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
    if (!find_all(base)) { logf_(UH_NAME " " UH_VERSION " loaded into %s (timestamp %08X): campaign page not recognised - inert", exe, g_timestamp); return; }
    logf_(UH_NAME " " UH_VERSION " loaded into %s (timestamp %08X)", exe, g_timestamp);

    InitializeCriticalSection(&g_accLock);
    { const char *ue = uc_find(); if (ue) logf_("unit caps: %s", ue); }       /* 0.24 */
    { const char *ui = uc_find_info(); if (ui) logf_("unit caps: card count: %s", ui); }   /* 0.25 */
    int page = 0, panels = 0, kill = 0, member = 0;
    int pageFound = g_okUi && g_okSquads && g_okStats;                      /* stats: the entity flag byte comes from there */
    if (cfg_page && pageFound) {
        Hook h[] = {
            { V_VIEW, SL_BIND, (void *)hk_view_bind, &o_viewBind },
            { V_VIEW, SL_NOTIFY, (void *)hk_view_notify, &o_viewNotify },
            { V_VIEW, SL_VIEW_UPDATE, (void *)hk_view_update, &o_viewUpdate },
            { V_VIEW, SL_EVENT, (void *)hk_view_event, &o_viewEvent },
        };
        page = install_set(h, g_okEvent ? 4 : 3);
        if (page && g_okPanels) {
            Hook p[] = {
                { V_PANELVET, SL_NOTIFY, (void *)hk_panel_notify0, &o_panelNotify[0] },
                { V_PANELSTAGE, SL_NOTIFY, (void *)hk_panel_notify1, &o_panelNotify[1] },
                { V_PANELR[0], SL_NOTIFY, (void *)hk_panel_notify2, &o_panelNotify[2] },
                { V_PANELR[1], SL_NOTIFY, (void *)hk_panel_notify3, &o_panelNotify[3] },
                { V_PANELR[2], SL_NOTIFY, (void *)hk_panel_notify4, &o_panelNotify[4] },
            };
            panels = install_set(p, 5);
        }
    }
    int guide = 0;                                                          /* 0.36: independent of the army page */
    if (cfg_guide && g_okGuide) {
        Hook g[] = {
            { V_CREATE, SL_BIND, (void *)hk_create_bind, &o_createBind },
            { V_CREATE, SL_NOTIFY, (void *)hk_create_notify, &o_createNotify },
            { V_CREATE, SL_VIEW_UPDATE, (void *)hk_create_update, &o_createUpdate },
            { V_FBTN, SL_BTN_CLICK, (void *)hk_fbtn_click, &o_fbtnClick },
            { V_PBTN, SL_BTN_CLICK, (void *)hk_pbtn_click, &o_pbtnClick },
        };
        guide = V_PBTN ? install_set(g, 5) : 0;
    }
    if (page && g_okMember) {
        Hook m[] = { { V_INSP, SL_NOTIFY, (void *)hk_insp_notify, &o_inspNotify } };
        member = install_set(m, 1);
    }
    int killFound = g_okKill && g_okTags && g_okCost && g_okSquads;        /* squads: the breed path offset comes from there */
    if ((cfg_bestkill || cfg_record) && killFound) {
        Hook h[] = {
            { V_ACTOR, g_killSlot, (void *)hk_kill_actor, &o_killActor },
            { V_HUMAN, g_killSlot, (void *)hk_kill_human, &o_killHuman },
        };
        kill = install_set(h, 2);
    }
    int count = 0;                                                          /* 0.52 */
    if (cfg_record && kill && g_okCount) {
        Hook c[] = { { V_COUNT, g_countSlot, (void *)hk_count, &o_count } };
        count = install_set(c, 1);
    }
    int fly = 0;                                                            /* 0.11: no card deal-in; independent of the page */
    static AnyFn o_fly[3];
    if (!cfg_flyin && g_okFly) {
        void **vts[3] = { V_REINP, V_VETP, V_STAGEP };
        Hook f[3]; int n = 0;
        for (int c = 0; c < 3; c++)
            if (g_flyClasses & (1 << c)) { f[n].vt = vts[c]; f[n].slot = g_flySlot; f[n].fn = (void *)hk_no_flyin; f[n].orig = &o_fly[n]; n++; }
        fly = n && install_set(f, n);
    }
    logf_("%-28s %s", "unit history panel", state(cfg_page, pageFound, page));
    logf_("%-28s %s", "feature guide (new campaign)", state(cfg_guide, g_okGuide, guide));
    logf_("%-28s %s", "  follows panel clicks", state(cfg_page, pageFound && g_okPanels, panels));
    logf_("%-28s %s", "  follows member rows", state(cfg_page, pageFound && g_okMember, member));
    logf_("%-28s %s", "  kill counters", state(cfg_page, pageFound, page));
    logf_("%-28s %s", "  battles fought", state(cfg_page && cfg_battles, pageFound && g_okTags, page));
    logf_("%-28s %s", "  campaign totals", state(cfg_page, pageFound && g_okSession, page));
    logf_("%-28s %s", "  squad names / slots", state(cfg_page, pageFound && g_okRec, page));
    logf_("%-28s %s", "  campaign name / sides", state(cfg_page, pageFound && g_okFields, page));
    logf_("%-28s %s", "  portraits / flags", state(cfg_page && cfg_portraits, pageFound && g_okPics, page));
    logf_("%-28s %s", "  squad pick on the page", state(cfg_page && cfg_select, pageFound, page));
    logf_("%-28s %s", "    through its portrait", state(cfg_page && cfg_select, pageFound && g_okKids, page));
    logf_("%-28s %s", "    click on a card portrait", state(cfg_page && cfg_select, pageFound && V_CPIC != NULL, page));
    logf_("%-28s %s", "most expensive kill", state(cfg_bestkill, killFound, kill));
    logf_("%-28s %s", "battle record", state(cfg_record && cfg_page, pageFound && g_okSession, page));
    logf_("%-28s %s", "  kills / losses per battle", state(cfg_record, killFound, kill));
    logf_("%-28s %s", "  losses nobody is credited", state(cfg_record, killFound && g_okCount, count));                              /* 0.52 */
    logf_("%-28s %s", "  army check as it loads", state(cfg_record && cfg_page && cfg_armycheck, g_okEvent, page));
    logf_("%-28s %s", "  portrait of a lost man", state(cfg_record, killFound && g_okBreedPic, kill));
    logf_("%-28s %s", "  name of a lost man", state(cfg_record && cfg_names, killFound && g_okPName, kill));
    if (g_okPName) logf_("engine: soldier name exe+0x%llX name id +0x%X string free exe+0x%llX", EXE_OFF(g_humanName), O_HUMAN_NAMEID, EXE_OFF(g_opDelete));
    if (g_okDead) logf_("engine: dead flag: body +0x%X life +0x%X flags +0x%X", O_ENT_BODY, O_BODY_LIFE, O_LIFE_FLAGS);
    if (g_okCount) logf_("engine: loss counter exe+0x%llX slot %d%s player +0x%X unit in the event +0x%X | owner of a unit +0x%X relation exe+0x%llX the player's number exe+0x%llX | seat of a man +0x%X bit 28, +0x%X", EXE_OFF(g_countFn), g_countSlot,
                         count && (void *)o_count != (void *)g_countFn ? " (another dll's hook before this one)" : "", O_CNT_PLAYER, O_EV_UNIT, O_OWNER, EXE_OFF(g_relation), EXE_OFF(g_localNo), O_LINK_FLAGS, O_LINK);
    logf_("%-28s %s", "cards appear at once", state(!cfg_flyin, g_okFly, fly));
    logf_("%-28s %s", "price line (buy cards)", state(cfg_cost && cfg_page, pageFound && g_okRpCost, page));   /* 0.48 */
    if (g_okRpCost) logf_("engine: buy card unit +0x%X unit CP total +0x%X | price line \"%s\" texts \"%s\" \"%s\"", O_RP_UNIT, O_UNIT_CPT, cfg_costPanel, cfg_costMp, cfg_costCp);
    {   /* 0.24 */
        const char *us = uc_install(page, panels);
        logf_("%-28s %s", "unit caps (buy cards)", us);
        for (int i = 0; i < g_nucp; i++)
            logf_("  pool %-20s in the army at once %d, per campaign %d (0 = no rule): %s", g_ucp[i].name, g_ucp[i].cap, g_ucp[i].limit, g_ucp[i].pats);
        if (g_okUcInfo) logf_("engine: card hint virtual slot %d (exe+0x%llX) SetHint exe+0x%llX card hint +0x%X string +0x%X | mod rosters read on the first army page event, game.log %s",
                              g_ucInfoSlot, EXE_OFF(g_ucInfoFn), EXE_OFF(g_ucSetHint), O_CARD_HINT, O_HINT_STR, g_ucGameLog);
        if (g_okUc) logf_("engine: buy card can-buy exe+0x%llX locked virtual slot %d (exe+0x%llX) entry +0x%X string copy exe+0x%llX | purchase files: %s",
                          EXE_OFF(g_ucCanBuy), g_ucSlot, EXE_OFF(g_ucDlcFn), O_CARD_ENTRY, EXE_OFF(g_ucStrCopy), g_ucDir);
    }
    if (g_okFly) logf_("engine: card init exe+0x%llX fly-in virtual slot %d state +0x%X | classes with the engine answer: buy list %s, veterans %s, stage %s",
                       EXE_OFF(g_portInit), g_flySlot, O_PORT_ANIM, g_flyClasses & 1 ? "yes" : "NO", g_flyClasses & 2 ? "yes" : "NO", g_flyClasses & 4 ? "yes" : "NO");
    logf_("%-28s %s", "tithe grade = economy level", g_okRes ? "ON" : "OFF (engine code not recognised)");
    if (g_okRes) logf_("engine: session resources level +0x%X", O_SES_RES);
    logf_("battle record files: %s", g_storeDir);
    logf_("engine: session view+0x%X won +0x%X played +0x%X points +0x%X size 0x%X owner +0x%X | squad record stage +0x%X entry +0x%X name +0x%X",
          O_VIEW_SESSION, O_SES_WON, O_SES_GAMES, O_SES_POINTS, O_PT_SIZE, O_PT_OWNER, O_REC_STAGE, O_REC_UNIT, O_UNIT_NAME);
    logf_("engine: session name +0x%X army +0x%X enemy +0x%X difficulty +0x%X", O_SES_NAME, O_SES_ARMY, O_SES_ENEMY, O_SES_DIFF);
    logf_("engine: picture image +0x%X SetImage exe+0x%llX squad portrait exe+0x%llX exists exe+0x%llX | dialog children +0x%X | human breed object +0x%X portrait +0x%X",
          O_PIC_IMG, g_setImage ? EXE_OFF(g_setImage) : 0ULL, g_squadPic ? EXE_OFF(g_squadPic) : 0ULL, g_pathExists ? EXE_OFF(g_pathExists) : 0ULL,
          O_DLG_KIDS, O_HUMAN_BREEDOBJ, O_BREED_PIC);
    logf_("engine: view sel +0x%X portrait squad +0x%X panel owner +0x%X | squads exe+0x%llX rec 0x%X members +0x%X EntityById exe+0x%llX | "
          "kill exe+0x%llX slot %d stats +0x%X flags +0x%X name +0x%X breed +0x%X | tags +0x%X SetTags exe+0x%llX | ConfigLookup exe+0x%llX GetCost exe+0x%llX | loc %s",
          O_VIEW_SEL, O_PORTRAIT_SQUAD, O_PANEL_OWNER, g_squads ? EXE_OFF(g_squads) : 0ULL, O_REC_SIZE, O_REC_MEMB, g_entityById ? EXE_OFF(g_entityById) : 0ULL,
          g_killFn ? EXE_OFF(g_killFn) : 0ULL, g_killSlot, O_STATS, O_ENT_FLAGS, O_ENT_NAME, O_HUMAN_BREED, o_tags, f_settags ? EXE_OFF(f_settags) : 0ULL,
          g_configLookup ? EXE_OFF(g_configLookup) : 0ULL, g_getCost ? EXE_OFF(g_getCost) : 0ULL, g_locEntry ? "yes" : "no");
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        char path[MAX_PATH], ini[MAX_PATH], exe[MAX_PATH], *nm;
        DWORD n = GetModuleFileNameA(inst, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH - 16) return TRUE;
        char *dot = strrchr(path, '.');
        if (dot) *dot = 0;
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        nm = strrchr(exe, '\\'); nm = nm ? nm + 1 : exe;
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_ed") ? "_editor" : (strstr(nm, "_server") ? "_server" : ""));
        load_ini(ini);
        {   /* <launcher data>\payload\<fingerprint>\gem_unithistory.dll -> <launcher data>\combat_log : outlives a new launcher build */
            char d[MAX_PATH]; strncpy(d, path, MAX_PATH - 1); d[MAX_PATH - 1] = 0;
            char *p1 = strrchr(d, '\\'); if (p1) *p1 = 0;                 /* the dll's folder */
            char *p2 = strrchr(d, '\\'), *p3 = NULL;
            if (p2) { *p2 = 0; p3 = strrchr(d, '\\'); }
            if (p2 && p3 && !_stricmp(p3 + 1, "payload")) *p3 = 0;        /* ...\payload\<fingerprint> -> its parent's parent */
            else if (p2) *p2 = '\\';                                      /* any other place: next to the dll */
            snprintf(g_storeDir, sizeof g_storeDir, "%.200s\\combat_log", d);
            snprintf(g_ucDir, sizeof g_ucDir, "%.200s\\unit_caps", d);          /* 0.24 */
        }
        {   /* 0.25: <game>/binaries/x64/<exe> -> <game>; the game writes game.log under %LOCALAPPDATA% */
            snprintf(g_ucRoot, sizeof g_ucRoot, "%s", exe);
            for (int i = 0; i < 3; i++) { char *s = strrchr(g_ucRoot, 0x5C); if (s) *s = 0; }
            char la[MAX_PATH]; DWORD ln = GetEnvironmentVariableA("LOCALAPPDATA", la, sizeof la);
            if (ln && ln < sizeof la) snprintf(g_ucGameLog, sizeof g_ucGameLog, "%.200s\\digitalmindsoft\\gates of hell\\log\\game.log", la);
        }
        install(nm);
    }
    return TRUE;
}

#else
static void pend_line(const char *line) { (void)line; }
static void pend_save(FILE *f, const char *campaign) { (void)f; (void)campaign; }
/* ------------------------------------------------------------------------------------ */
/* offline test: build.bat test -> uh_test.exe [<exe> [report]]                         */
/* the finders on a mapped exe (one per process; "report" = only say what the exe has: server / editor), then the tag    */
/* fake containers. Engine functions are not called offline.                            */
/* ------------------------------------------------------------------------------------ */
static uint8_t g_fake[TC_SIZE + 16], g_ftags[12][TAG_SIZE];
static void fake_set(int n, const char **names)
{
    uint8_t *c = g_fake;
    *(uint8_t **)(c + TC_SELF_A) = c; *(uint8_t **)(c + TC_SELF_B) = c;
    for (int i = 0; i < n; i++) ms_view((MsString *)(g_ftags[i] + TAG_STR), names[i]);
    *(uint8_t **)(c + TC_VEC_BEG) = g_ftags[0]; *(uint8_t **)(c + TC_VEC_END) = g_ftags[n];
}

#include "uh_test_army.inc"
#include "uh_test_battles.inc"
int main(int argc, char **argv)
{
    int bad = 0;
    if (argc <= 1) {   /* 0.48: price format */
        static const struct { float v; const char *want; } fc[] = { { 850.f, "850" }, { 212.5f, "212.5" }, { 0.f, "0" }, { 12.f, "12" }, { 99.96f, "100" }, { -5.f, "-5" }, { 3e7f, "?" } };
        char b[24]; int ok = 1;
        for (size_t i = 0; i < sizeof fc / sizeof fc[0]; i++) { cost_fmt(fc[i].v, b, sizeof b); if (strcmp(b, fc[i].want)) { printf("  FAIL: price %g -> \"%s\", want \"%s\"\n", fc[i].v, b, fc[i].want); ok = 0; } }
        { float nan = 0.f; nan = nan / nan; cost_fmt(nan, b, sizeof b); if (strcmp(b, "?")) { printf("  FAIL: price NaN -> \"%s\"\n", b); ok = 0; } }
        printf("price line format (0.48): %s\n", ok ? "ok" : "FAIL");
        if (!ok) bad = 1;
    }
    if (argc > 1) {
        HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
        int found = find_all((uint8_t *)m);
        if (argc > 2 && !strcmp(argv[2], "report")) {   /* server / editor: the dll is inert there by exe name; just say what is in it */
            printf("%s: campaign page %s, tags %d kill %d cost %d (dll inert in this exe)\n", argv[1], found ? "present" : "not present", g_okTags, g_okKill, g_okCost);
            return 0;
        }
        printf("%s timestamp %08X\n  ui %d squads %d panels %d tags %d stats %d kill %d cost %d loc %d\n", argv[1], g_timestamp,
               g_okUi, g_okSquads, g_okPanels, g_okTags, g_okStats, g_okKill, g_okCost, g_locEntry != NULL);
        if (!found) { printf("FAIL: campaign page not recognised\n"); return 1; }
        printf("  vtables: view %llX fbtn %llX stext %llX vetp %llX stagep %llX pup %llX panels %llX %llX %llX %llX %llX squads %llX\n",
               EXE_OFF(V_VIEW), EXE_OFF(V_FBTN), EXE_OFF(V_STEXT), EXE_OFF(V_VETP), EXE_OFF(V_STAGEP), EXE_OFF(V_PUP), EXE_OFF(V_PANELVET),
               EXE_OFF(V_PANELSTAGE), EXE_OFF(V_PANELR[0]), EXE_OFF(V_PANELR[1]), EXE_OFF(V_PANELR[2]), EXE_OFF(V_SQUADS));
        printf("  dialog: notify %X text %X fbtn frame %X | FindChild %llX NotifyMap %llX SetText %llX Loc %llX / %llX\n", O_DLG_NOTIFY, O_DLG_TEXT, O_FBTN_FRAME,
               EXE_OFF(g_findChild), EXE_OFF(g_notifyMap), EXE_OFF(g_setText), g_locEntry ? EXE_OFF(g_locEntry) : 0ULL, g_locText ? EXE_OFF(g_locText) : 0ULL);
        if (g_okMember) printf("  member list: view inspector %X list %X items %X selected %X | row vtable %llX id %X label %X\n", O_VIEW_INSP, O_INSP_LIST,
               O_LB_ITEMS, O_LB_SEL, EXE_OFF(V_ITEMID), O_ITEM_ID, O_ITEM_LABEL);
        printf("  view: selected %X SelectPortrait %llX portrait squad %X ShowSquad %llX panel owner %X\n", O_VIEW_SEL, EXE_OFF(g_selectPortrait),
               O_PORTRAIT_SQUAD, EXE_OFF(g_showSquad), O_PANEL_OWNER);
        if (g_okSquads) printf("  squads: object %llX (vtable there now: %s) record %X members %X EntityById %llX human breed %X\n", EXE_OFF(g_squads),
               *(void ***)g_squads == V_SQUADS ? "eCampaignSquads" : "not yet constructed", O_REC_SIZE, O_REC_MEMB, EXE_OFF(g_entityById), O_HUMAN_BREED);
        if (g_okTags) printf("  tags: +%X ctor %llX copy %llX add %llX remove %llX SetTags %llX dtor %llX FromString %llX\n", o_tags, EXE_OFF(f_tcctor),
               EXE_OFF(f_tccopy), EXE_OFF(f_addall), EXE_OFF(f_rmall), EXE_OFF(f_settags), EXE_OFF(f_tcdtor), EXE_OFF(f_fromstr));
        if (g_okSession) printf("  session: view +%X won %X played %X points %X point size %X owner %X\n", O_VIEW_SESSION, O_SES_WON, O_SES_GAMES, O_SES_POINTS, O_PT_SIZE, O_PT_OWNER);
        if (g_okFields) printf("  session fields: name %X army %X enemy %X difficulty %X\n", O_SES_NAME, O_SES_ARMY, O_SES_ENEMY, O_SES_DIFF);
        printf("  feature guide (0.38) %s: new campaign page vtable %llX Bind %llX Notify %llX | dialog parent +%X\n", g_okGuide ? "found" : "NOT FOUND",
               g_okGuide ? EXE_OFF(V_CREATE) : 0ULL, g_okGuide ? EXE_OFF(V_CREATE[SL_BIND]) : 0ULL, g_okGuide ? EXE_OFF(V_CREATE[SL_NOTIFY]) : 0ULL, O_DLG_UP);
        if (g_timestamp == 0x6AFC6D57 && g_okGuide && O_DLG_UP != 0xF0) { printf("  FAIL: 0.38 dialog parent differs from the notes (+0xF0)\n"); bad = 1; }
        {   /* 0.38: every class a guide button may be has the picture button's click */
            static const char *const btn[] = { ".?AVeFrameButton@GUI2@@", ".?AVeLargeMenuButton@GUI2@@", ".?AVeMenuButton@GUI2@@" };
            for (int i = 0; i < 3; i++) {
                void **v = find_vtable_rtti(btn[i]);
                int ok = v && V_PBTN && v[SL_BTN_CLICK] == V_PBTN[SL_BTN_CLICK];
                printf("  button class %s: click %s\n", btn[i], ok ? "= picture button's" : "OTHER");
                if (!ok) { printf("  FAIL: 0.38 button click differs\n"); bad = 1; }
            }
        }
        if (!g_okGuide) { printf("  FAIL: new campaign page not recognised\n"); bad = 1; }
        if (g_timestamp == 0x6AFC6D57 && g_okGuide && !(EXE_OFF(V_CREATE) == 0x1026BD8 && EXE_OFF(V_CREATE[SL_BIND]) == 0xCB600 && EXE_OFF(V_CREATE[SL_NOTIFY]) == 0xCCD50))
            { printf("  FAIL: 0.36 new campaign page differs from the notes\n"); bad = 1; }
        printf("  attacking flag (0.23): %s, session +%X\n", g_okAttack ? "found" : "NOT FOUND", O_SES_ATTACK);
        if (g_timestamp == 0x6AFC6D57 && !(g_okAttack && O_SES_ATTACK == 0x248)) { printf("  FAIL: 0.23 attacking flag differs from the 1.069 notes\n"); bad = 1; }
        if (g_okRec) printf("  squad record: stage %X entry %X entry name %X\n", O_REC_STAGE, O_REC_UNIT, O_UNIT_NAME);
        if (g_okPics) printf("  pictures: class %llX image %X SetImage %llX squad portrait %llX assign %llX normalise %llX exists %llX dtor %llX\n", EXE_OFF(V_PIC), O_PIC_IMG,
               EXE_OFF(g_setImage), EXE_OFF(g_squadPic), EXE_OFF(g_pathAssign), EXE_OFF(g_pathNorm), EXE_OFF(g_pathExists), EXE_OFF(g_pathDtor));
        printf("  dialog children %s %X | soldier portrait %s: human breed object %X portrait name %X\n", g_okKids ? "found" : "NOT FOUND", O_DLG_KIDS,
               g_okBreedPic ? "found" : "NOT FOUND", O_HUMAN_BREEDOBJ, O_BREED_PIC);
        if (g_okKill) printf("  kill: eActor vt[%d] %llX stats %X flags %X name %X\n", g_killSlot, EXE_OFF(g_killFn), O_STATS, O_ENT_FLAGS, O_ENT_NAME);
        if (g_okKill) {   /* 0.47: entry hooked with a 5-byte jmp (GEM Fauna 0.15 kill as man) */
            uint8_t *fn = g_killFn, keep[5]; int slot = g_killSlot, st = O_STATS, fl = O_ENT_FLAGS; DWORD op;
            memcpy(keep, fn, 5);
            if (VirtualProtect(fn, 5, PAGE_EXECUTE_READWRITE, &op)) {
                fn[0] = 0xE9; fn[1] = 0x11; fn[2] = 0x22; fn[3] = 0x33; fn[4] = 0x04;
                const char *e1 = find_stats(), *e2 = e1 ? e1 : find_kill();
                int ok = !e1 && !e2 && g_killFn == fn && g_killSlot == slot && (int)O_STATS == st && (int)O_ENT_FLAGS == fl;
                memcpy(fn, keep, 5); VirtualProtect(fn, 5, op, &op);
                printf("  kill credit with a jmp at its entry (0.47): %s\n", ok ? "found, same function / slot / offsets" : (e2 ? e2 : "DIFFERENT"));
                if (!ok) bad = 1;
                find_stats(); find_kill();
            } else { printf("  FAIL: 0.47 jmp test: VirtualProtect\n"); bad = 1; }
        }
        if (g_okCost) printf("  cost: Tag %llX ConfigLookup %llX ~Tag %llX GetCost %llX\n", EXE_OFF(g_tagFromStr), EXE_OFF(g_configLookup), EXE_OFF(g_tagDtor), EXE_OFF(g_getCost));
        printf("  price line (0.48) %s: buy card unit +%X unit CP total +%X\n", g_okRpCost ? "found" : "NOT FOUND", O_RP_UNIT, O_UNIT_CPT);
        if (!g_okRpCost) { printf("  FAIL: 0.48 price line not found\n"); bad = 1; }
        if (g_timestamp == 0x6AFC6D57 && g_okRpCost && !(O_RP_UNIT == 0x2E8 && O_UNIT_CPT == 0x3C0 && EXE_OFF(g_getCost) == 0xD50820)) { printf("  FAIL: 0.48 offsets differ from the notes (card +0x2E8, CP +0x3C0, GetCost exe+0xD50820)\n"); bad = 1; }
        if (!(g_okUi && g_okSquads && g_okMember && g_okPanels && g_okTags && g_okStats && g_okKill && g_okCost && g_locEntry && g_okSession && g_okRec && g_okFields && g_okPics && g_okKids && g_okBreedPic && g_okEvent && g_okDead)) { printf("  FAIL: a part was not found\n"); bad = 1; }
        /* 0.4: the values the 1.069 notes give (session view+0x1D8, won 0x270, played 0x274, points 0x2C8 / 0x210, owner 0xE8; record stage 0x68, entry 0x70 / 0x48) */
        if (g_timestamp == 0x6AFC6D57 && !(O_VIEW_SESSION == 0x1D8 && O_SES_WON == 0x270 && O_SES_GAMES == 0x274 && O_SES_POINTS == 0x2C8 && O_PT_SIZE == 0x210 && O_PT_OWNER == 0xE8 &&
              O_REC_STAGE == 0x68 && O_REC_UNIT == 0x70 && O_UNIT_NAME == 0x48 && O_SES_NAME == 0x80 && O_SES_ARMY == 0xA0 && O_SES_ENEMY == 0x100 && O_SES_DIFF == 0x160)) { printf("  FAIL: 0.4 offsets differ from the 1.069 notes\n"); bad = 1; }
        printf("  soldier name (0.19) %s: GetName %llX name id %X delete %llX\n", g_okPName ? "found" : "NOT FOUND", g_okPName ? EXE_OFF(g_humanName) : 0ULL, O_HUMAN_NAMEID,
               g_okPName ? EXE_OFF(g_opDelete) : 0ULL);
        if (!g_okPName) { printf("  FAIL: soldier name not found\n"); bad = 1; }
        printf("  dead flag (0.51) %s: body %X life %X flags %X\n", g_okDead ? "found" : "NOT FOUND", O_ENT_BODY, O_BODY_LIFE, O_LIFE_FLAGS);
        if (g_timestamp == 0x6AFC6D57 && !(O_ENT_BODY == 0x578 && O_BODY_LIFE == 0x18 && O_LIFE_FLAGS == 0x174)) { printf("  FAIL: 0.51 dead flag differs from the notes\n"); bad = 1; }
        printf("  loss counter (0.52) %s: %llX slot %d, player %X, unit in the event %X, owner %X, relation %llX, the player's number %llX, seat %X %X\n", g_okCount ? "found" : "NOT FOUND", g_okCount ? EXE_OFF(g_countFn) : 0ULL, g_countSlot,
               O_CNT_PLAYER, O_EV_UNIT, O_OWNER, g_okCount ? EXE_OFF(g_relation) : 0ULL, g_okCount ? EXE_OFF(g_localNo) : 0ULL, O_LINK_FLAGS, O_LINK);
        if (!g_okCount) { printf("  FAIL: 0.52 loss counter not found\n"); bad = 1; }
        if (g_timestamp == 0x6AFC6D57 && g_okCount && !(EXE_OFF(g_countFn) == 0xA75450 && g_countSlot == 4 && O_CNT_PLAYER == 8 && O_EV_UNIT == 0x10 && O_OWNER == 0xDA8 && EXE_OFF(g_relation) == 0xA65410 && EXE_OFF(g_localNo) == 0x14AEF38 && O_LINK_FLAGS == 0x1C0 && O_LINK == 0x560))
            { printf("  FAIL: 0.52 loss counter differs from the notes\n"); bad = 1; }
        if (g_okCount) {   /* another dll (GEM Fauna) has its hook in the slot, or a jmp at the entry of the function ; something else of the engine in the slot is not taken for it */
            void **vt = V_COUNT + g_countSlot, *was = *vt; DWORD op; uint8_t *fn = g_countFn, keep[5]; int ok = 0;
            if (VirtualProtect(vt, 8, PAGE_READWRITE, &op)) {
                *vt = (void *)find_count; ok = !find_count() && g_countSlot == SL_COUNT && g_countFn == fn;
                *vt = (void *)g_killFn; ok &= find_count() != NULL; *vt = was; VirtualProtect(vt, 8, op, &op);
            }
            if (VirtualProtect(fn, 5, PAGE_EXECUTE_READWRITE, &op)) { memcpy(keep, fn, 5); fn[0] = 0xE9; fn[1] = 0x11; ok &= !find_count() && g_countFn == fn; memcpy(fn, keep, 5); VirtualProtect(fn, 5, op, &op); } else ok = 0;
            ok &= !find_count(); printf("  loss counter with another dll's hook in its slot, or at its entry: %s\n", ok ? "found" : "FAIL"); if (!ok) bad = 1;
        }
        if (g_timestamp == 0x6AFC6D57 && g_okPName && !(EXE_OFF(g_humanName) == 0x99ADE0 && O_HUMAN_NAMEID == 0x1398 && EXE_OFF(g_opDelete) == 0xDA1E38)) { printf("  FAIL: 0.19 offsets differ from the notes\n"); bad = 1; }
        /* 0.6: picture layers +0x148, dialog children +0xD8, human -> breed object +0x1390 -> portrait name +0x5C8 */
        if (g_timestamp == 0x6AFC6D57 && !(O_PIC_IMG == 0x148 && O_DLG_KIDS == 0xD8 && O_HUMAN_BREEDOBJ == 0x1390 && O_BREED_PIC == 0x5C8 &&
              EXE_OFF(g_setImage) == 0xAC5800 && EXE_OFF(g_squadPic) == 0x1964D0 && EXE_OFF(g_pathExists) == 0x673A30)) { printf("  FAIL: 0.6 offsets differ from the 1.069 notes\n"); bad = 1; }
        {   /* a picture = ePictureDialog or a class built on it */
            void **rz = find_vtable_rtti(".?AV?$eResizeable@VePictureDialog@@@GUI@@"), **cl = find_vtable_rtti(".?AVeClickablePictureDialog@@");
            int okp = vt_is_picture(V_PIC) && !vt_is_picture(V_BREED) && !vt_is_picture(V_HUMAN) && (!rz || vt_is_picture(rz)) && (!cl || vt_is_picture(cl));
            printf("  picture classes: plain yes, resizeable %s, clickable %s, breed / human no: %s\n", rz ? (vt_is_picture(rz) ? "yes" : "NO") : "absent",
                   cl ? (vt_is_picture(cl) ? "yes" : "NO") : "absent", okp ? "ok" : "FAIL");
            if (!okp) bad = 1;
            printf("  clickable picture: click handler (slot 46) %s\n", V_CPIC ? "sends notify 7: ok" : "NOT the known one (portraits not clickable)");
            if (g_timestamp == 0x6AFC6D57 && !V_CPIC) bad = 1;
        }
        printf("  picture button (0.34): %s | class %llX click %llX SetResource %llX\n", V_PBTN && g_pbRes ? "found" : "NOT FOUND", V_PBTN ? EXE_OFF(V_PBTN) : 0ULL,
               V_PBTN ? EXE_OFF(V_PBTN[SL_BTN_CLICK]) : 0ULL, g_pbRes ? EXE_OFF(g_pbRes) : 0ULL);
        if (!V_PBTN || !g_pbRes || V_PBTN[SL_BTN_CLICK] != V_FBTN[SL_BTN_CLICK]) { printf("  FAIL: picture button\n"); bad = 1; }
        if (g_timestamp == 0x6AFC6D57 && g_pbRes && !(EXE_OFF(V_PBTN) == 0x102F3B0 && EXE_OFF(g_pbRes) == 0x119230)) { printf("  FAIL: 0.34 offsets differ from the notes\n"); bad = 1; }
        printf("  resources level (0.13): %s, session +%X\n", g_okRes ? "found" : "NOT FOUND", O_SES_RES);
        if (g_timestamp == 0x6AFC6D57 && !(g_okRes && O_SES_RES == 0x21C)) { printf("  FAIL: 0.13 resources level differs from the 1.069 notes\n"); bad = 1; }
        {   /* 0.11: card fly-in switch */
            printf("  card fly-in (0.11): %s | init %llX slot %d state +%X | engine answer: buy list %s, veterans %s, stage %s | replacement answers %d\n",
                   g_okFly ? "found" : "NOT FOUND", g_portInit ? EXE_OFF(g_portInit) : 0ULL, g_flySlot, O_PORT_ANIM,
                   g_flyClasses & 1 ? "yes" : "NO", g_flyClasses & 2 ? "yes" : "NO", g_flyClasses & 4 ? "yes" : "NO", (int)hk_no_flyin(NULL));
            if (hk_no_flyin(NULL)) bad = 1;
            if (g_timestamp == 0x6AFC6D57 && !(g_okFly && EXE_OFF(g_portInit) == 0x193780 && g_flySlot == 85 && O_PORT_ANIM == 0x2B0 && g_flyClasses == 7)) {
                printf("  FAIL: 0.11 card fly-in differs from the 1.069 notes\n"); bad = 1; }
        }
        if (uc_selftest_exe()) bad = 1;                     /* 0.24 */
        if (uc_selftest_mod_exe(argv[1])) bad = 1;          /* 0.25 */
    }
    /* tag logic */
    struct { int n; const char *t[6]; int battles, marked, kcost; char ktype; const char *kname; const char *rm; } cs[] = {
        { 3, { "_user", "imperial_guard", "player" }, 0, 0, 0, 0, "", "" },
        { 3, { "_user", "uh_dep", "uh_b_4" }, 4, 1, 0, 0, "", "uh_dep uh_b_4" },
        { 2, { "uh_b_12", "uh_k_635_v_griffon" }, 12, 0, 635, 'v', "griffon", "uh_b_12 uh_k_635_v_griffon" },
        { 3, { "uh_k_7_h_mp+ig+warhammer+ig_guncrew", "uh_k_30_h_mp+tg+warhammer+bp_trooper", "uh_dep" }, 0, 1, 30, 'h', "mp/tg/warhammer/bp_trooper",
          "uh_k_7_h_mp+ig+warhammer+ig_guncrew uh_k_30_h_mp+tg+warhammer+bp_trooper uh_dep" },
        { 5, { "uh_b_", "uh_b_x1", "uh_k_12", "uh_k_12_x_name", "uh_depx" }, 0, 0, 0, 0, "", "" },
        { 2, { "uh_b_3", "uh_b_2" }, 3, 0, 0, 0, "", "uh_b_3 uh_b_2" },
    };
    for (size_t i = 0; i < sizeof cs / sizeof *cs; i++) {
        Hist h; int has;
        fake_set(cs[i].n, cs[i].t);
        container_hist(g_fake, &h, "_user", &has);
        int ok = h.battles == cs[i].battles && h.marked == cs[i].marked && h.kcost == cs[i].kcost && h.ktype == cs[i].ktype &&
                 !strcmp(h.kname, cs[i].kname) && !strcmp(h.rm, cs[i].rm) && has == (i < 2);
        printf("  tag case %zu: battles %d marked %d best %d %c \"%s\" user %d %s\n", i, h.battles, h.marked, h.kcost, h.ktype ? h.ktype : '-', h.kname, has, ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    struct { const char *in; int ok; const char *enc; } ns[] = {
        { "mp/ig/warhammer/ig_guncrew", 1, "mp+ig+warhammer+ig_guncrew" }, { "Leman_Russ", 1, "leman_russ" },
        { "squad(ig)", 0, "" }, { "a b", 0, "" }, { "", 0, "" }, { "t-34.85", 1, "t-34.85" },
    };
    for (size_t i = 0; i < sizeof ns / sizeof *ns; i++) {
        char enc[NAME_MAX_] = "", dec[NAME_MAX_] = "";
        int r = name_encode(ns[i].in, enc, sizeof enc);
        if (r) name_decode(enc, strlen(enc), dec);
        int ok = r == ns[i].ok && (!r || !strcmp(enc, ns[i].enc));
        printf("  name case %zu: \"%s\" -> %s \"%s\" -> \"%s\" %s\n", i, ns[i].in, r ? "tag" : "refused", enc, dec, ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    char pn[NAME_MAX_]; plain_name("mp/ig/warhammer/ig_guncrew", pn, sizeof pn);
    int okp = !strcmp(pn, "ig guncrew");
    int s1 = cost_slot("griffon"); strcpy(g_costs[s1].name, "griffon"); g_costs[s1].cost = 635;
    int okc = cost_slot("griffon") == s1 && cost_slot("basilisk") != s1 && cost_slot("basilisk") >= 0;
    char pk[128], pb[128];
    pick_tags("uh_dep uh_b_4 uh_k_30_h_mp+tg+x  uh_k_7_v_griffon", 1, pk, sizeof pk);
    pick_tags("uh_dep uh_b_4 uh_k_30_h_mp+tg+x  uh_k_7_v_griffon", 0, pb, sizeof pb);
    int okt = !strcmp(pk, "uh_k_30_h_mp+tg+x uh_k_7_v_griffon") && !strcmp(pb, "uh_dep uh_b_4");
    printf("  plain name \"%s\" %s | cost cache %s | tag split \"%s\" / \"%s\" %s\n", pn, okp ? "OK" : "FAIL", okc ? "OK" : "FAIL", pk, pb, okt ? "OK" : "FAIL");
    if (!okp || !okc || !okt) bad = 1;
    /* 0.4: page logic */
    {
        CmRow r[5]; memset(r, 0, sizeof r);
        static const int st[5] = { 0, 3, 1, 6, 1 };
        for (int i = 0; i < 5; i++) { r[i].stage = st[i]; r[i].order = i; }
        qsort(r, 5, sizeof r[0], cm_cmp);
        int oks = r[0].order == 2 && r[1].order == 4 && r[2].order == 1 && r[3].order == 3 && r[4].order == 0;
        {   /* 0.34: the battle log's orders */
            static const struct { int won; char kind; const char *w; } bt[5] = { { 1, 'd', "Varn" }, { 0, 'a', "Carrow" }, { 1, 'a', "" }, { 0, 0, "Agromir" }, { 1, 'a', "Carrow" } };
            static const int want[5][5] = { { 4, 3, 2, 1, 0 }, { 0, 1, 2, 3, 4 }, { 4, 2, 0, 3, 1 }, { 4, 2, 1, 0, 3 }, { 3, 4, 1, 0, 2 } };
            static Battle keep[5]; int kn = g_nbat, ok5 = 1;
            memcpy(keep, g_bat, sizeof keep); memset(g_bat, 0, sizeof keep); g_nbat = 5;
            for (int i = 0; i < 5; i++) { g_bat[i].n = i + 1; g_bat[i].won = bt[i].won; g_bat[i].kind = bt[i].kind; strcpy(g_bat[i].world, bt[i].w); }
            for (g_bsort = 0; g_bsort < 5; g_bsort++) { bl_order(); if (memcmp(g_bord, want[g_bsort], sizeof want[0])) { ok5 = 0; printf("  battle log order %d: %d %d %d %d %d FAIL\n", g_bsort, g_bord[0], g_bord[1], g_bord[2], g_bord[3], g_bord[4]); } }
            g_bsort = 0; memcpy(g_bat, keep, sizeof keep); g_nbat = kn;
            printf("  battle log sort orders (0.34): %s\n", ok5 ? "OK" : "FAIL");
            if (!ok5) bad = 1;
        }
        char a[64], b2[64], c[64], d[64];
        clean_name("(1+) <c(ff0000)>Leman Russ</c> Battle Tank", a, sizeof a, 40);
        clean_name("Armoured Fist Autogun Squad With Extras", b2, sizeof b2, 22);
        clean_name("\xD0\x96\xD0\xA3\xD0\xA0\xD0\x9D\xD0\x90\xD0\x9B", c, sizeof c, 3);
        clean_name("", d, sizeof d, 10);
        int okn = !strcmp(a, "Leman Russ Battle Tank") && !strcmp(b2, "Armoured Fist Autogun...") && !strcmp(c, "\xD0\x96\xD0\xA3\xD0\xA0...") && !d[0];
        int okp = pg_pages(0, 10) == 1 && pg_pages(10, 10) == 1 && pg_pages(11, 10) == 2 && pg_clamp(5, 11, 10) == 1 && pg_clamp(-1, 30, 10) == 0 && pg_clamp(2, 30, 10) == 2 &&
                  cm_pages(17) == 2 && cm_clamp(9, 17) == 1;
        int okl = !strcmp(slot_label(0), "VET") && !strcmp(slot_label(5), "V") && !strcmp(slot_label(7), "EMP") && !strcmp(slot_label(9), "?");
        printf("  page: sort %s | names \"%s\" \"%s\" %s | pages %s | slots %s\n", oks ? "OK" : "FAIL", a, b2, okn ? "OK" : "FAIL", okp ? "OK" : "FAIL", okl ? "OK" : "FAIL");
        if (!oks || !okn || !okp || !okl) bad = 1;
    }
{
        char title[720], label[512];
        const char *flamer = "Terminator Squad (Heavy Flamer) (Deep Strike)";
        fallen_fit(label, sizeof label, flamer, 220, 0);
        int ok = !strcmp(label, "<f(techno_narrow)s(15)>Terminator Squad (Heavy Flamer) (Deep Strike)") &&
                 fallen_width(flamer, 0) == 263 && fallen_width(flamer, 1) == 218;
        fallen_fit(label, sizeof label, "Terminator Apothecary (Deep Strike)", 220, 0);
        ok &= !strcmp(label, "Terminator Apothecary (Deep Strike)");
        fallen_fit(label, sizeof label, "Auxilia Storm Anti-Tank Squad", 220, 1);
        ok &= !strcmp(label, "Auxilia Storm Anti-Tank Squad");
        fallen_title(title, sizeof title, "Ultramar Auxiliary AT Stormtrooper", "Marcus Antonius", 0);
        ok &= strstr(title, "Ultramar Auxiliary AT Stormtrooper") && strstr(title, "Marcus Antonius") && strchr(title, '\n') && !strstr(title, "...");
        fallen_title(title, sizeof title, "Terminator Apothecary", "Maximus Valerius", 0);
        ok &= strstr(title, "<f(techno_narrow)s(15)>") && !strchr(title, '\n') && strstr(title, "Maximus Valerius");
        fallen_fit(label, sizeof label, flamer, 132, 1);
        ok &= strchr(label, '\n') != NULL;
        for (char *p = label; *p; p++) if (*p == '\n') *p = ' ';
        ok &= !strcmp(label, flamer);
        fallen_fit(label, sizeof label, "\xD0\x96\xD0\x96\xD0\x96", 14, 1);
        ok &= !strcmp(label, "\xD0\x96\n\xD0\x96\n\xD0\x96");
        printf("  fallen card labels: full class, personal name, squad, killer and UTF-8 wrap %s\n", ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }

    {
        char path[200];
        result_flag_path("IG", path, sizeof path);
        int ok = !strcmp(path, "/interface/pages/main/dynamic_campaign/flag_result_ig");
        result_flag_path("csm", path, sizeof path);
        ok &= !strcmp(path, "/interface/pages/main/dynamic_campaign/flag_result_csm");
        result_flag_path("", path, sizeof path);
        ok &= !path[0];
        result_flag_path("bad/code", path, sizeof path);
        ok &= !path[0];
        printf("  combat log result flags: %s\n", ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }

    /* 0.5: battle record */
    {
        InitializeCriticalSection(&g_accLock);
        char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
        snprintf(g_storeDir, sizeof g_storeDir, "%.200suh_test_combat_log", tmp);
        char path[MAX_PATH + 80]; store_path("Test: IG 3", path, sizeof path); DeleteFileA(path);
        store_load("Test: IG 3");
        int ok1 = !g_last.valid && !g_nbat && strstr(path, "\\Test_ IG 3_") != NULL;
        Snap s; memset(&s, 0, sizeof s); strcpy(s.name, "Test: IG 3");
        strcpy(g_storeName, "Test: IG 3");                                  /* the campaign the kill hook collects for */
        s.games = 3; s.won = 2; s.men = 60; s.veh = 4; s.ground = 5; s.points = 32; s.kinf = 100; s.kveh = 7;
        int c1 = observe_core(&s, 1796688000, 1);                           /* baseline */
        acc_kill('h', 30, "mp/tg/warhammer/bp_trooper"); acc_kill('v', 635, "griffon"); acc_kill('h', 0, "");
        acc_fallen('h', "mp/ig/warhammer/ig_guncrew", 12, 2, 'v', "griffon", "cadian_guncrew(ig)", "ig_guncrew"); acc_seen();
        Snap t = s; t.games = 4; t.won = 3; t.men = 57; t.veh = 3; t.ground = 6; t.kinf = 101; t.kveh = 8;
        int c2 = observe_core(&t, 1796688000, 0);                           /* a battle, seen by the kill hook */
        g_clTried = 1; g_clWorld = NULL;
        int bw0 = worlds_fill((const uint8_t *)&s) == 0 && !g_bat[0].world[0];           /* no CampaignLink: nothing named */
        g_clWorld = t_cl_world;
        int bw1 = worlds_fill((const uint8_t *)&s) == 1 && !strcmp(g_bat[0].world, "Saint Orla") && worlds_fill((const uint8_t *)&s) == 0;   /* battle 4 = game 3 */
        int ok2 = c1 == 1 && c2 == 3 && g_nbat == 1 && g_bat[0].n == 4 && g_bat[0].won == 1 && g_bat[0].check == 2 && g_bat[0].kinf == 2 && g_bat[0].kveh == 1 &&
                  lost_men(&g_bat[0]) == 1 && lost_veh(&g_bat[0]) == 0 && g_bat[0].bestCost == 635 && g_bat[0].bestType == 'v' && g_nfall == 1 && g_fall[0].n == 4 && !g_acc.calls;
        Snap u = t; u.games = 5; u.men = 50; u.kinf = 110;
        int c3 = observe_core(&u, 1796688000, 0);                           /* a battle the hook did not see: counters */
        int ok3 = c3 == 3 && g_nbat == 2 && g_bat[1].won == 0 && g_bat[1].check == 4 && g_bat[1].kinf == 9 && g_bat[1].kveh == 0 && lost_men(&g_bat[1]) == 0;   /* 0.16: 7 men fewer and none in the kill log = no loss */
        int bw2 = worlds_fill((const uint8_t *)&s) == 0 && !g_bat[1].world[0];           /* battle 5: CampaignLink has no record of it */
        int saved = store_save("Test: IG 3");
        store_load("Test: IG 3");
        int bw3 = g_nbat == 2 && !strcmp(g_bat[0].world, "Saint Orla") && !g_bat[1].world[0] &&   /* the name (with its space) comes back from the file */
                  g_bat[0].fm == 1 && g_bat[0].fv == 0 && g_bat[0].fe == 0 && g_bat[1].fm == 0 && g_bat[1].fv == 0 && g_bat[1].fe == 0;         /* 0.16: and the kill log's losses */
        int ok4 = saved && g_last.valid && g_last.games == 5 && g_last.men == 50 && g_nbat == 2 && g_nfall == 1 && g_bat[0].bestCost == 635 && !strcmp(g_bat[0].bestName, "griffon") &&
                  !strcmp(g_bat[1].bestName, "-") && !strcmp(g_fall[0].name, "mp/ig/warhammer/ig_guncrew") && g_fall[0].kills == 12 && g_fall[0].ktype == 'v' && !strcmp(g_fall[0].killer, "griffon") &&
                  !strcmp(g_fall[0].squad, "cadian_guncrew(ig)") && !strcmp(g_fall[0].pic, "ig_guncrew");
        {   /* a 0.5 record line (no squad, no portrait) still loads */
            FILE *of = fopen(path, "a");
            if (of) { fputs("f\t5\tv\tleman_russ\t3\t1\th\tmp/tg/warhammer/bp_at\n", of); fclose(of); }
            store_load("Test: IG 3");
            ok4 = ok4 && of && g_nfall == 2 && !strcmp(g_fall[1].name, "leman_russ") && g_fall[1].type == 'v' && !strcmp(g_fall[1].squad, "-") && !strcmp(g_fall[1].pic, "-");
            store_save("Test: IG 3"); store_load("Test: IG 3");
            ok4 = ok4 && g_nfall == 2 && !strcmp(g_fall[1].squad, "-") && !strcmp(g_fall[0].pic, "ig_guncrew");
            g_nfall = 1; store_save("Test: IG 3"); store_load("Test: IG 3");
        }
        acc_kill('h', 5, "x");
        int c4 = observe_core(&u, 1796688000, 0), keep = g_acc.calls;        /* nothing new: the hook's data is kept until a bind */
        int c5 = observe_core(&u, 1796688000, 1), gone = !g_acc.calls;       /* page bound again without a result: dropped */
        Snap o = u; o.games = 4; o.won = 3;
        int c6 = observe_core(&o, 1796688000, 0);                           /* an older save: battle 5 is forgotten */
        int ok5 = c4 == 0 && keep == 1 && c5 == 4 && gone && c6 == 1 && g_nbat == 1 && g_bat[0].n == 4 && g_nfall == 1;
        char d[40], w1[96], w2[96], s1[96], g1[48], g2[48];
        battle_date(1796688000, d, sizeof d);
        world_of("IG3", w1, sizeof w1, s1, sizeof s1, g1, sizeof g1); world_of("IG3", w2, sizeof w2, s1, sizeof s1, g2, sizeof g2);
        int ok6 = strlen(d) == 14 && d[2] == '.' && d[5] == '.' && !strcmp(d + 5, ".2026.M42") && !strncmp(d, "12.", 3) && !strcmp(w1, w2) && strchr(w1, ',');
        { char d0[40]; battle_date(0, d0, sizeof d0); ok6 = ok6 && !strcmp(d0, "-"); }
        int bw4 = 0;
        {   /* a 0.9 battle line (no world) and a 0.10 one in one file; token round trip */
            FILE *of = fopen(path, "w");
            if (of) {
                fputs("b\t7\t1\t2\t50\t48\t3\t3\t9\t1\t6\t7\t1796688000\t635\tv\tgriffon\n", of);
                fputs("b\t8\t0\t4\t48\t40\t3\t2\t4\t0\t7\t6\t1796688000\t0\t-\t-\tVarn~Primaris\n", of);
                fclose(of);
            }
            store_load("Test: IG 3");
            char tk[WORLD_MAX_], un[WORLD_MAX_], e1[WORLD_MAX_], e2[WORLD_MAX_];
            world_tok("Old Solace", tk); world_untok(tk, un); world_tok("", e1); world_untok("-", e2);
            bw4 = of && g_nbat == 2 && g_bat[0].n == 7 && !g_bat[0].world[0] && !strcmp(g_bat[0].bestName, "griffon") && g_bat[1].n == 8 &&
                 !strcmp(g_bat[1].world, "Varn Primaris") && !strcmp(tk, "Old~Solace") && !strcmp(un, "Old Solace") && !strcmp(e1, "-") && !e2[0] &&
                 g_bat[0].fm == -1 && g_bat[1].fm == -1 && lost_men(&g_bat[1]) == 0;                  /* 0.16: older lines carry no losses: the f lines are counted */
        }
        g_clWorld = NULL; g_clTried = 0;
        DeleteFileA(path);
        printf("  record: file %s | battle (hook) %s | battle (counters) %s | save / load %s | bind / older save %s | date \"%s\" world \"%s\" %s\n",
               ok1 ? "OK" : "FAIL", ok2 ? "OK" : "FAIL", ok3 ? "OK" : "FAIL", ok4 ? "OK" : "FAIL", ok5 ? "OK" : "FAIL", d, w1, ok6 ? "OK" : "FAIL");
        printf("  battle worlds (0.10): no CampaignLink %s | named from its export %s | no record there %s | save / load %s | 0.9 line + token %s\n",
               bw0 ? "OK" : "FAIL", bw1 ? "OK" : "FAIL", bw2 ? "OK" : "FAIL", bw3 ? "OK" : "FAIL", bw4 ? "OK" : "FAIL");
        if (!ok1 || !ok2 || !ok3 || !ok4 || !ok5 || !ok6 || !bw0 || !bw1 || !bw2 || !bw3 || !bw4) bad = 1;
        {   /* 0.12: theatre box */
            char a[96], b[96], c[96], d[96];
            theatre_text("Saint Orla", "agri", a, sizeof a); theatre_text("Ferrox IX", "FORGE", b, sizeof b);
            theatre_text("Old Solace", "swamp", c, sizeof c); theatre_text("", "hive", d, sizeof d);
            int t1 = !strcmp(a, "Saint Orla, Agri World") && !strcmp(b, "Ferrox IX, Forge World") && !strcmp(c, "Old Solace") && !strcmp(d, "-");
            {   /* 0.32: shown names and type words from the language files */
                static const char *const tl[] = { "gem_cm_land_agri", "Agromir", NULL };
                char e[96], f[96], g[96];
                const char *n0 = world_shown("Saint Orla");                                  /* no CampaignLink: as recorded */
                t_loc = tl; t_clShown = t_cl_shown;
                theatre_text("Saint Orla", "agri", e, sizeof e); theatre_text("Ferrox IX", "forge", f, sizeof f); theatre_text("Old Solace", "hive", g, sizeof g);
                int t5 = !strcmp(e, "Sviataya Orla, Agromir") && !strcmp(f, "Ferrox Nine, Forge World") && !strcmp(g, "Old Solace, Hive World") &&
                         !strcmp(world_shown("Ferrox IX"), "Ferrox Nine") && world_shown(NULL) == NULL && !strcmp(n0, "Saint Orla");
                t_loc = NULL; t_clShown = NULL;
                printf("  world names (CampaignLink's cl_world_shown, 0.33) / type words from language keys (0.32): %s\n", t5 ? "OK" : "FAIL");
                if (!t5) bad = 1;
                /* 0.32: limit texts and lore from the language files */
                static const char *const tl2[] = { "gem_cm_uc_cap_sm", "SM-loc %d / %d", "gem_cm_uc_limit_sm", "bad %d %d",
                                                   "gem_cm_uc_cap", "plain-loc %d of %d", "gem_cm_uc_infocap_ig", "crash %s %d",
                                                   "gem_cm_lore_segmentum_solar", "Segmentum-loc", "gem_cm_lore_decuma_secundus", "Decuma-loc", NULL };
                char sc0[200], sl0[200], sb0[200], si0[200], ss[96], wo[96], gr[96];
                memcpy(sc0, cfg_ucCapA[2], 200); memcpy(sl0, cfg_ucLimA[2], 200); memcpy(sb0, g_ucCapBase, 200); memcpy(si0, cfg_ucInfoCapA[0], 200);
                snprintf(cfg_ucCapA[2], 200, "ini SM %%d of %%d"); snprintf(cfg_ucLimA[2], 200, "ini SM all %%d"); snprintf(g_ucCapBase, 200, "base %%d of %%d");
                snprintf(cfg_ucInfoCapA[0], 200, "ini IG %%d of %%d");
                t_loc = tl2;
                g_ucArmyIdx = -2; uc_set_army("sm");
                int u1 = !strcmp(cfg_ucCapText, "SM-loc %d / %d") && !strcmp(cfg_ucLimText, "ini SM all %d");        /* wrong %d count: the ini's */
                g_ucArmyIdx = -2; uc_set_army("ig");
                int u2 = !strcmp(cfg_ucCapText, "plain-loc %d of %d") && !strcmp(cfg_ucInfoCap, "ini IG %d of %d");   /* %s: never */
                int u3 = uc_pctd("a %d b %d %%") == 2 && uc_pctd("%s") == -1 && uc_pctd("%") == -1 && uc_pctd("") == 0;
                world_of("IG3", wo, sizeof wo, ss, sizeof ss, gr, sizeof gr);
                tithe_text(1, "Standard", gr, sizeof gr);
                int u4 = !strcmp(gr, "Standard (Decuma-loc)") && !strcmp(lore("Segmentum Solar"), "Segmentum-loc") && !strcmp(lore("Kallex Sector"), "Kallex Sector");
                t_loc = NULL;
                memcpy(cfg_ucCapA[2], sc0, 200); memcpy(cfg_ucLimA[2], sl0, 200); memcpy(g_ucCapBase, sb0, 200); memcpy(cfg_ucInfoCapA[0], si0, 200);
                g_ucArmyIdx = -2; uc_set_army("");
                printf("  limit texts / lore from language keys (0.32): army key %s | plain key, %%s refused %s | %%d count %s | lore %s\n",
                       u1 ? "OK" : "FAIL", u2 ? "OK" : "FAIL", u3 ? "OK" : "FAIL", u4 ? "OK" : "FAIL");
                if (!u1 || !u2 || !u3 || !u4) bad = 1;
            }
            int c1[] = { 0, 1, 1, 2, 3 }, c2[] = { 2, 2, 2 }, c3[] = { 4, 1, 0, 3 };
            char m1[] = { 1, 1, 0, 0, 0 }, m2[] = { 0, 0, 0, 1, 1 }, m3[] = { 0, 1, 1, 1, 0 }, m4[] = { 1, 1, 1 }, m5[] = { 1, 0, 0, 1 };
            int t2 = hq_index(5, c1, m1) == 0 && hq_index(5, c1, m2) == 4 && hq_index(5, c1, m3) == -1 && hq_index(3, c2, m4) == -1 &&
                     hq_index(4, c3, m5) == 0 && hq_index(0, c1, m1) == -1;
            char g0[64], g1[64], g2[64], g3[64];
            tithe_text(0, "Scarce", g0, sizeof g0); tithe_text(3, "Rich", g1, sizeof g1); tithe_text(1, NULL, g2, sizeof g2); tithe_text(4, "x", g3, sizeof g3);
            int t3 = !strcmp(g0, "Scarce (Solutio Tertius)") && !strcmp(g1, "Rich (Exactis Extremis)") && !strcmp(g2, "Decuma Secundus") && !strcmp(g3, "-");
            printf("  theatre world (0.12): text %s | headquarters pick %s | tithe grade (0.13) %s\n", t1 ? "OK" : "FAIL", t2 ? "OK" : "FAIL", t3 ? "OK" : "FAIL");
            if (!t1 || !t2 || !t3) bad = 1;
        }
        {   /* 0.15: the battle of Dec 9 2026 (result back before the army), the kill hook's data across a campaign look, loss totals */
            Settle st; memset(&st, 0, sizeof st);
            Snap e; memset(&e, 0, sizeof e); e.valid = 1; e.games = 25;                      /* counters back, army not: 0 squads */
            Snap f = e; f.men = 88; f.veh = 15; f.squads = 21;
            Snap h = f; h.men = 40; h.unres = 48;                                            /* half of the members there */
            int a1 = !settle_step(&st, &e, 1000) && !settle_step(&st, &e, 1300) && !settle_step(&st, &e, 5000) &&      /* empty: not believed yet */
                     !settle_step(&st, &h, 6000) && !settle_step(&st, &h, 9000) &&                                     /* incomplete: not believed yet */
                     !settle_step(&st, &f, 9200) && !settle_step(&st, &f, 11100) && settle_step(&st, &f, 11200);       /* whole and unchanged for 2 s */
            memset(&st, 0, sizeof st);
            int a2 = !settle_step(&st, &e, 1000) && !settle_step(&st, &e, 15900) && settle_step(&st, &e, 16000);       /* an army that stays empty: after 15 s */
            memset(&st, 0, sizeof st);
            Snap g2 = f; g2.games = 26;
            int a3 = !settle_step(&st, &f, 1000) && !settle_step(&st, &g2, 3500) && !settle_step(&st, &g2, 5400) && settle_step(&st, &g2, 5500);   /* another battle number starts again */
            /* kill hook data: kept when the page looks at another campaign in between, dropped when a battle of another campaign begins */
            g_nbat = g_nfall = 0; memset(&g_last, 0, sizeof g_last);
            EnterCriticalSection(&g_accLock); memset(&g_acc, 0, sizeof g_acc); LeaveCriticalSection(&g_accLock);
            Snap p; memset(&p, 0, sizeof p); strcpy(p.name, "Alpha"); p.games = 24; p.won = 24; p.men = 105; p.veh = 22; p.ground = 4; p.points = 17;
            strcpy(g_storeName, "Alpha");
            observe_core(&p, 1796881244, 1);
            for (int i = 0; i < 45; i++) acc_fallen('h', "mp/ig/warhammer/ig_vet_lasgun", 0, 0, 'h', "mp/tg/warhammer/dg_scout", "squad_cad_vet_lasgun(ig)", "ig_vet_lasgun");
            for (int i = 0; i < 3; i++) acc_fallen('v', "lr_cc_hb_hb", 0, 0, 'v', "dg_lr_dc_hb", "lr_cc_hb_hb", "-");
            for (int i = 0; i < 2; i++) acc_fallen('e', "ig_mortar", 0, 0, 'v', "dg_howitzer", "ig_mortar", "-");
            strcpy(g_storeName, "campaign");                                                 /* the page looked at an empty session */
            Snap q = p; q.games = 25; q.won = 25; q.men = 88; q.veh = 15; q.ground = 5;
            int c = observe_core(&q, 1796881244, 1);
            int lm, lv, le; lost_total(&lm, &lv, &le);
            int a4 = c == 3 && g_nbat == 1 && g_bat[0].check == 2 && g_nfall == 50 && g_fall[0].n == 25 && lm == 45 && lv == 3 && le == 2 && lost_men(&g_bat[0]) == 45;
            g_bat[0].fm = g_bat[0].fv = g_bat[0].fe = -1; lost_total(&lm, &lv, &le);         /* a battle written before 0.16: its f lines */
            a4 = a4 && lm == 45 && lv == 3 && le == 2;
            {   /* the emplacement type comes back from the file */
                char pth[MAX_PATH + 80]; store_path("Alpha", pth, sizeof pth);
                int sv = store_save("Alpha"); store_load("Alpha"); lost_total(&lm, &lv, &le);
                a4 = a4 && sv && g_nfall == 50 && g_fall[49].type == 'e' && le == 2 && lv == 3 && lm == 45;
                g_last = q; g_last.valid = 1; DeleteFileA(pth);
            }
            strcpy(g_storeName, "Alpha"); acc_kill('h', 5, "x");
            strcpy(g_storeName, "Beta"); acc_kill('h', 7, "y");                             /* a battle of another campaign: Alpha's leftover goes */
            int a5 = g_acc.calls == 1 && !strcmp(g_acc.owner, "Beta") && g_acc.bestCost == 7;
            Snap r = q; r.games = 26;
            int c2 = observe_core(&r, 1796881244, 0);                                        /* Alpha's battle 26 with Beta's data lying there: not used */
            int a6 = c2 == 3 && g_nbat == 2 && g_bat[1].check == 4 && g_nfall == 50;
            g_nbat = g_nfall = 0; memset(&g_last, 0, sizeof g_last); g_storeName[0] = 0;
            EnterCriticalSection(&g_accLock); memset(&g_acc, 0, sizeof g_acc); LeaveCriticalSection(&g_accLock);
            {   /* 0.21: a hull still in the army is taken off the fallen; the id is kept in the file until then */
                char pth[MAX_PATH + 80]; store_path("Alpha", pth, sizeof pth);
                strcpy(g_storeName, "Alpha");
                Snap p2 = p; observe_core(&p2, 1796881244, 1);
                acc_fallen_n('v', "lr_cc_hb_hb", 0, 0, 'v', "x", "lr_cc_hb_hb", "-", "", 0x835e, NULL);
                acc_fallen_n('v', "lr_cc_hb_hb", 0, 0, 'v', "x", "lr_cc_hb_hb", "-", "", 0x835e, NULL);      /* the same hull killed again: one loss */
                static const Seat at1 = { 3, 0, 9, 0x835e, 0, 0 }; acc_fallen_n('v', "lr_cc_hb_hb", 0, 0, 'v', "x", "lr_cc_hb_hb", "-", "", 0x835e, &at1); g_acc.nf--; g_acc.lv--;      /* 0.51: its id, another place: another one */
                int two = g_acc.nf == 1 && g_acc.lv == 1 && g_acc.f[1].seat.sq == 3;
                acc_fallen_n('v', "taurox", 0, 0, 'v', "x", "taurox", "-", "", 0x8001, NULL);
                acc_fallen_n('e', "ig_mortar", 0, 0, 'v', "x", "ig_mortar", "-", "", 0x8337, NULL);
                acc_fallen_n('v', "chimera", 0, 0, 'v', "x", "-", "-", "", 0, NULL);                   /* in no squad: stays a loss */
                acc_fallen_n('h', "mp/ig/warhammer/ig_lasgun", 0, 0, 'v', "x", "sq", "-", "Axel Vane", 0x9999, NULL);
                Snap q2 = q; q2.kind = 'd'; int hc0 = observe_core(&q2, 1796881244, 1);
                int h1 = two && hc0 == 3 && g_nfall == 5 && lost_veh(&g_bat[0]) == 3 && lost_emp(&g_bat[0]) == 1 && lost_men(&g_bat[0]) == 1 && hull_pending(25) && !hull_pending(24) && !g_fall[4].mid;
                int sv = store_save("Alpha"); store_load("Alpha");
                int h2 = sv && g_bat[0].kind == 'a' && g_nfall == 5 && g_fall[0].mid == 0x835e && g_fall[2].mid == 0x8337 && !g_fall[3].mid && hull_pending(25) && !strcmp(g_fall[4].pname, "Axel Vane");
                uint32_t army[3] = { 0x835e, 0x8337, 0x7777 };
                int hc = hulls_core(25, army, 3);
                int h3 = hc == 1 && g_nfall == 3 && lost_veh(&g_bat[0]) == 2 && lost_emp(&g_bat[0]) == 0 && lost_men(&g_bat[0]) == 1 && !hull_pending(25) &&
                         !strcmp(g_fall[0].name, "taurox") && !strcmp(g_fall[1].name, "chimera") && g_fall[2].type == 'h' && !hulls_core(25, army, 3);
                sv = store_save("Alpha"); store_load("Alpha");
                int h4 = sv && g_nfall == 3 && !g_fall[0].mid && g_bat[0].fv == 2 && g_bat[0].fe == 0;
                DeleteFileA(pth);
                printf("  hull back in the army (0.21): one hull one loss %s | id kept in the file %s | taken off the fallen %s | settled in the file %s\n",
                       h1 ? "OK" : "FAIL", h2 ? "OK" : "FAIL", h3 ? "OK" : "FAIL", h4 ? "OK" : "FAIL");
                if (!h1 || !h2 || !h3 || !h4) bad = 1;
                g_nbat = g_nfall = 0; memset(&g_last, 0, sizeof g_last); g_storeName[0] = 0;
                EnterCriticalSection(&g_accLock); memset(&g_acc, 0, sizeof g_acc); LeaveCriticalSection(&g_accLock);
            }
            {   /* 0.35: one file per campaign name */
                static const char *const nm[6] = { "\xD0\x9A\xD0\xB0\xD0\xBC\xD0\xBF", "\xD0\x92\xD0\xBE\xD0\xB9\xD0\xBD", "Alpha", "Test: A", "Test? A",
                    "\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A\xD0\x9A" };
                char pt[6][MAX_PATH + 80], old0[MAX_PATH + 80], old1[MAX_PATH + 80]; int n1 = 1, n2, n3, n4, n5;
                for (int i = 0; i < 6; i++) { store_path(nm[i], pt[i], sizeof pt[i]); DeleteFileA(pt[i]); for (int k = 0; k < i; k++) n1 &= strcmp(pt[i], pt[k]) != 0; }
                uh_store_path(g_storeDir, nm[0], old0, sizeof old0, 1); uh_store_path(g_storeDir, nm[1], old1, sizeof old1, 1);
                n2 = !strcmp(old0, old1) && strstr(pt[2], "\\Alpha.txt") != NULL && strlen(nm[5]) > 64;       /* the old clash; a plain name keeps its file */
                CreateDirectoryA(g_storeDir, NULL);
                g_nbat = g_nfall = 0; memset(&g_last, 0, sizeof g_last); g_last.games = 7; g_last.men = 33;
                store_save("________"); store_load(nm[0]); n3 = g_last.games == 7 && g_last.men == 33 && !strcmp(g_last.name, nm[0]);   /* 0.34's file: taken over once */
                store_load(nm[1]); n3 &= !g_last.valid;                                                          /* ... and not by the next campaign */
                g_last.games = 9; n4 = store_save(nm[5]); g_last.games = 0; store_load(nm[5]); n4 &= g_last.games == 9 && !strcmp(g_last.name, nm[5]);
                g_last.games = 11; n5 = store_save("Test_ A"); g_last.games = 0; store_load(nm[3]); n5 &= g_last.games == 11;   /* 0.37: "Test: A" reads the old file, */
                g_last.games = 0; store_load("Test_ A"); n5 &= g_last.games == 11 && !strcmp(g_last.name, "Test_ A");          /* "Test_ A" keeps it */
                { char pl[MAX_PATH + 80]; store_path("Test_ A", pl, sizeof pl); DeleteFileA(pl); }
                printf("  a plain name's file is copied, not taken (0.37) %s\n", n5 ? "OK" : "FAIL"); if (!n5) bad = 1;
                for (int i = 0; i < 6; i++) DeleteFileA(pt[i]);
                printf("  one record per campaign name (0.35): own file %s | plain names as before %s | the old file taken over once %s | a 72 byte name %s\n",
                       n1 ? "OK" : "FAIL", n2 ? "OK" : "FAIL", n3 ? "OK" : "FAIL", n4 ? "OK" : "FAIL");
                if (!n1 || !n2 || !n3 || !n4) bad = 1;
                g_nbat = g_nfall = 0; memset(&g_last, 0, sizeof g_last); g_storeName[0] = 0;
            }
            {   /* 0.16: spawners */
                int s1 = is_spawner("kinetic_barrage_spawner") && is_spawner("griffon_smoke_barrage") && is_spawner("artillery_macro_barrage") &&
                         is_spawner("tg_basilisk_airburst_arty_barrage") && is_spawner("krieg_wave_reinforcements") && is_spawner("TRANSPORT_CHAOS_bloodletter") &&
                         is_spawner("conq_kinetic_barrage") && is_spawner("spawner_strike") && is_spawner("sm_deepstrike_term_tac");
                int s2 = !is_spawner("basilisk") && !is_spawner("griffon") && !is_spawner("lr_cc_hb_hb") && !is_spawner("ig_marauder_bomb") && !is_spawner("ig_valkyrie_heavy_cas") &&
                         !is_spawner("ig_mortar") && !is_spawner("squad_cad_vet_lasgun(ig)") && !is_spawner("-") && !is_spawner("") && !is_spawner("ig_ammotruck_pintle");
                int s3 = glob_ci("*", "") && glob_ci("a*c", "abbc") && !glob_ci("a*c", "abbd") && glob_ci("*_x*", "ab_xy") && !glob_ci("ab", "abc") && !glob_ci("abc", "ab");
                printf("  spawners (0.16): call-ins matched %s | real units not %s | pattern test %s\n", s1 ? "OK" : "FAIL", s2 ? "OK" : "FAIL", s3 ? "OK" : "FAIL");
                if (!s1 || !s2 || !s3) bad = 1;
                int s4 = not_emp("ig_ammo_crate") && not_emp("dk_ammo_crate") && not_emp("ammo_trailer_sl") && not_emp("inf_crate_bp") && not_emp("malcador_infernus_trailer") &&
                         !not_emp("ig_mortar") && !not_emp("ig_100mm_atgun") && !not_emp("basilisk") && !not_emp("dg_stand_missilelauncher") && !not_emp("-");
                printf("  not emplacements (0.17): crates and trailers out, guns stay %s\n", s4 ? "OK" : "FAIL");
                if (!s4) bad = 1;
                int s5 = is_spawner("ig_ammo_crate") && is_spawner("ely_ammo_crate") && is_spawner("ammo_trailer_bp") && is_spawner("inf_crate_dg") && is_spawner("malcador_infernus_trailer") &&
                         !is_spawner("malcador_infernus") && !is_spawner("ig_ammotruck_pintle") && !is_spawner("ig_truck_ammo") && !is_spawner("ig_mortar");
                printf("  crates and trailers off the counts (0.18) %s\n", s5 ? "OK" : "FAIL");
                if (!s5) bad = 1;
                {   /* 0.44: Terminators are men, their deep strike marker stays a spawner */
                    int s7 = is_asman("sm_terminator_tactical_1") && is_asman("sm_terminator_hammer_sgt_1") && is_asman("gk_terminator_captain_1") &&
                             is_asman("ig_ogryn_bullgryn_bh") && is_asman("bp_ogryn_berzerker") && is_asman("plague_ogryn") &&
                             !is_asman("transport_ig_ogryn") && !is_asman("bot_spawn_plague_ogryn_x2") &&
                             !is_asman("sm_deepstrike_term_tac_sb") && !is_asman("sm_dreadnought_autocannon") && !is_asman("leman_russ") && !is_asman("-") &&
                             is_spawner("sm_deepstrike_term_tac_sb") && !is_spawner("sm_terminator_tactical_1");
                    printf("  Terminators and Ogryns counted as men (0.44) %s\n", s7 ? "OK" : "FAIL");
                    if (!s7) bad = 1;
                }
                {   /* 0.19: a name in the record file */
                    char tk[PNAME_MAX_], bk[PNAME_MAX_], e1[PNAME_MAX_], e2[PNAME_MAX_];
                    pname_tok("Hans M\xC3\xBCller von Kell", tk); pname_untok(tk, bk); pname_tok("", e1); pname_untok("-", e2);
                    int s6 = !strchr(tk, ' ') && !strcmp(bk, "Hans M\xC3\xBCller von Kell") && !strcmp(e1, "-") && !e2[0];
                    printf("  soldier name in the record (0.19) %s\n", s6 ? "OK" : "FAIL");
                    if (!s6) bad = 1;
                }
            }
            printf("  battle back before the army (0.15): waits for it %s | empty army after 15 s %s | next battle %s | hook data kept %s | other campaign's dropped %s / %s\n",
                   a1 ? "OK" : "FAIL", a2 ? "OK" : "FAIL", a3 ? "OK" : "FAIL", a4 ? "OK" : "FAIL", a5 ? "OK" : "FAIL", a6 ? "OK" : "FAIL");
            if (!a1 || !a2 || !a3 || !a4 || !a5 || !a6) bad = 1;
        }
    }
    if (argc <= 1 && t_army_check()) bad = 1;               /* 0.45, 0.51 */
    if (uc_selftest_logic()) bad = 1;                       /* 0.24 */
    if (uc_selftest_mod()) bad = 1;                         /* 0.25 */
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
