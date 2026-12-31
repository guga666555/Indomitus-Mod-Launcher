/*
 * GEM Melta 0.1.18  -  cone blast for melta weapons  -  Call to Arms: Gates of Hell 1.069 (GEM engine)
 *
 * A weapon whose set file carries the tag "melta_cone" (+ cone_len_<m>, cone_full_<m>, cone_deg_<N>) fires a cone:
 *   - every unit inside it gets the script event melta_b<band> (0 full power .. 3 scorch); men take all their melta
 *     damage from that event, the blast goes through them and through light cover;
 *   - the ONE real round of the shot is born next to the hard target (a unit on the aim line, else the vehicle / big
 *     creature at the smallest angle off it, else the wall or ground the aim line meets) and is rated at its true
 *     distance: bullet+0xFC = flown distance, which the impact code feeds to the weapon's ProjectileDamageTable;
 *   - with no hard target the round is ended by the engine's own distance limit (bullet+0x100, flag 0x20) at its
 *     first tick, without explosion.
 * One real round because every SpawnBullet call runs the owner's {on fire} script (stage0_report.md).
 *
 * Hooks (both chain with GEM WeaponScript's). SpawnBullet opens a shot: a record on this call's own stack, so a shot
 * fired from a script inside another shot ({on fire}, a band event) has its own record and cannot touch the outer one.
 * Bullet::Launch (called inside SpawnBullet, after {on fire}) has the muzzle point and the velocity the engine really
 * uses: the cone is built there, the round's start is moved, and its distance fields are written while the engine is
 * still inside that round's launch. Back in SpawnBullet the limit is put back (the engine may set its own after the
 * launch) and the events are raised.
 *
 * Read off the three 1.069 exes (Dec 28 2026): SpawnBullet stores the weapon at bullet+0x128 before it calls Launch;
 * after Launch it runs straight to its return (value 1), writing the round's flag word on the way (bits 0x40, 0x80,
 * 0x100 only): the round is alive when SpawnBullet returns, and a launch always means a return of 1.
 *
 * 0.1.8 (Alex, Dec 28 2026: every melta weapon on the cone, scaled): a weapon tag cone_ev_<prefix> gives that weapon its
 *   own events <prefix>0 .. <prefix>3 in place of the ini Event prefix, so the mod's handlers can give an inferno pistol,
 *   a meltagun and a multi-melta their own damage and timing. Letters, digits and _ only; up to 15 prefixes.
 * 0.1.18 (Alex, Dec 30 2026: "tree catch on fire, not bush"): a bush has no volume that stops bullets (bush.inc:
 *   visible / blast / overlap only), so the lines of the blast never met one. FloraSweep=1: five lines fanned across
 *   the cone at muzzle height, each asked a second time WITHOUT the "volumes that stop bullets" flag as far as the
 *   blast gets on it; the plants on them get FloraEvent (up to M_FLORAS a blast).
 * 0.1.17 (Alex, Dec 30 2026: "All flora ... buildings, walls and wrecks still block", "it should ignite flora"): an
 *   entity whose def has one of FloraProps (tree, bush, wheat) never stops a line and gets FloraEvent ("burn", the
 *   vanilla flora handler) when a line of the blast met it. Def props: [entity+0x548] -> def, +0x330 / +0x338 a vector
 *   of 0x60-byte entries, name std::string at +0x40 (the engine's own test, game exe+0x4C1CB0).
 * 0.1.16 (Alex, Dec 30 2026: "i want them owned though even if its friendly fire like any other gun"): own-side victims
 *   get the firer too. Where the engine would refuse his damage (its own check, game exe+0xA65540: same side and
 *   friendlyFire off) the record carries the firer with player "none", which that check lets through.
 * 0.1.15 (Alex, Dec 30 2026, hosted game: no credit with 0.1.14): the record written into the victim had cause 0, and the
 *   engine's script damage (exe+0xA748A0) takes the victim's record only when its cause is set. Now cause 5 = fire, the
 *   one the engine itself writes without a weapon. The log counts the credits written.
 * 0.1.14 (Alex, Dec 30 2026: "do these give credit to the owner of the melta"): KillCredit=1, the firer is written into
 *   each victim's "who hit me last" record right before its band event (melta_credit.h), so the script's damage is his:
 *   kills, veterancy, Kill Reward. Not for a victim of his own side (script damage from a friend would be refused).
 * 0.1.13 (Alex, Dec 30 2026: "fix the baneblade gap"): a unit was in the cone only when the CENTRE of its volumes was
 *   (widened by UnitRadius), so a long hull with its flank in the cone and its centre outside got nothing unless the
 *   aim line itself met it. Now, when the centre is outside, each of its volume positions is asked; the nearest one
 *   inside the cone is what its line is drawn to.
 * 0.1.12 (Alex, Dec 30 2026: "dead and downed men get hit too", "everyone should even friendlies"): no alive test at
 *   all. Every man and unit in the cone has its event, whatever its side or state; the scripts decide what a corpse
 *   or a wreck does with it. Only the firer, what he is aboard and what is aboard that stay out.
 * 0.1.11 (Alex, Dec 30 2026: vehicles in front of the muzzle were not hit): the engine's "in play" bit is clear on a
 *   vehicle without crew, so empty vehicles never had an event. The bit is now asked only of men and creatures
 *   (Terminators, daemons, force fields); a vehicle always has its event, a wreck too.
 * 0.1.10 (Alex, Dec 29 2026: "i dont want a round i want a cone that damages stuff"): Round=0, the real round is ended
 *   at its first tick on EVERY shot; vehicles take their damage from the band events in script. The weapon still fires
 *   normally (AI, ammo, sound). Round=1 = the round as up to 0.1.9.
 * 0.1.9 (Alex, Dec 29 2026: no round into the bare ground, it read as an invisible projectile): RoundAtTerrain=0, terrain
 *   on the aim line no longer takes the round; it goes only to a unit or a prop (wall, building). 1 = as up to 0.1.8.
 * 0.1.7 (Alex, Dec 28 2026: the blast travels at 100 m/s, the round must not land before it): RoundTravels=1, the one real
 *   round is no longer born next to its target. It is born at the muzzle and flies there at its own speed (the weapon's
 *   velocity), so the engine rates it by the distance it really flew. With a man on its line it is born PassMargin past the
 *   last one and slowed so that it arrives at the same moment, never below RoundMinSpeedPct of its speed. It is a real round
 *   in flight: a target that moves away is missed, whoever steps into the line is hit. RoundTravels=0 = delivery as before.
 * 0.1.6 (second editor run, Dec 28 2026): the cone was a point at the muzzle, so a man 4 m ahead and 0.8 m aside was only
 *   just inside. The blast now leaves the muzzle as a column: its half width is at least min(MuzzleRadius, ahead x
 *   tan(MuzzleAngle)) (14 units, 20 degrees), until the cone itself is wider (5.7 m out for 7 degrees). MuzzleRadius=0 = a plain cone.
 * 0.1.5 (first editor run, Dec 28 2026): LightCoverMm=0 is the default and means no prop is burned through (Alex: no
 *   melta through construction); "blast detail" lines in the log say for every unit near the cone why it was hit or not.
 * 0.1.1 to 0.1.4: Astra's four source reviews and a Claude subagent's (_review\gem_melta\review_0.1_astra.md,
 *   review_0.1.1_astra.md, review_0.1.1_claude_subagent.md, review_0.1.2_astra.md, review_0.1.3_astra.md; answers next to them).
 *
 * Engine bindings: the frozen WeaponScript 1.1.25 base (finders by signature on game / editor / server).
 */
#ifndef GEM_NAME
#define GEM_NAME    "GEM Melta"
#define GEM_VERSION "0.1.18"
#define GEM_SECT    L"melta"
#endif
#include "../base/guidance_base.c"
#include "melta_core.h"
#include "melta_credit.h"

#define BUL_FLOWN   0xFC        /* float: distance flown, units */
#define BUL_LIMIT   0x100       /* float: distance limit, live with BULF_LIMIT */
#define BULF_LIMIT  0x20
#define VOL_INFO    0x30        /* volume -> info */
#define INFO_THICK  0x3B0       /* info: six per-face floats, mm (the def {thickness}) */
#define M_QFLAGS    0x146C03    /* terrain, entities, not linked to the owner, no carried items, volumes that stop bullets,
                                   walls solid at openings, cut to the length */
