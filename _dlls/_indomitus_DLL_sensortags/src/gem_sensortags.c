/* GEM SensorTags 0.4 - switch a unit's sensor off with an entity tag (Call to Arms: Gates of Hell, GEM 2, 1.067)
 *
 * While an actor (human, vehicle, gun) carries the tag "sensor_off" (ini Tag=), its sensor is off:
 * it sees nothing, spots nothing, its seen list is cleared. Remove the tag and the sensor comes back
 * in whatever state the engine wants for it at that moment. Plain entity tags: {tags add "sensor_off"},
 * {tags remove "sensor_off"}, breed tags through TeamTags/BreedTags-style dlls, triggers, anything.
 *
 * Engine (all found at runtime, nothing hard-coded; game 1.067 addresses for reference):
 *   eSensor (RTTI .?AVeSensor@Actor@@), one per actor at actor+0xDD0, owner actor at sensor+0x260
 *   (actors without a {sensor} block share a dummy sensor with owner 0, never touched here).
 *   sensor+0x18 = "off" byte. Every reader tests it against 0 (quant exe+0x873B00, IsActive
 *   exe+0x873C70, the seen-units pass exe+0x879FAC). Every writer does
 *     cmp [s+0x18],v ; je ; mov [s+0x18],v ; call [vtbl+0x58]   (slot 11 = clear seen lists)
 *   (place enter/exit with {turnoff {sensor}} exe+0x77C140/0x77B950, SetSenseless exe+0x9259B0,
 *   control-mode changes exe+0x7A21C0/0xA13A90/0xD00850).
 *   Quant = vtable slot 13 (+0x68), called every actor tick from eActor::Quant (exe+0x7EFE5B)
 *   whenever the sensor has an owner, off or not.
 * How the dll keeps it off without losing the engine's own value:
 *   while tagged the byte holds 2 + <engine value> (2 or 3). Readers see non-zero = off. Writers
 *   compare 2/3 against 0/1, so they always write and always call clear; the clear hook sees the
 *   value the engine just wrote and turns it back into 2 + value. Tag gone: the quant hook writes
 *   the engine value back (and clears, like the engine does on every change).
 * MP: sensing runs on the host only (clients use eSensorClient, whose quant is a no-op, and get the
 * seen lists from the host), so the host (game or call_to_arms_server.exe) must run the dll.
 * Only the eSensor vtable is patched; eSensorClient is left alone.
 * 0.2 (Alex, Nov 11 2026): the quant hook looks for the tag once per CheckMs per sensor (ini, default 1000;
 *   0 = every quant, as 0.1 did), always on a sensor's first quant. So a unit that spawns tagged is blind from its
 *   first tick, and a tag added or removed later acts within CheckMs. An engine write of the off byte still goes
 *   through the clear hook at once, tag test included, so a held sensor is never switched on in between.
 * 0.3 (Alex, Nov 13 2026) [NoTarget]: an actor carrying the tag "no_target" is no target for enemies. Engine: a sensor's
 *   seen record (eSensor exe+0x878560, record+0x18 = the seen actor) gets its "enemy I may attack" flag only when the
 *   relation is hostile AND bit 15 of [[actor+0xDC8]+0x398] (brain flags) is set. That bit is the engine's "targetable"
 *   state: a seat with {turnoff {targetable}} clears it on enter (exe+0x77CAE3) and sets it on exit (exe+0x77BC71), which
 *   is how vanilla keeps the AI off crew that sit out of view; nothing else writes it. The dll clears the bit while the
 *   tag is on and sets it again when the tag goes, for the actors it cleared itself (a table of held actors, so a crew
 *   seat's own state is never overridden). Looked at with the sensor_off tag, in the same pass over the unit's tags, so
 *   it acts within CheckMs and only on actors that have a sensor of their own. Why: enemies shot at drop pods that were
 *   still being brought in; refusing the weapon pick (MeleeStance 0.7.38) did not stop it, eHumanBrain::TryAttackEnemy
 *   builds its attack order without a weapon too.
 * 0.4 (Alex, Nov 15 2026) [Visors]: a unit held off by the tag also stops DRAWING its sight cones. The cones follow each
 *   visor's own IsActive (game exe+0x890660), which never looks at the sensor's off byte: a visor no crew seat points at
 *   is active whenever it has a vision and a bone, so a waiting Deathstorm pod showed all five turret cones. IsActive
 *   answers "no" when seats reference the visor (word +0x62 != 0) and none of them is occupied (word +0x60 == 0). While
 *   the owner is tagged the dll sets bit 15 of the +0x62 word on every visor of the sensor (vector of visor pointers at
 *   sensor+0x2D8 / +0x2E0) and clears it again when the tag goes. The engine only ever inc/decs that word and tests it
 *   against 0, so the low bits keep counting; a visor whose seat is occupied stays active (crewed units are not hidden).
 *   The mark lives in the visor itself: nothing to remember, nothing stale when a unit dies while held.
 *   Clients: eSensorClient (same layout, a no-op quant in the same slot) gets the visor part only, so the cones also go
 *   on a machine that is not the host. Entity tags set by script exist there too.
 * 0.5 (Nov 30 2026, Alex: call-ins with crew still showed working visors while waiting) [Visors] Crewed: a held visor is
 *   inactive even when its crew seat is occupied (waiting Valkyries / Stormtalons / Furies / Thunderhawk with their
 *   pilots and gunners aboard, drop pods with the pod crew seat filled). Every direct call of visor IsActive (8 call
 *   sites in game / editor / server 1.069; no pointer to it, no tail jump) is sent through a 14-byte stub next to the
 *   exe to hk_isactive, which answers "no" for a visor with the held mark (bit 15 of +0x62) and otherwise calls the
 *   engine function unchanged. Only visors of a tagged unit carry the mark, so untagged units see no change. A held
 *   crewless unit already had every visor inactive under 0.4 (marked, no occupied seat), so the engine already runs
 *   with that state; 0.5 gives crewed held units the same.
 * 0.6 (Nov 30 2026, Alex: the Damocles radar kept seeing with its dish broken) [Visors] OffPrefix: an entity tag
 *   "visor_off_<name>" switches off that one visor of the unit (name = the {visor "<name>"} of its {sensor}, compared
 *   without case), the rest of the sensor runs on. Same mark as 0.4 in another bit: bit 14 of the +0x62 word. Engine
 *   1.069: every sensor loop over the visors (the look-around, the vision-cone test that reads the visor's vision, the
 *   seen pass) skips a visor whose IsActive answers no, so a marked visor neither sees nor draws a cone. A visor no seat
 *   points at (word +0x62 == 0, the Damocles radar) reads inactive to the engine itself once marked (+0x62 != 0, +0x60
 *   == 0); one whose seat is occupied is inactive through the 0.5 IsActive wrapper, which now tests both bits. Name =
 *   the std::string at visor +0x40 (the engine's own info dump prints it as "visor" right before calling IsActive:
 *   game exe+0x889733), found at startup next to that call. Looked at in the same tag pass as sensor_off (CheckMs), on
 *   the host and on clients (cones).
 *
 * Build: build.bat   Offline finder + logic test: build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

#define ST_VERSION "0.6"
#define ST_SECT    "SensorTags"

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;

/* ---------------------------------------------------------------- config */
static int  cfg_enabled = 1, cfg_log = 0;
static char cfg_tag[48] = "sensor_off";
static size_t cfg_taglen = 10;
static int  cfg_nt = 1;                      /* 0.3 [NoTarget] Enabled */
static char cfg_nttag[48] = "no_target";
static size_t cfg_nttaglen = 9;
static uint32_t cfg_check_ms = 1000;        /* 0.2 [SensorTags] CheckMs: ms between two looks at one unit's tags; 0 = every quant */
static int  cfg_vis = 1;                     /* 0.4 [Visors] Enabled */
static int  cfg_vis_crewed = 1;              /* 0.5 [Visors] Crewed */
static char cfg_voff[32] = "visor_off_";    /* 0.6 [Visors] OffPrefix ("" = off) */
static size_t cfg_vofflen = 10;

/* ---------------------------------------------------------------- log */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (g_lines > 5000) return;
#ifndef ST_TEST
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

/* ---------------------------------------------------------------- PE helpers */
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
static int in_text(const void *a)  { return (uint8_t *)a >= g_text.p  && (uint8_t *)a < g_text.p + g_text.n; }
static int in_rdata(const void *a) { return (uint8_t *)a >= g_rdata.p && (uint8_t *)a < g_rdata.p + g_rdata.n; }
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))

static uint8_t *find_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    const uint8_t *q = pat;
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == q[0] && !memcmp(p + i, q, m)) return p + i;
    return NULL;
}
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

