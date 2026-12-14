/* GEM DefDoctrine 0.5 - conquest: the engine-placed defenders come from one doctrine
 * (Call to Arms: Gates of Hell, GEM 2, 1.069; game exe and call_to_arms_server.exe)
 *
 * The engine fills a conquest map's defence markers itself (mp_game_campaign.cpp): it pools every single-breed
 * unit of the defender's army that has a lvlN tag and fits the bot research stage, then picks at random. The
 * mod's armies hold several regiments (ig: Cadian, Elysian, Krieg, Steel Legion; tg: Blood Pact, Death Guard), so
 * the garrison was a mix, while the bot's own purchases are held to one doctrine by the conquest Lua.
 *
 * What this does, only when the AI defends:
 *   - hooks the one call of the men pool builder (game exe+0x43560F -> exe+0x437370, server exe+0x286FEF ->
 *     exe+0x288D50);
 *   - takes the doctrine: mission var LuaVar (lua_doctrine_roll) when the Lua has rolled already (the var is
 *     set back to 0 = used), else its own pick from the game's seed, written to the mission var DllVar
 *     (def_doctrine_id) for the Lua to adopt (the Lua sets that one back to 0);
 *   - for the length of the builder call, pushes the research stage minimum of every man of another regiment out
 *     of range (unit+0x3D4 = INT_MAX), so the builder skips him; values are put back right after;
 *   - a pool is usable when it has a lvl1 tier (one without it makes the engine throw "invalid map<K, T> key").
 *     Not usable: an own pick moves on to the army's next regiment, a Lua doctrine falls back to the army's
 *     first (base) regiment; nothing usable = the engine's own unfiltered pool.
 * A regiment = the last part of the unit name starting with one of the doctrine's prefixes; a man matching no
 * prefix is shared and always stays. Guns are not filtered (shared).
 *
 * Engine, 1.069 (found by byte signature, nothing patched unless every signature is unique):
 *   men pool builder  (game, out std::map*, army tag name*)   game+0x458 = session, session+0x248 = AI defends,
 *     session+0x274 = games played, game+0x418 = the mode's seeded generator state
 *     out = std::map<name, vector>: [out] head node, [out+8] size; node +0 left, +8 parent, +0x10 right,
 *     +0x19 is-nil, +0x20 key (name object, its string at +0x40), +0x80 the vector
 *   unit list  [begin, end) of unit*  (game exe+0x14B5210)   unit+0x48 name, +0x380/+0x388 tags (0x60 each,
 *     string at +0x40), +0x3B8 single breed, +0x3D4 / +0x3D8 research stage min / max
 *   mission vars: int GetVar(this, std::string *name) game exe+0x543520, void SetVar(this, name, int) +0x5435A0
 *
 * 0.2, when the USER defends: the doctrine is read from his research. Every research entry that hangs under a
 * doctrine tech (its own name is prog_*_<word>_doctrine, or one is reached through its requirements) counts for
 * that doctrine; the doctrine with the most research points in unlocked entries is his primary one (ties: more
 * entries, then the order of the ini list). No man of it at the research stage: the next doctrine in that order.
 *   research singleton getter game exe+0xE4020: +0x10 std::map head; node +0x20 name, +0x41 unlocked byte,
 *   +0x50 cost float, +0x60 / +0x68 requirements (vector of std::string)
 *
 * 0.3, user side only: an army can name fall-back men (ini <army>_fallback; ig = ig_pdf_, the PDF). When the user
 * defends they are a group of their own (his doctrine's regiment does not hold them) and they are what he gets
 * when his doctrine has no usable pool at the research stage, or when he has researched no doctrine. Only when
 * they have no usable pool either do his other doctrines follow.
 * 0.4: the same on the AI side. Order tried: the doctrine (the Lua's, or the own pick), the fall-back men, then
 * the base regiment (Lua doctrine) or the army's other regiments (own pick). With the fall-back men in use the
 * doctrine stands: an own pick still writes its doctrine id to DllVar, so the bot plays it.
 * 0.5: garrisons (ini Garrison). When the AI defends and the Lua has not rolled, the dll asks GEM CampaignLink 0.3
 * (export cl_garrison_doctrine(session) of gem_campaignlink.dll, looked up at the battle) for the regiment of the
 * garrison the user is attacking and places that one. It is handled like an own pick: its id (or the regiment used
 * instead, when it has no usable pool) is written to DllVar. No CampaignLink, or no garrison: the own pick as before.
 *
 * Build: build.bat    Offline test: build.bat test <binaries\x64>
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

#define DD_VERSION "0.5"
#define DD_SECT    "DefDoctrine"

#define G_SESSION  0x458
#define G_SEED     0x418
#define S_AIDEF    0x248
#define S_GAMES    0x274
#define U_NAME     0x48
#define U_TAGS_BEG 0x380
#define U_TAGS_END 0x388
#define U_BREED    0x3B8
#define U_RMIN     0x3D4
#define TAG_SIZE   0x60
#define TAG_STR    0x40
#define MAP_SIZE   0x08
#define HIDE_MIN   0x7FFFFFFF
#define R_HEAD     0x10
#define RN_KEY     0x20
#define RN_UNLOCK  0x41
#define RN_COST    0x50
#define RN_REQ     0x60

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

/* ---------------------------------------------------------------- config */
#define MAX_ARMY 4
#define MAX_DOC  8
#define MAX_PRE  4
typedef struct { int id; int npre; char pre[MAX_PRE][16]; int nres; char res[MAX_PRE][16]; } Doc;
typedef struct { char name[12]; int ndoc; Doc doc[MAX_DOC]; int nfb; char fb[MAX_PRE][16]; } Army;
#define KEEP_FB (-2)                    /* "regiment" index of the fall-back men */

static int  cfg_enabled = 1, cfg_log = 1, cfg_user_side = 1, cfg_time = 0, cfg_garrison = 1;
static char cfg_luavar[48] = "lua_doctrine_roll", cfg_dllvar[48] = "def_doctrine_id";
static Army cfg_army[MAX_ARMY];
static int  cfg_narmy;

static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (g_lines > 4000) return;
#ifndef DD_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
    FILE *out = g_log;
#else
    FILE *out = stdout;
#endif
    va_list ap; va_start(ap, fmt);
    vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
    va_end(ap);
    g_lines++;
}

/* "3:ig_,4:ely_,5:dk_+krieg_,6:sl_" -> doctrines of one army; the first is the base regiment */
static void parse_army(const char *name, const char *spec)
{
    if (cfg_narmy >= MAX_ARMY || !*name || strlen(name) >= sizeof cfg_army[0].name) return;
    Army *a = &cfg_army[cfg_narmy];
    memset(a, 0, sizeof *a);
    strcpy(a->name, name);
    const char *p = spec;
    while (*p && a->ndoc < MAX_DOC) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (!*p) break;
        char *e; long id = strtol(p, &e, 10);
        if (e == p || *e != ':' || id <= 0) break;
        Doc *d = &a->doc[a->ndoc]; d->id = (int)id; d->npre = 0;
        p = e + 1;
        for (;;) {
            size_t n = 0; char w[16];
            while (*p && *p != ',' && *p != '+' && *p != ' ' && *p != '\t') { if (n < sizeof w - 1) w[n++] = (char)tolower((unsigned char)*p); p++; }
            w[n] = 0;
            if (n && d->npre < MAX_PRE) strcpy(d->pre[d->npre++], w);
            if (*p == '+') { p++; continue; }
            break;
        }
        if (d->npre) a->ndoc++;
    }
    if (a->ndoc) cfg_narmy++;
}

/* "3:cad,4:ely,5:dk+krieg,6:sl" -> the research words of an army's doctrines (tech prog_*_<word>_doctrine) */
static void parse_research(const char *name, const char *spec)
{
    Army *a = NULL;
    for (int i = 0; i < cfg_narmy; i++) if (!strcmp(cfg_army[i].name, name)) a = &cfg_army[i];
    if (!a) return;
    for (int d = 0; d < a->ndoc; d++) a->doc[d].nres = 0;
    const char *p = spec;
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (!*p) break;
        char *e; long id = strtol(p, &e, 10);
        if (e == p || *e != ':') break;
        Doc *d = NULL;
        for (int k = 0; k < a->ndoc; k++) if (a->doc[k].id == (int)id) d = &a->doc[k];
        p = e + 1;
        for (;;) {
            size_t n = 0; char w[16];
            while (*p && *p != ',' && *p != '+' && *p != ' ' && *p != '\t') { if (n < sizeof w - 1) w[n++] = (char)tolower((unsigned char)*p); p++; }
            w[n] = 0;
            if (n && d && d->nres < MAX_PRE) strcpy(d->res[d->nres++], w);
            if (*p == '+') { p++; continue; }
            break;
        }
    }
}

/* "ig_pdf_+ig_militia_" -> the fall-back men of an army (user side); "none" = no fall-back */
static void parse_fallback(const char *name, const char *spec)
{
    Army *a = NULL;
    for (int i = 0; i < cfg_narmy; i++) if (!strcmp(cfg_army[i].name, name)) a = &cfg_army[i];
    if (!a) return;
    a->nfb = 0;
    if (!_stricmp(spec, "none")) return;
    const char *p = spec;
    while (*p && a->nfb < MAX_PRE) {
        size_t n = 0; char w[16];
        while (*p == ' ' || *p == ',' || *p == '+' || *p == '\t') p++;
        while (*p && *p != ',' && *p != '+' && *p != ' ' && *p != '\t') { if (n < sizeof w - 1) w[n++] = (char)tolower((unsigned char)*p); p++; }
        w[n] = 0;
        if (n) strcpy(a->fb[a->nfb++], w);
    }
}