#define M_HITS      192
#define M_CAND      96
#define M_VICT      32
#define M_HARD      8
#define M_FLORAS    24          /* plants one blast can light through the sweep */
#define M_VOLPTS    96          /* volume positions of one unit asked against the cone */
#define M_DEPTH     4           /* blasts inside blasts (a script that fires from a blast's own events) */
#define M_BUDGET    32          /* blasts ONE outermost shot may set off inside itself, all levels together */

#ifndef M_THREAD
#ifndef GEM_TEST
#define M_THREAD()              ((long)GetCurrentThreadId())
#else
#define M_THREAD()              1L      /* the test builds have no windows.h and run on one thread */
#endif
#endif

/* the engine calls of the shot. The fake-engine test (test\melta_glue_test.c) puts its own behind these names. */
#ifndef MELTA_GLUE
#define M_ACTOR_WALK(fn, ctx)   actor_walk(fn, ctx)
#define M_VOL_CENTRE(e, c)      ent_vol_centre(e, c)
#define M_VOL_POINTS(e, o, m)   ent_vol_points(e, o, m)
#define M_CREDIT(f, v)          mk_credit(f, v, g_ownerPl)
#define M_LINK_ROOT(e)          link_root(e)
#define M_FIRE(tag, name, e)    fire_event(tag, name, e)
#define M_FREE_VEC(v)           eng_free_vec(v)
#define M_CAN_FIRE()            (f_evFire != NULL)
#define M_NETGAME()             (!g_isNetGame || g_isNetGame())
#define M_IS_OBJECT(e)          m_is_object(e)
#ifndef GEM_TEST
#define M_IS_ACTOR(e)           is_actor(e)
#define M_OPERABLE(e)           m_operable(e)
#define M_FORCEFIELD(e)         (g_hasProp && g_creature && g_hasProp(e, g_creature))
#define M_FLORA(e)              m_is_flora(e)
#else
#define M_IS_ACTOR(e)           1
#define M_OPERABLE(e)           1
#define M_FORCEFIELD(e)         0
#define M_FLORA(e)              0
#endif
#endif

/* ---- config --------------------------------------------------------------------------- */
static int m_on, m_allowNet, m_logShots;
static char m_tag[48] = "melta_cone", m_event[48] = "melta_b", m_scorch[64] = "";
static double m_upm = 20;                       /* units per metre */
static double m_defLen = 30, m_defFull = 10, m_defDeg = 7, m_b1 = 0.40, m_b2 = 0.75;
static double m_manRadius = 8, m_unitRadius = 40, m_manHeight = 18;
static int m_roundTerrain = 0, m_round = 1;
static double m_lightMm = 0, m_budgetMm = 240, m_standoff = 3, m_pad = 120;
static double m_nearR = 14, m_nearTan = 0.36397023426620234;        /* muzzle column: 14 units, tan(20 deg) */
static int m_travel = 1; static double m_passMargin = 30, m_minShare = 0.2;     /* the round flies from the muzzle */
static int m_maxVictims = 24, m_maxProps = 8, m_maxLines = 48;
static int m_credit = 1, m_creditOn;            /* KillCredit; found in this exe */
static int m_hitCrews = 1;                      /* men aboard / at a gun of ANOTHER unit can be hit when the line to them is clear */
static char m_floraEv[48] = "burn", m_floraProps[8][24]; static int m_nFlora; static unsigned m_floraLit; static int m_floraSweep;
static double m_zeroMm = 0;                     /* what a prop volume without {thickness} counts as, mm */
static int m_haveThick;

static double m_clamp(double v, double lo, double hi) { return !(v >= lo) ? lo : v > hi ? hi : v; }
static void m_read_config(void)
{
    ini_str("Tag", "melta_cone", m_tag, sizeof m_tag);
    ini_str("Event", "melta_b", m_event, sizeof m_event);
    ini_str("ScorchEvent", "", m_scorch, sizeof m_scorch);
    ini_str("FloraEvent", "burn", m_floraEv, sizeof m_floraEv);
    m_floraSweep = ini_int("FloraSweep", 1) != 0;
    { char fl[200]; ini_str("FloraProps", "tree,bush,wheat", fl, sizeof fl); m_nFlora = 0;
      for (char *p = fl; *p && m_nFlora < 8; ) {
          while (*p == ' ' || *p == ',') p++;
          size_t n = strcspn(p, ", ");
          if (n && n < sizeof m_floraProps[0]) { memcpy(m_floraProps[m_nFlora], p, n); m_floraProps[m_nFlora++][n] = 0; }
          p += n;
      } }
    if (!m_tag[0]) snprintf(m_tag, sizeof m_tag, "melta_cone");         /* an emptied key is the default, not "no tag" */
    if (!m_event[0]) snprintf(m_event, sizeof m_event, "melta_b");
    m_upm = m_clamp(ini_int("UnitsPerMetre", 20), 1, 1000);
    m_defLen = m_clamp(ini_int("ConeLength", 30), 1, 500);
    m_defFull = m_clamp(ini_int("ConeFull", 10), 0, m_defLen);
    m_defDeg = m_clamp(ini_int("ConeAngle", 7), 1, 45);
    m_b1 = m_clamp(ini_int("Band1", 40), 0, 100) / 100.0;
    m_b2 = m_clamp(ini_int("Band2", 75), 0, 100) / 100.0;
    if (m_b2 < m_b1) m_b2 = m_b1;
    m_manRadius = m_clamp(ini_int("ManRadius", 8), 0, 200);
    m_unitRadius = m_clamp(ini_int("UnitRadius", 40), 0, 400);
    m_manHeight = m_clamp(ini_int("ManHeight", 18), 0, 100);
    m_lightMm = m_clamp(ini_int("LightCoverMm", 0), 0, 100000);
    m_nearR = m_clamp(ini_int("MuzzleRadius", 14), 0, 200);
    m_nearTan = tan(m_clamp(ini_int("MuzzleAngle", 20), 1, 80) * 0.017453292519943295);
    m_budgetMm = m_clamp(ini_int("BurnBudgetMm", 240), 0, 100000);
    m_standoff = m_clamp(ini_int("Standoff", 3), 1, 100);
    m_pad = m_clamp(ini_int("LimitPad", 120), 1, 2000);
    m_maxVictims = (int)m_clamp(ini_int("MaxVictims", 24), 1, M_VICT);
    m_credit = ini_int("KillCredit", 1) != 0;
    m_maxProps = (int)m_clamp(ini_int("MaxProps", 8), 0, MC_PROPS);
    m_maxLines = (int)m_clamp(ini_int("MaxLines", 48), 1, M_CAND);
    m_hitCrews = ini_int("HitCrews", 1) != 0;
    m_travel = ini_int("RoundTravels", 1) != 0;
    m_roundTerrain = ini_int("RoundAtTerrain", 0) != 0;
    m_round = ini_int("Round", 1) != 0;
    m_passMargin = m_clamp(ini_int("PassMargin", 30), 0, 400);
    m_minShare = m_clamp(ini_int("RoundMinSpeedPct", 20), 1, 100) / 100.0;
    m_zeroMm = m_clamp(ini_int("ZeroThicknessMm", 0), 0, 100000);
    m_allowNet = ini_int("AllowMultiplayer", 0) == 1;                   /* only a plain 1 switches it on */
    m_logShots = g_verbose ? ini_int("LogShots", 20) : 0;
}

/* ---- weapon tags ---------------------------------------------------------------------- */
/* event names by weapon class: [0] = the ini Event prefix; the others come from weapon tags cone_ev_<prefix>, added at
   the first shot of such a weapon. Only touched on the thread that owns the spawn hook. */
#define M_CLASSES 16
typedef struct { char pre[48]; char name[4][56]; EvTag ev[4]; } MEvClass;
static MEvClass m_cls[M_CLASSES]; static int m_ncls = 1, m_clsFull;
static EvTag m_evScorch, m_evFlora;
static void m_class_set(MEvClass *c, const char *pre, size_t len)
{
    memset(c, 0, sizeof *c);
    if (len > sizeof c->pre - 1) len = sizeof c->pre - 1;
    memcpy(c->pre, pre, len);
    for (int i = 0; i < 4; i++) snprintf(c->name[i], sizeof c->name[i], "%s%d", c->pre, i);
}
/* the class of an event prefix, added when new. 0 = the default class: also for an unusable name or a full table */
static int m_class_of(const char *pre, size_t len)
{
    if (len < 1 || len > 40) return 0;
    for (size_t i = 0; i < len; i++) { char ch = pre[i]; if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return 0; }
    for (int k = 0; k < m_ncls; k++) if (strlen(m_cls[k].pre) == len && !memcmp(m_cls[k].pre, pre, len)) return k;
    if (m_ncls >= M_CLASSES) {
        if (!m_clsFull) { m_clsFull = 1; logf_("blast: more than %d event prefixes (weapon tags cone_ev_<prefix>): the others fire the default events", M_CLASSES - 1); }
        return 0;
    }
    m_class_set(&m_cls[m_ncls], pre, len);
    return m_ncls++;
}

