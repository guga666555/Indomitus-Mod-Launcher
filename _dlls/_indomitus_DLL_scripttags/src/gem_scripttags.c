/* GEM ScriptTags 0.11 - entity tags set by script that drive the engine (Call to Arms: Gates of Hell, GEM 2, 1.069)
 *
 * Up to 0.9 this dll was GEM SensorTags (gem_sensortags.dll); renamed at 0.10 (Alex, Dec 6 2026) as it does far more
 * than the sensor tag now. File names follow the dll (gem_scripttags.ini / .log); the ini sections keep their names.
 * A payload must not carry both dlls: both would hook the same engine slots.
 *
 * 0.1 (GEM SensorTags, 1.067):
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
 * 0.7 (Dec 5 2026, Alex: MP bots should use the Marauder airstrike through the engine's recon order) [Recon]: a unit
 *   that carries the entity tag "recon_go_<key>" is handed to the engine's airstrike set-up, with the unit tagged
 *   "recon_at_<key>" as the target. Engine 1.069 (game exe): a human's airstrike click ends in the command at
 *   exe+0xBA32B0, which spawns the roster entry's squad and then, for {action "airstrike:reconnaissance_<N>"}, calls
 *   exe+0xBA2AD0 (player byte*, entity id*, float seconds, float3* spawn, float3* target): owner set, tag no_scavenge,
 *   flight set-up exe+0xBA25C0 (plane put at the spawn point facing the target, 40 m flight command, obstacle
 *   "nothing"), tag no_select_visor, Order::eReconnaisance (fly to the target, circle N seconds, fly back to the spawn
 *   point, delete), and on a network host the message that makes every client do the same. The dll calls that one
 *   function for a plane that is already in the game (a bot bought it as a unit): spawn point = where the plane stands,
 *   Altitude units up. Entity id and target come from the engine's id -> entity map (std::map, its head pointer is the
 *   global the engine's own FindEntityById reads: first call of the function). Looked at in the unit's tag pass
 *   (CheckMs), called after the sensor's own quant, on the host / in single player only (clients run eSensorClient).
 *   The engine tags the plane no_select_visor itself: a plane carrying that tag is never handed over again, and script
 *   reads it as "the airstrike has started".
 * 0.8 (Dec 5 2026, Alex: a Thunderhawk Transport destroyed before its set-down should delete the tank it carries)
 *   [Trailer]: script cannot reach a towed trailer from its tower ({with_linked_entity} / link loops search seats and
 *   link slots only), so a tower that runs {tags add "to_trailer_<word>"} gets <word> added to its trailer, and the
 *   request tag is taken off the tower again (one-shot; no trailer = only that). Engine 1.069: the tower's trailer =
 *   GetTrailer(entity) (game exe+0x78D4E0, editor +0x604420, server +0x5A0820: the first link child of [e+0x560]+0xF8
 *   whose own link record +0x7C is 6), the first call of the {unlink_trailer} action (vtable slot 9). Hook = slot 1
 *   (Execute) of the {tags} action's vtable, after the engine's own Execute: so it runs inside the script action, at the
 *   same moment on every machine that runs the script (MP: every machine needs 0.8, unlike the sensor parts, which are
 *   host only). The tag functions are the action's own (TagContainer ctor / copy / add_all / remove_all / dtor,
 *   FromString, Entity::SetTags; the GEM UserControl derivation). GEM UserControl hooks the same slot late and refuses
 *   to install when the slot is already hooked at its startup, so this hook is put in late too (on the first sensor
 *   tick, host or client), chaining whatever is in the slot then.
 * 0.9 (Dec 5 2026, Alex: vehicles loaded into other vehicles, the drop-offs overhauled) [Cargo]: a carrier that runs
 *   {tags add "cargo_load_<place>"} takes its trailer into its own place <place>: the trailer is unhitched with the
 *   engine's {unlink_trailer} (its vtable slot 9, called with the carrier) and linked into the place with the engine's
 *   own ePlacer::Collect (game exe+0x7904F0, editor +0x6073C0, server +0x5A3830: places, child, place index), the call a
 *   {Link} line of a map or a boarding soldier ends in. A place with a {linkbone} attaches its occupant to that bone
 *   (link type 2): the engine draws the occupant in the bone's frame every frame, runs no chassis step for it (no
 *   physics, no tracks, no tilt) and applies the place's {turnoff} flags; maps and saves keep the link. Script then
 *   reaches the cargo with vanilla words: {with_linked_entity "<place>" {...}}, {unlink} inside it sets it down (the
 *   engine's place release, not the human exit), {delete} inside it removes it. Only the load needs the dll: a tank
 *   spawned towed (MP content spawn, a map {LinkTrailer}) can only become a trailer. The request tag is taken off the
 *   carrier again (one-shot), and the carrier gets the tag cargo_in_<place> once the place holds something (loaded now,
 *   or already: a save, a second request), so a script can retry until then. Nothing happens when the carrier has no
 *   trailer (logged only with Log=1), the place does not exist (name compared without case) or is switched off (place
 *   flag 0x8000). Places = [carrier+0x568]: vector at +0x28 / +0x30,
 *   0x298 bytes per place, name object at +0 (std::string at +0x40), flags +0x248, occupant +0x280 (read from the
 *   {crew_emit} action's place loop and from ePlacer::Collect). Same hook as 0.8: every MP machine needs it.
 * 0.10 (Dec 6 2026, Alex: hide the Thunderfire operator while a Thunderhawk carries it; renamed GEM ScriptTags) [Hatch]:
 *   a vehicle that runs {tags add "hatch_close"} closes its hatch, {tags add "hatch_open"} opens it, as the vanilla hatch
 *   button does. Engine 1.069: the button only sends a network command (type 0x13); its executor (game exe+0xB9B760,
 *   editor +0xAC26B0, server +0x96A8B0) takes the first unit of the command, reads the sub-code byte +0x42 (0x1A = close,
 *   0x19 = open) and tail-jumps to the seal-all function (game exe+0x78E670, editor +0x6055B0, server +0x5A19B0;
 *   rcx = places [entity+0x568], dl = 1 close). That function sets or clears the sealed bit (place flags bit 20) on every
 *   {sealable} place (bit 19) that holds a man (place +0x240 and occupant +0x280 both set), clears it on any other
 *   sealed place, and applies each change (exe+0x78E7B0: a man in a sealed place moves to a free unsealed place of the
 *   same group if there is one, else stays there hidden; his visibility is updated). The dll calls that function
 *   itself, only when it would change a place (so a script may repeat the request) and only when [entity+0x568] is an
 *   ePlacer (its RTTI vtable; no class derives from it). The request tag goes off again (one-shot); the last of the two
 *   in one action wins. A sealable place nobody sits in is skipped by the engine: a script that closes before its crew
 *   is aboard asks again. Found from the executor's bytes (cmp byte [rcx+X],1Ah ; mov rcx,[r8+PLACES] ; sete dl ; jmp)
 *   and checked against the 0.9 place layout. Same hook as 0.8 / 0.9: runs inside the script action on every machine
 *   that runs the script, so every MP machine needs it; the button's network command is not sent.
 * 0.11 (Dec 6 2026, Alex: "can we just use the new dll function to force sealable and unseal even without a hatch
 *   button") [Hatch] Seal: {tags add "hatch_seal"} seals every place that holds a man, {sealable} or not: the dll sets
 *   the {sealable} bit (19) on the manned places that lack it, calls seal-all (close) and clears the bit again. The hatch
 *   button is the def prop "hatch", which the engine adds itself when it reads a def whose placer has a {sealable} place
 *   (game exe+0x80A578, editor +0x68462E: event -2 of the actor def reader, prop added to the def's prop list), so a def
 *   without {sealable} never gets the button while script still hides its crew. hatch_open also opens places sealed this
 *   way: seal-all sets EVERY sealed place to the requested state (sealable or not), only the dll's "no {sealable} place"
 *   check was in the way. Engine readers of the sealed bit test it alone (place apply exe+0x78E7B0: a man in a sealed
 *   place moves to a free unsealed place of the same group if there is one, else is hidden; placer refresh exe+0x790840
 *   keeps sealed places sealed); the sealable bit is read only by seal-all, that refresh and the def reader. The last of
 *   hatch_close / hatch_open / hatch_seal in one action wins.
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

#define ST_VERSION "0.11"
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
static int  cfg_recon = 1;                   /* 0.7 [Recon] Enabled */
static char cfg_rgo[32] = "recon_go_";      /* GoPrefix: on the plane */
static size_t cfg_rgolen = 9;
static char cfg_rat[32] = "recon_at_";      /* AtPrefix: on the target */
static size_t cfg_ratlen = 9;
static float cfg_rsec = 50.0f;               /* Seconds over the target */
static float cfg_ralt = 800.0f;              /* Altitude: units above the plane's own spot it starts at (20 units = 1 m) */
static int  cfg_trl = 1;                     /* 0.8 [Trailer] Enabled */
static char cfg_trlpre[32] = "to_trailer_"; /* Prefix: on the tower */
static size_t cfg_trlprelen = 11;
static int  cfg_cargo = 1;                   /* 0.9 [Cargo] Enabled */
static char cfg_cgpre[32] = "cargo_load_";  /* Prefix: on the carrier, followed by the place name */
static size_t cfg_cgprelen = 11;
static int  cfg_hatch = 1;                   /* 0.10 [Hatch] Enabled */
static char cfg_hclose[32] = "hatch_close"; /* Close: tag that closes the vehicle's hatch */
static size_t cfg_hclen = 11;
static char cfg_hopen[32] = "hatch_open";   /* Open: tag that opens it */
static size_t cfg_holen = 10;
static char cfg_hseal[32] = "hatch_seal";   /* 0.11 Seal: tag that seals every manned place, {sealable} or not */
static size_t cfg_hslen = 10;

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

/* 0.7 [Recon]: the engine's recon airstrike set-up for an entity that exists. It is the one function that names both
   the static Tags "no_scavenge" and "no_select_visor" (each built by a static initialiser: lea rdx,<string> ; lea
   rcx,<global> ; call). From its body: the first call = FindEntityById (mov r8,[rip+MAP] = the id -> entity map head
   pointer), test byte [rax+FLAGS],2 = "is an actor", cmp al,[r+PLAYER] = the owner byte. */
typedef void (*ReconFn)(uint8_t *player, uint32_t *id, float seconds, float *spawn, float *target);
typedef struct MapNode { struct MapNode *left, *parent, *right; uint8_t color, isnil, pad[6]; uint32_t key, pad2; uint8_t *val; } MapNode;
static ReconFn  f_recon;
static MapNode **g_entmap;                  /* address of the engine's pointer to the map head */
static uint32_t o_player, o_eflags;
#define E_POS 0x74                          /* entity origin (float3) */
static const char *g_recon_err = "not looked for";

