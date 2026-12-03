/* GEM SmokeLauncher 0.1 - the engine's vehicle smoke launcher (smokescreen extender) on crewless and gunless
 * vehicles (Call to Arms: Gates of Hell, GEM 2, 1.068)
 *
 * Vanilla: the smoke button (panel control GameControl::PanelControl::eSmokeDecoy, "actions/smoke_decoy"), the
 * button list and the deploy itself all ask Entity::eSmokeScreenExtender vtable slot 9 (CanDeploy, game exe+0x127450):
 *     entity = [ext+0x18], must be an actor (entity+0x30 & 2)
 *     weapon = MainWeapon([entity+0xDD8])  (Actor::eWeaponry: first place's weapon, else first weapon; 0 = none)
 *              stored at ext+0x488 (read by nothing else)                         -> 0 for a vehicle with no gun
 *     [entity+0x568] = Entity::ePlacer; its vector<short> at +0x10..+0x18 = seat indices held by HUMANS
 *              (pushed by ePlacer::Include only for actor+human occupants)        -> empty for a crewless vehicle
 *     ItemReady(ext) (exe+0x127070): an inventory item matching the extender's itemTags, and cooldown over
 * Deploy (slot 10, exe+0x1274C0) calls slot 9 again, takes one item, fires the script event "deploy_smoke" on the
 * vehicle (vanilla tank-main.inc {"tank"}: {if operatable {if work "body" {call "smoke_screen"}}}) and starts the
 * cooldown. So the crew and the gun are only ever asked for in slot 9.
 *
 * This dll swaps slot 9. A vehicle with the runtime tag or def prop
 *     CrewlessWord (smoke_crewless): needs no human aboard; instead the engine's "operatable" flag
 *                                    (entity+0xDB4 bit 8, set by {auto_operatable 1}) when RequireOperatable=1
 *     UnarmedWord  (smoke_unarmed):  needs no weapon
 * gets the vanilla check with that part left out; item + cooldown (ItemReady) are always asked, so ammo use and
 * cooldown stay vanilla. Every other vehicle runs the original function untouched.
 *
 * MP: the button state is read on the clicking machine, the deploy runs where the command executes: every machine
 * and the server (Server=1) need the dll, or the opted-in vehicle's smoke is refused on the other side.
 *
 * Build: build.bat   Offline finder + rule test on the three exes: build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define SL_VERSION "0.1"
#define SL_SECT    "SmokeLauncher"
#define CLEN 48

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;

/* ---------------------------------------------------------------- config */
static int  cfg_enabled = 1, cfg_log = 0, cfg_server = 1, cfg_need_op = 1;
static char cfg_crewless[CLEN] = "smoke_crewless", cfg_unarmed[CLEN] = "smoke_unarmed";

/* ---------------------------------------------------------------- log */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static volatile LONG g_lines;
static void logf_(const char *fmt, ...)
{
    if (InterlockedIncrement(&g_lines) > 300) return;
#ifndef SL_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
    FILE *out = g_log;
#else
    FILE *out = stdout;
#endif
    va_list ap; va_start(ap, fmt);
    vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
    va_end(ap);
}

/* ---------------------------------------------------------------- PE helpers */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base;
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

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
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

static size_t parse_pat(const char *s, uint8_t *b, uint8_t *m)
{
    size_t n = 0;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { b[n] = 0; m[n] = 0; }
        else { b[n] = (uint8_t)strtoul(s, NULL, 16); m[n] = 1; }
        n++; s += 2;
    }
    return n;
}
static int match(const uint8_t *p, const char *pat)
{
    uint8_t b[128], m[128]; size_t k = parse_pat(pat, b, m);
    for (size_t j = 0; j < k; j++) if (m[j] && p[j] != b[j]) return 0;
    return 1;
}
static uint8_t *scan(uint8_t *p, size_t n, const char *pat)
{
    uint8_t b[128], m[128]; size_t k = parse_pat(pat, b, m);
    if (k > n) return NULL;
    for (size_t i = 0; i + k <= n; i++) {
        if (p[i] != b[0]) continue;
        size_t j = 1;
        while (j < k && (!m[j] || p[i + j] == b[j])) j++;
        if (j == k) return p + i;
    }
    return NULL;
}