static uint8_t *next_call(uint8_t *p, size_t window, uint8_t **site)
{
    for (size_t i = 0; i < window; i++)
        if (p[i] == 0xE8) {
            uint8_t *t = rel32(p + i, 5);
            if (in_text(t)) { if (site) *site = p + i; return t; }
        }
    return NULL;
}

/* vtable of a class by its RTTI name (complete object locator, offset 0) */
static void **find_vtable(const char *rtti)
{
    size_t n = strlen(rtti) + 1;
    uint8_t *td = NULL;
    for (uint8_t *p = g_data.p; p + n <= g_data.p + g_data.n; p++)
        if (*p == '.' && !memcmp(p, rtti, n)) { td = p - 0x10; break; }
    if (!td) return NULL;
    uint32_t tdr = (uint32_t)(td - g_base);
    for (uint8_t *p = g_rdata.p; p + 24 <= g_rdata.p + g_rdata.n; p += 4) {
        uint32_t *col = (uint32_t *)p;
        if (col[0] != 1 || col[1] != 0 || col[3] != tdr || col[5] != (uint32_t)(p - g_base)) continue;
        uint64_t va = (uint64_t)(uintptr_t)p;
        for (uint8_t *q = g_rdata.p; q + 16 <= g_rdata.p + g_rdata.n; q += 8)
            if (*(uint64_t *)q == va) return (void **)(q + 8);
    }
    return NULL;
}

/* ---------------------------------------------------------------- engine bindings */
typedef uint64_t (*QuantFn)(void *s);
typedef void     (*ClearFn)(void *s);

#define TC_SELF_A  0x308
#define TC_SELF_B  0x310
#define TC_VEC_BEG 0x318
#define TC_VEC_END 0x320
#define TAG_SIZE   0x60
#define TAG_STR    0x40
#define SLOT_CLEAR 11                       /* +0x58, the call after every engine write of the off byte */

static void   **vt_sensor;
static uint32_t o_off, o_owner, o_sensor, o_tags, s_quant;
static uint32_t o_brain, o_bflags;          /* 0.3: actor -> brain, brain flags dword (bit 15 = targetable) */
#define B_TARGETABLE 0x8000u
static QuantFn  f_quant;
static ClearFn  f_clear;

/* quant: the slot that calls [rax+0x70] (re-enable timer) and tests cmp byte [rdi+OFF],0,
   and reads the owner as mov rax,[rdi+OWN] (game/server) or cmp qword [rcx+OWN],0 (editor assert) */
static const char *find_sensor(void)
{
    vt_sensor = find_vtable(".?AVeSensor@Actor@@");
    if (!vt_sensor) return "eSensor vtable not found";
    int hits = 0;
    for (uint32_t k = 8; k < 24; k++) {
        uint8_t *f = vt_sensor[k];
        if (!in_text(f)) break;
        uint32_t off = 0, own = 0; int calls70 = 0;
        for (uint8_t *p = f; p < f + 0xA0; p++) {
            if (p[0] == 0xFF && p[1] == 0x50 && p[2] == 0x70) calls70 = 1;
            if (!off && p[0] == 0x80 && p[1] == 0x7F && p[2] >= 0x10 && p[2] < 0x40 && p[3] == 0x00 &&
                (p[4] == 0x75 || (p[4] == 0x0F && p[5] == 0x85))) off = p[2];
            if (!own && p[0] == 0x48 && ((p[1] == 0x8B && p[2] == 0x87) || (p[1] == 0x83 && (p[2] == 0xB9 || p[2] == 0xBF)))) {
                uint32_t d = *(uint32_t *)(p + 3);
                if (d >= 0x100 && d < 0x800 && !(d & 7) && (p[1] == 0x8B || p[7] == 0x00)) own = d;
            }
        }
        if (calls70 && off && own) { hits++; s_quant = k; o_off = off; o_owner = own; f_quant = (QuantFn)f; }
    }
    if (hits != 1) return hits ? "sensor quant slot ambiguous" : "sensor quant slot not found";
    f_clear = (ClearFn)vt_sensor[SLOT_CLEAR];
    if (!in_text(f_clear)) return "sensor clear slot not in .text";

    /* every engine write of the off byte is followed by call [rax+0x58]: mov [rcx+OFF],r8 / imm then the call */
    int writers = 0;
    for (uint8_t *p = g_text.p + 10; p + 3 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0xFF || p[1] != 0x50 || p[2] != SLOT_CLEAR * 8) continue;
        for (uint8_t *w = p - 10; w < p - 2; w++)
            if ((w[0] == 0x88 && (w[1] == 0x41 || w[1] == 0x51) && w[2] == o_off) ||
                (w[0] == 0xC6 && w[1] == 0x41 && w[2] == o_off && w[3] <= 1)) { writers++; break; }
    }
    if (writers < 3) return "off-byte writers not recognised";

    /* actor -> sensor: mov rax,[rbx+SENSOR] ; cmp qword [rax+OWN],0 (eActor::Quant and friends) */
    uint32_t cand = 0; int agree = 0, disagree = 0;
    for (uint8_t *p = g_text.p; p + 15 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B || (p[2] & 0xC0) != 0x80 || (p[2] & 7) == 4) continue;      /* mov r64,[r64+d32] */
        if (p[7] != 0x48 || p[8] != 0x83 || (p[9] & 0xF8) != 0xB8 || (p[9] & 7) == 4) continue;      /* cmp qword [r64+d32],imm8 */
        if (*(uint32_t *)(p + 10) != o_owner || p[14] != 0) continue;
        if (((p[2] >> 3) & 7) != (p[9] & 7)) continue;                    /* the loaded reg is the cmp base */
        uint32_t d = *(uint32_t *)(p + 3);
        if (d < 0x400 || d > 0x4000) continue;
        if (!cand) cand = d;
        if (d == cand) agree++; else disagree++;
    }
    if (!cand || disagree >= agree) return "actor sensor offset not found";
    o_sensor = cand;
    return NULL;
}

/* entity tag container offset, from the {tags add|remove} action (same derivation as GEM TeamTags) */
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
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && in_rdata(rel32(p, 7))) { vt = rel32(p, 7); after = p + 7; break; }
    if (!vt) return "tags action vtable not found";
    static const uint8_t ctor_sig[] = { 0xC6, 0x81, 0x00, 0x03, 0x00, 0x00, 0x00 };            /* mov byte [rcx+0x300],0 */
    uint8_t *cc = next_call(after, 0x20, NULL);
    if (!cc || !find_bytes(cc, 0x20, ctor_sig, sizeof ctor_sig)) return "TagContainer ctor not recognised";
    uint8_t *ev = ((uint8_t **)vt)[1], *p = NULL;
    if (!in_text(ev)) return "tags action execute not in .text";
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { o_tags = *(uint32_t *)(q + 3); p = q + 7; break; }
    if (!p || o_tags < 0x100 || o_tags > 0x400) return "entity tag container offset not found";
    uint8_t *cp = next_call(p, 0x20, NULL);
    if (!cp || !find_bytes(cp, 0x40, ctor_sig, sizeof ctor_sig)) return "TagContainer copy not recognised";
    return NULL;
}

/* 0.3: the targetable bit. Reader: mov r64,[r64+B] ; mov r32,[r64+F] ; shr r32,15 (the sensor's seen-record update), on
   an F that has exactly one and dword [r+F],0xFFFF7FFF (seat enter) and one or dword [r+F],0x8000 (seat exit).
   Not found = [NoTarget] stays off; the sensor part does not depend on it. */
static int count_bitop(uint32_t f, int ext, uint32_t imm)          /* 81 /ext [r+f],imm32 */
{
    int n = 0;
    for (uint8_t *p = g_text.p; p + 10 <= g_text.p + g_text.n; p++)
        if (p[0] == 0x81 && (p[1] & 0xC0) == 0x80 && (p[1] & 7) != 4 && ((p[1] >> 3) & 7) == ext &&
            *(uint32_t *)(p + 2) == f && *(uint32_t *)(p + 6) == imm) n++;
    return n;
}
static const char *find_targetable(void)
{
    int found = 0, readers = 0;
    o_brain = o_bflags = 0;
    for (uint8_t *p = g_text.p; p + 16 <= g_text.p + g_text.n; p++) {
        if ((p[0] & 0xF8) != 0x48 || p[1] != 0x8B || (p[2] & 0xC0) != 0x80 || (p[2] & 7) == 4) continue;     /* mov r64,[r64+B] */
        if (p[7] != 0x8B || (p[8] & 0xC0) != 0x80 || (p[8] & 7) == 4) continue;                               /* mov r32,[r64+F] */
        if (p[13] != 0xC1 || (p[14] & 0xF8) != 0xE8 || p[15] != 0x0F) continue;                               /* shr r32,15 */
        if (((p[2] >> 3) & 7) != (p[8] & 7)) continue;                                                       /* the loaded reg is the base */
        uint32_t b = *(uint32_t *)(p + 3), f = *(uint32_t *)(p + 9);
        if (b < 0x400 || b > 0x4000 || (b & 7) || f < 0x100 || f > 0x1000 || (f & 3)) continue;
        readers++;
        if (count_bitop(f, 4, ~B_TARGETABLE) != 1 || count_bitop(f, 1, B_TARGETABLE) != 1) continue;         /* one clear, one set */
        if (found && (o_brain != b || o_bflags != f)) return "targetable bit ambiguous";
        o_brain = b; o_bflags = f; found = 1;
    }
    if (!found) { o_brain = o_bflags = 0; return readers ? "targetable writers not recognised" : "targetable reader not found"; }
    return NULL;
}
static const char *g_nt_err;