static void load_ini(const char *ini)
{
    char list[128], spec[256], v[64], key[32];
    int research[MAX_ARMY] = { 0 }, fallback[MAX_ARMY] = { 0 };
    cfg_narmy = 0;
    if (ini) {
        cfg_enabled   = GetPrivateProfileIntA(DD_SECT, "Enabled", 1, ini);
        cfg_log       = GetPrivateProfileIntA(DD_SECT, "Log", 1, ini);
        cfg_user_side = GetPrivateProfileIntA(DD_SECT, "UserSide", 1, ini);
        cfg_garrison  = GetPrivateProfileIntA(DD_SECT, "Garrison", 1, ini);
        GetPrivateProfileStringA(DD_SECT, "PickBy", "seed", v, sizeof v, ini);
        cfg_time = !_stricmp(v, "time");
        GetPrivateProfileStringA(DD_SECT, "LuaVar", cfg_luavar, v, sizeof v, ini);
        if (v[0] && strlen(v) < sizeof cfg_luavar) strcpy(cfg_luavar, v);
        GetPrivateProfileStringA(DD_SECT, "DllVar", cfg_dllvar, v, sizeof v, ini);
        if (v[0] && strlen(v) < sizeof cfg_dllvar) strcpy(cfg_dllvar, v);
        GetPrivateProfileStringA(DD_SECT, "Armies", "", list, sizeof list, ini);
        for (char *t = strtok(list, ", \t"); t; t = strtok(NULL, ", \t")) {
            GetPrivateProfileStringA(DD_SECT, t, "", spec, sizeof spec, ini);
            for (char *c = t; *c; c++) *c = (char)tolower((unsigned char)*c);
            int before = cfg_narmy;
            parse_army(t, spec);
            if (cfg_narmy == before) continue;
            snprintf(key, sizeof key, "%s_research", t);
            GetPrivateProfileStringA(DD_SECT, key, "", spec, sizeof spec, ini);
            if (spec[0]) { parse_research(t, spec); research[before] = 1; }
            snprintf(key, sizeof key, "%s_fallback", t);
            GetPrivateProfileStringA(DD_SECT, key, "", spec, sizeof spec, ini);
            if (spec[0]) { parse_fallback(t, spec); fallback[before] = 1; }
        }
    }
    if (!cfg_narmy) {       /* the mod's regiments; ids = DOCTRINE_IDS of indomitus.lua */
        parse_army("ig", "3:ig_,4:ely_,5:dk_,6:sl_");
        parse_army("tg", "1:bp_,2:dg_");
    }
    for (int i = 0; i < cfg_narmy; i++) {       /* research words of the mod's own trees */
        if (research[i]) continue;
        if (!strcmp(cfg_army[i].name, "ig")) parse_research("ig", "3:cad,4:ely,5:dk,6:sl");
        if (!strcmp(cfg_army[i].name, "tg")) parse_research("tg", "1:bp,2:dg");
    }
    for (int i = 0; i < cfg_narmy; i++)         /* the mod's fall-back men: the PDF */
        if (!fallback[i] && !strcmp(cfg_army[i].name, "ig")) parse_fallback("ig", "ig_pdf_");
}

/* ---------------------------------------------------------------- PE helpers */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text;
static uint8_t *g_base;

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!strncmp((char *)sh[i].Name, ".text", 8)) { g_text.p = base + sh[i].VirtualAddress; g_text.n = sh[i].Misc.VirtualSize; }
    return g_text.p != NULL;
}
static int in_text(const void *a) { return (uint8_t *)a >= g_text.p && (uint8_t *)a < g_text.p + g_text.n; }
static int in_image(const void *a)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    return (uint8_t *)a >= g_base && (uint8_t *)a < g_base + nt->OptionalHeader.SizeOfImage;
}
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

/* pattern text "48 8B ?? E8" -> bytes + mask; returns the length */
typedef struct { uint8_t b[192], m[192]; size_t n; } Pat;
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
/* all matches in [lo, lo+n); returns the count, first match in *first */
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

/* ---------------------------------------------------------------- engine bindings */
typedef void *(*MenFn)(uint8_t *game, uint8_t *out, uint8_t *tag);
typedef int   (*GetVarFn)(void *self, const MsString *name);
typedef void  (*SetVarFn)(void *self, const MsString *name, int value);

static uint8_t  *g_site;                /* the E8 that calls the men pool builder */
static MenFn     f_men;
static GetVarFn  f_getvar;
static SetVarFn  f_setvar;
static uint8_t ***g_list_beg, ***g_list_end;
typedef uint8_t *(*ResFn)(void);
static ResFn     f_research;            /* the campaign research object (NULL: the user's side is not filtered) */
static const char *g_research_err;

static const char SIG_CALLS[] =
    "4C 8D 85 ?? ?? ?? ?? 49 8B CD 48 8D 55 ?? E8 ?? ?? ?? ?? 4C 8D 85 ?? ?? ?? ?? 49 8B CD 48 8D 55 ?? E8 ?? ?? ?? ??";
static const char SIG_MEN_HEAD[] =
    "4C 89 44 24 18 48 89 54 24 10 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? "
    "4D 8B E0 4C 8B FA 48 8B D9 33 D2 41 B8 ?? ?? ?? ?? 48 8D 4C 24 58 E8 ?? ?? ?? ?? 48 8D 4C 24 58 E8 ?? ?? ?? ?? "
    "48 8B 83 58 04 00 00 8B 98 74 02 00 00 E8 ?? ?? ?? ?? 48 8B C8 8B D3 E8 ?? ?? ?? ??";
static const char SIG_MEN_LIST[] =      /* map head node made, then the unit list begin / end */
    "66 C7 40 18 01 01 49 89 07 48 8B 35 ?? ?? ?? ?? 4C 8B 35 ?? ?? ?? ??";
static const char SIG_MEN_CHECKS[] =    /* single breed, research stage window */
    "41 80 BD B8 03 00 00 00 0F 84 ?? ?? ?? ?? 41 80 BD 11 05 00 00 00 0F 85 ?? ?? ?? ?? 49 83 BD A8 03 00 00 00 "
    "0F 85 ?? ?? ?? ?? 41 8B 8D D4 03 00 00 85 C9 7F 13 41 83 BD D8 03 00 00 00 7E 2C 41 8B 85 D8 03 00 00 EB 0D "
    "41 8B 85 D8 03 00 00 85 C0 41 0F 44 C7";
static const char SIG_MEN_TAGS[] = "49 8B BD 88 03 00 00 49 8B 9D 80 03 00 00";
static const char SIG_MEN_NAME[] = "49 83 7D 60 0F 49 8D 55 48";
static const char SIG_GETVAR[] =
    "40 53 48 81 EC 90 00 00 00 48 8D 4C 24 30 E8 ?? ?? ?? ?? 48 8D 54 24 30 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B C8 C7 44 24 20 00 00 00 00 4C 8D 0D ?? ?? ?? ?? 33 D2 4C 8D 05 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 4C 24 30 "
    "48 8B D8 E8 ?? ?? ?? ?? 48 85 DB 74 0C 8B 43 68 48 81 C4 90 00 00 00 5B C3 33 C0 48 81 C4 90 00 00 00 5B C3";