/* the one vtable of class `name` (RTTI type name) whose object offset is 0 */
static void **find_vtable(const char *name)
{
    size_t nl = strlen(name) + 1;
    int found = 0; void **vt = NULL;
    for (uint8_t *p = g_data.p; p + nl <= g_data.p + g_data.n; p++) {
        if (*p != '.' || memcmp(p, name, nl)) continue;
        uint32_t td = (uint32_t)(p - 0x10 - g_base);
        for (uint8_t *q = g_rdata.p; q + 24 <= g_rdata.p + g_rdata.n; q += 4) {
            uint32_t *col = (uint32_t *)q;
            if (col[0] != 1 || col[1] != 0 || col[3] != td || col[5] != (uint32_t)(q - g_base)) continue;
            uint64_t want = (uint64_t)(uintptr_t)q;
            for (uint8_t *r = g_rdata.p; r + 16 <= g_rdata.p + g_rdata.n; r += 8)
                if (*(uint64_t *)r == want) { vt = (void **)(r + 8); found++; }
        }
    }
    return found == 1 ? vt : NULL;
}

/* ---------------------------------------------------------------- engine bindings */
typedef uint8_t (*CanFn)(uint8_t *ext);
typedef uint8_t *(*MainFn)(uint8_t *weaponry);
typedef uint8_t (*ReadyFn)(uint8_t *ext);

static void   **g_vt;                   /* Entity::eSmokeScreenExtender, object offset 0 */
static CanFn    o_can;                  /* original slot 9 */
static MainFn   f_main;                 /* eWeaponry main weapon getter */
static ReadyFn  f_ready;                /* item + cooldown check */
static uint32_t o_ent, o_kind, o_weaponry, o_cache, o_placer, o_pbeg, o_pend;
static uint8_t  m_actor;
static uint32_t o_opflags, m_op;        /* entity+0xDB4, bit 8 */
static uint32_t o_tags, o_def, o_props;
static const char *g_op_err;

/* CanDeploy: push rbx; sub rsp,20h; mov rbx,rcx; mov rcx,[rcx+ENT]; test rcx,rcx; je; test byte [rcx+KIND],ACTOR;
 * jne; xor ecx,ecx; mov rcx,[rcx+WEAPONRY]; call Main; mov [rbx+CACHE],rax; test rax,rax; je; mov rax,[rbx+ENT];
 * mov rcx,[rax+PLACER]; mov rax,[rcx+END]; cmp [rcx+BEG],rax; je; mov rcx,rbx; call Ready; test al,al */
static const char PAT_CAN[] =
    "40 53 48 83 EC 20 48 8B D9 48 8B 49 ?? 48 85 C9 74 06 F6 41 ?? ?? 75 02 33 C9 48 8B 89 ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 89 83 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8B 43 ?? 48 8B 88 ?? ?? ?? ?? 48 8B 41 ?? 48 39 41 ?? 74 ?? 48 8B CB E8 ?? ?? ?? ?? 84 C0";

static const char *find_can(void)
{
    g_vt = find_vtable(".?AVeSmokeScreenExtender@Entity@@");
    if (!g_vt) return "Entity::eSmokeScreenExtender vtable not found";
    uint8_t *f = (uint8_t *)g_vt[9];
    if (!in_text(f)) return "eSmokeScreenExtender slot 9 not in .text";
    if (!match(f, PAT_CAN)) return "eSmokeScreenExtender slot 9 (CanDeploy) not recognised";
    o_ent = f[12]; o_kind = f[20]; m_actor = f[21];
    o_weaponry = *(uint32_t *)(f + 29);
    f_main = (MainFn)rel32(f + 33, 5);
    o_cache = *(uint32_t *)(f + 41);
    if (f[53] != o_ent) return "CanDeploy entity reload differs";
    o_placer = *(uint32_t *)(f + 57);
    o_pend = f[64]; o_pbeg = f[68];
    f_ready = (ReadyFn)rel32(f + 74, 5);
    if (!in_text(f_main) || !in_text(f_ready)) return "CanDeploy callees not in .text";
    if (o_pend != o_pbeg + 8) return "placer vector layout unexpected";
    /* Main(weaponry): mov rax,[rcx+B]; cmp rax,[rcx+B+8]; je  (places vector) */
    if (!match((uint8_t *)f_main, "48 8B 41 ?? 48 3B 41 ?? 74")) return "eWeaponry main weapon getter not recognised";
    /* Deploy (slot 10) asks slot 9 through the vtable: mov rax,[rcx]; mov rdi,rcx; call [rax+48h] */
    if (!in_text(g_vt[10]) || !scan((uint8_t *)g_vt[10], 0x20, "FF 50 48")) return "Deploy (slot 10) does not call slot 9";
    return NULL;
}