static int m_num(const char *s, size_t len, const char *pre, int *out)
{
    size_t pl = strlen(pre);
    if (len <= pl || len > pl + 4 || _strnicmp(s, pre, pl)) return 0;
    int v = 0;
    for (size_t i = pl; i < len; i++) { if (s[i] < '0' || s[i] > '9') return 0; v = v * 10 + (s[i] - '0'); }
    *out = v;
    return 1;
}

/* 1 = a cone weapon; c filled (units). A cone_* tag of 0 means "the ini default".
   The weapon's tags are read at every shot, as the base's own tag test does (no cache: a stuff address comes back as
   another weapon after a map load). */
static int m_cone_of(const uint8_t *stuff, MCone *c, int *cls)
{
    const uint8_t *b = *(const uint8_t *const *)(stuff + g_stuffTagsBeg), *e = *(const uint8_t *const *)(stuff + g_stuffTagsEnd);
    int cone = 0, tlen = 0, tfull = 0, tdeg = 0; size_t tl = strlen(m_tag);
    const char *ev = NULL; size_t evl = 0;
    uint8_t probe;
    if (!b || e <= b || (size_t)(e - b) > TAG_SIZE * 256 || (size_t)(e - b) % TAG_SIZE || !rd_mem(b, &probe, 1) || !rd_mem(e - 1, &probe, 1)) return 0;
    for (const uint8_t *t = b; t < e; t += TAG_SIZE) {
        size_t len; const char *str = tag_str(t, &len);
        if (!str || len > 64) continue;
        if (len == tl && !_strnicmp(str, m_tag, len)) cone = 1;
        else if (m_num(str, len, "cone_len_", &tlen) || m_num(str, len, "cone_full_", &tfull) || m_num(str, len, "cone_deg_", &tdeg)) { }
        else if (len > 8 && !_strnicmp(str, "cone_ev_", 8)) { ev = str + 8; evl = len - 8; }
    }
    if (!cone) return 0;
    *cls = ev ? m_class_of(ev, evl) : 0;
    double len = m_clamp(tlen > 0 ? tlen : m_defLen, 1, 500);
    double full = m_clamp(tfull > 0 ? tfull : m_defFull, 0, len), deg = m_clamp(tdeg > 0 ? tdeg : m_defDeg, 1, 45);
    c->len = len * m_upm; c->full = full * m_upm; c->tanHalf = tan(deg * 0.017453292519943295); c->b1 = m_b1; c->b2 = m_b2;
    c->nearR = m_nearR; c->tanNear = m_nearTan;
    return 1;
}

/* ---- engine reads --------------------------------------------------------------------- */
static int m_fin3(const float *p) { return fabs(p[0]) < 1e7 && fabs(p[1]) < 1e7 && fabs(p[2]) < 1e7; }   /* false for NaN too */

/* thickness of a prop volume in mm; -1 = cannot be read (the walk treats that as a blocker) */
static float m_thick(const uint8_t *vol)
{
    const uint8_t *info = NULL; float t[6], mx = 0;
    if (m_lightMm <= 0) return -1;      /* LightCoverMm=0: no prop is burned through, whatever its thickness */
    if (!m_haveThick || !vol || !rd_mem(vol + VOL_INFO, &info, 8) || !info || !rd_mem(info + INFO_THICK, t, sizeof t)) return -1;
    for (int i = 0; i < 6; i++) { if (!(t[i] >= 0 && t[i] < 1e6f)) return -1; if (t[i] > mx) mx = t[i]; }
    return mx > 0 ? mx : (float)m_zeroMm;           /* a volume whose def has no {thickness} reads 0 */
}

/* alive and in play: the engine's relation call answers 2 for a unit against its own player exactly when that state
   bit is set ([unit+0xDB4] bit 8, read off game exe+0xA653A0). Asking with the FIRER's player would also drop every
   unit of a neutral player (answer 0). */
static int m_operable(const uint8_t *e) { uint8_t own = 0; return rd_mem(e + g_ownerPl, &own, 1) && g_rel(&own, e, 1) == 2; }
static int m_is_object(const void *e) { char cls[96]; return rtti_name(e, cls, sizeof cls) != NULL; }      /* still an engine object */

#ifndef MELTA_GLUE
/* a plant: its def carries one of FloraProps. The answer is kept per def (a map has few flora defs, many plants) */
#define ENT_DEF 0x548
#define DEF_PROPS 0x330
static int m_is_flora(const uint8_t *e)
{
    static const uint8_t *cd[64]; static signed char cr[64]; static int cn;
    const uint8_t *def = NULL, *b = NULL, *en = NULL;
    if (!m_nFlora || !rd_mem(e + ENT_DEF, &def, 8) || !def) return 0;
    for (int i = 0; i < cn; i++) if (cd[i] == def) return cr[i];
    int r = 0;
    if (rd_mem(def + DEF_PROPS, &b, 8) && rd_mem(def + DEF_PROPS + 8, &en, 8) && b && en > b && (size_t)(en - b) <= 0x60 * 64 && !((en - b) % 0x60))
        for (const uint8_t *p = b; p < en && !r; p += 0x60) {
            uint64_t len = 0, cap = 0; char nm[24]; const uint8_t *txt = p + 0x40;
            if (!rd_mem(p + 0x50, &len, 8) || !rd_mem(p + 0x58, &cap, 8) || !len || len >= sizeof nm) continue;
            if (cap > 15 && (!rd_mem(p + 0x40, &txt, 8) || !txt)) continue;
            if (!rd_mem(txt, nm, (size_t)len)) continue;
            nm[len] = 0;
            for (int k = 0; k < m_nFlora; k++) if (!strcmp(nm, m_floraProps[k])) { r = 1; break; }
        }
    if (cn < 64) { cd[cn] = def; cr[cn++] = (signed char)r; }
    return r;
}
#endif

/* one rule for the gather and for the walk: man = the engine's human bit, unit = its unit bit or a "creature" entity
   that is not a man (force field). Whether Terminators / Ogryns carry the human bit is the first thing to look at in
   game (the log line of a blast counts men and other units). */
static int m_class(const uint8_t *e, const uint8_t *owner, const uint8_t *oroot)
{
    uint8_t kind = 0;
    if (e == owner || e == oroot) return MH_SELF;
    const uint8_t *r = M_LINK_ROOT(e);
    if (r && r != e && (r == owner || r == oroot)) return MH_SELF;
    if (!rd_mem(e + ENT_KIND, &kind, 1)) return MH_UNIT;                        /* unreadable: it blocks */
    if (kind & 4) return MH_MAN;
    if (kind & 2) return MH_UNIT;
    if (M_FORCEFIELD(e)) return MH_UNIT;                                        /* force field entity */
    if (M_FLORA(e)) return MH_FLORA;                                            /* 0.1.17: bushes and trees never stop it */
    return MH_PROP;
}

/* may this unit get a blast event: a live man / unit; not the firer, what he is aboard or anything else aboard it.
   A man aboard ANOTHER unit (tank crew, gun crew, riders) is asked like anyone else when HitCrews is on: the line to
   him decides, and inside a hull that line ends at the hull. */
static int m_eligible(const uint8_t *e, const uint8_t *owner, const uint8_t *oroot, int *man)
{
    uint8_t kind = 0; uint32_t fl = 0;
    if (!e || e == owner || e == oroot) return 0;
    if (!rd_mem(e + ENT_KIND, &kind, 1) || !rd_mem(e + ENT_FLAGS, &fl, 4) || !(kind & 6)) return 0;
    if ((fl >> 28) & 1) {
        const uint8_t *r = M_LINK_ROOT(e);
        if (!m_hitCrews || !r || r == e || r == owner || r == oroot) return 0;
    }
    *man = (kind & 4) != 0;
    return 1;
}

static int m_recBox, m_qRefused;        /* since load: entity records without a volume (type 3), query lists refused (log) */