static int is_lea_to(const uint8_t *p, const uint8_t *target)       /* lea r64,[rip+d] -> target */
{
    return (p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && rel32((uint8_t *)p, 7) == target;
}
/* the global Tag a static initialiser builds from this string: lea rdx,<str> ; lea rcx,<global> */
static uint8_t *static_tag(const char *name)
{
    size_t n = strlen(name);
    uint8_t *glob = NULL;
    for (uint8_t *s = g_rdata.p + 1; s + n + 1 <= g_rdata.p + g_rdata.n; s++) {
        if (s[0] != (uint8_t)name[0] || s[-1] != 0 || memcmp(s, name, n + 1)) continue;
        for (uint8_t *p = g_text.p; p + 14 <= g_text.p + g_text.n; p++) {
            if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x15 || rel32(p, 7) != s) continue;           /* lea rdx,[rip+str] */
            if (p[7] != 0x48 || p[8] != 0x8D || p[9] != 0x0D) continue;                                /* lea rcx,[rip+glob] */
            uint8_t *g = rel32(p + 7, 7);
            if (g < g_data.p || g >= g_data.p + g_data.n) continue;
            if (glob && glob != g) return NULL;
            glob = g;
        }
    }
    return glob;
}
static const char *find_recon(void)
{
    f_recon = NULL; g_entmap = NULL; o_player = o_eflags = 0;
    uint8_t *nsv = static_tag("no_select_visor"), *nosc = static_tag("no_scavenge");
    if (!nsv || !nosc) return "static tags no_select_visor / no_scavenge not found";
    uint8_t *fn = NULL;
    for (uint8_t *p = g_text.p + 0x400; p + 7 <= g_text.p + g_text.n; p++) {
        if (!is_lea_to(p, nsv)) continue;
        uint8_t *st = NULL;                                              /* nearest function start before it: int3, mov rax,rsp */
        for (uint8_t *q = p; q > p - 0x400; q--)
            if (q[-1] == 0xCC && q[0] == 0x48 && q[1] == 0x8B && q[2] == 0xC4) { st = q; break; }
        if (!st) continue;
        int has = 0;
        for (uint8_t *q = st; q < p; q++) if (is_lea_to(q, nosc)) { has = 1; break; }
        if (!has) continue;
        if (fn && fn != st) return "recon set-up ambiguous";
        fn = st;
    }
    if (!fn) return "recon set-up not found";
    uint8_t *site = NULL, *find = next_call(fn, 0x60, &site);
    if (!find || find[0] != 0x4C || find[1] != 0x8B || find[2] != 0x05) return "FindEntityById not recognised";
    static const uint8_t isnil[] = { 0x80, 0x78, 0x19, 0x00 };                                  /* cmp byte [rax+0x19],0 */
    if (!find_bytes(find + 7, 0x20, isnil, sizeof isnil)) return "entity map is not the expected std::map";
    uint8_t *mp = rel32(find, 7);
    if (mp < g_data.p || mp >= g_data.p + g_data.n) return "entity map pointer not in .data";
    for (uint8_t *p = site + 5; p < site + 0x30; p++)
        if (p[0] == 0xF6 && p[1] == 0x40 && p[3] == 0x02) { o_eflags = p[2]; break; }           /* test byte [rax+d8],2 */
    for (uint8_t *p = site + 5; p < site + 0x90; p++)
        if (p[0] == 0x3A && (p[1] & 0xF8) == 0x80 && (p[1] & 7) != 4) {                          /* cmp al,[r64+d32] */
            uint32_t d = *(uint32_t *)(p + 2);
            if (d >= 0x400 && d < 0x4000) { o_player = d; break; }
        }
    if (!o_eflags || !o_player) return "actor flag / owner byte not found in the recon set-up";
    g_entmap = (MapNode **)mp; f_recon = (ReconFn)fn;
    return NULL;
}

/* 0.8 [Trailer]: the {tags} action's own tag functions (GEM UserControl derivation) and GetTrailer */
typedef uint64_t (*TagsExecFn)(void *action, void *ctx, void *c, void *d);
typedef void    *(*TcCtorFn)(void *c);
typedef void    *(*TcCopyFn)(void *dst, const void *src);
typedef void     (*TcAllFn)(void *dst, const void *src);
typedef void     (*TcFromStrFn)(void *c, const MsString *s, char sep);
typedef void     (*SetTagsFn)(void *e, const void *c);
typedef void     (*TcDtorFn)(void *c);
typedef uint8_t *(*GetTrailerFn)(uint8_t *e);
#define TC_SIZE 0x330
static void      **vt_tags;
static TagsExecFn  f_tagsexec;
static TcCtorFn    f_tcctor;
static TcCopyFn    f_tccopy;
static TcAllFn     f_addall, f_rmall;
static TcFromStrFn f_fromstr;
static SetTagsFn   f_settags;
static TcDtorFn    f_tcdtor;
static GetTrailerFn f_trailer;
static uint32_t    o_actcont, o_addflag;    /* the action's own tag container, its add (1) / remove (0) byte */
static const char *g_trl_err = "not looked for";

/* the {"name", ctor} entry of a script action in .data -> the vtable its ctor stores */
static void **action_vtable(const char *name)
{
    size_t n = strlen(name) + 1;
    uint8_t *ctor = NULL; int hits = 0;
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
        if (!in_rdata(str) || !in_text(fn)) continue;
        if (memcmp(str, name, n) || str[-1] != 0) continue;
        ctor = fn; hits++;
    }
    if (hits != 1) return NULL;
    for (uint8_t *p = ctor; p < ctor + 0x80; p++)
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && in_rdata(rel32(p, 7))) return (void **)rel32(p, 7);
    return NULL;
}

static const char *find_trailer(void)
{
    vt_tags = action_vtable("tags");
    if (!vt_tags) return "tags action vtable not found";
    uint8_t *after = NULL;
    {   uint8_t *ctor = NULL;                                            /* the ctor again, for the TagContainer ctor call */
        for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
            uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
            if (in_rdata(str) && in_text(fn) && !memcmp(str, "tags", 5) && str[-1] == 0) { ctor = fn; break; }
        }
        for (uint8_t *p = ctor; p && p < ctor + 0x80; p++)
            if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && rel32(p, 7) == (uint8_t *)vt_tags) { after = p + 7; break; }
    }
    if (!after) return "tags action ctor not recognised";
    static const uint8_t ctor_sig[] = { 0xC6, 0x81, 0x00, 0x03, 0x00, 0x00, 0x00 };            /* mov byte [rcx+0x300],0 */
    uint8_t *cc = next_call(after, 0x20, NULL);
    if (!cc || !find_bytes(cc, 0x20, ctor_sig, sizeof ctor_sig)) return "TagContainer ctor not recognised";
    f_tcctor = (TcCtorFn)cc;

    /* Execute (slot 1): mov rdx,[ctx] ; add rdx,TAGS ; call copy ; cmp byte [action+ADD],0 ; lea rdx,[action+CONT] ;
       je REMOVE ; call add_all ; ... call remove_all ; lea rdx,[rsp+0x20] ; call SetTags ; lea rcx,[rsp+0x20] ; call dtor */
    uint8_t *ev = (uint8_t *)vt_tags[1], *p = NULL, *site = NULL, *addp = NULL;
    if (!in_text(ev)) return "tags action execute not in .text (already hooked at startup?)";
    f_tagsexec = (TagsExecFn)ev;
    uint32_t tg = 0;
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { tg = *(uint32_t *)(q + 3); addp = q; p = q + 7; break; }
    if (!p || tg != o_tags) return "tags action: entity tag container offset differs";
    int deref = 0;                                                       /* entity = [ctx]: mov rdx,[rdx] / mov rdx,[rbx] */
    for (uint8_t *q = ev; q < addp; q++)
        if (q[0] == 0x48 && q[1] == 0x8B && (q[2] == 0x12 || q[2] == 0x13)) deref = 1;
    if (!deref) return "tags action: entity is not [ctx]";
    uint8_t *cp = next_call(p, 0x20, &site);
    if (!cp || !find_bytes(cp, 0x40, ctor_sig, sizeof ctor_sig)) return "TagContainer copy not recognised";
    f_tccopy = (TcCopyFn)cp;
    uint8_t *rmv = NULL; p = NULL; o_addflag = o_actcont = 0;
    for (uint8_t *q = site; q < ev + 0x200 && !p; q++)
        if (q[0] == 0x80 && (q[1] & 0xF8) == 0xB8 && q[6] == 0x00) {
            o_addflag = *(uint32_t *)(q + 2);
            for (uint8_t *j = q + 7; j < q + 0x20; j++)
                if (j[0] == 0x74) { p = j + 2; rmv = j + 2 + (int8_t)j[1]; break; }
        }
    if (!p) return "tags add/remove switch not found";
    for (uint8_t *q = site; q < p; q++)                                  /* lea rdx,[rbx+d8] / [rdi+d8] */
        if (q[0] == 0x48 && q[1] == 0x8D && (q[2] == 0x53 || q[2] == 0x57)) o_actcont = q[3];
    if (!o_actcont || o_addflag != o_actcont + TC_SIZE) return "tags action layout not recognised";
    static const uint8_t aa_sig[] = { 0x48, 0x8B, 0x9A, 0x18, 0x03, 0x00, 0x00 };             /* mov rbx,[rdx+0x318] */
    uint8_t *aa = next_call(p, 0x10, &site);
    if (!aa || !find_bytes(aa, 0x20, aa_sig, sizeof aa_sig)) return "add_all not recognised";
    f_addall = (TcAllFn)aa;
    uint8_t *ra = (rmv && in_text(rmv) && rmv[0] == 0xE8) ? rel32(rmv, 5) : NULL;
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
    uint8_t *ps = (uint8_t *)vt_tags[5], *fs = NULL;                     /* parse (slot 5): mov r8b,0x20 ; call FromString */
    if (!in_text(ps)) return "tags action parse not in .text";
    for (uint8_t *q = ps; q < ps + 0x180 && !fs; q++)
        if (q[0] == 0x41 && q[1] == 0xB0 && q[2] == 0x20) fs = next_call(q + 3, 0x10, NULL);
    if (!fs) return "FromString not found";
    int clears = 0;
    for (uint8_t *q = fs; q < fs + 0x40; q++)
        if ((q[0] & 0xFB) == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81 && *(uint32_t *)(q + 3) == TC_VEC_BEG) clears = 1;
    if (!clears) return "FromString not recognised";
    f_fromstr = (TcFromStrFn)fs;

    /* GetTrailer: mov rdx,[rcx+L] ; mov rax,[rdx+V] ; mov r8,[rdx+V+8] ; cmp rax,r8 ; je ; ... mov rdx,[rax] ;
       mov rcx,[rdx+L] ; cmp dword [rcx+K],6 - one in the exe, and the first call of {unlink_trailer} (vtable slot 9) */
    uint8_t *gt = NULL; int n = 0;
    for (uint8_t *q = g_text.p; q + 0x60 <= g_text.p + g_text.n; q++) {
        if (q[0] != 0x48 || q[1] != 0x8B || q[2] != 0x91) continue;
        if (q[7] != 0x48 || q[8] != 0x8B || q[9] != 0x82 || q[14] != 0x4C || q[15] != 0x8B || q[16] != 0x82) continue;
        if (*(uint32_t *)(q + 17) != *(uint32_t *)(q + 10) + 8 || q[21] != 0x49 || q[22] != 0x3B || q[23] != 0xC0 || q[24] != 0x74) continue;
        uint32_t l = *(uint32_t *)(q + 3);
        for (uint8_t *r = q + 26; r < q + 0x50; r++)
            if (r[0] == 0x48 && r[1] == 0x8B && r[2] == 0x10 && r[3] == 0x48 && r[4] == 0x8B && r[5] == 0x8A &&
                *(uint32_t *)(r + 6) == l && r[10] == 0x83 && r[11] == 0x79 && r[13] == 0x06) { gt = q; n++; break; }
    }
    if (n != 1) return n ? "GetTrailer ambiguous" : "GetTrailer not found";
    void **vu = action_vtable("unlink_trailer");
    if (!vu || !in_text(vu[9])) return "unlink_trailer action vtable not found";
    if (next_call((uint8_t *)vu[9], 0x30, NULL) != gt) return "unlink_trailer does not call GetTrailer first";
    f_trailer = (GetTrailerFn)gt;
    return NULL;
}