/* operatable flag, from the actor serializer: mov eax,[rdi+OFF] ; ... shr eax,BIT ; ... and eax,1 ; ... lea rdx,"operatable" */
static const char *find_operatable(void)
{
    static const char name[] = "\0operatable";
    uint8_t *str = NULL;
    for (uint8_t *p = g_rdata.p; p + sizeof name <= g_rdata.p + g_rdata.n; p++)
        if (!memcmp(p, name, sizeof name)) { str = p + 1; break; }
    if (!str) return "operatable string not found";
    int hits = 0;
    for (uint8_t *p = g_text.p + 0x40; p + 7 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || rel32(p, 7) != str) continue;
        for (uint8_t *q = p - 0x30; q < p - 6; q++) {
            if (q[0] != 0x8B || (q[1] & 0xC0) != 0x80 || (q[1] & 0x38) != 0 || (q[1] & 7) == 4) continue;
            uint32_t off = *(uint32_t *)(q + 2);
            if (off < 0x400 || off > 0x4000) continue;
            uint8_t *sh = scan(q + 6, 0x10, "C1 E8");
            if (!sh || !scan(sh + 3, 0x10, "83 E0 01")) continue;
            if (sh[2] > 31) continue;
            o_opflags = off; m_op = 1u << sh[2]; hits++;
            break;
        }
        if (hits) break;
    }
    return hits ? NULL : "operatable flag not found";
}

/* Runtime tags (as GEM RepairFilter): from the engine's "has tag no_auto_repair" check. Tags = entity + C + B. */
static int find_tags(void)
{
    static const char name[] = "\0no_auto_repair";
    uint8_t *str = NULL;
    for (uint8_t *p = g_rdata.p; p + sizeof name <= g_rdata.p + g_rdata.n; p++)
        if (*p == 0 && !memcmp(p, name, sizeof name)) { str = p + 1; break; }
    if (!str) return 0;
    uint8_t *tag = NULL;
    for (uint8_t *p = g_text.p; p + 19 <= g_text.p + g_text.n && !tag; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && p[7] == 0x48 && p[8] == 0x8D && p[9] == 0x0D && p[14] == 0xE8 && rel32(p, 7) == str)
            tag = rel32(p + 7, 7);
    if (!tag) return 0;
    for (uint8_t *p = g_text.p; p + 7 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || rel32(p, 7) != tag) continue;
        uint8_t *add = scan(p - 7, 7, "48 81 C1");
        if (!add) add = scan(p + 7, 8, "48 81 C1");
        if (!add) continue;
        uint8_t *call = scan(add + 7, 8, "E8");
        if (!call || call < p) call = scan(p + 7, 12, "E8");
        if (!call) continue;
        uint8_t *ht = rel32(call, 5);
        if (!in_text(ht)) continue;
        uint32_t d[2]; int nd = 0;
        for (uint8_t *q = ht; q < ht + 0x20 && nd < 2; q++)
            if (q[0] == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81) d[nd++] = *(uint32_t *)(q + 3);
        if (nd != 2 || (d[0] != d[1] + 8 && d[1] != d[0] + 8)) continue;
        int stride = 0;
        for (uint8_t *q = ht; q < ht + 0x40; q++)
            if (q[0] == 0x48 && q[1] == 0x83 && (q[2] & 0xF8) == 0xC0 && q[3] == 0x60) { stride = 1; break; }
        if (!stride) continue;
        o_tags = *(uint32_t *)(add + 3) + (d[0] < d[1] ? d[0] : d[1]);
        return o_tags > 0x100 && o_tags < 0x2000;
    }
    return 0;
}