/* ---- what one blast saw, for the log (while LogShots lasts). Filled in m_build, written right after it ---- */
#define M_TRACE 32
typedef struct { const uint8_t *e; const void *by; char why; int a, b; float d, deg, t; } MTrace;
static MTrace m_tr[M_TRACE]; static int m_ntr, m_trOn, m_trLost;
#define M_DEG(tanv)   (atan(tanv) * 57.29577951308232)
static void m_trace(const uint8_t *e, char why, double d, double deg, int a, int b, const void *by, double t)
{
    if (!m_trOn) return;
    if (m_ntr == M_TRACE) { m_trLost++; return; }
    MTrace *x = &m_tr[m_ntr++];
    x->e = e; x->by = by; x->why = why; x->a = a; x->b = b; x->d = (float)d; x->deg = (float)deg; x->t = (float)t;
}
static const char *m_cls_name(int c) { return c == MH_TERRAIN ? "terrain" : c == MH_SELF ? "the firer's own" : c == MH_MAN ? "a man" : c == MH_UNIT ? "a unit" : c == MH_PROP ? "a prop" : "nothing"; }
static void m_ent_text(const void *e, char *out, size_t n)
{
    char cls[96]; float p[3] = { 0, 0, 0 }; uint8_t kind = 0; const char *c = "entity";
    if (!e) { snprintf(out, n, "-"); return; }
#ifndef MELTA_GLUE
    c = rtti_name(e, cls, sizeof cls);
#else
    (void)cls;
#endif
    if (!rd_mem((const uint8_t *)e + ENT_POS, p, 12) || !m_fin3(p)) p[0] = p[1] = p[2] = 0;
    if (!rd_mem((const uint8_t *)e + ENT_KIND, &kind, 1)) kind = 0;
    snprintf(out, n, "%s (kind %d) at (%.0f, %.0f, %.0f)", c ? c : "?", kind, p[0], p[1], p[2]);
}
/* why m_eligible said no (log only, same order of tests): 1 aboard something, 2 the engine's alive test, 3 neither man nor unit, 4 the firer's own, 5 unreadable */
static int m_why_not(const uint8_t *e, const uint8_t *owner, const uint8_t *oroot, int *rel)
{
    uint8_t kind = 0, own = 0; uint32_t fl = 0; *rel = -1;
    if (!e || e == owner || e == oroot) return 4;
    if (!rd_mem(e + ENT_KIND, &kind, 1) || !rd_mem(e + ENT_FLAGS, &fl, 4)) return 5;
    if (!(kind & 6)) return 3;
    if ((fl >> 28) & 1) { const uint8_t *r = M_LINK_ROOT(e); if (!m_hitCrews || !r || r == e || r == owner || r == oroot) return 1; }
    if (g_rel && rd_mem(e + g_ownerPl, &own, 1)) *rel = g_rel(&own, e, 1);
    return 2;
}
static void m_trace_log(const float *pos, const float *vel)
{
    char a[200], b[200];
    double sp = sqrt((double)vel[0]*vel[0] + (double)vel[1]*vel[1] + (double)vel[2]*vel[2]);
    double pitch = sp > 0 ? asin(vel[2] / sp) * 57.29577951308232 : 0, head = atan2(vel[1], vel[0]) * 57.29577951308232;
    logf_("blast detail: muzzle (%.0f, %.0f, %.0f), shot line %.1f deg %s level, heading %.1f deg", pos[0], pos[1], pos[2], fabs(pitch), pitch < 0 ? "below" : "above", head);
    for (int i = 0; i < m_ntr; i++) {
        const MTrace *x = &m_tr[i];
        m_ent_text(x->e, a, sizeof a);
        switch (x->why) {
        case 'h': logf_("blast detail:   hit: %s, band %d, met at %.0f, %.1f deg off the shot line%s", a, x->a, x->d, x->deg, x->b ? "" : " (clear line to its body point, none of its volumes on it)"); break;
        case 'o': logf_("blast detail:   not in the cone: %s (%s), %.0f away, %.1f deg off the shot line", a, x->a ? "man" : "unit", x->d, x->deg); break;
        case 'b': m_ent_text(x->by, b, sizeof b);
                  if (x->a == MH_PROP) logf_("blast detail:   shielded: %s; its line ends at %.0f on a prop %.0f mm thick: %s", a, x->d, x->t, b);
                  else logf_("blast detail:   shielded: %s; its line ends at %.0f on %s: %s", a, x->d, m_cls_name(x->a), b);
                  break;
        case 'p': logf_("blast detail:   out of reach: %s, %.0f away", a, x->d); break;
        case 'n': logf_("blast detail:   not asked: %s, %.0f away: %s (relation answer %d)", a, x->d, x->a == 1 ? "aboard the firer's vehicle, or crews are off, or its vehicle cannot be told"
                        : x->a == 2 ? "not alive / not in play by the engine's own test" : x->a == 3 ? "neither a man nor a unit" : "unreadable", x->b); break;
        case 'c': logf_("blast detail:   line refused (query list): %s", a); break;
        case 'x': if (x->a == MH_PROP) logf_("blast detail:   shot line: ends at %.0f on a prop %.0f mm thick: %s", x->d, x->t, a);
                  else if (x->a) logf_("blast detail:   shot line: ends at %.0f on %s: %s", x->d, m_cls_name(x->a), a);
                  else logf_("blast detail:   shot line: nothing solid up to the reach");
                  break;
        }
    }
    if (m_trLost) logf_("blast detail:   %d more line(s) not shown", m_trLost);
}

/* what the segment from -> to meets, front to back: the M_HITS nearest. *cutp = 1 when the list held more than that:
   what lies behind the last kept hit is then unknown, and the caller must not take the line for clear.
   -1 = the list cannot be trusted at all (absurd size, a broken record, a kind of record unknown here). */
static int m_line(const uint8_t *owner, const uint8_t *oroot, const double *from, const double *to, MHit *h, int *cutp)
{
    __attribute__((aligned(16))) uint8_t ctx[0x100];
    uint8_t *vec[3] = { NULL, NULL, NULL };
    float f[3] = { (float)from[0], (float)from[1], (float)from[2] }, t[3] = { (float)to[0], (float)to[1], (float)to[2] };
    double len = sqrt((to[0] - from[0]) * (to[0] - from[0]) + (to[1] - from[1]) * (to[1] - from[1]) + (to[2] - from[2]) * (to[2] - from[2]));
    int n = 0, cut = 0;
    *cutp = 0;
    memset(ctx, 0, sizeof ctx);
    g_tqInit(ctx, M_QFLAGS, (void *)owner, -1);
    g_tqSeg(ctx, f, t);
    if (g_tqRun(ctx, vec) && (vec[0] || vec[1])) {
        size_t bytes = vec[0] && vec[1] >= vec[0] ? (size_t)(vec[1] - vec[0]) : (size_t)-1;       /* a begin without an end, an end before the begin: no list */
        if (bytes > 0x48 * 4096 || bytes % 0x48) cut = 2;
        else for (uint8_t *r = vec[0]; r + 0x48 <= vec[1]; r += 0x48) {
            int type; MHit x; void *e, *v;
            memset(&x, 0, sizeof x);
            memcpy(&type, r, 4); memcpy(&x.dist, r + 4, 4); memcpy(x.pt, r + 8, 12); memcpy(&e, r + 0x18, 8); memcpy(&v, r + 0x20, 8);
            if (type == 2) continue;                                            /* water: the blast goes over it */
            if (type == 1) x.cls = MH_TERRAIN;
            else if ((type == 3 || type == 4) && e) {                           /* 3 = met without a volume: its thickness is unknown */
                if (type == 3) m_recBox++;
                x.cls = m_class(e, owner, oroot); x.ent = e; x.vol = type == 4 ? v : NULL;
                if (x.cls == MH_PROP) x.thickMm = x.vol ? m_thick(x.vol) : -1;
            } else { cut = 2; break; }                                          /* an entity record without its entity, a kind unknown here */
            if (!(x.dist >= 0 && x.dist <= len + 2.0) || !m_fin3(x.pt)) { cut = 2; break; }     /* not on this segment */
            if (x.cls != MH_SELF && x.dist >= 1.0f && len > 1e-6) {             /* the point must lie where the distance says */
                double tol = 2.0 + 0.01 * x.dist, e2 = 0;
                for (int i = 0; i < 3; i++) { double d = from[i] + (to[i] - from[i]) / len * x.dist - x.pt[i]; e2 += d * d; }
                if (e2 > tol * tol) { cut = 2; break; }
            }
            if (n == M_HITS) { cut = 1; if (!(x.dist < h[n - 1].dist)) continue; n--; }
            int k = n++;                                    /* keep the order by distance */
            while (k > 0 && h[k - 1].dist > x.dist) { h[k] = h[k - 1]; k--; }
            h[k] = x;
        }
    }
    M_FREE_VEC(vec);
    M_FREE_VEC((uint8_t **)(ctx + 0x90));
    if (cut == 2) { m_qRefused++; return -1; }
    *cutp = cut;
    return n;
}

