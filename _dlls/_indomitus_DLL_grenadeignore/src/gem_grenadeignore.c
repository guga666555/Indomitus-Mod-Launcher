/*
 * GEM GrenadeIgnore - Invictus launcher payload dll (Call to Arms: Gates of Hell 1.069)
 *
 * The engine's AI grenade dodge is Actor::eGrenadeScanner: vtable slot 2 scans the unit's nearby entities and
 * marks one as danger (+0x10 found, +0x28 entity); slot 1 then hides or runs. A danger is
 *   - a "grenade": category list 3, within bomb/detect_grenades, entity flag +0x1C0 bit 28 clear, whose stuff item
 *     tags contain "grenade" and which moves slower than 3 x a global speed, or
 *   - an "explosive": entity flag +0x1C0 bit 13, within bomb/detect_explosives,
 * and in both cases within bomb/danger_zone.
 *
 * This dll swaps slot 2. A unit with none of the ini rule tags gets the engine's own scan, untouched. A unit with a
 * rule tag gets a copy of the same scan (calling the engine's own helper functions) that passes over every danger
 * whose stuff item carries one of that rule's item tags. Everything else (explosives, other grenades) still counts.
 *
 * Found at startup: the class by RTTI, slot 2 by its full byte signature (game / server share one, the editor has
 * its own), every engine address the copy needs from fixed spots inside that signature. Anything off -> not hooked.
 * Entity tags: TagContainer offset from the {tags} action (as GEM KnightHUD / TeamTags).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "sigs.h"

#define GI_VERSION "0.2.0"
#define GI_NAME    "GEM GrenadeIgnore"
#define GI_SECT    "GrenadeIgnore"

#define MAX_RULES 8
#define MAX_ITEMS 16
typedef struct { char unit[48]; int nitems; char item[MAX_ITEMS][48]; } Rule;
static Rule g_rule[MAX_RULES];
static int  g_nrules;
static int  cfg_enabled = 1, cfg_log = 1, cfg_logtags = 20;

/* ------------------------------------------------------------------------------------ */
/* log                                                                                  */
/* ------------------------------------------------------------------------------------ */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static volatile LONG g_lines;
static CRITICAL_SECTION g_logcs;
static int g_logcs_ok;

static void logf_(const char *fmt, ...)
{
    if (g_lines > 3000) return;
    if (g_logcs_ok) EnterCriticalSection(&g_logcs);
#ifndef GI_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    FILE *out = g_log;
    if (out) {
        SYSTEMTIME st; GetLocalTime(&st);
        fprintf(out, "%02d:%02d:%02d.%03d [" GI_NAME "] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    }
#else
    FILE *out = stdout;
#endif
    if (out) {
        va_list ap; va_start(ap, fmt);
        vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
        va_end(ap);
        g_lines++;
    }
    if (g_logcs_ok) LeaveCriticalSection(&g_logcs);
}
/* capped by a shared counter (thread safe enough: a few lines over the cap at worst) */
#define LOG_N(counter, max, ...) do { if (cfg_log && (counter) < (max)) { InterlockedIncrement(&(counter)); logf_(__VA_ARGS__); } } while (0)

/* ------------------------------------------------------------------------------------ */
/* PE / pattern helpers (as GEM KnightHUD)                                              */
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
static int in_image(const void *a)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    return (const uint8_t *)a >= g_base && (const uint8_t *)a < g_base + nt->OptionalHeader.SizeOfImage;
}

static uint8_t *find_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    const uint8_t *q = pat;
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == q[0] && !memcmp(p + i, q, m)) return p + i;
    return NULL;
}

typedef struct { uint8_t b[1024], m[1024]; int n; } Sig;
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
static uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *rel32_target(const uint8_t *ins, int disp_at, int ins_len) { return (uint8_t *)ins + ins_len + (int32_t)rd32(ins + disp_at); }
static uint8_t *next_call(uint8_t *p, size_t window)
{
    for (size_t i = 0; i < window; i++)
        if (p[i] == 0xE8) { uint8_t *t = rel32_target(p + i, 1, 5); if (in_text(t)) return t; }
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
/* RTTI type descriptor of a class (what the engine's dynamic_cast takes) */
static uint8_t *find_td(const char *decorated)
{
    size_t m = strlen(decorated) + 1;
    for (uint8_t *p = g_data.p; (p = find_bytes(p, g_data.p + g_data.n - p, decorated, m)); p++)
        if (p == g_data.p || p[-1] == 0) return p - 16;
    return NULL;
}

/* ------------------------------------------------------------------------------------ */
/* engine types                                                                         */
/* ------------------------------------------------------------------------------------ */
typedef struct { union { char buf[16]; const char *ptr; } u; size_t size, cap; } MsString;   /* MSVC std::string */
#ifdef GI_TEST
static void ms_view(MsString *s, const char *c)
{
    size_t n = strlen(c);
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, c, n); s->cap = 15; }
    else { s->u.ptr = c; s->cap = n; }
    s->size = n;
}
#endif
static const char *ms_text(const MsString *s, size_t maxlen)
{
    if (s->size > maxlen || s->cap < s->size || s->cap < 15) return NULL;
    return s->cap > 15 ? s->u.ptr : s->u.buf;
}
#define VT(o)        (*(void ***)(o))
#define PTR(o, off)  (*(uint8_t **)((uint8_t *)(o) + (off)))
#define U32(o, off)  (*(uint32_t *)((uint8_t *)(o) + (off)))
#define U64(o, off)  (*(uint64_t *)((uint8_t *)(o) + (off)))
#define F32(o, off)  (*(float *)((uint8_t *)(o) + (off)))
#define U8(o, off)   (*(uint8_t *)((uint8_t *)(o) + (off)))

/* entity TagContainer (as KnightHUD) */
#define TC_SELF_A  0x308
#define TC_SELF_B  0x310
#define TC_VEC_BEG 0x318
#define TC_VEC_END 0x320
#define NAME_SIZE  0x60                                  /* engine name object: id qword +0, std::string +0x40 */
#define NAME_STR   0x40

