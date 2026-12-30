/* GEM HiveSwarm 0.1 - conquest: the Hive Fleet Swarm research level becomes a mission variable
 * (Call to Arms: Gates of Hell, GEM 2, 1.069; game exe and call_to_arms_server.exe; the editor is skipped)
 *
 * The mission script of a conquest battle cannot read the campaign research tree, and the Tyranid ally swarm
 * (triggers in the mod, modelled on GEM's Krieg wave) needs the "Hive Fleet Swarm" level to know how many
 * creatures it may field and which. This dll reads the user's campaign research once per battle, counts the
 * unlocked HFS entries and writes the level to a mission variable the triggers compare with cmp_i:
 *
 *   hfs_level = 0  no HFS entry in this campaign's tree (not a Tyranid campaign): the triggers do nothing
 *   hfs_level = 1  prog_hfs_1 is in the tree (ini FirstIsFree=1: the root counts whether or not the engine shows
 *                  a cost-0 tech as unlocked; FirstIsFree=0: it must be unlocked)         ... up to
 *   hfs_level = 4  prog_hfs_1 .. prog_hfs_4 unlocked
 *   hfs_cp    = the CP budget of that level from the ini (25 / 50 / 75 / 100), 0 at level 0
 *
 * When it runs: inside the engine's men pool builder of the conquest battle set-up (mp_game_campaign.cpp, game
 * exe+0x437370 on 1.069), hooked at its ENTRY with a 14-byte jump (the first six instructions are position
 * independent and are run again from a trampoline). GEM DefDoctrine hooks the CALL of that builder (exe+0x43560F)
 * and calls the builder through our entry, so both run whatever the load order; 0.1 hooked the second call of the
 * pair and found it does not lead to the builder (DefDoctrine's log counts 2 calls of the first site per battle).
 * The builder runs in every conquest battle (attack and defence: somebody's garrison is always placed), after
 * the mission is loaded, so SetVar reaches the mission's variables; the triggers see the value from their first
 * quant. It runs about twice per battle; the variables are simply written again.
 *
 * Engine, 1.069 (found by byte signature, nothing patched unless every signature is unique; the signatures are
 * GEM DefDoctrine 0.5's, verified there on the game and server exes):
 *   men pool builder  (game, out std::map*, army tag name*)  called twice in a row from the deploy function
 *   mission vars: int GetVar(this, std::string *name) game exe+0x543520, void SetVar(this, name, int) +0x5435A0
 *   research singleton getter game exe+0xE4020 (server exe+0x28E700): +0x10 std::map head; node +0x20 name
 *     (std::string), +0x41 unlocked byte, +0x50 cost float, +0x60 / +0x68 requirements
 *
 * Not known from the code (same open point as DefDoctrine's user side): whether the host server process of a
 * hosted conquest holds the user's research. The log line "research entries read: N" shows it; N = 0 there
 * means level 0 on a hosted game.
 *
 * Build: build.bat    Offline test: build.bat test <binaries\x64>  (Linux: test\run_offline_check.sh)
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include "../test/winstub.h"
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define HS_VERSION "0.8.0"
#define HS_SECT    "HiveSwarm"

#define R_HEAD     0x10
#define RN_KEY     0x20
#define RN_UNLOCK  0x41
#define RN_COST    0x50
#define MAX_LEVEL  8

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
static int ms_ok(const MsString *s) { return s->size <= 200 && s->cap >= s->size && s->cap < 0x10000 && (s->cap <= 15 || s->u.ptr); }

/* ---------------------------------------------------------------- config */
static int  cfg_enabled = 1, cfg_log = 1, cfg_highest = 0, cfg_first_free = 1, cfg_probe = 1;
static char cfg_var[48] = "hfs_level", cfg_cpvar[48] = "hfs_cp", cfg_ownervar[48] = "hfs_owner";
static int  cfg_owner = -2;  /* 0.4: the player that owns the swarm (dcg/hfs/arrive hands the packs to hfs_owner$); -2 = human (0.8, the
                              * local human's own number), 0 = auto (0.5: the first bot on the human's team), -1 = not written, N = fixed */
/* 0.5: a team-mate AI player ("Hive Fleet") created in attack battles the way the engine creates the "Defender AI" */
static int  cfg_create = 0, cfg_budget = 0, cfg_lobbyid = 1, cfg_lobbybot = 0;   /* 0.8: off by default, the swarm is the human's own */
static char cfg_swarm_name[48] = "Hive Fleet", cfg_armies[96] = "tyr";
static char cfg_node[MAX_LEVEL][48];
static int  cfg_cp[MAX_LEVEL];
static int  cfg_nlevel;

static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (!g_logpath[0] || g_lines > 4000) return;
    if (!g_log) g_log = fopen(g_logpath, g_lines ? "a" : "w");
    if (!g_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log); g_lines++;
}

static void trim(char *s)
{
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
}
/* "prog_hfs_1,prog_hfs_2,prog_hfs_3,prog_hfs_4" -> the entries, level 1 first */
static void parse_nodes(const char *spec)
{
    cfg_nlevel = 0;
    while (*spec && cfg_nlevel < MAX_LEVEL) {
        while (*spec == ' ' || *spec == ',') spec++;
        size_t n = strcspn(spec, ", \t\r\n");
        if (!n) break;
        if (n > 47) n = 47;
        memcpy(cfg_node[cfg_nlevel], spec, n); cfg_node[cfg_nlevel][n] = 0;
        cfg_nlevel++; spec += n;
    }
}
/* "25,50,75,100" -> the CP budget per level */
static void parse_cp(const char *spec)
{
    for (int i = 0; i < MAX_LEVEL; i++) cfg_cp[i] = 0;
    int i = 0;
    while (*spec && i < MAX_LEVEL) {
        while (*spec == ' ' || *spec == ',') spec++;
        if (!*spec) break;
        char *end; long v = strtol(spec, &end, 10);
        if (end == spec) break;
        cfg_cp[i++] = (int)v; spec = end;
    }
}
static void load_ini(const char *ini)
{
    parse_nodes("prog_hfs_1,prog_hfs_2,prog_hfs_3,prog_hfs_4");
    parse_cp("25,50,75,100");
    FILE *f = ini ? fopen(ini, "r") : NULL;
    if (!f) return;
    char line[512]; int in = 0;
    while (fgets(line, sizeof line, f)) {
        trim(line);
        char *s = line; while (*s == ' ' || *s == '\t') s++;
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') { in = !strncmp(s + 1, HS_SECT, strlen(HS_SECT)) && s[1 + strlen(HS_SECT)] == ']'; continue; }
        if (!in) continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0; trim(s); char *v = eq + 1; while (*v == ' ' || *v == '\t') v++;
        if (!strcmp(s, "Enabled")) cfg_enabled = atoi(v);
        else if (!strcmp(s, "Log")) cfg_log = atoi(v);
        else if (!strcmp(s, "Var")) { strncpy(cfg_var, v, sizeof cfg_var - 1); cfg_var[sizeof cfg_var - 1] = 0; }
        else if (!strcmp(s, "CpVar")) { strncpy(cfg_cpvar, v, sizeof cfg_cpvar - 1); cfg_cpvar[sizeof cfg_cpvar - 1] = 0; }
        else if (!strcmp(s, "Nodes")) parse_nodes(v);
        else if (!strcmp(s, "Cp")) parse_cp(v);
        else if (!strcmp(s, "Mode")) cfg_highest = !strcmp(v, "highest");
        else if (!strcmp(s, "FirstIsFree")) cfg_first_free = atoi(v);
        else if (!strcmp(s, "ProbePlayers")) cfg_probe = atoi(v);
        else if (!strcmp(s, "OwnerVar")) { strncpy(cfg_ownervar, v, sizeof cfg_ownervar - 1); cfg_ownervar[sizeof cfg_ownervar - 1] = 0; }
        else if (!strcmp(s, "Owner")) cfg_owner = !strcmp(v, "human") ? -2 : !strcmp(v, "auto") ? 0 : !strcmp(v, "none") ? -1 : atoi(v);
        else if (!strcmp(s, "CreatePlayer")) cfg_create = atoi(v);
        else if (!strcmp(s, "PlayerBudget")) cfg_budget = atoi(v);
        else if (!strcmp(s, "PlayerName")) { strncpy(cfg_swarm_name, v, sizeof cfg_swarm_name - 1); cfg_swarm_name[sizeof cfg_swarm_name - 1] = 0; }
        else if (!strcmp(s, "LobbyId")) cfg_lobbyid = !strcmp(v, "human") ? 1 : 0;
        else if (!strcmp(s, "LobbyBot")) cfg_lobbybot = atoi(v);
        else if (!strcmp(s, "PlayerArmies")) { strncpy(cfg_armies, v, sizeof cfg_armies - 1); cfg_armies[sizeof cfg_armies - 1] = 0; }
    }
    fclose(f);
    if (!strcmp(cfg_cpvar, "none") || !strcmp(cfg_cpvar, "0")) cfg_cpvar[0] = 0;
    if (!strcmp(cfg_ownervar, "none") || !strcmp(cfg_ownervar, "0")) cfg_ownervar[0] = 0;
    if (cfg_owner > 16) cfg_owner = 0;
    if (cfg_swarm_name[0] == 0 || strlen(cfg_swarm_name) > 15) strcpy(cfg_swarm_name, "Hive Fleet");   /* must fit the string's inline buffer */
}

/* ---------------------------------------------------------------- PE helpers (GEM DefDoctrine 0.5) */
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
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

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
typedef uint8_t *(*ResFn)(void);

static MenFn     f_men, orig_men;       /* the builder; orig_men = the trampoline once hooked */
#define HOOK_LEN 14                     /* mov [rsp+18h],r8 ; mov [rsp+10h],rdx ; push rbp ; push rbx ; push rsi ; push rdi */
static GetVarFn  f_getvar;
static SetVarFn  f_setvar;
static ResFn     f_research;
/* 0.3 probe: the match's MP player objects (mp_player.cpp, as GEM UserControl reads them): GetPlayerByNumber(game, uint8_t*)
 * walks a vector of player pointers at game+A; player number byte +4, bot byte +0x1E1. Game singleton = the GetGame getter
 * called by the engine's "bless actor to player" (found through its error string). Log only; nothing patched. */
typedef void *(*GetPlayerFn)(void *game, const uint8_t *num);
static GetPlayerFn f_getplayer;
static const char *g_probe_why;
static void **g_gameslot;
static uint32_t o_bot = 0x1E1;

/* the men pool builder (game, out map, army tag): its first 6 instructions (14 bytes) are relocated verbatim */
static const char SIG_MEN_HEAD[] =
    "4C 89 44 24 18 48 89 54 24 10 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? "
    "4D 8B E0 4C 8B FA 48 8B D9 33 D2 41 B8 ?? ?? ?? ?? 48 8D 4C 24 58 E8 ?? ?? ?? ?? 48 8D 4C 24 58 E8 ?? ?? ?? ?? "
    "48 8B 83 58 04 00 00 8B 98 74 02 00 00 E8 ?? ?? ?? ?? 48 8B C8 8B D3 E8 ?? ?? ?? ??";
static const char SIG_GETVAR[] =
    "40 53 48 81 EC 90 00 00 00 48 8D 4C 24 30 E8 ?? ?? ?? ?? 48 8D 54 24 30 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B C8 C7 44 24 20 00 00 00 00 4C 8D 0D ?? ?? ?? ?? 33 D2 4C 8D 05 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 4C 24 30 "
    "48 8B D8 E8 ?? ?? ?? ?? 48 85 DB 74 0C 8B 43 68 48 81 C4 90 00 00 00 5B C3 33 C0 48 81 C4 90 00 00 00 5B C3";