typedef struct { const uint8_t *e; int cls; double dist, offTan, c[3]; } MCand;
typedef struct {
    const uint8_t *owner, *oroot; double apex[3], axis[3]; const MCone *cone;
    MCand cand[M_CAND]; int n, dropped;
} MGather;

static int m_gather_cb(const uint8_t *e, void *ctx)
{
    MGather *g = ctx; float p[3], c[3]; int man = 0;
    if (!rd_mem(e + ENT_POS, p, 12)) return 0;
    double rad = m_unitRadius > m_manRadius ? m_unitRadius : m_manRadius, th = g->cone->tanHalf;
    double wide = rad + 200;                                                            /* 200: body point against origin */
    double v[3] = { p[0] - g->apex[0], p[1] - g->apex[1], p[2] - g->apex[2] };
    double ax = v[0]*g->axis[0] + v[1]*g->axis[1] + v[2]*g->axis[2], d2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
    if (!(d2 <= (g->cone->len + wide) * (g->cone->len + wide)) || ax < -wide) return 0;               /* rough: out of reach, or behind */
    double perp2 = d2 - ax * ax, lim = (ax > 0 ? ax : 0) * th + rad + 200 * sqrt(1 + th * th);       /* the 200 may lie along the axis as well as across it */
    if (perp2 > lim * lim) return 0;                                                                /* rough: far off to the side */
    if (m_trOn && !m_eligible(e, g->owner, g->oroot, &man)) { int rel, why = m_why_not(e, g->owner, g->oroot, &rel); if (why != 4) m_trace(e, 'n', sqrt(d2), 0, why, rel, NULL, 0); }
    if (!m_eligible(e, g->owner, g->oroot, &man)) return 0;
    if (!M_VOL_CENTRE(e, c) || !m_fin3(c)) { memcpy(c, p, 12); if (man) c[2] += (float)m_manHeight; }
    MCand k; k.e = e; k.cls = man ? MH_MAN : MH_UNIT; k.c[0] = c[0]; k.c[1] = c[1]; k.c[2] = c[2];
    if (!man && !mc_inside(g->cone, g->apex, g->axis, k.c, m_unitRadius, &k.dist, &k.offTan)) {       /* 0.1.13: a long hull, its centre outside */
        static float pts[M_VOLPTS][3]; int np = M_VOL_POINTS(e, pts, M_VOLPTS); double best = 1e30, bd, bt;
        for (int i = 0; i < np; i++) {
            double q[3] = { pts[i][0], pts[i][1], pts[i][2] };
            if (mc_inside(g->cone, g->apex, g->axis, q, m_unitRadius, &bd, &bt) && bd < best) { best = bd; k.c[0] = q[0]; k.c[1] = q[1]; k.c[2] = q[2]; }
        }
    }
    if (m_trOn && !mc_inside(g->cone, g->apex, g->axis, k.c, man ? m_manRadius : m_unitRadius, &k.dist, &k.offTan)) {
        double u[3] = { c[0] - g->apex[0], c[1] - g->apex[1], c[2] - g->apex[2] };
        double ua = u[0]*g->axis[0] + u[1]*g->axis[1] + u[2]*g->axis[2], ul = u[0]*u[0] + u[1]*u[1] + u[2]*u[2], up = ul - ua * ua;
        m_trace(e, 'o', sqrt(ul), atan2(up > 0 ? sqrt(up) : 0, ua) * 57.29577951308232, man, 0, NULL, 0);
    }
    if (!mc_inside(g->cone, g->apex, g->axis, k.c, man ? m_manRadius : m_unitRadius, &k.dist, &k.offTan)) return 0;
    if (g->n == M_CAND) { g->dropped++; if (!(k.dist < g->cand[M_CAND - 1].dist)) return 0; g->n--; }      /* the nearest stay */
    int i = g->n++;
    while (i > 0 && g->cand[i - 1].dist > k.dist) { g->cand[i] = g->cand[i - 1]; i--; }
    g->cand[i] = k;
    return 0;
}

/* ---- the shot ------------------------------------------------------------------------- */
typedef struct {
    int built;                          /* the cone was built in this shot's Bullet::Launch */
    int fielded;                        /* the round's distance fields are written */
    int extra;                          /* more rounds of the same weapon launched in this shot: they flew as they were */
    const uint8_t *owner, *oroot, *stuff; MCone cone;       /* oroot: what the firer is aboard (himself when on foot) */
    uint8_t *bullet;
    MVictim v[M_VICT]; int nv;          /* event recipients, by entry distance */
    MVictim hard[M_HARD]; int nh;       /* reached units that are not men: who may take the round */
    const void *props[MC_PROPS]; int np;
    const void *flora[M_FLORAS]; int nfl;        /* plants met by the sweep */
    int target;                         /* 0 none, 1 axis stop, 2 a hard unit */
    int cut;                            /* candidates or lines left out */
    float flown, limit; double dist;
    double speedK;                      /* share of its speed the travelling round flies at */
    int cls;                            /* event class of the weapon (m_cls) */
} MShot;
/* The open blasts, one record per nesting level. Static on purpose: should the engine ever unwind past one of these
   calls (an exception caught further up), what stays behind points here and never into a dead stack frame. */
static MShot m_shots[M_DEPTH];
static MShot *m_cur;                    /* the shot whose SpawnBullet is running. NULL = none */
static int m_depth;                     /* SpawnBullet calls inside each other right now */
static int m_inner;                     /* blasts set off inside the outermost shot so far */
static volatile long m_owner;           /* the thread inside the spawn hook, 0 = none */
static uintptr_t m_top;                 /* stack address of the outermost of those calls */
static MHit m_hits[M_HITS];             /* scratch of m_build: no script runs inside it, so it is never re-entered */

/* the plants on one line, bullet-proof or not, up to `reach` along it. Reads the list only: type, distance, entity */
static void m_flora_line(MShot *s, const uint8_t *owner, const double *from, const double *dir, double reach)
{
    __attribute__((aligned(16))) uint8_t ctx[0x100];
    uint8_t *vec[3] = { NULL, NULL, NULL };
    float f[3] = { (float)from[0], (float)from[1], (float)from[2] }, t[3] = { (float)(from[0] + dir[0] * reach), (float)(from[1] + dir[1] * reach), (float)(from[2] + dir[2] * reach) };
    if (!(reach > 1)) return;
    memset(ctx, 0, sizeof ctx);
    g_tqInit(ctx, M_QFLAGS & ~(1u << 14), (void *)owner, -1);
    g_tqSeg(ctx, f, t);
    if (g_tqRun(ctx, vec) && vec[0] && vec[1] > vec[0] && (size_t)(vec[1] - vec[0]) <= 0x48 * 4096 && !((vec[1] - vec[0]) % 0x48))
        for (uint8_t *r = vec[0]; r + 0x48 <= vec[1] && s->nfl < M_FLORAS; r += 0x48) {
            int type; float d; void *e; int k = 0;
            memcpy(&type, r, 4); memcpy(&d, r + 4, 4); memcpy(&e, r + 0x18, 8);
            if ((type != 3 && type != 4) || !e || !(d >= 0 && d <= reach + 2.0) || !M_FLORA(e)) continue;
            while (k < s->nfl && s->flora[k] != e) k++;
            if (k == s->nfl) s->flora[s->nfl++] = e;
        }
    M_FREE_VEC(vec);
    M_FREE_VEC((uint8_t **)(ctx + 0x90));
}

static void m_add_props(MShot *s, const MWalk *w)
{
    for (int i = 0; i < w->nprops; i++) {
        int k = 0; while (k < s->np && s->props[k] != w->props[i]) k++;
        if (k == s->np && s->np < m_maxProps) s->props[s->np++] = w->props[i];
    }
}

/* build the blast from the muzzle point and velocity of the round being launched; fills born / nvel when there is a
   hard target. 1 = born and nvel replace the launch's own. s->built says whether the blast exists at all. */