static const char SIG_SETVAR[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 81 EC B0 00 00 00 48 8D 4C 24 50 41 8B F8 48 8B F2 "
    "E8 ?? ?? ?? ?? 48 8D 54 24 50 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 ED 4C 8D 0D ?? ?? ?? ?? 48 8B C8 "
    "89 6C 24 20 4C 8D 05 ?? ?? ?? ?? 33 D2 E8 ?? ?? ?? ?? 48 8D 4C 24 50 48 8B D8 E8 ?? ?? ?? ?? 48 85 DB 74 08 "
    "89 7B 68 E9";
static const char SIG_AIDEF[] = "00 00 00 00 80 B8 48 02 00 00 00";         /* mov [..],0 ; cmp byte [rax+248h],0 */
static const char SIG_SEED[]  = "69 86 18 04 00 00 ED A3 F8 7F";            /* imul eax,[r14+418h],7FF8A3EDh */

/* the user's research: load call (unique), the two level readers, the map walk and the entry layout */
static const char SIG_RES_LOAD[] =
    "48 8B CF E8 ?? ?? ?? ?? 48 8B D8 E8 ?? ?? ?? ?? 48 8B C8 48 8D 97 A0 00 00 00 4C 8B C3 E8 ?? ?? ?? ??";
static const char SIG_RES_LEVEL[] = "E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 89 ?? 4C 04 00 00";
static const char SIG_RES_WALK_A[] = "48 8B 59 10 33 ED 8B F5 48 8B 1B 40 38 73 19";  /* [rcx+10h] head, node+19h nil */
static const char SIG_RES_WALK_B[] = "40 38 6B 41 48 8D 7B 20";                       /* node+41h unlocked, +20h name */
static const char SIG_RES_ENTRY[] =     /* value+2, requirements at value+20h, value+1 unlocked, cost block at value+4 */
    "88 48 02 48 8D 48 20 F3 0F 11 78 14 F3 0F 11 70 18 88 58 01 0F 11 40 04";

static const char *find_research(void)
{
    uint8_t *p = NULL, *q = NULL;
    f_research = NULL;
    if (pat_find(SIG_RES_LOAD, g_text.p, g_text.n, &p) != 1) return "research load call not found";
    uint8_t *get = rel32(p + 11, 5);
    if (!in_text(get)) return "research getter out of .text";
    Pat lv; pat_parse(&lv, SIG_RES_LEVEL);
    int n = 0;
    for (size_t i = 0; i + lv.n <= g_text.n; i++) {
        uint8_t *at = g_text.p + i;
        if (at[0] != 0xE8 || !pat_at(&lv, at)) continue;
        uint8_t *walk = rel32(at + 8, 5);
        if (rel32(at, 5) != get || !in_text(walk) || (size_t)(g_text.p + g_text.n - walk) < 0x100) return "defence level reader not recognised";
        if (pat_find(SIG_RES_WALK_A, walk, 0x40, &q) != 1 || pat_find(SIG_RES_WALK_B, walk, 0x60, &q) != 1) return "research map walk not recognised";
        n++;
    }
    if (n < 1) return "defence level reader not found";
    if (pat_find(SIG_RES_ENTRY, g_text.p, g_text.n, NULL) != 1) return "research entry layout not recognised";
    f_research = (ResFn)get;
    return NULL;
}

static const char *find_all(uint8_t *base)
{
    uint8_t *p = NULL, *q = NULL;
    g_site = NULL; f_men = NULL; f_getvar = NULL; f_setvar = NULL; g_list_beg = g_list_end = NULL;
    if (!get_sections(base)) return "no .text section";
    int n = pat_find(SIG_CALLS, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "pool builder call pair ambiguous" : "pool builder call pair not found (no conquest code in this exe)";
    if (memcmp(p, p + 19, 7)) return "the two pool builder calls do not take the same army tag";
    uint8_t *site = p + 14, *men = rel32(site, 5);
    if (!in_text(men) || (size_t)(g_text.p + g_text.n - men) < 0x1000) return "men pool builder target out of .text";
    Pat head; pat_parse(&head, SIG_MEN_HEAD);
    if (!pat_at(&head, men)) return "men pool builder start not recognised";
    if (pat_find(SIG_MEN_LIST, men, 0x200, &q) != 1) return "unit list load not found";
    uint8_t *lb = rel32(q + 9, 7), *le = rel32(q + 16, 7);
    if (le != lb + 8 || !in_image(lb) || in_text(lb)) return "unit list globals not recognised";
    if (pat_find(SIG_MEN_CHECKS, men, 0x400, NULL) != 1) return "unit checks (breed / research stage) not recognised";
    if (pat_find(SIG_MEN_TAGS, men, 0x400, NULL) < 1) return "unit tag vector offsets not recognised";
    if (pat_find(SIG_MEN_NAME, men, 0x400, NULL) < 1) return "unit name offset not recognised";
    if (pat_find(SIG_GETVAR, g_text.p, g_text.n, &p) != 1) return "mission var getter not found";
    if (pat_find(SIG_SETVAR, g_text.p, g_text.n, &q) != 1) return "mission var setter not found";
    if (pat_find(SIG_AIDEF, g_text.p, g_text.n, NULL) < 1) return "defender side flag (session+0x248) not recognised";
    if (pat_find(SIG_SEED, g_text.p, g_text.n, NULL) < 1) return "mode generator (game+0x418) not recognised";
    g_site = site; f_men = (MenFn)men; f_getvar = (GetVarFn)p; f_setvar = (SetVarFn)q;
    g_list_beg = (uint8_t ***)lb; g_list_end = (uint8_t ***)le;
    g_research_err = find_research();
    return NULL;
}

/* ---------------------------------------------------------------- mission vars */
static void ms_set(MsString *s, const char *text)
{
    size_t n = strlen(text);
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, text, n + 1); s->cap = 15; }
    else { s->u.ptr = (char *)text; s->cap = n; }
    s->size = n;
}
static int var_get(const char *name) { MsString s; ms_set(&s, name); return f_getvar(NULL, &s); }
static void var_set(const char *name, int v) { MsString s; ms_set(&s, name); f_setvar(NULL, &s, v); }

/* ---------------------------------------------------------------- the rule */
static const Army *army_of(const char *tag, size_t n)
{
    for (int i = 0; i < cfg_narmy; i++)
        if (strlen(cfg_army[i].name) == n && !memcmp(cfg_army[i].name, tag, n)) return &cfg_army[i];
    return NULL;
}

/* index of the doctrine whose prefix starts the last part of the unit name; -1 = shared */
static int regiment_of(const Army *a, const char *name, size_t n)
{
    size_t s = n;
    while (s && name[s - 1] != '/' && name[s - 1] != '\\') s--;
    for (int d = 0; d < a->ndoc; d++)
        for (int k = 0; k < a->doc[d].npre; k++) {
            size_t pl = strlen(a->doc[d].pre[k]);
            if (n - s >= pl && !_strnicmp(name + s, a->doc[d].pre[k], pl)) return d;
        }
    return -1;
}

/* 1 = the last part of the unit name starts with one of the army's fall-back prefixes */
static int fallback_of(const Army *a, const char *name, size_t n)
{
    size_t s = n;
    while (s && name[s - 1] != '/' && name[s - 1] != '\\') s--;
    for (int k = 0; k < a->nfb; k++) {
        size_t pl = strlen(a->fb[k]);
        if (n - s >= pl && !_strnicmp(name + s, a->fb[k], pl)) return 1;
    }
    return 0;
}

static int has_tag(const uint8_t *u, const char *tag, size_t n)
{
    const uint8_t *b = *(uint8_t *const *)(u + U_TAGS_BEG), *e = *(uint8_t *const *)(u + U_TAGS_END);
    if (!b || e < b || (size_t)(e - b) > 256 * TAG_SIZE) return 0;
    for (; b < e; b += TAG_SIZE) {
        const MsString *s = (const MsString *)(b + TAG_STR);
        if (s->size == n && !memcmp(ms_cstr(s), tag, n)) return 1;
    }
    return 0;
}

#define MAX_HIDE 4096
static struct { uint8_t *u; int32_t rmin; } g_hid[MAX_HIDE];
static int g_nhid;
static int g_seen[MAX_DOC + 2];         /* men of the army per regiment, [MAX_DOC] = shared, [MAX_DOC + 1] = fall-back (log) */

/* hides every single-breed man of the army whose regiment is not `keep`; returns how many.
   split = the fall-back men are a group of their own (keep = KEEP_FB keeps only them) */
static int hide_others(const Army *a, int keep, int split)
{
    uint8_t **b = *g_list_beg, **e = *g_list_end;
    size_t tn = strlen(a->name);
    g_nhid = 0; memset(g_seen, 0, sizeof g_seen);
    if (!b || e < b || (size_t)(e - b) > 200000) return 0;
    for (; b < e; b++) {
        uint8_t *u = *b;
        if (!u || !u[U_BREED] || !has_tag(u, a->name, tn)) continue;
        const MsString *nm = (const MsString *)(u + U_NAME);
        if (nm->size == 0 || nm->size > 512) continue;
        int r = regiment_of(a, ms_cstr(nm), nm->size);
        if (split && fallback_of(a, ms_cstr(nm), nm->size)) r = KEEP_FB;
        g_seen[r == KEEP_FB ? MAX_DOC + 1 : r < 0 ? MAX_DOC : r]++;
        if (r == -1 || r == keep || g_nhid >= MAX_HIDE) continue;
        g_hid[g_nhid].u = u; g_hid[g_nhid].rmin = *(int32_t *)(u + U_RMIN); g_nhid++;
        *(int32_t *)(u + U_RMIN) = HIDE_MIN;
    }
    return g_nhid;
}
static void unhide(void)
{
    for (int i = 0; i < g_nhid; i++) *(int32_t *)(g_hid[i].u + U_RMIN) = g_hid[i].rmin;
    g_nhid = 0;
}