/* def props: mov rD,[rX+DEF] ; mov rE,[rD+PROPS+8] ; mov rB,[rD+PROPS] ; cmp  -- vote, as GEM BoardFilter */
static int find_props(void)
{
    uint32_t ka[8], kb[8]; int cnt[8] = { 0 }, nc = 0;
    for (uint8_t *p = g_text.p; p + 24 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B || p[7] != 0x48 || p[8] != 0x8B || p[14] != 0x48 || p[15] != 0x8B ||
            p[21] != 0x48 || p[22] != 0x3B) continue;
        uint8_t m1 = p[2], m2 = p[9], m3 = p[16];
        if ((m1 >> 6) != 2 || (m2 >> 6) != 2 || (m3 >> 6) != 2) continue;
        uint8_t r1 = (m1 >> 3) & 7;
        if ((m1 & 7) == 4 || (m2 & 7) != r1 || (m3 & 7) != r1) continue;
        uint32_t a = *(uint32_t *)(p + 3), b = *(uint32_t *)(p + 10), c = *(uint32_t *)(p + 17);
        if (b != c + 8 || a < 0x100 || a > 0x2000 || c < 0x100 || c > 0x2000) continue;
        int i = 0;
        while (i < nc && !(ka[i] == a && kb[i] == c)) i++;
        if (i == nc) { if (nc == 8) continue; ka[nc] = a; kb[nc] = c; nc++; }
        cnt[i]++;
    }
    int best = -1, second = 0;
    for (int i = 0; i < nc; i++) if (best < 0 || cnt[i] > cnt[best]) best = i;
    for (int i = 0; i < nc; i++) if (i != best && cnt[i] > second) second = cnt[i];
    if (best < 0 || cnt[best] < 20 || cnt[best] < 2 * second) return 0;
    o_def = ka[best]; o_props = kb[best];
    return 1;
}

static const char *find_all(uint8_t *base)
{
    if (!get_sections(base)) return "sections not found";
    const char *e = find_can();
    if (e) return e;
    if (!find_tags()) return "runtime tag offset not found";
    if (!find_props()) return "def props offsets not found";
    g_op_err = find_operatable();               /* only needed with RequireOperatable=1 */
    return NULL;
}

/* ---------------------------------------------------------------- the rule */
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

/* 1 = the Tag vector vec holds a tag named exactly w */
static int has_word(const uint8_t *vec, const char *w, size_t wl)
{
    const uint8_t *b = *(const uint8_t *const *)vec, *e = *(const uint8_t *const *)(vec + 8);
    if (!b || e <= b || (size_t)(e - b) > 0x60 * 2048 || (size_t)(e - b) % 0x60) return 0;
    for (const uint8_t *t = b; t < e; t += 0x60) {
        const MsString *s = (const MsString *)(t + 0x40);
        if (s->size != wl || s->cap < s->size) continue;
        if (!memcmp(ms_cstr(s), w, wl)) return 1;
    }
    return 0;
}
static int ent_has(const uint8_t *ent, const char *w)
{
    size_t wl = strlen(w);
    if (!wl) return 0;
    if (has_word(ent + o_tags, w, wl)) return 1;
    const uint8_t *def = *(const uint8_t *const *)(ent + o_def);
    return def && has_word(def + o_props, w, wl);
}

static volatile LONG g_relaxed;
typedef struct { const void *e; uint8_t r; } seen_t;
static seen_t g_seen[64];

static void note(const uint8_t *ent, int crewless, int unarmed, int weapon, int crew, int ready, uint8_t r)
{
    if (!cfg_log) return;
    unsigned h = (unsigned)(((uintptr_t)ent >> 4) & 63);
    if (g_seen[h].e == ent && g_seen[h].r == r + 1) return;    /* log changes only (the panel asks every frame) */
    g_seen[h].e = ent; g_seen[h].r = (uint8_t)(r + 1);
    logf_("vehicle %p (id 0x%X)%s%s: weapon %s, %s %s, item+cooldown %s -> %s", (void *)ent, *(uint32_t *)(ent + 0xC0),
          crewless ? " crewless" : "", unarmed ? " unarmed" : "", weapon ? "yes" : (unarmed ? "none (not needed)" : "none"),
          crewless ? "operatable" : "human aboard", crew ? "yes" : "no",
          ready < 0 ? "not asked" : (ready ? "ok" : "no"), r ? "SMOKE READY" : "not ready");
}

