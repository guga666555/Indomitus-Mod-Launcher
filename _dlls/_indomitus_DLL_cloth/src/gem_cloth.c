/* GEM Cloth 0.5.1 - cloth capes / skirts: a particle grid per cloth piece drives a chain of bones every quant
 * (Call to Arms: Gates of Hell, GEM 2, game exe 1.069; editor too; the dedicated server is left alone)
 *
 * A cloth piece is named in the ini ([Piece.<name>]). Its bones live in the unit's mdl: Cols columns of
 * Rows + 1 bones, "<Bones>_c<c>_r<r>", r0 a child of one bone ("basis" for the GK cape, the anchor itself for
 * the UM cape), each r a child of r - 1, r = Rows a mesh-less tip (the hem). Bone origins = the particles;
 * rows 0 .. PinRows-1 are pinned to the Anchor bone. The cloth mesh is skinned to bones r0 .. Rows-1
 * (2 bones a vertex, one palette of <= 25).
 * Skins= (0.2): the piece only runs on humans (eHuman) whose skin name (eHuman::SetSkin's std::string) is in
 * the list; for bones that every human carries (the UM cape: the marine rig is in every human skeleton).
 * Humans that do not match yet are re-checked each time the map sweep comes round (the skin can be set later).
 * Up to 48 names (0.4); a name ending in * matches every skin that starts with the rest (sm_dw_tactical_mk7_*).
 * Retry (0.3.1): a unit whose cloth bones are not writable yet (bone flag 0x4 clear) or whose first write the
 * engine refuses is tried again later (0.5 s, doubling to 4 s, battle time) instead of left alone for good
 * (editor, Dec 18 2026: a GK commander had the flag clear when the dll first saw it, set a little later).
 * 0.4 (Dec 18 2026): several pieces on one unit (cape + tabard, cape + drapes; one instance per piece, MaxUnits counts
 * instances); BodyDamp= per piece damps the cloth's velocity relative to the body (heavy cloth that follows the body
 * instead of flying back when the unit starts to run; Damp= still damps relative to the ground); ResetJump= in
 * [Cloth]: a pinned row that moves more than that many units (x the anchor scale) in one quant (teleport) re-settles
 * the piece where the unit now is.
 * 0.5 (Dec 18 2026, Alex: "can you disable cloth physics on death"): a dead man's cloth (and a downed man's, OffWhenDowned=1)
 * goes back to its modelled shape on the anchor over OffBlend seconds, then the dll lets go of it (the bones keep that
 * rest pose, rigid on the body like a unit without the dll) and frees its slot. Dead = the man's vitality flags
 * (bit 0 dead, bit 3 dead pending; bit 2 downed), read at the offsets the engine's own {if dead} test uses (found from
 * its code: [[man+0x578]+0x18]+0x174 in 1.069). A dead man is never taken again; a downed one is when he is revived.
 * 0.5.1 (Dec 18 2026, Alex: "can we have the clothes just freeze after 2s so they keep a cool look"): OffFreeze=1 (default):
 * the cloth of a dead / downed man runs on for OffDelay seconds (it falls with him), then freezes where it is: the dll
 * stops stepping it and the bones keep the last locals it wrote (rigid on the body from then on). For 1 s after the
 * freeze the dll checks that nothing else rewrites those locals (puts them back if so) before it frees a dead man's
 * slot; if the engine ever does, the corpse keeps its slot and the locals are put back every quant (logged). A
 * downed man keeps his slot while frozen and his cloth runs on from the frozen shape when he is revived.
 * OffFreeze=0 = 0.5: after OffDelay, back to the rest shape over OffBlend seconds, then let go.
 *
 * Every quant, right after the engine's animation stage ("scene:quant.anim": the loop over every
 * eAnimationSystem, then a registry compaction call; the dll redirects that second call to a stub that
 * runs the original and then the cloth tick), the dll
 *   - finds new entities whose skeleton (entity +0xB0) has bone "<Bones>_c0_r0" (eBone::Find), by walking
 *     the engine's id -> entity map: the newest ids every quant, a slow sweep over the rest;
 *   - per cloth instance: checks it is alive (map lookup by id, same entity, same skeleton, bone links),
 *     steps the particles (position-based dynamics: gravity, air drag, damping, distance constraints,
 *     capsule collision against body bones, a floor) at a fixed rate (Hz) with the pinned row following
 *     the anchor, then writes each cloth bone's local matrix with the engine's own setter
 *     (eBone::SetLocal, double version), which marks the bone and its children dirty the normal way.
 * Bones are never written outside that quant step (the render reads bone worlds at scene paint).
 *
 * Wind (0.3): the map's wind, the one the trees sway by. eWindParameters' apply method copies the current
 * environment's {wind} block into globals for the foliage shader (direction normalised in xy, main_strength
 * x 0.5); the dll reads them every quant. Air velocity at a particle = direction x WindSpeed x main_strength x
 * the piece's Wind x a gust factor (slow noise that rolls across the map downwind) + a flutter that runs down
 * the cloth; the drag term pulls the particles toward it (v += -Drag (v - wind) dt).
 * Time = the battle clock (ms; a pause stops the cloth), clamped to 100 ms a quant.
 * Rest data of a piece (particles, frames) comes from the bones of the first unit found (untouched then);
 * every unit of a piece must share that bone layout. AnchorRest = the anchor's rest in the space of the r0
 * bones' parent (the generator writes it: _tools\cloth_proto\make_gk_cloth.py).
 *
 * Build: build.bat   Offline test (finders on the three exes, then a fake skeleton: math + timing): build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CL_VERSION "0.5.1"
#define CL_SECT    "Cloth"

/* eBone layout (1.069, dll_hooks.md "eBone"; editor + server identical: the setters' code matches byte for byte) */
#define B_FLAGS   0x10      /* u16: 0x1 world dirty, 0x4 local may be set */
#define B_LOCALD  0x48      /* double[12] local, Matrix34 order (rows = axis images, row 3 = position) */
#define B_WORLDD  0xD8      /* double[12] world */
#define B_PARENT  0x138
#define NAME_SIZE 0x80      /* engine name object = 0x60 bytes; never copied, never destroyed */

#define MAXC   8
#define MAXR   8
#define MAXP   (MAXC * (MAXR + 1))
#define MAXCON 600
#define MAXCAP 16
#define MAXPIECE 16
#define MAXSKIN 48
#define SKIN_LEN 64

static int cfg_enabled = 1, cfg_log = 1, cfg_maxlines = 200, cfg_hz = 240, cfg_iters = 4, cfg_maxsub = 12,
           cfg_maxinst = 64, cfg_sweep = 256, cfg_settle = 120, cfg_stats = 60, cfg_wind = 1;
static float cfg_windSpeed = 350.0f, cfg_gust = 0.5f, cfg_gustPeriod = 7.0f, cfg_flutter = 0.5f, cfg_jump = 100.0f;
static int cfg_offDead = 1, cfg_offDowned = 1, cfg_offFreeze = 1;   /* 0.5, 0.5.1 */
static float cfg_offBlend = 0.3f, cfg_offDelay = 2.0f;
#define FROZEN_CHECK 1.0f                                /* 0.5.1: seconds a dead man's frozen bones are watched before his slot is freed */
static char g_ini[MAX_PATH];

/* ---------------------------------------------------------------- log */
static char   g_logpath[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;
static LONG   g_lines;
static void logf_(const char *fmt, ...)
{
    char buf[640];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 3) n = (int)sizeof buf - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
#ifdef CL_TEST
    fwrite(buf, 1, (size_t)n, stdout); fflush(stdout);
#else
    if (g_log == INVALID_HANDLE_VALUE && g_logpath[0])
        g_log = CreateFileA(g_logpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_log == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(g_log, buf, (DWORD)n, &w, NULL);
#endif
}
#define LOGN(...) do { if (cfg_log && InterlockedIncrement(&g_lines) <= cfg_maxlines) logf_(__VA_ARGS__); } while (0)

/* ---------------------------------------------------------------- PE helpers (GEM Teleport core.c) */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data, g_pdata;
static uint8_t *g_base;
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

static int get_sections(uint8_t *base)
{
    g_base = base;
    memset(&g_text, 0, sizeof g_text); g_rdata = g_data = g_pdata = g_text;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
        else if (!strncmp((char *)sh[i].Name, ".pdata", 8)) g_pdata = s;
    }
    return g_text.p && g_rdata.p && g_data.p && g_pdata.p;
}
static int in_text(const void *a)  { return (uint8_t *)a >= g_text.p  && (uint8_t *)a < g_text.p  + g_text.n; }
static int in_data(const void *a)  { return (uint8_t *)a >= g_data.p  && (uint8_t *)a < g_data.p  + g_data.n; }
typedef struct { uint32_t b, e, u; } Rtf;
static const Rtf *rtf_find(uint32_t rva)
{
    const Rtf *a = (const Rtf *)g_pdata.p; size_t lo = 0, hi = g_pdata.n / sizeof(Rtf);
    while (lo < hi) { size_t m = (lo + hi) / 2; if (rva < a[m].b) hi = m; else if (rva >= a[m].e) lo = m + 1; else return &a[m]; }
    return NULL;
}
static const Rtf *rtf_primary(const Rtf *f)
{
    for (int guard = 0; f && guard < 8; guard++) {
        if (f->u & 1) { f = (const Rtf *)(g_base + (f->u & ~1u)); continue; }
        const uint8_t *ui = g_base + f->u;
        if (!((ui[0] >> 3) & 4)) return f;
        f = (const Rtf *)(ui + 4 + ((ui[2] + 1) & ~1) * 2);
    }
    return f;
}
static uint32_t func_of(const void *a)
{
    if ((const uint8_t *)a < g_base) return 0;
    const Rtf *f = rtf_primary(rtf_find((uint32_t)((const uint8_t *)a - g_base)));
    return f ? f->b : 0;
}
static uint8_t *find_bytes(uint8_t *p, size_t n, const uint8_t *pat, size_t m)
{
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++) if (p[i] == pat[0] && !memcmp(p + i, pat, m)) return p + i;
    return NULL;
}
static uint8_t *find_cstr(const char *s)
{
    size_t m = strlen(s) + 1;
    for (uint8_t *p = g_rdata.p; (p = find_bytes(p, (size_t)(g_rdata.p + g_rdata.n - p), (const uint8_t *)s, m)); p++)
        if (p == g_rdata.p || p[-1] == 0) return p;
    return NULL;
}
static uint8_t *rip_target(const uint8_t *p, int len) { return (uint8_t *)p + len + *(const int32_t *)(p + len - 4); }
static uint8_t *next_call(uint8_t *p, size_t window, uint8_t **site)
{
    for (size_t i = 0; i < window; i++)
        if (p[i] == 0xE8) { uint8_t *t = p + i + 5 + *(int32_t *)(p + i + 1); if (in_text(t)) { if (site) *site = p + i; return t; } }
    return NULL;
}
static uint8_t *find_lea_to(const void *want, int which)
{
    int k = 0;
    for (size_t i = 0; i + 7 <= g_text.n; i++) {
        uint8_t *f = g_text.p + i;
        if ((f[0] & 0xF8) != 0x48 || f[1] != 0x8D || (f[2] & 0xC7) != 0x05) continue;
        if (rip_target(f, 7) == want && k++ == which) return f;
    }
    return NULL;
}
static uint8_t *find_rip_ref(uint8_t *from, size_t n, const void *want)
{
    for (size_t i = 0; i + 6 <= n; i++) {
        size_t j = i;
        if ((from[j] & 0xF0) == 0x40) j++;
        uint8_t op = from[j];
        if (op != 0x8D && op != 0x8B && op != 0x89 && op != 0x39 && op != 0x3B && op != 0x83) continue;
        if ((from[j + 1] & 0xC7) != 0x05) continue;
        uint8_t *t = from + j + 6 + *(int32_t *)(from + j + 2);
        if (op == 0x83) t += 1;
        if (t == want) return from + i;
    }
    return NULL;
}
static size_t parse_pat(const char *s, uint8_t *b, uint8_t *m)
{
    size_t n = 0;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { b[n] = 0; m[n] = 0; } else { b[n] = (uint8_t)strtoul(s, NULL, 16); m[n] = 1; }
        n++; s += 2;
    }
    return n;
}
static uint8_t *scan(uint8_t *p, size_t n, const char *pat, int *count)
{
    uint8_t b[128], m[128], *first = NULL; size_t k = parse_pat(pat, b, m);
    if (count) *count = 0;
    if (k > n) return NULL;
    for (size_t i = 0; i + k <= n; i++) {
        if (p[i] != b[0]) continue;
        size_t j = 1;
        while (j < k && (!m[j] || p[i + j] == b[j])) j++;
        if (j < k) continue;
        if (!first) first = p + i;
        if (!count) break;
        ++*count;
    }
    return first;
}

