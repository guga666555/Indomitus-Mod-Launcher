/* GEM Flyer - Invictus launcher payload dll, Call to Arms: Gates of Hell 1.069 (game, editor, server)

   A chassis of its own for permanent flyers:  {Chassis "flyer" ...}  (never lands, holds a real altitude).

   The object is the engine's track chassis (0x920 bytes) carrying a vtable of its own: 20 of 84 slots are ours, steering, orders,
   saving and the rest are still the track chassis' own.
     slot 0   destructor   frees the flyer's block
     slot 7   Load         the flyer keywords first, everything else to the track chassis
     slot 9   CreateNew    a clone of a flyer is a flyer
     slot 10  CopyFrom     a clone takes the source's flight settings
     slot 13  class id     helicopter: no right of way with ground vehicles, soldiers do not jump out from under it
     slot 30  Fit          where the unit stands: height, bank, pitch
     slot 32  Tick         glide, easing at a standstill, the fall, corrections from the netcode
     slot 33  Awake        it gets ticks until it is at rest
     slot 38  Keys         flown by hand it takes the keys for up and down, too
     slot 39  Key          one of them was pressed, whether a tick saw it or not
     slot 55  InAir        only while it falls and for a wreck the physics laid down
     slot 65  PathCost     curves are cheaper than turning on the spot
     slot 66  PathBuild    wide curves at speed, tight ones from rest; the path starts where the hull is
     slot 67  PathStep     an ordered move: the path gives a point, the flyer follows it with a velocity of its own, never stops in corners
     slot 69  Route        none: an ordered flyer stands in no traffic list, it makes way for other flyers itself
     slot 74  SpeedControl slower into tight arcs and corners, and into a wall it is not over yet
     slot 76  MoveTo       flown by hand: own velocity, sideways motion fades with DriftTime, forward motion follows with CoastTime
     slot 80  SlopeTest    no slope is too steep

   Height: it flies over the smoothed surface (terrain, over water the water), not the ground under it. The level is the higher of the
   mean surface round it and along its course + Altitude, and what lies ahead + MinAltitude, taken with a climb of CruiseClimb; a
   critically damped spring follows it. In the air it is never where the engine's ground fit would put it: that is only asked for the
   terrain height, and for the pose once it is down.
   Houses, walls, gates, towers, standing walkers up to ClimbOver high are flown over with Clearance under the hull: three times a second
   the scene's own collision grid is asked what stands along the course (of an ordered move: along its path). Trees are not climbed.
   It leans about the middle of its hull, not about the entity's origin far below it: the hull stays on its course while it banks. The
   engine takes a leaning unit for one on a slope and lets it speed up and brake by gravity: its own switch for that (DontUseSlope) is set.
   Flown by hand W, S, A, D work as in a tank. The keys helicopter_up / helicopter_down (Q, Left Alt) raise and lower it for as long as they
   are held: its Altitude is shifted by that much until its next order, so it goes on following the ground and climbing over things. With the
   sprint key (Left Shift) held, A and D push it sideways instead of turning it. Every machine gets the same keys and flies it itself.
   Flyers keep apart: each says where it will be over the next 2 s, and they go out of each other's way: beside their path on an order,
   by half of what is missing where they hang, and back to their place when the other one has gone.
   Shot down (a tag of FallTags, or a skeleton "<name>_xx"): it goes on along its course, slows down and is on the ground after FallTime.

   {Chassis "airframe" ...}, since 0.9: the call-in aircraft, which fly baked clips. The engine's track chassis as long as they stand; in a flight the unit is
   where one sees the aircraft, and shot down it falls from there as a flyer does. See airframe.inc.

   Engine facts used (static read of the three 1.069 exes, _notes\flight_chassis.md):
   - chassis types are a linked list of {next, record*}, record = {name, create()}; the list head is a function static
     with an MSVC guard. The launcher loads this dll before the exe's static initialisers run, so the head is still
     empty: our node goes in first and the guard is set to "initialised", after which the engine's own registrations
     go in front of it.
   - keyword tables are linked lists of {name, id, next}; a chassis Load pushes its list on the reader, asks whether
     the next token is one of its keywords and hands the rest to its base class.
   - where a unit stands is chassis vt[30] fit(out 3x4, pos, dir): rows = forward, side, up, then the position.

   build.bat            -> dist\gem_flyer.dll + dist\gem_flyer.ini
   build.bat test <bin> -> dist\fl_test.exe: the flight model and the object plumbing on fake engine objects, then the finders on the
                           mapped game / server / editor exes; then qc\ (the engine's own path code driving the flyer)  (dist\test.txt)
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#define FL_VERSION "0.9.1"
#define FL_NAME    "GEM Flyer"
#define FL_SECT    "Flyer"

#define GRAV    196.2f                 /* units/s^2: 9.81 m/s^2, 20 units = 1 m */
#define DEG     0.017453292f

static int   cfg_enabled = 1, cfg_log = 1, cfg_logfits = 300, cfg_crews = 1, cfg_air = 1, cfg_rec;
#define MAX_FALL 8
#define FALL_TAGS "flyer_fall,exploded,drone_dropping,drone_grounded"
static char  cfg_fallTag[MAX_FALL][48];
static int   cfg_nFall;
static char  cfg_fallList[MAX_FALL * 50];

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
    if (g_lines > 4000) return;
    if (g_logcs_ok) EnterCriticalSection(&g_logcs);
#ifndef FL_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    FILE *out = g_log;
    if (out) {
        SYSTEMTIME st; GetLocalTime(&st);
        fprintf(out, "%02d:%02d:%02d.%03d [" FL_NAME "] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    }
#else
    FILE *out = stdout;
    if (out) fputs("    | ", out);
#endif
    if (out) {
        va_list ap; va_start(ap, fmt);
        vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
        va_end(ap);
        g_lines++;
    }
    if (g_logcs_ok) LeaveCriticalSection(&g_logcs);
}
#define LOG_N(counter, max, ...) do { if (cfg_log && (counter) < (max)) { InterlockedIncrement(&(counter)); logf_(__VA_ARGS__); } } while (0)

/* ------------------------------------------------------------------------------------ */
/* PE / pattern helpers (as GEM GrenadeIgnore)                                          */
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
    if (!g_base) return 0;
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
typedef struct { uint8_t b[256], m[256]; int n; } Sig;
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
static int sig_is(const uint8_t *p, const char *text)
{
    Sig s;
    if (!sig_parse(text, &s)) return 0;
    for (int i = 0; i < s.n; i++) if ((p[i] & s.m[i]) != s.b[i]) return 0;
    return 1;
}
static uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *rel32_target(const uint8_t *ins, int disp_at, int ins_len) { return (uint8_t *)ins + ins_len + (int32_t)rd32(ins + disp_at); }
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

/* ------------------------------------------------------------------------------------ */
/* engine types                                                                         */
/* ------------------------------------------------------------------------------------ */
typedef struct { union { char buf[16]; const char *ptr; } u; size_t size, cap; } MsString;   /* MSVC std::string */
static const char *ms_text(const MsString *s, size_t maxlen)
{
    if (s->size > maxlen || s->cap < s->size || s->cap < 15) return NULL;
    return s->cap > 15 ? s->u.ptr : s->u.buf;
}
#define VT(o)        (*(void ***)(o))
#define PTR(o, off)  (*(uint8_t **)((uint8_t *)(o) + (off)))
#define U32(o, off)  (*(uint32_t *)((uint8_t *)(o) + (off)))
#define U16(o, off)  (*(uint16_t *)((uint8_t *)(o) + (off)))
#define F32(o, off)  (*(float *)((uint8_t *)(o) + (off)))

/* every value here is pinned by a byte check in find_all */
enum {
    N_SLOTS = 84,
    S_DTOR = 0, S_LOAD = 7, S_NEW = 9, S_COPY = 10, S_CLASS = 13, S_TELL = 17, S_HEAR = 18, S_FIT = 30, S_TICK = 32, S_AWAKE = 33, S_KEYS = 38, S_KEY = 39, S_DOWN = 55, S_COST = 65, S_BUILD = 66, S_RAIL = 67,
    S_ROUTE = 69, S_STEP = 70, S_SPEED = 74, S_MOVE = 76, S_SLOPE = 80,
    /* chassis: entity, flown by hand here or on another machine, the keys held for it (bits K_), velocity seen by everyone (units/ms), event bits, facing (x, y), */
    CH_ENT = 0x10, CH_MANUAL = 0x18, CH_KEYS = 0x1C, K_BACK = 2, K_LEFT = 4, K_RIGHT = 8, K_UP = 0x10, K_DOWN = 0x20, K_FAST = 0x40, CH_VEL = 0x20, CH_EVT = 0x4C, CH_DIR = 0x5C,
    /* order state (0 none, 1 turning on the spot, 2 moving, 3 braking for others, 4 waiting), flags (bit 0: chassis_work off), */
    CH_ORDER = 0x64, CH_FLAGS = 0x3C0,
    /* speed of a fast move (units/ms), brake (units/ms^2), turn radius, speed + turn speed (units/ms), "turns on the spot now", slopes do not change its speed, the settle step runs, roll-on bits, the gear it is in: 0 forward, 1 back, and that as a sign: the speed counts along it; when the gear may pull again after it braked, {GearSwitchDelay} */
    CH_FAST = 0x7B8, CH_BRAKE = 0x7C8, CH_RADIUS = 0x7D8, CH_GEAR = 0x81C, CH_WAY = 0x820, CH_SPEED = 0x830, CH_TURN = 0x834, CH_PIVOT = 0x838, CH_ROUTET = 0x83C, CH_NOSLOPE = 0x8BA, CH_SETTLE = 0x8BB, CH_ROLL = 0x8BC, CH_GEART = 0x868, CH_PAUSE = 0x7D0,
    ENT_STATE = 0x38,                                       /* bit 9: switched off */
    ENT_MAT = 0x50, ENT_POS = 0x74, ENT_FLAGS = 0x1C0,     /* 3x4 pose, its position; bit 4: the physics has it, bit 28: linked into a place */
    ENT_LINK = 0x560, LINK_TYPE = 0x7C,
    /* a move: piece index, place on the piece (0..1), distance flown, ring of path elements; element: piece, distance of the next stop, flags; piece: length, way, radius */
    MV_SEG = 0x180, MV_T = 0x184, MV_S = 0x188, MV_DEQ = 0x198, EL_SEG = 8, EL_STOP = 0x10, EL_FLAGS = 0x14, EL_END = 0x100, EL_TURN = 0x200,
    SG_LEN = 0xC, SG_WAY = 0x10, SG_RADIUS = 0x20, SC_LAND = 0x18,
    RD_KW_END = 0x38, RD_KW_CAP = 0x40, RD_KW_VEC = 0x30, TOK_ID = 0x30,
    TC_SELF_A = 0x308, TC_SELF_B = 0x310, TC_VEC_BEG = 0x318, TC_VEC_END = 0x320, NAME_SIZE = 0x60, NAME_STR = 0x40
};

typedef void *(*CreateFn)(void);
typedef void *(*DtorFn)(void *ch, unsigned flags);
typedef void  (*LoadFn)(void *ch, int id, void *reader);
typedef void *(*NewFn)(void *ch);
typedef void *(*CopyFn)(void *ch, void *src, unsigned flags);
typedef void *(*FitFn)(void *ch, float *out, const float *pos, const float *dir);
typedef void  (*TickFn)(void *ch);
typedef void  (*MoveFn)(void *ch, const float *pos2, const float *dir2, float dist);
typedef void  (*PlaceFn)(void *ch, const float *pos2, const float *dir2, int keepUp);
typedef int   (*KindFn)(void *ch);
typedef char  (*FlagFn)(void *ch);
typedef char  (*AskFn)(void);
typedef void *(*KeyFn)(void *ch, const void *cmd);              /* one of these goes down or up: carried out on every machine, between two ticks */
typedef void  (*KeysFn)(void *ch, uint8_t *mask);             /* which keys a player's machine passes on for it: bits 1, 2, K_LEFT .. K_DOWN */
typedef float (*CostFn)(void *ch, void *info);
typedef void *(*BuildFn)(void *ch, void *points, void *out, int flag);   /* points: vector of (x, y, z), the goal first, the unit's own spot last */
typedef int   (*RailFn)(void *ch, void *move, int mode);       /* 3 under way, 5 failed, 6 done */
typedef void  (*SpeedFn)(void *ch, float left);
typedef void  (*TellFn)(void *ch, void *stream);              /* an order's progress for the clients: writes it, reads it */
typedef void  (*RouteFn)(void *ch, void *cursor);              /* puts the way ahead into the traffic list */
typedef void  (*SegFn)(void *piece, float t, float *out);
typedef int   (*SegKindFn)(void *piece);                       /* 1 line, 2 arc */
typedef void  (*PushFn)(void *vec, void *where, void *val);
typedef char  (*IsKwFn)(void *reader, int type, int id);
typedef void *(*ReadTokFn)(void *reader, int type);
typedef float (*ReadFloatFn)(void *reader);
typedef void *(*NameCtorFn)(void *name, const char *s);
typedef void *(*NameAssignFn)(void *dst, void *src);
typedef void  (*NameDtorFn)(void *name);
typedef void *(*OpNewFn)(size_t n);
typedef float (*GroundFn)(const float *pos2);                  /* terrain height */
typedef char  (*SurfaceFn)(void *scene, float *pos3);          /* over water: pos3.z = water level (or the ground if higher), 1; else 0 and pos3 stays */

typedef struct Rec  { const char *name; CreateFn create; } Rec;               /* chassis type record */
typedef struct Node { struct Node *next; Rec *rec; } Node;                     /* chassis type list node (0x10) */
typedef struct Kw   { const char *name; int32_t id; int32_t pad; struct Kw *next; } Kw;   /* keyword list node (0x18) */

static void       **V_TRACK;
static CreateFn     f_trackCreate;
static Rec         *g_trackRec;
static Node       **g_head;
static volatile int32_t *g_guard;
static OpNewFn      f_opNew;
static PlaceFn      f_place;
static GroundFn     f_ground;
static SurfaceFn    f_surface;
static void       **g_scene;
static PushFn       f_push;
static IsKwFn       f_isKw;
static ReadTokFn    f_readTok;
static ReadFloatFn  f_readFloat;
static NameCtorFn   f_nameCtor;
static NameAssignFn f_nameAssign;
static NameDtorFn   f_nameDtor;
static uint32_t     o_name, o_tags, o_skel, o_num;             /* chassis: type name; entity: tags, skeleton name, unit number (0 = not found) */
static volatile uint32_t *g_simClk, *g_simQ;                   /* battle clock and quant length, ms */
static int          g_okClock, g_okTags;

/* ------------------------------------------------------------------------------------ */
/* finders: NULL = found                                                                */
/* ------------------------------------------------------------------------------------ */
#define SIG_DTOR  "48 89 5C 24 08 57 48 83 EC 20 8B DA 48 8B F9 E8 ?? ?? ?? ?? F6 C3 01 74 0D BA 20 09 00 00 48 8B CF E8 ?? ?? ?? ?? 48 8B 5C 24 30 48 8B C7 48 83 C4 20 5F C3"
#define SIG_LOAD  "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 49 8B D8 8B FA 48 8B F1 85 D2 79 21 E8 ?? ?? ?? ?? 4C 8B C3 8B D7 48 8B CE 48 8B 5C 24 30 48 8B 74 24 38 48 83 C4 20 5F E9 ?? ?? ?? ?? " \
                  "49 8B 50 38 49 8D 48 30 48 8B 05 ?? ?? ?? ?? 48 89 44 24 48 48 3B 51 10 74 0A 48 89 02 48 83 41 08 08 EB 0A 4C 8D 44 24 48 E8 ?? ?? ?? ?? 45 33 C0 BA 02 00 00 00 48 8B CB E8 ?? ?? ?? ?? " \
                  "84 C0 75 21 48 83 43 38 F8 4C 8B C3 8B D7 48 8B CE 48 8B 5C 24 30 48 8B 74 24 38 48 83 C4 20 5F E9 ?? ?? ?? ?? 33 D2 48 8B CB E8 ?? ?? ?? ?? 4C 8B C3 48 8B CE 8B 50 30 E8 ?? ?? ?? ?? " \
                  "48 83 43 38 F8 48 8B 5C 24 30 48 8B 74 24 38 48 83 C4 20 5F C3"
#define SIG_NEW   "48 83 EC 28 B9 20 09 00 00 E8"
#define SIG_COPY  "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 41 8B D8 48 8B FA 48 8B F1 E8 ?? ?? ?? ?? 44 8B C3 48 8B D7 48 8B CE E8"
#define SIG_FIT   "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57 48 8D 6C 24 B9 48 81 EC C0 00 00 00 49 8B ?? 49 8B D8 4C 8B FA 4C 8B F1 4D 85 C0 75 08 48 8B 59 10 48 83 C3 74 F3 0F 10 51 5C F3 0F 10 49 60"
#define SIG_TICK  "40 55 48 81 EC 90 00 00 00 48 8B E9 E8 ?? ?? ?? ?? 48 8B 45 10 8B 90 C0 01 00 00 C1 EA 04 F6 C2 01"
#define SIG_GROUND  "48 8B 05 ?? ?? ?? ?? 48 8B D1 48 8B 48 18 48 85 C9 75 04 0F 57 C0 C3 45 33 C0 E9"
#define SIG_SURFACE "48 89 5C 24 08 57 48 83 EC 30 48 8B F9 48 8B DA 48 8D 4C 24 50 E8 ?? ?? ?? ?? 0F B6 10 8D 42 FD 3C 01 76 12 80 FA 05 74 0D 32 C0 48 8B 5C 24 40 48 83 C4 30 5F C3 " \
                    "48 8B 05 ?? ?? ?? ?? 48 8B 4F 18 0F 29 74 24 20 F3 0F 10 70 38"
#define SIG_CLASS "B8 03 00 00 00 C3"
#define SIG_NO    "32 C0 C3"
#define SIG_KEYS  "80 0A 0F C3"
#define SIG_KEY   "40 53 48 81 EC 80 00 00 00 48 8B D9 E8 ?? ?? ?? ?? 8B 53 1C 8B C2 D1 E8 32 C2 A8 01 75"
/* "may it drive" (0x854750): fuel, crew, an engine that runs, not carried */
#define SIG_MAY   "40 53 48 83 EC 20 48 8B 01 48 8B D9 FF 90 20 01 00 00 84 C0 74 4F 48 8B 4B 10 8B 81 C0 01 00 00 C1 E8 1C A8 01 75 3E 83 7B 40 FF 74 38"
/* a key brakes it: the gear's pause begins anew, {GearSwitchDelay} from now (0x87793C, in the throttle) */
#define SIG_PAUSE "F3 0F 10 87 D0 07 00 00 83 4F 4C 08 E8 ?? ?? ?? ?? 8B D8 E8 ?? ?? ?? ?? 03 C3 41 0F 28 FA F3 0F 59 BF C8 07 00 00 89 87 68 08 00 00"
#define SIG_AWAKE "40 53 48 83 EC 20 F3 0F 10 81 30 08 00 00 48 8B D9 0F 5A C0 E8 ?? ?? ?? ?? F3 0F 10 0D ?? ?? ?? ?? 0F 57 D2 F2 0F 5A D0 0F 2F CA 76 17 8B 9B 88 08 00 00 E8"
#define SIG_TELL  "48 89 5C 24 08 57 48 83 EC 30 0F 29 74 24 20 48 8B FA 48 8B D9 E8 ?? ?? ?? ?? F3 0F 10 B3 30 08 00 00 BA 04 00 00 00"
#define SIG_HEAR  "48 89 5C 24 08 57 48 83 EC 20 48 8B DA 48 8B F9 E8 ?? ?? ?? ?? BA 04 00 00 00 48 8B CB E8 ?? ?? ?? ?? BA 04 00 00 00 48 8B CB 44 8B 00 44 89 87 30 08 00 00"
#define SIG_COST  "F3 0F 10 0D ?? ?? ?? ?? F3 0F 10 52 14 0F 28 C1 F3 0F 59 42 08 F3 0F 59 4A 0C F3 0F 59 05 ?? ?? ?? ?? F3 0F 59 0D ?? ?? ?? ?? F3 0F 59 15 ?? ?? ?? ?? F3 0F 58 C1 0F 57 C9 F3 0F 2A 4A 10 F3 0F 5E 15 ?? ?? ?? ?? F3 0F 59 0D ?? ?? ?? ?? F3 0F 58 C1 F3 0F 58 C2 C3"
#define SIG_RAIL  "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 60 0F 29 74 24 50 41 8B F0 0F 29 7C 24 40 48 8B FA 48 8B D9 41 83 F8 01 0F 84 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 F8 07 0F 85 ?? ?? ?? ?? F2 0F 10 05 ?? ?? ?? ?? 48 81 C7 80 01 00 00 4C 8B 47 18 48 63 17 F3 0F 10 4F 04"
#define SIG_SPEED "48 8B C4 48 89 58 08 48 89 70 18 57 48 81 EC D0 00 00 00 8B 91 20 08 00 00 48 8B F9 0F 29 70 E8 81 E2 FF FF FF C3 0F 29 78 D8 0F BA EA 1E"
#define SIG_SLOPE "40 53 48 83 EC 30 48 8B 41 10 48 8B D9 F3 0F 10 05 ?? ?? ?? ?? 48 8D 4C 24 20 F3 0F 10 15 ?? ?? ?? ?? F3 0F 10 0D ?? ?? ?? ?? F3 0F 59 40 68"
#define SIG_SKEL  "49 83 BF ?? ?? 00 00 00 74 ?? 48 8D 55 ?? C7 45 ?? A2 00 00 00 49 8B CE E8 ?? ?? ?? ?? 48 8B C8 49 8D 97 ?? ?? 00 00 E8"
#define SIG_BOUND "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 F6 81 C0 03 00 00 02 49 8B F8 48 8B F2 48 8B D9 75 7D 48 8B 49 10 E8 ?? ?? ?? ?? 84 C0 74 09 F6 83 C0 03 00 00 04 75 67 48 8B 53 10"
#define SIG_AREA  "48 8B 81 ?? ?? 00 00 48 8B 89 ?? ?? 00 00 48 3B C1 74 12 48 8B 10 F6 42 38 40 75 0C"
#define SIG_NUM   "0F B7 89 ?? ?? 00 00 66 39 8A ?? ?? 00 00 41 0F 97 C5"
#define SIG_OFF   "44 8B 49 38 41 8B C1 C1 E8 09 83 E0 01 44 0F B6 C2 41 3B C0"
#define SIG_FOLLOW "4C 8B C1 84 D2 74 30 8B 81 ?? ?? ?? ?? C1 E8 1B A8 01"
#define SIG_RELATION "4C 8B C9 48 85 D2 74 ?? 8B 82 ?? ?? ?? ?? C1 E8 08 A8 01 74 ?? 45 84 C0 74 ?? 0F B6 8A"
#define SIG_LEADER "48 8B 81 ?? ?? ?? ?? 48 85 C0 74 15 48 8B 80 ?? ?? ?? ?? 48 85 C0 74 09 48 3B 41 38 74 03 B0 01 C3"
#define SIG_NOPOST "8B 81 ?? ?? ?? ?? 25 3F F5 FF FF 89 81 ?? ?? ?? ?? 0F BA F0 1D"
#define SIG_POST   "F2 0F 10 07 F2 0F 11 83 ?? ?? ?? ?? 48 8B 5C 24 30 48 83 C4 20 5F C3"
#define SIG_CLICK  "48 83 4B 10 01 F2 0F 10 02 F2 0F 11 83 ?? ?? ?? ??"
/* its brain looks round while it has nothing to do (0x9AEDA0) and takes aim (0x9A74E0): the enemies its sensor sees | those for this look | how near it is to come | a gun that needs the hull | the task that runs | steered by hand (0x804450) */
#define SIG_AIM    "48 8B 41 38 48 8B E9 4C 8B B8 ?? ?? 00 00 41 0F B7 87 84 00 00 00 66 89 81 ?? ?? 00 00 E8 ?? ?? ?? ?? 48 8D B5 ?? ?? 00 00 48 8B 06 48 3B 46 08"
#define SIG_SEEN   "48 8B B8 ?? ?? 00 00 48 8B 9F ?? ?? 00 00 48 8B BF ?? ?? 00 00 48 3B DF 74 ?? 4C 89 74 24 58 4C 8B 33"
#define SIG_REACH  "F3 0F 10 81 ?? ?? 00 00 41 0F 2F C6 0F 82 ?? ?? ?? ?? 49 8B D4 E8"
#define SIG_RECZ   "F3 41 0F 5C 4E 30"
#define SIG_ASKS   "49 8B ?? A8 00 00 00 83 78 18 07 0F 94 C2"
#define SIG_HASONE "83 B9 D0 00 00 00 00 75 ?? 66 83 B9 14 02 00 00 00 7C"
#define SIG_TASK   "81 88 ?? ?? 00 00 00 00 20 00 48 8B 49 30 48 83 B9 ?? ?? 00 00 00 74 08"
#define SIG_BYHAND "48 8B 81 ?? ?? 00 00 48 85 C0 74 0C F6 80 ?? ?? 00 00 03 75 03 B0 01 C3 32 C0 C3"
/* at range, see stand_off() in part_flyer.c: the traffic list's answer to a unit that waits (0x90B8AE) and to one under way (0x90BC9F): 1 = wait |
   a gun -> who shoots -> "is shooting" (0x81BD90) | a gun -> its item -> the item's tags (0x92E0D4 and two more) */
#define SIG_WAITS  "E8 ?? ?? ?? ?? 85 C0 0F 85 ?? ?? 00 00 41 C7 ?? 64 02 00 00 00"
#define SIG_GOES   "E8 ?? ?? ?? ?? 83 F8 01 75 ?? 41 8B ?? C0 03 00 00 C1 E8 04 A8 01"
#define SIG_SHOOTS "48 8B 85 B8 00 00 00 44 38 60 14"
#define SIG_HELI  "48 8B 89 E0 0D 00 00 48 83 79 10 00 74 ?? 48 8B 01 FF 50 68 83 F8 07 75 07 B0 01 48 83 C4 28 C3"
#define SIG_CRUSH "48 8D 54 24 ?? ?? 8B ?? E8 ?? ?? ?? ?? F3 0F 10 00 0F 2E 05 ?? ?? ?? ?? 7A 26 75 24 F3 0F 10 40 04 0F 2E 05 ?? ?? ?? ?? 7A 16 75 14 F3 0F 10 40 08"
#define SIG_PLACE "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 48 8D 6C 24 A9 48 81 EC 90 00 00 00"

static int count_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    int c = 0;
    for (uint8_t *q = p; (q = find_bytes(q, (size_t)(p + n - q), pat, m)); q += m) c++;
    return c;
}

/* slots that are chained as they are when another payload dll hooked them first; engine code must be the code this dll was written for.
   at: one more place in the function that names the offsets used here */
typedef struct { int slot; const char *what, *sig; int at; const char *bytes; int n; } Pin;
static const Pin g_pins[] = {
    { S_CLASS, "class id",      SIG_CLASS, 0, NULL, 0 },
    { S_TELL,  "progress out",  SIG_TELL,  0, NULL, 0 },
    { S_HEAR,  "progress in",   SIG_HEAR,  0, NULL, 0 },
    { S_AWAKE, "awake",         SIG_AWAKE, 0, NULL, 0 },
    { S_DOWN,  "in the air",    SIG_NO,    0, NULL, 0 },
    { S_KEYS,  "its keys",      SIG_KEYS,  0, NULL, 0 },
    { S_KEY,   "a key pressed", SIG_KEY,   0, NULL, 0 },
    { S_COST,  "path cost",     SIG_COST,  0, NULL, 0 },
    { S_RAIL,  "path step",     SIG_RAIL,  354, "\x83\x4B\x4C\x08", 4 },                          /* or [rbx+4Ch],8 */
    { S_SPEED, "speed control", SIG_SPEED, 639, "\xF3\x0F\x10\x9F\xC8\x07\x00\x00", 8 },          /* movss xmm3,[rdi+7C8h] */
    { S_SLOPE, "slope test",    SIG_SLOPE, 159, "\xF3\x0F\x10\x43\x20", 5 },                       /* movss xmm0,[rbx+20h] */
    { S_MOVE,  "MoveTo",        NULL,      0, NULL, 0 },
};
#define N_PINS (sizeof g_pins / sizeof g_pins[0])

/* the track chassis class: vtable, the slots this dll replaces, what their code pins */
static const char *find_track(void)
{
    V_TRACK = find_vtable_rtti(".?AVeChassisTrack@Actor@@");
    if (!V_TRACK) return "eChassisTrack vtable not found";
    for (int i = 0; i < N_SLOTS; i++) if (!V_TRACK[i]) return "eChassisTrack vtable has an empty slot";
    if (!in_text(V_TRACK[N_SLOTS - 1]) || in_text(V_TRACK[N_SLOTS])) return "eChassisTrack vtable is not 84 slots";
    static const int used[] = { S_DTOR, S_LOAD, S_NEW, S_COPY, S_FIT, S_TICK };
    for (size_t i = 0; i < sizeof used / sizeof used[0]; i++)
        if (!in_text(V_TRACK[used[i]])) return "a track chassis slot this dll needs is hooked by a dll loaded earlier";
    uint8_t *dtor = V_TRACK[S_DTOR], *load = V_TRACK[S_LOAD], *nw = V_TRACK[S_NEW], *copy = V_TRACK[S_COPY], *fit = V_TRACK[S_FIT], *tick = V_TRACK[S_TICK];
    if (!sig_is(dtor, SIG_DTOR)) return "track destructor not recognised";
    if (!sig_is(nw, SIG_NEW))    return "track CreateNew (slot 9) not recognised";
    if (!sig_is(copy, SIG_COPY)) return "track CopyFrom (slot 10) not recognised";
    if (!sig_is(tick, SIG_TICK)) return "track tick (slot 32) not recognised";
    if (!sig_is(fit, SIG_FIT))   return "ground fit (slot 30) not recognised";
    /* MoveTo (slot 76): two fits into the entity matrix and one vt[75]; the move step (slot 70) calls it twice. A slot
       another payload dll already swapped is not engine code: it is chained as it is. */
    uint8_t *mv = V_TRACK[S_MOVE], *st = V_TRACK[S_STEP];
    if (in_text(mv) && (count_bytes(mv, 0x3B0, "\xFF\x90\xF0\x00\x00\x00", 6) != 2 || count_bytes(mv, 0x3B0, "\xFF\x90\x58\x02\x00\x00", 6) != 1)) return "MoveTo (slot 76) not recognised";
    if (in_text(st) && count_bytes(st, 0x6F0, "\xFF\x90\x60\x02\x00\x00", 6) != 2) return "move step (slot 70) does not call slot 76";
    if (in_text(st) && (count_bytes(st, 0x6F0, "\xF6\x47\x1C\x04", 4) != 1 || count_bytes(st, 0x6F0, "\xF6\x47\x1C\x02", 4) != 1)) return "move step (slot 70): the keys held are not recognised";
    /* backwards: it turns the other way as long as S is held and the gear's pause is over (0x86FB9E); a unit with {disableBackward} does not get S (0x854A4D) */
    if (in_text(st) && (!find_bytes(st, 0x6F0, "\xF6\x47\x1C\x02\x74\x10\x48\x8D\x8F\x68\x08\x00\x00\xE8", 14) || !find_bytes(st, 0x6F0, "\x8B\x87\x20\x08\x00\x00\xC1\xE8\x1A", 9))) return "move step (slot 70): driving backwards not recognised";
    if (in_text(V_TRACK[S_KEY]) && !find_bytes(rel32_target((uint8_t *)V_TRACK[S_KEY] + 12, 1, 5), 0x160, "\xC1\xE8\x07\xA8\x01\x74\x06\x83\xE1\xFD\x89\x4B\x1C", 13)) return "a key pressed (slot 39): {disableBackward} not recognised";
    static char bad[80];
    for (size_t i = 0; i < N_PINS; i++) {
        const Pin *p = &g_pins[i]; const uint8_t *fn = V_TRACK[p->slot];
        if (!in_text(fn) || !p->sig || (sig_is(fn, p->sig) && (!p->n || !memcmp(fn + p->at, p->bytes, (size_t)p->n)))) continue;
        snprintf(bad, sizeof bad, "%s (slot %d) not recognised", p->what, p->slot);
        return bad;
    }
    /* the path step: speed control, then MoveTo; the path builder: the turn radius; both only when they are still the engine's */
    if (in_text(V_TRACK[S_RAIL]) && (count_bytes(V_TRACK[S_RAIL], 0x2A0, "\xFF\x90\x50\x02\x00\x00", 6) != 1 || count_bytes(V_TRACK[S_RAIL], 0x2A0, "\xFF\x90\x60\x02\x00\x00", 6) != 1)) return "path step (slot 67) does not call slots 74 and 76";
    uint8_t *pre = in_text(V_TRACK[S_RAIL]) ? rel32_target((uint8_t *)V_TRACK[S_RAIL] + 44, 1, 5) : NULL, *gear = pre && in_text(pre) ? find_bytes(pre, 0x180, "\x83\x78\x10\x01\x0F\x94\xC2\xE8", 8) : NULL;
    if (pre && (!gear || !in_text(gear = rel32_target(gear + 7, 1, 5)) || memcmp(gear, "\x3B\x91\x1C\x08\x00\x00\x74", 7))) return "path step (slot 67): its gear not recognised";       /* at the start of a piece: 0x877260 */
    if (in_text(V_TRACK[S_BUILD]) && !find_bytes(V_TRACK[S_BUILD], 0x110, "\xF3\x0F\x10\x9E\xD8\x07\x00\x00", 8)) return "path builder (slot 66): turn radius not recognised";
    if (in_text(V_TRACK[S_BUILD]) && !find_bytes(V_TRACK[S_BUILD], 0x60, "\x48\x8B\x5A\x08", 4)) return "path builder (slot 66): way points not recognised";
    if (in_text(V_TRACK[S_ROUTE]) && !find_bytes(V_TRACK[S_ROUTE], 0x90, "\x48\x8B\xDA\x4C\x8B\xE1\x48\x8B\x52\x18", 10)) return "route for the traffic list (slot 69) not recognised";
    if (in_text(V_TRACK[81]) && !find_bytes(V_TRACK[81], 0x30, "\x80\xB9\xBA\x08\x00\x00\x00", 7)) return "slope (slot 81): its switch not recognised";
    if (in_text(V_TRACK[45]) && !find_bytes(V_TRACK[45], 0x90, "\x8C\x87\xB0\x07\x00\x00", 6)) return "movement mode (slot 45): speeds not recognised";
    /* the fit writes the position at out+0x24 (x, y) and out+0x2C (z) */
    if (!find_bytes(fit, 0x280, "\xF2\x41\x0F\x11\x47\x24", 6) || count_bytes(fit, 0x280, "\xF3\x41\x0F\x11\x47\x2C", 6) != 1) return "ground fit: matrix layout not recognised";
    /* base (vehicle) tick: cmp dword [rdi+0x64],0 right after the entity flag test */
    uint8_t *btick = rel32_target(tick + 12, 1, 5);
    if (!in_text(btick) || !find_bytes(btick, 0x60, "\x83\x7F\x64\x00", 4)) return "vehicle tick: order state not recognised";
    if (!find_bytes(btick, 0x240, "\x48\x8D\x9F\xBC\x08\x00\x00", 7) || !find_bytes(btick, 0x240, "\x48\x8D\x8F\xC0\x03\x00\x00\xF6\x01\x01", 10)
     || !find_bytes(btick, 0x240, "\x80\xBF\xBB\x08\x00\x00\x00", 7)) return "vehicle tick: roll-on, flags or settle byte not recognised";
    /* the track tick's part for a unit linked into a place: nothing unless the link is of type 6 */
    if (memcmp(tick + 0x418, "\x48\x8B\xB0\x60\x05\x00\x00\x83\x7E\x7C\x06", 11)) return "track tick: link test not recognised";
    /* Load: the reader calls sit at fixed offsets of the fully pinned function */
    if (!sig_is(load, SIG_LOAD)) return "track Load (slot 7) not recognised";
    f_push    = (PushFn)rel32_target(load + 0x65, 1, 5);
    f_isKw    = (IsKwFn)rel32_target(load + 0x75, 1, 5);
    f_readTok = (ReadTokFn)rel32_target(load + 0xA4, 1, 5);
    uint8_t *sw = rel32_target(load + 0xB2, 1, 5);
    if (!in_text(f_push) || !in_text(f_isKw) || !in_text(f_readTok) || !in_text(sw)) return "track Load: a call target is outside the exe";
    /* read float = the function the keyword switch calls most; it throws "Number expected!" and returns token+0x28 */
    uint8_t *cand[64]; int cnt[64], n = 0, best = -1;
    for (uint8_t *p = sw; p < sw + 0x900 && p + 5 <= g_text.p + g_text.n; p++) {
        if (*p != 0xE8) continue;
        uint8_t *t = rel32_target(p, 1, 5);
        if (!in_text(t)) continue;
        int i = 0; while (i < n && cand[i] != t) i++;
        if (i == n) { if (n == 64) continue; cand[n] = t; cnt[n++] = 0; }
        cnt[i]++;
    }
    for (int i = 0; i < n; i++) if (best < 0 || cnt[i] > cnt[best]) best = i;
    if (best < 0 || cnt[best] < 8) return "keyword switch: float reader not found";
    uint8_t *rf = cand[best]; int msg = 0;
    for (uint8_t *p = rf; p < rf + 0xC0; p++)
        if (p[0] == 0x0F && p[1] == 0x10 && p[2] == 0x05) { uint8_t *s = rel32_target(p, 3, 7); if (in_rdata(s) && !memcmp(s, "Number expected!", 16)) msg = 1; }
    if (!msg || !find_bytes(rf, 0x100, "\xF3\x0F\x10\x41\x28", 5)) return "keyword switch: float reader not recognised";
    f_readFloat = (ReadFloatFn)rf;
    return NULL;
}

/* the "track" type record, its create function (alloc, ctor, name), the type list head and its guard */
static const char *find_factory(void)
{
    Rec *rec = NULL; int hits = 0;
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
        if (!in_rdata(str) || !in_text(fn)) continue;
        if (memcmp(str, "track", 6) || str[-1] != 0) continue;
        if (fn[0] != 0x40 || fn[1] != 0x53) continue;                    /* push rbx */
        rec = (Rec *)(g_data.p + i); hits++;
    }
    if (hits != 1) return hits ? "\"track\" chassis record ambiguous" : "\"track\" chassis record not found";
    uint8_t *cr = (uint8_t *)rec->create, *call[8], *leaTrack = NULL, *leaName = NULL; int nc = 0;
    if (!find_bytes(cr, 0x14, "\xB9\x20\x09\x00\x00\xE8", 6)) return "track create: allocation not recognised";
    for (uint8_t *p = cr; p < cr + 0x90; p++) {
        if (p[0] == 0xC3 && nc >= 5) break;
        if (p[0] == 0xE8 && in_text(rel32_target(p, 1, 5))) { if (nc == 8) return "track create: too many calls"; call[nc++] = p; p += 4; continue; }
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && rel32_target(p, 3, 7) == (uint8_t *)rec->name) leaTrack = p;
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x8B && !p[5] && !p[6]) leaName = p;     /* lea rcx,[rbx+name] */
    }
    if (nc != 5 || !leaTrack || !leaName || !(call[1] < leaTrack && leaTrack < call[2] && call[2] < leaName && leaName < call[3])) return "track create: shape not recognised";
    o_name = rd32(leaName + 3);
    if (o_name < 0x100 || o_name > 0x900) return "track create: name offset out of range";
    f_trackCreate = rec->create;
    f_nameCtor   = (NameCtorFn)rel32_target(call[2], 1, 5);
    f_nameAssign = (NameAssignFn)rel32_target(call[3], 1, 5);
    f_nameDtor   = (NameDtorFn)rel32_target(call[4], 1, 5);
    g_trackRec = rec;
    /* registration: mov ecx,10h ; call new ; lea rcx,[record] ; mov [rax+8],rcx ; mov rcx,[head] ; mov [rax],rcx ; mov [head],rax ; ... ret ; lea rcx,[guard] */
    uint8_t *site = NULL; int ns = 0;
    for (uint8_t *p = g_text.p + 16; p + 40 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8D || p[2] != 0x0D || rel32_target(p, 3, 7) != (uint8_t *)rec) continue;
        if (memcmp(p + 7, "\x48\x89\x48\x08\x48\x8B\x0D", 7) || memcmp(p + 18, "\x48\x89\x08\x48\x89\x05", 6)) continue;
        if (rel32_target(p + 11, 3, 7) != rel32_target(p + 21, 3, 7)) continue;
        site = p; ns++;
    }
    if (ns != 1) return ns ? "chassis registration code ambiguous" : "chassis registration code not found";
    g_head = (Node **)rel32_target(site + 11, 3, 7);
    if (!in_data(g_head)) return "chassis list head is not in .data";
    if (!memcmp(site - 10, "\xB9\x10\x00\x00\x00\xE8", 6) && in_text(rel32_target(site - 5, 1, 5))) f_opNew = (OpNewFn)rel32_target(site - 5, 1, 5);
    for (uint8_t *p = site + 28; p < site + 0x40; p++)
        if (p[0] == 0xC3 && p[1] == 0x48 && p[2] == 0x8D && p[3] == 0x0D) { g_guard = (volatile int32_t *)rel32_target(p + 1, 3, 7); break; }
    if (!g_guard || !in_data((void *)g_guard) || (uint8_t *)g_guard != (uint8_t *)g_head + 8) return "chassis list guard not found";
    return NULL;
}

/* place(chassis, pos2, dir2, keepUp): stores the facing, fits, writes the entity matrix, tells the engine it moved */
static const char *find_place(void)
{
    Sig s; uint8_t *hit = NULL; int n = 0;
    if (!sig_parse(SIG_PLACE, &s)) return "internal: place signature";
    for (uint8_t *p = g_text.p; p + 0x140 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x89 || p[2] != 0x5C) continue;
        int ok = 1; for (int i = 0; i < s.n && ok; i++) if ((p[i] & s.m[i]) != s.b[i]) ok = 0;
        if (!ok) continue;
        if (count_bytes(p, 0x130, "\xFF\x90\xF0\x00\x00\x00", 6) != 2) continue;                 /* call [rax+0F0h] twice */
        if (!find_bytes(p, 0x90, "\x48\x83\xC1\x5C", 4)) continue;                              /* add rcx,5Ch (the facing it stores) */
        if (!find_bytes(p, 0x130, "\x48\x83\xC2\x50\xFF\x90\xF0\x00\x00\x00", 10)) continue;    /* add rdx,50h ; call fit */
        if (!find_bytes(p, 0x130, "\xC6\x87\xBB\x08\x00\x00\x01", 7)) continue;
        hit = p; n++;
    }
    if (n != 1) return n ? "place function ambiguous" : "place function not found";
    f_place = (PlaceFn)hit;
    return NULL;
}

/* ground(pos2) and surface(scene, pos3): the terrain height and the water level, both off the scene pointer */
static uint8_t *find_sig_one(const char *text, int *n)
{
    Sig s; uint8_t *hit = NULL; *n = 0;
    if (!sig_parse(text, &s)) return NULL;
    for (uint8_t *p = g_text.p; p + s.n <= g_text.p + g_text.n; p++) {
        if (p[0] != s.b[0] || (p[1] & s.m[1]) != s.b[1]) continue;
        int i = 2; while (i < s.n && (p[i] & s.m[i]) == s.b[i]) i++;
        if (i == s.n) { hit = p; ++*n; }
    }
    return *n == 1 ? hit : NULL;
}
static const char *find_terrain(void)
{
    int n; uint8_t *g = find_sig_one(SIG_GROUND, &n), *w;
    if (!g) return n ? "terrain height function ambiguous" : "terrain height function not found";
    if (!(w = find_sig_one(SIG_SURFACE, &n))) return n ? "water surface function ambiguous" : "water surface function not found";
    g_scene = (void **)rel32_target(g, 3, 7);
    if (!in_data(g_scene) || rel32_target(w + 0x36, 3, 7) != (uint8_t *)g_scene) return "scene pointer not recognised";
    f_ground = (GroundFn)g; f_surface = (SurfaceFn)w;
    return NULL;
}

/* battle clock (GEM Melee core_clock_find / GEM BombBay find_sim_clock) */
static void find_sim_clock(void)
{
    uint8_t *cg[8] = { 0 }; int cc[8] = { 0 }, n = 0, best = -1;
    g_simClk = g_simQ = NULL; g_okClock = 0;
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
    if (best < 0 || cc[best] < 5 || !in_data(cg[best])) return;
    g_simClk = (volatile uint32_t *)cg[best]; g_okClock = 1;
    /* the length of the running quant is the dword behind the clock: the path step multiplies its speed with it */
    const uint8_t *st = V_TRACK[S_RAIL];
    if (!in_text(st)) { g_simQ = g_simClk + 1; return; }        /* hooked by another dll: the layout of this exe is checked by the tests */
    for (const uint8_t *p = st; p < st + 0x2A0; p++)
        if (!memcmp(p, "\x66\x0F\x6E\x35", 4) && rel32_target(p, 4, 8) == cg[best] + 4) g_simQ = g_simClk + 1;
}

/* entity: the skeleton it wears (Entity::Save writes it as SkeletonSrc), the number the traffic rule settles a tie with */
static void find_entity_fields(void)
{
    int n; uint8_t *p = find_sig_one(SIG_SKEL, &n);
    o_skel = o_num = 0;
    if (p && rd32(p + 3) == rd32(p + 0x23) + 0x10) o_skel = rd32(p + 0x23);                       /* size at +10h of the string */
    p = find_sig_one(SIG_NUM, &n);
    if (p && rd32(p + 3) == rd32(p + 10)) o_num = rd32(p + 3);
}

/* two of those who ask for the class id (slot 13), told apart by where the question comes from (hk_class): "is it a helicopter" (0x855D60) and,
   among its callers, the soldiers' "does this vehicle run me over" (0x91F730). Found by their middles: other dlls may patch a start */
static uint8_t *g_heliRet, *g_runRet;
/* the engine's own guard at the edge of the map (0x855A40): a spot that is out, and further out than `was`, becomes `was` */
typedef void (*BoundFn)(void *ch, float *pos, const float *was);
static FlagFn f_mayDrive;                                       /* the engine's answer when a key asks it to move. NULL = not found: only a stunned crew or a dead engine counts */
static BoundFn f_bound; static AskFn f_client;                  /* "is another machine in charge": multiplayer, and this is not the server */
static uint32_t o_rec;                                          /* entity: the netcode pulls it (byte), 4 bytes on: to that spot, 16: the velocity it has there */
static int g_okOff;                                             /* the function that switches a unit off (0x710410) works on ENT_STATE */
typedef void *(*AreaFn)(void *ent);
static AreaFn f_area;                                           /* a unit's ground area (0x7330B0), NULL if it has none */
static void find_askers(void)
{
    int n, k = 0; uint8_t *p = find_sig_one(SIG_HELI, &n), *hit = NULL, *c = (uint8_t *)find_bytes(V_TRACK[45], 0x40, "\x48\x8B\xF9\xE8", 4);
    g_heliRet = g_runRet = NULL; f_bound = (BoundFn)find_sig_one(SIG_BOUND, &k); k = 0; f_client = NULL; f_mayDrive = (FlagFn)find_sig_one(SIG_MAY, &k); k = 0;
    f_area = (AreaFn)find_sig_one(SIG_AREA, &k); k = 0;
    if (in_text(V_TRACK[71]) && !find_bytes(V_TRACK[71], 0x30, "\x89\x87\x3C\x08\x00\x00", 6)) f_area = NULL;      /* CH_ROUTET */
    if (c && !memcmp(c + 8, "\x84\xC0\x74\x09\x40\x84\xF6\x0F\x84", 9) && in_text(rel32_target(c + 3, 1, 5))) f_client = (AskFn)rel32_target(c + 3, 1, 5);
    g_okOff = find_sig_one(SIG_OFF, &k) != NULL; o_rec = 0; k = 0;
    for (uint8_t *q = g_text.p; f_client && q + 32 < g_text.p + g_text.n; q++)       /* the pull asks that question, then whether there is a spot to go to, no: out. cmp byte [entity + disp32], 0; je */
        if (*q == 0xE8 && !memcmp(q + 5, "\x84\xC0\x0F\x84", 4) && q[13] == 0x80 && (q[14] & 0xF8) == 0xB8 && !q[19] && q[20] == 0x0F && q[21] == 0x84 && rel32_target(q, 1, 5) == (const uint8_t *)f_client) { o_rec = rd32(q + 15); k++; }
    if (k != 1 || o_rec > 0x2000) o_rec = 0;
    k = 0; if (!p) return;
    g_heliRet = p + 0x14;                                       /* behind its call [rax+68h]; the function starts 9 bytes before p */
    for (uint8_t *q = g_text.p; q + 16 < g_text.p + g_text.n; q++)
        if (*q == 0xE8 && !memcmp(q + 5, "\x84\xC0\x75\x07\xB0\x01\x48\x83\xC4\x28\xC3", 11) && rel32_target(q, 1, 5) == p - 9) { hit = q + 5; k++; }
    if (k == 1) g_runRet = hit;
}

/* the leader of a group: entity -> its brain; brain: flags (0x200: go to the leader when idle, 0x91B360), its group; group: the leader's entity (0x91B310).
   A click on several units: brain flag 0x40 = it has a place of its own round the clicked point (0x91B7F0), that place; group: the clicked point (0x94B620).
   f_noPost: the engine takes the place back (0x91B790) */
static uint32_t o_brain, o_follow, o_group, o_leader, o_post, o_click;
static void (*f_noPost)(void *brain);
typedef int (*RelFn)(const void *a, const void *b, int byOwner);        /* Entity::GetRelation (0xA65320): 2 = friends, 1 = enemies, 0 = neither */
static RelFn f_relation;
static void find_group(void)
{
    int n, k = 0; const uint8_t *p = find_sig_one(SIG_FOLLOW, &n), *q = find_sig_one(SIG_LEADER, &n); uint32_t b = 0;
    f_relation = (RelFn)find_sig_one(SIG_RELATION, &n); o_brain = 0; f_noPost = NULL; if (!p || !q) return;
    o_follow = rd32(p + 9); o_group = rd32(q + 3); o_leader = rd32(q + 15);
    for (const uint8_t *c = g_text.p + 16; c + 8 < g_text.p + g_text.n; c++)        /* mov rcx, [entity + disp32]; mov dl, 1; call */
        if (*c == 0xE8 && c[-2] == 0xB2 && c[-1] == 1 && !memcmp(c - 9, "\x48\x8B\x89", 3) && rel32_target(c, 1, 5) == p) { if (k++ && rd32(c - 6) != b) return; b = rd32(c - 6); }
    if (k && b < 0x2000 && o_follow < 0x2000 && o_group < 0x2000 && o_leader < 0x2000) o_brain = b;
    const uint8_t *s = find_sig_one(SIG_NOPOST, &n), *w = find_sig_one(SIG_POST, &n), *g = find_sig_one(SIG_CLICK, &n); if (!o_brain || !s || !w || !g) return;
    o_post = rd32(w + 8); o_click = rd32(g + 13); if (rd32(s + 2) == o_follow && rd32(s + 13) == o_follow && o_post < 0x2000 && o_click < 0x2000) f_noPost = (void (*)(void *))s;
}

/* entity: its guns, its sensor; sensor: the enemies it sees; brain: see SIG_AIM; whose it is (low two bits: 0 the computer's, 1 a human player's). All of them or none: o_guns 0 = its guns stay the engine's business */
static uint32_t o_guns, o_sensor, o_seen, o_aim, o_reach, o_task, o_whose;
static float (*f_reachOf)(void *gun);                           /* how far a gun shoots with what it has loaded (0x81F660). NULL = not found: nothing counts as out of reach */
static const uint8_t *g_looks;                                  /* the vehicle brain's look for targets (its slot 0x118) */
static int brain_vehicle(uint8_t *b) { uint8_t *v = PTR(b, 0), *k = v ? PTR(v, 0x118) : NULL; return !k || k == g_looks || !in_text(k); }      /* 'actor', 'airborne', 'helicopter' brains end before the enemies and the reach of this look */
static void find_guns(void)
{
    int n; uint8_t *z = find_sig_one(SIG_RECZ, &n), *a = find_sig_one(SIG_AIM, &n), *s = find_sig_one(SIG_SEEN, &n), *r = find_sig_one(SIG_REACH, &n), *k = find_sig_one(SIG_ASKS, &n), *t = find_sig_one(SIG_TASK, &n), *h = find_sig_one(SIG_BYHAND, &n);
    o_guns = 0; f_reachOf = NULL; if (!o_brain || !a || !s || !r || !k || !t || !h || !z || !find_sig_one(SIG_HASONE, &n)) return;
    uint8_t loop[] = { 0x48, 0x8B, 0xB9, a[10], a[11], 0, 0, 0x48, 0x8B, 0x5F, 0x30 };           /* mov rdi, [entity + its guns]; mov rbx, [rdi + 30h] */
    if (!find_bytes(k - 0x40, 0x40, loop, sizeof loop) || !find_bytes(k - 0x40, 0x40, "\x48\x8B\x7F\x38", 4) || rd32(s + 17) != rd32(s + 10) + 8 || rd32(h + 3) != o_brain) return;
    o_sensor = rd32(s + 3); o_seen = rd32(s + 10); o_aim = rd32(a + 37); o_reach = rd32(r + 4); o_task = rd32(t + 17); o_whose = rd32(h + 14); o_guns = rd32(a + 10); g_looks = a - 9;
    if (z[-0x27] == 0xE8 && in_text(rel32_target(z - 0x27, 1, 5))) f_reachOf = (float (*)(void *))rel32_target(z - 0x27, 1, 5);
}

/* fights at range: the engine's two questions to the traffic list | the slot of the vehicle brain's look (NULL = not found) | item: its tags (0 = not found) */
static uint8_t *g_jWay[2]; static void **g_lookSlot; static uint32_t o_itemTags; static int g_okShoots;
static void find_range(void)
{
    int n, k = 0; uint8_t *w = find_sig_one(SIG_WAITS, &n), *g = find_sig_one(SIG_GOES, &n); void **v = find_vtable_rtti(".?AVeVehicleBrain@Actor@@"); uint32_t beg = 0;
    g_jWay[0] = g_jWay[1] = NULL; g_lookSlot = NULL; o_itemTags = 0; g_okShoots = find_sig_one(SIG_SHOOTS, &n) != NULL;
    if (!o_guns || !f_reachOf) return;
    if (w && g && rel32_target(w, 1, 5) == rel32_target(g, 1, 5)) { g_jWay[0] = w; g_jWay[1] = g; }
    if (v && brain_vehicle((uint8_t *)&v)) g_lookSlot = &v[0x118 / 8];
    for (const uint8_t *q = g_text.p; q + 21 < g_text.p + g_text.n; q++)       /* mov rax,[rax+98h]; mov rdi,[rax+end]; mov rbx,[rax+beg]: GEM Melee reads them there, too */
        if (*q == 0x48 && !memcmp(q, "\x48\x8B\x80\x98\0\0\0\x48\x8B\xB8", 10) && !memcmp(q + 14, "\x48\x8B\x98", 3) && rd32(q + 10) == rd32(q + 17) + 8) { if (k++ && rd32(q + 17) != beg) return; beg = rd32(q + 17); }
    if (k && beg >= 0x400 && beg <= 0x4000) o_itemTags = beg;
}

/* entity tag container offset (GEM KnightHUD / GrenadeIgnore find_tags) */
static const char *find_tags(void)
{
    uint8_t *ctor = NULL; int hits = 0;
    o_tags = 0; g_okTags = 0;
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
    uint8_t *cc = NULL;
    for (int i = 0; i < 0x20; i++) if (after[i] == 0xE8 && in_text(rel32_target(after + i, 1, 5))) { cc = rel32_target(after + i, 1, 5); break; }
    static const uint8_t ctor_sig[] = { 0xC6, 0x81, 0x00, 0x03, 0x00, 0x00, 0x00 };            /* mov byte [rcx+0x300],0 */
    if (!cc || !find_bytes(cc, 0x20, ctor_sig, sizeof ctor_sig)) return "TagContainer ctor not recognised";
    uint8_t *ev = ((uint8_t **)vt)[1];
    if (!in_text(ev)) return "tags action execute is not engine code";
    for (uint8_t *q = ev; q < ev + 0x100; q++)
        if (q[0] == 0x48 && q[1] == 0x81 && q[2] == 0xC2) { o_tags = rd32(q + 3); break; }
    if (o_tags < 0x100 || o_tags > 0x400) { o_tags = 0; return "entity tag container offset not found"; }
    g_okTags = 1;
    return NULL;
}

static const char *g_tagsWhy;
static const char *find_all(uint8_t *base)
{
    const char *e; int n;
    if (!get_sections(base)) return "exe sections not found";
    if ((e = find_track())) return e;
    if (!find_sig_one(SIG_PAUSE, &n)) return "move step: the gear's pause not recognised";
    if ((e = find_factory())) return e;
    if ((e = find_place())) return e;
    if ((e = find_terrain())) return e;
    find_sim_clock();
    find_entity_fields();
    find_askers();
    find_group();
    find_guns();
    find_range();
    g_tagsWhy = find_tags();
    return NULL;
}

/* ------------------------------------------------------------------------------------ */
/* static solid objects in a flat corridor, read from the scene's own collision grid     */
/* (the entity manager that bullets, blasts and craters query). The only engine call is  */
/* the volume matrix refresh; nothing is allocated, no entity is kept between calls.     */
/* uses the dll's helpers: g_text g_rdata g_data, Sig, sig_parse, sig_is, rel32_target,  */
/* in_text, in_rdata, in_data, find_vtable_rtti, MsString, ms_text, VT PTR U32 F32       */
/* ------------------------------------------------------------------------------------ */
/* one solid part: flat box (centre, unit axis, half size along / across it), world z of its top and underside, and of the whole object's top */
typedef struct { float cx, cy, ux, uy, hx, hy, top, bottom, whole; int unit; } SolidBox;
enum { SOLID_TREES = 1, SOLID_UNITS = 2, SOLID_NOW = 4 };       /* also: trees, lamp posts, telegraph poles (collider "tree") | vehicles and walkers that stand on the ground | those only where they are, not on the way they will go */

enum {                                                          /* every value is pinned in solids_find */
    MG_GRID = 0x08, MG_ACTIVE = 0x168, MG_KIND = 0x178, MG_SIZE = 0x180,        /* manager (two in a row: entities, obstacles) */
    GR_DEEP = 0x18, GR_CELLS = 0x20, GR_LEAVES = 0x28,                          /* grid */
    PX_SHAPE = 0x08, PX_ENT = 0x98,                                             /* bound object in the grid */
    SE_KIND = 0x30, SE_STATE = 0x38, SE_PHYS = 0x1C0, SE_VOLS = 0x510, SE_LINK = 0x560, SE_CHASSIS = 0xDE0, LK_HOLDER = 0x08, SE_COLL = 0x588, CO_NAME = 0x40,
    VO_CLASS = 0x0C, VO_STATE = 0x28, VO_BONE = 0x48, VO_SHAPE = 0x50, VO_MAT = 0x58
};
#define SE_SOLID   1u                                           /* +0x30: has volumes, link, collider (without it those fields do not exist) */
#define SE_ACTOR   2u                                           /* +0x30: vehicle, human, animal */
#define SE_GONE    0x10820u                                     /* +0x38: destroyed, delete asked for, local to this machine (bullets, rockets, bombs, gibs) */
#define VC_BULLET  (1u << 1)
#define VC_HOLE    (1u << 9)
typedef struct { int32_t n; float lo[3], hi[3]; uint32_t mask; } GrCell;
typedef struct { uint32_t mask, pad; uint8_t *px; void *ref; } GrEntry;
typedef struct { GrEntry *b, *e, *cap; } GrLeaf;
typedef void (*VolFreshFn)(void *vol);
static struct { uint8_t *mgr, **scene; VolFreshFn fresh; void *box, *cyl, *sph, *poly, *area; int ok; } g_so;
static volatile LONG g_soBusy;

/* the grid walker, whole first half: cells 0x20 {count, box, mask}, leaves 0x18, entries 0x18 {mask, object} */
#define SIG_SO_WALK "40 55 56 57 48 83 EC 40 41 8B 40 04 48 8B F1 49 63 48 08 49 8B F8 D3 E0 4C 8B D1 41 03 00 48 8B EA 4C 8B 4E 20 48 63 C8 48 C1 E1 05 4B 03 0C D1 83 39 00 0F 84 ?? ?? ?? ?? 8B 41 1C 85 42 28 0F 84 ?? ?? ?? ?? " \
                    "48 89 5C 24 68 48 83 C2 10 48 8D 59 04 45 33 C0 48 8B CB E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 8B 4F 08 8B 07 44 8B 47 04 3B 4E 18 0F 85 ?? ?? ?? ?? 41 D3 E0 48 8B D3 41 03 C0 4C 89 7C 24 30 48 98 48 8D 0C 40 48 8B 46 28 4C 8D 3C C8"
/* scene destroy: shutdown(entity manager), shutdown(obstacle manager), .., mov rcx,[scene] */
#define SIG_SO_DOWN "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C9 74"
/* one loop over an entity's volumes: vector, disabled bit, class bits, refresh, shape, matrix */
#define SIG_SO_VOLS "48 8B 9D 10 05 00 00 48 3B 9D 18 05 00 00 74 6F 48 89 7C 24 60 48 8B BD 18 05 00 00 48 3B DF 74 59 48 89 74 24 58 0F 1F 84 00 00 00 00 00 48 8B 33 F6 46 28 20 75 27 8B 46 0C C1 E8 06 A8 01 74 1D 48 8B CE E8 ?? ?? ?? ?? 48 8B 4E 50 48 8D 56 58 4C 8D 05 ?? ?? ?? ?? 48 8B 01 FF 50 28 48 83 C3 08 48 3B DF 75 C7"
/* "may these two collide": state bits 0x820 and the local bit, physics bit 4 of +0x1C0 */
#define SIG_SO_PAIR "8B 42 38 4C 8B C2 4C 8B C9 A9 20 08 00 00 75 78 F6 41 3A 01 75 07 C1 E8 10 A8 01 75 6B 48 8B 82 88 05 00 00 4D 8B 91 88 05 00 00 0F BE 40 78 99 83 E2 07 03 C2 8B C8 83 E0 07 2B C2 C1 F9 03 48 63 C9 42 0F B6 54 11 74 8B C8 B8 01 00 00 00 D3 E0 84 D0 74 33 41 8B 81 C0 01 00 00 C1 E8 04 A8 01"
/* +0x1C0 is only read on a physical entity (+0x30 bit 0) */
#define SIG_SO_KIND "F6 40 30 01 74 0D 8B 80 C0 01 00 00 C1 E8 1C A8 01 74 BF 32 C0 C3"
/* the debug panel prints the collider's name */
#define SIG_SO_COLL "8B 86 C0 01 00 00 C1 E8 1C A8 01 0F 85 ?? ?? ?? ?? 4C 8B 86 88 05 00 00"
/* holder = entity->link->holder, only if it is an actor */
#define SIG_SO_LINK "48 8B 90 60 05 00 00 48 8B 5A 08 48 85 DB 74 06 F6 43 30 02 75 02 33 DB 48 85 DB 0F 84"
/* entity constructor: its own bounds go into layer 1 of the grid */
#define SIG_SO_LAYER "45 33 C0 BA 01 00 00 00 E8 ?? ?? ?? ?? 48 8B C8 48 8B D7 E8"
/* the crater code takes the entity out of each object the grid returned */
#define SIG_SO_ENT  "48 8B 0B 48 8B 91 98 00 00 00 48 85 FF 74 09 48 39 97 88 00 00 00 74 08 48 8B CD E8"
#define SIG_SO_FRESH "48 8B 41 48 0F B7 80 EC 01 00 00 66 39 41 08 74 09 66 89 41 08 E9 ?? ?? ?? ?? C3"

static uint8_t *so_find1(const char *text)                      /* the only place in .text, or NULL */
{
    Sig s; uint8_t *hit = NULL;
    if (!sig_parse(text, &s)) return NULL;
    for (uint8_t *p = g_text.p, *e = g_text.p + g_text.n - s.n; p <= e; p++) {
        if (!(p = memchr(p, s.b[0], (size_t)(e - p) + 1))) break;
        if (p[1] != s.b[1] || p[2] != s.b[2]) continue;
        int i = 3; while (i < s.n && (p[i] & s.m[i]) == s.b[i]) i++;
        if (i < s.n) continue;
        if (hit) return NULL;
        hit = p;
    }
    return hit;
}
static int so_near(const uint8_t *p, size_t n, const char *text)  /* pattern somewhere in p..p+n */
{
    for (size_t i = 0; i < n; i++) if (sig_is(p + i, text)) return 1;
    return 0;
}
static const char *solids_find(void)                            /* NULL = ready */
{
    memset(&g_so, 0, sizeof g_so);
    uint8_t *w = so_find1(SIG_SO_WALK), *d = so_find1(SIG_SO_DOWN), *v = so_find1(SIG_SO_VOLS);
    if (!w) return "grid walker not found";
    if (!d) return "scene destroy site not found";
    if (!v) return "volume loop not found";
    uint8_t *k = so_find1(SIG_SO_COLL);
    if (!k || !so_near(k + 24, 0x18, "49 8D 50 40") || !so_near(k + 24, 0x18, "4D 8B 40 50")) return "collider name not recognised";
    if (!so_find1(SIG_SO_KIND)) return "entity kind bit not recognised";
    if (!so_find1(SIG_SO_PAIR)) return "entity state bits not recognised";
    if (!so_find1(SIG_SO_LINK)) return "entity link not recognised";
    if (!so_find1(SIG_SO_LAYER)) return "entity layer not recognised";
    if (!so_find1(SIG_SO_ENT))  return "grid object: entity pointer not recognised";
    /* walker, second half: entry stride and flags, object -> shape, the four children of a cell */
    if (!sig_is(w + 0xC0, "8B 0B 8B C1 23 C6 A9 FF FF FF 7F 74 2F 85 C9 79 2B 48 8B 4D 00 48 8B 43 08") || !sig_is(w + 0xFC, "48 83 C3 18")) return "grid entries not recognised";
    if (!sig_is(w + 0x143, "49 8B 47 08 4C 8B 75 08 48 8B 70 08") || !sig_is(w + 0x1D2, "03 C0 89 07 33 DB 43 8D 04 00 89 47 04 8D 41 01 89 47 08")) return "grid levels not recognised";
    if (!sig_is(w + 0x20C, "8B C3 83 E0 01 01 44 24 20 8B C3 D1 E8 83 E0 01 01 44 24 24")) return "grid children not recognised";
    /* managers and scene */
    uint8_t *m1 = rel32_target(d, 3, 7), *m2 = rel32_target(d + 12, 3, 7), *dn = rel32_target(d + 7, 1, 5);
    if (!in_data(m1) || m2 != m1 + MG_SIZE || !in_text(dn) || rel32_target(d + 19, 1, 5) != dn) return "collision managers not recognised";
    if (!sig_is(dn, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F9 C6 81 68 01 00 00 00") || !sig_is(dn + 0x49, "48 8D 4F 08 E8")) return "manager shutdown not recognised";
    uint8_t *ct = NULL;                                         /* its constructor: (manager, kind 0 = entities) */
    for (uint8_t *p = g_text.p, *e = g_text.p + g_text.n - 16; p < e && !ct; p++)
        if (p[0] == 0x33 && p[1] == 0xD2 && p[2] == 0x48 && p[3] == 0x8D && p[4] == 0x0D && p[9] == 0xE8 && rel32_target(p + 2, 3, 7) == m1) ct = rel32_target(p + 9, 1, 5);
    if (!in_text(ct) || !so_near(ct, 0x118, "89 ?? 78 01 00 00")) return "manager kind not recognised";
    uint8_t *sc = rel32_target(d + 29, 3, 7);
    if (!in_data(sc)) return "scene pointer not in .data";
    /* volumes */
    uint8_t *fr = rel32_target(v + 0x44, 1, 5);
    if (!in_text(fr) || !sig_is(fr, SIG_SO_FRESH)) return "volume refresh not recognised";
    int names = 0;                                              /* {name, bit} table of the volume classes */
    for (size_t i = 0; i + 0x90 <= g_rdata.n; i += 8) {
        const uint8_t *t = g_rdata.p + i, *a = PTR(t, 0), *b = PTR(t, 0x80);
        if (in_rdata(a) && in_rdata(b) && PTR(t, 8) == (uint8_t *)1 && PTR(t, 0x88) == (uint8_t *)9 && !memcmp(a, "bullet", 7) && !memcmp(b, "hole", 5)) names++;
    }
    if (names != 1) return "volume class table not recognised";
    /* shapes: class by RTTI, sizes from the code that builds their points (slot +0x28) */
    void **bx = find_vtable_rtti(".?AVeBox@TraceVolume@@"), **cy = find_vtable_rtti(".?AVeCylinder@TraceVolume@@"), **sp = find_vtable_rtti(".?AVeSphere@TraceVolume@@"),
         **po = find_vtable_rtti(".?AVePolyhedron@TraceVolume@@"), **ar = find_vtable_rtti(".?AVeBoundingHandler@@");
    if (!bx || !cy || !sp || !po || !ar) return "shape classes not found";
    if (!in_text(bx[5]) || !so_near(bx[5], 0x80, "F3 44 0F 10 56 5C 48 8D 0C 5B F3 44 0F 10 5E 58 F3 44 0F 10 4E 60 F3 0F 10 4D 24")) return "box shape not recognised";
    if (!in_text(cy[5]) || !so_near(cy[5], 0x68, "F3 44 0F 10 45 5C") || !so_near(cy[5], 0x90, "F3 0F 10 55 58")) return "cylinder shape not recognised";
    if (!in_text(sp[5]) || !(so_near(sp[5], 0x18, "F3 0F 10 51 58") || so_near(sp[5], 0x18, "F3 0F 10 49 58"))) return "sphere shape not recognised";
    if (!in_text(po[5]) || !so_near(po[5], 0x18, "4C 8B 89 80 00 00 00") || !so_near(po[5], 0x28, "4C 2B 49 78") || !so_near(po[5], 0x78, "F3 0F 10 63 04 F3 0F 10 13")) return "polyhedron shape not recognised";
    if (!in_text(ar[1]) || !sig_is(ar[1], "0F 10 41 08 0F 11 42 08 F2 0F 10 49 18 F2 0F 11 4A 18 C3")) return "entity bounds not recognised";
    g_so.mgr = m1; g_so.scene = (uint8_t **)sc; g_so.fresh = (VolFreshFn)fr;
    g_so.box = bx; g_so.cyl = cy; g_so.sph = sp; g_so.poly = po; g_so.area = ar; g_so.ok = 1;
    return NULL;
}

typedef struct {
    float cx, cy, ux, uy, hl, hw, zmin;                         /* corridor: centre, axis, half length, half width */
    const uint8_t *self; SolidBox *out; int kinds, n, cap;
} SoQ;

static int so_hits_aabb(const SoQ *q, const float *lo, const float *hi, float more)
{
    float bx = (hi[0] - lo[0]) * 0.5f + more, by = (hi[1] - lo[1]) * 0.5f + more, dx = (hi[0] + lo[0]) * 0.5f - q->cx, dy = (hi[1] + lo[1]) * 0.5f - q->cy, ax = fabsf(q->ux), ay = fabsf(q->uy);
    return fabsf(dx) <= bx + ax * q->hl + ay * q->hw && fabsf(dy) <= by + ay * q->hl + ax * q->hw
        && fabsf(dx * q->ux + dy * q->uy) <= q->hl + ax * bx + ay * by && fabsf(dy * q->ux - dx * q->uy) <= q->hw + ay * bx + ax * by;
}
static int so_hits_box(const SoQ *q, const SolidBox *b)
{
    float dx = b->cx - q->cx, dy = b->cy - q->cy, c = fabsf(b->ux * q->ux + b->uy * q->uy), s = fabsf(b->uy * q->ux - b->ux * q->uy);
    return fabsf(dx * q->ux + dy * q->uy) <= q->hl + c * b->hx + s * b->hy && fabsf(dy * q->ux - dx * q->uy) <= q->hw + s * b->hx + c * b->hy
        && fabsf(dx * b->ux + dy * b->uy) <= b->hx + c * q->hl + s * q->hw && fabsf(dy * b->ux - dx * b->uy) <= b->hy + s * q->hl + c * q->hw;
}

/* big hulls (some mod buildings have 48000 points) are worked out once: same point array, count, first and last point and matrix = same box.
   The pointer is only compared, never followed */
typedef struct { const void *p; size_t n; float ends[6], m[12]; SolidBox b; } SoMemo;
static SoMemo g_soMemo[256];

/* flat box and top of one volume in the world; 0 = no usable shape */
static int so_volume_box(const uint8_t *vol, SolidBox *b)
{
    const uint8_t *s = PTR(vol, VO_SHAPE);
    const float *m = &F32(vol, VO_MAT);                         /* rows x, y, z (may carry the entity's scale), origin */
    void *vt = VT(s);
    if (vt == g_so.poly) {
        const float *p = (const float *)PTR(s, 0x78), *e = (const float *)PTR(s, 0x80);
        if (!p || e < p + 9 || (size_t)(e - p) > 3 * 262144) return 0;
        uint32_t mx, my; memcpy(&mx, m + 9, 4); memcpy(&my, m + 10, 4);
        SoMemo *mo = &g_soMemo[(((uint32_t)(uintptr_t)p >> 4) ^ mx ^ mx >> 11 ^ my >> 5 ^ my >> 17) & 255];
        if (mo->p == p && mo->n == (size_t)(e - p) && !memcmp(mo->ends, p, 12) && !memcmp(mo->ends + 3, e - 3, 12) && !memcmp(mo->m, m, sizeof mo->m)) { *b = mo->b; return 1; }
        /* least box over: the model's own axis, 7 turns of it, the main axis of the points */
        enum { ND = 9 };
        float dx[ND], dy[ND], lo[2 * ND], hi[2 * ND], top = -1e30f, bot = 1e30f, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0; int n = 0;
        int r = m[0] * m[0] + m[1] * m[1] >= m[3] * m[3] + m[4] * m[4] ? 0 : 3;
        float a = atan2f(m[r + 1], m[r]);
        for (const float *v = p; v < e; v += 3, n++) {
            float x = v[0] * m[0] + v[1] * m[3] + v[2] * m[6], y = v[0] * m[1] + v[1] * m[4] + v[2] * m[7], z = v[0] * m[2] + v[1] * m[5] + v[2] * m[8];
            sx += x; sy += y; sxx += x * x; syy += y * y; sxy += x * y; if (z > top) top = z; if (z < bot) bot = z;
        }
        sx /= n; sy /= n;
        for (int k = 0; k < ND; k++) {
            float t = k < 8 ? a + k * 0.19634954f : 0.5f * atan2f(2.f * (sxy / n - sx * sy), sxx / n - sx * sx - (syy / n - sy * sy));
            dx[k] = cosf(t); dy[k] = sinf(t); lo[k] = lo[k + ND] = 1e30f; hi[k] = hi[k + ND] = -1e30f;
        }
        for (const float *v = p; v < e; v += 3) {
            float x = v[0] * m[0] + v[1] * m[3] + v[2] * m[6], y = v[0] * m[1] + v[1] * m[4] + v[2] * m[7];
            for (int k = 0; k < ND; k++) {
                float f = x * dx[k] + y * dy[k], g = y * dx[k] - x * dy[k];
                lo[k] = f < lo[k] ? f : lo[k]; hi[k] = f > hi[k] ? f : hi[k];
                lo[k + ND] = g < lo[k + ND] ? g : lo[k + ND]; hi[k + ND] = g > hi[k + ND] ? g : hi[k + ND];
            }
        }
        int w = 0; float best = 1e38f;
        for (int k = 0; k < ND; k++) { float A = (hi[k] - lo[k] + 1.f) * (hi[k + ND] - lo[k + ND] + 1.f); if (A < best) { best = A; w = k; } }
        float f = (lo[w] + hi[w]) * 0.5f, g = (lo[w + ND] + hi[w + ND]) * 0.5f;
        b->ux = dx[w]; b->uy = dy[w]; b->hx = (hi[w] - lo[w]) * 0.5f; b->hy = (hi[w + ND] - lo[w + ND]) * 0.5f;
        b->cx = m[9] + f * dx[w] - g * dy[w]; b->cy = m[10] + f * dy[w] + g * dx[w]; b->top = m[11] + top; b->bottom = m[11] + bot;
        if (e - p > 3 * 48) { mo->p = p; mo->n = (size_t)(e - p); memcpy(mo->ends, p, 12); memcpy(mo->ends + 3, e - 3, 12); memcpy(mo->m, m, sizeof mo->m); mo->b = *b; }
        return 1;
    }
    b->cx = m[9]; b->cy = m[10]; b->ux = 1; b->uy = 0;
    if (vt == g_so.box) {
        float h[3] = { F32(s, 0x58), F32(s, 0x5C), F32(s, 0x60) }, best = 1e-6f;
        for (int i = 0; i < 3; i++) {
            float ex = m[i * 3] * h[i], ey = m[i * 3 + 1] * h[i], l = ex * ex + ey * ey;
            if (l > best) { best = l; l = 1.f / sqrtf(l); b->ux = ex * l; b->uy = ey * l; }
        }
        float up = 0; b->hx = b->hy = 0;
        for (int i = 0; i < 3; i++) {
            float ex = m[i * 3] * h[i], ey = m[i * 3 + 1] * h[i];
            b->hx += fabsf(ex * b->ux + ey * b->uy); b->hy += fabsf(ey * b->ux - ex * b->uy); up += fabsf(m[i * 3 + 2] * h[i]);
        }
        b->top = m[11] + up; b->bottom = m[11] - up;
        return 1;
    }
    float k = sqrtf(m[6] * m[6] + m[7] * m[7] + m[8] * m[8]);
    if (!(k > 1e-6f)) return 0;
    if (vt == g_so.cyl) {                                       /* axis = row z */
        float L = F32(s, 0x58) * k, R = F32(s, 0x5C) * k, f = sqrtf(m[6] * m[6] + m[7] * m[7]) / k, z = fabsf(m[8]) / k;
        if (f > 1e-3f) { b->ux = m[6] / (f * k); b->uy = m[7] / (f * k); }
        b->hx = L * f + R * z; b->hy = R; b->top = m[11] + L * z + R * f; b->bottom = m[11] - L * z - R * f;
        return 1;
    }
    if (vt == g_so.sph) { b->hx = b->hy = F32(s, 0x58) * k; b->top = m[11] + b->hx; b->bottom = m[11] - b->hx; return 1; }
    return 0;
}

#define SO_SOON 2.5f                                            /* a unit counts where it is and where it will be within this time: a running Knight, and the time to rise */
#define SO_FAR  320.f                                           /* and no further than this */
#define SO_WIDEST 4000.f                                        /* half size: the invisible divider of the frontlines mode has 6000, the widest real part 1413 */
static void so_soon(const uint8_t *e, float *vx, float *vy)     /* the way a unit goes in that time */
{
    const uint8_t *ch = PTR(e, SE_CHASSIS); float x, y, l;
    *vx = *vy = 0;
    if (!ch || ((uintptr_t)ch & 7) || PTR(ch, CH_ENT) != e) return;
    x = F32(ch, CH_VEL) * 1000.f * SO_SOON; y = F32(ch, CH_VEL + 4) * 1000.f * SO_SOON; l = sqrtf(x * x + y * y);
    if (!isfinite(l) || l < 5.f) return;
    if (l > SO_FAR) { x *= SO_FAR / l; y *= SO_FAR / l; }
    *vx = x; *vy = y;
}
static int is_flying(void *ch);
static void so_walk(SoQ *q, const uint8_t *g, int l, int x, int y);
/* a unit whose box begins at z, high over the terrain: 1 = it stands on something (a bridge, a ramp, a roof), 0 = it hangs in the air */
static int so_stands(const uint8_t *e, float x, float y, float z)
{
    uint8_t *ch = PTR(e, SE_CHASSIS); int c = ch && !((uintptr_t)ch & 7) && PTR(ch, CH_ENT) == e ? ((KindFn)VT(ch)[S_CLASS])(ch) : 0;
    if (c == 6 || c == 7) return 0;                             /* aircraft */
    SolidBox t[16]; SoQ q = { .cx = x, .cy = y, .ux = 1, .hl = 5, .hw = 5, .zmin = z - 30.f, .out = t, .cap = 16 };
    so_walk(&q, g_so.mgr + MG_GRID, 0, 0, 0);                   /* scenery only: it does not come back here */
    for (int i = 0; i < q.n; i++) if (t[i].bottom < z + 20.f) return 1;
    return 0;
}
static void so_entity(SoQ *q, const uint8_t *px)
{
    const uint8_t *e = PTR(px, PX_ENT), *bs = PTR(px, PX_SHAPE);
    float whole = -1e30f, p[3], sx = 0, sy = 0;
    if (!e || e == q->self) return;
    int unit = (U32(e, SE_KIND) & SE_ACTOR) != 0;
    if (unit) { if (!(q->kinds & SOLID_UNITS) || !(U32(e, SE_KIND) & SE_SOLID) || is_flying(PTR(e, SE_CHASSIS))) return; if (!(q->kinds & SOLID_NOW)) so_soon(e, &sx, &sy); }
    if (bs && VT(bs) == g_so.area) {                            /* world box of all its volumes, with a margin (10 units x the entity's scale) */
        const float *b = &F32(bs, 8);
        if (b[5] <= q->zmin || !so_hits_aabb(q, b, b + 3, fmaxf(fabsf(sx), fabsf(sy)))) return;
        whole = b[5] - 10.f; p[0] = 0.5f * (b[0] + b[3]); p[1] = 0.5f * (b[1] + b[4]); p[2] = b[2];
    }
    if (!(U32(e, SE_KIND) & SE_SOLID) || (U32(e, SE_STATE) & SE_GONE) || (U32(e, SE_PHYS) & 0x10)) return;
    if (unit && (whole < -1e29f || (p[2] > f_ground(p) + 40.f && !so_stands(e, p[0], p[1], p[2])))) return;
    const uint8_t *co = PTR(e, SE_COLL); const char *cn = co ? ms_text((const MsString *)(co + CO_NAME), 31) : NULL;
    int tree = cn && !strcmp(cn, "tree");
    if (tree && !(q->kinds & SOLID_TREES)) return;
    const uint8_t *h = e;                                       /* carried by, or part of, a unit? */
    for (int i = 0; i < 8 && (U32(h, SE_KIND) & SE_SOLID); i++) {
        const uint8_t *l = PTR(h, SE_LINK);
        if (!l || !(h = PTR(l, LK_HOLDER))) break;
        if ((U32(h, SE_KIND) & SE_ACTOR) || h == q->self) return;
    }
    uint8_t **v = (uint8_t **)PTR(e, SE_VOLS), **ve = (uint8_t **)PTR(e, SE_VOLS + 8);
    if (!v || ve <= v || ve - v > 4096) return;
    for (; v < ve; v++) {
        uint8_t *o = *v; SolidBox b;
        if (!o || (U32(o, VO_STATE) & 0x20) || (U32(o, VO_CLASS) & (VC_BULLET | VC_HOLE)) != VC_BULLET || !PTR(o, VO_BONE) || !PTR(o, VO_SHAPE)) continue;
        g_so.fresh(o);
        if (!so_volume_box(o, &b) || !(b.top > q->zmin) || b.hx >= SO_WIDEST || b.hy >= SO_WIDEST) continue;
        if (unit && b.hx < 4.f && b.hy < 4.f && b.top - b.bottom > 60.f) continue;      /* the pole of a capture flag, which is a unit: passed through like a lamp post */
        if (sx != 0 || sy != 0) { b.cx += 0.5f * sx; b.cy += 0.5f * sy; b.hx += 0.5f * fabsf(sx * b.ux + sy * b.uy); b.hy += 0.5f * fabsf(sy * b.ux - sx * b.uy); }
        if (!so_hits_box(q, &b)) continue;
        b.whole = whole > b.top ? whole : b.top; b.unit = unit;
        if (q->n < q->cap) { q->out[q->n++] = b; continue; }
        int lw = 0;                                             /* full: the lowest one goes, whatever the order */
        for (int i = 1; i < q->n; i++) if (q->out[i].top < q->out[lw].top) lw = i;
        if (q->out[lw].top < b.top) q->out[lw] = b;
    }
}

static void so_walk(SoQ *q, const uint8_t *g, int l, int x, int y)
{
    const GrCell *c = ((GrCell **)PTR(g, GR_CELLS))[l] + ((y << l) + x);
    if (!c->n || !(c->mask & 1) || c->hi[2] <= q->zmin || !so_hits_aabb(q, c->lo, c->hi, q->kinds & SOLID_UNITS ? SO_FAR : 0)) return;
    if (l < (int)U32(g, GR_DEEP)) { for (int i = 0; i < 4; i++) so_walk(q, g, l + 1, x * 2 + (i & 1), y * 2 + (i >> 1)); return; }
    const GrLeaf *f = (const GrLeaf *)PTR(g, GR_LEAVES) + ((y << l) + x);
    for (const GrEntry *p = f->b; p < f->e; p++) if ((p->mask & 0x80000001u) == 0x80000001u && p->px) so_entity(q, p->px);     /* on, layer 1 = an entity's own bounds */
}

/* Every part of a solid object that stands in the corridor (from `back` behind (x, y) to `ahead` in front of it along (dx, dy),
   `half` to each side) and is higher than zmin. kinds: what is asked for besides scenery. More than cap parts: the
   highest ones are kept. Returns the number written, -1 = nothing can be said now (no scene, loading, busy, not found).
   Simulation thread only (chassis tick or the real fit, never a fit "question" that may come from the path planner). */
#ifdef FL_TEST
static int (*t_collect)(const void *self, float x, float y, float dx, float dy, float back, float ahead, float half, float zmin, int kinds, SolidBox *out, int cap);
#endif
static int solids_collect(const void *self, float x, float y, float dx, float dy, float back, float ahead, float half, float zmin, int kinds, SolidBox *out, int cap)
{
#ifdef FL_TEST
    if (t_collect) return t_collect(self, x, y, dx, dy, back, ahead, half, zmin, kinds, out, cap);
#endif
    if (!g_so.ok || !*g_so.scene || !g_so.mgr[MG_ACTIVE] || U32(g_so.mgr, MG_KIND) != 0) return -1;
    const uint8_t *g = g_so.mgr + MG_GRID;
    if (!PTR(g, GR_CELLS) || !PTR(g, GR_LEAVES) || U32(g, GR_DEEP) - 1u > 8u) return -1;
    float l2 = dx * dx + dy * dy, m = (ahead - back) * 0.5f;
    if (!(l2 > 1e-8f) || !isfinite(l2) || !isfinite(x) || !isfinite(y) || cap <= 0) return -1;
    if (InterlockedCompareExchange(&g_soBusy, 1, 0)) return -1;
    float k = 1.f / sqrtf(l2);
    SoQ q = { .ux = dx * k, .uy = dy * k, .hl = (ahead + back) * 0.5f, .hw = half, .zmin = zmin, .kinds = kinds, .self = self, .out = out, .cap = cap };
    q.cx = x + q.ux * m; q.cy = y + q.uy * m;
    so_walk(&q, g, 0, 0, 0);
    InterlockedExchange(&g_soBusy, 0);
    return q.n;
}

/* where along the path (distance from (x, y) along the unit vector (ux, uy)) a box is within `half` of it; 0 = never */
static int solid_span(const SolidBox *b, float x, float y, float ux, float uy, float half, float *s0, float *s1)
{
    float X[8], Y[8], px[8], py[8]; int n = 4;
    static const float SX[4] = { 1, -1, -1, 1 }, SY[4] = { 1, 1, -1, -1 };
    for (int i = 0; i < 4; i++) {
        float wx = b->cx + SX[i] * b->hx * b->ux - SY[i] * b->hy * b->uy - x, wy = b->cy + SX[i] * b->hx * b->uy + SY[i] * b->hy * b->ux - y;
        X[i] = wx * ux + wy * uy; Y[i] = wy * ux - wx * uy;
    }
    for (int side = -1; side <= 1; side += 2) {                 /* cut by the two edges of the strip */
        int k = 0;
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n; float a = half - side * Y[i], c = half - side * Y[j];
            if (a >= 0) { px[k] = X[i]; py[k++] = Y[i]; }
            if ((a > 0 && c < 0) || (a < 0 && c > 0)) { float t = a / (a - c); px[k] = X[i] + (X[j] - X[i]) * t; py[k++] = Y[i] + (Y[j] - Y[i]) * t; }
        }
        if (!(n = k)) return 0;
        memcpy(X, px, sizeof X); memcpy(Y, py, sizeof Y);
    }
    *s0 = *s1 = X[0];
    for (int i = 1; i < n; i++) { if (X[i] < *s0) *s0 = X[i]; if (X[i] > *s1) *s1 = X[i]; }
    return 1;
}

/* how far a volume reaches along the direction n (any three rows of a pose), as a world coordinate along it */
static float so_reach(const uint8_t *vol, const float *n)
{
    const uint8_t *s = PTR(vol, VO_SHAPE); const float *m = &F32(vol, VO_MAT); void *vt = VT(s);
    float c = m[9] * n[0] + m[10] * n[1] + m[11] * n[2], a[3];
    for (int i = 0; i < 3; i++) a[i] = m[i * 3] * n[0] + m[i * 3 + 1] * n[1] + m[i * 3 + 2] * n[2];
    if (vt == g_so.box) return c + fabsf(a[0]) * F32(s, 0x58) + fabsf(a[1]) * F32(s, 0x5C) + fabsf(a[2]) * F32(s, 0x60);
    float k = sqrtf(m[6] * m[6] + m[7] * m[7] + m[8] * m[8]);
    if (vt == g_so.cyl) return c + fabsf(a[2]) * F32(s, 0x58) + F32(s, 0x5C) * sqrtf(k * k > a[2] * a[2] ? k * k - a[2] * a[2] : 0);
    if (vt == g_so.sph) return c + F32(s, 0x58) * k;
    float best = -1e30f;
    if (vt == g_so.poly) for (const float *p = (const float *)PTR(s, 0x78), *e = (const float *)PTR(s, 0x80); p && p + 3 <= e; p += 3) { float v = p[0] * a[0] + p[1] * a[1] + p[2] * a[2]; if (v > best) best = v; }
    return best > -1e29f ? c + best : -1e30f;
}
#ifdef FL_TEST
static float t_hull[4];                                         /* low, half length, half width, top; half length 0 = none */
#endif
/* a unit's hull in its own frame (pose m: rows forward, side, up, position): lowest point over the origin, half length, half width */
static int solid_hull(const uint8_t *e, const float *m, float *low, float *top, float *len, float *wid)
{
#ifdef FL_TEST
    if (t_hull[1] > 0) { *low = t_hull[0]; *top = t_hull[3]; *len = t_hull[1]; *wid = t_hull[2]; return 1; }
#endif
    if (!g_so.ok || !(U32(e, SE_KIND) & SE_SOLID)) return 0;
    uint8_t **v = (uint8_t **)PTR(e, SE_VOLS), **ve = (uint8_t **)PTR(e, SE_VOLS + 8);
    float o[3], d[6] = { 1e30f, 0, 0, 0, 0, -1e30f };
    if (!v || ve <= v || ve - v > 4096) return 0;
    for (int i = 0; i < 3; i++) o[i] = m[9] * m[i * 3] + m[10] * m[i * 3 + 1] + m[11] * m[i * 3 + 2];
    for (; v < ve; v++) {
        uint8_t *q = *v;
        if (!q || (U32(q, VO_STATE) & 0x20) || (U32(q, VO_CLASS) & (VC_BULLET | VC_HOLE)) != VC_BULLET || !PTR(q, VO_BONE) || !PTR(q, VO_SHAPE)) continue;
        g_so.fresh(q);
        for (int i = 0; i < 6; i++) {                           /* down, forward, back, side, side, up */
            static const int R[6] = { 2, 0, 0, 1, 1, 2 }; float sg = i == 0 || i == 2 || i == 4 ? -1.f : 1.f, n[3] = { sg * m[R[i] * 3], sg * m[R[i] * 3 + 1], sg * m[R[i] * 3 + 2] }, r = so_reach(q, n) - sg * o[R[i]];
            if (!isfinite(r) || r < -1e29f) continue;
            if (!i) { if (-r < d[0]) d[0] = -r; } else if (r > d[i]) d[i] = r;
        }
    }
    float l = d[1] > d[2] ? d[1] : d[2], w = d[3] > d[4] ? d[3] : d[4];
    if (d[0] > 1e29f || d[0] < -200.f || l > 1000.f || w > 1000.f) return 0;
    *low = d[0]; *top = d[5] > d[0] ? d[5] : d[0]; *len = l; *wid = w;
    return 1;
}

/* ------------------------------------------------------------------------------------ */
/* the flyer                                                                            */
/* ------------------------------------------------------------------------------------ */
#define CELL   16.f                                             /* the solid things along its course, in cells of 80 cm */
#define N_CELL 72
#define N_BACK 12                                               /* of them behind it */
#define N_SOON 9                                                /* where it will be, in steps of */
#define SOON_DT 0.25f                                           /* seconds */
typedef struct { float h, vz, hold; uint32_t tLand; } Lift;      /* a height, its speed, the level it follows and when the ground last asked for that */
enum { RESTS, ORDERED, BY_HAND };                               /* role: what moves it */
typedef struct Flyer {
    /* settings (g_opt): ini defaults, then the def's keywords. Floats only and first: settings_copy takes them as one block */
    float alt, minAlt, climb, sink, look, cruise, radius, smooth, sinkT, spread;
    float clear, tall, under;
    float gap;
    float bankMax, pitchMax, tilt, leanAt;
    float drift, coast, strafe, liftV, maxAlt, backKey;
    float wide;
    float slide, force, turnA, turnV, yawMax, lead, pivot;
    float fallT;
    float gunHold, standOff;
    /* what this object's slots held when it was made */
    DtorFn o_dtor; LoadFn o_load; NewFn o_new; CopyFn o_copy; FitFn o_fit; TickFn o_tick; MoveFn o_move;
    KindFn o_class; FlagFn o_awake, o_down, o_slope; CostFn o_cost; BuildFn o_build; RailFn o_rail; SpeedFn o_speed; RouteFn o_route; TellFn o_tell, o_hear; KeysFn o_keys; KeyFn o_key;
    /* what it is doing */
    int id, seat;                                               /* seat: one of the 16 flyers alive that write status lines */
    int init;                                                   /* it has a pose of its own */
    int adopted;                                                /* its first tick has taken over the pose the entity has */
    int away;                                                   /* somebody else has the entity: 1 the physics, 2 a carrier */
    int falling, landed;                                        /* fall tag or wreck; it is down: the engine's ground fit stands */
    int phys;                                                   /* down, and the physics laid it there */
    int turns;                                                  /* a turn on the spot runs */
    int rise;                                                   /* on its way up from below MinAltitude: no floor yet */
    int corr;                                                   /* the netcode moved it while it stood: that height is good enough */
    int inTick, settling, reloc, own, plain;                    /* inside the engine's tick | a placement of our tick | put there, not flown | a step of our own: lean from ax, ay | the engine's own step along a path */
    int warned;
    uint32_t tLast, tMove, tFall, tStatus, tLogFit;             /* tFall: when it was shot down, or last put somewhere */
    uint32_t nTick, engTick, mvTick;                            /* ticks; the last one in which the engine placed / moved it */
    uint32_t nFit, nQuery, nBack, nCorr, nStatus, nMove, nCoast, nCoastOrder, nStop;
    /* flight */
    float vTop;                                                 /* its speed on an order, units/s */
    float px, py, h, vz, yaw;                                   /* where the chassis put it, climb rate, heading shown */
    float ground, g0;                                           /* what it flies over; the ground under it */
    float hold;                                                 /* the level it eases to: up at once, down over SinkTime */
    uint32_t tLand, tStop;                                      /* when the ground asked for that level last | when the engine refused a step */
    float stopZ;                                                /* the highest ground round the hull there */
    float lift;                                                 /* this unit's share of AltitudeSpread */
    int shown;                                                  /* it stands in a picture (army page, unit library): a scene without terrain */
    float speed, yawRate, accel, bank, pitch, bankV, pitchV;    /* the last two: how fast it rolls and nods */
    int back;                                                   /* somebody else moves it, backwards */
    uint32_t noBack;                                            /* 0x80: its def has {disableBackward} */
    float raise;                                                /* so much higher (or lower) than it flies by itself a player has taken it: until its next order */
    Lift twin; float raise0, keyV; int keyWas;                        /* while such a key is held: see key_step() */
    float lost; int lostKey; uint32_t tLost;                    /* how far from its level an order (lostKey: a height set by key), a load or a blow has left it, and when: it is on its way back, see hold_height() */
    int updown, keyed; uint32_t tLeft; float side;              /* the key that is held: 1 up, -1 down | a player has used them since its last order | a player left it | how fast it is to go sideways, by key: + = to the side D turns it to, a positive angle in the engine's world */
    float wish[2]; int mirror;                                  /* where the keys send it in this tick, 0, 0: nowhere | flown backwards the engine turns it the other way, see tail_first() */
    float leanH, leanK;                                         /* the lean turns about a point leanH over the origin; by hand about the origin: 1..0 */
    float up[3];                                                /* the up row of the pose it was given last */
    float vx, vy, ax, ay;                                       /* own velocity over the ground, units/s, and its last change */
    float fallZ, fallL, nearG;                                  /* height the fall began at, and over the ground there; 0..1: the hull comes to lie as the ground does */
    /* ordered moves */
    void *mv;                                                   /* the move slot 67 is working on */
    const float *want;                                          /* where the MoveTo that runs now is to put it */
    int railHit, railOn, noseOn, looked;                        /* MoveTo came in this call | there is a path point to stay with | the nose has a heading of its own | this step's level is the one slot 67 found along the path */
    int rolls; float engV;                                      /* no order, no hand on it: the engine brakes it | the chassis' own speed before this tick, units/s */
    float rx, ry, rV, rd[2];                                    /* the path point, its speed and direction as slot 67 said last */
    float rA, rW, rEnd, rV0;                                    /* how fast that speed changes | and its direction | way left to the next stop | its speed in the flyer's last step */
    int leans; float push[2];                                   /* it knows its flight ahead | the push it gets when its lean has caught up, see lean_soon() */
    uint32_t tRail;                                             /* when that was */
    float land;                                                 /* the level there without the solid things */
    float psi, psiV, noseTo, headV;                             /* the nose: heading, turn rate, where it is to point | how much of that rate is the engine's heading that takes it along, see nose_home() */
    float headWas[2], headT; int headOk;                               /* turned on the spot for its gun: the engine's heading at the end of the last tick | what the engine's step of that turn has added since | there is one */
    float turn;                                                 /* how fast the heading one sees turned in the last step */
    float keepV;                                                /* the chassis' speed when slot 67 moved it last */
    float rh[2];                                                /* the path's heading where that step ended: the chassis has it a tick later */
    float brk;                                                  /* how hard it brakes, units/s^2 */
    /* things it climbs over */
    float hLow, hTop, hLen, hWid, hRad;                         /* the hull: its lowest and highest point over the origin, half length, half width, the circle round it */
    float soil[N_CELL];                                         /* likewise the ground, where it is so steep that its height over the middle of the course does not say enough */
    float top[N_CELL], cell, reach, run, sx, sy, seen;          /* highest top per cell of the course looked at last | length of a cell | hull along it | flown since | its direction | how far it was looked at */
    int nTop, nSoil, rescan;                                           /* cells with something in them | look again at once */
    float gain, dipBend;                                        /* how fast it gets faster, smoothed | see hull_dip() */
    uint32_t tScan, nScan; float scanS[2];                      /* lane() then */
    /* other flyers */
    int role, num;                                              /* RESTS, ORDERED, BY_HAND | the entity's number, the same on every machine */
    uint32_t tHand; float handV[2];                             /* flown by hand on another machine: moved last, then at */
    int led; float ledZ, askZ; uint32_t askTick;                /* that machine says how high | the height its message brought, for that tick */
    float still[2]; uint32_t tStill;                            /* a client: the server's one hangs there | since */
    float netZ, netV; uint32_t netTick; int netNear;                               /* a client: as high as the server's one hangs, for that tick */
    int held; float tugZ; uint32_t tTug;                        /* a client: it stands as high as the server has it | the netcode pulls one way, its own level the other: there, since then */
    const uint8_t *unit;                                        /* its entity, from its first tick */
    uint32_t tCorr, tShove, tBack, tAside; int shoved; float home[2];   /* the netcode moved it last | somebody who came by made it leave its place, last then | it flew back last | making room moved its spot last | that place */
    int owed;                                                   /* that place is the end of its order, and it did not get there yet: it had to go beside its path */
    float goal[2], pathEnd[2];                                  /* where its order leads | the same with the shift beside its path, as course_of() saw it last */
    int toPost; float post[2], postAt[2], given[2], givenBy[2]; uint32_t tGiven;     /* its path leads to its own place in the group | that place | the same inside the map | the last place a click gave it | that click | then, or under an order last */
    float aside[2], asideV[2], asideA[2];                       /* on an order: how far beside its path point it flies to pass others | how fast that changes | the push for it */
    float soon[N_SOON][2], soonR;                               /* where it will be | how far it gets in that time */
    /* its guns */
    uint8_t *gun; uint32_t tGun, tHas; int turned;              /* the one that has the hull | since when | when that one had a target last | 0: given to it just now, 1: the hull is on its way, 2: it got there */
    float cmdR;                                                 /* how near its brain is to bring it, as near_enough() left it */
    int halt, face, told, bend; uint8_t *halter; float holdTo;        /* it is to wait on its way: that gun has an enemy in reach, see stand_off() | the nose is on its way to him | a client: the server has said where the nose points | the gun | where the nose points as long as it waits */
    struct { const uint8_t *e; uint32_t id, ms, t; } at[4];     /* whom it has waited for, how long, asked last, see waited_for() */
    uint32_t tFoe, tShot, tDry, tHalt;                          /* somebody was in reach last | a gun shot last | it flew on last without having shot | it waited last */
    uint32_t recT, recW, recC; float recP[6];                         /* the flight record: when its last row was written, and with what */
    int stays; float slowT;                                     /* an aircraft shot down in its clip: it falls, whatever its tags say | the time in which it loses 63 % of its speed over the ground, 0: see fall_step() */
#ifdef FL_TEST
    int world;                                                  /* simulations with several machines in one process */
#endif
} Flyer;
typedef struct Block { void *magic; Flyer *self; void *col; void *slot[N_SLOTS]; Flyer f; } Block;
static const char g_magic[] = "GEM Flyer block";
static volatile LONG g_made, g_live, g_seats, n_logFit, n_logKw, n_logEvt, n_logNew, n_logBack, n_logStop, n_logArea;

/* the settings: one line each. ini key = def keyword */
typedef struct { const char *name; size_t off; float dflt, lo, hi, unit; } Opt;
#define O(m) offsetof(Flyer, m)
static const Opt g_opt[] = {
    { "Altitude",       O(alt),      60.f,    0, 4000.f, 1 },
    { "MinAltitude",    O(minAlt),   -1.f, -1.f, 4000.f, 1 },
    { "ClimbSpeed",     O(climb),   160.f,  1.f, 8000.f, 1 },
    { "SinkSpeed",      O(sink),    100.f,  1.f, 8000.f, 1 },
    { "LookAhead",      O(look),      4.f,    0,   10.f, 1 },
    { "CruiseClimb",    O(cruise),   60.f,  1.f, 8000.f, 1 },
    { "TerrainRadius",  O(radius),  200.f,    0, 2000.f, 1 },
    { "SmoothTime",     O(smooth),   0.8f, .02f,   10.f, 1 },
    { "SinkTime",       O(sinkT),     3.f, .02f,   20.f, 1 },
    { "AltitudeSpread", O(spread),      0,    0, 1000.f, 1 },
    { "Clearance",      O(clear),    25.f, -1.f, 1000.f, 1 },
    { "ClimbOver",      O(tall),   1100.f,    0, 8000.f, 1 },
    { "Underside",      O(under),    -1.f, -1.f, 4000.f, 1 },
    { "Spacing",        O(gap),      15.f, -1.f, 1000.f, 1 },
    { "Bank",           O(bankMax),  18.f, -60.f,  60.f, DEG },
    { "Pitch",          O(pitchMax),  8.f, -45.f,  45.f, DEG },
    { "TiltTime",       O(tilt),     0.4f, .02f,   10.f, 1 },
    { "LeanHeight",     O(leanAt),   -1.f, -1.f,  400.f, 1 },
    { "DriftTime",      O(drift),   0.25f,    0,    5.f, 1 },
    { "CoastTime",      O(coast),   0.12f,    0,    5.f, 1 },
    { "StrafeSpeed",    O(strafe),   -1.f, -1.f, 8000.f, 1 },
    { "LiftSpeed",      O(liftV),    -1.f, -1.f, 8000.f, 1 },
    { "MaxAltitude",    O(maxAlt),   -1.f, -1.f, 8000.f, 1 },
    { "BackKey",        O(backKey),   1.f,    0,    1.f, 1 },
    { "WideTurn",       O(wide),     -1.f, -1.f,  100.f, 20.f },
    { "SlideTime",      O(slide),    0.3f,    0,    5.f, 1 },
    { "FlightForce",    O(force),    -1.f, -1.f, 1e5f,   1 },
    { "TurnForce",      O(turnA),    -1.f, -1.f, 1e5f,   1 },
    { "CornerSpeed",    O(turnV),   100.f,    0, 8000.f, 1 },
    { "NoseRate",       O(yawMax),  180.f,  5.f, 3600.f, DEG },
    { "NoseLead",       O(lead),     0.4f,    0,    3.f, 1 },
    { "PivotCost",      O(pivot),    4.5f,    0,  100.f, 1 },
    { "FallTime",       O(fallT),       0,    0,   30.f, 1 },
    { "GunHold",        O(gunHold),   4.f,    0,   60.f, 1 },
    { "StandOff",       O(standOff),  1.f,    0,    1.f, 1 },
};
#undef O
#define N_OPT ((int)(sizeof g_opt / sizeof g_opt[0]))
#define SETTINGS_SIZE offsetof(Flyer, o_dtor)
static float g_ini[N_OPT];                                      /* the ini's values, before the unit factor */
static float *opt_at(Flyer *f, int i) { return (float *)((uint8_t *)f + g_opt[i].off); }

#define FLYER(ch)  (((Flyer **)VT(ch))[-2])

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float wrap_pi(float a) { a = fmodf(a, 6.2831853f); return a > 3.14159265f ? a - 6.2831853f : a < -3.14159265f ? a + 6.2831853f : a; }
static uint32_t sim_now(void) { return g_simClk ? *g_simClk : GetTickCount(); }
/* length of the engine's running quant, ms: the dword behind the clock */
static uint32_t quant_ms(void) { uint32_t q = g_simQ ? *g_simQ : 50; return q < 1 ? 1 : q > 100 ? 100 : q; }
/* time since a step, ms. Longer than two quants: it stood in between, this is the first step again */
static uint32_t step_ms(uint32_t now, uint32_t last) { uint32_t ms = now - last, q = quant_ms(); return ms > 2 * q ? q : ms; }

static Flyer *flyer_of(void *ch)
{
    if (!ch) return NULL;
    void **vt = VT(ch);
    if (!vt || vt == V_TRACK || in_image(vt)) return NULL;
    if (IsBadReadPtr(vt - 3, 3 * sizeof(void *))) return NULL;
    return vt[-3] == (void *)g_magic ? (Flyer *)vt[-2] : NULL;
}
static int is_flying(void *ch) { const Flyer *o = flyer_of(ch); return o && !o->landed; }     /* two flyers do not climb over each other: they would go up and down in turns */
static void settings_default(Flyer *f) { for (int i = 0; i < N_OPT; i++) *opt_at(f, i) = g_ini[i] * g_opt[i].unit; }
static void settings_copy(Flyer *f, const Flyer *s) { memcpy(f, s, SETTINGS_SIZE); }

static float own_alt(const Flyer *f) { float a = f->shown ? 0 : f->alt + f->lift; return a > 0 ? a : 0; }
static float altitude(const Flyer *f) { float a = own_alt(f) + f->raise; return a > 0 ? a : 0; }
/* what its air over crests and cliffs is a part of. Taken higher by hand it flies the same way that much higher, taken lower it has less */
static float low_alt(const Flyer *f) { return f->raise < 0 ? altitude(f) : own_alt(f); }
/* the height it is never under in flight: under MinAltitude, which crests are planned with. The spring comes to a crest a few units low; at the same height the last resort would kick it up there */
static float min_clear(const Flyer *f) { float a = low_alt(f); return f->minAlt >= 0 ? 0.6f * (f->minAlt < a ? f->minAlt : a) : 0.4f * a; }

/* FlightForce, TurnForce, WideTurn -1: what fits its speed. 400, 300 and 10 m are the drone's, at 187.5 units/s. A faster one gets more force, with
   the square of the speed: it stays as near to its path. A slower one turns less wide, by the same law: it costs no time */
static float speed_fit(const Flyer *f) { float k = f->vTop / 187.5f; return k * k; }
static float force_of(const Flyer *f) { float k = speed_fit(f); return f->force >= 0 ? f->force : 400.f * (k > 1.f ? k : 1.f); }
static float turn_of(const Flyer *f) { float k = speed_fit(f); return f->turnA >= 0 ? f->turnA : 300.f * (k > 1.f ? k : 1.f); }
/* by key: sideways at 0.6 of its top speed, up and down at half of ClimbSpeed; between MinAltitude, else a metre of air under its hull (its origin never under the ground), and MaxAltitude, else 10 m over Altitude */
static float strafe_of(const Flyer *f) { return f->strafe >= 0 ? f->strafe : 0.6f * f->vTop; }
static float lift_of(const Flyer *f) { return f->liftV >= 0 ? f->liftV : 0.5f * f->climb; }
static void raise_lim(const Flyer *f, float *lo, float *hi)
{
    float a = own_alt(f), least = f->minAlt >= 0 ? f->minAlt : clampf(20.f - f->hLow, 0, a), most = f->maxAlt >= 0 ? f->maxAlt : a + 200.f;
    *lo = least < a ? least - a : 0; *hi = most > a ? most - a : 0;
}
static void raise_by(Flyer *f, float d) { float lo, hi; raise_lim(f, &lo, &hi); f->raise = clampf(f->raise + d, lo, hi); }
static float wide_of(const Flyer *f) { float k = speed_fit(f); return f->wide >= 0 ? f->wide : 200.f * (k < 1.f ? k : 1.f); }

static void no_shift(Flyer *f) { f->aside[0] = f->aside[1] = f->asideV[0] = f->asideV[1] = f->asideA[0] = f->asideA[1] = 0; }
static void off_rail(Flyer *f) { f->railOn = f->noseOn = 0; f->keepV = 0; no_shift(f); }

/* rows: forward, side (= up x forward), up. Up leans to the inside of the turn and forward on acceleration. */
static void attitude(float *m, float dx, float dy, float bank, float pitch)
{
    float tb = tanf(bank), tp = tanf(pitch);
    float ux = -dy * tb + dx * tp, uy = dx * tb + dy * tp, uz = 1.f;
    float k = 1.f / sqrtf(ux * ux + uy * uy + uz * uz); ux *= k; uy *= k; uz *= k;
    float d = dx * ux + dy * uy;
    float fx = dx - d * ux, fy = dy - d * uy, fz = -d * uz;
    k = 1.f / sqrtf(fx * fx + fy * fy + fz * fz); fx *= k; fy *= k; fz *= k;
    m[0] = fx; m[1] = fy; m[2] = fz;
    m[3] = uy * fz - uz * fy; m[4] = uz * fx - ux * fz; m[5] = ux * fy - uy * fx;
    m[6] = ux; m[7] = uy; m[8] = uz;
}
/* the lean of a pose: the inverse of attitude(). u = its up row */
static void lean_of(const float *u, float dx, float dy, float *bank, float *pitch)
{
    if (u[2] > 0.2f) { *bank = atanf((dx * u[1] - dy * u[0]) / u[2]); *pitch = atanf((dx * u[0] + dy * u[1]) / u[2]); }
    else *bank = *pitch = 0;
}

/* the heading of a pose, its lean taken out: the forward row of a leaning unit points a few degrees beside it. m: rows of the pose */
static int heading_of(const float *m, float *d)
{
    float k = m[8] > 0.2f ? m[2] / m[8] : 0, x = m[0] - m[6] * k, y = m[1] - m[7] * k, l = sqrtf(x * x + y * y);
    if (!(l > 1e-3f) || !isfinite(l)) return 0;
    d[0] = x / l; d[1] = y / l; return 1;
}

/* critically damped, exact step: x goes to want, 63 % of the way after T, with a soft start and no overshoot */
static void ease(float *x, float *v, float want, float T, float dt)
{
    float w = 2.15f / T, e = *x - want, E = expf(-w * dt), c = (*v + w * e) * dt;
    *x = want + (e + c) * E; *v = (*v - w * c) * E;
}

/* TiltTime, but never quicker than four ticks. The engine moves the path point by speed x the level part of the hull's own forward row: a lean
   that answers within a tick or two slows its path, that leans it the other way, and so on: it shakes */
static float tilt_time(const Flyer *f)
{
    float q = quant_ms() * 0.004f;
    if (q < 0.1f) q = 0.1f;
    return f->tilt > q ? f->tilt : q;
}

/* The lean turns about the middle of the hull (LeanHeight over the entity's origin): the hull of a drone hangs 85 units over it and would be
   thrown 40 units sideways at the start and end of every turn. The flight is reckoned for the spot the upright unit has; the origin of the
   leaning one is off it by LeanHeight x (up - vertical). Shot down: fades out over the last of its way to the ground */
static float lean_h(const Flyer *f) { return f->landed ? 0 : f->leanK * f->leanH * (1.f - f->nearG); }
static void upright_at(float L, const uint8_t *ent, const float *u, float *p)
{
    memcpy(p, ent + ENT_POS, 12);
    if (L > 0 && isfinite(u[0]) && isfinite(u[1]) && isfinite(u[2])) { p[0] += L * u[0]; p[1] += L * u[1]; p[2] -= L * (1.f - u[2]); }
}
/* the lean it has: its own, as it was written last. The netcode turns a client's unit a little towards the server's lean and moves its origin
   at another pace: read from the matrix that would be a jerk of the hull. Far off (put somewhere): the matrix */
static const float *up_of(const Flyer *f, const uint8_t *ent)
{
    const float *u = &F32(ent, ENT_MAT + 0x18), a = u[0] - f->up[0], b = u[1] - f->up[1], c = u[2] - f->up[2];
    return a * a + b * b + c * c < 0.0225f ? f->up : u;
}
static void spot_of(const Flyer *f, const uint8_t *ent, float *p) { upright_at(lean_h(f), ent, up_of(f, ent), p); }
static void lean_shift(float L, float *out) { out[9] -= L * out[6]; out[10] -= L * out[7]; out[11] += L * (1.f - out[8]); }
/* flown by hand it leans about its origin: that is what the other machines are told. Half a second from one to the other; the pose stays, only its reading changes */
static void lean_ease(Flyer *f, const uint8_t *ent, int hand)
{
    const float *u = up_of(f, ent);
    float s = u[0] * u[0] + u[1] * u[1] < 1e-4f ? 1.f : quant_ms() * 0.002f, k = f->leanK + clampf((hand ? 0.f : 1.f) - f->leanK, -s, s), a[3], b[3];
    if (f->falling || f->landed || k == f->leanK) return;
    upright_at(f->leanK * f->leanH, ent, u, a); upright_at(k * f->leanH, ent, u, b);
    f->leanK = k; f->px += b[0] - a[0]; f->py += b[1] - a[1]; f->h += b[2] - a[2];
}

/* what it flies over at a spot: the terrain, over water the water surface */
static float surface_at(float x, float y, float fallback)
{
    void *scene = *g_scene; float p[3] = { x, y, 0 };
    if (!scene) return fallback;
    p[2] = f_ground(p); f_surface(scene, p);
    return isfinite(p[2]) ? p[2] : fallback;
}

/* the path of an ordered move: a ring of pieces (a line or an arc, where the next stop is, flags) and the move's cursor on it */
typedef struct { uint8_t **map; size_t cap, off, n; int32_t seg; float t; } Rail;
static int rail_open(void *mv, Rail *r)
{
    uint8_t *q = mv ? PTR(mv, MV_DEQ) : NULL;
    if (!q) return 0;
    r->map = (uint8_t **)PTR(q, 8); r->cap = *(size_t *)(q + 0x10); r->off = *(size_t *)(q + 0x18); r->n = *(size_t *)(q + 0x20);
    r->seg = (int32_t)U32(mv, MV_SEG); r->t = F32(mv, MV_T);
    return r->map && r->cap && r->n && r->n <= r->cap && r->seg >= 0 && (size_t)r->seg < r->n;
}
static uint8_t *rail_el(const Rail *r, size_t i) { return r->map[(r->off + i) & (r->cap - 1)]; }
static void seg_heading(uint8_t *g, float t, float *d) { float v[4] = { 1, 0, 0, 0 }; ((SegFn)VT(g)[5])(g, t, v); d[0] = v[0]; d[1] = v[1]; }
static float turn_between(const float *a, const float *b) { return atan2f(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1]); }
static void turned(const float *d, float a, float *out) { float c = cosf(a), s = sinf(a); out[0] = d[0] * c - d[1] * s; out[1] = d[1] * c + d[0] * s; }

/* the path's heading s units past the cursor, and the spot (p may be NULL); never past a stop. Returns how far it got */
static float rail_ahead(const Rail *r, float s, float *d, float *p)
{
    float t = r->t, want = s;
    for (size_t i = (size_t)r->seg; i < r->n; i++, t = 0) {
        uint8_t *e = rail_el(r, i), *g = PTR(e, EL_SEG);
        float len = F32(g, SG_LEN), left = (1.f - t) * len;
        if (s <= left || i + 1 == r->n || (U32(e, EL_FLAGS) & EL_END)) {
            t = len > 1e-3f ? t + s / len : 1.f;
            if (t > 1.f) t = 1.f;
            seg_heading(g, t, d);
            if (p) { float v[4] = { 0, 0, 0, 0 }; ((SegFn)VT(g)[6])(g, t, v); p[0] = v[0]; p[1] = v[1]; }
            return s <= left ? want : want - s + left;
        }
        s -= left;
    }
    return want;
}

/* ---- its course ahead --------------------------------------------------------------- */
/* An ordered flyer is tied to its path point by a critically damped spring: exact step, stable for any dt, no oscillation. T = SlideTime,
   longer far off: it comes in no faster than it can brake. Never harder than FlightForce: then only a part q of the spring's step is made,
   the rest is free flight. o: offset from the point, w: velocity seen from it */
static float spring_time(const Flyer *f, const float *o)
{
    float T = f->slide > 0.02f ? f->slide : 0.02f, F = force_of(f), t = F > 0 ? 0.65f * sqrtf(sqrtf(o[0] * o[0] + o[1] * o[1]) / F) : 0;
    return t > T ? t : T;
}
static void spring_step(const Flyer *f, float *o, float *w, float dt)
{
    float T = spring_time(f, o), q = 1.f, E = expf(-dt / T), F = force_of(f), g[4];
    for (int i = 0; i < 2; i++) { float c = w[i] + o[i] / T; g[i] = (o[i] + c * dt) * E - o[i] - w[i] * dt; g[i + 2] = (w[i] - c * dt / T) * E - w[i]; }      /* what the spring changes: way, speed */
    if (F > 0) {
        float a = 2.f * sqrtf(g[0] * g[0] + g[1] * g[1]) / (dt * dt), v = sqrtf(g[2] * g[2] + g[3] * g[3]) / dt;
        if (v > a) a = v;
        if (a > F) q = F / a;
    }
    for (int i = 0; i < 2; i++) { o[i] += w[i] * dt + q * g[i]; w[i] += q * g[i + 2]; }
}
/* one step of the flight behind a path point that is at p now and goes along d with the speed V (V0 in the step before). x, v: the flyer's spot,
   its velocity. The point's speed is followed, its change of direction only through the spring: that is the slide */
static void follow(const Flyer *f, const float *p, const float *d, float V, float V0, float brake, float dt, float *x, float *v)
{
    float w[2] = { v[0] - V * d[0], v[1] - V * d[1] }, o[2] = { x[0] - p[0] + V * d[0] * dt, x[1] - p[1] + V * d[1] * dt };     /* seen from the point | from where the point was */
    if (fabsf(V) < fabsf(V0)) {                                 /* it brakes: brake with it, so nothing overshoots the end */
        float lim = brake * dt, a = clampf(V - V0, -lim, lim) * clampf(2.f - sqrtf(o[0] * o[0] + o[1] * o[1]) / 40.f, 0, 1.f);        /* far off its point: that one waits for it */
        w[0] += a * d[0]; w[1] += a * d[1];
    }
    spring_step(f, o, w, dt);
    for (int i = 0; i < 2; i++) { x[i] = p[i] + o[i]; v[i] = V * d[i] + w[i]; }
}
/* how far beside its path it will be soon, going out of the way of others */
#ifndef LANE_T
#define LANE_T 0.7f
#endif
static float lane(const Flyer *f, int i) { return f->aside[i] + LANE_T * f->asideV[i]; }
/* along the path of its order while one is flown, else straight on */
typedef struct { float x, y, cx, cy, v, a, end, part, ox, oy, sx, sy; int onPath; Rail r; } Course;   /* v, a: speed and how fast it grows; end: how far it goes at most; part: how much of it is looked at for things; s: the path is flown that far beside it */
static Course course_of(Flyer *f, float x, float y, float cx, float cy, float v)
{
    Course c = { x, y, cx, cy, v, 0, 1e9f, 1.f, 0, 0, 0, 0, 0, { 0 } }; float d[2], p[2];
    if (f->mv && v > 5.f && rail_open(f->mv, &c.r)) {
        rail_ahead(&c.r, 0, d, p);
        c.sx = lane(f, 0); c.sy = lane(f, 1); c.ox = x - p[0] - c.sx; c.oy = y - p[1] - c.sy;
        c.onPath = c.ox * c.ox + c.oy * c.oy < 250000.f;        /* else no number, or a path that is not here */
        if (c.onPath) {
            c.a = clampf(f->gain, 0, 100.f);
            float left = rail_ahead(&c.r, 1e9f, d, p), ex = f->pathEnd[0] = p[0] + c.sx, ey = f->pathEnd[1] = p[1] + c.sy;
            if (left <= 20.f && (ex - x) * (ex - x) + (ey - y) * (ey - y) <= 400.f) { c.onPath = 0; c.v = c.a = c.end = 0; c.x = ex; c.y = ey; }     /* as good as there: what counts is what is in reach where it will hang */
        }
    } else if (f->railOn && !f->mv) {                           /* its order is over or was broken off: it glides to a spot and no further */
        float gx = f->rx - x, gy = f->ry - y, l = sqrtf(gx * gx + gy * gy);
        int cl = f_client && f_client(); c.end = l;
        if (l > (cl ? 25.f : 12.f)) { c.cx = gx / l; c.cy = gy / l; }
        else {                                                  /* the last bit, or back from a little too far: it stands, there. The wider box of one under way would find a tower beside it, for a moment */
            c.v = 0; c.x = f->rx; c.y = f->ry; gx = f->pathEnd[0] - f->rx; gy = f->pathEnd[1] - f->ry;
            if (cl && gx * gx + gy * gy <= 225.f) { c.x = f->pathEnd[0]; c.y = f->pathEnd[1]; }       /* a client goes to where the server's one is just now, a little past the end: that one comes back */
        }
    }
    return c;
}
/* how far it looks, and when it is d units ahead */
static float course_len(const Flyer *f, const Course *c) { float l = c->v > 5.f ? (c->v + 0.5f * c->a * f->look) * f->look : 0; return l < c->end ? l : c->end; }
static float course_time(const Course *c, float d) { return 2.f * d / (c->v + sqrtf(c->v * c->v + 2.f * c->a * d)); }
/* the spot s units ahead. Returns how far the course really goes (a path ends) */
static float course_at(const Flyer *f, const Course *c, float s, float *p)
{
    if (!c->onPath) { p[0] = c->x + c->cx * s; p[1] = c->y + c->cy * s; return s; }
    float d[2], got = rail_ahead(&c->r, s, d, p), T = spring_time(f, &c->ox), t = s / ((c->v > 20.f ? c->v : 20.f) * (T > 0.1f ? T : 0.1f)), k = (1.f + t) * expf(-t);
    p[0] += c->sx + c->ox * k; p[1] += c->sy + c->oy * k;                       /* its distance from the path point fades the way rail_fly() makes it fade */
    return got;
}

/* ---- things it climbs over ----------------------------------------------------------- */
#define SCAN_MS 300
#define REST_MS 400                    /* at rest */
#define SOIL_GAP 28.f                  /* samples of the ground under and before the hull are at most that far apart */
static int scan_due(const Flyer *f, const Course *c, uint32_t now)
{
    uint32_t age = now - f->tScan; float ax = lane(f, 0) - f->scanS[0], ay = lane(f, 1) - f->scanS[1];
    if (f->rescan || age >= SCAN_MS || (age >= 50 && ax * ax + ay * ay > 400.f)) return 1;
    if (!age || c->onPath || c->v <= 5.f) return 0;
    float far_ = c->part * course_len(f, c);                    /* turned by 10 degrees, or much faster. From a standstill at once: at the wall right in front of it one tick is a lot */
    return far_ > 3.f * f->seen || (age >= 50 && (c->cx * f->sx + c->cy * f->sy < 0.985f || far_ > 1.3f * f->seen));
}
/* the hull's half extent across and along its way while the nose is turned up to a from it */
static float hull_across(const Flyer *f, float a) { float l = f->hLen, w = f->hWid, s = sinf(a), c = cosf(a); return a >= 1.57f || c * l < s * w ? sqrtf(l * l + w * w) : l * s + w * c; }
static float hull_along(const Flyer *f, float a) { float l = f->hLen, w = f->hWid, s = sinf(a), c = cosf(a); return a >= 1.57f || c * w < s * l ? sqrtf(l * l + w * w) : l * c + w * s; }
/* how much lower than the level hull's underside the lean brings a corner of it: the lean it has, or that of the bends ahead (dipBend) */
static float dip_at(const Flyer *f, float bank, float pitch) { return (f->hLow - lean_h(f)) * (1.f - cosf(bank) * cosf(pitch)) + f->hWid * fabsf(sinf(bank)) + f->hLen * fabsf(sinf(pitch)); }
static float hull_dip(const Flyer *f) { float d = dip_at(f, f->bank, f->pitch); return d > f->dipBend ? d : f->dipBend; }

static SolidBox g_box[512];                                     /* for scan(), simulation thread */
#define N_BOX ((int)(sizeof g_box / sizeof g_box[0]))
/* ClimbOver: taller things (over their own ground) are not climbed: it flies through them, buildings cost the path finder nothing */
static int too_tall(const Flyer *f, const SolidBox *b, float low, float g0) { return b->whole - low > f->tall && b->whole - surface_at(b->cx, b->cy, g0) > f->tall; }
/* the highest top within R of a spot: what a hull there can touch, whichever way it turns. Further off than r only what is no higher than cap. 0 = no answer now */
static int tops_round(const Flyer *f, const uint8_t *ent, float x, float y, float R, float r, float cap, float zmin, float low, float g0, float *top)
{
    int m = solids_collect(ent, x, y, 1.f, 0, r + 15.f, r + 15.f, r + 15.f, zmin, SOLID_UNITS, g_box, N_BOX);
    *top = -1e9f;
    for (int k = 0; k < m; k++) {
        const SolidBox *b = &g_box[k];
        float qx = x - b->cx, qy = y - b->cy, ex = fabsf(qx * b->ux + qy * b->uy) - b->hx, ey = fabsf(qy * b->ux - qx * b->uy) - b->hy;
        if (ex < 0) ex = 0;
        if (ey < 0) ey = 0;
        ex = ex * ex + ey * ey;
        if (ex <= R * R && (ex <= r * r || (b->unit && b->top <= cap)) && b->top > *top && !too_tall(f, b, low, g0)) *top = b->top;
    }
    return m >= 0;
}
/* the air it keeps over ground it did not expect. What its underside must be over in a cell: a over the things, b over the ground there */
static float soil_air(const Flyer *f) { return clampf(min_clear(f) + f->hLow, 0, f->clear > 0 ? f->clear : 0); }
/* what the lean of the bends ahead (dip) may not ask the ground for: over that alone it flies at Altitude and leans less (flyer_step()). Else a wide one goes up before every bend */
static float soil_lean(const Flyer *f, float dip) { float most = altitude(f) + f->hLow - soil_air(f); return dip > most ? dip - fmaxf(most, 0) : 0; }
static float cell_top(const Flyer *f, int i, float a, float b) { float t = f->top[i] > -1e8f ? f->top[i] + a : -1e9f, s = f->soil[i] > -1e8f ? f->soil[i] + b : -1e9f; return t > s ? t : s; }
static void mark(float *top, float cell, float s0, float s1, float z)
{
    int a = (int)floorf(s0 / cell) + N_BACK, b = (int)floorf(s1 / cell) + N_BACK;
    for (int q = a < 0 ? 0 : a; q <= b && q < N_CELL; q++) if (z > top[q]) top[q] = z;
}
/* what stands along the course: the highest top per cell of it. At rest, and where the course ends: within the hull's turning circle.
   Simulation thread only: called from the chassis' tick and moves, never for a question about a spot */
static void scan(Flyer *f, const Course *c, const uint8_t *ent, float g0, uint32_t now)
{
    enum { N_PT = 33 };
    struct { float x, y, u[2], len, at, off; } st[N_PT];        /* the straight stretches of the course; off: the most the nose is turned from it there */
    float P[N_PT][2], S[N_PT], top[N_CELL], soil[N_CELL], ahead = c->part * course_len(f, c), low = g0, cell = CELL, circle = hull_across(f, 3.f) + 6.f, reach = circle, z;
    float bend = 0, tA = turn_of(f); int n = 1, ns = 0, ends = c->part == 1.f && ahead >= c->end;
    f->tScan = f->rescan && ent ? now - U16(ent, o_num) * 47u % 200u : now; f->rescan = 0;        /* a group ordered at once: the next looks not all in one tick */
    f->nScan++; f->scanS[0] = lane(f, 0); f->scanS[1] = lane(f, 1);
    if (f->clear < 0) { f->nTop = f->nSoil = 0; f->dipBend = 0; return; }
    for (int i = 0; i < N_CELL; i++) top[i] = soil[i] = -1e9f;
    if (ahead > 0) {
        float step = c->onPath ? ahead / (N_PT - 1) > 32.f ? ahead / (N_PT - 1) : 32.f : ahead;
        P[0][0] = c->x; P[0][1] = c->y; S[0] = 0;
        float v[2] = { f->vx, f->vy }, x[2] = { c->x - c->sx, c->y - c->sy }, was[2], way = c->onPath && U32(PTR(rail_el(&c->r, (size_t)c->r.seg), EL_SEG), SG_WAY) == 1 ? -1.f : 1.f; if (c->onPath) rail_ahead(&c->r, 0, was, NULL);       /* way: tail first, a path's heading is the nose's */
        for (float s = step; n < N_PT && s < ahead + 0.5f * step; s += step, n++) {
            if (c->onPath) {                                    /* the flight reckoned ahead: in a bend it swings out of its path, 25 units and more */
                float q = step / 4;
                for (int i = 3; i >= 0; i--) {
                    float d[2], p[2], at = s - i * q, a, V = sqrtf(c->v * c->v + 2.f * c->a * at); S[n] = rail_ahead(&c->r, at, d, p);
                    a = fabsf(turn_between(was, d)); if (a > 0.004f && tA > 0 && V * V > tA * q / a) V = sqrtf(tA * q / a);     /* slower into it, see rail_limit() */
                    if (V < 20.f) V = 20.f;
                    follow(f, p, d, way * V, way * V, 0, q / V, x, v); was[0] = d[0]; was[1] = d[1];
                    if (S[n] < at - 0.5f) { x[0] = p[0]; x[1] = p[1]; }      /* it comes to rest at the end */
                }
                P[n][0] = x[0] + c->sx; P[n][1] = x[1] + c->sy;
            } else S[n] = course_at(f, c, s, P[n]);
            z = surface_at(P[n][0], P[n][1], g0); if (z < low) low = z;
            if (S[n] < s - 0.5f) { n++; ends = 1; break; }
        }
        if (!c->onPath) for (int i = 1; i < 8; i++) { z = surface_at(c->x + c->cx * ahead * i / 8, c->y + c->cy * ahead * i / 8, g0); if (z < low) low = z; }
        for (int i = 0, j; i < n - 1; i = j) {
            float ux = c->cx, uy = c->cy, L = 0;
            for (j = i + 1; j < n; j++) {
                float x = P[j][0] - P[i][0], y = P[j][1] - P[i][1], l = sqrtf(x * x + y * y); int ok = 1;
                if (l < L) break;                               /* the path comes back */
                if (l < 1.f) { if (j + 1 < n) continue; break; }
                for (int k = i + 1; k < j && ok; k++) ok = fabsf(((P[k][0] - P[i][0]) * y - (P[k][1] - P[i][1]) * x) / l) < 5.f;
                if (!ok) break;
                ux = x / l; uy = y / l; L = l;
            }
            if (j > i + 1) j--;                                 /* the last point that still fits */
            if (L > 0) { st[ns].x = P[i][0]; st[ns].y = P[i][1]; st[ns].u[0] = ux; st[ns].u[1] = uy; st[ns].len = L; st[ns].at = S[i]; st[ns++].off = 0; }
        }
    }
    float zmin = low + min_clear(f) + f->hLow - f->clear;       /* lower things are cleared anyway */
    if (!ns) {                                                  /* at rest. What counted once does so until it is 12 units further off: a walker that sways there does not make it bob.
                                                                   It goes up only for what is really in reach of its hull: after a glide it stands a little beside the spot it reckoned with */
        if (!tops_round(f, ent, c->x, c->y, circle + (f->nTop && f->seen <= 0 ? 12.f : 0), circle - 3.f, f->hold + 20.f - f->clear + f->hLow, zmin, low, g0, &z) && f->nTop) return;       /* no answer: what it knew stays. It knew of nothing: the ground still counts */
        top[N_BACK] = z; ahead = 0;
    } else {
        float nose[2] = { cosf(f->yaw), sinf(f->yaw) }, dir[2] = { c->cx, c->cy }, a = fabsf(turn_between(nose, dir)), b = fabsf(turn_between(nose, st[0].u)), lo, hi;
        float swing = fabsf(f->hLow - lean_h(f)), more = 6.f + 8.f * clampf(c->v / 80.f, 0, 1.f) + swing * sinf(fabsf(f->bank));       /* leaning, the underside swings out */
        if (b > a) a = b;
        if (!c->onPath && f->role == BY_HAND && a > 1.5707963f) a = 3.1415927f - a;       /* tail first it is as wide as nose first */
        st[0].off = a; reach = hull_along(f, a) + 6.f;
        for (int k = 1; k < ns; k++) {                          /* in a bend it stands across, and leans */
            a = fabsf(turn_between(st[k - 1].u, st[k].u)); st[k].off = a;
            if (a > st[k - 1].off) st[k - 1].off = a;
            if (a > bend) bend = a;
        }
        if (ahead > CELL * (N_CELL - N_BACK - 4)) cell = ahead / (N_CELL - N_BACK - 4);
        for (int k = 0; k < ns; k++) {
            float half = hull_across(f, st[k].off) + more + (st[k].off > 5.f * DEG ? swing * (sinf(fabsf(f->bankMax)) - sinf(fabsf(f->bank))) : 0), back = k ? 0.3f * half : reach + cell, fore = st[k].len + (k + 1 == ns ? reach : 0.3f * half);
            int m = solids_collect(ent, st[k].x, st[k].y, st[k].u[0], st[k].u[1], back, fore, half, zmin, SOLID_UNITS, g_box, N_BOX);
            if (m < 0 && f->nTop) return;
            for (int i = 0; i < m; i++) {
                if (too_tall(f, &g_box[i], low, g0) || !solid_span(&g_box[i], st[k].x, st[k].y, st[k].u[0], st[k].u[1], half, &lo, &hi)) continue;
                mark(top, cell, st[k].at + (lo < -back ? -back : lo), st[k].at + (hi > fore ? fore : hi), g_box[i].top);
            }
        }
        if (ends && tops_round(f, ent, P[n - 1][0], P[n - 1][1], circle, circle - 3.f, 1e9f, zmin, low, g0, &z)) mark(top, cell, S[n - 1], S[n - 1], z);
    }
    float dry = low + min_clear(f) + f->hLow - soil_air(f);     /* the ground: only what is higher than it hangs over the lowest anyway */
    if (!ns || ends) for (float r = circle, X = ns ? P[n - 1][0] : c->x, Y = ns ? P[n - 1][1] : c->y, at = ns ? S[n - 1] : 0; r > 6.f; r -= SOIL_GAP) for (int i = 0, n8 = (int)clampf(r * 6.2831853f / SOIL_GAP, 8.f, 48.f); i < n8; i++) {
        float a = i * 6.2831853f / n8; z = surface_at(X + r * cosf(a), Y + r * sinf(a), g0); if (z > dry) mark(soil, cell, at, at, z);
    }
    for (int k = 0; k < ns; k++) {
        float half = hull_across(f, st[k].off), last = st[k].len + (k + 1 == ns ? reach : 0); int m = (int)clampf(ceilf(half / SOIL_GAP), 2.f, 10.f);
        for (float s = k ? 0 : -reach; s < last; s += cell) for (int j = -m; j <= m; j++) {
            float q = half * j / m; z = surface_at(st[k].x + st[k].u[0] * s - st[k].u[1] * q, st[k].y + st[k].u[1] * s + st[k].u[0] * q, g0); if (z > dry) mark(soil, cell, st[k].at + s, st[k].at + s, z);
        }
    }
    f->nTop = f->nSoil = 0; for (int i = 0; i < N_CELL; i++) { f->nTop += top[i] > -1e8f; f->nSoil += soil[i] > -1e8f; }
    memcpy(f->top, top, sizeof top); memcpy(f->soil, soil, sizeof soil);
    f->run = 0; f->reach = reach; f->cell = cell; f->sx = c->cx; f->sy = c->cy; f->seen = ahead;
    f->dipBend = bend > 5.f * DEG ? dip_at(f, f->bankMax, 0) : 0;
}
/* the height they ask for: up there, but for 5 %, when the hull arrives, with a climb of CruiseClimb if it was seen in time */
static float climb_need(const Flyer *f, const Course *c)
{
    float need = -1e30f, lag = 1.45f * f->smooth, dip = hull_dip(f), air = soil_air(f) - soil_lean(f, dip);
    if (f->nTop + f->nSoil) for (int i = 0; i < N_CELL; i++) {
        float s = (i - N_BACK) * f->cell - f->run, d = s - f->reach, top = cell_top(f, i, f->clear, air);
        if (top < -1e8f || s + f->cell < -f->reach || d > c->end) continue;                     /* nothing, behind the hull, or it stops before */
        if (d > 0 && c->v < 5.f) break;
        float t = d > 0 ? course_time(c, d) - lag : 0, z = top + dip - f->hLow - (t > 0 ? f->cruise * t : 0);
        if (z > need) need = z;
    }
    return need;
}
static float top_seen(const Flyer *f) { float t = 0; if (f->nTop) for (int i = 0; i < N_CELL; i++) if (f->top[i] > -1e8f && (t == 0 || f->top[i] > t)) t = f->top[i]; return t; }
/* the speed at which it is still over everything in time: what is missing in height takes its time to climb */
static float climb_speed(const Flyer *f)
{
    float lim = 1e9f, dip = hull_dip(f), a = f->clear > 6.f ? 0.5f * f->clear : f->clear - 3.f, b = soil_air(f); b = (b > 6.f ? 0.5f * b : b - 3.f) - soil_lean(f, dip);
    if (f->nTop + f->nSoil) for (int i = 0; i < N_CELL; i++) {
        float s = (i - N_BACK) * f->cell - f->run, d = s - f->reach, top = cell_top(f, i, a, b), up = top + dip - f->hLow - f->h;
        if (top < -1e8f || up <= 0 || (s <= 0 && (i != N_BACK || !f->mv || f->seen > 0))) continue;       /* a look round the spot where it will hang (seen 0) is all in the cell under it: that one counts till it is there. The height nears its level without ever getting there: less than Clearance will do */
        float v = d > 0 ? d / (0.5f * f->smooth + up / f->climb) : 0;
        if (v < lim) lim = v;
    }
    return lim > 1.2f ? lim : 1.2f;                             /* never 0, the order would not end; over the longest climb less than the 6 units it keeps off (scan(): reach) */
}

/* the level to fly at along the course. The highest of
   - cruise: the mean surface round the unit and along its course, ahead and behind, + Altitude
   - clearance: what lies ahead must be passable by MinAltitude with a climb of at most CruiseClimb units/s
   - the solid things along the course: Clearance between their tops and the hull
   At rest: Altitude over the mean surface within TerrainRadius, and over what stands under the hull. land: without the solid things */
#define LOOK_N   12                    /* samples along the course */
#define LOOK_GAP 40.f                  /* a rise may begin right behind the sample before; and half the unit's length */
#define CLR_PART 0.6f                  /* clearance over a crest without a MinAltitude, part of Altitude */
#define MEAN_CAP 60.f                  /* the mean lifts it at most this much over its own ground (beside a cliff) */
/* as high as it hangs at rest there: over the mean of the ground round it, never under the full height over the spot itself */
static float rest_level(const Flyer *f, float x, float y, float g0)
{
    static const float C[6] = { 1.f, 0.5f, -0.5f, -1.f, -0.5f, 0.5f }, Q[6] = { 0.f, 0.8660254f, 0.8660254f, 0.f, -0.8660254f, -0.8660254f };
    float g = surface_at(x, y, g0), sum = g, R = f->radius, alt = altitude(f), base = low_alt(f), cap = base > MEAN_CAP ? base : MEAN_CAP, over;
    if (R > 0) for (int i = 0; i < 6; i++) sum += surface_at(x + C[i] * R, y + Q[i] * R, g0) + surface_at(x + Q[i] * R * 0.5f, y + C[i] * R * 0.5f, g0);
    over = R > 0 ? sum / 13.f - g : 0;
    return g + (over > 0 ? cap * tanhf(over / cap) : 0) + alt;
}
/* the level without the solid things, for whatever height a player has it at. even: over the mean ground and at the end of its way, goes along with raise whole. need: the crest ahead, passed crest_alt() over it
   in full flight (k = 1), Altitude when it hangs. must: ground that was in its way and that it had not seen. things: what the solid things ask for */
typedef struct { float land, even, need, k, must, raise, things; } Level;
static float crest_alt(const Flyer *f, float raise)
{
    float own = own_alt(f), a = own + raise > 0 ? own + raise : 0, base = raise < 0 ? a : own;
    return (f->minAlt >= 0 ? (f->minAlt < base ? f->minAlt : base) : CLR_PART * base) + (a - base);
}
static float land_at(const Flyer *f, const Level *l, float raise)
{
    float a = own_alt(f) + raise > 0 ? own_alt(f) + raise : 0;
    return fmaxf(fmaxf(l->need + a + (crest_alt(f, raise) - a) * l->k, l->even + (raise - l->raise)), l->must);
}
static float flight_level(const Flyer *f, const Course *c, float g0, Level *l)
{
    static const float C[6] = { 1.f, 0.5f, -0.5f, -1.f, -0.5f, 0.5f }, Q[6] = { 0.f, 0.8660254f, 0.8660254f, 0.f, -0.8660254f, -0.8660254f };
    if (c->v == 0) g0 = surface_at(c->x, c->y, g0);             /* the ground where it will hang, not where it is */
    float x = c->x, y = c->y, v = c->v, k = clampf(v / 80.f, 0, 1.f), R = f->radius, lag = 0.93f * f->smooth + 0.1f, sum = g0, w = 1, need = g0, alt = altitude(f), ahead = course_len(f, c);
    float base = low_alt(f), was[2] = { x, y };
    if (R > 0) for (int i = 0; i < 6; i++) {
        sum += surface_at(x + C[i] * R, y + Q[i] * R, g0) + surface_at(x + Q[i] * R * 0.5f, y + C[i] * R * 0.5f, g0);  /* the inner ring turned 30 degrees */
        w += 2;
    }
    if (v > 5.f && f->look > 0) for (int j = 1; j <= LOOK_N; j++) {
        float d = ahead * j / LOOK_N, g = ahead * (j - 1) / LOOK_N - LOOK_GAP, t = g > 0 ? course_time(c, g) - lag : 0, off = t > 0 ? f->cruise * t : 0, p[2];
        course_at(f, c, d, p);
        float z = surface_at(p[0], p[1], g0);
        if (z - off > need) need = z - off;
        if (R > 0) { sum += k * z; w += k; }
        if (j & 1) { was[0] = p[0]; was[1] = p[1]; continue; }
        if (R > 0) { sum += 2 * k * surface_at(x - c->cx * d, y - c->cy * d, g0); w += 2 * k; }
        float q = 0.2f * d, ux = p[0] - was[0], uy = p[1] - was[1], l = sqrtf(ux * ux + uy * uy);         /* beside the course: a turn, a slide, the unit's width */
        if (c->onPath && q > 40.f) q = 40.f;
        if (l > 1.f) { ux /= l; uy /= l; } else { ux = c->cx; uy = c->cy; }
        z = surface_at(p[0] - uy * q, p[1] + ux * q, g0); if (z - off > need) need = z - off;
        z = surface_at(p[0] + uy * q, p[1] - ux * q, g0); if (z - off > need) need = z - off;
    }
    float over = sum / w - g0, cap = base > MEAN_CAP ? base : MEAN_CAP;
    if (over > 0) over = cap * tanhf(over / cap);
    float z = climb_need(f, c); l->even = g0 + over + alt; l->need = need; l->k = k; l->must = -1e30f; l->raise = f->raise;
    if (v > 5.f && f->look > 0 && k > 0) {                      /* the end of its way is in sight: up there when it arrives, not after it has stopped */
        float p[2], got = course_at(f, c, ahead, p), B = f->brk > 20.f ? f->brk : 20.f, s = v * v / (2.f * B), T;
        if (got < ahead - 1.f || c->end <= ahead) {
            T = (got > s ? (got - s) / v + v / B : (v - sqrtf(fmaxf(0.f, v * v - 2.f * B * got))) / B) - lag;
            float e = rest_level(f, p[0], p[1], g0) - (T > 0 ? f->cruise * T : 0); if (e > l->even) l->even = e;
        }
    }
    l->land = land_at(f, l, f->raise); l->things = z;
    return z > l->land ? z : l->land;
}

/* the hull, from the unit's own volumes: how far its lowest point is over the origin (Underside), half length and width */
static void hull_measure(Flyer *f, const uint8_t *ent)
{
    float low = 0, top = 0, len = 30.f, wid = 30.f;
    int got = solid_hull(ent, &F32(ent, ENT_MAT), &low, &top, &len, &wid);
    f->hLow = f->under >= 0 ? f->under : low; f->hTop = top; f->hLen = len; f->hWid = wid; f->hRad = sqrtf(len * len + wid * wid);
    f->leanH = f->leanAt >= 0 ? f->leanAt : clampf(0.5f * (low + top), 0, 400.f);
    LOG_N(n_logNew, 40, "flyer #%d hull: underside %.0f over its origin%s, half length %.0f, half width %.0f, leans about a point %.0f over it%s", f->id, f->hLow, got ? f->under >= 0 ? " (def)" : "" : " (no volumes to measure)", len, wid, f->leanH, f->leanAt >= 0 ? " (def)" : "");
}

/* it is on the ground: from here on the engine's ground fit stands */
static void touch_down(Flyer *f, float x, float y, float g0, float yaw, uint32_t now)
{
    f->h = f->ground = f->g0 = g0; f->px = x; f->py = y; f->yaw = yaw; f->tLast = now;
    f->vz = f->vx = f->vy = f->speed = 0; f->landed = 1;
}
/* the level it eases to: its own, or in multiplayer where the server's one hangs, see net_level() */
static float level_now(Flyer *f, float own)
{
    if (f->held) return f->hold = f->h;
    if (!f->nTick || f->netTick != f->nTick) return own;
    if (!f->netNear) return f->netZ > own ? f->netZ : own;
    if (f->netV < -5e-3f ? own < f->netZ : f->netV > 5e-3f && own > f->netZ) return own;      /* both on their way to the same level: not after what the message said */
    return f->hold = f->netZ;
}

/* the log says once per scene what the engine has as its ground: the army page has no map */
static void scene_note(void)
{
    static const uint8_t *seen; static int said;
    const uint8_t *s = *g_scene, *land = s ? PTR(s, SC_LAND) : NULL;
    if (!s || (said && land == seen) || said >= 40) return;
    seen = land; said++;
    uint8_t **a = land ? *(uint8_t ***)(land + 0x58) : NULL, **b = land ? *(uint8_t ***)(land + 0x60) : NULL; const uint8_t *top = a && b > a ? *a : NULL;
    logf_("scene: %s, %d layer(s), the first %u x %u squares of %u units, corner at (%.0f, %.0f)", land ? "a terrain" : "no terrain", a ? (int)(b - a) : 0,
          top ? U32(top, 0x18) : 0, top ? U32(top, 0x1C) : 0, top ? U32(top, 0) : 0, land ? -F32(land, 0x34) : 0.f, land ? -F32(land, 0x38) : 0.f);
}

/* the level goes up at once and comes down over SinkTime (half of it at rest): it does not dive behind every hill. But what nothing asks for any more is not climbed to. The ground gets a while: a crest seen
   by one look-ahead sample has to be known still when the next one meets it */
static void lift_hold(const Flyer *f, Lift *a, float land, float lvl, float dt, uint32_t now)
{
    float rel = f->sinkT * (0.5f + 0.5f * clampf(f->speed / 80.f, 0, 1.f)), up = lvl > a->h ? lvl : a->h;
    if (land >= a->hold) a->tLand = now; else if (lvl >= a->hold) a->tLand = now - 10000;
    a->hold = lvl >= a->hold ? lvl : lvl + (a->hold - lvl) * expf(-dt / rel);
    if (a->hold > up && (float)(now - a->tLand) > 50.f + 100.f * f->look) a->hold = up + (a->hold - up) * expf(-dt / 0.15f);
}
/* critically damped spring to it: no kink in the height. SmoothTime = 63 % of a step */
static void lift_step(const Flyer *f, Lift *a, float aim, float w, float dt)
{
    float e0 = a->h - aim, ex = expf(-w * dt), c = (a->vz + w * e0) * dt, h0 = a->h;
    float nv = (a->vz - w * c) * ex, lim = clampf(nv, -f->sink, f->climb), most = a->vz + 2.f * (f->climb > f->sink ? f->climb : f->sink) / f->smooth * dt;
    if (lim > most) lim = most;                                 /* a climb begins softly, no lift that jumps off */
    a->h = lim == nv ? clampf(aim + (e0 + c) * ex, h0 - f->sink * dt, h0 + f->climb * dt) : h0 + lim * dt;
    a->vz = lim;
}
/* The step with a key for up or down held. A twin flies along that nobody holds a key for, from where the hull was when it went down: it trails its level in a climb and in a descent, hangs over a house, comes down
   behind a crest. The key moves the hull away from that one, at LiftSpeed (the spring runs ahead by as much as gives that in steps of dt), and raise is how far from it the hull comes to rest once the key is let go
   (h + vz / w): the same for a tap everywhere, no overshoot, nothing comes back. Down no lower than the lowest a player may have it: over a crest ahead, too. Up over a house it answers at once: what it has climbed
   for that counts. The speed the last press has left (keyV, it dies away with the spring) is the key's, not the twin's: many taps are no faster than one held */
static void key_step(Flyer *f, Lift *a, const Level *l, float w, float dt, uint32_t now)
{
    Lift *b = &f->twin; float lo, hi; raise_lim(f, &lo, &hi);
    if (f->keyWas != f->updown) { *b = *a; b->h += f->keyV / w; b->vz -= f->keyV; f->raise0 = f->raise; }
    float x = w * dt, ahead = lift_of(f) / w * (expf(x) - 1.f + x) / x, own = land_at(f, l, f->raise0), things = l->things;
    lift_hold(f, b, own, fmaxf(own, things), dt, now);
    float aim = b->hold + (a->h - b->h) + (f->updown > 0 ? ahead : -ahead);
    aim = f->updown > 0 ? fmaxf(fminf(aim, land_at(f, l, hi)), b->hold) : fmaxf(fmaxf(aim, land_at(f, l, lo)), things);
    lift_step(f, b, b->hold, w, dt); lift_step(f, a, aim, w, dt);
    float d = (a->h - b->h) + (a->vz - b->vz) / w, r = f->raise0 + d;
    x = fminf(things, b->h + b->vz / w) - own; r = f->updown > 0 ? fmaxf(f->raise, x > 0 ? r + x : r) : fminf(f->raise, r);
    f->raise = clampf(r, lo, hi); a->hold = fmaxf(fmaxf(land_at(f, l, f->raise), things), b->hold + d); a->tLand = b->tLand; f->keyV = a->vz - b->vz;
}
/* one real placement at (x, y), ground g0 under it. 0 = it is down: the engine's ground fit stands. */
static int flyer_step(Flyer *f, const uint8_t *ent, float x, float y, float g0, float dx, float dy)
{
    uint32_t now = sim_now(); f->shown = *g_scene && !PTR(*g_scene, SC_LAND);
    float yaw = atan2f(dy, dx), dt = 0, mx = x - f->px, my = y - f->py, dist = 0, alt = altitude(f); Level lv = { 0, -1e30f, -1e30f, 0, -1e30f, 0, -1e30f };
    int fresh = !f->init;
    if (!f->settling) { f->engTick = f->nTick; f->corr = f->held = 0; }
    if (!f->falling) g0 = surface_at(x, y, g0);                 /* the terrain or the water. Not the fit's height: that is where the contact points of its hull would let it stand, another one for every heading */
    float G = g0;
    if (!fresh) {
        dist = sqrtf(mx * mx + my * my);
        if (now != f->tLast && !f->reloc) {                     /* reloc: put somewhere by the engine, not flown there */
            dt = step_ms(now, f->tLast) * 0.001f;
            if (dist > 2000.f * dt + 100.f || (dist > 100.f && now - f->tLast > 2000)) fresh = 1;
        }
    }
    f->run += dist;
    int led = f->led && !f->falling && !fresh;
    if (led) { G = f->ledZ - alt; f->nStop = 0; }
    else if (!f->falling && (fresh || dt > 0)) {
        if (f->looked == 1 && !fresh) { G = f->ground; lv.land = lv.even = f->land; lv.raise = f->raise; lv.things = G + alt; }     /* on an order: rail_note() has looked along the path */
        else {
            float cx = dx, cy = dy, v2 = f->vx * f->vx + f->vy * f->vy, v = fresh ? 0 : f->speed;    /* along the real course when it slides */
            if (v2 > 100.f) { float k = 1.f / sqrtf(v2); cx = f->vx * k; cy = f->vy * k; }
            else if (f->own && (f->wish[0] != 0 || f->wish[1] != 0)) { cx = f->wish[0]; cy = f->wish[1]; }        /* by hand, slow: to where the keys send it. Along its nose it would forget the wall behind or beside it as soon as that has slowed it down */
            else if (!fresh && !f->own && dist > 10.f * dt) { cx = mx / dist; cy = my / dist; }      /* moved by somebody else: flown by hand on another machine */
            /* flown by hand and held back by what is ahead: it looks and climbs as if it was on its way already. Otherwise only as far as it gets when it slows
               down, and for things not all the way while it gets going: a tap on the key does not make it hop up the next house. The speed tells
               that on every machine alike */
            int held = !fresh && f->role == BY_HAND && v > 0.6f * climb_speed(f);
            if ((held || (!fresh && f->railOn)) && v < 60.f) v = 60.f;       /* railOn: to the spot where it will hang, and no further */
            Course c = course_of(f, x, y, cx, cy, v);
            if (!held && !f->railOn) {
                if (f->own && f->rolls) {                       /* its order was broken off: as far as the brake, and its own lag behind that, let it roll */
                    float B = fmaxf(f->brk, 20.f), V = fmaxf(0, f->engV - B * dt), s = V * V / (2.f * B) + v * f->coast; if (s < c.end) c.end = s;
                }
                if (f->gain < -5.f) { float s = v * v / (-2.f * f->gain); if (s < c.end) c.end = s; }
                else if (f->gain > 5.f && v < 60.f) c.part = v / 60.f;
                if (f->role != BY_HAND && c.end <= 20.f && c.v > 0) { c.x = x + c.cx * c.end; c.y = y + c.cy * c.end; c.v = c.a = c.end = 0; }      /* the last bit: see course_of() */
            }
            if (f->adopted && (fresh || scan_due(f, &c, now))) scan(f, &c, ent, g0, now);
            G = flight_level(f, &c, g0, &lv) - alt;
            if (f->looked && !fresh && f->ground < G) { G = f->ground; lv.land = f->land; }        /* between two orders: a look straight on may find what its path did not lead to */
        }
        if (f->nStop && now - f->tStop < 1000 && f->stopZ + min_clear(f) - alt > G) { G = f->stopZ + min_clear(f) - alt; lv.land = lv.must = G + alt; }
    }
    if (fresh) {
        f->vz = f->speed = f->yawRate = f->accel = f->gain = f->bank = f->pitch = f->bankV = f->pitchV = 0;
        f->init = 1; f->rise = f->back = f->shoved = f->keyWas = 0; f->keyV = f->lost = 0;
        if (!f->own) { f->vx = f->vy = f->ax = f->ay = 0; off_rail(f); }
        if (f->falling) {
            touch_down(f, x, y, g0, yaw, now);
            LOG_N(n_logEvt, 200, "flyer #%d starts on the ground at (%.0f, %.0f, %.0f): it is shot down or a wreck", f->id, x, y, g0);
            return 0;
        }
        f->h = f->hold = G + alt;
    } else if (dt <= 0) {
        if (led) f->h = f->hold = f->ledZ; else G = f->ground;
        if (!led && !f->falling && !f->own && !(f->nMove && f->nTick - f->mvTick <= 1)) {      /* moved with the clock standing still (editor), or put somewhere: keep the height over the ground. A second step in one tick: keep the height */
            f->h += g0 - f->g0; f->hold += g0 - f->g0; G += g0 - f->g0; f->keyWas = 0; f->keyV = 0;
        }
    } else {
        float fwd, lat;                                         /* acceleration along and across the heading, units/s^2 */
        if (f->own) {
            fwd = f->ax * dx + f->ay * dy; lat = f->ay * dx - f->ax * dy; f->back = 0;
            float was = f->speed; f->speed = sqrtf(f->vx * f->vx + f->vy * f->vy); f->accel = fwd;
            f->gain += ((f->speed - was) / dt - f->gain) * (1.f - expf(-dt / 0.3f)); f->yawRate = f->speed > 5.f ? (f->role == BY_HAND ? (f->vx * f->ay - f->vy * f->ax) / f->speed : lat) / f->speed : 0;
            if (f->looked && f->leans) { fwd = f->push[0] * dx + f->push[1] * dy; lat = f->push[1] * dx - f->push[0] * dy; }
        } else {                                                /* moved by somebody else: read it off the placements */
            float aS = 1.f - expf(-dt / 0.2f), sp0 = f->speed;
            if (dist > 2.f * dt) f->back = mx * dx + my * dy < 0;       /* on the spot the way it came still counts: rounding has no direction */
            float way = f->back ? -1.f : 1.f;
            f->speed += (dist / dt - f->speed) * aS;
            f->accel += ((f->speed - sp0) / dt - f->accel) * aS; f->gain = f->accel;
            f->yawRate += (wrap_pi(yaw - f->yaw) / dt - f->yawRate) * (1.f - expf(-dt / 0.06f));
            fwd = way * f->accel; lat = way * f->speed * f->yawRate;
        }
        float bm = fabsf(f->bankMax), pm = fabsf(f->pitchMax);
        float tb = clampf(atanf(lat / GRAV), -bm, bm), tp = clampf(atanf(fwd / GRAV), -pm, pm);
        if (f->bankMax < 0) tb = -tb;
        if (f->pitchMax < 0) tp = -tp;
        if (f->falling) tb = tp = 0;
        else {                                                  /* a wide hull leans no further than the air under it allows */
            float under = g0; if (f->nTop + f->nSoil) for (int i = 0; i < N_CELL; i++) { float s = (i - N_BACK) * f->cell - f->run, z = cell_top(f, i, 0, 0); if (z > under && s + f->cell > -f->reach && s < f->reach) under = z; }
            float air = f->h + f->hLow - under - 3.f, dip = dip_at(f, tb, tp); if (dip > air) { air = air > 0 ? air / dip : 0; tb *= air; tp *= air; }
        }
        float tt = tilt_time(f); ease(&f->bank, &f->bankV, tb, tt, dt); ease(&f->pitch, &f->pitchV, tp, tt, dt);
        if (f->falling) {
            float z = f->h;
            if (f->fallT > 0) {                                 /* down in exactly FallTime, accelerating: in step with a crash clip */
                float k = (now - f->tFall) * 0.001f / f->fallT;
                f->h = k >= 1.f ? g0 : g0 + (f->fallZ - g0) * (1.f - k * k);
                f->vz = (f->h - z) / dt;
            } else { f->vz -= GRAV * dt; f->h += f->vz * dt; }
            if (f->h <= g0) {
                touch_down(f, x, y, g0, yaw, now);
                LOG_N(n_logEvt, 200, "flyer #%d is down at (%.0f, %.0f, %.0f)", f->id, x, y, g0);
                return 0;
            }
            float u = 1.f - clampf((f->h - g0) / (f->fallL < 20.f ? f->fallL : f->fallL > 57.f ? 0.35f * f->fallL : 20.f), 0, 1.f);      /* the last third */
            f->nearG += clampf(u * u * (3.f - 2.f * u) - f->nearG, -20.f * dt, 20.f * dt);
        } else if (led) {
            f->vz += (clampf((f->ledZ - f->h) / dt, -f->sink, f->climb) - f->vz) * (1.f - expf(-dt / 0.15f)); f->h = f->hold = f->ledZ; f->rise = 0;
        } else {
            float lvl = level_now(f, G + alt), w = 2.15f / f->smooth; Lift me = { f->h, f->vz, f->hold, f->tLand };
            if (f->updown) { key_step(f, &me, &lv, w, dt, now); G = fmaxf(land_at(f, &lv, f->raise), lv.things) - altitude(f); }
            else { lift_hold(f, &me, lv.land, lvl, dt, now); lift_step(f, &me, me.hold, w, dt); f->keyV *= expf(-w * dt); }
            f->keyWas = f->updown; f->h = me.h; f->vz = me.vz; f->hold = me.hold; f->tLand = me.tLand;
            float mn = g0 + min_clear(f);
            if (f->h >= mn) f->rise = 0;
            else if (!f->rise || now - f->tFall > 3000) {       /* last resort; not in one tick: four times the climb speed at most */
                float up = 4.f * f->climb * dt, miss = mn - f->h;
                if (miss < up) up = miss;
                f->h += up; f->twin.h += up;
                float r = up / dt < f->climb ? up / dt : f->climb;
                if (f->vz < r) { f->twin.vz += r - f->vz; f->vz = r; }
            }
        }
    }
    f->turn = fresh ? 0 : dt > 0 ? wrap_pi(yaw - f->yaw) / dt : f->turn;
    f->px = x; f->py = y; f->ground = G; f->g0 = g0; f->yaw = yaw; f->tLast = now;
    if (cfg_log && (fresh || f->nFit <= 3 || now - f->tLogFit >= 250)) {       /* four a second: a flight of a minute fits in the log */
        float slip = (f->vx * f->vx + f->vy * f->vy) > 1.f ? atan2f(dx * f->vy - dy * f->vx, dx * f->vx + dy * f->vy) : 0;
        f->tLogFit = now; if (fresh) scene_note();
        LOG_N(n_logFit, cfg_logfits, "fit #%d t=%u dt=%.3f pos=(%.0f, %.0f) ground=%.1f (flies over %.1f) height=%.1f (+%.1f) speed=%.0f turn=%.0f deg/s bank=%.1f pitch=%.1f | own velocity (%.0f, %.0f) slip %.0f deg%s%s",
              f->id, now, dt, x, y, g0, G, f->h, f->h - g0, f->speed, f->yawRate / DEG, f->bank / DEG, f->pitch / DEG, f->vx, f->vy, slip / DEG, fresh ? " SNAP" : "", f->falling ? " FALLING" : "");
    }
    return 1;
}

static void facing(void *ch, const float *dir, float *dx, float *dy)
{
    if (dir) {
        float l2 = dir[0] * dir[0] + dir[1] * dir[1];
        if (l2 > 1e-5f) { float k = 1.f / sqrtf(l2); *dx = dir[0] * k; *dy = dir[1] * k; } else { *dx = 1; *dy = 0; }
    } else { *dx = F32(ch, CH_DIR); *dy = F32(ch, CH_DIR + 4); }
}

/* ---- what the entity says ---------------------------------------------------------- */
static int has_name(const uint8_t *b, const uint8_t *e, const char *tag)
{
    if (!b || e < b || (size_t)(e - b) > 4096 * NAME_SIZE || (size_t)(e - b) % NAME_SIZE) return 0;
    size_t n = strlen(tag);
    for (const uint8_t *t = b; t < e; t += NAME_SIZE) {
        const MsString *m = (const MsString *)(t + NAME_STR);
        const char *s = ms_text(m, 120);
        if (s && m->size == n && !memcmp(s, tag, n)) return 1;
    }
    return 0;
}
static int ent_tagged(const uint8_t *ent, const char *tag)
{
    if (!g_okTags || !ent || !tag[0]) return 0;
    const uint8_t *c = ent + o_tags;
    return PTR(c, TC_SELF_A) == c && PTR(c, TC_SELF_B) == c && has_name(PTR(c, TC_VEC_BEG), PTR(c, TC_VEC_END), tag);
}
static int ent_falls(const uint8_t *ent)
{
    for (int i = 0; i < cfg_nFall; i++) if (ent_tagged(ent, cfg_fallTag[i])) return 1;
    return 0;
}
/* the skeleton it wears, "<name>_xx" once set_skeleton made it a wreck. Saved and loaded with the entity; the tags are not (conquest map) */
static int ent_wreck(const uint8_t *ent)
{
    if (!o_skel) return 0;
    const MsString *m = (const MsString *)(ent + o_skel);
    const char *s = ms_text(m, 200);
    return s && m->size > 3 && !memcmp(s + m->size - 3, "_xx", 3);
}

/* where the unit stands. The engine asks this slot for a pose: out = the entity's own matrix is a real placement, anything else a question */
/* the engine's ground fit. For a unit with the prop airborne or helicopter it keeps the height it is handed (0x8769E0..0x876B04), and it is
   handed 0: give it the ground's */
static void *ground_fit(Flyer *f, void *ch, float *out, const float *pos, const float *dir)
{
    const uint8_t *ent = PTR(ch, CH_ENT); float q[3];
    if (!ent || !f_ground) return f->o_fit(ch, out, pos, dir);
    q[0] = pos ? pos[0] : F32(ent, ENT_POS); q[1] = pos ? pos[1] : F32(ent, ENT_POS + 4); q[2] = 0; q[2] = f_ground(q);
    return f->o_fit(ch, out, q, dir);
}
/* flown by hand, and the keys move it on this machine, too: the engine's own step was in this tick or the last, or one of ours; or he has its height in his hand */
static int flies_here(const Flyer *f) { return f->nTick - f->mvTick < 2 || f->side != 0 || f->keyed; }
static void *hk_fit(void *ch, float *out, const float *pos, const float *dir)
{
    Flyer *f = FLYER(ch);
    uint8_t *ent = PTR(ch, CH_ENT);
    int real = ent && (uint8_t *)out == ent + ENT_MAT;
    if (ent && !real && !pos && !dir && (f->inTick || (f->init && !f->falling && !f->landed))) {     /* "where do you belong" (its settling, craters, a save): where it is */
        f->nQuery++; memcpy(out, ent + ENT_MAT, 48);
        return out;
    }
    float up[3];
    /* "where you are", without a position or with the origin's own (the turn on the spot 0x876B10, every quant of it): the upright unit's spot */
    if (real && f->init && (!pos || (!f->want && pos[0] == F32(ent, ENT_POS) && pos[1] == F32(ent, ENT_POS + 4)))) { spot_of(f, ent, up); pos = up; }
    else if (real && pos && f->init && f->want && (pos[0] != f->want[0] || pos[1] != f->want[1])) {        /* MoveTo refused the step: back to where the origin was */
        spot_of(f, ent, up); up[0] += pos[0] - F32(ent, ENT_POS); up[1] += pos[1] - F32(ent, ENT_POS + 4); pos = up;
    }
    /* a question without a spot (its shot test: "and if I turned that way?"): from its spot, the answer leans about that. By hand it is the origin */
    const float *at = pos;
    if (!real && !pos && ent && f->init && !f->landed && !U32(ch, CH_MANUAL)) { spot_of(f, ent, up); at = up; }
    void *ret = ground_fit(f, ch, out, at, dir);
    float dx, dy, x = out[9], y = out[10], g0 = out[11];
    facing(ch, dir, &dx, &dy);
    if (!ent || !isfinite(x) || !isfinite(y) || !isfinite(g0) || !isfinite(dx) || !isfinite(dy) || dx * dx + dy * dy < 0.5f) return ret;
    if (!real) {                                                /* a question about a spot: answer, change nothing */
        f->nQuery++;
        if (f->landed || ent_wreck(ent)) return ret;
        int fall = f->init ? f->falling : ent_falls(ent);
        if (fall && (!f->init || (!pos && !dir))) return ret;   /* a save in mid-fall: the ground, so that the engine writes the height down */
        float qx = x - f->px, qy = y - f->py, r = 40.f + 0.002f * quant_ms() * f->speed;
        if (f->init && (fall || qx * qx + qy * qy < r * r)) {        /* its own spot, its next step on another machine: its own height and lean */
            float s = fall ? g0 : surface_at(x, y, g0), lo = fall ? g0 : s + (f->rise ? 0 : min_clear(f));
            attitude(out, dx, dy, f->bank, f->pitch);
            out[11] = f->h > lo ? f->h : lo;
            if (pos && !fall && !f->inTick && U32(ch, CH_MANUAL) && pos[2] > s && fabsf(pos[2] - f->h) < 2000.f) {         /* flown by hand on another machine: that one says how high */
                f->askZ = pos[2]; f->askTick = f->nTick + 1; if (!flies_here(f)) out[11] = pos[2];      /* the keys move it here as well: see by_pilot */
            }
            if (!U32(ch, CH_MANUAL)) lean_shift(lean_h(f), out);                    /* by hand: pos is the origin the flying machine has */
            return ret;
        }
        attitude(out, dx, dy, 0, 0);
        out[11] = surface_at(x, y, g0) + altitude(f);
        return ret;
    }
    if (f->landed && f->init) return ret;
    f->nFit++;
    if (!f->init) f->falling = ent_falls(ent) || ent_wreck(ent);           /* loaded shot down or as a wreck: starts on the ground */
    if (!f->inTick && !f->settling && U32(ch, CH_ORDER) == 1 && f->headOk) { float d1[2] = { dx, dy }; f->headT = turn_between(f->headWas, d1); }      /* the engine's step of the turn for its gun, 0x876B10 */
    if (f->noseOn && !f->falling) { dx = cosf(f->psi); dy = sinf(f->psi); }
    float gb, gp; lean_of(out + 6, dx, dy, &gb, &gp);
    if (!flyer_step(f, ent, x, y, g0, dx, dy)) return ret;
    if (f->falling) attitude(out, dx, dy, f->bank + (gb - f->bank) * f->nearG, f->pitch + (gp - f->pitch) * f->nearG);
    else attitude(out, dx, dy, f->bank, f->pitch);
    out[11] = f->h; memcpy(f->up, out + 6, 12); lean_shift(lean_h(f), out);
    return ret;
}

/* ---- horizontal flight ------------------------------------------------------------- */
/* what the engine believes the unit's velocity is, units/ms: guns lead it by this, bombs and debris inherit it, scripts test it. The
   engine's MoveTo stores heading x speed there */
static void tell_velocity(const Flyer *f, void *ch) { F32(ch, CH_VEL) = f->vx * 0.001f; F32(ch, CH_VEL + 4) = f->vy * 0.001f; F32(ch, CH_VEL + 8) = f->vz * 0.001f; }

static void engine_move(Flyer *f, void *ch, const float *pos, const float *dir, float dist) { f->want = pos; f->o_move(ch, pos, dir, dist); f->want = NULL; }

/* the border of the player's area holds every vehicle that is steered by hand; the engine asks for its own steps, here for ours. 1 = no further */
static int at_border(void *ch, float *np, const float *c)
{
    float x = np[0], y = np[1];
    if (!f_bound) return 0;
    f_bound(ch, np, c);
    return np[0] != x || np[1] != y;
}

/* the same for each direction of its own: along the edge it may go on */
static void stay_in(void *ch, float *p, const float *was)
{
    float q[2] = { was[0], was[1] };
    for (int i = 0; i < 2; i++) { float t[2] = { q[0], q[1] }; t[i] = p[i]; if (!at_border(ch, t, was)) q[i] = p[i]; }     /* the engine puts both back */
    p[0] = q[0]; p[1] = q[1];
}
static void along_edge(Flyer *f, void *ch, float *p, const float *was) { float x = p[0], y = p[1]; stay_in(ch, p, was); if (p[0] != x) f->vx = 0; if (p[1] != y) f->vy = 0; }

/* what is left of its velocity along the nose */
static void nose_only(Flyer *f, const float *d) { float u = f->vx * d[0] + f->vy * d[1]; f->vx = d[0] * u; f->vy = d[1] * u; }

/* a step of our own through the engine's MoveTo. It puts a blocked unit back at its last good spot: 0 = it did not get most of the step */
static int own_move(Flyer *f, void *ch, const float *np, const float *dir, float dist)
{
    const uint8_t *ent = PTR(ch, CH_ENT); float c[3]; spot_of(f, ent, c);
    float cx = c[0], cy = c[1], sx = np[0] - cx, sy = np[1] - cy;
    f->own = 1; engine_move(f, ch, np, dir, dist); f->own = 0;
    spot_of(f, ent, c);
    float rx = c[0] - np[0], ry = c[1] - np[1];
    int ok = rx * rx + ry * ry <= 0.25f * (sx * sx + sy * sy) + 1e-4f;
    if (!ok) {
        LOG_N(n_logStop, 60, "flyer #%d: the engine refused a step of (%.2f, %.2f) at (%.0f, %.0f): own velocity (%.0f, %.0f) dropped", f->id, sx, sy, cx, cy, f->vx, f->vy);
        f->vx = f->vy = f->ax = f->ay = 0; f->nStop++;
        float R = hull_across(f, 3.f) + 6.f, z; f->stopZ = f->nStop > 1 && sim_now() - f->tStop < 1000 ? f->stopZ + 0.06f * quant_ms() : -1e9f; f->tStop = sim_now();       /* ground in its way that it did not see: up, over it, and on for as long as it is held */
        for (int i = 0; i < 16; i++) { z = surface_at(np[0] + R * cosf(i * 0.3926991f), np[1] + R * sinf(i * 0.3926991f), -1e9f); if (z > f->stopZ) f->stopZ = z; }
    }
    if (f->landed) f->vx = f->vy = 0;
    tell_velocity(f, ch);
    return ok;
}

/* the heading no longer takes the nose along: it turns on by itself, at NoseRate at most */
static void nose_free(Flyer *f) { if (f->headV != 0) { f->psiV = clampf(f->psiV, -f->yawMax, f->yawMax); f->headV = 0; } }
/* the nose turns to a heading: critically damped, NoseRate at most, softly into it: a quarter second from nothing to NoseRate, and as long out of a turn the other way */
static void nose_step(Flyer *f, float want, float dt)
{
    const float T = 0.1f; nose_free(f);
    float e = wrap_pi(f->psi - want), E = expf(-dt / T), q = f->psiV + e / T, v = (f->psiV - q * dt / T) * E, n = (e + q * dt) * E;
    float a = f->yawMax * dt / 0.25f, w = clampf(v, -f->yawMax, f->yawMax), g = f->psiV + clampf(w - f->psiV, -a, a);
    if (fabsf(g) < fabsf(w) || g * w < 0 || e * f->psiV > 0) { f->psi = wrap_pi(want + e + 0.5f * (f->psiV + g) * dt); f->psiV = g; f->noseOn = 1; return; }
    if (fabsf(v) > f->yawMax) { v = copysignf(f->yawMax, v); n = e + 0.5f * (f->psiV + v) * dt; }
    else if (fabsf(n - e) > f->yawMax * dt) n = e + copysignf(f->yawMax * dt, n - e);     /* a long step: faster in the middle of it */
    f->psi = wrap_pi(want + n); f->psiV = v; f->noseOn = 1;
}
/* after an order: the nose comes back to the engine's heading (old: before this step, now: after it), as softly as it turns to a path. The heading takes it along, however fast it turns:
   by hand the engine may turn it faster than NoseRate, and a nose that ran after it would never get there */
static void nose_home(Flyer *f, const float *old, const float *now, float dt)
{
    float h = atan2f(old[1], old[0]), w = wrap_pi(atan2f(now[1], now[0]) - h);
    f->psi = wrap_pi(f->psi - h); f->psiV -= f->headV; f->headV = 0; nose_step(f, 0, dt);
    if (fabsf(f->psi) < 0.002f && fabsf(f->psiV) < 0.05f && (!f->turns || w == 0)) f->noseOn = 0;       /* not while the engine turns it for its gun: it does that after the tick, a hull let go now would get two quants' turn in one */
    f->psi = wrap_pi(f->psi + h + w); f->headV = w / dt; f->psiV += f->headV;
}
/* between two orders: its turn dies away. Not on to where the old path would have led it, nor home: it would nod at every click */
static void nose_rest(Flyer *f, float dt)
{
    nose_free(f); float a = f->yawMax * dt / 0.25f, v = f->psiV - clampf(f->psiV, -a, a);
    f->psi = wrap_pi(f->psi + 0.5f * (f->psiV + v) * dt); f->psiV = v;
}

/* corners are no stops for a flyer, nor is the turn on the spot at the start. Only a change of forward / reverse and the end stay stops;
   the "next stop" distance of every piece is made anew the way the engine does it (0x883510). Every call: a client may get the path late */
static void rail_unstop(const Rail *r)
{
    size_t i, k = 0; float s = 0;
    U32(rail_el(r, 0), EL_FLAGS) &= ~(uint32_t)EL_TURN;
    for (i = 0; i + 1 < r->n; i++) {
        uint8_t *a = rail_el(r, i), *b = rail_el(r, i + 1);
        if ((U32(PTR(a, EL_SEG), SG_WAY) == 1) == (U32(PTR(b, EL_SEG), SG_WAY) == 1)) { U32(a, EL_FLAGS) &= ~(uint32_t)EL_END; U32(b, EL_FLAGS) &= ~(uint32_t)EL_TURN; }
    }
    for (i = 0; i < r->n; i++) {
        uint8_t *e = rail_el(r, i);
        s += F32(PTR(e, EL_SEG), SG_LEN);
        if (U32(e, EL_FLAGS) & EL_END) for (; k <= i; k++) F32(rail_el(r, k), EL_STOP) = s;
    }
}
/* speed a change of course by angle a can be taken with: the velocity jump stays under CornerSpeed */
static float corner_speed(const Flyer *f, float a) { float h = sinf(0.5f * fabsf(a)); return h > 1e-3f ? f->turnV / (2.f * h) : 1e9f; }
/* the speed the path allows here: arcs by TurnForce, corners by CornerSpeed, both seen a braking distance ahead (b = brake) */
static float rail_limit(const Flyer *f, const Rail *r, float V, float b)
{
    float lim = 1e9f, s = 0, t = r->t, look = V * V / (2.f * b) + 1.f, tA = turn_of(f);
    for (size_t i = (size_t)r->seg; i < r->n && s <= look; i++, t = 0) {
        uint8_t *g = PTR(rail_el(r, i), EL_SEG); float d[4], v;
        if (((SegKindFn)VT(g)[2])(g) == 2 && tA > 0) { v = tA * F32(g, SG_RADIUS) + 2.f * b * s; if (v < lim * lim) lim = sqrtf(v); }
        s += (1.f - t) * F32(g, SG_LEN);
        if (i + 1 < r->n && f->turnV > 0) {
            seg_heading(g, 1.f, d); seg_heading(PTR(rail_el(r, i + 1), EL_SEG), 0.f, d + 2);
            v = corner_speed(f, turn_between(d, d + 2)); v = v * v + 2.f * b * s;
            if (v < lim * lim) lim = sqrtf(v);
        }
    }
    return lim;
}
/* ---- other flyers -------------------------------------------------------------------- */
/* The path finder lets them through each other and they stand in no traffic list (slot 69): they pass each other and come to hang side by side by
   themselves. Spacing = the gap between the circles round two hulls; -1: it pays no heed to other flyers, nor they to it. With heights of
   their own that lie far enough apart (Altitude) they do not mind each other */
#define N_FLY 256
static Flyer *g_fly[N_FLY]; static int g_nFly;                 /* from their first tick to their end */
static SRWLOCK g_flyLock = SRWLOCK_INIT;
static void fly_list(Flyer *f, int on)
{
    int i = 0, j = 0;
    AcquireSRWLockExclusive(&g_flyLock);
    while (i < g_nFly && g_fly[i] != f) i++;
    if (!on && i < g_nFly) { g_fly[i] = NULL; while (g_nFly && !g_fly[g_nFly - 1]) g_nFly--; }
    if (on && i == g_nFly) {
        while (j < g_nFly && g_fly[j]) j++;
        if (j < N_FLY) { g_fly[j] = f; if (j == g_nFly) g_nFly++; }
    }
    ReleaseSRWLockExclusive(&g_flyLock);
}
static Flyer *flies(const void *ent)                            /* its flyer, for a question the engine asks about every unit. NULL = none */
{
    for (int i = 0; i < g_nFly; i++) if (g_fly[i] && g_fly[i]->unit == ent) return g_fly[i];
    return NULL;
}
/* does g matter to f? near = how close their middles may come */
static int meets(const Flyer *f, const Flyer *g, float *near_)
{
    if (!g || g == f || g->gap < 0 || !g->init || !g->adopted || g->falling || g->landed || g->away) return 0;
#ifdef FL_TEST
    if (g->world != f->world) return 0;
#endif
    if (g_okOff && g->unit && U32(g->unit, ENT_STATE) & 0x200) return 0;        /* switched off by a mission script: nobody sees it, it gets no ticks */
    float air = 10.f + 0.5f * (f->updown ? lift_of(f) : g->updown ? lift_of(g) : 0);      /* a player brings one down on the other: half a second to get out from under it */
    float a = altitude(f), b = altitude(g), l = f->hLow - g->hTop - air, m = g->hLow - f->hTop - air;
    if ((a - b + l > 0 || b - a + m > 0) && (f->h - g->h + l > 0 || g->h - f->h + m > 0)) return 0;       /* one flies above the other, by its settings: not because it is over a house just now */
    *near_ = f->hRad + g->hRad + (f->gap > g->gap ? f->gap : g->gap);
    return 1;
}
/* Enemies: one that hangs makes no room for an enemy on an order, else a weapon of short reach drives it across the map, and for others just the hull circles; and that
   enemy may come as near as its order leads it */
static int foes(const Flyer *f, const Flyer *g) { return f_relation && f->unit && g->unit && f_relation(f->unit, g->unit, 1) == 1; }
static float foe_room(const Flyer *f, const Flyer *g, float D)
{
    if (!foes(f, g)) return D;
    float x = f->goal[0] - g->soon[0][0], y = f->goal[1] - g->soon[0][1], l = sqrtf(x * x + y * y), R = 0.85f * (f->hRad + g->hRad); return l < R ? R + 5.f : fminf(l - 5.f, D);     /* 5: so far the way back to its path gets it in */
}
/* the way out: m = from the other one to it, e = its velocity seen from there. Nearly head on: each to its right. On one spot: by their numbers */
static void way_out(const Flyer *f, const Flyer *g, const float *m, const float *e, float *out)
{
    float l = sqrtf(m[0] * m[0] + m[1] * m[1]), v = sqrtf(e[0] * e[0] + e[1] * e[1]), n[2] = { m[0], m[1] }, near_ = g->role == BY_HAND ? 4.f : 10.f;
    if (l < near_) {
        int a = f->num != g->num ? f->num : f->id, b = f->num != g->num ? g->num : g->id;
        float q[2] = { cosf((float)(a + b)), sinf((float)(a + b)) }; if (a > b) { q[0] = -q[0]; q[1] = -q[1]; }
        if (v > 5.f) { q[0] = e[1] / v; q[1] = -e[0] / v; }
        n[0] += near_ * q[0]; n[1] += near_ * q[1];
        l = sqrtf(n[0] * n[0] + n[1] * n[1]); if (l < 0.01f) { n[0] = q[0]; n[1] = q[1]; l = 1.f; }
    }
    out[0] = n[0] / l; out[1] = n[1] / l;
}
static void soon_rest(Flyer *f, float x, float y, float vx, float vy)
{
    for (int i = 0; i < N_SOON; i++) { f->soon[i][0] = x + vx * SOON_DT * i; f->soon[i][1] = y + vy * SOON_DT * i; }
    f->soonR = sqrtf(vx * vx + vy * vy) * SOON_DT * (N_SOON - 1);
}
/* flown by hand, here or on another machine: on in the bend it flies, up to its full speed */
static void soon_hand(Flyer *f, const void *ch, float x, float y, float vx, float vy)
{
    float v = sqrtf(vx * vx + vy * vy), a = clampf(f->gain, -200.f, 200.f), top = 1000.f * F32(ch, CH_FAST), w = clampf(f->yawRate, -f->yawMax, f->yawMax), u[2], d[2];
    if (!(v > 5.f)) { soon_rest(f, x, y, 0, 0); return; }
    if (vx * F32(ch, CH_DIR) + vy * F32(ch, CH_DIR + 4) < 0) top *= 0.5f;      /* backwards: about what its rear gear gives */
    if (!(top > v)) top = v;
    u[0] = vx / v; u[1] = vy / v; f->soonR = 0;
    for (int i = 0; i < N_SOON; i++) {
        f->soon[i][0] = x; f->soon[i][1] = y; turned(u, w * SOON_DT * (i + 0.5f), d); v = clampf(v + a * SOON_DT, 0, top);
        x += v * SOON_DT * d[0]; y += v * SOON_DT * d[1]; f->soonR += v * SOON_DT;
    }
}
static void soon_path(Flyer *f, const Rail *r, float V)
{
    float a = clampf(V < 0 ? -f->rA : f->rA, 0, 200.f), d[2], p[2] = { 0, 0 }; f->soonR = 0;
    for (int i = 0; i < N_SOON; i++) {
        float t = SOON_DT * i, x, y; rail_ahead(r, (fabsf(V) + 0.5f * a * t) * t, d, p);
        f->soon[i][0] = p[0] + f->aside[0]; f->soon[i][1] = p[1] + f->aside[1];
        x = f->soon[i][0] - f->soon[0][0]; y = f->soon[i][1] - f->soon[0][1]; x = sqrtf(x * x + y * y); if (x > f->soonR) f->soonR = x;
    }
}
/* how fast f has to go aside so that g, on the move, does not come too near within the time looked ahead: added to w. Both do all of what is
   missing: one of them may have nowhere to go, between two others */
static void push_from(const Flyer *f, const Flyer *g, float D, float *w)
{
    float r[2] = { f->soon[0][0] - g->soon[0][0], f->soon[0][1] - g->soon[0][1] }, far_ = D + f->soonR + g->soonR, best = 0, least = D, n[2] = { 0, 0 };
    int hand = g->role == BY_HAND && fabsf(g->yawRate) < 0.5f;  /* flown by hand straight on, it does not go aside: out of its line, not on before it. In a turn its circle comes back here: the approach that comes first counts */
    if (r[0] * r[0] + r[1] * r[1] > far_ * far_) return;
    for (int j = 0; j + 1 < N_SOON; j++) {                      /* the nearest they come in each step */
        float q[2] = { f->soon[j + 1][0] - g->soon[j + 1][0], f->soon[j + 1][1] - g->soon[j + 1][1] }, e[2] = { q[0] - r[0], q[1] - r[1] }, ee = e[0] * e[0] + e[1] * e[1];
        float u = ee > 1e-6f ? clampf(-(r[0] * e[0] + r[1] * e[1]) / ee, 0, 1.f) : 0, m[2] = { r[0] + e[0] * u, r[1] + e[1] * u }, l = sqrtf(m[0] * m[0] + m[1] * m[1]), t = (j + u) * SOON_DT;
        if (l < D) {
            float need = (D - l) / (t > SOON_DT ? t : SOON_DT), ev[2] = { e[0] / SOON_DT, e[1] / SOON_DT };
            if (hand ? l < least : need > best) { least = l; way_out(f, g, m, ev, n); }
            if (need > best) best = need;
        }
        r[0] = q[0]; r[1] = q[1];
    }
    if (best > 0 && D > (f->vTop < g->vTop ? f->vTop : g->vTop)) {      /* big and slow: they still come nearer at the end of the time looked ahead, and would only push each other back the way they came. Half of it goes aside */
        const int K = N_SOON - 1; float e[2] = { (r[0] - f->soon[K - 1][0] + g->soon[K - 1][0]) / SOON_DT, (r[1] - f->soon[K - 1][1] + g->soon[K - 1][1]) / SOON_DT }, v2 = e[0] * e[0] + e[1] * e[1], k = r[0] * e[0] + r[1] * e[1];
        if (v2 > 900.f && k < 0) { float m[2] = { r[0] - k / v2 * e[0], r[1] - k / v2 * e[1] }, o[2]; way_out(f, g, m, e, o); n[0] += o[0]; n[1] += o[1]; k = sqrtf(n[0] * n[0] + n[1] * n[1]); if (k > 0.1f) { n[0] /= k; n[1] /= k; } }
    }
    w[0] += best * n[0]; w[1] += best * n[1];
}
/* the least distance between the stretches a..b and c..d, squared */
static float between(const float *a, const float *b, const float *c, const float *d)
{
    float u[2] = { b[0] - a[0], b[1] - a[1] }, v[2] = { d[0] - c[0], d[1] - c[1] }, r[2] = { a[0] - c[0], a[1] - c[1] }, uu = u[0] * u[0] + u[1] * u[1], vv = v[0] * v[0] + v[1] * v[1];
    float uv = u[0] * v[0] + u[1] * v[1], ur = u[0] * r[0] + u[1] * r[1], vr = v[0] * r[0] + v[1] * r[1], n = uu * vv - uv * uv, s = n > 1e-3f ? clampf((uv * vr - ur * vv) / n, 0, 1.f) : 0, t = vv > 1e-3f ? (uv * s + vr) / vv : 0;
    if (t < 0 || t > 1.f || vv <= 1e-3f) { t = clampf(t, 0, 1.f); s = uu > 1e-3f ? clampf((uv * t - ur) / uu, 0, 1.f) : 0; }
    r[0] += s * u[0] - t * v[0]; r[1] += s * u[1] - t * v[1]; return r[0] * r[0] + r[1] * r[1];
}
static float capped(float *w, float most) { float l = sqrtf(w[0] * w[0] + w[1] * w[1]); if (l > most) { w[0] *= most / l; w[1] *= most / l; } return l; }
#define ASIDE_V    200.f                                        /* units/s at most: it can stop before a crowd */
#define ASIDE_BACK 20.f                                         /* back to its path */
#ifndef ASIDE_MORE
#define ASIDE_MORE 20.f                                         /* further apart than those that hang: nobody has to move again when they arrive */
#endif
/* how much of the way (mx, my) is free: making way or room it does not go up against what it is too low for, the other one has to. 0..1 */
static float free_way(const Flyer *f, const uint8_t *ent, float x, float y, float mx, float my)
{
    float l = sqrtf(mx * mx + my * my), hull = f->hRad + 6.f, lim = l;
    if (f->clear < 0 || !(l > 1e-3f)) return 1.f;
    int m = solids_collect(ent, x, y, 1.f, 0, hull + l, hull + l, hull + l, f->h + f->hLow - hull_dip(f) - 0.3f * f->clear, SOLID_UNITS, g_box, N_BOX);
    for (int i = 0; i < m; i++) {
        const SolidBox *b = &g_box[i];
        float qx = x - b->cx, qy = y - b->cy, p = qx * b->ux + qy * b->uy, q = qy * b->ux - qx * b->uy, nx = clampf(p, -b->hx, b->hx) - p, ny = clampf(q, -b->hy, b->hy) - q, d = sqrtf(nx * nx + ny * ny);
        float to = d > 0.1f ? (nx * (mx * b->ux + my * b->uy) + ny * (my * b->ux - mx * b->uy)) / (d * l) : 0;       /* straight at it: 1, along it: 0 */
        if (to < 0.1f) continue;
        d = d > hull ? (d - hull) / to : 0; if (d < lim) lim = d;
    }
    return lim / l;
}
/* on an order it goes beside its path as far as it takes; at the edge of the map no further out. x, y: where it is */
static void make_way(Flyer *f, void *ch, float x, float y, float dt)
{
    float w[2] = { 0, 0 }, D, k, v = fabsf(f->asideV[0]) + fabsf(f->asideV[1]);
    if (f->gap >= 0) {
        AcquireSRWLockShared(&g_flyLock);
        for (int i = 0; i < g_nFly; i++) if (meets(f, g_fly[i], &D)) push_from(f, g_fly[i], foe_room(f, g_fly[i], D + fminf(ASIDE_MORE, 0.25f * D)), w);
        ReleaseSRWLockShared(&g_flyLock);
    }
    k = capped(w, ASIDE_V);
    float l = sqrtf(f->aside[0] * f->aside[0] + f->aside[1] * f->aside[1]), b = l > ASIDE_BACK ? ASIDE_BACK / l : 1.f;
    if (k == 0 && l < 0.05f && v < 1.f) { no_shift(f); return; }
    k = 1.f - expf(-dt / 0.15f);
    for (int i = 0; i < 2; i++) w[i] = (w[i] - b * f->aside[i] - f->asideV[i]) * k;
    if (f_bound) for (int i = 0; i < 2; i++) {                  /* beside its path it would be over the edge of the map: back in, whoever pushes */
        float c0[2] = { f->rx, f->ry }, q[2] = { f->rx, f->ry }; q[i] += f->aside[i]; if (at_border(ch, q, c0)) w[i] = (clampf(-4.f * f->aside[i], -ASIDE_V, ASIDE_V) - f->asideV[i]) * k;
    }
    if (force_of(f) > 0) capped(w, force_of(f) * dt);
    w[0] += f->asideV[0]; w[1] += f->asideV[1]; D = f->asideV[0]; b = f->asideV[1]; f->asideV[0] = w[0]; f->asideV[1] = w[1];
    k = free_way(f, PTR(ch, CH_ENT), x, y, 0.3f * w[0], 0.3f * w[1]);
    if (k < 1.f) {                                              /* a wall: it brakes hard, but not within one tick */
        float c[2] = { k * w[0] - D, k * w[1] - b }; capped(c, (10.f * sqrtf(D * D + b * b) + force_of(f)) * dt); w[0] = D + c[0]; w[1] = b + c[1];
    }
    f->asideA[0] = (w[0] - D) / dt; f->asideA[1] = (w[1] - b) / dt;
    for (int i = 0; i < 2; i++) { f->asideV[i] = w[i]; f->aside[i] += w[i] * dt; }
}
/* it hangs, or glides to the spot where it will: is that far enough from the others'? Each does half of what is missing. And out of the way of those
   that come by: the ones it hangs beside do not hold it back, they make room in turn. A second after the last push it goes back to its place, once that
   and the way there are free; so does a neighbour that had to move because of it. The time of the push goes on with the push, two that hang can not keep
   it alive between them: 20 s (30 on its way) after it everybody stays where it is. client: where it rests is the server's to say (its netcode pulls it
   there), here it only lets others by. x, y: where it is */
enum { AT_HOME, SHOVED, GOES_BACK };
#define REST_V    100.f
#define REST_BACK 60.f
#ifndef REST_MORE
#define REST_MORE 24.f                                          /* more than ASIDE_MORE: those round a target give way to one that arrives, else it is pushed out of its weapon's reach and comes again and again */
#endif
#define REST_LESS 3.f                                           /* so much nearer is near enough while one of them is not at its place */
static void make_room(Flyer *f, void *ch, float x, float y, uint32_t now, int client)
{
    int taken = 0, moved = 0, lost = 0; float p[2] = { f->railOn ? f->rx : x, f->railOn ? f->ry : y }, was[2] = { p[0], p[1] }, w[2] = { 0, 0 }, s[2] = { 0, 0 }, dt = quant_ms() * 0.001f, D, L, R, l; static const float still[2] = { 0, 0 };
    uint32_t t = f->tShove;
    if (!f->shoved) { f->home[0] = p[0]; f->home[1] = p[1]; f->owed = 0; }
    if (f->gap >= 0) {
        AcquireSRWLockShared(&g_flyLock);
        for (int i = 0; i < g_nFly; i++) {
            const Flyer *g = g_fly[i]; float m[2], n[2], at[2];
            if (!meets(f, g, &D)) continue;
            int foe = foes(f, g); if (foe) { if (g->role == ORDERED) continue; D = 0.85f * (f->hRad + g->hRad); }
            int parks = g->role == BY_HAND && g->soonR == 0;    /* flown by hand, but it stands: like one that hangs, only it does not make room itself */
            if (g->role != RESTS && !parks) {
                L = foe ? D : D + fminf(REST_MORE, 0.3f * D); push_from(f, g, L, w); L += 2.f;
                if (f->shoved && between(p, f->home, g->soon[0], g->soon[N_SOON - 1]) < L * L) taken = 1;
                continue;
            }
            if (client) continue;
            R = 0.85f * (f->hRad + g->hRad); at[0] = g->px; at[1] = g->py;
            L = !f->shoved && !g->shoved && !parks ? D : f->shoved == GOES_BACK || g->shoved == GOES_BACK ? R : D - REST_LESS;        /* on its way it may pass nearer */
            m[0] = f->home[0] - g->soon[0][0]; m[1] = f->home[1] - g->soon[0][1]; if (sqrtf(m[0] * m[0] + m[1] * m[1]) < D - REST_LESS) taken = 1;
            m[0] = f->home[0] - g->home[0]; m[1] = f->home[1] - g->home[1]; if (f->owed && sqrtf(m[0] * m[0] + m[1] * m[1]) < D - REST_LESS) lost = 1;     /* a group sent to one point: somebody else has it */
            if (f->shoved && between(p, f->home, at, g->shoved == GOES_BACK ? g->home : g->soon[0]) < R * R) taken = 1;
            m[0] = p[0] - g->soon[0][0]; m[1] = p[1] - g->soon[0][1]; l = sqrtf(m[0] * m[0] + m[1] * m[1]);
            if (l >= L) continue;
            way_out(f, g, m, still, n); l = (parks ? 1.f : 0.5f) * (L + 2.f - l); s[0] += l * n[0]; s[1] += l * n[1];
            if (parks) { t = now; moved = 1; }
            if (g->shoved && now - g->tShove < 20000) { if (!(f->shoved || moved) || (int32_t)(g->tShove - t) > 0) t = g->tShove; moved = 1; }
        }
        ReleaseSRWLockShared(&g_flyLock);
    }
    if (lost) { f->home[0] = p[0]; f->home[1] = p[1]; f->shoved = AT_HOME; f->owed = 0; }
    if (capped(w, REST_V) > 1.f) {
        l = (s[0] * w[0] + s[1] * w[1]) / (w[0] * w[0] + w[1] * w[1]); if (l < 0) { s[0] -= l * w[0]; s[1] -= l * w[1]; }
        s[0] += w[0] * dt; s[1] += w[1] * dt; f->shoved = SHOVED; f->tShove = now;
    } else {
        if (moved) { f->tShove = t; if (!f->shoved) f->shoved = SHOVED; }
        if (f->shoved && now - f->tShove > (f->shoved == GOES_BACK ? 30000u : 20000u)) f->shoved = AT_HOME;
        else if (f->shoved && !taken && now - f->tShove > 1000) {
            f->shoved = GOES_BACK; w[0] = f->home[0] - p[0]; w[1] = f->home[1] - p[1]; l = sqrtf(w[0] * w[0] + w[1] * w[1]); D = (3.f * l < REST_BACK ? 3.f * l + 1.f : REST_BACK) * dt;
            if (D >= l) { D = l; f->shoved = AT_HOME; }
            if (l > 0) { s[0] += D / l * w[0]; s[1] += D / l * w[1]; }
            f->tBack = now;
        } else if (f->shoved == GOES_BACK && now - f->tBack > 800) f->shoved = SHOVED;       /* somebody hangs there by now: it stays here, and not so near */
    }
    if (s[0] != 0 || s[1] != 0) {
        capped(s, 1.5f * REST_V * dt);
        l = free_way(f, PTR(ch, CH_ENT), p[0], p[1], s[0], s[1]); p[0] += l * s[0]; p[1] += l * s[1]; if (f_bound) stay_in(ch, p, was);
        if (p[0] != was[0] || p[1] != was[1]) { f->tAside = now; f->railOn = 1; }       /* else a wall or the edge of the map holds it: it hangs still */
        f->rx = p[0]; f->ry = p[1]; f->rV = f->rV0 = f->rA = f->rW = 0;
    }
    soon_rest(f, p[0], p[1], 0, 0);
}
/* The engine orders an idle member of a group that is more than 300 units from its leader to 270 units from it, and again if it had to move since (0x9B0B60).
   Big flyers, or many, have no room that near. Where it hangs as near as those between them leave room for, that is taken back the way the engine does it (0x91B397).
   Within 300 on the map it is near enough always: the engine counts the height in, and no order brings it nearer to a leader far below */
static void no_chase(const Flyer *f, const uint8_t *ent, float x, float y)
{
    uint8_t *b = o_brain ? PTR(ent, o_brain) : NULL, *q, *lead; float D, need = 2.f * f->hRad + f->gap, n = 1.f;
    if (!b || f->gap < 0 || !(U32(b, o_follow) & 0x200) || !(q = PTR(b, o_group)) || !(lead = PTR(q, o_leader)) || lead == ent) return;
    float lx = F32(lead, ENT_POS), ly = F32(lead, ENT_POS + 4), d2 = (x - lx) * (x - lx) + (y - ly) * (y - ly);
    AcquireSRWLockShared(&g_flyLock);
    for (int i = 0; i < g_nFly; i++) {
        const Flyer *g = g_fly[i]; if (!meets(f, g, &D)) continue;
        float gx = g->soon[0][0] - lx, gy = g->soon[0][1] - ly; if (gx * gx + gy * gy < d2) { n += 1.f; if (D > need) need = D; }
    }
    ReleaseSRWLockShared(&g_flyLock);
    need = fmaxf(need * (1.f + sqrtf(n)), 300.f); if (d2 < need * need) InterlockedAnd((volatile LONG *)(b + o_follow), ~0x200);
}

/* A click on several units: the engine works out a place round the clicked point for each (0x94B620: brain + o_post, bits 0x140 of o_follow), and sends every
   one to the clicked point itself. The order then takes the place back in the same call (0x91DE56 -> 0x91B790, only 0x100 stays): a heap at that point.
   With Shift it does not: from the point each goes to its place, and that order comes again at every look until it stands still to the last bit, for ever when two
   want one place. A flyer goes to its place at once, with Shift or without. When that way is over, there or beside it because of others, the place is done with:
   what is left to do then make_room() does. Only 0x100 stays, for 3 s without an order: the next one that waits can be a click on the same point (twice with Shift).
   Does the place belong to the click that this path is for? In a group with a leader (men among them) only that one gets a place, the others keep the bit and the
   place of a click long ago, also when that leader has gone. So the click is noted with the place while both are new; two clicks can come within one tick:
   in a group with a leader a place without the bit 0x40 is of the click before */
static void note_place(Flyer *f, const uint8_t *ent)
{
    const uint8_t *b = f_noPost ? PTR(ent, o_brain) : NULL, *q = b ? PTR(b, o_group) : NULL; if (!q) return;
    const float *p = &F32(b, o_post), *c = &F32(q, o_click);
    int now = (U32(b, o_follow) & 0x40) != 0;
    if (now || p[0] != f->given[0] || p[1] != f->given[1]) { f->given[0] = p[0]; f->given[1] = p[1]; f->givenBy[0] = now || !PTR(q, o_leader) ? c[0] : INFINITY; f->givenBy[1] = c[1]; f->tGiven = sim_now(); }
}
/* 3 s without an order: a place is done with, also when the way there was broken off. Sent to the clicked point later, by itself, it goes there */
static void place_ages(Flyer *f, const uint8_t *ent, int busy)
{
    uint8_t *b = f_noPost ? PTR(ent, o_brain) : NULL; uint32_t w = b ? U32(b, o_follow) : 0;
    if (!(w & 0x100)) f->given[0] = INFINITY;                   /* the next one is new, though it be the same place */
    else if (busy) f->tGiven = sim_now();
    else if (!(w & 0x40) && sim_now() - f->tGiven > 3000) InterlockedAnd((volatile LONG *)(b + o_follow), ~0x100);
}
/* how far beside p does goal lie, when it was made from p? The planner pulls a goal outside the player's area in to its edge (0x8DF7E0), each way by itself; p
   stays outside */
static int beside(void *ch, const float *p, const float *goal, float *d)
{
    if (!isfinite(p[0]) || !isfinite(p[1])) return 0;
    for (int i = 0; i < 2; i++) {
        float t[2] = { goal[0], goal[1] }; d[i] = p[i] - goal[i]; t[i] += d[i] > 0 ? 2.f : -2.f;
        if (fabsf(d[i]) >= 2.f && at_border(ch, t, goal)) d[i] = 0;
    }
    return 1;
}
static int place_of_click(const Flyer *f, void *ch, const uint8_t *b, const float *goal)
{
    const uint8_t *q = PTR(b, o_group); uint32_t w = U32(b, o_follow);
    if (!(w & 0x100) || !q || (!(w & 0x40) && PTR(q, o_leader))) return 0;
    float x = F32(b, o_post) - goal[0], y = F32(b, o_post + 4) - goal[1], d[2];
    return beside(ch, f->givenBy, goal, d) && fabsf(d[0]) < 5.f && fabsf(d[1]) < 5.f && x * x + y * y < 4e6f;       /* and no farther off than a formation reaches */
}
static void own_place(Flyer *f, void *ch, float *goal)
{
    uint8_t *b = f_noPost ? PTR(PTR(ch, CH_ENT), o_brain) : NULL; f->toPost = 0;
    if (!b) return;
    const float *p = &F32(b, o_post); float in[2] = { goal[0], goal[1] }, o[2]; note_place(f, PTR(ch, CH_ENT));
    if (place_of_click(f, ch, b, goal)) {
        for (int i = 0; i < 2; i++) {                           /* not over the edge of the map */
            float a = in[i], d = p[i] - a, t[2]; goal[i] = p[i]; t[0] = i ? in[0] : p[0]; t[1] = i ? p[1] : in[1];
            if (at_border(ch, t, in)) { goal[i] = a; for (int k = 0; k < 10; k++) { d *= 0.5f; t[0] = in[0]; t[1] = in[1]; t[i] = goal[i] + d; if (!at_border(ch, t, in)) goal[i] += d; } }
        }
        f->toPost = 1;
    } else if (U32(b, o_follow) & 0x40) f->toPost = beside(ch, p, goal, o) && o[0] * o[0] + o[1] * o[1] < f->hRad * f->hRad;     /* the engine's order to it */
    if (f->toPost) for (int i = 0; i < 2; i++) { f->post[i] = p[i]; f->postAt[i] = goal[i]; }
}
static void place_done(Flyer *f, const uint8_t *ent, float x, float y)       /* it hangs, its place on the path is x, y */
{
    uint8_t *b = PTR(ent, o_brain); uint32_t w;
    if (fabsf(x - f->postAt[0]) > 5.f || fabsf(y - f->postAt[1]) > 5.f) return;
    f->toPost = 0; if (!b || !f_noPost || F32(b, o_post) != f->post[0] || F32(b, o_post + 4) != f->post[1]) return;      /* a newer place */
    w = U32(b, o_follow); if ((w & 0x40) && (w & 0x1C0) != 0x1C0) f_noPost(b);      /* a change of speed goes with that order: once it has to be given */
}

/* An ordered move: slot 67 runs a point along the path and says here where it is (pos; NULL = it stands still). The flyer itself moves in its
   tick, rail_fly(), once in every tick: also when the engine makes no step in one, told to wait by the traffic or while a new path is searched */
/* The lean takes about LEAN_LAG x TiltTime to follow the push that asks for it: on a path it is set for the push it will have by then, so it rolls
   into a bend with it, not after it. The flight is reckoned that far ahead, in four steps; turned back to the heading the path has here */
#ifndef LEAN_LAG
#define LEAN_LAG 0.8f
#endif
static void lean_soon(Flyer *f, const Rail *r, const float *c, float V, float brake)      /* c: its spot less the shift for other flyers */
{
    float q = tilt_time(f) * LEAN_LAG / 3.5f, x[2] = { c[0], c[1] }, v[2] = { f->vx - f->asideV[0], f->vy - f->asideV[1] }, a[2] = { 0, 0 }, h[2], d[2] = { 1, 0 }, p[2], V0 = V, s = 0;
    if (q > 0.25f) q = 0.25f;
    rail_ahead(r, 0, h, NULL);
    for (int i = 0; i < 4; i++) {
        float V1 = V0 + f->rA * q, was[2] = { v[0], v[1] }; if (V1 * V < 0) V1 = 0;
        s += 0.5f * fabsf(V0 + V1) * q; rail_ahead(r, s, d, p);
        follow(f, p, d, V1, V0, brake, q, x, v);
        a[0] = (v[0] - was[0]) / q; a[1] = (v[1] - was[1]) / q; V0 = V1;
    }
    turned(a, -turn_between(h, d), f->push); f->push[0] += f->asideA[0]; f->push[1] += f->asideA[1]; f->leans = isfinite(f->push[0]) && isfinite(f->push[1]);
}
#define FLY_ON 400u                                             /* ms it flies on without a word from its path, then it brakes */
static void stop_spot(Flyer *f, float x, float y)               /* the path was cut off in flight, or there is none: the spot it glides to */
{
    float v = sqrtf(f->vx * f->vx + f->vy * f->vy), slide = f->slide > 0.02f ? f->slide : 0.02f, F = force_of(f), T = F > 0 && v / F > slide ? v / F : slide;
    f->rx = x + f->vx * T; f->ry = y + f->vy * T; f->rV = f->rV0 = f->rA = f->rW = 0; no_shift(f);
}
/* where the nose points while it waits on its way: to the enemy its gun shoots at; on a client where the server says, see hk_tell(), and until it does, where it points */
static float held_nose(const Flyer *f)
{
    if (f_client && f_client()) return f->told ? f->holdTo : f->psi;
    return f->halt ? f->holdTo : f->noseTo;
}
/* it goes on after a wait: its nose is on the enemy still, the path stands where it stood, in a bend perhaps. to: the path's heading a little ahead. The nose does not go back there to come round with the
   bend: it stays until the path's heading comes by, or goes to the one at the bend's end if that is nearer */
static float bend_nose(Flyer *f, const Rail *r, float to)
{
    const float C = 6.2831853f; uint8_t *g = PTR(rail_el(r, (size_t)r->seg), EL_SEG); float R = F32(g, SG_RADIUS), a[2], b[2], end, s, rest, n;
    if (f->noseOn && ((SegKindFn)VT(g)[2])(g) == 2 && R > 0) {
        float q = R / F32(g, SG_LEN); seg_heading(g, 0, a); seg_heading(g, q < 1.f ? q : 1.f, b); s = turn_between(a, b) < 0 ? -1.f : 1.f;
        seg_heading(g, 1.f, b); end = atan2f(b[1], b[0]);
        rest = s * wrap_pi(end - to); if (rest < 0) rest += C;          /* how far the bend turns on, and where in that the nose is */
        n = s * wrap_pi(f->psi - to); if (n < 0) n += C;
        if (rest < F32(g, SG_LEN) / R + 0.01f && rest > 0.02f) { if (n <= rest) return f->psi; if (n - rest < C - n) return end; }
    }
    f->bend = 0; return to;
}
static void rail_note(Flyer *f, void *ch, const float *pos, const float *dir, float dist)
{
    uint8_t *ent = PTR(ch, CH_ENT); uint32_t now = sim_now(); Rail r;
    float c[3], face[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) }, V = 0; spot_of(f, ent, c);
    if (!pos) dir = face;
    f->leans = 0;
    float dl = dir[0] * dir[0] + dir[1] * dir[1];
    if (!isfinite(c[0]) || !isfinite(c[1]) || !(dl > 1e-5f) || !isfinite(dl) || (pos && !(isfinite(pos[0]) && isfinite(pos[1])))) { if (pos) engine_move(f, ch, pos, dir, dist); return; }
    dl = 1.f / sqrtf(dl);
    float dx = dir[0] * dl, dy = dir[1] * dl, d[2] = { dx, dy };
    if (pos) {
        float own[2] = { c[0] - f->aside[0], c[1] - f->aside[1] }, z = F32(ent, ENT_MAT + 8), jx = pos[0] - own[0], jy = pos[1] - own[1], top = F32(ch, CH_FAST) * 1000.f, far_ = 2000.f + (force_of(f) > 0 ? top * top / force_of(f) : 0);     /* further off than it can have swung: a script put it there, the engine's step brings it back */
        V = copysignf(F32(ch, CH_SPEED) * 1000.f * sqrtf(z * z < 1.f ? 1.f - z * z : 0.f), dist);   /* the step slot 67 made: speed x cos(pitch) */
        uint32_t q = now - f->tRail; float b = 1.3f * 1e6f * F32(ch, CH_BRAKE);
        if (!f->railOn) f->rV0 = V;
        int on = f->railOn && q && q <= 2 * quant_ms() && V * f->rV > 0;
        f->rA = on ? clampf((V - f->rV) * 1000.f / (float)q, -b, b) : 0;
        f->rW = on ? turn_between(f->rd, d) * 1000.f / (float)q : 0; if (fabsf(f->rW) > 4.f) f->rW = 0;     /* that was a corner */
        f->rx = pos[0]; f->ry = pos[1]; f->rV = V; f->rEnd = 1e9f;
        if (jx * jx + jy * jy > far_ * far_) { f->vx = V * dx; f->vy = V * dy; f->tMove = now; f->noseOn = 0; no_shift(f); engine_move(f, ch, pos, dir, dist); tell_velocity(f, ch); }
        f->rh[0] = dx; f->rh[1] = dy;
        if (rail_open(f->mv, &r)) { rail_ahead(&r, 0, f->rh, NULL); rail_ahead(&r, 1e9f, d, f->goal); rail_ahead(&r, fabsf(V) * f->lead, d, NULL); lean_soon(f, &r, own, V, b); soon_path(f, &r, V); }        /* the nose turns in ahead of the path, and it leans into it */
        else soon_rest(f, f->rx + f->aside[0], f->ry + f->aside[1], 0, 0);
    } else {
        if (!f->railOn || fabsf(f->rV) > 30.f) stop_spot(f, c[0], c[1]); else f->rV = f->rA = f->rW = 0;
        if (f->told && rail_open(f->mv, &r)) { float h[2], p[2] = { NAN, NAN }; rail_ahead(&r, 0, h, p); if (isfinite(p[0]) && isfinite(p[1])) { f->rx = p[0]; f->ry = p[1]; } }      /* a client: the netcode still pulls the path point to the server's, the engine's step moves nobody there */
        soon_rest(f, f->rx + f->aside[0], f->ry + f->aside[1], 0, 0);
    }
    f->keepV = pos ? F32(ch, CH_SPEED) * 1000.f : 0;
    f->rd[0] = dx; f->rd[1] = dy; f->tRail = now; f->railOn = 1; f->corr = 0; f->noseTo = atan2f(d[1], d[0]);
    if (U32(ch, CH_ORDER) >= 3) { f->noseTo = held_nose(f); f->bend = 1; } else { f->told = 0; if (f->bend && rail_open(f->mv, &r)) f->noseTo = bend_nose(f, &r, f->noseTo); }
    /* the level along the path, for the next tick. It looks and climbs as if it was on its way already */
    float g0 = surface_at(c[0], c[1], f->g0), v2 = f->vx * f->vx + f->vy * f->vy, k = v2 > 100.f ? 1.f / sqrtf(v2) : 0;
    Course q = course_of(f, c[0], c[1], k > 0 ? f->vx * k : dx, k > 0 ? f->vy * k : dy, f->speed < 60.f ? 60.f : f->speed);
    if (f->adopted && scan_due(f, &q, now)) scan(f, &q, ent, g0, now);
    Level l; f->ground = flight_level(f, &q, g0, &l) - altitude(f); f->land = l.land;
}
/* one step of the flight. go: its order is under way, the point runs on from where slot 67 saw it last; else it stands still, and old is the engine's heading before this step */
static void rail_fly(Flyer *f, void *ch, int go, const float *old)
{
    const uint8_t *ent = PTR(ch, CH_ENT);
    uint32_t now = sim_now(), ms = step_ms(now, f->tMove); float c[3]; spot_of(f, ent, c);
    if (!ms || !isfinite(c[0]) || !isfinite(c[1])) return;
    float dt = ms * 0.001f, dx = F32(ch, CH_DIR), dy = F32(ch, CH_DIR + 4), V = 0, p[2], d[2];
    if (go) {
        V = f->rV + f->rA * dt; if (V * f->rV <= 0) V = 0;
        float t = 0.001f * (float)(now - f->tRail), s = V * t; if (fabsf(s) > f->rEnd) s = copysignf(f->rEnd, s);
        turned(f->rd, 0.5f * f->rW * t, p); p[0] = f->rx + p[0] * s; p[1] = f->ry + p[1] * s;       /* in a bend: along its chord */
        turned(f->rd, f->rW * (t - 0.5f * dt), d); dx = d[0]; dy = d[1];
    }
    else {
        float l = sqrtf(dx * dx + dy * dy); if (!(l > 1e-3f) || !isfinite(l)) return;
        dx /= l; dy /= l; f->noseTo = atan2f(dy, dx);
        if (fabsf(f->rV) > 30.f) stop_spot(f, c[0], c[1]);
        f->rV = f->rA = 0; p[0] = f->rx; p[1] = f->ry;
    }
    int seen = !f->noseOn;                                      /* its nose is read from the hull just now: that has this tick's turn already, and stands still against the heading it is turned with */
    if (seen) { float h[2] = { dx, dy }; heading_of(&F32(ent, ENT_MAT), h); f->psi = atan2f(h[1], h[0]); f->psiV = clampf(f->turn, -f->yawMax, f->yawMax); f->headV = !go && fabsf(wrap_pi(f->psi - atan2f(dy, dx))) < 0.05f ? f->psiV : 0; }
    float dir[2] = { dx, dy }, np[2] = { c[0] - f->aside[0], c[1] - f->aside[1] }, v[2] = { f->vx - f->asideV[0], f->vy - f->asideV[1] }, brake = 1.3f * 1e6f * F32(ch, CH_BRAKE);        /* flown as if it had its path to itself; the shift for the others comes on top */
    if (go) {
        if (now - f->tRail > 2 * quant_ms()) soon_rest(f, p[0] + f->aside[0], p[1] + f->aside[1], V * dx, V * dy);
        make_way(f, ch, c[0], c[1], dt);
    }
    follow(f, p, dir, V, f->rV0, brake, dt, np, v);
    float ox = np[0] - p[0], oy = np[1] - p[1];
    if (V == 0 && v[0] * v[0] + v[1] * v[1] < 0.01f && ox * ox + oy * oy < 1e-4f) { np[0] = p[0]; np[1] = p[1]; v[0] = v[1] = 0; }    /* held up: exactly at rest */
    np[0] += f->aside[0]; np[1] += f->aside[1]; v[0] += f->asideV[0]; v[1] += f->asideV[1];
    if (!go) {                                                  /* to the spot where it will hang: no faster than it gets over what stands there */
        float s = sqrtf(v[0] * v[0] + v[1] * v[1]), lim = climb_speed(f), lo = sqrtf(f->vx * f->vx + f->vy * f->vy) - brake * dt;
        if (lim < lo) lim = lo;
        if (s > lim && s > 1.f) { s = lim / s; v[0] *= s; v[1] *= s; np[0] = c[0] + (np[0] - c[0]) * s; np[1] = c[1] + (np[1] - c[1]) * s; }
    }
    f->ax = (v[0] - f->vx) / dt; f->ay = (v[1] - f->vy) / dt; f->vx = v[0]; f->vy = v[1];
    if (go) nose_step(f, f->noseTo, dt);
    else { nose_home(f, seen ? dir : old, dir, dt); if (!f->turns) f->noseOn = 1; }         /* a player may have it by now and turn it on the spot: the heading takes the nose along. It stays on until the flyer hangs there, see glide() */
    f->rV0 = V; f->tMove = now;
    f->looked = go; own_move(f, ch, np, dir, V * dt); f->looked = 0;
}

/* slot 67: one step along the path. Its MoveTo comes back to hk_moveto with the path point */
static int hk_rail(void *ch, void *mv, int mode)
{
    Flyer *f = FLYER(ch); Rail r;
    if (mode != 1 && f->init && f->falling) return 5;           /* shot down: the order has failed */
    if (mode == 1) f->told = f->bend = 0;
    if (mode == 1 && f->halt && f->noseOn) { F32(ch, CH_DIR) = cosf(f->psi); F32(ch, CH_DIR + 4) = sinf(f->psi); }        /* the order ends while it shoots: the nose stays on the enemy */
    if (mode == 1 && f->toPost && f->railOn && PTR(ch, CH_ENT)) place_done(f, PTR(ch, CH_ENT), f->rx, f->ry);       /* the order ends: before the brain looks for something to do */
    if (mode == 1 || !PTR(ch, CH_ENT) || !f->init || f->landed || f->away || !rail_open(mv, &r)) return f->o_rail(ch, mv, mode);
    if (f->slide <= 0) {                                        /* the engine's own way of moving */
        f->vx = f->vy = 0; off_rail(f);
        f->plain = 1; int e = f->o_rail(ch, mv, mode); f->plain = 0;
        return e;
    }
    rail_unstop(&r);
    if (!r.seg && r.t == 0) {                                   /* a new path (a new order, or a new goal put into the running one) */
        float d[2], own[2] = { f->vx, f->vy }, v = sqrtf(f->vx * f->vx + f->vy * f->vy), s = F32(ch, CH_SPEED) * 1000.f, V = fabsf(s);
        uint8_t *g = PTR(rail_el(&r, 0), EL_SEG); int back = U32(g, SG_WAY) == 1; seg_heading(g, 0, d); if (back) { d[0] = -d[0]; d[1] = -d[1]; }         /* tail first */
        if (v > 5.f && V > 0) {                                 /* off in another direction than it flies: the point starts slower, the flyer swings round */
            float a = turn_between(own, d), c = v * cosf(a), k = f->turnV > 0 ? corner_speed(f, a) : 0;
            if (k > c) c = k;
            if (c < V) V = c;
        }
        if (U32(ch, CH_GEAR) != (uint32_t)back) V = -V;         /* flown backwards by hand just now: here the engine changes the gear, which turns the speed round, and one below 0 it takes for none */
        if (V != s) F32(ch, CH_SPEED) = V * 0.001f;
    }
    f->mv = mv; f->railHit = 0; f->engTick = f->nTick;
    int start = !r.seg && r.t == 0 && (mode == 0 || mode == 3 || F32(ch, CH_SPEED) != 0);      /* 2 waits, 4 brakes: as long as it stands at the start of its path it has not started */
    if (start) { f->rescan = 1; f->aside[0] = f->aside[1] = 0; }        /* the new path begins where it is */
    float gd[2], end[2] = { NAN, NAN }; if (start) rail_ahead(&r, 1e9f, gd, end);
    int ret = f->o_rail(ch, mv, mode);
    if (!f->railHit && !f->falling && !f->landed) {
        rail_note(f, ch, NULL, NULL, 0);                        /* waiting, turning: the point stands still, the flyer need not */
        if (start && ret == 6 && isfinite(end[0]) && isfinite(end[1])) { f->rx = end[0]; f->ry = end[1]; f->rV = f->rV0 = f->rA = f->rW = 0; F32(ch, CH_SPEED) = 0; }      /* clicked as it passed over the spot: the path is shorter than a step and done at once (6; an order that may not work gives 5) */
    }
    f->mv = NULL;
    if (start) f->rA = f->rW = 0;
    if (f->railHit) f->rEnd = ret == 3 && rail_open(mv, &r) ? F32(rail_el(&r, (size_t)r.seg), EL_STOP) - F32(mv, MV_S) : 0;
    if (!(f->rEnd >= 0)) f->rEnd = 0;
    if (ret == 3 && (mode == 0 || mode == 3) && F32(ch, CH_SPEED) == 0 && !*((uint8_t *)ch + CH_PIVOT) && rail_open(mv, &r)) {   /* rounding: the distance is used up a hair before the piece's end, the engine would wait there for ever */
        uint8_t *e = rail_el(&r, (size_t)r.seg);
        if (F32(e, EL_STOP) - F32(mv, MV_S) <= 0.f && r.t < 1.f) {
            F32(mv, MV_S) = F32(e, EL_STOP);
            if ((size_t)r.seg + 1 < r.n) { U32(mv, MV_SEG) = (uint32_t)r.seg + 1; F32(mv, MV_T) = 0; } else F32(mv, MV_T) = 1.f;
        }
    }
    return ret;
}

/* slot 74: the path's speed this tick; slower into tight arcs and corners */
static void hk_speed(void *ch, float left)
{
    Flyer *f = FLYER(ch); Rail r;
    float v0 = fabsf(F32(ch, CH_SPEED)) * 1000.f;
    f->o_speed(ch, left);
    if (!f->mv || !rail_open(f->mv, &r)) return;
    float v = F32(ch, CH_SPEED) * 1000.f, b = 1e6f * F32(ch, CH_BRAKE);
    if (!(b > 1.f)) return;
    float lim = rail_limit(f, &r, fabsf(v), 0.9f * b), up = climb_speed(f), lo = v0 - b * quant_ms() * 0.001f;
    if (up < lim) lim = up;
    if (f->railOn) {                                            /* far behind (a soft FlightForce, a fast unit): the path point waits for it */
        float c[3]; spot_of(f, PTR(ch, CH_ENT), c); c[0] -= f->rx + f->aside[0]; c[1] -= f->ry + f->aside[1];
        up = fabsf(v) * clampf(1.25f - sqrtf(c[0] * c[0] + c[1] * c[1]) / (240.f + 2.f * f->slide * fabsf(v)), 0, 1.f);
        if (up < lim) lim = up;
    }
    if (lim < lo) lim = lo;
    if (fabsf(v) > lim) { F32(ch, CH_SPEED) = copysignf(lim, v) * 0.001f; U32(ch, CH_EVT) |= 8; }
}

/* The engine makes a unit's ground area from what reaches into 8 to 24 units over the ground. Made up here it gets one only with the def's prop
   obstacle_ignore_height or an {Obstacle} of its own, and the engine reads it without a question when it writes the unit's way into the traffic list: null read, crash */
static int no_area(void *ch) { void *ent = PTR(ch, CH_ENT); return ent && f_area && !f_area(ent); }
/* slots 17 and 18: an order's progress, sent to the clients every 150 ms: facing, speed, turning. Nothing else tells them how a unit stands as long as its order runs. While it waits the facing is
   where its nose is to point, twice as long. So a client knows, too, that it waits: that comes once, and a copy of the order that begins in the same quant takes it back (0x90B62D) */
static void hk_tell(void *ch, void *out)
{
    Flyer *f = FLYER(ch); float d[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) }, a = held_nose(f); int waits = U32(ch, CH_ORDER) >= 3 && f->init && f->railOn && isfinite(a);
    if (waits) { F32(ch, CH_DIR) = 2.f * cosf(a); F32(ch, CH_DIR + 4) = 2.f * sinf(a); }
    f->o_tell(ch, out);
    if (waits) { F32(ch, CH_DIR) = d[0]; F32(ch, CH_DIR + 4) = d[1]; }
}
static void hk_hear(void *ch, void *in)
{
    Flyer *f = FLYER(ch); float d[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) };
    f->o_hear(ch, in);
    float x = F32(ch, CH_DIR), y = F32(ch, CH_DIR + 4); if (!(x * x + y * y > 2.f)) return;
    f->holdTo = atan2f(y, x); f->told = 1; F32(ch, CH_DIR) = d[0]; F32(ch, CH_DIR + 4) = d[1];
    if (U32(ch, CH_ORDER) == 2) U32(ch, CH_ORDER) = F32(ch, CH_SPEED) != 0 ? 3 : 4;
}
/* slot 69: the way ahead for the traffic list. Flyers keep out of it: the engine would stop them in the air for each other, whatever their height */
static void hk_route(void *ch, void *cursor) { Flyer *f = FLYER(ch); if ((f->slide <= 0 || f->gap < 0) && !no_area(ch)) f->o_route(ch, cursor); }

/* slot 66: the path of an order is made here (simulation thread; other machines get the finished pieces). Its curves: TurnRadius from rest,
   WideTurn at full speed, no wider than its shortest leg and its bends have room for: the engine leaves a corner sharp when the arc does not
   fit (LEG_PART and BEND_PART are measured). pts: the goal first, the unit's own spot last */
#define LEG_PART  0.35f
#define BEND_PART 0.25f
/* would a circle of that radius, to either side of where it is, reach over the edge of the map? */
static int over_edge(void *ch, const float *p, float r)
{
    for (int i = 0; i < 4; i++) {
        float ox = i < 2 ? 1.f - 2.f * i : 0, oy = i < 2 ? 0 : 5.f - 2.f * i, s = r * (1.f + fabsf(F32(ch, CH_DIR) * oy - F32(ch, CH_DIR + 4) * ox)), q[2] = { p[0] + s * ox, p[1] + s * oy };
        if (at_border(ch, q, p)) return 1;
    }
    return 0;
}
static float turn_radius(const Flyer *f, void *ch, void *pts)
{
    const float *b = (const float *)PTR(pts, 0), *e = (const float *)PTR(pts, 8);
    float r0 = F32(ch, CH_RADIUS), top = f->vTop, k = top > 1.f ? (f->vx * f->vx + f->vy * f->vy) / (top * top) : 0, room = 1e9f, was = 0, d[2] = { 0, 0 }, wide = wide_of(f);
    if (wide <= r0 || !b || e - b < 6 || e - b > 3 * 4096) return r0;
    for (const float *p = e - 3; p > b; p -= 3) {
        float g[2] = { p[-3] - p[0], p[-2] - p[1] }, l = sqrtf(g[0] * g[0] + g[1] * g[1]);
        if (!(l > 1.f)) continue;
        if (was == 0) {                                         /* out of its own heading. From rest: wide only if it goes ahead */
            float a = fabsf(turn_between(&F32(ch, CH_DIR), g)), ahead = clampf(2.f - a / (30.f * DEG), 0, 1.f), s = a < 1.57f ? sinf(a) : 1.f;
            if (k < ahead) k = ahead;
            if (e - b == 6) { if (s * room > LEG_PART * l) room = LEG_PART * l / s; break; }      /* one leg: a small turn has room enough */
        } else {
            float t = tanf(0.5f * clampf(fabsf(turn_between(d, g)), 0, 3.1f)), h = BEND_PART * (was < l ? was : l);
            if (t * room > h) room = h / t;
        }
        if (LEG_PART * l < room) room = LEG_PART * l;
        was = l; d[0] = g[0]; d[1] = g[1];
    }
    float r = r0 + (wide - r0) * clampf(k, 0, 1.f);
    if (r > room) r = room;
    while (r > r0 && over_edge(ch, e - 3, r)) r *= 0.8f;        /* close to the edge of the map: a tighter turn */
    return r > r0 ? r : r0;
}
/* the price of a path does not know the edge of the map: does this one go over it, though its goal lies inside? */
static int path_leaves(void *ch, const uint8_t *out, const float *own, const float *goal)
{
    Rail r = { (uint8_t **)PTR(out, 8), *(const size_t *)(out + 0x10), *(const size_t *)(out + 0x18), *(const size_t *)(out + 0x20), 0, 0 }; float p[2] = { goal[0], goal[1] };
    if (!f_bound || !r.map || !r.cap || r.n > 64 || at_border(ch, p, own)) return 0;
    for (size_t i = 0; i < r.n; i++) for (int j = 1; j < 9; j++) { float v[4] = { 0, 0, 0, 0 }; uint8_t *g = PTR(rail_el(&r, i), EL_SEG); ((SegFn)VT(g)[6])(g, j * 0.125f, v); if (at_border(ch, v, own)) return 1; }
    return 0;
}
static void *build_path(void *ch, void *pts, void *out, int flag)
{
    Flyer *f = FLYER(ch); const uint8_t *ent = PTR(ch, CH_ENT);
    if (f->noBack) U32(ch, CH_FLAGS) = (U32(ch, CH_FLAGS) | 0x80) & ~0x40u;      /* 0x40: an order to drive backwards; with both bits the engine builds no path at all */
    if (!ent || !f->init || f->falling || f->landed || f->slide <= 0 || !PTR(pts, 0) || PTR(pts, 8) - PTR(pts, 0) < 24) return f->o_build(ch, pts, out, flag);
    float *own = (float *)PTR(pts, 8) - 3, *goal = (float *)PTR(pts, 0), was[2] = { own[0], own[1] }, to[2] = { goal[0], goal[1] }, r0 = F32(ch, CH_RADIUS), c[3];
    own_place(f, ch, goal);
    f->vTop = 1000.f * F32(ch, CH_FAST);
    /* clicks in quick succession: a step or two of each path is all it flies. It turns on from where the last one had come to, not from where that one began */
    if (f->keepV > 15.f && !U32(ch, CH_MANUAL) && sim_now() - f->tRail <= 4 * quant_ms() && f->rh[0] * F32(ch, CH_DIR) + f->rh[1] * F32(ch, CH_DIR + 4) > 0.7f) { F32(ch, CH_DIR) = f->rh[0]; F32(ch, CH_DIR + 4) = f->rh[1]; }
    /* its last order had just begun: the heading is that path's already, the hull still looks where it did. While it is slow the new path starts from whichever is nearer to its first leg */
    float hd[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) }, nose[2] = { cosf(f->psi), sinf(f->psi) }, leg[2] = { own[-3] - own[0], own[-2] - own[1] }, slowV = fminf(60.f, 0.33f * f->vTop);
    if (f->noseOn && f->vx * f->vx + f->vy * f->vy < slowV * slowV && fabsf(turn_between(nose, leg)) < fabsf(turn_between(hd, leg)) + 0.5f) { F32(ch, CH_DIR) = nose[0]; F32(ch, CH_DIR + 4) = nose[1]; }
    /* flown backwards by hand just now, and to somewhere behind it: on the way it flies, the nose comes round */
    float v = sqrtf(f->vx * f->vx + f->vy * f->vy), go[2] = { f->vx, f->vy };
    if (v > 15.f && !f->noseOn && go[0] * hd[0] + go[1] * hd[1] < -0.7f * v && fabsf(turn_between(go, leg)) < fabsf(turn_between(hd, leg))) { F32(ch, CH_DIR) = go[0] / v; F32(ch, CH_DIR + 4) = go[1] / v; }
    float pivot = f->pivot, slow = 0.55f * f->vTop, tight = slow > 1.f && r0 > slow ? slow : r0;         /* slow, with a wide TurnRadius: a tighter arc, or it flies a loop of 30 m or stops for the turn. The drone's is 100 at 188 units/s */
    F32(ch, CH_RADIUS) = tight; F32(ch, CH_RADIUS) = turn_radius(f, ch, pts);
    spot_of(f, ent, c);                                         /* it starts where the unit is now: the search began a tick or two ago, at the origin of the leaning one */
    if ((c[0] - own[0]) * (c[0] - own[0]) + (c[1] - own[1]) * (c[1] - own[1]) < 10000.f) { own[0] = c[0]; own[1] = c[1]; }
    void *ret = f->o_build(ch, pts, out, flag);
    if (out && PTR(out, 0x20) && PTR(pts, 8) - PTR(pts, 0) == 24 && f->pivot > 0 && path_leaves(ch, out, own, (const float *)PTR(pts, 0))) {       /* like every vehicle there: it turns on the spot (with a tight arc the engine would take that). One goal only, with more the engine adds to out */
        f->pivot = 0; F32(ch, CH_RADIUS) = r0; ret = f->o_build(ch, pts, out, flag);
    }
    if (out && !PTR(out, 0x20)) {                               /* nothing fits from there: tight, then from where the search began. No path at all ends the order */
        F32(ch, CH_RADIUS) = tight; ret = f->o_build(ch, pts, out, flag);
        if (!PTR(out, 0x20)) { own[0] = was[0]; own[1] = was[1]; ret = f->o_build(ch, pts, out, flag); }
    }
    own[0] = was[0]; own[1] = was[1]; goal[0] = to[0]; goal[1] = to[1]; F32(ch, CH_RADIUS) = r0; f->pivot = pivot; F32(ch, CH_DIR) = hd[0]; F32(ch, CH_DIR + 4) = hd[1];
    return ret;
}

/* slot 65: the price of a path with one target. A turn on the spot counts as an arc of PivotCost x radius per half turn, so targets behind
   or beside it are reached on a curve unless they are near: a full circle (6.3 radii) is always dearer. From a standstill it counts 3 radii at
   most: to a target behind it, it leaves at once, straight there, and the nose comes round on the way. The engine's own price for it is in c
   already, 0.0075 a degree like a unit of way */
static float hk_cost(void *ch, void *info)
{
    Flyer *f = FLYER(ch);
    float c = f->o_cost(ch, info), a = F32(info, 0x14), k = clampf(sqrtf(f->vx * f->vx + f->vy * f->vy) / 100.f, 0, 1.f), pivot = f->pivot > 3.f ? 3.f + (f->pivot - 3.f) * k : f->pivot;
    return pivot > 0 && a > 0 && isfinite(c) && isfinite(k) ? c + a * 0.0075f * (pivot * F32(ch, CH_RADIUS) / 3.14159265f - 1.f / DEG) : c;
}

/* slot 76, MoveTo: the engine's move step wants the unit at pos, facing dir, this tick. On a path: a point to stay with (rail_note).
   Flown by hand: the sideways part of the difference fades in with DriftTime, the part along the facing with CoastTime. */
/* how long it flies on when its order is gone. The next one's first step comes in the third quant (0x90E3F0: the path search is handed in, it answers beside the game, the step); in that one the engine brakes, 2 units/s */
static uint32_t keep_ms(void) { uint32_t q = quant_ms(); return 2 * q + q / 2; }
static void hk_moveto(void *ch, const float *pos, const float *dir, float dist)
{
    Flyer *f = FLYER(ch);
    uint8_t *ent = PTR(ch, CH_ENT);
    if (f->init && f->falling && !f->landed) return;            /* the fall is ours */
    f->nMove++; f->mvTick = f->nTick;
    if (f->plain) { engine_move(f, ch, pos, dir, dist); return; }
    if (f->mv && ent && pos && dir) { f->railHit = 1; rail_note(f, ch, pos, dir, dist); return; }
    f->railOn = 0; no_shift(f);
    float sp[3], c[3] = { 0, 0, 0 };
    if (ent && pos) { spot_of(f, ent, c); sp[0] = pos[0] + c[0] - F32(ent, ENT_POS); sp[1] = pos[1] + c[1] - F32(ent, ENT_POS + 4); sp[2] = 0; pos = sp; }     /* the engine steps on from the origin */
    if (!ent || !pos || !dir || !f->init || f->landed) { f->vx = f->vy = 0; f->noseOn = 0; engine_move(f, ch, pos, dir, dist); return; }
    uint32_t now = sim_now(), ms = step_ms(now, f->tMove);
    float cx = c[0], cy = c[1], mx = pos[0] - cx, my = pos[1] - cy, dl = dir[0] * dir[0] + dir[1] * dir[1];
    if (!isfinite(mx) || !isfinite(my) || !isfinite(dl) || dl < 1e-5f || mx * mx + my * my > 250000.f) {
        f->vx = f->vy = 0; f->noseOn = 0; f->tMove = now; engine_move(f, ch, pos, dir, dist); return;     /* not a step: a jump */
    }
    if (!ms) { engine_move(f, ch, pos, dir, dist); return; }         /* clock standing still, or a second call in one tick */
    float dt = ms * 0.001f, k = 1.f / sqrtf(dl), d[2] = { dir[0] * k, dir[1] * k }, l[2] = { -d[1], d[0] };
    if (f->keepV > 15.f && !U32(ch, CH_MANUAL) && !U32(ch, CH_ORDER) && !(U32(ch, CH_FLAGS) & 1) && now - f->tRail <= keep_ms()) {
        /* the order is over, a new one may be on its way, see keep_ms(). The engine would brake at every click */
        float was = f->keepV, w = f->rA * f->rV < 0 ? was - fabsf(f->rA) * dt : was, lim = climb_speed(f), lo = was - 1e6f * F32(ch, CH_BRAKE) * dt;     /* it was braking for its goal, or it is too low for what is ahead: it goes on with that */
        if (lim < lo) lim = lo;
        if (w > lim) w = lim;
        if (w < 0) w = 0;
        float vx = f->vx * w / was, vy = f->vy * w / was, np[2] = { cx + 0.5f * (f->vx + vx) * dt, cy + 0.5f * (f->vy + vy) * dt };
        if (!at_border(ch, np, c)) {
            F32(ch, CH_SPEED) = w * 0.001f; f->ax = (vx - f->vx) / dt; f->ay = (vy - f->vy) / dt; f->vx = vx; f->vy = vy; f->keepV = w; f->tMove = now;
            if (f->noseOn) nose_rest(f, dt);
            f->looked = 2; f->leans = 0; own_move(f, ch, np, dir, dist); f->looked = 0; return;
        }
    }
    if (U32(ch, CH_MANUAL) && fabsf(dist) > 0.05f && mx * mx + my * my < 0.04f * dist * dist) F32(ch, CH_SPEED) = 0;      /* put back at the border: the engine's speed would stay */
    float top = sqrtf(mx * mx + my * my) / dt;
    if (f->side != 0) {                                         /* and sideways, by key. Both together no faster than it can fly */
        float sx = l[0] * f->side * dt, sy = l[1] * f->side * dt, run = top;
        mx += sx; my += sy; sp[0] += sx; sp[1] += sy; top = fmaxf(run, fminf(sqrtf(mx * mx + my * my) / dt, f->vTop));
    }
    if (U32(ch, CH_MANUAL)) { float w = sqrtf(mx * mx + my * my); if (w > 0.5f * dt) { f->wish[0] = mx / w; f->wish[1] = my / w; } }
    float ex = mx / dt - f->vx, ey = my / dt - f->vy, ef = ex * d[0] + ey * d[1], el = ex * l[0] + ey * l[1];
    float aF = f->coast > 0 ? 1.f - expf(-dt / f->coast) : 1.f, aL = f->drift > 0 ? 1.f - expf(-dt / f->drift) : 1.f;
    float gx = d[0] * ef * aF + l[0] * el * aL, gy = d[1] * ef * aF + l[1] * el * aL, g = sqrtf(gx * gx + gy * gy), most = force_of(f) * dt;
    float vx = f->vx, vy = f->vy;
    /* exact first order step: the wanted step less what is still missing x its time constant */
    float sF = ef * aF * f->coast, sL = el * aL * f->drift, np[2] = { pos[0] - d[0] * sF - l[0] * sL, pos[1] - d[1] * sF - l[1] * sL };
    if (!U32(ch, CH_MANUAL) && most > 0 && g > most) {          /* the engine brakes it, its order was broken off in a swing: no harder than FlightForce */
        gx *= most / g; gy *= most / g; np[0] = cx + (vx + 0.5f * gx) * dt; np[1] = cy + (vy + 0.5f * gy) * dt;
    }
    f->vx += gx; f->vy += gy;
    float v = sqrtf(f->vx * f->vx + f->vy * f->vy), was = sqrtf(vx * vx + vy * vy), lim = climb_speed(f), lo = was - 1e6f * F32(ch, CH_BRAKE) * dt, q = 1.f;
    if (was > top) top = f->side != 0 ? fmaxf(top, was - f->brk * dt) : was;
    if (lim < lo) lim = lo;
    if (v > lim && v > 1.f) {                                   /* too low for what is ahead: slower until it is up */
        float s = lim * 0.001f; q = lim / v;
        if (fabsf(F32(ch, CH_SPEED)) > s) F32(ch, CH_SPEED) = copysignf(s, F32(ch, CH_SPEED));
    } else if (v > top) q = top / v;                            /* sliding in a turn it gets no faster than the engine flies */
    f->vx *= q; f->vy *= q; np[0] = cx + (np[0] - cx) * q; np[1] = cy + (np[1] - cy) * q;
    if (f->side != 0) { along_edge(f, ch, np, c); if (np[0] == cx && np[1] == cy) F32(ch, CH_SPEED) = 0; }
    else if (at_border(ch, np, c)) {                            /* slid against it: along its nose it may go on */
        nose_only(f, d); float on[2] = { cx + f->vx * dt, cy + f->vy * dt };
        if (at_border(ch, on, c)) { f->vx = f->vy = 0; F32(ch, CH_SPEED) = 0; } else { np[0] = on[0]; np[1] = on[1]; }
    }
    f->ax = (f->vx - vx) / dt; f->ay = (f->vy - vy) / dt;
    if (f->noseOn) nose_home(f, f->headOk ? f->headWas : &F32(ch, CH_DIR), d, dt);
    if (f->headOk) memcpy(f->headWas, d, 8);
    f->tMove = now;
    own_move(f, ch, np, dir, dist);
}

/* ---- the tick ---------------------------------------------------------------------- */
static int flyer_settled(const Flyer *f)
{
    return !f->railOn && !f->noseOn && !f->updown && f->side == 0 && f->vx == 0 && f->vy == 0 && f->speed < 1.f && fabsf(f->bank) < 0.003f && fabsf(f->pitch) < 0.003f && fabsf(f->bankV) + fabsf(f->pitchV) < 0.02f
        && (f->held || fabsf(f->h - (f->ground + altitude(f))) < (f->corr && f->role != BY_HAND ? 3.f : 0.25f));
}

/* It is on its way back from another height and a player steers it: it holds the one it has, where it comes to rest without coming back, and goes on from there. After an order, which has taken back a height set by
   key, as soon as he takes it over: nothing sinks away under his hands, and where a machine never saw that order (its start and end in one packet), the others are near enough for by_pilot(). After a load or a blow
   with his first key for the height; until then it goes back to its level by itself */
static void hold_height(Flyer *f)
{
    float r = f->h + f->vz * f->smooth / 2.15f - f->ground - altitude(f); r = f->lost > 0 ? clampf(r, 0, f->lost) : clampf(r, f->lost, 0);
    if (r != 0 && sim_now() - f->tLost < 10000) { raise_by(f, r); f->keyed = 1; }
    f->lost = 0; f->lostKey = 0;
}

/* go on from the pose the entity really has: its first tick, back from physics or a carrier, back in the air */
static void adopt(Flyer *f, void *ch, uint8_t *ent, int fall, int down, uint32_t now)
{
    heading_of(&F32(ent, ENT_MAT), &F32(ch, CH_DIR));           /* the physics leaves the leaned forward row there */
    float p[3], z, d[3] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4), 0 }, m[12];
    if (!fall) hull_measure(f, ent);
    f->leanK = fall || U32(ch, CH_MANUAL) ? 0.f : 1.f;
    memcpy(f->up, ent + ENT_MAT + 0x18, 12); upright_at(down ? 0 : f->leanK * f->leanH, ent, f->up, p); z = p[2]; p[2] = 0;
    ground_fit(f, ch, m, p, d);
    float g0 = isfinite(m[11]) ? m[11] : z;
    if (!fall) g0 = surface_at(p[0], p[1], g0);
    f->num = o_num ? U16(ent, o_num) : 0; soon_rest(f, p[0], p[1], 0, 0); int steers = f->keyed && f->role == BY_HAND && U32(ch, CH_MANUAL); f->raise = f->side = f->keyV = 0; f->updown = f->keyed = f->keyWas = 0; f->tLeft = now - 60000;
    f->lift = f->spread > 0 && o_num ? f->spread * ((float)((U16(ent, o_num) * 2654435761u) >> 16) / 32767.5f - 1.f) : 0;     /* the same on every machine */
    f->px = p[0]; f->py = p[1]; f->h = f->hold = z; f->g0 = g0; f->ground = g0; f->yaw = atan2f(d[1], d[0]);
    lean_of(&F32(ent, ENT_MAT + 0x18), d[0], d[1], &f->bank, &f->pitch);
    f->vx = f->vy = f->vz = f->ax = f->ay = f->speed = f->yawRate = f->turn = f->accel = f->gain = f->nearG = f->bankV = f->pitchV = 0;
    off_rail(f); f->psiV = f->headV = 0; f->corr = f->held = f->led = 0; f->tCorr = now - 60000; f->shoved = 0; f->tDry = f->tHalt = now - 60000; f->init = f->rise = 1;
    f->falling = fall; f->landed = down || (fall && fabsf(z - g0) < 0.1f); f->fallL = z - g0 > 1.f ? z - g0 : 1.f;
    f->phys = down && (fabsf(z - g0) > 1.f || fabsf(f->bank) > 0.1f || fabsf(f->pitch) > 0.1f || F32(ent, ENT_MAT + 0x20) < 0.9f);
    f->tLast = f->tMove = f->tFall = fall ? now - quant_ms() : now; f->fallZ = z;
    if (fall) return;
    Course c = course_of(f, p[0], p[1], d[0], d[1], 0);
    scan(f, &c, ent, g0, now);
    Level l; f->ground = flight_level(f, &c, g0, &l) - altitude(f); f->tLand = now;
    if (f->nTick < 2 && f->nTop + f->nSoil && f->ground + altitude(f) > f->h + 20.f) f->h = f->hold = f->ground + altitude(f);      /* loaded or made where a house stands: over it at once. A save does not hold its height */
    f->lost = f->h - f->ground - altitude(f); f->lostKey = 0; f->tLost = now; if (f->lost < 20.f) f->lost = 0;       /* too low it comes up by itself */
    if (steers) hold_height(f);
}

/* loaded with the skeleton of a wreck: saved in mid-fall, it falls on. It hangs over the ground, leaning no more than it can in flight, and nothing solid ends at its underside: the physics may have laid it on a roof */
static int hangs(Flyer *f, void *ch, uint8_t *ent, float x, float y, float z)
{
    float m[12], d[3] = { 1, 0, 0 }, p[3] = { x, y, 0 }; heading_of(&F32(ent, ENT_MAT), d); ground_fit(f, ch, m, p, d);
    if (!(z - m[11] > 10.f) || !(F32(ent, ENT_MAT + 0x20) > (U32(ent, ENT_FLAGS) & 0x20 ? 0.95f : fminf(0.8f, 0.97f * cosf(f->bankMax) * cosf(f->pitchMax))))) return 0;
    hull_measure(f, ent); z += f->hLow;
    int n = solids_collect(ent, x, y, 1.f, 0, 30.f, 30.f, 30.f, z - 15.f, SOLID_UNITS, g_box, N_BOX);
    for (int i = 0; i < n; i++) if (g_box[i].top < z + 15.f) return 0;
    return n >= 0;
}

static int under_way(const Flyer *f, void *ch, uint32_t now) { return f->railOn && U32(ch, CH_ORDER) >= 2 && now - f->tRail <= FLY_ON && !(U32(ch, CH_FLAGS) & 1); }
/* its own step: along the path of its order. By hand: sideways, as long as the keys for that are held. Without either the rest of its way: to the path's last point, else to a halt; the nose goes back to the engine's heading (old: that before the engine's tick, a key may turn it on the spot) */
static void glide(Flyer *f, void *ch, const float *old)
{
    const uint8_t *ent = PTR(ch, CH_ENT);
    uint32_t now = sim_now(), ms = step_ms(now, f->tMove); float c[3]; spot_of(f, ent, c);
    int go = under_way(f, ch, now);
    float ex = c[0], ey = c[1], d[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) };
    if (!ms) return;
    f->nCoast++; f->settling = 1; if (U32(ch, CH_ORDER) >= 2 && !go) f->nCoastOrder++;
    if (f->railOn) {
        /* the last half centimetre, to the hair, at 1 unit/s: the spring gets ever slower, and far out on the map its steps are soon too small for the numbers there (res): it would stop beside its spot */
        float gx = f->rx - ex, gy = f->ry - ey, v2 = f->vx * f->vx + f->vy * f->vy, res = 2.4e-7f * (fabsf(ex) + fabsf(ey)), l = 0.001f * ms * sqrtf(v2) < res ? 1.f : 0.1f;
        if (!go && f->tAside != now && fabsf(f->rV) <= 30.f && gx * gx + gy * gy < l * l && v2 < 0.25f && f->noseOn && fabsf(wrap_pi(f->psi - atan2f(old[1], old[0]))) < 0.002f) {
            float s = fmaxf(0.001f * ms, res); l = sqrtf(gx * gx + gy * gy); nose_home(f, old, d, 0.001f * ms); f->noseOn = 1;
            if (l <= s) { off_rail(f); f->noseOn = f->turns; c[0] = f->rx; c[1] = f->ry; } else { c[0] += s / l * gx; c[1] += s / l * gy; }
            f->vx = f->vy = f->ax = f->ay = 0; f->tMove = now; f_place(ch, c, d, 0); tell_velocity(f, ch);
        } else rail_fly(f, ch, go, old);
    } else {
        float dt = ms * 0.001f, tau = f->drift > f->coast ? f->drift : f->coast, k, sx, sy, u[2] = { -d[1] * f->side, d[0] * f->side }, was[2] = { f->vx, f->vy };
        if (tau < 0.05f) tau = 0.05f;
        k = expf(-dt / tau); sx = u[0] * dt + (f->vx - u[0]) * tau * (1.f - k); sy = u[1] * dt + (f->vy - u[1]) * tau * (1.f - k); f->vx = u[0] + (f->vx - u[0]) * k; f->vy = u[1] + (f->vy - u[1]) * k; f->tMove = now;
        if (f->side != 0) {                                     /* too low for what is there: slower until it is up, as in hk_moveto() */
            for (int i = 0; i < 2; i++) f->wish[i] = u[i] / fabsf(f->side);
            float v = sqrtf(f->vx * f->vx + f->vy * f->vy), lim = fmaxf(climb_speed(f), sqrtf(was[0] * was[0] + was[1] * was[1]) - f->brk * dt);
            if (v > lim && v > 1.f) { lim /= v; f->vx *= lim; f->vy *= lim; sx *= lim; sy *= lim; }
        }
        float np[2] = { ex + sx, ey + sy }; along_edge(f, ch, np, c);
        f->ax = (f->vx - was[0]) / dt; f->ay = (f->vy - was[1]) / dt;
        if (f->noseOn) nose_home(f, old, d, dt);
        if (f->side == 0 && f->vx * f->vx + f->vy * f->vy < 1.f) { f->vx = f->vy = 0; f_place(ch, c, d, 0); tell_velocity(f, ch); }    /* under 5 cm/s: at rest */
        else own_move(f, ch, np, d, 0.f);
    }
    f->settling = 0;
}

/* shot down: on along its own course, slower over the fall, down in FallTime or by gravity */
static void fall_step(Flyer *f, void *ch)
{
    const uint8_t *ent = PTR(ch, CH_ENT);
    uint32_t now = sim_now(), ms = step_ms(now, f->tMove); float c[3]; spot_of(f, ent, c);
    float ex = c[0], ey = c[1], d[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) };
    if (!ms) return;
    f->tMove = now; f->settling = 1;
    if (f->psiV != 0) { f->psi = atan2f(d[1], d[0]); nose_rest(f, 0.001f * ms); F32(ch, CH_DIR) = d[0] = cosf(f->psi); F32(ch, CH_DIR + 4) = d[1] = sinf(f->psi); }
    if (f->vx * f->vx + f->vy * f->vy < 1.f) { f->vx = f->vy = 0; float p[2] = { ex, ey }; f_place(ch, p, d, 0); tell_velocity(f, ch); }
    else {
        float dt = ms * 0.001f, tau = f->slowT > 0 ? f->slowT : f->fallT > 0 ? 0.6f * f->fallT : 0.8f, k = expf(-dt / tau), np[2] = { ex + f->vx * tau * (1.f - k), ey + f->vy * tau * (1.f - k) };
        f->vx *= k; f->vy *= k;
        if (f->stays) { f_place(ch, np, d, 0); if (f->landed) f->vx = f->vy = 0; tell_velocity(f, ch); }        /* hundreds of metres up and fast: nothing on the ground stops it, nor the edge of the map */
        else own_move(f, ch, np, d, 0.f);
    }
    f->settling = 0;
}

/* A client's flyer at rest is where the netcode puts it. Beyond 100 units it drags it to 100 units from the server's spot, and if rounding leaves
   that a hair too much, it stays there: a little nearer and it is pulled on. It leans it too, about its origin and quicker than it moves it: the
   hull would swing the wrong way. Here it turns about the hull, and that is its lean now, else it would snap upright in the moment it makes room */
static void net_nudge(uint8_t *ent)
{
    float *p = &F32(ent, ENT_POS), d[3], l = 0;
    if (!o_rec || !*(ent + o_rec)) return;
    for (int i = 0; i < 3; i++) { d[i] = F32(ent, o_rec + 4 + 4 * i) - p[i]; l += d[i] * d[i]; }
    l = sqrtf(l); if (l > 99.9f && l < 100.1f) for (int i = 0; i < 3; i++) p[i] += d[i] / l;
}
static void net_rest(Flyer *f, uint8_t *ent, const float *dir)
{
    const float *u = &F32(ent, ENT_MAT + 0x18), H = lean_h(f);
    net_nudge(ent);
    if (!(u[2] > 0.5f) || !(fabsf(u[0] - f->up[0]) + fabsf(u[1] - f->up[1]) > 1e-4f) || !isfinite(u[0]) || !isfinite(u[1]) || u[2] > 1.01f) return;
    for (int i = 0; i < 3; i++) F32(ent, ENT_POS + 4 * i) -= H * (u[i] - f->up[i]);
    memcpy(f->up, u, 12); lean_of(u, dir[0], dir[1], &f->bank, &f->pitch); f->bankV = f->pitchV = 0;
}

/* The server's one stands still, but for its height: a client's glides there, not to where it would have come to rest itself. Else the netcode holds it near that
   spot and its own path beside it, for seconds, and as high as a house there asks for. For 0.4 s, that is over two messages: the first one after an
   order says velocity 0 whatever it does */
static int net_first(const Flyer *f, const uint8_t *ent)       /* that first one: this one is in full flight, the server's is not there any more */
{
    const float *r = &F32(ent, o_rec + 4);
    return o_rec && *(ent + o_rec) && r[3] == 0 && r[4] == 0 && r[5] == 0 && f->vx * f->vx + f->vy * f->vy > 900.f;
}
/* The record holds the server's ORIGIN, and that swings under the hull as long as it leans: 13 units at 15 degrees. Its pose is there too, a quaternion
   (w, x, y, z; 0x5E5710 makes the rows of it): so this is where its hull is, and with the hull's own speed where that comes to rest. 0 = the record does not say */
static int net_spot(const Flyer *f, const uint8_t *ent, float *p)
{
    const float *r = &F32(ent, o_rec + 4), *w = r + 6, *q = r + 10, L = f->leanH;
    if (!o_rec || !*(ent + o_rec)) return 0;
    float u[3] = { 2.f * (q[0] * q[2] + q[1] * q[3]), 2.f * (q[2] * q[3] - q[0] * q[1]), 2.f * (q[0] * q[0] + q[3] * q[3]) - 1.f };
    float vx = 1000.f * (r[3] + L * (w[1] * u[2] - w[2] * u[1])), vy = 1000.f * (r[4] + L * (w[2] * u[0] - w[0] * u[2])), v = sqrtf(vx * vx + vy * vy);
    if (!(u[2] > 0.5f && u[2] < 1.01f) || !isfinite(r[0]) || !isfinite(r[1]) || !(v < 1000.f) || net_first(f, ent)) return 0;
    float F = force_of(f), T = f->slide > 0.02f ? f->slide : 0.02f; if (F > 0 && v / F > T) T = v / F;
    p[0] = r[0] + L * u[0] + 0.5f * T * vx; p[1] = r[1] + L * u[1] + 0.5f * T * vy;
    return 1;
}
static void net_goal(Flyer *f, const uint8_t *ent, uint32_t now)
{
    if (!o_rec) return;
    const float *r = &F32(ent, o_rec + 4); float s[2];          /* its spot | its velocity in units per ms */
    if (net_spot(f, ent, s)) { f->rx = s[0]; f->ry = s[1]; }
    if (!*(ent + o_rec) || r[0] != f->still[0] || r[1] != f->still[1] || !(fabsf(r[3]) + fabsf(r[4]) < 1e-4f)) { f->still[0] = r[0]; f->still[1] = r[1]; f->tStill = now; }
    else if (now - f->tStill > 400 && isfinite(r[0]) && isfinite(r[1])) { f->rx = r[0]; f->ry = r[1]; }
}

/* And how high it hangs there: beside the server's spot a client's one can have another house under it, and hung on it or in it for seconds. Higher up it is
   that the server's one stands or climbs: it goes along. Lower: once it is there. Then all the way, or it bobs where its own level takes over again; and there
   it stays when the server's one does */
static void net_level(Flyer *f, const uint8_t *ent)
{
    const float *r = &F32(ent, o_rec + 4), x = r[0] - F32(ent, ENT_POS), y = r[1] - F32(ent, ENT_POS + 4), up = r[2] - f->h;      /* its spot | its velocity in units per ms */
    int word = o_rec && *(ent + o_rec) && isfinite(r[2]), there = x * x + y * y < 64.f, on = (f->netTick && f->nTick - f->netTick < 2) || (f->held && word && fabsf(r[5]) > 5e-3f);
    if (on && f->netNear && fabsf(f->netZ - f->h) < 1.f && (!word || fabsf(r[5]) < 1e-3f) && !f->railOn && f->vx == 0 && f->vy == 0) { f->held = 1; f->hold = f->h; f->vz = 0; return; }
    if (!word) return;
    if ((on && there) || (up > (on ? -8.f : 8.f) ? r[5] > -5e-3f : there && up < -20.f)) { f->netZ = r[2]; f->netV = r[5]; f->netTick = f->nTick; f->netNear = there; f->held = 0; }
}

/* Order in one quant: a client's position correction, this tick (flown by hand: MoveTo comes inside it; on an order the flyer makes its own step here,
   with the path point it was told last), then the order's step: rail_note() only takes the new path point down. */
/* Two guns that turn the hull ({rotate}) and an enemy for each: with nothing else to do the engine turns it for the first gun that asks (0x9AF183), then for the
   other one, to and fro for as long as both live. Here one gun has it for GunHold seconds, 1.5 at most if the hull does not get there; the others wait (their 7 becomes a 5, "takes aim", till the guns'
   next step). The turn itself is an order, too: the first one does not count, those after it do. Or a gun whose man walks would keep the hull for good.
   Nor does it go to a gun whose enemy is out of its reach: the engine gives such a one to a gun with nothing to do (0x9A8315: only the first enemy is measured) */
static float reach_of(uint8_t *gun) { return f_reachOf && PTR(gun, 0xA0) && PTR(gun, 0xB0) ? f_reachOf(gun) : 0; }      /* a gun is given its rows of ammunition, then its magazine (0x81E9D3, 0x81EA26). 0 = not known */
static int too_far(uint8_t *ent, uint8_t *gun)
{
    uint32_t kind = U32(gun, 0xD0); if (!kind || (kind == 1 && !PTR(gun, 0xE0))) return 0;
    const float *t = kind == 1 ? &F32(PTR(gun, 0xE0), ENT_POS) : &F32(gun, 0xD4), *o = &F32(ent, ENT_POS); float R = reach_of(gun), x = t[0] - o[0], y = t[1] - o[1], z = t[2] - o[2];       /* the way the engine measures it, 0x9A82CF */
    return R > 0 && x * x + y * y + z * z > R * R;
}
/* Whoever changes sides, goes down or is out of action comes off the gun by itself (its listener at +0xC8, 0x8534E0). But a wreck can go on as an enemy: the engine gives it to player 0, and
   where he is the enemy one without a crew stays one. What is no unit somebody has told it to shoot at */
static int done_for(const uint8_t *ent, const uint8_t *e) { return (U32(e, SE_KIND) & SE_ACTOR) && ((f_relation && f_relation(ent, e, 1) != 1) || ent_tagged(e, "destroyed")); }
/* a weapon to strike with: tagged veh_melee, GEM Melee's word for a vehicle's. That dll measures its reach itself, from hull to hull */
static int blade(const uint8_t *gun) { const uint8_t *it = o_itemTags ? PTR(gun, 0x98) : NULL; return it && has_name(PTR(it, o_itemTags), PTR(it, o_itemTags + 8), "veh_melee"); }
static void two_guns(Flyer *f, uint8_t *ent, uint8_t *b, uint8_t *arms, uint32_t now)
{
    uint8_t **g, **e, **p, *own = NULL, *ask = NULL; int off = 0, past = 0; uint32_t hold = (uint32_t)(1000.f * f->gunHold);
    if (PTR(b, o_task)) { f->tHas = now; if (f->turned < 2) { f->tGun = now; f->turned = 1; } return; }
    if (f->turned == 1) f->turned = 2;
    g = (uint8_t **)PTR(arms, 0x30); e = (uint8_t **)PTR(arms, 0x38);
    for (p = g; p < e; p++) {
        if (!PTR(*p, 0xA8)) continue;                           /* no aimer: the engine keeps no such gun in its list (0x825110) */
        int q = U32(PTR(*p, 0xA8), 0x18) == 7, gone = !blade(*p) && (too_far(ent, *p) || (U32(*p, 0xD0) == 1 && PTR(*p, 0xE0) && done_for(ent, PTR(*p, 0xE0))));
        if (*p == f->gun) { own = *p; off = q; if (U32(*p, 0xD0) && !gone) f->tHas = now; }
        else if (q && !gone && (!ask || (own && !past))) { ask = *p; past = own != NULL; }       /* the next one after it, else the first: three take turns */
    }
    if (ask && (!own || now - f->tHas > 500 || now - f->tGun > (off && hold > 1500 ? 1500 : hold))) { own = ask; f->tGun = f->tHas = now; f->turned = 0; }
    f->gun = own;
    if (own) for (p = g; p < e; p++) if (*p != own && PTR(*p, 0xA8) && U32(PTR(*p, 0xA8), 0x18) == 7) U32(PTR(*p, 0xA8), 0x18) = 5;
}
/* ---- at range (StandOff) --------------------------------------------------------------
   Which gun is for whom stands in ammo.set, and the engine brings a unit to where that gun reaches. What it does not do is stay there: one the computer leads shoots as it goes and flies on, right over
   its enemies. This one waits, see stand_off(). But one with a weapon to strike with goes in */
static int strikes(const uint8_t *arms) { for (uint8_t **p = (uint8_t **)PTR(arms, 0x30), **e = (uint8_t **)PTR(arms, 0x38); p < e; p++) if (blade(*p)) return 1; return 0; }
/* An enemy out of reach: its brain goes to a flat circle of 0.95 x the gun's reach round him. The reach is measured in space (0x9A82D8), but this one hangs high: the circle for the height between them,
   once for each value the engine writes: a look without an enemy writes none, and what stands there then is this one's own.
   His record only while the sensor still holds it; without one: as if he stood 3 m lower */
static void near_enough(Flyer *f, uint8_t *ent, uint8_t *b)
{
    uint8_t *s = PTR(ent, o_sensor), *t = PTR(b, o_aim) < PTR(b, o_aim + 8) ? PTR(PTR(b, o_aim), 0) : NULL, **r, **z; float R = F32(b, o_reach), h, q, lo;
    if (!(R > 0) || R == f->cmdR) return;
    for (r = s ? (uint8_t **)PTR(s, o_seen) : NULL, z = s ? (uint8_t **)PTR(s, o_seen + 8) : NULL; r < z && *r != t; r++) ;
    if (r >= z) t = NULL;
    h = t ? F32(ent, ENT_POS + 8) - F32(t, 0x30) : F32(ent, ENT_POS + 8) - f->g0 + 60.f; lo = 0.3f * R;
    q = R * R - h * h; F32(b, o_reach) = f->cmdR = q > lo * lo ? fminf(sqrtf(q), 0.999f * R) : lo;      /* never R itself: it would not be known for its own */
}
/* Its brain's look for targets ends in the fire control, which says how near the brain is to come; the next look goes by it (0x9AF22E): so it is put right here */
typedef uintptr_t (*LookFn)(uint8_t *brain);
static LookFn f_look;
static uintptr_t hk_look(uint8_t *b)
{
    uintptr_t r = f_look(b); Flyer *f = flies(PTR(b, 0x38));
    if (f && f->init && f->adopted && !f->away && !f->falling && !f->landed && !(U32(b, o_whose) & 3)) near_enough(f, (uint8_t *)f->unit, b);
    return r;
}
/* On the march the engine's vehicles shoot as they go, and go on: one the computer leads would fly over its enemies. It waits where a gun has the first one in reach, on the engine's own wait for others
   (it brakes, stands, tells the other machines and goes on by itself), and shoots. Not on an attack order (3: that order gave the gun its target) nor just before its goal.
   Nobody in reach any more: on after 1.5 s. 15 s without a shot: on for 5 s at least. 90 s for the same one: he does not count any more */
static volatile LONG n_logHold;
#define WAIT_GONE 1500u
#define WAIT_DRY  15000u
#define WAIT_OFF  5000u
#define WAIT_LONG 90000u
#define WAIT_GOAL 300.f
/* how long it has waited for that one in all, and so much more now. One it hits and cannot hurt would hold it for ever.
   A minute not asked for: forgotten. The pointer is only compared, with the unit's number */
static uint32_t waited_for(Flyer *f, const uint8_t *e, uint32_t more, uint32_t now)
{
    int i, old = 0; uint32_t id = U32(e, 0xC0);
    for (i = 0; i < 4 && (f->at[i].e != e || f->at[i].id != id); i++) if (now - f->at[i].t > now - f->at[old].t) old = i;
    if (i == 4 && !more) return 0;
    if (i == 4 || now - f->at[i].t > 60000) { if (i == 4) i = old; f->at[i].e = e; f->at[i].id = id; f->at[i].ms = 0; }
    f->at[i].ms += more; f->at[i].t = now; return f->at[i].ms;
}
static void stand_off(Flyer *f, void *ch, uint8_t *ent, uint8_t *arms, int was, uint32_t now)
{
    uint8_t *g = NULL; const float *c = &F32(ent, ENT_POS); int shot = 0, tough = 0;
    if (U32(ch, CH_ORDER) < 2 || !(f->standOff > 0) || !f_reachOf || strikes(arms)) return;
    for (uint8_t **p = (uint8_t **)PTR(arms, 0x30), **e = (uint8_t **)PTR(arms, 0x38); p < e; p++) {
        uint32_t kind = U32(*p, 0xD0); if (!PTR(*p, 0xA8) || !kind) continue;
        if (U32(*p, 0x208) == 3) return;
        if (g_okShoots && PTR(*p, 0xB8) && PTR(*p, 0xB8)[0x14]) shot = 1;
        if (kind != 1 || !PTR(*p, 0xE0) || !(reach_of(*p) > 0) || too_far(ent, *p) || done_for(ent, PTR(*p, 0xE0))) continue;
        if (waited_for(f, PTR(*p, 0xE0), 0, now) > WAIT_LONG) tough = 1; else if (!g || *p == f->halter) g = *p;
    }
    if (!was) {
        float x = f->goal[0] - c[0], y = f->goal[1] - c[1];
        if (!g || now - f->tDry < WAIT_OFF || x * x + y * y < WAIT_GOAL * WAIT_GOAL) return;
        if (now - f->tHalt > 3000) f->tShot = now;              /* a bot gives it its order again every few seconds: that is no new wait */
        f->face = 0; f->holdTo = f->noseOn ? f->psi : atan2f(F32(ch, CH_DIR + 4), F32(ch, CH_DIR));
        LOG_N(n_logHold, 60, "flyer #%d waits on its way at (%.0f, %.0f): an enemy in reach of its gun (%.0f m)", f->id, c[0], c[1], reach_of(g) / 20.f);
    }
    if (g) { f->halter = g; f->tFoe = now; if (was) waited_for(f, PTR(g, 0xE0), now - f->tHalt, now); }
    if (shot) f->tShot = now;
    if (now - f->tShot > WAIT_DRY) f->tDry = now;
    if (now - f->tShot > WAIT_DRY || now - f->tFoe > WAIT_GONE) { LOG_N(n_logHold, 60, "flyer #%d flies on: %s", f->id, now - f->tFoe <= WAIT_GONE ? "15 s without a shot" : tough ? "90 s at the same one" : "nobody in reach"); return; }
    f->halt = 1; f->tHalt = now;
    if (g) {                                                    /* 7: the gun's place does not turn that far. The engine turns no hull on its way: the nose goes there, all the way */
        const float *t = &F32(PTR(g, 0xE0), ENT_POS); float a = atan2f(t[1] - c[1], t[0] - c[0]);
        if (U32(PTR(g, 0xA8), 0x18) == 7) f->face = 1;
        if (f->face) { f->holdTo = a; if (fabsf(wrap_pi(f->psi - a)) < 2.f * DEG) f->face = 0; }
    }
}
/* the traffic list's answer to a unit on its way: 1 = wait, 2 = look for another way, 0 = go */
typedef int (*WayFn)(void *list, void *ent);
static WayFn f_way;
static int hk_traffic(void *list, void *ent) { const Flyer *f = flies(ent); return f && f->halt ? 1 : f_way(list, ent); }

static void guns(Flyer *f, void *ch, uint8_t *ent, int was, uint32_t now)
{
    uint8_t *b = o_guns ? PTR(ent, o_brain) : NULL, *arms = b ? PTR(ent, o_guns) : NULL; int aimed = 0;
    if (!arms || !brain_vehicle(b)) return;
    for (uint8_t **p = (uint8_t **)PTR(arms, 0x30), **e = (uint8_t **)PTR(arms, 0x38); p < e; p++) aimed |= U32(*p, 0xD0) && U32(*p, 0x208) == 1;      /* 1: somebody aims it himself (2: the fire control, 3: an attack order) */
    if (f->gunHold > 0 && !aimed) two_guns(f, ent, b, arms, now);
    if (!(U32(b, o_whose) & 3)) stand_off(f, ch, ent, arms, was, now);      /* a player's goes where he sends it */
}
/* Flown by hand on another machine, the keys for its height work here as well: one can have been held a moment longer or less long, or not at all for this machine's ticks, see hk_key(). Once it is let go
   the level goes to the pilot's, a part with each message, its spring follows. The pilot's picture is ahead of this one: no error as long as he is where this one is now or where it will come to rest */
static void by_pilot(Flyer *f)
{
    float a = f->askZ - f->h, b = f->askZ - f->ground - altitude(f), was = f->raise;
    if (!f->keyed || f->updown || f->askTick != f->nTick || a * b <= 0) return;
    raise_by(f, 0.3f * (fabsf(a) < fabsf(b) ? a : b)); f->hold += f->raise - was;
}
static void no_kick(Flyer *f) { f->rise = 1; f->tFall = sim_now(); }        /* it comes up from low by itself: not the last resort's business */
/* The keys the track chassis knows nothing of (0x854920 writes them down, on every machine alike): up, down, and with the sprint key A and D push it sideways instead of turning it. Returns those
   two, and W and S where they do nothing: the engine's tick is not to see them. When a player leaves it the engine lets go of all keys but that for the sprint (0xBA0360) */
static uint32_t hand_keys(Flyer *f, void *ch)
{
    uint32_t k = U32(ch, CH_KEYS), turn = 0; int hand = U32(ch, CH_MANUAL) != 0, flies = f->init && f->adopted && !f->away && !f->falling && !f->landed, can = 0;
    if (!hand) { U32(ch, CH_KEYS) = k & ~(uint32_t)K_FAST; k = 0; if (U32(ch, CH_ORDER) >= 2) { if (f->raise < 0) no_kick(f); if (f->raise != 0) { f->lost = f->raise; f->lostKey = 1; f->tLost = sim_now(); } f->raise = 0; f->keyed = 0; } }
    if (!flies) k = 0;
    else if (hand && f->role != BY_HAND) {
        if (f->held && f->keyed) raise_by(f, f->h - f->ground - altitude(f));       /* a client's hung at the server's height: on from there, whatever this machine made of the keys last time */
        else if (f->lostKey) hold_height(f);
        /* the engine took its speed along the hull just now, but by hand it flies along the heading. While its nose still comes round (an order given as it flew backwards) the two point opposite ways: it was thrown back */
        if (f->noseOn) F32(ch, CH_SPEED) = 0.001f * (float)(int32_t)U32(ch, CH_WAY) * (f->vx * F32(ch, CH_DIR) + f->vy * F32(ch, CH_DIR + 4));
    }
    if (k & (3 | K_UP | K_DOWN | K_FAST)) can = !(U32(ch, CH_FLAGS) & 1) && (!f_mayDrive || f_mayDrive(ch));
    f->updown = can && lift_of(f) > 0 ? !!(k & K_UP) - !!(k & K_DOWN) : 0; if (f->updown) { if (!f->keyed) hold_height(f); f->keyed = 1; } if (f->updown > 0 && f->raise < 0) no_kick(f);
    float most = strafe_of(f), want, a = force_of(f) * quant_ms() * 0.001f;
    if ((k & K_FAST) && most > 0) turn = k & (K_LEFT | K_RIGHT);
    if (!hand || !flies) { f->side = 0; return 0; }
    want = can && turn ? most * (!!(turn & K_RIGHT) - !!(turn & K_LEFT)) : 0; f->side += a > 0 ? clampf(want - f->side, -a, a) : want - f->side;
    if (f->side != 0) { f->railOn = 0; no_shift(f); }           /* taken over in the middle of an order: no longer to the spot where that would have let it stop */
    return (k & 3) == 3 || !can ? turn | (k & 3) : turn;        /* W and S together, or no fuel: neither. The engine lets it roll out then, too, but goes on steering by S */
}
/* Flown backwards the engine turns it the other way, like a car: S and A bring its tail to the left. That is when S is held and the gear's pause is over ({GearSwitchDelay}, it begins anew in every tick in which a key
   brakes it). A flyer has no gears: braked with S it steers as it flies, and from its standstill on the other way at once. So the pause is set here, whatever the def or the last keys left of it: after a short W it still ran,
   and S and A first turned it 45 degrees the wrong way. When it changes, the turn it is in would go on to the other side: it goes on as it is, and slows down first.
   In the tick in which a key brings it to rest the engine moves nothing, its nose stood still for that one: it starts the other way in the same tick */
static void tail_first(Flyer *f, void *ch)
{
    uint32_t k = U32(ch, CH_KEYS) & 3, now = sim_now(); float s = (float)(int32_t)U32(ch, CH_WAY) * F32(ch, CH_SPEED);
    if ((k == K_BACK ? s > 0 : k == 1 && s < 0) && fabsf(s) <= F32(ch, CH_BRAKE) * quant_ms() + 1e-4f) F32(ch, CH_SPEED) = s = 0;
    int m = k == K_BACK && !(s > 0);
    if (!(F32(ch, CH_PAUSE) > 0.01f)) F32(ch, CH_PAUSE) = 0.5f; /* none in its def: the engine would turn it round while it brakes */
    if (m || s == 0) U32(ch, CH_GEART) = now;
    if (m != f->mirror) { F32(ch, CH_TURN) = -F32(ch, CH_TURN); f->mirror = m; }
}
static int seat_take(void) { for (int i = 0; i < 16; i++) if (!(InterlockedOr(&g_seats, 1 << i) & (1 << i))) return i + 1; return 0; }
static void one_tick(void *ch)
{
    Flyer *f = FLYER(ch);
    U32(ch, CH_FLAGS) |= f->noBack;                             /* conquest's scripts take the chassis' bit off every vehicle of the player: here, so that a click and the reverse button see it too */
    if (no_area(ch)) {
        U32(ch, CH_ROUTET) = sim_now() + 1000;                  /* when the engine writes its way down next: never */
        if (f->nTick == 8) LOG_N(n_logArea, 20, "flyer #%d has no ground area: its def lacks {props \"obstacle_ignore_height\"}. It flies, but nothing plans its way round it", f->id);
    }
    if (U32(ch, CH_FLAGS) & 1) { F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; U32(ch, CH_ROLL) &= ~0xFu; }     /* chassis_work off, the crew is stunned or the engine dead: it glides out. The engine would let it roll on under full throttle, turning */
    uint8_t *ent = PTR(ch, CH_ENT);
    if (ent && f->init && f->adopted && !f->away) lean_ease(f, ent, U32(ch, CH_MANUAL) != 0);
    if (ent && f->init && f->adopted && !f->away && !f->falling && !f->landed && !U32(ch, CH_MANUAL)) {
        /* an order's last message can come late and bring another heading: the nose turns there, it does not snap round. A client's that has no order is turned
           by the netcode, on from where the nose is: the nose goes along whole, or a small part of each step is left and it creeps round for 20 s */
        float h[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) }; heading_of(&F32(ent, ENT_MAT), h);        /* or a script has put it somewhere with another heading */
        if (f->noseOn ? (!U32(ch, CH_ORDER) && o_rec && *(ent + o_rec) && f_client && f_client()) || fabsf(wrap_pi(atan2f(h[1], h[0]) - f->yaw)) > 0.05f : fabsf(turn_between(h, &F32(ch, CH_DIR))) > 0.05f) { f->psi = atan2f(h[1], h[0]); f->psiV = f->headV = 0; f->noseOn = 1; }
    }
    if (ent && f->init && f->adopted && !f->away && !f->falling && !f->landed && !U32(ch, CH_MANUAL)) {
        int spot1 = U32(ch, CH_ORDER) == 1, cl = f_client && f_client(); float s[3];
        if (spot1 && !f->turns && f->noseOn && !cl) {           /* a turn for its gun starts from the nose one sees, not from the heading of the path it was on */
            F32(ch, CH_DIR) = cosf(f->psi); F32(ch, CH_DIR + 4) = sinf(f->psi); if (!f->railOn) f->noseOn = 0; f->headOk = 0;
        }
        f->turns = spot1;
        if (cl && !U32(ch, CH_ORDER) && (net_first(f, ent) || (f->railOn && climb_speed(f) > 30.f && net_spot(f, ent, s)))) {
            /* the netcode has just pulled its origin to the other one's. In flight, and as long as it glides to its end, it finds its way itself, see net_goal(): that pull is taken back.
               Not where a house holds it up: the pull goes for its height, too, and it would never get over */
            spot_of(f, ent, s); s[0] -= f->px; s[1] -= f->py; float j2 = s[0] * s[0] + s[1] * s[1];
            if (j2 < 1e4f) { F32(ent, ENT_POS) -= s[0]; F32(ent, ENT_POS + 4) -= s[1]; if (j2 > 1e-4f) { f->shoved = 0; f->tCorr = sim_now(); } }
        }
    } else f->turns = 0;
    f->wish[0] = f->wish[1] = 0; f->rolls = !U32(ch, CH_MANUAL) && !U32(ch, CH_ORDER); f->engV = 1000.f * fabsf(F32(ch, CH_SPEED));
    float was[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) };
    /* turned on the spot for its gun its nose goes along with the heading; that turn's step comes between two ticks. A client's without an order had its hull turned by the netcode already;
       a new path has a heading of its own. By hand the keys turn it inside the tick, on every machine, and hk_moveto() takes that along: what comes between two ticks there is the yaw
       of the driver's hull (0x730AAA), where its nose may still swing home. That is no turn, or the hull goes to and fro on the other machines */
    if (f->headOk && !U32(ch, CH_MANUAL) && (U32(ch, CH_ORDER) == 1 || (!U32(ch, CH_ORDER) && !(f_client && f_client())))) memcpy(was, f->headWas, 8); else f->headOk = 0;
    if (f->headOk && U32(ch, CH_ORDER) == 1 && f_client && f_client()) turned(&F32(ch, CH_DIR), -f->headT, was);     /* the server's heading comes every 150 ms (0x854230): that is no turn, the nose goes there by itself */
    uint32_t turn = hand_keys(f, ch), moves = f->nMove; U32(ch, CH_KEYS) &= ~turn; tail_first(f, ch);
    f->inTick = 1; f->o_tick(ch); f->inTick = 0; if (U32(ch, CH_MANUAL)) U32(ch, CH_KEYS) |= turn;
    f->headOk = U32(ch, CH_ORDER) == 1; memcpy(f->headWas, &F32(ch, CH_DIR), 8); f->headT = 0;
    if (!ent) return;
    int wreck = ent_wreck(ent), fall = wreck || f->stays || ent_falls(ent), hand = U32(ch, CH_MANUAL) != 0;
    uint32_t now = sim_now(), order = U32(ch, CH_ORDER), fl = U32(ent, ENT_FLAGS);
    int client = f_client && f_client(), rests = client && !hand && !order && !fall && !f->falling && !f->railOn && !f->noseOn && f->vx == 0 && f->vy == 0;
    if (rests && f->init && f->adopted && !f->away) net_rest(f, ent, &F32(ch, CH_DIR));
    else if (client && !hand && fall) net_nudge(ent);           /* a wreck, too */
    int waits = f->halt; f->halt = 0;
    if (!client && !hand && !fall && f->init && f->adopted && !f->away) guns(f, ch, ent, waits, now);
    if (U32(ch, CH_ORDER) == 2 && F32(ch, CH_SPEED) != 0) U32(ch, CH_EVT) |= 0x10;      /* it moves. In the tick that tells it to wait the engine leaves the speed control out, which says so, and would have it stand at once instead of braking */
    float c[3]; if (f->init && f->adopted && !f->away) spot_of(f, ent, c); else memcpy(c, ent + ENT_POS, 12);
    float ex = c[0], ey = c[1], ez = c[2];
    f->nTick++; f->vTop = 1000.f * F32(ch, CH_FAST); f->brk = 1e6f * F32(ch, CH_BRAKE);
    if (cfg_log && !f->seat && f->nTick % 64 == 1) f->seat = seat_take();
    if (cfg_log && f->seat && f->nStatus < 40 && (f->nTick <= 3 || now - f->tStatus >= 5000)) {   /* what the engine really has */
        f->tStatus = now; f->nStatus++;
        logf_("flyer #%d tick %u t=%u quant %u ms: entity at (%.0f, %.0f, %.1f), chassis height %.1f over ground %.1f | placements %u, questions %u, corrected %u, put back %u | moves %u, own steps %u (%u without a word from its order), refused %u, own velocity (%.0f, %.0f) | %u looks at the scenery, last one: %d of %d cells taken, highest top %.0f | order state %u%s%s%s%s%s | %.0f higher by hand, keys %X",
              f->id, f->nTick, now, quant_ms(), ex, ey, ez, f->h, f->ground, f->nFit, f->nQuery, f->nCorr, f->nBack, f->nMove, f->nCoast, f->nCoastOrder, f->nStop, f->vx, f->vy, f->nScan, f->nTop, N_CELL, top_seen(f), order, hand ? " | flown by hand" : "",
              *((uint8_t *)ch + CH_SETTLE) ? " | engine settles it" : "", f->init ? "" : " | never placed", f->falling ? " | falling" : "", f->landed ? " | down" : "", f->raise, U32(ch, CH_KEYS));
    }
    int away = (fl >> 4) & 1 ? 1 : (fl >> 28) & 1 && U32(PTR(ent, ENT_LINK), LINK_TYPE) != 6 ? 2 : 0;
    if (away) {                                                 /* the physics or a carrier has it */
        if (fall && !f->falling && !f->warned) { f->warned = 1; LOG_N(n_logEvt, 200, "flyer #%d is shot down while %s has it", f->id, away == 1 ? "the physics" : "a carrier"); }
        f->away = away; f->vx = f->vy = 0; off_rail(f);
        return;
    }
    if (!isfinite(ex) || !isfinite(ey) || !isfinite(ez)) return;
    if (!f->adopted || f->away) {
        int down = fall && (f->away == 1 || (!f->adopted && wreck && !hangs(f, ch, ent, ex, ey, ez)));
        if (!f->adopted) { f->unit = ent; fly_list(f, 1); F32(ch, CH_SPEED) = F32(ch, CH_TURN) = 0; }      /* a save holds the chassis' speed, not the flyer's: both start from a standstill */
        f->adopted = 1; f->away = 0;
        adopt(f, ch, ent, fall, down, now); spot_of(f, ent, c); ex = c[0]; ey = c[1]; ez = c[2];     /* it leans: its spot is not its origin's. Its height can be another one now: it is put there below */
        if (f->landed) LOG_N(n_logEvt, 200, "flyer #%d lies at (%.0f, %.0f, %.0f)%s", f->id, ex, ey, ez, f->phys ? ": the physics put it there" : "");
    } else if (fall != f->falling) {
        LOG_N(n_logEvt, 200, "flyer #%d %s at (%.0f, %.0f, %.0f), %.0f over the ground (fall tags: %s)", f->id, fall ? "is shot down" : "flies again", ex, ey, ez, ez - f->g0, cfg_fallList);
        if (!fall) { adopt(f, ch, ent, 0, 0, now); return; }
        if (f->vx == 0 && f->vy == 0) { f->vx = F32(ch, CH_VEL) * 1000.f; f->vy = F32(ch, CH_VEL + 4) * 1000.f; }        /* flown on another machine */
        if (!isfinite(f->vx) || !isfinite(f->vy) || f->vx * f->vx + f->vy * f->vy > 1e6f) f->vx = f->vy = 0;
        if (f->noseOn) { F32(ch, CH_DIR) = cosf(f->psi); F32(ch, CH_DIR + 4) = sinf(f->psi); } else { f->psiV = clampf(f->turn, -f->yawMax, f->yawMax); f->headV = 0; }        /* its turn runs out, see fall_step(). Flown by hand on another machine its heading comes in jerks: no faster than a nose turns */
        off_rail(f); f->falling = 1; f->landed = f->phys = 0; f->nearG = f->vz = 0;
        float m[12], q[3] = { ex, ey, 0 }; ground_fit(f, ch, m, q, &F32(ch, CH_DIR)); f->fallL = ez - m[11]; if (!(f->fallL >= 1.f)) f->fallL = 1.f;
        f->px = ex; f->py = ey; f->h = f->fallZ = ez; f->tFall = f->tLast = f->tMove = f->tMove == now || (hand && f->nTick - f->mvTick < 2) ? now : now - quant_ms();   /* the first step of the fall is this tick's, unless it has moved already */
    }
    if (f->landed && client && !f->phys && o_rec && *(ent + o_rec) && F32(ent, o_rec + 24) < -5e-3f && now - f->tLast < 2000) {      /* down already, but the server's last word is of its fall: the netcode draws that on, into the ground and down a slope */
        float m[12], q[3] = { ex, ey, 0 }; ground_fit(f, ch, m, q, &F32(ch, CH_DIR)); if (isfinite(m[11])) f->h = m[11];
        if (ez < f->h) F32(ent, ENT_POS + 8) = f->h;
    }
    if (!f->init || f->landed || !f_place) return;
    float p[2] = { ex, ey }, d[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) };
    if (!isfinite(d[0]) || !isfinite(d[1])) return;
    if (!f->falling && order >= 2 && !f->railOn && f->nTick - f->engTick < 2) {              /* SlideTime 0: the engine's own steps, they come after this tick */
        f->role = BY_HAND; soon_hand(f, ch, ex, ey, 1000.f * F32(ch, CH_VEL), 1000.f * F32(ch, CH_VEL + 4));
        return;
    }
    int driven = hand && f->nMove != moves, here = hand && flies_here(f);              /* flown by hand, here: its step was in this tick | or it makes one itself */
    if (!hand || here) f->led = 0;
    if (here) by_pilot(f);
    float jx = ex - f->px, jy = ey - f->py, jz = ez - f->h, j2 = jx * jx + jy * jy;
    if (j2 > 1e-4f || fabsf(jz) > 0.01f) {                      /* the engine moved it past the chassis */
        float lim = hand || client ? 100.f : 20.f;              /* after a lost message the netcode drags it along by 20 to 60 units in one tick */
        if (j2 > lim * lim || fabsf(jz) > (hand && (!driven || f->raise != 0) ? 2000.f : 20.f)) {      /* put somewhere (editor, script): its height over the ground there. Flown on another machine it is as high as it is there */
            if (f->falling && client) { f->px = ex; f->py = ey; fall_step(f, ch); return; }      /* the server's is down already, the message came late: its own fall goes on, it is as long */
            f->nBack++;
            if (f->nBack <= 6 || !(f->nBack % 2000))
                LOG_N(n_logBack, 150, "flyer #%d: the engine put it at (%.0f, %.0f, %.1f) past the chassis (chassis had (%.0f, %.0f, %.1f)); %s (%u times)", f->id, ex, ey, ez, f->px, f->py, f->h, f->falling ? "falls on from there" : "height restored", f->nBack);
            if (f->falling) { adopt(f, ch, ent, 1, 0, now); return; }
            f->vx = f->vy = 0; f->shoved = f->held = f->corr = 0; f->tTug = 0; off_rail(f);
            if (client && !hand && !order) net_level(f, ent);   /* the server's one hangs over 100 units higher or lower: there, at its own speed */
            f->settling = f->reloc = 1; f_place(ch, p, d, 0); f->settling = f->reloc = 0; f->tLast = now - quant_ms();      /* and still makes its own step: the netcode may do that every tick */
            f->settling = 1; f_place(ch, p, d, 0); f->settling = 0; tell_velocity(f, ch);
            return;
        }
        f->nCorr++;                                             /* the netcode: pulled a little towards where the server has it */
        if (hand && !here && !f->falling && f->vx == 0 && f->vy == 0) {     /* flown by hand on another machine: this is its flight */
            off_rail(f); f->held = 0; f->tTug = 0; if (f->askTick == f->nTick && fabsf(F32(ent, ENT_POS + 8) - f->askZ) < 0.1f) { f->led = 1; f->ledZ = ez; }
            f->settling = 1; f_place(ch, p, d, 0); f->settling = 0;
            float k = f->speed / (sqrtf(j2) + 1e-3f); f->role = BY_HAND; f->tHand = now; f->handV[0] = k * jx; f->handV[1] = k * jy; soon_hand(f, ch, ex, ey, k * jx, k * jy);
            return;
        }
        f->px = ex; f->py = ey; f->rx += jx; f->ry += jy; f->tCorr = now; f->shoved = 0; f->home[0] = f->railOn ? f->rx : ex; f->home[1] = f->railOn ? f->ry : ey;      /* its place is where the server has it, to the hair */
        if (!f->falling) {
            f->h = ez; f->hold += jz; f->corr = 1;
            if (!rests || fabsf(ez - (f->ground + altitude(f))) < 3.f) { f->held = 0; f->tTug = 0; }
            else if (f->held) f->hold = ez;
            else if (!f->tTug || fabsf(ez - f->tugZ) > 2.f) { f->tugZ = ez; f->tTug = now; }
            else if (now - f->tTug > 700) { f->held = 1; f->hold = ez; f->vz = 0; }        /* it saw something here the server did not, or the other way round: the server is right */
        }
    }
    if (f->falling) { fall_step(f, ch); return; }
    if (f->role == BY_HAND && !hand) f->tLeft = now;
    f->role = hand ? BY_HAND : under_way(f, ch, now) ? ORDERED : RESTS;
    if (!client) { note_place(f, ent); place_ages(f, ent, f->role != RESTS || order); }
    if (f->role != RESTS) { f->shoved = f->held = 0; f->tTug = 0; }         /* on its way it looks for its height itself again */
    if (f->role != ORDERED) {
        if (f->toPost && !hand) place_done(f, ent, f->railOn ? f->rx : ex, f->railOn ? f->ry : ey);
        if (f->railOn && fabsf(f->rV) > 30.f) stop_spot(f, ex, ey);         /* its path was cut off in flight */
        else if (f->railOn) {                                   /* the order is over, it hangs beside the path's end. That is its place: it goes on to it when it is free (a client's, when the server's does) */
            if (!client && (f->aside[0] != 0 || f->aside[1] != 0)) { f->home[0] = f->rx; f->home[1] = f->ry; f->shoved = SHOVED; f->owed = 1; f->tShove = now; }
            for (int i = 0; i < 2; i++) { float c0[2] = { f->rx, f->ry }, q[2] = { f->rx, f->ry }; q[i] += f->aside[i]; if (at_border(ch, q, c0)) f->aside[i] = 0; }
            f->rx += f->aside[0]; f->ry += f->aside[1]; f->rV = 0;
        }
        no_shift(f);
        if (client && !hand && !order) { if (f->railOn) net_goal(f, ent, now); net_level(f, ent); }
        else f->tStill = now;                                   /* the record is still the one of the place it left */
        if (hand && !driven && now - f->tHand < 300) soon_hand(f, ch, ex, ey, f->handV[0], f->handV[1]);     /* between two messages */
        else if (hand) soon_hand(f, ch, ex, ey, f->vx, f->vy);
        else if (U32(ch, CH_FLAGS) & 1) soon_rest(f, ex, ey, f->vx, f->vy);
        else { make_room(f, ch, ex, ey, now, f_client ? client : now - f->tCorr < 2000); no_chase(f, ent, ex, ey); }
    }
    if (!driven && (f->railOn || f->noseOn || f->side != 0 || f->vx != 0 || f->vy != 0)) { glide(f, ch, was); return; }
    if (f->nTick - f->engTick < 2 || now == f->tLast) return;   /* the engine's own placements carry the state */
    if (flyer_settled(f)) {                                     /* at rest: exactly level, exactly 0: the engine's collision code skips pairs without a relative velocity */
        f->speed = f->accel = f->gain = f->yawRate = f->turn = 0;
        if (f->bank != 0 || f->pitch != 0) {
            f->bank = f->pitch = f->bankV = f->pitchV = 0;
            f->settling = 1; f_place(ch, p, d, 0); f->settling = 0;
        }
        if (f->vz != 0 || F32(ch, CH_VEL) != 0 || F32(ch, CH_VEL + 4) != 0 || F32(ch, CH_VEL + 8) != 0) { f->vz = 0; tell_velocity(f, ch); }
        if (now - f->tScan < REST_MS || f->led) {
            /* a player has just left it. The netcode reports only what moves, nothing of one a player flies (his own machine does), and until the others have let go of it, too, they do not listen:
               it quivers, by the width of a hair, or it would hang elsewhere for them until its next order */
            if (!client && now - f->tLeft < 1500) { f->h += f->nTick & 1 ? 0.004f : -0.004f; f->settling = 1; f_place(ch, p, d, 0); f->settling = 0; }
            return;
        }
        float g0 = surface_at(ex, ey, f->g0); Course c = course_of(f, ex, ey, d[0], d[1], 0);
        scan(f, &c, ent, g0, now);                              /* a walker comes by, a house falls, a crater */
        Level l; float G = flight_level(f, &c, g0, &l) - altitude(f);
        if (fabsf(G - f->ground) < 0.5f) return;                /* else it would creep after a level that wavers */
        f->g0 = g0; f->ground = G; f->held = 0; f->tTug = 0;
    }
    f->settling = 1; f_place(ch, p, d, 0); f->settling = 0;     /* easing at a standstill */
    tell_velocity(f, ch);
}

/* ---- questions about the chassis --------------------------------------------------- */
/* 13: what kind of mover. 7 (helicopter) meets only other 7s in the traffic list, soldiers do not jump out of its way, roofs of houses under it
   stay on. But the engine's own "is it a helicopter" gets the track's answer (3), except when it is asked for the soldiers: the get-out order
   calls a helicopter's script functions on whoever answers yes in the air, and a function that is not there is a fatal error.
   sp = the stack at the call: sp[0] who called the slot; the helicopter test keeps 28h bytes of its own, who asked it is sp[6] */
static int class_for(void *ch, uint8_t **sp) __asm__("flyer_class_for") __attribute__((used));
static int class_for(void *ch, uint8_t **sp)
{
    Flyer *f = FLYER(ch);
    if (f->landed || !g_heliRet || (sp[0] == g_heliRet && sp[6] != g_runRet)) return f->o_class(ch);
    return 7;
}
__attribute__((naked)) static int hk_class(void *ch) { __asm__("movq %rsp, %rdx\n\tjmp flyer_class_for"); }
/* ---- flight record for a test in the game (Record=1): gem_flyer*.rec beside the log ---- */
/* a row for each flyer and tick in which it moved, one a second while it hangs (down: bank = the angle it really lies at).
   what: its state in the low bits, by hand the keys held in the top eight; lag: to the end of its path, by hand raise.
   what = 0x10000: a path was built, x, y = the goal asked for, z = its points, vx, vy = where it starts.
   what = 0x20000, every 50 ms: x, y, z = the hull's middle, z its underside; ground; hold = the highest solid thing under its outline (-1e9: none), top = how deep it is in one, yaw = how many there are, lag = how far its edge dips */
typedef struct { uint32_t t; uint16_t id, num; uint32_t what; float x, y, z, ground, hold, top, yaw, bank, pitch, vx, vy, engine, lag; } RecRow;
static struct { char path[MAX_PATH]; HANDLE file; RecRow b[1024]; int n; DWORD t; volatile LONG lock; uint64_t size; } g_fr;
static void rec_put(const RecRow *r)
{
    DWORD w = 0;
    while (InterlockedExchange(&g_fr.lock, 1)) Sleep(0);
    g_fr.b[g_fr.n++] = *r;
    if (g_fr.n == 1024 || GetTickCount() - g_fr.t > 500) {
        if (!g_fr.file) g_fr.file = CreateFileA(g_fr.path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (g_fr.file != INVALID_HANDLE_VALUE && g_fr.size < 1000000000u) { WriteFile(g_fr.file, g_fr.b, (DWORD)(g_fr.n * sizeof *r), &w, NULL); g_fr.size += w; }
        g_fr.n = 0; g_fr.t = GetTickCount();
    }
    InterlockedExchange(&g_fr.lock, 0);
}
static uint16_t num_of(const uint8_t *ent);
static void rec_room(Flyer *f, const uint8_t *ent, uint32_t now)
{
    SolidBox b[64];
    if (now - f->recC < 50 || !(f->hTop > f->hLow)) return;
    f->recC = now;
    float c[2], a = f->noseOn ? f->psi : f->yaw, dx = cosf(a), dy = sinf(a); for (int i = 0; i < 2; i++) c[i] = F32(ent, ENT_POS + 4 * i) + f->hLow * F32(ent, ENT_MAT + 0x18 + 4 * i);      /* the middle of its underside, however it leans */
    float low = f->h + f->hLow, up = f->h + f->hTop, g = surface_at(c[0], c[1], f->g0), under = -1e9f, in = 0;
    int n = solids_collect(ent, c[0], c[1], dx, dy, f->hLen, f->hLen, f->hWid, g - 50.f, SOLID_UNITS | SOLID_NOW, b, 64);
    for (int i = 0; i < n; i++) {
        if (b[i].bottom < up && b[i].top > low && b[i].top - low > in) in = b[i].top - low;
        if (b[i].bottom < up && b[i].top > under) under = b[i].top;
    }
    RecRow r = { now, (uint16_t)f->id, num_of(ent), 0x20000, c[0], c[1], low, g, under, in, (float)n, f->bank, f->pitch, f->vx, f->vy, 0, dip_at(f, f->bank, f->pitch) };
    rec_put(&r);
}
static uint16_t num_of(const uint8_t *ent) { uint16_t n = 0; if (ent && o_num) memcpy(&n, ent + o_num, 2); return n; }
static void hk_tick(void *ch)
{
    one_tick(ch);
    if (!cfg_rec) return;
    Flyer *f = FLYER(ch); const uint8_t *ent = PTR(ch, CH_ENT); if (!ent) return;
    uint32_t w = (U32(ch, CH_ORDER) & 7) | (U32(ch, CH_MANUAL) ? 8 : 0) | (f->falling ? 16 : 0) | (f->landed ? 32 : 0) | (f->away ? 64 : 0) | (f_client && f_client() ? 128 : 0)
               | (U32(ch, CH_FLAGS) & 1 ? 256 : 0) | (f->railOn ? 512 : 0) | (f->noseOn ? 1024 : 0) | (f->back ? 2048 : 0) | (U32(ch, CH_MANUAL) ? U32(ch, CH_KEYS) << 24 : 0);
    RecRow r = { sim_now(), (uint16_t)f->id, num_of(ent), w, F32(ent, ENT_POS), F32(ent, ENT_POS + 4), F32(ent, ENT_POS + 8), f->g0, f->hold, top_seen(f), f->noseOn ? f->psi : f->yaw, f->bank, f->pitch,
                 f->vx, f->vy, 1000.f * F32(ch, CH_SPEED), f->railOn ? hypotf(f->rx - f->px, f->ry - f->py) : f->raise };
    if (f->landed || f->away) { r.bank = acosf(clampf(F32(ent, ENT_MAT + 0x20), -1.f, 1.f)); r.pitch = 0; }
    else if (f->init && !f->falling) rec_room(f, ent, r.t);
    float p[6] = { r.x, r.y, r.z, r.yaw, r.bank, r.pitch };
    if (w == f->recW && !memcmp(p, f->recP, sizeof p) && r.t - f->recT < 1000) return;
    f->recT = r.t; f->recW = w; memcpy(f->recP, p, sizeof p); rec_put(&r);
}
static void *hk_build(void *ch, void *pts, void *out, int flag)
{
    void *ret = build_path(ch, pts, out, flag);
    if (cfg_rec && PTR(pts, 0) && PTR(pts, 8) - PTR(pts, 0) >= 24) {
        const float *g = (const float *)PTR(pts, 0), *o = (const float *)PTR(pts, 8) - 3;
        RecRow r = { sim_now(), (uint16_t)FLYER(ch)->id, num_of(PTR(ch, CH_ENT)), 0x10000, g[0], g[1], (float)((PTR(pts, 8) - PTR(pts, 0)) / 12), 0, 0, 0, 0, 0, 0, o[0], o[1], 0, 0 };
        rec_put(&r);
    }
    return ret;
}

/* 33: awake. A resting chassis gets no ticks. The engine asks on events only: shot down at rest, the tick has not seen the tag yet */
static char hk_awake(void *ch)
{
    Flyer *f = FLYER(ch); const uint8_t *ent = PTR(ch, CH_ENT);
    return (f->init && !f->landed && (f->falling || !flyer_settled(f) || (ent && (ent_wreck(ent) || ent_falls(ent))))) || f->o_awake(ch);
}
/* 55: in the air. The engine asks before it lets a unit drop because the ground under it went (a crater); yes = it is left alone. Yes while it
   falls, and for a wreck the physics laid down: it would be stood upright. Unless it hangs 10 units over the new ground: no, the engine then
   gives it to the physics. A live flyer answers no: yes changes the way its selection ring is drawn */
static char hk_down(void *ch)
{
    Flyer *f = FLYER(ch); const uint8_t *ent = PTR(ch, CH_ENT);
    if (!f->init || !ent) return 0;
    if (f->falling && !f->landed) return 1;
    if (!f->landed || !f->phys) return 0;
    float m[12]; ground_fit(f, ch, m, NULL, NULL);
    return !(m[11] < f->g0 - 1.f && F32(ent, ENT_POS + 8) - m[11] >= 10.f);
}
/* 38: which keys a player's machine passes on for it. The track's own answer is W, S, A, D; here those for up and down as well, the ones of a helicopter. The one for the sprint comes unasked */
static void hk_keys(void *ch, uint8_t *mask) { Flyer *f = FLYER(ch); f->o_keys(ch, mask); if (lift_of(f) > 0) *mask |= K_UP | K_DOWN; }
/* 39: one of them goes down or up, on every machine alike, between two ticks. Pressed and let go inside one packet no tick sees it; what counts then is that he steers its height.
   {disableBackward} (0x80) is for its orders: a player flies it backwards all the same, with the speed of its RearGears. BackKey 0: S does nothing */
static void *hk_key(void *ch, const void *cmd)
{
    Flyer *f = FLYER(ch); uint32_t no = U32(ch, CH_FLAGS) & 0x80;
    U32(ch, CH_FLAGS) = (U32(ch, CH_FLAGS) & ~0x80u) | (f->backKey > 0 ? 0 : 0x80u);
    void *r = f->o_key(ch, cmd);
    U32(ch, CH_FLAGS) = (U32(ch, CH_FLAGS) & ~0x80u) | no;
    if (U32(ch, CH_KEYS) & (K_UP | K_DOWN)) f->keyed = 1;
    return r;
}
/* 80: stands too steep to drive */
static char hk_slope(void *ch) { Flyer *f = FLYER(ch); return f->init && !f->landed ? 0 : f->o_slope(ch); }

/* ---- def keywords ------------------------------------------------------------------ */
#define KW_FIRST 0x7F01
static Kw g_kw[N_OPT];
static void kw_link(void) { for (int i = 0; i < N_OPT; i++) { g_kw[i].name = g_opt[i].name; g_kw[i].id = KW_FIRST + i; g_kw[i].next = i + 1 < N_OPT ? &g_kw[i + 1] : NULL; } }

static int kw_apply(Flyer *f, int id, float v)
{
    int i = id - KW_FIRST;
    if (i < 0 || i >= N_OPT || !isfinite(v)) return 0;
    *opt_at(f, i) = clampf(v, g_opt[i].lo, g_opt[i].hi) * g_opt[i].unit;
    return 1;
}

static void hk_load(void *ch, int id, void *rd)
{
    Flyer *f = FLYER(ch);
    if (id >= 0) {
        void **end = (void **)PTR(rd, RD_KW_END);
        void *head = g_kw;
        if ((uint8_t *)end != PTR(rd, RD_KW_CAP)) { *end = head; PTR(rd, RD_KW_END) += 8; }
        else f_push((uint8_t *)rd + RD_KW_VEC, end, &head);
        if (f_isKw(rd, 2, 0)) {
            uint8_t *tok = f_readTok(rd, 0);
            int kid = (int)U32(tok, TOK_ID);
            float v = f_readFloat(rd);
            int ok = kw_apply(f, kid, v);
            PTR(rd, RD_KW_END) -= 8;
            LOG_N(n_logKw, 120, "flyer #%d: %s %g%s", f->id, kid >= KW_FIRST && kid < KW_FIRST + N_OPT ? g_opt[kid - KW_FIRST].name : "?", v, ok ? "" : " (ignored)");
            return;
        }
        PTR(rd, RD_KW_END) -= 8;
    }
    f->o_load(ch, id, rd);
}

/* ---- object plumbing --------------------------------------------------------------- */
static void *hk_dtor(void *ch, unsigned flags);
static void *hk_new(void *src);
static void *hk_copy(void *ch, void *src, unsigned flags);

/* its own slots into a copy of the track chassis' vtable; the old ones stay in f */
static void flyer_slots(Block *b)
{
    Flyer *f = &b->f;
#define TAKE(n, old, type, mine) do { f->old = (type)b->slot[n]; b->slot[n] = (void *)mine; } while (0)
    TAKE(S_DTOR,  o_dtor,  DtorFn,  hk_dtor);  TAKE(S_LOAD,  o_load,  LoadFn,  hk_load);  TAKE(S_NEW,   o_new,   NewFn,   hk_new);
    TAKE(S_COPY,  o_copy,  CopyFn,  hk_copy);  TAKE(S_FIT,   o_fit,   FitFn,   hk_fit);   TAKE(S_TICK,  o_tick,  TickFn,  hk_tick);
    TAKE(S_MOVE,  o_move,  MoveFn,  hk_moveto); TAKE(S_RAIL, o_rail,  RailFn,  hk_rail);  TAKE(S_SPEED, o_speed, SpeedFn, hk_speed);
    TAKE(S_ROUTE, o_route, RouteFn, hk_route); TAKE(S_TELL, o_tell, TellFn, hk_tell);    TAKE(S_HEAR,  o_hear,  TellFn,  hk_hear);
    TAKE(S_BUILD, o_build, BuildFn, hk_build); TAKE(S_COST, o_cost,  CostFn,  hk_cost);  TAKE(S_CLASS, o_class, KindFn,  hk_class); TAKE(S_AWAKE, o_awake, FlagFn,  hk_awake);
    TAKE(S_DOWN,  o_down,  FlagFn,  hk_down);  TAKE(S_SLOPE, o_slope, FlagFn,  hk_slope); TAKE(S_KEYS,  o_keys,  KeysFn,  hk_keys);  TAKE(S_KEY, o_key, KeyFn, hk_key);
#undef TAKE
}
static Flyer *flyer_attach(void *ch, const Flyer *from)
{
    void **vt = VT(ch);
    if (vt != V_TRACK) return NULL;
    Block *b = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *b);
    if (!b) return NULL;
    b->magic = (void *)g_magic; b->self = &b->f; b->col = vt[-1];
    memcpy(b->slot, vt, sizeof b->slot);
    Flyer *f = &b->f;
    if (from) settings_copy(f, from); else settings_default(f);
    flyer_slots(b);
    f->id = (int)InterlockedIncrement(&g_made);
    InterlockedIncrement(&g_live);
    *((uint8_t *)ch + CH_NOSLOPE) = 1;      /* as the def's {DontUseSlope}: the engine takes the lean for a hill and adds gravity */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    VT(ch) = b->slot;
    return f;
}
static void *hk_dtor(void *ch, unsigned flags)
{
    void **vt = VT(ch);
    Block *b = (Block *)((uint8_t *)vt - offsetof(Block, slot));
    DtorFn o = b->f.o_dtor;
    fly_list(&b->f, 0);
    VT(ch) = V_TRACK;                       /* the engine's destructor sets this itself; first, so nothing reaches the freed block */
    void *r = o(ch, flags);
    InterlockedDecrement(&g_live);
    if (b->f.seat) InterlockedAnd(&g_seats, ~(1 << (b->f.seat - 1)));
    HeapFree(GetProcessHeap(), 0, b);
    return r;
}
static void *hk_new(void *src)
{
    Flyer *sf = FLYER(src);
    void *ch = sf->o_new(src);
    if (!ch) return ch;
    Flyer *f = flyer_attach(ch, sf);
    if (f) LOG_N(n_logNew, 40, "flyer #%d made as a copy of #%d (altitude %.0f)", f->id, sf->id, f->alt);
    else   LOG_N(n_logEvt, 200, "a copy of flyer #%d could not be made a flyer: it is a plain track chassis", sf->id);
    return ch;
}
static void *hk_copy(void *ch, void *src, unsigned flags)
{
    Flyer *f = FLYER(ch);
    void *r = f->o_copy(ch, src, flags);
    Flyer *sf = flyer_of(src);
    if (sf && sf != f) settings_copy(f, sf);
    f->noBack = (sf ? sf->noBack : 0) | (U32(ch, CH_FLAGS) & 0x80);
    return r;
}
/* the type record's create(): the engine's track chassis, renamed, with the flyer vtable */
static void *flyer_create(void)
{
    uint8_t *ch = f_trackCreate();
    if (!ch) return ch;
    Flyer *f = flyer_attach(ch, NULL);
    if (!f) { LOG_N(n_logEvt, 200, "flyer create: the new chassis is not a plain track chassis object, left alone"); return ch; }
    __attribute__((aligned(16))) uint8_t tmp[0x80];
    f_nameCtor(tmp, "flyer");
    f_nameAssign(ch + o_name, tmp);
    f_nameDtor(tmp);
    LOG_N(n_logNew, 40, "flyer #%d created from a def ({Chassis \"flyer\"})", f->id);
    return ch;
}

static Rec  g_rec = { "flyer", flyer_create }, g_airRec;        /* the second one: airframe.inc */
static Node g_node, g_airNode;
/* 1 = in the list. how: what was done, for the log. */
static int flyer_register(const char **how)
{
    int32_t gv = *g_guard;
    for (Node *n = *g_head; n; n = n->next) if (n->rec == &g_rec) { *how = "already registered"; return 1; }
    if (!*g_head && gv == 0) {
        g_node.next = &g_airNode; g_node.rec = &g_rec; g_airNode.next = NULL; g_airNode.rec = &g_airRec;
        *g_head = &g_node;
        *g_guard = INT32_MIN;               /* "initialised": the engine's registrations now go in front of this node */
        *how = "registered ahead of the engine's own chassis types";
        return 1;
    }
    if (gv != 0 && gv != -1 && *g_head && f_opNew) {
        Node *n = f_opNew(sizeof *n), *a = f_opNew(sizeof *a);
        if (!n || !a) { *how = "engine allocation failed"; return 0; }
        n->rec = &g_rec; n->next = a; a->rec = &g_airRec; a->next = *g_head;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        *g_head = n;
        *how = "registered into the live list";
        return 1;
    }
    *how = "chassis list is in a state this dll does not handle";
    return 0;
}

/* ------------------------------------------------------------------------------------ */
/* ini                                                                                  */
/* ------------------------------------------------------------------------------------ */
static float ini_float(const char *key, float def, float lo, float hi, const char *ini)
{
    char buf[64];
    if (!GetPrivateProfileStringA(FL_SECT, key, "", buf, sizeof buf, ini)) return def;
    for (char *q = buf; *q; q++) if (*q == ',') *q = '.';       /* 0,8 as a German or Russian types it */
    char *e; float v = strtof(buf, &e);
    if (e == buf || !isfinite(v)) { logf_("ini: %s=%s is not a number, %g is used", key, buf, def); return def; }
    if (v < lo || v > hi) logf_("ini: %s=%g is outside %g to %g, %g is used", key, v, lo, hi, clampf(v, lo, hi));
    return clampf(v, lo, hi);
}
static void fall_tags(const char *list)
{
    char b[sizeof cfg_fallList], *q;
    cfg_nFall = 0; snprintf(b, sizeof b, "%s", list);
    for (q = b; *q; q++) if (*q == ';' && (q == b || q[-1] == ' ' || q[-1] == '\t')) { *q = 0; break; }       /* a comment behind the list */
    _strlwr(b);                                                 /* the engine keeps every tag in lower case */
    for (q = strtok(b, ", \t\";"); q; q = strtok(NULL, ", \t\";")) {
        if (strlen(q) < sizeof cfg_fallTag[0] && cfg_nFall < MAX_FALL) strcpy(cfg_fallTag[cfg_nFall++], q);
        else logf_("ini: fall tag \"%s\" left out (%d tags of %d letters at most)", q, MAX_FALL, (int)sizeof cfg_fallTag[0] - 1);
    }
}
static void load_ini(const char *ini)
{
    cfg_enabled = GetPrivateProfileIntA(FL_SECT, "Enabled", 1, ini);
    cfg_log     = GetPrivateProfileIntA(FL_SECT, "Log", 1, ini);
    cfg_logfits = GetPrivateProfileIntA(FL_SECT, "LogFits", 300, ini);
    cfg_crews   = GetPrivateProfileIntA(FL_SECT, "CrewsStay", 1, ini);
    cfg_air     = GetPrivateProfileIntA(FL_SECT, "Airframes", 1, ini);
    cfg_rec     = GetPrivateProfileIntA(FL_SECT, "Record", 0, ini);
    if (cfg_logfits < 0) cfg_logfits = 0;
    if (cfg_logfits > 2000) cfg_logfits = 2000;
    GetPrivateProfileStringA(FL_SECT, "FallTags", FALL_TAGS, cfg_fallList, sizeof cfg_fallList, ini);
    fall_tags(cfg_fallList);
    if (!cfg_nFall) { strcpy(cfg_fallList, FALL_TAGS); fall_tags(cfg_fallList); }                  /* an empty list would leave them hanging in the air */
    for (int i = 0; i < N_OPT; i++) g_ini[i] = ini_float(g_opt[i].name, g_opt[i].dflt, g_opt[i].lo, g_opt[i].hi, ini);
}

/* An AI crew gets out of its gun, truck or car when an enemy with the def prop "tank" moves towards it (0x9B07C0). That question knows no height:
   they ran from everything that flew over them. The call in it that reads the enemy's velocity (0x9B08E9) goes through crush_vel(): none for a
   flyer in the air */
typedef float *(*VelFn)(void *ent, float *out);
static VelFn f_vel; static uint8_t *g_crush;                    /* the engine's; that call */
static int air_aloft(const void *ent);
static int aloft(const void *ent) { const Flyer *f = flies(ent); return f ? !f->landed : air_aloft(ent); }
static float *crush_vel(void *ent, float *out)
{
    if (!aloft(ent)) return f_vel(ent, out);
    out[0] = out[1] = out[2] = 0; return out;
}
/* a page the call can reach */
static uint8_t *alloc_near(const uint8_t *at)
{
    const uintptr_t g = 0x10000, a0 = (uintptr_t)at & ~(g - 1); MEMORY_BASIC_INFORMATION m;
    for (uintptr_t d = g; d < 0x7FF00000; d += g) for (int s = 0; s < 2; s++) {
        uintptr_t a = s ? a0 + d : a0 - d;
        if ((!s && a0 < d + g) || !VirtualQuery((void *)a, &m, sizeof m) || m.State != MEM_FREE) continue;
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); if (p) return p;
    }
    return NULL;
}
/* a call of the engine goes through this dll; *old: where it went before (the engine's function or another dll's). NULL = done */
static const char *redirect(uint8_t *p, void *to, void **old)
{
    uint8_t *s = alloc_near(p); DWORD was;
    if (!s) return "no memory near the engine";
    memcpy(s, "\xFF\x25\0\0\0\0", 6); memcpy(s + 6, &to, 8);
    if (!VirtualProtect(s, 0x1000, PAGE_EXECUTE_READ, &was) || !VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &was)) { VirtualFree(s, 0, MEM_RELEASE); return "Windows does not allow it"; }
    *old = rel32_target(p, 1, 5);
    InterlockedExchange((volatile LONG *)(p + 1), (LONG)(s - (p + 5))); VirtualProtect(p + 1, 4, was, &was);
    FlushInstructionCache(GetCurrentProcess(), p, 5); return NULL;
}
static const char *crews_stay(void)                             /* NULL = done */
{
    int n; uint8_t *p = find_sig_one(SIG_CRUSH, &n); const char *no;
    g_crush = NULL; if (!p) return "NOT found in the engine";
    if ((no = redirect(p + 8, (void *)crush_vel, (void **)&f_vel))) return no;
    g_crush = p + 8; return NULL;
}
/* The two places of at range, each for itself. The jump inside the brain's look (0x9A76A7) is GEM Melee's, and it loads after this dll and looks for it untouched: so the look's slot, one level up */
static int at_range(const char **near_, const char **way)
{
    static const char lost[] = "NOT found in the engine"; DWORD was; *near_ = *way = lost;
    if (g_lookSlot && *g_lookSlot == (void *)hk_look) *near_ = NULL;       /* has it already */
    else if (g_lookSlot) {
        f_look = (LookFn)*g_lookSlot; *near_ = "Windows does not allow it";
        if (VirtualProtect(g_lookSlot, 8, PAGE_READWRITE, &was)) { InterlockedExchangePointer(g_lookSlot, (void *)hk_look); VirtualProtect(g_lookSlot, 8, was, &was); *near_ = NULL; }
    }
    if (f_way) *way = NULL;
    else if (g_jWay[0]) { void *w; *way = redirect(g_jWay[0], (void *)hk_traffic, (void **)&f_way); if (!*way) *way = redirect(g_jWay[1], (void *)hk_traffic, &w); }
    return !*near_ && !*way;
}

#include "airframe.inc"

static void install(uint8_t *base, const char *exe)             /* base = the exe's image */
{
    static const char stop[] = "a def with {Chassis \"flyer\"} or {Chassis \"airframe\"} will stop the load with \"Unknown chassis\"";
    if (_strnicmp(exe, "call_to_arms", 12)) return;
    if (!cfg_enabled) { logf_(FL_NAME " " FL_VERSION ": Enabled=0, not installed; %s", stop); return; }
    const char *err = find_all(base), *how = "";
    logf_(FL_NAME " " FL_VERSION " loaded into %s (timestamp %08X)", exe, g_timestamp);
    kw_link();
    int ok = !err && flyer_register(&how);
    logf_("%-22s %s%s", "chassis \"flyer\"", ok ? "ON: " : "OFF: ", err ? err : how);
    if (!ok) logf_("%s", stop);
    if (err) return;
    if (!o_rec || !g_okOff) logf_("engine:%s%s", o_rec ? "" : " netcode position NOT found: a client's flyer can stay 5 m beside the server's after a teleport", g_okOff ? "" : " switch-off NOT found: a flyer a mission script switched off still makes others go round it");
    if (!o_skel || !o_num) logf_("engine:%s%s", o_skel ? "" : " skeleton name NOT found: \"_xx\" does not mark a wreck, only the fall tags do", o_num ? "" : " entity number NOT found: AltitudeSpread does nothing");
    if (!g_heliRet || !g_runRet) logf_("the engine's helicopter test was NOT found: %s", g_heliRet ? "soldiers jump aside under a flyer" : "flyers brake for units below them, soldiers jump aside");
    if (!f_relation) logf_("the engine's test for friend or enemy was NOT found: flyers keep apart from enemies as from their own");
    if (!o_brain) logf_("the leader of a group was NOT found in the engine: a group of big flyers may never come to rest");
    if (o_brain && !f_noPost) logf_("the places for a clicked group were NOT found in the engine: its flyers fly to the clicked point first, two groups sent to one point may never come to rest");
    if (!o_guns) logf_("the way its brain picks a gun was NOT found in the engine: with two enemies the hull may swing to and fro between its guns (GunHold does nothing)");
    else if (!f_reachOf) logf_("how far a gun shoots was NOT found in the engine: with two enemies the hull may turn for a gun that does not reach its own");
    if (!f_bound) logf_("the engine's guard at the edge of the map was NOT found: making way for each other, flyers may leave it");
    if (!f_mayDrive) logf_("the engine's question 'may it drive' was NOT found: up, down and sideways by key work without fuel, too");
    if (!f_area) logf_("a unit's ground area was NOT found in the engine: a flyer whose def lacks the prop obstacle_ignore_height crashes when it is moved");
    if (!f_client) logf_("the engine's question 'is this a client' was NOT found: in multiplayer flyers that hang may sit a little beside where the server has them");
    err = solids_find();
    logf_("engine: eChassisTrack vtable exe+0x%llX | fit exe+0x%llX tick exe+0x%llX load exe+0x%llX | create exe+0x%llX list head exe+0x%llX guard %d | place exe+0x%llX",
          EXE_OFF(V_TRACK), EXE_OFF(V_TRACK[S_FIT]), EXE_OFF(V_TRACK[S_TICK]), EXE_OFF(V_TRACK[S_LOAD]), EXE_OFF(f_trackCreate), EXE_OFF(g_head), (int)*g_guard, EXE_OFF(f_place));
    char hk[200] = "";
    for (size_t i = 0; i < N_PINS; i++) if (!in_text(V_TRACK[g_pins[i].slot])) snprintf(hk + strlen(hk), sizeof hk - strlen(hk), " %d (%s)", g_pins[i].slot, g_pins[i].what);
    logf_("engine: path step exe+0x%llX, speed control exe+0x%llX, MoveTo exe+0x%llX | slots another dll has hooked, chained:%s", EXE_OFF(V_TRACK[S_RAIL]), EXE_OFF(V_TRACK[S_SPEED]), EXE_OFF(V_TRACK[S_MOVE]), hk[0] ? hk : " none");
    logf_("engine: terrain height exe+0x%llX, water surface exe+0x%llX, scene exe+0x%llX", EXE_OFF(f_ground), EXE_OFF(f_surface), EXE_OFF(g_scene));
    logf_("flies over things: %s%s", err ? "OFF, houses and walls are flown through: " : "ON", err ? err : "");
    if (!err) logf_("engine: collision grid exe+0x%llX, volume refresh exe+0x%llX", EXE_OFF(g_so.mgr), EXE_OFF(g_so.fresh));
    logf_("engine: reader push exe+0x%llX keyword test exe+0x%llX token exe+0x%llX float exe+0x%llX | name +0x%X | battle clock %s, quant length %s | entity tags %s%s",
          EXE_OFF(f_push), EXE_OFF(f_isKw), EXE_OFF(f_readTok), EXE_OFF(f_readFloat), o_name, g_okClock ? "found" : "NOT found (PC clock)", g_simQ ? "found" : "NOT found (50 ms)",
          g_okTags ? "found" : "NOT found, only wreck skeletons fall: ", g_okTags ? "" : g_tagsWhy);
    const char *no = cfg_crews ? crews_stay() : "CrewsStay=0";
    logf_("AI crews stay at their guns and in their trucks under a flyer: %s%s", no ? "OFF, they get out as before a tank: " : "ON", no ? no : "");
    if (g_crush) logf_("engine: question for a tank, velocity call exe+0x%llX -> exe+0x%llX%s", EXE_OFF(g_crush), EXE_OFF(f_vel), in_text((void *)f_vel) ? "" : " (another dll's, chained)");
    const char *q[2]; int all_ = at_range(&q[0], &q[1]);
    logf_("fights at range (StandOff): %s%s%s%s%s%s%s", all_ ? "ON" : "not all of it:", q[0] ? " | how near its brain goes " : "", q[0] ? q[0] : "", q[1] ? " | waiting on its way " : "", q[1] ? q[1] : "",
          o_itemTags ? "" : " | a weapon's tags NOT found: a flyer with a melee weapon needs {StandOff 0}", g_okShoots ? "" : " | \"is shooting\" NOT found: it flies on after 15 s although it shoots");
    if (g_lookSlot && g_jWay[0]) logf_("engine: look slot exe+0x%llX -> exe+0x%llX%s, traffic exe+0x%llX and +0x%llX -> exe+0x%llX, item tags +0x%X",
          EXE_OFF(g_lookSlot), EXE_OFF(f_look), in_text((void *)f_look) ? "" : " (another dll's, chained)", EXE_OFF(g_jWay[0]), EXE_OFF(g_jWay[1]), EXE_OFF(f_way), o_itemTags);
    air_install();
    char line[1000] = "";
    for (int i = 0; i < N_OPT; i++) snprintf(line + strlen(line), sizeof line - strlen(line), " %s %g", g_opt[i].name, g_ini[i]);
    logf_("ini defaults:%s | fall tags: %s", line, cfg_fallList);
}

#ifndef FL_TEST
#ifdef FL_LIVE
/* live check build only (live_check.py, never shipped): run in a real engine process after its static initialisers.
   Walks the type list, then create / clone / copy / destroy on the engine's own classes. 1 = all as expected. */
__declspec(dllexport) DWORD WINAPI fl_selftest(LPVOID arg)
{
    (void)arg;
    if (!V_TRACK || !g_head || !f_trackCreate) { logf_("selftest: not installed"); return 2; }
    int n = 0, mine = 0, ok = 1; char names[600] = "";
    for (Node *p = *g_head; p && n < 40; p = p->next, n++) {
        const char *s = p->rec && p->rec->name ? p->rec->name : "?";
        if (strlen(names) + strlen(s) + 4 < sizeof names) { strcat(names, s); strcat(names, p->next ? ", " : ""); }
        if (p->rec == &g_rec) mine = p->next ? 1 : 2;
    }
    logf_("selftest: chassis types (%d): %s | guard %d | flyer %s", n, names, (int)*g_guard, mine == 2 ? "last in the list" : mine ? "in the list" : "NOT in the list");
    if (!mine || n < 2) ok = 0;
    logf_("selftest: create");
    uint8_t *ch = g_rec.create();
    Flyer *f = flyer_of(ch);
    const char *nm = ch ? ms_text((MsString *)(ch + o_name + NAME_STR), 60) : NULL;
    logf_("selftest: created %s, name \"%s\", altitude %.0f", f ? "a flyer" : "NOT a flyer", nm ? nm : "(unreadable)", f ? f->alt : -1.f);
    if (!f || !nm || strcmp(nm, "flyer")) ok = 0;
    if (!f) return 3;
    int mvOk = VT(ch)[S_MOVE] == (void *)hk_moveto && (void *)f->o_move == V_TRACK[S_MOVE] && VT(ch)[S_RAIL] == (void *)hk_rail && (void *)f->o_rail == V_TRACK[S_RAIL]
            && VT(ch)[S_SPEED] == (void *)hk_speed && VT(ch)[S_COST] == (void *)hk_cost && VT(ch)[S_BUILD] == (void *)hk_build && (void *)f->o_build == V_TRACK[S_BUILD] && VT(ch)[S_STEP] == V_TRACK[S_STEP]
            && VT(ch)[S_ROUTE] == (void *)hk_route && (void *)f->o_route == V_TRACK[S_ROUTE] && VT(ch)[S_KEYS] == (void *)hk_keys && (void *)f->o_keys == V_TRACK[S_KEYS] && VT(ch)[S_KEY] == (void *)hk_key && (void *)f->o_key == V_TRACK[S_KEY] && *((uint8_t *)ch + CH_NOSLOPE) == 1;
    logf_("selftest: move slots %s (MoveTo exe+0x%llX %s, move step exe+0x%llX)", mvOk ? "are the flyer's" : "NOT hooked", EXE_OFF(f->o_move), in_text((void *)f->o_move) ? "engine code" : "another dll's", EXE_OFF(VT(ch)[S_STEP]));
    if (!mvOk) ok = 0;
    /* the small questions, on the engine's own object */
    int cls = ((KindFn)VT(ch)[S_CLASS])(ch), trk = f->o_class(ch), up = ((FlagFn)VT(ch)[S_DOWN])(ch), aw = ((FlagFn)VT(ch)[S_AWAKE])(ch);
    float info[8] = { 0, 0, 1000.f, 0, 0, 3.f, 0, 0 };
    float c0 = f->o_cost(ch, info), c1 = ((CostFn)VT(ch)[S_COST])(ch, info), r = F32(ch, CH_RADIUS);
    logf_("selftest: class id %d (track's own %d), in the air %d, awake %d | price of 50 m with a turn on the spot: engine %.2f, flyer %.2f (radius %.1f)", cls, trk, up, aw, c0, c1, r);
    if (cls != 7 || trk != 3 || up || !isfinite(c0) || c1 < c0) ok = 0;
    logf_("selftest: clone");
    uint8_t *cl = ((NewFn)VT(ch)[S_NEW])(ch);
    Flyer *cf = flyer_of(cl);
    logf_("selftest: clone is %s", cf ? "a flyer" : "NOT a flyer");
    if (!cf) ok = 0;
    f->alt = 123.f; f->fallT = 1.7f;
    logf_("selftest: copy");
    if (cl) ((CopyFn)VT(cl)[S_COPY])(cl, ch, 0);
    const char *cn = cl ? ms_text((MsString *)(cl + o_name + NAME_STR), 60) : NULL;
    logf_("selftest: copy done, clone altitude %.0f, FallTime %.1f, clone name \"%s\"", cf ? cf->alt : -1.f, cf ? cf->fallT : -1.f, cn ? cn : "(unreadable)");
    if (cf && (cf->alt != 123.f || cf->fallT != 1.7f)) ok = 0;
    /* eReferenced count at +8: the engine deletes at 0. A count left over makes its destructor assert, and the editor's
       assert log has no buffer before WinMain, so the write never returns (seen Dec 19 2026). */
    logf_("selftest: destroy (reference counts: flyer %d, clone %d)", (int)U32(ch, 8), cl ? (int)U32(cl, 8) : -1);
    U32(ch, 8) = 0; if (cl) U32(cl, 8) = 0;
    if (cl) ((DtorFn)VT(cl)[S_DTOR])(cl, 1);
    ((DtorFn)VT(ch)[S_DTOR])(ch, 1);
    logf_("selftest: %s, %ld flyer blocks live", ok ? "ALL OK" : "SOME FAILED", (long)g_live);
    return ok && !g_live ? 1 : 4;
}
#endif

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
        snprintf(g_fr.path, sizeof g_fr.path, "%.*srec", (int)strlen(g_logpath) - 3, g_logpath);
        load_ini(ini);
        if (cfg_rec) logf_("Record=1: every flight goes into %s", g_fr.path);
        install((uint8_t *)GetModuleHandleW(NULL), nm);
    }
    return TRUE;
}

#else
/* ------------------------------------------------------------------------------------ */
/* offline test: fl_test.exe [<exe>]                                                    */
/* ------------------------------------------------------------------------------------ */
static int g_fail;
#define CHECK(c, ...) do { int ok_ = (c); printf("  %-4s ", ok_ ? "ok" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) g_fail = 1; } while (0)

/* fake engine: a chassis object, an entity, a terrain, a clock, a reader */
static uint32_t t_clk[2] = { 1000, 33 };                       /* battle clock, quant length */
#define t_clock t_clk[0]
#define t_quant t_clk[1]
static void pass(uint32_t ms) { t_quant = ms; t_clock += ms; }
static float (*t_terrain)(float x, float y);
static float terr_flat(float x, float y) { (void)x; (void)y; return 100.f; }
static float terr_step(float x, float y) { (void)y; return x < 1000.f ? 100.f : 220.f; }            /* a 6 m wall at x = 1000 */
static float terr_hill(float x, float y) { (void)y; return 100.f + 40.f * sinf(x * 0.01f); }
static float terr_zero(float x, float y) { (void)x; (void)y; return 0; }
static float terr_ramp(float x, float y) { (void)y; return 100.f + 0.2f * x; }                      /* an even 11 degree slope */
static float terr_pit(float x, float y) { return x * x + y * y < 80.f * 80.f ? 20.f : 100.f; }      /* a crater 4 m deep, 8 m wide */
static float t_water = -1e9f; static int (*t_isWater)(float x, float y);
static float fk_ground(const float *p) { return t_terrain(p[0], p[1]); }
static char  fk_surface(void *scene, float *p) { (void)scene; if (!t_isWater || !t_isWater(p[0], p[1])) return 0; float g = t_terrain(p[0], p[1]); p[2] = t_water > g ? t_water : g; return 1; }
static void *fk_ground_[16] = { 0, 0, 0, fk_ground_ }, *fk_scene = fk_ground_;      /* a scene with a terrain */
static float terr_lake(float x, float y) { (void)y; return x > 500.f && x < 1500.f ? 0.f : 100.f; }
static int   water_lake(float x, float y) { (void)y; return x > 500.f && x < 1500.f; }
static float terr_thin(float x, float y) { (void)y; return x > 1000.f && x < 1012.f ? 180.f : 100.f; }     /* a rampart 4 m high, 60 cm thick */
static float terr_cliff(float x, float y) { (void)y; return x < 1000.f ? 100.f : 300.f; }                 /* 10 m */
static void *fk_vt[N_SLOTS + 2];
static uint8_t fk_col[8], fk_link[0x100];
static int n_dtor, n_tick, n_copy, n_load;
#define T_ENT 0x1000
static uint8_t *fk_alloc(void)
{
    uint8_t *ch = calloc(1, 0x920 + T_ENT), *ent = ch + 0x920;
    PTR(ch, CH_ENT) = ent; VT(ch) = &fk_vt[1]; F32(ch, CH_DIR) = 1; PTR(ent, ENT_LINK) = fk_link;
    F32(ent, ENT_MAT) = F32(ent, ENT_MAT + 0x10) = F32(ent, ENT_MAT + 0x20) = 1; F32(ch, CH_RADIUS) = 60.f; F32(ch, CH_BRAKE) = 130e-6f;
    return ch;
}
static void *fk_dtor(void *ch, unsigned fl) { n_dtor++; if (fl & 1) free(ch); return ch; }
static void  fk_load(void *ch, int id, void *rd) { (void)ch; (void)id; (void)rd; n_load++; }
static void *fk_new(void *src) { (void)src; return fk_alloc(); }
static void *fk_copy(void *ch, void *src, unsigned fl) { (void)src; (void)fl; n_copy++; return ch; }
static void *fk_fit(void *ch, float *out, const float *pos, const float *dir)
{
    const float *p = pos ? pos : &F32(PTR(ch, CH_ENT), ENT_POS);
    float dx, dy, x = p[0], y = p[1]; facing(ch, dir, &dx, &dy);
    float sx = (t_terrain(x + 5.f, y) - t_terrain(x - 5.f, y)) * 0.1f, sy = (t_terrain(x, y + 5.f) - t_terrain(x, y - 5.f)) * 0.1f;
    attitude(out, dx, dy, atanf(-(sy * dx - sx * dy)), atanf(-(sx * dx + sy * dy)));                 /* lies as the ground does */
    out[9] = x; out[10] = y; out[11] = t_terrain(x, y);
    return out;
}
static int  fk_class(void *ch) { (void)ch; return 3; }
static char fk_awake(void *ch) { return F32(ch, CH_SPEED) != 0; }
static void fk_keys(void *ch, uint8_t *mask) { (void)ch; *mask |= 15; }
static char fk_no(void *ch) { (void)ch; return 0; }
static char fk_yes(void *ch) { (void)ch; return 1; }
static float fk_cost(void *ch, void *info) { (void)ch; return F32(info, 8); }
static int  fk_rail(void *ch, void *mv, int mode) { (void)ch; (void)mv; (void)mode; return 3; }
static void fk_speed(void *ch, float left) { (void)ch; (void)left; }
static int  t_area; static void *fk_area(void *ent) { return t_area ? ent : NULL; }
static int  n_route; static void fk_route(void *ch, void *cursor) { (void)ch; (void)cursor; n_route++; }
static void (*t_inTick)(void *ch);
static void  fk_tick(void *ch) { n_tick++; if (t_inTick) t_inTick(ch); }
static int   t_block;
/* the engine's MoveTo: fit straight into the entity matrix; blocked = the unit is fitted where it stands */
static void  fk_moveto(void *ch, const float *pos2, const float *dir2, float dist)
{
    (void)dist;
    uint8_t *ent = PTR(ch, CH_ENT);
    float p[3] = { pos2[0], pos2[1], 0 }, d[3] = { dir2[0], dir2[1], 0 };
    if (t_block) { p[0] = F32(ent, ENT_POS); p[1] = F32(ent, ENT_POS + 4); }
    F32(ch, CH_DIR) = dir2[0]; F32(ch, CH_DIR + 4) = dir2[1];
    ((FitFn)VT(ch)[S_FIT])(ch, &F32(ent, ENT_MAT), p, d);
}
static void  fk_stub(void) {}
static void  fk_place(void *ch, const float *pos2, const float *dir2, int keepUp)
{
    (void)keepUp;
    float p[3] = { pos2[0], pos2[1], 0 }, d[3] = { dir2[0], dir2[1], 0 };
    F32(ch, CH_DIR) = dir2[0]; F32(ch, CH_DIR + 4) = dir2[1];
    ((FitFn)VT(ch)[S_FIT])(ch, &F32(PTR(ch, CH_ENT), ENT_MAT), p, d);
}
static uint8_t *fk_trackCreate_(void) { return fk_alloc(); }
static void *fk_nameCtor(void *n, const char *s) { strcpy(n, s); return n; }
static void *fk_nameAssign(void *d, void *s) { strcpy(d, s); return d; }
static void  fk_nameDtor(void *n) { (void)n; }
/* fake reader: a token list; the top keyword table decides whether the next token is a keyword */
static uint8_t t_rd[0x100], t_tok[0x40];
static void *t_stack[4];
static const char *t_word; static float t_value;
static char  fk_isKw(void *rd, int type, int id) { (void)type; (void)id; Kw *k = ((Kw **)PTR(rd, RD_KW_END))[-1]; for (; k; k = k->next) if (!_stricmp(k->name, t_word)) return 1; return 0; }
static void *fk_readTok(void *rd, int type) { (void)type; Kw *k = ((Kw **)PTR(rd, RD_KW_END))[-1]; for (; k; k = k->next) if (!_stricmp(k->name, t_word)) U32(t_tok, TOK_ID) = (uint32_t)k->id; return t_tok; }
static float fk_readFloat(void *rd) { (void)rd; return t_value; }
static void  fk_push(void *vec, void *where, void *val) { (void)vec; (void)where; (void)val; printf("  FAIL push slow path taken\n"); g_fail = 1; }

static float g_builtR, g_builtX, g_builtY, g_builtTo[2]; static int g_ownMoved, g_nBuilt, g_fits; static uint8_t g_builtOut[0x40];
static float g_builtPiv, g_builtDir[2]; static uint32_t g_builtFl;
static void *fk_build(void *ch, void *pts, void *out, int flag) { (void)flag; g_builtR = F32(ch, CH_RADIUS); g_builtPiv = FLYER(ch)->pivot; g_builtDir[0] = F32(ch, CH_DIR); g_builtDir[1] = F32(ch, CH_DIR + 4); g_builtFl = U32(ch, CH_FLAGS); float *e = (float *)PTR(pts, 8); if (e) { g_builtX = e[-3]; g_builtY = e[-2]; g_builtTo[0] = ((float *)PTR(pts, 0))[0]; g_builtTo[1] = ((float *)PTR(pts, 0))[1]; } if (out) PTR(out, 0x20) = ++g_nBuilt >= g_fits ? out : NULL; return ch; }
static float t_sent[3];                                         /* the message an order's progress goes in */
static void fk_tell(void *ch, void *out) { (void)out; t_sent[0] = F32(ch, CH_DIR); t_sent[1] = F32(ch, CH_DIR + 4); t_sent[2] = F32(ch, CH_SPEED); }
static void fk_hear(void *ch, void *in) { (void)in; F32(ch, CH_DIR) = t_sent[0]; F32(ch, CH_DIR + 4) = t_sent[1]; F32(ch, CH_SPEED) = t_sent[2]; }
/* one of the player's keys goes down or up, as 0x854920 does it: byte 8 = which (8 = W), bit 17 of the dword at 0x18 = down */
static void *fk_key(void *ch, const void *cmd) { uint32_t b = 1u << (((const uint8_t *)cmd)[8] - 8), k = U32(ch, CH_KEYS), no = (U32(ch, CH_FLAGS) & 0x80 ? 2u : 0) | (U32(ch, CH_FLAGS) & 0x40 ? 1u : 0); U32(ch, CH_KEYS) = (U32((uint8_t *)cmd, 0x18) >> 17 & 1 ? k | b : k & ~b) & ~no; return ch; }
static void fake_engine(void)
{
    fk_vt[0] = fk_col;
    for (int i = 0; i < N_SLOTS; i++) fk_vt[1 + i] = (void *)fk_stub;
    fk_vt[1 + S_DTOR] = (void *)fk_dtor;   fk_vt[1 + S_LOAD] = (void *)fk_load;   fk_vt[1 + S_NEW] = (void *)fk_new;
    fk_vt[1 + S_COPY] = (void *)fk_copy;   fk_vt[1 + S_FIT] = (void *)fk_fit;     fk_vt[1 + S_TICK] = (void *)fk_tick;
    fk_vt[1 + S_MOVE] = (void *)fk_moveto; fk_vt[1 + S_CLASS] = (void *)fk_class; fk_vt[1 + S_AWAKE] = (void *)fk_awake;
    fk_vt[1 + S_BUILD] = (void *)fk_build;
    fk_vt[1 + S_DOWN] = (void *)fk_no;     fk_vt[1 + S_SLOPE] = (void *)fk_yes;   fk_vt[1 + S_COST] = (void *)fk_cost;
    fk_vt[1 + S_RAIL] = (void *)fk_rail;   fk_vt[1 + S_SPEED] = (void *)fk_speed; fk_vt[1 + S_ROUTE] = (void *)fk_route;
    fk_vt[1 + S_TELL] = (void *)fk_tell;   fk_vt[1 + S_HEAR] = (void *)fk_hear;   fk_vt[1 + S_KEYS] = (void *)fk_keys; fk_vt[1 + S_KEY] = (void *)fk_key;
    V_TRACK = &fk_vt[1];
    f_trackCreate = (CreateFn)fk_trackCreate_; f_nameCtor = fk_nameCtor; f_nameAssign = fk_nameAssign; f_nameDtor = fk_nameDtor;
    f_ground = fk_ground; f_surface = fk_surface; g_scene = &fk_scene;
    if (!g_heliRet) g_heliRet = g_runRet = (uint8_t *)g_magic;  /* the simulations have the real ones */
    f_place = fk_place; f_isKw = fk_isKw; f_readTok = fk_readTok; f_readFloat = fk_readFloat; f_push = fk_push;
    o_name = 0x3C8; o_skel = 0xC8; o_num = 0xDAA; g_simClk = &t_clk[0]; g_simQ = &t_clk[1]; g_okClock = 1; g_okTags = 0; g_base = NULL;
    t_terrain = terr_flat; t_clock = 1000;
    PTR(t_rd, RD_KW_VEC) = (uint8_t *)&t_stack[0]; PTR(t_rd, RD_KW_END) = (uint8_t *)&t_stack[1]; PTR(t_rd, RD_KW_CAP) = (uint8_t *)&t_stack[4];
    t_stack[0] = NULL;
    kw_link();
    cfg_log = 0;
}

/* ---- driving it the way the engine does -------------------------------------------- */
static float t_seenDir, t_mvP[2], t_mvS;
static void note_dir(void *ch) { t_seenDir = atan2f(F32(ch, CH_DIR + 4), F32(ch, CH_DIR)); }
static void slow_step(void *ch) { float d[2] = { 1, 0 }; F32(ch, CH_SPEED) *= 0.9f; ((MoveFn)VT(ch)[S_MOVE])(ch, t_mvP, d, t_mvS); }      /* the engine's own step without an order */
static float t_up, t_len; static float terr_up(float x, float y) { (void)y; return 100.f + t_up * clampf(x, 0, t_len); }        /* a slope from 0 to t_len, level behind it */
static float t_level; static float terr_level(float x, float y) { (void)x; (void)y; return t_level; }                                 /* level, as high as the test says */
static uint8_t *g_ch, *g_ent; static Flyer *g_f;
#define EX F32(g_ent, ENT_POS)
#define EY F32(g_ent, ENT_POS + 4)
#define EZ F32(g_ent, ENT_POS + 8)
#define TICK() ((TickFn)VT(g_ch)[S_TICK])(g_ch)
static struct { float speed, dx, dy; } t_hand;
/* flown by hand: the key step sits in the tick and asks for the spot one step ahead */
static void hand_step(void *ch)
{
    float s = t_hand.speed * t_quant * 0.001f, p[2] = { EX + t_hand.dx * s, EY + t_hand.dy * s }, d[2] = { t_hand.dx, t_hand.dy };
    F32(ch, CH_SPEED) = fabsf(t_hand.speed) * 0.001f; U32(ch, CH_WAY) = t_hand.speed < 0 ? (uint32_t)-1 : 1;     /* below 0: backwards */
    ((MoveFn)VT(ch)[S_MOVE])(ch, p, d, s);
}
/* the turn key alone, in the tick, or the netcode with that turn between two: the engine asks for the pose with the new heading, sets it and moves nothing */
static float t_spotDir;
static void spot_key(void *ch)
{
    float q[3] = { EX, EY, EZ }, e[3] = { cosf(t_spotDir), sinf(t_spotDir), 0 }, m[12];
    ((FitFn)VT(ch)[S_FIT])(ch, m, q, e); memcpy(&F32(g_ent, ENT_MAT), m, 48); memcpy(&F32(ch, CH_DIR), e, 8);
}
/* the turn for its gun, 0x876B10: the pose goes straight into the entity's matrix */
static void spot_gun(void *ch)
{
    float e[3] = { cosf(t_spotDir), sinf(t_spotDir), 0 };
    memcpy(&F32(ch, CH_DIR), e, 8); F32(ch, CH_SPEED) = 0; ((FitFn)VT(ch)[S_FIT])(ch, &F32(g_ent, ENT_MAT), &F32(g_ent, ENT_POS), e);
}
/* one quant of flight by hand; speed < 0: hands off the keys */
static void fly(uint32_t ms, float speed, float dx, float dy)
{
    pass(ms); U32(g_ch, CH_MANUAL) = 1;
    t_hand.speed = speed; t_hand.dx = dx; t_hand.dy = dy;
    t_inTick = speed >= 0 ? hand_step : NULL; if (speed < 0) F32(g_ch, CH_SPEED) = 0;
    TICK(); t_inTick = NULL;
}
static void idle(uint32_t ms, int n) { U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = 0; for (; n > 0; n--) { pass(ms); TICK(); } }
/* the engine places it anew (spawn): height, facing +x, level */
static void spawn(float x, float y)
{
    Flyer *f = g_f; float p[2] = { x, y }, d[2] = { 1, 0 };
    U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = 0; U32(g_ent, ENT_FLAGS) = 0;
    f->init = f->adopted = f->away = f->falling = f->landed = f->railOn = f->noseOn = f->corr = 0; f->vx = f->vy = f->raise = f->side = 0; f->nMove = 0; f->nTop = 0;
    pass(33); fk_place(g_ch, p, d, 0); TICK();
}
static float ortho_err(const float *m)
{
    float e = 0;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
        float d = m[i * 3] * m[j * 3] + m[i * 3 + 1] * m[j * 3 + 1] + m[i * 3 + 2] * m[j * 3 + 2] - (i == j ? 1.f : 0.f);
        if (fabsf(d) > e) e = fabsf(d);
    }
    return e;
}
static uint8_t t_tagmem[2 * NAME_SIZE];
static void tag(const char *name)                              /* NULL = no tags */
{
    uint8_t *tc = g_ent + o_tags; MsString *ms = (MsString *)(t_tagmem + NAME_STR);
    PTR(tc, TC_SELF_A) = tc; PTR(tc, TC_SELF_B) = tc; PTR(tc, TC_VEC_BEG) = t_tagmem; PTR(tc, TC_VEC_END) = t_tagmem + (name ? NAME_SIZE : 0);
    if (name) { strcpy(ms->u.buf, name); ms->size = strlen(name); ms->cap = 15; }
}
static void skeleton(const char *name) { MsString *m = (MsString *)(g_ent + o_skel); strcpy(m->u.buf, name); m->size = strlen(name); m->cap = 15; }

static void test_object(void)
{
    float m[12], b, p;
    attitude(m, 1, 0, 0, 0);
    CHECK(m[0] == 1 && m[4] == 1 && m[8] == 1 && ortho_err(m) < 1e-5f, "level attitude = identity for facing +x (side = +y, up = +z)");
    attitude(m, 0.6f, 0.8f, 0.3f, -0.1f);
    float det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
    lean_of(m + 6, 0.6f, 0.8f, &b, &p);
    CHECK(ortho_err(m) < 1e-4f && fabsf(det - 1.f) < 1e-4f && fabsf(b - 0.3f) < 1e-5f && fabsf(p + 0.1f) < 1e-5f, "banked + pitched attitude is a rotation (det %.4f, error %.6f) and reads back as bank %.2f pitch %.2f", det, ortho_err(m), b, p);
    attitude(m, 1, 0, 0.3f, 0);
    CHECK(m[7] > 0.2f && m[5] < -0.2f, "bank > 0 leans up toward the side row (inside of a turn to +side): up.y %.2f side.z %.2f", m[7], m[5]);
    attitude(m, 1, 0, 0, 0.2f);
    CHECK(m[6] > 0.1f && m[2] < -0.1f, "pitch > 0 = nose down: up.x %.2f forward.z %.2f", m[6], m[2]);

    uint8_t *ch = g_ch; Flyer *f = g_f;
    CHECK(f && ch[CH_NOSLOPE] == 1 && VT(ch) != V_TRACK && VT(ch)[-1] == fk_col && !strcmp((char *)ch + o_name, "flyer"), "create: flyer vtable on the object, RTTI pointer kept, name \"flyer\"");
    static const struct { int slot; void *mine, *old; } S[] = { { S_DTOR, hk_dtor, fk_dtor }, { S_LOAD, hk_load, fk_load }, { S_NEW, hk_new, fk_new }, { S_COPY, hk_copy, fk_copy }, { S_CLASS, hk_class, fk_class },
        { S_FIT, hk_fit, fk_fit }, { S_TICK, hk_tick, fk_tick }, { S_AWAKE, hk_awake, fk_awake }, { S_DOWN, hk_down, fk_no }, { S_COST, hk_cost, fk_cost }, { S_BUILD, hk_build, fk_build }, { S_RAIL, hk_rail, fk_rail },
        { S_SPEED, hk_speed, fk_speed }, { S_ROUTE, hk_route, fk_route }, { S_MOVE, hk_moveto, fk_moveto }, { S_SLOPE, hk_slope, fk_yes }, { S_TELL, hk_tell, fk_tell }, { S_HEAR, hk_hear, fk_hear }, { S_KEYS, hk_keys, fk_keys }, { S_KEY, hk_key, fk_key } };
    int mine = 0, other = 0;
    for (int i = 0; i < N_SLOTS; i++) if (VT(ch)[i] != V_TRACK[i]) mine++; else other++;
    for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) if (VT(ch)[S[i].slot] != S[i].mine || V_TRACK[S[i].slot] != S[i].old) mine = -99;
    CHECK(mine == 20 && other == 64 && f->o_fit == fk_fit && f->o_rail == fk_rail && f->o_move == fk_moveto && f->o_slope == fk_yes, "20 slots are the flyer's, 64 are the track chassis' own");

    int bad = 0, n0 = n_load;
    for (int i = 0; i < N_OPT; i++) {                           /* every keyword: inside its range, above it, below it */
        const Opt *o = &g_opt[i]; float keep = *opt_at(f, i), v[3] = { o->lo + 0.25f * (o->hi - o->lo), o->hi * 2 + 1, o->lo - 1 }, w[3] = { v[0], o->hi, o->lo };
        for (int k = 0; k < 3; k++) { t_word = o->name; t_value = v[k]; ((LoadFn)VT(ch)[S_LOAD])(ch, 5, t_rd); if (fabsf(*opt_at(f, i) - w[k] * o->unit) > 1e-4f * fabsf(w[k])) bad++; }
        *opt_at(f, i) = keep;
    }
    CHECK(!bad && n_load == n0 && PTR(t_rd, RD_KW_END) == (uint8_t *)&t_stack[1], "all %d keywords are read, held inside their range, and the reader stack is restored", N_OPT);
    t_word = "aLTITUDE"; t_value = 80.f; ((LoadFn)VT(ch)[S_LOAD])(ch, 5, t_rd);
    t_value = NAN; ((LoadFn)VT(ch)[S_LOAD])(ch, 5, t_rd);
    CHECK(f->alt == 80.f, "keyword case is ignored, a value that is no number changes nothing");
    t_word = "Locomotion"; ((LoadFn)VT(ch)[S_LOAD])(ch, 5, t_rd);
    ((LoadFn)VT(ch)[S_LOAD])(ch, -1, t_rd);
    CHECK(n_load == n0 + 2 && PTR(t_rd, RD_KW_END) == (uint8_t *)&t_stack[1], "other keywords and the negative ids go to the track Load");
    f->slide = 0.7f;
    uint8_t *cl = ((NewFn)VT(ch)[S_NEW])(ch); Flyer *cf = flyer_of(cl); float csl = cf ? cf->slide : -1.f;
    if (cf) cf->slide = 0.1f;
    ((CopyFn)VT(cl)[S_COPY])(cl, ch, 0);
    CHECK(cf && cf != f && cf->alt == 80.f && csl == 0.7f && cf->slide == 0.7f && n_copy == 1 && !cf->init && cf->o_fit == fk_fit, "a clone is a flyer with the source's settings and no pose of its own");
    ((DtorFn)VT(cl)[S_DTOR])(cl, 1);
    CHECK(n_dtor == 1 && g_live == 1, "destructor: engine destructor called, block freed (%ld live)", (long)g_live);
    settings_default(f);
    CHECK(f->alt == 60.f && fabsf(f->bankMax - 18.f * DEG) < 1e-6f && f->force == -1.f && f->turnA == -1.f && f->wide < 0 && cfg_nFall == 4, "defaults without an ini: Altitude 60, Bank 18, forces by its speed, four fall tags");
}

static void test_height(void)
{
    Flyer *f = g_f; float lo, hi, clear;
    spawn(0, 0);
    CHECK(fabsf(EZ - 160.f) < 0.01f && F32(g_ent, ENT_MAT + 0x20) == 1.f && f->adopted, "first placement: ground + altitude, level (z %.1f)", EZ);
    lo = 1e9f; hi = -1e9f;
    for (int i = 0; i < 200; i++) { fly(16, 200.f, 1, 0); if (EZ < lo) lo = EZ; if (EZ > hi) hi = EZ; }
    CHECK(fabsf(lo - 160.f) < 0.01f && fabsf(hi - 160.f) < 0.01f, "flat ground: height holds at 160 (min %.2f max %.2f)", lo, hi);

    t_terrain = terr_step; spawn(-500.f, 0); clear = 1e9f; float zAtWall = 0; int early = 0;
    for (int i = 0; i < 950; i++) {
        fly(16, 200.f, 1, 0); float g = terr_step(EX, 0);
        if (EZ - g < clear) clear = EZ - g;
        if (EX < 1000.f && EZ > 161.f) early = 1;
        if (EX >= 1000.f && !zAtWall) zAtWall = EZ;
    }
    CHECK(early && clear >= 24.f - 0.01f && fabsf(EZ - 280.f) < 4.f, "6 m wall: climbs before it (%.0f at the wall), never under %.0f over the ground, far behind it at %.1f (280 = altitude)", zAtWall, clear, EZ);

    t_terrain = terr_hill; spawn(0, 0); clear = 1e9f; int bad = 0;
    for (int i = 0; i < 300; i++) fly(33, 300.f, 1, 0);
    float jmax = 0, vprev = f->vz; lo = 1e9f; hi = -1e9f;
    for (int i = 0; i < 900; i++) {
        fly(33, 300.f, 1, 0); float c = EZ - terr_hill(EX, 0);
        if (!isfinite(EZ) || ortho_err(&F32(g_ent, ENT_MAT)) > 1e-3f) bad = 1;
        if (EZ < lo) lo = EZ; if (EZ > hi) hi = EZ; if (c < clear) clear = c;
        if (fabsf(f->vz - vprev) > jmax) jmax = fabsf(f->vz - vprev); vprev = f->vz;
    }
    CHECK(!bad && hi - lo < 12.f && clear >= 30.f && jmax < 40.f, "hills of 80 units at 300 units/s: it moves %.0f units up and down (z %.0f to %.0f), lowest clearance %.0f, climb rate changes at most %.0f units/s a tick", hi - lo, lo, hi, clear, jmax);
    float slo = 1e9f, shi = -1e9f;
    for (int i = 0; i < 1500; i++) { fly(33, 30.f, 1, 0); float c = EZ - terr_hill(EX, 0); if (c < slo) slo = c; if (c > shi) shi = c; }
    CHECK(slo >= 24.f - 0.01f && shi < 110.f, "the same hills at 30 units/s: clearance stays between %.0f and %.0f", slo, shi);

    t_terrain = terr_ramp; spawn(0, 0);
    for (int i = 0; i < 300; i++) fly(33, 100.f, 1, 0);
    float over = EZ - terr_ramp(EX, 0);
    CHECK(over > 45.f && over < 75.f && F32(g_ent, ENT_MAT + 0x20) > 0.999f, "climbing an even 11 degree slope at 100 units/s: %.1f over the ground, hull level", over);
    idle(33, 300);
    CHECK(fabsf(EZ - terr_ramp(EX, 0) - 60.f) < 0.6f && flyer_settled(f), "standing on the slope: at altitude (%.1f) and at rest", EZ - terr_ramp(EX, 0));
    t_terrain = terr_pit; spawn(0, 0); idle(33, 100); float zpit = EZ;
    f->radius = 0; spawn(0, 0);
    CHECK(zpit > 110.f && fabsf(EZ - 80.f) < 0.01f, "over a crater 4 m deep: hovers at %.0f (bed 20, rim 100), with TerrainRadius 0 at %.0f", zpit, EZ);
    f->radius = 200.f;

    static float (*const T[2])(float, float) = { terr_cliff, terr_thin }; static const char *const N[2] = { "a 10 m cliff", "a rampart 4 m high and 60 cm thick" };
    for (int c = 0; c < 2; c++) for (int k = 0; k < 2; k++) {
        t_terrain = T[c]; spawn(-500.f, 0); uint32_t q = k ? 50 : 16; float step = 0, zp = EZ; clear = 1e9f;
        while (EX < 2400.f) { fly(q, 174.f, 1, 0); if (EZ - zp > step) step = EZ - zp; if (EZ - T[c](EX, 0) < clear) clear = EZ - T[c](EX, 0); zp = EZ; }
        CHECK(step < 0.09f * q && clear > 24.f, "%s at 174 units/s, %u ms a tick: rises at most %.1f units a tick, lowest clearance %.0f", N[c], q, step, clear);
    }
    t_terrain = terr_lake; t_isWater = water_lake; t_water = 100.f; spawn(0, 0); lo = 1e9f; hi = -1e9f;
    while (EX < 2000.f) { fly(16, 174.f, 1, 0); if (EZ < lo) lo = EZ; if (EZ > hi) hi = EZ; }
    float qw[12], qwp[3] = { 1000.f, 0, 0 }, qwd[3] = { 1, 0, 0 }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, qw, qwp, qwd);
    CHECK(fabsf(lo - 160.f) < 0.01f && fabsf(hi - 160.f) < 0.01f && fabsf(qw[11] - 160.f) < 0.01f, "over a lake 5 m deep, level with its banks: height holds at 160 (min %.2f max %.2f), a question about a spot on it says %.0f", lo, hi, qw[11]);
    t_isWater = NULL; t_terrain = terr_flat;

    f->spread = 10.f; float zmin = 1e9f, zmax = 0;
    for (int i = 1; i <= 40; i++) { U16(g_ent, o_num) = (uint16_t)i; spawn(0, 0); idle(33, 120); if (EZ < zmin) zmin = EZ; if (EZ > zmax) zmax = EZ; }
    CHECK(zmin >= 149.f && zmin < 154.f && zmax <= 171.f && zmax > 166.f, "AltitudeSpread 10: forty units hover between %.0f and %.0f", zmin, zmax);
    f->spread = 0; f->lift = 0;
}

/* ---- things along the way: a list of boxes ------------------------------------------ */
static SolidBox t_box[8]; static int t_nBox, t_silent, t_asked; static float t_walk;        /* t_walk: the first one walks along +x */
static int box_collect(const void *self, float x, float y, float dx, float dy, float back, float ahead, float half, float zmin, int kinds, SolidBox *out, int cap)
{
    (void)self; (void)kinds; t_asked++; if (t_silent) return -1;
    float m = (ahead - back) * 0.5f; int n = 0; SoQ q = { .ux = dx, .uy = dy, .hl = (ahead + back) * 0.5f, .hw = half }; q.cx = x + dx * m; q.cy = y + dy * m;
    for (int i = 0; i < t_nBox; i++) {
        SolidBox b = t_box[i]; if (!i) { float w = SO_SOON * t_walk < SO_FAR ? SO_SOON * t_walk : SO_FAR; b.cx += 0.5f * w; b.hx += 0.5f * w; }
        if (b.top > zmin && so_hits_box(&q, &b) && n < cap) out[n++] = b;
    }
    return n;
}
static void thing(float x, float y, float hx, float hy, float top) { SolidBox b = { x, y, 1, 0, hx, hy, top, 0, top, 0 }; t_box[t_nBox++] = b; }
#define T_LOW 67.f
/* how far the underside is over the highest thing under the hull now; 1e9 = nothing there */
static float air(void)
{
    float r = 1e9f, u = 0;
    for (int i = 0; i < 4; i++) { float x = i & 1 ? 23.f : -23.f, y = i & 2 ? 26.f : -26.f, z = x * F32(g_ent, ENT_MAT + 8) + y * F32(g_ent, ENT_MAT + 0x14); if (z < u) u = z; }
    for (int i = 0; i < t_nBox; i++) if (fabsf(EX - t_box[i].cx) < t_box[i].hx + 23.f && fabsf(EY - t_box[i].cy) < t_box[i].hy + 26.f && EZ + T_LOW + u - t_box[i].top < r) r = EZ + T_LOW + u - t_box[i].top;
    return r;
}
static void test_over(void)
{
    Flyer *f = g_f; float worst, step, zp, v; int early;
    t_terrain = terr_flat; t_collect = box_collect; t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f; t_nBox = 0;
    static const struct { const char *what; float hx, top; } K[4] = { { "a house 12 m wide and 11 m high", 120, 320 }, { "a wall 7.5 m high and 40 cm thick", 4, 250 }, { "a tower 17 m high", 15, 440 }, { "a wall lower than its underside", 10, 200 } };
    for (int k = 0; k < 4; k++) for (int q = 5; q <= 50; q += 45) {
        t_nBox = 0; thing(1500, 0, K[k].hx, 60, K[k].top); spawn(0, 0); worst = 1e9f; step = 0; zp = EZ; early = 0; v = 1e9f; float hi = 0, vz = 0, lift = 0;
        for (int i = 0; i < 40000 / q && EX < 5000.f; i++) {
            fly((uint32_t)q, 174.f, 1, 0); if (air() < worst) worst = air();
            if (fabsf(EZ - zp) > step) step = fabsf(EZ - zp);
            zp = EZ; if (EX < 1500.f - K[k].hx - 100.f && EZ > 162.f) early = 1;
            if ((f->vz - vz) * 1000.f / q > lift) lift = (f->vz - vz) * 1000.f / q; vz = f->vz;
            if (i > 1500 / q && f->speed < v) v = f->speed; if (EZ > hi) hi = EZ;
        }
        int low = K[k].top < 201.f;
        CHECK(EX >= 5000.f && worst > (low ? 20.f : 12.f) && early == !low && step < 0.13f * q && v > 150.f && fabsf(EZ - 160.f) < (low ? 0.01f : 3.f) && lift < 401.f, "%s, %d ms a tick: %.0f units of air under the hull, highest at %.0f, at most %.1f units up or down a tick (lifts off with %.0f units/s^2), never slower than %.0f, back at %.0f", K[k].what, q, worst, hi, step, lift, v, EZ);
    }
    float tl = f->tall; f->tall = 350.f; t_nBox = 0; thing(1500, 0, 60, 60, 460); spawn(0, 0); float hi = 0; while (EX < 2500.f) { fly(16, 174.f, 1, 0); if (EZ > hi) hi = EZ; }
    t_box[0].top = 300; spawn(0, 0); float hi2 = 0; while (EX < 2500.f) { fly(16, 174.f, 1, 0); if (EZ > hi2) hi2 = EZ; }
    CHECK(hi < 160.01f && hi2 < 160.01f, "a tower 18 m high with ClimbOver 350 (17.5 m), and the low porch of it: not climbed (%.0f, %.0f)", hi, hi2); f->tall = tl;
    /* right in front of a house: goes up first, then over it */
    for (int g = 0; g < 3; g++) for (int late = 0; late < 40; late++) {      /* late: ticks since its last look, any */
        static const float gap[3] = { 45, 60, 120 }; t_nBox = 0; thing(100.f + gap[g], 0, 100, 60, 400); spawn(0, 0); idle(16, 200 + late); float z0 = EZ; worst = 1e9f; int n = 0;
        for (; n < 2000 && EX < 500.f; n++) { fly(16, 174.f, 1, 0); if (air() < worst) worst = air(); }
        static float low_, slow_; if (!late) { low_ = 1e9f; slow_ = 0; } if (worst < low_) low_ = worst; if (n * 0.016f > slow_) slow_ = n * 0.016f; if (late < 39) continue; worst = low_; n = (int)(slow_ / 0.016f);
        CHECK(EX >= 500.f && worst > 0 && n * 0.016f < 9.f, "%.0f units in front of a house 15 m high, full ahead: waits at %.0f, over it in %.1f s, %.0f units of air", gap[g], z0, n * 0.016f, worst);
    }
    { static const float K2[4][3] = { { 45, .2f, 20 }, { 45, .4f, 60 }, { 75, .2f, 60 }, { 75, .8f, 240 } }; float up = 0, on = 0;      /* speeds up by, for so long, to a house so far in front of it; 117 = the engine's brake */
      for (int j = 0; j < 4; j++) { t_nBox = 0; thing(23.f + K2[j][2] + 60.f, 0, 60, 60, 400); spawn(0, 0); idle(16, 30); v = 0; for (int i = 0; i < 300; i++) { v += (i * .016f < K2[j][1] ? K2[j][0] : -117.f) * .016f; if (v < 0) v = 0; fly(16, v > 0 ? v : -1.f, 1, 0); if (EZ - 160.f > up) up = EZ - 160.f; } if (EX > on) on = EX; }
      CHECK(up < 1.f && on > 30.f, "a tap on the key, 0.2 s at 1 m from a house to 0.8 s at 12 m: %.0f units on at most, and %.1f up", on, up); v = 0; }
    t_nBox = 0; thing(220, 300, 60, 60, 400); spawn(0, 0); idle(16, 30); f->railOn = 1; f->rx = 220; f->ry = 300; f->rV = f->rV0 = f->rA = f->rW = 0; float side = 0, slow = 0; int nt = 0; worst = 1e9f;
    for (; nt < 900 && f->railOn; nt++) { idle(16, 1); float o = fabsf(f->px * 300.f - f->py * 220.f) / 372.f, vv = hypotf(f->vx, f->vy); if (o > side) side = o; if (nt > 10 && f->railOn && EZ < 250.f && vv > slow) slow = vv; if (air() < worst) worst = air(); }
    idle(16, 200); CHECK(side < 0.5f && worst > 0 && fabsf(EX - 220.f) < 0.01f && fabsf(EY - 300.f) < 0.01f && nt * 0.016f < 8.f, "glides to a spot over a house, waits for its height: straight there (%.2f units beside the line) in %.1f s, %.0f units of air", side, nt * 0.016f, worst);
    /* at rest beside a house, over it, and under a walker that comes by */
    t_nBox = 0; thing(0, 90, 60, 50, 330); spawn(0, 4); idle(16, 200); float beside = EZ; spawn(0, 0); idle(16, 200); float room = EZ; spawn(0, 90); idle(16, 200); float on = EZ;
    CHECK(fabsf(beside - on) < 0.5f && fabsf(room - 160.f) < 0.01f && fabsf(on - (330 + f->clear - T_LOW)) < 0.5f, "at rest 1.8 m beside a house 11.5 m high: at %.0f, over its roof (it has no room to turn); 2 m beside it: %.0f; over it: %.0f", beside, room, on);
    t_nBox = 0; thing(0, 0, 60, 60, 330); spawn(0, 0); idle(16, 300); float from = EZ; t_nBox = 0; thing(0, 99, 60, 60, 250); thing(0, -105, 60, 60, 500); idle(16, 1500); float sway = 0, at = EZ; for (int i = 0; i < 300; i++) { idle(16, 1); if (fabsf(EZ - at) > sway) sway = fabsf(EZ - at); }
    CHECK(from > 280.f && fabsf(at - 160.f) < 0.5f && sway < 0.01f && flyer_settled(f), "comes down between a low house and a tower, both just out of reach: from %.0f to %.0f and stays there (moves %.2f)", from, at, sway);
    t_nBox = 0; thing(0, 0, 60, 60, 330); spawn(0, 0); idle(16, 300); t_nBox = 0; thing(0, 99, 60, 60, 250); thing(0, -105, 60, 60, 500); t_box[0].unit = t_box[1].unit = 1; idle(16, 1500); at = EZ; sway = 0; for (int i = 0; i < 300; i++) { idle(16, 1); if (fabsf(EZ - at) > sway) sway = fabsf(EZ - at); }
    CHECK(fabsf(at - 208.f) < 0.5f && sway < 0.01f && flyer_settled(f), "the same between two walkers, which may sway there: %.0f, over the low one, and stays there (moves %.2f)", at, sway);
    { int differ = 0, over_ = 0; for (int d_ = 0; d_ < 40; d_++) {        /* two machines, one of them had to climb a moment ago: beside a house both have to end at the same height */
          float z_[2]; for (int k = 0; k < 2; k++) { t_nBox = 0; thing(0, 60.f + 34.f + 0.5f * d_, 60, 60, 330); if (k) thing(0, 0, 20, 20, 340); spawn(0, 0); idle(16, 100 + 7 * d_); t_nBox = 1; idle(16, 900); z_[k] = EZ; }
          differ += fabsf(z_[0] - z_[1]) > 0.5f; over_ += z_[0] > 200.f; }
      CHECK(!differ && over_ > 3 && over_ < 37, "at rest 34 to 54 units beside a house, the same height whether it comes from above or from below (%d of 40 differ, %d over the house)", differ, over_); }
    t_nBox = 0; thing(-600, 0, 50, 50, 374); spawn(0, 0); worst = 1e9f; hi = 0; t_walk = 60; uint32_t nf;
    for (int i = 0; i < 1500; i++) { t_box[0].cx += 60.f * 0.016f; idle(16, 1); if (EZ > hi) hi = EZ; if (air() < worst) worst = air(); }
    t_walk = 0; nf = f->nFit; idle(16, 60);
    CHECK(hi > 320.f && worst > -30.f && fabsf(EZ - 160.f) < 0.5f && f->nFit == nf && flyer_settled(f), "a Knight walks by under it at 60 units/s: up to %.0f (closest %.0f), back at %.0f and at rest", hi, worst, EZ);
    t_nBox = 0; thing(0, 0, 60, 60, 330); spawn(0, 0); idle(16, 300); float roof = EZ; t_nBox = 0; idle(16, 1000);
    CHECK(roof > 280.f && fabsf(EZ - 160.f) < 0.5f && flyer_settled(f), "the house under a resting flyer falls: from %.0f down to %.0f", roof, EZ);
    t_terrain = terr_pit; idle(16, 600); float zc = EZ; t_terrain = terr_flat; idle(16, 600);
    CHECK(zc < 157.f && zc > 120.f && fabsf(EZ - 160.f) < 0.5f, "a crater 4 m deep opens under it at rest: %.0f, and closes again: %.0f", zc, EZ);
    /* no answer: what it knew stays; switched off: as if nothing was there */
    t_nBox = 0; thing(1500, 0, 100, 60, 330); spawn(0, 0); worst = 1e9f; while (EX < 2500.f) { t_silent = EX > 1100.f; fly(16, 174.f, 1, 0); if (air() < worst) worst = air(); }
    t_silent = 0; CHECK(worst > 12.f && EZ < 200.f, "no answer from 1100 on: still over the house (%.0f units of air) and down again behind it (%.0f)", worst, EZ);
    float cl = f->clear; f->clear = -1; t_asked = 0; spawn(0, 0); hi = 0; while (EX < 2500.f) { fly(16, 174.f, 1, 0); if (EZ > hi) hi = EZ; }
    CHECK(hi < 160.01f && !t_asked, "Clearance -1: never looks, never climbs (%.0f)", hi);
    f->clear = cl; float un = f->under; f->under = 100.f; t_nBox = 0; thing(0, 0, 60, 60, 330); spawn(0, 0); idle(16, 200); float hu = EZ; f->under = un;
    CHECK(fabsf(hu - (330 + cl - 100.f)) < 0.5f, "Underside 100 in the def: over a roof at 330 it stays at %.0f", hu);
    /* how often it looks */
    t_nBox = 0; spawn(0, 0); t_asked = 0; idle(16, 625); int rest = t_asked; t_asked = 0; float a = 0; for (int i = 0; i < 625; i++) { a += 60.f * DEG * 0.016f; fly(16, 174.f, cosf(a), sinf(a)); }
    CHECK(rest >= 22 && rest <= 27 && t_asked <= 110, "asks what is there %d times in 10 s at rest, %d times in 10 s of a tight turn by hand", rest, t_asked);
    t_collect = NULL; t_hull[1] = 0; t_nBox = 0;
}

static void test_hand(void)
{
    Flyer *f = g_f;
    t_terrain = terr_flat; spawn(0, 0); f->drift = f->coast = 0;
    for (int i = 0; i < 30; i++) fly(33, 200.f, 1, 0);
    CHECK(fabsf(EX - 30 * 6.6f) < 0.01f && EY == 0 && fabsf(f->vx - 200.f) < 0.1f && f->nMove == 30, "DriftTime 0 + CoastTime 0: the unit is where the engine put it (x %.1f)", EX);
    f->drift = 0.25f; f->coast = 0.12f; spawn(0, 0);
    float peak = 0, tilt0;
    for (int i = 0; i < 130; i++) { fly(16, 200.f, 1, 0); if (f->pitch > peak) peak = f->pitch; }
    tilt0 = f->pitch;
    CHECK(peak > 2.f * DEG && peak <= 8.01f * DEG && fabsf(tilt0) < 0.5f * DEG && fabsf(f->speed - 200.f) < 2.f, "pulling away pitches the nose down (peak %.1f deg, limit 8), then it levels; speed %.0f", peak / DEG, f->speed);
    static const uint32_t Q[3] = { 5, 16, 50 }; float ov[3], ends[3]; int fine = 1;
    for (int k = 0; k < 3; k++) {                               /* the engine turns it 90 degrees at once: the same slide whatever the tick length */
        spawn(0, 0); for (int i = 0; i < 2000 / (int)Q[k]; i++) fly(Q[k], 200.f, 1, 0);
        float xc = EX, over = 0; for (int i = 0; i < 1500 / (int)Q[k]; i++) { fly(Q[k], 200.f, 0, 1); if (EX - xc > over) over = EX - xc; }
        ov[k] = over; ends[k] = EY; if (fabsf(f->vx) > 2.f || fabsf(f->vy - 200.f) > 2.f) fine = 0;
    }
    CHECK(fine && fabsf(ov[0] - 50.f) < 1.5f && fabsf(ov[1] - 50.f) < 1.5f && fabsf(ov[2] - 50.f) < 1.5f && fabsf(ends[0] - ends[2]) < 8.f, "a 90 degree turn at 200 units/s: slides %.1f / %.1f / %.1f units wide at 5 / 16 / 50 ms a tick (50 = speed x DriftTime)", ov[0], ov[1], ov[2]);
    /* a steady turn: bank is the one the turn needs */
    spawn(0, 0); float a = 0; for (int i = 0; i < 250; i++) { a += 40.f * DEG * 0.016f; fly(16, 200.f, cosf(a), sinf(a)); }
    float want = atanf(200.f * 40.f * DEG / GRAV);
    CHECK(want > 18.f * DEG ? fabsf(f->bank - 18.f * DEG) < 0.5f * DEG : fabsf(f->bank - want) < 3.f * DEG, "a steady turn of 40 deg/s at 200 units/s: banks %.1f deg into it (needs %.1f, limit 18)", f->bank / DEG, want / DEG);
    float bx = F32(g_ent, ENT_MAT + 0x18) * -sinf(a) + F32(g_ent, ENT_MAT + 0x1C) * cosf(a);
    CHECK(bx > 0.2f, "the hull's up row leans to the inside of the turn (%.2f)", bx);
    f->bankMax = -f->bankMax; for (int i = 0; i < 120; i++) { a += 40.f * DEG * 0.016f; fly(16, 200.f, cosf(a), sinf(a)); }
    CHECK(f->bank < -10.f * DEG, "a negative Bank leans to the outside (%.1f deg)", f->bank / DEG);
    f->bankMax = -f->bankMax;
    /* hands off the keys: glides to a halt, then nothing moves any more */
    spawn(0, 0); for (int i = 0; i < 90; i++) fly(16, 200.f, 1, 0);
    float x0 = EX; int g = 0; for (int i = 0; i < 300; i++) { fly(16, -1.f, 1, 0); if (f->vx != 0) g = i + 1; }
    CHECK(EX - x0 > 40.f && EX - x0 < 55.f && f->vx == 0 && g > 20 && g < 120 && fabsf(EZ - 160.f) < 0.01f, "hands off at 200 units/s: glides %.0f units to a halt in %d ticks (50 = speed x DriftTime), height held", EX - x0, g);
    uint32_t nf = f->nFit; float x1 = EX, z1 = EZ; for (int i = 0; i < 60; i++) fly(16, -1.f, 1, 0);
    CHECK(f->nFit == nf && EX == x1 && EZ == z1 && flyer_settled(f) && F32(g_ch, CH_VEL) == 0 && F32(g_ch, CH_VEL + 4) == 0 && F32(g_ch, CH_VEL + 8) == 0 && F32(g_ent, ENT_MAT + 0x20) == 1.f && F32(g_ent, ENT_MAT + 0x18) == 0, "at rest: no more placements, hull exactly level, the velocity others see is exactly 0");
    CHECK(!((FlagFn)VT(g_ch)[S_AWAKE])(g_ch), "at rest it lets the engine put it to sleep");
    o_tags = 0x1D0; g_okTags = 1; tag("exploded"); int wake = ((FlagFn)VT(g_ch)[S_AWAKE])(g_ch); tag(NULL); g_okTags = 0;
    CHECK(wake && !((FlagFn)VT(g_ch)[S_AWAKE])(g_ch), "shot down in its sleep: awake at once, before its next tick");
    for (int i = 0; i < 60; i++) fly(16, 200.f, 0, 1);
    CHECK(((FlagFn)VT(g_ch)[S_AWAKE])(g_ch) && fabsf(F32(g_ch, CH_VEL + 4) - 0.2f) < 0.005f, "in flight it is awake and tells its velocity (%.3f units/ms)", F32(g_ch, CH_VEL + 4));
    /* something in the way */
    uint32_t ns = f->nStop; t_block = 1; fly(16, 200.f, 0, 1); t_block = 0;
    CHECK(f->vx == 0 && f->vy == 0 && f->nStop == ns + 1 && F32(g_ch, CH_VEL + 4) == 0, "a spot the engine refuses (blocked): own velocity zeroed");
    spawn(0, 0); for (int i = 0; i < 400; i++) fly(5, 25.f, 0, 1);
    float vslow = f->vy; ns = f->nStop; t_block = 1; fly(5, 25.f, 0, 1); t_block = 0;
    CHECK(fabsf(vslow - 25.f) < 0.5f && f->nStop == ns + 1 && f->vy == 0, "25 units/s at 5 ms a tick: own velocity follows (%.1f), no false stop; a refused step of 0.125 units is seen", vslow);
    /* backwards */
    spawn(0, 0); for (int i = 0; i < 20; i++) { pass(16); U32(g_ch, CH_MANUAL) = 1; F32(g_ch, CH_SPEED) = -0.1f; float p[2] = { EX - 1.6f, 0 }, d[2] = { 1, 0 }; f->nTick++; ((MoveFn)VT(g_ch)[S_MOVE])(g_ch, p, d, -1.6f); }
    CHECK(f->vx < -80.f && f->pitch < -1.f * DEG, "backing away: flies backwards (%.0f units/s), nose up (%.1f deg)", f->vx, f->pitch / DEG);
    /* the engine's settle step in the tick: asks for the pose without a position */
    t_terrain = terr_hill; spawn(3000.f, 0); for (int i = 0; i < 60; i++) fly(16, 174.f, 0.8f, 0.6f);
    float q[12]; f->inTick = 1; ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, NULL, NULL); f->inTick = 0;
    CHECK(!memcmp(q, &F32(g_ent, ENT_MAT), 48), "the settle's question (no position) is answered with the pose the unit has: nothing to settle");
    float qn[12], qp[3] = { EX + 2.f, EY, 0 }, qd[3] = { 0.8f, 0.6f, 0 }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, qn, qp, qd);
    float qb, qe; lean_of(qn + 6, 0.8f, 0.6f, &qb, &qe);
    CHECK(fabsf(qn[11] - f->h) < 0.01f && fabsf(qb - f->bank) < 1e-3f, "a question about its next step answers its own height and lean (%.1f, %.1f deg)", qn[11], qb / DEG);
    Flyer before = *f; float qo[12], qpo[3] = { EX + 5000.f, 0, 0 };
    ((FitFn)VT(g_ch)[S_FIT])(g_ch, qo, qpo, qd); before.nQuery = f->nQuery;
    CHECK(!memcmp(&before, f, sizeof before) && fabsf(qo[11] - (terr_hill(qpo[0], 0) + 60.f)) < 0.01f && qo[8] == 1.f, "a question about another spot answers ground + altitude, level, and changes nothing");
    t_terrain = terr_flat;
}

static char fk_isClient(void) { return 1; }
static void test_engine_moves_it(void)
{
    Flyer *f = g_f;
    /* the editor drags it: the clock stands still */
    t_terrain = terr_step; spawn(500.f, 0); float z1 = EZ, p[2] = { 1500.f, 0 }, d[2] = { 1, 0 };
    fk_place(g_ch, p, d, 0);
    CHECK(fabsf(z1 - 160.f) < 0.01f && fabsf(EZ - 280.f) < 0.01f, "moved with the clock stopped (editor): stays at altitude over the new ground (%.0f -> %.0f)", z1, EZ);
    /* the engine writes the position itself */
    spawn(500.f, 0); idle(33, 100); uint32_t nb = f->nBack;
    EZ = 100.f; idle(33, 1); float zb1 = EZ;
    EX = 1500.f; EZ = 220.f; idle(33, 1); float zb2 = EZ;
    idle(33, 30); EX = 1510.f; EZ = 220.f; idle(33, 1);
    CHECK(fabsf(zb1 - 160.f) < 0.01f && fabsf(zb2 - 280.f) < 0.01f && f->nBack == nb + 3 && fabsf(EZ - 280.f) < 0.01f && EX == 1510.f && fabsf(f->bank) < 0.001f && f->speed < 1.f,
          "position set past the chassis (editor): height restored on the next tick (%.0f, then %.0f on the high ground, %.0f after a nudge), no lean, no speed read", zb1, zb2, EZ);
    t_terrain = terr_flat; spawn(0, 0); for (int i = 0; i < 60; i++) fly(33, 200.f, 0, 1);
    EX += 900.f; fly(33, -1.f, 0, 1);
    CHECK(f->vx == 0 && f->vy == 0 && fabsf(EZ - 160.f) < 0.01f, "put somewhere else in flight: own velocity dropped, height kept");
    /* a client standing still: pulled 1.5 units to where the server has it, a little every tick */
    spawn(0, 0); idle(50, 40); nb = f->nBack; uint32_t nf = f->nFit;
    for (int i = 0; i < 15; i++) { pass(50); EX += 0.1f; EZ -= 0.1f; TICK(); }
    idle(50, 40);
    CHECK(f->nBack == nb && f->nFit == nf && fabsf(EX - 1.5f) < 0.01f && fabsf(EZ - 158.5f) < 0.01f && flyer_settled(f) && f->h == EZ, "a client at rest, pulled a little by the netcode: stays where it is pulled, no fight (%.2f, z %.2f)", EX, EZ);
    /* after a lost message the netcode drags it along, 45 units in one tick */
    spawn(0, 0); idle(50, 40); nb = f->nBack; f_client = fk_isClient; EX += 36.f; EY += 27.f; EZ -= 2.f; idle(50, 1); float zc = EZ; idle(50, 200);
    CHECK(f->nBack == nb && fabsf(zc - 158.f) < 0.01f && fabsf(EZ - 158.f) < 0.01f && fabsf(EX - 36.f) < 0.01f && fabsf(EY - 27.f) < 0.01f && flyer_settled(f), "a client dragged 45 units in one tick: it is a correction, not a new place (at (%.2f, %.2f), z %.1f, then %.1f%s)", EX, EY, zc, EZ, f->nBack != nb ? ", put back" : flyer_settled(f) ? "" : ", restless"); f_client = NULL;
    /* the server has it 250 units higher: the netcode moves it to 100 units from there in every tick */
    spawn(0, 0); idle(50, 40); for (int i = 0; i < 20; i++) fly(50, 188.f, cosf(i * .1f), sinf(i * .1f)); F32(g_ch, CH_SPEED) = 0; U32(g_ch, CH_MANUAL) = 0; { float lean0 = fabsf(f->bank); uint32_t n1 = 0; for (int i = 0; i < 200; i++) { pass(50); float d = 410.f - EZ; if (d > 100.f) EZ += d - 100.f; TICK(); if (i == 100) n1 = f->nBack; }
      CHECK(lean0 > 3.f * DEG && fabsf(f->bank) + fabsf(f->pitch) < 0.2f * DEG && f->vx == 0 && f->vy == 0 && fabsf(EZ - 160.f) < 1.f && f->nBack > n1, "a client the netcode wants 250 units higher, in every tick: it levels out all the same and hangs still at its own height (%.0f, leans %.2f deg, was %.0f)", EZ, (fabsf(f->bank) + fabsf(f->pitch)) / DEG, lean0 / DEG); }
    /* the last word of an order comes late: another heading in the chassis */
    spawn(0, 0); idle(16, 40); { float h[2], was[2], w = 0; f->psi = -2.f; F32(g_ch, CH_DIR) = -0.6f; F32(g_ch, CH_DIR + 4) = 0.8f; heading_of(&F32(g_ent, ENT_MAT), was); for (int i = 0; i < 200; i++) { idle(16, 1); heading_of(&F32(g_ent, ENT_MAT), h); w = fmaxf(w, fabsf(turn_between(was, h))); memcpy(was, h, 8); }
      CHECK(w < 180.f * DEG * 0.0165f && fabsf(h[0] + 0.6f) < 0.001f && fabsf(h[1] - 0.8f) < 0.001f && flyer_settled(f), "a message brings another heading, 127 deg off: the nose turns there, %.1f deg per tick of 16 ms at most", w / DEG); }
    /* its order is over, the server's hangs still a little beside the end of its own path, which is at a tall house: it goes there, and not up. While the server's is still flying it glides to its own */
    { float late[2], z = 0, own = 0; f_client = fk_isClient; o_rec = 0xA90; t_nBox = 0; t_collect = box_collect; t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f; thing(100.f, 0, 40, 60, 300);
      for (int k = 0; k < 2; k++) {
          *(g_ent + 0xA90) = 0; spawn(-40.f, 0); idle(16, 200); f->railOn = 1; f->rx = 40.f; f->ry = 0; f->rV = f->rV0 = f->rA = f->rW = 0; *(g_ent + 0xA90) = 1; F32(g_ent, 0xA94) = -30.f; F32(g_ent, 0xA98) = 4.f; F32(g_ent, 0xA9C) = 160.f; F32(g_ent, 0xAA0) = k ? 0.05f : 0; F32(g_ent, 0xAA4) = 0; F32(g_ent, 0xAA8) = -0.004f; late[k] = 0;
          if (k) { idle(16, 40); own = f->rx; break; }
          for (int i = 0; i < 500; i++) { pass(16); float e[3] = { -30.f - EX, 4.f - EY, 160.f - EZ }, l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), s = (10.f + 0.9f * l) * 0.016f; if (s > l) s = l; if (l > 1e-4f) { EX += s * e[0] / l; EY += s * e[1] / l; EZ += s * e[2] / l; } TICK(); if (hypotf(EX + 30.f, EY - 4.f) > 0.1f || fabsf(EZ - 160.f) > 1.f) late[k] = (i + 1) * .016f; z = fmaxf(z, EZ); }
      }
      int kept = 1, at4 = 0; char what[64] = "";
      /* 0 hangs still: goes there. Else on to its own: 1, 2 it says "still" but is elsewhere in every message (x, y) | 3 the server has not said anything | 4 this is the server | 5 still for 0.3 s only */
      for (int k = 0; k < 6; k++) {
          f_client = NULL; *(g_ent + 0xA90) = 0; spawn(-40.f, 0); idle(16, 200); f_client = k == 4 ? NULL : fk_isClient; f->railOn = 1; f->rx = 40.f; f->ry = 0; f->rV = f->rV0 = f->rA = f->rW = 0; idle(16, 1);      /* an order's end empties the record */
          *(g_ent + 0xA90) = k != 3; F32(g_ent, 0xA94) = -30.f; F32(g_ent, 0xA98) = 4.f; F32(g_ent, 0xA9C) = 160.f; F32(g_ent, 0xAA0) = F32(g_ent, 0xAA4) = F32(g_ent, 0xAA8) = 0;
          for (int i = 1; i <= (k == 5 ? 19 : 40); i++) { if (i % 9 == 0 && (k == 1 || k == 2)) F32(g_ent, k == 1 ? 0xA94 : 0xA98) += 6.f; idle(16, 1); if (k && (f->rx != 40.f || f->ry != 0)) { kept = 0; sprintf(what, ", case %d: to (%.1f, %.1f) after %d ms", k, f->rx, f->ry, i * 16); break; } }
          if (!k) at4 = f->rx == -30.f && f->ry == 4.f;
      }
      CHECK(at4 && kept, "that is the server's spot to the hair, after 0.4 s there; not while it says still but is elsewhere in the next message, not without a message, not on the server itself%s", what);
      CHECK(late[0] < 2.f && z < 195.f && own == 40.f, "a client whose server hangs still already, 70 units short of where its own path ends at a tall house: there after %.1f s, no higher than %.0f, also while that one still sinks; while the server's still flies it goes on to its own (%.0f)", late[0], z, own); *(g_ent + 0xA90) = 0; F32(g_ent, 0xAA0) = 0; o_rec = 0; f_client = NULL; t_collect = NULL; t_nBox = 0; t_hull[1] = 0; }
    /* it saw a house here that the server does not have, or the other way round: the server hangs 30 lower. After 0.7 s of tugging the server is right */
    { float swing = 0, hi = -1e9f, lo = 1e9f; f_client = fk_isClient; spawn(0, 0); idle(50, 40); for (int i = 0; i < 400; i++) { pass(50); EZ += (130.f - EZ) * 0.3f; TICK(); if (i > 60) { hi = fmaxf(hi, EZ); lo = fminf(lo, EZ); } } swing = hi - lo;
      int was = f->held; float z1 = EZ; spawn(0, 0); idle(50, 40); for (int i = 0; i < 10; i++) { pass(50); EZ += (130.f - EZ) * 0.3f; TICK(); } int soon = f->held; float z0 = EZ; idle(50, 100); CHECK(!soon && z0 < 135.f && !f->held && fabsf(EZ - 160.f) < 3.1f, "pulled down by that for half a second only: to %.0f, and up again to its own height (%.0f)", z0, EZ);
      spawn(0, 0); idle(50, 40); for (int i = 0; i < 60; i++) { pass(50); EZ += (130.f - EZ) * 0.3f; TICK(); } was &= f->held; t_terrain = terr_cliff; EX = 1500.f; idle(50, 1); idle(50, 200); CHECK(was && swing < 0.05f && fabsf(z1 - 130.f) < 0.05f && fabsf(EZ - 360.f) < 1.f && !f->held, "a client whose server hangs 30 units lower: goes there and hangs still (%.1f, wavers by %.2f); somewhere else it looks for itself again (%.0f)", z1, swing, EZ); t_terrain = terr_flat; f_client = NULL; }
    /* held there, and then it leaves: on its way it looks for its height itself again. 0: held 30 low, an order over a step 120 up | 1: held 170 high, an order over flat ground | 2: like 0, flown by hand on another machine */
    { float z[3], half[3]; int was = 1; f_client = fk_isClient;
      for (int k = 0; k < 3; k++) { t_terrain = k == 1 ? terr_flat : terr_step; spawn(-1000.f, 0); idle(50, 40); for (int i = 0; i < 80; i++) { pass(50); float d = 0.3f * ((k == 1 ? 330.f : 130.f) - EZ); EZ += d > 15.f ? 15.f : d; TICK(); } was &= f->held;
          U32(g_ch, k < 2 ? CH_ORDER : CH_MANUAL) = k < 2 ? 2 : 1; if (k < 2) F32(g_ch, CH_SPEED) = 0.1875f; float p[2] = { EX, EY }, d[2] = { 1, 0 };
          for (int i = 0; i < 900; i++) { pass(16); if (k == 2) EX += 3.f; TICK(); if (k < 2) { p[0] += 3.f; rail_note(f, g_ch, p, d, 3.f); } if (i == 200) half[k] = EZ; } z[k] = EZ; U32(g_ch, CH_ORDER) = U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = 0; }
      CHECK(was && fabsf(half[0] - 160.f) < 3.f && fabsf(half[2] - 160.f) < 3.f && z[0] > 250.f && z[0] < 283.f && fabsf(z[1] - 160.f) < 6.f && z[2] > 250.f && z[2] < 283.f, "a client's one, held at the server's height at rest, then sent on: at its own height again on the way (%.0f, over the wall %.0f; from high up %.0f; flown by hand elsewhere %.0f, %.0f)", half[0], z[0], z[1], half[2], z[2]); t_terrain = terr_flat; f_client = NULL; }
    /* its order was cut off just after the start: the chassis has the new heading, the nose has not, nor has the server's one. The netcode (0x72F870) turns the pose on from where it is, 120 deg/s at most, and writes that into the chassis. 0: on its way out along the path | 1: without a path | 2: turned on the spot meanwhile: an order runs, the netcode keeps quiet */
    { float took[3], w = 0; f_client = fk_isClient; o_rec = 0xA90; for (int k = 0; k < 3; k++) {
          *(g_ent + 0xA90) = 0; spawn(0, 0); idle(20, 40); f->noseOn = 1; f->psi = 0; F32(g_ch, CH_DIR) = cosf(2.9f); F32(g_ch, CH_DIR + 4) = sinf(2.9f); if (!k) { f->railOn = 1; f->rx = EX; f->ry = EY; } U32(g_ch, CH_ORDER) = k == 2; *(g_ent + 0xA90) = 1; F32(g_ent, 0xA94) = EX; F32(g_ent, 0xA98) = EY; F32(g_ent, 0xA9C) = EZ; memset(g_ent + 0xAA0, 0, 24); took[k] = 0; float was[2]; heading_of(&F32(g_ent, ENT_MAT), was);
          for (int i = 0; i < 1500; i++) { float h[2] = { 1, 0 }, keep[3] = { EX, EY, EZ }; heading_of(&F32(g_ent, ENT_MAT), h); float e = wrap_pi(2.9f - atan2f(h[1], h[0])), s = clampf(e, -120.f * DEG * .02f, 120.f * DEG * .02f); if (fabsf(e) > 1.f * DEG) took[k] = (i + 1) * .02f;
              if (k < 2 && fabsf(e) > 1e-4f) { float a = atan2f(h[1], h[0]) + s; attitude(&F32(g_ent, ENT_MAT), cosf(a), sinf(a), 0, 0); EX = keep[0]; EY = keep[1]; EZ = keep[2]; F32(g_ch, CH_DIR) = cosf(a); F32(g_ch, CH_DIR + 4) = sinf(a); }
              pass(20); TICK(); heading_of(&F32(g_ent, ENT_MAT), h); w = fmaxf(w, fabsf(turn_between(was, h))); memcpy(was, h, 8); }
          U32(g_ch, CH_ORDER) = 0; }
      CHECK(took[0] < 1.6f && took[1] < 1.6f && took[2] < 2.5f && w < 181.f * DEG * .02f, "a client's order to a point behind it, cut off at once: the nose is round after %.1f s and %.1f s, not after 20 (turned on the spot %.1f), %.1f deg a tick of 20 ms at most", took[0], took[1], took[2], w / DEG); *(g_ent + 0xA90) = 0; o_rec = 0; f_client = NULL; }
    /* its crew is stunned on the way (the order goes on, the chassis is off), and the netcode's record still holds the place it left: it glides out, not back */
    { f_client = fk_isClient; o_rec = 0xA90; *(g_ent + 0xA90) = 0; spawn(300.f, 40.f); idle(16, 40); f->railOn = 1; f->rx = 300.f; f->ry = 40.f; f->rV = f->rV0 = f->rA = f->rW = 0; F32(g_ent, 0xA94) = 300.f; F32(g_ent, 0xA98) = 40.f; F32(g_ent, 0xA9C) = 160.f; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1; idle(16, 60);
      f->railOn = 1; f->rx = 700.f; f->ry = 40.f; f->rV = f->rV0 = 188.f; f->rA = f->rW = 0; f->rd[0] = 1; f->rd[1] = 0; f->vx = 188.f; f->vy = 0; f->tRail = t_clock; EX = f->px = 690.f; EY = f->py = 40.f; U32(g_ch, CH_ORDER) = 2; U32(g_ch, CH_FLAGS) |= 1; float x0 = EX, low = 0; for (int i = 0; i < 300; i++) { idle(16, 1); low = fminf(low, f->vx); }
      CHECK(low > -5.f && EX > x0 && EX < x0 + 200.f, "stunned in full flight, the netcode's word is still the one of the place it left, 390 units behind: it glides out over %.0f units, not back (%.0f units/s at most)", EX - x0, -low);
      U32(g_ch, CH_ORDER) = 0; U32(g_ch, CH_FLAGS) &= ~1u; *(g_ent + 0xA90) = 0; }
    /* a client sees another house under it than the server: as high as the server's one hangs. up: the server's one over it | how fast that climbs | how far beside | its own level over it | it went by that a tick ago | wanted */
    { static const struct { float up, vz, off, own; int on; float want; } L[] = { { 30, 0, 60, 0, 0, 30 }, { 30, 20, 60, 0, 0, 30 }, { 30, -20, 60, 0, 0, 0 }, { 5, 0, 0, 0, 0, 0 }, { 30, 0, 60, 50, 0, 50 }, { 30, 0, 0, 50, 0, 30 }, { -30, 0, 5, 0, 0, -30 }, { -30, 0, 60, 0, 0, 0 },
          { -12, 0, 0, 0, 0, 0 }, { -30, -20, 5, 0, 0, -30 }, { 30, -20, 5, 0, 0, 0 }, { -12, 0, 0, 0, 1, -12 }, { 5, 0, 0, 50, 1, 5 }, { 5, 0, 60, 0, 1, 5 }, { -5, 0, 60, -40, 1, -5 }, { -12, 0, 60, -40, 1, -40 }, { 30, -20, 5, 0, 1, 0 }, { 30, -20, 60, 0, 1, 0 }, { 30, 20, 5, 50, 1, 50 }, { 30, 20, 5, 10, 1, 30 }, { -30, 20, 5, 0, 0, 0 }, { -30, 20, 5, -40, 1, -30 } };
      int bad = 0; char what[80] = ""; f_client = fk_isClient; o_rec = 0xA90; *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 40);
      for (int k = 0; k < 22; k++) { f->netTick = L[k].on ? f->nTick - 1 : 0; f->netNear = L[k].on && L[k].off < 8; f->netZ = f->h + 40.f; *(g_ent + 0xA90) = 1; memset(g_ent + 0xAA0, 0, 24); F32(g_ent, 0xA94) = EX + L[k].off; F32(g_ent, 0xA98) = EY; F32(g_ent, 0xA9C) = f->h + L[k].up; F32(g_ent, 0xAA8) = L[k].vz * 1e-3f; net_level(f, g_ent); float got = level_now(f, f->h + L[k].own) - f->h; f->hold = f->h; f->held = 0; if (fabsf(got - L[k].want) > 0.01f) { bad++; sprintf(what, ", case %d: %.1f", k, got); } }
      float none[3]; f->netTick = 0; memset(g_ent + 0xAA0, 0, 24); F32(g_ent, 0xA9C) = f->h + 30.f; *(g_ent + 0xA90) = 0; net_level(f, g_ent); none[0] = level_now(f, 7.f); *(g_ent + 0xA90) = 1; F32(g_ent, 0xA9C) = INFINITY; net_level(f, g_ent); none[1] = level_now(f, 7.f);
      uint32_t nt = f->nTick; f->nTick = f->netTick = 0; f->netZ = 0; f->netNear = 0; none[2] = level_now(f, -7.f) + 14.f; f->nTick = nt; f->hold = f->h;
      CHECK(!bad && none[0] == 7.f && none[1] == 7.f && none[2] == 7.f, "a client's one goes up with the server's (not down with it from afar), comes down where it is 20 lower and close, and then all the way; else, without a word from the server and before its first tick, its own level%s", what); *(g_ent + 0xA90) = 0; }
    /* and stays there, whatever it sees under it itself. The netcode as it is: pulls until it is there to the hair, then it says no more */
    { float end[4], wob = 0; int quiet = 1; static const float Z[4] = { 190.f, 130.f, 166.f, 155.f }; f_client = fk_isClient; o_rec = 0xA90;
      for (int k = 0; k < 4; k++) { *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 60); F32(g_ent, 0xA94) = 3.f; F32(g_ent, 0xA98) = 0; F32(g_ent, 0xA9C) = Z[k]; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1; float hi = -1e9f, lo = 1e9f;
          for (int i = 0; i < 1500; i++) { pass(16); if (*(g_ent + 0xA90)) { float e[3] = { 3.f - EX, -EY, Z[k] - EZ }, l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), s = (10.f + 0.9f * l) * 0.016f; if (l <= 1e-5f) *(g_ent + 0xA90) = 0; else { if (s > l) s = l; EX += s * e[0] / l; EY += s * e[1] / l; EZ = s == l ? Z[k] : EZ + s * e[2] / l; if (s == l) { EX = 3.f; EY = 0; } } } TICK(); if (i > 700) { hi = fmaxf(hi, EZ); lo = fminf(lo, EZ); } }
          end[k] = EZ; wob = fmaxf(wob, hi - lo); quiet &= !*(g_ent + 0xA90) && flyer_settled(f); }
      CHECK(quiet && wob < 0.05f && fabsf(end[0] - 190.f) < 0.05f && fabsf(end[1] - 130.f) < 0.05f && fabsf(end[2] - 166.f) < 0.05f && fabsf(end[3] - 155.f) < 0.05f, "the server's one hangs 30 higher, 30 lower, 6 higher, 5 lower at the same spot for good: this one ends up there and stays (%.1f, %.1f, %.1f, %.1f; wavers by %.2f%s)", end[0], end[1], end[2], end[3], wob, quiet ? "" : "; not at rest"); *(g_ent + 0xA90) = 0; }
    /* the same in flight. 0: it comes to rest 108 lower down than the server's one hangs, over flat ground: it does not sink first. 1: it hangs on a house the server's one is not over: down in one go, not over SinkTime */
    { float low = 1e9f, t = 0, over = 0; f_client = fk_isClient; o_rec = 0xA90; for (int k = 0; k < 2; k++) {
          *(g_ent + 0xA90) = 0; t_nBox = 0; t_collect = box_collect; t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f; if (k) thing(0, 0, 60, 60, 330); spawn(0, 0); idle(16, 200); if (k) over = EZ; else { EZ = f->h = f->hold = 250.f; f->vz = 0; } const float z = k ? 160.f : 268.f;
          F32(g_ent, 0xA94) = 3.f; F32(g_ent, 0xA98) = 0; F32(g_ent, 0xA9C) = z; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1;
          for (int i = 0; i < 400; i++) { pass(16); float e[3] = { 3.f - EX, -EY, z - EZ }, l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), s = (10.f + 0.9f * l) * 0.016f; if (s > l) s = l; if (l > 1e-4f) { EX += s * e[0] / l; EY += s * e[1] / l; EZ += s * e[2] / l; } TICK(); if (!k) low = fminf(low, EZ); else if (fabsf(EZ - z) > 3.f) t = (i + 1) * 0.016f; } }
      CHECK(low > 249.f && over > 280.f && t < 1.5f, "the server's hangs 18 higher, over flat ground here: it goes up and does not sink first (%.0f at least, from 250); %.0f lower than the house under this one asks for: down there in %.1f s and not up again", low, over - 160.f, t); *(g_ent + 0xA90) = 0; t_collect = NULL; t_nBox = 0; t_hull[1] = 0; }
    /* over 100 units off: the netcode sets it down 100 units from the server's one, in every tick. 0: that one hangs 240 higher up | 1: far lower, a tall house stands only here */
    { float end[2], from[2], wob = 0; int quiet = 1; f_client = fk_isClient; o_rec = 0xA90; for (int k = 0; k < 2; k++) {
          *(g_ent + 0xA90) = 0; t_nBox = 0; t_collect = box_collect; t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f; if (k) thing(0, 0, 60, 60, 450); spawn(0, 0); idle(16, 300); from[k] = EZ; const float z = k ? 160.f : 400.f; float hi = -1e9f, lo = 1e9f;
          F32(g_ent, 0xA94) = 3.f; F32(g_ent, 0xA98) = 0; F32(g_ent, 0xA9C) = z; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1;
          for (int i = 0; i < 900; i++) { pass(16); if (*(g_ent + 0xA90)) { float e[3] = { 3.f - EX, -EY, z - EZ }, l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), s = (10.f + 0.9f * l) * 0.016f; if (l - s > 100.f) s = l - 100.f; if (s > l) s = l; if (l <= 1e-5f) *(g_ent + 0xA90) = 0; else { EX += s * e[0] / l; EY += s * e[1] / l; EZ += s * e[2] / l; if (s == l) { EX = 3.f; EY = 0; EZ = z; } } } TICK(); if (i > 600) { hi = fmaxf(hi, EZ); lo = fminf(lo, EZ); } }
          end[k] = EZ; wob = fmaxf(wob, hi - lo); quiet &= flyer_settled(f); }
      CHECK(quiet && wob < 0.05f && from[1] > 380.f && fabsf(end[0] - 400.f) < 0.05f && fabsf(end[1] - 160.f) < 0.05f, "the server's one hangs 240 higher, or %.0f lower than the house under this one asks for: the netcode sets it 100 beside in every tick; it goes there all the same and stays (%.1f, %.1f; wavers by %.2f%s)", from[1] - 160.f, end[0], end[1], wob, quiet ? "" : "; not at rest"); *(g_ent + 0xA90) = 0; t_collect = NULL; t_nBox = 0; t_hull[1] = 0; }
    /* there, but it still leans: it stays all the same. And 7 beside the spot at the server's height already: it glides there on that height */
    { float off[2]; f_client = fk_isClient; o_rec = 0xA90; for (int k = 0; k < 2; k++) { *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 40); EZ = f->h = f->hold = 200.f; f->vz = 0; if (k) { f->railOn = 1; f->rx = 7.f; f->ry = 0; f->rV = f->rV0 = f->rA = f->rW = 0; } else f->bank = 0.3f;
          F32(g_ent, 0xA94) = k ? 7.f : 0; F32(g_ent, 0xA98) = 0; F32(g_ent, 0xA9C) = 200.f; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1; f->netTick = f->nTick; f->netNear = 1; f->netZ = 200.f; f->netV = 0; off[k] = 0; for (int i = 0; i < 200; i++) { idle(16, 1); if (!k) *(g_ent + 0xA90) = 0; off[k] = fmaxf(off[k], fabsf(EZ + (k ? 0 : f->leanH * (1.f - cosf(f->bank))) - 200.f)); } }
      CHECK(off[0] < 1.f && off[1] < 0.05f && flyer_settled(f) && fabsf(EX - 7.f) < 0.1f, "at the server's height, 40 over its own, but it still leans: stays there (%.2f off); 7 units beside that spot: glides there on that height (%.2f off, to %.2f%s)", off[0], off[1], EX, flyer_settled(f) ? "" : ", not at rest"); *(g_ent + 0xA90) = 0; }
    /* 14 lower than the server's, which then sinks to the level both have here: it does not stay at the height where they meet, and does not trail behind the messages */
    { float most = 0, end, v1 = 0, jolt = 0; f_client = fk_isClient; o_rec = 0xA90; *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 40); EZ = f->h = f->hold = 236.f; f->vz = 0; F32(g_ent, 0xA94) = 3.f; F32(g_ent, 0xA98) = 0; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1; float z = 250.f;
      for (int i = 0; i < 800; i++) { pass(16); float t = i * 0.016f - 0.5f, k = t > 0 ? expf(-t / 1.5f) : 1.f; z = 160.f + 90.f * k; if (i % 6 == 0) { F32(g_ent, 0xA9C) = z; F32(g_ent, 0xAA8) = t > 0 ? -0.06f * k : 0; } const float rz = F32(g_ent, 0xA9C);
          float e[3] = { 3.f - EX, -EY, rz - EZ }, l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), s = (10.f + 0.9f * l) * 0.016f; if (s > l) s = l; if (l > 1e-4f) { EX += s * e[0] / l; EY += s * e[1] / l; EZ += s * e[2] / l; } TICK(); most = fmaxf(most, EZ - z); if (i) jolt = fmaxf(jolt, fabsf(f->vz - v1)); v1 = f->vz; }
      end = EZ - z; CHECK(most < 17.f && fabsf(end) < 0.6f && jolt < 6.f, "14 lower than the server's one, which sinks then to the level both have here: up to %.0f higher than that one on the way, %.1f in the end, its own speed changes by %.1f units/s in one tick at most", most, end, jolt); *(g_ent + 0xA90) = 0; }
    /* flown by hand, and the netcode's word is of the place it left. The hand lets go: that word counts from now on, not from then */
    { float at[2]; f_client = fk_isClient; o_rec = 0xA90; *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 40); F32(g_ent, 0xA94) = -90.f; F32(g_ent, 0xA98) = 0; F32(g_ent, 0xA9C) = 160.f; memset(g_ent + 0xAA0, 0, 24); *(g_ent + 0xA90) = 1; memcpy(f->still, g_ent + 0xA94, 8); f->tStill = t_clock; for (int i = 0; i < 60; i++) fly(16, 100.f, 1, 0);
      idle(16, 1); f->railOn = 1; f->rx = EX + 20.f; f->ry = 0; f->rV = f->rV0 = f->rA = f->rW = 0; float own = f->rx; for (int k = 0; k < 2; k++) { idle(16, 20); at[k] = f->rx; }
      CHECK(at[0] == own && at[1] == -90.f, "flown by hand for a second while the netcode still says the place it left: let go, it is not called back at once (0.3 s: to %.0f; 0.6 s: to %.0f)", at[0], at[1]); *(g_ent + 0xA90) = 0; }
    o_rec = 0; f_client = NULL;
    /* the netcode drags it to 100 units from the server's spot and takes "100 and a hair" for good */
    { f_client = fk_isClient; o_rec = 0xA90; float s[3], z[3]; static const float A[3] = { 100.f, 99.f, 101.f };
      for (int k = 0; k < 3; k++) { *(g_ent + 0xA90) = 0; spawn(0, 0); idle(50, 40); *(g_ent + 0xA90) = 1; F32(g_ent, 0xA94) = 0.6f * A[k]; F32(g_ent, 0xA98) = 0.8f * A[k]; F32(g_ent, 0xA9C) = 160.f; idle(50, 1); s[k] = hypotf(EX, EY); z[k] = EZ; }
      *(g_ent + 0xA90) = 0; idle(50, 1); CHECK(fabsf(s[0] - 1.f) < 0.01f && s[1] == 0 && s[2] == 0 && z[0] == 160.f, "a client exactly 100 units from where the server has it: a nudge of %.2f towards it, and the netcode pulls on; at 99 and 101 none", s[0]); o_rec = 0; f_client = NULL; }
    /* it leans it, too */
    { f_client = fk_isClient; spawn(0, 0); idle(50, 40); float *m = &F32(g_ent, ENT_MAT), c = cosf(12.f * DEG), s = sinf(12.f * DEG), w = 0, was; m[4] = c; m[5] = s; m[7] = -s; m[8] = c; float x = EX, y = EY; idle(16, 1); float b1 = fabsf(f->bank) / DEG, d1 = hypotf(EX - x, EY - y); was = f->bank;
      for (int i = 0; i < 300; i++) { idle(16, 1); w = fmaxf(w, fabsf(f->bank - was)); was = f->bank; }
      CHECK(b1 > 11.f && b1 < 12.1f && d1 < 1.f && w < 1.5f * DEG && fabsf(m[8] - 1.f) < 1e-5f, "a client the netcode leans by 12 deg: takes that over (%.1f deg, %.2f units aside) and levels out softly (%.2f deg per tick at most)", b1, d1, w / DEG); f_client = NULL; }
    /* the same with a drone's hull, 90 units over its origin. The netcode turns it about the origin: the hull must not be thrown about by that */
    { f_client = fk_isClient; t_hull[0] = 67.3f; t_hull[1] = 19.5f; t_hull[2] = 26.f; t_hull[3] = 113.8f; spawn(0, 0); idle(16, 40); float *m = &F32(g_ent, ENT_MAT), out = 0, most = 0, H = f->leanH;
      for (int i = 0; i < 500; i++) {
          float a = asinf(clampf(m[5], -1.f, 1.f)); if (i < 60) { a += (12.f * DEG - a) * 0.1f; m[4] = cosf(a); m[5] = sinf(a); m[7] = -sinf(a); m[8] = cosf(a); }
          idle(16, 1); if (fabsf(f->bank) > most) most = fabsf(f->bank); float hx = EX + H * m[6], hy = EY + H * m[7]; if (hypotf(hx, hy) > out) out = hypotf(hx, hy);
      }
      CHECK(H > 85.f && most > 4.f * DEG && out < 1.f && fabsf(m[8] - 1.f) < 1e-5f && hypotf(EX, EY) < 1.f, "a drone on a client, leaned up to %.0f deg by the netcode about its origin: its hull, %.0f over that, stays where it was (%.2f units off at most) and so does the drone (%.2f)", most / DEG, H, out, hypotf(EX, EY)); t_hull[1] = 0; f->leanH = 0; f_client = NULL; }
    /* flown by hand on another machine, higher than this one would: that machine knows */
    { spawn(0, 0); idle(16, 40); U32(g_ch, CH_MANUAL) = 1; float p[3] = { 0, 0, 160.f }, d[3] = { 1, 0, 0 }, m[12], w = 0, was = 160.f, low[12];
      for (int i = 0; i < 200; i++) { pass(16); if (i % 3 == 0) { p[0] += 0.048f * 180.f; p[2] = fminf(p[2] + 3.f, 260.f); ((FitFn)VT(g_ch)[S_FIT])(g_ch, m, p, d); memcpy(&F32(g_ent, ENT_MAT), m, 48); } TICK(); if (i > 6) w = fmaxf(w, fabsf(EZ - was)); was = EZ; }
      float z1 = EZ; for (int i = 0; i < 400; i++) { pass(16); TICK(); } float z2 = EZ; p[2] = 90.f; ((FitFn)VT(g_ch)[S_FIT])(g_ch, low, p, d); U32(g_ch, CH_MANUAL) = 0; idle(16, 700); float z3 = EZ;
      CHECK(fabsf(z1 - 260.f) < 0.1f && fabsf(z2 - 260.f) < 0.1f && w < 3.5f && low[11] > 150.f && fabsf(z3 - 160.f) < 0.5f, "flown by hand on another machine and 100 units higher there: as high here (%.0f, still %.0f when it hovers, %.1f per tick at most), a height below the ground is not taken (%.0f), let go it comes down to its own (%.0f)", z1, z2, w, low[11], z3); }
    /* let go over there while it climbs or sinks: the climb runs out, it does not stop dead */
    { float kink = 0, end = 0, on[2]; for (int k = 0; k < 2; k++) {
          spawn(0, 0); idle(16, 40); U32(g_ch, CH_MANUAL) = 1; float s = k ? -1.f : 1.f, p[3] = { 0, 0, k ? 420.f : 160.f }, d[3] = { 1, 0, 0 }, m[12], v = 0, z = 0;
          for (int i = 0; i < 90; i++) { pass(16); p[0] += 0.016f * 150.f; p[2] += s * 0.016f * 90.f; ((FitFn)VT(g_ch)[S_FIT])(g_ch, m, p, d); memcpy(&F32(g_ent, ENT_MAT), m, 48); TICK(); v = (EZ - z) / 0.016f; z = EZ; }
          float z0 = EZ; U32(g_ch, CH_MANUAL) = 0; on[k] = 0; for (int i = 0; i < 900; i++) { idle(16, 1); float n = (EZ - z) / 0.016f; if (i < 60) { kink = fmaxf(kink, fabsf(n - v)); on[k] = fmaxf(on[k], s * (EZ - z0)); } v = n; z = EZ; } end = fmaxf(end, fabsf(EZ - 160.f)); }
      CHECK(kink < 25.f && on[0] > 4.f && on[1] > 4.f && end < 0.5f && flyer_settled(g_f), "another machine lets go of it while it climbs or sinks at 90 units/s: it goes on for %.0f and %.0f units, its climb changes by %.0f units/s in a tick of 16 ms at most, and it ends at its own height (%.2f off)", on[0], on[1], kink, end); }
    /* whose lean is it: its own, but for the netcode's rounding and what it did in this tick */
    { float *u = &F32(g_ent, ENT_MAT + 0x18), k[3]; memcpy(k, u, 12); static const struct { float x, y; int own; } U[5] = { { 0.1f, 0.1f, 1 }, { -0.14f, 0, 1 }, { 0, 0.14f, 1 }, { 0.16f, 0, 0 }, { 0, -0.16f, 0 } }; int ok = 1; spawn(0, 0);
      for (int i = 0; i < 5; i++) { u[0] = U[i].x; u[1] = U[i].y; u[2] = sqrtf(1.f - u[0] * u[0] - u[1] * u[1]); ok &= (up_of(f, g_ent) == f->up) == U[i].own; }
      memcpy(u, k, 12); CHECK(ok, "a lean up to 8.6 deg beside its own is rounding, more is somebody else's"); }
    /* flown by hand on another machine: placed by the netcode, no MoveTo here */
    spawn(0, 0); U32(g_ch, CH_MANUAL) = 1; float a = 0; nb = f->nBack; float worst = 0;
    for (int i = 0; i < 100; i++) {
        pass(50); a += 30.f * DEG * 0.05f; EX += cosf(a) * 8.7f; EY += sinf(a) * 8.7f; F32(g_ch, CH_DIR) = cosf(a); F32(g_ch, CH_DIR + 4) = sinf(a);
        float ex = EX, ey = EY; TICK(); float e = hypotf(EX - ex, EY - ey); if (e > worst) worst = e;
    }
    CHECK(f->nBack == nb && worst < 0.001f && f->bank > 10.f * DEG && fabsf(EZ - 160.f) < 0.01f && fabsf(f->speed - 174.f) < 6.f, "flown by hand on another machine: goes where it is put (off by %.3f), banks %.0f deg in the turn, reads %.0f units/s", worst, f->bank / DEG, f->speed);
    idle(50, 100);
    CHECK(fabsf(f->bank) < 0.003f && fabsf(F32(g_ent, ENT_MAT + 0x20) - 1.f) < 1e-4f, "it stops there: the hull levels (it stayed banked before 0.4)");
}

static void test_fall(void)
{
    Flyer *f = g_f; int n; float zp, mono;
    o_tags = 0x1D0; g_okTags = 1; tag(NULL); t_terrain = terr_flat;
    static const uint32_t Q[3] = { 5, 16, 50 };
    for (int k = 0; k < 3; k++) for (int t = 0; t < 2; t++) {
        f->fallT = t ? 1.7f : 0; spawn(0, 0); idle(33, 60); tag(t ? "drone_dropping" : "exploded"); zp = EZ; mono = 1; float half = 0;
        for (n = 0; n < 1000 && !f->landed; n++) { idle(Q[k], 1); if (EZ > zp + 1e-3f) mono = 0; zp = EZ; if ((n + 1) * Q[k] <= 850) half = EZ; }
        float T = t ? 1.7f : sqrtf(2 * 60.f / GRAV), s = n * Q[k] * 0.001f;
        CHECK(f->landed && mono && fabsf(s - T) <= 1.1f * Q[k] * 0.001f && fabsf(EZ - 100.f) < 0.01f && (!t || half > 140.f), "%s, %u ms a tick: on the ground after %.2f s (%.2f)", t ? "FallTime 1.7" : "falls under gravity", Q[k], s, T);
        idle(33, 5); tag(NULL); idle(33, 1); float zr = EZ; idle(33, 1);
        if (t && k == 1) { CHECK(!f->falling && !f->landed && EZ - zr < 12.f && EZ > zr, "tag gone: takes off again without a jump (%.1f, then %.1f)", zr, EZ); idle(33, 150); CHECK(fabsf(EZ - 160.f) < 0.5f, "and climbs back to altitude (%.1f)", EZ); }
    }
    /* shot down in flight: goes on along its course */
    for (int k = 0; k < 2; k++) {
        f->fallT = 1.7f; spawn(0, 0); for (int i = 0; i < 100; i++) fly(16, 174.f, 1, 0);
        float x0 = EX, z0 = EZ, big = 0, xq = EX; tag("exploded"); U32(g_ch, CH_FLAGS) |= 1; F32(g_ch, CH_SPEED) = 0.174f; zp = EZ;
        for (n = 0; n < 400 && !f->landed; n++) {
            if (k) { fly(16, 174.f, 1, 0); } else { pass(16); TICK(); }                        /* k: the key is still held */
            if (zp - EZ > big) big = zp - EZ; if (EX - xq > 3.f) big = 99; zp = EZ; xq = EX;
        }
        CHECK(f->landed && EX - x0 > 120.f && EX - x0 < 185.f && fabsf(EZ - 100.f) < 0.01f && z0 > 159.f && big < 3.f && fabsf(F32(g_ch, CH_SPEED) - (k ? 0.174f : 0)) < 1e-6f, "shot down at 174 units/s%s: down %.0f units further on, biggest drop %.1f units a tick", k ? " with the key held" : "", EX - x0, big);
        tag(NULL); U32(g_ch, CH_FLAGS) = 0;
    }
    spawn(0, 0); idle(16, 30); F32(g_ch, CH_VEL) = 0.10f; F32(g_ch, CH_VEL + 4) = -0.15f; f->vx = f->vy = 0; tag("exploded"); for (n = 0; n < 400 && !f->landed; n++) { pass(16); TICK(); }
    CHECK(EX > 80.f && EX < 110.f && fabsf(EY + 1.5f * EX) < 0.5f, "shot down while another machine flew it: goes on with the velocity it had there (%.0f, %.0f units)", EX, EY); tag(NULL); F32(g_ch, CH_VEL) = F32(g_ch, CH_VEL + 4) = 0;
    /* over a lake: from where it was, down to the bed */
    t_terrain = terr_lake; t_isWater = water_lake; t_water = 100.f; spawn(700.f, 0); for (int i = 0; i < 30; i++) fly(16, 174.f, 1, 0);
    float z0 = EZ, big = 0; zp = EZ; tag("exploded");
    for (n = 0; n < 400 && !f->landed; n++) { idle(16, 1); if (zp - EZ > big) big = zp - EZ; zp = EZ; }
    CHECK(fabsf(z0 - 160.f) < 0.5f && f->landed && big < 4.f && fabsf(EZ) < 0.01f && n >= 104 && n <= 109, "shot down over a lake 5 m deep: from %.0f to the bed (%.0f) in %d ticks (1.7 s = 106), biggest drop %.1f units a tick", z0, EZ, n, big);
    tag(NULL); t_isWater = NULL;
    /* on a slope the hull comes to lie as the ground does, without a jump at the end */
    t_terrain = terr_ramp; spawn(0, 0); tag("exploded"); float up0 = 1, jump = 0;
    for (n = 0; n < 400 && !f->landed; n++) { idle(16, 1); float u = F32(g_ent, ENT_MAT + 0x18); if (fabsf(u - up0) > jump && n) jump = fabsf(u - up0); up0 = u; }
    float gm[12]; fk_fit(g_ch, gm, NULL, NULL);
    CHECK(f->landed && fabsf(F32(g_ent, ENT_MAT + 0x18) - gm[6]) < 1e-3f && jump < 0.02f, "shot down over an 11 degree slope: lies as the ground does (up.x %.3f), turns into it by at most %.1f deg a tick", F32(g_ent, ENT_MAT + 0x18), jump / DEG);
    tag(NULL); t_terrain = terr_flat;
    /* a client: pulled about while it falls */
    spawn(0, 0); idle(33, 30); tag("exploded");
    for (n = 0; n < 400 && !f->landed; n++) { pass(33); EZ += 0.6f; EX += 0.1f; TICK(); }
    CHECK(f->landed && n >= 51 && n <= 53 && fabsf(EZ - 100.f) < 0.01f, "pulled by the netcode while it falls: still down after %d ticks (1.7 s = 52)", n);
    tag(NULL);
    /* the physics takes the falling hull */
    spawn(0, 0); idle(33, 30); tag("exploded"); idle(33, 10); uint32_t nf = f->nFit;
    U32(g_ent, ENT_FLAGS) = 16; idle(33, 5); U32(g_ent, ENT_FLAGS) = 0; EX = 70.f; EY = -20.f; EZ = 108.3f; attitude(&F32(g_ent, ENT_MAT), 1, 0, 1.2f, 0);
    float mt[12]; memcpy(mt, &F32(g_ent, ENT_MAT), 48); idle(33, 30);
    CHECK(f->landed && f->phys && f->nFit == nf && !memcmp(mt, &F32(g_ent, ENT_MAT), 48), "wreck physics had it: it stays exactly as the physics laid it, no placement");
    CHECK(((FlagFn)VT(g_ch)[S_DOWN])(g_ch) && ((KindFn)VT(g_ch)[S_CLASS])(g_ch) == 3 && ((FlagFn)VT(g_ch)[S_SLOPE])(g_ch), "such a wreck answers \"in the air\" (it drops when the ground under it goes) and is a plain track vehicle again");
    tag(NULL); spawn(0, 0);
    CHECK(!((FlagFn)VT(g_ch)[S_DOWN])(g_ch) && ((KindFn)VT(g_ch)[S_CLASS])(g_ch) == 7 && !((FlagFn)VT(g_ch)[S_SLOPE])(g_ch), "a live flyer: class id 7, not \"in the air\", no slope too steep");
    f->fallT = 0;
}

static void load_as(float x, float z, float bank, const char *skel, const char *t)           /* a saved unit: its matrix is read back, nothing is placed */
{
    Flyer *f = g_f; Flyer clean; memset(&clean, 0, sizeof clean); settings_copy(&clean, f);
    memcpy((uint8_t *)&clean + SETTINGS_SIZE, (uint8_t *)f + SETTINGS_SIZE, offsetof(Flyer, init) - SETTINGS_SIZE);
    *f = clean; U32(g_ent, ENT_FLAGS) = 0; U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = 0;
    attitude(&F32(g_ent, ENT_MAT), 1, 0, bank, 0); EX = x; EY = 0; EZ = z; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; skeleton(skel); tag(t);
}
static void test_load(void)
{
    Flyer *f = g_f; t_terrain = terr_flat; f->fallT = 1.7f;
    load_as(0, 160.f, 0.3f, "drone", NULL); uint32_t nc = f->nCorr; idle(33, 1); float u1 = F32(g_ent, ENT_MAT + 0x20); idle(33, 120);
    CHECK(f->init && f->nCorr == nc && u1 < 0.99f && F32(g_ent, ENT_MAT + 0x20) > 0.99999f && fabsf(EZ - 160.f) < 0.3f, "saved in a turn: flies on from there and levels");
    load_as(0, 100.f, 0, "drone_xx", NULL); uint32_t nf = f->nFit; idle(33, 60);
    CHECK(f->landed && EZ == 100.f && f->nFit == nf, "a saved wreck (skeleton _xx, no tags): stays where it lies");
    float q[12], p[3] = { 0, 0, 0 }, d[3] = { 1, 0, 0 };
    load_as(0, 100.f, 0, "drone_xx", NULL); ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, p, d); float q0 = q[11]; ((FitFn)VT(g_ch)[S_FIT])(g_ch, &F32(g_ent, ENT_MAT), p, d);
    CHECK(q0 == 100.f && EZ == 100.f && f->landed, "a wreck the engine places before its first tick: on the ground (it hung at 60 before 0.4)");
    load_as(0, 107.f, 1.0f, "drone_xx", NULL); idle(33, 30);
    CHECK(f->landed && f->phys && EZ == 107.f, "a saved wreck lying on its side on something: left as it lies");
    { float at[6]; int down = 1; t_hull[0] = 0; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 47.f;      /* 0 nothing under it | 1 the same, leaning from a turn | 2 it lies on a roof | 3 beside a house that is higher | 4 above one that is much lower | 5 the scenery cannot be asked now */
      for (int k = 0; k < 6; k++) { t_nBox = 0; t_collect = k == 5 ? NULL : box_collect; if (k == 2) thing(0, 0, 60, 60, 153); if (k == 3) thing(70, 0, 45, 60, 300); if (k == 4) thing(0, 0, 60, 60, 125); load_as(0, 155.f, k == 1 ? 0.3f : 0, "drone_xx", NULL); idle(33, 120); at[k] = EZ; down &= f->landed; }
      t_collect = NULL; t_nBox = 0; t_hull[1] = 0;
      CHECK(down && fabsf(at[0] - 100.f) < 0.01f && fabsf(at[1] - 100.f) < 0.01f && at[2] == 155.f && fabsf(at[3] - 100.f) < 0.01f && fabsf(at[4] - 100.f) < 0.01f && at[5] == 155.f, "saved in mid-fall with the wreck's skeleton on, 55 over the ground: falls on (%.0f, %.0f; beside a high house %.0f, over a low one %.0f); one that lies on a roof stays there (%.0f), and it stays when nothing can be said about what is under it (%.0f)", at[0], at[1], at[3], at[4], at[2], at[5]); }
    { float at[4], own = f->bankMax; static const float B[4] = { 0.45f, 0.45f, 0.75f, 0.75f }; t_collect = box_collect; t_nBox = 0; t_hull[0] = 0; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 47.f; for (int k = 0; k < 4; k++) { if (k == 3) f->bankMax = 45.f * DEG; load_as(0, 155.f, B[k], "drone_xx", NULL); if (k == 1) U32(g_ent, ENT_FLAGS) |= 0x20; idle(33, 120); at[k] = EZ; U32(g_ent, ENT_FLAGS) &= ~0x20u; } t_collect = NULL; t_hull[1] = 0; f->bankMax = own;
      CHECK(fabsf(at[0] - 100.f) < 0.01f && at[1] == 155.f && at[2] == 155.f && fabsf(at[3] - 100.f) < 0.01f, "the same, shot in a steep turn: leaning 26 deg it falls on (%.0f), unless the physics had it (%.0f); one that leans 43 deg lies like that (%.0f), but not one with Bank 45 (%.0f)", at[0], at[1], at[2], at[3]); }
    load_as(0, 140.f, 0, "drone", "exploded"); int n = 0; for (; n < 200 && !f->landed; n++) idle(33, 1);
    CHECK(f->landed && n >= 50 && n <= 53 && fabsf(EZ - 100.f) < 0.01f, "saved in mid-fall: falls on, down after %d ticks", n);
    load_as(0, 100.f, 0, "drone", NULL); idle(33, 1); float r = EZ; idle(33, 200);
    CHECK(r < 112.f && fabsf(EZ - 160.f) < 0.5f, "saved on the ground, alive: climbs from there (%.0f after the first tick, %.0f at the end)", r, EZ);
    /* saved on the way over a house: a save does not hold its height, but the chassis' speed */
    t_collect = box_collect; t_walk = 0; t_nBox = 0; thing(0, 0, 60, 60, 330); load_as(0, 160.f, 0, "drone", NULL); F32(g_ch, CH_SPEED) = 0.188f; idle(16, 1); float z0 = f->h, v0 = F32(g_ch, CH_SPEED); idle(16, 2); float z1 = EZ; idle(16, 200);
    CHECK(z0 > 285.f && v0 == 0 && fabsf(z1 - z0) < 1.f && fabsf(EZ - z0) < 1.f && EX == 0, "saved in flight over a house: over it at once (%.0f, %.0f in the third tick, %.0f in the end), and it starts from a standstill (%.3f)", z0, z1, EZ, v0);
    t_nBox = 0; thing(0, 260, 60, 60, 330); load_as(0, 160.f, 0, "drone", NULL); idle(16, 1); z0 = f->h; CHECK(fabsf(z0 - 160.f) < 0.5f, "a house out of reach beside it: stays at %.0f", z0); t_collect = NULL; t_nBox = 0;
    /* carried */
    spawn(0, 0); U32(g_ent, ENT_FLAGS) = 1u << 28; U32(fk_link, LINK_TYPE) = 2; EX = 50.f; EZ = 300.f; nf = f->nFit; idle(33, 20);
    int kept = EZ == 300.f && f->nFit == nf; U32(g_ent, ENT_FLAGS) = 0; idle(33, 1); float r2 = EZ; idle(33, 300);
    CHECK(kept && fabsf(r2 - 300.f) < 8.f && fabsf(EZ - 160.f) < 0.5f, "carried in a place: left alone; let go at 300: comes down from there (%.0f, then %.0f)", r2, EZ);
    skeleton("drone"); tag(NULL); g_okTags = 0; f->fallT = 0;
}

static void test_list(void)
{
    Node *head = NULL; int32_t guard = 0; const char *how = "";
    g_head = &head; g_guard = &guard;
    int r1 = flyer_register(&how);
    CHECK(r1 && head == &g_node && guard == INT32_MIN && head->rec == &g_rec && !strcmp(head->rec->name, "flyer") && head->next && head->next->rec == &g_airRec && !strcmp(head->next->rec->name, "airframe") && !head->next->next, "registration before the engine's static init: both nodes in, guard = initialised (%s)", how);
    static Rec engRec = { "track", NULL }; static Node engNode; engNode.rec = &engRec; engNode.next = head; head = &engNode;   /* what an engine registration does next */
    int r2 = flyer_register(&how);
    CHECK(r2 && head == &engNode && head->next == &g_node && g_node.next == &g_airNode && !g_airNode.next, "the engine's registrations go in front; a second call changes nothing (%s)", how);
    head = &engNode; engNode.next = NULL; guard = -2147483000; f_opNew = (OpNewFn)malloc;
    int r3 = flyer_register(&how);
    CHECK(r3 && head != &engNode && head->rec == &g_rec && head->next && head->next->rec == &g_airRec && head->next->next == &engNode, "registration into a live list: two new nodes from the engine allocator in front (%s)", how);
    head = NULL; guard = -1;
    CHECK(!flyer_register(&how), "list being initialised: refused (%s)", how);
}

/* ---- what the mutation run of 0.4.0 found untested ---------------------------------- */
static void test_settings(void)
{
    Flyer *f = g_f; settings_default(f);
    const float want[] = { 60, -1, 160, 100, 4, 60, 200, .8f, 3, 0, 25, 1100, -1, 15, 18 * DEG, 8 * DEG, .4f, -1, .25f, .12f, -1, -1, -1, 1, -20, .3f, -1, -1, 100, 180 * DEG, .4f, 4.5f, 0, 4, 1 };
    const float have[] = { f->alt, f->minAlt, f->climb, f->sink, f->look, f->cruise, f->radius, f->smooth, f->sinkT, f->spread, f->clear, f->tall, f->under, f->gap, f->bankMax, f->pitchMax, f->tilt, f->leanAt, f->drift, f->coast, f->strafe, f->liftV, f->maxAlt, f->backKey, f->wide, f->slide, f->force, f->turnA, f->turnV, f->yawMax, f->lead, f->pivot, f->fallT, f->gunHold, f->standOff };
    int bad = N_OPT != (int)(sizeof want / sizeof want[0]); const char *w = "";
    for (int i = 0; !bad && i < N_OPT; i++) if (fabsf(have[i] - want[i]) > 1e-5f * (1 + fabsf(want[i]))) { bad = 1; w = g_opt[i].name; }
    CHECK(!bad, "all %d defaults reach their own field, angles in radians%s%s", N_OPT, bad ? ": " : "", w);
}
static float ini_of(const char *name) { for (int i = 0; i < N_OPT; i++) if (!strcmp(g_opt[i].name, name)) return g_ini[i]; return NAN; }
static const char *ini_with(const char *text)
{
    static char p[MAX_PATH + 16]; char d[MAX_PATH]; GetTempPathA(MAX_PATH, d); snprintf(p, sizeof p, "%sfl_test_%lu.ini", d, GetCurrentProcessId());
    FILE *o = fopen(p, "wb"); if (o) { fputs(text, o); fclose(o); }
    WritePrivateProfileStringA(NULL, NULL, NULL, p); load_ini(p); cfg_log = 0; DeleteFileA(p);
    return p;
}
static void test_ini(void)
{
    ini_with("; x\r\n[Flyer]\r\nAltitude=1e9\r\nBank=-500\r\nSmoothTime=nan\r\nSinkTime=\r\nLookAhead=far\r\nClimbSpeed=250 ; units/s\r\nFallTags=\r\nLogFits=-3\r\nCrewsStay=0\r\n"); int crews = cfg_crews;
    CHECK(ini_of("Altitude") == 4000.f && ini_of("Bank") == -60.f && ini_of("SmoothTime") == .8f && ini_of("SinkTime") == 3.f && ini_of("LookAhead") == 4.f && ini_of("ClimbSpeed") == 250.f && cfg_nFall == 4 && cfg_logfits == 0,
          "an ini with nonsense in it: values held inside their range, no numbers = the default, an empty FallTags = the four built-in ones");
    ini_with("\xEF\xBB\xBF; a BOM\n[Flyer]\nFallTags= a ,\tb,, c d ,e,f,g,h,i,j\nAltitude=70\n");
    CHECK(cfg_nFall == MAX_FALL && !strcmp(cfg_fallTag[0], "a") && !strcmp(cfg_fallTag[1], "b") && !strcmp(cfg_fallTag[2], "c") && !strcmp(cfg_fallTag[3], "d") && !strcmp(cfg_fallTag[MAX_FALL - 1], "h") && ini_of("Altitude") == 70.f,
          "fall tags split at commas, spaces and tabs, at most %d of them (%d); LF line ends, a BOM before a comment", MAX_FALL, cfg_nFall);
    ini_with("[Flyer]\r\nFallTags=\"wreck, dead\t; my own\"\r\n"); int two = cfg_nFall == 2 && !strcmp(cfg_fallTag[1], "dead"); ini_with("[Flyer]\r\nFallTags=; none, really\r\n");
    CHECK(two && cfg_nFall == 4 && !strcmp(cfg_fallTag[1], "exploded"), "fall tags with a remark behind them, or nothing but a remark (then the built-in ones)");
    ini_with("[Flyer]\r\nRecord=1\r\n"); int rec = cfg_rec; load_ini("?:\\none.ini"); cfg_log = 0;
    CHECK(rec == 1 && cfg_rec == 0, "Record: off unless the ini says 1");
    CHECK(cfg_nFall == 4 && ini_of("Altitude") == 60.f && cfg_enabled == 1 && !crews && cfg_crews == 1, "no ini at all: the defaults");
}
/* a wall that begins beside the course, a tall cliff, a steep ramp */
static float terr_side(float x, float y) { (void)x; return y > 40.f ? 200.f : 100.f; }
static float terr_tall(float x, float y) { (void)y; return x < 1000.f ? 100.f : 1100.f; }
static float terr_steep(float x, float y) { (void)y; return x < 500.f ? 100.f : 100.f + 0.6f * (x - 500.f); }
static void test_height2(void)
{
    Flyer *f = g_f; float lo, hi, clear, zp;
    /* a slope steeper than it can climb: the floor (MinAltitude) carries it */
    t_terrain = terr_steep; f->look = 0; f->climb = 40.f; f->radius = 0; spawn(0, 0); clear = 1e9f;
    for (int i = 0; i < 500; i++) { fly(16, 200.f, 1, 0); if (EZ - terr_steep(EX, 0) < clear) clear = EZ - terr_steep(EX, 0); }
    CHECK(clear > 23.9f && clear < 40.f && f->rise == 0, "a slope rising 120 units/s with ClimbSpeed 40 and no look-ahead: never under its floor (lowest %.1f, 40 %% of Altitude = 24)", clear);
    settings_default(f);
    f->minAlt = 55.f; f->radius = 0; t_terrain = terr_thin; spawn(-500.f, 0); clear = 1e9f;
    while (EX < 2000.f) { fly(16, 174.f, 1, 0); if (EX > 990.f && EX < 1020.f && EZ - 180.f < clear) clear = EZ - 180.f; }
    CHECK(clear > 45.f, "MinAltitude 55: crosses a rampart 60 cm thick %.0f units over its crest", clear);
    settings_default(f);
    t_terrain = terr_side; f->radius = 0; spawn(0, 0); lo = 1e9f;
    for (int i = 0; i < 300; i++) { fly(16, 200.f, 1, 0); if (i > 150 && EZ < lo) lo = EZ; }
    CHECK(lo > 200.f, "a wall 5 m high runs along the course, 2 m to the side: flies over its height (z %.0f at least, wall 200)", lo);
    settings_default(f);
    t_terrain = terr_tall; spawn(950.f, 0); idle(33, 300);
    CHECK(EZ < 100.f + 60.f + 60.5f && EZ > 161.f, "hovering beside a cliff 50 m high, clear of its turning circle: at %.0f, not dragged up by it (ground 100, Altitude 60, at most 60 more)", EZ);
    /* climb and sink rate */
    t_terrain = terr_flat; spawn(0, 0); f->alt = 1500.f; hi = 0; zp = EZ; for (int i = 0; i < 700; i++) { fly(16, 100.f, 1, 0); if ((EZ - zp) / .016f > hi && EZ > 700.f) hi = (EZ - zp) / .016f; zp = EZ; }
    lo = 0; f->alt = 60.f; for (int i = 0; i < 900; i++) { fly(16, 100.f, 1, 0); if ((zp - EZ) / .016f > lo) lo = (zp - EZ) / .016f; zp = EZ; }
    CHECK(fabsf(hi - 160.f) < 2.f && fabsf(lo - 100.f) < 2.f, "climbs with %.0f units/s and sinks with %.0f at most (ClimbSpeed 160, SinkSpeed 100)", hi, lo);
    f->alt = 1500.f; for (int i = 0; i < 200; i++) fly(16, 100.f, 1, 0);
    CHECK(fabsf(F32(g_ch, CH_VEL + 8) - f->vz * 0.001f) < 1e-6f && f->vz > 50.f, "climbing: tells its climb rate too (%.3f units/ms)", F32(g_ch, CH_VEL + 8));
    settings_default(f);
    /* put somewhere by a script through the chassis, the clock running */
    t_terrain = terr_step; spawn(0, 0); pass(16); { float p[2] = { 1500.f, 0 }, d[2] = { 1, 0 }; fk_place(g_ch, p, d, 0); }
    CHECK(fabsf(EZ - 280.f) < 0.01f, "placed 1500 units away on high ground in one tick: at altitude there at once (%.0f)", EZ);
    /* two steps in one tick on a slope */
    t_terrain = terr_ramp; spawn(0, 0); for (int i = 0; i < 200; i++) fly(16, 200.f, 1, 0);
    f->drift = f->coast = 0; fly(16, 200.f, 1, 0); float z0 = EZ, p2[2] = { EX + 30.f, 0 }, d2[2] = { 1, 0 }; ((MoveFn)VT(g_ch)[S_MOVE])(g_ch, p2, d2, 30.f);
    CHECK(fabsf(EZ - z0) < 0.01f, "a second step in the same tick, 6 units higher ground: keeps its height (%.2f off)", EZ - z0);
    settings_default(f);
    /* off from a standstill right in front of a wall */
    t_terrain = terr_thin; f->radius = 0; spawn(930.f, 0); idle(33, 30); clear = 1e9f; float v = 0;
    while (EX < 1100.f) { v = v < 174.f ? v + 100.f * .016f : 174.f; fly(16, v, 1, 0); if (EZ - terr_thin(EX, 0) < clear) clear = EZ - terr_thin(EX, 0); }
    float zstill = clear; settings_default(f);
    CHECK(zstill > 24.f, "starts 70 units in front of a rampart: clears it by %.0f units", zstill);
    /* no scene, no number */
    void *sc = fk_scene; spawn(0, 0); fk_scene = NULL; fly(16, 100.f, 1, 0); fk_scene = sc; int ok = isfinite(EZ);
    t_terrain = terr_flat; spawn(0, 0); fly(16, 100.f, 1, 0); float keep = EX; EX = NAN; TICK(); ok = ok && isfinite(f->h) && isfinite(f->px); EX = keep; for (int i = 0; i < 30; i++) fly(16, 100.f, 1, 0);
    CHECK(ok && isfinite(EZ) && isfinite(EX) && fabsf(EZ - 160.f) < 1.f, "no scene for a tick, a position that is no number for a tick: goes on as if nothing had been");
}
static void test_hand2(void)
{
    Flyer *f = g_f; float q[12]; t_terrain = terr_flat; settings_default(f);
    /* the nose has a heading of its own (ordered moves): every placement shows it, the settle's question answers it */
    spawn(0, 0); for (int i = 0; i < 30; i++) fly(16, 100.f, 1, 0);
    f->noseOn = 1; f->psi = 0.5f; f->psiV = 0; pass(16); { float p[3] = { EX + 1, EY, 0 }, d[3] = { 1, 0, 0 }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, &F32(g_ent, ENT_MAT), p, d); }
    float yaw = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT));
    CHECK(fabsf(yaw - 0.5f) < 0.02f, "the nose turned 29 deg off the path: the hull shows it (%.1f deg)", yaw / DEG);
    f->inTick = 1; ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, NULL, NULL); f->inTick = 0;
    int same = !memcmp(q, &F32(g_ent, ENT_MAT), 48); ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, NULL, NULL);
    CHECK(same && !memcmp(q, &F32(g_ent, ENT_MAT), 48), "\"where do you belong\" in that state, in the tick and outside: exactly the pose it has");
    /* the keys take over: the nose comes home, never past it */
    float off0 = 0.5f, back = 0, big = 0; for (int i = 0; i < 120; i++) { fly(16, 100.f, 1, 0); float o = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)); if (o < back) back = o; if (fabsf(o - off0) > big) big = fabsf(o - off0); off0 = o; }
    CHECK(!f->noseOn && back > -0.01f && big < 0.08f && fabsf(off0) < 0.01f, "the keys take over: the nose comes back to the engine's heading (%.2f deg off after 2 s), %.1f deg in one tick at most", off0 / DEG, big / DEG);
    /* a jump by MoveTo, two calls in one tick */
    spawn(0, 0); for (int i = 0; i < 100; i++) fly(16, 200.f, 1, 0);
    { float p[2] = { EX + 3000.f, 0 }, d[2] = { 1, 0 }; pass(16); ((MoveFn)VT(g_ch)[S_MOVE])(g_ch, p, d, 3000.f); }
    CHECK(f->vx == 0 && fabsf(EX - 3000.f) > 100.f, "MoveTo 3000 units away is a jump, not a step: arrives there without the old velocity (%.0f)", f->vx);
    spawn(0, 0); for (int i = 0; i < 100; i++) fly(16, 200.f, 1, 0);
    { float x = EX, p[2] = { EX + 3.f, 0 }, d[2] = { 1, 0 }; ((MoveFn)VT(g_ch)[S_MOVE])(g_ch, p, d, 3.f); CHECK(isfinite(EX) && isfinite(EZ) && isfinite(f->vx) && isfinite(f->ax) && fabsf(EX - x - 3.f) < 0.01f, "MoveTo again with the clock standing still: no division by nothing"); }
    fly(16, 200.f, 1, 0); CHECK(isfinite(EX) && isfinite(f->bank) && isfinite(f->pitch), "and the next tick is fine too");
    /* flown on another machine: big corrections, backwards */
    spawn(0, 0); U32(g_ch, CH_MANUAL) = 1; uint32_t nb = f->nBack; for (int i = 0; i < 20; i++) { pass(100); EX += 60.f; TICK(); }
    CHECK(f->nBack == nb && f->vx == 0 && f->speed > 300.f, "flown elsewhere, 60 units between two records: its flight, not a put-back (reads %.0f units/s)", f->speed);
    spawn(0, 0); U32(g_ch, CH_MANUAL) = 1; float a = 0; f->bankMax = 18 * DEG;
    for (int i = 0; i < 100; i++) { pass(50); a += 30.f * DEG * .05f; EX -= cosf(a) * 5; EY -= sinf(a) * 5; F32(g_ch, CH_DIR) = cosf(a); F32(g_ch, CH_DIR + 4) = sinf(a); TICK(); }
    CHECK(f->bank < -2.f * DEG, "flown backwards elsewhere, its heading turning left: leans the other way (%.1f deg)", f->bank / DEG);
    float seen[40], odd = 0, nod = 0; for (int h = 0; h < 24; h++) {    /* flown elsewhere, then it stops: the same lean whichever way it came */
        spawn(1000.f * sinf(h * 1.f), 3000.f * cosf(h * 1.f)); U32(g_ch, CH_MANUAL) = 1; f->bankMax = 18 * DEG; f->pitchMax = 8 * DEG; f->tilt = 0.3f; float c = cosf(h * 15.f * DEG), s = sinf(h * 15.f * DEG); F32(g_ch, CH_DIR) = c; F32(g_ch, CH_DIR + 4) = s;
        for (int i = 0; i < 80; i++) { pass(33); if (i < 40) { EX += c * 5.f; EY += s * 5.f; } TICK(); if (i < 40) continue; if (f->pitch < nod) nod = f->pitch; if (!h) seen[i - 40] = f->pitch; else if (fabsf(f->pitch - seen[i - 40]) > odd) odd = fabsf(f->pitch - seen[i - 40]); }
    }
    CHECK(odd < 0.1f * DEG && nod < -2.f * DEG, "flown elsewhere and stopped, 24 directions: the same lean in each (%.2f deg apart; it nods %.1f deg)", odd / DEG, nod / DEG);
    f->pitchMax = -8 * DEG; spawn(0, 0); float pk = 0; for (int i = 0; i < 40; i++) { fly(16, 200.f, 1, 0); if (f->pitch < pk) pk = f->pitch; }
    CHECK(pk < -2.f * DEG, "a negative Pitch lifts the nose when it pulls away (%.1f deg)", pk / DEG); settings_default(f);
    /* awake */
    spawn(0, 0); F32(g_ch, CH_SPEED) = 0; f->h = EZ = 130.f; f->hold = 160.f;
    CHECK(((FlagFn)VT(g_ch)[S_AWAKE])(g_ch), "30 units under its height, engine speed 0: awake (asleep it would hang there)");
}
static void fk_bound(void *ch, float *p, const float *was) { (void)ch; if (p[0] < 0 && p[0] < was[0]) { p[0] = was[0]; p[1] = was[1]; } }       /* the map ends at x = 0 */
static void fk_rect(void *ch, float *p, const float *was)       /* the map is 4000 x 4000 */
{
    (void)ch; for (int i = 0; i < 2; i++) { float o = fmaxf(0, fmaxf(-p[i], p[i] - 4000.f)), w = fmaxf(0, fmaxf(-was[i], was[i] - 4000.f)); if (o > w) { p[0] = was[0]; p[1] = was[1]; return; } }
}
/* the border of the map is x = 0; the engine puts its own step back there and keeps its speed */
static void bound_step(void *ch)
{
    float s = t_hand.speed * t_quant * 0.001f, was[2] = { EX, EY }, p[2] = { EX + t_hand.dx * s, EY + t_hand.dy * s }, d[2] = { t_hand.dx, t_hand.dy };
    F32(ch, CH_SPEED) = t_hand.speed * 0.001f; f_bound(ch, p, was);
    ((MoveFn)VT(ch)[S_MOVE])(ch, p, d, s);
}
static void brake_step(void *ch) { if (t_hand.speed > 0) bound_step(ch); }         /* direct control left: the engine brakes it itself, without its limiter */
static void test_border(void)
{
    Flyer *f = g_f; BoundFn keep = f_bound; static const uint32_t Q[4] = { 5, 16, 33, 50 }; float out = 0, lean = 0, rest = -1e9f, back = 1e9f; int bad = 0; f_bound = fk_bound; t_terrain = terr_flat; settings_default(f);
    for (int q = 0; q < 4; q++) for (int k = 0; k < 6; k++) {                       /* against it straight and slanting; k > 2: the key is let go shortly before */
        float a = (180.f + 25.f * (k % 3)) * DEG; int gone = 0; spawn(400, 0); t_hand.speed = 188.f; t_hand.dx = cosf(a); t_hand.dy = sinf(a);
        for (uint32_t t = 0; t < 8000; t += Q[q]) {
            if (k > 2 && EX < 6.f + 12.f * (k - 3)) gone = 1;
            pass(Q[q]); U32(g_ch, CH_MANUAL) = !gone; t_inTick = gone ? NULL : bound_step; if (gone) F32(g_ch, CH_SPEED) = 0; TICK(); t_inTick = NULL;
            if (-EX > out) out = -EX; if (fabsf(f->pitch) > lean) lean = fabsf(f->pitch);
        }
        if (EX > rest) rest = EX; if (f->vx != 0 || f->vy != 0) bad++;
        t_hand.dx = 1; t_hand.dy = 0; for (uint32_t t = 0; t < 1500; t += Q[q]) { pass(Q[q]); U32(g_ch, CH_MANUAL) = 1; t_inTick = bound_step; TICK(); t_inTick = NULL; } if (EX < back) back = EX;
    }
    CHECK(out < 0.01f && !bad && rest < 30.f && back > 100.f, "by hand against the border of the map, or let go just before it: never beyond (%.2f units), at rest %.0f units inside at most, flies back in (%.0f units in 1.5 s), nods %.0f deg", out, rest, back, lean / DEG);
    out = 0; for (int q = 0; q < 4; q++) for (int k = 0; k < 4; k++) {
        spawn(400, 0); t_hand.speed = 188.f; t_hand.dx = -1; t_hand.dy = 0; f_bound = fk_bound;
        for (uint32_t t = 0; t < 8000; t += Q[q]) {
            if (EX < 5.f + 20.f * k && U32(g_ch, CH_MANUAL) && t) { U32(g_ch, CH_MANUAL) = 0; t_hand.speed = 180.f; } if (!U32(g_ch, CH_MANUAL) && t) t_hand.speed -= 117.f * Q[q] * 0.001f;
            pass(Q[q]); if (!t) U32(g_ch, CH_MANUAL) = 1; t_inTick = brake_step; if (t_hand.speed <= 0) F32(g_ch, CH_SPEED) = 0; TICK(); t_inTick = NULL; if (-EX > out) out = -EX;
        }
        if (f->vx != 0 || f->vy != 0) bad++;
    }
    CHECK(out < 0.01f && !bad, "direct control left 5 to 65 units before the border, at full speed: stops there too (%.2f units beyond)", out);
    spawn(-50, 0); t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; for (int i = 0; i < 60; i++) { pass(16); U32(g_ch, CH_MANUAL) = 1; t_inTick = bound_step; TICK(); t_inTick = NULL; } CHECK(EX > 50.f, "outside already: it can be flown back in (%.0f)", EX);
    spawn(8000.f, 0); for (int i = 0; i < 40; i++) fly(1, 2.f, 1, 0);       /* a step smaller than what a float can hold there */
    CHECK(F32(g_ch, CH_SPEED) > 0, "creeping far out on the map, 1 ms ticks: not taken for the border");
    f_bound = keep; U32(g_ch, CH_MANUAL) = 0;
}
static float g_askq[12]; static void ask_in_tick(void *ch) { ((FitFn)VT(ch)[S_FIT])(ch, g_askq, NULL, NULL); }
static void test_fall2(void)
{
    Flyer *f = g_f; float q[12], p[3], d[3] = { 1, 0, 0 };
    o_tags = 0x1D0; g_okTags = 1; settings_default(f); f->fallT = 1.7f; t_terrain = terr_flat; tag(NULL); skeleton("drone");
    /* tags that only look like one */
    spawn(0, 0); idle(33, 5); tag("exploded2"); idle(33, 3); int f1 = f->falling; tag("explode"); idle(33, 3); int f2 = f->falling; tag("exploded"); idle(33, 1);
    CHECK(!f1 && !f2 && f->falling, "tags \"exploded2\" and \"explode\" do nothing, \"exploded\" brings it down");
    /* in the tick the engine asks where it belongs: also while it falls the answer is where it is */
    idle(33, 10); t_inTick = ask_in_tick; float m0[12]; memcpy(m0, &F32(g_ent, ENT_MAT), 48); pass(33); TICK(); t_inTick = NULL;
    CHECK(!memcmp(g_askq, m0, 48) && !f->landed, "falling, the engine's settle step asks: the pose it has (no pull to the ground)");
    CHECK(((FlagFn)VT(g_ch)[S_DOWN])(g_ch) && ((FlagFn)VT(g_ch)[S_AWAKE])(g_ch), "falling: \"in the air\" for craters, and awake");
    ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, NULL, NULL);
    CHECK(fabsf(q[11] - 100.f) < 0.01f && EZ > 110.f, "falling, a save asks: the ground (%.0f), so that the height (%.0f) is written down", q[11], EZ);
    idle(33, 60); p[0] = 700.f; p[1] = 0; p[2] = 0; ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, p, d);
    CHECK(f->landed && fabsf(q[11] - 100.f) < 0.01f, "down (tag only, no wreck skeleton): a question about a spot answers the ground (%.0f)", q[11]);
    tag(NULL); t_terrain = terr_pit; spawn(300, 0); idle(33, 5); tag("exploded"); idle(33, 80); p[0] = 0; ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, p, d);
    CHECK(f->landed && fabsf(q[11] - 20.f) < 0.01f, "down beside a pit: a question about the pit answers its floor (%.0f)", q[11]); tag(NULL); t_terrain = terr_flat;
    /* roll-on bits, heading, bank */
    spawn(0, 0); float a = 0; for (int i = 0; i < 200; i++) { a += 40.f * DEG * .016f; fly(16, 200.f, cosf(a), sinf(a)); }
    float b0 = f->bank; f->noseOn = 1; f->psi = wrap_pi(a + 0.6f); pass(16); { float pp[3] = { EX, EY, 0 }, dd[3] = { cosf(a), sinf(a), 0 }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, &F32(g_ent, ENT_MAT), pp, dd); }
    float y0 = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)), turn = 0, b1 = 0; U32(g_ch, CH_FLAGS) |= 1; U32(g_ch, CH_ROLL) = 0x1F; tag("exploded");
    for (int i = 0; i < 100 && !f->landed; i++) { idle(16, 1); float y = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)); if (fabsf(wrap_pi(y - y0)) > turn) turn = fabsf(wrap_pi(y - y0)); if (i == 60) b1 = f->bank; }
    CHECK(b0 > 15.f * DEG && fabsf(b1) < 1.f * DEG, "shot down in a turn, banked %.0f deg: levels while it falls (%.1f deg after 1 s)", b0 / DEG, b1 / DEG);
    CHECK(turn < 12.f * DEG, "its nose 34 deg off the path when it is hit: keeps that heading (turns by at most %.1f deg)", turn / DEG);
    CHECK((U32(g_ch, CH_ROLL) & 0xF) == 0 && (U32(g_ch, CH_ROLL) & 0x10), "engine off and shot down: the roll-on bits are cleared, only those"); U32(g_ch, CH_FLAGS) = 0; U32(g_ch, CH_ROLL) = 0; tag(NULL);
    /* flown elsewhere, shot down */
    spawn(0, 0); U32(g_ch, CH_MANUAL) = 1; for (int i = 0; i < 60; i++) { pass(50); EX += 8.7f; TICK(); }
    F32(g_ch, CH_VEL) = 0.174f; F32(g_ch, CH_VEL + 4) = 0; float x0 = EX; tag("exploded"); for (int i = 0; i < 60 && !f->landed; i++) { pass(50); TICK(); }
    CHECK(f->landed && EX - x0 > 100.f, "flown on another machine and shot down: goes on along its course (%.0f units), does not drop like a stone", EX - x0); tag(NULL);
    /* on an order, taken over on another machine, flown off and let go */
    spawn(0, 0); f->railOn = f->noseOn = 1; f->rx = f->ry = 0; f->psi = 1.f; U32(g_ch, CH_MANUAL) = 1; for (int i = 0; i < 300; i++) { pass(16); EX += 2.8f; TICK(); }
    float off = EX, back = EX; U32(g_ch, CH_MANUAL) = 0; for (int i = 0; i < 300; i++) { idle(16, 1); if (EX < back) back = EX; }
    CHECK(off > 800.f && back > off - 1.f && fabsf(EX - off) < 100.f && !f->railOn, "on an order, taken over on another machine, flown %.0f units off and let go: glides out there (%.0f), is not pulled back to its old path", off, EX);
    /* a wreck on its side at ground level */
    load_as(0, 100.6f, 1.2f, "drone_xx", NULL); idle(33, 5);
    CHECK(f->landed && f->phys && ((FlagFn)VT(g_ch)[S_DOWN])(g_ch), "a saved wreck lying on its side with its origin on the ground: the engine must not stand it upright");
    /* carried off in full flight, let go again */
    skeleton("drone"); tag(NULL); spawn(0, 0); for (int i = 0; i < 100; i++) fly(16, 200.f, 1, 0);
    U32(g_ent, ENT_FLAGS) = 1u << 28; U32(fk_link, LINK_TYPE) = 2; idle(16, 5); int nov = f->vx == 0 && !f->railOn && !f->noseOn; U32(g_ent, ENT_FLAGS) = 0;
    CHECK(nov, "picked up in flight: its own velocity is gone");
    skeleton("drone"); tag(NULL); g_okTags = 0; f->fallT = 0; settings_default(f);
}
/* the engine hands out something that is no number: once, or over a strip of ground */
static float terr_nan(float x, float y) { (void)y; return x > 1000.f && x < 1040.f ? NAN : 100.f; }
static int all_finite(const Flyer *f) { return isfinite(f->h) && isfinite(f->vz) && isfinite(f->hold) && isfinite(f->ground) && isfinite(f->bank) && isfinite(f->pitch) && isfinite(f->vx) && isfinite(f->vy); }
static void test_nan(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_nan; spawn(0, 0); int bad = 0;
    for (int i = 0; i < 700; i++) { fly(16, 174.f, 1, 0); if (!all_finite(f)) bad++; }
    CHECK(!bad && EX > 1500.f && fabsf(EZ - 160.f) < 1.f, "ground with no height for 40 units: flies on, height %.0f behind it, %d ticks with a bad state", EZ, bad);
    t_terrain = terr_flat; spawn(0, 0); idle(16, 20); float x = EX, y = EY, z = EZ; EX = EY = EZ = NAN; pass(16); TICK(); int ok = all_finite(f) && isfinite(f->px); EX = x; EY = y; EZ = z; idle(16, 20);
    CHECK(ok && all_finite(f) && fabsf(EZ - z) < 0.1f, "an entity position that is no number for one tick: the state stays clean");
    float q[12], p[3] = { NAN, 0, 0 }, d[3] = { 1, 0, 0 }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, p, d); idle(16, 3);
    CHECK(all_finite(f) && fabsf(EZ - z) < 0.1f, "a question about such a spot changes nothing"); settings_default(f);
}
static void **g_dtorVt; static void *dtor_look(void *ch, unsigned fl) { g_dtorVt = VT(ch); return fk_dtor(ch, fl); }
static size_t mem_now(void) { PROCESS_HEAP_ENTRY e = { 0 }; size_t n = 0; HeapLock(GetProcessHeap()); while (HeapWalk(GetProcessHeap(), &e)) if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) n += e.cbData; HeapUnlock(GetProcessHeap()); return n; }
static void test_memory(void)
{
    fk_vt[1 + S_DTOR] = (void *)dtor_look; uint8_t *c = flyer_create(); long live = g_live; size_t m0 = mem_now();
    for (int i = 0; i < 2000; i++) { uint8_t *k = ((NewFn)VT(c)[S_NEW])(c); ((DtorFn)VT(k)[S_DTOR])(k, 1); }
    size_t m1 = mem_now(); int ok = g_dtorVt == V_TRACK && g_live == live;
    ((DtorFn)VT(c)[S_DTOR])(c, 1); fk_vt[1 + S_DTOR] = (void *)fk_dtor;
    CHECK(ok && m1 < m0 + 200000, "2000 flyers made and destroyed: heap grows by %ld bytes, the engine's destructor sees its own vtable", (long)(m1 - m0));
}
/* the turn radius a path is built with, from what the engine passes: the goal first, the unit's own spot last */
static float built(int n, const float *xy) { float p[8][3]; for (int i = 0; i < n; i++) { p[n - 1 - i][0] = xy[i * 2]; p[n - 1 - i][1] = xy[i * 2 + 1]; p[n - 1 - i][2] = 0; } void *v[3] = { p, p + n, p + n }; g_builtR = -1; ((BuildFn)VT(g_ch)[S_BUILD])(g_ch, v, NULL, 0); g_ownMoved = p[n - 1][0] != xy[0] || p[n - 1][1] != xy[1]; return g_builtR; }
static void test_turns(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; spawn(0, 0); idle(16, 5); F32(g_ch, CH_RADIUS) = 100.f; F32(g_ch, CH_FAST) = 0.1875f; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0;
#define R1(x, y) built(2, (float[4]){ EX, EY, EX + (x), EY + (y) })
    float side = R1(0, 2000), back = R1(-2000, 0), ahead = R1(2000, 100);
    CHECK(side == 100.f && back == 100.f && ahead == 200.f, "from rest: to the side and back with TurnRadius (%.0f, %.0f), ahead with WideTurn (%.0f)", side, back, ahead);
    f->vx = 187.5f; side = R1(0, 2000); back = R1(-2000, 0); float close = R1(0, 400), hop = R1(-100, 0), bend = R1(300, 60); f->vx = 187.5f * 0.7071f; float half = R1(0, 2000);
    CHECK(side == 200.f && back == 200.f && fabsf(half - 150.f) < 0.1f, "at full speed with WideTurn (%.0f, %.0f), at 71 %% of it half way (%.0f)", side, back, half);
    CHECK(fabsf(close - 140.f) < 0.1f && hop == 100.f && bend == 200.f, "a goal 20 m to the side: %.0f, 5 m behind: %.0f, a small turn in 15 m: %.0f", close, hop, bend);
    f->vx = 187.5f; float x = EX, y = EY, s = built(4, (float[8]){ x, y, x + 1000, y, x + 1700, y + 700, x + 2700, y + 700 }), t = built(4, (float[8]){ x, y, x + 1000, y, x + 1200, y + 200, x + 2700, y + 200 }), u = built(3, (float[6]){ x, y, x + 1000, y, x + 100, y + 200 });
    CHECK(s == 200.f && fabsf(t - 100.f) < 0.1f && u == 100.f, "a path with corners: long legs %.0f, a leg of 14 m %.0f, a hairpin %.0f", s, t, u);
    CHECK(F32(g_ch, CH_RADIUS) == 100.f, "the chassis has its own radius back afterwards");
    built(2, (float[4]){ EX - 9.f, EY - 3.f, EX + 2000, EY }); int a = fabsf(g_builtX - EX) < 1e-3f && fabsf(g_builtY - EY) < 1e-3f && !g_ownMoved; built(2, (float[4]){ EX - 400.f, EY, EX + 2000, EY }); int b = fabsf(g_builtX - EX + 400.f) < 1e-3f;
    CHECK(a && b, "the path starts where the unit is now, not where it was when the search began; a start 20 m off is another thing and stays");
    f->wide = 0; float off = R1(0, 2000); f->wide = 60.f; float less = R1(0, 2000); settings_default(f); f->slide = 0; float raw = R1(0, 2000); settings_default(f); f->falling = 1; float fall = R1(0, 2000); f->falling = 0; f->landed = 1; float down = R1(0, 2000); f->landed = 0;
    CHECK(off == 100.f && less == 100.f && raw == 100.f && fall == 100.f && down == 100.f, "WideTurn 0 or below TurnRadius, SlideTime 0, falling, down: the engine's own turn");
    /* by its speed, unless the def says so */
    { F32(g_ch, CH_FAST) = 0.4f; f->vx = 400.f; float q = R1(0, 9000), F = force_of(f), T = turn_of(f); F32(g_ch, CH_FAST) = 0.09375f; F32(g_ch, CH_RADIUS) = 20.f; f->vx = 93.75f; float w = R1(0, 9000), F2 = force_of(f), T2 = turn_of(f);
      f->wide = 300.f; f->force = 500.f; f->turnA = 0; float w3 = R1(0, 9000); int own = force_of(f) == 500.f && turn_of(f) == 0; settings_default(f); F32(g_ch, CH_RADIUS) = 100.f; F32(g_ch, CH_FAST) = 0.1875f;
      CHECK(q == 200.f && fabsf(F - 1820.4f) < 1.f && fabsf(T - 1365.3f) < 1.f && fabsf(w - 50.f) < 0.1f && F2 == 400.f && T2 == 300.f && w3 == 300.f && own, "400 units/s: FlightForce %.0f, TurnForce %.0f, wide turn %.0f; 94 units/s: %.0f, %.0f, %.0f; values in the def stand", F, T, q, F2, T2, w); }
    /* close to the edge of the map (x = 0) */
    { spawn(150, 0); idle(16, 5); f_bound = fk_bound; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; f->vx = 187.5f; float ahead2 = R1(-100, 2000); F32(g_ch, CH_DIR) = 0; F32(g_ch, CH_DIR + 4) = 1; float along = R1(2000, 0); F32(g_ch, CH_RADIUS) = 40.f; float tight = R1(2000, 0); F32(g_ch, CH_RADIUS) = 100.f;
      spawn(500, 0); idle(16, 5); f->vx = 187.5f; float far_ = R1(2000, 0); f_bound = NULL; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; spawn(0, 0); idle(16, 5);
      CHECK(ahead2 > 119.f && ahead2 < 150.f && along == 100.f && tight > 59.f && tight < 75.f && far_ == 200.f, "150 units from the edge of the map: turns with %.0f, flying along it with %.0f (TurnRadius 2 m: %.0f), 500 units away with %.0f", ahead2, along, tight, far_); }
    { float in_[4], al[4]; static const float C4[4] = { 1, 0, -1, 0 }, S4[4] = { 0, 1, 0, -1 };
      for (int k = 0; k < 4; k++) { float c = C4[k], s4 = S4[k]; spawn(2000.f - 1850.f * c, 2000.f - 1850.f * s4); idle(16, 5); f_bound = fk_rect; f->vx = 187.5f; F32(g_ch, CH_DIR) = c; F32(g_ch, CH_DIR + 4) = s4; in_[k] = R1(-100 * c - 2000 * s4, -100 * s4 + 2000 * c); F32(g_ch, CH_DIR) = -s4; F32(g_ch, CH_DIR + 4) = c; F32(g_ch, CH_RADIUS) = 40.f; al[k] = R1(2000 * c, 2000 * s4); F32(g_ch, CH_RADIUS) = 100.f; f_bound = NULL; }
      int ok = 1; for (int k = 0; k < 4; k++) ok &= fabsf(in_[k] - in_[0]) < 0.1f && fabsf(al[k] - al[0]) < 0.1f && in_[k] < 150.f && in_[k] > 119.f && al[k] < 75.f; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; spawn(0, 0); idle(16, 5);
      CHECK(ok, "the same at all four edges (%.0f, %.0f, %.0f, %.0f; along them %.0f, %.0f, %.0f, %.0f)", in_[0], in_[1], in_[2], in_[3], al[0], al[1], al[2], al[3]); }
    /* nothing fits from where it is now: tight, then from where the search began */
    { int ok = 1; f->vx = 187.5f;
      for (int k = 1; k < 5; k++) {
          float q[2][3] = { { EX + 2000.f, EY, 0 }, { EX - 9.f, EY, 0 } }; void *v[3] = { q, q + 2, q + 2 }; g_nBuilt = 0; g_fits = k; ((BuildFn)VT(g_ch)[S_BUILD])(g_ch, v, g_builtOut, 0);
          ok &= g_nBuilt == (k < 3 ? k : 3) && g_builtR == (k == 1 ? 200.f : 100.f) && fabsf(g_builtX - (k < 3 ? EX : EX - 9.f)) < 1e-3f && q[1][0] == EX - 9.f && F32(g_ch, CH_RADIUS) == 100.f;
      } g_fits = 0; CHECK(ok, "no path fits: again with TurnRadius, then from where the search began"); }
    /* the price of a turn on the spot */
    { uint8_t in[0x40] = { 0 }; CostFn C = (CostFn)VT(g_ch)[S_COST]; float h_[2], q_[2], circle = 0.0075f * 628.3f, e90 = 0.0075f * 90.f;
      for (int i = 0; i < 2; i++) { f->vx = i ? 187.5f : 0; F32(in, 8) = 2 * e90; F32(in, 0x14) = 3.14159265f; h_[i] = C(g_ch, in); F32(in, 8) = e90; F32(in, 0x14) = 1.5707963f; q_[i] = C(g_ch, in); }
      F32(g_ch, CH_RADIUS) = 10.f; float small = C(g_ch, in); F32(g_ch, CH_RADIUS) = 100.f; F32(in, 8) = 5.f; F32(in, 0x14) = 0; float none = C(g_ch, in); f->vx = 50.f; F32(in, 8) = 2 * e90; F32(in, 0x14) = 3.14159265f; float mid = C(g_ch, in); f->vx = 0; f->pivot = 0; float off = C(g_ch, in); f->pivot = 4.5f;
      CHECK(fabsf(h_[1] - 0.0075f * 450.f) < 1e-3f && h_[1] < circle && fabsf(q_[1] - 0.5f * h_[1]) < 1e-3f && fabsf(small - 0.0075f * 22.5f) < 1e-3f && none == 5.f, "a half turn on the spot costs as much as an arc of 4.5 radii in flight (%.3f; a full circle %.3f), however small the radius", h_[1], circle);
      CHECK(fabsf(h_[0] - 0.0075f * 300.f) < 1e-3f && fabsf(q_[0] - 0.5f * h_[0]) < 1e-3f && fabsf(mid - 0.0075f * 375.f) < 1e-3f && off == 2 * e90, "from a standstill 3 radii (%.3f), less than the curve to a target behind it; PivotCost 0: the engine's own price", h_[0]); }
    /* a slow one with a wide TurnRadius: in tight arcs. With its own it would fly a loop of 30 m or stop for every turn */
    { f->vx = 0; F32(g_ch, CH_RADIUS) = 180.f; F32(g_ch, CH_FAST) = 0.08f; float rest = R1(0, 300), piv = g_builtPiv; f->vx = 80.f; float full = R1(0, 300), long_ = R1(0, 3000), own = F32(g_ch, CH_RADIUS); F32(g_ch, CH_FAST) = 0.4f; f->vx = 0; float fast = R1(0, 300);
      F32(g_ch, CH_RADIUS) = 40.f; F32(g_ch, CH_FAST) = 0.08f; float small = R1(0, 300); F32(g_ch, CH_RADIUS) = 100.f; F32(g_ch, CH_FAST) = 0.1875f;
      CHECK(fabsf(rest - 44.f) < 0.1f && full >= 43.9f && full <= 64.1f && long_ <= 64.1f && own == 180.f && piv == 4.5f && fast == 180.f && small == 40.f, "80 units/s and TurnRadius 180: arcs of %.0f from rest, %.0f to %.0f in flight, a turn on the spot is as dear as ever (%.1f); a fast one keeps its 180, a small radius stays (%.0f)", rest, full, long_, piv, small); }
    void *v[3] = { NULL, NULL, NULL }; ((BuildFn)VT(g_ch)[S_BUILD])(g_ch, v, NULL, 0); F32(g_ch, CH_FAST) = 0; f->vx = 100.f; float nof = R1(0, 2000); f->vx = 0;
    CHECK(nof == 100.f, "no way points, no speed in the def: nothing goes wrong"); spawn(0, 0);
#undef R1
}
/* a click on several units: each flies to the place it has round the clicked point, and the engine is told when it has been there */
static uint8_t t_brain[0x400], t_group[0x200]; static int n_noPost, t_byHand;
static void fk_noPost(void *b) { n_noPost += b == t_brain; U32(b, 0x39C) &= 0xFFFFF53Fu; }
/* flags; the clicked point; its place; where the path leads as the engine asks for it; where it hangs then. Returns whether the place was taken back; *x, *y: where the path was built to */
static int posted(uint32_t flags, const float *click, const float *place, const float *goal, float x, float y, float *to, const float *later)
{
    spawn(x, y); idle(16, 3); F32(t_group, 0x190) = click[0]; F32(t_group, 0x194) = click[1]; F32(t_brain, 0x130) = place[0]; F32(t_brain, 0x134) = place[1]; U32(t_brain, 0x39C) = flags; n_noPost = 0;
    float p[2][3] = { { goal[0], goal[1], 0 }, { x, y, 0 } }; void *v[3] = { p, p + 2, p + 2 }; ((BuildFn)VT(g_ch)[S_BUILD])(g_ch, v, NULL, 0); to[0] = g_builtTo[0]; to[1] = g_builtTo[1];
    if (p[0][0] != goal[0] || p[0][1] != goal[1]) return -1;
    if (later) { F32(t_brain, 0x130) = later[0]; F32(t_brain, 0x134) = later[1]; }
    for (int i = 0; i < 3; i++) { U32(g_ch, CH_MANUAL) = t_byHand; pass(16); TICK(); } U32(g_ch, CH_MANUAL) = 0; return n_noPost;
}
static void test_place(void)
{
    static const float C[2] = { 1000, 500 }, P[2] = { 1100, 430 }, W[2] = { 700, 500 }, N[2] = { -300, 0 }; float a[2], b[2], c[2], d[2], e[2];
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; spawn(0, 0); uint32_t sb = o_brain, sf = o_follow, sg = o_group, sl = o_leader, sp = o_post, sc = o_click; void (*sn)(void *) = f_noPost;
    o_brain = 0xDC8; o_follow = 0x39C; o_group = 0x100; o_leader = 0xA8; o_post = 0x130; o_click = 0x190; f_noPost = fk_noPost; PTR(t_group, 0xA8) = NULL; PTR(g_ent, 0xDC8) = t_brain; PTR(t_brain, 0x100) = t_group;
    int r1 = posted(0x02000140, C, P, C, P[0] + 2, P[1] - 2, a, NULL), left = U32(t_brain, 0x39C) & 0x40, r2 = posted(0x140, C, P, C, 0, 0, b, NULL);
    CHECK(a[0] == P[0] && a[1] == P[1] && b[0] == P[0] && b[1] == P[1] && r1 == 1 && !left, "sent to the clicked point with others it flies to its own place at once (%.0f, %.0f); there the engine takes that place back, once (%d)", a[0], a[1], r1);
    CHECK(r2 == 0 && f->toPost, "not before it is there"); EX = P[0]; EY = P[1]; f->adopted = 0; idle(16, 2); int still = U32(t_brain, 0x39C) & 0x100; CHECK(n_noPost == 1 && !f->toPost && still, "but then"); idle(16, 200); CHECK(n_noPost == 1 && !(U32(t_brain, 0x39C) & 0x100), "once, and 3 s later the place is done with");
    r1 = posted(0x140, C, P, W, W[0], W[1], a, NULL); r2 = posted(0x40, C, P, P, P[0], P[1], b, NULL); int r3 = posted(0x40, C, P, C, C[0], C[1], c, NULL);
    CHECK(r1 == 0 && a[0] == W[0] && r2 == 1 && b[0] == P[0] && r3 == 0 && c[0] == C[0], "a way point before that, or any other goal, stays what it is; the engine's own order to its place ends the same way (%d, %d, %d)", r1, r2, r3);
    r1 = posted(0x1C0, C, P, C, P[0], P[1], a, NULL); r2 = posted(0xC0, C, P, P, P[0], P[1], b, NULL); r3 = posted(0x140, C, P, C, P[0], P[1], c, N); int r4 = posted(0, C, P, C, C[0], C[1], d, NULL);
    CHECK(r1 == 0 && a[0] == P[0] && r2 == 1, "a change of speed that goes with the place is given first (%d, then %d)", r1, r2);
    CHECK(r3 == 0 && r4 == 0 && d[0] == C[0], "a newer place is left alone, and one that has none flies to the point");
    { float R = f->hRad; int n = 0, m = 0; float g1[4][2] = { { C[0] + 8, C[1] }, { C[0], C[1] - 8 }, { P[0] - R, P[1] - R }, { P[0] + .3f * R, P[1] + 1.1f * R } }, g2[3][2] = { { P[0] + .5f * R, P[1] - .6f * R }, { P[0], P[1] + .8f * R }, { P[0] - .8f * R, P[1] } };
      for (int i = 0; i < 4; i++) { r1 = posted(i < 2 ? 0x140 : 0x40, C, P, g1[i], g1[i][0], g1[i][1], a, NULL); n += r1 != 0 || a[0] != g1[i][0] || a[1] != g1[i][1]; }
      for (int i = 0; i < 3; i++) { r1 = posted(0x40, C, P, g2[i], g2[i][0], g2[i][1], a, NULL); m += r1 == 1 && a[0] == g2[i][0] && a[1] == g2[i][1]; }
      CHECK(!n && m == 3, "a goal 8 units beside the clicked point, or a hull's radius beside its place, is something else (%d of 4 taken for it); one nearer to its place is it (%d of 3)", n, m);
      const float E8[4][2] = { { P[0] + 8, P[1] }, { P[0] - 8, P[1] }, { P[0], P[1] + 8 }, { P[0], P[1] - 8 } }, L1[2] = { P[0], -50 }, L2[2] = { -50, P[1] }; n = 0; for (int i = 0; i < 4; i++) n += posted(0x140, C, P, C, E8[i][0], E8[i][1], a, NULL);
      CHECK(n == 0 && posted(0x140, C, P, C, P[0], P[1], a, L1) == 0 && posted(0x140, C, P, C, P[0], P[1], a, L2) == 0, "still 8 units beside its place: not yet taken back (%d of 4); a newer place on the same line stays, too", n); }
    /* without Shift the click's own order takes the bit 0x40 away again, 0x100 stays */
    { static const float C4[2] = { 1500, 700 }, P4[2] = { 1350, 700 }, C5[2] = { -1500, -700 }, C6[2] = { 9000, 9000 }, P6[2] = { 9000, 6900 }, P7[2] = { 9000, 7100 }; float g[9][2]; uint32_t w[3]; int no = 0;
      no += posted(0x0A001100, C4, P4, C4, P4[0], P4[1], g[0], NULL); int twice = U32(t_brain, 0x39C) == 0x0A001100 && !f->toPost; idle(16, 180); twice &= U32(t_brain, 0x39C) == 0x0A001100; idle(16, 20); w[0] = U32(t_brain, 0x39C); posted(w[0], C4, P4, C4, C4[0], C4[1], g[1], NULL);
      posted(0x0A001100, C4, P4, C4, 0, 0, g[2], NULL); w[1] = U32(t_brain, 0x39C); posted(0x0A001100, C5, P4, C5, 0, 0, g[3], NULL);
      float off[2][2]; uint32_t w4[3]; for (int k = 0; k < 2; k++) { posted(0x0A001100, C4, P4, C4, 0, 0, off[0], NULL); U32(g_ch, CH_ORDER) = 2; idle(16, 200); U32(g_ch, CH_ORDER) = 0; w4[k] = U32(t_brain, 0x39C); if (k) idle(16, 100); idle(16, 100 + 100 * (k == 0)); w4[2] = U32(t_brain, 0x39C); posted(w4[2], C4, P4, C4, 0, 0, off[1], NULL); }       /* the place is still 1350 units away: that order was broken off */
      PTR(t_group, 0xA8) = t_group; posted(0x0A001100, C4, P4, C4, 0, 0, g[4], NULL); posted(0x0A001140, C4, P4, C4, 0, 0, g[5], NULL); PTR(t_group, 0xA8) = NULL;
      posted(0x0A001100, C6, P6, C6, 0, 0, g[6], NULL); posted(0x0A001100, C6, P7, C6, 0, 0, g[7], NULL); posted(0x140, C4, P4, C4, P4[0], P4[1], g[8], NULL); w[2] = U32(t_brain, 0x39C); idle(16, 200); w[2] = w[2] == 0x100 && !U32(t_brain, 0x39C);
      CHECK(g[0][0] == P4[0] && no == 0 && twice && w[0] == 0x0A001000 && g[1][0] == C4[0], "a click without Shift: to its own place just the same (%.0f); that holds for 3 s more, for a second order to the same point; then the bit goes (%x), and sent to that very point alone it goes there (%.0f)", g[0][0], w[0], g[1][0]);
      CHECK(g[2][0] == P4[0] && w[1] == 0x0A001100 && g[3][0] == C5[0] && g[3][1] == C5[1], "broken off on the way the bit stays; the next click, that gives it no place: to the point (%.0f, %.0f), not back to the place of the one before", g[3][0], g[3][1]);
      CHECK(off[0][0] == P4[0] && w4[0] == 0x0A001100 && w4[1] == 0x0A001100 && w4[2] == 0x0A001000 && off[1][0] == C4[0], "it stays while an order runs, however long; 3 s after that it goes (%x), and sent to the clicked point alone it flies there (%.0f), not to its old place", w4[2], off[1][0]);
      CHECK(g[4][0] == C4[0] && g[5][0] == P4[0], "a group with a leader: only one that got a place now goes there (%.0f, %.0f)", g[4][0], g[5][0]);
      CHECK(g[6][1] == C6[1] && g[7][1] == P7[1] && w[2], "a place 2100 units from the click is not from it (%.0f), one 1900 away can be (%.0f); with Shift the same, 0x40 goes at once and 0x100 after 3 s", g[6][1], g[7][1]);
      static const float C8[2] = { 1600, 800 }; float h[4][2]; posted(0x0A001100, C4, P4, C4, 0, 0, h[0], NULL); posted(0x0A001100, C8, P4, C8, 0, 0, h[1], NULL); posted(0x0A001100, C4, P4, C4, 0, 0, h[2], NULL);
      posted(0x0A001100, C4, P4, C4, P4[0], P4[1], h[3], C8); idle(16, 150); w[0] = U32(t_brain, 0x39C); idle(16, 60); w[0] = (w[0] & 0x100) && !(U32(t_brain, 0x39C) & 0x100);
      CHECK(h[0][0] == P4[0] && h[1][0] == C8[0] && h[2][0] == P4[0] && w[0], "the leader has gone and its place is the one of the click before: to the point (%.0f), with that click again to the place (%.0f); a newer place keeps its bit for 3 s, too", h[1][0], h[2][0]); }
    /* the place is noted with its click while both are new */
#define STATE(fl, c0, c1, p0, p1) (F32(t_group, 0x190) = (c0), F32(t_group, 0x194) = (c1), F32(t_brain, 0x130) = (p0), F32(t_brain, 0x134) = (p1), U32(t_brain, 0x39C) = (fl))
#define GOAL(x, y) (q_[0][0] = (x), q_[0][1] = (y), ((BuildFn)VT(g_ch)[S_BUILD])(g_ch, v_, NULL, 0), g_builtTo[0])
    { float q_[2][3] = { { 0 } }, g[8]; void *v_[3] = { q_, q_ + 2, q_ + 2 }; uint32_t w[4]; spawn(0, 0); idle(16, 3); q_[1][0] = EX; q_[1][1] = EY;
      STATE(0x140, 1000, 0, 1100, 50); idle(16, 1); STATE(0x140, 2000, 0, 2100, 50); idle(16, 1); STATE(0x100, 2500, 0, 2100, 50); idle(16, 1); g[0] = GOAL(2500, 0); g[1] = GOAL(2000, 0);
      STATE(0x140, 1000, 0, 1100, 50); idle(16, 1); STATE(0x100, 1000, 300, 1100, 350); idle(16, 1); g[2] = GOAL(1000, 300);
      STATE(0x140, 1000, 0, 1100, 50); idle(16, 1); STATE(0x140, 1050, 100, 1100, 50); idle(16, 1); g[3] = GOAL(1050, 100);
      STATE(0x140, 1000, 0, 1100, 50); idle(16, 1); PTR(t_group, 0xA8) = t_group; STATE(0x100, 2500, 0, 2400, 50); idle(16, 1); PTR(t_group, 0xA8) = NULL; g[4] = GOAL(2500, 0);
      PTR(t_group, 0xA8) = t_group; STATE(0x140, 1600, 0, 1700, 50); idle(16, 1); PTR(t_group, 0xA8) = NULL; g[5] = GOAL(1600, 0);
      CHECK(g[0] == 2500.f && g[1] == 2100.f, "a click that gave it no place, its leader gone: to the point (%.0f); the click before it, waiting: to the place that one gave (%.0f)", g[0], g[1]);
      CHECK(g[4] == 2500.f && g[5] == 1700.f, "two clicks within one tick, the second with men among them: the place is the first one's, so to the point (%.0f); one the leader got now is its own (%.0f)", g[4], g[5]);
      CHECK(g[2] == 1100.f && g[3] == 1100.f, "a new place beside the old one, and the same place from another click: there (%.0f, %.0f)", g[2], g[3]);
      for (int k = 0; k < 4; k++) { posted(k ? 0x100 : 0x140, C, P, C, P[0], P[1], a, NULL); idle(16, 120); if (k == 1) F32(t_brain, 0x130) += 300.f; if (k == 2) F32(t_brain, 0x134) += 300.f; if (k == 3) U32(t_brain, 0x39C) = 0x140; idle(16, 100); w[k] = U32(t_brain, 0x39C); }
      CHECK(w[0] == 0 && w[1] == 0x100 && w[2] == 0x100 && w[3] == 0x140, "3 s after it was there its bit goes (%x), not yet that of a newer place (%x, %x), and not one given anew (%x)", w[0], w[1], w[2], w[3]);
      posted(0x100, C, P, C, P[0], P[1], a, NULL); idle(16, 200); uint32_t gone = U32(t_brain, 0x39C); U32(t_brain, 0x39C) = 0x100; idle(16, 100); w[0] = U32(t_brain, 0x39C); g[6] = GOAL(C[0], C[1]); idle(16, 200);
      CHECK(!gone && w[0] == 0x100 && g[6] == P[0] && !U32(t_brain, 0x39C), "given the very same place again later: it is a new one, for 3 s (to %.0f)", g[6]); }
    t_byHand = 1; r1 = posted(0x140, C, P, C, P[0], P[1], a, NULL); t_byHand = 0;
    { static const float C2[2] = { 3900, 2000 }, P2[2] = { 4300, 2200 }, C3[2] = { 50, 3950 }, P3[2] = { -120, 4111 }; f_bound = fk_rect; r2 = posted(0x140, C2, P2, C2, 3999, 2199, d, NULL); r3 = posted(0x140, C3, P3, C3, 1, 3999, e, NULL); f_bound = NULL; }
    { static const struct { float c[2], p[2], g[2]; uint32_t w; float to[2]; int back; } E[] = {
          { { 4300, 2000 }, { 4250, 2150 }, { 3999, 2000 }, 0x140, { 4000, 2150 }, 1 }, { { 4300, -90 }, { 4350, -140 }, { 3999, 0 }, 0x140, { 4000, 0 }, 1 },      /* the click itself, over one side and over a corner */
          { { 9999, 9999 }, { 4250, 2150 }, { 3999, 2150 }, 0x40, { 3999, 2150 }, 1 }, { { 9999, 9999 }, { -140, 4100 }, { 0, 3999 }, 0x40, { 0, 3999 }, 1 },      /* the engine's order to the place */
          { { 4300, 2000 }, { 4250, 2150 }, { 3999, 2008 }, 0x140, { 3999, 2008 }, 0 }, { { 3900, 2000 }, { 3850, 2150 }, { 3999, 2000 }, 0x140, { 3999, 2000 }, 0 },      /* another point of the same edge; the edge, but the click lies inside */
          { { 9999, 9999 }, { 4250, 2150 }, { 3999, 2260 }, 0x40, { 3999, 2260 }, 0 }, { { 9999, 9999 }, { 3800, 2150 }, { 3999, 2150 }, 0x40, { 3999, 2150 }, 0 } }; int bad = 0; char what[90] = ""; f_bound = fk_rect;
      for (int k = 0; k < 8; k++) { float o[2]; int n = posted(E[k].w, E[k].c, E[k].p, E[k].g, E[k].to[0] < 3999.f ? E[k].to[0] : 3999.f, E[k].to[1] < 3999.f ? E[k].to[1] : 3999.f, o, NULL); if (fabsf(o[0] - E[k].to[0]) > 1.01f || fabsf(o[1] - E[k].to[1]) > 1.01f || n != E[k].back) { bad++; sprintf(what, "; case %d: to (%.1f, %.1f), taken back %d", k, o[0], o[1], n); } }
      f_bound = NULL; CHECK(!bad, "a click outside the player's area, its goal pulled in to the edge: still that click, or that place; another point of the edge or a click inside is not%s", what); }
    CHECK(d[0] > 3999.f && d[0] <= 4000.f && d[1] == 2200.f && e[0] >= 0 && e[0] < 1.f && e[1] > 3999.f && e[1] <= 4000.f && r2 == 1 && r3 == 1, "a place over the edge of the map: up to the edge (%.1f, %.1f and %.1f, %.1f), and that is as good", d[0], d[1], e[0], e[1]);
    { int was = posted(0x140, C, P, C, 0, 0, b, NULL); f->railOn = 1; f->rx = P[0] - 300.f; f->ry = P[1]; ((RailFn)VT(g_ch)[S_RAIL])(g_ch, NULL, 1); int early = n_noPost; f->rx = P[0]; ((RailFn)VT(g_ch)[S_RAIL])(g_ch, NULL, 1); off_rail(f);
      CHECK(!was && !early && n_noPost == 1 && !f->toPost, "the order ends there: taken back in that moment, not in the next tick; broken off on the way: not"); }
    { static uint8_t lead[0x1000]; static const float X[5] = { 100, 290, 299, 301, 600 }; int let = 0; PTR(t_group, 0xA8) = lead; F32(lead, ENT_POS) = F32(lead, ENT_POS + 4) = 0; F32(lead, ENT_POS + 8) = -900.f;
      for (int k = 0; k < 5; k++) { spawn(X[k], 0); idle(16, 3); U32(t_brain, 0x39C) = 0x1200; idle(16, 3); let = 10 * let + (U32(t_brain, 0x39C) == 0x1000); if (!(U32(t_brain, 0x39C) & 0x1000)) let = -9; }
      PTR(t_group, 0xA8) = NULL; CHECK(let == 11100, "it follows a leader who is 1000 units lower: 299 units beside that one it is near enough, at 301 not (%05d)", let); }
    f_noPost = NULL; r4 = posted(0x140, C, P, C, C[0], C[1], b, NULL); f->slide = 0; f_noPost = fk_noPost; r2 = posted(0x140, C, P, C, P[0], P[1], c, NULL); settings_default(f);
    CHECK(r1 == 0 && r4 == 0 && b[0] == C[0] && r2 == 0 && c[0] == C[0], "flown by hand it is not asked (%d); not found in the exe, or SlideTime 0: the engine's own way (%d to %.0f, %d to %.0f)", r1, r4, b[0], r2, c[0]);
    PTR(g_ent, 0xDC8) = NULL; f->toPost = 0; o_brain = sb; o_follow = sf; o_group = sg; o_leader = sl; o_post = sp; o_click = sc; f_noPost = sn; spawn(0, 0);
}
/* the lean turns about the middle of the hull */
static void test_lean(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; f->bankMax = 28 * DEG; f->pitchMax = 15 * DEG; float a = 0, off = 0, most = 0, way = 0, step = 0, lx = 0, ly = 0, c[3];
    t_hull[0] = 67.f; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 113.f; spawn(0, 0); idle(16, 3);
    CHECK(fabsf(f->leanH - 90.f) < 0.01f && f->leanK == 1.f && EX == 0 && EY == 0, "a hull from 67 to 113 over its origin leans about a point %.0f over it", f->leanH);
    U32(g_ch, CH_ORDER) = 2;
    for (int i = 0; i < 400; i++) {
        if (i > 100) a += 50.f * DEG * .016f;
        upright_at(lean_h(f), g_ent, &F32(g_ent, ENT_MAT + 0x18), c); lx = c[0]; ly = c[1]; float d[2] = { cosf(a), sinf(a) }, p[2] = { EX + d[0] * 3.f, EY + d[1] * 3.f }; pass(16); TICK(); ((MoveFn)VT(g_ch)[S_MOVE])(g_ch, p, d, 3.f);
        upright_at(lean_h(f), g_ent, &F32(g_ent, ENT_MAT + 0x18), c); float o = hypotf(EX - c[0], EY - c[1]), s = hypotf(c[0] - lx, c[1] - ly), e = hypotf(f->px - c[0], f->py - c[1]) + fabsf(f->h - c[2]); if (o > most) most = o; if (s > step) step = s; if (e > off) off = e; way += s;
    }
    CHECK(most > 35.f && step < 3.3f && off < 0.02f && fabsf(way - 400 * 3.f) < 60.f, "in a turn banked %.0f deg the origin swings out %.0f units, the middle of the hull goes on in even steps (%.2f at most for 3.00; %.3f off its own books)", f->bank / DEG, most, step, off);
    U32(g_ch, CH_ORDER) = 0;
    float q[12], pc[3] = { f->px, f->py, 0 }, dd[3] = { cosf(a), sinf(a), 0 }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, pc, dd);
    CHECK(hypotf(q[9] - EX, q[10] - EY) < 0.05f && fabsf(q[11] - EZ) < 0.05f, "asked for the pose at its own spot: the one it has (%.2f off)", hypotf(q[9] - EX, q[10] - EY));
    /* the engine turns it on the spot while it leans (an attack out of its gun's arc): its origin is what the turn step hands over, every quant */
    { spot_of(f, g_ent, c); float sx = c[0], sy = c[1], b0 = f->bank, a1 = a, r = 0; f->vx = f->vy = 0; off_rail(f);
      for (int i = 0; i < 150; i++) { a1 += 90.f * DEG * .016f; float own[3] = { EX, EY, 0 }, d[3] = { cosf(a1), sinf(a1), 0 }; pass(16); TICK(); F32(g_ch, CH_DIR) = d[0]; F32(g_ch, CH_DIR + 4) = d[1]; own[0] = EX; own[1] = EY; ((FitFn)VT(g_ch)[S_FIT])(g_ch, &F32(g_ent, ENT_MAT), own, d); spot_of(f, g_ent, c); float o = hypotf(c[0] - sx, c[1] - sy); if (o > r) r = o; }
      CHECK(fabsf(b0) > 20 * DEG && r < 0.5f, "turned on the spot by the engine while it leans %.0f deg: stays where it is (%.2f units off at most)", b0 / DEG, r); a = a1; }
    { spawn(0, 0); idle(16, 200); float a1 = 0; for (int i = 0; i < 60; i++) { a1 += 90.f * DEG * .016f; float own[3] = { EX, EY, 0 }, d[3] = { cosf(a1), sinf(a1), 0 }; pass(16); TICK(); F32(g_ch, CH_DIR) = d[0]; F32(g_ch, CH_DIR + 4) = d[1]; ((FitFn)VT(g_ch)[S_FIT])(g_ch, &F32(g_ent, ENT_MAT), own, d); } float w = f->yawRate; int level = f->bank == 0 && f->pitch == 0; idle(16, 300);
      CHECK(w > 60.f * DEG && level && f->yawRate == 0 && f->speed == 0 && f->accel == 0 && f->gain == 0, "turned on the spot out of the rest, exactly level all along: at rest again nothing is left of its %.0f deg/s, the next order starts with a nose that stands (%.2f)", w / DEG, f->yawRate / DEG); }
    /* by hand: about the origin, and back */
    upright_at(lean_h(f), g_ent, &F32(g_ent, ENT_MAT + 0x18), c); float ox = EX, oy = EY, oz = EZ; U32(g_ch, CH_MANUAL) = 1; float jump = 0, wasx = EX, wasy = EY; f->vx = f->vy = 0;
    for (int i = 0; i < 60; i++) { pass(16); TICK(); float j = hypotf(EX - wasx, EY - wasy); if (j > jump) jump = j; wasx = EX; wasy = EY; }
    CHECK(f->leanK == 0.f && lean_h(f) == 0.f && jump < 4.f, "taken over by hand: from now on it leans about its origin, no jump (%.2f units in one tick at most)", jump); (void)ox; (void)oy; (void)oz;
    U32(g_ch, CH_MANUAL) = 0; idle(16, 100); CHECK(f->leanK == 1.f && F32(g_ent, ENT_MAT + 0x20) > 0.9999f, "handed back: about the hull again, level at rest");
    /* shot down while banked: the shift is gone when it is down */
    for (int i = 0; i < 200; i++) { a += 50.f * DEG * .016f; fly(16, 188.f, cosf(a), sinf(a)); }
    float b0 = f->bank; f->fallT = 1.7f; o_tags = 0x1D0; g_okTags = 1; tag("exploded"); jump = 0; upright_at(lean_h(f), g_ent, &F32(g_ent, ENT_MAT + 0x18), c); lx = c[0]; ly = c[1]; for (int i = 0; i < 200 && !f->landed; i++) { idle(16, 1); upright_at(lean_h(f), g_ent, &F32(g_ent, ENT_MAT + 0x18), c); float j = hypotf(c[0] - lx, c[1] - ly); if (j > jump) jump = j; lx = c[0]; ly = c[1]; }
    CHECK(b0 > 20 * DEG && f->landed && jump < 3.5f && lean_h(f) == 0.f, "shot down banked %.0f deg: no jump on the way down (%.2f units in 16 ms at most)", b0 / DEG, jump);
    tag(NULL); g_okTags = 0; t_hull[1] = 0; settings_default(f); f->leanH = 0; spawn(0, 0);
    /* the roll starts softly and ends without going past */
    float x = 0, v = 0, first = 0, top = 0; for (int i = 0; i < 100; i++) { float x0 = x; ease(&x, &v, 1.f, 0.3f, .016f); if (!i) first = x; if (x > top) top = x; if (i == 18) CHECK(fabsf(x - 0.63f) < 0.04f, "TiltTime 0.3: %.0f %% of the lean after 0.3 s", x * 100); (void)x0; }
    CHECK(first < 0.01f && top <= 1.0001f && x > 0.999f, "starts softly (%.1f %% in the first tick), never past the end", first * 100);
}
/* a step the engine refuses: MoveTo puts the origin back to where it was */
static void fk_wall(void *ch, const float *p, const float *d, float dist)       /* refuses what leads into ground more than 20 units over the unit's feet */
{
    t_block = t_terrain(p[0] + 25.f * d[0], p[1] + 25.f * d[1]) > EZ + 20.f; fk_moveto(ch, p, d, dist); t_block = 0;
}
static float terr_ridge(float x, float y) { (void)y; return x >= 400.f && x < 402.f ? 60.f : 0; }
static float t_ba; static float terr_bank(float x, float y) { return x * cosf(t_ba) + y * sinf(t_ba) > 30.f ? 300.f : 100.f; }
static void test_refused(void)
{
    Flyer *f = g_f; float a = 0, c[3], e[3], worst = 0, high = 0; int n = 0;
    settings_default(f); f->force = 0; t_terrain = terr_flat; f->bankMax = 28 * DEG; t_hull[0] = 67.f; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 113.f; spawn(0, 0); idle(16, 3); U32(g_ch, CH_ORDER) = 2;
    for (int i = 0; i < 300; i++) {                             /* in a banked turn, every 40th step refused */
        a += 50.f * DEG * .016f; float d[2] = { cosf(a), sinf(a) }, p[2] = { EX + d[0] * 3.f, EY + d[1] * 3.f }; pass(16); TICK(); spot_of(f, g_ent, c);
        t_block = i % 40 == 39; ((MoveFn)VT(g_ch)[S_MOVE])(g_ch, p, d, 3.f); spot_of(f, g_ent, e);
        if (t_block) { float j = hypotf(e[0] - c[0], e[1] - c[1]); if (j > worst) worst = j; if (f->bank > high) high = f->bank; n++; }
        t_block = 0;
    }
    CHECK(n == 7 && high > 20 * DEG && worst < 0.05f, "a step refused while it banks %.0f deg: the hull stays where it is (moved %.2f units at most)", high / DEG, worst);
    U32(g_ch, CH_ORDER) = 0; settings_default(f); f->alt = 20.f; f->look = 0; f->clear = -1; t_terrain = terr_cliff; void *mv = fk_vt[1 + S_MOVE]; (void)mv;
    MoveFn was = f->o_move; f->o_move = fk_wall; spawn(0, 0); float t = 0, stood = 0;
    for (; t < 30.f && EX < 1300.f; t += .016f) { float x = EX; fly(16, 174.f, 1, 0); if (EX - x < 0.1f) stood += .016f; }
    f->o_move = was; CHECK(EX >= 1300.f && t < 12.f && f->nStop, "a flyer that does not look ahead, before a sheer wall 10 m high: the engine refuses %u steps, it goes up and over (%.1f s in all, %.1f of them standing)", f->nStop, t, stood);
    /* a ridge so narrow that no sample round the hull finds it: it rises for as long as it is held */
    settings_default(f); f->alt = 20.f; f->look = 0; f->clear = -1; t_terrain = terr_ridge; f->nStop = 0; f->o_move = fk_wall; spawn(0, 0); t = 0; f->stopZ = 300.f; float zt = 0;
    for (; t < 40.f && EX < 600.f; t += .016f) { fly(16, 50.f, 1, 0); zt = fmaxf(zt, EZ); }
    f->o_move = was; CHECK(EX >= 600.f && f->nStop && t < 20.f && zt < 120.f, "held by a ridge 60 high and 10 cm wide that it did not see: %u steps refused, it rises until it is over it (%.1f s in all, %.0f high at most)", f->nStop, t, zt);
    /* spawned at the foot of a sheer bank 200 high that its turning circle reaches: over it, on whichever side it is */
    settings_default(f); t_terrain = terr_bank; float least = 1e9f; for (int i = 0; i < 16; i++) { t_ba = i * 0.3926991f; spawn(0, 0); idle(16, 700); least = fminf(least, EZ + f->hLow - 300.f); }
    CHECK(least > 20.f && least < 40.f, "hanging 30 units beside a bank 200 high, 16 sides: its underside is %.0f units over the bank at least", least);
    t_hull[1] = 0; settings_default(f); t_terrain = terr_flat; f->nStop = 0; spawn(0, 0);
}
/* wide ones: the wing tip stays off what is under it */
static float low_corner(void) { const float *m = &F32(g_ent, ENT_MAT); return EZ + g_f->hLow * m[8] - g_f->hLen * fabsf(m[2]) - g_f->hWid * fabsf(m[5]); }
static void test_wide(void)
{
    Flyer *f = g_f; t_collect = NULL; t_terrain = terr_flat; t_nBox = 0; t_hull[0] = 20.f; t_hull[1] = 60.f; t_hull[2] = 100.f; t_hull[3] = 90.f;
    for (int k = 0; k < 2; k++) {                               /* in a bend; speeding up and braking */
        t_hull[1] = k ? 90.f : 60.f; float a = 0, v = 0, least = 1e9f, most = 0; settings_default(f); f->alt = 20.f; f->bankMax = k ? 0 : 28.f * DEG; f->pitchMax = k ? 35.f * DEG : 0; spawn(0, 0); idle(16, 60);
        for (int i = 0; i < 700; i++) { if (k) v = clampf(v + (i / 100 % 2 ? -150.f : 150.f) * .016f, 0, 188.f); else { a += 60.f * DEG * .016f; v = 188.f; } fly(16, v, cosf(a), sinf(a)); least = fminf(least, low_corner() - 100.f); most = fmaxf(most, fabsf(k ? f->pitch : f->bank)); }
        CHECK(least > 0.f && least < 12.f && most > 14.f * DEG, "a hull 200 wide and %.0f long, 40 over flat ground, %s: leans up to %.0f deg, its lowest corner %.1f over the ground at least", 2 * t_hull[1], k ? "speeding up and braking" : "in a bend", most / DEG, least);
    }
    /* only what is under the hull counts: a tall house far ahead does not hold a lean back, a roof under it does */
    settings_default(f); t_collect = box_collect; t_walk = 0; t_nBox = 0; thing(1000.f, 0, 100.f, 400.f, 420.f); t_hull[0] = 67.f; t_hull[1] = 20.f; t_hull[2] = 26.f; t_hull[3] = 114.f; spawn(0, 0); idle(16, 60);
    { float v = 80.f, lean = 0, far_ = 0; for (int i = 0; i < 1000 && !f->nTop; i++) fly(16, v, 1, 0); idle(1, 1); far_ = 900.f - EX; float was = fabsf(f->pitch);
      for (; v < 188.f; v += 150.f * .016f) { fly(16, v, 1, 0); if (f->nTop) lean = fmaxf(lean, fabsf(f->pitch)); }
      CHECK(far_ > 150.f && was < 1.f * DEG && lean > 5.f * DEG, "speeding up towards a tall house %.0f units away that it has seen: it leans %.1f deg all the same", far_, lean / DEG); }
    t_nBox = 0; thing(0, 0, 2000.f, 2000.f, 300.f); t_hull[0] = 20.f; t_hull[1] = 60.f; t_hull[2] = 100.f; t_hull[3] = 90.f; settings_default(f); f->alt = 20.f; f->clear = 15.f; f->bankMax = 28.f * DEG; f->pitchMax = 0; spawn(0, 0); idle(16, 400);
    { float a = 0, least = 1e9f, most = 0; for (int i = 0; i < 700; i++) { a += 60.f * DEG * .016f; fly(16, 188.f, cosf(a), sinf(a)); least = fminf(least, low_corner() - 300.f); most = fmaxf(most, fabsf(f->bank)); }
      CHECK(least > 0.f && most > 4.f * DEG, "the same over a wide flat roof: leans up to %.0f deg, its lowest corner %.1f over the roof at least", most / DEG, least); }
    /* over a roof 500 long, the bend begun at any point of it: what is under the hull counts, not what comes after it */
    { float least = 1e9f, most = 0; int at = 0; for (int k = 0; k < 30; k++) {
        t_nBox = 0; thing(1750.f, 0, 250.f, 4000.f, 300.f); settings_default(f); f->alt = 20.f; f->clear = 15.f; f->bankMax = 28.f * DEG; f->pitchMax = 0; spawn(0, 0); idle(16, 60); float a = 0;
        for (int i = 0; i < 1500 && EX < 2100.f && EX > -100.f; i++) { if (EX > 1400.f + 20.f * k) a += 60.f * DEG * .016f; fly(16, 188.f, cosf(a), sinf(a)); if (EX < 1500.f || EX > 2000.f) continue;
            float l = low_corner() - 300.f; if (l < least) { least = l; at = k; } most = fmaxf(most, fabsf(f->bank)); } }
      CHECK(least > 0.f && most > 15.f * DEG, "into a bend at 30 points over a roof: leans up to %.0f deg, its lowest corner %.1f over the roof at least (point %d)", most / DEG, least, at); }
    t_collect = NULL; t_nBox = 0;
    settings_default(f); t_hull[0] = 0; t_hull[1] = 0; t_hull[2] = 0; t_hull[3] = 0; spawn(0, 0);
}
/* the record says what is really under the hull, how deep it is in something, and how a wreck lies */
/* ---- up, down and sideways by hand -------------------------------------------------- */
static uint32_t t_kSeen; static int t_thrown; static void see_keys(void *ch) { t_kSeen = U32(ch, CH_KEYS); if (t_thrown) U32(ch, CH_MANUAL) = U32(ch, CH_KEYS) = 0; if (t_hand.speed != 0) hand_step(ch); }
/* one quant with the keys k held; speed: the engine's own, with W; with S below 0 */
static void t_key(uint32_t ms, uint32_t k, float speed)
{
    pass(ms); U32(g_ch, CH_MANUAL) = 1; U32(g_ch, CH_KEYS) = k; t_hand.speed = speed; t_inTick = see_keys; if (speed == 0) F32(g_ch, CH_SPEED) = 0; TICK(); t_inTick = NULL;
}
static void hold_key(uint32_t ms, uint32_t k, float speed, float s) { for (float t = 0; t < s; t += ms * .001f) t_key(ms, k, speed); }
static void t_bound_y(void *ch, float *pos, const float *was) { (void)ch; (void)was; if (pos[1] > 200.f) pos[1] = 200.f; }
/* the edge of the map as the engine has it (0x855A40): a spot that is out, and further out than the one before, becomes the one before */
static void t_edge(void *ch, float *pos, const float *was) { (void)ch; float o = pos[1] - 200.f; if (o > 0 && o > was[1] - 200.f) { pos[0] = was[0]; pos[1] = was[1]; } }
/* the same on any of its four sides, 200 units off */
static const float t_out4[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } }; static const float *t_out;
static void t_edge4(void *ch, float *pos, const float *was) { (void)ch; float o = pos[0] * t_out[0] + pos[1] * t_out[1] - 200.f; if (o > 0 && o > was[0] * t_out[0] + was[1] * t_out[1] - 200.f) { pos[0] = was[0]; pos[1] = was[1]; } }
/* a key goes down or up through its slot, between two ticks: which = 0 W .. 4 up, 5 down */
static void t_cmd(int which, int down) { uint8_t c[0x20] = { 0 }; c[8] = (uint8_t)(8 + which); U32(c, 0x18) = (uint32_t)down << 17; ((KeyFn)VT(g_ch)[S_KEY])(g_ch, c); }
static void test_keys(void)
{
    static const uint32_t Q[3] = { 5, 16, 50 }; Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; t_collect = box_collect; t_nBox = 0; t_silent = 0; F32(g_ch, CH_FAST) = 0.1875f; F32(g_ch, CH_BRAKE) = 130e-6f; U32(g_ch, CH_KEYS) = 0; t_hand.dx = 1; t_hand.dy = 0;
    float hull[4]; memcpy(hull, t_hull, 16); t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f;
    { uint8_t m = 0, m0 = 0; ((KeysFn)VT(g_ch)[S_KEYS])(g_ch, &m); f->liftV = 0; ((KeysFn)VT(g_ch)[S_KEYS])(g_ch, &m0); f->liftV = -1.f;
      CHECK(m == 0x3F && m0 == 0x0F, "a player's machine passes on W, S, A, D and the keys for up and down (%02X); with LiftSpeed 0 only the four (%02X)", m, m0); }
    {   /* up and down in the open: even speed, a soft stop, no overshoot, the same whatever the tick length */
        float v[2][3], stop[2][3], over = 0, jerk = 0, end[2][3], late = 0;
        for (int d = 0; d < 2; d++) for (int q = 0; q < 3; q++) {
            spawn(0, 0); idle(Q[q], 20); if (d) { hold_key(Q[q], K_UP, 0, 4.f); hold_key(Q[q], 0, 0, 3.f); }
            float s = d ? -1.f : 1.f, z0 = EZ, vz = f->vz; uint32_t k = d ? K_DOWN : K_UP;
            for (float t = 0; t < 1.5f; t += Q[q] * .001f) { t_key(Q[q], k, 0); float a = fabsf(f->vz - vz) / (Q[q] * .001f); if (a > jerk) jerk = a; vz = f->vz; if (t > .25f && s * (EZ - z0) < 5.f) late = 1; }
            float z1 = EZ, best = EZ; v[d][q] = f->vz;
            for (float t = 0; t < 4.f; t += Q[q] * .001f) { t_key(Q[q], 0, 0); float a = fabsf(f->vz - vz) / (Q[q] * .001f); if (a > jerk) jerk = a; vz = f->vz; if (s * (EZ - best) > 0) best = EZ; }
            stop[d][q] = s * (EZ - z1); end[d][q] = EZ; if (s * (best - EZ) > over) over = s * (best - EZ);
            if (!flyer_settled(f)) late = 2;
        }
        CHECK(!late && fabsf(v[0][0] - 80.f) < 2.f && fabsf(v[0][1] - 80.f) < 2.f && fabsf(v[0][2] - 80.f) < 2.f && fabsf(v[1][0] + 80.f) < 2.f && fabsf(v[1][1] + 80.f) < 2.f && fabsf(v[1][2] + 80.f) < 2.f && over < 0.5f && jerk < 450.f,
              "Q held: up at %.0f / %.0f / %.0f units/s, Left Alt: %.0f / %.0f / %.0f (5 / 16 / 50 ms a tick); let go it stops %.0f / %.0f / %.0f and %.0f / %.0f / %.0f units on, goes back by %.2f at most and hangs still; it gains %.0f units/s^2 at most",
              v[0][0], v[0][1], v[0][2], v[1][0], v[1][1], v[1][2], stop[0][0], stop[0][1], stop[0][2], stop[1][0], stop[1][1], stop[1][2], over, jerk);
        CHECK(fabsf(end[0][0] - end[0][2]) < 6.f && fabsf(end[1][0] - end[1][2]) < 6.f, "1.5 s of it end at %.0f / %.0f / %.0f and, from the highest, at %.0f / %.0f / %.0f", end[0][0], end[0][1], end[0][2], end[1][0], end[1][1], end[1][2]);
    }
    {   /* a tap; then the limits */
        spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, .1f); hold_key(16, 0, 0, 2.f); float tap = EZ - 160.f, hi = 0, lo = 1e9f;
        for (int i = 0; i < 400; i++) { t_key(16, K_UP, 0); if (EZ > hi) hi = EZ; } float up = EZ, r1 = f->raise;
        for (int i = 0; i < 600; i++) { t_key(16, K_DOWN, 0); if (EZ < lo) lo = EZ; } float down = EZ, r0 = f->raise;
        CHECK(tap > 4.f && tap < 20.f && hi < 360.01f && fabsf(up - 360.f) < 0.5f && fabsf(r1 - 200.f) < 0.05f && lo > 99.99f && fabsf(down - 100.f) < 0.5f && fabsf(r0 + 60.f) < 0.05f, "a tap of 0.1 s: %.0f units up. Held on: no higher than 10 m over its Altitude (%.1f), no lower than with its origin on the ground, the hull 3.4 m over it (%.1f)", tap, hi, lo);
        float v0 = 0, jerk = 0, z = EZ, vz = f->vz; for (int i = 0; i < 100; i++) { t_key(16, K_UP, 0); v0 = (EZ - z) / .016f; float a = fabsf(v0 - vz) / .016f; if (a > jerk) jerk = a; vz = v0; z = EZ; }
        CHECK(jerk < 450.f && EZ > 150.f, "up again from down there: softly (%.0f units/s^2 at most)", jerk);
        f->minAlt = 30.f; f->maxAlt = 100.f; spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 4.f); up = EZ; hold_key(16, K_DOWN, 0, 4.f); down = EZ; settings_default(f);
        CHECK(fabsf(up - 200.f) < 0.5f && fabsf(down - 130.f) < 0.5f, "MinAltitude 30 and MaxAltitude 100: between %.0f and %.0f over the ground", down - 100.f, up - 100.f);
        f->hLow = 5.f; f->under = 5.f; spawn(0, 0); idle(16, 20); hold_key(16, K_DOWN, 0, 4.f); down = EZ - 100.f + f->hLow; settings_default(f); spawn(0, 0);
        CHECK(fabsf(down - 20.f) < 0.5f, "a hull that hangs 5 units over its origin: down to %.1f units of air under it", down);
    }
    {   /* W and up: the same, and it goes on following the ground that much higher; the order after that takes it back */
        spawn(0, 0); idle(16, 20); hold_key(16, 1 | K_UP, 188.f, 1.f); float v = f->vz; hold_key(16, 1, 188.f, 2.f); float r = f->raise, z = EZ; t_terrain = terr_step; float least = 1e9f; int kick = 0; EX = -400.f; spawn(-400.f, 0); idle(16, 20); hold_key(16, K_UP, 0, 1.f); hold_key(16, 0, 0, 1.f); float r2 = f->raise;
        while (EX < 2600.f) { t_key(16, 1, 188.f); float c = EZ - terr_step(EX, 0); if (c < least) least = c; if (f->vz > f->climb + 1.f) kick = 1; }
        float far_ = EZ - 220.f; hold_key(16, 0, 0, 5.f); int still = flyer_settled(f); U32(g_ch, CH_KEYS) = 0; U32(g_ch, CH_MANUAL) = 0; U32(g_ch, CH_ORDER) = 2; pass(16); TICK(); U32(g_ch, CH_ORDER) = 0; float gone = f->raise, fast = 0, last = EZ; for (int i = 0; i < 900; i++) { pass(16); TICK(); if (last - EZ > fast) fast = last - EZ; last = EZ; }
        t_terrain = terr_flat;
        CHECK(fabsf(v - 80.f) < 3.f && fabsf(z - 160.f - r) < 1.f && r > 60.f && !kick && still && least > 24.f + r2 - 1.f && fabsf(far_ - 60.f - r2) < 6.f && gone == 0 && fabsf(EZ - 280.f) < 1.f && fast < 1.7f,
              "under way as well (%.0f units/s); taken %.0f higher it flies over a 6 m step that much higher (%.0f over the ground at least, %.0f far behind it), without a kick; its next order brings it back to its own height (%.0f), %.0f units/s down at most", v, r2, least, far_, EZ - 220.f, fast / .016f);
    }
    {   /* low, and then an order: up again, softly */
        spawn(0, 0); idle(16, 20); hold_key(16, K_DOWN, 0, 4.f); float z0 = EZ, jerk = 0, vz = 0, z = EZ; U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0; U32(g_ch, CH_ORDER) = 2; pass(16); TICK(); U32(g_ch, CH_ORDER) = 0;
        for (int i = 0; i < 300; i++) { float v = (EZ - z) / .016f, a = fabsf(v - vz) / .016f; if (i > 1 && a > jerk) jerk = a; vz = v; z = EZ; pass(16); TICK(); }
        CHECK(fabsf(z0 - 100.f) < 0.5f && fabsf(EZ - 160.f) < 0.5f && jerk < 500.f, "taken down to %.0f, then an order: up to %.0f again, softly (%.0f units/s^2 at most)", z0, EZ, jerk);
    }
    {   /* over a house it hangs higher than the ground asks for: the keys answer at once there, and off it goes to what the player gave it */
        t_nBox = 0; thing(0, 0, 100, 100, 330); spawn(0, 0); idle(16, 400); float z0 = EZ; hold_key(16, K_UP, 0, .5f); float soon = EZ - z0; hold_key(16, K_UP, 0, .7f); hold_key(16, 0, 0, 3.f); float up = EZ, r = f->raise; hold_key(16, K_DOWN, 0, 5.f); float down = EZ, r0 = f->raise; hold_key(16, 0, 0, 3.f); int still = flyer_settled(f); float at = EZ;
        t_nBox = 0; idle(16, 700); float open_ = EZ;
        CHECK(z0 > 280.f && soon > 15.f && up > z0 + 60.f && r > 150.f && r <= 200.f && fabsf(down - z0) < 1.f && still && fabsf(at - z0) < 1.f && fabsf(open_ - 160.f - r0) < 1.f,
              "over a house (%.0f): up at once (%.0f units in half a second, to %.0f), down no nearer to the roof than by itself (%.0f). The house falls: it hangs where the player had it (%.0f over the ground)", z0, soon, up, down, open_ - 100.f);
    }
    {   /* sideways: the engine does not get to see A and D, the heading stays, a soft start and stop */
        float v[2][3], acc = 0, on[3]; int seen = 0, kept = 1, still = 1, turned_ = 0;
        for (int d = 0; d < 2; d++) for (int q = 0; q < 3; q++) {
            uint32_t k = K_FAST | (d ? K_LEFT : K_RIGHT); float s = d ? -1.f : 1.f, was = 0; spawn(0, 0); idle(Q[q], 20);
            for (float t = 0; t < 1.5f; t += Q[q] * .001f) { t_key(Q[q], k, 0); seen |= t_kSeen & (K_LEFT | K_RIGHT); kept &= U32(g_ch, CH_KEYS) == k; float a = fabsf(f->vy - was) / (Q[q] * .001f); if (a > acc) acc = a; was = f->vy; if (F32(g_ch, CH_DIR) != 1.f || f->yaw != 0) turned_ = 1; }
            v[d][q] = f->vy; float y = EY; hold_key(Q[q], 0, 0, 3.f); on[q] = s * (EY - y); still &= flyer_settled(f) && fabsf(EX) < 0.01f;
        }
        CHECK(!seen && kept && !turned_ && still && fabsf(v[0][0] - 112.5f) < 2.f && fabsf(v[0][1] - 112.5f) < 2.f && fabsf(v[0][2] - 112.5f) < 2.f && fabsf(v[1][0] + 112.5f) < 2.f && fabsf(v[1][1] + 112.5f) < 2.f && fabsf(v[1][2] + 112.5f) < 2.f && acc < 700.f,
              "Shift + D: to its right at %.0f / %.0f / %.0f units/s, Shift + A: %.0f / %.0f / %.0f, its nose stays; the engine sees no turn key; let go it glides %.0f / %.0f / %.0f units on and hangs still", v[0][0], v[0][1], v[0][2], v[1][0], v[1][1], v[1][2], on[0], on[1], on[2]);
        spawn(0, 0); idle(16, 20); t_key(16, K_LEFT, 0); int plain = t_kSeen == K_LEFT && f->side == 0; f->strafe = 0; t_key(16, K_FAST | K_LEFT, 0); int off = t_kSeen == (K_FAST | K_LEFT) && f->side == 0; f->strafe = -1.f;
        CHECK(plain && off, "A without Shift, or with StrafeSpeed 0: the engine turns it as ever");
    }
    {   /* W and sideways: never faster than with W and Shift alone; nor from a standstill, where the engine's own speed is small still */
        float most = 0, lat = 0, slow = 1e9f; for (int q = 0; q < 3; q++) { spawn(0, 0); idle(Q[q], 20); float u = 0; for (float t = 0; t < 4.f; t += Q[q] * .001f) { u = fminf(208.3f, u + 62.f * Q[q] * .001f); t_key(Q[q], 1 | K_FAST | K_RIGHT, u); float s = hypotf(f->vx, f->vy); if (s > most) most = s; if (t > .8f && f->vy < slow) slow = f->vy; } lat = f->vy; }
        CHECK(most < 208.6f && lat > 70.f && slow > 50.f, "W + Shift + D: slantwise, %.0f units/s at most (208 with W and Shift alone), %.0f of them sideways at full speed, %.0f at least on the way there", most, lat, slow);
    }
    {   /* it may not: no fuel, crew gone; stunned; falling */
        FlagFn may = f_mayDrive; int stays = 1; for (int k = 0; k < 2; k++) { spawn(0, 0); idle(16, 20); if (k) U32(g_ch, CH_FLAGS) |= 1; else f_mayDrive = fk_no; hold_key(16, K_UP | K_FAST | K_LEFT, 0, 1.f); stays &= fabsf(EZ - 160.f) < 0.01f && EY == 0 && f->raise == 0; f_mayDrive = may; U32(g_ch, CH_FLAGS) &= ~1u; }
        CHECK(stays, "without fuel or with a stunned crew the keys do nothing");
        spawn(0, 0); idle(16, 20); hold_key(16, K_UP | K_FAST | K_RIGHT, 0, 1.f); float vy = f->vy, z0 = EZ; o_tags = 0x1D0; g_okTags = 1; tag("exploded"); int n = 0; while (!f->landed && n < 600) { t_key(16, K_UP | K_FAST | K_LEFT, 0); n++; } float y1 = EY; int lies = f->landed && fabsf(EZ - 100.f) < 0.5f; for (int i = 0; i < 60; i++) t_key(16, K_UP | K_FAST | K_LEFT, 0);
        CHECK(vy > 100.f && z0 > 200.f && lies && EY == y1 && EZ < 101.f, "shot down while it goes up and sideways: down after %.1f s, %.0f units on, and it stays there with the keys held", n * .016f, y1); tag(NULL); g_okTags = 0; U32(g_ch, CH_KEYS) = 0; idle(16, 3);
    }
    {   /* the engine does not let go of the sprint key when a player leaves it, and what a script does in the tick counts */
        spawn(0, 0); hold_key(16, K_FAST | K_LEFT, 0, .5f); U32(g_ch, CH_MANUAL) = 0; U32(g_ch, CH_KEYS) = K_FAST; idle(16, 1); int gone = U32(g_ch, CH_KEYS) == 0; idle(16, 200);
        CHECK(gone && f->side == 0 && flyer_settled(f), "a player leaves it with Shift held: the key is let go for him, it comes to rest");
        spawn(0, 0); hold_key(16, K_FAST | K_LEFT, 0, .5f); t_thrown = 1; t_key(16, K_FAST | K_LEFT, 0); t_thrown = 0; CHECK(!(U32(g_ch, CH_KEYS) & K_LEFT), "thrown out of it in the middle of its tick: no key comes back"); U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
    }
    {   /* sideways out of an order: it does not go to where that would have ended */
        spawn(0, 0); idle(16, 20); f->railOn = 1; f->rx = 300.f; f->ry = 0; f->rV = 0; f->vx = 150.f; float x = EX; hold_key(16, K_FAST | K_RIGHT, 0, 2.f); CHECK(!f->railOn && EX - x < 60.f && EY > 150.f, "taken over in flight and pushed sideways at once: %.0f units on, %.0f to the side", EX - x, EY); f->railOn = f->noseOn = 0;
    }
    {   /* against the border */
        float low = 1e9f, far_ = 1e9f; for (int late = 0; late < 40; late++) {      /* a house 15 m high 45 units beside its hull, at any moment since its last look */
            t_nBox = 0; thing(0, 23.f + 45.f + 60.f, 60, 60, 400); spawn(0, 0); idle(16, 60 + late); for (int n = 0; n < 700; n++) { t_key(16, K_FAST | K_RIGHT, 0); if (air() < low) low = air(); } if (EY < far_) far_ = EY; U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
        }
        t_nBox = 0; CHECK(low > 0 && far_ > 250.f, "sideways over a house 15 m high, 45 units beside it: %.0f units of air, %.0f units on in 11 s", low, far_);
        BoundFn keep = f_bound; f_bound = t_bound_y; float out = -1e9f; for (int q = 0; q < 3; q++) { spawn(0, 0); idle(Q[q], 20); hold_key(Q[q], K_FAST | K_RIGHT, 0, 4.f); if (EY > out) out = EY; hold_key(Q[q], 0, 0, 2.f); if (EY > out) out = EY; }
        f_bound = keep; CHECK(out <= 200.01f && out > 150.f, "sideways against the border of the map, 200 units off: to %.1f, not beyond", out);
    }
    /* ---- S: backwards ---- */
    {   /* the key: {disableBackward} is for its orders. The flag is back at once, BackKey 0 turns the key off */
        int ok = 1; uint32_t had = U32(g_ch, CH_FLAGS); spawn(0, 0);
        for (int k = 0; k < 4; k++) {
            uint32_t fl = (had & ~0x80u) | (k & 1 ? 0x80u : 0), s = k < 2 ? K_BACK : 0; f->backKey = k < 2 ? 1.f : 0; U32(g_ch, CH_KEYS) = 0; U32(g_ch, CH_FLAGS) = fl;
            t_cmd(1, 1); ok &= U32(g_ch, CH_KEYS) == s && U32(g_ch, CH_FLAGS) == fl; t_cmd(2, 1); ok &= U32(g_ch, CH_KEYS) == (s | K_LEFT) && U32(g_ch, CH_FLAGS) == fl; t_cmd(1, 0); t_cmd(2, 0); ok &= U32(g_ch, CH_KEYS) == 0 && U32(g_ch, CH_FLAGS) == fl;
        }
        f->backKey = 1.f; U32(g_ch, CH_FLAGS) = had; CHECK(ok, "S reaches the engine with {disableBackward} and without, and that flag is as before right after; with BackKey 0 it never does");
    }
    {   /* backwards in the open: straight, its nose stays, it leans back for it and hangs level again */
        float v[3], nod = 0, end = 0, off = 0; for (int q = 0; q < 3; q++) {
            spawn(0, 0); idle(Q[q], 20); float u = 0, w = Q[q] * .001f; for (float t = 0; t < 5.f; t += w) { u = fminf(89.f, u + 90.f * w); t_key(Q[q], K_BACK, -u); nod = fminf(nod, f->pitch); off = fmaxf(off, fabsf(EY) + fabsf(f->yaw) + fabsf(EZ - 160.f)); } v[q] = -f->vx; end = fmaxf(end, fabsf(f->pitch));
            hold_key(Q[q], 0, 0, 4.f); if (!flyer_settled(f)) end = 9.f;
        }
        CHECK(fabsf(v[0] - 89.f) < .5f && fabsf(v[2] - 89.f) < .5f && nod < -4.f * DEG && end < .3f * DEG && off < .5f, "S held: backwards at %.0f / %.0f / %.0f units/s, its nose, line and height stay (%.2f); it leans back by %.1f deg on the way there, then hangs level", v[0], v[1], v[2], off, -nod / DEG);
    }
    {   /* what is behind it: a house 15 m high 45 units behind its hull, at any moment since its last look; two houses with room for the hull between them */
        float low = 1e9f, far_ = 0; for (int late = 0; late < 40; late++) {
            t_nBox = 0; thing(-(26.f + 45.f + 60.f), 0, 60, 60, 400); spawn(0, 0); idle(16, 60 + late); float u = 0; for (int n = 0; n < 700; n++) { u = fminf(89.f, u + 1.5f); t_key(16, K_BACK, -u); if (air() < low) low = air(); } far_ = fminf(far_, EX); U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
        }
        float up[2]; for (int b = 0; b < 2; b++) { t_nBox = 0; thing(b ? -500.f : 500.f, 105, 60, 60, 400); thing(b ? -500.f : 500.f, -105, 60, 60, 400); spawn(0, 0); idle(16, 60); up[b] = 0; for (int n = 0; n < 700; n++) { t_key(16, b ? K_BACK : 1, b ? -89.f : 89.f); up[b] = fmaxf(up[b], EZ); } } t_nBox = 0;
        CHECK(low > 0 && far_ < -250.f && up[0] < 161.f && up[1] < 161.f, "backwards over a house 15 m high, 45 units behind it: %.0f units of air, %.0f units on in 11 s. Between two houses 90 units apart it stays as low as forwards (%.0f, %.0f)", low, -far_, up[1], up[0]);
    }
    {   /* right at a wall 15 m high, in front of it, behind it, beside it: up along it without a pause, and over. Slower than 10 units/s it has no course, and its nose says nothing about where the keys send it */
        float drop = 0, low = 1e9f, t[3][4]; static const float G_[4] = { 2, 5, 10, 25 };
        for (int w = 0; w < 3; w++) for (int g = 0; g < 4; g++) {
            float hi = 0, a = 1e9f; t_nBox = 0; if (w < 2) thing((w ? -1 : 1) * (23.f + G_[g] + 20.f), 0, 20, 400, 400); else thing(0, 26.f + G_[g] + 20.f, 400, 20, 400);
            spawn(0, 0); idle(16, 60); t[w][g] = 99.f;
            for (int n = 0; n < 900; n++) {
                float s = fminf(89.f, 1.5f * n + 1.5f); t_key(16, w == 0 ? 1 : w == 1 ? K_BACK : K_FAST | K_RIGHT, w == 0 ? s : w == 1 ? -s : 0); a = fminf(a, air());
                if (hi < 333.f) drop = fmaxf(drop, hi - EZ); hi = fmaxf(hi, EZ); if (t[w][g] > 98.f && (w == 0 ? EX : w == 1 ? -EX : EY) > 60.f + G_[g]) t[w][g] = n * .016f;
            }
            if (a < low) low = a;
            if (getenv("WALL")) printf("   wall %d gap %.0f: over it after %.2f s, %.1f of air, drop %.1f\n", w, G_[g], t[w][g], a, drop);
        }
        t_nBox = 0; U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
        CHECK(low > 0 && drop < .5f, "right at a wall 15 m high, 2 to 25 units from it, with W, with S, sideways: over it after %.1f, %.1f, %.1f s, %.0f units of air, going up it never comes down by more than %.1f", t[0][0], t[1][0], t[2][0], low, drop);
    }
    {   /* against the edge of the map, and away from it */
        BoundFn keep = f_bound; f_bound = t_edge4; t_out = t_out4[2]; float out = 0, at = 1e9f, lean = 0, away = 1e9f;
        for (int q = 0; q < 3; q++) { spawn(0, 0); idle(Q[q], 20); hold_key(Q[q], K_BACK, -89.f, 5.f); out = fmaxf(out, -EX); at = fminf(at, -EX); lean = fmaxf(lean, fabsf(f->pitch)); hold_key(Q[q], K_BACK, -89.f, 1.f); out = fmaxf(out, -EX); hold_key(Q[q], 1, 89.f, 1.f); away = fminf(away, 200.f + EX); }
        f_bound = keep; CHECK(out <= 200.01f && at > 190.f && lean < 1.f * DEG && away > 50.f, "backwards against the edge, 200 units off: to %.1f, hangs there upright (%.1f deg), with W off again (%.0f units in a second)", out, lean / DEG, away);
    }
    {   /* the engine turns the steering round as long as S is held and the pause of its gear is over: the turn it is in goes on */
        float w[9]; int i = 0; spawn(0, 0); idle(16, 20); F32(g_ch, CH_TURN) = .5f; U32(g_ch, CH_GEART) = 0;
#define TURN() w[i++] = F32(g_ch, CH_TURN)
        t_key(16, 1 | K_RIGHT, 100.f); TURN(); F32(g_ch, CH_SPEED) = .1f; U32(g_ch, CH_WAY) = 1; t_key(16, K_BACK | K_RIGHT, 60.f); TURN();       /* it still flies on: the engine brakes and starts its pause */
        F32(g_ch, CH_SPEED) = 0; U32(g_ch, CH_GEART) = sim_now() + 500; t_key(16, K_BACK | K_RIGHT, 0); TURN(); int ok = U32(g_ch, CH_GEART) <= sim_now();     /* at rest: no pause */ for (int k = 0; k < 6; k++) t_key(16, K_BACK | K_RIGHT, 0); TURN(); t_key(16, K_BACK | K_RIGHT, -20.f); TURN();
        t_key(16, 0, -20.f); TURN(); t_key(16, 1 | K_BACK, -20.f); TURN(); t_key(16, 1 | K_BACK, 20.f); TURN(); U32(g_ch, CH_GEART) = sim_now() + 500; F32(g_ch, CH_SPEED) = -.05f; t_key(16, K_BACK | K_RIGHT, -20.f); ok &= U32(g_ch, CH_GEART) <= sim_now();    /* the pause a short W has left */
        U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0; idle(16, 1); TURN();
#undef TURN
        F32(g_ch, CH_TURN) = 0; static const int neg[9] = { 0, 0, 1, 1, 1, 0, 0, 0, 0 }; for (int k = 0; k < 9; k++) ok &= w[k] == (neg[k] ? -.5f : .5f);
        CHECK(ok, "the turn it is in changes its sign with the engine's steering, once each time: %.1f %.1f %.1f %.1f %.1f | let go %.1f | W and S %.1f %.1f | left %.1f", w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]);
    }
    {   /* an order's last step comes between two ticks. Taken over right after it, and the engine makes no step in that tick: it flies on by itself, or it stood still for one */
        float least = 1e9f; for (int q = 0; q < 3; q++) { spawn(0, 0); idle(Q[q], 20); hold_key(Q[q], 1, 100.f, 2.f); t_hand.speed = 100.f; hand_step(g_ch); float x = EX; t_key(Q[q], 0, 0); least = fminf(least, (EX - x) / (Q[q] * .001f)); U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0; }
        CHECK(least > 60.f, "taken over right after an order's step, and no step of the engine: it goes on at %.0f of its 100 units/s in that tick", least);
    }
    {   /* where the others expect it: on in the bend it flies backwards */
        spawn(0, 0); idle(16, 20); float a = 0, p[2] = { 0, 0 }; for (int i = 0; i < 250; i++) { a += .8f * .016f; t_hand.dx = cosf(a); t_hand.dy = sinf(a); t_key(16, K_BACK | K_LEFT, -89.f); if (i == 187) memcpy(p, f->soon[4], 8); }
        float e = hypotf(EX - p[0], EY - p[1]), far_ = 0, u = 0; t_hand.dx = 1; t_hand.dy = 0; U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
        /* getting going backwards they do not expect the speed it has forwards */
        spawn(0, 0); idle(16, 20); for (int i = 0; i < 160; i++) { u = fminf(89.f, u + 2.f); t_key(16, K_BACK, -u); if (i == 35) { far_ = -f->soon[N_SOON - 1][0]; p[0] = EX; } if (i == 35 + (int)((N_SOON - 1) * SOON_DT / .016f)) p[1] = -EX; } far_ -= p[1];
        CHECK(e < 12.f && fabsf(far_) < 25.f, "flown backwards in a bend: a second later it is %.0f units from where the others expect it; while it gets going backwards they expect it %.0f units too far", e, far_); U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
    }
    /* ---- what the review of 0.8.0 found ---- */
    {   /* a tap in a steady climb, where the hull hangs behind its level: it counts like in the open. The same for up, flown low */
        float got[3][2]; t_terrain = terr_up; t_len = 1500.f;
        for (int k = 0; k < 3; k++) for (int u = 0; u < 2; u++) {
            t_up = 0.15f * k; spawn(-900.f, 0); idle(16, 20); if (u) { hold_key(16, K_DOWN, 0, 2.f); hold_key(16, 0, 0, 1.f); } float r = f->raise;
            while (EX < 500.f) t_key(16, 1, 188.f);
            hold_key(16, 1 | (u ? K_UP : K_DOWN), 188.f, .1f); while (EX < 2600.f) t_key(16, 1, 188.f);
            got[k][u] = f->raise - r;
        }
        int fine = 1; for (int k = 0; k < 3; k++) fine &= got[k][0] < -4.f && got[k][0] > -22.f && got[k][1] > 4.f && got[k][1] < 22.f; t_terrain = terr_flat;
        CHECK(fine, "a tap of 0.1 s in full flight, over level ground / up 15%% / up 30%%: Left Alt takes it %.0f / %.0f / %.0f, Q from low down %.0f / %.0f / %.0f", got[0][0], got[1][0], got[2][0], got[0][1], got[1][1], got[2][1]);
    }
    {   /* a key held for a single tick */
        float up[3], back = 0; for (int q = 0; q < 3; q++) { spawn(0, 0); idle(Q[q], 20); float z = EZ, most = z; t_key(Q[q], K_UP, 0); for (float t = 0; t < 3.f; t += Q[q] * .001f) { t_key(Q[q], 0, 0); if (EZ > most) most = EZ; } up[q] = EZ - z; back = fmaxf(back, most - EZ); }
        CHECK(up[0] > 0.3f && up[1] > 1.5f && up[2] > 5.f && back < 0.05f, "Q for one tick of 5 / 16 / 50 ms: it stays %.1f / %.1f / %.1f higher and does not come back (%.2f)", up[0], up[1], up[2], back);
    }
    {   /* pushed against the edge of the map: with W it flies on along it, without it hangs there, upright */
        BoundFn keep = f_bound; f_bound = t_edge; float v = 1e9f, out = -1e9f, lean = 0, x;
        for (int q = 0; q < 3; q++) {
            spawn(0, 0); idle(Q[q], 20); float u = 0; for (float t = 0; t < 7.f; t += Q[q] * .001f) { u = fminf(208.3f, u + 62.f * Q[q] * .001f); t_key(Q[q], 1 | K_FAST | K_RIGHT, u); out = fmaxf(out, EY); }
            x = EX; hold_key(Q[q], 1 | K_FAST | K_RIGHT, 208.3f, 2.f); v = fminf(v, .5f * (EX - x)); out = fmaxf(out, EY); lean = fmaxf(lean, fabsf(f->bank));
            spawn(0, 0); idle(Q[q], 20); hold_key(Q[q], K_FAST | K_RIGHT, 0, 6.f); out = fmaxf(out, EY); lean = fmaxf(lean, fabsf(f->bank)); if (EY < 190.f || hypotf(f->vx, f->vy) > 5.f) v = 0;
        }
        f_bound = keep; CHECK(v > 200.f && out <= 200.01f && lean < 1.f * DEG, "W + Shift + D against the edge of the map: on along it at %.0f units/s; Shift + D alone: hangs there; both upright (%.1f deg), %.1f at most (the edge: 200)", v, lean / DEG, out);
    }
    {   /* on each side of the map, its nose at a slant to the edge. Shift + D pushes it against that, 45 degrees off: it slides on along it. With W, its nose 10 degrees away from the edge: along it as well, without leaning to and fro */
        BoundFn keep = f_bound; f_bound = t_edge4; float least = 1e9f, most = 0, slow = 1e9f, lean = 0, out = 0, off = 0;
        for (int q = 0; q < 3; q++) for (int i = 0; i < 4; i++) for (int w = 0; w < 2; w++) {
            t_out = t_out4[i]; float a = atan2f(t_out[1], t_out[0]) - (w ? 100.f : 135.f) * DEG, u = 0, x, y; spawn(0, 0); idle(Q[q], 20); pass(Q[q]); U32(g_ch, CH_MANUAL) = 1; U32(g_ch, CH_KEYS) = 0; t_spotDir = a; t_inTick = spot_key; TICK(); t_inTick = NULL; t_hand.dx = cosf(a); t_hand.dy = sinf(a);
#define PUSH(s) for (float t = 0; t < s; t += Q[q] * .001f) { if (w) u = fminf(208.3f, u + 62.f * Q[q] * .001f); t_key(Q[q], K_FAST | K_RIGHT | w, u); out = fmaxf(out, EX * t_out[0] + EY * t_out[1]); }
            PUSH(7.f); x = EX; y = EY; PUSH(2.f); float v = .5f * hypotf(EX - x, EY - y); lean = fmaxf(lean, fabsf(f->bank)); off = fmaxf(off, 200.f - EX * t_out[0] - EY * t_out[1]);
#undef PUSH
            if (w) slow = fminf(slow, v); else { least = fminf(least, v); most = fmaxf(most, v); }
        }
        f_bound = keep; t_hand.dx = 1; t_hand.dy = 0;
        CHECK(least > 77.f && most < 82.f && slow > 200.f && lean < 2.f * DEG && out <= 200.01f && off < 3.f, "slantwise against the edge, on all four sides of the map: slides along it at %.0f to %.0f units/s, with W %.0f; leans %.1f deg at most, %.1f units off it at most", least, most, slow, lean / DEG, off);
    }
    {   /* turned away right before the edge: the hull slides on, against it, and flies on along it */
        BoundFn keep = f_bound; f_bound = t_edge; float slow = 1e9f, out = 0, far_ = 0;
        for (int q = 0; q < 3; q++) { spawn(0, -200.f); idle(Q[q], 20); for (float u = 0; EY < 190.f; ) { u = fminf(188.f, u + 62.f * Q[q] * .001f); fly(Q[q], u, .5f, .8660254f); } for (float t = 0; t < 1.5f; t += Q[q] * .001f) { fly(Q[q], 188.f, 1, 0); slow = fminf(slow, f->vx); out = fmaxf(out, EY); } far_ = fmaxf(far_, 200.f - EY); fly(Q[q], -1, 1, 0); U32(g_ch, CH_MANUAL) = 0; }
        f_bound = keep; CHECK(slow > 85.f && out <= 200.01f && far_ < 8.f, "turned along the edge at the last moment it slides up to it (%.0f units off at most) and flies on: %.0f units/s at least, %.1f at most (the edge: 200)", far_, slow, out);
    }
    {   /* a StrafeSpeed over its top speed, then W on top */
        spawn(0, 0); idle(16, 20); f->strafe = 300.f; hold_key(16, K_FAST | K_RIGHT, 0, 4.f); float a = hypotf(f->vx, f->vy), last = a, most = 0, u = 0, brk = f->brk * .016f;
        for (int i = 0; i < 400; i++) { u = fminf(208.3f, u + 1.f); t_key(16, 1 | K_FAST | K_RIGHT, u); float b = hypotf(f->vx, f->vy); most = fmaxf(most, last - b); last = b; } f->strafe = -1.f;
        CHECK(a > 295.f && last < 208.6f && most < brk + 0.1f, "StrafeSpeed 300: %.0f units/s; W as well: down to %.0f, by %.1f in a tick at most (its brakes: %.1f)", a, last, most, brk);
    }
    {   /* the key tapped fast: no faster than held, up and down */
        float held[2], taps = 0, v = 0; static const int ON[4] = { 90, 100, 200, 60 }, OFF[4] = { 16, 50, 50, 60 }; f->maxAlt = 2000.f;
        for (int k = 0; k < 2; k++) for (int i = -1; i < 4; i++) for (int q = 0; q < 2; q++) {
            spawn(0, 0); idle(16, 20); if (k) { hold_key(16, K_UP, 0, 14.f); hold_key(16, 0, 0, 4.f); } float z = EZ, last = z; uint32_t key = k ? K_DOWN : K_UP; int ms = q ? 16 : 5;
            for (int t = 0; t < 3000; t += ms) { t_key((uint32_t)ms, i < 0 || t % (ON[i] + OFF[i]) < ON[i] ? key : 0, 0); if (i >= 0) v = fmaxf(v, fabsf(EZ - last) * 1000.f / ms); last = EZ; }
            if (i < 0) held[k] = fabsf(EZ - z); else taps = fmaxf(taps, fabsf(EZ - z) / held[k]);
        }
        f->maxAlt = -1.f; CHECK(held[0] > 220.f && held[1] > 220.f && taps < 1.f && v < 81.f, "Q and Left Alt tapped fast for 3 s: %.2f of the way of a key held (%.0f, %.0f units), %.0f units/s at most", taps, held[0], held[1], v);
    }
    {   /* a tap on the way to a house 200 high: only what it has climbed for that so far counts, not all it is going to */
        float r[3]; static const float OFFS[3] = { 480.f, 380.f, 280.f };
        for (int k = 0; k < 3; k++) { t_nBox = 0; spawn(-1200.f, 0); idle(16, 20); thing(60.f, 0, 60, 60, 300.f); while (EX < -OFFS[k]) t_key(16, 1, 188.f); hold_key(16, 1 | K_UP, 188.f, .1f); r[k] = f->raise; } t_nBox = 0;
        CHECK(r[0] > 10.f && r[0] < 33.f && r[1] < 65.f && r[2] < 95.f, "a tap of Q %.0f / %.0f / %.0f units before a house 10 m high: %.0f / %.0f / %.0f units higher from then on", OFFS[0], OFFS[1], OFFS[2], r[0], r[1], r[2]);
    }
    {   /* an order has taken its height back, it is on its way down; taken over again it holds the height it has, and Q and Left Alt go on from there. Long down there: nothing of it is left */
        float lo = 1e9f, hi = -1e9f, dn = 0, dl = -1e9f, none = 0, dip = 0, late = 0;
        for (int q = 0; q < 3; q++) for (int w = 0; w < 4; w++) for (int k = 0; k < 4; k++) {
            static const float AFTER[4] = { .1f, .5f, 1.f, 2.f }, LONG[4] = { .1f, 1.f, .1f, .1f }; spawn(0, 0); idle(Q[q], 20); hold_key(Q[q], K_UP, 0, 3.f); hold_key(Q[q], 0, 0, 2.f); U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
            U32(g_ch, CH_ORDER) = 2; pass(Q[q]); TICK(); U32(g_ch, CH_ORDER) = 0; idle(Q[q], (int)(AFTER[w] * 1000 / Q[q]));
            if (k == 3 && w == 3) { idle(Q[q], (int)(12000 / Q[q])); hold_key(Q[q], 0, 0, 6.f); late = fmaxf(late, fabsf(EZ - 160.f)); continue; }
            float z = EZ, least; if (k < 3) hold_key(Q[q], k == 2 ? K_DOWN : K_UP, 0, LONG[k]); if (k < 3) z = EZ; least = EZ; for (float t = 0; t < 8.f; t += Q[q] * .001f) { t_key(Q[q], 0, 0); least = fminf(least, EZ); } if (k > 1) dip = fmaxf(dip, EZ - least); z = EZ - z;
            if (k == 3) none = fminf(none, z); else if (k == 2) { dn = fminf(dn, z); dl = fmaxf(dl, z); } else { lo = fminf(lo, z); hi = fmaxf(hi, z); }
        }
        CHECK(lo > -36.f && hi < 36.f && dn > -60.f && dl < 1.f && none > -40.f && dip < 1.f && late < 1.f, "an order, 0.1 to 2 s later taken over again, 200 up and on its way down: it brakes and hangs, %.0f lower at most, and does not come back (%.1f). Let go of Q it ends %.0f to %.0f above that, of Left Alt %.0f to %.0f; 14 s later nothing is left of it (%.1f)", none, dip, lo, hi, dl, dn, late);
    }
    {   /* thrown 50 units up while Q is held (an explosion, a script), or loaded that high: on from there */
        spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 1.f); EZ += 50.f; float z0 = EZ; adopt(f, g_ch, g_ent, 0, 0, sim_now()); t_key(16, K_UP, 0); hold_key(16, 0, 0, 8.f); float z = EZ - z0; U32(g_ch, CH_MANUAL) = 0;
        spawn(0, 0); idle(16, 20); EZ += 150.f; adopt(f, g_ch, g_ent, 0, 0, sim_now()); idle(16, 30); float z1 = EZ; hold_key(16, K_UP, 0, .1f); hold_key(16, 0, 0, 8.f); float z2 = EZ - z1; U32(g_ch, CH_MANUAL) = 0;
        spawn(0, 0); idle(16, 20); EZ += 150.f; adopt(f, g_ch, g_ent, 0, 0, sim_now()); idle(16, 30); hold_key(16, 1, 100.f, 25.f); float z3 = EZ; U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
        spawn(0, 0); idle(16, 20); EZ -= 45.f; adopt(f, g_ch, g_ent, 0, 0, sim_now()); t_key(16, 0, 0); hold_key(16, K_UP, 0, .1f); hold_key(16, 0, 0, 8.f); float z4 = EZ; U32(g_ch, CH_MANUAL) = 0;
        CHECK(z > -1.f && z < 12.f && z1 < 309.f && z2 > -15.f && z2 < 30.f && fabsf(z3 - 160.f) < 1.f && z4 > 160.f && z4 < 185.f, "thrown about with Q held: on from there (%.1f above it); loaded high up, on its way down, a tap of Q: it stays there (%.1f); without one it goes back to its own height (%.1f), and up to it from below (%.1f)", z, z2, z3, z4);
    }
    {   /* the same with other ground under it: carried up a hill while Q is held; hit when he holds no key; an order 14 s ago and now over a hole; the ground comes up under it, the last resort has to help while Q is held */
        float z[4]; t_terrain = terr_level; t_level = 100.f;
        spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 1.f); t_level = 500.f; EZ = 560.f; adopt(f, g_ch, g_ent, 0, 0, sim_now()); t_key(16, K_UP, 0); hold_key(16, 0, 0, 8.f); z[0] = EZ - 560.f; U32(g_ch, CH_MANUAL) = 0;
        t_level = 100.f; spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 1.f); hold_key(16, 0, 0, 4.f); EZ += 50.f; float z0 = EZ; adopt(f, g_ch, g_ent, 0, 0, sim_now()); hold_key(16, 0, 0, 8.f); z[1] = EZ - z0; U32(g_ch, CH_MANUAL) = 0;
        spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 3.f); hold_key(16, 0, 0, 2.f); U32(g_ch, CH_MANUAL) = 0; U32(g_ch, CH_ORDER) = 2; pass(16); TICK(); U32(g_ch, CH_ORDER) = 0; idle(16, 900); t_level = -300.f; idle(16, 40); hold_key(16, 0, 0, 25.f); z[2] = EZ + 240.f; U32(g_ch, CH_MANUAL) = 0;
        t_level = 100.f; spawn(0, 0); idle(16, 20); t_level = 200.f; hold_key(16, K_UP, 0, .3f); hold_key(16, 0, 0, 8.f); z[3] = EZ - 260.f; U32(g_ch, CH_MANUAL) = 0; t_terrain = terr_flat;
        CHECK(z[0] > -1.f && z[0] < 20.f && fabsf(z[1]) < 12.f && fabsf(z[2]) < 2.f && z[3] > 5.f && z[3] < 60.f, "carried 400 up a hill with Q held: %.1f higher there; hit without a key held: stays where that left it (%.1f); 14 s after an order over a hole: down to its own height (%.1f); 0.3 s of Q while the ground rises 100 under it: %.1f higher", z[0], z[1], z[2], z[3]);
    }
    {   /* flown on another machine, with W. An order took its height back here; the pilot's machine never saw that one, his is up there still. Or it saw it a moment earlier, his hangs lower */
        float z[2], step = 0;
        for (int k = 0; k < 2; k++) {
            U32(g_ch, CH_KEYS) = 0; spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 3.f); hold_key(16, 0, 0, 2.f); U32(g_ch, CH_MANUAL) = 0; idle(16, 5); float m[12], d[3] = { 1, 0, 0 }, his = EZ - 80.f * k; U32(g_ch, CH_ORDER) = 2; pass(16); TICK(); U32(g_ch, CH_ORDER) = 0; idle(16, 30); float last = EZ;
            for (int i = 0; i < 200; i++) { float to[3] = { EX, EY, his }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, m, to, d); memcpy(&F32(g_ent, ENT_MAT), m, 48); t_key(16, 1, 100.f); step = fmaxf(step, fabsf(EZ - last)); last = EZ; }
            z[k] = EZ - his; U32(g_ch, CH_MANUAL) = 0;
        }
        CHECK(fabsf(z[0]) < 1.f && fabsf(z[1]) < 1.f && step < 3.f, "flown on a machine that never saw the order which took its height back here: this one goes up there again (%.1f apart); one that hangs 80 lower: down to it (%.1f); %.1f a tick at most", z[0], z[1], step);
    }
    {   /* pressed and let go inside one packet: no tick sees it. On the other machines it flies by the keys from then on, not by the pilot's height, and goes to that softly */
        U32(g_ch, CH_KEYS) = 0; spawn(0, 0); f->keyed = 0; idle(16, 20); U32(g_ch, CH_MANUAL) = 1; t_cmd(0, 1); t_cmd(0, 0); int w = f->keyed; t_cmd(4, 1); int down = U32(g_ch, CH_KEYS) == K_UP; t_cmd(4, 0); int q = f->keyed, none = U32(g_ch, CH_KEYS) == 0; float step = 0, last = EZ, m[12], d[3] = { 1, 0, 0 };
        for (int i = 0; i < 400; i++) { float to[3] = { EX, EY, 190.f }; ((FitFn)VT(g_ch)[S_FIT])(g_ch, m, to, d); memcpy(&F32(g_ent, ENT_MAT), m, 48); t_key(16, 0, 0); step = fmaxf(step, fabsf(EZ - last)); last = EZ; }
        float z = EZ; U32(g_ch, CH_MANUAL) = 0; idle(16, 1); int stays = f->keyed; U32(g_ch, CH_ORDER) = 2; pass(16); TICK(); U32(g_ch, CH_ORDER) = 0; int gone = !f->keyed && f->raise == 0; idle(16, 300);
        CHECK(!w && down && q && none && fabsf(z - 190.f) < 0.5f && step < 1.5f && stays && gone, "Q pressed and let go between two ticks, the pilot's hangs 30 higher: it goes there (%.0f), by %.1f a tick at most; its next order ends that", z - 160.f, step);
    }
    {   /* a client's, held at the server's height, which is not the one its player gave it (this machine missed an order): he takes it over again and touches no key */
        f_client = fk_isClient; spawn(0, 0); idle(50, 40); hold_key(50, K_UP, 0, 1.f); hold_key(50, 0, 0, 2.f); float r = f->raise, most = 0; U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0;
        for (int i = 0; i < 100; i++) { pass(50); float e = 0.3f * (160.f - EZ); EZ += e < -15.f ? -15.f : e; TICK(); } int was = f->held; float z = EZ; for (int i = 0; i < 100; i++) { t_key(50, 0, 0); most = fmaxf(most, fabsf(EZ - z)); }
        CHECK(r > 50.f && was && fabsf(z - 160.f) < 1.f && most < 1.f, "a client's, %.0f higher by its player's keys, but the server has it at its own height: he takes it over again, it stays there (%.1f)", r, most); U32(g_ch, CH_MANUAL) = 0; f_client = NULL;
    }
    {   /* a client's wreck: the server's lies already and the message comes late (over 20 units off: it is put there); then its own is down and the last message is still of the fall */
        f_client = fk_isClient; o_rec = 0xA90; spawn(0, 0); idle(16, 20); hold_key(16, K_UP, 0, 4.f); hold_key(16, 0, 0, 1.f); U32(g_ch, CH_MANUAL) = U32(g_ch, CH_KEYS) = 0; f->fallT = 1.f; o_tags = 0x1D0; g_okTags = 1; tag("exploded"); float z0 = EZ, most = 0, least = 1e9f, last = z0; int n = 0;
        while (!f->landed && n < 300) { pass(16); if (EZ > 140.f && n > 20) EZ -= 30.f; TICK(); if (n > 1) { most = fmaxf(most, last - EZ); if (n > 5) least = fminf(least, last - EZ); } last = EZ; n++; }
        float lies = EZ; *(g_ent + 0xA90) = 1; F32(g_ent, 0xA94) = EX; F32(g_ent, 0xA98) = EY; F32(g_ent, 0xA9C) = -80.f; memset(g_ent + 0xAA0, 0, 24); F32(g_ent, 0xAA8) = -0.5f; pass(16); EZ -= 60.f; TICK(); float a = EZ; F32(g_ent, 0xAA8) = 0; pass(16); EZ -= 2.f; TICK(); float b = EZ;
        CHECK(z0 > 355.f && n * .016f > 0.95f && n * .016f < 1.05f && most < 8.8f && least > 0.5f && fabsf(lies - 100.f) < 0.1f && a == lies && b == lies - 2.f, "a client's shot down 200 higher up, pulled after the server's all the way: down in %.2f s, evenly (%.1f to %.1f a tick); it lies, the last message is of the fall still: it stays on the ground (%.0f), then where the server's lies", n * .016f, least, most, a);
        /* on a slope the last message draws it on, over the ground and into it: it lies on the ground wherever it is */
        t_terrain = terr_up; t_up = 0.5f; t_len = 4000.f; float off = 0; F32(g_ent, 0xAA8) = -0.5f; for (int i = 0; i < 20; i++) { pass(16); EX += i < 10 ? 12.f : -15.f; EZ -= 9.f; TICK(); off = fmaxf(off, fabsf(EZ - terr_up(EX, EY))); } t_terrain = terr_flat;
        CHECK(off < 0.1f, "and on a slope it lies on the ground wherever that message draws it (%.1f units off at most)", off);
        tag(NULL); g_okTags = 0; *(g_ent + 0xA90) = 0; f_client = NULL; f->fallT = 1.7f; settings_default(f); idle(16, 3);
    }
    U32(g_ch, CH_KEYS) = 0; U32(g_ch, CH_MANUAL) = 0; settings_default(f); t_nBox = 0; memcpy(t_hull, hull, 16); spawn(0, 0);
}
static void test_record(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; t_collect = box_collect; t_walk = 0; t_nBox = 0; t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f;
    spawn(0, 0); idle(16, 200); HANDLE was = g_fr.file; g_fr.file = INVALID_HANDLE_VALUE; cfg_rec = 1; float got[4][4]; int rows[4], many = 0;
    for (int k = 0; k < 4; k++) {
        t_nBox = 0; if (k == 1) thing(0, 30.f, 10, 10, 180.f); if (k == 2) thing(30.f, 0, 10, 10, 300.f); if (k == 3) { thing(0, 0, 10, 10, 600.f); t_box[0].bottom = 500.f; }
        g_fr.n = 0; g_fr.t = GetTickCount(); pass(60); TICK(); rows[k] = 0;
        for (int i = 0; i < g_fr.n; i++) if (g_fr.b[i].what == 0x20000) { const RecRow *r = &g_fr.b[i]; rows[k]++; got[k][0] = r->hold; got[k][1] = r->top; got[k][2] = r->yaw; got[k][3] = r->z; }
    }
    t_nBox = 0; g_fr.n = 0; for (int i = 0; i < 40; i++) { pass(10); TICK(); g_fr.t = GetTickCount(); } for (int i = 0; i < g_fr.n; i++) many += g_fr.b[i].what == 0x20000;
    CHECK(rows[0] == 1 && rows[1] == 1 && rows[2] == 1 && got[0][0] < -1e8f && got[0][1] == 0 && got[0][2] == 0 && got[1][0] == 180.f && got[1][1] == 0 && got[2][0] == 300.f && fabsf(got[2][1] - (300.f - got[2][3])) < 0.01f && got[2][1] > 60.f && got[3][0] < -1e8f && got[3][1] == 0,
          "the record, what is under the hull: nothing; a thing %.0f high beside its middle; %.0f deep in one %.0f high (underside at %.0f); a roof far over it counts for nothing", got[1][0], got[2][1], got[2][0], got[2][3]);
    CHECK(many >= 7 && many <= 9, "such a row every 50 ms (%d in 400 ms)", many);
    f->landed = 1; F32(g_ent, ENT_MAT + 0x20) = 0.5f; g_fr.n = 0; g_fr.t = GetTickCount(); pass(2000); hk_tick(g_ch); int n = 0; float lies = 0; for (int i = 0; i < g_fr.n; i++) { if (g_fr.b[i].what & 32) lies = g_fr.b[i].bank; n += g_fr.b[i].what == 0x20000; }
    CHECK(fabsf(lies - 60.f * DEG) < 0.01f * DEG && !n, "the record of a wreck: how far it really leans (%.0f deg)", lies / DEG);
    cfg_rec = 0; g_fr.file = was; g_fr.n = 0; f->landed = 0; t_collect = NULL; t_nBox = 0; t_hull[1] = 0; spawn(0, 0);
}
/* the nose never turns faster than NoseRate, however long the step */
static void test_nose(void)
{
    Flyer *f = g_f; float worst = 0; settings_default(f); srand(3);
    for (int i = 0; i < 20000; i++) { f->psi = 6.28f * rand() / RAND_MAX - 3.14f; f->psiV = (2.f * rand() / RAND_MAX - 1.f) * f->yawMax; float was = f->psi, dt = 0.002f + 0.2f * rand() / RAND_MAX; nose_step(f, 6.28f * rand() / RAND_MAX - 3.14f, dt); float r = fabsf(wrap_pi(f->psi - was)) / (f->yawMax * dt); if (r > worst) worst = r; }
    CHECK(worst <= 1.001f, "the nose: at most %.3f x NoseRate over a step of 2 to 200 ms", worst);
    /* softly into the turn, and there without going past */
    for (int k = 0; k < 3; k++) {
        static const float D[3] = { .005f, .016f, .05f }; float jerk = 0, over = 0, t90 = 0; f->psi = 0; f->psiV = 0;
        for (float t = 0; t < 3.f; t += D[k]) { float v = f->psiV; nose_step(f, 90.f * DEG, D[k]); float j = (fabsf(f->psiV) - fabsf(v)) / D[k]; if (j > jerk) jerk = j; if (f->psi - 90.f * DEG > over) over = f->psi - 90.f * DEG; if (t90 == 0 && f->psi > 81.f * DEG) t90 = t; }
        CHECK(jerk < f->yawMax / 0.25f * 1.01f && over < 0.5f * DEG && t90 < 0.95f && fabsf(f->psi - 90.f * DEG) < 0.1f * DEG, "the nose turns by 90 deg, %2.0f ms ticks: %.0f deg/s^2 at most, 81 deg after %.2f s, %.2f deg past it", D[k] * 1000, jerk / DEG, t90, over / DEG);
    }
    f->noseOn = 0; f->psiV = 0;
}
/* ---- several of them ----------------------------------------------------------------- */
static struct { uint8_t *ch; Flyer *f; } t_u[16]; static int t_nU;
static void use(int i) { g_ch = t_u[i].ch; g_ent = PTR(g_ch, CH_ENT); g_f = t_u[i].f; }
static void units(int n, const float *xy)                       /* n = 0: all gone again */
{
    while (t_nU) { use(--t_nU); ((DtorFn)VT(g_ch)[S_DTOR])(g_ch, 1); }
    for (; t_nU < n; t_nU++) {
        t_u[t_nU].ch = flyer_create(); t_u[t_nU].f = flyer_of(t_u[t_nU].ch); use(t_nU); settings_default(g_f);
        U16(g_ent, o_num) = (uint16_t)(100 + t_nU); g_f->fallT = 1.f; g_f->world = 100 + t_nU; spawn(xy[t_nU * 2], xy[t_nU * 2 + 1]);
    }
}
static void meet(void) { for (int i = 0; i < t_nU; i++) t_u[i].f->world = 1; }       /* until then none sees the others */
static void all(uint32_t ms, int n) { for (; n > 0; n--) { pass(ms); for (int i = 0; i < t_nU; i++) { use(i); TICK(); } } }
static float ux(int i) { return F32(PTR(t_u[i].ch, CH_ENT), ENT_POS); }
static float uy(int i) { return F32(PTR(t_u[i].ch, CH_ENT), ENT_POS + 4); }
static float apart(void) { float m = 1e9f; for (int i = 0; i < t_nU; i++) for (int k = 0; k < i; k++) { float d = hypotf(ux(i) - ux(k), uy(i) - uy(k)); if (d < m) m = d; } return m; }
/* two on their paths, a: from (ax, ay) with (avx, avy), b likewise: how near do they come, and is each back on its path? */
static float t_aErr, t_aMax;                                    /* the push it tells the lean against the one it gets; the most it gets */
static float two_paths(const float *a, const float *b, float *left)
{
    const float still[] = { 5000.f, 0, 9000.f, 0 }; const float *P[2] = { a, b }; float near_ = 1e9f; units(2, still); meet();
    for (int i = 0; i < 2; i++) { t_u[i].f->role = ORDERED; t_u[i].f->rV = 188.f; no_shift(t_u[i].f); }
    for (float t = 0; t < 13.f; t += .016f) {
        float s[2][2]; pass(16);
        for (int i = 0; i < 2; i++) {
            Flyer *f = t_u[i].f; f->rx = P[i][0] + P[i][2] * t; f->ry = P[i][1] + P[i][3] * t; soon_rest(f, f->rx + f->aside[0], f->ry + f->aside[1], P[i][2], P[i][3]);
            float v0 = f->asideV[0], v1 = f->asideV[1]; make_way(f, t_u[i].ch, f->rx + f->aside[0], f->ry + f->aside[1], .016f); s[i][0] = f->rx + f->aside[0]; s[i][1] = f->ry + f->aside[1];
            v0 = (f->asideV[0] - v0) / .016f; v1 = (f->asideV[1] - v1) / .016f; t_aErr = fmaxf(t_aErr, hypotf(v0 - f->asideA[0], v1 - f->asideA[1])); t_aMax = fmaxf(t_aMax, hypotf(v0, v1));
        }
        float d = hypotf(s[0][0] - s[1][0], s[0][1] - s[1][1]); if (d < near_) near_ = d;
    }
    *left = 0; for (int i = 0; i < 2; i++) *left += fabsf(t_u[i].f->aside[0]) + fabsf(t_u[i].f->aside[1]); return near_;
}
/* unit i on an order from (x0, y0) to (x1, y1), the others fly on their own; ticks of ms for T seconds. hook: once in every tick */
static struct { float jerk, out, late; } t_way; static void (*t_hook)(int i, float t);
static void on_order(int i, float x0, float y0, float x1, float y1, float top, uint32_t ms, float T)
{
    float l = hypotf(x1 - x0, y1 - y0), u[2] = { (x1 - x0) / l, (y1 - y0) / l }, s = 0, dt = ms * 0.001f, was[2]; Flyer *f = t_u[i].f; memset(&t_way, 0, sizeof t_way); t_way.out = 1e9f;
    f->role = ORDERED; f->railOn = 1; f->shoved = 0; f->goal[0] = x1; f->goal[1] = y1; f->vTop = top; f->rx = x0; f->ry = y0; no_shift(f);
    for (float t = 0; t < T; t += dt) {
        pass(ms); for (int k = 0; k < t_nU; k++) if (k != i) { use(k); TICK(); }
        float left = l - s, v = fminf(top, sqrtf(120.f * left)), step = fminf(left, v * dt); s += step; use(i); f->rx = x0 + u[0] * s; f->ry = y0 + u[1] * s; v = left > 0.01f ? v : 0;
        for (int k = 0; k < N_SOON; k++) { float q = 0, w = v; for (int j = 0; j < k; j++) { float n = fmaxf(0, w - 60.f * SOON_DT); q += 0.5f * (w + n) * SOON_DT; w = n; } q = left - q < 0 ? left : v < top - 1.f ? q : fminf(left, v * SOON_DT * k); f->soon[k][0] = f->rx + f->aside[0] + u[0] * q; f->soon[k][1] = f->ry + f->aside[1] + u[1] * q; f->soonR = q; }
        was[0] = f->asideV[0]; was[1] = f->asideV[1]; make_way(f, g_ch, EX, EY, dt); EX = f->px = f->rx + f->aside[0]; EY = f->py = f->ry + f->aside[1]; g_f->tMove = sim_now();
        t_way.jerk = fmaxf(t_way.jerk, hypotf(f->asideV[0] - was[0], f->asideV[1] - was[1])); t_way.out = fminf(t_way.out, EX); if (t_hook) t_hook(i, t);
    }
}
static int fk_relation(const void *a, const void *b, int owner) { return owner && U16(a, o_num) % 2 != U16(b, o_num) % 2 ? 1 : 2; }       /* units with an odd and an even number are enemies */
static float t_least; static void least_apart(int i, float t) { (void)i; (void)t; t_least = fminf(t_least, apart()); }
static float t_near(const float *p, const float *c, const float *d)          /* a point and a stretch */
{
    float v[2] = { d[0] - c[0], d[1] - c[1] }, vv = v[0] * v[0] + v[1] * v[1], t = vv > 1e-9f ? clampf(((p[0] - c[0]) * v[0] + (p[1] - c[1]) * v[1]) / vv, 0, 1.f) : 0;
    return hypotf(p[0] - c[0] - t * v[0], p[1] - c[1] - t * v[1]);
}
static void test_between(void)
{
    float worst = 0; int bad = 0; srand(12);
    for (int i = 0; i < 30000; i++) {
        float q[4][2], m = 1e9f, r; for (int k = 0; k < 4; k++) for (int j = 0; j < 2; j++) q[k][j] = (float)(rand() % 41 - 20) * (i & 1 ? 10.f : 1.f);        /* on a grid: parallel ones, ones on a line, points and shared ends come up often */
        if (i % 16 == 0) memcpy(q[1], q[0], 8);
        if (i % 16 == 1) memcpy(q[3], q[2], 8);
        if (i % 16 == 2) { q[3][0] = q[2][0] + q[1][0] - q[0][0]; q[3][1] = q[2][1] + q[1][1] - q[0][1]; }
        for (int s = 0; s <= 400; s++) { float a = s / 400.f, p[2] = { q[0][0] + a * (q[1][0] - q[0][0]), q[0][1] + a * (q[1][1] - q[0][1]) }; m = fminf(m, t_near(p, q[2], q[3])); }
        r = sqrtf(between(q[0], q[1], q[2], q[3])); float tol = hypotf(q[1][0] - q[0][0], q[1][1] - q[0][1]) / 800.f + 0.02f;
        if (!(r < m + 0.02f && r > m - tol)) bad++; worst = fmaxf(worst, fabsf(r - m) / tol);
    }
    CHECK(!bad, "the least distance between two stretches, 30000 pairs against 401 points of one: all right (%d wrong, off by %.2f of what the points allow at most)", bad, worst);
}
#define T_DEEP 9.f
static float t_r(float a, float b) { return a + (b - a) * (rand() % 10001) * 1e-4f; }
static void test_push(void)
{
    uint8_t *keep = g_ch; const float two[] = { 0, 0, 900, 0 }; units(2, two); Flyer *f = t_u[0].f, *g = t_u[1].f; srand(21); float turn = 0, both = 0, len = 0, least = 1e9f; int n = 0, hands = 0, late = 0;
    for (int i = 0; i < 40000; i++) {
        float S[2][N_SOON][2], w[3][2] = { { 0 } }, D = t_r(60, 360), r = t_r(0, 6.28f), c = cosf(r), s = sinf(r), V[2] = { t_r(20, 200), i % 4 ? t_r(20, 200) : 0 }; Flyer *u[2] = { f, g }; int hand = i % 5 == 0;
        for (int k = 0; k < 2; k++) { float x = k ? 0 : t_r(-500, 500), y = k ? 0 : t_r(-500, 500), a = t_r(0, 6.28f), b = t_r(-.2f, .2f); u[k]->soonR = 0; u[k]->vTop = t_r(60, 200); u[k]->role = k && hand ? BY_HAND : ORDERED;
            for (int j = 0; j < N_SOON; j++) { S[k][j][0] = x; S[k][j][1] = y; x += V[k] * SOON_DT * cosf(a); y += V[k] * SOON_DT * sinf(a); a += b; u[k]->soonR += V[k] * SOON_DT; } }
        int slow = 0; for (int j = 0; j + 1 < N_SOON; j++) { float e0 = S[0][j + 1][0] - S[0][j][0] - S[1][j + 1][0] + S[1][j][0], e1 = S[0][j + 1][1] - S[0][j][1] - S[1][j + 1][1] + S[1][j][1]; if (hypotf(e0, e1) < 10.f * SOON_DT) slow = 1; }
        if (slow) continue;                                     /* side by side at one speed, on one spot: by their numbers */
        for (int q = 0; q < 2; q++) {
            for (int k = 0; k < 2; k++) for (int j = 0; j < N_SOON; j++) { float *p = S[k][j]; u[k]->soon[j][0] = q ? c * p[0] - s * p[1] : p[0]; u[k]->soon[j][1] = q ? s * p[0] + c * p[1] : p[1]; }
            push_from(f, g, D, w[q]); if (!q && !hand) push_from(g, f, D, w[2]);
        }
        float l = hypotf(w[0][0], w[0][1]); if (l < 1.f) continue;
        n++; hands += hand; turn = fmaxf(turn, hypotf(c * w[0][0] - s * w[0][1] - w[1][0], s * w[0][0] + c * w[0][1] - w[1][1]) / l); if (!hand) both = fmaxf(both, hypotf(w[0][0] + w[2][0], w[0][1] + w[2][1]) / l);
        const int K = N_SOON - 1; float m[2] = { S[0][0][0] - S[1][0][0], S[0][0][1] - S[1][0][1] }, o[2], e[2] = { (S[0][K][0] - S[1][K][0] - m[0]) / 2.f, (S[0][K][1] - S[1][K][1] - m[1]) / 2.f }; way_out(f, g, m, e, o); len = fmaxf(len, fabsf(hypotf(o[0], o[1]) - 1.f)); if (hypotf(m[0], m[1]) > 30.f) least = fminf(least, (o[0] * m[0] + o[1] * m[1]) / hypotf(m[0], m[1])); late++;
    }
    CHECK(n > 8000 && hands > 1000 && turn < 0.01f, "how one goes out of another's way is the same in all directions: %d pairs, turned any way (%.2f %% off at most)", n, turn * 100);
    CHECK(both < 0.01f, "and both do the same, in opposite directions (%.2f %% off at most)", both * 100);
    CHECK(late && len < 0.001f && least > 0.999f, "the way out is a direction, away from the other one (%.4f long, %.3f along the line between them)", 1.f + len, least);
    /* the slower of the two says whether they will still come nearer: one at 90 units/s and one at 188, head on */
    { float w[3][2] = { { 0 } }; static const float T[3][2] = { { 90, 188 }, { 90, 90 }, { 188, 188 } }; f->role = g->role = ORDERED;
      for (int k = 0; k < 3; k++) { f->vTop = T[k][0]; g->vTop = T[k][1]; soon_rest(f, 0, 0, 90, 0); soon_rest(g, 500, 30, -90, 0); push_from(f, g, 180.f, w[k]); }
      CHECK(w[0][0] == w[1][0] && w[0][1] == w[1][1] && fabsf(w[0][1] / w[0][0]) > 1.5f * fabsf(w[2][1] / w[2][0]) && w[0][1] < 0, "head on, too slow to be past each other in time: more to the side than back, as the slower one needs it (%.0f, %.0f; two fast ones %.0f, %.0f)", w[0][0], w[0][1], w[2][0], w[2][1]); }
    /* one flown by hand goes past on the left of a hanging one, 50 off, comes round and back over it from the right */
    { static const float P[N_SOON][2] = { { -50, -95 }, { -50, -48 }, { -50, 0 }, { -42, 45 }, { -5, 72 }, { 35, 50 }, { 12, 5 }, { -20, -40 }, { -50, -80 } }; float w[3][2] = { { 0 } };
      for (int k = 0; k < 3; k++) { f->role = RESTS; f->vTop = g->vTop = 188.f; soon_rest(f, 0, 0, 0, 0); memcpy(g->soon, P, sizeof P); g->soonR = 160.f; g->role = k < 2 ? BY_HAND : ORDERED; g->yawRate = k ? 1.5f : 0.1f; push_from(f, g, 80.f, w[k]); }
      CHECK(w[0][0] < -20.f && w[1][0] > 40.f && w[1][0] == w[2][0], "one flown by hand past it: straight on it goes out of its line where that comes nearest (%.0f); in a turn, that comes back, away from it where it comes first (%.0f), as with one on orders (%.0f)", w[0][0], w[1][0], w[2][0]); g->yawRate = 0; }
    units(0, NULL); g_ch = keep; g_ent = PTR(g_ch, CH_ENT); g_f = flyer_of(g_ch);
}
/* a wide, low hull before a bend: its lowered wing would touch flat ground at Altitude. It does not climb for that, it leans less there; for a thing it does climb */
static void test_soil_lean(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; spawn(0, 0); idle(16, 5); Flyer was = *f; Course c; memset(&c, 0, sizeof c); c.v = 188.f; c.cx = 1.f; c.end = 1e9f; float n[4], v[4], d;
    f->alt = 40.f; f->hLow = 0; f->hWid = 200.f; f->hLen = 60.f; f->bank = f->pitch = 0; f->dipBend = d = dip_at(f, 18.f * DEG, 0); f->cell = 40.f; f->run = 0; f->reach = 60.f; f->nTop = 0; f->nSoil = N_CELL;
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < N_CELL; i++) { f->top[i] = -1e9f; f->soil[i] = k == 1 ? 120.f : 100.f; } f->h = 140.f;
        if (k == 2) { f->top[N_BACK + 1] = 115.f; f->nTop = 1; } if (k == 3) { f->nTop = 0; f->hWid = 26.f; f->hLow = 67.f; f->alt = 60.f; f->h = 160.f; f->dipBend = dip_at(f, 18.f * DEG, 0); }
        n[k] = climb_need(f, &c); v[k] = climb_speed(f);
    }
    CHECK(d > 55.f && n[0] < 140.1f && n[0] > 130.f && v[0] > 1e8f, "a hull 400 wide, 40 over the ground: the lean of the bend ahead (%.0f lower at the wing) asks for no more height there (%.1f) and no slower flight", d, n[0]);
    CHECK(fabsf(n[1] - 160.f) < 0.1f && v[1] < 400.f && n[2] > 195.f && v[2] < 200.f, "ground 20 higher ahead: 20 higher (%.1f); a thing 15 high: with all of the lean (%.1f), and slower (%.0f)", n[1], n[2], v[2]);
    CHECK(n[3] < 160.f && v[3] > 1e8f, "the drone's hull is high enough for its lean anyway (%.1f)", n[3]);
    *f = was; settings_default(f); spawn(0, 0);
}
/* what the engine's question "is a tank about to run this gun over" gets to hear */
static float *fk_vel(void *ent, float *out) { (void)ent; out[0] = 0.1f; out[1] = -0.2f; out[2] = 0.3f; return out; }
static void test_crews(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; spawn(0, 0); idle(16, 3); float v[5][3], *r[5]; VelFn was = f_vel; f_vel = fk_vel; static uint8_t other[0x40];
    memset(v, 0x7F, sizeof v); r[0] = crush_vel(g_ent, v[0]); f->falling = 1; r[1] = crush_vel(g_ent, v[1]); f->falling = 0; f->landed = 1; r[2] = crush_vel(g_ent, v[2]); f->landed = 0; r[3] = crush_vel(other, v[3]);
    fly_list(f, 0); r[4] = crush_vel(g_ent, v[4]); fly_list(f, 1); int ok = 1; for (int i = 0; i < 5; i++) { ok &= r[i] == v[i]; for (int k = 0; k < 3; k++) ok &= v[i][k] == (i < 2 ? 0 : (k ? k == 1 ? -0.2f : 0.3f : 0.1f)); }
    CHECK(ok, "a gun's crew hears of no speed from a flyer in the air or coming down; of the engine's own from one that is down, from other units and from one that is gone"); f_vel = was;
}
static void test_apart(void)
{
    uint8_t *keep = g_ch; int n0 = g_nFly, k; float d, e, lx = 0, q[24]; const float same[] = { 0, 0, 0, 0 }, beside[] = { 0, 0, 100, 0 }, edge[] = { 3, 0, 3, 0, 3, 40 };
    g_f->world = 9; t_terrain = terr_flat; t_collect = NULL; t_hull[0] = 67.3f; t_hull[1] = 19.5f; t_hull[2] = 26.f; t_hull[3] = 113.8f; f_bound = NULL; f_client = NULL;
    units(2, same); float D = 2 * g_f->hRad + 15.f; meet(); all(16, 50);
    k = 0; for (int i = 0; i < g_nFly; i++) k += g_fly[i] == t_u[0].f || g_fly[i] == t_u[1].f;
    CHECK(k == 2 && g_nFly <= n0 + 2, "however often they tick, each stands in the list once"); all(16, 500); d = apart();
    CHECK(d > D - 0.1f && d < D + 4.f && hypotf(ux(0), uy(0)) > 20.f && hypotf(ux(1), uy(1)) > 20.f && flyer_settled(t_u[0].f), "two on one spot come to hang %.1f apart (hulls of %.1f + Spacing 15), both make room", d, 2 * g_f->hRad);
    { const float close_[] = { 0, 0, 50, 0 }; units(2, close_); meet(); all(16, 500); CHECK(fabsf(ux(0) + ux(1) - 50.f) < 2.5f && fabsf(uy(0)) < 0.1f && fabsf(uy(1)) < 0.1f && ux(1) - ux(0) > D - 0.1f && ux(1) - ux(0) < D + 4.f, "two that hang 50 apart: each does half of what is missing, straight away from the other (%.1f and %.1f)", ux(0), ux(1)); }
    { const float close_[] = { 0, 0, 50, 0 }; units(2, close_); use(1); g_f->unit = g_ent; U32(g_ent, ENT_STATE) |= 0x200; int was = g_okOff; g_okOff = 1; meet(); use(0); for (int i = 0; i < 200; i++) { pass(16); TICK(); } d = ux(0); g_okOff = 0; for (int i = 0; i < 200; i++) { pass(16); TICK(); } e = ux(0); CHECK(d == 0 && e < -14.f, "one that a mission script switched off is nobody's hindrance (%.1f; switched on %.1f)", d, e); use(1); g_okOff = was; U32(g_ent, ENT_STATE) &= ~0x200u; }
    /* on its way back somebody hangs beside that way */
    { const float two[] = { 60, 0, 100, 62 }; units(2, two); meet(); all(16, 1); Flyer *f = t_u[0].f; f->shoved = 2; f->home[0] = 200.f; f->home[1] = 0; f->tShove = sim_now(); d = apart(); all(16, 250); e = 1e9f; for (int i = 0; i < 1500; i++) { all(16, 1); e = fminf(e, apart()); } CHECK(d < 74.f && e > D - 3.5f && flyer_settled(f), "one that cannot get back to its place does not stay too near to who is in the way: %.1f, from 4 s on %.1f apart at least", d, e); }
    units(2, beside); meet(); all(16, 200); CHECK(ux(0) == 0 && uy(0) == 0 && ux(1) == 100.f, "two that hang far enough apart stay exactly where they are");
    units(2, same); g_f->alt = 200.f; spawn(0, 0); meet(); all(16, 600); CHECK(ux(0) == 0 && ux(1) == 0 && apart() == 0, "one at Altitude 60, one at 200 over it: they do not mind each other");
    units(2, same); g_f->gap = -1.f; meet(); all(16, 300); CHECK(ux(0) == 0 && ux(1) == 0 && apart() == 0, "Spacing -1: pays no heed to others, nor they to it");
    memset(q, 0, sizeof q); units(12, q); meet(); all(16, 900); d = apart(); e = 0; for (int i = 0; i < 12; i++) e = fmaxf(e, hypotf(ux(i), uy(i)));
    CHECK(d > D - 1.f && e < 250.f, "twelve on one spot: after 14 s %.1f apart at least, %.0f from the spot at most", d, e);
    /* the edge of the map */
    f_bound = fk_bound; units(3, edge); meet(); all(16, 700); d = apart(); e = fminf(ux(0), fminf(ux(1), ux(2))); f_bound = NULL;
    CHECK(d > D - 1.f && e > -0.01f, "three on one spot at the edge of the map: %.1f apart, none outside (%.1f)", d, e);
    /* who minds whom */
    { static const float T[][5] = { { 60, 60, 160, 160, 1 }, { 60, 60, 160, 400, 1 }, { 60, 160, 160, 260, 0 }, { 60, 160, 260, 260, 1 }, { 60, 160, 210, 260, 1 }, { 60, 160, 200, 260, 0 }, { 60, 110, 160, 210, 1 } }; int ok = 1; units(2, same); meet(); Flyer *a = t_u[0].f, *b = t_u[1].f;
      for (int i = 0; i < 7; i++) { a->alt = T[i][0]; b->alt = T[i][1]; a->h = T[i][2]; b->h = T[i][3]; float n1 = 0, n2 = 0; if (meets(a, b, &n1) != T[i][4] || meets(b, a, &n2) != T[i][4] || n1 != n2 || (T[i][4] && fabsf(n1 - D) > 0.01f)) { ok = 0; printf("       row %d: %.1f %.1f\n", i, n1, n2); } }
      a->alt = b->alt = 60.f; a->h = b->h = 160.f; b->gap = 40.f; float n1, n2; ok &= meets(a, b, &n1) && meets(b, a, &n2) && n1 == n2 && fabsf(n1 - D - 25.f) < 0.01f; b->gap = 15.f; b->falling = 1; ok &= !meets(a, b, &n1); b->falling = 0; b->landed = 1; ok &= !meets(a, b, &n1); b->landed = 0; b->away = 1; ok &= !meets(a, b, &n1); b->away = 0; ok &= meets(a, b, &n1);
      CHECK(ok, "they mind each other unless one flies above the other by its settings and does so now; the wider Spacing counts; not one that is down, falling or carried"); }
    /* between two: one hangs right beside it, another comes by on the other side */
    { const float three[] = { 0, 6, 100, 0, 100, 82 }; units(3, three); meet(); all(16, 60); e = 1e9f; float side = 0;     /* flown off by hand from among others: the one ahead steps out of its line, away from its neighbour, it does not run on before it */
      for (int i = 0; i < 300; i++) {
          pass(16); use(1); TICK(); use(2); TICK(); use(0); U32(g_ch, CH_MANUAL) = 1; t_hand.speed = fminf(188.f, i * .016f * 62.f); t_hand.dx = 1; t_hand.dy = 0; if (i) t_inTick = hand_step; TICK(); t_inTick = NULL;
          Flyer *a = t_u[0].f, *b = t_u[1].f; d = hypotf(a->px - b->px, a->py - b->py); if (d < e) { e = d; side = b->py; }
      }
      U32(g_ch, CH_MANUAL) = 0; CHECK(e > 54.f && side < -30.f, "one flown off by hand, straight at a neighbour: that one steps aside by %.0f, %.0f between them at least", -side, e); }
    { const float three[] = { 0, 0, 0, D + 0.5f, -900.f, D + 50.f }; units(3, three); meet(); all(16, 60); d = 1e9f; e = 0; for (int i = 0; i < 900; i++) { pass(16); for (int j = 0; j < 2; j++) { use(j); TICK(); } use(2); U32(g_ch, CH_MANUAL) = 1; t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; TICK(); t_inTick = NULL; d = fminf(d, hypotf(ux(1) - ux(2), uy(1) - uy(2))); e = fmaxf(e, fabsf(uy(1) - D)); }
      lx = fmaxf(hypotf(ux(0), uy(0)), hypotf(ux(1), uy(1) - D - 0.5f)); CHECK(d > 62.f && e > 25.f && lx < 1.f, "one that hangs between a neighbour and one that flies by makes room all the same (%.0f units, %.0f between them at least), both go back (%.2f off)", e, d, lx); }
    { int away = 0; d = 1e9f; lx = 0; srand(5);
      for (int run = 0; run < 24; run++) {
          int n = 3 + run % 6, cols = 1 + run % 3; float xy[20], gap = D + 1.f; for (int i = 0; i < n; i++) { xy[2 * i] = (i % cols) * gap; xy[2 * i + 1] = (i / cols) * gap; }
          xy[2 * n] = -500.f; xy[2 * n + 1] = -80.f + ((n - 1) / cols * gap + 160.f) * (rand() % 100) * 0.01f; units(n + 1, xy); meet(); all(16, 20);
          for (int i = 0; i < 1400; i++) { pass(16); for (int j = 0; j < n; j++) { use(j); TICK(); for (int b = 0; b < j; b++) d = fminf(d, hypotf(t_u[j].f->px - t_u[b].f->px, t_u[j].f->py - t_u[b].f->py)); } use(n); U32(g_ch, CH_MANUAL) = 1; t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; TICK(); t_inTick = NULL; }
          for (int j = 0; j < n; j++) { e = hypotf(ux(j) - xy[2 * j], uy(j) - xy[2 * j + 1]); if (e > lx) lx = e; if (e > 1.f) away++; }
      }
      CHECK(!away && d > 62.f, "24 formations of 3 to 8, one flown by hand goes through: afterwards all hang where they did (%.2f units off at most), on the way there never nearer than %.0f to each other", lx, d); }
    /* nudged a little: back to its place to the hair, however short the ticks */
    { static const float A[5] = { .3f, 1.f, 3.f, 5.5f, 20.f }; static const uint32_t Q[3] = { 5, 16, 50 }; lx = 0; k = 0;
      for (int i = 0; i < 15; i++) { float at[2] = { A[i % 5], -.4f * A[i % 5] }; units(1, at); all(Q[i / 5], 20); Flyer *f = t_u[0].f; f->shoved = 1; f->home[0] = f->home[1] = 0; f->tShove = sim_now(); all(Q[i / 5], 7000 / Q[i / 5]); e = hypotf(ux(0), uy(0)); lx = fmaxf(lx, e); k += !f->shoved && flyer_settled(f); }
      for (int i = 0; i < 12; i++) { float at[2] = { 15000.f + 7.f * i, 9000.f + 3.f * i }; units(1, at); g_f->slide = 1.f; all(5, 20); Flyer *f = t_u[0].f; f->shoved = 1; f->home[0] = at[0] + 6.f * cosf(i * .52f); f->home[1] = at[1] + 6.f * sinf(i * .52f); f->tShove = sim_now(); float hx = f->home[0], hy = f->home[1]; all(5, 3000); lx = fmaxf(lx, hypotf(ux(0) - hx, uy(0) - hy)); k += !f->shoved && flyer_settled(f); }      /* far out, short ticks, a soft spring */
      CHECK(k == 27 && lx < 0.001f, "nudged aside by 0.3 to 20 units it is back 7 s later and at rest, at 5, 16 and 50 ms ticks, 15000 units out with SlideTime 1, too (%d of 27, %.4f units off at most)", k, lx); }
    /* one comes by hand and stays among them: they part once, there is no to and fro */
    { int back = 0; float v = 0; d = 1e9f; lx = 0; srand(9);
      for (int run = 0; run < 16; run++) {
          int n = 2 + run % 7, cols = 1 + run % 3; float xy[20], gap = D + 1.f, last[8][2], dir[8][2] = { { 0 } }, way[8] = { 0 }, stop = -60.f + (rand() % 100) * .01f * ((cols - 1) * gap + 120.f);
          for (int i = 0; i < n; i++) { last[i][0] = xy[2 * i] = (i % cols) * gap; last[i][1] = xy[2 * i + 1] = (i / cols) * gap; }
          xy[2 * n] = -600.f; xy[2 * n + 1] = -60.f + ((n - 1) / cols * gap + 120.f) * (rand() % 100) * 0.01f; units(n + 1, xy); meet(); all(16, 20);
          for (int i = 0; i < 3300; i++) {
              pass(16); use(n); float s = stop - EX, u = s > 0.2f ? fminf(188.f, sqrtf(234.f * s)) : 0; U32(g_ch, CH_MANUAL) = 1; if (u > 0) { t_hand.speed = u; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; } TICK(); t_inTick = NULL;
              for (int j = 0; j < n; j++) {
                  use(j); TICK(); float mx = g_f->px - last[j][0], my = g_f->py - last[j][1]; way[j] += hypotf(mx, my); if (hypotf(mx, my) > .05f) { back += mx * dir[j][0] + my * dir[j][1] < 0; dir[j][0] = mx; dir[j][1] = my; }
                  last[j][0] = g_f->px; last[j][1] = g_f->py; if (i > 2900) v = fmaxf(v, hypotf(mx, my) / .016f); for (int b = 0; b <= n; b++) if (b != j) d = fminf(d, hypotf(g_f->px - t_u[b].f->px, g_f->py - t_u[b].f->py));
              }
          }
          for (int j = 0; j < n; j++) lx = fmaxf(lx, way[j]);
      }
      CHECK(v < 0.1f && back < 40 && lx < 300.f && d > 55.f, "one flown by hand parks among 2 to 8 that hang: 46 s later all hang still (%.2f units/s), %d turns back in 16 formations, %.0f units flown at most, never nearer than %.0f", v, back, lx, d); }
    /* made room, then put somewhere else by a script: it stays there */
    { const float two[] = { -700.f, 8.f, 0, 0 }; units(2, two); meet(); all(16, 30);
      for (int i = 0; i < 230; i++) { pass(16); use(0); U32(g_ch, CH_MANUAL) = 1; t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; TICK(); t_inTick = NULL; use(1); TICK(); } k = g_f->shoved; e = hypotf(EX, EY);
      EX = 3000.f; EY = 900.f; use(0); U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = 0; all(16, 700); lx = hypotf(ux(1) - 3000.f, uy(1) - 900.f); use(1); EX = 3060.f; all(16, 300);
      CHECK(k && e > 40.f && lx < 4.f && hypotf(ux(1) - 3060.f, uy(1) - 900.f) < 4.f, "made room (%.0f units), then put somewhere else: it stays there (%.2f off)", e, lx); }
    /* a group ordered in one tick looks at the houses in different ones from then on */
    { float far_[24]; for (int i = 0; i < 12; i++) { far_[2 * i] = 3000.f * i; far_[2 * i + 1] = 0; } units(12, far_); t_collect = box_collect; t_nBox = 0; uint32_t was = 0, now_ = 0; k = 0;
      for (int n = 0; n < 160; n++) {
          pass(16); now_ = 0; for (int i = 0; i < 12; i++) { use(i); if (n == 80) g_f->rescan = 1; U32(g_ch, CH_MANUAL) = 1; t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; TICK(); t_inTick = NULL; now_ += g_f->nScan; }
          if (n == 80) CHECK(now_ - was == 12, "a new order: all twelve look at once (%u)", now_ - was); else if (n > 80 && (int)(now_ - was) > k) k = (int)(now_ - was); was = now_;
      }
      CHECK(k >= 1 && k <= 4, "after that at most %d of them in one tick", k); t_collect = NULL; }
    /* one is flown by hand past one that hangs */
    for (int client = 0; client < 2; client++) {
        const float two[] = { -700.f, 8.f, 0, 0 }; f_client = client ? fk_isClient : NULL; units(2, two); meet(); all(16, 30); d = 1e9f; e = 0;
        for (int i = 0; i < 680; i++) {
            pass(16); use(0); U32(g_ch, CH_MANUAL) = 1; t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; TICK(); t_inTick = NULL; use(1); TICK();
            d = fminf(d, apart()); e = fmaxf(e, hypotf(ux(1), uy(1)));
        }
        lx = hypotf(ux(1), uy(1));
        CHECK(d > 62.f && e > 40.f && lx < 0.6f, "%sone flown by hand goes by at 188 units/s: the one that hangs in the way makes room (%.0f aside, %.0f between them at least) and goes back to its place (%.3f off)", client ? "on a client, too: " : "", e, d, lx);
    }
    { const float two[] = { -700.f, 8.f, 0, 0 }; units(2, two); meet(); all(16, 30); for (int i = 0; i < 10; i++) { pass(16); use(0); TICK(); use(1); EX += 0.05f; EY -= 0.04f; TICK(); }      /* the netcode has the last word on its place */
      for (int i = 0; i < 700; i++) { pass(16); use(0); if (ux(0) < 900.f) { U32(g_ch, CH_MANUAL) = 1; t_hand.speed = 188.f; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; } TICK(); t_inTick = NULL; use(1); TICK(); if (i == 230) e = hypotf(ux(1), uy(1)); }
      lx = hypotf(ux(1) - 0.5f, uy(1) + 0.4f); CHECK(e > 40.f && lx < 0.11f, "on a client: made room (%.0f units) and went back to where the server had it last (%.3f off)", e, lx); }
    units(2, same); meet(); all(16, 300); CHECK(apart() == 0, "on a client two that hang on one spot wait for the server"); f_client = NULL;
    /* and stops where it hung */
    { const float two[] = { -700.f, 8.f, 0, 0 }; units(2, two); meet(); all(16, 30);
      for (int i = 0; ux(0) < -12.f && i < 900; i++) { float v = ux(0) > -90.f ? 60.f : 188.f; pass(16); use(0); U32(g_ch, CH_MANUAL) = 1; t_hand.speed = v; t_hand.dx = 1; t_hand.dy = 0; t_inTick = hand_step; TICK(); t_inTick = NULL; use(1); TICK(); }
      use(0); U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = 0; all(16, 900); CHECK(apart() > D - 1.f && hypotf(ux(1), uy(1)) > 35.f && flyer_settled(t_u[1].f), "somebody hangs in its place now: it stays aside (%.1f apart)", apart()); }
    /* shot down or gone: out of the way at once */
    units(2, same); o_tags = 0x1D0; g_okTags = 1; use(1); tag("exploded"); use(0); tag(NULL); PTR(g_ent + o_tags, TC_VEC_END) = t_tagmem; use(1); PTR(g_ent + o_tags, TC_VEC_END) = t_tagmem + NAME_SIZE; all(16, 1); meet(); all(16, 200); use(1);
    CHECK(g_f->falling || g_f->landed ? ux(0) == 0 && uy(0) == 0 : 0, "one that is shot down moves nobody"); g_okTags = 0;
    /* on the way: paths that meet */
    { const float A[4] = { -800, 0, 188, 0 }, B[4] = { 800, 0, -188, 0 }, C[4] = { 0, -800, 0, 188 }, E[4] = { -800, 60, 188, 0 };
      t_aErr = t_aMax = 0; float l1, l2, l3, d1 = two_paths(A, B, &l1), y = 0, d2, d3; (void)y; d2 = two_paths(A, C, &l2); d3 = two_paths(A, E, &l3);
      CHECK(t_aErr < 65.f && t_aMax > 100.f && t_aMax < 401.f, "making way it is pushed by %.0f units/s^2 at most (FlightForce 400), and leans for that push (%.0f beside it at most)", t_aMax, t_aErr);
      CHECK(d1 > D && l1 < 0.5f, "two paths head on: %.0f apart at least, afterwards both are back on their paths (%.2f off)", d1, l1);
      CHECK(d2 > D && l2 < 0.5f, "two paths that cross: %.0f apart at least (%.2f off afterwards)", d2, l2);
      CHECK(d3 > 59.f && l3 > 20.f && l3 < 60.f, "two side by side on paths 60 apart: they fly further apart as long as that lasts (%.0f in all)", l3); }
    /* it does not go aside into a wall, along it it may */
    units(1, same); use(0); t_collect = box_collect; t_walk = 0; t_nBox = 0; thing(5000.f, 0, 1, 1, 1); thing(95.f, 0, 50.f, 400.f, 900.f);
    float into = free_way(g_f, g_ent, 0, 0, 20.f, 0), along = free_way(g_f, g_ent, 0, 0, 0, 20.f), off = free_way(g_f, g_ent, 0, 0, -20.f, 0); t_box[1].top = 120.f; float over = free_way(g_f, g_ent, 0, 0, 20.f, 0);
    CHECK(into > 0 && into < (45.f - g_f->hRad) / 20.f && along == 1.f && off == 1.f && over == 1.f, "a tall wall 45 units beside it: %.0f %% of 20 units towards it, all of them along it, away from it or over a low one", into * 100); t_collect = NULL; t_nBox = 0;
    { const float two[] = { 0, 0, 50, 0 }; units(2, two); t_collect = box_collect; t_nBox = 0; thing(5000.f, 0, 1, 1, 1); thing(-90.f, 0, 50.f, 400.f, 900.f); thing(140.f, 0, 50.f, 400.f, 900.f); meet(); all(16, 2000);
      int awake = 0; float x0 = ux(0), x1 = ux(1); for (int i = 0; i < 100; i++) { all(16, 1); for (int k = 0; k < 2; k++) awake += !flyer_settled(t_u[k].f); }
      CHECK(!awake && ux(0) == x0 && ux(1) == x1 && x1 - x0 < D - 3.f, "two between tall walls with no room to part (%.0f apart): they hang still and count as at rest (%d ticks not)", x1 - x0, awake); t_collect = NULL; t_nBox = 0; }
    /* a save does not hold its height: loaded over a house it stands in it until its first tick. It may be its last one for a while, so that one puts it up there */
    { units(1, same); use(0); all(16, 60); float z0 = EZ; t_collect = box_collect; t_nBox = 0; thing(0, 0, 100.f, 100.f, 350.f); g_f->adopted = 0; g_f->nTick = 0; EZ = 160.f; pass(16); TICK();
      CHECK(z0 == 160.f && fabsf(EZ + g_f->hLow - 375.f) < 1.f && fabsf(F32(g_ent, ENT_POS + 8) - g_f->h) < 0.01f, "loaded over a house 250 high: one tick later its underside is %.1f over the roof", EZ + g_f->hLow - 350.f); all(16, 200); CHECK(fabsf(EZ + g_f->hLow - 375.f) < 1.f && flyer_settled(g_f), "and it stays there (%.1f)", EZ + g_f->hLow - 350.f); t_collect = NULL; t_nBox = 0; }
    /* keys let go: it only looks as far as it still glides (570 units from full speed) */
    { float hi[2], end[2]; t_collect = box_collect; static const float X[2] = { 950.f, 600.f };
      for (int k = 0; k < 2; k++) {
          units(1, same); use(0); all(16, 60); t_nBox = 0; thing(X[k] + 100.f, 0, 100.f, 400.f, 330.f); for (int i = 0; i < 40; i++) fly(16, 188.f, 1, 0); float v = 188.f, x0 = EX; hi[k] = EZ;
          while (v > 0) { v -= 31.f * .016f; fly(16, v > 0 ? v : 0, 1, 0); hi[k] = fmaxf(hi[k], EZ); } end[k] = EX - x0; }
      CHECK(end[0] > 500.f && end[0] < 640.f && hi[0] < 161.f && hi[1] > 285.f, "keys let go at 188 units/s, it glides %.0f units: a house 230 high it comes to a stop in front of does not lift it (%.1f), one it glides over does (%.0f)", end[0], hi[0], hi[1]); t_collect = NULL; t_nBox = 0; }
    /* the forecast of one flown by hand in a bend */
    { float a = 0, sx, sy; units(1, same); use(0); for (int i = 0; i < 300; i++) { a += 1.f * .016f; fly(16, 188.f, cosf(a), sinf(a)); } sx = g_f->soon[4][0]; sy = g_f->soon[4][1]; for (int i = 0; i < 63; i++) { a += 1.f * .016f; fly(16, 188.f, cosf(a), sinf(a)); }
      CHECK(hypotf(EX - sx, EY - sy) < 12.f, "flown by hand in a bend: a second ahead it is where it was expected (%.1f units off)", hypotf(EX - sx, EY - sy)); }
    /* big and slow ones head on */
    { const float A[4] = { -600, 0, 90, 0 }, B[4] = { 600, 0, -90, 0 }; float l1, d1, h0 = t_hull[1], h1 = t_hull[2]; const float still[] = { 0, 0, 900, 0 }; t_hull[1] = 60.f; t_hull[2] = 150.f; units(2, still); float r = g_f->hRad, x = 0; meet();
      t_least = 1e9f; t_hook = least_apart; on_order(1, 1200, 0, -1200, 0, 90.f, 16, 40.f); t_hook = NULL; x = ux(1); (void)A; (void)B; (void)l1; (void)d1;
      CHECK(t_least > 2 * r - 20.f && fabsf(x + 1200.f) < 1.f && fabsf(uy(1)) < 1.f, "one 300 wide at 90 units/s goes past another that hangs in its way: %.0f apart at least (hull circles %.0f), at its goal afterwards (%.1f off)", t_least, 2 * r, hypotf(x + 1200.f, uy(1))); t_hull[1] = h0; t_hull[2] = h1; }
    /* the map's edge */
    { const float two[] = { 3, 0, 3, 30 }; f_bound = fk_bound; units(2, two); meet(); all(16, 700); d = apart(); e = fminf(ux(0), ux(1)); CHECK(d > D - 4.f && e > -0.01f, "two that hang 30 apart on the very edge of the map part along it: %.1f apart, %.1f from the edge", d, e);
      const float by[] = { 60, 0, 10, -700 }; units(2, by); meet(); all(16, 20); on_order(1, 10, -700, 10, 700, 188.f, 16, 10.f); CHECK(t_way.out > -0.3f && t_way.jerk < 25.f && fabsf(ux(1) - 10.f) < 0.5f, "on a path 10 units from the edge, somebody hangs beside it: not over the edge (%.1f at least), no jerk (%.1f units/s in a tick)", t_way.out, t_way.jerk);
      f_bound = NULL; }
    /* a wall on the side it goes aside to */
    for (int k = 0; k < 4; k++) {
        units(1, same); use(0); all(16, 5); Flyer *f = g_f; float jerk = 0, deep = 0, hit = 0; int x = k & 1, s = k & 2 ? 1 : -1; t_collect = box_collect; t_walk = 0; t_nBox = 0; thing(5000.f, 0, 1, 1, 1); d = s * (60.f + f->hRad); thing(x ? d : 0, x ? 0 : d, x ? 50.f : 900.f, x ? 900.f : 50.f, 900.f);
        f->role = ORDERED; f->railOn = 1; f->rx = f->ry = 0; no_shift(f); f->asideV[!x] = s * 150.f;
        for (int i = 0; i < 60; i++) { float v = f->asideV[!x]; pass(16); make_way(f, g_ch, f->aside[0], f->aside[1], .016f); jerk = fmaxf(jerk, fabsf(f->asideV[!x] - v)); deep = fmaxf(deep, s * f->aside[!x]); if (hit == 0 && s * f->aside[!x] > 10.f) hit = s * f->asideV[!x]; }
        CHECK(jerk < 35.f && jerk > 5.f && deep > 5.f && deep < T_DEEP, "going aside at 150 units/s it meets a wall 10 units off, %s: it brakes by %.0f units/s in a tick of 16 ms at most, is %.1f units to the side at most and touches it with %.0f units/s", k == 0 ? "right" : k == 1 ? "behind" : k == 2 ? "left" : "ahead", jerk, deep, hit); t_collect = NULL; t_nBox = 0;
    }
    /* its goal between two that hang just far enough from each other for themselves: they give way further than it asks for, or it would be held off for good */
    { const float three[] = { 0, 41, 0, -41, -700, 0 }; units(3, three); meet(); all(16, 20); on_order(2, -700, 0, 0, 0, 188.f, 16, 14.f); d = hypotf(ux(2), uy(2)); e = apart(); CHECK(d < 1.f && e > D - 4.f, "sent between two that hang: it gets to its goal (%.1f off), the two part (%.1f apart at least)", d, e); }
    /* the order is over while somebody hangs on its goal */
    for (int k = 0; k < 2; k++) {
        const float two[] = { 0, 0, 60, 60 }; units(2, two); meet(); all(16, 20); Flyer *f = t_u[1].f; use(0); if (!k) spawn(9000, 0); use(1); f->role = ORDERED; f->railOn = 1; f->rx = f->ry = 0; f->aside[0] = f->aside[1] = 60.f; f->shoved = 0; all(16, 500); d = hypotf(ux(1), uy(1));
        if (!k) CHECK(d < 0.5f && flyer_settled(f), "its order ended 85 units beside its goal: nobody is there any more, it goes on to it (%.2f off)", d);
        else { use(0); spawn(9000, 0); all(16, 700); e = hypotf(ux(1), uy(1)); CHECK(d > D - 4.f && d < D + 6.f && fabsf(e - d) < 0.5f && flyer_settled(f), "somebody hangs on it: it stays beside that one (%.1f apart), and there it is at home, also when that one leaves (%.1f)", d, e); }
    }
    /* enemies that hang: they mind each other's hulls, not each other's Spacing */
    { const float far_[] = { 0, 0, 60, 0 }, near_[] = { 0, 0, 0, 40 }; float a[2]; for (int k = 0; k < 2; k++) { units(2, far_); for (int i = 0; i < 2; i++) t_u[i].f->unit = PTR(t_u[i].ch, CH_ENT); f_relation = k ? fk_relation : NULL; meet(); all(16, 400); a[k] = apart(); }
      units(2, near_); for (int i = 0; i < 2; i++) t_u[i].f->unit = PTR(t_u[i].ch, CH_ENT); meet(); all(16, 400); d = apart(); f_relation = NULL; e = 1.7f * t_u[0].f->hRad;
      CHECK(a[0] > D - 1.f && a[1] == 60.f && d > e - 0.1f && d < e + 4.f, "two that hang 60 apart part when they are friends (%.1f), two enemies stay (%.1f); 40 apart they part, too, to their hulls' room (%.1f)", a[0], a[1], d); }
    { units(2, beside); Flyer *f = t_u[0].f, *g = t_u[1].f; f->unit = PTR(t_u[0].ch, CH_ENT); g->unit = PTR(t_u[1].ch, CH_ENT); float w = 0, R = 1.7f * f->hRad; soon_rest(g, 100.f, 50.f, 0, 0); f_relation = fk_relation;
      for (int i = 0; i < 24; i++) { float q = i * .2618f, l = i & 1 ? R + 12.f : R - 20.f; f->goal[0] = 100.f + l * cosf(q); f->goal[1] = 50.f + l * sinf(q); w = fmaxf(w, fabsf(foe_room(f, g, D) - (i & 1 ? R + 7.f : R + 5.f))); }
      f->goal[0] = 900.f; float all_ = foe_room(f, g, D); f_relation = NULL; CHECK(w < 0.01f && all_ == D, "an enemy may be neared as far as the goal lies, on whichever side, but not into its hull (%.3f off at most)", w); }
    /* the way home: not while somebody flies through it or hangs beside it */
    for (int k = 0; k < 2; k++) {
        const float two[] = { 200, 0, 9000, 0 }; units(2, two); meet(); all(16, 2); Flyer *f = t_u[0].f, *g = t_u[1].f; f->shoved = SHOVED; f->home[0] = f->home[1] = 0; f->tShove = sim_now(); g->role = k ? RESTS : ORDERED; use(0); d = 0;
        for (int i = 0; i < 300; i++) { pass(16); if (k) { g->px = 100.f; g->py = 20.f; soon_rest(g, 100.f, 20.f, 0, 0); } else soon_rest(g, 30.f, -150.f, 0, 150.f); TICK(); d = fmaxf(d, hypotf(EX - 200.f, EY)); }
        soon_rest(g, 9000, 0, 0, 0); g->px = 9000; for (int i = 0; i < 500; i++) { pass(16); TICK(); }
        CHECK(d < 0.01f && hypotf(EX, EY) < 0.11f, "made room, and %s: it waits (%.2f units), then goes home (%.2f off)", k ? "somebody hangs beside the way home" : "somebody flies through between it and its place", d, hypotf(EX, EY)); }
    /* how it goes home: a second after the push, at walking pace, whichever way that is */
    { static const float H[6][2] = { { 90, 0 }, { 0, 90 }, { -60, 60 }, { -90, 0 }, { 0, -90 }, { 50, -75 } }; float first = 1e9f, last = 0, fast = 0, off = 0; int going = 1;
      for (int k = 0; k < 6; k++) {
          units(1, same); use(0); all(16, 2); Flyer *f = g_f; f->shoved = SHOVED; f->home[0] = H[k][0]; f->home[1] = H[k][1]; f->tShove = sim_now(); float x = 0, y = 0, t0 = 0, t1 = 0;
          for (int i = 1; i < 500; i++) { pass(16); TICK(); float l = hypotf(f->px - x, f->py - y); x = f->px; y = f->py; if (l > 0.01f && t0 == 0) t0 = i * .016f; fast = fmaxf(fast, l / .016f); if (l > 0.3f && f->shoved != GOES_BACK) going = 0; if (t1 == 0 && hypotf(x - H[k][0], y - H[k][1]) < 1.f) t1 = i * .016f; }
          first = fminf(first, t0); last = fmaxf(last, t1 > 0 ? t1 : 99.f); off = fmaxf(off, hypotf(EX - H[k][0], EY - H[k][1]));
      }
      CHECK(first > 1.f && first < 1.1f && last < 5.f && fast < 66.f && off < 0.11f && going, "home again: off %.2f s after the last push, %.0f units/s at most, there after %.1f s (%.2f off), six directions", first, fast, last, off); }
    /* its place is beside one flown by hand that stands there: it goes to it when that one leaves */
    { const float two[] = { 0, 0, 40, 0 }; units(2, two); use(0); U32(g_ch, CH_MANUAL) = 1; meet(); all(16, 300); d = ux(1); Flyer *f = t_u[1].f; int was = f->shoved; use(0); EX = 9000.f; all(16, 300); CHECK(ux(0) == 9000.f && d > D - 4.f && was && fabsf(ux(1) - 40.f) < 0.11f && fabsf(uy(1)) < 0.11f, "it hangs 40 units from one that somebody flies by hand and holds still: that one stays, it makes room (%.0f), and is back when that one has left (%.2f)", d, ux(1)); use(0); U32(g_ch, CH_MANUAL) = 0; }
    /* the order is over at the edge of the map, beside its path: its place is no further out than that */
    { const float one[] = { 50, 0 }; units(1, one); use(0); all(16, 5); Flyer *f = g_f; f_bound = fk_bound; f->role = ORDERED; f->railOn = 1; f->rx = 5.f; f->ry = 0; f->aside[0] = -30.f; f->aside[1] = 20.f; f->rV = 0; EX = f->px = 5.f; pass(16); TICK(); d = f->rx; e = f->ry; all(16, 300); CHECK(d > -0.01f && fabsf(e - 20.f) < 2.f && EX > -0.01f, "an order over at the edge of the map: its place is not outside (%.1f, %.1f)", d, e); f_bound = NULL; }
    /* enemies */
    for (int k = 0; k < 2; k++) {
        const float X = 3000.f, Y = -2000.f, two[] = { X, Y, X - 700, Y }; units(2, two); for (int i = 0; i < 2; i++) t_u[i].f->unit = PTR(t_u[i].ch, CH_ENT); f_relation = k ? fk_relation : NULL; meet(); all(16, 20); on_order(1, X - 700, Y, X - 57, Y, 188.f, 16, 12.f); d = hypotf(ux(0) - X, uy(0) - Y); e = fabsf(ux(1) - ux(0));
        if (k) { CHECK(d == 0 && fabsf(ux(1) - X + 57.f) < 0.5f, "an enemy sent to 57 units from one that hangs (a weapon that reaches 60) gets there (%.1f), the other one stays where it is (%.1f)", e, d); on_order(1, X - 700, Y, X - 20, Y, 188.f, 16, 12.f); CHECK(ux(0) == X && ux(1) - X < -1.6f * g_f->hRad, "sent into the other one's hull it stops before it (%.1f)", ux(1) - X); on_order(1, X - 700, Y, X + 700, Y, 188.f, 16, 10.f); CHECK(ux(0) == X, "passing by it does not move it either"); }
        else CHECK(d > 10.f && e > D - 4.f, "one of its own sent there: that one makes room (%.1f units, %.1f apart)", d, e);
        f_relation = NULL;
    }
    /* a group: the engine sends an idle one to its leader when it hangs further from it than 300 units */
    { const float X = 3000.f, Y = -2000.f, four[] = { X, Y, X + 150, Y, X + 1000, Y, X, Y + 190 }; static uint8_t brain[4][0x400], group[0x200]; units(4, four); uint32_t sb = o_brain, sf = o_follow, sg = o_group, sl = o_leader; o_brain = 0xDC8; o_follow = 0x39C; o_group = 0x100; o_leader = 0xA8;
      for (int i = 0; i < 4; i++) { use(i); PTR(g_ent, 0xDC8) = brain[i]; U32(brain[i], 0x39C) = 0x601; PTR(brain[i], 0x100) = group; } use(0); PTR(group, 0xA8) = g_ent; meet(); all(16, 3);
      CHECK(U32(brain[0], 0x39C) == 0x601 && U32(brain[1], 0x39C) == 0x401 && U32(brain[2], 0x39C) == 0x601 && U32(brain[3], 0x39C) == 0x401, "the order to follow the leader is taken back from those that hang as near as there is room (150, 190 units: %X %X), not from one 1000 units away (%X) nor from the leader (%X)", U32(brain[1], 0x39C), U32(brain[3], 0x39C), U32(brain[2], 0x39C), U32(brain[0], 0x39C));
      use(1); U32(brain[1], 0x39C) = 0x601; U32(g_ch, CH_MANUAL) = 1; pass(16); TICK(); CHECK(U32(brain[1], 0x39C) == 0x601, "and only from one that hangs: not while it is flown by hand"); U32(g_ch, CH_MANUAL) = 0; o_brain = 0; all(16, 2); CHECK(U32(brain[1], 0x39C) == 0x601, "nothing is written when those places were not found"); for (int i = 0; i < 4; i++) { use(i); PTR(g_ent, 0xDC8) = NULL; } o_brain = sb; o_follow = sf; o_group = sg; o_leader = sl; }
    /* the traffic list of the engine: only for one that flies the engine's own way */
    units(1, same); use(0); n_route = 0; ((RouteFn)VT(g_ch)[S_ROUTE])(g_ch, NULL); int r1 = n_route; g_f->gap = -1.f; ((RouteFn)VT(g_ch)[S_ROUTE])(g_ch, NULL); int r2 = n_route; g_f->gap = 15.f; g_f->slide = 0; ((RouteFn)VT(g_ch)[S_ROUTE])(g_ch, NULL);
    CHECK(r1 == 0 && r2 == 1 && n_route == 2, "its route stays out of the engine's traffic list, unless Spacing is -1 or SlideTime 0");
    f_area = fk_area; t_area = 0; ((RouteFn)VT(g_ch)[S_ROUTE])(g_ch, NULL); r1 = n_route; U32(g_ch, CH_ROUTET) = 0; all(16, 1); uint32_t next = U32(g_ch, CH_ROUTET); t_area = 1; ((RouteFn)VT(g_ch)[S_ROUTE])(g_ch, NULL); r2 = n_route; U32(g_ch, CH_ROUTET) = 7; all(16, 1);
    CHECK(r1 == 2 && r2 == 3 && next == sim_now() - 16 + 1000 && U32(g_ch, CH_ROUTET) == 7, "without a ground area (a def that lacks obstacle_ignore_height) it is never written into that list, nor by the engine's own timer; with one all is left alone"); f_area = NULL;
    units(0, NULL); CHECK(g_nFly == n0, "gone from the list when they are gone (%d left)", g_nFly);
    t_hull[1] = 0; g_ch = keep; g_ent = PTR(g_ch, CH_ENT); g_f = flyer_of(g_ch); g_f->world = 0; t_inTick = NULL; U32(g_ch, CH_MANUAL) = 0;
}
/* fast one way, slow the other: it still stops at its height */
static void test_rates(void)
{
    static const float S[4][4] = { { 20, 100, .8f, 1 }, { 160, 300, .3f, .5f }, { 300, 20, .8f, 3 }, { 40, 400, 1.5f, .2f } }; Flyer *f = g_f; float worst = 1e9f;
    for (int i = 0; i < 4; i++) {
        settings_default(f); f->climb = S[i][0]; f->sink = S[i][1]; f->smooth = S[i][2]; f->sinkT = S[i][3]; f->radius = 0; t_terrain = terr_flat; spawn(0, 0); f->alt = 700.f; idle(16, 3000); f->alt = 60.f;
        for (int k = 0; k < 4000; k++) { fly(16, 100.f, 1, 0); if (EZ - 160.f < worst) worst = EZ - 160.f; }
        if (fabsf(EZ - 160.f) > 1.f) worst = -999.f;
    }
    CHECK(worst > -1.5f, "coming down with ClimbSpeed and SinkSpeed far apart: %.2f units under its height at most", -worst); settings_default(f);
}
/* ---- the scenery: shapes, checked against all their points ---- */
static uint32_t t_rng; static float t_rnd(float a, float b) { t_rng = t_rng * 1664525u + 1013904223u; return a + (b - a) * (float)(t_rng >> 8) / 16777215.f; }
static void rnd_pose(float *m, float scale)                     /* rows of a turned pose, x scale; origin near 0 */
{
    float a = t_rnd(-3.14f, 3.14f), b = t_rnd(-1.5f, 1.5f), c = t_rnd(-3.14f, 3.14f), ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b), cc = cosf(c), sc = sinf(c);
    float r[9] = { ca * cb, sa * cb, sb, -ca * sb * sc - sa * cc, -sa * sb * sc + ca * cc, cb * sc, -ca * sb * cc + sa * sc, -sa * sb * cc - ca * sc, cb * cc };
    for (int i = 0; i < 9; i++) m[i] = r[i] * scale;
    for (int i = 9; i < 12; i++) m[i] = t_rnd(-300.f, 300.f);
}
static void *t_kind[4][8];
typedef struct { uint8_t shape[0x100], vol[0x100]; float p[300][3], w[4200][3]; int n; } Body;       /* w: its surface in the world, in points */
static float t_tol;                                             /* what a round body loses by the points */
static void body(Body *b, int kind, float scale)                /* 0 box, 1 cylinder, 2 sphere, 3 hull */
{
    float *m = &F32(b->vol, VO_MAT), h[3] = { t_rnd(2.f, 60.f), t_rnd(2.f, 60.f), t_rnd(2.f, 60.f) }, l[3]; int n = 0;
    memset(b, 0, sizeof *b); rnd_pose(m, scale); VT(b->shape) = t_kind[kind]; PTR(b->vol, VO_SHAPE) = b->shape; PTR(b->vol, VO_BONE) = b->shape; U32(b->vol, VO_CLASS) = VC_BULLET;
    if (t_rnd(0, 1) < 0.2f) { float z[12]; memcpy(z, m, 48); for (int i = 0; i < 9; i++) m[i] = 0; m[0] = m[4] = m[8] = scale; if (t_rnd(0, 1) < 0.5f) { m[0] = m[4] = 0; m[1] = scale; m[3] = -scale; } }      /* upright */
    for (int i = 0; i < 3; i++) F32(b->shape, 0x58 + 4 * i) = h[i];
    int np = 30 + (int)t_rnd(0, 269); if (kind == 3) { for (int i = 0; i < np; i++) for (int k = 0; k < 3; k++) b->p[i][k] = t_rnd(-h[k], h[k]) + 20.f; PTR(b->shape, 0x78) = (uint8_t *)b->p; PTR(b->shape, 0x80) = (uint8_t *)(b->p + np); }
    int N = kind == 0 ? 8 : kind == 1 ? 256 : kind == 2 ? 4140 : np;
    for (int i = 0; i < N; i++) {
        if (kind == 0) { l[0] = i & 1 ? h[0] : -h[0]; l[1] = i & 2 ? h[1] : -h[1]; l[2] = i & 4 ? h[2] : -h[2]; }
        else if (kind == 1) { float a = (i >> 1) * 6.2831853f / 128; l[0] = h[1] * cosf(a); l[1] = h[1] * sinf(a); l[2] = i & 1 ? h[0] : -h[0]; }
        else if (kind == 2) { float z = ((i / 90) - 22.5f) / 22.5f, a = (i % 90) * 6.2831853f / 90, q = sqrtf(1.f - z * z); l[0] = h[0] * q * cosf(a); l[1] = h[0] * q * sinf(a); l[2] = h[0] * z; }
        else memcpy(l, b->p[i], 12);
        for (int k = 0; k < 3; k++) b->w[n][k] = l[0] * m[k] + l[1] * m[3 + k] + l[2] * m[6 + k] + m[9 + k];
        n++;
    }
    b->n = n; t_tol = kind == 1 ? 0.0004f * h[1] * scale : kind == 2 ? 0.02f * h[0] * scale : 0; t_tol += 0.02f;
}
static float t_worst; static void off(float a, float b) { float d = fabsf(a - b) - t_tol; if (!(d < t_worst)) t_worst = d; }
static void along(const Body *b, const float *n, float *lo, float *hi) { *lo = 1e9f; *hi = -1e9f; for (int i = 0; i < b->n; i++) { float v = b->w[i][0] * n[0] + b->w[i][1] * n[1] + b->w[i][2] * n[2]; if (v < *lo) *lo = v; if (v > *hi) *hi = v; } }
static uint8_t t_unit[0x2000], t_unitCh[0x1000];
static void test_shapes(void)
{
    static Body B[4]; void *vols[4]; static uint8_t ent[0x2000]; SolidBox o; float lo, hi, worst[8] = { 0 }; int keep = g_so.ok; void *k0[5] = { g_so.box, g_so.cyl, g_so.sph, g_so.poly, g_so.area }; VolFreshFn fr = g_so.fresh;
    g_so.box = t_kind[0]; g_so.cyl = t_kind[1]; g_so.sph = t_kind[2]; g_so.poly = t_kind[3]; g_so.fresh = (VolFreshFn)fk_stub; g_so.ok = 1; t_rng = 7; static void *area[4]; g_so.area = area; f_ground = fk_ground; t_terrain = terr_flat;
    int n = 0, bad = 0;
    for (int c = 0; c < 4000; c++) {
        int kind = c & 3; float s = c % 5 ? 1.f : t_rnd(0.3f, 3.f); body(&B[0], kind, s); t_worst = -1e9f; n++;
        if (!so_volume_box(B[0].vol, &o)) { bad++; continue; }
        float u[3] = { o.ux, o.uy, 0 }, v[3] = { -o.uy, o.ux, 0 }, z[3] = { 0, 0, 1 }, m = o.cx * u[0] + o.cy * u[1], q = o.cx * v[0] + o.cy * v[1];
        off(o.ux * o.ux + o.uy * o.uy, 1.f);
        along(&B[0], u, &lo, &hi); off(m - o.hx, lo); off(m + o.hx, hi); along(&B[0], v, &lo, &hi); off(q - o.hy, lo); off(q + o.hy, hi); along(&B[0], z, &lo, &hi); off(o.bottom, lo); off(o.top, hi);
        if (t_worst > worst[kind]) worst[kind] = t_worst;
        if (kind == 3) {                                        /* no more ground than the least box over its points, but for the eighth turns */
            float best = 1e9f, p1, p2, h1, h2; for (int i = 0; i < 180; i++) { float a = i * DEG, x[3] = { cosf(a), sinf(a), 0 }, y[3] = { -x[1], x[0], 0 }; along(&B[0], x, &p1, &h1); along(&B[0], y, &p2, &h2); if ((h1 - p1) * (h2 - p2) < best) best = (h1 - p1) * (h2 - p2); }
            float r = 4.f * o.hx * o.hy / best; if (r > worst[4]) worst[4] = r;
            SolidBox t; so_volume_box(B[0].vol, &t); if (memcmp(&t, &o, offsetof(SolidBox, whole))) bad++;                       /* the second time out of its memory */
            F32(B[0].vol, VO_MAT + 44) += 5.f; so_volume_box(B[0].vol, &t); if (fabsf(t.top - o.top - 5.f) > 0.01f) bad++; F32(B[0].vol, VO_MAT + 44) -= 5.f;
        }
        /* how far it reaches in any direction */
        float g[3] = { t_rnd(-1, 1), t_rnd(-1, 1), t_rnd(-1, 1) }, l = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]); if (l < 0.1f) continue; for (int i = 0; i < 3; i++) g[i] /= l;
        t_worst = -1e9f; along(&B[0], g, &lo, &hi); off(so_reach(B[0].vol, g), hi); if (t_worst > worst[5]) worst[5] = t_worst;
    }
    CHECK(!bad && worst[0] < 0.01f && worst[1] < 0.01f && worst[2] < 0.01f && worst[3] < 0.01f && worst[4] < 1.15f, "%d turned and scaled boxes, cylinders, spheres and hulls: the flat box round each is exact (off by %.3f %.3f %.3f %.3f), round a hull at most %.1f %% larger than the least one, %d bad", n, worst[0], worst[1], worst[2], worst[3], 100 * worst[4] - 100, bad);
    CHECK(worst[5] < 0.01f, "how far they reach in any direction: exact (%.3f)", worst[5]);
    /* a unit's hull out of several volumes, in its own frame, however it lies */
    float hw = 0; int none = 0; float keepH = t_hull[1]; t_hull[1] = 0;
    for (int c = 0; c < 1500; c++) {
        float m[12], d[4], w[4] = { 1e9f, -1e9f, 0, 0 }, tol = 0; rnd_pose(m, 1.f); int k = 1 + c % 4; memset(ent, 0, sizeof ent); U32(ent, SE_KIND) = SE_SOLID;
        for (int i = 0; i < k; i++) {
            body(&B[i], (c + i * 3) & 3, 1.f); if (t_tol > tol) tol = t_tol; vols[i] = B[i].vol; float *q = &F32(B[i].vol, VO_MAT); for (int j = 0; j < 3; j++) { float sh = m[9 + j] + t_rnd(-20.f, 20.f) - q[9 + j]; q[9 + j] += sh; for (int a = 0; a < B[i].n; a++) B[i].w[a][j] += sh; }
            if (k == 4 && i == 3) { U32(B[3].vol, c & 4 ? VO_STATE : VO_CLASS) = c & 4 ? 0x20 : c & 8 ? VC_BULLET | VC_HOLE : 1; continue; }     /* switched off, or no hit volume: it does not count */
            for (int a = 0; a < B[i].n; a++) { float r[3], x = 0; for (int j = 0; j < 3; j++) { r[j] = 0; for (int b = 0; b < 3; b++) r[j] += (B[i].w[a][b] - m[9 + b]) * m[j * 3 + b]; } x = r[2]; if (x < w[0]) w[0] = x; if (x > w[1]) w[1] = x; if (fabsf(r[0]) > w[2]) w[2] = fabsf(r[0]); if (fabsf(r[1]) > w[3]) w[3] = fabsf(r[1]); }
        }
        PTR(ent, SE_VOLS) = (uint8_t *)vols; PTR(ent, SE_VOLS + 8) = (uint8_t *)(vols + k); t_tol = tol; t_worst = -1e9f;
        if (!solid_hull(ent, m, &d[0], &d[1], &d[2], &d[3])) { none++; continue; }
        for (int i = 0; i < 4; i++) off(d[i], w[i]);
        if (t_worst > hw) hw = t_worst;
    }
    U32(ent, SE_KIND) = SE_SOLID; PTR(ent, SE_VOLS) = PTR(ent, SE_VOLS + 8) = (uint8_t *)vols; float d4[4]; int empty = solid_hull(ent, &F32(B[0].vol, VO_MAT), d4, d4 + 1, d4 + 2, d4 + 3);
    PTR(ent, SE_VOLS + 8) = (uint8_t *)(vols + 1); vols[0] = B[0].vol; U32(B[0].vol, VO_CLASS) = VC_BULLET; U32(B[0].vol, VO_STATE) = 0; body(&B[0], 0, 1.f); F32(B[0].shape, 0x58) = 1500.f; F32(B[0].vol, VO_MAT) = 1; int huge = 0;
    { float id[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }; memcpy(&F32(B[0].vol, VO_MAT), id, 48); huge = solid_hull(ent, id, d4, d4 + 1, d4 + 2, d4 + 3); F32(B[0].shape, 0x58) = 20; F32(B[0].shape, 0x5C) = 1500; huge += solid_hull(ent, id, d4, d4 + 1, d4 + 2, d4 + 3); F32(B[0].shape, 0x5C) = 20; F32(B[0].shape, 0x60) = 300; huge += solid_hull(ent, id, d4, d4 + 1, d4 + 2, d4 + 3); }
    CHECK(!none && hw < 0.02f && !empty && !huge, "a unit's hull out of 1..4 volumes, whichever way it lies: exact (%.3f); none without volumes or with a freak one", hw);
    t_hull[1] = keepH;
    /* overlap of two flat boxes, and the stretch of a course a box covers: against a grid of points */
    int wrong = 0; float span = 0; n = 0;
    for (int c = 0; c < 3000; c++) {
        float a = t_rnd(-3.14f, 3.14f), b = t_rnd(-3.14f, 3.14f); SolidBox t = { t_rnd(-60, 60), t_rnd(-60, 60), cosf(a), sinf(a), t_rnd(1, 40), t_rnd(1, 40), 0, 0, 0, 0 }; SoQ q = { .cx = 0, .cy = 0, .ux = cosf(b), .uy = sinf(b), .hl = t_rnd(5, 50), .hw = t_rnd(5, 50) };
        int in = 0, near_ = 0; float s0 = 1e9f, s1 = -1e9f, r0, r1, bl[3] = { 1e9f, 1e9f, 0 }, bh[3] = { -1e9f, -1e9f, 0 };
        for (int i = -40; i <= 40; i++) for (int k = -40; k <= 40; k++) {
            float f = t.hx * i / 40, g = t.hy * k / 40, x = t.cx + f * t.ux - g * t.uy, y = t.cy + f * t.uy + g * t.ux, p = x * q.ux + y * q.uy, w = y * q.ux - x * q.uy;
            if (fabsf(p) <= q.hl && fabsf(w) <= q.hw) in = 1;
            if (fabsf(p) <= q.hl + 1.6f && fabsf(w) <= q.hw + 1.6f) near_ = 1;
            if (fabsf(w) <= q.hw) { if (p < s0) s0 = p; if (p > s1) s1 = p; }
            if (x < bl[0]) bl[0] = x; if (x > bh[0]) bh[0] = x; if (y < bl[1]) bl[1] = y; if (y > bh[1]) bh[1] = y;
        }
        int hit = so_hits_box(&q, &t), ab = so_hits_aabb(&q, bl, bh, 0), got = solid_span(&t, 0, 0, q.ux, q.uy, q.hw, &r0, &r1); n++;
        if ((in && !hit) || (hit && !near_) || (in && !ab) || (s1 > s0 && !got)) wrong++;
        if (got && s1 > s0) { float e = fmaxf(fabsf(r0 - s0), fabsf(r1 - s1)); if (e > span) span = e; if (r0 > s0 + 0.01f || r1 < s1 - 0.01f) wrong++; }
        SolidBox big = { 0.5f * (bl[0] + bh[0]), 0.5f * (bl[1] + bh[1]), 1, 0, 0.5f * (bh[0] - bl[0]), 0.5f * (bh[1] - bl[1]), 0, 0, 0, 0 }; if (so_hits_box(&q, &big) != ab) wrong++;
        if (!so_hits_aabb(&q, bl, bh, 3.f) && hypotf(fmaxf(fabsf(big.cx) - big.hx, 0), fmaxf(fabsf(big.cy) - big.hy, 0)) < 2.9f + (q.hl < q.hw ? q.hl : q.hw)) wrong++;
    }
    CHECK(!wrong && span < 2.6f, "%d pairs of flat boxes: overlap and the stretch along a course are right (%d wrong, stretch off by %.1f at most, a grid step)", n, wrong, span);
    /* a unit on the move counts from where it is to where it will be */
    float sw = 0; int sn = 0; memset(t_unit, 0, sizeof t_unit); memset(t_unitCh, 0, sizeof t_unitCh); static uint8_t bound[0x40], px[0x100]; static void *uvt[N_SLOTS];
    VT(t_unitCh) = uvt; for (int i = 0; i < N_SLOTS; i++) uvt[i] = (void *)fk_class; PTR(t_unitCh, CH_ENT) = t_unit; PTR(t_unit, SE_CHASSIS) = t_unitCh; U32(t_unit, SE_KIND) = SE_SOLID | SE_ACTOR; VT(bound) = area; PTR(px, PX_ENT) = t_unit; PTR(px, PX_SHAPE) = bound; vols[0] = B[0].vol; PTR(t_unit, SE_VOLS) = (uint8_t *)vols; PTR(t_unit, SE_VOLS + 8) = (uint8_t *)(vols + 1);
    for (int c = 0; c < 1000; c++) {
        body(&B[0], c & 1 ? 0 : 3, 1.f); F32(B[0].vol, VO_MAT + 44) += 100.f - B[0].w[0][2]; float dz = 100.f - B[0].w[0][2]; for (int i = 0; i < B[0].n; i++) B[0].w[i][2] += dz;
        float a = t_rnd(-3.14f, 3.14f), v = t_rnd(0, 200.f), l = v * SO_SOON, x = cosf(a), y = sinf(a), zl[3] = { 0, 0, 1 }, X[3] = { 1, 0, 0 }, Y[3] = { 0, 1, 0 }; F32(t_unitCh, CH_VEL) = v * x * 0.001f; F32(t_unitCh, CH_VEL + 4) = v * y * 0.001f; if (l > SO_FAR) l = SO_FAR; if (v * SO_SOON < 5.f) l = 0;
        float *bb = &F32(bound, 8); along(&B[0], X, &bb[0], &bb[3]); along(&B[0], Y, &bb[1], &bb[4]); along(&B[0], zl, &bb[2], &bb[5]); bb[5] += 10.f;
        SolidBox out[2]; SoQ q = { .cx = bb[0], .cy = bb[1], .ux = 1, .hl = 900, .hw = 900, .zmin = -500, .kinds = SOLID_UNITS, .out = out, .cap = 2 }; so_entity(&q, px); if (q.n != 1) { wrong++; continue; }
        float u[3] = { out[0].ux, out[0].uy, 0 }, w[3] = { -out[0].uy, out[0].ux, 0 }, p1, h1, p2, h2, du = l * (x * u[0] + y * u[1]), dw = l * (x * w[0] + y * w[1]), m = out[0].cx * u[0] + out[0].cy * u[1], k = out[0].cx * w[0] + out[0].cy * w[1];
        along(&B[0], u, &p1, &h1); along(&B[0], w, &p2, &h2); t_tol = 0.05f; t_worst = -1e9f; off(m - out[0].hx, p1 + fminf(du, 0)); off(m + out[0].hx, h1 + fmaxf(du, 0)); off(k - out[0].hy, p2 + fminf(dw, 0)); off(k + out[0].hy, h2 + fmaxf(dw, 0)); off(out[0].whole, bb[5] - 10.f);
        if (t_worst > sw) sw = t_worst; sn++;
        q.n = 0; q.kinds = 0; so_entity(&q, px); if (q.n) wrong++; q.kinds = SOLID_UNITS; q.self = t_unit; so_entity(&q, px); if (q.n) wrong++;       /* not asked for | itself */
    }
    CHECK(!wrong && sn > 900 && sw < 0.02f, "a unit on the move counts from where it is to where it is %.1f seconds later, %.0f units at most: exact (%.3f, %d wrong)", (double)SO_SOON, (double)SO_FAR, sw, wrong);
    g_so.ok = keep; g_so.box = k0[0]; g_so.cyl = k0[1]; g_so.sph = k0[2]; g_so.poly = k0[3]; g_so.area = k0[4]; g_so.fresh = fr;
}

/* ---- what the second review of 0.7.0 found ------------------------------------------ */
static uint8_t t_brn[0x400], t_arms[0x40], t_gun[3][0x220], t_aim[3][0x40], t_sens[0x300], t_rec[0x40], t_rec2[0x40], t_bvt[0x120], t_code[32]; static uint8_t *t_guns[3], *t_seen[1], *t_aims[1];
#define ASKS(i) U32(t_aim[i], 0x18)
static float t_wish; static uintptr_t fk_look(uint8_t *b) { if (t_wish == t_wish) F32(b, 0x3D4) = t_wish; return 77; }        /* the engine's: writes how near its brain is to go; nothing (NAN) without an enemy */
static float looked(float wish) { t_wish = wish; uintptr_t r = hk_look(t_brn); return r == 77 ? F32(t_brn, 0x3D4) : -99.f; }
static void guns_on(int n)
{
    memset(t_brn, 0, sizeof t_brn); memset(t_arms, 0, sizeof t_arms); memset(t_sens, 0, sizeof t_sens);
    for (int i = 0; i < 3; i++) { t_guns[i] = t_gun[i]; PTR(t_gun[i], 0xA8) = t_aim[i]; U32(t_gun[i], 0xD0) = 1; U32(t_gun[i], 0x208) = 2; PTR(t_gun[i], 0x98) = PTR(t_gun[i], 0xB8) = NULL; ASKS(i) = 2; }
    PTR(t_brn, 0x38) = g_ent; f_look = fk_look; g_f->halt = 0; g_f->tDry = g_f->tHalt = t_clock - 60000;
    PTR(t_brn, 0) = t_bvt; PTR(t_bvt, 0x118) = t_code; g_looks = t_code; f_reachOf = NULL;
    PTR(t_arms, 0x30) = (uint8_t *)t_guns; PTR(t_arms, 0x38) = (uint8_t *)(t_guns + n); PTR(g_ent, 0xDC8) = t_brn; PTR(g_ent, 0xDD8) = t_arms; PTR(g_ent, 0xDD0) = t_sens;
    o_brain = 0xDC8; o_guns = 0xDD8; o_sensor = 0xDD0; o_seen = 0x280; o_aim = 0x3A0; o_reach = 0x3D4; o_task = 0xF0; o_whose = 0x398; g_f->gun = NULL; g_f->tGun = g_f->tHas = 0;
}
static void guns_off(void) { PTR(g_ent, 0xDC8) = PTR(g_ent, 0xDD8) = PTR(g_ent, 0xDD0) = NULL; o_brain = o_guns = 0; }
/* ticks of 50 ms till gun i may ask (its 7 is left alone); the state each gun reports is q[]. -1: not within 10 s */
static float t_reachOf(void *g) { return g == (void *)t_gun[0] ? 2600.f : 260.f; }
static float asks_after(int i, const uint32_t *q) { for (int k = 1; k <= 200; k++) { for (int g = 0; g < 3; g++) ASKS(g) = q[g]; pass(50); TICK(); if (ASKS(i) == 7) return k * 0.05f; } return -1; }
static void test_guns(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; f_client = NULL; spawn(0, 0); idle(50, 40); guns_on(2);
    static const uint32_t A[3] = { 7, 7, 2 }, B[3] = { 3, 7, 2 }, C[3] = { 7, 3, 2 }; float t[8];
    ASKS(0) = ASKS(1) = 7; pass(50); TICK(); int one = ASKS(0) == 7 && ASKS(1) == 5; t[0] = asks_after(1, A); t[1] = asks_after(0, A);      /* the hull does not get there: 1.5 s each */
    guns_on(2); asks_after(0, A); t[2] = asks_after(1, B); int back = 1; for (int k = 0; k < 60; k++) { ASKS(0) = 7; ASKS(1) = 3; pass(50); TICK(); back &= ASKS(0) == 5; }       /* the first is on target: 4 s; then the other one, 3 s long */
    t[3] = asks_after(0, C);
    guns_on(2); asks_after(0, A); for (int k = 0; k < 20; k++) { ASKS(0) = 3; ASKS(1) = 7; pass(50); TICK(); } U32(t_gun[0], 0xD0) = 0; t[4] = asks_after(1, B);        /* its target is gone */
    CHECK(one && back && t[0] > 1.4f && t[0] < 1.7f && t[1] > 1.4f && t[1] < 1.7f && t[2] > 3.8f && t[2] < 4.3f && t[3] > 0.9f && t[3] < 1.4f && t[4] > 0.4f && t[4] < 0.7f,
          "two guns that turn the hull, an enemy for each: the first that asks has it for %.2f s, then the other one (%.2f s more after 3); a turn that leads nowhere %.2f s, a gun whose enemy is gone %.2f s", t[2], t[3], t[0], t[4]);
    guns_on(2); asks_after(0, A); PTR(t_brn, 0xF0) = t_brn; ASKS(0) = 3; ASKS(1) = 7; pass(50); TICK(); int free_ = ASKS(1) == 7; for (int k = 0; k < 200; k++) { pass(50); TICK(); } PTR(t_brn, 0xF0) = NULL; t[5] = asks_after(1, B);
    U32(t_gun[0], 0x208) = 1; f->gun = t_gun[0]; ASKS(1) = 7; pass(50); TICK(); free_ &= ASKS(1) == 7; U32(t_gun[0], 0x208) = 2; f->gunHold = 0; ASKS(1) = 7; pass(50); TICK(); free_ &= ASKS(1) == 7; f->gunHold = 4.f;
    f_client = fk_isClient; ASKS(1) = 7; pass(50); TICK(); free_ &= ASKS(1) == 7; f_client = NULL; o_guns = 0; ASKS(1) = 7; pass(50); TICK(); free_ &= ASKS(1) == 7;
    guns_on(1); for (int k = 0; k < 200; k++) { ASKS(0) = 7; pass(50); TICK(); free_ &= ASKS(0) == 7; }
    guns_on(2); U32(t_brn, 0x398) = 1; ASKS(0) = ASKS(1) = 7; pass(50); TICK(); int his = ASKS(0) == 7 && ASKS(1) == 5; asks_after(0, A); t[6] = asks_after(1, B); his &= t[6] > 3.8f && t[6] < 4.3f;
    CHECK(his, "a human player's flyer has the same rule for its two guns: one at a time, %.2f s", t[6]);
    CHECK(free_ && t[5] > 3.8f && t[5] < 4.3f, "its guns are left alone while an order runs (the turn is one, too: the time counts from its end, %.2f s), aimed by a player, on a client, with GunHold=0, with one gun", t[5]);
    /* a gun without an aimer: the engine keeps none in its list (0x825800, 0x825110), but it is asked for */
    { guns_on(3); PTR(t_gun[0], 0xA8) = NULL; int ok = 1; f->gun = t_gun[0]; ASKS(1) = ASKS(2) = 7; pass(50); TICK(); ok &= ASKS(1) == 7 && ASKS(2) == 5 && f->gun == t_gun[1]; PTR(t_gun[1], 0xA8) = NULL; ASKS(2) = 7; pass(50); TICK(); ok &= ASKS(2) == 7 && f->gun == t_gun[2];
      CHECK(ok, "a gun without an aimer is passed over: the hull goes to the next one that asks"); }
    /* its man walks: the hull turns after him at every look */
    { guns_on(2); asks_after(0, A); float got = -1; for (int k = 1; k <= 400 && got < 0; k++) { int turn = k % 20 < 4; ASKS(0) = turn ? 7 : 3; ASKS(1) = 7; PTR(t_brn, 0xF0) = turn ? t_brn : NULL; pass(50); TICK(); if (!turn && ASKS(1) == 7) got = k * 0.05f; } PTR(t_brn, 0xF0) = NULL;
      CHECK(got > 3.8f && got < 5.5f, "the first gun's man walks, the hull turns after him every second: the other gun gets it all the same, after %.2f s", got); }
    { int had[3] = { 0 }; guns_on(3); for (int k = 0; k < 400; k++) { for (int g = 0; g < 3; g++) ASKS(g) = 7; pass(50); TICK(); for (int g = 0; g < 3; g++) had[g] += ASKS(g) == 7; }
      CHECK(had[0] > 100 && had[1] > 100 && had[2] > 100, "three guns take turns: they have the hull in %d, %d and %d of 400 ticks", had[0], had[1], had[2]); }
    { guns_on(2); asks_after(0, A); PTR(t_brn, 0xF0) = t_brn; pass(50); TICK(); PTR(t_brn, 0xF0) = NULL; asks_after(1, B); PTR(t_brn, 0xF0) = t_brn; ASKS(0) = ASKS(1) = 3; for (int k = 0; k < 40; k++) { pass(50); TICK(); } PTR(t_brn, 0xF0) = NULL; float a = asks_after(0, C);
      CHECK(a > 3.8f && a < 4.3f, "the other gun's first turn does not count either: it has the hull for %.2f s after that", a); }
    /* an enemy out of a gun's reach: a point, a man */
    { static uint8_t man[0x100]; uint8_t *g = t_gun[1]; const float *at = &F32(g_ent, ENT_POS); int far_[6]; guns_on(2); f_reachOf = t_reachOf; PTR(g, 0xE0) = man; PTR(g, 0xA0) = PTR(g, 0xB0) = t_brn; memcpy(&F32(man, ENT_POS), at, 12); memcpy(&F32(g, 0xD4), at, 12); F32(g, 0xD4) += 800.f;
      U32(g, 0xD0) = 3; far_[0] = too_far(g_ent, g); U32(g, 0xD0) = 1; far_[1] = too_far(g_ent, g); F32(man, ENT_POS) += 200.f; far_[2] = too_far(g_ent, g); F32(man, ENT_POS + 8) -= 200.f; far_[3] = too_far(g_ent, g); PTR(g, 0xB0) = NULL; far_[4] = too_far(g_ent, g); PTR(g, 0xB0) = t_brn; PTR(g, 0xA0) = NULL; far_[5] = too_far(g_ent, g); PTR(g, 0xB0) = NULL; f_reachOf = NULL; PTR(g, 0xE0) = NULL;
      CHECK(far_[0] && !far_[1] && !far_[2] && far_[3] && !far_[4] && !far_[5], "how far it is to its enemy: in space, to the point on him it aims at if it has one, else to him; a gun without a magazine is not asked (%d %d %d %d %d)", far_[0], far_[1], far_[2], far_[3], far_[4]); }
    { static uint8_t man[0x100]; const float *at = &F32(g_ent, ENT_POS); float out_[2], in_[2], back2[2]; guns_on(2); f_reachOf = t_reachOf; for (int g = 0; g < 2; g++) PTR(t_gun[g], 0xA0) = PTR(t_gun[g], 0xB0) = t_brn;
      PTR(t_gun[0], 0xE0) = man; PTR(t_gun[1], 0xE0) = man; memcpy(&F32(t_gun[1], 0xD4), at, 12); memcpy(&F32(man, ENT_POS), at, 12); F32(t_gun[1], 0xDC) -= 60.f; F32(man, ENT_POS + 8) -= 60.f;
      for (int k = 0; k < 2; k++) {
          float *x = k ? &F32(man, ENT_POS) : &F32(t_gun[1], 0xD4); U32(t_gun[1], 0xD0) = k ? 1 : 2; f->gun = NULL; f->turned = 0;
          *x = at[0] + 800.f; asks_after(0, A); out_[k] = asks_after(1, B); *x = at[0] + 200.f; in_[k] = asks_after(1, B); *x = at[0] + 800.f; back2[k] = asks_after(0, A);
      }
      f_reachOf = NULL; for (int g = 0; g < 2; g++) PTR(t_gun[g], 0xA0) = PTR(t_gun[g], 0xB0) = PTR(t_gun[g], 0xE0) = NULL;
      CHECK(out_[0] < 0 && out_[1] < 0 && in_[0] > 0 && in_[0] < 0.2f && in_[1] > 0 && in_[1] < 0.2f && back2[0] > 0.4f && back2[0] < 0.7f && back2[1] > 0.4f && back2[1] < 0.7f,
            "a gun whose enemy is out of its reach does not get the hull, gets it when he comes near (a point %.2f s, a man %.2f s), gives it up when he is gone (%.2f s, %.2f s)", in_[0], in_[1], back2[0], back2[1]); }
    /* another kind of brain holds none of this */
    { guns_on(2); Sec text = g_text; g_text.p = t_code; g_text.n = sizeof t_code; PTR(t_bvt, 0x118) = t_code + 16; for (int g = 0; g < 2; g++) ASKS(g) = 7; pass(50); TICK(); int ok = ASKS(0) == 7 && ASKS(1) == 7; PTR(t_bvt, 0x118) = t_code; pass(50); TICK(); g_text = text;
      CHECK(ok && ASKS(1) == 5, "the brain of a man, a plane or a helicopter ends before the enemies and the reach of the vehicle's: it is left alone"); }
    { guns_on(2); t_seen[0] = t_aims[0] = t_rec; PTR(t_sens, 0x280) = (uint8_t *)t_seen; PTR(t_sens, 0x288) = (uint8_t *)(t_seen + 1); PTR(t_brn, 0x3A0) = (uint8_t *)t_aims; PTR(t_brn, 0x3A8) = (uint8_t *)(t_aims + 1); float z = F32(g_ent, ENT_POS + 8), got;
      F32(t_rec, 0x30) = z; looked(260.f); F32(t_rec, 0x30) = z - 100.f; got = looked(260.f);
      CHECK(fabsf(got - 240.f) < 0.1f, "after an enemy at exactly its own height the circle round one 100 lower is taken in all the same: %.0f", got);
      float last = got; for (int k = 0; k < 40; k++) last = looked(NAN); PTR(t_brn, 0x3A8) = (uint8_t *)t_aims; for (int k = 0; k < 40; k++) last = looked(NAN); PTR(t_brn, 0x3A8) = (uint8_t *)(t_aims + 1); float again = looked(260.f);
      CHECK(last == got && again == got, "80 looks without an enemy, that write nothing: the circle stays what it was (%.0f), it is not taken in again and again", last); }
    /* how near its brain is to bring it */
    guns_on(2); t_seen[0] = t_aims[0] = t_rec; PTR(t_sens, 0x280) = (uint8_t *)t_seen; PTR(t_sens, 0x288) = (uint8_t *)(t_seen + 1); PTR(t_brn, 0x3A0) = (uint8_t *)t_aims; PTR(t_brn, 0x3A8) = (uint8_t *)(t_aims + 1); F32(t_rec, 0x30) = 60.f;
    float r[7]; r[0] = looked(260.f); r[1] = looked(260.f); t_seen[0] = t_rec2; F32(t_rec, 0x30) = 155.f; r[2] = looked(260.f); r[3] = looked(90.f); r[4] = looked(-1.f); r[6] = looked(0.f);
    U32(t_brn, 0x398) = 1; r[5] = looked(260.f); U32(t_brn, 0x398) = 0; PTR(t_brn, 0x38) = t_rec2; float other = looked(260.f); PTR(t_brn, 0x38) = g_ent;
    CHECK(fabsf(r[0] - 240.f) < 0.1f && r[1] == r[0] && fabsf(r[2] - 230.65f) < 0.1f && fabsf(r[3] - 27.f) < 0.01f && r[4] == -1.f && r[6] == 0 && r[5] == 260.f && other == 260.f,
          "an enemy out of reach (260 in space), 100 lower than it hangs: the circle it goes to is %.0f, at every look; one its sensor has lost: %.0f; a reach shorter than its height: %.0f; no wish, a human player's flyer and every other vehicle stay as they are", r[0], r[2], r[3]);
    guns_off();
}
/* ---- at range (StandOff) ------------------------------------------------------------ */
static float t_long[3]; static float long_reach(void *g) { return t_long[g == (void *)t_gun[0] ? 0 : g == (void *)t_gun[1] ? 1 : 2]; }
static int t_ways; static int fk_way(void *l, void *e) { (void)l; (void)e; t_ways++; return 2; }
static uint8_t t_man[0x100], t_shooter[0x20], t_item[0x1400], t_itemWord[NAME_SIZE * 2];
static void words(const char *a, const char *b)                 /* the tags of what gun 0 is */
{
    const char *w[2] = { a, b }; memset(t_itemWord, 0, sizeof t_itemWord); for (int i = 0; i < 2; i++) { MsString *m = (MsString *)(t_itemWord + i * NAME_SIZE + NAME_STR); m->cap = 15; m->size = w[i] ? strlen(w[i]) : 0; if (w[i]) memcpy(m, w[i], strlen(w[i]) + 1); }
    PTR(t_item, 0x11E0) = t_itemWord; PTR(t_item, 0x11E8) = t_itemWord + NAME_SIZE * 2; PTR(t_gun[0], 0x98) = a ? t_item : NULL; o_itemTags = 0x11E0;
}
static void range_on(int n)
{
    guns_on(n); f_reachOf = long_reach; t_long[0] = 260.f; t_long[1] = 2600.f; t_long[2] = 1400.f; f_way = fk_way; g_okShoots = 1; t_ways = 0; memset(t_shooter, 0, sizeof t_shooter);
    for (int i = 0; i < 3; i++) { PTR(t_gun[i], 0xA0) = PTR(t_gun[i], 0xB0) = t_brn; PTR(t_gun[i], 0xE0) = t_man; PTR(t_gun[i], 0xB8) = t_shooter; U32(t_gun[i], 0xD0) = 0; }
    memcpy(&F32(t_man, ENT_POS), &F32(g_ent, ENT_POS), 12); words(NULL, NULL); g_f->goal[0] = 9000.f; g_f->goal[1] = 0;
}
static void range_off(void) { for (int i = 0; i < 3; i++) PTR(t_gun[i], 0xA0) = PTR(t_gun[i], 0xB0) = PTR(t_gun[i], 0xE0) = PTR(t_gun[i], 0x98) = PTR(t_gun[i], 0xB8) = NULL; o_itemTags = 0; f_reachOf = NULL; U32(g_ch, CH_ORDER) = 0; guns_off(); }
/* on its way, tick by tick of 50 ms: how long the traffic list's answer is what it is now, at most n ticks */
static int lasts(int n) { int now_ = g_f->halt, k = 0; while (k < n) { pass(50); TICK(); if (g_f->halt != now_) break; k++; } return k; }
#define MARCH() (U32(g_ch, CH_ORDER) = 2, pass(50), TICK(), g_f->halt)
static int t_isFoe; static int t_side(const void *a, const void *b, int owner) { (void)a; (void)b; (void)owner; return t_isFoe; }
static void test_range(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; f_client = NULL; spawn(0, 0); idle(50, 40);
    /* on the march */
    { range_on(2); idle(50, 1); U32(t_gun[1], 0xD0) = 1; F32(t_man, ENT_POS) = EX + 2000.f; int go = hk_traffic(NULL, g_ent) == 2 && t_ways == 1, stop = MARCH() && hk_traffic(NULL, g_ent) == 1 && hk_traffic(NULL, t_rec2) == 2 && t_ways == 2; t_shooter[0x14] = 1; int fires = lasts(400); t_shooter[0x14] = 0; int dry = lasts(800), rest_ = lasts(800);
      CHECK(go && stop && fires == 400 && dry >= 299 && dry <= 301 && rest_ >= 98 && rest_ <= 101, "on its way with an enemy in reach: the traffic list tells it to wait, as long as it shoots; %.1f s without a shot and it goes on, %.1f s at least", dry * .05f, rest_ * .05f);
      memset(f->at, 0, sizeof f->at);
      F32(t_man, ENT_POS) = EX + 2700.f; int gone = lasts(100); int still = lasts(200); F32(t_man, ENT_POS) = EX + 2000.f; int back = MARCH(); U32(t_gun[1], 0xD0) = 0; int dead = lasts(100);
      CHECK(gone >= 28 && gone <= 31 && still == 200 && back && dead >= 28 && dead <= 31, "he is out of reach, or dead: on after %.2f and %.2f s", gone * .05f, dead * .05f); }
    { range_on(2); f->tDry = t_clock - 60000; idle(50, 1); U32(t_gun[1], 0xD0) = 1; F32(t_man, ENT_POS) = EX + 2000.f; int ticks = 0, k; for (k = 0; k < 1200; k++) { U32(g_ch, CH_ORDER) = k % 80 == 79 ? 0 : 2; pass(50); TICK(); if (f->halt) ticks++; else if (U32(g_ch, CH_ORDER) && k % 80 > 1) break; }
      CHECK(k >= 298 && k <= 304 && ticks >= 290, "a bot gives it its order again every 4 s: it goes on after the same 15 s without a shot (%.2f s)", k * .05f); }
    { static uint8_t man2[0x100]; range_on(2); f->halt = 0; f->tDry = f->tHalt = t_clock - 60000; memset(f->at, 0, sizeof f->at); memcpy(man2, t_man, sizeof man2); U32(man2, 0xC0) = 7; F32(man2, ENT_POS) = F32(t_man, ENT_POS) = EX + 2000.f; U32(t_gun[1], 0xD0) = 1; t_shooter[0x14] = 1;
      int stop = MARCH(), k = lasts(3000), past = lasts(600); PTR(t_gun[1], 0xE0) = man2; int other = MARCH(); memset(f->at, 0, sizeof f->at); int k2 = 0; for (; k2 < 5000 && f->halt; k2++) { PTR(t_gun[1], 0xE0) = k2 / 40 & 1 ? man2 : t_man; pass(50); TICK(); }
      PTR(t_gun[1], 0xE0) = NULL; U32(t_gun[1], 0xD0) = 0; lasts(1210); PTR(t_gun[1], 0xE0) = t_man; U32(t_gun[1], 0xD0) = 1; int again = MARCH(); t_shooter[0x14] = 0;
      CHECK(stop && k >= 1828 && k <= 1833 && past == 600 && other && k2 >= 3560 && k2 <= 3680 && again, "one that stands whatever hits him: it flies on after %.1f s and does not wait for him again; for another one it does. Its gun goes to and fro between two such ones: %.1f s. A minute later he is new", k * .05f, k2 * .05f);
      memset(f->at, 0, sizeof f->at); f->halt = 0; f->tDry = f->tHalt = t_clock - 60000; idle(1, 50); }
    /* a wreck that goes on as an enemy; and if a gun still aimed at one who is none any more */
    { static uint8_t dead[0x800]; memset(dead, 0, sizeof dead); memcpy(&F32(dead, ENT_POS), &F32(t_man, ENT_POS), 12); U32(dead, 0xC0) = 9; uint8_t *tc = dead + 0x1D0; int kt = g_okTags, end[3], in_[2]; uint32_t ko = o_tags; o_tags = 0x1D0; g_okTags = 1; words("destroyed", NULL);
      PTR(tc, TC_SELF_A) = PTR(tc, TC_SELF_B) = tc; f_relation = t_side; PTR(t_gun[0], 0x98) = NULL;
      for (int i = 0; i < 3; i++) { range_on(2); f->halt = 0; f->tDry = f->tHalt = t_clock - 60000; memset(f->at, 0, sizeof f->at); F32(dead, ENT_POS) = EX + 2000.f; U32(dead, SE_KIND) = i == 2 ? 0 : 3; t_isFoe = 1; PTR(tc, TC_VEC_BEG) = PTR(tc, TC_VEC_END) = NULL; PTR(t_gun[1], 0xE0) = dead; U32(t_gun[1], 0xD0) = 1; t_shooter[0x14] = 1;
          int stop = MARCH(), stays = lasts(200); t_shooter[0x14] = 0; if (i == 1) { words("destroyed", NULL); PTR(t_gun[0], 0x98) = NULL; PTR(tc, TC_VEC_BEG) = t_itemWord; PTR(tc, TC_VEC_END) = t_itemWord + NAME_SIZE; } else t_isFoe = 0; end[i] = stop && stays == 200 ? lasts(280) : -1; }
      for (int i = 0; i < 2; i++) { guns_on(2); f_reachOf = long_reach; t_long[0] = t_long[1] = 2600.f; for (int g = 0; g < 2; g++) { PTR(t_gun[g], 0xA0) = PTR(t_gun[g], 0xB0) = t_brn; PTR(t_gun[g], 0xE0) = dead; U32(t_gun[g], 0xD0) = 1; } PTR(tc, TC_VEC_BEG) = PTR(tc, TC_VEC_END) = NULL; U32(dead, SE_KIND) = 3; t_isFoe = !i; f->gun = NULL; f->turned = 0; PTR(t_gun[0], 0xE0) = t_man; U32(t_gun[0], 0xD0) = 0; static const uint32_t X[3] = { 3, 7, 2 }, Y[3] = { 7, 3, 2 }; asks_after(0, Y); in_[i] = asks_after(1, X) > 0; }
      f_relation = NULL; o_tags = ko; g_okTags = kt;
      CHECK(end[0] >= 28 && end[0] <= 31 && end[1] >= 28 && end[1] <= 31 && end[2] == 280 && in_[0] && !in_[1], "its gun still aims at one who is out of action: nobody's enemy any more, on after %.2f s; a wreck that still counts as an enemy (tag destroyed): %.2f s; what is no unit is not asked; nor does another gun give up the hull for him", end[0] * .05f, end[1] * .05f); }
    /* a claw beside a gun: 6 m from hull to hull, the engine measures 173 units from middle to middle */
    { static const uint32_t X[3] = { 7, 3, 2 }, Y[3] = { 3, 7, 2 }; int got[2]; for (int i = 0; i < 2; i++) { range_on(2); words(i ? "veh_melee" : NULL, NULL); PTR(t_gun[0], 0x98) = t_item; t_long[0] = 120.f; F32(t_man, ENT_POS) = EX + 173.f; U32(t_gun[0], 0xD0) = 1; f->gun = NULL; f->turned = 0; asks_after(1, Y); got[i] = asks_after(0, X) > 0; }
      words(NULL, NULL); CHECK(!got[0] && got[1], "a weapon to strike with is never out of reach for the hull (GEM Melee measures it): the claw gets it, a short gun does not"); }
    { int no[9]; range_on(2); U32(t_gun[1], 0xD0) = 1; F32(t_man, ENT_POS) = EX + 2000.f;
#define FRESH() (f->halt = 0, f->tDry = f->tHalt = t_clock - 60000)
      FRESH(); U32(t_gun[1], 0x208) = 3; no[0] = MARCH(); U32(t_gun[1], 0x208) = 2; FRESH(); U32(t_brn, 0x398) = 1; no[1] = MARCH(); U32(t_brn, 0x398) = 0; FRESH(); f->standOff = 0; no[2] = MARCH(); f->standOff = 1.f;
      FRESH(); words("veh_melee", NULL); no[3] = MARCH(); words(NULL, NULL); FRESH(); f->goal[0] = EX + 200.f; f->goal[1] = EY; no[4] = MARCH(); f->goal[0] = 9000.f; FRESH(); f_client = fk_isClient; no[5] = MARCH(); f_client = NULL;
      FRESH(); U32(t_gun[1], 0xD0) = 2; no[6] = MARCH(); U32(t_gun[1], 0xD0) = 1; FRESH(); U32(g_ch, CH_ORDER) = 1; pass(50); TICK(); no[7] = f->halt; U32(g_ch, CH_ORDER) = 0; pass(50); TICK(); no[8] = f->halt; FRESH(); int yes = MARCH(); f->goal[0] = EX + 200.f; int stays = MARCH();
      int bad = 0; for (int i = 0; i < 9; i++) bad |= no[i] << i; CHECK(!bad && yes && stays, "it does not wait for a target its attack order gave (bits %X: also a human player's, StandOff 0, a melee weapon, 10 m before its goal, a client's, a mere point, a turn on the spot, no order); once it waits, the goal no longer matters", bad); }
    /* the nose while it waits */
    { range_on(2); U32(t_gun[1], 0xD0) = 1; F32(t_man, ENT_POS) = EX; F32(t_man, ENT_POS + 4) = EY + 2000.f; f->halt = 0; f->tDry = f->tHalt = t_clock - 60000; f->noseOn = 1; f->psi = 0.3f; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; ASKS(1) = 5; int on = MARCH(); float keep = f->holdTo; ASKS(1) = 7; f->psi = 0.3f; MARCH(); float to = f->holdTo; ASKS(1) = 5; f->psi = 0.8f; MARCH(); float on2 = f->holdTo; f->psi = 1.56f; MARCH(); F32(t_man, ENT_POS) = EX + 300.f; MARCH(); float stay = f->holdTo;
      float n[4]; f->noseTo = 0; n[0] = held_nose(f); f->halt = 0; n[1] = held_nose(f); f_client = fk_isClient; f->told = 0; n[2] = held_nose(f); f->told = 1; n[3] = held_nose(f); f_client = NULL; f->told = 0;
      CHECK(on && fabsf(keep - 0.3f) < 1e-4f && fabsf(to - 1.5708f) < 1e-3f && fabsf(on2 - 1.5708f) < 1e-3f && fabsf(stay - 1.5708f) < 1e-3f && n[0] == f->holdTo && n[1] == 0 && n[2] == f->psi && n[3] == f->holdTo,
            "while it waits its nose stays where it was (%.2f); its gun's place does not reach him: the nose goes to him, all the way (%.2f), and stays there while the gun follows him alone; on a client it stays as it is until the server has said where it points", keep, to); }
    { range_on(2); f->halt = 1; f->noseOn = 1; f->psi = 1.f; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; static uint8_t mv[0x400]; hk_rail(g_ch, mv, 1); float d1 = atan2f(F32(g_ch, CH_DIR + 4), F32(g_ch, CH_DIR)); f->halt = 0; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; hk_rail(g_ch, mv, 1); float d2 = atan2f(F32(g_ch, CH_DIR + 4), F32(g_ch, CH_DIR)); F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; f->noseOn = 0;
      CHECK(fabsf(d1 - 1.f) < 1e-4f && d2 == 0, "its order ends while it waits: the heading is the nose's, it does not swing back to its path (%.2f, else %.2f)", d1, d2); }
    /* over the net */
    { range_on(2); f->railOn = 1; f->halt = 1; f->holdTo = 2.5f; F32(g_ch, CH_DIR) = 0.6f; F32(g_ch, CH_DIR + 4) = 0.8f; F32(g_ch, CH_SPEED) = 0.05f; U32(g_ch, CH_ORDER) = 3;
#define TELL() ((TellFn)VT(g_ch)[S_TELL])(g_ch, NULL)
#define HEAR() ((TellFn)VT(g_ch)[S_HEAR])(g_ch, NULL)
      TELL(); float l = hypotf(t_sent[0], t_sent[1]), a = atan2f(t_sent[1], t_sent[0]); int same = F32(g_ch, CH_DIR) == 0.6f && F32(g_ch, CH_DIR + 4) == 0.8f; float w[3]; memcpy(w, t_sent, sizeof w); U32(g_ch, CH_ORDER) = 2; TELL(); int plain = t_sent[0] == 0.6f && t_sent[1] == 0.8f && t_sent[2] == 0.05f;
      f_client = fk_isClient; f->halt = 0; f->holdTo = 0; f->psi = 1.f; f->told = 0; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; HEAR(); int under = !f->told && F32(g_ch, CH_DIR) == 0.6f && U32(g_ch, CH_ORDER) == 2; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0;
      int st[4]; for (int i = 0; i < 4; i++) { memcpy(t_sent, w, sizeof w); if (i & 1) t_sent[2] = 0; U32(g_ch, CH_ORDER) = i < 2 ? 2 : 4; f->told = 0; HEAR(); st[i] = (int)U32(g_ch, CH_ORDER); }
      float to = held_nose(f); int keeps = F32(g_ch, CH_DIR) == 1 && F32(g_ch, CH_DIR + 4) == 0; static uint8_t mv2[0x400]; hk_rail(g_ch, mv2, 1); int over = !f->told; t_sent[0] = NAN; HEAR(); int nan_ = !f->told; f_client = NULL; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; F32(g_ch, CH_SPEED) = 0; f->railOn = 0;
      CHECK(fabsf(l - 2.f) < 1e-5f && fabsf(a - 2.5f) < 1e-5f && same && plain && under && fabsf(to - 2.5f) < 1e-5f && keeps && st[0] == 3 && st[1] == 4 && st[2] == 4 && st[3] == 4 && over && nan_,
            "multiplayer: while it waits an order's progress carries where the nose points (%.2f, twice as long), under way the facing as ever; the client turns its nose there, keeps the facing of its path, and waits, too, if it had missed that", a); }
    range_off();
}
static void test_second(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; f_client = NULL; o_rec = 0; spawn(0, 0); idle(16, 40);
    /* {disableBackward}: conquest's scripts take the bit off */
    { uint32_t fl = U32(g_ch, CH_FLAGS); uint8_t *src = flyer_create(), *b = flyer_create(); U32(src, CH_FLAGS) = 0; ((CopyFn)VT(b)[S_COPY])(b, src, 0); int plain = flyer_of(b)->noBack == 0;
      U32(b, CH_FLAGS) |= 0x80; ((CopyFn)VT(b)[S_COPY])(b, src, 0); uint8_t *c = flyer_create(); U32(c, CH_FLAGS) = 0; ((CopyFn)VT(c)[S_COPY])(c, b, 0); int kept = flyer_of(b)->noBack == 0x80 && flyer_of(c)->noBack == 0x80;
      ((DtorFn)VT(c)[S_DTOR])(c, 1); ((DtorFn)VT(b)[S_DTOR])(b, 1); ((DtorFn)VT(src)[S_DTOR])(src, 1);
      f->noBack = 0; U32(g_ch, CH_FLAGS) = 0x40; const float way[] = { 0, 0, 500, 0 }; built(2, way); int own = g_builtFl == 0x40; f->noBack = 0x80; built(2, way); int fwd = g_builtFl == 0x80; U32(g_ch, CH_FLAGS) = 0; idle(16, 1); int again = U32(g_ch, CH_FLAGS) == 0x80; f->noBack = 0; U32(g_ch, CH_FLAGS) = fl;
      CHECK(plain && kept && own && fwd && again, "{disableBackward} of its def holds although a script takes the bit off the chassis: back a tick later, and no path is flown backwards. Without it the unit does what the engine says"); }
    /* a path starts from the nose one sees */
    { const float east[] = { 0, 0, 500, 0 }, west[] = { 0, 0, -500, 0 }; float got[5]; F32(g_ch, CH_FAST) = 0.188f; f->noseOn = 1; f->psi = 0; F32(g_ch, CH_DIR) = -1; F32(g_ch, CH_DIR + 4) = 0; built(2, east); got[0] = g_builtDir[0]; int kept = F32(g_ch, CH_DIR) == -1.f;
      built(2, west); got[1] = g_builtDir[0]; f->vx = 150.f; built(2, east); got[2] = g_builtDir[0]; f->vx = 0; f->noseOn = 0; built(2, east); got[3] = g_builtDir[0]; kept &= F32(g_ch, CH_DIR) == -1.f; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_FAST) = 0;
      CHECK(kept && got[0] == 1.f && got[1] == -1.f && got[2] == -1.f && got[3] == -1.f, "a click corrected at once: the new path starts from the hull's nose, not from the heading of a flight it never made; in full flight, or when that heading is the nearer one, from the heading"); }
    /* a turn for its gun */
    { float got[4]; spawn(0, 0); idle(16, 40); for (int k = 0; k < 4; k++) { f->noseOn = 1; f->psi = 2.f; f->turns = 0; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; f->railOn = k == 1; f->rx = EX; f->ry = EY; f_client = k == 2 ? fk_isClient : NULL; U32(g_ch, CH_ORDER) = k == 3 ? 2 : 1; t_seenDir = 0; t_inTick = note_dir; pass(16); TICK(); t_inTick = NULL; got[k] = t_seenDir; U32(g_ch, CH_ORDER) = 0; f_client = NULL; f->railOn = f->noseOn = 0; }
      CHECK(fabsf(got[0] - 2.f) < 1e-4f && fabsf(got[1] - 2.f) < 1e-4f && got[2] == 0 && got[3] == 0, "a turn for its gun after an order that was cut off: from the nose one sees, the short way round (%.0f deg); a client is told by the server", got[0] / DEG); spawn(0, 0); }
    /* the nose keeps the speed one saw it turn with */
    { float v[3]; f->noseOn = 0; for (int i = 0; i < 40; i++) { float a = i * 0.02f, d[2] = { cosf(a), sinf(a) }, p[2] = { EX, EY }; pass(20); f->settling = 1; f_place(g_ch, p, d, 0); f->settling = 0; } v[0] = f->turn; idle(20, 100); v[1] = f->turn; spawn(0, 0); v[2] = f->turn;
      CHECK(fabsf(v[0] - 1.f) < 0.01f && v[1] == 0 && v[2] == 0, "a heading that turns by %.0f deg/s is known by that speed, at rest and after it was put somewhere by none", v[0] / DEG); }
    { float old[2] = { 1, 0 }, now[2] = { 1, 0 }; f->psi = 1.f; f->psiV = 0; f->noseOn = 1; float v = 0, vd = 0; for (int i = 0; i < 12; i++) { float q = f->psi, u = f->psiV; nose_home(f, old, now, 0.02f); vd = fmaxf(vd, fabsf(0.5f * (u + f->psiV) - (f->psi - q) / 0.02f)); if (f->psiV < v) v = f->psiV; } f->noseOn = 0; f->psiV = 0; f->turn = 3.f; adopt(f, g_ch, g_ent, 0, 0, t_clock); int gone = f->turn == 0; spawn(0, 0); idle(20, 40); float p[2] = { EX, EY }, w[2]; for (int k = 0; k < 2; k++) { f->noseOn = 0; f->turn = k ? 2.f : -2.f; f->yawRate = -f->turn; pass(20); U32(g_ch, CH_ORDER) = 2; f->rV = 0; rail_note(f, g_ch, p, now, 0); rail_fly(f, g_ch, 1, NULL); w[k] = f->psiV; f->noseOn = f->railOn = 0; f->psiV = f->turn = f->yawRate = 0; } U32(g_ch, CH_ORDER) = 0; spawn(0, 0);
      CHECK(gone && w[0] < -1.f && w[1] > 1.f, "an order that comes while the heading still turns: the nose goes on that way (%.1f and %.1f rad/s)", w[0], w[1]); CHECK(v < -1.f && v > -f->yawMax * 1.001f && vd < 0.35f, "the nose on its way back to the engine's heading says how fast it turns (%.0f deg/s, at most %.0f off)", v / DEG, vd / DEG); }
    /* between two orders */
    { float v[3]; int took[2]; for (int k = 0; k < 2; k++) { spawn(0, 0); idle(20, 40); F32(g_ch, CH_FAST) = 0.188f; float d[2] = { 1, 0 }, x = 0; uint32_t q = k ? 50 : 20; for (int i = 0; i < 6000 / (int)q; i++) { x += 0.188f * q; float p[2] = { x, 0 }; pass(q); U32(g_ch, CH_ORDER) = 2; F32(g_ch, CH_SPEED) = 0.188f; TICK(); rail_note(f, g_ch, p, d, 0.188f * q); }
          v[0] = f->vx; took[k] = 0; for (int i = 0; i < 12; i++) { pass(q); U32(g_ch, CH_ORDER) = 0; float s = F32(g_ch, CH_SPEED) * q * 0.9f, p[2] = { EX + s, EY }; t_mvP[0] = p[0]; t_mvP[1] = p[1]; t_mvS = s; t_inTick = slow_step; TICK(); t_inTick = NULL; if (fabsf(f->vx - v[0]) < 0.01f) took[k]++; } v[1 + k] = f->vx; F32(g_ch, CH_FAST) = 0; }
      CHECK(v[0] > 180.f && took[0] == 2 && took[1] == 2 && v[1] < 170.f && v[2] < 150.f, "an order ends in full flight: it flies on for two ticks, the engine needs hardly longer for the next one (%d of 20 ms, %d of 50), then it brakes", took[0], took[1]);
      { spawn(0, 0); idle(20, 40); f->vx = 150.f; f->keepV = 188.f; f->tRail = t_clock; f->noseOn = 1; f->psi = 0.2f; f->psiV = 2.f; f->noseTo = 1.f; F32(g_ch, CH_SPEED) = 0.188f; t_mvP[0] = EX + 3.f; t_mvP[1] = EY; t_mvS = 3.4f; pass(20); t_inTick = slow_step; TICK(); t_inTick = NULL;
        CHECK(f->psi > 0.2f && f->psi < 0.24f && f->psiV < 1.8f && f->psiV > 1.6f && f->vx == 150.f, "its nose turns on meanwhile, slower and slower (%.3f rad after 0.2, %.2f rad/s after 2)", f->psi, f->psiV); }
      /* the nose of a flight that gets one order after the other: no jerk, whatever the next one wants */
      { float worst = 0; for (int k = 0; k < 6; k++) { static const float Q[3] = { .005f, .016f, .05f }; float dt = Q[k % 3], want = k < 3 ? 1.5f : -1.5f, u; f->noseOn = 1; f->psi = 0; f->psiV = 1.f; float e[2] = { 1, 0 };
          for (int i = 0; i < 60; i++) { u = f->psiV; if (i < 5) nose_step(f, 1.5f, dt); else if (i < 8) nose_rest(f, dt); else if (i < 40) nose_step(f, want, dt); else nose_home(f, e, e, dt); float j = fabsf(f->psiV - u) / dt; if (f->noseOn && j > worst) worst = j; } }
        CHECK(worst < 14.f * 180.f * DEG, "one order after the other: the turn of the nose changes by %.0f deg/s^2 at most", worst / DEG); f->noseOn = 0; f->psiV = 0; }
      /* by hand the engine turns the heading faster than NoseRate: the nose comes home all the same, on the turn and by its end */
      { static const float Q[3] = { .005f, .02f, .05f }; int bad = 0, on = 0; float late = 0, rate = 0, over = 0; for (int k = 0; k < 12; k++) { float dt = Q[k % 3], W = (k < 6 ? 312.f : -312.f) * DEG, h = 0, home = -1; f->noseOn = 1; f->psi = (k / 3 % 2 ? 160.f : 40.f) * DEG; f->psiV = 0; f->headV = 0;
          for (float q = 0; q < 2.f; q += dt) { float o[2] = { cosf(h), sinf(h) }, w = q < 1.6f ? W * dt : 0, b = f->psi; h += w; float n[2] = { cosf(h), sinf(h) }; if (!f->noseOn) break; nose_home(f, o, n, dt); float r = fabsf(wrap_pi(f->psi - b - w)) / dt; if (r > rate) rate = r; if (!f->noseOn) home = q; }
          on += f->noseOn; bad += home < 0; if (home > late) late = home; f->noseOn = 1; f->psiV = 540.f * DEG; f->headV = 360.f * DEG; float v = f->psiV; if (k & 1) nose_step(f, f->psi + 3.f, dt); else nose_rest(f, dt); if (f->headV != 0) bad++; if (fabsf(f->psiV) > over) over = fabsf(f->psiV); (void)v; }
        CHECK(!bad && !on && late < 1.6f && rate < 1.01f * f->yawMax && over < 1.01f * f->yawMax, "by hand, the heading turns by 312 deg/s: the nose is home after %.2f s at the latest, at %.0f deg/s beside it at most; let go it turns on by %.0f deg/s at most", late, rate / DEG, over / DEG); f->noseOn = 0; f->psiV = f->headV = 0; }
      /* turned on the spot by hand while it still glides to the end of its order (0), and what a machine that watches makes of it (1): the same keys in its ticks, and between two of them the yaw of the driver's hull, whose nose still swings home. The nose goes along with the keys, however fast they turn, and the hull never goes to and fro */
      { float o[2], b[2]; int back = 0; for (int k = 0; k < 2; k++) { spawn(0, 0); idle(20, 40); f->noseOn = 1; f->psi = 40.f * DEG; f->psiV = f->headV = 0; if (!k) { f->railOn = 1; f->rx = EX + 60.f; f->ry = EY; f->rV = 0; } float h = 0, last, off = 40.f * DEG; b[k] = 0; pass(20); U32(g_ch, CH_MANUAL) = 1; TICK(); last = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT));
          for (int i = 0; i < 100; i++) { pass(20); U32(g_ch, CH_MANUAL) = 1; float g = h, w = 312.f * DEG * .02f; if (k) { off *= .93f; t_spotDir = h + off; spot_key(g_ch); g = h + off; } h += w; t_spotDir = g + w; t_inTick = spot_key; TICK(); t_inTick = NULL;
              float y = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)), r = fabsf(wrap_pi(y - last - w)) / .02f; back += wrap_pi(y - last) < 0; last = y; if (r > b[k]) b[k] = r; o[k] = fabsf(wrap_pi(y - h)); }
          U32(g_ch, CH_MANUAL) = 0; }
        CHECK(o[0] < 0.5f * DEG && o[1] < 1.f * DEG && b[0] < 1.01f * f->yawMax && b[1] < 1.01f * f->yawMax && !back, "turned on the spot at 312 deg/s by hand right after an order, and seen from another machine: the nose goes along and comes home (%.1f and %.1f deg beside the heading after 2 s, against it by %.0f and %.0f deg/s at most, %d quants the wrong way)", o[0] / DEG, o[1] / DEG, b[0] / DEG, b[1] / DEG, back); spawn(0, 0); }
      { float o = 0, h = 0; spawn(0, 0); idle(20, 40);
        for (int i = 0; i < 40; i++) { if (i == 10) { f->railOn = 1; f->rx = EX + 30.f; f->ry = EY; f->rV = 0; } pass(20); U32(g_ch, CH_ORDER) = 1; h += 312.f * DEG * .02f; t_spotDir = h; t_inTick = spot_gun; TICK(); t_inTick = NULL;
            float y = fabsf(wrap_pi(atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)) - h)); if (y > o) o = y; }
        U32(g_ch, CH_ORDER) = 0; spawn(0, 0);
        CHECK(o < .5f * DEG, "it makes room while the engine turns it on the spot: the hull has each turn once and does not swing past the heading (%.2f deg beside it at most)", o / DEG); }
      /* the engine turns it for its gun after the tick: no quant with two turns in one or with none: its nose still swings from the flight and it is at its spot (0) or 30 units before it (1); it makes room in the middle of the turn (2) */
      { float jump[3], hi = -1e9f, lo = 1e9f, off = 0; int rest = 0; for (int k = 0; k < 3; k++) { jump[k] = 0; for (int j = 0; j < 2; j++) { int q = j ? 50 : 5; float W = 120.f * DEG * .001f * q, h = 0, y0 = 0, d0 = 0; spawn(0, 0); idle(q, 40);
            if (k < 2) { f->railOn = f->noseOn = 1; f->psi = f->headV = 0; f->psiV = 1.5f; f->rx = EX + (k ? 30.f : .3f); f->ry = EY; f->rV = 0; }
            for (int i = 0; i < 1500 / q; i++) { if (k == 2 && i == 500 / q) { f->railOn = 1; f->rx = EX + 30.f; f->ry = EY; f->rV = 0; }
                pass(q); U32(g_ch, CH_ORDER) = 1; TICK(); if (!i) h = atan2f(F32(g_ch, CH_DIR + 4), F32(g_ch, CH_DIR)); h += W; t_spotDir = h; spot_gun(g_ch);
                float y = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)), d = wrap_pi(y - y0) / W; y0 = y; if (i > 1 && fabsf(d - d0) > jump[k]) jump[k] = fabsf(d - d0);
                d0 = d; if (i > 900 / q) { if (d > hi) hi = d; if (d < lo) lo = d; } }
            float b = fabsf(wrap_pi(y0 - h)) - W; if (b > off) off = b; U32(g_ch, CH_ORDER) = 0; idle(q, 3000 / q); rest += flyer_settled(f); } }
        CHECK(jump[0] < .6f && jump[1] < .6f && jump[2] < .6f, "the engine turns it for its gun after the tick: from quant to quant the hull's turn changes by %.2f, %.2f and %.2f of one turn at most (1 = a turn too many or none)", jump[0], jump[1], jump[2]);
        CHECK(hi < 1.05f && lo > .95f && off < .5f * DEG && rest == 6, "once its nose is home it turns by %.2f to %.2f of what the engine turns, ends %.2f deg and one quant's turn behind the gun at most and comes to rest (%d of 6)", lo, hi, off / DEG, rest); spawn(0, 0); }
      /* taken over by hand on another machine: the first heading from there is far from the one its own path had here (0) or close to it (1). Either way that is no turn: the nose goes there by itself, what the keys turn after it it has whole */
      { float st[2], o[2]; for (int k = 0; k < 2; k++) { spawn(0, 0); idle(20, 40); f->noseOn = f->railOn = 1; f->psi = f->psiV = f->headV = 0; f->rx = EX + 60.f; f->ry = EY; f->rV = 0; pass(50); U32(g_ch, CH_MANUAL) = 1; TICK(); float y = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)), h = (k ? 5.f : -178.5f) * DEG;
          t_spotDir = h; spot_key(g_ch); pass(50); U32(g_ch, CH_MANUAL) = 1; TICK(); st[k] = fabsf(wrap_pi(atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)) - y));
          for (int i = 0; i < 40; i++) { t_spotDir = h; spot_key(g_ch); h += 200.f * DEG * .05f; pass(50); U32(g_ch, CH_MANUAL) = 1; t_spotDir = h; t_inTick = spot_key; TICK(); t_inTick = NULL; } o[k] = fabsf(wrap_pi(atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)) - h)); U32(g_ch, CH_MANUAL) = 0; }
        CHECK(st[0] < 1.01f * f->yawMax * .05f && st[1] < 1.01f * f->yawMax * .05f && o[0] < DEG && o[1] < DEG, "taken over by hand on another machine: the first heading from there turns the hull by %.1f deg in a quant when it lies 178 off, by %.1f when it lies 5 off; with the keys held for 2 s it is home (%.1f and %.1f beside the heading)", st[0] / DEG, st[1] / DEG, o[0] / DEG, o[1] / DEG); spawn(0, 0); }
      { spawn(0, 0); idle(20, 40); f->noseOn = f->railOn = 1; f->psi = 40.f * DEG; f->psiV = f->headV = 0; f->rx = EX + 60.f; f->ry = EY; f->rV = 0; pass(20); U32(g_ch, CH_MANUAL) = 1; TICK(); float y = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT));
        U32(g_ch, CH_MANUAL) = 0; U32(g_ch, CH_ORDER) = 1; pass(20); TICK(); y = fabsf(wrap_pi(atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)) - y)); U32(g_ch, CH_ORDER) = 0; spawn(0, 0);
        CHECK(y < 1.01f * f->yawMax * .02f, "let go and turned for its gun in the next quant: the nose does not jump (%.1f deg)", y / DEG); }
      /* a client turned for its gun: the server's heading comes every 150 ms, written into the chassis between two ticks. That is no turn: 90 off at once, as after a flight that was cut off (0), or each time 10 to one side or the other (1) */
      { float most[2], end[2]; for (int k = 0; k < 2; k++) { f_client = fk_isClient; spawn(0, 0); idle(50, 40); float W = 6.f * DEG, hs = k ? 0 : 90.f * DEG, y0 = 0, h = 0; most[k] = 0;
          for (int i = 0; i < 36; i++) { pass(50); U32(g_ch, CH_ORDER) = 1; if (i > 1 && i % 3 == 2) { h = hs + W * i + (k ? (i % 2 ? 10.f : -10.f) * DEG : 0); F32(g_ch, CH_DIR) = cosf(h); F32(g_ch, CH_DIR + 4) = sinf(h); }
              TICK(); h = atan2f(F32(g_ch, CH_DIR + 4), F32(g_ch, CH_DIR)) + W; t_spotDir = h; spot_gun(g_ch); float y = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)), d = fabsf(wrap_pi(y - y0)); y0 = y; if (i && d > most[k]) most[k] = d; }
          for (int i = 0; i < 20; i++) { pass(50); U32(g_ch, CH_ORDER) = 1; TICK(); h += W; t_spotDir = h; spot_gun(g_ch); }
          end[k] = fabsf(wrap_pi(atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)) - h)); U32(g_ch, CH_ORDER) = 0; f_client = NULL; }
        float lim = 6.f + f->yawMax * .05f / DEG; spawn(0, 0);
        CHECK(most[0] < lim * 1.02f * DEG && most[1] < lim * 1.02f * DEG && end[0] < 6.5f * DEG && end[1] < 6.5f * DEG, "a client turned for its gun: the server's heading, 90 deg off or 10 to and fro, turns the hull by %.1f and %.1f deg a quant at most (the engine's turn and its own: %.1f), %.1f and %.1f beside it in the end (a quant's turn is 6)", most[0] / DEG, most[1] / DEG, lim, end[0] / DEG, end[1] / DEG); }
      { float w = 0; spawn(0, 0); idle(20, 40); f->noseOn = 1; f->psi = 20.f * DEG; f->psiV = f->headV = 0; float h = 0; for (int i = 0; i < 100; i++) { pass(20); U32(g_ch, CH_MANUAL) = 1; h += 312.f * DEG * .02f; t_spotDir = h; t_inTick = spot_key; TICK(); t_inTick = NULL; }
        U32(g_ch, CH_MANUAL) = 0; idle(20, 50); int off = !f->noseOn; float y0 = atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)); f->railOn = 1; f->rx = EX + 30.f; f->ry = EY; f->rV = 0;
        for (int i = 0; i < 100; i++) { pass(20); TICK(); float y = fabsf(wrap_pi(atan2f(F32(g_ent, ENT_MAT + 4), F32(g_ent, ENT_MAT)) - y0)); if (y > w) w = y; }
        CHECK(off && w < DEG, "turned by hand, let go, and a second later it makes room for another: its nose stays where it is (%.1f deg at most, that is its lean)", w / DEG); spawn(0, 0); }
      int on[2]; float s[2]; for (int k = 0; k < 2; k++) { spawn(0, 0); idle(20, 40); f->vx = 150.f; f->keepV = 188.f; f->tRail = t_clock; f->noseTo = 1.f; if (k) off_rail(f); U32(g_ch, CH_ORDER) = 0; F32(g_ch, CH_SPEED) = 0.188f; t_mvP[0] = EX + 3.f; t_mvP[1] = EY; t_mvS = 3.4f; pass(20); t_inTick = slow_step; TICK(); t_inTick = NULL; on[k] = f->noseOn; s[k] = F32(g_ch, CH_SPEED); }
      CHECK(!on[0] && fabsf(s[0] - 0.188f) < 1e-5f && s[1] < 0.17f, "meanwhile a nose without a heading of its own gets none, and one that was put somewhere brakes at once"); spawn(0, 0); }
    /* at the end of its way it is as high as it will hang there; the whole flight: path_sim */
    { idle(16, 1); int brk = fabsf(f->brk - 130.f) < 0.01f; t_terrain = terr_up; t_up = .6f; t_len = 300.f; Level land; float L[3], top = 280.f + 60.f; Course c = { 240.f, 0, 1, 0, 100.f, 0, 60.f, 1.f, 0, 0, 0, 0, 0, { 0 } };
      L[0] = flight_level(f, &c, 244.f, &land); c.end = 1e9f; L[1] = flight_level(f, &c, 244.f, &land); c.end = 60.f; f->brk = 0; L[2] = flight_level(f, &c, 244.f, &land); f->brk = 130.f; t_terrain = terr_flat;
      CHECK(brk && L[0] > top - 15.f && L[0] < top + 1.f && L[1] < L[0] - 15.f && L[2] > L[0] + 1.f, "3 m short of a goal at the top of a slope, at 5 m/s: %.0f under the height it will hang at there already; flying on over that spot %.0f", top - L[0], top - L[1]); spawn(0, 0); }
    /* the last bit back to its spot */
    { idle(16, 40); f->railOn = 1; f->ry = EY; f->vx = 20.f; f->rx = EX + 9.f; Course a = course_of(f, EX, EY, 1, 0, 60); f->rx = EX + 40.f; Course b = course_of(f, EX, EY, 1, 0, 60); f->railOn = 0; f->vx = 0; CHECK(a.v == 0 && b.v > 0 && b.end == 40.f, "nine units short of its spot it looks round like one that hangs, 40 short like one that flies"); }
    /* the engine asks where its guns would be, turned that way, and names no spot (its shot test, second try) */
    { float hull[4], q[12], off[3], lean = 0; memcpy(hull, t_hull, 16); t_hull[0] = 67.3f; t_hull[1] = 19.5f; t_hull[2] = 26.f; t_hull[3] = 113.8f;
      for (int k = 0; k < 3; k++) { spawn(0, 0); idle(16, 40); float x = 0, s = 0, d[3] = { 1, 0, 0 }; F32(g_ch, CH_FAST) = 0.188f; for (int i = 0; i < 60; i++) { s = fminf(s + 1.6f, 188.f); x += s * .016f; float p[2] = { x, 0 }; pass(16); U32(g_ch, CH_ORDER) = 2; F32(g_ch, CH_SPEED) = s * .001f; TICK(); rail_note(f, g_ch, p, d, s * .016f); }
          if (k == 1) tag("exploded"), pass(16), TICK();
          if (k == 2) { U32(g_ch, CH_MANUAL) = 1; f->leanK = 0.6f; }
          lean = fmaxf(lean, hypotf(F32(g_ent, ENT_MAT + 0x18), F32(g_ent, ENT_MAT + 0x1C)) * f->leanH); d[0] = cosf(f->noseOn ? f->psi : 0); d[1] = sinf(f->noseOn ? f->psi : 0);
          ((FitFn)VT(g_ch)[S_FIT])(g_ch, q, NULL, d); off[k] = hypotf(q[9] - EX, q[10] - EY); U32(g_ch, CH_MANUAL) = 0; U32(g_ch, CH_ORDER) = 0; F32(g_ch, CH_SPEED) = F32(g_ch, CH_FAST) = 0; tag(NULL); }
      memcpy(t_hull, hull, 16); spawn(0, 0);
      CHECK(lean > 8.f && off[0] < 0.05f && off[1] < 0.6f && off[2] < 0.05f, "leaning (its origin %.0f units beside the hull), asked where it would be if it turned: where it is (%.2f units off; falling %.2f, by hand %.2f)", lean, off[0], off[1], off[2]); }
    /* a client: the server's record is its origin, and that swings under the hull */
    { float hull[4]; memcpy(hull, t_hull, 16); t_hull[0] = 67.3f; t_hull[1] = 19.5f; t_hull[2] = 26.f; t_hull[3] = 113.8f; f_client = fk_isClient; o_rec = 0xA90; *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 40); float a = 15.f * DEG, L = f->leanH, s[2]; float *r = &F32(g_ent, 0xA94); r[0] = 300.f - L * sinf(a); r[1] = 50.f; r[2] = 160.f; memset(r + 3, 0, 24); r[10] = cosf(a / 2); r[11] = 0; r[12] = sinf(a / 2); r[13] = 0; *(g_ent + 0xA90) = 1;
      int ok = L > 1.f && net_spot(f, g_ent, s) && fabsf(s[0] - 300.f) < 0.01f && fabsf(s[1] - 50.f) < 0.01f; r[3] = 0.02f; ok &= net_spot(f, g_ent, s) && s[0] > 302.f && s[0] < 304.f; r[3] = 0; f->vx = 100.f; ok &= net_first(f, g_ent) && !net_spot(f, g_ent, s); f->vx = 0; r[10] = r[12] = 0; ok &= !net_spot(f, g_ent, s);
      r[10] = 1; r[0] = 40.f; r[1] = 0; f->railOn = 1; f->rx = 70.f; f->ry = 0; f->rV = f->rV0 = f->rA = f->rW = 0; f->shoved = 1; float x0 = EX, x1; EX += 6.f; pass(16); TICK(); x1 = EX; int back = fabsf(x1 - x0) < 1.5f && f->rx < 41.f && !f->shoved && f->tCorr == t_clock; f->railOn = 0; f->vx = f->vy = 0; *(g_ent + 0xA90) = 0; o_rec = 0; f_client = NULL; memcpy(t_hull, hull, 16); spawn(0, 0);
      CHECK(ok && back, "a client on its last bit: it glides to where the server's hull is, not its origin (it leans: %.0f units beside it), and the netcode's pull is taken back meanwhile", L * sinf(a)); }
}
/* ---- what the third review of 0.7.0 found ------------------------------------------- */
static struct { float x, y, dx, dy; } t_ln; static uint8_t t_seg[0x40], t_el[0x20], t_deq[0x30], t_mv[0x1A8]; static void *t_segVt[8]; static uint8_t *t_els[1];
static void line_dir(void *g, float t, float *o) { (void)g; (void)t; o[0] = t_ln.dx; o[1] = t_ln.dy; }
static void line_pos(void *g, float t, float *o) { t *= F32(g, SG_LEN); o[0] = t_ln.x + t_ln.dx * t; o[1] = t_ln.y + t_ln.dy * t; }
/* the path of an order: one straight piece along +x, flown as far as at */
static void line_on(float x, float len, float at)
{
    t_ln.x = x; t_ln.y = 0; t_ln.dx = 1; t_ln.dy = 0; memset(t_seg, 0, sizeof t_seg); memset(t_el, 0, sizeof t_el); memset(t_mv, 0, sizeof t_mv);
    t_segVt[5] = (void *)line_dir; t_segVt[6] = (void *)line_pos; PTR(t_seg, 0) = (uint8_t *)t_segVt; F32(t_seg, SG_LEN) = len; PTR(t_el, EL_SEG) = t_seg; F32(t_el, EL_STOP) = len; U32(t_el, EL_FLAGS) = EL_END;
    t_els[0] = t_el; PTR(t_deq, 8) = (uint8_t *)t_els; *(size_t *)(t_deq + 0x10) = 1; *(size_t *)(t_deq + 0x18) = 0; *(size_t *)(t_deq + 0x20) = 1; PTR(t_mv, MV_DEQ) = t_deq; F32(t_mv, MV_T) = at / len; F32(t_mv, MV_S) = at;
}
/* a flight along +x under an order of len units, its order is broken off at x = cut; how: 1 it brakes for its goal already, 2 a house it cannot climb in time appears before it, 3 it is still getting faster, 4 a house appears before it when the order has just gone. V, Z: its speed and how fast it climbs at the cut, 1 and 2 quants later; back: how high it gets after the cut */
static float t_cutV[3], t_cutZ[3], t_bend;
static void coast_step(void *ch) { float d[2] = { F32(ch, CH_DIR), F32(ch, CH_DIR + 4) }, b = fmaxf(0, F32(ch, CH_SPEED) - F32(ch, CH_BRAKE) * t_quant), s = b * t_quant, p[2] = { EX + d[0] * s, EY + d[1] * s }; F32(ch, CH_SPEED) = b; if (s > 0) ((MoveFn)VT(ch)[S_MOVE])(ch, p, d, s); }      /* the engine brakes a unit without an order */
static float cut_flight(int how, float len, float cut, float speed, uint32_t q)
{
    Flyer *f = g_f; spawn(0, 0); idle(q, 40); F32(g_ch, CH_FAST) = 0.188f; float d[2] = { 1, 0 }, x = 0, s = speed, up = 0;
    while (x < cut) {
        if (how == 1 && x > cut - s * s / 520.f) s = fmaxf(s - 130.f * q * .001f, 10.f);       /* half of its way to a halt is still to come at the cut */
        if (how == 2 && x + s * q * .001f >= cut) { thing(x + 400.f, 0, 100, 60, 600); f->rescan = 1; }
        if (how == 3) s = fminf(s + 60.f * q * .001f, 188.f);
        x += s * q * .001f; float p[2] = { x, 0 }; pass(q); U32(g_ch, CH_ORDER) = 2; F32(g_ch, CH_SPEED) = s * .001f; TICK(); line_on(0, len, x); f->mv = t_mv; rail_note(f, g_ch, p, d, s * q * .001f); f->mv = NULL;
    }
    if (how == 5) { F32(g_ch, CH_DIR) = cosf(t_bend); F32(g_ch, CH_DIR + 4) = sinf(t_bend); }
    t_cutV[0] = f->vx; t_cutZ[0] = f->vz; U32(g_ch, CH_ORDER) = 0; if (how == 4) { thing(x + 130.f, 0, 40, 60, 600); f->rescan = 1; }
    for (int i = 1; i < 6000 / (int)q; i++) { pass(q); t_inTick = coast_step; TICK(); t_inTick = NULL; if (i < 3) { t_cutV[i] = f->vx; t_cutZ[i] = f->vz; } if (EZ - 160.f > up) up = EZ - 160.f; }
    F32(g_ch, CH_FAST) = 0; return up;
}
/* a bend from the heading t_arc[0] by t_arc[1] */
static float t_arc[2]; static int arc_kind(void *g) { (void)g; return 2; }
static void arc_dir(void *g, float t, float *o) { (void)g; o[0] = cosf(t_arc[0] + t_arc[1] * t); o[1] = sinf(t_arc[0] + t_arc[1] * t); }
static float bend_to(float from, float turn, float at, float lead, float nose, int *left)      /* where the nose goes when it goes on after a wait: the path as far as at, its heading lead further on */
{
    Flyer *f = g_f; Rail r; line_on(0, 200.f * fabsf(turn), 0); t_arc[0] = from; t_arc[1] = turn; t_segVt[2] = (void *)arc_kind; t_segVt[5] = (void *)arc_dir; F32(t_seg, SG_RADIUS) = 200.f; F32(t_mv, MV_T) = at;
    rail_open(t_mv, &r); f->noseOn = 1; f->bend = 1; f->psi = wrap_pi(nose); float a = bend_nose(f, &r, wrap_pi(from + turn * fminf(at + lead, 1.f))); *left = f->bend; f->bend = f->noseOn = 0; return a;
}
static void test_fourth(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; f_client = NULL; o_rec = 0; t_collect = NULL; t_nBox = 0; t_hull[1] = 0;
    /* it goes on after a wait in a bend */
    { int l[9], bad = 0; for (int m = -1; m <= 1; m += 2) for (int w = 0; w < 8; w++) { float o = w * 0.8f, a[9];
          a[0] = bend_to(o, m * 2.f, 0, .02f, o + m * 1.f, &l[0]); a[1] = bend_to(o, m * 2.f, .55f, .02f, o + m * 1.f, &l[1]);       /* in the bend's sweep: it stays; the path's heading has come by: the path has it */
          a[2] = bend_to(o, m * 2.f, 0, .02f, o + m * 2.3f, &l[2]); a[3] = bend_to(o, m * 2.f, 0, .02f, o - m * .5f, &l[3]);         /* past the bend's end: there; before its start: to the path */
          a[4] = bend_to(o, m * 4.5f, 0, 0, o + m * 4.f, &l[4]); a[5] = bend_to(o, m * 4.5f, .9f, .05f, o + m * 3.f, &l[5]);         /* a long bend */
          a[6] = bend_to(o, m * 2.f, .99f, .5f, o + m * 1.5f, &l[6]);                                                                /* at the bend's end */
          float e[7] = { o + m * 1.f, o + m * 1.14f, o + m * 2.f, o + m * .04f, o + m * 4.f, o + m * 4.275f, o + m * 2.f }; int k[7] = { 1, 0, 1, 0, 1, 0, 0 };
          for (int i = 0; i < 7; i++) if (fabsf(wrap_pi(a[i] - e[i])) > 1e-3f || l[i] != k[i]) { bad++; if (bad < 6) printf("    turn %d from %.1f case %d: %.3f not %.3f, left %d\n", m, o, i, wrap_pi(a[i]), wrap_pi(e[i]), l[i]); } }
      line_on(0, 500.f, 0); t_segVt[2] = (void *)fk_no; Rail r; rail_open(t_mv, &r); f->noseOn = 1; f->bend = 1; f->psi = 2.f; float a = bend_nose(f, &r, .3f); int left = f->bend; f->noseOn = 0;
      CHECK(!bad && a == .3f && !left, "it goes on after a wait, its nose on the enemy: in a bend that comes round there the nose stays, past its end it goes to the end, else to the path (%d wrong)", bad); }
    /* the army page: a scene without a terrain */
    { void *land = fk_ground_[3]; f->lift = 0; f->minAlt = 40.f; fk_ground_[3] = NULL; t_terrain = terr_zero; spawn(0, 0); float z0 = EZ; idle(16, 100); float z1 = EZ; fk_ground_[3] = land; t_terrain = terr_flat; spawn(0, 0); float z2 = EZ; settings_default(f);
      CHECK(z0 == 0 && z1 == 0 && fabsf(z2 - 160.f) < 0.01f, "in a picture (a scene without terrain, the army page) it hangs at height %.0f and stays there (%.0f), on a map at its altitude (%.0f)", z0, z1, z2); }
    /* a script puts it somewhere else with another heading, in flight */
    { float p[2] = { 50, 900 }; spawn(0, 0); idle(16, 40); f->noseOn = 1; f->psi = 1.f; f->psiV = 0; f->vx = 150.f; pass(16); TICK(); int on = f->noseOn;
      F32(g_ch, CH_DIR) = 0; F32(g_ch, CH_DIR + 4) = 1; float m[12]; attitude(m, 0, 1, 0, 0); memcpy(&F32(g_ent, ENT_MAT), m, 36); F32(g_ent, ENT_POS) = p[0]; F32(g_ent, ENT_POS + 4) = p[1]; float most = 0;
      for (int i = 0; i < 60; i++) { pass(16); TICK(); float h[2] = { 1, 0 }; heading_of(&F32(g_ent, ENT_MAT), h); float e = fabsf(wrap_pi(atan2f(h[1], h[0]) - 1.5708f)); if (e > most) most = e; }
      CHECK(on && most < 1.f * DEG, "a script puts it somewhere else with another heading while it flies: it has that heading at once (%.1f deg off at most)", most / DEG); }
    /* shot down in a tick in which it has flown its step already, and in a turn */
    { int kt = g_okTags; uint32_t ko = o_tags; g_okTags = 1; o_tags = 0x1D0; float step[2], jolt = 0; tag(NULL); spawn(0, 0); idle(5, 40); for (int i = 0; i < 100; i++) fly(5, 174.f, 1, 0); float x = EX; fly(5, 174.f, 1, 0); step[0] = EX - x; x = EX; tag("exploded"); fly(5, 174.f, 1, 0); step[1] = EX - x; tag(NULL);
      f->fallT = 1.7f; spawn(0, 0); idle(16, 30); f->noseOn = 1; f->psi = 0; f->psiV = 2.f; f->vx = 150.f; f->turn = 2.f; tag("exploded"); float a = 0, w0 = 2.f, end = 0; int n = 0; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0;
      for (; n < 40; n++) { pass(16); TICK(); float b = atan2f(F32(g_ch, CH_DIR + 4), F32(g_ch, CH_DIR)), w = wrap_pi(b - a) / .016f; if (fabsf(w - w0) > jolt) jolt = fabsf(w - w0); w0 = w; a = b; } end = w0;
      CHECK(step[1] < 1.05f * step[0] && step[1] > .9f * step[0] && jolt < .35f && fabsf(end) < 1e-3f && a > .1f && a < .3f, "shot down in the tick in which the keys moved it: one step, not two (%.2f units, before %.2f); in a turn of 115 deg/s: that runs out, %.0f deg more, by %.0f deg/s a tick at most", step[1], step[0], a / DEG, jolt / DEG);
      /* another machine flies it: the heading that came with the last message, in one tick */
      tag(NULL); float w = 0, all = 0; for (int s = -1; s <= 1; s += 2) { spawn(0, 0); idle(16, 30); f->noseOn = 0; f->vx = 150.f; f->turn = s * 45.f; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; a = 0; float sum = 0; tag("exploded");
          for (n = 0; n < 90; n++) { pass(16); TICK(); if (fabsf(f->psiV) > w) w = fabsf(f->psiV); float b = atan2f(F32(g_ch, CH_DIR + 4), F32(g_ch, CH_DIR)); sum += wrap_pi(b - a); a = b; } if (fabsf(sum) > all) all = fabsf(sum); tag(NULL); }
      CHECK(w <= f->yawMax + 1e-3f && all > 10.f * DEG && all < 30.f * DEG, "shot down in a tick whose turn is a jerk (2578 deg/s, a late message): the wreck turns no faster than a nose (%.0f deg/s), %.0f deg more in all", w / DEG, all / DEG);
      settings_default(f); g_okTags = kt; o_tags = ko; spawn(0, 0); }
}
static int rail_done(void *ch, void *mv, int mode) { (void)ch; (void)mv; (void)mode; return 6; }
static int rail_fails(void *ch, void *mv, int mode) { (void)ch; (void)mv; (void)mode; return 5; }
static void test_third(void)
{
    Flyer *f = g_f; settings_default(f); t_terrain = terr_flat; f_client = NULL; o_rec = 0; t_collect = box_collect; float hull[4]; memcpy(hull, t_hull, 16); t_hull[0] = T_LOW; t_hull[1] = 23.f; t_hull[2] = 26.f; t_hull[3] = 114.f; t_nBox = 0;
    /* between two orders */
    { cut_flight(0, 9000, 1500, 188, 50); float a = t_cutV[0] - t_cutV[2]; cut_flight(1, 1530, 1500, 188, 50); float b = t_cutV[0] - t_cutV[2]; float hop = cut_flight(2, 9000, 1500, 188, 50), c = t_cutV[0] - t_cutV[2]; t_nBox = 0; cut_flight(3, 9000, 100, 60, 50); float g = t_cutV[0] - t_cutV[2];
      CHECK(fabsf(a) < 0.01f && b > 11.f && b < 15.f && c > 11.f && c < 15.f && fabsf(g) < 0.01f, "an order ends: for the next two ticks it flies on as fast as it was (%.1f units/s slower, %.1f if it was still getting faster), but goes on braking if it was (%.1f) or if a house ahead is too high for it (%.1f)", a, g, b, c);
      float up = cut_flight(4, 9000, 1500, 188, 50); t_nBox = 0; CHECK(t_cutZ[1] == 0 && t_cutZ[2] == 0 && up > 200.f, "and the height its path asked for stands meanwhile: a house that is suddenly before it counts after that (climbing at %.1f, %.1f units/s; %.0f up in the end)", t_cutZ[1], t_cutZ[2], up);
      CHECK(hop < 5.f, "a house too high for it 300 ahead, its path asks it to climb, the order ends: it will stop before it, so it stays down (%.1f up)", hop);
      t_bend = 1.4f; cut_flight(5, 9000, 480, 140, 50); float q = t_bend + 1.57f; thing(EX + 84.f * cosf(q), EY + 84.f * sinf(q), 30, 30, 800); up = cut_flight(5, 9000, 480, 140, 50); t_nBox = 0;
      CHECK(up < 185.f, "cut off in a bend, a tower beside its way: for the last bit it looks round where it will hang, and comes down again sooner (%.0f up)", up); }
    /* clicked just as it passes over the spot: the path ends in its first step */
    { float at[2]; int st[2]; for (int k = 0; k < 2; k++) { spawn(0, 0); idle(50, 40); f->vx = 100.f; F32(g_ch, CH_SPEED) = 0.1f; f->tMove = t_clock; line_on(EX, 2.f, 0); void *was = (void *)f->o_rail; f->o_rail = k ? rail_fails : rail_done; pass(50); U32(g_ch, CH_ORDER) = 2; st[k] = ((RailFn)VT(g_ch)[S_RAIL])(g_ch, t_mv, 0); f->o_rail = (RailFn)was; at[k] = f->rx - EX; U32(g_ch, CH_ORDER) = 0; f->vx = 0; off_rail(f); }
      CHECK(st[0] == 6 && fabsf(at[0] - 2.f) < 0.01f && st[1] == 5 && at[1] > 8.f, "clicked as it passes over the spot, the order is done in its first step: back to it (%.1f units on); an order that fails there: it comes to a halt (%.1f)", at[0], at[1]); }
    /* held up by a house, a client lets the netcode pull it */
    { float got[2]; for (int k = 0; k < 2; k++) { t_nBox = 0; if (k) thing(160, 0, 40, 60, 900); f_client = fk_isClient; o_rec = 0xA90; *(g_ent + 0xA90) = 0; spawn(0, 0); idle(16, 40); float *r = &F32(g_ent, 0xA94); r[0] = 400.f; r[1] = 0; r[2] = 160.f; memset(r + 3, 0, 24); r[10] = 1; r[11] = r[12] = r[13] = 0; *(g_ent + 0xA90) = 1;
          f->railOn = 1; f->rx = 400.f; f->ry = 0; f->rV = f->rV0 = f->rA = f->rW = 0; f->rescan = 1; idle(16, 3); float x = EX; EX += 6.f; pass(16); TICK(); got[k] = EX - x; f->railOn = 0; f->vx = f->vy = 0; *(g_ent + 0xA90) = 0; o_rec = 0; f_client = NULL; } t_nBox = 0;
      CHECK(got[0] < 3.f && got[1] > 5.f, "a client gliding to where the server's one hangs takes the netcode's pull back (%.1f of 6 units left), but not when a house holds it up (%.1f)", got[0], got[1]); }
    /* what counts at the end of its way is the spot where it will hang */
    { Course c[8]; spawn(0, 0); idle(16, 40); f->vx = 60.f; for (int k = 0; k < 2; k++) { line_on(0, k ? 45.f : 15.f, 0); f->mv = t_mv; c[k] = course_of(f, EX, EY, 1, 0, 60); f->mv = NULL; } int end = fabsf(f->pathEnd[0] - 45.f) < 0.01f;
      f->railOn = 1; f->rx = EX + 9.f; f->ry = EY; f->pathEnd[0] = f->rx + 8.f; f->pathEnd[1] = EY; c[2] = course_of(f, EX, EY, 1, 0, 60); f->rx = EX + 20.f; f->pathEnd[0] = f->rx + 8.f; c[3] = course_of(f, EX, EY, 1, 0, 60);
      f_client = fk_isClient; c[4] = course_of(f, EX, EY, 1, 0, 60); f->pathEnd[0] = f->rx + 16.f; c[5] = course_of(f, EX, EY, 1, 0, 60); f->rx = EX + 30.f; c[6] = course_of(f, EX, EY, 1, 0, 60); f_client = NULL; f->railOn = 0; f->vx = 0;
      CHECK(!c[0].onPath && c[0].v == 0 && c[0].x == 15.f && c[1].onPath && c[1].v > 0 && end, "15 units before the end of its path it looks round where it will hang, 45 before it still like one that flies");
      CHECK(c[2].v == 0 && fabsf(c[2].x - 9.f) < 0.01f && c[3].v > 0 && c[4].v == 0 && fabsf(c[4].x - 28.f) < 0.01f && c[5].v == 0 && fabsf(c[5].x - 20.f) < 0.01f && c[6].v > 0, "gliding the last bit, too; a client from 25 units on, and from the end of its path if the server's one is near that");
      t_terrain = terr_up; t_up = .6f; t_len = 300.f; Course a = { 120.f, 0, 1, 0, 0, 0, 0, 1.f, 0, 0, 0, 0, 0, { 0 } }; Level land; float here = flight_level(f, &a, 72.f, &land), there = flight_level(f, &a, 60.f, &land); t_terrain = terr_flat;
      CHECK(here == there, "on a slope: the ground of that spot, not of the one it is over (%.1f, %.1f)", here, there); spawn(0, 0); }
    /* clicks in quick succession, two selected: a step of each path is flown, then the queue is replaced */
    { float got[5]; for (int k = 0; k < 5; k++) { spawn(0, 0); idle(50, 40); F32(g_ch, CH_RADIUS) = 100.f; F32(g_ch, CH_FAST) = 0.188f; float a = (k == 1 ? 60.f : 6.f) * DEG, p[2] = { 9.f, 0 }, d[2] = { 1, 0 }; f->vx = 188.f; f->tMove = t_clock; pass(50); U32(g_ch, CH_ORDER) = 2; F32(g_ch, CH_SPEED) = k == 2 ? 0.01f : 0.188f; TICK();
          line_on(0, 900.f, 9.f); t_ln.dx = cosf(a); t_ln.dy = sinf(a); f->mv = t_mv; rail_note(f, g_ch, p, d, 9.4f); f->mv = NULL; U32(g_ch, CH_ORDER) = 0; F32(g_ch, CH_DIR) = 1; F32(g_ch, CH_DIR + 4) = 0; for (int i = k == 3 ? 5 : 2; i > 0; i--) pass(50); U32(g_ch, CH_MANUAL) = k == 4;
          built(2, (float[4]){ EX, EY, EX - 900.f, EY + 900.f }); got[k] = atan2f(g_builtDir[1], g_builtDir[0]) / DEG; U32(g_ch, CH_MANUAL) = 0; F32(g_ch, CH_SPEED) = F32(g_ch, CH_FAST) = 0; f->vx = f->vy = 0; off_rail(f); }
      CHECK(fabsf(got[0] - 6.f) < 0.01f && got[1] == 0 && got[2] == 0 && got[3] == 0 && got[4] == 0, "the next click's path starts with the heading the last one had come to (%.1f degrees on); not round a corner (%.0f), nor when it stands (%.0f), nor much later (%.0f), nor by hand (%.0f)", got[0], got[1], got[2], got[3], got[4]); spawn(0, 0); }
    /* nudged towards something taller than it flies */
    { float lim[5]; for (int k = 0; k < 5; k++) { t_nBox = 0; spawn(0, 0); idle(16, 40); if (k == 3) thing(0, 0, 5, 200, 800); else if (k < 4) thing(f->hRad + 45.f, 0, 40, 200, 800); f->vx = 30.f; line_on(0, k == 3 ? 60.f : 15.f, 0); f->mv = t_mv; Course c = course_of(f, EX, EY, 1, 0, 30.f); scan(f, &c, g_ent, 100.f, t_clock); if (k == 1) f->mv = NULL; if (k == 2) f->h = 900.f; lim[k] = climb_speed(f); f->mv = NULL; f->vx = 0; } t_nBox = 0; spawn(0, 0);
      CHECK(lim[0] < 2.f && lim[1] > 1e8f && lim[2] > 1e8f && lim[3] > 1e8f && lim[4] > 1e8f, "nudged 15 units towards something taller: it waits until it is high enough (%.1f units/s); not in the glide after a Stop, nor when it is up already, nor on a longer way for what it is over just now, nor when nothing stands there", lim[0]); }
    { int n[3]; t_terrain = terr_side; spawn(0, 2.f); idle(16, 40); for (int k = 0; k < 3; k++) { Course c = { EX, EY, 1, 0, k == 2 ? 0 : 60.f, 0, k == 0 ? 1e9f : k == 1 ? 100.f : 0, 1.f, 0, 0, 0, 0, 0, { 0 } }; f->nTop = f->nSoil = 0; scan(f, &c, g_ent, 100.f, t_clock); n[k] = f->nSoil; } t_terrain = terr_flat; spawn(0, 0);
      CHECK(!n[0] && n[1] && n[2], "a cliff 38 units beside its way: flying by it counts for nothing (%d), where the way ends it does, as at rest (%d, %d)", n[0], n[1], n[2]); }
    /* an order broken off before a tower: it stops short of it and stays down */
    { float up[6], on = 0, most = 0; for (int k = 0; k < 6; k++) { t_nBox = 0; thing(600.f + 60.f, 0, 60, 60, 800); up[k] = cut_flight(k % 3 == 1, 500, k % 3 == 2 ? 470 : 440, 100, k < 3 ? 50 : 16); on = fmaxf(on, EX); most = fmaxf(most, up[k]); } t_nBox = 0;
      CHECK(most < 5.f && on > 510.f && on < 560.f, "its order is broken off before a tower, it rolls out and hangs %.0f units short of it: up by %.1f, %.1f, %.1f units meanwhile (50 ms a tick), %.1f, %.1f, %.1f (16 ms)", 600.f - on, up[0], up[1], up[2], up[3], up[4], up[5]); }
    { float up[2]; for (int k = 0; k < 2; k++) { t_nBox = 0; spawn(0, 0); for (int i = 0; i < 90; i++) fly(16, 150.f, 1, 0); float s = 150.f; up[k] = 0;
          for (int i = 0; i < 200; i++) { if (!k) s = fmaxf(s - 130.f * .016f, 0); if (i == 35) { thing(EX + 150.f, 0, 40, 60, 600); f->rescan = 1; } if (i > 60) s = 0; fly(16, s > 0 ? s : -1.f, 1, 0); up[k] = fmaxf(up[k], EZ - 160.f); } } t_nBox = 0;
      CHECK(up[0] < 5.f && up[1] > 50.f, "by hand, a tower 110 ahead: braking it looks no further than it will come (%.1f up), flying on at it it climbs (%.0f)", up[0], up[1]); }
    memcpy(t_hull, hull, 16); t_collect = NULL; t_nBox = 0; spawn(0, 0);
}
static void model_test(void)
{
    test_shapes();
    printf("model: flight model and object plumbing on a fake engine\n");
    fake_engine();
    load_ini("?:\\none.ini");
    cfg_log = 0;
    g_ch = flyer_create(); g_ent = PTR(g_ch, CH_ENT); g_f = flyer_of(g_ch);
    test_object(); test_height(); test_over(); test_hand(); test_engine_moves_it(); test_fall(); test_load(); test_list();
    settings_default(g_f); test_settings(); test_ini(); settings_default(g_f); test_height2(); test_hand2(); test_border(); test_fall2(); test_nan(); test_memory(); test_turns(); test_place(); test_lean(); test_refused(); test_wide(); test_nose(); test_keys(); test_record(); test_rates(); test_between(); test_push(); test_guns(); test_range(); test_second(); test_third(); test_fourth(); test_soil_lean(); test_crews(); test_apart();
    ((DtorFn)VT(g_ch)[S_DTOR])(g_ch, 1);
    CHECK(g_live == 0, "all blocks freed");
}

/* every offset of the enum against an instruction of this exe that uses it: opcode bytes + the enum's own value */
static const uint8_t *near_call(const uint8_t *p) { return rel32_target((uint8_t *)p, 1, 5); }
static const uint8_t *tag_ctor(void)                            /* as find_tags: the "tags" action's constructor calls it */
{
    for (size_t i = 0; i + 16 <= g_data.n; i += 8) {
        uint8_t *str = *(uint8_t **)(g_data.p + i), *fn = *(uint8_t **)(g_data.p + i + 8);
        if (!in_rdata(str) || !in_text(fn) || memcmp(str, "tags", 5) || str[-1] != 0) continue;
        for (uint8_t *p = fn; p < fn + 0x80; p++)
            if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05 && in_rdata(rel32_target(p, 3, 7))) { for (int k = 7; k < 0x27; k++) if (p[k] == 0xE8 && in_text(near_call(p + k))) return near_call(p + k); return NULL; }
    }
    return NULL;
}
static void offsets_test(void)
{
    CHECK(!g_so.ok || (g_so.box && g_so.cyl && g_so.sph && g_so.poly && g_so.area), "all five kinds of volumes are known");
    const uint8_t *tick = V_TRACK[S_TICK], *bt = near_call(tick + 12), *rail = V_TRACK[S_RAIL], *load = V_TRACK[S_LOAD], *tc = tag_ctor(), *nm = (const uint8_t *)f_nameCtor;
    const struct { const char *name; const uint8_t *fn; size_t len; const char *op; int nop; uint32_t off; int wide; const char *tail; int nt; } T[] = {
        { "chassis: entity",             rail, 0x2C0, "\x48\x8B\x43", 3, CH_ENT, 1, "", 0 },                       /* mov rax,[rbx+10h] */
        { "chassis: flown by hand",      V_TRACK[21], 0x400, "\x83\x79", 2, CH_MANUAL, 1, "\0\x0F\x95\xC0\xC3", 5 },  /* the engine's own question behind slot 21: cmp dword [rcx+18h],0 ; setne al ; ret */
        { "chassis: velocity",           V_TRACK[S_MOVE], 0x3B0, "\xF3\x0F\x11\x46", 4, CH_VEL, 1, "", 0 },
        { "chassis: event bits",         rail, 0x2C0, "\x83\x4B", 2, CH_EVT, 1, "\x08", 1 },
        { "chassis: facing",             V_TRACK[S_FIT], 0x80, "\xF3\x0F\x10\x51", 4, CH_DIR, 1, "", 0 },
        { "chassis: order state",        bt, 0x60, "\x83\x7F", 2, CH_ORDER, 1, "\0", 1 },
        { "chassis: flags",              bt, 0x240, "\x48\x8D\x8F", 3, CH_FLAGS, 4, "\xF6\x01\x01", 3 },
        { "chassis: brake",              V_TRACK[S_SPEED], 0x400, "\xF3\x0F\x10\x9F", 4, CH_BRAKE, 4, "", 0 },
        { "chassis: speed of a fast move", V_TRACK[45], 0x90, "\x8C\x87", 2, CH_FAST - 8, 4, "", 0 },                    /* mov ecx,[rdi+rax*4+7B0h]: slow, normal, fast */
        { "chassis: turn radius",        V_TRACK[S_BUILD], 0x110, "\xF3\x0F\x10\x9E", 4, CH_RADIUS, 4, "", 0 },
        { "chassis: speed",              V_TRACK[S_AWAKE], 0x40, "\xF3\x0F\x10\x81", 4, CH_SPEED, 4, "", 0 },
        { "chassis: turn speed",         V_TRACK[S_STEP], 0x700, "\xF3\x0F\x10\x87", 4, CH_TURN, 4, "", 0 },
        { "chassis: turns on the spot",  V_TRACK[63], 0x80, "\xC6\x81", 2, CH_PIVOT, 4, "\0", 1 },
        { "chassis: next traffic entry", V_TRACK[71], 0x30, "\x89\x87", 2, CH_ROUTET, 4, "", 0 },
        { "chassis: slope switch",       V_TRACK[81], 0x30, "\x80\xB9", 2, CH_NOSLOPE, 4, "\0", 1 },
        { "chassis: settles",            bt, 0x240, "\x80\xBF", 2, CH_SETTLE, 4, "\0", 1 },
        { "chassis: roll-on bits",       bt, 0x240, "\x48\x8D\x9F", 3, CH_ROLL, 4, "", 0 },
        { "entity: pose",                V_TRACK[S_STEP], 0x700, "\x4C\x8D\x42", 3, ENT_MAT, 1, "", 0 },
        { "entity: position",            V_TRACK[S_FIT], 0x80, "\x48\x83\xC3", 3, ENT_POS, 1, "", 0 },
        { "entity: flags",               tick, 0x40, "\x8B\x90", 2, ENT_FLAGS, 4, "", 0 },
        { "entity: link",                tick + 0x418, 16, "\x48\x8B\xB0", 3, ENT_LINK, 4, "\x83\x7E", 2 },
        { "link: type",                  tick + 0x418, 16, "\x83\x7E", 2, LINK_TYPE, 1, "\x06", 1 },
        { "move: piece",                 rail, 0x80, "\x48\x81\xC7", 3, MV_SEG, 4, "", 0 },
        { "move: place on the piece",    rail, 0x80, "\xF3\x0F\x10\x4F", 4, MV_T - MV_SEG, 1, "", 0 },
        { "move: ring",                  rail, 0x80, "\x4C\x8B\x47", 3, MV_DEQ - MV_SEG, 1, "", 0 },
        { "move: distance flown",        rail, 0xA0, "\xF3\x0F\x5C\x77", 4, MV_S - MV_SEG, 1, "", 0 },
        { "path element: piece",         rail, 0xC0, "\x48\x8B\x49", 3, EL_SEG, 1, "", 0 },
        { "path element: next stop",     rail, 0xC0, "\xF3\x0F\x10\x71", 4, EL_STOP, 1, "", 0 },
        { "path element: flags",         near_call(rail + 0x2C), 0x160, "\xF7\x41", 2, EL_FLAGS, 1, "\0\2\0\0", 4 },          /* test dword [rcx+14h],EL_TURN */
        { "path piece: way",             near_call(rail + 0x2C), 0x160, "\x83\x78", 2, SG_WAY, 1, "\1", 1 },
        { "path piece: length",          near_call(rail + 0x1B0), 0xA0, "\xF3\x0F\x10\x50", 4, SG_LEN, 1, "", 0 },
        { "reader: list",                load, 0x100, "\x49\x8D\x48", 3, RD_KW_VEC, 1, "", 0 },
        { "reader: list end",            load, 0x100, "\x49\x8B\x50", 3, RD_KW_END, 1, "", 0 },
        { "reader: list room",           load, 0x100, "\x48\x3B\x51", 3, RD_KW_CAP - RD_KW_VEC, 1, "", 0 },
        { "token: id",                   load, 0x100, "\x8B\x50", 2, TOK_ID, 1, "\xE8", 1 },
        { "tags: self",                  tc, 0x40, "\x48\x89\x89", 3, TC_SELF_A, 4, "", 0 },
        { "tags: list",                  tc, 0x40, "\x48\x81\xC1", 3, TC_SELF_B, 4, "", 0 },
        { "tags: list begin",            tc, 0x40, "\x48\x89\x41", 3, TC_VEC_BEG - TC_SELF_B, 1, "", 0 },
        { "tags: list end",              tc, 0x40, "\x48\x89\x41", 3, TC_VEC_END - TC_SELF_B, 1, "", 0 },
        { "name: text",                  nm, 0x40, nm && find_bytes((uint8_t *)nm, 0x40, (const uint8_t *)"\x48\x8D\x59", 3) ? "\x48\x8D\x59" : "\x48\x8D\x79", 3, NAME_STR, 1, "", 0 }, /* lea rdi / rbx,[rcx+40h] */
    };
    int bad = 0; char why[200] = "";
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        uint8_t b[24]; int n = T[i].nop; memcpy(b, T[i].op, (size_t)n); memcpy(b + n, &T[i].off, (size_t)T[i].wide); n += T[i].wide; memcpy(b + n, T[i].tail, (size_t)T[i].nt); n += T[i].nt;
        if (!T[i].fn || !in_text(T[i].fn) || !find_bytes((uint8_t *)T[i].fn, T[i].len, b, (size_t)n)) { bad++; snprintf(why + strlen(why), sizeof why - strlen(why), " %s", T[i].name); }
    }
    CHECK(!bad, "%d offsets of the enum are the ones this exe's code uses%s%s", (int)(sizeof T / sizeof T[0]), bad ? ", not:" : "", why);
}

#ifndef FL_NOMAIN                                              /* the simulations in qc\ bring their own */
int main(int argc, char **argv)
{
    if (argc < 2) { model_test(); printf(g_fail ? "SOME FAILED\n" : "ALL OK\n"); return g_fail; }
    HMODULE mod = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!mod) { printf("%s: load failed %lu\nSOME FAILED\n", argv[1], GetLastError()); return 1; }
    printf("finders on %s\n", argv[1]);
    const char *err = find_all((uint8_t *)mod);
    CHECK(!err, "track chassis class, its slots, type list, place function found%s%s", err ? ": " : "", err ? err : "");
    if (!err) offsets_test();
    if (!err) {
        printf("  vtable exe+0x%llX dtor %llX load %llX new %llX copy %llX fit %llX tick %llX\n", EXE_OFF(V_TRACK), EXE_OFF(V_TRACK[S_DTOR]), EXE_OFF(V_TRACK[S_LOAD]),
               EXE_OFF(V_TRACK[S_NEW]), EXE_OFF(V_TRACK[S_COPY]), EXE_OFF(V_TRACK[S_FIT]), EXE_OFF(V_TRACK[S_TICK]));
        printf("  class %llX awake %llX in the air %llX cost %llX path step %llX speed %llX MoveTo %llX slope %llX\n", EXE_OFF(V_TRACK[S_CLASS]), EXE_OFF(V_TRACK[S_AWAKE]), EXE_OFF(V_TRACK[S_DOWN]),
               EXE_OFF(V_TRACK[S_COST]), EXE_OFF(V_TRACK[S_RAIL]), EXE_OFF(V_TRACK[S_SPEED]), EXE_OFF(V_TRACK[S_MOVE]), EXE_OFF(V_TRACK[S_SLOPE]));
        printf("  record exe+0x%llX create %llX head %llX guard %llX op new %llX | place %llX | push %llX isKw %llX tok %llX float %llX | name ctor %llX assign %llX dtor %llX +0x%X | clock %llX quant %llX tags +0x%X%s%s\n",
               EXE_OFF(g_trackRec), EXE_OFF(f_trackCreate), EXE_OFF(g_head), EXE_OFF(g_guard), EXE_OFF(f_opNew), EXE_OFF(f_place), EXE_OFF(f_push), EXE_OFF(f_isKw), EXE_OFF(f_readTok),
               EXE_OFF(f_readFloat), EXE_OFF(f_nameCtor), EXE_OFF(f_nameAssign), EXE_OFF(f_nameDtor), o_name, g_simClk ? EXE_OFF(g_simClk) : 0ull, g_simQ ? EXE_OFF(g_simQ) : 0ull, o_tags, g_tagsWhy ? " tags: " : "", g_tagsWhy ? g_tagsWhy : "");
        const char *nm = strrchr(argv[1], '\\'); nm = nm ? nm + 1 : argv[1];
        const char *so = solids_find();
        CHECK(!so, "collision grid, volumes and shapes found%s%s", so ? ": " : "", so ? so : "");
        if (!so) printf("  grid managers %llX volume refresh %llX\n", EXE_OFF(g_so.mgr), EXE_OFF(g_so.fresh));
        printf("  terrain height %llX water surface %llX scene %llX | entity: skeleton name +0x%X number +0x%X\n", EXE_OFF(f_ground), EXE_OFF(f_surface), EXE_OFF(g_scene), o_skel, o_num);
        struct { const char *exe; unsigned long long vt, fit, tick, load, rec, create, place, ground, surf, scene, rail, speed, move, quant; } K[] = {
            { "call_to_arms.exe",        0x1105E80, 0x8768B0, 0x870F80, 0x873770, 0x14A86B0, 0x871D80, 0x877F50, 0x717590, 0xA61480, 0x15C9668, 0x86FFC0, 0x874DA0, 0x8764E0, 0x158456C },
            { "call_to_arms_ed.exe",     0xF64770,  0x6F2320, 0x6EC9E0, 0x6EF200, 0x1319AC0, 0x6ED7F0, 0x6F39E0, 0x589610, 0x8E1300, 0x14251E8, 0x6EBAA0, 0x6F0870, 0x6F1F60, 0x13DF98C },
            { "call_to_arms_server.exe", 0xE04800,  0x6889A0, 0x683070, 0x685860, 0x1111720, 0x683E70, 0x68A040, 0x52A380, 0x872690, 0x1210B48, 0x6820B0, 0x686E90, 0x6885D0, 0x11CBA5C },
        };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, K[i].exe))
            CHECK(EXE_OFF(V_TRACK) == K[i].vt && EXE_OFF(V_TRACK[S_FIT]) == K[i].fit && EXE_OFF(V_TRACK[S_TICK]) == K[i].tick && EXE_OFF(V_TRACK[S_LOAD]) == K[i].load &&
                  EXE_OFF(g_trackRec) == K[i].rec && EXE_OFF(f_trackCreate) == K[i].create && EXE_OFF(f_place) == K[i].place && EXE_OFF(f_ground) == K[i].ground && EXE_OFF(f_surface) == K[i].surf && EXE_OFF(g_scene) == K[i].scene &&
                  EXE_OFF(V_TRACK[S_RAIL]) == K[i].rail && EXE_OFF(V_TRACK[S_SPEED]) == K[i].speed && EXE_OFF(V_TRACK[S_MOVE]) == K[i].move && g_simQ && EXE_OFF(g_simQ) == K[i].quant,
                  "addresses equal the static read of %s 1.069", K[i].exe);
        CHECK(f_opNew && g_okClock && g_okTags && o_tags == 0x1D0 && o_name == 0x3C8 && o_skel == 0xC8 && o_num == 0xDAA, "engine allocator, battle clock, entity tags (+0x1D0), skeleton name (+0xC8), number (+0xDAA) and chassis name (+0x3C8) found");
        static const struct { const char *exe; unsigned long long heli, run; } A[] = { { "call_to_arms.exe", 0x855D7D, 0x91F742 }, { "call_to_arms_ed.exe", 0x6D146D, 0x79D3B2 }, { "call_to_arms_server.exe", 0x667E3D, 0x731A92 } };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, A[i].exe)) CHECK(g_heliRet && g_runRet && EXE_OFF(g_heliRet) == A[i].heli && EXE_OFF(g_runRet) == A[i].run, "the two questions for a helicopter found");
        static const struct { const char *exe; unsigned long long route, bound, client, area; } B[] = { { "call_to_arms.exe", 0x875400, 0x855A40, 0xC2B7A0, 0x7330B0 }, { "call_to_arms_ed.exe", 0x6F0EF0, 0x6D1130, 0xB3D9F0, 0x5A62A0 }, { "call_to_arms_server.exe", 0x6874F0, 0x667B00, 0x9AF5B0, 0x546520 } };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, B[i].exe)) CHECK(EXE_OFF(V_TRACK[S_ROUTE]) == B[i].route && f_bound && EXE_OFF(f_bound) == B[i].bound && f_client && EXE_OFF(f_client) == B[i].client && f_area && EXE_OFF(f_area) == B[i].area, "traffic list, edge of the map, \"is this a client\" and the ground area found");
        CHECK(o_rec == 0xA90 && g_okOff, "the netcode's spot for a unit (entity +0xA90) and the switch-off flag found");
        static const struct { const char *exe; unsigned long long rel, post; } R[] = { { "call_to_arms.exe", 0xA65320, 0x91B790 }, { "call_to_arms_ed.exe", 0x8E5500, 0x7992B0 }, { "call_to_arms_server.exe", 0x876530, 0x72DA60 } };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, R[i].exe)) CHECK(f_relation && EXE_OFF(f_relation) == R[i].rel && o_brain == 0xDC8 && o_follow == 0x39C && o_group == 0x100 && o_leader == 0xA8 && o_post == 0x130 && o_click == 0x190 && f_noPost && EXE_OFF(f_noPost) == R[i].post, "friend or enemy, a group's leader, its clicked point and the places round it found (entity +0x%X, brain +0x%X and +0x%X, group +0x%X)", o_brain, o_follow, o_group, o_leader);
        CHECK(o_guns == 0xDD8 && o_sensor == 0xDD0 && o_seen == 0x280 && o_aim == 0x3A0 && o_reach == 0x3D4 && o_task == 0xF0 && o_whose == 0x398, "its guns, its sensor and what its brain says about them found (entity +0x%X, +0x%X, brain +0x%X, +0x%X, +0x%X)", o_guns, o_sensor, o_aim, o_reach, o_task);
        static const struct { const char *exe; unsigned long long reach, look; } N[] = { { "call_to_arms.exe", 0x81F660, 0x9A74E0 }, { "call_to_arms_ed.exe", 0x699EA0, 0x827760 }, { "call_to_arms_server.exe", 0x631EE0, 0x7B9860 } };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, N[i].exe)) CHECK(f_reachOf && EXE_OFF(f_reachOf) == N[i].reach && g_looks && EXE_OFF(g_looks) == N[i].look, "how far a gun shoots and the vehicle brain's look for targets found");
        static const struct { const char *exe; unsigned long long slot, waits, goes, way, control; } W[] = { { "call_to_arms.exe", 0x101FE80, 0x90B8AE, 0x90BC9F, 0x8BFC50, 0x9A7FA0 }, { "call_to_arms_ed.exe", 0xE9D6B8, 0x789711, 0x789B8C, 0x73C9E0, 0x828240 }, { "call_to_arms_server.exe", 0xD5B5E0, 0x71D88E, 0x71DC7F, 0x6D1970, 0x7BA320 } };
        int wi = -1; for (int i = 0; i < 3; i++) if (!_stricmp(nm, W[i].exe)) wi = i;
        { const uint8_t *o_ = V_TRACK[S_TELL], *i_ = V_TRACK[S_HEAR], *ob = near_call(o_ + 21), *ib = near_call(i_ + 16);
          CHECK(ob && ib && find_bytes((uint8_t *)ob, 0x60, "\xF3\x0F\x10\x71\x5C", 5) && find_bytes((uint8_t *)ob, 0x60, "\xF3\x0F\x10\x73\x60", 5) && find_bytes((uint8_t *)ob, 0x60, "\xF3\x0F\x10\x73\x34", 5) && find_bytes((uint8_t *)ib, 0x60, "\x44\x89\x47\x5C", 4) && find_bytes((uint8_t *)ib, 0x60, "\x44\x89\x47\x60", 4) && find_bytes((uint8_t *)ib, 0x60, "\x89\x4F\x34", 3),
                "an order's progress: facing x and y, then the speed, written and read by the slots 17 and 18"); }
        if (wi >= 0) CHECK(g_lookSlot && EXE_OFF(g_lookSlot) == W[wi].slot && g_jWay[0] && EXE_OFF(g_jWay[0]) == W[wi].waits && EXE_OFF(g_jWay[1]) == W[wi].goes && EXE_OFF(rel32_target(g_jWay[0], 1, 5)) == W[wi].way && o_itemTags == 0x11E0 && g_okShoots,
                  "at range: the look's slot, the order's two questions to the traffic list, a weapon's tags and \"is shooting\" found");
        /* on disk the list is empty and the guard is 0: the state the dll meets when the launcher loads it */
        CHECK(*g_head == NULL && *g_guard == 0, "type list head is empty and its guard is 0 before the exe has started");
        memset(g_kw, 0, sizeof g_kw); load_ini("?:\\none.ini"); int crews = cfg_crews, nc; cfg_crews = 0; install((uint8_t *)mod, nm);      /* the dll's own start, on this exe's image */
        { const uint8_t *q = find_sig_one(SIG_CRUSH, &nc); CHECK(crews == 1 && !g_crush && q && in_text(rel32_target(q + 8, 1, 5)), "CrewsStay=0: the engine's question stays as it is; 1 without an ini"); }
        cfg_crews = crews; install((uint8_t *)mod, nm);
        static const struct { const char *exe; unsigned long long call, vel; } C[] = { { "call_to_arms.exe", 0x9B08E9, 0x73A2A0 }, { "call_to_arms_ed.exe", 0x831239, 0x5AD430 }, { "call_to_arms_server.exe", 0x7C2C69, 0x54D580 } };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, C[i].exe)) {
            const uint8_t *s = g_crush ? rel32_target(g_crush, 1, 5) : NULL; void *to = NULL; if (s && !in_image((void *)s)) memcpy(&to, s + 6, 8);
            CHECK(g_crush && EXE_OFF(g_crush) == C[i].call && EXE_OFF(f_vel) == C[i].vel && *g_crush == 0xE8 && to == (void *)crush_vel && !memcmp(s, "\xFF\x25\0\0\0\0", 6), "the question that empties guns: its velocity call goes to crush_vel(), %.0f MB away", fabs((double)(s - g_crush)) / 1048576.0); }
        if (wi >= 0) { int calls = 0, kind = 0; void *to[2] = { NULL, NULL };      /* GEM Melee loads later and looks for the one jump to the fire control: it has to be there still, as it was */
            for (const uint8_t *q = g_text.p; q + 5 <= g_text.p + g_text.n; q++) if ((*q == 0xE8 || *q == 0xE9) && EXE_OFF(rel32_target((uint8_t *)q, 1, 5)) == W[wi].control) { calls++; kind = *q; }
            for (int i = 0; i < 2; i++) { const uint8_t *j = g_jWay[i] ? rel32_target(g_jWay[i], 1, 5) : NULL; if (j && !in_image((void *)j) && !memcmp(j, "\xFF\x25\0\0\0\0", 6)) memcpy(&to[i], j + 6, 8); }
            CHECK(g_lookSlot && *g_lookSlot == (void *)hk_look && (const uint8_t *)f_look == g_looks && EXE_OFF(f_way) == W[wi].way && calls == 1 && kind == 0xE9, "at range is in: the brain's look goes through hk_look(), the engine's behind it; the one jump to the fire control is untouched for GEM Melee");
            const uint8_t *q0 = find_sig_one(SIG_WAITS, &nc), *q1 = find_sig_one(SIG_GOES, &nc); for (int i = 0; i < 2; i++) { const uint8_t *c = i ? q1 : q0, *j = c ? rel32_target((uint8_t *)c, 1, 5) : NULL; if (j && !in_image((void *)j) && !memcmp(j, "\xFF\x25\0\0\0\0", 6)) memcpy(&to[i], j + 6, 8); }
            CHECK(to[0] == (void *)hk_traffic && to[1] == (void *)hk_traffic, "both questions to the traffic list go through hk_traffic(), the engine's behind it, also after a second start of this dll"); }
        if (g_crush) {                                          /* GEM Fauna redirects the same call (fauna get out of the way of bigger units) and loads before this dll; the other way round it has to find the call, too */
            uint8_t *c = g_crush, *pad = alloc_near(c), was[5]; void *to = (void *)fk_vel; DWORD o; int32_t r; memcpy(was, c, 5); VelFn own = f_vel;
            int look = c[0] == 0xE8 && !memcmp(c + 5, "\xF3\x0F\x10\x00\x0F\x2E", 6); memcpy(pad, "\xFF\x25\0\0\0\0", 6); memcpy(pad + 6, &to, 8); VirtualProtect(pad, 0x1000, PAGE_EXECUTE_READ, &o);
            r = (int32_t)(pad - (c + 5)); VirtualProtect(c + 1, 4, PAGE_EXECUTE_READWRITE, &o); memcpy(c + 1, &r, 4); VirtualProtect(c + 1, 4, o, &o);
            const char *no = crews_stay(); float v[2][3]; static uint8_t some[0x40]; memset(v, 0x7F, sizeof v); int n0 = g_nFly; static Flyer up_; up_.unit = some + 8; float *a = crush_vel(some, v[0]); g_fly[0] = &up_; g_nFly = 1; float *b = crush_vel(some + 8, v[1]); g_nFly = n0; g_fly[0] = NULL;
            CHECK(look && !no && g_crush == c && (uint8_t *)f_vel == pad && a == v[0] && v[0][0] == 0.1f && b == v[1] && v[1][0] == 0 && v[1][1] == 0 && v[1][2] == 0, "another dll (GEM Fauna) has redirected that call already: it is called through, the crews still hear nothing of a flyer; after this dll the call looks as Fauna wants it");
            VirtualProtect(c + 1, 4, PAGE_EXECUTE_READWRITE, &o); memcpy(c, was, 5); VirtualProtect(c + 1, 4, o, &o); f_vel = own; }
        static const struct { const char *exe; unsigned long long set, find, model, nosync, regrid, save, anim, snd[3], sndNew, sndMove, sndAt; } AF[] = {
            { "call_to_arms.exe",        0x5CFA60, 0x5CF590, 0x717680, 0x855B80, 0x733060, 0x714940, 0xA39F3E, { 0x4DC23D, 0x4E0F9B, 0x72EEB3 }, 0x4E0FC0, 0x77A100, 0x4DC500 },
            { "call_to_arms_ed.exe",     0x43E980, 0x43E450, 0x5897A0, 0x6D1270, 0x5A6250, 0x586AC0, 0x8B9198, { 0x37589D, 0x37A97B, 0x5A1FB5 }, 0x37A9A0, 0x5F01C0, 0 },
            { "call_to_arms_server.exe", 0x3E87B0, 0x3E82E0, 0x52A470, 0x667C40, 0x5464D0, 0x527730, 0x84C013, { 0x2F86DD, 0x2FD43B, 0x542323 }, 0x2FD460, 0x58D440, 0 } };
        static const struct { const char *exe; unsigned long long leave; } SQ[] = { { "call_to_arms.exe", 0x948F30 }, { "call_to_arms_ed.exe", 0x7C79E0 }, { "call_to_arms_server.exe", 0x75B3D0 } };
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, SQ[i].exe)) CHECK(f_leave && EXE_OFF(f_leave) == SQ[i].leave, "airframe: the way out of a squad found");
        for (size_t i = 0; i < 3; i++) if (!_stricmp(nm, AF[i].exe)) {
            CHECK(!g_airOff && EXE_OFF(f_setLocal) == AF[i].set && EXE_OFF(f_boneFind) == AF[i].find && EXE_OFF(f_model) == AF[i].model && EXE_OFF(f_noSync) == AF[i].nosync && EXE_OFF(f_regrid) == AF[i].regrid && o_root == 0xB0 && o_ownName == 0xF0,
                  "airframe: move and find a bone, a unit's model, its root (+0x%X) and own name (+0x%X), the netcode's switch, the grid's refresh found%s%s", o_root, o_ownName, g_airOff ? ": " : "", g_airOff ? g_airOff : "");
            const uint8_t *j = g_animCall && *g_animCall == 0xE8 ? rel32_target(g_animCall, 1, 5) : NULL, *q = g_saveCall && *g_saveCall == 0xE8 ? rel32_target(g_saveCall, 1, 5) : NULL; void *to = NULL, *t2 = NULL;
            if (j && !in_image((void *)j)) memcpy(&to, j + 6, 8);
            if (q && !in_image((void *)q)) memcpy(&t2, q + 6, 8);
            CHECK(EXE_OFF(g_animCall) == AF[i].anim && to == (void *)hk_anim && f_anim && !g_noSave && t2 == (void *)hk_save && EXE_OFF(f_save) == AF[i].save, "airframe: the call behind the animation stage goes through hk_anim(), the one of a unit's save (exe+0x%llX) through hk_save()", EXE_OFF(g_saveCall));
            { int ok = !g_noSound; for (int k = 0; k < 3; k++) { const uint8_t *s = g_sndCall[k], *u = s && *s == 0xE8 ? rel32_target((uint8_t *)s, 1, 5) : NULL; void *h = NULL; if (u && !in_image((void *)u)) memcpy(&h, u + 6, 8); ok &= s && EXE_OFF(s) == AF[i].snd[k] && h == (k == 2 ? (void *)hk_snd_move : (void *)hk_snd_new); }
              CHECK(ok && EXE_OFF(f_sndNew) == AF[i].sndNew && EXE_OFF(f_sndMove) == AF[i].sndMove && (!AF[i].sndAt || EXE_OFF(f_sndAt) == AF[i].sndAt), "airframe: both starts of a sound go through hk_snd_new(), what takes a unit's sounds along through hk_snd_move() (one is moved by exe+0x%llX)%s%s", EXE_OFF(f_sndAt), g_noSound ? ": " : "", g_noSound ? g_noSound : ""); }
            CHECK(!g_noEvent && f_netEffect && f_netGame && o_entDef && o_defSet, "airframe: a script event by its name (exe+0x%llX), also for the clients (exe+0x%llX); a unit's def +0x%X, its script +0x%X", EXE_OFF(f_fire), EXE_OFF(f_netEffect), o_entDef, o_defSet);
        }
        int nk = 0; for (Kw *kw = g_kw; kw && nk <= N_OPT; kw = kw->next) nk += kw->name && kw->id == KW_FIRST + nk;
        CHECK(*g_head == &g_node && *g_guard == INT32_MIN && !strcmp((*g_head)->rec->name, "flyer") && nk == N_OPT, "install(): \"flyer\" stands in this exe's type list, its guard says initialised, %d def words linked", nk);
    }
    printf(g_fail ? "SOME FAILED\n" : "ALL OK\n");
    return g_fail;
}
#endif
#endif