/* 0.4: visors. IsActive holds  cmp word [rbx+REF],0 ; je ; cmp word [rbx+OCC],0  with REF = OCC + 2 (one place in the
   exe). The visor vector: mov r64,[r64+V] ; mov r64,[r64+V+8] followed within 0x30 bytes by a call into that function.
   Not found = [Visors] stays off; the rest does not depend on it. */
static uint32_t o_vref, o_vvec;
static uint32_t o_vname;                    /* 0.6: std::string name in the visor (0 = not found) */
static const char *g_vname_err = "not looked for";
static void   **vt_client;                  /* eSensorClient (none in the editor) */
#define V_HELD 0x8000u
#define V_NAMED 0x4000u                     /* 0.6: switched off by its own visor_off_<name> tag */
/* 0.5: visor IsActive and its call sites */
#define MAX_SITES 32
static uint8_t *g_isactive;
static uint8_t *g_sites[MAX_SITES];
static int      g_nsites;
static const char *g_crew_err = "not looked for";
static const char *find_visors(void)
{
    uint8_t *sig = NULL; int hits = 0;
    o_vref = o_vvec = 0;
    for (uint8_t *p = g_text.p; p + 12 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x66 || p[1] != 0x83 || p[2] != 0x7B || p[4] != 0x00 || p[5] != 0x74) continue;
        if (p[7] != 0x66 || p[8] != 0x83 || p[9] != 0x7B || p[11] != 0x00) continue;
        if (p[3] != p[10] + 2 || p[10] < 0x20 || p[10] > 0x78) continue;
        sig = p; hits++;
    }
    if (hits != 1) return hits ? "visor IsActive ambiguous" : "visor IsActive not found";
    uint32_t ref = sig[3], vec = 0; int n = 0;
    for (uint8_t *p = g_text.p; p + 14 + 0x30 + 5 <= g_text.p + g_text.n; p++) {
        if ((p[0] & 0xFA) != 0x48 || p[1] != 0x8B || (p[2] & 0xC0) != 0x80 || (p[2] & 7) == 4) continue;      /* mov r64,[r64+V] */
        if ((p[7] & 0xFA) != 0x48 || p[8] != 0x8B || (p[9] & 0xC0) != 0x80 || (p[9] & 7) == 4) continue;      /* mov r64,[r64+V+8] */
        uint32_t v = *(uint32_t *)(p + 3);
        if (v < 0x100 || v > 0x800 || (v & 7) || *(uint32_t *)(p + 10) != v + 8) continue;
        for (uint8_t *q = p + 14; q < p + 14 + 0x30; q++) {
            if (q[0] != 0xE8) continue;
            uint8_t *t = rel32(q, 5);
            if (t > sig || sig - t > 0x80) continue;
            if (vec && vec != v) return "visor vector offset ambiguous";
            vec = v; n++; break;
        }
    }
    if (!n) return "visor vector offset not found";
    o_vref = ref; o_vvec = vec;
    vt_client = find_vtable(".?AVeSensorClient@Actor@@");
    g_isactive = NULL; g_nsites = 0;
    {   /* 0.5: the function start = the prologue  mov [rsp+8],rbx ; push rdi ; sub rsp,0x20  within 0x80 bytes before the
           signature, then every E8 call into it (a jmp to it or a pointer to it = patch none). */
        static const uint8_t pro[] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20 };
        uint8_t *st = NULL;
        for (uint8_t *p = sig - sizeof pro; p > sig - 0x80; p--)
            if (!memcmp(p, pro, sizeof pro) && (p[-1] == 0xCC || p[-1] == 0xC3 || p[-1] == 0x90)) { st = p; break; }
        if (!st) { g_crew_err = "visor IsActive start not found"; return NULL; }
        uint64_t va = (uint64_t)(uintptr_t)st;
        for (uint8_t *p = g_rdata.p; p + 8 <= g_rdata.p + g_rdata.n; p += 8)
            if (*(uint64_t *)p == va) { g_crew_err = "visor IsActive has a pointer to it"; return NULL; }
        for (uint8_t *p = g_text.p; p + 5 <= g_text.p + g_text.n; p++) {
            if (p[0] != 0xE8 && p[0] != 0xE9) continue;
            if (rel32(p, 5) != st) continue;
            if (p[0] == 0xE9) { g_crew_err = "visor IsActive has a jump to it"; g_nsites = 0; return NULL; }
            if (g_nsites >= MAX_SITES) { g_crew_err = "visor IsActive: too many callers"; g_nsites = 0; return NULL; }
            g_sites[g_nsites++] = p;
        }
        if (!g_nsites) { g_crew_err = "visor IsActive callers not found"; return NULL; }
        g_isactive = st; g_crew_err = NULL;
    }
    {   /* 0.6: the name. The info dump  lea rdx,[rip+"visor"]  within 0x60 bytes after a call into IsActive; before that
           call, within 0xD0 bytes:  cmp qword [rX+N+0x18],0xF ; lea rdx,[rX+N]  (std::string: data N, size N+0x10,
           capacity N+0x18). One N, from every such site. */
        static const char kw[] = "visor";
        uint8_t *str = NULL;
        for (uint8_t *p = g_rdata.p + 1; p + sizeof kw <= g_rdata.p + g_rdata.n; p++)
            if (p[-1] == 0 && !memcmp(p, kw, sizeof kw)) { str = p; break; }
        if (!str) { g_vname_err = "\"visor\" string not found"; return NULL; }
        uint32_t nm = 0; int sites = 0;
        for (int i = 0; i < g_nsites; i++) {
            uint8_t *c = g_sites[i], *lea = NULL;
            for (uint8_t *q = c + 5; q < c + 0x60; q++)
                if ((q[0] == 0x48 || q[0] == 0x4C) && q[1] == 0x8D && (q[2] & 0xC7) == 0x05 && rel32(q, 7) == str) { lea = q; break; }
            if (!lea) continue;
            /* the visor register: mov rcx,rV right before the call (game and editor: r15) */
            if ((c[-3] & 0xFE) != 0x48 || c[-2] != 0x8B || (c[-1] & 0xF8) != 0xC8) continue;
            int vr = (c[-1] & 7) | ((c[-3] & 1) << 3);
            for (uint8_t *q = c - 0x100; q < c; q++) {
                uint32_t n8 = 0;
                /* game:   cmp qword [rV+N+0x18],0xF ; lea rdx,[rV+N] */
                if ((q[0] & 0xFE) == 0x48 && q[1] == 0x83 && (q[2] & 0xF8) == 0x78 && (q[2] & 7) != 4 && q[4] == 0x0F &&
                    (q[5] & 0xFE) == 0x48 && q[6] == 0x8D && (q[7] & 0xF8) == 0x50 && (q[7] & 7) == (q[2] & 7) &&
                    (q[0] & 1) == (q[5] & 1) && q[3] == (uint8_t)(q[8] + 0x18) && ((q[2] & 7) | ((q[0] & 1) << 3)) == vr) n8 = q[8];
                /* editor: lea rdx,[rV+N] ; cmp qword [rdx+0x18],0xF */
                else if ((q[0] & 0xFE) == 0x48 && q[1] == 0x8D && (q[2] & 0xF8) == 0x50 && (q[2] & 7) != 4 &&
                         q[4] == 0x48 && q[5] == 0x83 && q[6] == 0x7A && q[7] == 0x18 && q[8] == 0x0F &&
                         ((q[2] & 7) | ((q[0] & 1) << 3)) == vr) n8 = q[3];
                if (!n8) continue;
                if (nm && nm != n8) { g_vname_err = "visor name offset ambiguous"; return NULL; }
                nm = n8; sites++; break;
            }
        }
        if (!nm) { g_vname_err = "visor name offset not found"; return NULL; }
        o_vname = nm; g_vname_err = NULL;
    }
    return NULL;
}
static const char *g_vis_err;

static const char *find_all(uint8_t *base)
{
    o_off = o_owner = o_sensor = o_tags = s_quant = 0;
    if (!get_sections(base)) return "sections not found";
    const char *e;
    if ((e = find_sensor())) return e;
    if ((e = find_tags())) return e;
    g_nt_err = find_targetable();
    g_vis_err = find_visors();
    return NULL;
}