static const char SIG_SETVAR[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 81 EC B0 00 00 00 48 8D 4C 24 50 41 8B F8 48 8B F2 "
    "E8 ?? ?? ?? ?? 48 8D 54 24 50 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 ED 4C 8D 0D ?? ?? ?? ?? 48 8B C8 "
    "89 6C 24 20 4C 8D 05 ?? ?? ?? ?? 33 D2 E8 ?? ?? ?? ?? 48 8D 4C 24 50 48 8B D8 E8 ?? ?? ?? ?? 48 85 DB 74 08 "
    "89 7B 68 E9";
/* the user's research: load call (unique), the defence level readers, the map walk and the entry layout */
static const char SIG_RES_LOAD[] =
    "48 8B CF E8 ?? ?? ?? ?? 48 8B D8 E8 ?? ?? ?? ?? 48 8B C8 48 8D 97 A0 00 00 00 4C 8B C3 E8 ?? ?? ?? ??";
static const char SIG_RES_LEVEL[] = "E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 89 ?? 4C 04 00 00";
static const char SIG_RES_WALK_A[] = "48 8B 59 10 33 ED 8B F5 48 8B 1B 40 38 73 19";  /* [rcx+10h] head, node+19h nil */
static const char SIG_RES_WALK_B[] = "40 38 6B 41 48 8D 7B 20";                       /* node+41h unlocked, +20h name */
static const char SIG_RES_ENTRY[] =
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

/* ---------------------------------------------------------------- 0.3 probe finders (optional: a failure only switches the probe off) */
static Sec g_rdata, g_data;
static int in_sec(const Sec *sc, const void *a) { return (uint8_t *)a >= sc->p && (uint8_t *)a < sc->p + sc->n; }
static void get_more_sections(void)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    g_rdata.p = g_data.p = NULL;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!strncmp((char *)sh[i].Name, ".rdata", 8)) { g_rdata.p = g_base + sh[i].VirtualAddress; g_rdata.n = sh[i].Misc.VirtualSize; }
        if (!strncmp((char *)sh[i].Name, ".data", 8))  { g_data.p = g_base + sh[i].VirtualAddress;  g_data.n = sh[i].Misc.VirtualSize; }
    }
}
static uint8_t *find_str(const char *text)
{
    size_t n = strlen(text) + 1;
    if (!g_rdata.p || g_rdata.n < n) return NULL;
    for (size_t i = 0; i + n <= g_rdata.n; i++) if (g_rdata.p[i] == (uint8_t)text[0] && !memcmp(g_rdata.p + i, text, n)) return g_rdata.p + i;
    return NULL;
}
static uint8_t *find_lea_to(const uint8_t *target)         /* lea r64,[rip+disp] (48/4C 8D xx disp32) that lands on target */
{
    for (size_t i = 0; i + 7 <= g_text.n; i++) {
        uint8_t *q = g_text.p + i;
        if ((q[0] == 0x48 || q[0] == 0x4C) && q[1] == 0x8D && (q[2] & 0xC7) == 0x05 && rel32(q, 7) == target) return q;
    }
    return NULL;
}
static const char *find_players(void)
{
    f_getplayer = NULL; g_gameslot = NULL;
    get_more_sections();
    uint8_t *str = find_str("ERROR: An attempt of bless brainless actor");
    if (!str) return "no mp_player code in this exe";
    uint8_t *lea = find_lea_to(str);
    if (!lea) return "bless string not referenced";
    uint8_t *w = lea - 0x180, *bot = NULL;
    for (uint8_t *q = w; q < lea; q++)                                         /* cmp byte [reg+BOT],0 */
        if (q[0] == 0x80 && (q[1] & 0xF8) == 0xB8 && (q[1] & 7) != 4 && q[6] == 0) {
            uint32_t d = *(uint32_t *)(q + 2);
            if (d >= 0x20 && d < 0x1000) { o_bot = d; bot = q; break; }
        }
    if (!bot) return "bless: bot byte not found";
    for (uint8_t *q = bot; q < lea && !g_gameslot; q++)                        /* call GetGame: mov rax,[rip+g] ; ret */
        if (q[0] == 0xE8) {
            uint8_t *t = rel32(q, 5);
            if (in_text(t) && t[0] == 0x48 && t[1] == 0x8B && t[2] == 0x05 && t[7] == 0xC3 && in_sec(&g_data, rel32(t, 7)))
                g_gameslot = (void **)rel32(t, 7);
        }
    if (!g_gameslot) return "bless: game singleton not found";
    static const char SIG_GETPL[] =
        "44 0F B6 02 4C 8B C9 41 80 F8 12 73 ?? 48 8B 81 ?? ?? ?? ?? 48 8B 91 ?? ?? ?? ?? 48 3B C2 74 ?? 48 8B 08 44 38 41 04";
    uint8_t *gp = NULL;
    int n = pat_find(SIG_GETPL, g_text.p, g_text.n, &gp);
    if (n != 1) { g_gameslot = NULL; return n ? "GetPlayerByNumber ambiguous" : "GetPlayerByNumber not found"; }
    f_getplayer = (GetPlayerFn)gp;
    return NULL;
}
/* ---------------------------------------------------------------- 0.5 team-mate player (call_to_arms.exe 1.069, read from the code)
 * eGame::Start (exe+0xD24E20) -> vtable slot 54 "SetupPlayers". Multiplayer::GamePlay::eCampaignCaptureTheFlag and ...Def
 * override it (exe+0x434120):  this->defender(+0x460) = CreateDefenderPlayer(this) (exe+0x436F10);  eGame::SetupDiplomacy(this)
 * (exe+0xD2B940).  CreateDefenderPlayer allocates a 0x268 player record, name = localized "Defender AI", team string (+0x28) =
 * "a"/"b" of the defending side, army string (+0xE8) = the defending side's, bot byte +0x1E1 = 1, picks the lowest free
 * player number (+4) and pushes the record on the game's player vector (+0x160).  SetupDiplomacy then makes every two players
 * with the same team string allies, everything else enemies.  So: a second record made by the same function, re-labelled
 * with the human's team and army, is a team-mate AI player the engine itself set up - fog of war shared, units not
 * selectable, no mission script involved.  Slot 16 (exe+0x432E20, "bot budget") gives every bot but the defender an
 * enemy-sized purchase budget; PlayerBudget=0 skips it for the swarm player so it only owns what the triggers hand it. */
typedef uint8_t *(*CreateDefFn)(uint8_t *game);
typedef void     *(*SetupFn)(uint8_t *game);
typedef void      (*BudgetFn)(uint8_t *game, uint8_t *rec, void *r8, void *r9);
static uint8_t  *f_adddef;                  /* the override (slot 54 of both campaign vtables) */
static CreateDefFn f_createdef;
static SetupFn   f_setupdipl;
static BudgetFn  f_budget;                  /* slot 16, same in both vtables */
static void    **g_slot54[4], **g_slot16[4];
static int       g_nslot54, g_nslot16;
static uint32_t  o_def = 0x460, o_players = 0x160;
static const uint32_t o_num = 4, o_name = 8, o_team = 0x28, o_army = 0xE8;
static uint8_t  *g_game, *g_swarm;          /* the game object of the running battle, the record we added (NULL = none) */
/* team (+0x28) and army (+0xE8) are not std::strings but the engine's interned string (0x60 bytes): +0 id (what == compares,
 * exe+0x565340), +0x38 a std::string-like with the text at +0x40 (pointer when cap +0x58 > 15), size +0x50.  Assigned with
 * exe+0x565020 (copies text and id), the call CreateDefenderPlayer makes for the team right after its copy ctor. */
typedef void *(*SymAssignFn)(uint8_t *dst, const uint8_t *src);
static SymAssignFn f_symassign;
/* 0.6: a record only becomes a mission player once it is BOUND to a scene player (the map's player slots, global list
 * exe+0x14AD2C0..C8, each with a team string at +0xE8 "a"/"b" and its number inside its entity).  Campaign slot 57
 * (exe+0x434760, "BindPlayers") does that: the local human -> a random team-"a" scene player, every record NOT on team
 * "a" -> the next team-"b" one, the defender elsewhere (deploy).  Other team-"a" records get nothing - so our player's
 * units landed on whatever scene player still carried its number by map default (enemy side: wrong scoreboard group,
 * no shared vision).  0.6 wraps slot 57 and binds the added record to a free team-"a" scene player with the engine's
 * own Bind (exe+0xD1F260: record+0x250 = scene player, scene player number = record number, notifications). */
typedef void *(*BindFn)(uint8_t *rec, uint8_t *scene_player, uint8_t flag);
typedef void *(*Slot57Fn)(uint8_t *game);
static Slot57Fn f_bind57;
static BindFn   f_bind;
static uint8_t **g_scene_begin;             /* &begin pointer of the scene player list (end pointer follows) */
static const uint8_t *g_sym_a, *g_sym_b;
static void   **g_slot57[4];
static int      g_nslot57;
static const uint32_t o_bound = 0x250, o_sp_team = 0xE8;
/* 0.6.2: a player's identity inside its team is (team Tag, slot index): record +0x248, scene player +0x148 (the engine's
 * generic binder exe+0xD3AE90 pairs them by exactly that, and exe+0xD3DF40 finds a record by (team, slot)).  The
 * defender code leaves +0x248 = 0, so a second record made by it collides with the human's slot 0: our record gets the
 * first slot index no team-mate uses, and is bound to the team-a scene player carrying that slot. */
static const uint32_t o_slot = 0x248, o_sp_slot = 0x148;
/* 0.6.4: record +0 = lobby id (AddNewPlayer: slot +0xC; the campaign finds the local human by it; the created records
 * have 0, like a lobby bot's host id).  Everything that resolves a record through the lobby (score board rows under
 * a team header, lag column ...) then lands on the enemy bot's card.  LobbyId=human copies the human's id. */
static const uint32_t o_lobby = 0;
/* 0.7: the player is added where every other player comes from - the LOBBY.  Lobby "start" runs FillBots
 * (exe+0xCA3480: for every empty config slot that the fill-with-bots options cover, AddBot(lobby, &armyTag, &teamTag)
 * exe+0xCA4160: a host card (type 2), a config player entry (AssignPlayerToSlot exe+0xC5EB50: lobby id, team, army,
 * slot index), the "Created bot hostId=%d team=%s army=%s" line; then slot+0x74 = the entry's id).  Doing the same for
 * one empty slot on the human's team gives a bot that the engine itself turns into a record (AddPlayers: number, team,
 * slot index, lobby id), a stats row, a bot brain - no hand-made record at all.  The conquest campaign still binds
 * only the local human and the "b" records to scene players, so the 0.6 bind hook stays for it; the 0.5 record
 * creation stays as the fallback when no slot is free.  Host only: FillBots itself runs on the lobby host, the host
 * card then reaches the clients like any lobby bot.
 * Config (lobby+0x98): players vector +0x730/+0x738 (entry: +8 type 1 human / 2 AI, +0xC id, +0x10 name, +0x30 team
 * Tag, +0x90 army Tag); slots vector +0x748/+0x750 (slot: +0x10 team Tag, +0x70 kind, +0x74 assigned entry id, 0 = empty). */