/* layout pinned by the scan signature (these bytes are not wildcarded) */
enum {
    S_BRAIN = 0x08, S_FOUND = 0x10, S_DZ = 0x18, S_EXPL = 0x1C, S_GREN = 0x20, S_DANGER = 0x28,
    B_UNIT = 0x38, U_NEAR = 0xDD0, NEAR_BEG = 0x268, NEAR_END = 0x270, NEAR_STRIDE = 0x18, NEAR_CATS = 4, NEAR_GREN = 3,
    R_FLAGS = 0x10, R_ENT = 0x20, R_FLAG_ANY = 0x20000000,
    E_POS = 0x74, E_FLAGS = 0x1C0, E_EXT = 0x578, EXT_FIRST = 0x20,
    X_ITEM = 0x88, X_COUNT = 0x90, I_DESC = 0x40, D_TAGS_BEG = 0x11E0, D_TAGS_END = 0x11E8
};

typedef char   (*EarlyFn)(void *brain);
typedef void  *(*DynCastFn)(void *obj, long vfdelta, void *src_td, void *dst_td, int is_ref);
typedef float *(*VelFn)(void *ent, float *out);
typedef void   (*ScanFn)(void *scanner);

static EarlyFn   f_early;
static DynCastFn f_dyncast;
static VelFn     f_vel;
static void     *g_tdSrc, *g_tdDst;                      /* eExtender, eStuffExtender */
static uint8_t  *g_gname;                                /* engine name object "grenade" */
static float    *g_speed;                                /* global the grenade speed test scales by 3 */
static float     g_k3 = 3.0f, g_k20 = 20.0f;             /* read from the exe, checked */
static void    **V_SCAN;
static ScanFn    o_scan;
static uint8_t  *g_fnScan;
static uint32_t  o_tags;
static const char *g_sigName = "?";
static int g_okScan, g_okTags;

/* ------------------------------------------------------------------------------------ */
/* finders: NULL = found                                                                */
/* ------------------------------------------------------------------------------------ */
static const char *find_tags(void)
{
    uint8_t *ctor = NULL; int hits = 0;
    o_tags = 0;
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
    uint8_t *cc = next_call(after, 0x20);
    if (!cc || !find_bytes(cc, 0x20, ctor_sig, sizeof ctor_sig)) return "TagContainer ctor not recognised (container layout changed?)";
    uint8_t *ev = ((uint8_t **)vt)[1];
    if (!in_text(ev)) return "tags action execute is not engine code (hooked by a dll loaded earlier)";
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { o_tags = rd32(q + 3); break; }
    if (o_tags < 0x100 || o_tags > 0x400) { o_tags = 0; return "entity tag container offset not found"; }
    return NULL;
}

/* spots inside the scan signature: offset of the instruction, where its disp32 sits, its length */
typedef struct {
    const char *name, *sig;
    int early, dyncast, vel;                             /* E8 calls */
    int tdDst, tdSrc, gname;                             /* lea r, [rip+x] (disp at 3, len 7) */
    int speed, k20;                                      /* movss xmm, [rip+x] (disp at 4, len 8) */
    int k3;                                              /* movss xmm8, [rip+x] (disp at 5, len 9) */
} ScanLayout;
static const ScanLayout LAYOUT[] = {
    { "game/server", SIG_SCAN_GAME, 0x14, 0x14D, 0x1F8, 0x134, 0x13B, 0x190, 0x1E3, 0x100, 0x69 },
    { "editor",      SIG_SCAN_ED,   0x37, 0x12D, 0x2A6, 0x119, 0x120, 0x270, 0x291, 0x0E0, 0x4A },
};

static const char *find_scan(void)
{
    V_SCAN = find_vtable_rtti(".?AVeGrenadeScanner@Actor@@");
    if (!V_SCAN) return "class Actor::eGrenadeScanner not found";
    g_fnScan = (uint8_t *)V_SCAN[2];
    if (!in_text(g_fnScan)) return "scan slot 2 is not engine code (hooked by a dll loaded earlier?)";
    const ScanLayout *L = NULL;
    static Sig sg;
    for (size_t i = 0; i < sizeof LAYOUT / sizeof LAYOUT[0] && !L; i++)
        if (sig_parse(LAYOUT[i].sig, &sg) && g_fnScan + sg.n <= g_text.p + g_text.n && sig_match(g_fnScan, &sg)) L = &LAYOUT[i];
    if (!L) return "scan function bytes differ from 1.069 (game update?)";
    g_sigName = L->name;
    uint8_t *f = g_fnScan;
    if (f[L->early] != 0xE8 || f[L->dyncast] != 0xE8 || f[L->vel] != 0xE8) return "scan: call spots not calls";
    f_early   = (EarlyFn)rel32_target(f + L->early, 1, 5);
    f_dyncast = (DynCastFn)rel32_target(f + L->dyncast, 1, 5);
    f_vel     = (VelFn)rel32_target(f + L->vel, 1, 5);
    g_tdDst   = rel32_target(f + L->tdDst, 3, 7);
    g_tdSrc   = rel32_target(f + L->tdSrc, 3, 7);
    g_gname   = rel32_target(f + L->gname, 3, 7);
    g_speed   = (float *)rel32_target(f + L->speed, 4, 8);
    float *k20 = (float *)rel32_target(f + L->k20, 4, 8);
    float *k3  = (float *)rel32_target(f + L->k3, 5, 9);
    if (!in_text((void *)f_early) || !in_text((void *)f_dyncast) || !in_text((void *)f_vel)) return "scan: a called function is outside the code";
    if (g_tdDst != find_td(".?AVeStuffExtender@Entity@@") || g_tdSrc != find_td(".?AVeExtender@Entity@@")) return "scan: dynamic_cast types are not eExtender -> eStuffExtender";
    if (!in_data(g_gname) || !in_image(g_speed)) return "scan: name / speed globals outside the image";
    if (!in_image(k20) || !in_image(k3) || in_text(k20) || in_text(k3) || *k20 != 20.0f || *k3 != 3.0f) return "scan: constants are not 20 (units per meter) / 3";
    g_k20 = *k20; g_k3 = *k3;
    return NULL;
}