/* ---------------------------------------------------------------- engine functions */
typedef void *(*NameCtorFn)(void *name, const char *s);
typedef uint8_t *(*FindFn)(uint8_t *root, const void *name);
typedef void (*SetLocalDFn)(uint8_t *bone, const double *m, char noStamp);
typedef void (*UpdateFn)(uint8_t *bone);
static NameCtorFn  g_nameCtor;
static FindFn      g_find;
static SetLocalDFn g_setLocalD;
static UpdateFn    g_update;
static uint8_t    *g_site, *g_siteOrig;     /* the redirected call (E8) after the anim loop, its target before */
static uint32_t    g_skelOff;               /* entity -> skeleton (root bone) */
typedef struct MapNode { struct MapNode *left, *parent, *right; uint8_t color, isnil, pad[6]; uint32_t key, pad2; uint8_t *val; } MapNode;
static MapNode   **g_entMap;
static volatile uint32_t *g_simClk;
static uint8_t    *g_humanVt;               /* eHuman's vtable (RTTI) */
static uint32_t    g_skinOff;               /* eHuman -> skin name (MSVC std::string) */
static uint32_t    g_vExt, g_vVit, g_vFlags;  /* 0.5: man -> extender block -> eVitalityExtender -> flags (0 = not found) */

/* SetLocal (double): mov [rsp+8],rbx; push rdi; sub rsp,50; test byte [rcx+10],4; movzx edi,r8b; mov rbx,rcx; je;
   movups [rdx] -> [rcx+48] ... */
#define PAT_SETLOCALD "48 89 5C 24 08 57 48 83 EC 50 F6 41 10 04 41 0F B6 F8 48 8B D9 74 70 0F 10 02 0F 11 41 48 0F 10 4A 10 0F 11 49 58 0F 10 42 20"
/* Update: world_d (+0xD8) = local_d (+0x48) x parent world */
#define PAT_UPDATE    "48 89 5C 24 08 57 48 81 EC 80 00 00 00 0F 10 41 48 48 8D 99 D8 00 00 00 48 8B F9 48 8B D3 0F 11 03 0F 10 49 58 0F 11 4B 10"
/* Find(root, name): ... lea rcx,[rsp+20]; call NameEq; mov rsi,[rsp+80]; test al,al; cmovne rsi,rdi; mov [rsp+80],rsi; test rsi,rsi; jne */
#define PAT_FIND      "48 8B B4 24 80 00 00 00 84 C0 48 0F 45 F7 48 89 B4 24 80 00 00 00 48 85 F6 75"
/* after "scene:quant.anim": call Compact; call Registry; loop calling every eAnimationSystem's Quant; call Compact */
#define PAT_ANIMLOOP  "E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 78 08 48 8B 18 48 3B DF 74 ?? 48 8B 0B 48 85 C9 74 ?? 48 8B 01 FF 50 10 48 83 C3 08 48 3B DF 75 ?? E8"

static uint8_t *static_tag(const char *name)
{
    uint8_t *s = find_cstr(name), *glob = NULL;
    if (!s) return NULL;
    for (uint8_t *p = g_text.p; p + 14 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || rip_target(p, 7) != s) continue;
        if (p[7] != 0x48 || p[8] != 0x8D || p[9] != 0x0D) continue;
        uint8_t *g = rip_target(p + 7, 7);
        if (!in_data(g)) continue;
        if (glob && glob != g) return NULL;
        glob = g;
    }
    return glob;
}
/* id -> entity map (GEM Teleport 0.2.20): the recon set-up names the static Tags "no_select_visor" and "no_scavenge";
   its first call is FindEntityById: mov r8,[rip+MAP] ... cmp byte [rax+0x19],0 */
static const char *find_entity_map(void)
{
    uint8_t *a = static_tag("no_select_visor"), *b = static_tag("no_scavenge"); uint32_t fn = 0;
    if (!a || !b) return "entity map: static tags not found";
    for (int i = 0; ; i++) {
        uint8_t *p = find_lea_to(a, i);
        if (!p) break;
        uint32_t f = func_of(p);
        if (!f || f == fn) continue;
        if (!find_rip_ref(g_base + f, (size_t)(p - (g_base + f)), b)) continue;
        if (fn) return "entity map: recon set-up ambiguous";
        fn = f;
    }
    uint8_t *find = fn ? next_call(g_base + fn, 0x60, NULL) : NULL;
    static const uint8_t isnil[] = { 0x80, 0x78, 0x19, 0x00 };
    if (!find || find[0] != 0x4C || find[1] != 0x8B || find[2] != 0x05 || !find_bytes(find + 7, 0x20, isnil, 4) || !in_data(rip_target(find, 7)))
        return "entity map: FindEntityById not recognised";
    g_entMap = (MapNode **)rip_target(find, 7);
    return NULL;
}
/* battle clock (GEM BombBay find_sim_clock): the getter mov eax,[rip+clock]; ret behind the brain timers */
static void find_sim_clock(void)
{
    uint8_t *cg[8] = { 0 }; int cc[8] = { 0 }, n = 0, best = -1;
    for (uint8_t *p = g_text.p; p + 15 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x8B || p[1] != 0x9F || p[4] || p[5] || p[6] != 0xE8 || p[11] != 0x3B || p[12] != 0xC3 || p[13] != 0x0F || p[14] != 0x82) continue;
        uint8_t *t = p + 11 + *(int32_t *)(p + 7);
        if (!in_text(t) || t[0] != 0x8B || t[1] != 0x05 || t[6] != 0xC3) continue;
        uint8_t *g = t + 6 + *(int32_t *)(t + 2);
        int i = 0; while (i < n && cg[i] != g) i++;
        if (i == n) { if (n == 8) continue; cg[n++] = g; }
        cc[i]++;
    }
    for (int i = 0; i < n; i++) if (best < 0 || cc[i] > cc[best]) best = i;
    g_simClk = (best >= 0 && cc[best] >= 5 && in_data(cg[best])) ? (volatile uint32_t *)cg[best] : NULL;
}
/* a class's primary vtable: RTTI type descriptor (.data) -> its complete object locator with offset 0
   (.rdata: sig 1, offset 0, cd 0, TD rva, CHD rva, self rva) -> the vtable slot before the first method points
   at it. eHuman has no subclasses (game + editor RTTI, Dec 18 2026), so vtable == eHuman <=> a human. */
static uint8_t *find_vt(const char *nm)
{
    size_t nl = strlen(nm) + 1;
    uint8_t *td = NULL, *col = NULL, *vt = NULL;
    for (uint8_t *p = g_data.p; p < g_data.p + g_data.n && (p = find_bytes(p, (size_t)(g_data.p + g_data.n - p), (const uint8_t *)nm, nl)); p++) {
        if (td) return NULL;
        td = p - 16;
    }
    if (!td) return NULL;
    uint32_t tdr = (uint32_t)(td - g_base);
    for (uint8_t *q = g_rdata.p; q + 24 <= g_rdata.p + g_rdata.n; q += 4) {
        const uint32_t *d = (const uint32_t *)q;
        if (d[0] != 1 || d[1] != 0 || d[2] != 0 || d[3] != tdr || d[5] != (uint32_t)(q - g_base)) continue;
        if (col) return NULL;
        col = q;
    }
    if (!col) return NULL;
    for (uint8_t *q = g_rdata.p; q + 16 <= g_rdata.p + g_rdata.n; q += 8) {
        if (*(uint8_t **)q != col) continue;
        if (vt) return NULL;
        vt = q + 8;
    }
    return vt && in_text(*(uint8_t **)vt) ? vt : NULL;
}
/* map wind: eWindParameters' "apply" method (vtable slot 4; game 0xA73CE0, editor 0x8F40D0) copies the current
   environment's {wind} block into globals for the foliage shader: the direction normalised in xy (x, y; (1, 0)
   when it is 0 0), main_strength x 0.5, detail_strength, height_amplification. Stores, in order:
   movss [dirX],xmm6; movss [dirY],xmm7; movss [main],xmm0 (after movss xmm0,[rbx+80h]; mulss 0.5) ... */
static volatile float *g_windDir, *g_windMain;
static void find_wind(void)
{
    g_windDir = g_windMain = NULL;
    uint8_t *vt = find_vt(".?AUeWindParameters@Environment@Scene@@");
    if (!vt) return;
    uint8_t *fn = ((uint8_t **)vt)[4];
    static const uint8_t ld[] = { 0xF3, 0x0F, 0x10, 0x71, 0x74 }, ldm[] = { 0xF3, 0x0F, 0x10, 0x83, 0x80, 0x00, 0x00, 0x00 };
    if (!in_text(fn) || !find_bytes(fn, 0x30, ld, sizeof ld)) return;
    uint8_t *st[8]; int n = 0;
    for (uint8_t *p = fn; p < fn + 0xD0 && n < 8; p++)
        if (p[0] == 0xF3 && p[1] == 0x0F && p[2] == 0x11 && (p[3] & 0xC7) == 0x05) st[n++] = p;
    if (n < 3 || st[0][3] != 0x35 || st[1][3] != 0x3D) return;               /* xmm6 -> dirX, xmm7 -> dirY */
    uint8_t *dx = rip_target(st[0], 8), *dy = rip_target(st[1], 8), *mn = rip_target(st[2], 8);
    if (dy != dx + 4 || !find_bytes(st[1], (size_t)(st[2] - st[1]), ldm, sizeof ldm)) return;
    if (!in_data(dx) || !in_data(mn)) return;
    g_windDir = (volatile float *)dx; g_windMain = (volatile float *)mn;
}
/* eHuman::SetSkin (the user of "Undefined skin ... for breed ..." that starts with lea rbx,[rcx+D] and then
   tests the copied string's size, cmp qword [rdi+D+0x10],0): D = the skin name, 0x14C0 in game + editor 1.069 */
