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

#define HS_VERSION "0.2"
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
static int  cfg_enabled = 1, cfg_log = 1, cfg_highest = 0, cfg_first_free = 1;
static char cfg_var[48] = "hfs_level", cfg_cpvar[48] = "hfs_cp";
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
    }
    fclose(f);
    if (!strcmp(cfg_cpvar, "none") || !strcmp(cfg_cpvar, "0")) cfg_cpvar[0] = 0;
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
    if (cfg_log) {
        char nodes[MAX_LEVEL * 64]; size_t n = 0;
        for (int i = 0; i < cfg_nlevel; i++)
            n += (size_t)snprintf(nodes + n, sizeof nodes - n, "%s%s %s", i ? ", " : "", cfg_node[i],
                                  !g_present[i] ? "absent" : g_unlocked[i] ? "unlocked" : "locked");
        logf_("builder call %d: research entries read: %d | %s -> level %d (cp %d) -> %s=%d%s%s=%d (read back %d)",
              g_battles, read, nodes, lvl, cp, cfg_var, lvl, cfg_cpvar[0] ? " " : "", cfg_cpvar[0] ? cfg_cpvar : "",
              cfg_cpvar[0] ? cp : 0, var_get(cfg_var));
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

#ifndef HS_TEST
static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM HiveSwarm %s] NOT installed: %s", HS_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM HiveSwarm %s] Enabled=0: not installed", HS_VERSION); return; }
    if ((err = patch_site())) { logf_("[GEM HiveSwarm %s] NOT installed: %s", HS_VERSION, err); return; }
    char nodes[MAX_LEVEL * 56]; size_t n = 0;
    for (int i = 0; i < cfg_nlevel; i++) n += (size_t)snprintf(nodes + n, sizeof nodes - n, "%s%s:%d", i ? "," : "", cfg_node[i], cfg_cp[i]);
    logf_("[GEM HiveSwarm %s] installed | men pool builder exe+0x%llX hooked at its entry (trampoline %p) | "
          "GetVar exe+0x%llX SetVar exe+0x%llX | research getter exe+0x%llX | Var=%s CpVar=%s Mode=%s FirstIsFree=%d Log=%d | levels %s",
          HS_VERSION, OFF(f_men), (void *)orig_men, OFF(f_getvar), OFF(f_setvar), OFF(f_research),
          cfg_var, cfg_cpvar[0] ? cfg_cpvar : "none", cfg_highest ? "highest" : "count", cfg_first_free, cfg_log, nodes);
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
        return ok && again && sites >= 1 ? 0 : 1;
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
    printf(bad ? "RULES: FAIL\n" : "RULES: ALL OK\n");
    return bad;
}
#endif