static int read_research(void);
static int readable(const void *p, size_t n);
static const char *ms_str(const uint8_t *s);
static const char *sym_text(const uint8_t *o);
static int sym_eq(const uint8_t *a, const uint8_t *b);
static int army_allowed(const char *army);
typedef void     (*FillFn)(uint8_t *lobby, uint8_t flag);
typedef uint8_t *(*AddBotFn)(uint8_t *lobby, const uint8_t *army_tag, const uint8_t *team_tag);
static FillFn   f_fill, orig_fill;
static AddBotFn f_addbot;
static const char *g_lobby_why;
#define FILL_LEN 15                     /* push rsi ; push r14 ; sub rsp,128h ; movzx r14d,dl  (no relative addressing) */
static const char SIG_FILL[]   = "40 56 41 56 48 81 EC 28 01 00 00 44 0F B6 F2 48 8B F1 E8";
static const char SIG_ADDBOT[] = "48 89 5C 24 08 48 89 74 24 18 55 57 41 56 48 8D AC 24 70 FE FF FF 48 81 EC";
static const uint32_t o_cfg = 0x98, o_cp_beg = 0x730, o_cp_end = 0x738, o_cs_beg = 0x748, o_cs_end = 0x750;
static const uint32_t P_TYPE = 0x08, P_ID = 0x0C, P_NAME = 0x10, P_TEAM = 0x30, P_ARMY = 0x90, S_TEAM = 0x10, S_ASSIGNED = 0x74;