/* ---------------------------------------------------------------- tag test */
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

/* 0.6: names from visor_off_<name> tags (pointers into the tag strings, valid during this pass only) */
#define VOFF_MAX 8
typedef struct { const char *n[VOFF_MAX]; size_t len[VOFF_MAX]; int k; } VOff;

/* one pass over the entity's tags: bit 0 = the sensor tag, bit 1 = the no-target tag (0.3); 0.6: vo (may be NULL)
   gets the visor_off_ names */
static int tag_bits_vo(const uint8_t *e, VOff *vo)
{
    const uint8_t *c = e + o_tags;
    if (*(const uint8_t *const *)(c + TC_SELF_A) != c || *(const uint8_t *const *)(c + TC_SELF_B) != c) return 0;
    const uint8_t *b = *(uint8_t *const *)(c + TC_VEC_BEG), *end = *(uint8_t *const *)(c + TC_VEC_END);
    if (!b || end < b || (size_t)(end - b) > 4096 * TAG_SIZE) return 0;
    int r = 0;
    for (const uint8_t *t = b; t < end; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        if (s->size == cfg_taglen && !memcmp(ms_cstr(s), cfg_tag, cfg_taglen)) r |= 1;
        else if (cfg_nt && s->size == cfg_nttaglen && !memcmp(ms_cstr(s), cfg_nttag, cfg_nttaglen)) r |= 2;
        else if (vo && cfg_vofflen && s->size > cfg_vofflen && s->size < cfg_vofflen + 64 && vo->k < VOFF_MAX &&
                 !memcmp(ms_cstr(s), cfg_voff, cfg_vofflen)) {
            vo->n[vo->k] = ms_cstr(s) + cfg_vofflen; vo->len[vo->k] = s->size - cfg_vofflen; vo->k++;
        }
    }
    return r;
}
static int tag_bits(const uint8_t *e) { return tag_bits_vo(e, NULL); }
static int has_tag(const uint8_t *e) { return tag_bits(e) & 1; }

/* the sensor's owner, only if it really is the owner's sensor (actor+SENSOR == s) */
static uint8_t *owner_of(uint8_t *s)
{
    uint8_t *e = *(uint8_t **)(s + o_owner);
    if (!e || *(uint8_t **)(e + o_sensor) != s) return NULL;
    return e;
}

/* ---------------------------------------------------------------- hooks */
static QuantFn orig_quant;
static ClearFn orig_clear;
static volatile LONG g_forced;                                          /* sensors held off right now (log only) */

/* 0.3 [NoTarget]: the actors whose targetable bit the dll cleared. Linear probing over NT_N slots; an address is only
   ever compared, never read through. An actor that dies while held leaves its slot behind: it is dropped when another
   actor turns up at that address untagged, and with the table full the slot unused for longest is taken over. */
#define NT_N 512
static struct { uint8_t *e; uint32_t at; } g_nt[NT_N];
static volatile LONG g_nt_held;
static uint32_t nt_now(void);
static uint32_t nt_home(const uint8_t *e) { return ((uint32_t)((uintptr_t)e >> 4) * 2654435761u) >> 23; }   /* top 9 bits */
static int nt_find(const uint8_t *e, int add)
{
    uint32_t h = nt_home(e), old = h, now = nt_now();
    for (uint32_t i = 0; i < NT_N; i++) {
        uint32_t k = (h + i) & (NT_N - 1);
        if (g_nt[k].e == e) { g_nt[k].at = now; return (int)k; }
        if (!g_nt[k].e) { if (!add) return -1; g_nt[k].e = (uint8_t *)e; g_nt[k].at = now; return (int)k; }
        if ((uint32_t)(now - g_nt[k].at) > (uint32_t)(now - g_nt[old].at)) old = k;
    }
    if (!add) return -1;
    g_nt[old].e = (uint8_t *)e; g_nt[old].at = now; return (int)old;
}
static void nt_drop(int k)                   /* linear-probe delete: later entries of the run move back over the hole */
{
    uint32_t i = (uint32_t)k, j = i;
    g_nt[i].e = NULL;
    for (uint32_t n = 0; n < NT_N; n++) {
        j = (j + 1) & (NT_N - 1);
        if (!g_nt[j].e) return;
        if (((j - nt_home(g_nt[j].e)) & (NT_N - 1)) >= ((j - i) & (NT_N - 1))) { g_nt[i] = g_nt[j]; g_nt[j].e = NULL; i = j; }
    }
}
static void nt_sync(uint8_t *e, int tagged)
{
    if (!cfg_nt || !o_bflags) return;
    uint8_t *br = *(uint8_t **)(e + o_brain);
    if (!br) return;
    uint32_t *fl = (uint32_t *)(br + o_bflags);
    if (tagged) {
        if (!(*fl & B_TARGETABLE)) { if (g_nt_held) nt_find(e, 0); return; }     /* off already (ours, or a crew seat's) */
        *fl &= ~B_TARGETABLE;
        int was = nt_find(e, 0) >= 0;                                            /* held before: the engine set the bit again (seat exit) */
        nt_find(e, 1);
        if (!was) InterlockedIncrement(&g_nt_held);
        if (cfg_log) logf_("no-target on:  entity %p (%ld held)", (void *)e, g_nt_held);
    } else if (g_nt_held) {
        int k = nt_find(e, 0);
        if (k < 0) return;
        nt_drop(k);
        InterlockedDecrement(&g_nt_held);
        if (!(*fl & B_TARGETABLE)) { *fl |= B_TARGETABLE; if (cfg_log) logf_("no-target off: entity %p (%ld held)", (void *)e, g_nt_held); }
        else if (cfg_log) logf_("no-target: stale slot for %p dropped (%ld held)", (void *)e, g_nt_held);
    }
}

/* 0.4 [Visors]: mark / unmark every visor of the sensor. Returns how many words changed. */
static volatile LONG g_vis_marked;
static int vis_sync(uint8_t *s, int tagged)
{
    if (!cfg_vis || !o_vvec) return 0;
    uint8_t **b = *(uint8_t ***)(s + o_vvec), **e = *(uint8_t ***)(s + o_vvec + 8);
    if (!b || e < b || (size_t)(e - b) > 64) return 0;
    int n = 0;
    for (; b < e; b++) {
        uint8_t *v = *b;
        if (!v) continue;
        uint16_t *w = (uint16_t *)(v + o_vref);
        if (tagged) { if (!(*w & V_HELD)) { *w |= V_HELD; n++; InterlockedIncrement(&g_vis_marked); } }
        else if (*w & V_HELD) { *w &= (uint16_t)~V_HELD; n++; InterlockedDecrement(&g_vis_marked); }
    }
    return n;
}

/* 0.6: mark the visors named by the unit's visor_off_ tags, unmark the rest. Returns how many words changed. */
static volatile LONG g_vis_named;
static int vis_named(uint8_t *s, const VOff *vo)
{
    if (!cfg_vis || !o_vvec || !o_vname || !cfg_vofflen) return 0;
    uint8_t **b = *(uint8_t ***)(s + o_vvec), **e = *(uint8_t ***)(s + o_vvec + 8);
    if (!b || e < b || (size_t)(e - b) > 64) return 0;
    int n = 0;
    for (; b < e; b++) {
        uint8_t *v = *b;
        if (!v) continue;
        uint16_t *w = (uint16_t *)(v + o_vref);
        int off = 0;
        if (vo->k) {
            const MsString *nm = (const MsString *)(v + o_vname);
            if (nm->size && nm->size < 64 && nm->cap >= nm->size) {
                const char *c = ms_cstr(nm);
                for (int i = 0; i < vo->k && !off; i++)
                    if (vo->len[i] == nm->size && !_strnicmp(vo->n[i], c, nm->size)) off = 1;
            }
        }
        if (off) { if (!(*w & V_NAMED)) { *w |= V_NAMED; n++; InterlockedIncrement(&g_vis_named); } }
        else if (*w & V_NAMED) { *w &= (uint16_t)~V_NAMED; n++; InterlockedDecrement(&g_vis_named); }
    }
    return n;
}

/* 0.5 [Visors] Crewed: every call of visor IsActive lands here. A visor with the held mark is inactive, occupied seat
   or not; anything else goes to the engine function unchanged. */
typedef uint8_t (*IsActiveFn)(void *visor);
static IsActiveFn orig_isactive;
static uint8_t hk_isactive(void *visor)
{
    if (visor && (*(uint16_t *)((uint8_t *)visor + o_vref) & (V_HELD | V_NAMED))) return 0;      /* 0.6: V_NAMED too */
    return orig_isactive(visor);
}

