/* GEM DoctrineFix 0.1 - every player gets a doctrine of his own army (Call to Arms: Gates of Hell, Indomitus payload)
 *
 * The bug it fixes (engine 1.069, found Dec 20 2026): at game start (Multiplayer::eSessionClient, the "game:start"
 * handler, mp_service_sessionclient.cpp) the engine walks the players and
 *   - army empty            -> random army of the mode, then a random doctrine of it ("Player #%d %s assigned random army %s");
 *   - else doctrine empty   -> random doctrine of the army;
 *   - else                  -> keeps the doctrine the slot holds, WITHOUT checking that it belongs to the army.
 * A lobby slot keeps its doctrine when its army changes (and a Tyranid slot shows no picker at all), so a slot that was
 * Imperial Guard last match and is Tyranid now still says "ig_allaround" - and every d(tyr_leviathan) unit stays
 * locked: the bot (or the human) can buy nothing but the doctrine-free lines. Dec 20: three IG bots with 11 of 305
 * lines; Dec 16: Tyranid bots with 0 of 28.
 *
 * What the dll does: the game:start handler is a virtual (slot 43 of eSessionClient and its four derived classes).
 * The slot is pointed at hk_start, which first checks every human / AI player: a doctrine that is not empty and not
 * in the list the engine itself offers that player (GetDoctrinesForPlayer: the army's doctrines of the mode's period,
 * DLC-filtered for humans) is replaced by the engine's own random pick for that player (RandomDoctrine), then the
 * engine's handler runs as before and rolls the empty ones. Every machine that runs this dll makes the same decision
 * (the pick comes from the match seed), so a hosted game stays in step as long as all players use the launcher.
 * After the handler the dll logs army and doctrine of every player: gem_doctrinefix.log (game) /
 * gem_doctrinefix_server.log (hosted game's server). Editor: not installed (no multiplayer session there).
 *
 * Everything is found by byte signature in the game and server exes (nothing at a fixed address); when one is
 * missing the dll logs why and installs nothing.
 *
 * Build: build.bat (zig cc). build.bat test <binaries\x64>: the rule on fake players, then the finder on the exes.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

#define DF_VERSION "0.1"
#define DF_SECT    "DoctrineFix"

/* ---------------------------------------------------------------- engine layout (1.069 game + server) */
#define SC_CFG       0x218      /* eSessionClient + 0x218 -> session config / game description object */
#define CFG_PL_BEG   0x730      /* cfg: std::vector<Player*> begin */
#define CFG_PL_END   0x738      /*      end */
#define P_TYPE       0x08       /* Player: int, 1 = human, 2 = AI (0 / 3 skipped by the engine too) */
#define P_ID         0x0C       /*         int, the "Player #%d" number */
#define P_NAME       0x10       /*         std::string */
#define P_ARMY       0x90       /*         Tag (0x60) */
#define P_DOCTRINE   0xF0       /*         Tag (0x60) */
#define TAG_SIZE     0x60
#define TAG_STR      0x40       /* Tag + 0x40: std::string name */
#define DL_BEG       0x318      /* GetDoctrinesForPlayer out block: vector<Tag> begin */
#define DL_END       0x320      /*                                  end */
#define DL_SIZE      0x330      /* the out block (the engine reserves it on the stack) */

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static int ms_ok(const MsString *s) { return s->size <= 256 && s->cap >= s->size && s->cap < 0x10000 && (s->cap <= 15 || s->u.ptr); }
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
static const MsString *tag_name(const void *tag) { return (const MsString *)((const uint8_t *)tag + TAG_STR); }
static int tag_empty(const void *tag) { const MsString *s = tag_name(tag); return !ms_ok(s) || s->size == 0; }
static int tag_is(const void *tag, const char *name, size_t n)
{
    const MsString *s = tag_name(tag);
    return ms_ok(s) && s->size == n && !memcmp(ms_cstr(s), name, n);
}
/* the name of a Tag into a C buffer (for the log) */
static const char *tag_text(const void *tag, char *buf, size_t cap)
{
    const MsString *s = tag_name(tag);
    if (!ms_ok(s)) { snprintf(buf, cap, "<bad string>"); return buf; }
    size_t n = s->size < cap - 1 ? s->size : cap - 1;
    memcpy(buf, ms_cstr(s), n); buf[n] = 0;
    return buf;
}