static const char *find_lobby(void)
{
    f_fill = NULL; f_addbot = NULL; orig_fill = NULL;
    uint8_t *p = NULL;
    int n = pat_find(SIG_FILL, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "lobby FillBots ambiguous" : "lobby FillBots not found (no lobby code in this exe)";
    /* the offsets this code relies on must be in the function */
    if (pat_find("48 8B AB 50 07 00 00 48 8B 9B 48 07 00 00", p, 0x100, NULL) != 1) return "FillBots: slot vector offsets changed";
    if (pat_find("48 8B 8E 98 00 00 00", p, 0x100, NULL) < 1) return "FillBots: config offset changed";
    Pat ab; pat_parse(&ab, SIG_ADDBOT);
    for (uint8_t *c = p; c < p + 0x300 && !f_addbot; c++)
        if (c[0] == 0xE8) { uint8_t *t = rel32(c, 5); if (in_text(t) && pat_at(&ab, t)) f_addbot = (AddBotFn)t; }
    if (!f_addbot) return "FillBots: AddBot call not found";
    f_fill = (FillFn)p;
    return NULL;
}
static uint8_t **cvec_begin(uint8_t *cfg, uint32_t off) { return *(uint8_t ***)(cfg + off); }
static int cvec_ok(uint8_t *cfg, uint32_t off)
{
    if (!readable(cfg + off, 16)) return 0;
    uint8_t **b = cvec_begin(cfg, off), **e = cvec_begin(cfg, off + 8);
    return b && e && e >= b && (size_t)(e - b) <= 64 && readable(b, (size_t)(e - b) * 8);
}
static void hk_fill_bots(uint8_t *lobby, uint8_t flag)
{
    orig_fill(lobby, flag);
    if (!cfg_create || !cfg_lobbybot) return;
    uint8_t *cfg = readable(lobby + o_cfg, 8) ? *(uint8_t **)(lobby + o_cfg) : NULL;
    if (!cfg || !cvec_ok(cfg, o_cp_beg) || !cvec_ok(cfg, o_cs_beg)) { logf_("lobby: config not readable, no bot added"); return; }
    if (!read_research()) { logf_("lobby: no campaign research in memory (not a conquest battle) - no bot added"); return; }
    uint8_t *human = NULL; int bots_on_team = 0, humans = 0, entries = 0;
    if (cfg_log) {   /* 0.7.2: the config as FillBots left it, before any decision (a conquest quick-launch session is built
                      * from the campaign's data, not from the lobby page - its entries may differ from a lobby's) */
        int i = 0;
        for (uint8_t **it = cvec_begin(cfg, o_cp_beg); it != cvec_begin(cfg, o_cp_end); it++, i++)
            if (*it && readable(*it, 0x100)) logf_("  lobby entry[%d]: type %d id %d team %s army %s name '%s'", i, *(int32_t *)(*it + P_TYPE), *(int32_t *)(*it + P_ID),
                                                     sym_text(*it + P_TEAM), sym_text(*it + P_ARMY), ms_str(*it + P_NAME));
        i = 0;
        for (uint8_t **it = cvec_begin(cfg, o_cs_beg); it != cvec_begin(cfg, o_cs_end); it++, i++)
            if (*it && readable(*it, 0x80)) logf_("  lobby slot[%d]: team %s kind %d assigned %d", i, sym_text(*it + S_TEAM), *(int32_t *)(*it + 0x70), *(int32_t *)(*it + S_ASSIGNED));
    }
    for (uint8_t **it = cvec_begin(cfg, o_cp_beg); it != cvec_begin(cfg, o_cp_end); it++)
        if (*it && readable(*it, 0x100)) { entries++; if (*(int32_t *)(*it + P_TYPE) == 1) { humans++; if (!human) human = *it; } }
    if (!human) { logf_("lobby: no human entry (type 1) among %d entr%s, no bot added - the record is made at SetupPlayers instead", entries, entries == 1 ? "y" : "ies"); return; }
    for (uint8_t **it = cvec_begin(cfg, o_cp_beg); it != cvec_begin(cfg, o_cp_end); it++)
        if (*it && readable(*it, 0x100) && *(int32_t *)(*it + P_TYPE) == 2 && sym_eq(*it + P_TEAM, human + P_TEAM)) bots_on_team++;
    if (bots_on_team) { logf_("lobby: %d bot(s) already on the human's team, no bot added", bots_on_team); return; }
    if (!army_allowed(sym_text(human + P_ARMY))) { logf_("lobby: human army '%s' not in PlayerArmies=%s, no bot added", sym_text(human + P_ARMY), cfg_armies); return; }
    /* an empty slot on the human's team, preferably of the same kind (+0x70) as the slot the human sits in */
    int kind_h = -1;
    for (uint8_t **it = cvec_begin(cfg, o_cs_beg); it != cvec_begin(cfg, o_cs_end); it++)
        if (*it && readable(*it, 0x80) && *(int32_t *)(*it + S_ASSIGNED) == *(int32_t *)(human + P_ID)) kind_h = *(int32_t *)(*it + 0x70);
    uint8_t *slot = NULL, *any = NULL;
    for (uint8_t **it = cvec_begin(cfg, o_cs_beg); it != cvec_begin(cfg, o_cs_end) && !slot; it++)
        if (*it && readable(*it, 0x80) && *(int32_t *)(*it + S_ASSIGNED) == 0 && sym_eq(*it + S_TEAM, human + P_TEAM)) {
            if (!any) any = *it;
            if (*(int32_t *)(*it + 0x70) == kind_h) slot = *it;
        }
    if (!slot) slot = any;
    if (!slot) { logf_("lobby: no empty slot on the human's team (%d human(s)) - the record will be made at SetupPlayers instead", humans); return; }
    uint8_t *entry = f_addbot(lobby, human + P_ARMY, slot + S_TEAM);
    if (!entry || !readable(entry, 0x100)) { logf_("lobby: AddBot returned nothing"); return; }
    *(int32_t *)(slot + S_ASSIGNED) = *(int32_t *)(entry + P_ID);
    logf_("lobby: bot added on the human's team: entry id %d team %s army %s name '%s' (slot assigned %d)", *(int32_t *)(entry + P_ID),
          sym_text(entry + P_TEAM), sym_text(entry + P_ARMY), ms_str(entry + P_NAME), *(int32_t *)(slot + S_ASSIGNED));
}
static const char *g_mate_why;

static const char SIG_ADDDEF[] =
    "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B CB 48 89 83 ?? ?? ?? ?? 48 83 C4 20 5B E9";
static const char SIG_BUDGET[] = "4C 8B DC 57 41 56 48 81 EC ?? ?? ?? ?? 80 BA ?? ?? 00 00 00";
static const char SIG_SETUP[]  = "40 57 41 54 41 56 41 57 48 83 EC 68 48 8B 81 ?? ?? ?? ??";

static const char *find_mate(void)
{
    f_adddef = NULL; f_createdef = NULL; f_setupdipl = NULL; f_budget = NULL; g_nslot54 = g_nslot16 = 0;
    if (!g_rdata.p) get_more_sections();
    uint8_t *p = NULL;
    int n = pat_find(SIG_ADDDEF, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "campaign SetupPlayers override ambiguous" : "campaign SetupPlayers override not found";
    uint8_t *cd = rel32(p + 9, 5), *sd = rel32(p + 29, 5);
    if (!in_text(cd) || !in_text(sd)) return "SetupPlayers: targets out of .text";
    Pat su; pat_parse(&su, SIG_SETUP);
    if (!pat_at(&su, sd)) return "eGame::SetupDiplomacy entry not recognised";
    o_def = *(uint32_t *)(p + 20);
    o_players = *(uint32_t *)(sd + 15);
    if (o_def < 0x100 || o_def > 0x2000 || o_players < 0x40 || o_players > 0x1000) return "SetupPlayers: offsets out of range";
    /* the vtable slots: every qword in .rdata holding the override's address */
    /* (an image mapped from the file, as in the offline test, still holds the unrelocated addresses: preferred base) */
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    uintptr_t want = (uintptr_t)p, want_pref = (uintptr_t)p - (uintptr_t)g_base + (uintptr_t)nt->OptionalHeader.ImageBase;
    for (size_t i = 0; i + 8 <= g_rdata.n && g_nslot54 < 4; i += 8) {
        uintptr_t v = *(uintptr_t *)(g_rdata.p + i);
        if (v == want || v == want_pref) g_slot54[g_nslot54++] = (void **)(g_rdata.p + i);
    }
    uintptr_t delta = (uintptr_t)g_base - (uintptr_t)nt->OptionalHeader.ImageBase;   /* 0 in the running game */
    if (g_nslot54 < 1) return "SetupPlayers override not in any vtable";
    /* slot 16 of the same vtables (slot 54 - 38 entries): the bot budget override */
    Pat bu; pat_parse(&bu, SIG_BUDGET);
    for (int i = 0; i < g_nslot54; i++) {
        void **s16 = g_slot54[i] - 38;
        uint8_t *fn = (uint8_t *)*s16;
        if (!in_text(fn)) fn += delta;                     /* unrelocated image */
        if (!in_sec(&g_rdata, s16) || !in_text(fn) || !pat_at(&bu, fn)) { g_nslot16 = 0; break; }
        if (i && *s16 != *g_slot16[0]) { g_nslot16 = 0; break; }
        if (!i) f_budget = (BudgetFn)fn;
        g_slot16[g_nslot16++] = s16;
    }
    {   /* lea rcx,[r12+28h] ; lea rdx,[rbp-39h] ; call <assign>  inside CreateDefenderPlayer */
        uint8_t *q = NULL;
        if (pat_find("49 8D 4C 24 28 48 8D 55 ?? E8", cd, 0x400, &q) != 1) return "team assign call not found in CreateDefenderPlayer";
        uint8_t *as = rel32(q + 9, 5);
        Pat ap; pat_parse(&ap, "48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 48 3B CA");
        if (!in_text(as) || !pat_at(&ap, as)) return "interned string assign not recognised";
        f_symassign = (SymAssignFn)as;
    }
    {   /* slot 57 = slot 54 + 3 in the same vtables */
        g_nslot57 = 0; f_bind57 = NULL; f_bind = NULL; g_scene_begin = NULL; g_sym_a = g_sym_b = NULL;
        Pat b57; pat_parse(&b57, "48 8B C4 55 56 48 8B EC 48 83 EC 68 FF 81");
        for (int i = 0; i < g_nslot54; i++) {
            void **s57 = g_slot54[i] + 3;
            uint8_t *fn = (uint8_t *)*s57;
            if (!in_text(fn)) fn += delta;
            if (!in_sec(&g_rdata, s57) || !in_text(fn) || !pat_at(&b57, fn)) return "campaign BindPlayers (slot 57) not recognised";
            if (i && *s57 != *g_slot57[0]) return "BindPlayers differs between the campaign vtables";
            g_slot57[g_nslot57++] = s57;
            if (!i) f_bind57 = (Slot57Fn)fn;
        }
        uint8_t *fn = (uint8_t *)f_bind57, *q = NULL;
        if (pat_find("48 8B 1D ?? ?? ?? ??", fn, 0x100, &q) < 1) return "BindPlayers: scene player list not found";
        g_scene_begin = (uint8_t **)rel32(q, 7);
        if (pat_find("4C 8D 2D ?? ?? ?? ??", fn, 0x40, &q) < 1) return "BindPlayers: team a string not found";
        g_sym_a = rel32(q, 7);
        if (pat_find("48 8D 3D ?? ?? ?? ??", fn, 0x40, &q) < 1) return "BindPlayers: team b string not found";
        g_sym_b = rel32(q, 7);
        Pat bp; pat_parse(&bp, "40 53 56 48 83 EC 38 48 8B F1");
        for (uint8_t *c = fn; c < fn + 0x400 && !f_bind; c++)
            if (c[0] == 0xE8) { uint8_t *t = rel32(c, 5); if (in_text(t) && pat_at(&bp, t)) f_bind = (BindFn)t; }
        if (!f_bind) return "BindPlayers: Bind(record, scene player) call not found";
        if (!in_sec(&g_data, (uint8_t *)g_scene_begin) || !in_sec(&g_data, g_sym_a) || !in_sec(&g_data, g_sym_b)) return "BindPlayers: globals out of .data";
    }
    f_adddef = p; f_createdef = (CreateDefFn)cd; f_setupdipl = (SetupFn)sd;
    if (!g_nslot16) f_budget = NULL;
    return NULL;
}

/* MSVC std::string: buffer (or pointer when cap > 15) +0, size +0x10, cap +0x18.  Every read is checked: a record that
 * is not what the code reading promised must give a log line, not a crash. */
#ifndef HS_TEST
static int readable(const void *p, size_t n)
{
    MEMORY_BASIC_INFORMATION mi;
    if (!p || VirtualQuery(p, &mi, sizeof mi) != sizeof mi || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (const uint8_t *)p + n <= (const uint8_t *)mi.BaseAddress + mi.RegionSize;
}
#else
static int readable(const void *p, size_t n) { (void)n; return p != NULL; }
static int tl_research = 1;
#endif
static const char *ms_str(const uint8_t *s)
{
    if (!readable(s, 0x20)) return "<unreadable>";
    size_t cap = *(const size_t *)(s + 0x18), len = *(const size_t *)(s + 0x10);
    if (cap < 15 || len > cap || cap > 0x100000) return "<not a string>";
    if (cap == 15) return (const char *)s;
    const char *h = *(const char *const *)s;
    return readable(h, len + 1) ? h : "<bad heap string>";
}
static int rec_ok(const uint8_t *r) { return readable(r, 0x268); }
static const char *sym_text(const uint8_t *o) { return ms_str(o + 0x40); }
static uint64_t    sym_id(const uint8_t *o)   { return readable(o, 8) ? *(const uint64_t *)o : 0; }
static int         sym_eq(const uint8_t *a, const uint8_t *b) { return sym_id(a) == sym_id(b); }
/* team-a scene slots the map offers (0 = list not readable yet) */
static int scene_slots_of(const uint8_t *team_sym)
{
    if (!g_scene_begin || !team_sym) return 0;
    uint8_t **b = (uint8_t **)g_scene_begin[0], **e = (uint8_t **)g_scene_begin[1];
    if (!b || !e || e < b || (size_t)(e - b) > 64 || !readable(b, (size_t)(e - b) * 8)) return 0;
    int n = 0;
    for (uint8_t **it = b; it != e; it++) if (*it && readable(*it, 0x100) && sym_eq(*it + o_sp_team, team_sym)) n++;
    return n;
}
static void rec_set(uint8_t *s, const char *v)         /* inline only; a heap buffer is left behind (a few bytes, once per battle) */
{
    size_t n = strlen(v); if (n > 15) n = 15;
    memcpy(s, v, n); s[n] = 0; *(size_t *)(s + 0x10) = n; *(size_t *)(s + 0x18) = 15;
}
static uint8_t **players_begin(uint8_t *game) { return *(uint8_t ***)(game + o_players); }
static uint8_t **players_end(uint8_t *game)   { return *(uint8_t ***)(game + o_players + 8); }
static int army_allowed(const char *army)
{
    if (!strcmp(cfg_armies, "*") || !cfg_armies[0]) return 1;
    size_t n = strlen(army); const char *c = cfg_armies;
    while (*c) { while (*c == ' ' || *c == ',') c++; if (!strncmp(c, army, n) && (c[n] == 0 || c[n] == ',' || c[n] == ' ')) return 1; while (*c && *c != ',') c++; }
    return 0;
}
static int humans_of(uint8_t *game)
{
    int n = 0;
    if (!game || !readable(game + o_players, 16)) return 0;
    for (uint8_t **rp = players_begin(game); rp != players_end(game); rp++) if (*rp && rec_ok(*rp) && !(*rp)[o_bot]) n++;
    return n;
}
/* the human (first non-bot record) and the first bot on its team */
static uint8_t *find_human(uint8_t *game, uint8_t **mate)
{
    uint8_t *human = NULL; if (mate) *mate = NULL;
    if (!game) return NULL;
    uint8_t **b = players_begin(game), **e = players_end(game);
    if (!readable(game + o_players, 16) || !b || !e || e < b || (size_t)(e - b) > 64 || !readable(b, (size_t)(e - b) * 8)) {
        logf_("players: vector at game+0x%X unreadable (begin %p end %p)", o_players, (void *)b, (void *)e); return NULL;
    }
    for (uint8_t **it = b; it != e; it++) if (*it && rec_ok(*it) && !(*it)[o_bot]) { human = *it; break; }
    if (human && mate)
        for (uint8_t **it = b; it != e; it++)
            if (*it && rec_ok(*it) && (*it)[o_bot] && sym_eq(*it + o_team, human + o_team)) { *mate = *it; break; }
    return human;
}
static void *hk_setup_players(uint8_t *game)
{
    g_game = game; g_swarm = NULL;
    logf_("players: SetupPlayers on game %p", (void *)game);
    if (cfg_log && readable(game + o_players, 16)) {
        int i = 0;
        for (uint8_t **it = players_begin(game); it != players_end(game) && i < 64; it++, i++)
            if (*it && rec_ok(*it)) logf_("  before[%d]: number %u bot %u team %s slot %u lobby id %u army '%s' name '%s'", i, (*it)[o_num], (*it)[o_bot],
                           sym_text(*it + o_team), *(uint32_t *)(*it + o_slot), *(uint32_t *)(*it + o_lobby), sym_text(*it + o_army), ms_str(*it + o_name));
            else logf_("  before[%d]: %p unreadable", i, (void *)*it);
    }
    uint8_t *def = f_createdef(game);
    *(uint8_t **)(game + o_def) = def;
    logf_("players: defender record %p%s", (void *)def, def && rec_ok(def) ? "" : " (unreadable!)");
    uint8_t *mate = NULL, *human = find_human(game, &mate);
    logf_("players: human %p mate %p", (void *)human, (void *)mate);
    if (!cfg_create) logf_("players: CreatePlayer=0, no team-mate added");
    else if (!human) logf_("players: no human record, no team-mate added");
    else if (mate && mate == def) logf_("players: '%s' (number %u, team %s) is already on the human's team (defence) - nothing added",
                         ms_str(mate + o_name), mate[o_num], sym_text(mate + o_team));
    else if (mate) {   /* the lobby bot of 0.7 (or any other bot on the human's team): it is the swarm player */
        if (cfg_swarm_name[0]) rec_set(mate + o_name, cfg_swarm_name);
        g_swarm = mate;
        logf_("players: '%s' (number %u, team %s slot %u, army %s, lobby id %u) is on the human's team from the lobby - it is the swarm player, nothing created",
              ms_str(mate + o_name), mate[o_num], sym_text(mate + o_team), *(uint32_t *)(mate + o_slot), sym_text(mate + o_army), *(uint32_t *)(mate + o_lobby));
    }
    else if (!army_allowed(sym_text(human + o_army))) logf_("players: human army '%s' not in PlayerArmies=%s - nothing added", sym_text(human + o_army), cfg_armies);
    else if (scene_slots_of(human + o_team) && scene_slots_of(human + o_team) <= humans_of(game))
        logf_("players: the map has %d scene slot(s) on the human's team for %d human(s) - no room for a team-mate, nothing added",
              scene_slots_of(human + o_team), humans_of(game));
    else {
        uint8_t *rec = f_createdef(game);                /* a second "Defender AI", relabelled as the human's team-mate */
        if (rec) {
            rec_set(rec + o_name, cfg_swarm_name);
            f_symassign(rec + o_team, human + o_team);
            f_symassign(rec + o_army, human + o_army);
            {   /* slot index: the first one no record of this team uses */
                uint32_t used = 0;
                for (uint8_t **rp = players_begin(game); rp != players_end(game); rp++)
                    if (*rp && *rp != rec && rec_ok(*rp) && sym_eq(*rp + o_team, rec + o_team) && *(uint32_t *)(*rp + o_slot) < 32) used |= 1u << *(uint32_t *)(*rp + o_slot);
                uint32_t sl = 1; while (sl < 32 && (used & (1u << sl))) sl++;   /* slots are 1-based; 0 = none (the defender) */
                *(uint32_t *)(rec + o_slot) = sl;
            }
            if (cfg_lobbyid) *(uint32_t *)(rec + o_lobby) = *(uint32_t *)(human + o_lobby);
            g_swarm = rec;
            logf_("players: team-mate '%s' added: player number %u, team %s slot %u, army %s, bot %u, lobby id %u (defender '%s' is number %u, team %s slot %u; human slot %u lobby id %u)",
                  ms_str(rec + o_name), rec[o_num], sym_text(rec + o_team), *(uint32_t *)(rec + o_slot), sym_text(rec + o_army), rec[o_bot], *(uint32_t *)(rec + o_lobby),
                  ms_str(def + o_name), def[o_num], sym_text(def + o_team), *(uint32_t *)(def + o_slot), *(uint32_t *)(human + o_slot), *(uint32_t *)(human + o_lobby));
        }
    }
    if (cfg_log) {
        int i = 0;
        for (uint8_t **it = players_begin(game); it != players_end(game) && i < 64; it++, i++)
            if (*it && rec_ok(*it)) logf_("  player[%d]: number %u bot %u team %s slot %u lobby id %u army '%s' name '%s'", i, (*it)[o_num], (*it)[o_bot],
                           sym_text(*it + o_team), *(uint32_t *)(*it + o_slot), *(uint32_t *)(*it + o_lobby), sym_text(*it + o_army), ms_str(*it + o_name));
            else logf_("  player[%d]: %p unreadable", i, (void *)*it);
    }
    return f_setupdipl(game);
}
static void hk_budget(uint8_t *game, uint8_t *rec, void *r8, void *r9)
{
    if (rec && rec == g_swarm && !cfg_budget) { logf_("budget: skipped for the team-mate player (PlayerBudget=0)"); return; }
    f_budget(game, rec, r8, r9);
}
/* the swarm owner for hfs_owner$: Owner=N fixed, else the first bot on the human's team (defence: Defender AI; attack: ours) */
static int owner_number(uint8_t *game)
{
    if (cfg_owner > 0) return cfg_owner;
    if (!o_players || !game) return 2;                             /* the record layout was not found: the triggers' default */
    uint8_t *mate = NULL, *human = find_human(game, &mate);
    if (cfg_owner == -2) return human ? (int)human[o_num] : 2;   /* 0.8: the human himself (fog of war: tag no_select_visor) */
    return mate ? (int)mate[o_num] : 2;
}
/* a scene player's number lives in its player entity: [sp+0x18] -> entity, byte +0xDA8 (exe+0x7B5580 SetNumber) */
static int sp_number(const uint8_t *sp)
{
    if (!readable(sp, 0x20)) return -1;
    const uint8_t *ent = *(const uint8_t *const *)(sp + 0x18);
    if (!ent || !readable(ent, 0xDB0) || !(ent[0x30] & 2)) return -1;
    return ent[0xDA8];
}
static const uint8_t *rec_bound_to(uint8_t *game, const uint8_t *sp)
{
    for (uint8_t **rp = players_begin(game); rp != players_end(game); rp++)
        if (*rp && rec_ok(*rp) && *(const uint8_t **)(*rp + o_bound) == sp) return *rp;
    return NULL;
}
static void log_scene_players(uint8_t *game, const char *when)
{
    if (!cfg_log || !g_scene_begin) return;
    uint8_t **b = (uint8_t **)g_scene_begin[0], **e = (uint8_t **)g_scene_begin[1];
    if (!b || !e || e < b || (size_t)(e - b) > 64 || !readable(b, (size_t)(e - b) * 8)) return;
    int i = 0;
    for (uint8_t **it = b; it != e; it++, i++) {
        uint8_t *sp = *it;
        if (!sp || !readable(sp, 0x100)) { logf_("  scene[%d] %s: unreadable", i, when); continue; }
        const uint8_t *rec = rec_bound_to(game, sp);
        logf_("  scene[%d] %s: team %s slot %u round %u number %d%s%s", i, when, sym_text(sp + o_sp_team), *(uint32_t *)(sp + o_sp_slot),
              *(uint32_t *)(sp + o_sp_slot + 4), sp_number(sp), rec ? " <- record " : "", rec ? ms_str(rec + o_name) : "");
    }
}
static void *hk_bind_players(uint8_t *game)
{
    void *r = f_bind57(game);
    if (!g_scene_begin) return r;
    log_scene_players(game, "after engine bind");
    if (!g_swarm) return r;
    if (*(uint8_t **)(g_swarm + o_bound)) { logf_("bind: team-mate already bound to scene player %p", *(void **)(g_swarm + o_bound)); return r; }
    uint8_t **b = (uint8_t **)g_scene_begin[0], **e = (uint8_t **)g_scene_begin[1];
    if (!b || !e || e < b || (size_t)(e - b) > 64 || !readable(b, (size_t)(e - b) * 8)) { logf_("bind: scene player list unreadable"); return r; }
    /* the LAST free team-a scene player: the engine hands humans the first ones (random among them for the local one, and
       a second human in co-op is bound later), so the far end is the slot least likely to be wanted by anyone else */
    uint8_t *pick = NULL, *same_slot = NULL; int n_a = 0, n_bound = 0, humans = 0;
    uint32_t want = *(uint32_t *)(g_swarm + o_slot);
    for (uint8_t **rp = players_begin(game); rp != players_end(game); rp++) if (*rp && rec_ok(*rp) && !(*rp)[o_bot]) humans++;
    for (uint8_t **it = b; it != e; it++) {
        uint8_t *sp = *it;
        if (!sp || !readable(sp, 0x100) || !sym_eq(sp + o_sp_team, g_sym_a)) continue;
        n_a++;
        if (rec_bound_to(game, sp)) { n_bound++; continue; }
        pick = sp;
        if (*(uint32_t *)(sp + o_sp_slot) == want) same_slot = sp;
    }
    if (same_slot) pick = same_slot;             /* the scene player that carries our slot index, as the generic binder would */
    int free_slots = n_a - n_bound;
    if (!pick || free_slots < humans) {   /* keep one free slot per human still to be bound */
        logf_("bind: no team-a scene player to spare (%d on team a, %d bound, %d human(s)) - team-mate stays unbound", n_a, n_bound, humans);
        return r;
    }
    f_bind(g_swarm, pick, 0);
    logf_("bind: team-mate '%s' (number %u, slot %u) -> scene player %p (team %s slot %u%s, now number %d; %d team-a slots, %d were bound, %d human(s))",
          ms_str(g_swarm + o_name), g_swarm[o_num], want, (void *)pick, sym_text(pick + o_sp_team), *(uint32_t *)(pick + o_sp_slot),
          same_slot ? " = ours" : " (no slot match, last free)", sp_number(pick), n_a, n_bound, humans);
    return r;
}
static int site_write(uint8_t *at, const void *bytes, size_t n);
static const char *patch_vtables(void)
{
    static void *h57 = (void *)hk_bind_players;
    for (int i = 0; i < g_nslot57; i++) if (!site_write((uint8_t *)g_slot57[i], &h57, 8)) return "campaign vtable (bind) not writable";
    static void *h54 = (void *)hk_setup_players, *h16 = (void *)hk_budget;
    for (int i = 0; i < g_nslot54; i++) if (!site_write((uint8_t *)g_slot54[i], &h54, 8)) return "campaign vtable not writable";
    if (!cfg_budget) for (int i = 0; i < g_nslot16; i++) if (!site_write((uint8_t *)g_slot16[i], &h16, 8)) return "campaign vtable (budget) not writable";
    return NULL;
}

static int printable(const uint8_t *p, size_t n)
{
    size_t k = 0;
    while (k < n && p[k] >= 0x20 && p[k] < 0x7F) k++;
    return (int)k;
}
/* one block per existing player number: the bot byte, every readable text of 3+ chars inside the object (names, army,
 * team), and the first 0x240 bytes as hex, so the team field can be told apart offline by comparing the players */
static void probe_players(void)
{
    if (!f_getplayer || !g_gameslot || !*g_gameslot) { logf_("  probe: no player table (%s)", f_getplayer ? "no game" : "finder off"); return; }
    void *game = *g_gameslot;
    for (uint8_t n = 0; n < 18; n++) {
        uint8_t *pl = (uint8_t *)f_getplayer(game, &n);
        if (!pl) continue;
        char hex[0x240 * 2 + 1], txt[512]; size_t ht = 0, tt = 0;
        for (size_t i = 0; i < 0x240; i++) ht += (size_t)snprintf(hex + ht, sizeof hex - ht, "%02X", pl[i]);
        for (size_t i = 0; i < 0x240 && tt < sizeof txt - 40;) {
            int k = printable(pl + i, 0x240 - i);
            if (k >= 3) { tt += (size_t)snprintf(txt + tt, sizeof txt - tt, " +%zX:\"%.*s\"", i, k > 32 ? 32 : k, (const char *)pl + i); i += (size_t)k; }
            else i++;
        }
        /* MsString members: an inline or heap std::string whose size/cap pair looks right */
        for (size_t i = 8; i + 32 <= 0x240 && tt < sizeof txt - 48; i += 8) {
            const MsString *ms = (const MsString *)(pl + i);
            if (ms->size >= 1 && ms->size <= 40 && ms->cap > 15 && ms->cap < 0x100 && ms->cap >= ms->size && ms->u.ptr && printable((const uint8_t *)ms->u.ptr, ms->size) == (int)ms->size)
                tt += (size_t)snprintf(txt + tt, sizeof txt - tt, " +%zX:str\"%.*s\"", i, (int)ms->size, ms->u.ptr);
        }
        logf_("  player %u: object %p | number byte +4 = %u | bot byte +0x%X = %u | texts:%s", n, (void *)pl, pl[4], o_bot, pl[o_bot], tt ? txt : " none");
        logf_("    hex %s", hex);
    }
}

static const char *find_all(uint8_t *base)
{
    uint8_t *p = NULL, *q = NULL, *men = NULL;
    f_men = NULL; f_getvar = NULL; f_setvar = NULL; f_research = NULL;
    if (!get_sections(base)) return "no .text section";
    int n = pat_find(SIG_MEN_HEAD, g_text.p, g_text.n, &men);
    if (n != 1) return n ? "men pool builder ambiguous" : "men pool builder not found (no conquest code in this exe, or its entry is already patched)";
    if ((size_t)(g_text.p + g_text.n - men) < 0x1000) return "men pool builder too close to the end of .text";
    if (pat_find(SIG_GETVAR, g_text.p, g_text.n, &p) != 1) return "mission var getter not found";
    if (pat_find(SIG_SETVAR, g_text.p, g_text.n, &q) != 1) return "mission var setter not found";
    const char *err = find_research();
    if (err) return err;
    f_men = (MenFn)men; f_getvar = (GetVarFn)p; f_setvar = (SetVarFn)q;
    g_probe_why = find_players();
    g_mate_why = find_mate();
    g_lobby_why = find_lobby();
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
static int  var_get(const char *name) { MsString s; ms_set(&s, name); return f_getvar(NULL, &s); }
static void var_set(const char *name, int v) { MsString s; ms_set(&s, name); f_setvar(NULL, &s, v); }

/* ---------------------------------------------------------------- the level */
#define MAX_RES 4096
static int g_unlocked[MAX_LEVEL], g_present[MAX_LEVEL];

/* walks the research map; returns the number of entries read (0 = no research object or an empty map) */
static int read_research(void)
{
#ifdef HS_TEST
    if (!f_research) return tl_research;
#endif
    for (int i = 0; i < MAX_LEVEL; i++) g_unlocked[i] = g_present[i] = 0;
    uint8_t *res = f_research ? f_research() : NULL;
    const uint8_t *head = res ? *(uint8_t *const *)(res + R_HEAD) : NULL;
    if (!head) return 0;
    const uint8_t *stack[128], *root = *(uint8_t *const *)(head + 8);
    int sp = 0, seen = 0, read = 0;
    if (root && !root[0x19]) stack[sp++] = root;
    while (sp && read < MAX_RES && seen < 4 * MAX_RES) {
        const uint8_t *nd = stack[--sp]; seen++;
        const MsString *k = (const MsString *)(nd + RN_KEY);
        if (ms_ok(k)) {
            read++;
            for (int i = 0; i < cfg_nlevel; i++)
                if (k->size == strlen(cfg_node[i]) && !memcmp(ms_cstr(k), cfg_node[i], k->size)) {
                    g_present[i] = 1;
                    g_unlocked[i] = nd[RN_UNLOCK] != 0;
                }
        }
        const uint8_t *l = *(uint8_t *const *)nd, *r = *(uint8_t *const *)(nd + 0x10);
        if (l && !l[0x19] && sp < 126) stack[sp++] = l;
        if (r && !r[0x19] && sp < 126) stack[sp++] = r;
    }
    return read;
}
/* count: unlocked in a row from the first entry; highest: the highest unlocked entry */
static int level_of(void)
{
    int lvl = 0;
    for (int i = 0; i < cfg_nlevel; i++) {
        int unl = g_unlocked[i] || (i == 0 && cfg_first_free && g_present[0]);
        if (unl) lvl = i + 1;
        else if (!cfg_highest) break;
    }
    return lvl;
}
static int cp_of(int lvl) { return lvl > 0 && lvl <= cfg_nlevel ? cfg_cp[lvl - 1] : 0; }

static int g_battles;
static void *hk_men(uint8_t *game, uint8_t *out, uint8_t *tag)
{
    void *r = orig_men(game, out, tag);
    if (!cfg_enabled) return r;
    g_battles++;
    int read = read_research();
    int lvl = level_of(), cp = cp_of(lvl);
    var_set(cfg_var, lvl);
    if (cfg_cpvar[0]) var_set(cfg_cpvar, cp);
    if (!g_game && game && readable(game, 0x480)) g_game = game;   /* 0.8: the builder's first argument is the eGame (players +0x160, defender +0x460) */
    int owner = cfg_owner != -1 ? owner_number(g_game ? g_game : (g_gameslot ? (uint8_t *)*g_gameslot : NULL)) : 0;
    if (cfg_ownervar[0] && owner > 0) var_set(cfg_ownervar, owner);
    if (g_swarm && g_battles <= 2) {
        const uint8_t *sp = *(const uint8_t **)(g_swarm + o_bound);
        if (!sp) logf_("  team-mate record is not bound to a scene player (units given to it will land on a map default slot)");
        else if (sp_number(sp) != g_swarm[o_num]) logf_("  WARNING: the team-mate's scene player now carries number %d, record is %u (slot taken by a later bind?)", sp_number(sp), g_swarm[o_num]);
        if (g_battles == 1) log_scene_players(g_game, "at deploy");
    }
    if (cfg_log) {
        char nodes[MAX_LEVEL * 64]; size_t n = 0;
        for (int i = 0; i < cfg_nlevel; i++)
            n += (size_t)snprintf(nodes + n, sizeof nodes - n, "%s%s %s", i ? ", " : "", cfg_node[i],
                                  !g_present[i] ? "absent" : g_unlocked[i] ? "unlocked" : "locked");
        logf_("builder call %d: research entries read: %d | %s -> level %d (cp %d) -> %s=%d%s%s=%d (read back %d)",
              g_battles, read, nodes, lvl, cp, cfg_var, lvl, cfg_cpvar[0] ? " " : "", cfg_cpvar[0] ? cfg_cpvar : "",
              cfg_cpvar[0] ? cp : 0, var_get(cfg_var));
        if (cfg_ownervar[0] && owner > 0) logf_("  swarm owner: %s=%d (%s)", cfg_ownervar, owner, cfg_owner > 0 ? "ini Owner" : cfg_owner == -2 ? "the human player himself" : g_swarm ? "the swarm player" : "first bot on the human's team");
        if (cfg_probe && g_battles <= 6) probe_players();
    }
    return r;
}

/* ---------------------------------------------------------------- install */
#ifndef HS_TEST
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
static int page_exec(void *page) { DWORD old; return VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old) != 0; }
static int site_write(uint8_t *at, const void *bytes, size_t n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return 1;
}
#else
static uint8_t *t_page;                 /* the offline test maps the exe with a spare page after the image */
static uint8_t *alloc_near(uint8_t *lo, uint8_t *hi) { (void)lo; (void)hi; return t_page; }
static int page_exec(void *page) { (void)page; return 1; }
static int site_write(uint8_t *at, const void *bytes, size_t n) { memcpy(at, bytes, n); return 1; }
#endif

/* entry hook: the builder's first 14 bytes become  jmp [rip+0] ; dq hk_men  and live on in a trampoline that
 * ends with  jmp [rip+0] ; dq builder+14.  No relative addressing in those 14 bytes, so they move as they are. */
static const char *patch_site(void)
{
    uint8_t *men = (uint8_t *)f_men;
    Pat head; pat_parse(&head, SIG_MEN_HEAD);
    if (!pat_at(&head, men)) return "men pool builder entry changed (patched by another dll?)";
    uint8_t *page = alloc_near(men, men);
    if (!page) return "no memory near the exe";
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };               /* jmp [rip+0] */
    void *back = men + HOOK_LEN, *hook = (void *)hk_men;
    memcpy(page, men, HOOK_LEN);                                            /* trampoline: the 6 moved instructions */
    memcpy(page + HOOK_LEN, jmp, 6); memcpy(page + HOOK_LEN + 6, &back, 8); /* ... then back into the builder */
    uint8_t patch[HOOK_LEN];
    memcpy(patch, jmp, 6); memcpy(patch + 6, &hook, 8);                     /* the new entry */
    if (!page_exec(page)) return "trampoline page not executable";
    orig_men = (MenFn)page;
    if (!site_write(men, patch, HOOK_LEN)) { orig_men = NULL; return "builder entry not writable"; }
    return NULL;
}
/* the same for the lobby's FillBots (0.7): its first 15 bytes move to a trampoline at +0x80 of a page of their own */
static const char *patch_fill(void)
{
    if (!f_fill) return g_lobby_why ? g_lobby_why : "FillBots not found";
    uint8_t *fn = (uint8_t *)f_fill;
    Pat head; pat_parse(&head, SIG_FILL);
    if (!pat_at(&head, fn)) return "FillBots entry changed (patched by another dll?)";
    uint8_t *page = alloc_near(fn, fn);
    if (!page) return "no memory for the FillBots trampoline";
    page += 0x80;                                                              /* the offline test shares one page */
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };
    void *back = fn + FILL_LEN, *hook = (void *)hk_fill_bots;
    memcpy(page, fn, FILL_LEN);
    memcpy(page + FILL_LEN, jmp, 6); memcpy(page + FILL_LEN + 6, &back, 8);
    uint8_t patch[FILL_LEN]; memset(patch, 0x90, sizeof patch);
    memcpy(patch, jmp, 6); memcpy(patch + 6, &hook, 8);                        /* 14 bytes + 1 nop */
    if (!page_exec(page - 0x80)) return "FillBots trampoline page not executable";
    orig_fill = (FillFn)page;
    if (!site_write(fn, patch, FILL_LEN)) { orig_fill = NULL; return "FillBots entry not writable"; }
    return NULL;
}

#ifndef HS_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM HiveSwarm %s] NOT installed: %s", HS_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM HiveSwarm %s] Enabled=0: not installed", HS_VERSION); return; }
    if ((err = patch_site())) { logf_("[GEM HiveSwarm %s] NOT installed: %s", HS_VERSION, err); return; }
    if (!g_mate_why && !cfg_create) g_mate_why = "CreatePlayer=0: the campaign vtables are left alone, the swarm is the human's own";
    if (!g_mate_why && (err = patch_vtables())) g_mate_why = err;
    if (!g_lobby_why && cfg_create && cfg_lobbybot && (err = patch_fill())) g_lobby_why = err;
    char nodes[MAX_LEVEL * 56]; size_t n = 0;
    for (int i = 0; i < cfg_nlevel; i++) n += (size_t)snprintf(nodes + n, sizeof nodes - n, "%s%s:%d", i ? "," : "", cfg_node[i], cfg_cp[i]);
    logf_("[GEM HiveSwarm %s] installed | men pool builder exe+0x%llX hooked at its entry (trampoline %p) | "
          "GetVar exe+0x%llX SetVar exe+0x%llX | research getter exe+0x%llX | Var=%s CpVar=%s Mode=%s FirstIsFree=%d Log=%d | levels %s",
          HS_VERSION, OFF(f_men), (void *)orig_men, OFF(f_getvar), OFF(f_setvar), OFF(f_research),
          cfg_var, cfg_cpvar[0] ? cfg_cpvar : "none", cfg_highest ? "highest" : "count", cfg_first_free, cfg_log, nodes);
    if (cfg_probe) logf_("[GEM HiveSwarm %s] player probe: %s", HS_VERSION, g_probe_why ? g_probe_why : "on (GetPlayerByNumber found, logged at the first 6 builder calls)");
    if (g_lobby_why) logf_("[GEM HiveSwarm %s] lobby bot: OFF (%s)%s", HS_VERSION, g_lobby_why, cfg_create && !cfg_lobbybot ? " (LobbyBot=0)" : "");
    else logf_("[GEM HiveSwarm %s] lobby bot: on | FillBots exe+0x%llX hooked at its entry | AddBot exe+0x%llX", HS_VERSION, OFF(f_fill), OFF(f_addbot));
    if (g_mate_why) logf_("[GEM HiveSwarm %s] team-mate player: OFF (%s)", HS_VERSION, g_mate_why);
    else logf_("[GEM HiveSwarm %s] team-mate player: on | SetupPlayers override exe+0x%llX in %d vtable slot(s) -> hooked | CreateDefenderPlayer exe+0x%llX "
               "SetupDiplomacy exe+0x%llX string assign exe+0x%llX BindPlayers exe+0x%llX Bind exe+0x%llX | defender ptr +0x%X players +0x%X | budget override %s | CreatePlayer=%d PlayerBudget=%d PlayerName=%s PlayerArmies=%s Owner=%s",
               HS_VERSION, OFF(f_adddef), g_nslot54, OFF(f_createdef), OFF(f_setupdipl), OFF(f_symassign), OFF(f_bind57), OFF(f_bind), o_def, o_players,
               f_budget ? "hooked" : "not found (budget not skipped)", cfg_create, cfg_budget, cfg_swarm_name, cfg_armies,
               cfg_owner > 0 ? "fixed" : cfg_owner == -2 ? "human" : cfg_owner ? "none" : "auto");
    logf_("[GEM HiveSwarm %s] swarm owner: Owner=%s -> %s=%s", HS_VERSION, cfg_owner > 0 ? "N" : cfg_owner == -2 ? "human" : cfg_owner ? "none" : "auto", cfg_ownervar,
          cfg_owner == -1 ? "not written" : cfg_owner == -2 ? "the local human's player number (the packs are his own units: not selectable, tag no_select_visor keeps their fog reveal)" : cfg_owner ? "fixed" : "the first bot on the human's team");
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
/* hs_test                       the level rule on a fake research map and fake mission vars
   hs_test <exe> [none]          the finder on that exe, mapped from the file ("none" = must find nothing),
                                 then the call-site patch on the mapped image */
#define NR 16
static __attribute__((aligned(16))) uint8_t t_rhead[0x78], t_rnode[NR][0x78], t_robj[0x40];
static char t_rname[NR][48];
static int t_nr;
static uint8_t *t_research(void) { return t_robj; }
static void t_res_reset(void)
{
    t_nr = 0; memset(t_rhead, 0, sizeof t_rhead); t_rhead[0x19] = 1;
    *(uint8_t **)t_rhead = *(uint8_t **)(t_rhead + 8) = *(uint8_t **)(t_rhead + 0x10) = t_rhead;
    *(uint8_t **)(t_robj + R_HEAD) = t_rhead;
}
/* a chain of nodes linked through their right child, the first one being the root */
static void t_res_add(const char *name, int unlocked)
{
    uint8_t *nd = t_rnode[t_nr]; memset(nd, 0, 0x78);
    *(uint8_t **)nd = t_rhead; *(uint8_t **)(nd + 0x10) = t_rhead;
    MsString *k = (MsString *)(nd + RN_KEY);
    memset(k, 0, sizeof *k); k->size = strlen(name);
    if (k->size < 16) { memcpy(k->u.buf, name, k->size + 1); k->cap = 15; }
    else { strcpy(t_rname[t_nr], name); k->u.ptr = t_rname[t_nr]; k->cap = 47; }
    nd[RN_UNLOCK] = (uint8_t)unlocked;
    *(float *)(nd + RN_COST) = 1.0f;
    if (t_nr == 0) *(uint8_t **)(t_rhead + 8) = nd; else *(uint8_t **)(t_rnode[t_nr - 1] + 0x10) = nd;
    t_nr++;
}
static struct { char name[48]; int v; } t_var[8];
static int t_nvar, t_calls;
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
    if (t_nvar < 8) { strcpy(t_var[t_nvar].name, ms_cstr(n)); t_var[t_nvar++].v = v; }
}
static void *t_men(uint8_t *g, uint8_t *o, uint8_t *t) { (void)g; (void)o; (void)t; t_calls++; return (void *)0x1234; }