static uint32_t find_skin_off(void)
{
    uint8_t *s = find_cstr("Undefined skin \"%1%\" for breed \"%2%\"");
    uint32_t found = 0;
    if (!s) return 0;
    for (int i = 0; i < 16; i++) {
        uint8_t *p = find_lea_to(s, i);
        if (!p) break;
        uint32_t f = func_of(p);
        if (!f) continue;
        uint8_t *fn = g_base + f;
        for (int j = 0; j < 0x30; j++) {
            if (fn[j] != 0x48 || fn[j + 1] != 0x8D || fn[j + 2] != 0x99) continue;
            uint32_t d = *(uint32_t *)(fn + j + 3), d2 = d + 0x10;
            if (d < 0x200 || d > 0x8000) continue;
            uint8_t want[8] = { 0x48, 0x83, 0xBF, 0, 0, 0, 0, 0x00 };
            memcpy(want + 3, &d2, 4);
            if (!find_bytes(fn + j, 0x60, want, 8)) continue;
            if (found && found != d) return 0;
            found = d;
        }
    }
    return found;
}

/* 0.5: the engine's {if dead} test (eCondition_Dead slot 3), byte for byte in all three 1.069 exes:
   test r8,r8; je; mov rax,[r8+EXT]; mov rcx,[rax+VIT]; test rcx,rcx; je; test byte [rcx+FLAGS],1; je; mov al,1; ret; xor al,al; ret
   (GEM Forcefield 0.3.1 SIG_DEAD); the three offsets are read from it */
#define PAT_DEAD "4D 85 C0 74 ?? 49 8B 80 ?? ?? ?? ?? 48 8B 48 ?? 48 85 C9 74 ?? F6 81 ?? ?? ?? ?? 01 74 03 B0 01 C3 32 C0 C3"
static void find_dead_test(void)
{
    int n;
    g_vExt = g_vVit = g_vFlags = 0;
    uint8_t *p = scan(g_text.p, g_text.n, PAT_DEAD, &n);
    if (n != 1) return;
    uint32_t e = *(uint32_t *)(p + 8), v = p[15], f = *(uint32_t *)(p + 23);
    if (e < 0x100 || e > 0x4000 || (e & 7) || v > 0x78 || (v & 7) || f < 0x20 || f > 0x1000) return;
    g_vExt = e; g_vVit = v; g_vFlags = f;
}

static const char *find_all(uint8_t *base)
{
    int n;
    g_nameCtor = NULL; g_find = NULL; g_setLocalD = NULL; g_update = NULL; g_site = g_siteOrig = NULL; g_skelOff = 0; g_entMap = NULL;
    g_humanVt = NULL; g_skinOff = 0;
    if (!get_sections(base)) return "sections not found";
    /* the hook site */
    uint8_t *s = find_cstr("scene:quant.anim"), *lea = s ? find_lea_to(s, 0) : NULL;
    if (!lea || find_lea_to(s, 1)) return "scene:quant.anim stage not found (string / lea)";
    uint8_t *loop = scan(lea + 7, 0x60, PAT_ANIMLOOP, NULL);
    if (!loop) return "animation stage loop not recognised";
    uint8_t *compact = loop + 5 + *(int32_t *)(loop + 1);
    g_site = loop + 45;                                  /* the second compaction call (game exe+0xA39F3E) */
    g_siteOrig = g_site + 5 + *(int32_t *)(g_site + 1);
    if (!in_text(compact)) return "animation stage: compaction call outside .text";
    /* SetLocal (double), Update, Find */
    uint8_t *p = scan(g_text.p, g_text.n, PAT_SETLOCALD, &n);
    if (n != 1) return n ? "SetLocal ambiguous" : "SetLocal not found";
    g_setLocalD = (SetLocalDFn)p;
    p = scan(g_text.p, g_text.n, PAT_UPDATE, &n);
    if (n != 1) return n ? "bone Update ambiguous" : "bone Update not found";
    g_update = (UpdateFn)p;
    p = scan(g_text.p, g_text.n, PAT_FIND, &n);
    if (n != 1) return n ? "bone Find ambiguous" : "bone Find not found";
    uint32_t f = func_of(p);
    static const uint8_t nameoff[] = { 0x48, 0x8D, 0x97, 0x88, 0x01, 0x00, 0x00 };     /* lea rdx,[rdi+0x188] (bone name) */
    if (!f || p - (g_base + f) > 0x60 || !find_bytes(g_base + f, (size_t)(p - (g_base + f)), nameoff, 7)) return "bone Find: function not recognised";
    g_find = (FindFn)(g_base + f);
    /* Name ctor: the call of the engine's static name inits (lea rdx,"text"; lea rcx,[global]; call ctor), by far the most common */
    uint8_t *ct[16] = { 0 }; int cn[16] = { 0 }, k = 0;
    for (uint8_t *q = g_text.p; q + 19 <= g_text.p + g_text.n; q++) {
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x15 || q[7] != 0x48 || q[8] != 0x8D || q[9] != 0x0D || q[14] != 0xE8) continue;
        uint8_t *t = rip_target(q + 14, 5);
        int i = 0; while (i < k && ct[i] != t) i++;
        if (i == k) { if (k == 16) continue; ct[k++] = t; }
        cn[i]++;
    }
    int b1 = -1, b2 = -1;
    for (int i = 0; i < k; i++) { if (b1 < 0 || cn[i] > cn[b1]) { b2 = b1; b1 = i; } else if (b2 < 0 || cn[i] > cn[b2]) b2 = i; }
    if (b1 < 0 || cn[b1] < 300 || (b2 >= 0 && cn[b1] < 4 * cn[b2]) || !in_text(ct[b1])) return "name constructor not found";
    g_nameCtor = (NameCtorFn)ct[b1];
    /* entity -> skeleton: the field most callers of Find read the root from (mov rcx,[reg+disp32] just before the call) */
    uint32_t od[8] = { 0 }; int oc[8] = { 0 }, no = 0, bo = -1;
    for (uint8_t *q = g_text.p + 24; q + 5 <= g_text.p + g_text.n; q++) {
        if (q[0] != 0xE8 || rip_target(q, 5) != (uint8_t *)g_find) continue;
        for (uint8_t *w = q - 24; w + 7 <= q; w++) {
            if ((w[0] != 0x48 && w[0] != 0x49) || w[1] != 0x8B || (w[2] & 0xF8) != 0x88 || (w[2] & 7) == 4) continue;
            uint32_t d = *(uint32_t *)(w + 3);
            int i = 0; while (i < no && od[i] != d) i++;
            if (i == no) { if (no == 8) continue; od[no++] = d; }
            oc[i]++;
        }
    }
    for (int i = 0; i < no; i++) if (bo < 0 || oc[i] > oc[bo]) bo = i;
    if (bo < 0 || oc[bo] < 40 || od[bo] < 0x40 || od[bo] > 0x400) return "entity skeleton offset not found";
    g_skelOff = od[bo];
    const char *e = find_entity_map();
    if (e) return e;
    find_sim_clock();
    g_humanVt = find_vt(".?AVeHuman@@");                /* both optional: without them pieces with Skins= stay off */
    g_skinOff = g_humanVt ? find_skin_off() : 0;
    if (!g_skinOff) g_humanVt = NULL;
    find_wind();                                        /* optional: no wind without it */
    find_dead_test();                                   /* optional: without it cloth stays on the dead (0.4) */
    if (g_siteOrig != compact) LOGN("note: the call after the animation stage already points elsewhere (exe+0x%llX, another dll): chained", OFF(g_siteOrig));
    return NULL;
}

/* ---------------------------------------------------------------- affine math (engine order: p' = p * M + t, rows = axes) */
typedef double Aff[12];
static void aff_mul(const double *a, const double *b, double *o)          /* a, then b (child local, then parent world) */
{
    double r[12];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++)
            r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j] + (i == 3 ? b[9 + j] : 0.0);
    memcpy(o, r, sizeof r);
}
static double det3(const double *m) { return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]); }
static int aff_inv(const double *a, double *o)
{
    double d = det3(a), r[12];
    if (fabs(d) < 1e-12) return 0;
    double id = 1.0 / d;
    r[0] = (a[4] * a[8] - a[5] * a[7]) * id; r[1] = (a[2] * a[7] - a[1] * a[8]) * id; r[2] = (a[1] * a[5] - a[2] * a[4]) * id;
    r[3] = (a[5] * a[6] - a[3] * a[8]) * id; r[4] = (a[0] * a[8] - a[2] * a[6]) * id; r[5] = (a[2] * a[3] - a[0] * a[5]) * id;
    r[6] = (a[3] * a[7] - a[4] * a[6]) * id; r[7] = (a[1] * a[6] - a[0] * a[7]) * id; r[8] = (a[0] * a[4] - a[1] * a[3]) * id;
    for (int j = 0; j < 3; j++) r[9 + j] = -(a[9] * r[j] + a[10] * r[3 + j] + a[11] * r[6 + j]);
    memcpy(o, r, sizeof r);
    return 1;
}
static void aff_pt(const double *m, const float *p, float *o)
{
    double x = p[0], y = p[1], z = p[2];
    o[0] = (float)(x * m[0] + y * m[3] + z * m[6] + m[9]);
    o[1] = (float)(x * m[1] + y * m[4] + z * m[7] + m[10]);
    o[2] = (float)(x * m[2] + y * m[5] + z * m[8] + m[11]);
}
/* frame of a segment: y down it, x across (side made orthogonal), z = s * x cross y; scaled by k; origin o */
static void seg_frame(const float *top, const float *bot, const float *side, double s, double k, double *M)
{
    double y[3] = { bot[0] - top[0], bot[1] - top[1], bot[2] - top[2] }, x[3] = { side[0], side[1], side[2] };
    double ny = sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]) + 1e-12;
    for (int i = 0; i < 3; i++) y[i] /= ny;
    double d = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
    for (int i = 0; i < 3; i++) x[i] -= y[i] * d;
    double nx = sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]) + 1e-12;
    for (int i = 0; i < 3; i++) x[i] /= nx;
    double z[3] = { s * (x[1] * y[2] - x[2] * y[1]), s * (x[2] * y[0] - x[0] * y[2]), s * (x[0] * y[1] - x[1] * y[0]) };
    for (int i = 0; i < 3; i++) { M[i] = k * x[i]; M[3 + i] = k * y[i]; M[6 + i] = k * z[i]; M[9 + i] = top[i]; }
}

/* ---------------------------------------------------------------- pieces */
typedef struct {
    char name[32], bones[48], anchor[48];
    int C, R, P, ncap, hasAR, nskins;              /* P = pinned rows */
    char skins[MAXSKIN][SKIN_LEN];
    double anchorRest[12];
    float grav, drag, damp, bodyDamp, margin, floorUp, k[5], windK;
    char capBone[MAXCAP][48]; float capA[MAXCAP][3], capB[MAXCAP][3], capR[MAXCAP];
    /* engine names (built at the first tick, on the quant thread) */
    int named;
    uint8_t (*bnames)[NAME_SIZE];                  /* C * (R + 1) */
    uint8_t (*anchorName), (*capNames)[NAME_SIZE];
    /* rest data, from the first unit found */
    int rest;
    float prest[MAXP][3];                          /* particles, anchor space */
    double Mb[MAXC * MAXR][12];                    /* rest bone in anchor space x inverse rest frame */
    int ncon; uint16_t ci[MAXCON], cj[MAXCON]; float cL[MAXCON], ck[MAXCON], cwi[MAXCON], cwj[MAXCON];   /* ck = stiffness / (wi + wj) */
    int nfree; uint8_t freeIdx[MAXP];              /* particles not pinned (r >= P) */
    int found, dropped;
} Piece;
static Piece g_piece[MAXPIECE];
static int g_npiece;