/* slot 9 replacement */
static uint8_t sl_can(uint8_t *ext)
{
    uint8_t *ent = ext ? *(uint8_t **)(ext + o_ent) : NULL;
    if (!cfg_enabled || !ent || !(ent[o_kind] & m_actor)) return o_can(ext);
    int crewless = ent_has(ent, cfg_crewless), unarmed = ent_has(ent, cfg_unarmed);
    if (!crewless && !unarmed) return o_can(ext);
    InterlockedIncrement(&g_relaxed);
    uint8_t *wpy = *(uint8_t **)(ent + o_weaponry);
    uint8_t *weapon = wpy ? f_main(wpy) : NULL;
    *(uint8_t **)(ext + o_cache) = weapon;                       /* what the original writes */
    int gun = weapon != NULL || unarmed;
    int crew;
    if (crewless) crew = !cfg_need_op || !o_opflags || (*(uint32_t *)(ent + o_opflags) & m_op);
    else {
        uint8_t *pl = *(uint8_t **)(ent + o_placer);
        crew = pl && *(uint8_t **)(pl + o_pbeg) != *(uint8_t **)(pl + o_pend);
    }
    int ready = gun && crew ? (f_ready(ext) != 0) : -1;
    uint8_t r = (uint8_t)(ready == 1);
    note(ent, crewless, unarmed, weapon != NULL, crew, ready, r);
    return r;
}

static int swap_slot(void **slot, void *fn, void **orig)
{
    DWORD old;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) return 0;
    *orig = *slot;
    *slot = fn;
    VirtualProtect(slot, 8, old, &old);
    return 1;
}

/* ---------------------------------------------------------------- config */
static void read_word(const char *ini, const char *key, char *dst)
{
    char buf[CLEN];
    GetPrivateProfileStringA(SL_SECT, key, dst, buf, sizeof buf, ini);
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) buf[--n] = 0;
    strcpy(dst, buf);                                             /* empty = that opt-in is off */
}
static void load_ini(const char *ini)
{
    cfg_enabled = GetPrivateProfileIntA(SL_SECT, "Enabled", 1, ini);
    cfg_log     = GetPrivateProfileIntA(SL_SECT, "Log", 0, ini);
    cfg_server  = GetPrivateProfileIntA(SL_SECT, "Server", 1, ini);
    cfg_need_op = GetPrivateProfileIntA(SL_SECT, "RequireOperatable", 1, ini);
    read_word(ini, "CrewlessWord", cfg_crewless);
    read_word(ini, "UnarmedWord", cfg_unarmed);
}

#ifndef SL_TEST
static void install(int is_server)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM SmokeLauncher %s] NOT installed: %s", SL_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM SmokeLauncher %s] Enabled=0: not installed", SL_VERSION); return; }
    if (is_server && !cfg_server) { logf_("[GEM SmokeLauncher %s] Server=0: not installed in the server", SL_VERSION); return; }
    if (cfg_need_op && g_op_err) {
        logf_("[GEM SmokeLauncher %s] note: %s; RequireOperatable ignored (crewless vehicles need nothing aboard)", SL_VERSION, g_op_err);
        o_opflags = 0;
    }
    if (!swap_slot(&g_vt[9], (void *)sl_can, (void **)&o_can)) { logf_("[GEM SmokeLauncher %s] NOT installed: vtable write failed (%lu)", SL_VERSION, GetLastError()); return; }
    logf_("[GEM SmokeLauncher %s] installed | CanDeploy exe+0x%llX (vtable exe+0x%llX slot 9) main weapon exe+0x%llX item+cooldown exe+0x%llX | "
          "entity +0x%X weaponry +0x%X placer +0x%X (humans +0x%X) operatable +0x%X mask 0x%X | tags +0x%X def +0x%X props +0x%X | "
          "CrewlessWord=%s UnarmedWord=%s RequireOperatable=%d Log=%d",
          SL_VERSION, OFF(o_can), OFF(g_vt), OFF(f_main), OFF(f_ready), o_ent, o_weaponry, o_placer, o_pbeg, o_opflags, m_op,
          o_tags, o_def, o_props, cfg_crewless[0] ? cfg_crewless : "(off)", cfg_unarmed[0] ? cfg_unarmed : "(off)", cfg_need_op, cfg_log);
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
        if (_strnicmp(nm, "call_to_arms", 12)) return TRUE;
        int server = strstr(nm, "_server") != NULL;
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_ed") ? "_editor" : (server ? "_server" : ""));
        load_ini(ini);
        install(server);
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
static __attribute__((aligned(16))) uint8_t t_ext[0x500], t_ent[0x2000], t_def[0x1000], t_wpy[0x100], t_pl[0x100],
    t_tags[4][0x60], t_props[4][0x60];