/* maps a PE file by its section table (no imports, no relocations: enough for byte signatures), with one spare page after it */
static uint8_t *map_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *raw = malloc((size_t)sz);
    if (!raw || fread(raw, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(raw); return NULL; }
    fclose(f);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)raw;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(raw + dos->e_lfanew);
    if (dos->e_magic != 0x5A4D || nt->Signature != 0x4550) { free(raw); return NULL; }
    size_t img = nt->OptionalHeader.SizeOfImage;
    uint8_t *base = calloc(img + 0x2000, 1);
    if (!base) { free(raw); return NULL; }
    memcpy(base, raw, nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        size_t n = sh[i].SizeOfRawData, v = sh[i].Misc.VirtualSize;
        if (n > v) n = v;
        if (sh[i].VirtualAddress + n <= img && sh[i].PointerToRawData + n <= (size_t)sz)
            memcpy(base + sh[i].VirtualAddress, raw + sh[i].PointerToRawData, n);
    }
    free(raw);
    t_page = base + ((img + 0xFFF) & ~(size_t)0xFFF);
    return base;
}

/* fake engine for the SetupPlayers hook test (records as the engine lays them out) */
static uint8_t th_game[0x600], th_recs[8][0x268], *th_vec[8]; static int th_nrec, th_def_calls, th_dipl_calls, th_budget_calls;
static uint64_t T_A = 0xA11, T_B = 0xB22, T_B2 = 0xB22, ARMY_TYR = 0x7171, ARMY_GER = 0x6e6e;
static void sym_mk(uint8_t *o, uint64_t id, const char *txt) { memset(o, 0, 0x60); *(uint64_t *)o = id; strcpy((char *)o + 0x40, txt); *(size_t *)(o + 0x50) = strlen(txt); *(size_t *)(o + 0x58) = 15; }
static uint8_t *rec_mk(uint8_t num, int bot, const char *name, uint64_t team, const char *tt, uint64_t army, const char *at)
{
    uint8_t *r = th_recs[th_nrec]; memset(r, 0, 0x268); r[4] = num; strcpy((char *)r + 8, name); *(size_t *)(r + 0x18) = strlen(name); *(size_t *)(r + 0x20) = 15;
    sym_mk(r + 0x28, team, tt); sym_mk(r + 0xE8, army, at); r[0x1E1] = (uint8_t)bot; *(uint32_t *)(r + 0x248) = 1; *(uint32_t *)r = bot ? 0 : 777; th_vec[th_nrec++] = r;
    *(uint8_t ***)(th_game + 0x160) = th_vec; *(uint8_t ***)(th_game + 0x168) = th_vec + th_nrec; return r;
}
static uint8_t *t_createdef(uint8_t *g)   /* the defending side is team T_B / ger */
{
    (void)g; th_def_calls++; uint8_t used[20] = {0}; for (int i = 0; i < th_nrec; i++) used[th_vec[i][4]] = 1; uint8_t n = 1; while (used[n]) n++;
    return rec_mk(n, 1, "Defender AI", T_B, T_B == T_A ? "a" : "b", ARMY_GER, "ger");
}
static void *t_dipl(uint8_t *g) { (void)g; th_dipl_calls++; return NULL; }
static void *t_assign(uint8_t *d, const uint8_t *src) { memcpy(d, src, 0x60); return d; }
static void t_budget(uint8_t *g, uint8_t *r, void *a, void *b) { (void)g; (void)r; (void)a; (void)b; th_budget_calls++; }