static uint32_t mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 2654435761u ^ (b * 0x9E3779B1u + 0x7F4A7C15u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

static MenFn orig_men;
static int g_battles;

/* ---- the user's research -> his doctrines, the one with the most research points first */
#define MAX_RES 4096
static const uint8_t *g_rn[MAX_RES];
static int8_t g_rd[MAX_RES];            /* -2 not looked at, -3 being looked at, -1 none, else doctrine index */
static int g_nrn;
static float g_rpts[MAX_DOC];
static int g_rcnt[MAX_DOC];

static int ms_ok(const MsString *s) { return s->size <= 200 && s->cap >= s->size && s->cap < 0x10000 && (s->cap <= 15 || s->u.ptr); }

static int res_name_doc(const Army *a, const char *n, size_t len)
{
    if (len < 6 || memcmp(n, "prog_", 5)) return -1;
    for (int d = 0; d < a->ndoc; d++)
        for (int k = 0; k < a->doc[d].nres; k++) {
            char suf[40]; int sl = snprintf(suf, sizeof suf, "_%s_doctrine", a->doc[d].res[k]);
            if (sl > 0 && len > (size_t)sl && !memcmp(n + len - sl, suf, (size_t)sl)) return d;
        }
    return -1;
}
static int res_find(const char *n, size_t len)
{
    for (int i = 0; i < g_nrn; i++) {
        const MsString *k = (const MsString *)(g_rn[i] + RN_KEY);
        if (k->size == len && !memcmp(ms_cstr(k), n, len)) return i;
    }
    return -1;
}
static int res_doc(const Army *a, int i, int depth)
{
    if (g_rd[i] != -2) return g_rd[i] < 0 ? -1 : g_rd[i];
    const MsString *k = (const MsString *)(g_rn[i] + RN_KEY);
    int d = res_name_doc(a, ms_cstr(k), k->size);
    if (d < 0 && depth < 24) {
        g_rd[i] = -3;
        const uint8_t *b = *(uint8_t *const *)(g_rn[i] + RN_REQ), *e = *(uint8_t *const *)(g_rn[i] + RN_REQ + 8);
        if (b && e >= b && (size_t)(e - b) <= 64 * sizeof(MsString) && (size_t)(e - b) % sizeof(MsString) == 0)
            for (; b < e; b += sizeof(MsString)) {
                const MsString *rq = (const MsString *)b;
                if (!ms_ok(rq) || !rq->size) continue;
                int j = res_find(ms_cstr(rq), rq->size);
                int x = j < 0 ? -1 : res_doc(a, j, depth + 1);
                if (x < 0) continue;
                if (d < 0) d = x;
                else if (d != x) { d = -1; break; }     /* hangs under two doctrines: counts for none */
            }
    }
    g_rd[i] = (int8_t)(d < 0 ? -1 : d);
    return g_rd[i];
}
/* fills order[] with every doctrine of the army; returns the number of research entries read (0 = no research) */
static int user_order(const Army *a, int *order)
{
    g_nrn = 0;
    for (int d = 0; d < MAX_DOC; d++) { g_rpts[d] = 0; g_rcnt[d] = 0; }
    for (int d = 0; d < a->ndoc; d++) order[d] = d;
    uint8_t *res = f_research ? f_research() : NULL;
    const uint8_t *head = res ? *(uint8_t *const *)(res + R_HEAD) : NULL;
    if (!head) return 0;
    const uint8_t *stack[128], *root = *(uint8_t *const *)(head + 8);
    int sp = 0, seen = 0;
    if (root && !root[0x19]) stack[sp++] = root;
    while (sp && g_nrn < MAX_RES && seen < 4 * MAX_RES) {
        const uint8_t *nd = stack[--sp]; seen++;
        if (ms_ok((const MsString *)(nd + RN_KEY))) { g_rd[g_nrn] = -2; g_rn[g_nrn++] = nd; }
        const uint8_t *l = *(uint8_t *const *)nd, *r = *(uint8_t *const *)(nd + 0x10);
        if (l && !l[0x19] && sp < 126) stack[sp++] = l;
        if (r && !r[0x19] && sp < 126) stack[sp++] = r;
    }
    for (int i = 0; i < g_nrn; i++) {
        if (!g_rn[i][RN_UNLOCK]) continue;
        int d = res_doc(a, i, 0);
        if (d < 0) continue;
        float c = *(const float *)(g_rn[i] + RN_COST);
        if (c >= 0 && c < 1000) g_rpts[d] += c;
        g_rcnt[d]++;
    }
    for (int i = 1; i < a->ndoc; i++)           /* most points first, then most entries, then the ini order */
        for (int j = i; j > 0; j--) {
            int x = order[j], y = order[j - 1];
            if (g_rpts[x] > g_rpts[y] || (g_rpts[x] == g_rpts[y] && g_rcnt[x] > g_rcnt[y])) { order[j] = y; order[j - 1] = x; }
            else break;
        }
    return g_nrn;
}

/* 1 = the pool holds a lvl1 tier */
static int pool_ok(const uint8_t *out)
{
    const uint8_t *head = *(uint8_t *const *)out;
    size_t n = *(const size_t *)(out + MAP_SIZE);
    if (!head || !n) return 0;
    if (n > 40) return 1;
    const uint8_t *stack[64], *root = *(uint8_t *const *)(head + 8);
    int sp = 0, seen = 0;
    if (root && !root[0x19]) stack[sp++] = root;
    while (sp && seen < 64) {
        const uint8_t *nd = stack[--sp]; seen++;
        const MsString *k = (const MsString *)(nd + 0x20 + TAG_STR);
        if (k->size == 4 && k->cap >= 4 && k->cap < 0x1000 && !memcmp(ms_cstr(k), "lvl1", 4)) return 1;
        const uint8_t *l = *(uint8_t *const *)nd, *r = *(uint8_t *const *)(nd + 0x10);
        if (l && !l[0x19] && sp < 63) stack[sp++] = l;
        if (r && !r[0x19] && sp < 63) stack[sp++] = r;
    }
    return 0;
}

/* GEM CampaignLink's garrison of the attacked map point: its doctrine id, 0 = none / no CampaignLink */
typedef int (*GarFn)(const uint8_t *session);
static GarFn f_garrison;
static int garrison_doctrine(const uint8_t *ses)
{
#ifndef DD_TEST
    if (!f_garrison) {                          /* looked up at the battle: the launcher may load that dll after this one */
        HMODULE m = GetModuleHandleA("gem_campaignlink.dll");
        if (m) f_garrison = (GarFn)(void *)GetProcAddress(m, "cl_garrison_doctrine");
    }
#endif
    return f_garrison ? f_garrison(ses) : 0;
}

static void *hk_men(uint8_t *game, uint8_t *out, uint8_t *tag)
{
    const uint8_t *ses = game ? *(uint8_t *const *)(game + G_SESSION) : NULL;
    const MsString *ts = tag ? (const MsString *)(tag + TAG_STR) : NULL;
    if (!cfg_enabled || !ses || !ts || !out || ts->size == 0 || ts->size > 11) return orig_men(game, out, tag);

    int ai_def = ses[S_AIDEF] != 0;
    const Army *a = army_of(ms_cstr(ts), ts->size);
    g_battles++;
    if (!ai_def && (!cfg_user_side || !f_research)) {
        var_set(cfg_dllvar, 0);
        if (cfg_log) logf_("battle %d: the user defends (army %.*s): defenders not filtered (%s)", g_battles, (int)ts->size, ms_cstr(ts),
                           cfg_user_side ? "the research reader was not found" : "UserSide=0");
        return orig_men(game, out, tag);
    }
    if (!a) {
        var_set(cfg_dllvar, 0);
        if (cfg_log) logf_("battle %d: army %.*s has no doctrine list: defenders not filtered", g_battles, (int)ts->size, ms_cstr(ts));
        return orig_men(game, out, tag);
    }

    /* doctrine: the Lua's when it has rolled already (AI side only), else an own pick */
    int lua = ai_def ? var_get(cfg_luavar) : 0, pick = -1, from_lua = 0, gar = 0, from_gar = 0;
    for (int d = 0; d < a->ndoc; d++) if (lua && a->doc[d].id == lua) { pick = d; from_lua = 1; }
    if (ai_def && pick < 0 && cfg_garrison) {
        gar = garrison_doctrine(ses);
        for (int d = 0; d < a->ndoc; d++) if (gar && a->doc[d].id == gar) { pick = d; from_gar = 1; }
    }
    uint32_t seed = *(const uint32_t *)(game + G_SEED), games = *(const uint32_t *)(ses + S_GAMES);
    if (pick < 0) {
        uint32_t h = mix(seed, games);
        if (cfg_time) { LARGE_INTEGER t; QueryPerformanceCounter(&t); h = mix(h, (uint32_t)t.QuadPart ^ GetTickCount()); }
        pick = (int)(h % (uint32_t)a->ndoc);
    }
    if (ai_def && lua) var_set(cfg_luavar, 0);

    /* regiments to try, in order */
    int order[MAX_DOC + 1], uo[MAX_DOC], no = 0, used = -1, found = 0, hidden = 0, men = 0, calls = 0;
    int entries = 0, has = 0, split = a->nfb > 0;
    if (!ai_def) {
        /* his doctrine, then the fall-back men (first when he has researched no doctrine), then his other doctrines */
        entries = user_order(a, uo); pick = uo[0]; has = g_rcnt[uo[0]] > 0;
        if (split && !has) order[no++] = KEEP_FB;
        order[no++] = uo[0];
        if (split && has) order[no++] = KEEP_FB;
        for (int i = 1; i < a->ndoc; i++) order[no++] = uo[i];
    }
    else {
        /* the doctrine, the fall-back men, then the base regiment (Lua doctrine) or the other regiments (own pick) */
        order[no++] = pick;
        if (split) order[no++] = KEEP_FB;
        if (from_lua) { if (pick != 0) order[no++] = 0; }
        else for (int i = 1; i < a->ndoc; i++) order[no++] = (pick + i) % a->ndoc;
    }
    void *r = NULL;
    for (int i = 0; i < no && !found; i++) {
        hidden = hide_others(a, order[i], split); men = g_seen[order[i] == KEEP_FB ? MAX_DOC + 1 : order[i]];
        r = orig_men(game, out, tag); calls++;
        unhide();
        if (pool_ok(out)) { used = order[i]; found = 1; }
        else if (!hidden) break;                /* nothing was hidden: this is the engine's own pool */
    }
    if (!found && hidden) { r = orig_men(game, out, tag); calls++; }
    /* the fall-back men stand in for the picked doctrine: the Lua is still told that doctrine */
    var_set(cfg_dllvar, ai_def && !from_lua && found ? a->doc[used == KEEP_FB ? pick : used].id : 0);

    if (cfg_log && !ai_def) {
        char pts[256]; size_t n = 0;
        for (int i = 0; i < a->ndoc && n < sizeof pts - 40; i++)
            n += (size_t)snprintf(pts + n, sizeof pts - n, "%s%s %g pts / %d", i ? ", " : "", a->doc[uo[i]].res[0][0] ? a->doc[uo[i]].res[0] : a->doc[uo[i]].pre[0],
                                  (double)g_rpts[uo[i]], g_rcnt[uo[i]]);
        char what[200] = "";
        if (found && used == KEEP_FB)
            snprintf(what, sizeof what, "the fall-back men (prefix %s): %s", a->fb[0],
                     has ? "his doctrine has no usable pool at this research stage" : "no doctrine researched");
        else if (found)
            snprintf(what, sizeof what, "doctrine id %d (prefix %s)%s", a->doc[used].id, a->doc[used].pre[0],
                     used != pick ? " INSTEAD of his first (no usable pool for it at this research stage)" : has ? "" : " (no doctrine researched: base regiment)");
        if (found)
            logf_("battle %d: the user defends, army %s -> %s | his research (%d entries read): %s | %d men of it in the "
                  "unit list, %d others hidden for the call, pool tiers %llu, builder calls %d",
                  g_battles, a->name, what, entries, pts, men, hidden, (unsigned long long)*(const size_t *)(out + MAP_SIZE), calls);
        else
            logf_("battle %d: the user defends, army %s: no regiment gives a usable pool: NOT filtered | his research (%d entries read): %s | builder calls %d",
                  g_battles, a->name, entries, pts, calls);
    } else if (cfg_log) {
        size_t tiers = *(const size_t *)(out + MAP_SIZE);
        if (found)
            logf_("battle %d: AI defends=%d army %s -> doctrine id %d (prefix %s)%s | wanted id %d (%s) | %d men of it in the unit list, "
                  "%d of other regiments hidden for the call, pool tiers %llu, builder calls %d | seed %08X games %u | "
                  "vars before: %s=%d active_doctrine_id=%d enemyid=%d",
                  g_battles, ai_def, a->name, used == KEEP_FB ? 0 : a->doc[used].id, used == KEEP_FB ? a->fb[0] : a->doc[used].pre[0],
                  used == pick ? "" : used == KEEP_FB ? " = the fall-back men (no usable pool for the wanted one at this research stage)"
                                                      : " INSTEAD (no usable pool for the wanted one)",
                  a->doc[pick].id, from_lua ? "from the Lua" : from_gar ? "the garrison, from GEM CampaignLink" : "own pick", men, hidden,
                  (unsigned long long)tiers, calls, seed, games, cfg_luavar, lua, var_get("active_doctrine_id"), var_get("enemyid"));
        else
            logf_("battle %d: AI defends=%d army %s: no regiment gives a usable pool (wanted id %d, %s): NOT filtered, pool tiers %llu, "
                  "builder calls %d | seed %08X games %u | vars before: %s=%d",
                  g_battles, ai_def, a->name, a->doc[pick].id, from_lua ? "from the Lua" : from_gar ? "the garrison, from GEM CampaignLink" : "own pick",
                  (unsigned long long)tiers, calls, seed, games, cfg_luavar, lua);
    }
    return r;
}

/* ---------------------------------------------------------------- install */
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

static const char *patch_site(void)
{
    if (g_site[0] != 0xE8 || rel32(g_site, 5) != (uint8_t *)f_men) return "call site changed (patched by another dll?)";
    uint8_t *page = alloc_near(g_text.p, g_text.p + g_text.n);
    if (!page) return "no memory near the exe";
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };               /* jmp [rip+0] */
    void *target = (void *)hk_men;
    memcpy(page, jmp, 6); memcpy(page + 6, &target, 8);
    DWORD old;
    VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    int64_t d = (int64_t)(page - (g_site + 5));
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return "thunk out of reach";
    int32_t d32 = (int32_t)d;
    orig_men = f_men;
    if (!VirtualProtect(g_site + 1, 4, PAGE_EXECUTE_READWRITE, &old)) return "call site not writable";
    memcpy(g_site + 1, &d32, 4);
    VirtualProtect(g_site + 1, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_site, 5);
    return NULL;
}