static int m_build_in(MShot *s, const float *pos, const float *vel, float *born, float *nvel)
{
    static MGather g; MWalk w;
    memset(&g, 0, sizeof g);
    if (!m_fin3(pos) || !m_fin3(vel)) return 0;
    double speed = sqrt((double)vel[0]*vel[0] + (double)vel[1]*vel[1] + (double)vel[2]*vel[2]);
    if (!(speed > 1e-4) || speed > 5e6) return 0;           /* turned any way, a round this fast stays inside the bound of m_fin3 */
    for (int i = 0; i < 3; i++) { g.apex[i] = pos[i]; g.axis[i] = vel[i] / speed; }
    g.owner = s->owner; g.oroot = M_LINK_ROOT(s->owner); g.cone = &s->cone;
    if (!g.oroot) return 0;         /* aboard something that cannot be told: his own vehicle and its crew could not be kept out. No blast, the engine's round */
    s->oroot = g.oroot; s->built = 1;

    /* 1. units in the cone, nearest first; one line each, never past the reach */
    M_ACTOR_WALK(m_gather_cb, &g);
    if (g.dropped) s->cut = 1;
    for (int i = 0; i < g.n; i++) {
        const MCand *c = &g.cand[i];
        if (i >= m_maxLines) { s->cut = 1; break; }
        double k = c->dist > s->cone.len ? s->cone.len / c->dist : 1.0;
        double to[3] = { g.apex[0] + (c->c[0] - g.apex[0]) * k, g.apex[1] + (c->c[1] - g.apex[1]) * k, g.apex[2] + (c->c[2] - g.apex[2]) * k };
        int cut = 0, n = m_line(g.owner, g.oroot, g.apex, to, m_hits, &cut);
        if (n < 0) m_trace(c->e, 'c', c->dist, M_DEG(c->offTan), 0, 0, NULL, 0);
        if (n < 0) { s->cut = 1; continue; }
        mc_walk(m_hits, n, c->e, m_lightMm, m_budgetMm, &w);
        if (!w.reached && w.stop >= 0) m_trace(c->e, 'b', m_hits[w.stop].dist, M_DEG(c->offTan), m_hits[w.stop].cls, 0, m_hits[w.stop].ent, m_hits[w.stop].thickMm);
        else if (!w.reached && (k < 1.0 || cut)) m_trace(c->e, 'p', c->dist, M_DEG(c->offTan), 0, 0, NULL, 0);
        m_add_props(s, &w);
        if (cut && !w.reached && w.stop < 0) s->cut = 1;
        if (!w.reached && (w.stop >= 0 || k < 1.0 || cut)) continue;       /* blocked, its surface past the reach, or the line not known to its end */
        MVictim v; memset(&v, 0, sizeof v);
        v.ent = c->e; v.cls = c->cls; v.offTan = c->offTan; v.lastMan = w.reached ? w.lastMan : -1;
        if (w.reached) { v.dist = m_hits[w.entry].dist; memcpy(v.pt, m_hits[w.entry].pt, 12); }
        else { v.dist = c->dist; v.pt[0] = (float)c->c[0]; v.pt[1] = (float)c->c[1]; v.pt[2] = (float)c->c[2]; }  /* a clear line to its body point, none of its volumes on it */
        v.band = mc_band(&s->cone, v.dist);
        m_trace(c->e, v.band < 0 ? 'p' : 'h', v.dist, M_DEG(c->offTan), v.band, w.reached, NULL, 0);
        if (v.band < 0) continue;
        mc_add_victim(s->v, &s->nv, m_maxVictims, &v);
        if (v.cls == MH_UNIT && w.reached) mc_add_hard(s->hard, &s->nh, M_HARD, &v);        /* the round needs a real entry point */
    }

    /* 2. the axis */
    if (m_floraSweep && m_floraEv[0]) {        /* 0.1.18: bushes. Before the aim line: it shares m_hits */
        static const double fan[5] = { 0, -0.5, 0.5, -0.95, 0.95 };
        double px = -g.axis[1], py = g.axis[0], pl = sqrt(px * px + py * py);
        for (int i = 0; i < 5 && pl > 1e-6; i++) {
            double k = fan[i] * s->cone.tanHalf, d[3] = { g.axis[0] + px / pl * k, g.axis[1] + py / pl * k, g.axis[2] }, dl = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (int j = 0; j < 3; j++) d[j] /= dl;
            double to[3] = { g.apex[0] + d[0] * s->cone.len, g.apex[1] + d[1] * s->cone.len, g.apex[2] + d[2] * s->cone.len }, reach = s->cone.len;
            int fc = 0, fn = m_line(g.owner, g.oroot, g.apex, to, m_hits, &fc);
            if (fn < 0) continue;                               /* a line that cannot be read lights nothing */
            mc_walk(m_hits, fn, NULL, m_lightMm, m_budgetMm, &w);
            if (w.stop >= 0) reach = m_hits[w.stop].dist;
            m_flora_line(s, g.owner, g.apex, d, reach);
        }
    }
    double end[3] = { g.apex[0] + g.axis[0] * s->cone.len, g.apex[1] + g.axis[1] * s->cone.len, g.apex[2] + g.axis[2] * s->cone.len };
    int cut = 0, n = m_line(g.owner, g.oroot, g.apex, end, m_hits, &cut), axisCls = 0, pick = -1;
    w.stop = -1;
    if (n < 0) s->cut = 1;
    else {
        mc_walk(m_hits, n, NULL, m_lightMm, m_budgetMm, &w);
        m_add_props(s, &w);
        if (w.stop >= 0) axisCls = m_hits[w.stop].cls;
        else if (cut) s->cut = 1;                           /* what the aim line meets behind the cut is unknown: no stop to send the round to */
    }
    if (n < 0) m_trace(NULL, 'c', 0, 0, 0, 0, NULL, 0);
    else if (w.stop >= 0) m_trace(m_hits[w.stop].ent, 'x', m_hits[w.stop].dist, 0, axisCls, 0, NULL, m_hits[w.stop].thickMm);
    else m_trace(NULL, 'x', 0, 0, 0, 0, NULL, 0);
    if (axisCls == MH_UNIT) {                               /* a unit on the aim line also gets its event, by the same rules */
        const MHit *h = &m_hits[w.stop]; int man = 0; MVictim v; memset(&v, 0, sizeof v);
        v.ent = h->ent; v.cls = MH_UNIT; v.dist = h->dist; memcpy(v.pt, h->pt, 12); v.band = mc_band(&s->cone, h->dist); v.lastMan = -1;
        if (v.band >= 0 && M_IS_ACTOR(h->ent) && m_eligible(h->ent, g.owner, g.oroot, &man) && !man) mc_add_victim(s->v, &s->nv, m_maxVictims, &v);
    }
    s->target = mc_target(axisCls, s->hard, s->nh, &pick);
    if (s->target == 1 && axisCls == MH_TERRAIN && !m_roundTerrain) s->target = 0;   /* 0.1.9: the ground takes no round */
    if (!m_round) s->target = 0;                            /* 0.1.10: cone only, no round at all */
    if (!s->target) return 0;
    const float *tp = s->target == 1 ? m_hits[w.stop].pt : s->hard[pick].pt;
    double dir[3]; float t[3] = { tp[0], tp[1], tp[2] };
    double k = 1;
    if (m_travel) mc_travel(g.apex, t, m_standoff, m_pad, g.axis, s->target == 1 ? w.lastMan : s->hard[pick].lastMan, m_passMargin, m_minShare, born, dir, &s->flown, &s->limit, &k);
    else mc_delivery(g.apex, t, m_standoff, m_pad, g.axis, born, dir, &s->flown, &s->limit);
    for (int i = 0; i < 3; i++) nvel[i] = (float)(dir[i] * speed * k);
    s->speedK = k;
    if (!m_fin3(born) || !m_fin3(nvel)) { s->built = 0; return 0; }     /* not with the bounds above; if ever: no blast, the engine's round */
    s->dist = s->limit - m_pad;
    return 1;
}

#if !defined(MELTA_GLUE) && !defined(GEM_TEST)
static double m_us(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return (double)c.QuadPart * 1e6 / (double)f.QuadPart; }
#else
static double m_us(void) { return 0; }
#endif
static double m_usBuild, m_usEv;       /* the last blast: finding who is hit, and the script events (log) */
static int m_build(MShot *s, const float *pos, const float *vel, float *born, float *nvel)
{
    m_trOn = m_logShots > 0; m_ntr = 0; m_trLost = 0;
    int r = m_build_in(s, pos, vel, born, nvel);
    if (m_trOn && s->built) m_trace_log(pos, vel);      /* no script has run yet: nothing can have fired in between */
    m_trOn = 0;
    return r;
}