static int find_all(uint8_t *base)
{
    if (!get_sections(base)) return 0;
    const char *e;
    e = find_scan(); g_okScan = !e; if (e) logf_("  grenade scanner: %s", e);
    e = find_tags(); g_okTags = !e; if (e) logf_("  entity tags: %s", e);
    return g_okScan && g_okTags;
}

/* ------------------------------------------------------------------------------------ */
/* rules                                                                                */
/* ------------------------------------------------------------------------------------ */
static int name_is(const uint8_t *nm, const char *s)
{
    const MsString *m = (const MsString *)(nm + NAME_STR);
    const char *t = ms_text(m, 120);
    size_t n = strlen(s);
    return t && m->size == n && !memcmp(t, s, n);
}
/* bit i = rule i applies to this unit (it has the rule's unit tag) */
static unsigned unit_rules(const uint8_t *unit)
{
    if (!g_nrules || !unit) return 0;
    const uint8_t *c = unit + o_tags;
    if (PTR(c, TC_SELF_A) != c || PTR(c, TC_SELF_B) != c) return 0;
    const uint8_t *b = PTR(c, TC_VEC_BEG), *e = PTR(c, TC_VEC_END);
    if (!b || e < b || (size_t)(e - b) > 4096 * NAME_SIZE || (size_t)(e - b) % NAME_SIZE) return 0;
    unsigned m = 0;
    for (const uint8_t *t = b; t < e; t += NAME_SIZE)
        for (int r = 0; r < g_nrules; r++)
            if (!(m & (1u << r)) && name_is(t, g_rule[r].unit)) m |= 1u << r;
    return m;
}
/* the danger's stuff item tag list, NULL if it has none */
static const uint8_t *item_desc(uint8_t *ent)
{
    uint8_t *exts = PTR(ent, E_EXT);
    if (!exts) return NULL;
    uint8_t *x = f_dyncast(PTR(exts, EXT_FIRST), 0, g_tdSrc, g_tdDst, 0);
    if (!x || !PTR(x, X_ITEM) || !U32(x, X_COUNT)) return NULL;
    return PTR(PTR(x, X_ITEM), I_DESC);
}
static int desc_has_gname(const uint8_t *d)
{
    const uint8_t *b = PTR(d, D_TAGS_BEG), *e = PTR(d, D_TAGS_END);
    for (const uint8_t *t = b; t < e; t += NAME_SIZE) if (U64(t, 0) == U64(g_gname, 0)) return 1;
    return 0;
}
static volatile LONG n_tagLog, n_ignLog, n_entLog;
static int desc_ignored(const uint8_t *d, unsigned rules, int *which)
{
    const uint8_t *b = PTR(d, D_TAGS_BEG), *e = PTR(d, D_TAGS_END);
    if (!b || e < b || (size_t)(e - b) > 256 * NAME_SIZE) return 0;
    for (int r = 0; r < g_nrules; r++) {
        if (!(rules & (1u << r))) continue;
        for (const uint8_t *t = b; t < e; t += NAME_SIZE)
            for (int i = 0; i < g_rule[r].nitems; i++)
                if (name_is(t, g_rule[r].item[i])) { *which = r; return 1; }
    }
    return 0;
}
/* the danger entity's own entity tags (gas cloud fakes add "gasgrenade" in {on spawn}: after {explosive 1} they are
   an explosive, found without a stuff item) */
static int ent_ignored(const uint8_t *ent, unsigned rules, int *which)
{
    const uint8_t *c = ent + o_tags;
    if (PTR(c, TC_SELF_A) != c || PTR(c, TC_SELF_B) != c) return 0;
    const uint8_t *b = PTR(c, TC_VEC_BEG), *e = PTR(c, TC_VEC_END);
    if (!b || e < b || (size_t)(e - b) > 4096 * NAME_SIZE || (size_t)(e - b) % NAME_SIZE) return 0;
    for (int r = 0; r < g_nrules; r++) {
        if (!(rules & (1u << r))) continue;
        for (const uint8_t *t = b; t < e; t += NAME_SIZE)
            for (int i = 0; i < g_rule[r].nitems; i++)
                if (name_is(t, g_rule[r].item[i])) { *which = r; return 1; }
    }
    return 0;
}
static void ent_tags_text(const uint8_t *ent, char *out, size_t n)
{
    size_t k = 0; out[0] = 0;
    const uint8_t *c = ent + o_tags;
    if (PTR(c, TC_SELF_A) != c || PTR(c, TC_SELF_B) != c) { snprintf(out, n, "(no tag container)"); return; }
    const uint8_t *b = PTR(c, TC_VEC_BEG), *e = PTR(c, TC_VEC_END);
    if (!b || e < b || (size_t)(e - b) > 256 * NAME_SIZE) { snprintf(out, n, "(unreadable)"); return; }
    for (const uint8_t *t = b; t < e && k + 2 < n; t += NAME_SIZE) {
        const MsString *m = (const MsString *)(t + NAME_STR); const char *s = ms_text(m, 120);
        int w = snprintf(out + k, n - k, "%s%.*s", k ? " " : "", s ? (int)m->size : 1, s ? s : "?");
        if (w < 0) break; k += (size_t)w;
    }
    if (!k) snprintf(out, n, "(none)");
}
static void desc_tags_text(const uint8_t *d, char *out, size_t n)
{
    size_t k = 0; out[0] = 0;
    const uint8_t *b = PTR(d, D_TAGS_BEG), *e = PTR(d, D_TAGS_END);
    if (!b || e < b || (size_t)(e - b) > 256 * NAME_SIZE) { snprintf(out, n, "(unreadable)"); return; }
    for (const uint8_t *t = b; t < e && k + 2 < n; t += NAME_SIZE) {
        const MsString *m = (const MsString *)(t + NAME_STR); const char *s = ms_text(m, 120);
        int w = snprintf(out + k, n - k, "%s%.*s", k ? " " : "", s ? (int)m->size : 1, s ? s : "?");
        if (w < 0) break; k += (size_t)w;
    }
}