#ifndef DD_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM DefDoctrine %s] NOT installed: %s", DD_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM DefDoctrine %s] Enabled=0: not installed", DD_VERSION); return; }
    if ((err = patch_site())) { logf_("[GEM DefDoctrine %s] NOT installed: %s", DD_VERSION, err); return; }
    logf_("[GEM DefDoctrine %s] installed | call exe+0x%llX -> men pool builder exe+0x%llX | unit list exe+0x%llX | "
          "GetVar exe+0x%llX SetVar exe+0x%llX | LuaVar=%s DllVar=%s UserSide=%d PickBy=%s Garrison=%d Log=%d",
          DD_VERSION, OFF(g_site), OFF(f_men), OFF(g_list_beg), OFF(f_getvar), OFF(f_setvar),
          cfg_luavar, cfg_dllvar, cfg_user_side, cfg_time ? "time" : "seed", cfg_garrison, cfg_log);
    if (f_research) logf_("  user's research: getter exe+0x%llX", OFF(f_research));
    else logf_("  user's research NOT found (%s): the user's own defenders are not filtered", g_research_err ? g_research_err : "?");
    for (int i = 0; i < cfg_narmy; i++) {
        char line[512]; size_t n = 0;
        for (int d = 0; d < cfg_army[i].ndoc; d++) {
            n += (size_t)snprintf(line + n, sizeof line - n, "%s%d:", d ? ", " : "", cfg_army[i].doc[d].id);
            for (int k = 0; k < cfg_army[i].doc[d].npre; k++) n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", k ? "+" : "", cfg_army[i].doc[d].pre[k]);
            for (int k = 0; k < cfg_army[i].doc[d].nres; k++) n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", k ? "+" : " research ", cfg_army[i].doc[d].res[k]);
        }
        for (int k = 0; k < cfg_army[i].nfb; k++) n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", k ? "+" : " | user side fall-back men ", cfg_army[i].fb[k]);
        logf_("  army %s: %s (first = base regiment)", cfg_army[i].name, line);
    }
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
        if (strstr(nm, "_ed")) return TRUE;                                 /* no conquest in the editor */
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_server") ? "_server" : "");
        load_ini(ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* dd_test.exe                 the rule on fake units, session and mission vars
   dd_test.exe <exe> [none]    the finder on that mapped exe ("none" = must find nothing) */
#define NU 16
static __attribute__((aligned(16))) uint8_t t_unit[NU][0x600], t_tags[NU][2][TAG_SIZE], t_game[0x800], t_ses[0x400], t_out[32], t_tag[TAG_SIZE];
static uint8_t *t_list[NU], **t_beg, **t_end;
static int t_stage, t_calls, t_vis[NU], t_tier[NU];
static __attribute__((aligned(16))) uint8_t t_head[0x98], t_node[0x98];
static struct { char name[48]; int v; } t_var[8];
static int t_nvar;

/* fake research map: a chain of nodes linked through their right child */
#define NR 12
static __attribute__((aligned(16))) uint8_t t_rhead[0x78], t_rnode[NR][0x78], t_robj[0x40];
static MsString t_rreq[NR][2];
static char t_rname[NR][2][48];
static int t_nr;
static uint8_t *t_research(void) { return t_robj; }
static void t_ms(MsString *s, char *store, const char *text)
{
    memset(s, 0, sizeof *s); s->size = strlen(text);
    if (s->size < 16) { memcpy(s->u.buf, text, s->size + 1); s->cap = 15; } else { strcpy(store, text); s->u.ptr = store; s->cap = 47; }
}
static void t_res_reset(void)
{
    t_nr = 0; memset(t_rhead, 0, sizeof t_rhead); t_rhead[0x19] = 1;
    *(uint8_t **)t_rhead = *(uint8_t **)(t_rhead + 8) = *(uint8_t **)(t_rhead + 0x10) = t_rhead;
    *(uint8_t **)(t_robj + R_HEAD) = t_rhead;
}
static void t_res_add(const char *name, int unlocked, float cost, const char *req1, const char *req2)
{
    static char keys[NR][48];
    uint8_t *nd = t_rnode[t_nr]; memset(nd, 0, 0x78);
    *(uint8_t **)nd = t_rhead; *(uint8_t **)(nd + 0x10) = t_rhead;
    *(uint8_t **)(nd + 8) = t_nr ? t_rnode[t_nr - 1] : t_rhead;
    if (t_nr) *(uint8_t **)(t_rnode[t_nr - 1] + 0x10) = nd; else *(uint8_t **)(t_rhead + 8) = nd;
    t_ms((MsString *)(nd + RN_KEY), keys[t_nr], name);
    nd[RN_UNLOCK] = (uint8_t)unlocked; *(float *)(nd + RN_COST) = cost;
    int n = 0;
    if (req1) t_ms(&t_rreq[t_nr][n], t_rname[t_nr][n], req1), n++;
    if (req2) t_ms(&t_rreq[t_nr][n], t_rname[t_nr][n], req2), n++;
    *(uint8_t **)(nd + RN_REQ) = (uint8_t *)t_rreq[t_nr]; *(uint8_t **)(nd + RN_REQ + 8) = (uint8_t *)(t_rreq[t_nr] + n);
    t_nr++;
}

static int t_getvar(void *self, const MsString *n)
{
    (void)self;
    for (int i = 0; i < t_nvar; i++) if (!strcmp(t_var[i].name, ms_cstr(n))) return t_var[i].v;
    return 0;
}
static void t_setvar(void *self, const MsString *n, int v)
{
    (void)self;
    for (int i = 0; i < t_nvar; i++) if (!strcmp(t_var[i].name, ms_cstr(n))) { t_var[i].v = v; return; }
    strcpy(t_var[t_nvar].name, ms_cstr(n)); t_var[t_nvar++].v = v;
}
/* the engine's filter: army tag, single breed, research stage window; map size = 1 when a man passes */
static void *t_men(uint8_t *game, uint8_t *out, uint8_t *tag)
{
    (void)game;
    const MsString *ts = (const MsString *)(tag + TAG_STR);
    int n = 0;
    t_calls++;
    for (uint8_t **b = t_beg; b < t_end; b++) {
        uint8_t *u = *b; int k = (int)(b - t_beg);
        int32_t mn = *(int32_t *)(u + U_RMIN), mx = *(int32_t *)(u + 0x3D8);
        t_vis[k] = 0;
        if (!has_tag(u, ms_cstr(ts), ts->size) || !u[U_BREED]) continue;
        if (mn > 0) { if (!mx) mx = 0x7FFFFFFF; if (t_stage < mn || t_stage > mx) continue; }
        else if (mx > 0 && (t_stage < mn || t_stage > mx)) continue;
        t_vis[k] = 1; n++;
    }
    /* a map of one node, keyed with the lowest tier among the men that passed */
    int low = 99;
    for (int k = 0; k < NU; k++) if (t_vis[k] && t_tier[k] < low) low = t_tier[k];
    memset(t_head, 0, sizeof t_head); memset(t_node, 0, sizeof t_node);
    t_head[0x19] = 1;
    *(uint8_t **)(t_head) = *(uint8_t **)(t_head + 8) = *(uint8_t **)(t_head + 0x10) = n ? t_node : t_head;
    *(uint8_t **)(t_node) = *(uint8_t **)(t_node + 8) = *(uint8_t **)(t_node + 0x10) = t_head;
    MsString *key = (MsString *)(t_node + 0x20 + TAG_STR);
    key->size = 4; key->cap = 15; snprintf(key->u.buf, 16, "lvl%d", low > 9 ? 9 : low);
    *(uint8_t **)out = t_head; *(size_t *)(out + MAP_SIZE) = n ? 1 : 0;
    return out;
}
static void t_unit_set(int k, const char *name, const char *army, int breed, int rmin, int rmax)
{
    uint8_t *u = t_unit[k];
    memset(u, 0, sizeof t_unit[k]);
    MsString *s = (MsString *)(u + U_NAME);
    static char names[NU][64];
    strcpy(names[k], name); s->size = strlen(name);
    if (s->size < 16) { memcpy(s->u.buf, name, s->size + 1); s->cap = 15; } else { s->u.ptr = names[k]; s->cap = 63; }
    const char *tg[2] = { army, "lvl1" };
    for (int i = 0; i < 2; i++) {
        MsString *t = (MsString *)(t_tags[k][i] + TAG_STR); memset(t, 0, sizeof *t);
        t->size = strlen(tg[i]); memcpy(t->u.buf, tg[i], t->size + 1); t->cap = 15;
    }
    *(uint8_t **)(u + U_TAGS_BEG) = t_tags[k][0]; *(uint8_t **)(u + U_TAGS_END) = t_tags[k][0] + 2 * TAG_SIZE;
    u[U_BREED] = (uint8_t)breed; *(int32_t *)(u + U_RMIN) = rmin; *(int32_t *)(u + 0x3D8) = rmax;
    t_list[k] = u; t_tier[k] = 1;
}
static int t_gar_id, t_gar_asked;
static const uint8_t *t_gar_ses;
static int t_garrison(const uint8_t *ses) { t_gar_asked++; t_gar_ses = ses; return t_gar_id; }
static int t_check(const char *what, const char *want, int calls, int dllvar)
{
    char got[NU + 1]; int bad = 0;
    for (int k = 0; k < NU; k++) got[k] = t_vis[k] ? '1' : '.';
    got[NU] = 0;
    int mins_ok = 1;
    static const int rm[NU] = { 1, 1, 2, 4, 4, 6, 1, 0, 1, 1, 1, 1, 0, 0, 0, 0 };
    for (int k = 0; k < 12; k++) if (*(int32_t *)(t_unit[k] + U_RMIN) != rm[k]) mins_ok = 0;
    MsString v; ms_set(&v, cfg_dllvar);
    if (strcmp(got, want) || t_calls != calls || !mins_ok || t_getvar(NULL, &v) != dllvar) bad = 1;
    printf("  %-58s pool %s calls %d %s=%d research minima %s  %s\n", what, got, t_calls, cfg_dllvar, t_getvar(NULL, &v),
           mins_ok ? "restored" : "NOT RESTORED", bad ? "FAIL" : "OK");
    return bad;
}

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 1) {
        HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
        const char *err = find_all((uint8_t *)m);
        if (argc > 2 && !strcmp(argv[2], "none")) {
            printf("%s: %s\n", argv[1], err ? err : "FOUND, but nothing was expected: FAIL");
            return err ? 0 : 1;
        }
        if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
        printf("%s:\n  call exe+0x%llX -> men pool builder exe+0x%llX | unit list exe+0x%llX / +0x%llX\n  GetVar exe+0x%llX SetVar exe+0x%llX\n",
               argv[1], OFF(g_site), OFF(f_men), OFF(g_list_beg), OFF(g_list_end), OFF(f_getvar), OFF(f_setvar));
        printf("  user's research getter: %s", f_research ? "" : "NOT FOUND ");
        if (f_research) printf("exe+0x%llX  OK\n", OFF(f_research)); else { printf("(%s)  FAIL\n", g_research_err); return 1; }
        /* the patch on the mapped image: the call must now reach hk_men through the near thunk, once only */
        uint8_t before[5]; memcpy(before, g_site, 5);
        err = patch_site();
        uint8_t *th = rel32(g_site, 5);
        void *to = NULL;
        int ok = !err && g_site[0] == 0xE8 && memcmp(before, g_site, 5) && th[0] == 0xFF && th[1] == 0x25 && !*(int32_t *)(th + 2);
        if (ok) { memcpy(&to, th + 6, 8); ok = to == (void *)hk_men && orig_men == f_men; }
        const char *again = patch_site();
        printf("  call site patch: %s | thunk %lld bytes away | second patch refused: %s  %s\n", err ? err : "written",
               (long long)(th - g_site), again ? again : "NO", ok && again ? "OK" : "FAIL");
        return ok && again ? 0 : 1;
    }
    load_ini(NULL);
    cfg_log = 0;
    orig_men = t_men; f_getvar = t_getvar; f_setvar = t_setvar;
    t_beg = t_list; t_end = t_list + 12; g_list_beg = &t_beg; g_list_end = &t_end;
    *(uint8_t **)(t_game + G_SESSION) = t_ses;
    /*            k  name                              army  breed rmin rmax */
    t_unit_set(0, "mp/ig/warhammer/ig_pdf_lasgun",     "ig", 1, 1, 0);
    t_unit_set(1, "mp/ig/warhammer/ig_color_sgt",      "ig", 1, 1, 99);
    t_unit_set(2, "mp/ig/warhammer/ely_pdf_lasgun",    "ig", 1, 2, 0);
    t_unit_set(3, "mp/ig/warhammer/dk_flamer",         "ig", 1, 4, 0);
    t_unit_set(4, "mp/ig/warhammer/dk_at",             "ig", 1, 4, 99);
    t_unit_set(5, "mp/ig/warhammer/sl_melta",          "ig", 1, 6, 0);
    t_unit_set(6, "mp/ig/warhammer/ogryn_shared",      "ig", 1, 1, 0);      /* no regiment prefix: shared */
    t_unit_set(7, "mp/ig/warhammer/dk_squad_big",      "ig", 0, 0, 0);      /* not a single breed */
    t_unit_set(8, "mp/tg/warhammer/bp_cultist1",       "tg", 1, 1, 0);
    t_unit_set(9, "mp/tg/warhammer/dg_cultist1",       "tg", 1, 1, 0);
    t_unit_set(10, "dk_short",                         "ig", 1, 1, 0);      /* SSO name, no path */
    t_unit_set(11, "mp/tg/warhammer/dg_plague",        "tg", 1, 1, 5);

    /* 0.5: the garrison's regiment, asked from GEM CampaignLink */
    {
        static const struct { const char *what; const char *army; int ai_def, stage, lua, gar, on; const char *want; int calls, dllvar; } gt[] = {
            { "ig, garrison krieg (5), stage 8",                  "ig", 1, 8, 0, 5, 1, "...11.1...1.....", 1, 5 },
            { "ig, garrison ely (4), stage 8",                    "ig", 1, 8, 0, 4, 1, "..1...1.........", 1, 4 },
            { "tg, garrison dg (2), stage 3",                     "tg", 1, 3, 0, 2, 1, ".........1.1....", 1, 2 },
            { "ig, Lua says cad (3), garrison krieg: the Lua's",  "ig", 1, 8, 3, 5, 1, ".1....1.........", 1, 0 },
            { "ig, garrison krieg, Garrison=0: not asked",        "ig", 1, 8, 0, 5, 0, NULL, 1, -1 },
            { "tg, garrison holds an ig id (5): own pick",        "tg", 1, 3, 0, 5, 1, NULL, 1, -1 },
            { "user defends, garrison krieg: not asked",          "ig", 0, 8, 0, 5, 1, "1111111...1.....", 1, 0 },
        };
        for (size_t i = 0; i < sizeof gt / sizeof *gt; i++) {
            MsString *ts = (MsString *)(t_tag + TAG_STR); memset(t_tag, 0, sizeof t_tag);
            ts->size = strlen(gt[i].army); memcpy(ts->u.buf, gt[i].army, ts->size + 1); ts->cap = 15;
            t_ses[S_AIDEF] = (uint8_t)gt[i].ai_def; t_stage = gt[i].stage; cfg_enabled = 1; cfg_garrison = gt[i].on;
            *(uint32_t *)(t_game + G_SEED) = 4242; *(uint32_t *)(t_ses + S_GAMES) = 3;
            t_nvar = 0; var_set(cfg_luavar, gt[i].lua);
            t_gar_id = gt[i].gar; t_gar_asked = 0; f_garrison = t_garrison;
            *(int32_t *)(t_unit[6] + U_RMIN) = 1;
            t_calls = 0; memset(t_vis, 0, sizeof t_vis);
            hk_men(t_game, t_out, t_tag);
            int asked = gt[i].ai_def && gt[i].on && !(gt[i].lua && gt[i].want);
            if (gt[i].want) bad |= t_check(gt[i].what, gt[i].want, gt[i].calls, gt[i].dllvar);
            else {
                /* own pick: one regiment of the army, named by DllVar */
                int id = var_get(cfg_dllvar); const Army *a = army_of(gt[i].army, strlen(gt[i].army)); int d = -1, ok = 1;
                for (int k = 0; k < a->ndoc; k++) if (a->doc[k].id == id) d = k;
                if (d < 0) ok = 0;
                for (int k = 0; k < 12 && ok; k++) {
                    const MsString *nm = (const MsString *)(t_unit[k] + U_NAME);
                    int rg = regiment_of(a, ms_cstr(nm), nm->size);
                    if (t_vis[k] && rg >= 0 && rg != d) ok = 0;
                }
                printf("  %-58s %s=%d calls %d  %s\n", gt[i].what, cfg_dllvar, id, t_calls, ok ? "OK" : "FAIL");
                if (!ok) bad = 1;
            }
            if ((t_gar_asked != 0) != asked) { printf("    CampaignLink %s: FAIL\n", t_gar_asked ? "was asked" : "was not asked"); bad = 1; }
            if (t_gar_asked && t_gar_ses != t_ses) { printf("    asked with another session: FAIL\n"); bad = 1; }
        }
        /* the garrison's regiment without a man at this stage: the PDF stand in and the doctrine stands */
        {
            MsString *ts = (MsString *)(t_tag + TAG_STR); memset(t_tag, 0, sizeof t_tag);
            ts->size = 2; memcpy(ts->u.buf, "ig", 3); ts->cap = 15;
            t_ses[S_AIDEF] = 1; t_stage = 2; t_nvar = 0; t_gar_id = 5; cfg_garrison = 1;
            *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50;
            t_calls = 0; memset(t_vis, 0, sizeof t_vis); hk_men(t_game, t_out, t_tag);
            *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1;
            bad |= t_check("ig, garrison krieg at stage 2 (no Krieg man yet): the PDF", "1...............", 2, 5);
        }
        f_garrison = NULL; t_gar_id = 0; cfg_garrison = 1;
    }

    struct { const char *what; const char *army; int ai_def, stage, lua, enabled; uint32_t seed; const char *want; int calls, dllvar; } st[] = {
        /* Lua rolled first: its doctrine is used */
        { "ig, Lua says krieg (5), stage 8",                  "ig", 1, 8, 5, 1, 0, "...11.1...1.....", 1, 0 },
        { "ig, Lua says cad (3), stage 8: no PDF man in it",  "ig", 1, 8, 3, 1, 0, ".1....1.........", 1, 0 },
        { "ig, Lua says ely (4), stage 8",                    "ig", 1, 8, 4, 1, 0, "..1...1.........", 1, 0 },
        { "ig, Lua says steel (6), stage 8",                  "ig", 1, 8, 6, 1, 0, ".....11.........", 1, 0 },
        /* shared man keeps a pool alive, so no fall-back: take him out of range to test it */
        { "tg, Lua says dg (2), stage 3",                     "tg", 1, 3, 2, 1, 0, ".........1.1....", 1, 0 },
        { "tg, Lua says bp (1), stage 9 (dg_plague over)",    "tg", 1, 9, 1, 1, 0, "........1.......", 1, 0 },
        { "tg, Lua var holds an ig id (5): own pick",         "tg", 1, 3, 5, 1, 7, NULL, 1, -1 },
        { "ig, no Lua value: own pick from the seed",         "ig", 1, 8, 0, 1, 12345, NULL, 1, -1 },
        { "user defends, no research reader: untouched",      "ig", 0, 8, 5, 1, 0, "1111111...1.....", 1, 0 },
        { "Enabled=0: untouched",                             "ig", 1, 8, 5, 0, 0, "1111111...1.....", 1, -2 },
        { "unknown army sm: untouched, DllVar 0",             "sm", 1, 8, 5, 1, 0, "................", 1, 0 },
    };
    for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
        MsString *ts = (MsString *)(t_tag + TAG_STR); memset(t_tag, 0, sizeof t_tag);
        ts->size = strlen(st[i].army); memcpy(ts->u.buf, st[i].army, ts->size + 1); ts->cap = 15;
        t_ses[S_AIDEF] = (uint8_t)st[i].ai_def; t_stage = st[i].stage; cfg_enabled = st[i].enabled;
        *(uint32_t *)(t_game + G_SEED) = st[i].seed; *(uint32_t *)(t_ses + S_GAMES) = 3;
        t_nvar = 0; var_set(cfg_luavar, st[i].lua);
        if (st[i].dllvar == -2) var_set(cfg_dllvar, -2);
        /* shared man 6 is out of the stage window except in the ig rows that expect him */
        *(int32_t *)(t_unit[6] + U_RMIN) = 1;
        t_calls = 0; memset(t_vis, 0, sizeof t_vis);
        void *r = hk_men(t_game, t_out, t_tag);
        if (r != t_out) { printf("  %s: wrong return value FAIL\n", st[i].what); bad = 1; }
        if (st[i].want) {
            bad |= t_check(st[i].what, st[i].want, st[i].calls, st[i].dllvar);
            /* a Lua roll that was used is set back to 0 */
            int used = st[i].ai_def && st[i].enabled && st[i].lua && army_of(st[i].army, strlen(st[i].army));
            if (used && var_get(cfg_luavar) != 0) { printf("    %s not set back to 0: FAIL\n", cfg_luavar); bad = 1; }
            if (!used && var_get(cfg_luavar) != st[i].lua) { printf("    %s changed: FAIL\n", cfg_luavar); bad = 1; }
        } else {
            /* own pick: exactly one regiment of the army (+ shared) is in the pool and DllVar names it */
            int id = var_get(cfg_dllvar); const Army *a = army_of(st[i].army, strlen(st[i].army)); int d = -1, ok = 1;
            for (int k = 0; k < a->ndoc; k++) if (a->doc[k].id == id) d = k;
            if (d < 0) ok = 0;
            for (int k = 0; k < 12 && ok; k++) {
                const MsString *nm = (const MsString *)(t_unit[k] + U_NAME);
                int rg = regiment_of(a, ms_cstr(nm), nm->size);
                if (t_vis[k] && rg >= 0 && rg != d) ok = 0;
            }
            printf("  %-58s %s=%d calls %d  %s\n", st[i].what, cfg_dllvar, id, t_calls, ok ? "OK" : "FAIL");
            if (!ok) bad = 1;
        }
    }
    cfg_enabled = 1;
    {
        MsString *ts = (MsString *)(t_tag + TAG_STR); memset(t_tag, 0, sizeof t_tag);
        ts->size = 2; memcpy(ts->u.buf, "ig", 3); ts->cap = 15;
        t_ses[S_AIDEF] = 1; *(uint32_t *)(t_ses + S_GAMES) = 3;
        /* Lua doctrine without a man at this stage -> base regiment; shared men out of range */
        t_stage = 2; t_nvar = 0; var_set(cfg_luavar, 5);
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50;
        t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1;
        bad |= t_check("ig, Lua krieg at stage 2 (no Krieg man yet): the PDF", "1...............", 2, 0);
        /* the same with the PDF over (rm 5, stage 3 here with the Krieg men at 4): the base regiment */
        t_stage = 3; t_nvar = 0; var_set(cfg_luavar, 5);
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50; *(int32_t *)(t_unit[0] + 0x3D8) = 2;
        t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1; *(int32_t *)(t_unit[0] + 0x3D8) = 0;
        bad |= t_check("ig, Lua krieg, no Krieg and no PDF man: base regiment", ".1..............", 3, 0);
        if (var_get(cfg_luavar) != 0) { printf("    the Lua var was not set back to 0: FAIL\n"); bad = 1; }
        /* Lua doctrine whose men start at lvl2 -> base regiment */
        t_stage = 8; t_nvar = 0; var_set(cfg_luavar, 6); t_tier[5] = 2;
        *(int32_t *)(t_unit[6] + U_RMIN) = 50;
        t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; t_tier[5] = 1;
        bad |= t_check("ig, Lua steel with lvl2 men only: the PDF", "1...............", 2, 0);
        /* nobody at all in range -> wanted, base, then the engine's own pool */
        t_stage = 0; t_nvar = 0; var_set(cfg_luavar, 5);
        for (int k = 0; k < 12; k++) *(int32_t *)(t_unit[k] + U_RMIN) += 100;
        t_calls = 0; hk_men(t_game, t_out, t_tag);
        for (int k = 0; k < 12; k++) *(int32_t *)(t_unit[k] + U_RMIN) -= 100;
        bad |= t_check("ig, nobody in range: wanted, PDF, base, then unfiltered", "................", 4, 0);
        /* own pick at stage 1: the Cadian man when Cadian is picked, else the PDF man, and the Lua is told the pick */
        int ok = 1, maxcalls = 0, ids[8] = { 0 };
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50;
        for (uint32_t sd = 0; sd < 200; sd++) {
            t_stage = 1; t_nvar = 0; *(uint32_t *)(t_game + G_SEED) = sd * 977u + 5u;
            t_calls = 0; hk_men(t_game, t_out, t_tag);
            int id = var_get(cfg_dllvar);
            if (id < 3 || id > 6 || t_vis[2] || t_vis[3] || t_vis[5]) ok = 0;
            else if (id == 3 ? (t_vis[0] || !t_vis[1] || t_calls != 1) : (!t_vis[0] || t_vis[1] || t_calls != 2)) ok = 0;
            else ids[id]++;
            if (t_calls > maxcalls) maxcalls = t_calls;
        }
        if (!ids[3] || !ids[4] || !ids[5] || !ids[6]) ok = 0;
        printf("  own pick at stage 1 over 200 seeds: Cadian or the PDF for the pick, Lua told the pick (cad %d ely %d krieg %d steel %d, most calls %d)  %s\n",
               ids[3], ids[4], ids[5], ids[6], maxcalls, ok && maxcalls == 2 ? "OK" : "FAIL");
        if (!ok || maxcalls != 2) bad = 1;
        /* own pick with the PDF over and no Krieg man (stage 7, Krieg at 9): a Krieg pick moves on to the next regiment */
        ok = 1; memset(ids, 0, sizeof ids);
        *(int32_t *)(t_unit[0] + 0x3D8) = 5; *(int32_t *)(t_unit[3] + U_RMIN) = 9; *(int32_t *)(t_unit[4] + U_RMIN) = 9;
        for (uint32_t sd = 0; sd < 200; sd++) {
            t_stage = 7; t_nvar = 0; *(uint32_t *)(t_game + G_SEED) = sd * 977u + 5u;
            t_calls = 0; hk_men(t_game, t_out, t_tag);
            int id = var_get(cfg_dllvar);
            if (id != 3 && id != 4 && id != 6) { ok = 0; continue; }
            if (t_vis[0] || t_vis[3] || t_vis[4] || (id == 3) != t_vis[1] || (id == 4) != t_vis[2] || (id == 6) != t_vis[5]) ok = 0;
            ids[id]++;
        }
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1;
        *(int32_t *)(t_unit[0] + 0x3D8) = 0; *(int32_t *)(t_unit[3] + U_RMIN) = 4; *(int32_t *)(t_unit[4] + U_RMIN) = 4;
        printf("  own pick, PDF over and no Krieg man, 200 seeds: never Krieg, pool = the regiment the Lua is told (cad %d ely %d steel %d)  %s\n",
               ids[3], ids[4], ids[6], ok && ids[3] && ids[4] && ids[6] ? "OK" : "FAIL");
        if (!ok || !ids[3] || !ids[4] || !ids[6]) bad = 1;
    }
    /* the user defends: his defenders follow his research */
    {
        MsString *ts = (MsString *)(t_tag + TAG_STR); memset(t_tag, 0, sizeof t_tag);
        ts->size = 2; memcpy(ts->u.buf, "ig", 3); ts->cap = 15;
        t_ses[S_AIDEF] = 0; f_research = t_research;
#define USER(what, stage, want, calls) do { t_stage = stage; t_nvar = 0; var_set(cfg_luavar, 4); t_calls = 0; hk_men(t_game, t_out, t_tag); \
        bad |= t_check(what, want, calls, 0); if (var_get(cfg_luavar) != 4) { printf("    the Lua var was touched: FAIL\n"); bad = 1; } } while (0)
        /* Krieg: 4 unlocked entries, 5 points (two reached through requirements); Cadian 1 entry, 1 point; Elysian locked */
        t_res_reset();
        t_res_add("squad_pdf_officer(ig)", 1, 0, NULL, NULL);
        t_res_add("prog_hq_cad_doctrine", 1, 1, "squad_pdf_officer(ig)", NULL);
        t_res_add("prog_hq_dk_doctrine", 1, 1, "squad_pdf_officer(ig)", NULL);
        t_res_add("prog_indv_dk_doctrine", 1, 1, "prog_hq_dk_doctrine", NULL);
        t_res_add("single_dk_melta(ig)", 1, 1, "prog_indv_dk_doctrine", NULL);
        t_res_add("single_dk_officer(ig)", 0, 1, "prog_hq_dk_doctrine", NULL);
        t_res_add("prog_basic_firesupport", 1, 9, NULL, NULL);
        t_res_add("krieg_wave_reinforcements", 1, 2, "prog_basic_firesupport", "prog_indv_dk_doctrine");
        t_res_add("prog_hq_ely_doctrine", 0, 1, "squad_pdf_officer(ig)", NULL);
        t_res_add("squad_ely_x(ig)", 0, 50, "prog_hq_ely_doctrine", NULL);
        t_res_add("mixed_entry", 1, 40, "prog_hq_cad_doctrine", "prog_hq_ely_doctrine");
        USER("user defends, most research in Krieg, stage 8", 8, "...11.1...1.....", 1);
        if (g_rpts[2] != 5 || g_rcnt[2] != 4 || g_rpts[0] != 1 || g_rcnt[0] != 1 || g_rpts[1] != 0) {
            printf("    points: cad %g/%d ely %g/%d dk %g/%d: FAIL\n", g_rpts[0], g_rcnt[0], g_rpts[1], g_rcnt[1], g_rpts[2], g_rcnt[2]); bad = 1; }
        /* stage 2: no Krieg man yet -> the PDF (unit 0), not Cadian; the shared men are taken out of range */
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50;
        t_stage = 2; t_nvar = 0; t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1;
        bad |= t_check("user defends, Krieg first but stage 2: the PDF", "1...............", 2, 0);
        /* the same with the PDF over (rm 5 at stage 7, Krieg men pushed to stage 9): his next doctrine */
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50;
        *(int32_t *)(t_unit[0] + 0x3D8) = 5; *(int32_t *)(t_unit[3] + U_RMIN) = 9; *(int32_t *)(t_unit[4] + U_RMIN) = 9;
        t_stage = 7; t_nvar = 0; t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1;
        *(int32_t *)(t_unit[0] + 0x3D8) = 0; *(int32_t *)(t_unit[3] + U_RMIN) = 4; *(int32_t *)(t_unit[4] + U_RMIN) = 4;
        bad |= t_check("user defends, no Krieg and no PDF man: his next doctrine", ".1..............", 3, 0);
        /* ig_fallback=none: 0.2 behaviour, the next doctrine with the PDF inside the base regiment */
        {
            Army *ia = (Army *)army_of("ig", 2); int nfb = ia->nfb; ia->nfb = 0;
            *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50;
            t_stage = 2; t_nvar = 0; t_calls = 0; hk_men(t_game, t_out, t_tag);
            *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1;
            bad |= t_check("user defends, Krieg at stage 2, no fall-back list: next", "11..............", 2, 0);
            ia->nfb = nfb;
        }
        /* Elysian unlocked with the big entry: Elysian first */
        t_rnode[8][RN_UNLOCK] = 1; t_rnode[9][RN_UNLOCK] = 1;
        USER("user defends, most research points in Elysian", 8, "..1...1.........", 1);
        /* nothing researched: the PDF */
        for (int k = 0; k < t_nr; k++) t_rnode[k][RN_UNLOCK] = 0;
        USER("user defends, no doctrine researched: the PDF", 8, "1.....1.........", 1);
        /* nothing researched and the PDF over: the base regiment (shared man out of range) */
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[0] + 0x3D8) = 5;
        t_stage = 8; t_nvar = 0; t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[0] + 0x3D8) = 0;
        bad |= t_check("user defends, nothing researched, PDF over: base regiment", ".1..............", 2, 0);
        /* equal points and entries: the ini order; his Cadian regiment holds no PDF man */
        t_rnode[1][RN_UNLOCK] = 1; t_rnode[2][RN_UNLOCK] = 1;
        USER("user defends, Cadian and Krieg equal: ini order", 8, ".1....1.........", 1);
        /* Cadian first, but no Cadian man yet (as at stage 1 in the mod): the PDF */
        *(int32_t *)(t_unit[6] + U_RMIN) = 50; *(int32_t *)(t_unit[10] + U_RMIN) = 50; *(int32_t *)(t_unit[1] + U_RMIN) = 2;
        t_stage = 1; t_nvar = 0; t_calls = 0; hk_men(t_game, t_out, t_tag);
        *(int32_t *)(t_unit[6] + U_RMIN) = 1; *(int32_t *)(t_unit[10] + U_RMIN) = 1; *(int32_t *)(t_unit[1] + U_RMIN) = 1;
        bad |= t_check("user defends, Cadian first, stage 1 without Cadians: PDF", "1...............", 2, 0);
        /* an army without fall-back men (tg): nothing researched = its base regiment */
        ts->size = 2; memcpy(ts->u.buf, "tg", 3);
        USER("user defends, tg, nothing researched: base regiment", 3, "........1.......", 1);
        ts->size = 2; memcpy(ts->u.buf, "ig", 3);
        /* UserSide=0 and a missing research reader leave the pool alone */
        cfg_user_side = 0; USER("user defends, UserSide=0: untouched", 8, "1111111...1.....", 1); cfg_user_side = 1;
        f_research = NULL; USER("user defends, no research reader: untouched", 8, "1111111...1.....", 1);
        t_ses[S_AIDEF] = 1;
    }
    /* own picks spread over the regiments */
    {
        int cnt[8] = { 0 }; MsString *ts = (MsString *)(t_tag + TAG_STR);
        ts->size = 2; memcpy(ts->u.buf, "ig", 3); t_stage = 8;
        for (uint32_t s = 0; s < 4000; s++) {
            *(uint32_t *)(t_game + G_SEED) = s * 0x7FF8A3EDu + 0x2AA01D31u; *(uint32_t *)(t_ses + S_GAMES) = s % 17;
            t_nvar = 0; hk_men(t_game, t_out, t_tag);
            cnt[var_get(cfg_dllvar)]++;
        }
        int ok = cnt[3] > 800 && cnt[4] > 800 && cnt[5] > 800 && cnt[6] > 800;
        printf("  own pick over 4000 seeds: cad %d ely %d krieg %d steel %d  %s\n", cnt[3], cnt[4], cnt[5], cnt[6], ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    /* mission var names: short (in-place) and long (pointer) std::string layouts */
    {
        MsString a, b; ms_set(&a, "def_doctrine_id"); ms_set(&b, "active_doctrine_id");
        int ok = a.cap == 15 && a.size == 15 && !strcmp(a.u.buf, "def_doctrine_id") && b.cap > 15 && b.size == 18 && !strcmp(b.u.ptr, "active_doctrine_id");
        printf("  std::string layouts: %s\n", ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