/* 0.9 [Cargo]: ePlacer::Collect, the {unlink_trailer} Execute and the place layout */
typedef uint8_t (*CollectFn)(uint8_t *places, uint8_t *child, uint32_t idx);    /* idx in r8w; true = linked */
typedef void    (*UnhitchFn)(void *action, void *ctx, uint8_t *e);              /* {unlink_trailer} vtable slot 9 */
#define PLACE_NAME 0x40                     /* std::string in the place's name object (entry +0), as the engine's name compare reads it */
#define PLACE_OFF  0x8000u                  /* place flag: switched off (ePlacer::Collect refuses it) */
#define CARGO_IN   "cargo_in_"              /* added to the carrier, + place name, once the place holds its cargo */
static CollectFn  f_collect;
static UnhitchFn  f_unhitch;
static uint32_t   o_places, o_pbeg, o_occ, o_pstride, o_pflags;
static const char *g_cargo_err = "not looked for";

/* .pdata: start and length of the function holding an address */
static int func_range(const uint8_t *at, uint8_t **beg, size_t *len)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + ((IMAGE_DOS_HEADER *)g_base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!dd->VirtualAddress || dd->Size < sizeof(RUNTIME_FUNCTION)) return 0;
    RUNTIME_FUNCTION *rf = (RUNTIME_FUNCTION *)(g_base + dd->VirtualAddress);
    size_t lo = 0, hi = dd->Size / sizeof *rf;
    uint32_t r = (uint32_t)(at - g_base);
    while (lo < hi) {
        size_t m = (lo + hi) / 2;
        if (r < rf[m].BeginAddress) hi = m;
        else if (r >= rf[m].EndAddress) lo = m + 1;
        else { *beg = g_base + rf[m].BeginAddress; *len = rf[m].EndAddress - rf[m].BeginAddress; return 1; }
    }
    return 0;
}

static const char *find_cargo(void)
{
    if (g_trl_err) return "needs the trailer part (tag functions, GetTrailer)";
    /* {crew_emit} Execute (slot 9): mov rdi,[r14+PLACES] ; mov rbx,[rdi+BEG] ; ... mov rdi,[rdi+BEG+8] ; ...
       mov rax,[rbx+OCC] ; test rax,rax ; ... add rbx,STRIDE */
    void **vc = action_vtable("crew_emit");
    if (!vc || !in_text(vc[9])) return "crew_emit action vtable not found";
    uint8_t *x = (uint8_t *)vc[9], *end = x + 0x200, *p = x, *q;
    int endok = 0;
    o_places = o_pbeg = o_occ = o_pstride = o_pflags = 0;
    for (q = p; q < end && !o_places; q++) if (q[0] == 0x49 && q[1] == 0x8B && q[2] == 0xBE) { o_places = *(uint32_t *)(q + 3); p = q + 7; }
    for (q = p; q < end && !o_pbeg; q++) if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x5F) { o_pbeg = q[3]; p = q + 4; }
    for (q = p; q < end && !endok; q++) if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x7F && q[3] == o_pbeg + 8) endok = 1;
    for (q = p; q < end && !o_occ; q++)
        if (q[0] == 0x48 && q[1] == 0x8B && q[2] == 0x83 && q[7] == 0x48 && q[8] == 0x85 && q[9] == 0xC0) o_occ = *(uint32_t *)(q + 3);
    for (q = p; q < end && !o_pstride; q++) if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC3) o_pstride = *(uint32_t *)(q + 3);
    if (!o_places || !o_pbeg || !endok || !o_occ || !o_pstride) return "crew_emit place loop not recognised";
    if (o_pstride < 0x100 || o_pstride > 0x1000 || o_occ + 8 > o_pstride || PLACE_NAME + sizeof(MsString) > o_occ) return "place layout implausible";

    /* ePlacer::Collect: the short function (under 0x100 bytes) that names itself "ePlacer::Collect" in its error line,
       tests the child (test rdx,rdx) and the place flag 0x8000 */
    static const char cname[] = "ePlacer::Collect";
    uint8_t *str = NULL, *fn = NULL;
    for (uint8_t *r = g_rdata.p + 1; r + sizeof cname <= g_rdata.p + g_rdata.n; r++)
        if (r[0] == 'e' && r[-1] == 0 && !memcmp(r, cname, sizeof cname)) { str = r; break; }
    if (!str) return "ePlacer::Collect string not found";
    int n = 0;
    static const uint8_t trdx[] = { 0x48, 0x85, 0xD2 };
    for (uint8_t *r = g_text.p; r + 7 <= g_text.p + g_text.n; r++) {
        if ((r[0] != 0x48 && r[0] != 0x4C) || r[1] != 0x8D || (r[2] & 0xC7) != 0x05 || rel32(r, 7) != str) continue;
        uint8_t *b; size_t len;
        if (!func_range(r, &b, &len) || len >= 0x100 || !find_bytes(b, 0x20, trdx, sizeof trdx)) continue;
        if (b != fn) { fn = b; n++; }
    }
    if (n != 1) return n ? "ePlacer::Collect ambiguous" : "ePlacer::Collect not found";
    for (uint8_t *r = fn; r < fn + 0x80 && !o_pflags; r++)                   /* test dword [rax|rcx+FLAGS],0x8000 */
        if (r[0] == 0xF7 && (r[1] == 0x80 || r[1] == 0x81) && *(uint32_t *)(r + 6) == PLACE_OFF) o_pflags = *(uint32_t *)(r + 2);
    if (!o_pflags || o_pflags + 4 > o_occ) return "place flag test not found in ePlacer::Collect";

    /* {unlink_trailer} Execute: mov rcx,r8 ; call GetTrailer - reads nothing but the entity (r8) */
    void **vu = action_vtable("unlink_trailer");
    uint8_t *u = vu ? (uint8_t *)vu[9] : NULL;
    static const uint8_t movrcxr8[] = { 0x49, 0x8B, 0xC8 };
    if (!u || !in_text(u) || !find_bytes(u, 0x10, movrcxr8, sizeof movrcxr8) || next_call(u, 0x30, NULL) != (uint8_t *)f_trailer)
        return "{unlink_trailer} Execute not recognised";
    f_unhitch = (UnhitchFn)u; f_collect = (CollectFn)fn;
    return NULL;
}

/* 0.10 [Hatch]: the hatch command's seal-all function (places, close) and the ePlacer vtable */
typedef void (*SealAllFn)(uint8_t *places, uint8_t close);   /* dl: 1 = close (seal), 0 = open */
#define PLACE_SEALABLE 0x80000u             /* place flag bit 19: {sealable} */
#define PLACE_SEALED   0x100000u            /* place flag bit 20: sealed (hatch closed) */
static SealAllFn  f_sealall;
static void     **vt_placer;
static uint32_t   o_pman;                   /* place +0x240: tested with the occupant before a sealable place is sealed */
static const char *g_hatch_err = "not looked for";

static const char *find_hatch(void)
{
    if (g_cargo_err) return "needs the cargo part (place layout)";
    /* the executor: cmp byte [rcx+X],1Ah ; mov rcx,[r8+PLACES] ; sete dl ; jmp SEALALL */
    uint8_t *hit = NULL;
    int n = 0;
    for (uint8_t *r = g_text.p; r + 19 <= g_text.p + g_text.n; r++) {
        if (r[0] != 0x80 || r[1] != 0x79 || r[3] != 0x1A || r[4] != 0x49 || r[5] != 0x8B || r[6] != 0x88) continue;
        if (r[11] != 0x0F || r[12] != 0x94 || r[13] != 0xC2 || r[14] != 0xE9 || *(uint32_t *)(r + 7) != o_places) continue;
        hit = r; n++;
    }
    if (n != 1) return n ? "hatch command executor ambiguous" : "hatch command executor not found";
    uint8_t *f = rel32(hit + 14, 5), *fb;
    size_t len;
    if (!in_text(f) || !func_range(f, &fb, &len) || fb != f) return "seal-all is no function start";
    if (len > 0x200) len = 0x200;
    /* its loop: mov rbx,[rcx+BEG] ; mov eax,[rbx+FLAGS] ; bt eax,13h ; cmp qword [rbx+MAN],0 ; cmp qword [rbx+OCC],0 ;
       bt eax,14h ; add rbx,STRIDE */
    uint8_t beg[4] = { 0x48, 0x8B, 0x59, (uint8_t)o_pbeg }, fl[6] = { 0x8B, 0x83 }, st[7] = { 0x48, 0x81, 0xC3 };
    static const uint8_t bt19[] = { 0x0F, 0xBA, 0xE0, 0x13 }, bt20[] = { 0x0F, 0xBA, 0xE0, 0x14 };
    memcpy(fl + 2, &o_pflags, 4); memcpy(st + 3, &o_pstride, 4);
    if (o_pbeg > 0x7F || !find_bytes(f, len, beg, 4) || !find_bytes(f, len, fl, 6) || !find_bytes(f, len, st, 7) ||
        !find_bytes(f, len, bt19, 4) || !find_bytes(f, len, bt20, 4)) return "seal-all loop not recognised";
    uint32_t cmp[2] = { 0, 0 };
    int k = 0;
    for (uint8_t *r = f; r + 8 <= f + len && k < 2; r++)
        if (r[0] == 0x48 && r[1] == 0x83 && r[2] == 0xBB && r[7] == 0x00) cmp[k++] = *(uint32_t *)(r + 3);
    if (k != 2 || cmp[1] != o_occ || cmp[0] + 8 > o_pstride || cmp[0] == o_occ) return "seal-all place tests not recognised";
    vt_placer = find_vtable(".?AVePlacer@Entity@@");
    if (!vt_placer || !in_rdata(vt_placer)) return "ePlacer vtable not found";
    o_pman = cmp[0];
    f_sealall = (SealAllFn)f;
    return NULL;
}

static const char *find_all(uint8_t *base)
{
    o_off = o_owner = o_sensor = o_tags = s_quant = 0;
    if (!get_sections(base)) return "sections not found";
    const char *e;
    if ((e = find_sensor())) return e;
    if ((e = find_tags())) return e;
    g_nt_err = find_targetable();
    g_vis_err = find_visors();
    g_recon_err = find_recon();
    g_trl_err = find_trailer();
    g_cargo_err = find_cargo();
    g_hatch_err = find_hatch();
    return NULL;
}

/* ---------------------------------------------------------------- tag test */
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

/* 0.6: names from visor_off_<name> tags (pointers into the tag strings, valid during this pass only) */
#define VOFF_MAX 8
typedef struct { const char *n[VOFF_MAX]; size_t len[VOFF_MAX]; int k; } VOff;

/* 0.7: the key of a recon_go_<key> tag (copied: the call changes the unit's tags) and whether the engine's own
   no_select_visor tag is on the unit */
typedef struct { char key[24]; size_t len; int done; } RGo;

/* one pass over the entity's tags: bit 0 = the sensor tag, bit 1 = the no-target tag (0.3); 0.6: vo (may be NULL)
   gets the visor_off_ names; 0.7: rg (may be NULL) gets the recon key */