/* off byte: 0/1 = engine value, untouched; 2/3 = held off by the tag, engine value = byte - 2 */
static void sync(uint8_t *s, uint8_t *e)
{
    uint8_t b = s[o_off];
    VOff vo; vo.k = 0;
    int bits = tag_bits_vo(e, &vo);
    nt_sync(e, bits & 2);
    {   int vn = vis_sync(s, bits & 1);
        if (vn && cfg_log) logf_("visors: entity %p sensor %p, %d visor(s) %s (%ld marked)", (void *)e, (void *)s, vn, (bits & 1) ? "hidden" : "shown", g_vis_marked); }
    {   int vn = vis_named(s, &vo);
        if (vn && cfg_log) logf_("visor_off: entity %p sensor %p, %d visor(s) switched (%d tag(s), %ld off)", (void *)e, (void *)s, vn, vo.k, g_vis_named); }
    if (bits & 1) {
        if (b >= 2) return;
        s[o_off] = (uint8_t)(2 + b);
        if (b == 0) orig_clear(s);                                       /* on -> off: drop the seen lists, as the engine does */
        InterlockedIncrement(&g_forced);
        if (cfg_log) logf_("off: entity %p sensor %p (engine value %d, %ld held)", (void *)e, (void *)s, b, g_forced);
    } else if (b >= 2) {
        uint8_t v = (uint8_t)((b - 2) & 1);
        s[o_off] = v;
        if (v == 0) orig_clear(s);                                       /* back on */
        InterlockedDecrement(&g_forced);
        if (cfg_log) logf_("on:  entity %p sensor %p (engine value %d, %ld held)", (void *)e, (void *)s, v, g_forced);
    }
}

/* 0.2: is this sensor's tag check due? One slot per sensor address, direct-mapped: the sensor last checked through
   that slot and when. A sensor not in its slot is always due (its first quant, or another sensor shares the slot:
   then both are simply checked on every quant, as 0.1 did for everyone), so a check can come early but never more
   than CheckMs late. The address is only compared, never read through. A new sensor that lands on the address of
   one checked less than CheckMs ago waits out the rest of that window; that is the one case where the first check is
   not at once. Wall-clock time: sensing runs on the host only, so nothing here has to match another machine. */
#ifdef ST_TEST
static uint32_t g_test_now;                 /* the test's clock */
static int g_syncs;                         /* tag checks done from the quant hook */
#define st_now() g_test_now
#else
#define st_now() ((uint32_t)GetTickCount())
#endif
static uint32_t nt_now(void) { return st_now(); }
#define NCHK 4096
static struct { uint8_t *s; uint32_t at; } g_chk[NCHK];
static uint32_t chk_slot(const uint8_t *s) { return ((uint32_t)((uintptr_t)s >> 4) * 2654435761u) >> 20; }   /* top 12 bits */
static int check_due(uint8_t *s)
{
    if (!cfg_check_ms) return 1;
    uint32_t now = st_now(), h = chk_slot(s);
    if (g_chk[h].s == s && (uint32_t)(now - g_chk[h].at) < cfg_check_ms) return 0;
    g_chk[h].s = s; g_chk[h].at = now;
    return 1;
}

static uint64_t hk_quant(void *sv)
{
    uint8_t *s = sv, *e = owner_of(s);
    if (e && check_due(s)) {
#ifdef ST_TEST
        g_syncs++;
#endif
        sync(s, e);
    }
    return orig_quant(sv);
}

/* 0.4: a client-side sensor (eSensorClient). Its own quant does nothing; only the visor marks are kept in step with the tag. */
static QuantFn orig_cquant;
static int g_client_seen;
static uint64_t hk_cquant(void *sv)
{
    uint8_t *s = sv, *e = owner_of(s);
    if (e && check_due(s)) {
        if (!g_client_seen) { g_client_seen = 1; logf_("  visors: client sensors are ticking (first one: entity %p)", (void *)e); }
        VOff vo; vo.k = 0;
        int vn = vis_sync(s, tag_bits_vo(e, &vo) & 1) + vis_named(s, &vo);
        if (vn && cfg_log) logf_("visors (client): entity %p sensor %p, %d visor(s) changed (%ld marked, %ld off)", (void *)e, (void *)s, vn, g_vis_marked, g_vis_named);
    }
    return orig_cquant(sv);
}

/* the engine wrote 0/1 into a held sensor (it always does: 2/3 never equals its value) and calls
   clear: keep that value and hold the sensor off again */
static void hk_clear(void *sv)
{
    uint8_t *s = sv, b = s[o_off];
    if (b < 2) {
        uint8_t *e = owner_of(s);
        if (e && has_tag(e)) {
            s[o_off] = (uint8_t)(2 + b);
            if (cfg_log) logf_("held: entity %p sensor %p, engine wrote %d", (void *)e, (void *)s, b);
        }
    }
    orig_clear(sv);
}

/* ---------------------------------------------------------------- config */
static void load_ini(const char *ini)
{
    char buf[64];
    cfg_enabled = GetPrivateProfileIntA(ST_SECT, "Enabled", 1, ini);
    cfg_log     = GetPrivateProfileIntA(ST_SECT, "Log", 0, ini);
    int ms      = (int)GetPrivateProfileIntA(ST_SECT, "CheckMs", 1000, ini);                /* 0.2 */
    cfg_check_ms = ms < 0 ? 0 : ms > 60000 ? 60000 : (uint32_t)ms;
    cfg_nt = GetPrivateProfileIntA("NoTarget", "Enabled", 1, ini);                              /* 0.3 */
    cfg_vis = GetPrivateProfileIntA("Visors", "Enabled", 1, ini);                               /* 0.4 */
    cfg_vis_crewed = GetPrivateProfileIntA("Visors", "Crewed", 1, ini);                         /* 0.5 */
    GetPrivateProfileStringA("Visors", "OffPrefix", cfg_voff, buf, sizeof buf, ini);                /* 0.6 */
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k < sizeof cfg_voff) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_voff, buf); }
        cfg_vofflen = strlen(cfg_voff); }
    GetPrivateProfileStringA("NoTarget", "Tag", cfg_nttag, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_nttag) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_nttag, buf); }
        cfg_nttaglen = strlen(cfg_nttag); }
    GetPrivateProfileStringA(ST_SECT, "Tag", cfg_tag, buf, sizeof buf, ini);
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) buf[--n] = 0;
    if (n && n < sizeof cfg_tag) {
        for (size_t i = 0; i < n; i++) buf[i] = (char)tolower((unsigned char)buf[i]);   /* engine tags are lowercase */
        strcpy(cfg_tag, buf);
    }
    cfg_taglen = strlen(cfg_tag);
}

#ifndef ST_TEST
static int patch_slot(void **slot, void *hook)
{
    DWORD old;
    if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return 0;
    *slot = hook;
    VirtualProtect(slot, sizeof *slot, old, &old);
    return 1;
}

/* 0.5: a 14-byte stub  jmp [rip+0] ; dq hk_isactive  within rel32 reach of every call site, then each E8 rewritten to
   it. Every site is checked to still call the engine function first (another dll may have moved it): if one does not,
   none is patched. */