/* ---------------------------------------------------------------- config + log */
static int  cfg_fix = 1, cfg_log = 1;
#ifndef DF_TEST
static int  cfg_enabled = 1;
static char g_logpath[MAX_PATH];
#endif
static FILE *g_log;
static int  g_lines;

static void logf_(const char *fmt, ...)
{
    if (!cfg_log || g_lines > 20000) return;
#ifdef DF_TEST
    if (!g_log) g_log = stdout;
#else
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
#endif
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    g_lines++;
}

/* ---------------------------------------------------------------- PE helpers (as in the other payload dlls) */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base;

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = g_data.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
    }
    return g_text.p && g_rdata.p && g_data.p;
}
static int in_text(const void *a) { return (uint8_t *)a >= g_text.p && (uint8_t *)a < g_text.p + g_text.n; }
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

typedef struct { uint8_t b[128], m[128]; size_t n; } Pat;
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
/* all matches in [lo, lo+n): count; first in *first, last in *last */
static int pat_find(const char *text, uint8_t *lo, size_t n, uint8_t **first, uint8_t **last)
{
    Pat p; pat_parse(&p, text);
    int hits = 0; size_t k = 0;
    while (k < p.n && !p.m[k]) k++;
    if (k == p.n || p.n > n) return 0;
    for (size_t i = 0; i + p.n <= n; i++)
        if (lo[i + k] == p.b[k] && pat_at(&p, lo + i)) {
            if (!hits && first) *first = lo + i;
            if (last) *last = lo + i;
            hits++;
        }
    return hits;
}

/* ---------------------------------------------------------------- engine bindings */
typedef void *(*StartFn)(void *self);                                   /* eSessionClient::<game:start> (virtual) */
typedef void *(*GetDocsFn)(void *cfg, void *out, void *player);         /* -> out; doctrines offered to this player */
typedef void *(*RandDocFn)(void *cfg, void *outTag, void *player);      /* -> outTag; the engine's random pick */
typedef void *(*TagAssignFn)(void *dst, const void *src);               /* Tag::operator=(const Tag&) */
typedef void  (*TagDtorFn)(void *tag);                                  /* ~Tag */
typedef void  (*VecDtorFn)(void *out);                                  /* destroys the GetDocs out block */

static uint8_t    *f_start;
static GetDocsFn   f_getdocs;
static RandDocFn   f_randdoc;
static TagAssignFn f_assign;
static TagDtorFn   f_tagdtor;
static VecDtorFn   f_vecdtor;
#define MAX_SLOTS 16
static uint8_t   **g_slot[MAX_SLOTS];   /* vtable slots holding f_start */
static int         g_nslot;

/* the two random-doctrine sites inside the handler:
   mov r8,[rsi] ; lea rdx,[rsp+50h] ; mov rcx,[r15] ; call RandomDoctrine ; mov rcx,[rsi] ; mov rdx,rax ;
   add rcx,0F0h ; call Tag::operator= ; lea rcx,[rsp+50h] ; call ~Tag */
static const char SIG_SITE[] =
    "4C 8B 06 48 8D 54 24 50 49 8B 0F E8 ?? ?? ?? ?? 48 8B 0E 48 8B D0 48 81 C1 F0 00 00 00 E8 ?? ?? ?? ?? "
    "48 8D 4C 24 50 E8 ?? ?? ?? ??";
/* the handler's prologue: push rbp/rbx/rsi/r12-r15 ; lea rbp,[rsp-X] ; sub rsp,Y ; mov r12,rcx ; call */
static const char SIG_START[] = "40 55 53 56 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 4C 8B E1 E8";
/* inside the handler: the config object, the player vector, the army and the type test */
static const char SIG_CFG[]     = "4D 8D BC 24 18 02 00 00";                               /* lea r15,[r12+218h] */
static const char SIG_PLAYERS[] = "48 8B B0 30 07 00 00 4C 8B A8 38 07 00 00";             /* mov rsi,[rax+730h]; mov r13,[rax+738h] */
static const char SIG_ARMY[]    = "48 81 C1 90 00 00 00";                                  /* add rcx,90h */
static const char SIG_TYPE[]    = "8B 41 08 FF C8 83 F8 01 0F 87";                         /* eax=[rcx+8]; dec; cmp 1; ja */
/* RandomDoctrine: push rdi ; sub rsp,350h ; mov rdi,rdx ; lea rdx,[rsp+20h] ; call GetDoctrinesForPlayer ;
   r9=[rsp+338h] (begin) ; r8=[rsp+340h] (end) */