/* fake lobby for the FillBots hook test: config entries (type +8, id +0xC, name +0x10, team +0x30, army +0x90),
   slots (team +0x10, kind +0x70, assigned +0x74); AddBot makes a new AI entry on the given team/army */
static uint8_t tl_lobby[0x100], tl_cfg[0x800], tl_entries[6][0x200], tl_slots[6][0x80], *tl_ev[6], *tl_sv[6];
static int tl_ne, tl_ns, tl_addbot_calls, tl_fill_calls;
static uint8_t *tl_entry(int type, int id, const char *name, uint64_t team, const char *tt, uint64_t army, const char *at)
{
    uint8_t *e = tl_entries[tl_ne]; memset(e, 0, 0x200); *(int32_t *)(e + 8) = type; *(int32_t *)(e + 0xC) = id;
    strcpy((char *)e + 0x10, name); *(size_t *)(e + 0x20) = strlen(name); *(size_t *)(e + 0x28) = 15;
    sym_mk(e + 0x30, team, tt); sym_mk(e + 0x90, army, at); tl_ev[tl_ne++] = e;
    *(uint8_t ***)(tl_cfg + 0x730) = tl_ev; *(uint8_t ***)(tl_cfg + 0x738) = tl_ev + tl_ne; return e;
}
static uint8_t *tl_slot(uint64_t team, const char *tt, int assigned)
{
    uint8_t *sl = tl_slots[tl_ns]; memset(sl, 0, 0x80); sym_mk(sl + 0x10, team, tt); *(int32_t *)(sl + 0x74) = assigned; tl_sv[tl_ns++] = sl;
    *(uint8_t ***)(tl_cfg + 0x748) = tl_sv; *(uint8_t ***)(tl_cfg + 0x750) = tl_sv + tl_ns; return sl;
}
static void tl_orig_fill(uint8_t *lobby, uint8_t flag) { (void)lobby; (void)flag; tl_fill_calls++; }
static uint8_t *tl_addbot(uint8_t *lobby, const uint8_t *army, const uint8_t *team)
{
    (void)lobby; tl_addbot_calls++;
    return tl_entry(2, 9, "AI: Hard", *(const uint64_t *)team, sym_text(team), *(const uint64_t *)army, sym_text(army));
}

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 1) {
        uint8_t *m = map_file(argv[1]);
        if (!m) { printf("%s: cannot map\n", argv[1]); return 1; }
        const char *err = find_all(m);
        if (argc > 2 && !strcmp(argv[2], "none")) {
            printf("%s: %s\n", argv[1], err ? err : "FOUND, but nothing was expected: FAIL");
            return err ? 0 : 1;
        }
        if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
        printf("%s:\n  men pool builder exe+0x%llX | GetVar exe+0x%llX SetVar exe+0x%llX | research getter exe+0x%llX\n",
               argv[1], OFF(f_men), OFF(f_getvar), OFF(f_setvar), OFF(f_research));
        if (g_mate_why) printf("  team-mate player: FAIL %s\n", g_mate_why);
        else {
            printf("  team-mate player: SetupPlayers override exe+0x%llX in %d vtable slot(s) | CreateDefenderPlayer exe+0x%llX SetupDiplomacy exe+0x%llX | "
                   "defender ptr +0x%X players +0x%X | budget override %s (exe+0x%llX, %d slot(s))\n",
                   OFF(f_adddef), g_nslot54, OFF(f_createdef), OFF(f_setupdipl), o_def, o_players,
                   f_budget ? "found" : "NOT found", f_budget ? OFF(f_budget) : 0ULL, g_nslot16);
            printf("  lobby: %s\n", g_lobby_why ? g_lobby_why : "FillBots / AddBot found");
            if (!g_lobby_why) { const char *fe = patch_fill(); uint8_t *fn = (uint8_t *)f_fill;
                int fok = !fe && fn[0] == 0xFF && fn[1] == 0x25 && orig_fill && !memcmp((uint8_t *)orig_fill + FILL_LEN, "\xFF\x25", 2);
                printf("  lobby hook: FillBots exe+0x%llX AddBot exe+0x%llX | %s %s\n", OFF(f_fill), OFF(f_addbot), fe ? fe : "written", fok ? "OK" : "FAIL"); if (!fok) bad = 1; }
            printf("  bind: BindPlayers exe+0x%llX (%d slot(s)) Bind exe+0x%llX | scene list exe+0x%llX team a exe+0x%llX team b exe+0x%llX\n",
                   OFF(f_bind57), g_nslot57, OFF(f_bind), OFF(g_scene_begin), OFF(g_sym_a), OFF(g_sym_b));
            const char *pe = patch_vtables();
            int pok = !pe && *g_slot54[0] == (void *)hk_setup_players && (!g_nslot16 || *g_slot16[0] == (void *)hk_budget) && *g_slot57[0] == (void *)hk_bind_players;
            printf("  vtable patch: %s  %s\n", pe ? pe : "written", pok ? "OK" : "FAIL");
            if (!pok) bad = 1;
        }
        uint8_t *men = (uint8_t *)f_men, before[HOOK_LEN]; memcpy(before, men, HOOK_LEN);
        /* DefDoctrine's call site must still point at the builder's address (it calls through our new entry) */
        uint8_t *site = NULL; int sites = 0;
        for (size_t i = 0; i + 5 <= g_text.n; i++)
            if (g_text.p[i] == 0xE8 && rel32(g_text.p + i, 5) == men) { if (!sites) site = g_text.p + i; sites++; }
        err = patch_site();
        void *to = NULL, *back = NULL;
        uint8_t *tr = (uint8_t *)orig_men;
        int ok = !err && men[0] == 0xFF && men[1] == 0x25 && !*(int32_t *)(men + 2) && tr && !memcmp(tr, before, HOOK_LEN)
                 && tr[HOOK_LEN] == 0xFF && tr[HOOK_LEN + 1] == 0x25;
        if (ok) { memcpy(&to, men + 6, 8); memcpy(&back, tr + HOOK_LEN + 6, 8); ok = to == (void *)hk_men && back == men + HOOK_LEN; }
        const char *again = patch_site();
        printf("  entry hook: %s | %d call site(s) of the builder in .text%s%llX%s | trampoline = the 14 original bytes + jmp back: %s | second patch refused: %s  %s\n",
               err ? err : "written", sites, sites ? " (first exe+0x" : "", sites ? OFF(site) : 0ULL, sites ? ")" : "",
               ok ? "yes" : "NO", again ? again : "NO", ok && again && sites >= 1 ? "OK" : "FAIL");
        return ok && again && sites >= 1 && !bad ? 0 : 1;
    }
    load_ini(NULL);
    cfg_log = 0;
    orig_men = t_men; f_getvar = t_getvar; f_setvar = t_setvar; f_research = t_research;
    static const struct { const char *what; const char *nodes; int highest; int lvl, cp; } st[] = {   /* highest: 1 = Mode=highest, 2 = FirstIsFree=0 */
        { "Tyranid tree, only prog_hfs_1 (shipped researched)",   "1 2x 3x 4x", 0, 1, 25 },
        { "levels 1 and 2 unlocked",                               "1 2 3x 4x",  0, 2, 50 },
        { "all four unlocked",                                     "1 2 3 4",    0, 4, 100 },
        { "gap: 1, 3 unlocked, 2 locked (count stops at 1)",       "1 2x 3 4x",  0, 1, 25 },
        { "gap: 1, 3 unlocked, Mode=highest",                      "1 2x 3 4x",  1, 3, 75 },
        { "no HFS entry at all (another army): level 0",           "-",          0, 0, 0 },
        { "entries present, none unlocked: the root is free",      "1x 2x 3x 4x", 0, 1, 25 },
        { "root locked, 2 unlocked (count): still 1 then 2",       "1x 2 3x 4x",  0, 2, 50 },
        { "FirstIsFree=0, none unlocked",                          "1x 2x 3x 4x", 2, 0, 0 },
        { "empty research map",                                    "",           0, 0, 0 },
    };
    for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
        t_res_reset(); t_nvar = 0; t_calls = 0; cfg_highest = st[i].highest == 1; cfg_first_free = st[i].highest != 2;
        if (strcmp(st[i].nodes, "")) {
            t_res_add("prog_termagaunt_devourer", 1);                       /* other entries around them */
            const char *s = st[i].nodes;
            while (*s) {
                while (*s == ' ') s++;
                if (*s == '-') { s++; continue; }
                if (!*s) break;
                char nm[48]; snprintf(nm, sizeof nm, "prog_hfs_%c", *s); s++;
                int unl = 1; if (*s == 'x') { unl = 0; s++; }
                t_res_add(nm, unl);
            }
            t_res_add("prog_carnifex_screamer_killer_long_name", 0);
        } else *(uint8_t **)(t_robj + R_HEAD) = NULL;
        void *r = hk_men(NULL, NULL, NULL);
        int lvl = t_getvar(NULL, &(MsString){ .u.buf = "hfs_level", .size = 9, .cap = 15 });
        int cp = t_getvar(NULL, &(MsString){ .u.buf = "hfs_cp", .size = 6, .cap = 15 });
        int ok = lvl == st[i].lvl && cp == st[i].cp && t_calls == 1 && r == (void *)0x1234;
        printf("  %-56s hfs_level=%d hfs_cp=%d (want %d / %d)  %s\n", st[i].what, lvl, cp, st[i].lvl, st[i].cp, ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    /* Enabled=0: the builder still runs, nothing is written */
    t_res_reset(); t_nvar = 0; t_calls = 0; cfg_enabled = 0; cfg_highest = 0; cfg_first_free = 1;
    t_res_add("prog_hfs_1", 1);
    hk_men(NULL, NULL, NULL);
    { int ok = t_nvar == 0 && t_calls == 1; printf("  %-56s vars written %d calls %d  %s\n", "Enabled=0: builder runs, nothing written", t_nvar, t_calls, ok ? "OK" : "FAIL"); if (!ok) bad = 1; }
    cfg_enabled = 1;
    /* ini parsing */
    parse_nodes(" prog_a, prog_b ,prog_c"); parse_cp("10, 20,30");
    { int ok = cfg_nlevel == 3 && !strcmp(cfg_node[1], "prog_b") && cfg_cp[2] == 30 && cfg_cp[3] == 0;
      printf("  %-56s %d levels, node[1]=%s cp=%d,%d,%d  %s\n", "ini: Nodes / Cp parsing", cfg_nlevel, cfg_node[1], cfg_cp[0], cfg_cp[1], cfg_cp[2], ok ? "OK" : "FAIL"); if (!ok) bad = 1; }
    /* ---- the SetupPlayers hook on a fake game: records as the engine lays them out (number +4, name +8 std::string,
       team +0x28 / army +0xE8 interned strings: id +0, text +0x40, size +0x50, cap +0x58, bot +0x1E1) */
    {
        f_createdef = t_createdef; f_setupdipl = t_dipl; f_symassign = t_assign; f_budget = t_budget;
        o_def = 0x460; o_players = 0x160; cfg_create = 1; cfg_budget = 0; cfg_owner = 0; strcpy(cfg_armies, "tyr"); strcpy(cfg_swarm_name, "Hive Fleet");
        /* attack: enemy bot (1, team b, ger), human (2, team a, tyr) -> defender 3 (b), Hive Fleet 4 (a, tyr), owner 4 */
        th_nrec = 0; th_def_calls = th_dipl_calls = th_budget_calls = 0;
        rec_mk(1, 1, "AI: Average", T_B, "b", ARMY_GER, "ger"); rec_mk(2, 0, "guga", T_A, "a", ARMY_TYR, "tyr");
        hk_setup_players(th_game);
        uint8_t *sw = g_swarm;
        int ok = sw && th_nrec == 4 && th_def_calls == 2 && th_dipl_calls == 1 && sw[4] == 4 && sw[0x1E1] == 1 && *(uint64_t *)(sw + 0x28) == T_A
                 && *(uint32_t *)(sw + 0x248) == 2 && *(uint32_t *)sw == 777
                 && !strcmp((char *)sw + 8, "Hive Fleet") && !strcmp(sym_text(sw + 0x28), "a") && *(uint64_t *)(sw + 0xE8) == ARMY_TYR
                 && *(uint8_t **)(th_game + 0x460) == th_vec[2] && !strcmp((char *)th_vec[2] + 8, "Defender AI") && owner_number(th_game) == 4;
        hk_budget(th_game, sw, NULL, NULL); hk_budget(th_game, th_vec[0], NULL, NULL);
        ok = ok && th_budget_calls == 1;
        printf("  %-56s %s\n", "hook, attack: Hive Fleet 4 on team a, owner 4, no budget", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* defence: human (1, team a, tyr), enemy bot (2, team b) and the defender lands on team a -> nothing added, owner = defender */
        th_nrec = 0; th_def_calls = th_dipl_calls = 0; g_swarm = NULL; T_B = T_A;   /* defending side = the human's team */
        rec_mk(1, 0, "guga", T_A, "a", ARMY_TYR, "tyr"); rec_mk(2, 1, "AI: Average", 0xB22, "b", ARMY_GER, "ger");
        hk_setup_players(th_game);
        ok = !g_swarm && th_nrec == 3 && th_def_calls == 1 && th_dipl_calls == 1 && owner_number(th_game) == 3;
        printf("  %-56s %s\n", "hook, defence: nothing added, owner = Defender AI (3)", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* another army: nothing added, owner falls back to 2 */
        th_nrec = 0; th_def_calls = 0; g_swarm = NULL; T_B = 0xB22;
        rec_mk(1, 1, "AI", T_B, "b", ARMY_GER, "ger"); rec_mk(2, 0, "guga", T_A, "a", ARMY_GER, "ger");
        hk_setup_players(th_game);
        ok = !g_swarm && th_nrec == 3 && owner_number(th_game) == 2;
        printf("  %-56s %s\n", "hook, human army ger: nothing added, owner 2", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* 0.8 Owner=human: the human's own number, whatever bots sit on his team (attack layout: human is number 2, defender 3) */
        cfg_owner = -2; th_nrec = 0; th_def_calls = 0; g_swarm = NULL; cfg_create = 0;
        rec_mk(1, 1, "AI", T_B, "b", ARMY_GER, "ger"); rec_mk(5, 0, "guga", T_A, "a", ARMY_TYR, "tyr"); rec_mk(3, 1, "Defender AI", T_A, "a", ARMY_GER, "ger");
        ok = owner_number(th_game) == 5;
        { uint32_t keep = o_players; o_players = 0; ok = ok && owner_number(th_game) == 2; o_players = keep; }
        printf("  %-56s %s\n", "Owner=human: the human's number (5); no layout -> 2", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        cfg_owner = 0; cfg_create = 1;
        cfg_log = 1;
    }
    /* ---- the FillBots hook on a fake lobby */
    {
        orig_fill = tl_orig_fill; f_addbot = tl_addbot; cfg_create = 1; cfg_lobbybot = 1; strcpy(cfg_armies, "tyr");
        *(uint8_t **)(tl_lobby + 0x98) = tl_cfg;
        /* attack lobby: AI (team b, ig) + human (team a, tyr); slots: a1 human, a2 empty, b1 AI, b2 empty */
        tl_ne = tl_ns = tl_addbot_calls = tl_fill_calls = 0;
        tl_entry(2, 5, "AI: Average", T_B2, "b", ARMY_GER, "ig"); tl_entry(1, 4, "guga", T_A, "a", ARMY_TYR, "tyr");
        tl_slot(T_A, "a", 4); uint8_t *free_a = tl_slot(T_A, "a", 0); tl_slot(T_B2, "b", 5); tl_slot(T_B2, "b", 0);
        hk_fill_bots(tl_lobby, 1);
        int ok = tl_fill_calls == 1 && tl_addbot_calls == 1 && tl_ne == 3 && *(int32_t *)(tl_ev[2] + 8) == 2 && *(uint64_t *)(tl_ev[2] + 0x30) == T_A
                 && *(uint64_t *)(tl_ev[2] + 0x90) == ARMY_TYR && *(int32_t *)(free_a + 0x74) == 9;
        printf("  %-56s %s\n", "lobby, attack: one bot added on team a / tyr, slot taken", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* called again (second FillBots run): nothing more */
        hk_fill_bots(tl_lobby, 1);
        ok = tl_addbot_calls == 1 && tl_ne == 3;
        printf("  %-56s %s\n", "lobby, second run: no second bot", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* co-op: two humans on team a, one empty a-slot left -> bot takes it */
        tl_ne = tl_ns = tl_addbot_calls = 0;
        tl_entry(2, 5, "AI", T_B2, "b", ARMY_GER, "ig"); tl_entry(1, 4, "guga", T_A, "a", ARMY_TYR, "tyr"); tl_entry(1, 6, "alex", T_A, "a", ARMY_TYR, "tyr");
        tl_slot(T_A, "a", 4); tl_slot(T_A, "a", 6); free_a = tl_slot(T_A, "a", 0); tl_slot(T_B2, "b", 5);
        hk_fill_bots(tl_lobby, 1);
        ok = tl_addbot_calls == 1 && *(int32_t *)(free_a + 0x74) == 9;
        printf("  %-56s %s\n", "lobby, co-op: bot takes the third a-slot", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* no empty a-slot -> nothing (SetupPlayers fallback) */
        tl_ne = tl_ns = tl_addbot_calls = 0;
        tl_entry(2, 5, "AI", T_B2, "b", ARMY_GER, "ig"); tl_entry(1, 4, "guga", T_A, "a", ARMY_TYR, "tyr");
        tl_slot(T_A, "a", 4); tl_slot(T_B2, "b", 5);
        hk_fill_bots(tl_lobby, 1);
        ok = tl_addbot_calls == 0;
        printf("  %-56s %s\n", "lobby, no free a-slot: nothing added", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* other army / no campaign -> nothing */
        tl_ne = tl_ns = tl_addbot_calls = 0;
        tl_entry(2, 5, "AI", T_B2, "b", ARMY_GER, "ig"); tl_entry(1, 4, "guga", T_A, "a", ARMY_GER, "ger"); tl_slot(T_A, "a", 4); tl_slot(T_A, "a", 0);
        hk_fill_bots(tl_lobby, 1); int ok1 = tl_addbot_calls == 0;
        tl_ne = tl_ns = tl_addbot_calls = 0; tl_research = 0; ResFn saved_res = f_research; f_research = NULL;
        tl_entry(2, 5, "AI", T_B2, "b", ARMY_GER, "ig"); tl_entry(1, 4, "guga", T_A, "a", ARMY_TYR, "tyr"); tl_slot(T_A, "a", 4); tl_slot(T_A, "a", 0);
        hk_fill_bots(tl_lobby, 1); ok = ok1 && tl_addbot_calls == 0; tl_research = 1; f_research = saved_res;
        printf("  %-56s %s\n", "lobby, human army ger / no campaign: nothing added", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
        /* then SetupPlayers sees that bot on the human's team: renamed, no record created, owner = it */
        th_nrec = 0; th_def_calls = th_dipl_calls = th_budget_calls = 0; g_swarm = NULL; T_B = 0xB22;
        rec_mk(1, 1, "AI: Average", T_B, "b", ARMY_GER, "ger"); rec_mk(2, 0, "guga", T_A, "a", ARMY_TYR, "tyr"); uint8_t *lb = rec_mk(3, 1, "AI: Hard", T_A, "a", ARMY_TYR, "tyr");
        *(uint32_t *)(lb + 0x248) = 2;
        hk_setup_players(th_game);
        ok = g_swarm == lb && th_nrec == 4 && th_def_calls == 1 && !strcmp((char *)lb + 8, "Hive Fleet") && owner_number(th_game) == 3;
        hk_budget(th_game, lb, NULL, NULL); ok = ok && th_budget_calls == 0;
        printf("  %-56s %s\n", "SetupPlayers with the lobby bot: renamed, owner 3, no budget", ok ? "OK" : "FAIL"); if (!ok) bad = 1;
    }
    printf(bad ? "RULES: FAIL\n" : "RULES: ALL OK\n");
    return bad;
}
#endif