static const char *patch_isactive(void)
{
    uint8_t *lo = g_sites[0], *hi = g_sites[0];
    for (int i = 1; i < g_nsites; i++) { if (g_sites[i] < lo) lo = g_sites[i]; if (g_sites[i] > hi) hi = g_sites[i]; }
    for (int i = 0; i < g_nsites; i++)
        if (g_sites[i][0] != 0xE8 || rel32(g_sites[i], 5) != g_isactive) return "a call site no longer calls IsActive";
    uint8_t *stub = NULL;
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000;
    uintptr_t start = ((uintptr_t)g_base & ~(gran - 1));
    for (uintptr_t d = gran; d < 0x70000000u && !stub; d += gran) {                 /* below the exe, then above it */
        if (start > d) stub = VirtualAlloc((void *)(start - d), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (!stub) {
            uintptr_t up = ((uintptr_t)(g_text.p + g_text.n) + d) & ~(gran - 1);
            stub = VirtualAlloc((void *)up, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        }
        if (stub) {
            long long a = (long long)(stub - (hi + 5)), b = (long long)(stub - (lo + 5));
            if (a < INT32_MIN || a > INT32_MAX || b < INT32_MIN || b > INT32_MAX) { VirtualFree(stub, 0, MEM_RELEASE); stub = NULL; }
        }
    }
    if (!stub) return "no memory near the exe for the stub";
    stub[0] = 0xFF; stub[1] = 0x25; *(uint32_t *)(stub + 2) = 0;                   /* jmp qword [rip+0] */
    *(uint64_t *)(stub + 6) = (uint64_t)(uintptr_t)hk_isactive;
    DWORD old;
    VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), stub, 14);
    orig_isactive = (IsActiveFn)g_isactive;
    for (int i = 0; i < g_nsites; i++) {
        uint8_t *p = g_sites[i];
        if (!VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old)) return "VirtualProtect on a call site failed";
        *(int32_t *)(p + 1) = (int32_t)(stub - (p + 5));
        VirtualProtect(p + 1, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
    return NULL;
}

static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM SensorTags %s] NOT installed: %s", ST_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM SensorTags %s] Enabled=0: not installed", ST_VERSION); return; }
    orig_quant = f_quant; orig_clear = f_clear;
    if (!patch_slot(&vt_sensor[SLOT_CLEAR], (void *)hk_clear) || !patch_slot(&vt_sensor[s_quant], (void *)hk_quant)) {
        logf_("[GEM SensorTags] VirtualProtect failed (%lu)", GetLastError()); return;
    }
    logf_("[GEM SensorTags %s] installed | eSensor vtable exe+0x%llX quant slot %u exe+0x%llX clear slot %u exe+0x%llX | "
          "off +0x%X owner +0x%X actor sensor +0x%X tags +0x%X | Tag=%s Log=%d CheckMs=%u%s",
          ST_VERSION, OFF(vt_sensor), s_quant, OFF(f_quant), SLOT_CLEAR, OFF(f_clear),
          o_off, o_owner, o_sensor, o_tags, cfg_tag, cfg_log, cfg_check_ms, cfg_check_ms ? "" : " (every quant)");
    if (!cfg_nt) logf_("  no-target: Enabled=0");
    else if (g_nt_err) logf_("  no-target NOT active: %s", g_nt_err);
    else logf_("  no-target ON: Tag=%s clears the targetable bit (brain +0x%X, flags +0x%X bit 15): enemy sensors do not mark the unit as attackable",
               cfg_nttag, o_brain, o_bflags);
    if (!cfg_vis) logf_("  visors: Enabled=0");
    else if (g_vis_err) logf_("  visors NOT active: %s", g_vis_err);
    else {
        int cl = 0;
        if (vt_client && in_text(vt_client[s_quant]) && vt_client[s_quant] != (void *)f_quant) {
            orig_cquant = (QuantFn)vt_client[s_quant];
            cl = patch_slot(&vt_client[s_quant], (void *)hk_cquant);
        }
        logf_("  visors ON: a held unit's visors are marked inactive (visor +0x%X bit 15, vector at sensor +0x%X): no sight cones | client sensors %s",
              o_vref, o_vvec, cl ? "hooked too" : vt_client ? "NOT hooked" : "none in this exe");
        if (!cfg_vis_crewed) logf_("  visors crewed: Crewed=0 (a visor whose crew seat is occupied stays active)");
        else if (g_crew_err) logf_("  visors crewed NOT active: %s", g_crew_err);
        else {
            const char *pe = patch_isactive();
            if (pe) logf_("  visors crewed NOT active: %s", pe);
            else logf_("  visors crewed ON: visor IsActive exe+0x%llX, %d call site(s) sent through the held-mark test (occupied seats hidden too)",
                       OFF(g_isactive), g_nsites);
        }
        if (!cfg_vofflen) logf_("  visor_off: OffPrefix empty, off");
        else if (g_vname_err) logf_("  visor_off NOT active: %s", g_vname_err);
        else logf_("  visor_off ON: tag %s<visor name> switches that visor off (name at visor +0x%X, mark bit 14)%s",
                   cfg_voff, o_vname, (cfg_vis_crewed && !g_crew_err) ? "" : " - seatless visors only (IsActive not wrapped)");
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
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path,
                 strstr(nm, "_ed") ? "_editor" : (strstr(nm, "_server") ? "_server" : ""));
        load_ini(ini);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* build.bat test -> st_test.exe <exe>: the finders on that mapped exe, then the hold/restore logic
   on a fake sensor + actor (engine functions are not called offline). */
static int g_clears;
static void fake_clear(void *s) { (void)s; g_clears++; }
static uint64_t fake_quant(void *s) { (void)s; return 0; }
static int g_fake_calls;
static uint8_t fake_isactive(void *v) { (void)v; g_fake_calls++; return 1; }

static __attribute__((aligned(16))) uint8_t g_sensor[0x400], g_actor[0x4000], g_tag[3][TAG_SIZE], g_brain[0x800];
static void set_tags(int n, const char **names)
{
    uint8_t *c = g_actor + o_tags;
    *(uint8_t **)(c + TC_SELF_A) = c; *(uint8_t **)(c + TC_SELF_B) = c;
    for (int i = 0; i < n; i++) {
        MsString *s = (MsString *)(g_tag[i] + TAG_STR); memset(s, 0, sizeof *s);
        s->size = strlen(names[i]);
        if (s->size > 15) { s->u.ptr = (char *)names[i]; s->cap = s->size; }                  /* 0.6: long tags on the heap, as the engine */
        else { memcpy(s->u.buf, names[i], s->size + 1); s->cap = 15; }
    }
    *(uint8_t **)(c + TC_VEC_BEG) = g_tag[0]; *(uint8_t **)(c + TC_VEC_END) = g_tag[n];
}
/* an engine writer: cmp ; je ; mov ; call clear */
static void engine_write(uint8_t v) { if (g_sensor[o_off] != v) { g_sensor[o_off] = v; hk_clear(g_sensor); } }