/* ------------------------------------------------------------------------------------ */
/* the scan copy (game exe+0x91FFA0 logic), with the rule filter                         */
/* ------------------------------------------------------------------------------------ */
static void scan_filtered(uint8_t *s, unsigned rules)
{
    U8(s, S_FOUND) = 0;
    uint8_t *brain = PTR(s, S_BRAIN);
    if (f_early(brain)) return;
    for (int cat = 0; cat < NEAR_CATS; cat++) {
        uint8_t *nl = PTR(PTR(brain, B_UNIT), U_NEAR);
        uint8_t **it = *(uint8_t ***)(nl + cat * NEAR_STRIDE + NEAR_BEG), **end = *(uint8_t ***)(nl + cat * NEAR_STRIDE + NEAR_END);
        for (; it != end; it++) {
            uint8_t *rec = *it, *ent = PTR(rec, R_ENT);
            if (!ent) continue;
            uint8_t *unit = PTR(PTR(s, S_BRAIN), B_UNIT);
            float dy = F32(unit, E_POS + 4) - F32(ent, E_POS + 4);
            float dx = F32(unit, E_POS) - F32(ent, E_POS);
            float dz = F32(unit, E_POS + 8) - F32(ent, E_POS + 8);
            float d2 = dy * dy + dx * dx + dz * dz;
            int gren = 0, expl = 0;
            const uint8_t *desc = NULL; int descRead = 0;
            if (cat == NEAR_GREN) {
                float r = g_k20 * F32(s, S_GREN);
                if (((U32(rec, R_FLAGS) & R_FLAG_ANY) || r * r > d2) && !((U32(ent, E_FLAGS) >> 28) & 1)) {
                    desc = item_desc(ent); descRead = 1;
                    if (desc && desc_has_gname(desc)) {
                        float v[4], *pv = f_vel(ent, v);
                        float lim = *g_speed * g_k3;
                        float sp = pv[0] * pv[0] + pv[1] * pv[1] + pv[2] * pv[2];
                        if (lim * lim > sp) gren = 1;
                    }
                }
            }
            if ((U32(ent, E_FLAGS) >> 13) & 1) {
                float r = g_k20 * F32(s, S_EXPL);
                if ((U32(rec, R_FLAGS) & R_FLAG_ANY) || r * r > d2) expl = 1;
            }
            if (!gren && !expl) continue;
            float r = g_k20 * F32(s, S_DZ);
            if (!(r * r > d2)) continue;
            /* a danger the engine would take: does this unit ignore its item? */
            if (!descRead) desc = item_desc(ent);
            {
                int which = -1;
                if (ent_ignored(ent, rules, &which)) {
                    LOG_N(n_ignLog, 40, "ignored: rule %d (unit tag \"%s\"), by the danger's entity tag", which + 1, g_rule[which].unit);
                    continue;
                }
            }
            if (!desc && n_entLog < cfg_logtags) {
                char tl[400]; ent_tags_text(ent, tl, sizeof tl);
                LOG_N(n_entLog, cfg_logtags, "danger seen by a rule unit: %s%s, list %d, no stuff item; entity flags %08X, entity tags: %s",
                      gren ? "grenade" : "", expl ? (gren ? "+explosive" : "explosive") : "", cat, U32(ent, E_FLAGS), tl);
            }
            if (desc) {
                int which = -1;
                if (n_tagLog < cfg_logtags) {
                    char tl[400]; desc_tags_text(desc, tl, sizeof tl);
                    LOG_N(n_tagLog, cfg_logtags, "danger seen by a rule unit: %s%s, item tags: %s", gren ? "grenade" : "", expl ? (gren ? "+explosive" : "explosive") : "", tl);
                }
                if (desc_ignored(desc, rules, &which)) {
                    LOG_N(n_ignLog, 40, "ignored: rule %d (unit tag \"%s\")", which + 1, g_rule[which].unit);
                    continue;
                }
            }
            U8(s, S_FOUND) = 1;
            PTR(s, S_DANGER) = ent;
            break;
        }
    }
}

static volatile LONG n_filtered;
static void hk_scan(void *s)
{
    uint8_t *brain = PTR(s, S_BRAIN);
    unsigned rules = brain ? unit_rules(PTR(brain, B_UNIT)) : 0;
    if (!rules) { o_scan(s); return; }
    InterlockedIncrement(&n_filtered);
    scan_filtered((uint8_t *)s, rules);
}

/* ------------------------------------------------------------------------------------ */
/* ini                                                                                  */
/* ------------------------------------------------------------------------------------ */
static void trim(char *s)
{
    char *p = s; while (*p == ' ' || *p == '\t') p++;
    memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s); while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = 0;
}
/* "unit_tag : item_tag, item_tag" -> rule; 0 = bad */
static int parse_rule(const char *txt, Rule *r)
{
    char buf[600]; snprintf(buf, sizeof buf, "%s", txt);
    char *colon = strchr(buf, ':');
    if (!colon) return 0;
    *colon = 0;
    memset(r, 0, sizeof *r);
    trim(buf); if (!buf[0] || strlen(buf) >= sizeof r->unit) return 0;
    strcpy(r->unit, buf);
    for (char *p = colon + 1; *p && r->nitems < MAX_ITEMS; ) {
        char *e = strchr(p, ','); if (e) *e = 0;
        char it[64]; snprintf(it, sizeof it, "%s", p); trim(it);
        if (it[0] && strlen(it) < sizeof r->item[0]) strcpy(r->item[r->nitems++], it);
        if (!e) break; p = e + 1;
    }
    return r->nitems > 0;
}
static const char *DEF_RULE[MAX_RULES] = { "astartes : fraggrenade, mortargas", "gasmask : gasgrenade" };
static void load_ini(const char *ini)
{
    cfg_enabled = GetPrivateProfileIntA(GI_SECT, "Enabled", 1, ini);
    cfg_log     = GetPrivateProfileIntA(GI_SECT, "Log", 1, ini);
    cfg_logtags = GetPrivateProfileIntA(GI_SECT, "LogItemTags", 20, ini);
    if (cfg_logtags < 0) cfg_logtags = 0;
    if (cfg_logtags > 500) cfg_logtags = 500;
    g_nrules = 0;
    for (int i = 0; i < MAX_RULES; i++) {
        char key[16], val[600]; snprintf(key, sizeof key, "Rule%d", i + 1);
        GetPrivateProfileStringA(GI_SECT, key, DEF_RULE[i] ? DEF_RULE[i] : "", val, sizeof val, ini);
        trim(val);
        if (!val[0]) continue;
        if (parse_rule(val, &g_rule[g_nrules])) g_nrules++;
        else logf_("ini: %s=\"%s\" is not \"unit_tag : item_tag, item_tag\" - skipped", key, val);
    }
}