static float ini_f(const char *sec, const char *key, float def)
{
    char b[64];
    GetPrivateProfileStringA(sec, key, "", b, sizeof b, g_ini);
    return b[0] ? (float)strtod(b, NULL) : def;
}
static void load_pieces(void)
{
    char list[256], *tok, *ctx = NULL;
    GetPrivateProfileStringA(CL_SECT, "Pieces", "", list, sizeof list, g_ini);
    g_npiece = 0;
    for (tok = strtok_s(list, " ,", &ctx); tok && g_npiece < MAXPIECE; tok = strtok_s(NULL, " ,", &ctx)) {
        Piece *pc = &g_piece[g_npiece];
        memset(pc, 0, sizeof *pc);
        char sec[64], b[512];
        snprintf(pc->name, sizeof pc->name, "%s", tok);
        snprintf(sec, sizeof sec, "Piece.%s", tok);
        GetPrivateProfileStringA(sec, "Bones", "", pc->bones, sizeof pc->bones, g_ini);
        GetPrivateProfileStringA(sec, "Anchor", "", pc->anchor, sizeof pc->anchor, g_ini);
        pc->C = GetPrivateProfileIntA(sec, "Cols", 0, g_ini);
        pc->R = GetPrivateProfileIntA(sec, "Rows", 0, g_ini);
        pc->P = GetPrivateProfileIntA(sec, "PinRows", 1, g_ini);
        {
            static char sb[MAXSKIN * SKIN_LEN];
            char *c2 = NULL;
            int nsk = 0;
            GetPrivateProfileStringA(sec, "Skins", "", sb, sizeof sb, g_ini);
            for (char *sk = strtok_s(sb, " ,", &c2); sk; sk = strtok_s(NULL, " ,", &c2)) {
                nsk++;
                if (strlen(sk) >= SKIN_LEN) { logf_("piece %s: skin name too long, skipped: %s", tok, sk); continue; }
                if (pc->nskins < MAXSKIN) snprintf(pc->skins[pc->nskins++], SKIN_LEN, "%s", sk);
            }
            if (nsk > MAXSKIN) logf_("piece %s: %d skins listed, only the first %d are used (use name* for a family)", tok, nsk, MAXSKIN);
        }
        pc->grav = ini_f(sec, "Gravity", 196.2f); pc->drag = ini_f(sec, "Drag", 1.6f); pc->damp = ini_f(sec, "Damp", 0.4f);
        pc->bodyDamp = ini_f(sec, "BodyDamp", 0.0f); if (!(pc->bodyDamp >= 0.0f && pc->bodyDamp < 200.0f)) pc->bodyDamp = 0.0f;
        pc->margin = ini_f(sec, "Margin", 1.2f); pc->floorUp = ini_f(sec, "Floor", 0.6f); pc->windK = ini_f(sec, "Wind", 1.0f);
        GetPrivateProfileStringA(sec, "Stiffness", "1.0 0.6 0.12 0.04 0.04", b, sizeof b, g_ini);
        { char *q = b; for (int i = 0; i < 5; i++) pc->k[i] = (float)strtod(q, &q); }
        GetPrivateProfileStringA(sec, "AnchorRest", "", b, sizeof b, g_ini);
        if (b[0]) { char *q = b; for (int i = 0; i < 12; i++) pc->anchorRest[i] = strtod(q, &q); pc->hasAR = 1; }
        int nc = GetPrivateProfileIntA(sec, "Capsules", 0, g_ini);
        for (int i = 0; i < nc && pc->ncap < MAXCAP; i++) {
            char key[16]; snprintf(key, sizeof key, "Capsule%d", i);
            GetPrivateProfileStringA(sec, key, "", b, sizeof b, g_ini);
            char *q = b; while (*q == ' ') q++;
            char *e = q; while (*e && *e != ' ') e++;
            if (e == q || !*e) continue;
            int j = pc->ncap;
            snprintf(pc->capBone[j], sizeof pc->capBone[j], "%.*s", (int)(e - q), q);
            q = e;
            for (int t = 0; t < 3; t++) pc->capA[j][t] = (float)strtod(q, &q);
            for (int t = 0; t < 3; t++) pc->capB[j][t] = (float)strtod(q, &q);
            pc->capR[j] = (float)strtod(q, &q);
            pc->ncap++;
        }
        if (!pc->bones[0] || !pc->anchor[0] || pc->C < 2 || pc->C > MAXC || pc->R < 1 || pc->R > MAXR || !pc->hasAR
            || pc->P < 1 || pc->P > pc->R) {
            logf_("piece %s: bad ini section (Bones, Anchor, Cols 2-%d, Rows 1-%d, PinRows 1-Rows, AnchorRest are needed): skipped", tok, MAXC, MAXR);
            continue;
        }
        logf_("piece %s: bones %s_c<0-%d>_r<0-%d>, anchor %s, %d pinned row(s), %d capsules, %s%d skin(s)", pc->name, pc->bones,
              pc->C - 1, pc->R, pc->anchor, pc->P, pc->ncap, pc->nskins ? "humans with " : "any unit, ", pc->nskins);
        g_npiece++;
    }
}
static void name_pieces(void)
{
    for (int i = 0; i < g_npiece; i++) {
        Piece *pc = &g_piece[i];
        if (pc->named) continue;
        int nb = pc->C * (pc->R + 1);
        pc->bnames = _aligned_malloc((size_t)nb * NAME_SIZE, 16);
        pc->anchorName = _aligned_malloc(NAME_SIZE, 16);
        pc->capNames = _aligned_malloc((size_t)(pc->ncap ? pc->ncap : 1) * NAME_SIZE, 16);
        if (!pc->bnames || !pc->anchorName || !pc->capNames) { pc->named = -1; continue; }
        char s[96];
        for (int c = 0; c < pc->C; c++)
            for (int r = 0; r <= pc->R; r++) {
                snprintf(s, sizeof s, "%s_c%d_r%d", pc->bones, c, r);
                g_nameCtor(pc->bnames[c * (pc->R + 1) + r], s);
            }
        g_nameCtor(pc->anchorName, pc->anchor);
        for (int j = 0; j < pc->ncap; j++) g_nameCtor(pc->capNames[j], pc->capBone[j]);
        pc->named = 1;
    }
}

/* ---------------------------------------------------------------- instances */
typedef struct {
    int used, warm;
    Piece *pc;
    uint32_t id;
    uint8_t *ent, *skel, *anchor, *par0[MAXC], *bone[MAXC][MAXR + 1], *cap[MAXCAP];
    float x[MAXP][3], v[MAXP][3], pin[MAXP][3];   /* pin: last quant's targets of the pinned particles (same index) */
    double acc;
    int tick;
    int off;                                       /* 0.5: 1 dead, 2 downed */
    int frozen, fixed;                             /* 0.5.1: 0 running, 1 frozen, 2 blending to rest (OffFreeze=0); locals put back */
    float offT, blT, frT, xo[MAXP][3];             /* since death; into the blend; since the freeze; particles in anchor space */
    double A0[12];                                 /* the anchor's world at the last step (the particles' frame) */
    double Lf[MAXC * MAXR][12];                    /* 0.5.1: the frozen bone locals */
} Inst;
static Inst *g_inst;
static int g_ninst, g_instCap;

static uint16_t bflags(uint8_t *b) { return *(uint16_t *)(b + B_FLAGS); }
static const double *world(uint8_t *b)
{
    if (bflags(b) & 1) g_update(b);
    return (const double *)(b + B_WORLDD);
}

/* rest data from the untouched bones of the first unit of a piece */
static int piece_rest(Piece *pc, Inst *in)
{
    int C = pc->C, R = pc->R, N = R + 1;
    double Q[12], iAR[12], G[12], iG[12];
    if (!aff_inv(pc->anchorRest, iAR)) return 0;
    for (int c = 0; c < C; c++) {
        double Qs[12];
        for (int r = 0; r <= R; r++) {
            const double *L = (const double *)(in->bone[c][r] + B_LOCALD);
            if (r == 0) memcpy(Qs, L, sizeof Qs); else aff_mul(L, Qs, Qs);
            aff_mul(Qs, iAR, Q);
            for (int t = 0; t < 3; t++) pc->prest[c * N + r][t] = (float)Q[9 + t];
        }
    }
    for (int c = 0; c < C; c++) {
        double Qs[12];
        for (int r = 0; r < R; r++) {
            const double *L = (const double *)(in->bone[c][r] + B_LOCALD);
            if (r == 0) memcpy(Qs, L, sizeof Qs); else aff_mul(L, Qs, Qs);
            aff_mul(Qs, iAR, Q);
            int cl = c > 0 ? c - 1 : 0, cr = c < C - 1 ? c + 1 : C - 1;
            float side[3];
            for (int t = 0; t < 3; t++)
                side[t] = (pc->prest[cr * N + r][t] - pc->prest[cl * N + r][t]) + (pc->prest[cr * N + r + 1][t] - pc->prest[cl * N + r + 1][t]);
            seg_frame(pc->prest[c * N + r], pc->prest[c * N + r + 1], side, 1.0, 1.0, G);
            if (!aff_inv(G, iG)) return 0;
            aff_mul(Q, iG, pc->Mb[c * R + r]);
        }
    }
    static const int dc[6] = { 0, 1, 1, 1, 0, 2 }, dr[6] = { 1, 0, 1, -1, 2, 0 }, kk[6] = { 0, 1, 2, 2, 3, 4 };
    pc->ncon = 0;
    for (int c = 0; c < C; c++)
        for (int r = 0; r < N; r++)
            for (int t = 0; t < 6; t++) {
                int c2 = c + dc[t], r2 = r + dr[t];
                if (c2 >= C || r2 < 0 || r2 >= N || pc->ncon >= MAXCON) continue;
                float *a = pc->prest[c * N + r], *b = pc->prest[c2 * N + r2];
                float d = sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
                float wi = r >= pc->P ? 1.0f : 0.0f, wj = r2 >= pc->P ? 1.0f : 0.0f;
                if (d < 1e-4f || wi + wj == 0) continue;
                pc->ci[pc->ncon] = (uint16_t)(c * N + r); pc->cj[pc->ncon] = (uint16_t)(c2 * N + r2);
                pc->cL[pc->ncon] = d; pc->ck[pc->ncon] = pc->k[kk[t]] / (wi + wj); pc->cwi[pc->ncon] = wi; pc->cwj[pc->ncon] = wj;
                pc->ncon++;
            }
    pc->nfree = 0;
    for (int i = 0; i < C * N; i++) if (i % N >= pc->P) pc->freeIdx[pc->nfree++] = (uint8_t)i;
    pc->rest = 1;
    return 1;
}