int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 1) {
        HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
        const char *err = find_all((uint8_t *)m);
        if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
        printf("%s:\n  eSensor vtable exe+0x%llX quant slot %u exe+0x%llX clear slot %u exe+0x%llX\n"
               "  off +0x%X owner +0x%X actor sensor +0x%X tags +0x%X\n",
               argv[1], OFF(vt_sensor), s_quant, OFF(f_quant), SLOT_CLEAR, OFF(f_clear), o_off, o_owner, o_sensor, o_tags);
        if (o_off != 0x18 || o_owner != 0x260 || o_sensor != 0xDD0 || s_quant != 13) { printf("  FAIL offsets differ from 1.067\n"); bad = 1; }
        printf("  targetable: brain +0x%X flags +0x%X %s\n", o_brain, o_bflags, g_nt_err ? g_nt_err : "");
        if (g_nt_err || o_brain != 0xDC8 || o_bflags != 0x398) { printf("  FAIL targetable bit not found as in 1.067\n"); bad = 1; }
        printf("  visors: ref +0x%X vector +0x%X client vtable %s %s\n", o_vref, o_vvec, vt_client ? "found" : "none", g_vis_err ? g_vis_err : "");
        if (g_vis_err || o_vref != 0x62 || o_vvec != 0x2D8) { printf("  FAIL visor offsets not found as in 1.067\n"); bad = 1; }
        printf("  visors crewed: IsActive exe+0x%llX, %d call site(s) %s\n", g_isactive ? OFF(g_isactive) : 0ull, g_nsites, g_crew_err ? g_crew_err : "");
        for (int i = 0; i < g_nsites; i++) printf("    call site exe+0x%llX\n", OFF(g_sites[i]));
        if (g_crew_err || g_nsites < 1) { printf("  FAIL visor IsActive callers not found\n"); bad = 1; }
        printf("  visor name: +0x%X %s\n", o_vname, g_vname_err ? g_vname_err : "");
        if (g_vname_err || o_vname != 0x40) { printf("  FAIL visor name offset not found as in 1.069 (+0x40)\n"); bad = 1; }
    } else { o_off = 0x18; o_owner = 0x260; o_sensor = 0xDD0; o_tags = 0x1D0; }
    if (!o_bflags) { o_brain = 0xDC8; o_bflags = 0x398; }
    *(uint8_t **)(g_actor + o_brain) = g_brain; *(uint32_t *)(g_brain + o_bflags) = 0x8001;

    orig_clear = fake_clear; orig_quant = fake_quant;
    cfg_check_ms = 0;                                                    /* the 0.1 table below: a check on every quant */
    *(uint8_t **)(g_sensor + o_owner) = g_actor; *(uint8_t **)(g_actor + o_sensor) = g_sensor;
    const char *on[] = { "soldier", "sensor_off" }, *off[] = { "soldier" };
    struct { const char *what; int tag; int write; uint8_t want; int clears; } st[] = {
        { "untagged tick",                 0, -1, 0, 0 },
        { "tag added -> held (2)",         1, -1, 2, 1 },
        { "tick while held",               1, -1, 2, 0 },
        { "engine wants off (place) -> 3", 1,  1, 3, 1 },
        { "engine wants on -> 2",          1,  0, 2, 1 },
        { "engine wants off again -> 3",   1,  1, 3, 1 },
        { "tag removed -> engine off (1)", 0, -1, 1, 0 },
        { "engine wants on (untagged)",    0,  0, 0, 1 },
        { "tag added while on -> 2",       1, -1, 2, 1 },
        { "tag removed -> on (0)",         0, -1, 0, 1 },
    };
    g_sensor[o_off] = 0;
    for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
        if (st[i].tag) set_tags(2, on); else set_tags(1, off);
        g_clears = 0;
        if (st[i].write >= 0) engine_write((uint8_t)st[i].write);
        hk_quant(g_sensor);
        int ok = g_sensor[o_off] == st[i].want && g_clears == st[i].clears;
        printf("  %-32s byte %d clears %d %s\n", st[i].what, g_sensor[o_off], g_clears, ok ? "OK" : "FAIL");
        if (!ok) bad = 1;
    }
    *(uint8_t **)(g_actor + o_sensor) = NULL;                            /* not the actor's sensor: ignored */
    set_tags(2, on); g_sensor[o_off] = 0; hk_quant(g_sensor);
    printf("  %-32s byte %d %s\n", "foreign owner ignored", g_sensor[o_off], g_sensor[o_off] == 0 ? "OK" : "FAIL");
    if (g_sensor[o_off]) bad = 1;

    /* 0.2 CheckMs: looked at on the first quant, then once per CheckMs; engine writes still act at once */
    {
        #define CK(what, cond) do { int ok_ = (cond); printf("  %-48s byte %d %s\n", what, g_sensor[o_off], ok_ ? "OK" : "FAIL"); if (!ok_) bad = 1; } while (0)
        *(uint8_t **)(g_actor + o_sensor) = g_sensor;
        cfg_check_ms = 1000; memset(g_chk, 0, sizeof g_chk); g_test_now = 50000;
        set_tags(2, on); g_sensor[o_off] = 0; hk_quant(g_sensor);
        CK("CheckMs: spawned tagged, first quant -> 2", g_sensor[o_off] == 2);
        set_tags(1, off); g_test_now += 400; hk_quant(g_sensor);
        CK("CheckMs: tag removed, 400 ms later still 2", g_sensor[o_off] == 2);
        g_test_now += 599; hk_quant(g_sensor);
        CK("CheckMs: 999 ms later still 2", g_sensor[o_off] == 2);
        g_test_now += 1; hk_quant(g_sensor);
        CK("CheckMs: 1000 ms later back on (0)", g_sensor[o_off] == 0);
        set_tags(2, on); g_test_now += 999; hk_quant(g_sensor);
        CK("CheckMs: tag added, 999 ms later still 0", g_sensor[o_off] == 0);
        g_test_now += 1; hk_quant(g_sensor);
        CK("CheckMs: 1000 ms later held (2)", g_sensor[o_off] == 2);
        g_test_now += 10; engine_write(1);
        CK("CheckMs: engine write while held -> 3 at once", g_sensor[o_off] == 3);
        set_tags(1, off); g_test_now += 1000; hk_quant(g_sensor);
        CK("CheckMs: tag gone -> engine value (1)", g_sensor[o_off] == 1);
        set_tags(2, on); g_test_now += 10; engine_write(0);
        CK("CheckMs: tag added + engine write -> 2 at once", g_sensor[o_off] == 2);
        set_tags(1, off); g_test_now += 2000; hk_quant(g_sensor); g_syncs = 0;
        for (int i = 0; i < 1000; i++) { g_test_now += 10; hk_quant(g_sensor); }                /* 10 s of 10 ms quants */
        CK("CheckMs: 1000 quants in 10 s = 10 tag checks", g_syncs == 10 && g_sensor[o_off] == 0);
        uint8_t *other = g_sensor + 16;                                                        /* another sensor in the same slot */
        while (chk_slot(other) != chk_slot(g_sensor)) other += 16;
        int a1 = check_due(g_sensor), b1 = check_due(other), a2 = check_due(g_sensor), b2 = check_due(other);
        CK("CheckMs: two sensors in one slot, both always due", a1 == 0 && b1 == 1 && a2 == 1 && b2 == 1);
        memset(g_chk, 0, sizeof g_chk); g_test_now = 0xFFFFFE00u; int w1 = check_due(g_sensor);
        g_test_now += 0x300; int w2 = check_due(g_sensor); g_test_now += 300; int w3 = check_due(g_sensor);
        CK("CheckMs: tick counter wrap", w1 == 1 && w2 == 0 && w3 == 1);
        cfg_check_ms = 0; g_syncs = 0; for (int i = 0; i < 5; i++) hk_quant(g_sensor);
        CK("CheckMs=0: every quant", g_syncs == 5);
        #undef CK
    }
    /* 0.3 [NoTarget] */
    {
        #define FL (*(uint32_t *)(g_brain + o_bflags))
        #define NK(what, cond) do { int ok_ = (cond); printf("  %-60s flags %04X sensor %d held %ld %s\n", what, FL, g_sensor[o_off], g_nt_held, ok_ ? "OK" : "FAIL"); if (!ok_) bad = 1; } while (0)
        const char *nt[] = { "soldier", "no_target" }, *both[] = { "sensor_off", "drop_pod", "no_target" }, *plain[] = { "soldier" };
        *(uint8_t **)(g_actor + o_sensor) = g_sensor; cfg_check_ms = 0; cfg_nt = 1; g_sensor[o_off] = 0; FL = 0x8001;
        set_tags(1, plain); hk_quant(g_sensor);
        NK("no-target: untagged, bit untouched", FL == 0x8001 && g_nt_held == 0);
        set_tags(2, nt); hk_quant(g_sensor);
        NK("no-target: tag added -> bit 15 cleared, sensor still on", FL == 0x0001 && g_sensor[o_off] == 0 && g_nt_held == 1);
        hk_quant(g_sensor); hk_quant(g_sensor);
        NK("no-target: ticks while held", FL == 0x0001 && g_nt_held == 1);
        FL |= 0x8000; hk_quant(g_sensor);
        NK("no-target: engine set the bit (seat exit) -> cleared again", FL == 0x0001 && g_nt_held == 1);
        set_tags(1, plain); hk_quant(g_sensor);
        NK("no-target: tag removed -> bit back", FL == 0x8001 && g_nt_held == 0);
        FL = 0x0001; hk_quant(g_sensor);
        NK("no-target: untagged, bit off by a crew seat -> left alone", FL == 0x0001 && g_nt_held == 0);
        set_tags(2, nt); hk_quant(g_sensor); set_tags(1, plain); hk_quant(g_sensor);
        NK("no-target: tagged while a seat holds it off -> still off after", FL == 0x0001 && g_nt_held == 0);
        FL = 0x8001; set_tags(3, both); hk_quant(g_sensor);
        NK("no-target + sensor_off together (a pod being brought in)", FL == 0x0001 && g_sensor[o_off] == 2 && g_nt_held == 1);
        set_tags(1, plain); hk_quant(g_sensor);
        NK("both tags removed (pod landed)", FL == 0x8001 && g_sensor[o_off] == 0 && g_nt_held == 0);
        set_tags(2, nt); hk_quant(g_sensor); FL = 0x8001; set_tags(1, plain); hk_quant(g_sensor);
        NK("no-target: stale slot (new actor at the address) dropped", FL == 0x8001 && g_nt_held == 0);
        cfg_nt = 0; set_tags(2, nt); hk_quant(g_sensor);
        NK("no-target: Enabled=0 does nothing", FL == 0x8001 && g_nt_held == 0);
        cfg_nt = 1; *(uint8_t **)(g_actor + o_brain) = NULL; hk_quant(g_sensor);
        NK("no-target: actor without a brain ignored", FL == 0x8001 && g_nt_held == 0);
        *(uint8_t **)(g_actor + o_brain) = g_brain; set_tags(1, plain);
        cfg_check_ms = 1000; memset(g_chk, 0, sizeof g_chk); g_test_now = 900000; hk_quant(g_sensor);
        set_tags(2, nt); g_test_now += 999; hk_quant(g_sensor); int e1 = FL == 0x8001;
        g_test_now += 1; hk_quant(g_sensor);
        NK("no-target: follows CheckMs (999 ms no, 1000 ms yes)", e1 && FL == 0x0001 && g_nt_held == 1);
        set_tags(1, plain); g_test_now += 1000; hk_quant(g_sensor); cfg_check_ms = 0;
        {   /* the held table on its own: 400 addresses in, every second one out, the rest still found, then all out */
            int okc = g_nt_held == 0;
            #define AD(i) ((uint8_t *)(uintptr_t)(0x10000 + (i) * 0x1510))
            for (int i = 0; i < 400; i++) nt_find(AD(i), 1);
            for (int i = 0; i < 400; i++) if (nt_find(AD(i), 0) < 0) okc = 0;
            for (int i = 0; i < 400; i += 2) nt_drop(nt_find(AD(i), 0));
            for (int i = 1; i < 400; i += 2) if (nt_find(AD(i), 0) < 0) okc = 0;
            for (int i = 0; i < 400; i += 2) if (nt_find(AD(i), 0) >= 0) okc = 0;
            for (int i = 1; i < 400; i += 2) nt_drop(nt_find(AD(i), 0));
            int left = 0; for (int i = 0; i < NT_N; i++) if (g_nt[i].e) left++;
            for (int i = 0; i < 700; i++) nt_find(AD(i), 1);                                    /* more than NT_N: the oldest are taken over */
            int full = 0; for (int i = 0; i < NT_N; i++) if (g_nt[i].e) full++;
            memset(g_nt, 0, sizeof g_nt);
            NK("no-target: held table add / find / delete / overflow", okc && left == 0 && full == NT_N);
            #undef AD
        }
        #undef NK
        #undef FL
    }
    /* 0.4 [Visors] */
    {
        #define VK(what, cond) do { int ok_ = (cond); printf("  %-62s refs %04X %04X %04X marked %ld %s\n", what, R(0), R(1), R(2), g_vis_marked, ok_ ? "OK" : "FAIL"); if (!ok_) bad = 1; } while (0)
        static uint8_t vis[3][0x100]; static uint8_t *vec[3] = { vis[0], vis[1], vis[2] };
        #define R(i) (*(uint16_t *)(vis[i] + o_vref))
        #define OCC(i) (*(uint16_t *)(vis[i] + o_vref - 2))
        if (!o_vvec) { o_vref = 0x62; o_vvec = 0x2D8; }
        const char *held[] = { "drop_pod", "sensor_off" }, *plain[] = { "drop_pod" };
        memset(vis, 0, sizeof vis); R(1) = 1; OCC(1) = 0; R(2) = 2; OCC(2) = 1;       /* 0: no seat, 1: empty seat, 2: occupied seat */
        *(uint8_t ***)(g_sensor + o_vvec) = vec; *(uint8_t ***)(g_sensor + o_vvec + 8) = vec + 3;
        *(uint8_t **)(g_actor + o_sensor) = g_sensor; *(uint8_t **)(g_actor + o_brain) = g_brain;
        cfg_check_ms = 0; cfg_vis = 1; g_sensor[o_off] = 0; g_vis_marked = 0;
        set_tags(1, plain); hk_quant(g_sensor);
        VK("visors: untagged, untouched", R(0) == 0 && R(1) == 1 && R(2) == 2 && g_vis_marked == 0);
        set_tags(2, held); hk_quant(g_sensor);
        VK("visors: tag added -> bit 15 on all three", R(0) == 0x8000 && R(1) == 0x8001 && R(2) == 0x8002 && g_vis_marked == 3);
        hk_quant(g_sensor); R(2)++; R(1)--;                                             /* the engine's own inc / dec while held */
        hk_quant(g_sensor);
        VK("visors: engine inc / dec while held keep counting", R(0) == 0x8000 && R(1) == 0x8000 && R(2) == 0x8003 && g_vis_marked == 3);
        set_tags(1, plain); hk_quant(g_sensor);
        VK("visors: tag removed -> counts back, no bit", R(0) == 0 && R(1) == 0 && R(2) == 3 && g_vis_marked == 0);
        cfg_vis = 0; set_tags(2, held); hk_quant(g_sensor);
        VK("visors: Enabled=0 does nothing (sensor still held)", R(0) == 0 && g_sensor[o_off] == 2 && g_vis_marked == 0);
        cfg_vis = 1; set_tags(1, plain); hk_quant(g_sensor);
        *(uint8_t ***)(g_sensor + o_vvec + 8) = vec + 3000; set_tags(2, held); hk_quant(g_sensor);
        VK("visors: an implausible vector is left alone", R(0) == 0 && g_vis_marked == 0);
        *(uint8_t ***)(g_sensor + o_vvec + 8) = vec + 3; set_tags(1, plain); hk_quant(g_sensor);
        orig_cquant = fake_quant; g_sensor[o_off] = 0; set_tags(2, held); hk_cquant(g_sensor);
        VK("visors: client sensor, tag -> marked, off byte untouched", R(0) == 0x8000 && g_sensor[o_off] == 0 && g_vis_marked == 3);
        set_tags(1, plain); hk_cquant(g_sensor);
        VK("visors: client sensor, tag gone -> shown", R(0) == 0 && R(2) == 3 && g_vis_marked == 0);
        /* 0.5 [Visors] Crewed: the IsActive wrapper (engine function faked: "active" for every visor) */
        orig_isactive = fake_isactive; set_tags(1, plain); hk_quant(g_sensor);
        int c0 = hk_isactive(vis[0]) && hk_isactive(vis[1]) && hk_isactive(vis[2]) && g_fake_calls == 3;
        VK("crewed: untagged -> engine answer for all three", c0);
        set_tags(2, held); hk_quant(g_sensor); g_fake_calls = 0;
        int c1 = !hk_isactive(vis[0]) && !hk_isactive(vis[1]) && !hk_isactive(vis[2]) && g_fake_calls == 0;
        VK("crewed: held -> inactive, occupied seat (visor 2) too", c1 && OCC(2) == 1);
        set_tags(1, plain); hk_quant(g_sensor); g_fake_calls = 0;
        int c2 = hk_isactive(vis[2]) && g_fake_calls == 1 && R(2) == 3;
        VK("crewed: tag gone -> engine answer again, seat count kept", c2);
        g_fake_calls = 0; int c3 = hk_isactive(NULL) == 1 && g_fake_calls == 1;
        VK("crewed: null visor passed to the engine", c3);
        /* 0.6 visor_off_<name>: visor 0 "main", 1 "Radar" (no seat), 2 "driver" (occupied seat) */
        if (!o_vname) o_vname = 0x40;
        {   const char *vn[3] = { "main", "Radar", "driver" };
            for (int i = 0; i < 3; i++) { MsString *m = (MsString *)(vis[i] + o_vname); memset(m, 0, sizeof *m);
                m->size = strlen(vn[i]); memcpy(m->u.buf, vn[i], m->size + 1); m->cap = 15; } }
        R(0) = 0; R(1) = 0; R(2) = 1; OCC(2) = 1; g_vis_marked = 0; g_vis_named = 0;
        const char *ro[] = { "drop_pod", "visor_off_radar" }, *ro2[] = { "visor_off_radar", "sensor_off", "visor_off_driver" },
                   *rx[] = { "visor_off_rada", "visor_off_radars", "visor_off_" };
        set_tags(1, plain); hk_quant(g_sensor);
        VK("visor_off: no tag, untouched", R(0) == 0 && R(1) == 0 && R(2) == 1 && g_vis_named == 0);
        set_tags(2, ro); hk_quant(g_sensor); g_fake_calls = 0;
        int n1 = hk_isactive(vis[0]) && !hk_isactive(vis[1]) && hk_isactive(vis[2]) && g_fake_calls == 2;
        VK("visor_off: visor_off_radar -> only Radar (any case) marked + inactive", R(1) == 0x4000 && R(0) == 0 && R(2) == 1 && g_vis_named == 1 && n1);
        hk_quant(g_sensor);
        VK("visor_off: ticks while tagged, no double count", R(1) == 0x4000 && g_vis_named == 1);
        set_tags(3, ro2); hk_quant(g_sensor);
        VK("visor_off: + sensor_off + visor_off_driver", R(0) == 0x8000 && R(1) == 0xC000 && R(2) == 0xC001 && g_vis_named == 2 && g_vis_marked == 3);
        set_tags(2, ro); hk_quant(g_sensor);
        VK("visor_off: sensor_off + driver tag gone, radar stays", R(0) == 0 && R(1) == 0x4000 && R(2) == 1 && g_vis_named == 1 && g_vis_marked == 0);
        set_tags(1, plain); hk_quant(g_sensor); g_fake_calls = 0;
        int n2 = hk_isactive(vis[1]) && g_fake_calls == 1;
        VK("visor_off: tag gone -> unmarked, engine answer", R(1) == 0 && g_vis_named == 0 && n2);
        set_tags(3, rx); hk_quant(g_sensor);
        VK("visor_off: near names / empty name match nothing", R(0) == 0 && R(1) == 0 && R(2) == 1 && g_vis_named == 0);
        set_tags(2, ro); orig_cquant = fake_quant; g_sensor[o_off] = 0; hk_cquant(g_sensor);
        VK("visor_off: client sensor marks it too, off byte untouched", R(1) == 0x4000 && g_sensor[o_off] == 0 && g_vis_named == 1);
        set_tags(1, plain); hk_cquant(g_sensor);
        VK("visor_off: client sensor, tag gone", R(1) == 0 && g_vis_named == 0);
        cfg_vofflen = 0; set_tags(2, ro); hk_quant(g_sensor);
        VK("visor_off: OffPrefix empty does nothing", R(1) == 0 && g_vis_named == 0);
        cfg_vofflen = 10; set_tags(1, plain); hk_quant(g_sensor);
        *(uint8_t ***)(g_sensor + o_vvec) = NULL; *(uint8_t ***)(g_sensor + o_vvec + 8) = NULL;
        #undef VK
        #undef R
        #undef OCC
    }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