#include "grenade_actions.h"
static int vt_swap(void **slot, void *expect, void *fn)
{
    DWORD old;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) return 0;
    void *was = InterlockedCompareExchangePointer(slot, fn, expect);
    VirtualProtect(slot, 8, old, &old);
    return was == expect;
}
#ifndef GI_TEST
static void install(const char *exe)
{
    if (_strnicmp(exe, "call_to_arms", 12)) return;
    if (!cfg_enabled) { logf_(GI_NAME " " GI_VERSION ": Enabled=0, not installed"); return; }
    uint8_t *base = (uint8_t *)GetModuleHandleW(NULL);
    int ok = find_all(base);
    logf_(GI_NAME " " GI_VERSION " loaded into %s (timestamp %08X)", exe, g_timestamp);
    int buttons = g_base && ga_prepare() && vt_swap(ga_custom+GA_READ, (void*)ga_read, (void*)ga_read_action);
    logf_("grenade buttons: %s",buttons ? "ON (inferno, gas, stun)" : "OFF (action layout or reader changed)");
    int hooked = 0;
    if (ok && g_nrules) {
        o_scan = (ScanFn)g_fnScan;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        hooked = vt_swap(V_SCAN + 2, g_fnScan, (void *)hk_scan);
    }
    logf_("%-22s %s", "grenade ignore", !ok ? "OFF (engine code not recognised - the engine's own dodge is unchanged)" : !g_nrules ? "OFF (no rules in the ini)" : hooked ? "ON" : "OFF (slot swap failed)");
    if (g_okScan) logf_("engine: eGrenadeScanner vtable exe+0x%llX scan slot 2 exe+0x%llX (%s bytes) | early-out exe+0x%llX dynamic_cast exe+0x%llX speed fn exe+0x%llX | name \"grenade\" exe+0x%llX speed global exe+0x%llX",
                        EXE_OFF(V_SCAN), EXE_OFF(g_fnScan), g_sigName, EXE_OFF(f_early), EXE_OFF(f_dyncast), EXE_OFF(f_vel), EXE_OFF(g_gname), EXE_OFF(g_speed));
    if (g_okTags) logf_("engine: entity tag container +0x%X", o_tags);
    for (int r = 0; r < g_nrules; r++) {
        char items[600] = ""; size_t k = 0;
        for (int i = 0; i < g_rule[r].nitems; i++) k += (size_t)snprintf(items + k, sizeof items - k, "%s%s", i ? ", " : "", g_rule[r].item[i]);
        logf_("ini: rule %d: units tagged \"%s\" ignore grenades whose item tags include: %s", r + 1, g_rule[r].unit, items);
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_logcs); g_logcs_ok = 1;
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
        install(nm);
    }
    return TRUE;
}

#else
/* ------------------------------------------------------------------------------------ */
/* offline test: gi_test.exe [<exe>]                                                    */
/*   no argument: the filter on fake engine objects, with fake engine helpers           */
/*   <exe>: the finders on the mapped exe, compared with the static RE, then the REAL   */
/*          engine scan and the copy run side by side on fake objects (paths that make  */
/*          no engine calls besides the field-only early-out)                           */
/* ------------------------------------------------------------------------------------ */
static int g_fail;
#define CHECK(c, ...) do { int ok_ = (c); printf("  %-4s ", ok_ ? "ok" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) g_fail = 1; } while (0)

/* fake world */
static uint8_t f_scan[0x40], f_brain[0x400], f_unit[0x600], f_near[0x300];
static uint8_t f_rec[16][0x40], f_ent[16][0x600], f_exts[16][0x40], f_x[16][0xA0], f_item[16][0x50], f_desc[16][0x1200];
static uint8_t f_utags[8][NAME_SIZE], f_itags[16][4][NAME_SIZE], f_etags[16][2][NAME_SIZE], f_gname[NAME_SIZE];
static uint8_t *f_list[NEAR_CATS][16];
static float f_vel3[16][3], f_speedv = 1.0f;
static int f_nent;

static char  fk_early(void *b) { return U8(b, 0x3F0) != 0; }
static void *fk_dyncast(void *o, long d, void *a, void *b, int r) { (void)d; (void)a; (void)b; (void)r; return o; }
static float *fk_vel(void *e, float *out) { int i = (int)(((uint8_t *)e - &f_ent[0][0]) / sizeof f_ent[0]); memcpy(out, f_vel3[i], 12); return out; }
static void fake_name(uint8_t *n, const char *s, uint64_t id) { memset(n, 0, NAME_SIZE); U64(n, 0) = id; ms_view((MsString *)(n + NAME_STR), s); }
static uint64_t tag_id(const char *s) { uint64_t h = 1469598103934665603ull; while (*s) h = (h ^ (uint8_t)*s++) * 1099511628211ull; return h; }