/* one PBD substep (world space). pins = the pinned particles' targets (particle index); ks = the anchor's world
   scale (the rest lengths are in the anchor's unscaled space: marine rigs are scaled x1.15); w = the air's
   velocity (wind, world units / s): drag pulls the particles toward it */
typedef struct { float a[3], b[3], ab[3], inv, r2, r; } Cap;
static void substep(Inst *in, float dt, const float (*pins)[3], const Cap *cap, int ncap, float floorZ, float ks, const float (*w)[3])
{
    Piece *pc = in->pc;
    int C = pc->C, N = pc->R + 1, np = C * N;
    float x0[MAXP][3];
    float damp = 1.0f - pc->damp * dt; if (damp < 0) damp = 0;
    memcpy(x0, in->x, sizeof(float) * 3 * np);
    /* 0.4 BodyDamp: damps the cloth's velocity relative to the body (the pinned rows' mean velocity this substep),
       not relative to the ground, so a heavy cloth follows the body instead of flying back when it starts to run */
    float vb[3] = { 0, 0, 0 }, bd = 1.0f - pc->bodyDamp * dt; if (bd < 0) bd = 0;
    if (pc->bodyDamp > 0.0f && pc->P > 0) {
        for (int c = 0; c < C; c++)
            for (int p = 0; p < pc->P; p++) { int i = c * N + p; for (int t = 0; t < 3; t++) vb[t] += pins[i][t] - x0[i][t]; }
        float s = 1.0f / ((float)(C * pc->P) * dt); vb[0] *= s; vb[1] *= s; vb[2] *= s;
    }
    for (int f = 0; f < pc->nfree; f++) {
        int i = pc->freeIdx[f];
        float *v = in->v[i];
        v[0] += (-pc->drag * (v[0] - w[i][0])) * dt;
        v[1] += (-pc->drag * (v[1] - w[i][1])) * dt;
        v[2] += (-pc->grav - pc->drag * (v[2] - w[i][2])) * dt;
        v[0] *= damp; v[1] *= damp; v[2] *= damp;
        if (pc->bodyDamp > 0.0f) for (int t = 0; t < 3; t++) v[t] = vb[t] + (v[t] - vb[t]) * bd;
        in->x[i][0] += v[0] * dt; in->x[i][1] += v[1] * dt; in->x[i][2] += v[2] * dt;
    }
    for (int c = 0; c < C; c++)
        for (int p = 0; p < pc->P; p++) memcpy(in->x[c * N + p], pins[c * N + p], sizeof(float) * 3);
    for (int it = 0; it < cfg_iters; it++) {
        for (int k = 0; k < pc->ncon; k++) {
            int i = pc->ci[k], j = pc->cj[k];
            float wi = pc->cwi[k], wj = pc->cwj[k];
            float d0 = in->x[j][0] - in->x[i][0], d1 = in->x[j][1] - in->x[i][1], d2 = in->x[j][2] - in->x[i][2];
            float n2 = d0 * d0 + d1 * d1 + d2 * d2;
            if (n2 < 1e-12f) continue;
            float n = sqrtf(n2), s = pc->ck[k] * (n - pc->cL[k] * ks) / n;
            in->x[i][0] += wi * s * d0; in->x[i][1] += wi * s * d1; in->x[i][2] += wi * s * d2;
            in->x[j][0] -= wj * s * d0; in->x[j][1] -= wj * s * d1; in->x[j][2] -= wj * s * d2;
        }
        for (int q = 0; q < ncap; q++) {
            const Cap *cp = &cap[q];
            for (int f = 0; f < pc->nfree; f++) {
                float *x = in->x[pc->freeIdx[f]];
                float t = ((x[0] - cp->a[0]) * cp->ab[0] + (x[1] - cp->a[1]) * cp->ab[1] + (x[2] - cp->a[2]) * cp->ab[2]) * cp->inv;
                t = t < 0 ? 0 : (t > 1 ? 1 : t);
                float d0 = x[0] - (cp->a[0] + t * cp->ab[0]), d1 = x[1] - (cp->a[1] + t * cp->ab[1]), d2 = x[2] - (cp->a[2] + t * cp->ab[2]);
                float n2 = d0 * d0 + d1 * d1 + d2 * d2;
                if (n2 >= cp->r2) continue;
                float n = sqrtf(n2) + 1e-9f, f = cp->r / n;
                x[0] = x[0] - d0 + d0 * f; x[1] = x[1] - d1 + d1 * f; x[2] = x[2] - d2 + d2 * f;
            }
        }
        for (int f = 0; f < pc->nfree; f++) if (in->x[pc->freeIdx[f]][2] < floorZ) in->x[pc->freeIdx[f]][2] = floorZ;
    }
    float idt = 1.0f / dt;
    for (int f = 0; f < pc->nfree; f++) {
        int i = pc->freeIdx[f];
        in->v[i][0] = (in->x[i][0] - x0[i][0]) * idt; in->v[i][1] = (in->x[i][1] - x0[i][1]) * idt; in->v[i][2] = (in->x[i][2] - x0[i][2]) * idt;
    }
}

static LONG g_writeChecks, g_writeRefused, g_jumps;
/* bones from the particles; returns 0 when the engine refused a write (bone not writable) */
static int write_bones(Inst *in, const double *A)
{
    Piece *pc = in->pc;
    int C = pc->C, R = pc->R, N = R + 1;
    double dA = det3(A), s = dA < 0 ? -1.0 : 1.0, k = cbrt(fabs(dA));
    for (int c = 0; c < C; c++) {
        double P[12], iP[12], F[12], W[12], L[12];
        memcpy(P, world(in->par0[c]), sizeof P);
        int cl = c > 0 ? c - 1 : 0, cr = c < C - 1 ? c + 1 : C - 1;
        for (int r = 0; r < R; r++) {
            float side[3];
            for (int t = 0; t < 3; t++)
                side[t] = (in->x[cr * N + r][t] - in->x[cl * N + r][t]) + (in->x[cr * N + r + 1][t] - in->x[cl * N + r + 1][t]);
            seg_frame(in->x[c * N + r], in->x[c * N + r + 1], side, s, k, F);
            aff_mul(pc->Mb[c * R + r], F, W);
            if (!aff_inv(P, iP)) return 1;
            aff_mul(W, iP, L);
            g_setLocalD(in->bone[c][r], L, 1);
            if (!in->warm) {
                InterlockedIncrement(&g_writeChecks);
                if (memcmp(in->bone[c][r] + B_LOCALD, L, sizeof L)) { InterlockedIncrement(&g_writeRefused); return 0; }
            }
            memcpy(P, W, sizeof P);
        }
    }
    return 1;
}

static void inst_reset(Inst *in, const double *A)
{
    Piece *pc = in->pc;
    int np = pc->C * (pc->R + 1);
    for (int i = 0; i < np; i++) { aff_pt(A, pc->prest[i], in->x[i]); in->v[i][0] = in->v[i][1] = in->v[i][2] = 0; }
    memcpy(in->pin, in->x, sizeof(float) * 3 * np);
}

/* capsules in world for this quant */
static int caps_world(Inst *in, double k, Cap *cap)
{
    Piece *pc = in->pc; int n = 0;
    for (int j = 0; j < pc->ncap; j++) {
        if (!in->cap[j]) continue;
        const double *M = world(in->cap[j]);
        Cap *cp = &cap[n++];
        aff_pt(M, pc->capA[j], cp->a); aff_pt(M, pc->capB[j], cp->b);
        for (int t = 0; t < 3; t++) cp->ab[t] = cp->b[t] - cp->a[t];
        float l2 = cp->ab[0] * cp->ab[0] + cp->ab[1] * cp->ab[1] + cp->ab[2] * cp->ab[2];
        cp->inv = l2 > 1e-9f ? 1.0f / l2 : 0.0f;
        cp->r = (float)((pc->capR[j] + pc->margin) * k);
        cp->r2 = cp->r * cp->r;
    }
    return n;
}

/* wind: read the map's wind once a quant; the air's velocity at each particle (world units / s) */
static double g_windT, g_flPh1, g_flPh2;               /* battle seconds; flutter phases (rad) */
static float g_wdx, g_wdy, g_wm, g_wmLogged = -1.0f;   /* this quant: unit direction (toward), main_strength (0 = none) */
static void wind_read(double dt)
{
    g_wm = 0.0f;
    g_windT += dt;
    if (!g_windDir || !cfg_wind) return;
    float dx = g_windDir[0], dy = g_windDir[1], m = g_windMain[0] * 2.0f;    /* the engine keeps main_strength x 0.5 */
    float l = sqrtf(dx * dx + dy * dy);
    if (!isfinite(l) || !isfinite(m) || l < 1e-3f || m <= 0.0f) return;
    g_wdx = dx / l; g_wdy = dy / l; g_wm = m > 3.0f ? 3.0f : m;
    double f = 0.6 + 1.5 * g_wm;                        /* flutter Hz: 0.8 at main_strength 0.15, 1.6 at 0.69 */
    g_flPh1 = fmod(g_flPh1 + 2.0 * M_PI * f * dt, 2.0 * M_PI);
    g_flPh2 = fmod(g_flPh2 + 2.0 * M_PI * 1.37 * f * dt, 2.0 * M_PI);
    if (fabsf(g_wm - g_wmLogged) > 0.005f) {
        g_wmLogged = g_wm;
        LOGN("map wind: main_strength %.3f, blowing toward (%.2f, %.2f), cloth air speed %.0f units/s before gusts", g_wm, g_wdx, g_wdy, cfg_windSpeed * g_wm);
    }
}
static void wind_field(const Inst *in, const double *A, float (*w)[3])
{
    const Piece *pc = in->pc;
    int C = pc->C, N = pc->R + 1;
    memset(w, 0, sizeof(float) * 3 * C * N);
    if (g_wm <= 0.0f || pc->windK == 0.0f) return;
    /* gusts: slow noise of (time - distance downwind / 100 units a second), so they roll across a squad */
    double s = A[9] * g_wdx + A[10] * g_wdy, P = cfg_gustPeriod > 0.5f ? cfg_gustPeriod : 0.5f;
    double tau = (g_windT - s / 100.0) / P;
    double g = 1.0 + cfg_gust * (0.6 * sin(2.0 * M_PI * tau) + 0.4 * sin(2.0 * M_PI * 2.31 * tau + 1.7));
    float base = (float)(cfg_windSpeed * g_wm * pc->windK * (g > 0.0 ? g : 0.0)), F = cfg_flutter;
    float u0 = (float)(((in->id * 2654435761u) >> 8) & 0xFFFF) * (float)(2.0 * M_PI / 65536.0);   /* per unit */
    for (int c = 0; c < C; c++)
        for (int r = pc->P; r < N; r++) {               /* flutter runs down the cloth */
            float along = base * (1.0f + F * sinf((float)g_flPh1 + u0 - 1.1f * r + 0.8f * c));
            float side = base * F * 0.6f * sinf((float)g_flPh2 + 1.3f * u0 - 0.9f * r + (float)c);
            float up = base * F * 0.4f * cosf((float)g_flPh1 + u0 - 1.1f * r + 0.8f * c);
            float *wi = w[c * N + r];
            wi[0] = g_wdx * along - g_wdy * side;
            wi[1] = g_wdy * along + g_wdx * side;
            wi[2] = up;
        }
}