static uint16_t t_seats[4];
static int g_orig_calls, g_ready_calls, g_ready_ret = 1;
static uint8_t *g_main_ret;
static uint8_t fake_orig(uint8_t *e) { (void)e; g_orig_calls++; return 0; }
static uint8_t fake_ready(uint8_t *e) { (void)e; g_ready_calls++; return (uint8_t)g_ready_ret; }
static uint8_t *fake_main(uint8_t *w) { (void)w; return g_main_ret; }
static void set_tag(uint8_t *t, const char *name)
{
    MsString *s = (MsString *)(t + 0x40);
    memset(t, 0, 0x60);
    s->size = strlen(name);
    if (s->size < 16) { memcpy(s->u.buf, name, s->size + 1); s->cap = 15; }
    else { s->u.ptr = (char *)name; s->cap = 63; }
}
static void set_vec(uint8_t *obj, uint32_t off, uint8_t (*tags)[0x60], int n)
{
    *(uint8_t **)(obj + off) = n ? tags[0] : NULL;
    *(uint8_t **)(obj + off + 8) = n ? tags[0] + 0x60 * n : NULL;
}

int main(int argc, char **argv)
{
    int bad = 0;
    /* hand-read on 1.068: game CanDeploy 0x127450 / Main 0x81B0C0 / Ready 0x127070,
       editor 0xCF6D0 / 0x695640 / 0xCF2C0, server 0xCEC80 / 0x62D940 / 0xCE8A0 */
    static const struct { const char *exe; unsigned long long can, mainf, ready; } want[] = {
        { "call_to_arms.exe", 0x127450, 0x81B0C0, 0x127070 },
        { "call_to_arms_ed.exe", 0xCF6D0, 0x695640, 0xCF2C0 },
        { "call_to_arms_server.exe", 0xCEC80, 0x62D940, 0xCE8A0 },
    };
    for (int a = 1; a < argc; a++) {
        HMODULE m = LoadLibraryExA(argv[a], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[a], GetLastError()); bad = 1; continue; }
        const char *err = find_all((uint8_t *)m);
        if (err) { printf("%s: FAIL %s\n", argv[a], err); bad = 1; FreeLibrary(m); continue; }
        printf("%s:\n  vtable exe+0x%llX, CanDeploy exe+0x%llX, Deploy exe+0x%llX, main weapon exe+0x%llX, item+cooldown exe+0x%llX\n"
               "  entity +0x%X kind +0x%X&%u weaponry +0x%X cache +0x%X placer +0x%X humans +0x%X..+0x%X\n"
               "  operatable %s +0x%X mask 0x%X | tags +0x%X def +0x%X props +0x%X\n",
               argv[a], OFF(g_vt), OFF(g_vt[9]), OFF(g_vt[10]), OFF(f_main), OFF(f_ready), o_ent, o_kind, m_actor, o_weaponry,
               o_cache, o_placer, o_pbeg, o_pend, g_op_err ? g_op_err : "found", o_opflags, m_op, o_tags, o_def, o_props);
        const char *nm = strrchr(argv[a], '\\'); nm = nm ? nm + 1 : argv[a];
        const char *nm2 = strrchr(nm, '/'); nm = nm2 ? nm2 + 1 : nm;
        int ok = o_ent == 0x18 && o_kind == 0x30 && m_actor == 2 && o_weaponry == 0xDD8 && o_cache == 0x488 && o_placer == 0x568 &&
                 o_pbeg == 0x10 && o_pend == 0x18 && !g_op_err && o_opflags == 0xDB4 && m_op == 0x100 &&
                 o_tags == 0x4E8 && o_def == 0x548 && o_props == 0x330;
        for (size_t i = 0; i < sizeof want / sizeof *want; i++)
            if (!_stricmp(nm, want[i].exe) && (OFF(g_vt[9]) != want[i].can || OFF(f_main) != want[i].mainf || OFF(f_ready) != want[i].ready)) ok = 0;
        if (!ok) { printf("  FAIL values differ from the ones read by hand on 1.068\n"); bad = 1; }
        FreeLibrary(m);
    }

    /* rule on fake objects */
    o_ent = 0x18; o_kind = 0x30; m_actor = 2; o_weaponry = 0xDD8; o_cache = 0x488; o_placer = 0x568; o_pbeg = 0x10; o_pend = 0x18;
    o_opflags = 0xDB4; m_op = 0x100; o_tags = 0x4E8; o_def = 0x548; o_props = 0x330; cfg_log = 1;
    o_can = fake_orig; f_ready = fake_ready; f_main = fake_main;
    *(uint8_t **)(t_ext + o_ent) = t_ent;
    *(uint8_t **)(t_ent + o_weaponry) = t_wpy;
    *(uint8_t **)(t_ent + o_placer) = t_pl;
    *(uint8_t **)(t_ent + o_def) = t_def;
    static uint8_t a_weapon[8];
    set_tag(t_tags[0], "vehicle"); set_tag(t_tags[1], "smoke_crewless"); set_tag(t_tags[2], "smoke_unarmed");
    set_tag(t_props[0], "tank"); set_tag(t_props[1], "smoke_crewless"); set_tag(t_props[2], "smoke_unarmed_x");
    set_tag(t_props[3], "smoke_unarmed");
    struct { const char *what; int actor, tagv, tagn, propv, propn, weapon, seats, op, ready, want, want_orig; } st[] = {
        /*                                        actor tags        props       gun seat op rdy  want orig */
        { "plain tank -> original",                 1, 0, 1,        0, 1,        1, 1,  1, 1,  0, 1 },
        { "not an actor -> original",               0, 1, 1,        0, 0,        0, 0,  1, 1,  0, 1 },
        { "crewless (tag), operatable, ready",      1, 1, 1,        0, 0,        1, 0,  1, 1,  1, 0 },
        { "crewless (prop), operatable, ready",     1, 0, 0,        1, 1,        1, 0,  1, 1,  1, 0 },
        { "crewless, not operatable",               1, 1, 1,        0, 0,        1, 0,  0, 1,  0, 0 },
        { "crewless, no item / cooldown",           1, 1, 1,        0, 0,        1, 0,  1, 0,  0, 0 },
        { "crewless but no gun (needs unarmed)",    1, 1, 1,        0, 0,        0, 0,  1, 1,  0, 0 },
        { "unarmed (tag), crew aboard",             1, 2, 1,        0, 0,        0, 1,  0, 1,  1, 0 },
        { "unarmed (prop), crew aboard",            1, 0, 0,        3, 1,        0, 1,  0, 1,  1, 0 },
        { "unarmed, nobody aboard",                 1, 2, 1,        0, 0,        0, 0,  1, 1,  0, 0 },
        { "prop prefix only (smoke_unarmed_x)",     1, 0, 0,        2, 1,        0, 1,  1, 1,  0, 1 },
        { "crewless + unarmed, operatable",         1, 1, 2,        0, 0,        0, 0,  1, 1,  1, 0 },
    };
    for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
        t_ent[o_kind] = st[i].actor ? 2 : 0;
        set_vec(t_ent, o_tags, t_tags + st[i].tagv, st[i].tagn);
        set_vec(t_def, o_props, t_props + st[i].propv, st[i].propn);
        g_main_ret = st[i].weapon ? a_weapon : NULL;
        *(uint16_t **)(t_pl + o_pbeg) = t_seats; *(uint16_t **)(t_pl + o_pend) = t_seats + st[i].seats;
        *(uint32_t *)(t_ent + o_opflags) = st[i].op ? 0x100 | 0x20000 : 0x20000;
        g_ready_ret = st[i].ready; g_orig_calls = 0;
        memset(t_ext + o_cache, 0xCC, 8);
        uint8_t r = sl_can(t_ext);
        int ok = r == st[i].want && (g_orig_calls == 1) == st[i].want_orig;
        if (!st[i].want_orig && *(uint8_t **)(t_ext + o_cache) != g_main_ret) ok = 0;
        printf("  %-40s %-9s orig %d %s\n", st[i].what, r ? "SMOKE" : "no smoke", g_orig_calls, ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    /* RequireOperatable=0: crewless needs nothing */
    cfg_need_op = 0;
    set_vec(t_ent, o_tags, t_tags + 1, 1); set_vec(t_def, o_props, t_props, 0);
    g_main_ret = a_weapon; *(uint32_t *)(t_ent + o_opflags) = 0; g_ready_ret = 1;
    int ok = sl_can(t_ext) == 1;
    printf("  %-40s %s\n", "RequireOperatable=0, not operatable", ok ? "OK" : "FAIL");
    if (!ok) bad = 1;
    cfg_need_op = 1;
    /* empty word = that opt-in off */
    cfg_crewless[0] = 0; g_orig_calls = 0;
    *(uint32_t *)(t_ent + o_opflags) = 0x100;
    ok = sl_can(t_ext) == 0 && g_orig_calls == 1;
    printf("  %-40s %s\n", "CrewlessWord empty -> original", ok ? "OK" : "FAIL");
    if (!ok) bad = 1;
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