static void fake_reset(const char **unitTags, int nut)
{
    memset(f_scan, 0, sizeof f_scan); memset(f_brain, 0, sizeof f_brain); memset(f_unit, 0, sizeof f_unit); memset(f_near, 0, sizeof f_near);
    memset(f_list, 0, sizeof f_list); f_nent = 0;
    PTR(f_scan, S_BRAIN) = f_brain; F32(f_scan, S_DZ) = 3; F32(f_scan, S_EXPL) = 7; F32(f_scan, S_GREN) = 5;
    PTR(f_brain, B_UNIT) = f_unit; PTR(f_unit, U_NEAR) = f_near;
    for (int c = 0; c < NEAR_CATS; c++) { *(uint8_t ***)(f_near + c * NEAR_STRIDE + NEAR_BEG) = f_list[c]; *(uint8_t ***)(f_near + c * NEAR_STRIDE + NEAR_END) = f_list[c]; }
    uint8_t *c = f_unit + o_tags; PTR(c, TC_SELF_A) = c; PTR(c, TC_SELF_B) = c;
    for (int i = 0; i < nut; i++) fake_name(f_utags[i], unitTags[i], tag_id(unitTags[i]));
    PTR(c, TC_VEC_BEG) = f_utags[0]; PTR(c, TC_VEC_END) = f_utags[0] + (size_t)nut * NAME_SIZE;
}
/* cat, distance in meters, flags (bit 13 explosive / 28 grenade-off), item tags (NULL = no stuff item), speed */
static int fake_ent(int cat, float meters, uint32_t eflags, const char **itags, int nit, float speed)
{
    int i = f_nent++;
    memset(f_rec[i], 0, sizeof f_rec[i]); memset(f_ent[i], 0, sizeof f_ent[i]); memset(f_exts[i], 0, sizeof f_exts[i]); memset(f_x[i], 0, sizeof f_x[i]);
    memset(f_item[i], 0, sizeof f_item[i]); memset(f_desc[i], 0, sizeof f_desc[i]);
    PTR(f_rec[i], R_ENT) = f_ent[i];
    F32(f_ent[i], E_POS) = meters * 20.0f; U32(f_ent[i], E_FLAGS) = eflags;
    PTR(f_ent[i], E_EXT) = f_exts[i];
    if (itags) {
        PTR(f_exts[i], EXT_FIRST) = f_x[i]; PTR(f_x[i], X_ITEM) = f_item[i]; U32(f_x[i], X_COUNT) = 1; PTR(f_item[i], I_DESC) = f_desc[i];
        for (int k = 0; k < nit; k++) fake_name(f_itags[i][k], itags[k], tag_id(itags[k]));
        PTR(f_desc[i], D_TAGS_BEG) = f_itags[i][0]; PTR(f_desc[i], D_TAGS_END) = f_itags[i][0] + (size_t)nit * NAME_SIZE;
    }
    f_vel3[i][0] = speed; f_vel3[i][1] = f_vel3[i][2] = 0;
    uint8_t ***e = (uint8_t ***)(f_near + cat * NEAR_STRIDE + NEAR_END);
    *(*e)++ = f_rec[i];
    return i;
}
static void fake_ent_tags(int i, const char **t, int nt)
{
    uint8_t *c = f_ent[i] + o_tags; PTR(c, TC_SELF_A) = c; PTR(c, TC_SELF_B) = c;
    for (int k = 0; k < nt; k++) fake_name(f_etags[i][k], t[k], tag_id(t[k]));
    PTR(c, TC_VEC_BEG) = f_etags[i][0]; PTR(c, TC_VEC_END) = f_etags[i][0] + (size_t)nt * NAME_SIZE;
}
static volatile LONG n_orig;
static void fk_orig(void *s) { (void)s; InterlockedIncrement(&n_orig); }