static const char SIG_RAND[] =
    "40 57 48 81 EC 50 03 00 00 48 8B FA 48 8D 54 24 20 E8 ?? ?? ?? ?? 4C 8B 8C 24 38 03 00 00 4C 8B 84 24 40 03 00 00";
static const char SIG_GETDOCS[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 81 EC 80 00 00 00 49 8B F0 48 8B DA 48 8B F9";
static const char SIG_VECDTOR[] = "48 8D 4C 24 20 E8 ?? ?? ?? ?? 48 8B C7 48 81 C4";      /* lea rcx,[rsp+20h]; call; mov rax,rdi */

static const char *find_all(uint8_t *base)
{
    uint8_t *p = NULL, *q = NULL;
    f_start = NULL; f_getdocs = NULL; f_randdoc = NULL; f_assign = NULL; f_tagdtor = NULL; f_vecdtor = NULL; g_nslot = 0;
    if (!get_sections(base)) return "no .text / .rdata / .data section";
    int n = pat_find(SIG_SITE, g_text.p, g_text.n, &p, &q);
    if (n != 2) return n ? "random-doctrine sites: not exactly two (no multiplayer session code in this exe?)" : "random-doctrine sites not found (no multiplayer session code in this exe)";
    if (q - p > 0x400) return "the two random-doctrine sites are not in one function";
    uint8_t *rand_ = rel32(p + 11, 5), *assign = rel32(p + 29, 5), *dtor = rel32(p + 39, 5);
    if (rel32(q + 11, 5) != rand_ || rel32(q + 29, 5) != assign || rel32(q + 39, 5) != dtor) return "the two sites call different functions";
    if (!in_text(rand_) || !in_text(assign) || !in_text(dtor)) return "site targets out of .text";
    /* the handler's start: the last prologue before the first site */
    uint8_t *lo = p - 0x1000 > g_text.p ? p - 0x1000 : g_text.p, *st = NULL;
    if (!pat_find(SIG_START, lo, (size_t)(p - lo), NULL, &st)) return "handler prologue not found before the sites";
    size_t body = (size_t)(q - st) + 0x100;
    if (pat_find(SIG_CFG, st, body, NULL, NULL) != 1) return "config object offset (self+0x218) not recognised";
    if (pat_find(SIG_PLAYERS, st, body, NULL, NULL) != 1) return "player vector offsets (cfg+0x730/0x738) not recognised";
    if (pat_find(SIG_ARMY, st, body, NULL, NULL) < 1) return "army offset (player+0x90) not recognised";
    if (pat_find(SIG_TYPE, st, body, NULL, NULL) != 1) return "player type test not recognised";
    /* RandomDoctrine -> GetDoctrinesForPlayer, and the out block's destructor */
    Pat rp; pat_parse(&rp, SIG_RAND);
    if (!pat_at(&rp, rand_)) return "RandomDoctrine start not recognised";
    uint8_t *gd = rel32(rand_ + 17, 5);
    if (!in_text(gd)) return "GetDoctrinesForPlayer out of .text";
    Pat gp; pat_parse(&gp, SIG_GETDOCS);
    if (!pat_at(&gp, gd)) return "GetDoctrinesForPlayer start not recognised";
    uint8_t *vd = NULL;
    if (pat_find(SIG_VECDTOR, rand_, 0x120, &vd, NULL) != 1) return "doctrine list destructor not recognised";
    vd = rel32(vd + 5, 5);
    if (!in_text(vd)) return "doctrine list destructor out of .text";
    /* the vtable slots that hold the handler (.rdata; .data searched too) */
    uint64_t want = (uint64_t)(uintptr_t)st;
    for (int s = 0; s < 2; s++) {
        Sec sec = s ? g_data : g_rdata;
        for (size_t i = 0; i + 8 <= sec.n; i += 8) {
            uint64_t v; memcpy(&v, sec.p + i, 8);
            if (v == want && g_nslot < MAX_SLOTS) g_slot[g_nslot++] = (uint8_t **)(sec.p + i);
        }
    }
    if (!g_nslot) return "no vtable slot points at the handler";
    f_start = st; f_randdoc = (RandDocFn)rand_; f_assign = (TagAssignFn)assign; f_tagdtor = (TagDtorFn)dtor;
    f_getdocs = (GetDocsFn)gd; f_vecdtor = (VecDtorFn)vd;
    return NULL;
}

/* ---------------------------------------------------------------- the rule */
static StartFn orig_start;
static int g_starts;

/* the doctrines offered to this player, as a log string; returns the count, -1 = tag list unreadable */
static int list_doctrines(void *cfg, void *player, const void *doctrine, int *found, char *names, size_t cap)
{
    static __attribute__((aligned(16))) uint8_t out[DL_SIZE + 0x10];
    memset(out, 0, sizeof out);
    f_getdocs(cfg, out, player);
    uint8_t *b, *e_; memcpy(&b, out + DL_BEG, 8); memcpy(&e_, out + DL_END, 8);
    int n = 0; size_t k = 0; *found = 0; names[0] = 0;
    if (b && e_ && e_ >= b && (size_t)(e_ - b) % TAG_SIZE == 0 && (size_t)(e_ - b) <= 64 * TAG_SIZE) {
        for (uint8_t *t = b; t < e_; t += TAG_SIZE, n++) {
            const MsString *s = tag_name(t);
            if (!ms_ok(s)) continue;
            if (doctrine && tag_is(doctrine, ms_cstr(s), s->size)) *found = 1;
            k += (size_t)snprintf(names + (k < cap ? k : cap - 1), k < cap ? cap - k : 1, "%s%.*s", n ? ", " : "", (int)s->size, ms_cstr(s));
        }
    } else n = -1;
    f_vecdtor(out);
    return n;
}

static void check_players(void *self)
{
    uint8_t *cfg = *(uint8_t **)((uint8_t *)self + SC_CFG);
    if (!cfg) { logf_("start %d: no config object", g_starts); return; }
    uint8_t **pb = *(uint8_t ***)(cfg + CFG_PL_BEG), **pe = *(uint8_t ***)(cfg + CFG_PL_END);
    if (!pb || !pe || pe < pb || pe - pb > 64) { logf_("start %d: player vector unreadable", g_starts); return; }
    for (uint8_t **it = pb; it < pe; it++) {
        uint8_t *p = *it;
        if (!p) continue;
        int type = *(int32_t *)(p + P_TYPE), id = *(int32_t *)(p + P_ID);
        if (type != 1 && type != 2) continue;
        char army[64], doc[64], names[512], nm[64] = "?";
        const MsString *ns = (const MsString *)(p + P_NAME);
        if (ms_ok(ns)) snprintf(nm, sizeof nm, "%.*s", (int)ns->size, ms_cstr(ns));
        tag_text(p + P_ARMY, army, sizeof army); tag_text(p + P_DOCTRINE, doc, sizeof doc);
        if (tag_empty(p + P_ARMY)) { logf_("start %d: player #%d '%s' (%s): no army yet, the engine assigns army and doctrine", g_starts, id, nm, type == 2 ? "AI" : "human"); continue; }
        if (tag_empty(p + P_DOCTRINE)) { logf_("start %d: player #%d '%s' (%s) army %s: no doctrine, the engine rolls one", g_starts, id, nm, type == 2 ? "AI" : "human", army); continue; }
        int found = 0, n = list_doctrines(cfg, p, p + P_DOCTRINE, &found, names, sizeof names);
        if (n < 0) { logf_("start %d: player #%d '%s' army %s doctrine %s: offered list unreadable, left as is", g_starts, id, nm, army, doc); continue; }
        if (found) { logf_("start %d: player #%d '%s' (%s) army %s doctrine %s: OK (offered: %s)", g_starts, id, nm, type == 2 ? "AI" : "human", army, doc, names); continue; }
        if (n == 0) { logf_("start %d: player #%d '%s' (%s) army %s doctrine %s: the engine offers NO doctrine for this army, left as is", g_starts, id, nm, type == 2 ? "AI" : "human", army, doc); continue; }
        if (!cfg_fix) { logf_("start %d: player #%d '%s' (%s) army %s doctrine %s: NOT one of [%s] - left as is (Fix=0)", g_starts, id, nm, type == 2 ? "AI" : "human", army, doc, names); continue; }
        static __attribute__((aligned(16))) uint8_t tmp[TAG_SIZE + 0x10];
        memset(tmp, 0, sizeof tmp);
        f_randdoc(cfg, tmp, p);
        char pick[64]; tag_text(tmp, pick, sizeof pick);
        if (!tag_empty(tmp)) f_assign(p + P_DOCTRINE, tmp);
        f_tagdtor(tmp);
        logf_("start %d: player #%d '%s' (%s) army %s doctrine %s: NOT one of [%s] -> %s", g_starts, id, nm, type == 2 ? "AI" : "human", army, doc, names,
              tag_empty(tmp) && !pick[0] ? "the engine's pick was empty, left as is" : pick);
    }
}

static void log_players(void *self)
{
    uint8_t *cfg = *(uint8_t **)((uint8_t *)self + SC_CFG);
    if (!cfg) return;
    uint8_t **pb = *(uint8_t ***)(cfg + CFG_PL_BEG), **pe = *(uint8_t ***)(cfg + CFG_PL_END);
    if (!pb || !pe || pe < pb || pe - pb > 64) return;
    for (uint8_t **it = pb; it < pe; it++) {
        uint8_t *p = *it;
        if (!p) continue;
        int type = *(int32_t *)(p + P_TYPE), id = *(int32_t *)(p + P_ID);
        if (type != 1 && type != 2) continue;
        char army[64], doc[64], nm[64] = "?";
        const MsString *ns = (const MsString *)(p + P_NAME);
        if (ms_ok(ns)) snprintf(nm, sizeof nm, "%.*s", (int)ns->size, ms_cstr(ns));
        logf_("start %d: final  player #%d '%s' (%s) army %s doctrine %s%s", g_starts, id, nm, type == 2 ? "AI" : "human",
              tag_text(p + P_ARMY, army, sizeof army), tag_text(p + P_DOCTRINE, doc, sizeof doc),
              tag_empty(p + P_DOCTRINE) ? "  <- EMPTY: this player can buy doctrine-free units only" : "");
    }
}

static void *hk_start(void *self)
{
    g_starts++;
    logf_("start %d: game:start on session client %p", g_starts, self);
    check_players(self);
    void *r = orig_start(self);
    log_players(self);
    return r;
}

/* ---------------------------------------------------------------- install */
static const char *patch_slots(void)
{
    int done = 0;
    for (int i = 0; i < g_nslot; i++) {
        if (*g_slot[i] != f_start) continue;                       /* someone else patched it first: leave it */
        DWORD old;
        if (!VirtualProtect(g_slot[i], 8, PAGE_READWRITE, &old)) continue;
        *g_slot[i] = (uint8_t *)hk_start;
        VirtualProtect(g_slot[i], 8, old, &old);
        done++;
    }
    if (!done) return "no vtable slot could be written";
    orig_start = (StartFn)f_start;
    return NULL;
}

#ifndef DF_TEST
static void load_ini(const char *ini)
{
    cfg_enabled = GetPrivateProfileIntA(DF_SECT, "Enabled", 1, ini);
    cfg_fix     = GetPrivateProfileIntA(DF_SECT, "Fix", 1, ini);
    cfg_log     = GetPrivateProfileIntA(DF_SECT, "Log", 1, ini);
}

static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM DoctrineFix %s] NOT installed: %s", DF_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM DoctrineFix %s] Enabled=0: not installed", DF_VERSION); return; }
    if ((err = patch_slots())) { logf_("[GEM DoctrineFix %s] NOT installed: %s", DF_VERSION, err); return; }
    logf_("[GEM DoctrineFix %s] installed | game:start exe+0x%llX in %d vtable slot(s) | GetDoctrinesForPlayer exe+0x%llX "
          "RandomDoctrine exe+0x%llX Tag= exe+0x%llX ~Tag exe+0x%llX list dtor exe+0x%llX | Fix=%d Log=%d",
          DF_VERSION, OFF(f_start), g_nslot, OFF(f_getdocs), OFF(f_randdoc), OFF(f_assign), OFF(f_tagdtor), OFF(f_vecdtor), cfg_fix, cfg_log);
    for (int i = 0; i < g_nslot; i++) logf_("  slot exe+0x%llX", OFF(g_slot[i]));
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
        if (strstr(nm, "_ed")) return TRUE;                          /* no multiplayer session in the editor */
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_server") ? "_server" : "");
        load_ini(ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test
   df_test                 the rule on fake players with stand-in engine functions
   df_test <exe> [none]    the finder on that exe mapped from disk, then the vtable patch on the copy
                           ("none" = must find nothing, for the editor) */
#define NP 8
static __attribute__((aligned(16))) uint8_t t_self[0x300], t_cfg[0x800], t_player[NP][0x200];
static uint8_t *t_list[NP];
static int t_rand_calls, t_getdocs_calls, t_dtor_calls, t_vecdtor_calls, t_orig_calls;
static struct { const char *army; const char *docs[4]; } t_docs[] = {
    { "ig",  { "ig_allaround", "ig_defensive", "ig_mechanized", "ig_airborne" } },
    { "tg",  { "tg_bloodpact", "tg_moebian", NULL } },
    { "tyr", { "tyr_leviathan", NULL } },
    { "ork", { NULL } },
};
static void t_set(void *tag, const char *s)
{
    MsString *m = (MsString *)((uint8_t *)tag + TAG_STR);
    memset(m, 0, sizeof *m);
    m->size = strlen(s); m->cap = 15;
    if (m->size < 16) memcpy(m->u.buf, s, m->size + 1); else { m->u.ptr = (char *)s; m->cap = m->size; }
}
static const char **t_docs_of(void *player)
{
    char a[64]; tag_text((uint8_t *)player + P_ARMY, a, sizeof a);
    for (size_t i = 0; i < sizeof t_docs / sizeof *t_docs; i++) if (!strcmp(t_docs[i].army, a)) return t_docs[i].docs;
    return NULL;
}
static __attribute__((aligned(16))) uint8_t t_tags[8][TAG_SIZE];
static void *t_getdocs(void *cfg, void *out, void *player)
{
    (void)cfg; t_getdocs_calls++;
    const char **d = t_docs_of(player); int n = 0;
    for (; d && d[n] && n < 8; n++) t_set(t_tags[n], d[n]);
    uint8_t *b = t_tags[0], *e_ = t_tags[0] + n * TAG_SIZE;
    memcpy((uint8_t *)out + DL_BEG, &b, 8); memcpy((uint8_t *)out + DL_END, &e_, 8);
    return out;
}
static void *t_randdoc(void *cfg, void *outTag, void *player)
{
    (void)cfg; t_rand_calls++;
    const char **d = t_docs_of(player);
    t_set(outTag, d && d[0] ? d[(t_rand_calls * 7) % (d[1] ? (d[2] ? (d[3] ? 4 : 3) : 2) : 1)] : "");
    return outTag;
}
static void *t_assign(void *dst, const void *src) { char b[64]; t_set(dst, tag_text(src, b, sizeof b)); return dst; }
static void  t_tagdtor(void *t) { (void)t; t_dtor_calls++; }
static void  t_vecdtor(void *o) { (void)o; t_vecdtor_calls++; }
static void *t_orig(void *self)
{
    /* the engine's own loop: empty doctrine -> first doctrine of the army (stands in for its random pick) */
    t_orig_calls++;
    uint8_t *cfg = *(uint8_t **)((uint8_t *)self + SC_CFG);
    uint8_t **pb = *(uint8_t ***)(cfg + CFG_PL_BEG), **pe = *(uint8_t ***)(cfg + CFG_PL_END);
    for (uint8_t **it = pb; it < pe; it++) {
        int type = *(int32_t *)(*it + P_TYPE);
        if (type != 1 && type != 2) continue;
        if (tag_empty(*it + P_DOCTRINE)) { const char **d = t_docs_of(*it); t_set(*it + P_DOCTRINE, d && d[0] ? d[0] : ""); }
    }
    return self;
}
static void t_player_set(int k, int type, const char *name, const char *army, const char *doc)
{
    memset(t_player[k], 0, sizeof t_player[k]);
    *(int32_t *)(t_player[k] + P_TYPE) = type; *(int32_t *)(t_player[k] + P_ID) = k + 1;
    MsString *nm = (MsString *)(t_player[k] + P_NAME); nm->size = strlen(name); nm->cap = 15; memcpy(nm->u.buf, name, nm->size + 1);
    t_set(t_player[k] + P_ARMY, army); t_set(t_player[k] + P_DOCTRINE, doc);
    t_list[k] = t_player[k];
}
static int t_expect(int k, const char *doc, const char *what, int *bad)
{
    char b[64]; tag_text(t_player[k] + P_DOCTRINE, b, sizeof b);
    int ok = !strcmp(b, doc);
    printf("  %-70s -> %-14s %s\n", what, b[0] ? b : "(empty)", ok ? "OK" : "FAIL");
    if (!ok) *bad = 1;
    return ok;
}

/* map a PE file from disk the way the loader lays it out (no relocation: the image base from the header is kept
   in the vtable pointers, so the slot search uses the file's own base) */
static uint8_t *map_file(const char *path)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *raw = malloc((size_t)sz); if (fread(raw, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); return NULL; }
    fclose(f);
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(raw + ((IMAGE_DOS_HEADER *)raw)->e_lfanew);
    size_t img = nt->OptionalHeader.SizeOfImage;
    uint8_t *base = calloc(1, img + 0x1000);
    memcpy(base, raw, nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (sh[i].PointerToRawData && sh[i].SizeOfRawData && sh[i].PointerToRawData < (DWORD)sz) {
            size_t n = sh[i].SizeOfRawData;
            if (sh[i].Misc.VirtualSize && n > sh[i].Misc.VirtualSize) n = sh[i].Misc.VirtualSize;
            if (n > (size_t)sz - sh[i].PointerToRawData) n = (size_t)sz - sh[i].PointerToRawData;
            if (sh[i].VirtualAddress + n > img) n = img > sh[i].VirtualAddress ? img - sh[i].VirtualAddress : 0;
            memcpy(base + sh[i].VirtualAddress, raw + sh[i].PointerToRawData, n);
        }
    /* the vtables hold absolute addresses for the header's ImageBase: rebase our copy's view of them */
    uint64_t pref = nt->OptionalHeader.ImageBase;
    (void)pref;
    free(raw);
    return base;
}

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 1) {
        uint8_t *base = map_file(argv[1]);
        if (!base) { printf("%s: cannot map\n", argv[1]); return 1; }
        /* find_all looks for the handler's run-time address in the vtables; on a file mapped at an arbitrary address
           the slots hold ImageBase-relative absolute addresses, so patch them to our base first (what the loader's
           relocations would do) */
        IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
        uint64_t pref = nt->OptionalHeader.ImageBase, delta = (uint64_t)(uintptr_t)base - pref;
        IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
            if (strncmp((char *)sh[i].Name, ".rdata", 8) && strncmp((char *)sh[i].Name, ".data", 8)) continue;
            uint8_t *s = base + sh[i].VirtualAddress;
            for (size_t k = 0; k + 8 <= sh[i].Misc.VirtualSize; k += 8) {
                uint64_t v; memcpy(&v, s + k, 8);
                if (v >= pref + 0x1000 && v < pref + nt->OptionalHeader.SizeOfImage) { v += delta; memcpy(s + k, &v, 8); }
            }
        }
        const char *err = find_all(base);
        if (argc > 2 && !strcmp(argv[2], "none")) {
            printf("%s: %s\n", argv[1], err ? err : "FOUND, but nothing was expected: FAIL");
            return err ? 0 : 1;
        }
        if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
        printf("%s:\n  game:start exe+0x%llX, %d vtable slot(s):", argv[1], OFF(f_start), g_nslot);
        for (int i = 0; i < g_nslot; i++) printf(" exe+0x%llX", OFF(g_slot[i]));
        printf("\n  GetDoctrinesForPlayer exe+0x%llX RandomDoctrine exe+0x%llX Tag= exe+0x%llX ~Tag exe+0x%llX list dtor exe+0x%llX\n",
               OFF(f_getdocs), OFF(f_randdoc), OFF(f_assign), OFF(f_tagdtor), OFF(f_vecdtor));
        /* the handler must start right at a prologue and the sites must be inside it */
        err = patch_slots();
        int ok = !err && orig_start == (StartFn)f_start;
        for (int i = 0; i < g_nslot && ok; i++) ok = *g_slot[i] == (uint8_t *)hk_start;
        const char *again = patch_slots();
        printf("  vtable patch: %s | second patch refused: %s  %s\n", err ? err : "written", again ? again : "NO", ok && again ? "OK" : "FAIL");
        return ok && again ? 0 : 1;
    }

    /* the rule on fake players */
    cfg_log = 0;
    f_getdocs = t_getdocs; f_randdoc = t_randdoc; f_assign = t_assign; f_tagdtor = t_tagdtor; f_vecdtor = t_vecdtor;
    orig_start = t_orig;
    *(uint8_t **)(t_self + SC_CFG) = t_cfg;
    uint8_t **pb = t_list, **pe = t_list + NP;
    memcpy(t_cfg + CFG_PL_BEG, &pb, 8); memcpy(t_cfg + CFG_PL_END, &pe, 8);
    /*           k  type name        army   doctrine held by the slot */
    t_player_set(0, 2, "AI ig ok",   "ig",  "ig_mechanized");   /* valid: kept */
    t_player_set(1, 2, "AI ig tyr",  "ig",  "tyr_leviathan");   /* Dec 20: an IG slot still holding the Tyranid doctrine */
    t_player_set(2, 2, "AI tyr ig",  "tyr", "ig_allaround");    /* Dec 16: a Tyranid slot still holding an IG doctrine */
    t_player_set(3, 1, "human tg",   "tg",  "");                /* empty: the engine rolls (here: the first) */
    t_player_set(4, 2, "AI no army", "",    "ig_allaround");    /* no army yet: the engine assigns both; left to it */
    t_player_set(5, 3, "spectator",  "ig",  "tg_moebian");      /* not a player: untouched */
    t_player_set(6, 2, "AI ork",     "ork", "ig_allaround");    /* an army with no doctrine at all: nothing to pick, left */
    t_player_set(7, 2, "AI tyr ok",  "tyr", "tyr_leviathan");   /* valid: kept */
    cfg_fix = 1;
    hk_start(t_self);
    t_expect(0, "ig_mechanized", "valid IG doctrine kept", &bad);
    { char b[64]; tag_text(t_player[1] + P_DOCTRINE, b, sizeof b);
      int ok = strncmp(b, "ig_", 3) == 0; printf("  %-70s -> %-14s %s\n", "IG slot holding tyr_leviathan: re-rolled to an IG doctrine", b, ok ? "OK" : "FAIL"); if (!ok) bad = 1; }
    t_expect(2, "tyr_leviathan", "Tyranid slot holding ig_allaround: re-rolled to Leviathan", &bad);
    t_expect(3, "tg_bloodpact", "empty doctrine left to the engine (its own roll)", &bad);
    t_expect(4, "ig_allaround", "no army yet: left to the engine (army + doctrine)", &bad);
    t_expect(5, "tg_moebian", "spectator untouched", &bad);
    t_expect(6, "ig_allaround", "army without doctrines: left as is", &bad);
    t_expect(7, "tyr_leviathan", "valid Tyranid doctrine kept", &bad);
    int ok = t_rand_calls == 2 && t_dtor_calls == 2 && t_getdocs_calls == 5 && t_vecdtor_calls == 5 && t_orig_calls == 1;
    printf("  %-70s %s (rand %d dtor %d getdocs %d listdtor %d orig %d)\n", "engine calls: 2 picks, 2 ~Tag, 5 lists each destroyed, handler once",
           ok ? "OK" : "FAIL", t_rand_calls, t_dtor_calls, t_getdocs_calls, t_vecdtor_calls, t_orig_calls);
    if (!ok) bad = 1;
    /* Fix=0: probe only */
    t_player_set(1, 2, "AI ig tyr", "ig", "tyr_leviathan");
    cfg_fix = 0; t_rand_calls = 0;
    hk_start(t_self);
    t_expect(1, "tyr_leviathan", "Fix=0: the stale doctrine is logged and left", &bad);
    if (t_rand_calls) { printf("  Fix=0 still picked: FAIL\n"); bad = 1; }
    /* a long doctrine name (heap string) compares right */
    cfg_fix = 1;
    t_set(t_tags[0], "ig_allaround");
    t_player_set(0, 2, "AI long", "ig", "a_very_long_doctrine_name_over_15");
    hk_start(t_self);
    { char b[64]; tag_text(t_player[0] + P_DOCTRINE, b, sizeof b);
      int ok2 = strncmp(b, "ig_", 3) == 0; printf("  %-70s -> %-14s %s\n", "heap-allocated stale name: re-rolled", b, ok2 ? "OK" : "FAIL"); if (!ok2) bad = 1; }
    printf(bad ? "RULE TESTS FAILED\n" : "rule tests OK\n");
    return bad;
}
#endif