/* advance one instance by dt seconds; returns 0 = drop it */
static int inst_tick(Inst *in, double dt)
{
    Piece *pc = in->pc;
    int C = pc->C, N = pc->R + 1;
    double A[12];
    memcpy(A, world(in->anchor), sizeof A);
    double dA = det3(A), k = cbrt(fabs(dA));
    if (!(k > 1e-6 && k < 1e6)) return 1;
    float pins[MAXP][3];
    for (int c = 0; c < C; c++)
        for (int p = 0; p < pc->P; p++) aff_pt(A, pc->prest[c * N + p], pins[c * N + p]);
    Cap cap[MAXCAP];
    int ncap = caps_world(in, k, cap);
    float floorZ = (float)(world(in->skel)[11] + pc->floorUp * k), ks = (float)k;
    float wv[MAXP][3];
    wind_field(in, A, wv);
    int jumped = 0;                                     /* 0.4: teleport / long hitch: settle again where the unit is now */
    if (in->warm) {
        float lim = cfg_jump * (float)k, l2 = lim * lim;
        for (int c = 0; c < C && !jumped; c++)
            for (int p = 0; p < pc->P; p++) {
                int i = c * N + p;
                float d0 = pins[i][0] - in->pin[i][0], d1 = pins[i][1] - in->pin[i][1], d2 = pins[i][2] - in->pin[i][2];
                if (d0 * d0 + d1 * d1 + d2 * d2 > l2) { jumped = 1; break; }
            }
        if (jumped) InterlockedIncrement(&g_jumps);
    }
    if (!in->warm || jumped) {
        inst_reset(in, A);
        for (int i = 0; i < cfg_settle; i++) substep(in, 1.0f / (float)cfg_hz, (const float (*)[3])pins, cap, ncap, floorZ, ks, (const float (*)[3])wv);
        in->acc = 0;
    } else {
        in->acc += dt;
        int n = (int)(in->acc * cfg_hz);
        if (n > cfg_maxsub) { n = cfg_maxsub; in->acc = 0; } else in->acc -= (double)n / cfg_hz;
        float h = 1.0f / (float)cfg_hz, ip[MAXP][3];
        for (int s = 0; s < n; s++) {
            float f = (float)(s + 1) / (float)n;
            for (int c = 0; c < C; c++)
                for (int p = 0; p < pc->P; p++) {
                    int i = c * N + p;
                    for (int t = 0; t < 3; t++) ip[i][t] = in->pin[i][t] + (pins[i][t] - in->pin[i][t]) * f;
                }
            substep(in, h, (const float (*)[3])ip, cap, ncap, floorZ, ks, (const float (*)[3])wv);
        }
        if (!n) for (int c = 0; c < C; c++) for (int p = 0; p < pc->P; p++) memcpy(in->x[c * N + p], pins[c * N + p], sizeof pins[0]);
    }
    for (int i = 0; i < C * N; i++)
        if (!isfinite(in->x[i][0]) || !isfinite(in->x[i][1]) || !isfinite(in->x[i][2])) { inst_reset(in, A); break; }
    for (int c = 0; c < C; c++) for (int p = 0; p < pc->P; p++) memcpy(in->pin[c * N + p], pins[c * N + p], sizeof pins[0]);
    int ok = write_bones(in, A);
    in->warm = 1;
    memcpy(in->A0, A, sizeof A);
    return ok;
}

/* ---------------------------------------------------------------- 0.5: dead / downed men */
static LONG g_offDead, g_offDown, g_offBack, g_offSkip, g_offLogs, g_frozen, g_frFixed, g_frLogs;
/* 0 alive (or not a human / unknown), 1 dead, 2 downed */
static int vit_state(uint8_t *ent)
{
    if (!g_vExt || !g_humanVt || *(uint8_t **)ent != g_humanVt) return 0;
    const uint8_t *blk = *(const uint8_t *const *)(ent + g_vExt);
    if (!blk) return 0;
    const uint8_t *vit = *(const uint8_t *const *)(blk + g_vVit);
    if (!vit || *(const uint8_t *const *)(vit + 0x18) != ent) return 0;       /* its owner: really this man's vitality */
    uint32_t f = *(const uint32_t *)(vit + g_vFlags);
    if (f & 9) return 1;
    return (f & 4) ? 2 : 0;
}
static int off_wanted(int vs) { return (vs == 1 && cfg_offDead) || (vs == 2 && cfg_offDowned); }
/* the particles in the anchor space of the last step (xo) */
static void keep_anchor_space(Inst *in)
{
    Piece *pc = in->pc;
    int np = pc->C * (pc->R + 1);
    double iA[12];
    if (!in->warm || !aff_inv(in->A0, iA)) memcpy(in->xo, pc->prest, sizeof(float) * 3 * np);   /* the frame they were stepped in */
    else for (int i = 0; i < np; i++) aff_pt(iA, in->x[i], in->xo[i]);
}
static void off_start(Inst *in, int vs)
{
    in->off = vs; in->offT = 0; in->frozen = 0; in->fixed = 0;
    InterlockedIncrement(vs == 1 ? &g_offDead : &g_offDown);
    if (InterlockedIncrement(&g_offLogs) <= 8)
        LOGN(cfg_offFreeze ? "cloth: unit %u (%s) %s: cloth runs %.1f s more, then freezes" : "cloth: unit %u (%s) %s: cloth runs %.1f s more, then back to the rest shape and left alone",
             in->id, in->pc->name, vs == 1 ? "dead" : "downed", cfg_offDelay);
}
/* 0.5.1: freeze: keep the locals written last */
static void freeze_now(Inst *in)
{
    Piece *pc = in->pc;
    keep_anchor_space(in);
    for (int c = 0; c < pc->C; c++)
        for (int r = 0; r < pc->R; r++) memcpy(in->Lf[c * pc->R + r], in->bone[c][r] + B_LOCALD, sizeof in->Lf[0]);
    in->frozen = 1; in->frT = 0;
    InterlockedIncrement(&g_frozen);
}
/* frozen: put back any local that something else changed; 1 = a dead man's slot can go */
static int frozen_tick(Inst *in, double dt)
{
    Piece *pc = in->pc;
    in->frT += (float)dt;
    for (int c = 0; c < pc->C; c++)
        for (int r = 0; r < pc->R; r++) {
            const double *L = in->Lf[c * pc->R + r];
            if (!memcmp(in->bone[c][r] + B_LOCALD, L, sizeof in->Lf[0])) continue;
            g_setLocalD(in->bone[c][r], L, 1);
            if (!in->fixed++) {
                InterlockedIncrement(&g_frFixed);
                if (InterlockedIncrement(&g_frLogs) <= 4)
                    LOGN("cloth: unit %u (%s): a frozen cloth bone was changed by something else: put back (this corpse keeps its slot)", in->id, pc->name);
            }
        }
    return in->off == 1 && !in->fixed && in->frT >= FROZEN_CHECK;
}
/* revived while frozen: run on from the frozen shape, carried along with the body since */
static void unfreeze(Inst *in)
{
    Piece *pc = in->pc;
    int C = pc->C, N = pc->R + 1;
    double A[12];
    memcpy(A, world(in->anchor), sizeof A);
    for (int i = 0; i < C * N; i++) { aff_pt(A, in->xo[i], in->x[i]); in->v[i][0] = in->v[i][1] = in->v[i][2] = 0; }
    for (int c = 0; c < C; c++) for (int p = 0; p < pc->P; p++) aff_pt(A, pc->prest[c * N + p], in->pin[c * N + p]);
    in->acc = 0; in->frozen = 0;
}
/* one quant of the blend back to the rest shape; returns 1 when it is done (the bones hold the rest pose) */
static int off_tick(Inst *in, double dt)
{
    Piece *pc = in->pc;
    int np = pc->C * (pc->R + 1);
    double A[12];
    memcpy(A, world(in->anchor), sizeof A);
    double k = cbrt(fabs(det3(A)));
    if (!(k > 1e-6 && k < 1e6)) return 1;
    in->blT += (float)dt;
    float s = cfg_offBlend > 0.0f ? in->blT / cfg_offBlend : 1.0f;
    if (s > 1.0f) s = 1.0f;
    float w = s * s * (3.0f - 2.0f * s);
    for (int i = 0; i < np; i++) {
        float q[3];
        for (int t = 0; t < 3; t++) q[t] = in->xo[i][t] + (pc->prest[i][t] - in->xo[i][t]) * w;
        aff_pt(A, q, in->x[i]);
        in->v[i][0] = in->v[i][1] = in->v[i][2] = 0;
    }
    if (!write_bones(in, A)) return 1;
    return s >= 1.0f;
}

/* ---------------------------------------------------------------- discovery */
typedef struct { uint32_t id, used, done; uint8_t *ent, *skel; uint32_t retryAt, tries, firstMiss; } Seen;  /* done = pieces settled (bits); retry = bones not writable yet */
#define SEEN_BITS 16
#define SEEN_N    (1u << SEEN_BITS)
static Seen *g_seen;
static uint32_t g_nseen, g_maxKey, g_sweepKey;
static LONG g_tested, g_withSkel, g_sweeps, g_retries;

static uint32_t clk_now(void) { return g_simClk ? *g_simClk : GetTickCount(); }
/* not writable yet: the piece's bit stays open, the next try waits 0.5 s, 1 s, 2 s, then 4 s of battle time */
static void retry_later(Seen *s, uint32_t bit)
{
    uint32_t now = clk_now(), w = s->tries >= 3 ? 4000 : 500u << s->tries;
    if (!s->tries) s->firstMiss = now;
    s->tries++;
    s->retryAt = now + w; if (!s->retryAt) s->retryAt = 1;
    s->done &= ~bit;
    InterlockedIncrement(&g_retries);
}

static Seen *seen_slot(uint32_t id)
{
    uint32_t h = (id * 2654435761u) >> (32 - SEEN_BITS);
    for (uint32_t i = 0; i < SEEN_N; i++) {
        Seen *s = &g_seen[(h + i) & (SEEN_N - 1)];
        if (!s->used || s->id == id) return s;
    }
    return NULL;
}
static MapNode *map_head(void) { return g_entMap ? *g_entMap : NULL; }
static MapNode *map_lower(MapNode *head, uint32_t key)
{
    MapNode *n = head->parent, *res = head;
    for (int g = 0; !n->isnil && g < 128; g++) { if (n->key < key) n = n->right; else { res = n; n = n->left; } }
    return res;
}
static MapNode *map_next(MapNode *n)
{
    if (!n->right->isnil) { n = n->right; while (!n->left->isnil) n = n->left; return n; }
    MapNode *p = n->parent;
    while (!p->isnil && n == p->right) { n = p; p = p->parent; }
    return p;
}
static MapNode *map_prev(MapNode *n)
{
    if (!n->left->isnil) { n = n->left; while (!n->right->isnil) n = n->right; return n; }
    MapNode *p = n->parent;
    while (!p->isnil && n == p->left) { n = p; p = p->parent; }
    return p;
}

static Inst *inst_new(void)
{
    for (int i = 0; i < g_instCap; i++) if (!g_inst[i].used) { if (i >= g_ninst) g_ninst = i + 1; return &g_inst[i]; }
    return NULL;
}
/* skin filter: 1 = a human whose skin is in the piece's list, 0 = a human with another (or no) skin yet,
   -1 = not a human (never) */