static void logic_test(void)
{
    printf("logic (fake engine objects and helpers)\n");
    o_tags = 0x1D0; f_early = fk_early; f_dyncast = fk_dyncast; f_vel = fk_vel; o_scan = fk_orig;
    fake_name(f_gname, "grenade", tag_id("grenade")); g_gname = f_gname; g_speed = &f_speedv; g_k3 = 3; g_k20 = 20;
    load_ini("?:\\none.ini");
    CHECK(g_nrules == 2 && !strcmp(g_rule[0].unit, "astartes") && g_rule[0].nitems == 2 && !strcmp(g_rule[0].item[0], "fraggrenade") && !strcmp(g_rule[0].item[1], "mortargas") && !strcmp(g_rule[1].unit, "gasmask") && g_rule[1].nitems == 1,
          "default rules: astartes -> fraggrenade, mortargas; gasmask -> gasgrenade (Astartes breeds carry gasmask too)");
    const char *FRAG[] = { "size2", "grenade", "fraggrenade", "fg" }, *GAS[] = { "plague", "fg", "grenade", "gasgrenade" }, *FAKE[] = { "grenade", "gasgrenade" };
    const char *KRAK[] = { "size2", "krak", "grenade", "kraknade" }, *SAT[] = { "satchel" };
    const char *SM[] = { "crew", "astartes", "gasmask", "sm_default_tx_00" }, *SM_NOMASK[] = { "crew", "astartes" }, *DK[] = { "soldier", "faction_guard", "gasmask" }, *IG[] = { "soldier", "faction_guard" };

    fake_reset(IG, 2); fake_ent(3, 2, 0, FRAG, 4, 0); n_orig = 0; hk_scan(f_scan);
    CHECK(n_orig == 1, "guardsman (no rule tag): the engine's own scan runs");
    fake_reset(SM, 4); int a = fake_ent(3, 2, 0, FRAG, 4, 0); (void)a; n_orig = 0; hk_scan(f_scan);
    CHECK(n_orig == 0 && !U8(f_scan, S_FOUND), "astartes, frag 2 m away: copy runs, no danger");
    fake_reset(SM, 4); fake_ent(3, 2, 0, GAS, 4, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "astartes, thrown gas grenade 2 m: no danger");
    fake_reset(SM, 4); fake_ent(3, 1, 0, FAKE, 2, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "astartes, gas cloud fake grenade 1 m: no danger");
    fake_reset(SM, 4); int k = fake_ent(3, 2, 0, KRAK, 4, 0); hk_scan(f_scan);
    CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "astartes, krak grenade 2 m: still a danger");
    fake_reset(DK, 3); k = fake_ent(3, 2, 0, FRAG, 4, 0); hk_scan(f_scan);
    CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "gasmask guardsman, frag 2 m: still a danger");
    fake_reset(DK, 3); fake_ent(3, 1, 0, FAKE, 2, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "gasmask guardsman, gas fake grenade 1 m: no danger");
    fake_reset(DK, 3); fake_ent(3, 1, 0, GAS, 4, 0); k = fake_ent(3, 2.5f, 0, FRAG, 4, 0); hk_scan(f_scan);
    CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "gasmask, gas grenade first + frag behind it in the same list: the frag is the danger");
    fake_reset(SM, 4); k = fake_ent(1, 2, 1u << 13, SAT, 1, 0); hk_scan(f_scan);
    CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "astartes, explosive (flag bit 13) 2 m: still a danger");
    fake_reset(SM, 4); fake_ent(1, 2, 1u << 13, FAKE, 2, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "astartes, an explosive-flagged gas fake: ignored too (any list)");
    { const char *GT[] = { "gasgrenade" }, *OT[] = { "activated" };
      fake_reset(DK, 3); k = fake_ent(0, 1, 1u << 13, NULL, 0, 0); fake_ent_tags(k, GT, 1); hk_scan(f_scan);
      CHECK(!U8(f_scan, S_FOUND), "gasmask, gas fake after {explosive 1}: no stuff item, entity tag gasgrenade: no danger");
      fake_reset(SM, 4); k = fake_ent(3, 1, 1u << 13, NULL, 0, 0); fake_ent_tags(k, GT, 1); hk_scan(f_scan);
      CHECK(!U8(f_scan, S_FOUND), "astartes, the same in the grenade list: no danger");
      fake_reset(DK, 3); k = fake_ent(0, 1, 1u << 13, NULL, 0, 0); fake_ent_tags(k, OT, 1); hk_scan(f_scan);
      CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "gasmask, explosive with no item and other entity tags: still a danger");
      fake_reset(IG, 2); k = fake_ent(0, 1, 1u << 13, NULL, 0, 0); fake_ent_tags(k, GT, 1); n_orig = 0; hk_scan(f_scan);
      CHECK(n_orig == 1, "Cadian next to the tagged gas fake: the engine's own scan runs (he runs)"); }
    fake_reset(SM_NOMASK, 2); k = fake_ent(3, 1, 0, GAS, 4, 0); hk_scan(f_scan);
    CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "astartes WITHOUT the gasmask tag, gas grenade: a danger (gas comes from the gasmask rule)");
    { const char *BIG[] = { "fake_grenade_20", "grenade", "fg" };
      fake_reset(DK, 3); k = fake_ent(3, 1, 0, BIG, 3, 0); hk_scan(f_scan);
      CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "gasmask, fake_grenade_20 (medium gas cloud, no gasgrenade tag): still a danger");
      { const char *MT[] = { "mortargas" };
        fake_reset(SM, 4); k = fake_ent(0, 1, 1u << 13, NULL, 0, 0); fake_ent_tags(k, MT, 1); hk_scan(f_scan);
        CHECK(!U8(f_scan, S_FOUND), "astartes, plague mortar cloud fake (entity tag mortargas): no danger");
        fake_reset(DK, 3); k = fake_ent(0, 1, 1u << 13, NULL, 0, 0); fake_ent_tags(k, MT, 1); hk_scan(f_scan);
        CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "gasmask guardsman, plague mortar cloud fake: still a danger"); }
      fake_reset(SM, 4); k = fake_ent(0, 1, 1u << 13, NULL, 0, 0); hk_scan(f_scan);
      CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k], "astartes, untagged explosive fake (biobomb cloud after {explosive 1}): still a danger"); }
    fake_reset(DK, 3); fake_ent(3, 4, 0, FRAG, 4, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "frag 4 m (inside detect 5, outside danger zone 3): no danger, as the engine");
    fake_reset(DK, 3); fake_ent(3, 2, 0, FRAG, 4, 10.0f); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "frag still flying (speed 10 > 3 x 1): no danger, as the engine");
    fake_reset(DK, 3); fake_ent(3, 2, 1u << 28, FRAG, 4, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "frag with entity flag bit 28: no danger, as the engine");
    fake_reset(DK, 3); fake_ent(2, 2, 0, FRAG, 4, 0); hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "frag in list 2 (not the grenade list): no danger, as the engine");
    fake_reset(DK, 3); int k1 = fake_ent(0, 2, 1u << 13, SAT, 1, 0); int k2 = fake_ent(3, 2, 0, FRAG, 4, 0); hk_scan(f_scan);
    CHECK(U8(f_scan, S_FOUND) && PTR(f_scan, S_DANGER) == f_ent[k2] && k1 != k2, "dangers in list 0 and list 3: the last list wins, as the engine");
    fake_reset(DK, 3); fake_ent(3, 2, 0, FRAG, 4, 0); U8(f_brain, 0x3F0) = 1; hk_scan(f_scan);
    CHECK(!U8(f_scan, S_FOUND), "early-out true: nothing scanned");
    { Rule r; CHECK(parse_rule(" orks : stikk , ,gasgrenade ", &r) && !strcmp(r.unit, "orks") && r.nitems == 2 && !strcmp(r.item[0], "stikk") && !strcmp(r.item[1], "gasgrenade"), "rule parsing");
      CHECK(!parse_rule("astartes", &r) && !parse_rule(" : frag", &r) && !parse_rule("x :", &r), "bad rules refused"); }
    { uint8_t *c = f_unit + o_tags; fake_reset(SM, 4); PTR(c, TC_SELF_A) = f_unit; CHECK(unit_rules(f_unit) == 0, "unit tag container without self pointers: no rule (engine scan)"); }
}