static int tag_bits_rg(const uint8_t *e, VOff *vo, RGo *rg)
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
        else if (rg && s->size == 15 && !memcmp(ms_cstr(s), "no_select_visor", 15)) rg->done = 1;
        else if (rg && cfg_recon && cfg_rgolen && s->size > cfg_rgolen && s->size - cfg_rgolen < sizeof rg->key &&
                 !rg->len && !memcmp(ms_cstr(s), cfg_rgo, cfg_rgolen)) {
            rg->len = s->size - cfg_rgolen; memcpy(rg->key, ms_cstr(s) + cfg_rgolen, rg->len); rg->key[rg->len] = 0;
        }
    }
    return r;
}
static int tag_bits_vo(const uint8_t *e, VOff *vo) { return tag_bits_rg(e, vo, NULL); }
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
static void sync(uint8_t *s, uint8_t *e, RGo *rg)
{
    uint8_t b = s[o_off];
    VOff vo; vo.k = 0;
    int bits = tag_bits_rg(e, &vo, rg);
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

/* 0.7 [Recon]: does this entity carry the tag <prefix><key>? */
static int ent_has(const uint8_t *e, const char *pre, size_t prelen, const char *key, size_t klen)
{
    const uint8_t *c = e + o_tags;
    if (*(const uint8_t *const *)(c + TC_SELF_A) != c || *(const uint8_t *const *)(c + TC_SELF_B) != c) return 0;
    const uint8_t *b = *(uint8_t *const *)(c + TC_VEC_BEG), *end = *(uint8_t *const *)(c + TC_VEC_END);
    if (!b || end < b || (size_t)(end - b) > 4096 * TAG_SIZE) return 0;
    for (const uint8_t *t = b; t < end; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        if (s->size == prelen + klen && !memcmp(ms_cstr(s), pre, prelen) && !memcmp(ms_cstr(s) + prelen, key, klen)) return 1;
    }
    return 0;
}
static MapNode *map_next(MapNode *n)        /* in-order successor (MSVC std::map: the head node is the only nil one) */
{
    if (!n->right->isnil) { n = n->right; while (!n->left->isnil) n = n->left; return n; }
    MapNode *p = n->parent;
    while (!p->isnil && n == p->right) { n = p; p = p->parent; }
    return p;
}
static int ok3(const float *v)
{
    for (int i = 0; i < 3; i++) if (!(v[i] > -1.0e7f && v[i] < 1.0e7f)) return 0;
    return 1;
}
static struct { uint8_t *e; uint32_t at; } g_rlast;        /* the last plane handed over (address only compared) */
static int g_rmiss;                                         /* "no target" lines written */
static volatile LONG g_rcalls;
/* the plane e carries recon_go_<key> and not yet no_select_visor: find its id and the unit tagged recon_at_<key>, then
   let the engine set the airstrike up. Runs after the sensor's own quant. */
static void recon_try(uint8_t *e, const char *key, size_t klen)
{
    uint32_t now = st_now();
    if (g_rlast.e == e && (uint32_t)(now - g_rlast.at) < 30000) return;    /* handed over already, tag not seen yet */
    MapNode *head = *g_entmap;
    if (!head || !head->isnil) return;
    uint32_t id = 0; int have_id = 0, have_t = 0, n = 0;
    float tp[3] = { 0, 0, 0 }, sp[3];
    for (MapNode *nd = head->left; nd != head && n < 1000000; nd = map_next(nd), n++) {
        uint8_t *x = nd->val;
        if (!x) continue;
        if (x == e) { id = nd->key; have_id = 1; }
        else if (!have_t && (x[o_eflags] & 2) && ent_has(x, cfg_rat, cfg_ratlen, key, klen)) { memcpy(tp, x + E_POS, sizeof tp); have_t = 1; }
        if (have_id && have_t) break;
    }
    memcpy(sp, e + E_POS, sizeof sp);
    if (!have_id || !have_t || !ok3(tp) || !ok3(sp)) {
        if (g_rmiss < 40) { g_rmiss++; logf_("recon: entity %p tagged %s%s, %s (%d entities looked at)", (void *)e, cfg_rgo, key,
                                              !have_id ? "its id was not found" : !have_t ? "no unit carries the target tag" : "bad position", n); }
        return;
    }
    sp[2] += cfg_ralt;
    uint8_t pl = e[o_player];
    g_rlast.e = e; g_rlast.at = now;
    InterlockedIncrement(&g_rcalls);
    logf_("recon: entity %p id 0x%X player %u key %s: from (%.0f %.0f %.0f) to (%.0f %.0f %.0f), %g s over the target (call %ld)",
          (void *)e, id, pl, key, sp[0], sp[1], sp[2], tp[0], tp[1], tp[2], cfg_rsec, g_rcalls);
    f_recon(&pl, &id, cfg_rsec, sp, tp);
}

/* 0.8 [Trailer] */
static int tc_ok(const uint8_t *c) { return *(const uint8_t *const *)(c + TC_SELF_A) == c && *(const uint8_t *const *)(c + TC_SELF_B) == c; }
static size_t tc_count(const uint8_t *c) { return (size_t)(*(uint8_t *const *)(c + TC_VEC_END) - *(uint8_t *const *)(c + TC_VEC_BEG)) / TAG_SIZE; }
static void ms_make(MsString *s, char *text)
{
    memset(s, 0, sizeof *s);
    s->size = strlen(text);
    if (s->size < 16) { memcpy(s->u.buf, text, s->size + 1); s->cap = 15; }
    else { s->u.ptr = text; s->cap = s->size; }                          /* read only: the engine copies it */
}
/* add (1) or remove (0) one tag on an entity, the way the {tags} action does it */
static int tag_edit(uint8_t *e, char *text, int add)
{
    __attribute__((aligned(16))) uint8_t one[TC_SIZE + 16], tmp[TC_SIZE + 16];
    MsString s; ms_make(&s, text);
    f_tcctor(one);
    f_fromstr(one, &s, ' ');
    int ok = tc_ok(one) && tc_count(one) == 1;
    if (ok) {
        f_tccopy(tmp, e + o_tags);
        if (add) f_addall(tmp, one); else f_rmall(tmp, one);
        f_settags(e, tmp);
        f_tcdtor(tmp);
    }
    f_tcdtor(one);
    return ok;
}
#define TRL_MAX 4
static volatile LONG g_trl_calls;
static int g_trl_lines;
/* a {tags add} on e has run: every to_trailer_<word> it added goes to e's trailer as <word> and off e again */
static void trailer_pass(uint8_t *e, const uint8_t *actc)
{
    if (!tc_ok(actc) || !tc_ok(e + o_tags)) return;
    const uint8_t *b = *(uint8_t *const *)(actc + TC_VEC_BEG), *end = *(uint8_t *const *)(actc + TC_VEC_END);
    if (!b || end < b || (size_t)(end - b) > 64 * TAG_SIZE) return;
    char req[TRL_MAX][64]; int k = 0;
    for (const uint8_t *t = b; t < end && k < TRL_MAX; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        if (s->size <= cfg_trlprelen || s->size >= sizeof req[0] || memcmp(ms_cstr(s), cfg_trlpre, cfg_trlprelen)) continue;
        memcpy(req[k], ms_cstr(s), s->size); req[k][s->size] = 0; k++;
    }
    if (!k) return;
    uint8_t *tr = f_trailer(e);
    int ok = 1;
    for (int i = 0; i < k; i++) ok &= tag_edit(e, req[i], 0);
    for (int i = 0; tr && i < k; i++) ok &= tag_edit(tr, req[i] + cfg_trlprelen, 1);
    InterlockedIncrement(&g_trl_calls);
    if (g_trl_lines < 400) {
        g_trl_lines++;
        if (tr) logf_("trailer: entity %p -> trailer %p: %s%s%s (pass %ld)%s", (void *)e, (void *)tr, req[0] + cfg_trlprelen,
                      k > 1 ? " +" : "", k > 1 ? " more" : "", g_trl_calls, ok ? "" : " - a tag could not be built");
        else logf_("trailer: entity %p has no trailer, %s dropped (pass %ld)", (void *)e, req[0], g_trl_calls);
    }
}
/* 0.9 [Cargo] */
static volatile LONG g_cg_calls;
static int g_cg_lines;
/* the carrier's place named n (any case): index + entry, 0 = none */
static int place_named(uint8_t *e, const char *name, size_t n, uint32_t *idx, uint8_t **ent)
{
    uint8_t *pl = *(uint8_t **)(e + o_places);
    if (!pl) return 0;
    uint8_t *b = *(uint8_t **)(pl + o_pbeg), *end = *(uint8_t **)(pl + o_pbeg + 8);
    if (!b || end < b || (size_t)(end - b) % o_pstride || (size_t)(end - b) / o_pstride > 256) return 0;
    for (uint8_t *q = b; q < end; q += o_pstride) {
        const MsString *s = (const MsString *)(q + PLACE_NAME);
        if (s->size != n || s->cap < 15) continue;
        const char *t = ms_cstr(s);
        size_t i = 0;
        while (i < n && tolower((unsigned char)t[i]) == tolower((unsigned char)name[i])) i++;
        if (i == n) { *idx = (uint32_t)((size_t)(q - b) / o_pstride); *ent = q; return 1; }
    }
    return 0;
}
/* a {tags add} on e has run: every cargo_load_<place> it added takes e's trailer into that place, and goes off e again */
static void cargo_pass(uint8_t *e, const uint8_t *actc)
{
    if (!tc_ok(actc) || !tc_ok(e + o_tags)) return;
    const uint8_t *b = *(uint8_t *const *)(actc + TC_VEC_BEG), *end = *(uint8_t *const *)(actc + TC_VEC_END);
    if (!b || end < b || (size_t)(end - b) > 64 * TAG_SIZE) return;
    char req[TRL_MAX][64]; int k = 0;
    for (const uint8_t *t = b; t < end && k < TRL_MAX; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        if (s->size <= cfg_cgprelen || s->size >= sizeof req[0] || memcmp(ms_cstr(s), cfg_cgpre, cfg_cgprelen)) continue;
        memcpy(req[k], ms_cstr(s), s->size); req[k][s->size] = 0; k++;
    }
    if (!k) return;
    for (int i = 0; i < k; i++) tag_edit(e, req[i], 0);
    for (int i = 0; i < k; i++) {
        const char *pn = req[i] + cfg_cgprelen, *why = NULL;
        uint8_t *tr = f_trailer(e), *pe = NULL;
        uint32_t idx = 0;
        int quiet = 0, held = 0;
        char mark[80];
        snprintf(mark, sizeof mark, "%s%s", CARGO_IN, pn);
        if (!place_named(e, pn, strlen(pn), &idx, &pe)) why = "no place of that name";
        else if (*(uint8_t **)(pe + o_occ)) { why = "the place holds something already (marked loaded)"; quiet = held = 1; }
        else if (!tr) { why = "no trailer"; quiet = 1; }                    /* a script retries until its tank is hitched */
        else if (*(uint32_t *)(pe + o_pflags) & PLACE_OFF) why = "the place is switched off";
        else {
            void *ctx[2] = { e, NULL };
            f_unhitch(NULL, ctx, e);
            if (f_trailer(e)) why = "the unhitch left the trailer on";
            else if (!f_collect(*(uint8_t **)(e + o_places), tr, idx)) why = "the engine refused the place (trailer left unhitched)";
            else held = 1;
        }
        if (held) tag_edit(e, mark, 1);                                     /* cargo_in_<place>: the script stops asking */
        InterlockedIncrement(&g_cg_calls);
        if (g_cg_lines < 400 && (!quiet || cfg_log)) {
            g_cg_lines++;
            if (why) logf_("cargo: entity %p, place %s: %s (pass %ld)", (void *)e, pn, why, g_cg_calls);
            else logf_("cargo: entity %p took its trailer %p into place %s (index %u) (pass %ld)", (void *)e, (void *)tr, pn, idx, g_cg_calls);
        }
    }
}
/* 0.10 [Hatch] */
static volatile LONG g_ht_calls;
static int g_ht_lines;
/* a {tags add} on e has run: hatch_close / hatch_open (the last in the action wins) seals / unseals e's manned
   {sealable} places with the engine's own hatch function, when that changes a place; hatch_seal (0.11) seals every
   manned place, {sealable} or not (bit 19 set for the call only); the request goes off e again */
static void hatch_pass(uint8_t *e, const uint8_t *actc)
{
    if (!tc_ok(actc) || !tc_ok(e + o_tags)) return;
    const uint8_t *b = *(uint8_t *const *)(actc + TC_VEC_BEG), *end = *(uint8_t *const *)(actc + TC_VEC_END);
    if (!b || end < b || (size_t)(end - b) > 64 * TAG_SIZE) return;
    int want = -1, force = 0, nc = 0, no = 0, ns = 0;
    for (const uint8_t *t = b; t < end; t += TAG_SIZE) {
        const MsString *s = (const MsString *)(t + TAG_STR);
        if (cfg_hclen && s->size == cfg_hclen && !memcmp(ms_cstr(s), cfg_hclose, cfg_hclen)) { want = 1; force = 0; nc = 1; }
        else if (cfg_holen && s->size == cfg_holen && !memcmp(ms_cstr(s), cfg_hopen, cfg_holen)) { want = 0; force = 0; no = 1; }
        else if (cfg_hslen && s->size == cfg_hslen && !memcmp(ms_cstr(s), cfg_hseal, cfg_hslen)) { want = 1; force = 1; ns = 1; }
    }
    if (want < 0) return;
    if (nc) tag_edit(e, cfg_hclose, 0);
    if (no) tag_edit(e, cfg_hopen, 0);
    if (ns) tag_edit(e, cfg_hseal, 0);
    const char *why = NULL;
    int quiet = 0, nseal = 0, nman = 0, nchg = 0;
    uint8_t *pl = *(uint8_t **)(e + o_places);
    if (!pl) why = "no places";
    else if (*(void ***)pl != vt_placer) why = "no ePlacer at the places offset (not a vehicle?)";
    else {
        uint8_t *q = *(uint8_t **)(pl + o_pbeg), *qe = *(uint8_t **)(pl + o_pbeg + 8);
        if (!q || qe < q || (size_t)(qe - q) % o_pstride || (size_t)(qe - q) / o_pstride > 256) why = "place vector implausible";
        else {
            uint8_t *q0 = q;
            for (; q < qe; q += o_pstride) {                                /* what the engine's seal-all would touch */
                uint32_t f = *(uint32_t *)(q + o_pflags);
                int man = (force || (f & PLACE_SEALABLE)) && *(void **)(q + o_pman) && *(void **)(q + o_occ);
                if (f & PLACE_SEALABLE) nseal++;
                if (man) nman++;
                if ((man || (f & PLACE_SEALED)) && !!(f & PLACE_SEALED) != want) nchg++;
            }
            if (want && !force && !nseal) why = "no {sealable} place";
            else if (!nchg) { why = !want ? "already open" : nman ? "already closed" : force ? "nobody aboard yet" : "nobody in a {sealable} place yet"; quiet = 1; }
            else if (!force) f_sealall(pl, (uint8_t)want);
            else {                                                          /* 0.11: {sealable} for this call only */
                uint32_t marked[8] = { 0 };                                 /* <= 256 places (checked above) */
                int i = 0;
                for (q = q0; q < qe; q += o_pstride, i++) {
                    uint32_t *f = (uint32_t *)(q + o_pflags);
                    if (!(*f & PLACE_SEALABLE) && *(void **)(q + o_pman) && *(void **)(q + o_occ)) {
                        *f |= PLACE_SEALABLE; marked[i >> 5] |= 1u << (i & 31);
                    }
                }
                f_sealall(pl, 1);
                for (i = 0, q = q0; q < qe; q += o_pstride, i++)
                    if (marked[i >> 5] & (1u << (i & 31))) *(uint32_t *)(q + o_pflags) &= ~PLACE_SEALABLE;
            }
        }
    }
    InterlockedIncrement(&g_ht_calls);
    if (g_ht_lines < 400 && (!quiet || cfg_log)) {
        g_ht_lines++;
        if (why) logf_("hatch: entity %p, %s: %s (pass %ld)", (void *)e, force ? cfg_hseal : want ? cfg_hclose : cfg_hopen, why, g_ht_calls);
        else logf_("hatch: entity %p %s, %d place(s) changed (pass %ld)", (void *)e, force ? "sealed" : want ? "closed" : "opened", nchg, g_ht_calls);
    }
}
static TagsExecFn orig_tagsexec;
static uint64_t hk_tagsexec(void *action, void *ctx, void *c, void *d)
{
    uint64_t r = orig_tagsexec(action, ctx, c, d);
    if ((cfg_trl || cfg_cargo || cfg_hatch) && ctx && ((uint8_t *)action)[o_addflag]) {
        uint8_t *e = *(uint8_t **)ctx;
        if (e && cfg_trl) trailer_pass(e, (uint8_t *)action + o_actcont);
        if (e && cfg_cargo && f_collect && f_unhitch) cargo_pass(e, (uint8_t *)action + o_actcont);
        if (e && cfg_hatch && f_sealall) hatch_pass(e, (uint8_t *)action + o_actcont);
    }
    return r;
}
static volatile LONG g_trl_hook;                                        /* 1 = to be hooked, 2 = hooked */
#ifndef ST_TEST
static int patch_slot(void **slot, void *hook);
#endif
static void hook_tags_late(void)
{
    if (InterlockedCompareExchange(&g_trl_hook, 2, 1) != 1) return;
    void *cur = vt_tags[1];
    orig_tagsexec = (TagsExecFn)cur;                                     /* whatever is there now (GEM UserControl's hook or the engine's) */
#ifndef ST_TEST
    if (patch_slot(&vt_tags[1], (void *)hk_tagsexec))
        logf_("  trailer: {tags} hook installed (slot was exe+0x%llX%s)", OFF(cur), cur == (void *)f_tagsexec ? "" : ", another hook: chained");
    else
        logf_("  trailer: {tags} hook FAILED (%lu)", GetLastError());
#endif
}

static uint64_t hk_quant(void *sv)
{
    uint8_t *s = sv, *e = owner_of(s);
    RGo rg; rg.len = 0; rg.done = 0;
    if (g_trl_hook == 1) hook_tags_late();
    if (e && check_due(s)) {
#ifdef ST_TEST
        g_syncs++;
#endif
        sync(s, e, &rg);
    }
    uint64_t r = orig_quant(sv);
    if (rg.len && !rg.done && f_recon && g_entmap) recon_try(e, rg.key, rg.len);
    return r;
}

/* 0.4: a client-side sensor (eSensorClient). Its own quant does nothing; only the visor marks are kept in step with the tag. */
static QuantFn orig_cquant;
static int g_client_seen;
static uint64_t hk_cquant(void *sv)
{
    uint8_t *s = sv, *e = owner_of(s);
    if (g_trl_hook == 1) hook_tags_late();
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
    cfg_recon = GetPrivateProfileIntA("Recon", "Enabled", 1, ini);                              /* 0.7 */
    {   int v = (int)GetPrivateProfileIntA("Recon", "Seconds", 50, ini);
        cfg_rsec = (float)(v < 1 ? 1 : v > 600 ? 600 : v);
        v = (int)GetPrivateProfileIntA("Recon", "Altitude", 800, ini);
        cfg_ralt = (float)(v < 0 ? 0 : v > 4000 ? 4000 : v); }
    GetPrivateProfileStringA("Recon", "GoPrefix", cfg_rgo, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_rgo) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_rgo, buf); }
        cfg_rgolen = strlen(cfg_rgo); }
    GetPrivateProfileStringA("Recon", "AtPrefix", cfg_rat, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_rat) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_rat, buf); }
        cfg_ratlen = strlen(cfg_rat); }
    cfg_trl = GetPrivateProfileIntA("Trailer", "Enabled", 1, ini);                             /* 0.8 */
    GetPrivateProfileStringA("Trailer", "Prefix", cfg_trlpre, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_trlpre) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_trlpre, buf); }
        cfg_trlprelen = strlen(cfg_trlpre); }
    cfg_cargo = GetPrivateProfileIntA("Cargo", "Enabled", 1, ini);                             /* 0.9 */
    GetPrivateProfileStringA("Cargo", "Prefix", cfg_cgpre, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_cgpre) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_cgpre, buf); }
        cfg_cgprelen = strlen(cfg_cgpre); }
    cfg_hatch = GetPrivateProfileIntA("Hatch", "Enabled", 1, ini);                             /* 0.10 */
    GetPrivateProfileStringA("Hatch", "Close", cfg_hclose, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_hclose) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_hclose, buf); }
        cfg_hclen = strlen(cfg_hclose); }
    GetPrivateProfileStringA("Hatch", "Open", cfg_hopen, buf, sizeof buf, ini);
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_hopen) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_hopen, buf); }
        cfg_holen = strlen(cfg_hopen); }
    GetPrivateProfileStringA("Hatch", "Seal", cfg_hseal, buf, sizeof buf, ini);                    /* 0.11 */
    {   size_t k = strlen(buf);
        while (k && (buf[k - 1] == ' ' || buf[k - 1] == '\t')) buf[--k] = 0;
        if (k && k < sizeof cfg_hseal) { for (size_t i = 0; i < k; i++) buf[i] = (char)tolower((unsigned char)buf[i]); strcpy(cfg_hseal, buf); }
        cfg_hslen = strlen(cfg_hseal); }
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
    if (err) { logf_("[GEM ScriptTags %s] NOT installed: %s", ST_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM ScriptTags %s] Enabled=0: not installed", ST_VERSION); return; }
    orig_quant = f_quant; orig_clear = f_clear;
    if (!patch_slot(&vt_sensor[SLOT_CLEAR], (void *)hk_clear) || !patch_slot(&vt_sensor[s_quant], (void *)hk_quant)) {
        logf_("[GEM ScriptTags] VirtualProtect failed (%lu)", GetLastError()); return;
    }
    logf_("[GEM ScriptTags %s] installed | eSensor vtable exe+0x%llX quant slot %u exe+0x%llX clear slot %u exe+0x%llX | "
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
    if (!cfg_recon) { f_recon = NULL; logf_("  recon: Enabled=0"); }
    else if (g_recon_err) logf_("  recon NOT active: %s", g_recon_err);
    else logf_("  recon ON: a unit tagged %s<key> flies the engine's airstrike (set-up exe+0x%llX, %g s) to the unit tagged %s<key> | "
               "entity map exe+0x%llX, actor flag +0x%X, owner +0x%X, start %g units up",
               cfg_rgo, OFF(f_recon), cfg_rsec, cfg_rat, OFF(g_entmap), o_eflags, o_player, cfg_ralt);
    if (!cfg_trl) logf_("  trailer: Enabled=0");
    else if (g_trl_err) logf_("  trailer NOT active: %s", g_trl_err);
    else {
        g_trl_hook = 1;                                                  /* hooked on the first sensor tick (GEM UserControl) */
        logf_("  trailer ON: {tags add \"%s<word>\"} on a tower adds <word> to its trailer (GetTrailer exe+0x%llX, {tags} Execute exe+0x%llX, "
              "action tags +0x%X add byte +0x%X; hook goes in on the first sensor tick)", cfg_trlpre, OFF(f_trailer), OFF(f_tagsexec), o_actcont, o_addflag);
    }
    if (!cfg_cargo) { f_collect = NULL; logf_("  cargo: Enabled=0"); }
    else if (g_cargo_err) { f_collect = NULL; logf_("  cargo NOT active: %s", g_cargo_err); }
    else {
        g_trl_hook = 1;
        logf_("  cargo ON: {tags add \"%s<place>\"} on a carrier takes its trailer into that place (ePlacer::Collect exe+0x%llX, "
              "unhitch = {unlink_trailer} exe+0x%llX | places +0x%X vector +0x%X, %u bytes each, flags +0x%X, occupant +0x%X)",
              cfg_cgpre, OFF(f_collect), OFF(f_unhitch), o_places, o_pbeg, o_pstride, o_pflags, o_occ);
    }
    if (!cfg_hatch) { f_sealall = NULL; logf_("  hatch: Enabled=0"); }
    else if (g_hatch_err) { f_sealall = NULL; logf_("  hatch NOT active: %s", g_hatch_err); }
    else {
        g_trl_hook = 1;
        logf_("  hatch ON: {tags add \"%s\"} / {tags add \"%s\"} on a vehicle closes / opens its hatch as the hatch button does, "
              "{tags add \"%s\"} seals every manned place, {sealable} or not "
              "(seal-all exe+0x%llX, ePlacer vtable exe+0x%llX | place man +0x%X, sealable bit 19, sealed bit 20)",
              cfg_hclose, cfg_hopen, cfg_hseal, OFF(f_sealall), OFF(vt_placer), o_pman);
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
static struct { int n; uint8_t pl; uint32_t id; float sec, sp[3], tp[3]; } g_rc;
static void fake_recon(uint8_t *pl, uint32_t *id, float sec, float *sp, float *tp)
{ g_rc.n++; g_rc.pl = *pl; g_rc.id = *id; g_rc.sec = sec; memcpy(g_rc.sp, sp, 12); memcpy(g_rc.tp, tp, 12); }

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

/* 0.8 [Trailer] fakes: containers keep their FromString text at +0; add_all / remove_all note "+text" / "-text", SetTags
   writes the noted ops into g_oplog under the entity's name */
static char g_oplog[1024], g_pend[256];
static int g_execs, g_dtors;
static uint8_t *g_ftower, *g_ftrailer, *g_fhas;               /* g_fhas = the trailer GetTrailer reports for the tower */
static __attribute__((aligned(16))) uint8_t g_ftag[8][TAG_SIZE];
static uint64_t fake_exec(void *a, void *ctx, void *c, void *d) { (void)a; (void)ctx; (void)c; (void)d; g_execs++; return 7; }
static uint8_t *fake_gettrailer(uint8_t *e) { return e == g_ftower ? g_fhas : NULL; }
static void *fake_tcctor(void *cv)
{
    uint8_t *c = cv; memset(c, 0, TC_SIZE);
    *(uint8_t **)(c + TC_SELF_A) = c; *(uint8_t **)(c + TC_SELF_B) = c;
    *(uint8_t **)(c + TC_VEC_BEG) = g_ftag[0]; *(uint8_t **)(c + TC_VEC_END) = g_ftag[0];
    return c;
}
static void fake_fromstr(void *cv, const MsString *s, char sep)
{
    uint8_t *c = cv; const char *t = ms_cstr(s); size_t n = s->size < 200 ? s->size : 200;
    memcpy(c, t, n); c[n] = 0;
    int words = 0, in = 0;
    for (size_t i = 0; i < n; i++) { if (t[i] == sep) in = 0; else if (!in) { in = 1; words++; } }
    *(uint8_t **)(c + TC_VEC_END) = g_ftag[0] + words * TAG_SIZE;
}
static void *fake_tccopy(void *dst, const void *src) { (void)src; fake_tcctor(dst); ((char *)dst)[0] = 0; return dst; }
static void fake_addall(void *dst, const void *src) { (void)dst; strcat(g_pend, "+"); strcat(g_pend, (const char *)src); strcat(g_pend, " "); }
static void fake_rmall(void *dst, const void *src)  { (void)dst; strcat(g_pend, "-"); strcat(g_pend, (const char *)src); strcat(g_pend, " "); }
static void fake_settags(void *e, const void *c)
{
    (void)c;
    strcat(g_oplog, e == g_ftower ? "tower:" : e == g_ftrailer ? "trailer:" : "other:");
    strcat(g_oplog, g_pend); strcat(g_oplog, ";"); g_pend[0] = 0;
}
static void fake_tcdtor(void *c) { (void)c; g_dtors++; }
/* 0.9 [Cargo] fakes: the unhitch drops the tower's trailer, Collect seats it (or refuses: g_fdeny) */
static int g_fdeny;
static void fake_unhitch(void *a, void *ctx, uint8_t *e)
{ (void)a; strcat(g_oplog, "unhitch:"); strcat(g_oplog, (ctx && *(uint8_t **)ctx == e && e == g_ftower) ? "tower;" : "WRONG;"); if (e == g_ftower) g_fhas = NULL; }
static uint8_t fake_collect(uint8_t *places, uint8_t *child, uint32_t idx)
{
    char t[48]; snprintf(t, sizeof t, "collect:%s:%u;", child == g_ftrailer ? "trailer" : "other", idx & 0xFFFF); strcat(g_oplog, t);
    if (g_fdeny) return 0;
    uint8_t *b = *(uint8_t **)(places + o_pbeg);
    *(uint8_t **)(b + (size_t)(idx & 0xFFFF) * o_pstride + o_occ) = child;
    return 1;
}
/* 0.10 [Hatch] fake: what the engine's seal-all does to the place flags */
static void fake_sealall(uint8_t *places, uint8_t close)
{
    char t[32]; snprintf(t, sizeof t, "sealall:%u;", close); strcat(g_oplog, t);
    uint8_t *b = *(uint8_t **)(places + o_pbeg), *end = *(uint8_t **)(places + o_pbeg + 8);
    for (uint8_t *q = b; q < end; q += o_pstride) {
        uint32_t *f = (uint32_t *)(q + o_pflags);
        if (((*f & PLACE_SEALABLE) && *(void **)(q + o_pman) && *(void **)(q + o_occ)) || (*f & PLACE_SEALED))
            *f = (*f & ~PLACE_SEALED) | (close ? PLACE_SEALED : 0);
    }
}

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
        printf("  recon: set-up exe+0x%llX entity map exe+0x%llX actor flag +0x%X owner +0x%X %s\n", f_recon ? OFF(f_recon) : 0ull,
               g_entmap ? OFF(g_entmap) : 0ull, o_eflags, o_player, g_recon_err ? g_recon_err : "");
        if (g_recon_err || o_eflags != 0x30 || o_player != 0xDA8) { printf("  FAIL recon set-up not found as in 1.069\n"); bad = 1; }
        printf("  trailer: GetTrailer exe+0x%llX, {tags} Execute exe+0x%llX, action tags +0x%X add byte +0x%X %s\n"
               "    ctor exe+0x%llX copy exe+0x%llX add exe+0x%llX remove exe+0x%llX SetTags exe+0x%llX dtor exe+0x%llX FromString exe+0x%llX\n",
               f_trailer ? OFF(f_trailer) : 0ull, f_tagsexec ? OFF(f_tagsexec) : 0ull, o_actcont, o_addflag, g_trl_err ? g_trl_err : "",
               f_tcctor ? OFF(f_tcctor) : 0ull, f_tccopy ? OFF(f_tccopy) : 0ull, f_addall ? OFF(f_addall) : 0ull, f_rmall ? OFF(f_rmall) : 0ull,
               f_settags ? OFF(f_settags) : 0ull, f_tcdtor ? OFF(f_tcdtor) : 0ull, f_fromstr ? OFF(f_fromstr) : 0ull);
        if (g_trl_err || o_actcont != 0x28 || o_addflag != 0x358) { printf("  FAIL trailer part not found as in 1.069\n"); bad = 1; }
        printf("  cargo: ePlacer::Collect exe+0x%llX unhitch exe+0x%llX places +0x%X vector +0x%X stride 0x%X flags +0x%X occupant +0x%X %s\n",
               f_collect ? OFF(f_collect) : 0ull, f_unhitch ? OFF(f_unhitch) : 0ull, o_places, o_pbeg, o_pstride, o_pflags, o_occ,
               g_cargo_err ? g_cargo_err : "");
        if (g_cargo_err || o_places != 0x568 || o_pbeg != 0x28 || o_pstride != 0x298 || o_pflags != 0x248 || o_occ != 0x280) {
            printf("  FAIL cargo part not found as in 1.069\n"); bad = 1; }
        printf("  hatch: seal-all exe+0x%llX ePlacer vtable exe+0x%llX place man +0x%X %s\n",
               f_sealall ? OFF(f_sealall) : 0ull, vt_placer ? OFF(vt_placer) : 0ull, o_pman, g_hatch_err ? g_hatch_err : "");
        if (g_hatch_err || o_pman != 0x240) { printf("  FAIL hatch part not found as in 1.069\n"); bad = 1; }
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
    /* 0.7 [Recon]: a fake id -> entity map (five nodes), a plane, two targets, the engine function faked */
    {
        #define RK(what, cond) do { int ok_ = (cond); printf("  %-66s calls %d %s\n", what, g_rc.n, ok_ ? "OK" : "FAIL"); if (!ok_) bad = 1; } while (0)
        static __attribute__((aligned(16))) uint8_t ent[4][0x4000], etag[4][3][TAG_SIZE];
        static MapNode head, nd[5];
        static MapNode *headp = &head;
        uint8_t *plane = g_actor;
        o_eflags = 0x30; o_player = 0xDA8;
        memset(&head, 0, sizeof head); memset(nd, 0, sizeof nd);
        head.isnil = 1; head.left = &nd[0]; head.parent = &nd[1]; head.right = &nd[4];
        /* a small tree: nd1 root, nd0 left, nd3 right with children nd2 / nd4 */
        nd[1].left = &nd[0]; nd[1].right = &nd[3]; nd[1].parent = &head;
        nd[0].left = nd[0].right = &head; nd[0].parent = &nd[1];
        nd[3].left = &nd[2]; nd[3].right = &nd[4]; nd[3].parent = &nd[1];
        nd[2].left = nd[2].right = &head; nd[2].parent = &nd[3];
        nd[4].left = nd[4].right = &head; nd[4].parent = &nd[3];
        uint8_t *vals[5] = { ent[0], ent[1], plane, ent[2], ent[3] };
        for (int i = 0; i < 5; i++) { nd[i].key = 0x8000 + 0x10 * (uint32_t)i; nd[i].val = vals[i]; }
        #define ETAGS(k, n_, names) do { uint8_t *c_ = ent[k] + o_tags; *(uint8_t **)(c_ + TC_SELF_A) = c_; *(uint8_t **)(c_ + TC_SELF_B) = c_; \
            for (int i_ = 0; i_ < (n_); i_++) { MsString *s_ = (MsString *)(etag[k][i_] + TAG_STR); memset(s_, 0, sizeof *s_); s_->size = strlen((names)[i_]); \
                if (s_->size > 15) { s_->u.ptr = (char *)(names)[i_]; s_->cap = s_->size; } else { memcpy(s_->u.buf, (names)[i_], s_->size + 1); s_->cap = 15; } } \
            *(uint8_t **)(c_ + TC_VEC_BEG) = etag[k][0]; *(uint8_t **)(c_ + TC_VEC_END) = etag[k][n_]; } while (0)
        const char *t_none[] = { "soldier" }, *t_a[] = { "soldier", "recon_at_a" }, *t_b[] = { "recon_at_b", "tank" }, *t_ab[] = { "recon_at_ab" };
        const char *p_none[] = { "bot_ci" }, *p_a[] = { "bot_ci", "recon_go_a" }, *p_b[] = { "recon_go_b", "bot_ci" },
                   *p_done[] = { "recon_go_a", "no_select_visor" }, *p_c[] = { "recon_go_c" };
        for (int k = 0; k < 4; k++) { ent[k][o_eflags] = 2; float p[3] = { 1000.0f * (float)(k + 1), 500.0f, 20.0f }; memcpy(ent[k] + E_POS, p, sizeof p); }
        ETAGS(0, 1, t_none); ETAGS(1, 2, t_a); ETAGS(2, 2, t_b); ETAGS(3, 1, t_ab);
        {   float p[3] = { -3000.0f, -4000.0f, 100.0f }; memcpy(plane + E_POS, p, sizeof p); }
        plane[o_eflags] = 2; plane[o_player] = 5;
        *(uint8_t **)(g_actor + o_sensor) = g_sensor; *(uint8_t **)(g_sensor + o_owner) = g_actor; g_sensor[o_off] = 0;
        *(uint8_t ***)(g_sensor + o_vvec) = NULL; *(uint8_t ***)(g_sensor + o_vvec + 8) = NULL;
        g_entmap = &headp; f_recon = fake_recon; cfg_check_ms = 0; cfg_recon = 1; g_test_now = 5000000; memset(&g_rc, 0, sizeof g_rc);
        set_tags(1, p_none); hk_quant(g_sensor);
        RK("recon: no tag, nothing", g_rc.n == 0);
        set_tags(2, p_a); hk_quant(g_sensor);
        RK("recon: recon_go_a -> the unit tagged recon_at_a, id from the map", g_rc.n == 1 && g_rc.id == 0x8020 && g_rc.pl == 5 && g_rc.sec == 50.0f &&
           g_rc.tp[0] == 2000.0f && g_rc.tp[1] == 500.0f && g_rc.sp[0] == -3000.0f && g_rc.sp[1] == -4000.0f && g_rc.sp[2] == 900.0f);
        hk_quant(g_sensor); g_test_now += 29000; hk_quant(g_sensor);
        RK("recon: same plane again within 30 s -> not called twice", g_rc.n == 1);
        set_tags(2, p_done); g_test_now += 2000; hk_quant(g_sensor);
        RK("recon: no_select_visor on the plane -> never again", g_rc.n == 1);
        set_tags(2, p_b); hk_quant(g_sensor);
        RK("recon: recon_go_b -> the recon_at_b unit", g_rc.n == 2 && g_rc.tp[0] == 3000.0f);
        g_test_now += 31000; set_tags(1, p_c); hk_quant(g_sensor);
        RK("recon: key without a target unit -> no call", g_rc.n == 2);
        ent[1][o_eflags] = 0; set_tags(2, p_a); hk_quant(g_sensor);
        RK("recon: tagged target that is no actor -> no call (recon_at_ab is another key)", g_rc.n == 2);
        ent[1][o_eflags] = 2; nd[2].val = NULL; hk_quant(g_sensor);
        RK("recon: the plane is not in the map -> no call", g_rc.n == 2);
        nd[2].val = plane; cfg_recon = 0; hk_quant(g_sensor);
        RK("recon: Enabled=0 -> no call", g_rc.n == 2);
        cfg_recon = 1; f_recon = NULL; hk_quant(g_sensor);
        RK("recon: set-up not found -> no call", g_rc.n == 2);
        f_recon = fake_recon; hk_quant(g_sensor);
        RK("recon: back on -> called", g_rc.n == 3 && g_rc.id == 0x8020 && g_rc.tp[0] == 2000.0f);
        {   int cnt = 0; for (MapNode *q = head.left; q != &head && cnt < 99; q = map_next(q)) { if (q->key != 0x8000 + 0x10 * (uint32_t)cnt) cnt = 50; cnt++; }
            RK("recon: map walk visits the five nodes in key order", cnt == 5); }
        #undef ETAGS
        #undef RK
    }
    /* 0.8 [Trailer]: the {tags} hook on a fake action, tower and trailer; engine functions faked */
    {
        #define TK(what, cond, want) do { int ok_ = (cond) && !strcmp(g_oplog, want); printf("  %-58s %s %s\n", what, g_oplog[0] ? g_oplog : "(nothing)", ok_ ? "OK" : "FAIL"); if (!ok_) { printf("      wanted %s\n", want); bad = 1; } } while (0)
        static __attribute__((aligned(16))) uint8_t tower[0x1000], trailer[0x1000], act[0x800], atag[4][TAG_SIZE];
        static void *fvt[8];
        if (!o_actcont) { o_actcont = 0x28; o_addflag = 0x358; }
        f_tcctor = fake_tcctor; f_tccopy = fake_tccopy; f_addall = fake_addall; f_rmall = fake_rmall;
        f_settags = fake_settags; f_tcdtor = fake_tcdtor; f_fromstr = fake_fromstr; f_trailer = fake_gettrailer;
        orig_tagsexec = fake_exec; cfg_trl = 1;
        g_ftower = tower; g_ftrailer = trailer; g_fhas = trailer;
        uint8_t *tc = tower + o_tags, *rc = trailer + o_tags, *ac = act + o_actcont;
        *(uint8_t **)(tc + TC_SELF_A) = tc; *(uint8_t **)(tc + TC_SELF_B) = tc; *(uint8_t **)(tc + TC_VEC_BEG) = *(uint8_t **)(tc + TC_VEC_END) = atag[0];
        *(uint8_t **)(rc + TC_SELF_A) = rc; *(uint8_t **)(rc + TC_SELF_B) = rc; *(uint8_t **)(rc + TC_VEC_BEG) = *(uint8_t **)(rc + TC_VEC_END) = atag[0];
        void *ctx[2] = { tower, NULL };
        #define ACT(add, n_, names) do { *(uint8_t **)(ac + TC_SELF_A) = ac; *(uint8_t **)(ac + TC_SELF_B) = ac; \
            for (int i_ = 0; i_ < (n_); i_++) { MsString *s_ = (MsString *)(atag[i_] + TAG_STR); memset(s_, 0, sizeof *s_); s_->size = strlen((names)[i_]); \
                if (s_->size > 15) { s_->u.ptr = (char *)(names)[i_]; s_->cap = s_->size; } else { memcpy(s_->u.buf, (names)[i_], s_->size + 1); s_->cap = 15; } } \
            *(uint8_t **)(ac + TC_VEC_BEG) = atag[0]; *(uint8_t **)(ac + TC_VEC_END) = atag[n_]; act[o_addflag] = (uint8_t)(add); \
            g_oplog[0] = 0; g_pend[0] = 0; g_execs = 0; g_dtors = 0; } while (0)
        const char *a_plain[] = { "soldier" }, *a_req[] = { "to_trailer_th_cargo_lost" }, *a_two[] = { "to_trailer_a", "soldier", "to_trailer_b" },
                   *a_near[] = { "to_trailer_", "to_trailerx", "xto_trailer_y" };
        uint64_t rv;
        ACT(1, 1, a_plain); rv = hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: plain {tags add} -> engine only", g_execs == 1 && rv == 7, "");
        ACT(1, 1, a_req); rv = hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: to_trailer_th_cargo_lost -> trailer, request off the tower", g_execs == 1 && rv == 7 && g_dtors == 4,
           "tower:-to_trailer_th_cargo_lost ;trailer:+th_cargo_lost ;");
        g_fhas = NULL; ACT(1, 1, a_req); hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: no trailer -> only the request off the tower", g_execs == 1, "tower:-to_trailer_th_cargo_lost ;");
        g_fhas = trailer; ACT(0, 1, a_req); hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: {tags remove} of a request -> nothing", g_execs == 1, "");
        ACT(1, 3, a_near); hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: bare prefix / near names -> nothing", g_execs == 1, "");
        ACT(1, 3, a_two); hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: two requests in one action", g_execs == 1, "tower:-to_trailer_a ;tower:-to_trailer_b ;trailer:+a ;trailer:+b ;");
        cfg_trl = 0; ACT(1, 1, a_req); hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: Enabled=0 -> engine only", g_execs == 1, "");
        cfg_trl = 1; ctx[0] = NULL; ACT(1, 1, a_req); hk_tagsexec(act, ctx, NULL, NULL);
        TK("trailer: no entity in the context -> engine only", g_execs == 1, "");
        ctx[0] = tower; ACT(1, 1, a_req); hk_tagsexec(act, NULL, NULL, NULL);
        TK("trailer: no context -> engine only", g_execs == 1, "");
        ACT(1, 1, a_req); *(uint8_t **)(tc + TC_SELF_A) = NULL; hk_tagsexec(act, ctx, NULL, NULL); *(uint8_t **)(tc + TC_SELF_A) = tc;
        TK("trailer: tower tag container not valid -> engine only", g_execs == 1, "");
        {   void **keep = vt_tags; fvt[1] = (void *)fake_exec; vt_tags = fvt; orig_tagsexec = NULL; g_trl_hook = 1;
            ACT(1, 1, a_plain); hk_quant(g_sensor); int h1 = g_trl_hook == 2 && orig_tagsexec == fake_exec;
            orig_tagsexec = NULL; hk_quant(g_sensor); int h2 = orig_tagsexec == NULL;
            vt_tags = keep; orig_tagsexec = fake_exec;
            TK("trailer: late hook on the first sensor tick, once", h1 && h2, ""); }

        /* 0.9 [Cargo]: the tower gets three places: "Gun" (taken), "cargo", "seat2" (switched off) */
        {
            static __attribute__((aligned(16))) uint8_t plc[0x80], pent[3][0x298];
            uint8_t *keepc = (uint8_t *)f_collect; void *keepu = (void *)f_unhitch;
            if (!o_places) { o_places = 0x568; o_pbeg = 0x28; o_pstride = 0x298; o_pflags = 0x248; o_occ = 0x280; }
            const char *pn[3] = { "Gun", "cargo", "seat2" };
            #define PRESET() do { memset(pent, 0, sizeof pent); for (int i_ = 0; i_ < 3; i_++) { MsString *m_ = (MsString *)(pent[i_] + PLACE_NAME); \
                m_->size = strlen(pn[i_]); memcpy(m_->u.buf, pn[i_], m_->size + 1); m_->cap = 15; } \
                *(uint8_t **)(pent[0] + o_occ) = g_actor; *(uint32_t *)(pent[2] + o_pflags) = PLACE_OFF | 4; g_fhas = trailer; g_fdeny = 0; } while (0)
            *(uint8_t **)(tower + o_places) = plc; *(uint8_t **)(plc + o_pbeg) = pent[0]; *(uint8_t **)(plc + o_pbeg + 8) = pent[0] + 3 * o_pstride;
            f_collect = (CollectFn)fake_collect; f_unhitch = fake_unhitch; cfg_cargo = 1; cfg_trl = 1;
            const char *c_load[] = { "cargo_load_cargo" }, *c_up[] = { "cargo_load_CARGO" }, *c_none[] = { "cargo_load_hold" },
                       *c_taken[] = { "cargo_load_gun" }, *c_off[] = { "cargo_load_seat2" }, *c_bare[] = { "cargo_load_", "cargo_loadx" },
                       *c_both[] = { "to_trailer_th_cargo", "cargo_load_cargo" };
            PRESET(); ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: cargo_load_cargo -> request off, unhitched, seated (index 1)", g_execs == 1 && *(uint8_t **)(pent[1] + o_occ) == trailer,
               "tower:-cargo_load_cargo ;unhitch:tower;collect:trailer:1;tower:+cargo_in_cargo ;");
            PRESET(); ACT(1, 1, c_up); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: place name in any case", *(uint8_t **)(pent[1] + o_occ) == trailer, "tower:-cargo_load_CARGO ;unhitch:tower;collect:trailer:1;tower:+cargo_in_CARGO ;");
            PRESET(); g_fhas = NULL; ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: no trailer -> only the request off", *(uint8_t **)(pent[1] + o_occ) == NULL, "tower:-cargo_load_cargo ;");
            PRESET(); ACT(1, 1, c_none); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: no such place -> not unhitched", g_fhas == trailer, "tower:-cargo_load_hold ;");
            PRESET(); ACT(1, 1, c_taken); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: place taken -> not unhitched, marked loaded", g_fhas == trailer && *(uint8_t **)(pent[0] + o_occ) == g_actor, "tower:-cargo_load_gun ;tower:+cargo_in_gun ;");
            PRESET(); g_fhas = NULL; ACT(1, 1, c_taken); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: place held, no trailer (a loaded save) -> marked loaded", *(uint8_t **)(pent[0] + o_occ) == g_actor, "tower:-cargo_load_gun ;tower:+cargo_in_gun ;");
            PRESET(); ACT(1, 1, c_off); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: place switched off -> not unhitched", g_fhas == trailer, "tower:-cargo_load_seat2 ;");
            PRESET(); g_fdeny = 1; ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: engine refuses the place -> logged, trailer free", g_fhas == NULL, "tower:-cargo_load_cargo ;unhitch:tower;collect:trailer:1;");
            PRESET(); ACT(1, 2, c_bare); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: bare prefix / near name -> nothing", g_fhas == trailer, "");
            PRESET(); ACT(0, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: {tags remove} of a request -> nothing", g_fhas == trailer, "");
            PRESET(); ACT(1, 2, c_both); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: to_trailer_ + cargo_load_ in one action: tag first, then seated", *(uint8_t **)(pent[1] + o_occ) == trailer,
               "tower:-to_trailer_th_cargo ;trailer:+th_cargo ;tower:-cargo_load_cargo ;unhitch:tower;collect:trailer:1;tower:+cargo_in_cargo ;");
            PRESET(); cfg_cargo = 0; ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: Enabled=0 -> engine only (request stays)", g_fhas == trailer, "");
            cfg_cargo = 1; PRESET(); cfg_trl = 0; ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: works with [Trailer] Enabled=0", *(uint8_t **)(pent[1] + o_occ) == trailer, "tower:-cargo_load_cargo ;unhitch:tower;collect:trailer:1;tower:+cargo_in_cargo ;");
            cfg_trl = 1; PRESET(); f_collect = NULL; ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: not found at startup -> engine only", g_fhas == trailer, "");
            f_collect = (CollectFn)fake_collect; PRESET(); *(uint8_t **)(plc + o_pbeg + 8) = pent[0] + 2 * o_pstride + 8; ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: implausible place vector -> not unhitched", g_fhas == trailer, "tower:-cargo_load_cargo ;");
            *(uint8_t **)(plc + o_pbeg + 8) = pent[0] + 3 * o_pstride;
            *(uint8_t **)(tower + o_places) = NULL; PRESET(); ACT(1, 1, c_load); hk_tagsexec(act, ctx, NULL, NULL);
            TK("cargo: carrier without places -> not unhitched", g_fhas == trailer, "tower:-cargo_load_cargo ;");
            f_collect = (CollectFn)keepc; f_unhitch = (UnhitchFn)keepu;
            #undef PRESET
        }

        /* 0.10 [Hatch]: the tower gets three places: "commander" (sealable, manned), "driver" (not sealable, manned),
           "gunner" (sealable, empty) */
        {
            static __attribute__((aligned(16))) uint8_t hpl[0x80], hent[3][0x298];
            static void *pvt[4], *other[4];
            void **keepvt = vt_placer; SealAllFn keeps = f_sealall;
            if (!o_pman) o_pman = 0x240;
            #define HPRESET(sealed) do { memset(hent, 0, sizeof hent); \
                *(uint32_t *)(hent[0] + o_pflags) = PLACE_SEALABLE | ((sealed) ? PLACE_SEALED : 0) | 4; \
                *(uint8_t **)(hent[0] + o_pman) = g_actor; *(uint8_t **)(hent[0] + o_occ) = g_actor; \
                *(uint32_t *)(hent[1] + o_pflags) = 4; *(uint8_t **)(hent[1] + o_pman) = g_actor; *(uint8_t **)(hent[1] + o_occ) = g_actor; \
                *(uint32_t *)(hent[2] + o_pflags) = PLACE_SEALABLE; \
                *(void ***)hpl = pvt; *(uint8_t **)(tower + o_places) = hpl; \
                *(uint8_t **)(hpl + o_pbeg) = hent[0]; *(uint8_t **)(hpl + o_pbeg + 8) = hent[0] + 3 * o_pstride; \
                g_fhas = trailer; } while (0)
            #define SEALED(i) (!!(*(uint32_t *)(hent[i] + o_pflags) & PLACE_SEALED))
            vt_placer = pvt; f_sealall = fake_sealall; cfg_hatch = 1; cfg_trl = 1; cfg_cargo = 1;
            const char *h_seal[] = { "hatch_seal" }, *h_cs[] = { "hatch_close", "hatch_seal" }, *h_sc[] = { "hatch_seal", "hatch_close" },
                       *h_snear[] = { "hatch_sealed", "xhatch_seal" };
            #define SEALABLE(i) (!!(*(uint32_t *)(hent[i] + o_pflags) & PLACE_SEALABLE))
            const char *h_close[] = { "hatch_close" }, *h_open[] = { "hatch_open" }, *h_both[] = { "hatch_close", "soldier", "hatch_open" },
                       *h_near[] = { "hatch_closed", "hatch_", "xhatch_open" }, *h_trl[] = { "to_trailer_x", "hatch_close" };
            HPRESET(0); ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: hatch_close -> request off, manned sealable place sealed", g_execs == 1 && SEALED(0) && !SEALED(1) && !SEALED(2),
               "tower:-hatch_close ;sealall:1;");
            HPRESET(1); ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: closed already -> request off only (a script may repeat)", SEALED(0), "tower:-hatch_close ;");
            HPRESET(1); ACT(1, 1, h_open); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: hatch_open -> unsealed", !SEALED(0), "tower:-hatch_open ;sealall:0;");
            HPRESET(0); ACT(1, 1, h_open); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: open already -> request off only", !SEALED(0), "tower:-hatch_open ;");
            HPRESET(0); *(uint8_t **)(hent[0] + o_occ) = NULL; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: nobody aboard yet -> request off only (asked again later)", !SEALED(0), "tower:-hatch_close ;");
            HPRESET(0); *(uint8_t **)(hent[0] + o_pman) = NULL; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: place +0x240 empty -> not counted as manned", !SEALED(0), "tower:-hatch_close ;");
            HPRESET(0); *(uint32_t *)(hent[2] + o_pflags) = PLACE_SEALABLE | PLACE_SEALED; ACT(1, 1, h_open); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: open clears a sealed empty place too", !SEALED(2), "tower:-hatch_open ;sealall:0;");
            HPRESET(0); *(uint32_t *)(hent[0] + o_pflags) = 4; *(uint32_t *)(hent[2] + o_pflags) = 0; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: no sealable place -> request off only", 1, "tower:-hatch_close ;");
            HPRESET(1); ACT(1, 3, h_both); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: close + open in one action -> the last (open) wins", !SEALED(0), "tower:-hatch_close ;tower:-hatch_open ;sealall:0;");
            HPRESET(0); ACT(0, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: {tags remove} of a request -> nothing", !SEALED(0), "");
            HPRESET(0); ACT(1, 3, h_near); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: near names -> nothing", !SEALED(0), "");
            HPRESET(0); cfg_hatch = 0; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: Enabled=0 -> engine only (request stays)", !SEALED(0), "");
            cfg_hatch = 1; HPRESET(0); f_sealall = NULL; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: not found at startup -> engine only", !SEALED(0), "");
            f_sealall = fake_sealall; HPRESET(0); *(void ***)hpl = other; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: no ePlacer at the offset -> request off, not called", !SEALED(0), "tower:-hatch_close ;");
            HPRESET(0); *(uint8_t **)(tower + o_places) = NULL; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: no places -> request off, not called", 1, "tower:-hatch_close ;");
            HPRESET(0); *(uint8_t **)(hpl + o_pbeg + 8) = hent[0] + 2 * o_pstride + 8; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: implausible place vector -> request off, not called", !SEALED(0), "tower:-hatch_close ;");
            HPRESET(0); ACT(1, 2, h_trl); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: to_trailer_ + hatch_close in one action: both", SEALED(0), "tower:-to_trailer_x ;trailer:+x ;tower:-hatch_close ;sealall:1;");
            HPRESET(0); cfg_trl = 0; cfg_cargo = 0; ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("hatch: works with [Trailer] and [Cargo] Enabled=0", SEALED(0), "tower:-hatch_close ;sealall:1;");
            cfg_trl = 1; cfg_cargo = 1;
            /* 0.11 hatch_seal */
            HPRESET(0); ACT(1, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: hatch_seal -> both manned places sealed, empty one not", SEALED(0) && SEALED(1) && !SEALED(2),
               "tower:-hatch_seal ;sealall:1;");
            TK("seal: {sealable} bit back as it was on every place", SEALABLE(0) && !SEALABLE(1) && SEALABLE(2),
               "tower:-hatch_seal ;sealall:1;");
            HPRESET(0); *(uint32_t *)(hent[0] + o_pflags) = 4; *(uint32_t *)(hent[2] + o_pflags) = 0; ACT(1, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: no {sealable} place at all -> manned places sealed", SEALED(0) && SEALED(1) && !SEALED(2) && !SEALABLE(0) && !SEALABLE(1) && !SEALABLE(2),
               "tower:-hatch_seal ;sealall:1;");
            ACT(1, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: sealed already -> request off only", SEALED(0) && SEALED(1), "tower:-hatch_seal ;");
            ACT(1, 1, h_close); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: hatch_close without {sealable} -> request off only", SEALED(0) && SEALED(1), "tower:-hatch_close ;");
            ACT(1, 1, h_open); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: hatch_open opens them without {sealable}", !SEALED(0) && !SEALED(1) && !SEALABLE(0) && !SEALABLE(1),
               "tower:-hatch_open ;sealall:0;");
            ACT(1, 1, h_open); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: open, nothing sealed -> request off only", !SEALED(0) && !SEALED(1), "tower:-hatch_open ;");
            HPRESET(0); *(uint8_t **)(hent[0] + o_occ) = NULL; *(uint8_t **)(hent[1] + o_occ) = NULL; ACT(1, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: nobody aboard yet -> request off only", !SEALED(0) && !SEALED(1) && !SEALABLE(1), "tower:-hatch_seal ;");
            HPRESET(0); *(uint8_t **)(hent[1] + o_pman) = NULL; ACT(1, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: place +0x240 empty -> that place not sealed", SEALED(0) && !SEALED(1) && !SEALABLE(1), "tower:-hatch_seal ;sealall:1;");
            HPRESET(0); ACT(1, 2, h_cs); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: close then seal in one action -> seal wins", SEALED(0) && SEALED(1), "tower:-hatch_close ;tower:-hatch_seal ;sealall:1;");
            HPRESET(0); ACT(1, 2, h_sc); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: seal then close in one action -> close wins", SEALED(0) && !SEALED(1), "tower:-hatch_close ;tower:-hatch_seal ;sealall:1;");
            HPRESET(0); ACT(1, 2, h_snear); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: near names -> nothing", !SEALED(0) && !SEALED(1), "");
            HPRESET(0); ACT(0, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: {tags remove} of a request -> nothing", !SEALED(0) && !SEALED(1), "");
            HPRESET(0); *(uint32_t *)(hent[0] + o_pflags) = 4; *(uint32_t *)(hent[2] + o_pflags) = 0; *(void ***)hpl = other; ACT(1, 1, h_seal); hk_tagsexec(act, ctx, NULL, NULL);
            TK("seal: no ePlacer at the offset -> request off, not called", !SEALED(0) && !SEALED(1) && !SEALABLE(1), "tower:-hatch_seal ;");
            vt_placer = keepvt; f_sealall = keeps;
            #undef SEALABLE
            #undef SEALED
            #undef HPRESET
        }
        #undef ACT
        #undef TK
    }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