static LONG g_skinLogs;
static char g_skinSeen[12][SKIN_LEN];
static int skin_match(uint8_t *ent, const Piece *pc)
{
    if (!g_humanVt || *(uint8_t **)ent != g_humanVt) return -1;
    const uint8_t *s = ent + g_skinOff;
    size_t len = *(const size_t *)(s + 0x10), cap = *(const size_t *)(s + 0x18);
    if (!len) return 0;
    if (len >= SKIN_LEN || cap < len || cap > 0x100000) return 0;
    const char *p = cap > 15 ? *(const char *const *)s : (const char *)s;
    if (!p) return 0;
    for (int i = 0; i < pc->nskins; i++) {
        size_t n = strlen(pc->skins[i]);
        if (n && pc->skins[i][n - 1] == '*') { if (n - 1 <= len && !_strnicmp(p, pc->skins[i], n - 1)) return 1; }
        else if (n == len && !_strnicmp(p, pc->skins[i], len)) return 1;
    }
    if (cfg_log && g_skinLogs < 12) {                   /* the first few other skins, once each: checks the names */
        int k = 0;
        while (k < g_skinLogs && (strlen(g_skinSeen[k]) != len || _strnicmp(g_skinSeen[k], p, len))) k++;
        if (k == g_skinLogs) {
            snprintf(g_skinSeen[g_skinLogs++], SKIN_LEN, "%.*s", (int)len, p);
            LOGN("cloth: a human with skin \"%.*s\": not in piece %s's Skins", (int)len, p, pc->name);
        }
    }
    return 0;
}
static void try_entity(uint32_t id, uint8_t *ent)
{
    uint8_t *skel = *(uint8_t **)(ent + g_skelOff);
    Seen *s = seen_slot(id);
    if (!s) return;
    uint32_t all = (1u << g_npiece) - 1;
    int same = s->used && s->ent == ent && s->skel == skel;
    if (same && (s->done & all) == all) return;
    if (!same) {
        if (!s->used) g_nseen++;
        s->used = 1; s->id = id; s->ent = ent; s->skel = skel; s->done = 0;
        s->retryAt = s->tries = s->firstMiss = 0;
        InterlockedIncrement(&g_tested);
        if (skel) InterlockedIncrement(&g_withSkel);
    }
    if (!skel) { s->done = all; return; }
    if (s->retryAt && (int32_t)(clk_now() - s->retryAt) < 0) return;          /* bones not writable yet: wait */
    for (int i = 0; i < g_ninst; i++)                   /* 0.4: one instance per piece, several pieces a unit */
        if (g_inst[i].used && g_inst[i].ent == ent) s->done |= 1u << (uint32_t)(g_inst[i].pc - g_piece);
    for (int p = 0; p < g_npiece; p++) {
        Piece *pc = &g_piece[p];
        if (pc->named != 1 || (s->done & (1u << p))) continue;
        if (pc->nskins) {                               /* before any bone search: a human skeleton has hundreds */
            int m = skin_match(ent, pc);
            if (m < 0) { s->done |= 1u << p; continue; }
            if (!m) continue;                           /* re-checked when the sweep comes round */
        }
        {                                               /* 0.5: never take a dead man; a downed one when he is up again */
            int vs = vit_state(ent);
            if (off_wanted(vs)) {
                if (vs == 1) { s->done |= 1u << p; InterlockedIncrement(&g_offSkip); }
                continue;
            }
        }
        s->done |= 1u << p;
        uint8_t *root = g_find(skel, pc->bnames[0]);
        if (!root) continue;
        Inst *in = inst_new();
        if (!in) { s->done &= ~(1u << p); LOGN("cloth: unit %u (%s) skipped for now: MaxUnits=%d reached", id, pc->name, g_instCap); return; }
        memset(in, 0, sizeof *in);
        in->pc = pc; in->id = id; in->ent = ent; in->skel = skel;
        const char *miss = NULL;
        int locked = 0, lockC = 0, lockR = 0; uint16_t lockF = 0;
        for (int c = 0; c < pc->C; c++)                 /* count the locked bones (flag 0x4 clear): the log says how many */
            for (int r = 0; r < pc->R; r++) {
                uint8_t *b = g_find(skel, pc->bnames[c * (pc->R + 1) + r]);
                if (b && !(bflags(b) & 4)) { if (!locked) { lockC = c; lockR = r; lockF = bflags(b); } locked++; }
            }
        if (locked) {
            uint8_t *an = g_find(skel, pc->anchorName);
            if (!s->tries)
                LOGN("cloth: unit %u (%s): %d of %d cloth bones not writable yet (first %s_c%d_r%d flags 0x%04X; anchor flags 0x%04X): trying again later",
                     id, pc->name, locked, pc->C * pc->R, pc->bones, lockC, lockR, lockF, an ? bflags(an) : 0xFFFF);
            retry_later(s, 1u << p);
            return;
        }
        for (int c = 0; c < pc->C && !miss; c++)
            for (int r = 0; r <= pc->R && !miss; r++) {
                uint8_t *b = g_find(skel, pc->bnames[c * (pc->R + 1) + r]);
                if (!b) { miss = "a cloth bone"; break; }
                uint8_t *par = *(uint8_t **)(b + B_PARENT);
                if (r == 0) in->par0[c] = par; else if (par != in->bone[c][r - 1]) { miss = "the bone chain (r-1 -> r)"; break; }
                if (!par) { miss = "a parent of r0"; break; }
                in->bone[c][r] = b;
            }
        if (!miss && !(in->anchor = g_find(skel, pc->anchorName))) miss = "the anchor bone";
        for (int j = 0; j < pc->ncap && !miss; j++) in->cap[j] = g_find(skel, pc->capNames[j]);   /* a missing capsule bone = no capsule */
        if (!miss && !pc->rest && !piece_rest(pc, in)) miss = "usable rest data (degenerate bones)";
        if (miss) { in->used = 0; LOGN("cloth: unit %u has %s_c0_r0 but not %s: left alone", id, pc->bones, miss); pc->dropped++; continue; }
        in->used = 1;
        pc->found++;
        if (s->tries)
            LOGN("cloth: unit %u (entity %p) -> piece %s (%d particles, %d constraints, %d capsules); writable after %u tries, %u ms of battle time",
                 id, (void *)ent, pc->name, pc->C * (pc->R + 1), pc->ncon, pc->ncap, s->tries, clk_now() - s->firstMiss);
        else
            LOGN("cloth: unit %u (entity %p) -> piece %s (%d particles, %d constraints, %d capsules)", id, (void *)ent, pc->name,
                 pc->C * (pc->R + 1), pc->ncon, pc->ncap);
    }
    if ((s->done & all) == all) s->retryAt = s->tries = 0;
}
static void discover(void)
{
    MapNode *head = map_head();
    if (!head || !head->isnil) return;
    /* newest ids (spawns) every quant */
    MapNode *n = head->right;
    uint32_t top = n->isnil ? 0 : n->key;
    for (int i = 0; i < 64 && !n->isnil && n->key > g_maxKey; i++) { try_entity(n->key, n->val); n = map_prev(n); }
    if (top > g_maxKey) g_maxKey = top;
    /* slow sweep over everything else */
    n = map_lower(head, g_sweepKey);
    for (int i = 0; i < cfg_sweep; i++) {
        if (n->isnil) {
            g_sweepKey = 0; InterlockedIncrement(&g_sweeps);
            if (g_nseen > SEEN_N * 7 / 10) { memset(g_seen, 0, sizeof(Seen) * SEEN_N); g_nseen = 0; }
            break;
        }
        try_entity(n->key, n->val);
        g_sweepKey = n->key + 1;
        n = map_next(n);
    }
}
/* still the same unit with the same bones? */
static int inst_alive(Inst *in)
{
    MapNode *head = map_head();
    if (!head) return 0;
    MapNode *n = map_lower(head, in->id);
    if (n->isnil || n->key != in->id || n->val != in->ent) return 0;
    if (*(uint8_t **)(in->ent + g_skelOff) != in->skel) return 0;
    Piece *pc = in->pc;
    for (int c = 0; c < pc->C; c++) {
        if (*(uint8_t **)(in->bone[c][0] + B_PARENT) != in->par0[c]) return 0;
        for (int r = 1; r < pc->R; r++) if (*(uint8_t **)(in->bone[c][r] + B_PARENT) != in->bone[c][r - 1]) return 0;
    }
    if (pc->nskins && !(++in->tick & 15) && skin_match(in->ent, pc) != 1) {      /* skin changed: drop, test again later */
        Seen *s = seen_slot(in->id);
        if (s && s->used && s->ent == in->ent) s->done &= ~(1u << (uint32_t)(pc - g_piece));
        return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- the tick (after the animation stage, quant thread) */
static uint32_t g_lastClk;
static int g_clkInit;
static LARGE_INTEGER g_qpf, g_lastQpc;
static double g_simUs; static LONG g_simTicks, g_simInst;
static void cloth_tick(void)
{
    if (!g_npiece) return;
    double dt;
    if (g_simClk) {
        uint32_t now = *g_simClk;
        if (!g_clkInit) { g_lastClk = now; g_clkInit = 1; }
        uint32_t d = now - g_lastClk;
        g_lastClk = now;
        if (d == 0 || d > 0x7FFFFFFF) return;
        dt = d > 100 ? 0.1 : d * 0.001;
    } else {
        LARGE_INTEGER q; QueryPerformanceCounter(&q);
        if (!g_clkInit) { g_lastQpc = q; g_clkInit = 1; }
        dt = (double)(q.QuadPart - g_lastQpc.QuadPart) / (double)g_qpf.QuadPart;
        g_lastQpc = q;
        if (dt <= 0) return;
        if (dt > 0.1) dt = 0.1;
    }
    LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
    wind_read(dt);
    name_pieces();
    discover();
    int live = 0;
    for (int i = 0; i < g_ninst; i++) {
        Inst *in = &g_inst[i];
        if (!in->used) continue;
        if (!inst_alive(in)) { in->used = 0; LOGN("cloth: unit %u gone", in->id); continue; }
        {                                               /* 0.5 / 0.5.1: dead / downed: runs OffDelay s more, then freezes */
            int vs = vit_state(in->ent);
            if (off_wanted(vs) || (in->off && vs)) {
                if (!in->off) off_start(in, vs);
                if (vs == 1) in->off = 1;
                in->offT += (float)dt;
                int release = 0;
                if (in->frozen == 1) release = frozen_tick(in, dt);
                else if (in->frozen == 2) { release = off_tick(in, dt); live++; }
                else if (in->offT >= cfg_offDelay) {
                    if (cfg_offFreeze) freeze_now(in);
                    else { keep_anchor_space(in); in->frozen = 2; in->blT = 0; release = off_tick(in, dt); live++; }
                }
                else goto step;                         /* still running */
                if (release) {
                    in->used = 0;
                    Seen *s = seen_slot(in->id);
                    uint32_t bit = 1u << (uint32_t)(in->pc - g_piece);
                    if (s && s->used && s->ent == in->ent) { if (in->off == 1) s->done |= bit; else s->done &= ~bit; }
                }
                continue;
            }
            if (in->off) {                              /* up again */
                if (in->frozen == 1) unfreeze(in);
                else if (in->frozen == 2) in->warm = 0;
                in->off = 0; in->frozen = 0; in->offT = 0;
                InterlockedIncrement(&g_offBack);
            }
        }
    step:
        if (!inst_tick(in, dt)) {                       /* refused write: try the unit again later */
            in->used = 0;
            Seen *s = seen_slot(in->id);
            int again = s && s->used && s->ent == in->ent;
            if (again) {
                if (!s->tries) LOGN("cloth: unit %u: the engine did not take a bone matrix (not writable): trying again later", in->id);
                retry_later(s, 1u << (uint32_t)(in->pc - g_piece));
            } else LOGN("cloth: unit %u: the engine did not take a bone matrix (not writable): left alone", in->id);
            continue;
        }
        live++;
    }
    QueryPerformanceCounter(&t1);
    g_simUs += (double)(t1.QuadPart - t0.QuadPart) * 1e6 / (double)g_qpf.QuadPart;
    g_simTicks++; g_simInst += live;
    static double tsum;
    tsum += dt;
    if (cfg_stats > 0 && tsum >= cfg_stats) {
        LOGN("stats %.0f s: %ld quants, %.1f units a quant, %.1f us a quant (%.1f us a unit), map sweeps %ld, entities tested %ld (%ld with skeleton), write checks %ld refused %ld, not-writable retries %ld, teleport re-settles %ld, wind %.3f toward (%.2f, %.2f), cloth off: %ld dead %ld downed (%ld up again), %ld dead men not taken, %ld frozen (%ld with a bone put back)",
             tsum, (long)g_simTicks, g_simTicks ? (double)g_simInst / g_simTicks : 0.0, g_simTicks ? g_simUs / g_simTicks : 0.0,
             g_simInst ? g_simUs / g_simInst : 0.0, (long)g_sweeps, (long)g_tested, (long)g_withSkel, (long)g_writeChecks, (long)g_writeRefused, (long)g_retries, (long)g_jumps,
             g_wm, g_wdx, g_wdy, (long)g_offDead, (long)g_offDown, (long)g_offBack, (long)g_offSkip, (long)g_frozen, (long)g_frFixed);
        tsum = 0; g_simUs = 0; g_simTicks = 0; g_simInst = 0;
    }
}

/* ---------------------------------------------------------------- the call redirect */
/* stub: sub rsp,28h; call [rip+orig]; call [rip+tick]; add rsp,28h; ret; then the two pointers */
static uint8_t *alloc_near(uint8_t *at)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, lo = (uintptr_t)at > 0x70000000 ? (uintptr_t)at - 0x70000000 : g;
    for (uintptr_t a = ((uintptr_t)at - g) & ~(g - 1); a > lo; a -= g) {
        MEMORY_BASIC_INFORMATION mb;
        if (!VirtualQuery((void *)a, &mb, sizeof mb) || mb.State != MEM_FREE) continue;
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}
static const char *redirect(uint8_t *site, void (*fn)(void))
{
    if (site[0] != 0xE8) return "call site is not a call";
    uint8_t *orig = site + 5 + *(int32_t *)(site + 1);
    uint8_t *pg = alloc_near(site);
    if (!pg) return "no free page within 2 GB of the exe";
    static const uint8_t stub[] = { 0x48,0x83,0xEC,0x28, 0xFF,0x15,0x0B,0x00,0x00,0x00, 0xFF,0x15,0x0D,0x00,0x00,0x00, 0x48,0x83,0xC4,0x28, 0xC3 };
    memcpy(pg, stub, sizeof stub);                      /* call [rip+0B] at +4 -> +21 ; call [rip+0D] at +10 -> +29 */
    *(void **)(pg + 21) = orig;
    *(void **)(pg + 29) = (void *)fn;
    FlushInstructionCache(GetCurrentProcess(), pg, 64);
    int32_t rel = (int32_t)(pg - (site + 5));
    DWORD old;
    uint8_t *q8 = (uint8_t *)((uintptr_t)(site + 1) & ~(uintptr_t)7);
    size_t k = (size_t)(site + 1 - q8);
    if (!VirtualProtect(q8, 16, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect refused";
    if (k <= 4) {                                       /* rel32 inside one aligned qword: atomic */
        LONG64 was = *(volatile LONG64 *)q8, now = was;
        memcpy((uint8_t *)&now + k, &rel, 4);
        InterlockedCompareExchange64((volatile LONG64 *)q8, now, was);
    } else {                                            /* straddles: plain write (DllMain runs before the game's threads) */
        memcpy(site + 1, &rel, 4);
    }
    VirtualProtect(q8, 16, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 8);
    return site + 5 + *(int32_t *)(site + 1) == pg ? NULL : "call site changed while patching";
}

static int alloc_state(void)
{
    g_instCap = cfg_maxinst < 1 ? 1 : (cfg_maxinst > 1024 ? 1024 : cfg_maxinst);
    g_inst = calloc((size_t)g_instCap, sizeof(Inst));
    g_seen = calloc(SEEN_N, sizeof(Seen));
    return g_inst && g_seen;
}

static void read_cfg(void)
{
    cfg_enabled  = GetPrivateProfileIntA(CL_SECT, "Enabled", 1, g_ini);
    cfg_log      = GetPrivateProfileIntA(CL_SECT, "Log", 1, g_ini);
    cfg_maxlines = GetPrivateProfileIntA(CL_SECT, "MaxLogLines", 200, g_ini);
    cfg_hz       = GetPrivateProfileIntA(CL_SECT, "Hz", 240, g_ini);
    cfg_iters    = GetPrivateProfileIntA(CL_SECT, "Iterations", 4, g_ini);
    cfg_maxsub   = GetPrivateProfileIntA(CL_SECT, "MaxSubsteps", 12, g_ini);
    cfg_maxinst  = GetPrivateProfileIntA(CL_SECT, "MaxUnits", 64, g_ini);
    cfg_sweep    = GetPrivateProfileIntA(CL_SECT, "SweepPerQuant", 256, g_ini);
    cfg_settle   = GetPrivateProfileIntA(CL_SECT, "SettleSteps", 120, g_ini);
    cfg_stats    = GetPrivateProfileIntA(CL_SECT, "StatsSeconds", 60, g_ini);
    cfg_wind     = GetPrivateProfileIntA(CL_SECT, "Wind", 1, g_ini);
    cfg_windSpeed  = ini_f(CL_SECT, "WindSpeed", 350.0f);
    cfg_gust       = ini_f(CL_SECT, "Gust", 0.5f);
    cfg_gustPeriod = ini_f(CL_SECT, "GustPeriod", 7.0f);
    cfg_flutter    = ini_f(CL_SECT, "Flutter", 0.5f);
    cfg_jump       = ini_f(CL_SECT, "ResetJump", 100.0f);
    cfg_offDead    = GetPrivateProfileIntA(CL_SECT, "OffWhenDead", 1, g_ini);
    cfg_offDowned  = GetPrivateProfileIntA(CL_SECT, "OffWhenDowned", 1, g_ini);
    cfg_offBlend   = ini_f(CL_SECT, "OffBlend", 0.3f);
    if (!(cfg_offBlend >= 0.0f && cfg_offBlend <= 2.0f)) cfg_offBlend = 0.3f;
    cfg_offFreeze  = GetPrivateProfileIntA(CL_SECT, "OffFreeze", 1, g_ini);
    cfg_offDelay   = ini_f(CL_SECT, "OffDelay", 2.0f);
    if (!(cfg_offDelay >= 0.0f && cfg_offDelay <= 30.0f)) cfg_offDelay = 2.0f;
    if (!(cfg_jump >= 1.0f)) cfg_jump = 100.0f;
    if (!(cfg_windSpeed >= 0.0f && cfg_windSpeed <= 2000.0f)) cfg_windSpeed = 350.0f;
    if (!(cfg_gust >= 0.0f && cfg_gust <= 2.0f)) cfg_gust = 0.5f;
    if (!(cfg_flutter >= 0.0f && cfg_flutter <= 2.0f)) cfg_flutter = 0.5f;
    if (cfg_hz < 30) cfg_hz = 30; if (cfg_hz > 960) cfg_hz = 960;
    if (cfg_iters < 1) cfg_iters = 1; if (cfg_iters > 32) cfg_iters = 32;
    if (cfg_maxsub < 1) cfg_maxsub = 1; if (cfg_maxsub > 64) cfg_maxsub = 64;
}

#ifndef CL_TEST
static void install(void)
{
    QueryPerformanceFrequency(&g_qpf);
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM Cloth %s] not installed: %s", CL_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM Cloth %s] Enabled=0: not installed", CL_VERSION); return; }
    load_pieces();
    if (!g_npiece) { logf_("[GEM Cloth %s] no usable piece in the ini: not installed", CL_VERSION); return; }
    for (int i = 0; i < g_npiece; i++)
        if (g_piece[i].nskins && !g_skinOff) logf_("piece %s: the human / skin finders failed: this piece stays off", g_piece[i].name);
    if (!alloc_state()) { logf_("[GEM Cloth %s] out of memory: not installed", CL_VERSION); return; }
    err = redirect(g_site, cloth_tick);
    if (err) { logf_("[GEM Cloth %s] NOT installed: %s", CL_VERSION, err); return; }
    logf_("[GEM Cloth %s] installed | after anim stage exe+0x%llX (was -> exe+0x%llX) | Find exe+0x%llX SetLocalD exe+0x%llX Update exe+0x%llX Name exe+0x%llX | skeleton = entity+0x%X | entity map exe+0x%llX | battle clock %s | eHuman vtable %s%llX, skin = human+0x%X | map wind %s%llX | %d Hz, %d iterations, max %d units | dead test %s (man+0x%X -> +0x%X -> flags +0x%X): when dead %d / downed %d the cloth runs %.1f s more, then %s",
          CL_VERSION, OFF(g_site), OFF(g_siteOrig), OFF(g_find), OFF(g_setLocalD), OFF(g_update), OFF(g_nameCtor), g_skelOff, OFF(g_entMap),
          g_simClk ? "found" : "NOT found (PC clock)", g_humanVt ? "exe+0x" : "NOT FOUND ", g_humanVt ? OFF(g_humanVt) : 0ULL, g_skinOff,
          !cfg_wind ? "off (Wind=0) " : g_windDir ? "exe+0x" : "NOT FOUND (no wind) ", (cfg_wind && g_windDir) ? OFF(g_windDir) : 0ULL,
          cfg_hz, cfg_iters, g_instCap, g_vExt ? "found" : "NOT FOUND (cloth stays on the dead)", g_vExt, g_vVit, g_vFlags,
          cfg_offDead, cfg_offDowned, cfg_offDelay, cfg_offFreeze ? "freezes" : "goes back to rest");
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        char path[MAX_PATH], exe[MAX_PATH], *nm;
        DWORD n = GetModuleFileNameA(inst, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH - 16) return TRUE;
        char *dot = strrchr(path, '.');
        if (dot) *dot = 0;
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        nm = strrchr(exe, '\\'); nm = nm ? nm + 1 : exe;
        int server = strstr(nm, "_server") != NULL;
        snprintf(g_ini, sizeof g_ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_ed") ? "_editor" : (server ? "_server" : ""));
        read_cfg();
        if (server) { logf_("[GEM Cloth %s] dedicated server: nothing to draw, not installed", CL_VERSION); return TRUE; }
        install();
    }
    return TRUE;
}
#else
#include "cl_test.inc"
#endif