/* the REAL engine scan vs the copy on paths with no engine calls but the early-out */
static void parity_test(void)
{
    printf("parity: the engine's scan function vs the copy (mapped exe)\n");
    ScanFn real = (ScanFn)g_fnScan;
    EarlyFn realEarly = f_early;
    o_tags = 0x1D0; f_dyncast = fk_dyncast; f_vel = fk_vel;
    const char *SM[] = { "astartes" };
    struct { int cat; float m; uint32_t fl; const char *what; } C[] = {
        { 0, 2, 1u << 13, "explosive 2 m list 0" }, { 1, 6.5f, 1u << 13, "explosive 6.5 m (outside danger zone)" }, { 2, 8, 1u << 13, "explosive 8 m (outside detect)" },
        { 3, 6, 0, "grenade-list entity 6 m (outside detect 5)" }, { 3, 2, 1u << 28, "grenade-list entity with bit 28" }, { 0, 2, 0, "plain entity 2 m" },
        { 3, 2.9f, (1u << 28) | (1u << 13), "bit 28 + explosive 2.9 m" },
    };
    int n = (int)(sizeof C / sizeof C[0]);
    for (int i = 0; i < n; i++) {
        uint8_t res[2][2]; uint8_t *dang[2];
        for (int pass = 0; pass < 2; pass++) {
            fake_reset(SM, 1); fake_ent(C[i].cat, C[i].m, C[i].fl, NULL, 0, 0);
            if (i == 6) fake_ent(0, 1, 1u << 13, NULL, 0, 0);
            U32(f_brain, 0x398) = 0;                     /* the real early-out: false */
            f_early = realEarly;
            if (pass == 0) real(f_scan); else scan_filtered(f_scan, 1);
            res[pass][0] = U8(f_scan, S_FOUND); dang[pass] = PTR(f_scan, S_DANGER);
        }
        CHECK(res[0][0] == res[1][0] && (!res[0][0] || dang[0] == dang[1]), "%-44s engine found=%d copy found=%d", C[i].what, res[0][0], res[1][0]);
    }
}

static uintptr_t test_reader(void *obj,void *stream)
{
    return VT(obj)==(void**)stream ? 777 : 0;
}
static void test_actions(void)
{
    int ready=ga_prepare();
    CHECK(ready,"native throw tables and action name offset");
    if(!ready) return;
    CHECK(vt_swap(ga_custom+GA_READ,(void*)ga_read,(void*)ga_read_action),"custom reader installed");
    ga_read=test_reader;
    const char *cases[]={"throw_inferno_grenade","throw_gas_grenade","throw_stun_grenade","throw_ap_grenade","throw_gas_grenade2","jetpack","overcharge",""};
    for(int i=0;i<8;i++){
        uint8_t obj[0x890]={0};
        VT(obj)=ga_custom;
        fake_name(obj+GA_NAME,cases[i],i+1);
        U8(obj,0x460)=47;
        uintptr_t result=((GARead)VT(obj)[GA_READ])(obj,i<3 ? ga_table+1 : ga_custom);
        CHECK(result==777 && U8(obj,0x460)==47 && VT(obj)[0]==ga_custom[0] &&
              (i>=3 || (VT(obj)[-1]==ga_ap[-1] && !memcmp(VT(obj)+1,ga_ap+1,31*sizeof(void*)))),
              "read dispatch, throw, count, id and cleanup: %s",cases[i][0] ? cases[i] : "(empty)");
    }
}
int main(int argc, char **argv)
{
    if (argc < 2) { logic_test(); printf(g_fail ? "SOME FAILED\n" : "ALL OK\n"); return g_fail; }
    HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("%s: load failed %lu\nSOME FAILED\n", argv[1], GetLastError()); return 1; }
    printf("finders on %s\n", argv[1]);
    int ok = find_all((uint8_t *)m);
    CHECK(ok, "scanner (%s layout) and entity tags found", g_sigName);
    if (ok) {
        printf("  vtable exe+0x%llX scan exe+0x%llX | early exe+0x%llX dyncast exe+0x%llX vel exe+0x%llX | td %llX -> %llX | name exe+0x%llX speed exe+0x%llX | tags +0x%X\n",
               EXE_OFF(V_SCAN), EXE_OFF(g_fnScan), EXE_OFF(f_early), EXE_OFF(f_dyncast), EXE_OFF(f_vel), EXE_OFF(g_tdSrc), EXE_OFF(g_tdDst), EXE_OFF(g_gname), EXE_OFF(g_speed), o_tags);
        const char *nm = strrchr(argv[1], '\\'); nm = nm ? nm + 1 : argv[1];
        struct { const char *exe; unsigned long long vt, fn, early, dc, vel, tds, tdd, gn, sp; } K[] = {
            { "call_to_arms.exe",        0x1110C48, 0x91FFA0, 0x91B200, 0xF3A598, 0x73A2A0, 0x14D8B50, 0x14D8B78, 0x15A32A0, 0x15754C0 },
            { "call_to_arms_server.exe", 0xE0F598,  0x7322F0, 0x72D4D0, 0xC7CAB8, 0x54D580, 0x11411D0, 0x11411F8, 0x11EA790, 0x11BEB50 },
            { "call_to_arms_ed.exe",     0xF70A28,  0x79DC40, 0x798D20, 0xD28858, 0x5AD430, 0x1346690, 0x13466B8, 0x13FE9D0, 0x13D2960 },
        };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, K[i].exe))
            CHECK(EXE_OFF(V_SCAN) == K[i].vt && EXE_OFF(g_fnScan) == K[i].fn && EXE_OFF(f_early) == K[i].early && EXE_OFF(f_dyncast) == K[i].dc && EXE_OFF(f_vel) == K[i].vel &&
                  EXE_OFF(g_tdSrc) == K[i].tds && EXE_OFF(g_tdDst) == K[i].tdd && EXE_OFF(g_gname) == K[i].gn && EXE_OFF(g_speed) == K[i].sp && o_tags == 0x1D0,
                  "every address equals the static RE of %s 1.069", K[i].exe);
        load_ini("?:\\none.ini");
        parity_test();
        test_actions();
    }
    printf(g_fail ? "SOME FAILED\n" : "ALL OK\n");
    return g_fail;
}
#endif