/* the round's fields: rated at its true distance, or (no target) ended at its first tick */
static void m_write_round(MShot *s, int all)
{
    uint8_t *b = s->bullet; uint16_t fl;
    float flown = s->target ? s->flown : 0.0f, limit = s->target ? s->limit : -1.0f;
    memcpy(&fl, b + BUL_FLAGS, 2); fl |= BULF_LIMIT;
    if (all) memcpy(b + BUL_FLOWN, &flown, 4);
    memcpy(b + BUL_LIMIT, &limit, 4); memcpy(b + BUL_FLAGS, &fl, 2);
}

static BulletLaunchFn m_launchOrig;
static void m_hook_launch(void *bullet, float *pos, float *vel, float gravity)
{
    MShot *s; const uint8_t *bw = NULL; uint16_t fl;
    /* only on the thread that is inside the spawn hook (asked first: the record belongs to that thread), and only a
       round of the open shot's own weapon */
    if (M_THREAD() == m_owner && (s = m_cur) != NULL && bullet && pos && vel &&
        rd_mem((uint8_t *)bullet + BUL_WEAPON, &bw, 8) && bw == s->stuff) {
        if (s->built) s->extra++;
        else if (rd_mem((uint8_t *)bullet + BUL_FLAGS, &fl, 2)) {
            float born[3], nvel[3];
            double t0 = m_us();
            int moved = m_build(s, pos, vel, born, nvel);
            m_usBuild = m_us() - t0;
            if (s->built) {
                s->bullet = bullet;
                if (moved) m_launchOrig(bullet, born, nvel, gravity); else m_launchOrig(bullet, pos, vel, gravity);
                m_write_round(s, 1);                        /* inside this round's own launch (which zeroes the flown distance) */
                s->fielded = 1;
                return;
            }
        }
    }
    m_launchOrig(bullet, pos, vel, gravity);
}


/* after the engine's SpawnBullet: the limit again, then the events. s is on the caller's stack: a handler that fires
   another blast works on its own record. */
static void m_finish(MShot *s, char r)
{
    const uint8_t *bw = NULL; uint16_t fl = 0;
    /* the engine may have set its own distance limit after the launch (ammo with an aim-distance limit): ours again */
    if (r && s->fielded && rd_mem(s->bullet + BUL_WEAPON, &bw, 8) && bw == s->stuff && rd_mem(s->bullet + BUL_FLAGS, &fl, 2)) m_write_round(s, 0);

    /* the events. Props first (ScorchEvent, off by default): no handler of this blast has run yet, so they are as they
       were when the lines met them. Then the units, nearest first: each is looked up in the actor list and asked whether
       it is still alive right before its own event, because the handler of an earlier one may have removed or killed it. */
    int sent = 0, men = 0, bands[4] = { 0, 0, 0, 0 }; double tEv = m_us();
    if (r && s->fielded && M_CAN_FIRE()) {
        for (int i = 0; i < s->np; i++) {
            if (!M_IS_OBJECT(s->props[i])) continue;
            if (M_FLORA(s->props[i])) { if (m_floraEv[0]) { M_FIRE(&m_evFlora, m_floraEv, s->props[i]); m_floraLit++; } }
            else if (m_scorch[0]) M_FIRE(&m_evScorch, m_scorch, s->props[i]);
        }
        for (int i = 0; i < s->nfl; i++) {
            int k = 0; while (k < s->np && s->props[k] != s->flora[i]) k++;
            if (k == s->np && M_IS_OBJECT(s->flora[i]) && M_FLORA(s->flora[i])) { M_FIRE(&m_evFlora, m_floraEv, s->flora[i]); m_floraLit++; }
        }
        for (int i = 0; i < s->nv; i++) {
            const uint8_t *e = s->v[i].ent; int man = 0;
            /* what the firer is aboard NOW: a handler of this blast may have seated him (or the victim). Unknown = nobody else is hit */
            const uint8_t *now = M_IS_ACTOR(s->owner) ? M_LINK_ROOT(s->owner) : s->oroot;
            if (!now) break;
            /* in the actor list, and still one the blast may hit: alive, not aboard what the firer was or is aboard */
            if (!M_IS_ACTOR(e) || !m_eligible(e, s->owner, s->oroot, &man) || (now != s->oroot && !m_eligible(e, s->owner, now, &man))) continue;
            if (m_creditOn && M_IS_ACTOR(s->owner)) M_CREDIT(s->owner, e);      /* 0.1.14: the firer is who hit it last */
            M_FIRE(&m_cls[s->cls].ev[s->v[i].band], m_cls[s->cls].name[s->v[i].band], s->v[i].ent);
            sent++; bands[s->v[i].band]++; men += s->v[i].cls == MH_MAN;
        }
    }

    if (m_logShots > 0) {
        m_logShots--;
        if (!s->built) logf_("blast: none (no round of this weapon launched, or the firer's vehicle could not be told; SpawnBullet returned %d)", r);
        else if (!r) logf_("blast: SpawnBullet returned 0 after the launch: no events");
        char tv[160] = "";
        if (s->built && r && s->target && m_travel) {
            if (s->flown > 0) snprintf(tv, sizeof tv, ", flying from %.0f at %.0f%% of its speed", s->flown, s->speedK * 100);
            else snprintf(tv, sizeof tv, ", flying from the muzzle");
        }
        if (s->built && r && s->cls) { size_t n = strlen(tv); snprintf(tv + n, sizeof tv - n, ", events %s0..3", m_cls[s->cls].pre); }
        if (!s->built || !r) { }
        else logf_("blast: reach %.0f, %d unit(s) hit: %d men, %d other (bands %d / %d / %d / %d), %d prop(s) burned through, round %s at %.0f%s%s%s", s->cone.len, sent, men,
                   sent - men, bands[0], bands[1], bands[2], bands[3], s->np,
                   s->target == 1 ? "into the aim line's stop" : s->target == 2 ? "into the hard unit nearest the aim line" : "ended (nothing hard in the cone)",
                   s->dist, tv, s->cut ? " [limits met: more units or hits than the lists hold, or a query list refused]" : "",
                   s->extra ? " [more than one round in this shot: only the first is the blast; do not combine the tag with bullets_per_shot]" : "");
#ifndef MELTA_GLUE
        if (s->built && r) logf_("blast: cost: %.2f ms to find who is hit, %.2f ms in the hit scripts", m_usBuild / 1000, (m_us() - tEv) / 1000);
        if (m_creditOn && s->built && r) logf_("blast: kill credit since load: written %u (of them own side, without the player: %u), not possible %u; plants lit since load: %u", mk_given, mk_friend, mk_skipped, m_floraLit);
#endif
        if (m_recBox || m_qRefused) logf_("blast: since load %d entity record(s) without a volume (taken for blockers), %d query list(s) refused", m_recBox, m_qRefused);
    }
}

static SpawnBulletFn m_spawnOrig;
static char m_hook_spawn(void *shooter, int syncIdx, float *zero, float *dir)
{
    if (!m_on) return m_spawnOrig(shooter, syncIdx, zero, dir);
    long me = M_THREAD(), was = __sync_val_compare_and_swap(&m_owner, 0, me);
    if (was && was != me) return m_spawnOrig(shooter, syncIdx, zero, dir);      /* another thread is in here: its shot is the engine's own */

    const uint8_t *weapon = *(const uint8_t *const *)((const uint8_t *)shooter + g_weaponOff);
    const uint8_t *stuff = weapon ? *(const uint8_t *const *)(weapon + g_stuffOff) : NULL;
    const uint8_t *owner = NULL;
    MCone cone; char r; volatile char mark = 0; int cls = 0;
    /* a call that never came back (the engine unwound past it) leaves depth, record and owner behind: a call that is
       not deeper on the stack than the one noted as outermost proves that, and starts clean. (A leftover that a
       deeper call meets first stays until then: blasts may fly as normal rounds meanwhile, nothing worse.) */
    if (was && (uintptr_t)&mark >= m_top) { m_depth = 0; m_cur = NULL; was = 0; }
    if (!was) { m_top = (uintptr_t)&mark; m_inner = 0; m_depth = 0; m_cur = NULL; }     /* nobody is inside: whatever the statics say */
    MShot *prev = m_cur;
    int ours = stuff && m_cone_of(stuff, &cone, &cls) && (m_allowNet || !M_NETGAME()) && rd_mem(weapon + g_ownerOff, &owner, 8) && owner;
    if (ours && (m_depth >= M_DEPTH || m_inner >= M_BUDGET)) {
        if (m_logShots > 0) { m_logShots--; logf_("blast: %d shots inside each other, %d blasts set off by one shot: this one flies as a normal round", m_depth + 1, m_inner + 1); }
        ours = 0;
    }
    if (ours && m_depth) m_inner++;
    m_depth++;
    if (!ours) {
        m_cur = NULL;                           /* its launch is not the outer shot's */
        r = m_spawnOrig(shooter, syncIdx, zero, dir);
    } else {
        MShot *shot = &m_shots[m_depth - 1];    /* ours means the depth was below M_DEPTH; every open call has its own level */
        memset(shot, 0, sizeof *shot);
        shot->owner = owner; shot->stuff = stuff; shot->cone = cone; shot->cls = cls;
        m_cur = shot;
        r = m_spawnOrig(shooter, syncIdx, zero, dir);
        m_cur = NULL;                           /* a launch from a handler below is not this shot's either */
        m_finish(shot, r);
    }
    m_cur = prev;
    if (m_depth > 0) m_depth--;
    if (!was) { m_inner = 0; __sync_lock_release(&m_owner); }
    return r;
}

/* ---- setup ---------------------------------------------------------------------------- */
static uint32_t m_u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* the fields this dll writes, checked in the engine's own code:
   Bullet::Launch zeroes +0xFC (movss [reg+0FCh],xmm), and the impact code has, once in the exe,
   movss xmm7,[r14+0FCh] ... comiss xmm7,[r14+100h], with test byte [r14+0AAh],20h just before (game, server) or
   between them (editor) */
static int m_find_fields(void)
{
    static const uint8_t rd[] = { 0xF3,0x41,0x0F,0x10,0xBE,0xFC,0x00,0x00,0x00 }, lim[] = { 0x41,0x0F,0x2F,0xBE,0x00,0x01,0x00,0x00 },
                         flg[] = { 0x41,0xF6,0x86,0xAA,0x00,0x00,0x00,0x20 };
    uint8_t *f = (uint8_t *)g_bulletLaunch; int zero = 0, hits = 0; uint8_t *site = NULL;
    for (uint8_t *p = f; p < f + 0x700 && p + 8 < g_text.p + g_text.n; p++)
        if (p[0] == 0xF3 && p[1] == 0x0F && p[2] == 0x11 && (p[3] & 0xC0) == 0x80 && (p[3] & 7) != 4 && m_u32(p + 4) == BUL_FLOWN) { zero = 1; break; }
    uint8_t *lim_ = g_text.p + g_text.n - 0x80;
    for (uint8_t *p = g_text.p + 0x40; p < lim_ && (p = find_bytes(p, (size_t)(lim_ - p), rd, sizeof rd)) != NULL; p++) { site = p; hits++; }
    if (!zero || hits != 1 || !find_bytes(site, 0x40, lim, sizeof lim) || !find_bytes(site - 0x40, 0x80, flg, sizeof flg)) {
        logf_("bullet distance fields not recognised (Launch store %d, impact reads %d)", zero, hits);
        return 0;
    }
    logf_("bullet distance fields: flown +0x%X, limit +0x%X (impact read exe+0x%llX)", BUL_FLOWN, BUL_LIMIT, (unsigned long long)(site - g_base));
    return 1;
}

/* volume thickness: mov rax,[reg+30h] ; movss xmm6,[rax+reg*4+3B0h], once in the exe */
static int m_find_thick(void)
{
    int hits = 0; uint8_t *site = NULL;
    for (uint8_t *p = g_text.p + 8; p + 16 < g_text.p + g_text.n; p++)
        if (p[0] == 0xF3 && p[1] == 0x0F && p[2] == 0x10 && p[3] == 0xB4 && m_u32(p + 5) == INFO_THICK &&
            p[-4] == 0x48 && p[-3] == 0x8B && (p[-2] & 0xF8) == 0x40 && p[-1] == VOL_INFO) { site = p; hits++; }
    if (hits != 1) { logf_("volume thickness read not recognised (%d sites): every prop blocks the blast", hits); return 0; }
    logf_("volume thickness: [volume+0x%X]+0x%X (exe+0x%llX)", VOL_INFO, INFO_THICK, (unsigned long long)(site - g_base));
    return 1;
}

static int m_setup(int install)
{
    int ok = find_launch() && find_spawn_bullet_parts() && find_aim_point() && find_stuff_tags() && find_owner_off() && find_bullet_launch()
          && m_find_fields() && find_terrain_query() && find_actors() && find_event() && find_linked();     /* linked: who is aboard what, the firer's own vehicle */
    if (!ok) { logf_("cone blast                     OFF (engine code not recognised)"); return 0; }
    if (!m_allowNet && !g_isNetGame) { logf_("cone blast                     OFF (cannot tell a network game from a local one)"); return 0; }
    m_haveThick = m_find_thick();
    find_volumes();                 /* optional: without it a unit's body point is its position */
    if (!find_sight_flags()) { g_hasProp = NULL; g_creature = NULL; }      /* optional: the "creature" prop test (force fields); never half found */
    m_class_set(&m_cls[0], m_event, strlen(m_event));
    m_creditOn = 0;
    if (m_credit) {
#ifndef MELTA_GLUE
        const char *why = mk_find(g_base);
        if (why) logf_("kill credit                    OFF (%s): cone kills stay unowned", why);
        else { m_creditOn = 1; logf_("kill credit                    ON (record ctor exe+0x%llX, fill exe+0x%llX, relation exe+0x%llX)", (unsigned long long)((uint8_t *)mk_ctor - g_base),
                                    (unsigned long long)((uint8_t *)mk_fill - g_base), (unsigned long long)((uint8_t *)mk_rel - g_base)); }
#else
        m_creditOn = 1;
#endif
    }
    if (install && !(install_hook_at("Bullet::Launch", (void *)g_bulletLaunch, (void *)m_hook_launch, (void **)&m_launchOrig) &&
                     install_hook_at("SpawnBullet", (void *)g_spawnBullet, (void *)m_hook_spawn, (void **)&m_spawnOrig))) {
        logf_("cone blast                     OFF (hooks not installed%s)", m_launchOrig ? "; the Launch hook passes straight through" : "");
        return 0;
    }
    m_on = 1;
    logf_("cone blast                     ON (weapon tag \"%s\" + cone_len_<m> / cone_full_<m> / cone_deg_<N> / cone_ev_<prefix>; default %g m, full to %g m, %g deg; events \"%s0\"..\"%s3\"; "
          "light cover up to %g mm, budget %g mm%s; force field test %s; multiplayer %s; the round %s)", m_tag, m_defLen, m_defFull, m_defDeg, m_event, m_event, m_lightMm, m_budgetMm,
          m_haveThick ? "" : " [OFF]", g_hasProp && g_creature ? "ON" : "OFF", m_allowNet ? "allowed" : "off", m_travel ? "flies from the muzzle" : "is born at its target");
    log_mp_note(m_allowNet);
    return 1;
}

#ifndef GEM_TEST
int melta_hooked(void) { return m_launchOrig != NULL || m_spawnOrig != NULL; }     /* engine code now jumps into this dll */
int melta_init(void)
{
    int on = 0;
    if (gem_module_open()) {
        m_read_config();
        on = m_setup(1);
    }
    gem_module_close();
    return on;
}
#else
int melta_selftest(uint8_t *base, const char *exePath, void ***hooked, int *nhooked, GemFound *found)
{
    gem_test_reset();
    g_testExe = exePath;
    g_bulletLaunch = NULL; g_bulletQuant = NULL; g_getHeldItem = NULL; g_quantMs = NULL;
    m_on = 0; m_launchOrig = NULL; m_spawnOrig = NULL; m_cur = NULL; m_depth = 0; m_inner = 0; m_owner = 0; m_top = 0;
    get_sections(base);
    m_read_config();
    int r = m_setup(1);
    *hooked = g_hooked; *nhooked = g_nhooked;
    gem_found(found);
    found->bulletLaunch = (uint8_t *)g_bulletLaunch;
    return r;
}
#endif
