/* GEM MeleeStance 0.2 - Dawn of War style melee toggle + melee charge
 * Call to Arms: Gates of Hell (GEM 2, 1.067)
 *
 * 1. Stance. While a human carries the script tag <Tag> (default "melee_stance"), the engine's ammo choice
 *    (set\target\ammo.set) only accepts ammo whose {tag} list holds one of <MeleeAmmoTags>, so the unit
 *    draws its melee weapon and keeps using it; guns, pistols and grenades are refused. Untagged = vanilla.
 *    The {ready_for_shot} limit is lifted for melee ammo of a tagged unit, so ammo.set rows that only allow
 *    melee "when already in hand" also let a tagged unit draw it from the belt.
 * 2. Charge. A human tagged <ChargeTag> (default "has_melee_weapon") whose melee weapon is in hand (or who is
 *    in stance) and who sees an enemy beyond melee reach gets the same attack order a double-click gives
 *    (Order::eAttack on that enemy), so he runs in and fights. Nearest enemy wins; one order per
 *    <ChargeCooldownMs> per unit unless the target changes.
 * A human linked to something (vehicle crew / gunner, passenger) is left alone by both.
 *
 * Engine (game exe offsets, found by pattern at runtime, same code in editor/server):
 *   exe+0x914180 MatchAmmo(ctx) -> ammo.set row or NULL, called per candidate ammo by every weapon
 *   choice site. ctx (built by exe+0x9140A0): +0 ammo eStuff*, +8 shooter entity, +0x10 target info
 *   (+0x18 target entity, +0x28 float3 position), +0x18 byte "item in hand", +0x19 charging.
 *   The enemy scan exe+0x9580BA (the only function that calls MatchAmmo twice) calls it for every seen
 *   enemy BEFORE its own range check; only calls from there feed the charge (the UI also calls MatchAmmo,
 *   locally, which must not change the simulation in MP).
 *   Range(ammo stuff) exe+0x7E0AC0 -> float, compared with |shooter+0x74 - target pos| in MatchAmmo.
 *   Attack order (as the UI's attack click, exe+0xB71374):
 *     ref[0x80]: vtable, +8 type (1 entity), +0xC pos, +0x18 entity, +0x20 Tag (volume)
 *       built as MakeRef exe+0xB74420 does: vt, TagCtor(ref+0x20) exe+0x556220, RefInit(ref) exe+0xB8D30,
 *       SetEntity(ref, ent, &tag) exe+0x83DFA0 (registers the ref on the entity); freed by RefDtor exe+0x83E4F0
 *       + TagDtor(ref+0x20) exe+0x5564E0.
 *       RefDtor unlinks the ref from the entity's back-ref list (entity+0x198 in the 1.067 exes, read from RefDtor's
 *       "add rcx,imm32": a vector of 16-byte entries at list+8 / list+0x10, entry+8 = the ref) without any check.
 *     order = MakeAttack(&ref, 0) exe+0x8EA230 (new 0x108-byte Order::eAttack, copies the ref)
 *     eActor::AddOrder(actor, order, {int 1, uint [exe+0x1556DE8]}) exe+0x7EFA10 (frees the order on refusal)
 *   ammo {tag} Tags object at stuff+0xEC8 (read from the code), its tag vector at Tags+0x318.
 *   name Tags at stuff+0x868. Entity script tags vector at entity+0x4E8. entity byte +0x30: 2 actor, 4 human.
 *   entity dword +0x1C0 bit 28 = linked (engine: mov eax,[r+1C0h]; shr eax,1Ch; test al,1).
 *   brain = entity+0xDC8, [brain+0x398]&3 == 1 = player-controlled (MatchAmmo's enable_for_user test).
 * The MatchAmmo prologue (14 bytes: mov [rsp+20h],rbx; push rbp/rsi/rdi/r12/r13/r14) is moved to a
 * trampoline and replaced by an absolute jump to ms_hook().
 * Charge orders are queued during the scan and issued on a later AI tick (from the next scan of another
 * unit), never inside the scan that found the enemy, so the scanned unit's inventory loop is not disturbed.
 *
 * Build: build.bat      Offline finder + filter test: build.bat test
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include "../core/core.h"                 /* gem_melee: core API (log sink, patch registry, epoch, link hooks) */
#include "vit_state.h"                    /* gem_melee 0.1.41-g6: the vitality state AddOrder tests (dead / knocked down) */

#define MS_VERSION "0.7.42"
#define MAXT 24
#define TLEN 48

/* ---------------------------------------------------------------- config */
static int  cfg_enabled = 1, cfg_log = 1, cfg_skip_linked = 1, cfg_lift_ready = 1;
static char cfg_tag[TLEN] = "melee_stance", cfg_atag[TLEN] = "melee_always";
static char cfg_mtags[MAXT][TLEN] = { "melee_light", "melee_heavy", "medium_inf_melee_target",
                                      "medium_veh_melee_target", "heavy_veh_melee_target" };
static int  n_mtags = 5;
static int  cfg_charge = 1, cfg_charge_inhand = 1, cfg_charge_player = 1;
static char cfg_ctag[TLEN] = "has_melee_weapon";
static uint32_t cfg_charge_cd = 4000, cfg_retarget = 1500;
static uint32_t cfg_refresh_ms = 400;    /* 0.7.9 [Charge] RefreshMs: a running charge at the SAME enemy may be re-aimed (run goal moved, or close enough for the
                                          * attack / melee order) this soon after the last order; RetargetMs still gates every other re-order (Alex: "the move
                                          * order cycle is a bit slow, they don't react to changes in the enemy position very quickly" - both sat behind 1500) */
static float cfg_charge_max = 2000.0f;    /* world units (20 = 1 m), 0 = any enemy the scan sees */
static float cfg_charge_pmax = 1000.0f;   /* 0.7.40 [Charge] PlayerMaxDistance: a human player's unit charges an enemy of its own choosing only inside this (0.7.41: 50 m, Alex) */
static float cfg_charge_min = 60.0f;      /* world units: closer than this = already fighting, no new order */
static int   cfg_down_on = 1;             /* [Downed]: no weapon is chosen against a target carrying the downed tag */
static char  cfg_downtag[1][TLEN] = { "start_personage" };   /* 40k_human.inc start_personage / stop_personage */
static uint32_t st_down;
static int   cfg_blow_on = 1;             /* [BlowReach]: engine paired-melee start distance per blow class */
static float cfg_blow[3] = { 45.0f, 45.0f, 45.0f };   /* near / medium / far, world units (vanilla 17 / 29 / 35) */
static uint32_t cfg_enttags = 0x4E8;      /* entity script tag vector */
static uint32_t cfg_ammotags = 0xEC8;     /* stuff {tag} Tags object; replaced by the offset in the engine code */
static uint32_t cfg_namtags = 0x868;      /* stuff name Tags object */
#define TAGS_VEC 0x318                    /* vector inside a Tags object (0x868->0xB80, 0xEC8->0x11E0, 0x1D0->0x4E8) */
static uint32_t cfg_linkoff = 0x1C0, cfg_linkbit = 28;

/* ---------------------------------------------------------------- log */
static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines, g_clines, g_hlines;
static int   g_rlines;                                          /* 0.1.46: melee ray lines, own budget (g_lines is spent by "refused" lines) */
static uint32_t st_ray_pass, st_ray_skip, st_ray_block;          /* 0.1.46: declared here for the hb: line */
/* 0.1.47 blow probe ([ShieldMelee] BlowProbe): which filter of the blow picker drops a blow after the ray passed */
static int cfg_probe, g_plines, g_pk_in, g_pk_ray, g_pk_attff, g_pk_tgtff, g_pk_n[6], g_pk_cat[2][2];
static const uint8_t *g_pk_att, *g_pk_tgt, *g_pk_hand, *g_pk_blk;
static char g_pk_mtag[240], g_pk_htag[240];
static uint32_t st_pk[2][8];   /* [attacker shielded][reached, blows seen, melee tag ok, not excluded, hand tag ok, angle ok, reach ok, chosen] */
static void log_epoch(uint32_t now);     /* 0.7.13: the line caps are per mission (sim clock went backwards = new mission) */
static void logf_(const char *fmt, ...)
{
#ifdef MS_TEST                            /* gem_melee: the offline test keeps the original body (silent: g_logpath is never set there) */
    if (!g_log) {
        if (!g_logpath[0]) return;
        g_log = fopen(g_logpath, "a");
        if (!g_log) return;
    }
    va_list ap; va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
#else                                     /* gem_melee: one log file for the whole dll (core sink) */
    va_list ap; va_start(ap, fmt); core_vlog(CORE_MOD_STANCE, fmt, ap); va_end(ap);
#endif
}

/* ---------------------------------------------------------------- tags */
static char lc(char c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* MSVC std::string at p: buf/ptr +0, size +0x10, cap +0x18 */
static const char *str_get(const uint8_t *p, size_t *n)
{
    uint64_t size = *(const uint64_t *)(p + 0x10);
    uint64_t cap  = *(const uint64_t *)(p + 0x18);
    if (cap < size || cap > 0x10000 || size == 0) return NULL;
    *n = (size_t)size;
    return cap > 15 ? *(const char *const *)p : (const char *)p;
}

static int eq_ci(const char *s, size_t n, const char *z)
{
    size_t m = strlen(z);
    if (n != m) return 0;
    for (size_t i = 0; i < n; i++) if (lc(s[i]) != lc(z[i])) return 0;
    return 1;
}

/* gem_melee 0.1.11 (Alex: "Yes, cut the cost"; 4.3-7.8 us per weapon pick in his 6v6 fights against 0.28 us for the engine's own match):
 * the pick hook asks the same tag questions about the same entities for every candidate ammo of every enemy (target hidden / downed,
 * unit skip tag, stance tag, melee in hand ...), each a walk over all the entity's tags. On the simulation thread the answer of
 * vec_has is kept per (vector, its begin / end, list, sim clock value), direct-mapped as may_melee's table: a tag added or removed
 * moves the end and is seen at once, a same-size swap when the clock moves (one quant). Other threads and a missing clock: plain scan. */
#define NVC 4096
#define VC_LN 16
typedef struct { const uint8_t *v, *b, *e; const void *list; uint32_t clk; int n, r; } vc_t;
static vc_t g_vc[NVC];
static int cfg_vcache = 1;
static uint32_t st_vc_hit, st_vc_miss;
static volatile uint32_t *g_clock;
static volatile DWORD g_sim_tid, g_ui_tid;
/* tag vector at v (begin,end of 0x60-byte Tags, std::string at +0x40):
 * returns 1 if any tag equals one of list[0..n), 0 if none, -1 on a broken vector */
static int vec_has(const uint8_t *v, char list[][TLEN], int n)
{
    const uint8_t *b = *(const uint8_t *const *)v;
    const uint8_t *e = *(const uint8_t *const *)(v + 8);
    if (!b || !e) return 0;
    if (e < b) return -1;
    uintptr_t len = (uintptr_t)(e - b);
    if (len % 0x60 || len > 0x60 * 1024) return -1;
    uint32_t stamp = (cfg_vcache && g_clock && g_sim_tid && GetCurrentThreadId() == g_sim_tid) ? *g_clock + 1 : 0;   /* gem_melee 0.1.11 */
    vc_t *c = NULL;
    if (stamp) {
        c = &g_vc[(uint32_t)((((uintptr_t)v >> 3) ^ (((uintptr_t)list >> 4) * 0x9E3779B1u) ^ ((uint32_t)n * 0x85EBCA6Bu)) * 2654435761u) >> 20];
        if (c->v == v && c->list == (const void *)list && c->n == n && c->clk == stamp && c->b == b && c->e == e) { st_vc_hit++; return c->r; }
    }
    size_t ln[VC_LN]; int r = 0;
    for (int i = 0; i < n && i < VC_LN; i++) ln[i] = strlen(list[i]);
    for (const uint8_t *t = b; t < e && !r; t += 0x60) {
        size_t k; const char *s = str_get(t + 0x40, &k);
        if (!s) continue;
        for (int i = 0; i < n; i++) if ((i >= VC_LN || k == ln[i]) && eq_ci(s, k, list[i])) { r = 1; break; }
    }
    if (c) { c->v = v; c->b = b; c->e = e; c->list = (const void *)list; c->n = n; c->clk = stamp; c->r = r; st_vc_miss++; }
    return r;
}

/* "name1 name2 ..." of a tag vector, for the log */
static void vec_str(const uint8_t *v, char *out, size_t cap)
{
    out[0] = 0;
    const uint8_t *b = *(const uint8_t *const *)v, *e = *(const uint8_t *const *)(v + 8);
    if (!b || !e || e < b || (uintptr_t)(e - b) % 0x60 || (uintptr_t)(e - b) > 0x60 * 64) return;
    for (const uint8_t *t = b; t < e; t += 0x60) {
        size_t k; const char *s = str_get(t + 0x40, &k);
        if (!s) continue;
        size_t l = strlen(out);
        if (l + k + 2 >= cap) break;
        if (l) out[l++] = ' ';
        memcpy(out + l, s, k); out[l + k] = 0;
    }
}

/* ---------------------------------------------------------------- engine calls */
typedef void *(*match_t)(uint8_t *ctx);
typedef void  (*vfn1_t)(void *);
typedef void  (*setent_t)(void *ref, void *ent, void *tag);
typedef void *(*mkatk_t)(void *ref, uint8_t flag);
typedef void *(*mkmove_t)(const float *xy, int flag);   /* Order::eMove to a ground point (game exe+0x8F3600) */
typedef void *(*addord_t)(void *actor, void *order, void *params);
typedef float (*range_t)(void *stuff);
/* 0.6.9: the player's own orders. Order::eFight (game exe+0x8E7550, (entity *target) -> order) is what the attack_melee
 * action issues (Action::e_attack_melee slot 17, game exe+0xB71F40). The UI's click move is the 0xF8-byte order from game
 * exe+0x8D2B20 ((float *xy, byte kind=1) -> order, then word order+0x18 = 4, as Action::e_move slot 17 game exe+0xB65F50
 * does), preceded by Order::eMovementChange(pose, mode, wait) (game exe+0x8F3930; mode table {0,1,1,2,3,0,1,2}: 2 = run,
 * the human battle state's mode, 3 = the fastest) for the sprint. */
typedef void *(*fight_t)(void *target);
typedef void *(*mvchange_t)(int pose, int mode, uint8_t wait);
typedef void *(*uimove_t)(const float *xy, uint8_t kind);
static match_t  g_orig;
static fight_t    g_fight;
static mvchange_t g_mvchange;
static uimove_t   g_uimove;
static int cfg_runmode = 2;              /* [Charge] RunMode: eMovementChange mode queued before the far move order (2 = run, Guga-tested), -1 = none */
static vfn1_t   g_tagctor, g_tagdtor, g_refinit, g_refdtor;
static setent_t g_setent;
static mkatk_t  g_mkatk;
static mkmove_t g_mkmove;
static addord_t g_addorder;
static range_t  g_range;
static void    *g_refvt;
static volatile uint32_t *g_ordstamp;
static uint8_t *g_scan_lo, *g_scan_hi;     /* the enemy scan (return-address window) */

/* ---------------------------------------------------------------- stance filter */
static char g_tagl[2][TLEN], g_ctagl[1][TLEN];
static int  n_tagl = 1;
static uint32_t st_reject, st_allow, st_charge_q, st_charge_go, st_charge_drop;
/* 0.7.21 heartbeat (Alex's 0.7.20 session: hook in place, checked in the live process, yet the dll tracked no unit and logged
 * nothing from a fight): how often the engine calls the hook at all. A background thread only reads these and writes the log
 * (no engine calls) every 5 s while they change, so a silent log now says whether the engine asked anything. */
static volatile LONG st_hk_all, st_hk_scan, st_hk_human, st_hk_enemy, st_hk_polls;
static volatile LONG st_fast;              /* 0.7.35: picks passed straight to the engine (fast_nomelee) */

enum { PASS = 0, REJECT = 1, MELEE = 2 };

/* units whose weapon choice offered melee ammo recently (any scan lists every carried item, belt included);
 * the stance is only enforced on them, so a toggled unit without a melee weapon keeps shooting */
typedef struct { const void *unit; uint32_t ms; } seen_t;
/* 0.1.42 (QC Dec 16 2026): human entities lie 0x1510 apart and the old hash (address * 2654435761 % 512) put neighbours into
 * neighbouring slots, so the 16 probes of a unit filled up in big battles and living units lost their record (draw order again every
 * 0.2-0.3 s beside the enemy, log 3572103b). High bits of a 64-bit product instead; a full chain gives up its OLDEST slot. */
static uint32_t uhash(const void *p) { return (uint32_t)((((uint64_t)(uintptr_t)p >> 4) * 0x9E3779B97F4A7C15ull) >> 32); }
#define NSEEN 1024
#define SEEN_MS 20000
static seen_t g_seen[NSEEN];
static volatile uint32_t *g_clock;
static uint32_t now_ms(void) { return g_clock ? *g_clock : 0; }
static void melee_seen(const void *u)
{
    uint32_t h = uhash(u) % NSEEN, now = now_ms();
    seen_t *slot = NULL, *old = &g_seen[h];
    for (int i = 0; i < 16; i++) {
        seen_t *s = &g_seen[(h + i) % NSEEN];
        if (s->unit == u) { slot = s; break; }
        if (!slot && (!s->unit || (uint32_t)(now - s->ms) > SEEN_MS)) slot = s;
        if ((uint32_t)(now - s->ms) > (uint32_t)(now - old->ms)) old = s;
    }
    if (!slot) slot = old;
    slot->unit = u; slot->ms = now;
}
static int g_seenlines, g_addiag;   /* 0.7.15 auto-draw diagnostic line caps (per mission) */
static int carries_melee(const void *u)
{
    if (!g_clock) return 1;                                  /* no clock found: old behaviour (always enforce) */
    uint32_t h = uhash(u) % NSEEN, now = now_ms();
    for (int i = 0; i < 16; i++) {
        seen_t *s = &g_seen[(h + i) % NSEEN];
        if (s->unit == u) return (uint32_t)(now - s->ms) <= SEEN_MS;
    }
    return 0;
}

static int is_linked(const uint8_t *ent) { return cfg_skip_linked && ((*(const uint32_t *)(ent + cfg_linkoff) >> cfg_linkbit) & 1); }

/* ---------------------------------------------------------------- 0.7: auto-draw + vehicle targets, per-unit state */
/* [AutoDraw] a human that carries a melee weapon and has an enemy infantry unit within Distance (default 100 world units
 * = the 5 m `fight/distance` of 40k_human.inc) is held in a temporary stance for HoldMs after the last such sighting:
 * guns are refused, the weapon choice draws the melee weapon, and the dll gives one take-item order ({item "melee"}),
 * so a unit does not stand there holding a rifle while it is being cut down. When nobody is close any more the hold runs
 * out and the engine picks its gun again.
 * [Vehicles] stance units (button or always tag) may also melee vehicles: hand-melee ammo (VehicleMeleeTags) against a
 * non-human actor is allowed for them only (ammo.set needs rows for those tags in the vehicle classes), and refused
 * while they have seen enemy infantry within [Charge] MaxDistance in the last InfantryMs, so infantry comes first.
 * An attack / melee order on a vehicle at the front of the unit's order queue that the dll did not add (the player's
 * click) overrides that, and the charge leaves that unit on its vehicle. */
static int   cfg_ad_on = 1, cfg_ad_player = 0;
/* 0.7.36 (Alex, Nov 11 2026: no automatic weapon swap on his own units; the wish was "not while I have them selected", but
 * selection is client-side UI state the server never sees, so the rule is the owner): [AutoDraw] PlayerUnits=0 now covers every
 * fight-range path - the scan (was already), the order-pick path and the order poll (were not) - and is the default. A human
 * player's unit (brain control = user, the {if user_control} test) is never probed, drawn for, held off its guns or sent back
 * to its gun by the dll; its switch is the melee toggle (stance, charge and [Zerg] are other settings and unchanged). */
/* 0.1.54 (Alex, Dec 25 2026: "your own guys should pull out melee weapons to defend themselves"): PlayerUnits=1 again, with limits.
 * On hold fire / return fire (brain +0x398 bits 10-11) a player's man is left alone as with 0: a hidden squad stays hidden. */
static int ad_player_skip(const uint8_t *ent)
{
    const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
    if (!br || (br[0x398] & 3) != 1) return 0;
    return !cfg_ad_player || (*(const uint32_t *)(br + 0x398) >> 10 & 3) != 0;
}
static float cfg_ad_dist = 100.0f;
static uint32_t cfg_ad_hold = 3000;
/* 0.7.16 probe (Alex's Nov 8 dump: the engine never offered a belt melee weapon while a gun was in hand - the ammo.set gun rows
 * win before the melee rows are reached - so carries_melee never became true and the auto-draw never armed): an enemy inside
 * Distance and no melee seen on the unit -> its gun ammo is refused for one weapon pick (ProbeMs) so the engine falls through to
 * the melee rows. Melee offered = armed (normal auto-draw); only guns offered = no melee weapon, guns kept for NoMeleeMs. */
static int cfg_probe_on = 1;
static int cfg_probe_any = 1;      /* 0.7.18 [AutoDraw] ProbeAnyRange: probe on the first scanned enemy at any range (the order poll needs the answer before fight range) */
static uint32_t cfg_probe_ms = 300, cfg_probe_cd = 4000, cfg_nomelee_ms = 20000;   /* 0.7.25: 20 s (Alex) */
static uint32_t st_probe, st_probe_ok, st_probe_fail, st_probe_rej;
static int g_plines;
/* 0.7.16 fight order (Alex: "when units are in fight range they should be forced to their melee weapon and use the fight order"):
 * inside [AutoDraw] Distance a melee unit gets the attack_melee order (eFight) on the enemy, even in reach (before: no order in
 * reach / under MinDistance, the engine's own blows = punches with the gun in hand). Once per enemy while eFight runs on it. */
static int cfg_fight_on = 1;
static uint32_t cfg_fight_cd = 1500;
static uint32_t st_fight_q;
static int   cfg_veh_on = 1;
static char  cfg_vtags[MAXT][TLEN] = { "melee_light", "melee_heavy" };
static int   n_vtags = 2;
static uint32_t cfg_inf_ms = 500;      /* 0.7.10: was 3000 - the three marines stared at a cannon for ~5 s after the last guardsman died (Alex); the memory only bridges scan gaps */
static float    cfg_inf_range = 400.0f;  /* 0.7.8 [Vehicles] InfantryRange: enemy infantry farther than this (units) does not hold a stance unit off a vehicle
                                          * (was [Charge] MaxDistance 2000: one live guardsman 90 m away kept whole squads staring at a tank) */
static float    cfg_close_veh = 400.0f;  /* 0.7.8 [Vehicles] CloseDistance: the run at a vehicle hands over to the attack order here (was [Charge] CloseDistance
                                          * 200: the run goal is the hull CENTRE, the pather stops at the tank's obstacle edge, ~240 for a Russ, and the
                                          * unit stood there "watching the tank"; a stalled run at a vehicle also goes straight to the attack order) */
static int g_vreflines;
#ifdef MS_TEST
#define WEAPON_ATTACK_DEFAULT 0      /* the offline tests keep the 0.1.41-g7 orders (eFight) unless a test sets it */
#else
#define WEAPON_ATTACK_DEFAULT 1
#endif
static int   cfg_weapon_attack = WEAPON_ATTACK_DEFAULT;  /* gem_melee 0.1.41-g8 [Charge] WeaponAttack: 1 = a unit with its melee weapon in hand gets the attack order (eAttack) on an
                                      * enemy human too - it strikes with the weapon - instead of eFight, the engine's hand fight (the blow). 0 = eFight as before */
static uint32_t st_weapon_attack;
/* gem_melee 0.1.50 (Alex, Dec 25 2026: "In order to retain engine behavior could we change the fight distance and attack order at close
 * range to just call eattack with a melee weapon instead"). See cs_fight. */
#ifdef MS_TEST
static int   cfg_no_blow = 0, cfg_cs_on = 0;   /* the offline tests keep the old orders unless a test sets them */
#else
static int   cfg_no_blow = 1, cfg_cs_on = 1;   /* [Charge] NoBlow, [CloseSwitch] Enabled */
#endif
static float cfg_cs_dist = 100.0f;             /* [CloseSwitch] Distance, world units */
static uint32_t cfg_cs_keep = 4000;            /* [CloseSwitch] KeepMs */
static uint32_t st_cs_call, st_cs_go, st_cs_draw, st_cs_no, st_cs_none, st_cs_rng, st_cs_atk, st_no_blow; static int g_cslines;
/* gem_melee 0.1.49 [Stare] (Alex, Dec 21 2026: stance marines "bull charge towards an enemy unit and then stare into their soul for
 * multiple seconds"). eFight walks the unit to 45 units and asks the blow picker; with no blow (a squadmate or a prop on the ray, a bad
 * angle, ...) it orders the walk to 45 again, which is over at once, and asks again: nothing moves or turns the unit and the order never
 * ends (exe+0x8FDCA0 / 0x8FE5F0 / 0x8FE590). The dll left such a unit alone. See stare_check. */
#ifdef MS_TEST
static int   cfg_stare = 0;                /* the offline tests keep the old behaviour unless a test sets it */
#else
static int   cfg_stare = 1;
#endif
static uint32_t cfg_stare_ms = 1000, cfg_stare_rest = 4000;
static float cfg_stare_step = 32.0f;       /* world units from the enemy the unit steps to */
static int   cfg_stare_max = 4;            /* steps in a row without a swing before it takes another enemy or rests */
static char  cfg_stare_busy[2][TLEN] = { "sc_request_tag_fight_attack" };   /* on the unit from the start of a swing to its end (Human_FSM_Fight.inc) */
static int   n_stare_busy = 1, g_starelines;
/* 0.1.49 (Alex, Dec 22 2026): the same against a vehicle. A lone marine hit a Leman Russ three times, then stood at it for 55 s; five
 * hammers stood 96-107 from a Knight's centre. The attack order runs on, so charge_note leaves the unit alone. See stare_veh. */
#ifdef MS_TEST
static int   cfg_stare_veh = 0;
#else
static int   cfg_stare_veh = 1;
#endif
static uint32_t cfg_stare_vms = 1500;
static float cfg_stare_clear = 14.0f;      /* world units between the hull and the spot the unit steps to */
static uint32_t st_vstare, st_vstare_step, st_vstare_rest, st_vstare_ok; static int g_vstarelines;
static uint32_t st_stare, st_stare_step, st_stare_other, st_stare_rest, st_stare_ok, st_stare_drop;
static int   cfg_veh_attack = 1;     /* [Vehicles] CloseOrder: 1 = the close part of a vehicle charge is the attack order (eAttack), 0 = eFight */
/* 0.7.3 hull contact (Alex: units pressed into tanks, never swinging; "target the body volume instead of the centre"): the engine's
 * range test runs unit -> target point (the body volume's centre), and a 3.3 m sword can't get within 3.3 m of a hull centre from
 * the front of a tank (log: stalled at 88 units). A unit under a vehicle attack order that stops moving while still out of reach is
 * "pressed against the hull": for AdjacentMs the stance filter moves the target point to reach x 0.8 in front of the unit before
 * the engine's match, so the weapon fires and the swing lands on the plate it is touching. */
/* 0.7.5: the engine's Range() of the matched ammo params is 0 for melee ammo (the range sits on the weapon set, the ammo has none;
 * 0.7.4 log "reach 0"), so nothing here depends on it any more: the shifted target point is ADJ_AHEAD units in front of the unit
 * (it is touching the hull, any point between it and the centre is on the plate), and "pressed" = stalled within AdjacentMax
 * units of the centre (the vehicle's own half-length; 300 covers a Baneblade's 10 m). */
#define ADJ_AHEAD 10.0f
static uint32_t cfg_adj_ms = 1500;    /* [Vehicles] AdjacentMs */
static float    cfg_adj_extra = 120.0f; /* [Vehicles] AdjacentMax: stalled closer than this (units) to the vehicle centre = pressed against its hull.
                                         * 0.7.6: 120 (was 300): a Russ from any side (0.7.5 log: 48-96), a Baneblade's side; a unit queued behind a
                                         * friend at 155 must not arm and swing at air. Once armed the unit stays armed while its attack order on
                                         * that vehicle runs and it is within 2 x AdjacentMax (0.7.5 re-armed only from a fresh stall, so each shove
                                         * by the engine's approach dropped the range again and the unit ran around the tank, Alex). */
static uint32_t st_adj, st_adj_shift; static int g_adjlines;
static char cfg_contacttag[1][TLEN] = { "hull_contact" };   /* 0.7.4 [Vehicles] ContactTag: set by 40k_human.inc {on contact} when a unit with its melee
                                                            * weapon out touches a vehicle's "ram" volume (Alex: stop at the ram volume, swing at it) */
static int n_contacttag = 1;
static int linked_raw(const uint8_t *e) { return (*(const uint32_t *)(e + cfg_linkoff) >> cfg_linkbit) & 1; }
static uint32_t st_ad_hold, st_ad_draw, st_veh_reject, st_veh_pref;

typedef struct {
    const void *unit;
    uint32_t ad_until;        /* auto-draw hold ends (clock ms), 0 = none */
    uint32_t inf_ms;          /* last scan that saw enemy infantry within [Charge] MaxDistance */
    uint32_t ad_draw_ms;      /* last auto take-item order */
    int auto_drawn;           /* the melee weapon came out through the auto-draw (limits the charge) */
    uint32_t manual_ms;       /* 0.7.12: last "under direct control" log line for this unit */
    uint32_t diag_ms;         /* 0.7.14: last direct-control diagnostic look at this unit (keeps the slot alive) */
    int diag_seen, diag_code; /* 0.7.14: last logged flag state (bit0 prop DE0, bit1 DD8 bit, bit2 IsManualControlled, bit3 manager actor) */
    int ad_diag;              /* 0.7.15: last logged auto-draw state + 1 (0 = none yet) */
    uint32_t probe_ms;        /* 0.7.16: probe running since (0 = none) */
    uint32_t probe_last;      /* 0.7.16: last probe start (ProbeCooldownMs) */
    uint32_t nomelee_until;   /* 0.7.16: probe found no melee weapon: no new probe before this */
    int probe_rej;            /* 0.7.16: guns refused during the running probe */
    uint32_t melee_until;     /* 0.7.18: melee ammo was offered for this unit: it carries a melee weapon until then (KnownMs) */
    uint32_t poll_ms;         /* 0.7.18: last order-poll log line for this unit */
    uint32_t blind_ms;        /* 0.7.19: the poll drew without knowing (no probe / button answer): checked after BlindCheckMs */
    const void *ovt;          /* 0.7.20: front order vtable last logged by the poll */
    uint32_t touch;           /* 0.7.26: last use of this slot (staleness; see unit_of) */
    char gun[72];             /* 0.7.26: name words of the weapon in hand when the dll drew the melee weapon (drawn again when no enemy is in fight range) */
    uint32_t gun_ms;          /* 0.7.26: last ranged re-draw order */
    int blind_ord;            /* 0.7.26: the blind draw replaced an attack order on that enemy (given back if no melee weapon shows) */
    uint32_t fr_ms;           /* 0.7.24: last poll that found an enemy in fight range (or the unit fighting) */
    uint32_t cs_ms;           /* 0.1.50: the engine's close switch gave this unit its attack order (0 = never) */
    char last_gun[72];        /* 0.1.50: name words of the last gun the order poll saw in his hand */
    uint32_t last_gun_ms;
    const uint8_t *cs_tgt;    /* 0.1.51: the enemy of that close switch, and his entity id */
    uint32_t cs_id;
    uint32_t nr_until;        /* 0.1.53: [Stare] found no way to swing: until then he uses his gun on everyone (gave_up) */
    uint32_t gb_ms;           /* 0.1.52: he is to get his gun back in place of the dll's own order, at the next scan (gunback_flush) */
    uint32_t seat_ms, seat_last;   /* 0.1.57: knife at a seated man refused since / last time */
    const void *wo; uint32_t wo_ms; float wx, wy; int wo_n;   /* 0.1.57: on_his_way: his front order, and when and where he last moved; 0.1.58: log lines given for it */
    uint32_t wp_ms; int wp_r;                        /* 0.1.58: on_way_pick: tick + 1 and answer */
    int nr_n;                 /* 0.1.57: gave up that often in a row without a blow in between */
    int gb_try;               /* 0.1.56: ranged_back asked for that once: no scan came by, the next one is appended */
} unit_t;
#define NUNIT 1024                          /* 0.1.42: was 512 */
static unit_t g_unit[NUNIT];
static unit_t *unit_of(const void *u, int make)
{
    uint32_t h = uhash(u) % NUNIT, now = now_ms();
    unit_t *old = NULL, *oldest = &g_unit[h];
    for (int i = 0; i < 16; i++) {
        unit_t *s = &g_unit[(h + i) % NUNIT];
        if (s->unit == u) { s->touch = now ? now : 1; return s; }
        /* 0.7.26: a slot is stale 60 s after its last USE. Before, staleness was the newest of inf_ms / ad_until / diag_ms /
         * probe_last: a unit that only had the newer fields set (fr_ms, ad_draw_ms, melee_until, gun) looked stale as soon as the
         * clock passed 60 s, and ad_until (a future time) made the difference wrap. Any other unit hashing nearby then took the
         * slot: Alex's 0.7.25 log after the first minute - draw cooldown, fight-range mark and auto_drawn all forgotten. */
        if (!old && (!s->unit || (uint32_t)(now - s->touch) > 60000)) old = s;
        if ((uint32_t)(now - s->touch) > (uint32_t)(now - oldest->touch)) oldest = s;
    }
    if (!make) return NULL;
    if (!old) old = oldest;                                         /* 0.1.42: was g_unit[h], any living unit's record */
    memset(old, 0, sizeof *old);
    old->unit = u; old->touch = now ? now : 1;
    return old;
}
/* 0.7.18: carries a melee weapon - offered in the last 20 s, or found (by the probe or any melee offer) within KnownMs. The 20 s
 * window alone forgot a unit's knife between fights, and the engine only offers it when no gun row wins, so most units were
 * "unknown" exactly when it mattered (Alex's attack-order test). */
static uint32_t cfg_known_ms = 300000;     /* [AutoDraw] KnownMs */
static int melee_by_button(const void *u);   /* 0.7.19: the melee_toggle button's own "unit carries a melee item" test (below) */
static void melee_known(const void *u)
{
    unit_t *s = unit_of(u, 1);
    s->melee_until = now_ms() + cfg_known_ms; if (!s->melee_until) s->melee_until = 1;
    s->nomelee_until = 0;
}
static int has_melee(const void *u)
{
    if (carries_melee(u)) return 1;
    uint32_t now = now_ms();
    unit_t *s = unit_of(u, 0);
    if (s && s->melee_until && (int32_t)(s->melee_until - now) > 0) return 1;
    if (s && s->nomelee_until && (int32_t)(s->nomelee_until - now) > 0) return 0;
    /* 0.7.19 (Alex: "if the melee stance button can force the switch, why not run that in fight range?"): ask the button. Its
     * CanApply is what shows it for a unit ({item "melee"} {item_in_box}); cached like the probe's answer. */
    int b = melee_by_button(u);
    if (b == 1) { melee_known(u); return 1; }
    if (b == 0) { s = unit_of(u, 1); s->nomelee_until = now + cfg_nomelee_ms; if (!s->nomelee_until) s->nomelee_until = 1; }
    return 0;
}
static int auto_active(const void *u)
{
    if (!cfg_ad_on) return 0;
    unit_t *s = unit_of(u, 0);
    return s && s->ad_until && (int32_t)(s->ad_until - now_ms()) > 0;
}
static int is_vehicle(const uint8_t *t) { return t && (t[0x30] & 0x02) && !(t[0x30] & 0x04); }
/* gem_melee 0.1.32 (Alex, Dec 6 2026: infantry "aren't engaging fauna with melee, they just take grenades out or shoot"):
 * [FaunaMelee] an enemy fauna unit (vehicle-class actor whose def carries Prop) counts as enemy infantry for the auto-draw,
 * the probe, an order's pick and the charge; its origin may be DrawExtra farther than [AutoDraw] Distance (a wide body).
 * The orders stay the vehicle ones (attack order, hull contact): eFight is the paired hand fight. */
static int   cfg_fm_on = 1;
static char  cfg_fm_prop[TLEN] = "fauna_main";
static float cfg_fm_extra = 60.0f;
static float cfg_leave;                    /* gem_melee 0.1.41-g7: defined with [AutoDraw] below; used by the fauna fight-range stamp */
static uint32_t st_fauna_fr;               /* gem_melee 0.1.41-g7: fight-range stamps from an enemy fauna */
static int is_fauna(const uint8_t *t) { return cfg_fm_on && cfg_fm_prop[0] && core_def_has_prop && is_vehicle(t) && core_def_has_prop(t, cfg_fm_prop); }
static float ad_dist_for(const uint8_t *t) { return is_fauna(t) ? cfg_ad_dist + cfg_fm_extra : cfg_ad_dist; }
static int veh_ordered(const uint8_t *u, const uint8_t *tgt);      /* explicit attack order on that vehicle */
static int tag_stance(const uint8_t *ent) { return vec_has(ent + cfg_enttags, g_tagl, n_tagl) == 1; }
/* 0.7.42 (Alex, Nov 20 2026: "unless the unit has the melee_infantry tag it doesn't cycle their weapons to melee; but if they are in
 * the melee stance, it accepts the ask to use melee"). Black Legion bolter marines (no melee_infantry, a combat knife on the belt)
 * facing a hostile dreadnought had only the melee rows in ammo.set: the engine kept offering melee, the vehicle rule refused it, and
 * their orders flipped every ~0.3 s; the probe also refused any AI unit's guns for a pick to find its knife. Now a human may be
 * switched to melee only while it is in stance (Tag / AlwaysTag) or carries [MeleeStance] AutoMeleeTag (breed tag, copied onto the
 * entity by BreedTags). Any other human: every melee ammo candidate is refused whatever the target, its guns are the engine's choice,
 * and it is never probed, held, drawn for, sent a fight order or charged. Direct control / linked units keep their PASS. Empty
 * AutoMeleeTag = 0.7.41 (every unit). The answer is kept per sim clock value in a direct-mapped table (the KCACHE style): a unit
 * picks a weapon many times in one quant (every candidate x every enemy), so its tags are read once per quant.
 * 0.7.42 review: AutoMeleeTag is a list like the other tag keys (up to NAMT tags, any one of them is enough), so a second tag for the
 * melee-capable breeds (e.g. melee_auto) can join without putting them under [Zerg] Tag; and the cache key also holds the unit's tag
 * vector begin / end, so a tag added or removed under one clock value (the melee_toggle click, a script's AlwaysTag, a paused game)
 * is seen at the next pick instead of after the clock moves (the end moves on any add / remove, both on a reallocation). */
#define NAMT 4
static char cfg_amtag[NAMT * TLEN] = "melee_infantry"; /* [MeleeStance] AutoMeleeTag as read */
static char g_amtag[NAMT][TLEN]; static int n_amtag;  /* split / lowercased; n_amtag 0 = rule off */
static char g_amtag_s[NAMT * TLEN];                   /* the split list again, comma-joined, for the log */
static char g_mml[2 + NAMT][TLEN]; static int n_mml;  /* stance tags + AutoMeleeTag: one pass over the unit's tags (init_tag) */
#define NMMC 1024
static struct { const uint8_t *unit; const void *tb, *te; uint32_t clk; int mm; } g_mmc[NMMC];
static volatile LONG st_nomm, st_mmc_hit;             /* melee candidates refused to units that may not melee; cache hits */
static int g_nmlines, g_nm_ref;                       /* g_nm_ref: the last ms_decide REJECT was a no-melee refusal (own log line) */
static int cfg_am_ai = 0;                  /* gem_melee 0.1.25: [MeleeStance] AutoMeleeAI */
static int mm_tags(const uint8_t *ent);
/* 0.1.54: a human player's man who may melee only to defend himself ([AutoDraw] PlayerUnits=1): not in the stance, no AutoMeleeTag, free
 * to fire. Blade against men (and fauna) inside [AutoDraw] Distance only: no vehicle, no charge from further off. */
static int pl_defend(const uint8_t *ent)
{
    if (!n_amtag || !cfg_ad_on || !cfg_ad_player) return 0;
    const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
    return br && (br[0x398] & 3) == 1 && !ad_player_skip(ent) && !mm_tags(ent);
}
static int may_melee(const uint8_t *ent)
{
    if (!n_amtag) return 1;
    if (cfg_am_ai) {                                                           /* gem_melee 0.1.25 (Alex: "do it for all units"): an AI-controlled human may melee */
        const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
        if (!br || (br[0x398] & 3) != 1) return 1;                             /* a human player's unit keeps the tag rule */
    }
    return mm_tags(ent) || pl_defend(ent);
}
static int mm_tags(const uint8_t *ent)                                          /* melee stance or an AutoMeleeTag */
{
    uint32_t stamp = g_clock ? *g_clock + 1 : 0;
    const void *tb = *(const void *const *)(ent + cfg_enttags), *te = *(const void *const *)(ent + cfg_enttags + 8);
    uint32_t h = (uint32_t)(((uintptr_t)ent >> 4) * 2654435761u) % NMMC;
    if (stamp && g_mmc[h].unit == ent && g_mmc[h].clk == stamp && g_mmc[h].tb == tb && g_mmc[h].te == te) { st_mmc_hit++; return g_mmc[h].mm; }
    int r = vec_has(ent + cfg_enttags, g_mml, n_mml) != 0;                     /* broken vector (-1): as 0.7.41 */
    if (stamp) { g_mmc[h].unit = ent; g_mmc[h].tb = tb; g_mmc[h].te = te; g_mmc[h].clk = stamp; g_mmc[h].mm = r; }
    return r;
}
static int on_his_way(const uint8_t *u), on_way_pick(const uint8_t *u), gun_silent(unit_t *g, uint32_t n), g_gunwait; static uint32_t st_way_pick;   /* 0.1.58 */
static void nomm_refused(const uint8_t *ctx, const char *where)
{
    st_nomm++; g_nm_ref = 1;
    if (!cfg_log || g_nmlines >= 40) return;
    g_nmlines++;
    const uint8_t *ammo = *(const uint8_t *const *)ctx, *ti = *(const uint8_t *const *)(ctx + 0x10);
    char nm[200]; vec_str(ammo + cfg_namtags + TAGS_VEC, nm, sizeof nm);
    logf_("no-melee: [%u ms] unit %p refused \"%s\" vs %p%s: not in melee stance and no AutoMeleeTag tag (%s) (refused %ld)",
          now_ms(), *(void *const *)(ctx + 8), nm, ti ? *(void *const *)(ti + 0x18) : NULL, where, g_amtag_s, (long)st_nomm);
}
/* 0.7.11 (Alex: no melee behaviour and no CQC weapon pull-out while the player drives the unit): a unit under direct control is left
 * alone - the stance ammo filter, the charge, the auto-draw and the reload cancel all skip it. The test is the engine's own
 * eActor::IsManualControlled (game exe+0x7EF8A0: the manual-mode property at actor+0xDE0 (+0x18 != 0) or bit 1 of [[actor+0xDD8]+0x70];
 * the same test the `reset_manual_control` action and the manual-control manager use), found by signature. Not {if user_control}:
 * that is brain+0x398 & 3 == 1 = "belongs to a human player", the PlayerUnits test. */
typedef unsigned char (*ismanual_t)(const void *actor);
static ismanual_t g_ismanual;
/* 0.7.32: eActor::IsManualControlled reads [actor+0xDE0] and [actor+0xDD8] unchecked (see SIG_ISMANUAL). Alex's Nov 10 hosted game:
 * the dedicated server died 26 min in (ACCESS_VIOLATION read at 0x18 in server exe+0x6549A0 <- IsManualControlled <- the dll) on a
 * unit whose +0xDE0 was NULL (a human half torn down). A unit without both components is not under direct control. */
static int ismanual_safe(const uint8_t *ent)
{
    if (!g_ismanual || !ent) return 0;
    if (!*(const void *const *)(ent + 0xDE0) || !*(const void *const *)(ent + 0xDD8)) return 0;
    return g_ismanual(ent) != 0;
}
static int cfg_manual_skip = 1;         /* [MeleeStance] SkipDirectControl */
static uint32_t st_manual;
/* 0.7.12 (Alex: in direct control "it takes my weapon away randomly in CQC" with 0.7.11): second test = the manual-control manager
 * itself (eManualControl, global game exe+0x159E218 / editor 0x140A930, found by signature; none in the server exe): the actor it
 * drives sits at +0x3B0 (the engine getter `mov rax,[rcx+3B0h]`), so the unit the player is in right now is manual whatever the
 * property says. Every skip is logged (per unit every 3 s) so the log shows what the dll did to the driven unit. */
static uint8_t **g_mgr;
static int g_mlines;
static int mgr_actor_is(const uint8_t *ent) { return g_mgr && *g_mgr && *(const uint8_t *const *)(*g_mgr + 0x3B0) == ent; }
static void manual_log(const uint8_t *ent, int prop, int mgr)
{
    if (!cfg_log || g_mlines >= 40) return;
    unit_t *s = unit_of(ent, 1); uint32_t now = now_ms();
    if (s->manual_ms && (uint32_t)(now - s->manual_ms) < 3000) return;
    s->manual_ms = now ? now : 1; g_mlines++;
    logf_("manual: [%u ms] unit %p under direct control (property %d, manager %d): stance filter / charge / auto-draw / reload cancel skipped (skips %u)", now, (const void *)ent, prop, mgr, st_manual);
}
/* 0.7.14 diagnostic (Alex, Nov 8 2026: after leaving direct control the unit still "acted like I was in it"; the 0.7.13 log only ever
 * showed "property 1, manager 0", even while driving): for every unit owned by a human player, log each change of the four inputs
 * separately - the DE0 property value (+0x18), the DD8 +0x70 bit 1 (the two halves of IsManualControlled), IsManualControlled itself,
 * and whether the manager's +0x3B0 is this unit. When IsManualControlled is on but the manager does not name the unit, the manager
 * object's first 0x1000 bytes are searched for the unit pointer (to find the right offset). [MeleeStance] DiagManual, 300 lines/mission. */
static int cfg_manual_diag = 0;          /* 0.7.35: off by default - manual_diag() makes a VirtualQuery call per weapon pick */
static int g_mdiag;
static int readable(const void *p, size_t n)
{
    const uint8_t *a = (const uint8_t *)p;
    while (n) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !mi.Protect) return 0;
        size_t left = (size_t)((const uint8_t *)mi.BaseAddress + mi.RegionSize - a);
        if (left >= n) return 1;
        a += left; n -= left;
    }
    return 1;
}
static void manual_diag(const uint8_t *ent)
{
    if (!cfg_log || !cfg_manual_diag) return;
    const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
    if (!br || !readable(br + 0x398, 1) || (br[0x398] & 3) != 1) return;        /* human player's units only */
    const uint8_t *pde0 = *(const uint8_t *const *)(ent + 0xDE0);
    unsigned long long v18 = (pde0 && readable(pde0 + 0x18, 8)) ? *(const unsigned long long *)(pde0 + 0x18) : 0;
    const uint8_t *dd8 = *(const uint8_t *const *)(ent + 0xDD8);
    int bit = (dd8 && readable(dd8 + 0x70, 4)) ? (int)((*(const uint32_t *)(dd8 + 0x70) >> 1) & 1) : 0;
    int ism = g_ismanual ? ismanual_safe(ent) : -1;
    const uint8_t *mo = g_mgr ? *g_mgr : NULL;
    const uint8_t *ma = (mo && readable(mo + 0x3B0, 8)) ? *(const uint8_t *const *)(mo + 0x3B0) : NULL;
    int code = (v18 != 0) | (bit << 1) | ((ism == 1) << 2) | ((ma == ent) << 3);
    unit_t *s = unit_of(ent, 1);
    uint32_t now = now_ms();
    s->diag_ms = now ? now : 1;
    int first = !s->diag_seen, prev = s->diag_code;
    if (!first && prev == code) return;
    s->diag_seen = 1; s->diag_code = code;
    if (first && !code) return;                                                 /* plain unit, never manual: nothing to say */
    if (g_mdiag >= 300) return;
    g_mdiag++;
    logf_("mdiag: [%u ms] unit %p state %d -> %d: prop DE0(+18)=%llX, DD8+70 bit1=%d, IsManualControlled=%d | manager %p, +3B0=%p%s",
          now, (const void *)ent, first ? -1 : prev, code, v18, bit, ism, (const void *)mo, (const void *)ma, ma == ent ? " (THIS unit)" : "");
    if (mo && (code & 4) && !(code & 8) && readable(mo, 0x1000)) {
        char b[256]; int n = 0, hits = 0;
        for (int off = 0; off < 0x1000 && hits < 8; off += 8)
            if (*(const uint8_t *const *)(mo + off) == ent) { n += snprintf(b + n, sizeof b - n, " +0x%X", off); hits++; }
        if (hits) logf_("mdiag:   unit pointer found in the manager at%s", b);
        else logf_("mdiag:   unit pointer not in the manager's first 0x1000 bytes");
    }
}
/* 0.7.17 (jetpack session, Nov 9 2026): units another dll is driving carry a script tag (teleport: `tp_jetpack` from jetpack_start
 * to teleport_end, while its GiveOrder lock refuses every order) - left alone like direct control. [MeleeStance] SkipTags */
/* 0.7.28 (Alex): also `hidden` and `melee_disabled` - script tags that switch the dll off for a unit */
static char cfg_skiptags[8][TLEN] = { "tp_jetpack", "hidden", "melee_disabled", "disable_melee", "valkyrie", "sensor_off", "tp_leap" };   /* 0.1.48-g1: tp_leap = in a leap (Lictor) */
static int n_skiptags = 7, g_skiplines;
/* 0.7.28 (Alex): the same units are no targets for the dll either, and neither are call-ins: every Valkyrie carries `valkyrie`
 * (airborne_main.inc), every dormant call-in / spawner `sensor_off` (40k_spawners). A weapon pick against such a target goes
 * straight to the engine (no stance filter, no charge, no auto-draw), and the fight-range poll does not see it as an enemy.
 * tp_jetpack is not in this list: a jumping marine is still an enemy. [MeleeStance] IgnoreTargetTags */
static char cfg_tgttags[8][TLEN] = { "hidden", "melee_disabled", "valkyrie", "sensor_off" };
static int n_tgttags = 4;
static volatile LONG st_tgt_ignored;
static int ignored_target(const uint8_t *t)
{
    return t && n_tgttags && vec_has(t + cfg_enttags, cfg_tgttags, n_tgttags) == 1;
}
/* gem_melee 0.1.31 ([Jump]): a unit an AI jump was ordered for within the last JUMP_HOLD_MS is left alone like a SkipTags unit.
 * Its `tp_jetpack` tag only appears when the jump begins; until then the dll's own orders would land behind the jump order. */
#define JUMP_HOLD_MS 1000u
#define NJHOLD 32
static struct { const void *unit; uint32_t ms; } g_jump_hold[NJHOLD];
static uint32_t g_jump_hold_last; static int g_jump_hold_i;
static int jump_busy(const uint8_t *ent)
{
    uint32_t now = g_clock ? *g_clock : 0;
    if (!g_jump_hold_last || (uint32_t)(now - g_jump_hold_last) >= JUMP_HOLD_MS) return 0;
    for (int i = 0; i < NJHOLD; i++) if (g_jump_hold[i].unit == ent && (uint32_t)(now - g_jump_hold[i].ms) < JUMP_HOLD_MS) return 1;
    return 0;
}
static int in_manual(const uint8_t *ent)
{
    if (!ent || !(ent[0x30] & 0x02)) return 0;
    if (jump_busy(ent)) return 1;                                               /* gem_melee 0.1.31 */
    if (n_skiptags && vec_has(ent + cfg_enttags, cfg_skiptags, n_skiptags) == 1) {
        if (cfg_log && g_skiplines < 20) { g_skiplines++; logf_("skip: [%u ms] unit %p carries a SkipTags tag: left alone", now_ms(), (const void *)ent); }
        return 1;
    }
    manual_diag(ent);                                                           /* 0.7.14 */
    if (!cfg_manual_skip) return 0;
    int prop = ismanual_safe(ent), mgr = mgr_actor_is(ent);
    if (!prop && !mgr) return 0;
    st_manual++;
    manual_log(ent, prop, mgr);
    return 1;
}
/* Explicit orders: the unit's current order = the front of its brain's order queue (brain = entity+0xDC8; queue active
 * when [brain+0x39C] & 0x1000: deque map +0x70, map size +0x78, offset +0x80, count +0x88; otherwise the override order
 * at brain+0xF0, which MP client brains use for every order; = the engine getter game exe+0x9056C0). AI battle fights do
 * not use this queue (eOutdoorsBattle keeps its own), so an eAttack / eAttackBasic / eFight at the front that the dll did
 * not add came from the player (or a script command). Target ref at order+0x40: type +0x48 (1 = entity), entity +0x58. */
static void **g_vt_attack, **g_vt_attackb, **g_vt_fight;
#define NMINE 2048                          /* 0.7.39: was 64; 0.1.57: was 256, one ring: now 512 buckets of 4 by order address, emptied by mine_purge */
#define MBKT 4
/* orders the dll added (charge), newest overwrite oldest. 0.1.43: with class and unit: the address alone took a player's order
 * that was made where an old one of the dll's had been freed for the dll's own */
typedef struct { const void *o; void **vt; const void *unit; uint32_t ms, seen; } mine_t;   /* seen: last poll that found it in the queue */
static mine_t g_mine[NMINE];
static int g_mine_i, g_vlines;
static uint32_t mine_h(const void *o) { return (uint32_t)(((uint64_t)((uintptr_t)o >> 4) * 0x9E3779B97F4A7C15ull) >> 55) * MBKT; }   /* 0..511 */
static void **order_vt(const void *o) { return (uintptr_t)o > 0xFFFF ? *(void **const *)o : NULL; }       /* read before the order is handed over */
static void mine_add(const void *unit, const void *o, void **vt)
{
    if (!o) return;
    mine_t *b = &g_mine[mine_h(o)]; int k = -1;
    for (int i = 0; i < MBKT && k < 0; i++) if (b[i].o == o || !b[i].o) k = i;
    if (k < 0) { k = g_mine_i & (MBKT - 1); g_mine_i++; }
    b[k].o = o; b[k].vt = vt; b[k].unit = unit; b[k].ms = b[k].seen = g_clock ? *g_clock : 0;
}
static int is_mine(const void *unit, const void *o)          /* o: an order in the unit's queue now */
{
    if (!o) return 0;
    const mine_t *b = &g_mine[mine_h(o)];
    for (int i = 0; i < MBKT; i++) if (b[i].o == o && b[i].unit == unit && b[i].vt == order_vt(o)) return 1;
    return 0;
}
static void *front_order(const uint8_t *ent)
{
    const uint8_t *b = *(const uint8_t *const *)(ent + 0xDC8);
    if (!b) return NULL;
    if (*(const uint32_t *)(b + 0x39C) & 0x1000) {
        if (*(const int32_t *)(b + 0x88) <= 0) return NULL;
        uint64_t off = *(const uint64_t *)(b + 0x80), ms = *(const uint64_t *)(b + 0x78);
        void **const *map = *(void **const *const *)(b + 0x70);
        if (!map || !ms || (ms & (ms - 1)) || ms > 0x100000) return NULL;
        void **blk = map[(off >> 1) & (ms - 1)];
        return blk ? blk[off & 1] : NULL;
    }
    return *(void *const *)(b + 0xF0);
}
/* target entity of the attack / melee order the unit is running, else NULL; own = 0: only explicit orders (player / script),
 * not the dll's own charge orders */
static const uint8_t *order_target(const uint8_t *ent, int own)
{
    if (!g_vt_attack && !g_vt_fight) return NULL;
    const uint8_t *o = (const uint8_t *)front_order(ent);
    if (!o) return NULL;
    void **vt = *(void **const *)o;
    if (vt != g_vt_attack && vt != g_vt_attackb && vt != g_vt_fight) return NULL;
    if (!own && is_mine(ent, o)) return NULL;
    if (*(const uint32_t *)(o + 0x48) != 1) return NULL;
    return *(const uint8_t *const *)(o + 0x58);
}
static const uint8_t *explicit_target(const uint8_t *ent) { return order_target(ent, 0); }
/* 0.7.16: the unit is running the melee order (eFight) on this enemy right now */
static int fight_running(const uint8_t *ent, const uint8_t *tgt)
{
    /* gem_melee 0.1.41-g8: with [Charge] WeaponAttack the melee order of a unit holding its melee weapon is the attack order */
    if (cfg_weapon_attack && tgt && vec_has(ent + cfg_enttags, g_ctagl, 1) == 1 && explicit_target(ent) == tgt) return 1;
    if (!g_vt_fight) return 0;
    const uint8_t *o = (const uint8_t *)front_order(ent);
    if (!o || *(void **const *)o != g_vt_fight) return 0;
    return *(const uint32_t *)(o + 0x48) == 1 && *(const uint8_t *const *)(o + 0x58) == tgt;
}
static int veh_ordered(const uint8_t *u, const uint8_t *tgt)
{
    const uint8_t *t = explicit_target(u);
    int r = t && t == tgt;
    if (r && cfg_log && g_vlines < 20) { g_vlines++; logf_("vehicles: unit %p was ordered onto vehicle %p, melee allowed, no retarget", (const void *)u, (const void *)tgt); }
    return r;
}

/* 0.7.29 zerg (Alex: replaces the melee_inf_atk mission triggers - "charge from 80m, I don't want the lua logic getting them
 * pinned down, they should zerg in"). The triggers took every human with a melee weapon in hand (`melee_capable`) and a located
 * enemy human within 74 m, dropped its orders and gave it an attack order. Here: an AI-owned human (not a human player's unit:
 * his switch is the melee toggle) that HOLDS its melee weapon, not one the dll's fight-range draw put in its hand, counts as in
 * melee stance against an enemy human within [Zerg] Distance: guns refused, run, then the fight order (the stance charge), and
 * the charge order is given again whenever something else (the bot's Lua squad orders) replaced it. */
/* gem_melee 0.1.30 (players, 1.0.6 / Melee 0.1.29: "friendly AI gets stuck trying to engage friendly units or player units
 * in melee"): every target pick and every order below asks the engine's live relation (core_not_ally, pen's finder) as well as
 * the owner byte. Until then a different owner, or an owner pair once marked in g_hostile (kept for the whole battle), was
 * enough. `where` names the path in the log, so a refusal shows which rule had picked an ally. */
static volatile LONG st_friend;
static int g_frlines;
static int is_friend(const uint8_t *a, const uint8_t *b, const char *where)
{
    if (!a || !b) return 0;
    if (a[0xDA8] == b[0xDA8]) return 1;
    if (!core_not_ally || core_not_ally((void *)a, (void *)b)) return 0;
    st_friend++;
    if (cfg_log && where && g_frlines < 60) { g_frlines++; logf_("friend: [%u ms] unit %p (player %u) -> %p (player %u): ally or untargetable by the engine, no melee (%s; refusals %ld)", now_ms(), (const void *)a, a[0xDA8], (const void *)b, b[0xDA8], where, (long)st_friend); }
    return 1;
}
static int cfg_zerg_on = 1;                /* [Zerg] Enabled */
static float cfg_zerg_dist = 1600.0f;      /* [Zerg] Distance (20 units = 1 m) */
static uint32_t cfg_zerg_reorder = 700;    /* [Zerg] ReorderMs: how soon a replaced charge order is given again */
static char cfg_zerg_tag[1][TLEN] = { "melee_infantry" };   /* [Zerg] Tag (empty = any AI unit holding melee, the 0.7.29 rule) */
static volatile LONG st_zerg, st_zerg_reorder;
static int g_zlines;
/* 0.1.53: downed = the tag, or the engine's own state: the tag's event never fires for AI- and bot-owned men, so a downed bot (300-400 s on
 * the ground) was a live enemy "in fight range" for every knife near him. The weapon hook's own refusal below still goes by the tag only. */
static int is_down(const uint8_t *e)
{
    return cfg_down_on && (vec_has(e + cfg_enttags, cfg_downtag, 1) == 1 || ((e[0x30] & 0x04) && vs_down(e)));
}
static int gave_up(const uint8_t *u, uint32_t now);                              /* 0.1.53: body before enemy_within */
/* 0.1.57 (test_knives_d, Dec 26 2026): close range was distance only. Two men with a solid wall between them, or one on a platform and one
 * under it, both put the gun away: they ran round the wall out of cover, or stood there with the blade. Now one of the two must SEE the
 * other (eSensor at actor+0xDD0, record lists +0x268 + k x 0x18, record +0x18 the unit, +0x10 bit 29 = in sight at the last update; the
 * layout GEM ScriptExt {seen} reads) and they must stand on about the same level. An attacker from behind sees his man: that counts. */
static int cfg_sight = 1;                    /* [AutoDraw] NeedSight */
static float cfg_maxup = 40.0f;              /* [AutoDraw] MaxHeight: more than this apart in height AND steeper than 0.6 = another floor */
static uint32_t st_nosight, st_nolevel, st_seatknife;
static int g_reachlines, g_reachyes;
static int rec_visible(const uint8_t *a, const uint8_t *b, uint32_t fl[2])      /* 1 = a sees b, 0 = not, -1 = a has no working sensor; fl = the record's two flag words */
{
    fl[0] = fl[1] = 0;
    if (!(a[0x30] & 0x02)) return -1;
    const uint8_t *s = *(const uint8_t *const *)(a + 0xDD0);
    if ((uintptr_t)s < 0x10000 || s[0x18]) return -1;
    for (int k = 0; k < 4; k++) {
        const uint8_t *const *p = *(const uint8_t *const *const *)(s + 0x268 + k * 0x18), *const *e = *(const uint8_t *const *const *)(s + 0x270 + k * 0x18);
        if (!p || e < p || e - p > 256) continue;
        for (; p < e; p++) if (*p && *(const uint8_t *const *)(*p + 0x18) == b) {
            fl[0] = *(const uint32_t *)(*p + 0x10); fl[1] = *(const uint32_t *)(*p + 0x14);
            return (fl[0] >> 29) & 1;
        }
    }
    return 0;
}
#define NREACH 1024
static struct { const void *u, *t; uint32_t clk; int r; } g_rc[NREACH];         /* the answer of this quant: a pick asks once per ammo */
static struct { const void *u, *t; int r; } g_rl[256];                          /* the answer last logged for the pair */
static int can_reach0(const uint8_t *u, const uint8_t *t)
{
    float dx = *(const float *)(u + 0x74) - *(const float *)(t + 0x74), dy = *(const float *)(u + 0x78) - *(const float *)(t + 0x78),
          dz = fabsf(*(const float *)(u + 0x7C) - *(const float *)(t + 0x7C)), d2 = dx * dx + dy * dy;
    int lvl = cfg_maxup <= 0.0f || dz <= cfg_maxup || dz * dz <= 0.36f * d2, a = -2, b = -2, ok = lvl;
    uint32_t fa[2] = { 0, 0 }, fb[2] = { 0, 0 };
    if (lvl && cfg_sight) {
        a = rec_visible(u, t, fa);
        if (a != 1) { b = rec_visible(t, u, fb); ok = b == 1 || (a < 0 && b < 0); }
    }
    if (!lvl) st_nolevel++; else if (!ok) st_nosight++;
    if (cfg_log && (ok ? g_reachyes < 40 : g_reachlines < 80)) {
        uint32_t h = (uint32_t)(((uintptr_t)u >> 4) * 0x9E3779B1u ^ ((uintptr_t)t >> 4) * 0x85EBCA6Bu) >> 24;
        if (g_rl[h].u != u || g_rl[h].t != t || g_rl[h].r != ok + 1) {
            g_rl[h].u = u; g_rl[h].t = t; g_rl[h].r = ok + 1; if (ok) g_reachyes++; else g_reachlines++;
            logf_("reach: [%u ms] unit %p and %p at %.0f, height %.0f: %s (sees him %d flags %08X %08X, is seen %d flags %08X %08X; -1 no sensor, -2 not asked)", now_ms(), (const void *)u, (const void *)t, sqrtf(d2), dz,
                  ok ? "yes" : lvl ? "NO, not in sight" : "NO, another floor", a, fa[0], fa[1], b, fb[0], fb[1]);
        }
    }
    return ok;
}
static int can_reach(const uint8_t *u, const uint8_t *t)
{
    if (!g_clock) return can_reach0(u, t);
    uint32_t c = *g_clock, h = (uint32_t)(((uintptr_t)u >> 4) * 0x9E3779B1u ^ ((uintptr_t)t >> 4) * 0x85EBCA6Bu) >> 22;
    if (g_rc[h].r && g_rc[h].u == u && g_rc[h].t == t && g_rc[h].clk == c) return g_rc[h].r - 1;
    int k = can_reach0(u, t);
    g_rc[h].u = u; g_rc[h].t = t; g_rc[h].clk = c; g_rc[h].r = k + 1;
    return k;
}
static int zerg_unit(const uint8_t *ent, const uint8_t *ti)
{
    if (!cfg_zerg_on || !ent || !ti || !(ent[0x30] & 0x04)) return 0;
    const uint8_t *tg = *(const uint8_t *const *)(ti + 0x18);
    if (!tg || tg == ent || !(tg[0x30] & 0x04) || tg[0xDA8] == ent[0xDA8] || linked_raw(tg)) return 0;
    if (vec_has(ent + cfg_enttags, g_ctagl, 1) != 1) return 0;                   /* melee weapon in hand */
    if (is_friend(ent, tg, "zerg")) return 0;                                   /* gem_melee 0.1.30 */
    /* 0.7.30 (Alex: "this will take over the units that pull swords out in combat"): only units carrying the breed tag
     * (melee-only breeds: `melee_infantry`, copied onto the entity by BreedTags) */
    if (cfg_zerg_tag[0][0] && vec_has(ent + cfg_enttags, cfg_zerg_tag, 1) != 1) return 0;
    const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
    if (!br || (br[0x398] & 3) == 1) return 0;                                  /* a human player's unit */
    unit_t *us = unit_of(ent, 0);
    if (us && us->auto_drawn) return 0;                                         /* the dll drew it for a close fight: gun comes back */
    float dx = *(const float *)(ent + 0x74) - *(const float *)(ti + 0x28);
    float dy = *(const float *)(ent + 0x78) - *(const float *)(ti + 0x2C);
    return dx * dx + dy * dy <= cfg_zerg_dist * cfg_zerg_dist;
}
static int front_is_mine(const uint8_t *ent)
{
    return is_mine(ent, front_order(ent));
}

/* 0.7.39 */
#define PLINES 400                          /* extra log lines per mission for a human player's units */
static int g_pclines, g_xlines, g_vfreelines;
static uint32_t st_explicit, st_veh_free, st_redirect, st_ghost;
static int g_ghostlines;
static int cfg_ghost = 1;                   /* 0.7.41: the recorded-vs-real position test in charge_note (the self-test's fakes have no entity position) */
static int player_owned(const uint8_t *ent)
{
    const uint8_t *br = ent ? *(const uint8_t *const *)(ent + 0xDC8) : NULL;
    return br && (br[0x398] & 3) == 1;
}
static int charging_infantry(const uint8_t *ent);   /* defined after the charge tables */

/* what to do with this candidate: PASS (vanilla), REJECT (not melee, unit in stance), MELEE (melee ammo, unit in stance) */
static float ti_dist2(const uint8_t *ent, const uint8_t *ti)                   /* 0.1.54: to where the sensor record has the enemy, squared */
{
    float dx = *(const float *)(ent + 0x74) - *(const float *)(ti + 0x28), dy = *(const float *)(ent + 0x78) - *(const float *)(ti + 0x2C),
          dz = *(const float *)(ent + 0x7C) - *(const float *)(ti + 0x30);
    return dx * dx + dy * dy + dz * dz;
}
static int ms_decide(const uint8_t *ctx)
{
    g_nm_ref = 0;
    if (!cfg_enabled || !ctx) return PASS;
    const uint8_t *ammo = *(const uint8_t *const *)ctx;
    const uint8_t *ent  = *(const uint8_t *const *)(ctx + 8);
    if (!ammo || !ent) return PASS;
    if (!(ent[0x30] & 0x04)) return PASS;                                       /* humans only */
    if (in_manual(ent)) return PASS;                                            /* 0.7.11: under direct control, the player chooses */
    if (is_linked(ent)) return PASS;                                            /* crew/passenger */
    int m = vec_has(ammo + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags);
    if (m < 0) return PASS;
    int ts = tag_stance(ent);
    if (!ts && !may_melee(ent)) {                                               /* 0.7.42: no stance, no AutoMeleeTag: never melee, guns are the engine's */
        if (!m) return PASS;
        nomm_refused(ctx, "");
        return REJECT;
    }
    unit_t *way = NULL;                                                         /* 0.1.58: a player's man on his way, no blade in hand: guns are his again at once (a draw or a probe begun before the click held them) */
    if (!ts && pl_defend(ent) && vec_has(ent + cfg_enttags, g_ctagl, 1) != 1 && on_way_pick(ent)) {
        way = unit_of(ent, 1); way->probe_ms = 0;
        if (way->ad_until) { way->ad_until = 0; way->ad_draw_ms = 0; }
    }
    if (m) {
        if (cfg_log && g_seenlines < 60 && !carries_melee(ent)) {                /* 0.7.15: first melee offer per unit (auto-draw arms on it) */
            g_seenlines++;
            char nm[200]; vec_str(ammo + cfg_namtags + TAGS_VEC, nm, sizeof nm);
            logf_("seen: [%u ms] unit %p offered melee ammo \"%s\" (stance %d): auto-draw armed for %d ms", now_ms(), (const void *)ent, nm, ts, SEEN_MS);
        }
        melee_seen(ent);                                                        /* any human: carried-melee record (auto-draw) */
        melee_known(ent);                                                       /* 0.7.18: long memory */
        if (way && (way->gun[0] || way->last_gun[0]) && !gun_silent(way, now_ms())) { st_way_pick++; return REJECT; }   /* 0.1.58: the move first; no gun, or none picked for 10 s: the knife */
        if (!ts && pl_defend(ent)) {                                            /* 0.1.54: a player's man outside the stance: the blade for men inside fight range only */
            const uint8_t *di = *(const uint8_t *const *)(ctx + 0x10), *dt = di ? *(const uint8_t *const *)(di + 0x18) : NULL;
            float dr = dt ? ad_dist_for(dt) * (cfg_leave > 1.0f ? cfg_leave : 1.0f) : 0.0f;
            if (!dt || (!(dt[0x30] & 0x04) && !is_fauna(dt)) || ti_dist2(ent, di) > dr * dr || !can_reach(ent, dt)) { nomm_refused(ctx, ", a player's man defends himself in fight range only"); return REJECT; }
        }
    }
    if (!ts) {                                                                  /* 0.1.53: he gave up on the blade: no melee pick against men (the knife row stands above the melta's in ammo.set), guns are the engine's */
        const uint8_t *gi = *(const uint8_t *const *)(ctx + 0x10), *gt = gi ? *(const uint8_t *const *)(gi + 0x18) : NULL;
        if (gt && (gt[0x30] & 0x04) && gave_up(ent, now_ms()) && !is_fauna(gt)) return m ? REJECT : PASS;
        if (m && gt && (gt[0x30] & 0x04) && linked_raw(gt)) {                    /* 0.1.57: the engine's own pick: a knife at a man in a bunker or on a gun (they stood under the windows and were shot). He has a gun: that one */
            unit_t *gs = unit_of(ent, 0); uint32_t sn = now_ms();
            if (gs && (gs->gun[0] || gs->last_gun[0]) && !gun_silent(gs, sn)) { st_seatknife++; return REJECT; }   /* 10 s without any gun pick: his gun is empty, the knife then */
        }
    }
    if (!ts && zerg_unit(ent, *(const uint8_t *const *)(ctx + 0x10))) {         /* 0.7.29: AI melee holder, enemy human within 80 m */
        st_zerg++;
        if (cfg_log && g_zlines < 40) { g_zlines++; logf_("zerg: [%u ms] unit %p holds melee, enemy %p within %.0f: treated as melee stance (picks %ld)", now_ms(), (const void *)ent, *(void *const *)(*(const uint8_t *const *)(ctx + 0x10) + 0x18), cfg_zerg_dist, (long)st_zerg); }
        return m ? MELEE : REJECT;
    }
    if (!ts && m) {                                                             /* 0.1.57: a man with a gun: no knife for an enemy near by whom he cannot get at (wall, other floor) */
        const uint8_t *wi = *(const uint8_t *const *)(ctx + 0x10), *wt = wi ? *(const uint8_t *const *)(wi + 0x18) : NULL;
        const unit_t *ws = unit_of(ent, 0); float wr = (wt ? ad_dist_for(wt) : 0.0f) * (cfg_leave > 1.0f ? cfg_leave : 1.0f);
        if (wt && ((wt[0x30] & 0x04) || is_fauna(wt)) && ws && (ws->gun[0] || ws->last_gun[0]) && ti_dist2(ent, wi) <= wr * wr && !can_reach(ent, wt)) return REJECT;
    }
    if (cfg_veh_on && m) {                                                      /* hand melee against a vehicle */
        const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
        const uint8_t *tg = ti ? *(const uint8_t *const *)(ti + 0x18) : NULL;
        if (is_vehicle(tg) && !is_fauna(tg) && vec_has(ammo + cfg_ammotags + TAGS_VEC, cfg_vtags, n_vtags) == 1) {
            if (veh_ordered(ent, tg)) return ts ? MELEE : PASS;                 /* told to attack this vehicle */
            if (!ts) { st_veh_reject++; return REJECT; }                        /* only stance units melee vehicles */
            if (order_target(ent, 1) == tg) return MELEE;                       /* 0.7.1: already charging it (dll order): infantry-first no longer pulls the weapon (units stood beside tanks) */
            unit_t *s = unit_of(ent, 0);
            /* 0.7.39 (Alex, Nov 15 2026 3v3: stance Sternguard stood doing nothing; server log: melee vs a vehicle refused every
             * tick, "enemy infantry within 400 seen 65 ms ago"): infantry first only holds while the unit HAS a charge on
             * infantry. With none (the scan keeps choosing the vehicle; the infantry it glimpsed is never offered as a melee
             * target) the refusal left it with no weapon at all - guns are refused by the stance. Now it takes the vehicle. */
            if (s && s->inf_ms && (uint32_t)(now_ms() - s->inf_ms) < cfg_inf_ms && !charging_infantry(ent)) {
                st_veh_free++;
                if (cfg_log && g_vfreelines < 40) { g_vfreelines++; logf_("vehicles: [%u ms] unit %p enemy infantry seen %u ms ago but no charge on it: melee vs vehicle %p allowed (%u)", now_ms(), (void *)ent, now_ms() - s->inf_ms, (void *)tg, st_veh_free); }
                return MELEE;
            }
            if (s && s->inf_ms && (uint32_t)(now_ms() - s->inf_ms) < cfg_inf_ms) {                                    /* infantry first */
                st_veh_pref++;
                if (cfg_log && g_vreflines < 20) { g_vreflines++; logf_("vehicles: [%u ms] unit %p melee vs vehicle %p refused: enemy infantry within %.0f seen %u ms ago (refusals %u)", now_ms(), (void *)ent, (void *)tg, cfg_inf_range, now_ms() - s->inf_ms, st_veh_pref); }
                return REJECT;
            }
            return MELEE;
        }
    }
    if (!ts && !auto_active(ent) && cfg_probe_on) {                             /* 0.7.16 probe running: guns refused for this pick */
        unit_t *ps = unit_of(ent, 0);
        uint32_t pnow = now_ms();
        if (ps && ps->probe_ms && (uint32_t)(pnow - ps->probe_ms) < cfg_probe_ms * 4) {
            if (m) {
                ps->probe_ms = 0; ps->nomelee_until = 0; st_probe_ok++;
                if (cfg_log && g_plines < 60) {
                    g_plines++;
                    char nm[200]; vec_str(ammo + cfg_namtags + TAGS_VEC, nm, sizeof nm);
                    logf_("probe: [%u ms] unit %p melee found (\"%s\", %d guns refused): auto-draw armed (found %u, none %u)", pnow, (const void *)ent, nm, ps->probe_rej, st_probe_ok, st_probe_fail);
                }
                /* 0.7.18: a far probe only learns the answer - taking the melee pick at 50 m would swap the weapon twice */
                const uint8_t *pti = *(const uint8_t *const *)(ctx + 0x10);
                if (pti) {
                    float dx = *(const float *)(ent + 0x74) - *(const float *)(pti + 0x28);
                    float dy = *(const float *)(ent + 0x78) - *(const float *)(pti + 0x2C);
                    float pad = ad_dist_for(*(const uint8_t *const *)(pti + 0x18));
                    if (dx * dx + dy * dy > pad * pad) return REJECT;
                }
                return MELEE;
            }
            ps->probe_rej++; st_probe_rej++;
            return REJECT;
        }
    }
    if (!ts && !auto_active(ent)) return PASS;                                  /* not in melee stance (toggle / always tag / auto-draw hold) */
    if (m) return MELEE;
    return has_melee(ent) ? REJECT : PASS;                  /* no melee weapon seen on him: keep his guns (0.7.18: long memory) */
}

/* ---------------------------------------------------------------- charge */
#define REFSZ 0x100
typedef struct {
    __attribute__((aligned(16))) uint8_t uref[REFSZ];   /* weak refs: the engine clears them if the entity goes */
    __attribute__((aligned(16))) uint8_t tref[REFSZ];
    uint8_t *unit, *tgt;
    float dist;
    uint32_t clock;
    int ff;                 /* 0.7.24: fight order even when the melee weapon is not in hand */
    int pl;                 /* 0.7.39: the target is the player's own attack-order target */
    int force, step; float sx, sy;   /* 0.1.49 [Stare]: takes the place of a stuck fight order; step: a run to (sx, sy) */
    int used, veh, stalled; /* veh: target is a vehicle (0.7); stalled: re-order after a stall (0.7.8: vs a vehicle = attack order, no second run) */
} pend_t;
#define NPEND 256                           /* 0.7.39: was 64 (a full queue drops the charge silently) */
static pend_t g_pend[NPEND];

/* per unit: last charge order (ms, target as a weak ref, distance when ordered / last seen closing) and last take-item order */
typedef struct {
    const void *unit, *tgt; uint32_t ms, draw_ms, chk_ms; float lastd; int has_ref, held;   /* held: 0 unknown, 1 melee in hand, 2 not */
    int phase; float ox, oy;                 /* phase: 1 = move order running at the enemy (ox/oy = its position then), 2 = attack order */
    float ux, uy; int stalls;                /* 0.7.1: the unit's own position at the last stall sample, stalled samples in a row */
    uint32_t vchk_ms, adj_until; float vux, vuy; const void *adj_tgt;   /* 0.7.3: hull-contact sample vs a vehicle, and the "pressed against it" window */
    const void *otgt; int ogo;               /* 0.7.17: last logged order-path pick (enemy, decision + 1) */
    int pl;                                  /* 0.7.39: this target is the one the player ordered: no switch to another enemy while it lives */
    uint32_t nolead_ms, nosmooth_ms, sm_ms, wait_ms, defer_ms; float lead_s; void *run_order; int hold_why, hold_st; void *last_o, *own[16]; int own_n; uint32_t rdefer_ms; const void *up_o; uint32_t up_ms;   /* 0.1.55 */   /* gem_melee S24 / S25 (0.1.6: last_o / own[] = the newest order the dll added to this unit and the orders of the chain it is on, rdefer_ms = an order that replaces is kept for a scan; 0.1.5: hold_why / hold_st = what set nosmooth_ms, an SW_ code, and the order's state then; log only): last stall re-order (runs unled for LEAD_STALL_MS after it); last impossible in-place re-aim; last in-place re-aim; a run order seen planning; the lead time the running order was aimed with, s; the run order this unit was given last */
    uint32_t sg_ms, sg_poll, sg_rest, sg_fix, pk_ms; float sg_x, sg_y; int sg_n, pk_why; const void *pk_by; const void *sg_vt, *sg_last; int sg_veh; float vreach;   /* 0.1.49: the vehicle sg_* speak of, a step at it is out, the blade's range */   /* 0.1.49 [Stare]: still since / last look / resting since / last
                                              * recovery, where it stood, recoveries in a row; the last blow pick (BlowProbe=1): why there was no blow, what was on the ray */
    __attribute__((aligned(16))) uint8_t tref[REFSZ];
} last_t;
static float cfg_close = 150.0f;         /* [Charge] CloseDistance: inside it the attack order, outside a move order to the enemy */
static float cfg_refresh = 40.0f;        /* [Charge] MoveRefreshUnits: the move order is re-issued when the enemy moved this far from the ordered spot (0.7.9: 40, was 80) */
static float cfg_refresh_frac = 0.4f;    /* 0.7.13 [Charge] MoveRefreshFraction: ... or this fraction of the current distance, whichever is larger. Alex's Nov 8 game
                                          * log: a unit ran at an enemy that was itself charging about; its goal moved 40+ every RefreshMs 400, every re-issued
                                          * move restarted the run (the unit stops and re-paths), and it hung 400-1000 units off for 90 s. At 500 units the
                                          * goal now has to move 200 (a running enemy: ~2 s) before the run is re-aimed; inside CloseDistance the attack order. */
static float cfg_refresh_max = 200.0f;   /* gem_melee S23 [Charge] MoveRefreshMaxUnits: ... and never more than this (0 = no upper limit, the 0.7.42 rule) */
static int goal_moved(float d, float mx, float my)
{
    float thr = cfg_refresh;
    if (cfg_refresh_frac > 0.0f && d * cfg_refresh_frac > thr) thr = d * cfg_refresh_frac;
    if (cfg_refresh_max > 0.0f && thr > cfg_refresh_max) thr = cfg_refresh_max;   /* gem_melee S23 */
    return mx * mx + my * my > thr * thr;
}
/* gem_melee S24 (Alex, Nov 21 2026: a stance marine "keeps running to the old destination to intercept nothing"; "Yes, build it").
 * Intercept lead for the far charge run at enemy infantry: the run goes to where the enemy will be, not to where it stands.
 * vel_note keeps one position sample per enemy human (from every scan that looks at it, at most every VEL_MS) and from two samples
 * its velocity, averaged with the one before. A sample slower than half VEL_MINSPEED or faster than VEL_MAXSPEED (a jump) clears
 * it; a turn of more than 45 degrees starts the heading over. lead_point = the enemy's position + velocity x t, t = the time a
 * runner at LeadRunSpeed needs to meet it, at most LeadSeconds and at most LeadKeep x the time the enemy has kept its heading (an
 * enemy that dashes and stops gets next to no lead), the whole never more than LeadMaxFraction of the distance. No usable
 * velocity (standing, under two moving samples, not scanned for VEL_STALE_MS) = the enemy's position, as before.
 * The re-aim test (charge_note) asks whether the running order still holds: lead_ahead gives the enemy on its course for what is
 * left of the order's lead time (last_t.lead_s), and its plain position once that is used up or for an unled order. A led run is
 * therefore not re-aimed because a new order would aim further ahead, only when the enemy leaves the course it was on or has
 * passed the goal (review of the first version: comparing with a fresh lead point re-aimed a third more often).
 * A stall re-order runs straight at the enemy and keeps the unit's runs unled for LEAD_STALL_MS (a lead point it cannot reach
 * must not loop; nothing here knows the map's edge or what stands on the lead point). Vehicles are never led.
 * The numbers come from tools\lead_sim.py (a model of these rules, not this code). */
static int   cfg_lead = 1;               /* [Charge] Lead */
static float cfg_lead_s = 3.0f;          /* [Charge] LeadSeconds */
static float cfg_lead_keep = 0.5f;       /* [Charge] LeadKeep */
static float cfg_lead_run = 120.0f;      /* [Charge] LeadRunSpeed, world units per second */
static float cfg_lead_frac = 0.5f;       /* [Charge] LeadMaxFraction */
#define NVEL 1024                        /* scanned humans with a sample; a full neighbourhood gives up the one not sampled for longest */
#define VEL_PROBES 8
#define VEL_MS 250u                      /* a new position sample at most this often */
#define VEL_STALE_MS 1500u               /* no sample for this long: the velocity is unknown */
#define VEL_MINSPEED 30.0f               /* units/s: slower counts as standing */
#define VEL_MAXSPEED 400.0f              /* units/s: faster is a jump (jetpack), not a run */
#define LEAD_STALL_MS 15000u             /* after a stall re-order the unit's runs go straight at the enemy this long */
typedef struct { const void *ent; uint32_t id, ms, since; float x, y, vx, vy; int n; } vel_t;
static vel_t g_vel[NVEL];
static uint32_t g_vel_clock;
static int g_leadlines, g_smlines;
/* table hash of an entity address + id: the high half of a 64-bit multiply, so every bit of the key counts (the low bits of a
 * product only see the low bits of the key: with objects a power of two apart, (p >> 4) * K % N lands on a handful of slots) */
static uint32_t ptr_hash(const void *p, uint32_t id) { return (uint32_t)(((((uint64_t)(uintptr_t)p >> 4) ^ ((uint64_t)id << 32)) * 0x9E3779B97F4A7C15ull) >> 32); }
static vel_t *vel_find(const uint8_t *t)
{
    uint32_t id = *(const uint32_t *)(t + 0xC0), h = ptr_hash(t, id) % NVEL;
    for (uint32_t i = 0; i < VEL_PROBES; i++) { vel_t *k = &g_vel[(h + i) % NVEL]; if (k->ent == t && k->id == id) return k; }
    return NULL;
}
static void vel_note(const uint8_t *t, uint32_t now)
{
    if (!cfg_lead || !t || !now) return;
    if (now < g_vel_clock) { memset(g_vel, 0, sizeof g_vel); g_leadlines = g_smlines = 0; }   /* the sim clock went back: a new mission, other entities */
    g_vel_clock = now;
    float x = *(const float *)(t + 0x74), y = *(const float *)(t + 0x78);
    vel_t *e = vel_find(t);
    if (!e) {                                                                      /* first look: an empty slot, or the one not sampled for longest */
        uint32_t id = *(const uint32_t *)(t + 0xC0), h = ptr_hash(t, id) % NVEL;
        e = &g_vel[h];
        for (uint32_t i = 1; i < VEL_PROBES && e->ent; i++) { vel_t *k = &g_vel[(h + i) % NVEL]; if (!k->ent || (uint32_t)(now - k->ms) > (uint32_t)(now - e->ms)) e = k; }
        e->ent = t; e->id = id; e->ms = e->since = now; e->x = x; e->y = y; e->vx = e->vy = 0.0f; e->n = 0;
        return;
    }
    uint32_t dt = now - e->ms;
    if (dt < VEL_MS) return;
    float nvx = (x - e->x) * 1000.0f / (float)dt, nvy = (y - e->y) * 1000.0f / (float)dt, sp2 = nvx * nvx + nvy * nvy;
    if (dt > VEL_STALE_MS || sp2 < VEL_MINSPEED * VEL_MINSPEED * 0.25f || sp2 > VEL_MAXSPEED * VEL_MAXSPEED) { e->vx = e->vy = 0.0f; e->n = 0; }
    else if (!e->n || nvx * e->vx + nvy * e->vy < 0.7071f * sqrtf(sp2 * (e->vx * e->vx + e->vy * e->vy))) { e->vx = nvx; e->vy = nvy; e->n = 1; e->since = e->ms; }
    else { e->vx = 0.5f * (e->vx + nvx); e->vy = 0.5f * (e->vy + nvy); if (e->n < 1000) e->n++; }
    e->ms = now; e->x = x; e->y = y;
}
/* t's velocity entry when it can be used: two moving samples on one heading, the last one fresh, not standing */
static const vel_t *vel_known(const uint8_t *t, uint32_t now)
{
    const vel_t *e = cfg_lead ? vel_find(t) : NULL;
    if (!e || e->n < 2 || (uint32_t)(now - e->ms) > VEL_STALE_MS || e->vx * e->vx + e->vy * e->vy < VEL_MINSPEED * VEL_MINSPEED) return NULL;
    return e;
}
/* where a new run order of ent at tgt goes: tgt's position, or ahead of it; returns the lead in units (0 = none) */
static float lead_point(const uint8_t *ent, const uint8_t *tgt, uint32_t now, float xy[2], float *spd, uint32_t *kept)
{
    float ex = *(const float *)(tgt + 0x74), ey = *(const float *)(tgt + 0x78);
    xy[0] = ex; xy[1] = ey;
    const vel_t *e = now && cfg_lead_s > 0.0f ? vel_known(tgt, now) : NULL;
    if (!e) return 0.0f;
    float v2 = e->vx * e->vx + e->vy * e->vy;
    float rx = ex - *(const float *)(ent + 0x74), ry = ey - *(const float *)(ent + 0x78), s = cfg_lead_run;
    float a = v2 - s * s, b = 2.0f * (rx * e->vx + ry * e->vy), c = rx * rx + ry * ry, t = -1.0f;
    if (a > -1.0f && a < 1.0f) { if (b < -0.001f) t = -c / b; }                 /* exactly as fast as the runner: met only if it comes closer */
    else {
        float disc = b * b - 4.0f * a * c;
        if (disc >= 0.0f) { float q = sqrtf(disc), t1 = (-b - q) / (2.0f * a), t2 = (-b + q) / (2.0f * a); t = t1 > 0.0f && (t2 <= 0.0f || t1 < t2) ? t1 : t2; }
    }
    if (!(t > 0.0f) || t > cfg_lead_s) t = cfg_lead_s;                          /* never met, or too far ahead: LeadSeconds */
    if (cfg_lead_keep > 0.0f) { float k = cfg_lead_keep * (float)(uint32_t)(now - e->since) / 1000.0f; if (t > k) t = k; }
    float lx = e->vx * t, ly = e->vy * t, ll = sqrtf(lx * lx + ly * ly), cap = cfg_lead_frac * sqrtf(c);
    if (ll > cap) { lx *= cap / ll; ly *= cap / ll; ll = cap; }
    if (ll < 1.0f || (ex + lx) * (ex + lx) + (ey + ly) * (ey + ly) < 1.0f) return 0.0f;   /* nothing to speak of / the world origin (engine assert) */
    xy[0] = ex + lx; xy[1] = ey + ly;
    if (spd) *spd = sqrtf(v2);
    if (kept) *kept = now - e->since;
    return ll;
}
/* where tgt is in secs seconds if it keeps its course; its position when secs <= 0 or its velocity cannot be used */
static void lead_ahead(const uint8_t *tgt, uint32_t now, float secs, float xy[2])
{
    const vel_t *e = secs > 0.0f ? vel_known(tgt, now) : NULL;
    xy[0] = *(const float *)(tgt + 0x74) + (e ? e->vx * secs : 0.0f);
    xy[1] = *(const float *)(tgt + 0x78) + (e ? e->vy * secs : 0.0f);
}
static int lead_held(const last_t *l, uint32_t now) { return l && l->nolead_ms && (uint32_t)(now - l->nolead_ms) < LEAD_STALL_MS; }
#define PROGRESS_SAMPLE_MS 1000          /* the stall test samples a second apart, not tick to tick */
#define CLINES 200                       /* charge log lines per session (0.7.8: was 40, Alex runs several sims per editor session) */
#define STALL_SAMPLES 2                  /* 0.7.1: stalled samples in a row before the order is re-issued */
#define NLAST 1024                          /* 0.7.39: was 256; Alex's Nov 15 3v3 kept 255 units listed, slots were evicted and their
                                             * units re-ordered on every scan (the run restarts each time: units stood still) */
static last_t g_last[NLAST];
static float cfg_switch = 0.6f;          /* [Charge] SwitchRatio: another enemy only when closer than this x the current target's distance */
static float cfg_progress = 10.0f;       /* world units the unit must have closed on its target between checks to count as still charging */

static void ref_make(uint8_t *ref, void *ent)
{
    memset(ref, 0, REFSZ);
    *(void **)ref = g_refvt;
    g_tagctor(ref + 0x20);
    g_refinit(ref);
    __attribute__((aligned(16))) uint8_t tag[0x80];
    memset(tag, 0, sizeof tag);
    g_tagctor(tag);
    g_setent(ref, ent, tag);
    g_tagdtor(tag);
}
/* 0.7.33: a ref is only trusted while the entity it names still lists it. A player's Nov 10 crash (skirmish, 32 min in, one
 * mission, game exe+0x7E6E90 under RefDtor exe+0x83E4F0, called by known_note's eviction): RefDtor walks the back-ref list of
 * the entity at ref+0x18 to unlink the ref, and that entity's memory had been freed and reused (list begin inside the exe
 * image, end 0), so the walk ran off the image. The engine had freed the entity without clearing our ref (ref+8 still 1), as
 * it does for a whole scene (0.7.31); why for one entity mid-mission is not known. Such a ref also looked alive to every
 * ref_ent() caller. Now: the entity's list must be readable, sane and hold an entry for this ref; if not, ref_ent() says
 * "gone" and ref_free() zeroes the ref first, so RefDtor has nothing to unlink. g_reflist_off 0 (not found) = no check. */
static uint32_t g_reflist_off;
static uint32_t st_ref_stale; static int g_reflines;
static int ref_listed(const uint8_t *ref)
{
    const uint8_t *ent = *(const uint8_t *const *)(ref + 0x18);
    if (!ent || !g_reflist_off) return 1;
    const uint8_t *l = ent + g_reflist_off;
    if (!readable(l, 0x28)) return 0;
    const uint8_t *b = *(const uint8_t *const *)(l + 8), *e = *(const uint8_t *const *)(l + 0x10);
    if (!b || e <= b || ((size_t)(e - b) & 15) || (size_t)(e - b) > 0x100000 || !readable(b, (size_t)(e - b))) return 0;
    for (; b < e; b += 16) if (*(const uint8_t *const *)(b + 8) == ref) return 1;
    return 0;
}
static void ref_free(uint8_t *ref)
{
    if (!ref_listed(ref)) {
        st_ref_stale++;
        if (cfg_log && g_reflines < 20) {
            g_reflines++;
            logf_("ref: weak ref %p names entity %p (state %u) but is not in its ref list: entity freed without notice, dropped with no unlink",
                  (void *)ref, *(void **)(ref + 0x18), *(uint32_t *)(ref + 8));
        }
        *(uint32_t *)(ref + 8) = 0; *(void **)(ref + 0x18) = NULL;
    }
    *(void **)ref = g_refvt;
    g_refdtor(ref);
    g_tagdtor(ref + 0x20);
}
/* ref_ent() runs per weapon pick (up to 15000 a second in Alex's Nov 10 game with 256 units listed) and ref_listed() costs two
 * VirtualQuery calls, so its answer is kept for the sim clock value it was made at, in the slot's spare bytes past the engine's
 * 0x80-byte ref (ref_make clears them): +0xF0 clock + 1, +0xF4 answer, +0xF8 the entity it was made for. ref_free() always checks. */
static void *ref_ent(const uint8_t *ref)
{
    if (*(const uint32_t *)(ref + 8) != 1) return NULL;
    void *ent = *(void *const *)(ref + 0x18);
    if (!ent || !g_reflist_off) return ent;
    uint8_t *w = (uint8_t *)(uintptr_t)ref;
    uint32_t stamp = g_clock ? *g_clock + 1 : 0;
    if (stamp && *(uint32_t *)(w + 0xF0) == stamp && *(void **)(w + 0xF8) == ent) return *(uint32_t *)(w + 0xF4) ? ent : NULL;
    int ok = ref_listed(ref);
    *(uint32_t *)(w + 0xF0) = stamp; *(uint32_t *)(w + 0xF4) = (uint32_t)ok; *(void **)(w + 0xF8) = ent;
    return ok ? ent : NULL;
}

static void last_reset(last_t *l, const void *unit)
{
    if (l->has_ref) ref_free(l->tref);
    l->unit = unit; l->tgt = NULL; l->ms = 0; l->draw_ms = 0; l->chk_ms = 0; l->lastd = 0; l->has_ref = 0; l->held = 0;
    l->phase = 0; l->ox = l->oy = 0; l->ux = l->uy = 0; l->stalls = 0; l->pl = 0;
    l->otgt = NULL; l->ogo = 0;                                                     /* 0.7.17 */
    l->nolead_ms = l->nosmooth_ms = l->sm_ms = l->wait_ms = l->defer_ms = 0; l->lead_s = 0.0f; l->run_order = NULL; l->hold_why = l->hold_st = 0; l->last_o = NULL; l->own_n = 0; l->rdefer_ms = 0;   /* gem_melee S24 / S25 */
    l->vchk_ms = 0; l->adj_until = 0; l->vux = l->vuy = 0; l->adj_tgt = NULL;
    l->sg_ms = l->sg_poll = l->sg_rest = l->sg_fix = l->pk_ms = 0; l->sg_x = l->sg_y = 0; l->sg_n = l->pk_why = 0; l->pk_by = NULL; l->sg_vt = l->sg_last = NULL; l->sg_veh = 0; l->vreach = 0.0f;   /* 0.1.49 */
}
static last_t *last_of(const void *unit, int make)
{
    uint32_t h = uhash(unit) % NLAST, now = now_ms(), age = 0;
    last_t *use = NULL, *oldest = &g_last[h];                       /* 0.1.42: the whole chain is searched before a stale slot is taken */
    for (int i = 0; i < 16; i++) {
        last_t *l = &g_last[(h + i) % NLAST];
        if (l->unit == unit) return l;
        if (!make) continue;
        uint32_t a = now - l->ms, b = l->sm_ms ? now - l->sm_ms : a;   /* gem_melee 0.1.21: an in-place re-aim counts as use */
        if (b < a) a = b;
        if (!use && (!l->unit || a > 60000)) use = l;
        if (a > age) { age = a; oldest = l; }
    }
    if (!make) return NULL;
    if (!use) use = oldest;
    last_reset(use, unit);
    return use;
}
/* 0.1.43: a new unit made at a dead one's address took over its records (melee draw, charge target). u = the unit asking for a
 * weapon now, so it is alive and its id (+0xC0) can be read; the records themselves are also looked up for units long gone. */
#define NID 4096
static struct { const void *u; uint32_t id; } g_ids[NID];
static uint32_t st_reused;
static void reuse_check(const uint8_t *u)
{
    uint32_t k = uhash(u) % NID, id = *(const uint32_t *)(u + 0xC0);
    if (g_ids[k].u == u && g_ids[k].id == id) return;
    if (g_ids[k].u == u) {
        uint32_t h = uhash(u);
        for (int i = 0; i < 16; i++) if (g_seen[(h + i) % NSEEN].unit == u) g_seen[(h + i) % NSEEN].unit = NULL;
        unit_t *s = unit_of(u, 0); if (s) memset(s, 0, sizeof *s);
        last_t *l = last_of(u, 0); if (l) last_reset(l, NULL);
        if (++st_reused <= 5) logf_("unit %p is a new one (id %u, before %u): its old records are dropped", (const void *)u, id, g_ids[k].id);
    }
    g_ids[k].u = u; g_ids[k].id = id;
}
/* remember the enemy a charge order went to */
static void last_order(last_t *l, const void *tgt, float d, uint32_t now)
{
    if (l->has_ref) ref_free(l->tref);
    ref_make(l->tref, (void *)tgt); l->has_ref = 1;
    l->tgt = tgt; l->lastd = d; l->ms = now; l->chk_ms = now; l->stalls = 0;
    if (l->unit) { l->ux = *(const float *)((const uint8_t *)l->unit + 0x74); l->uy = *(const float *)((const uint8_t *)l->unit + 0x78); }
}
/* 0.7.39: the unit is on enemy infantry right now: an attack / melee order on a human at the front (the dll's or the
 * player's), or the dll's run at a human is still its front order or was given within CHARGE_INF_MS */
#define CHARGE_INF_MS 3000
static int charging_infantry(const uint8_t *ent)
{
    const uint8_t *ct = order_target(ent, 1);
    if (ct && !is_vehicle(ct)) return 1;
    last_t *l = last_of(ent, 0);
    if (!l || !l->ms || !l->has_ref) return 0;
    const uint8_t *cur = (const uint8_t *)ref_ent(l->tref);
    if (!cur || is_vehicle(cur)) return 0;
    return front_is_mine(ent) || (uint32_t)(now_ms() - l->ms) < CHARGE_INF_MS;
}
static float dist3(const uint8_t *a, const uint8_t *b)
{
    float dx = *(const float *)(a + 0x74) - *(const float *)(b + 0x74);
    float dy = *(const float *)(a + 0x78) - *(const float *)(b + 0x78);
    float dz = *(const float *)(a + 0x7C) - *(const float *)(b + 0x7C);
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

/* gem_melee S25 (Alex, Nov 21 2026 on 0.1.2: "he only updates his pos once he gets to the original location"). A new run order makes
 * the unit stop and re-path, which is why re-aims were rationed. The engine moves a squad follower's goal without that: its "following"
 * state builds an eMoveTask, asks the front order of the follower's follow order vt[13](front, new) (true when the front order has started, flags +0x18 bit
 * 0x10000, and is of the same class) and calls vt[14](front, new). While the front order is moving (state +0x3C = 3 or 4) that takes
 * over the new goal, plans the path and merges it into the running path-follow sub-order (in any other state it restarts towards
 * the OLD goal, so that case is not used). The carrier order is then released (vt[4], nothing for an order never started) and
 * deleted (vt[0]). smooth_reaim does the same for a running charge run the dll gave, so the goal can follow the aim point closely
 * (run_reaim: SmoothFraction of the distance, at least MoveRefreshUnits, every SmoothMs) while the unit keeps running.
 * The method bodies are checked once against what the three 1.069 exes have (smooth_vt; tools\smooth_check.py shows the exes).
 * Anything else - a front order that is not ours or not started, one that stays in planning, a refused merge - falls back to a new
 * order under the old limits for SMOOTH_HOLD_MS. The rule for a new order is the 'hybrid' one of tools\lead_sim.py: the order's own
 * prediction while its lead time lasts, then the point a new order would get, so a led order lasts at most its lead time (0.1.2
 * kept it until the enemy was 200 past the goal: his log has re-aims 2.3-4.1 s apart). */
static int cfg_smooth = 1;                 /* [Charge] Smooth */
static uint32_t cfg_smooth_ms = 600;       /* [Charge] SmoothMs */
static float cfg_smooth_frac = 0.1f;       /* [Charge] SmoothFraction */
#define SMOOTH_WAIT_MS 1500u               /* a run order that is still not moving after this long gets a new order instead */
#define SMOOTH_HOLD_MS 10000u              /* after an impossible / refused in-place re-aim: the old limits for this unit this long */
#define SMOOTH_DEFER_MS 600u               /* a re-aim kept for a scan (inside the quant) becomes a new order when no scan comes for this long */
typedef unsigned char (*canmerge_t)(void *self, void *other);
typedef void (*merge_t)(void *self, void *other);
typedef void *(*vdel_t)(void *self, unsigned flags);
static void **g_vt_mt; static int g_smooth;      /* the eMoveTask vtable once seen; 1 = its methods are the expected ones, -1 = not: no in-place re-aim */
static uint32_t st_smooth, st_smooth_wait, st_smooth_no;
/* 0.1.4: the merge plans a path, and the engine's planner must run inside the quant: the dll's tick runs at the start of the quant
 * executor's function, BEFORE that function marks the quant as begun (it pushes onto quantControl a few calls in), and a merge from
 * there made the editor log `Assertion failed : quantControl.InsideQuant() (ePP_Cost.cpp:386)` once per re-aim, with a hitch each
 * (Alex on 0.1.3: "TANKING my frames"; 25 asserts for 25 re-aims). So charge_flush merges only when a unit's weapon-pick scan calls
 * it (g_flush_inquant); in the tick a re-aim that could go in place is kept for the next scan (g_sm_defer tells the scan hook). */
static int g_flush_inquant, g_sm_defer;
static const char *vt_name(void **vt);
static int smooth_vt(void **vt)
{
    if (g_vt_mt) return vt == g_vt_mt && g_smooth > 0;
    const char *nm = vt_name(vt);
    if (!nm || strcmp(nm, ".?AUeMoveTask@Order@@")) return 0;
    g_vt_mt = vt; g_smooth = -1;
    const uint8_t *f13 = (const uint8_t *)vt[13], *f14 = (const uint8_t *)vt[14], *f4 = (const uint8_t *)vt[4];
    int a = -1, b = -1, c = -1, d = -1;
    if (readable(f13, 0x20) && readable(f14, 0xD0) && readable(f4, 0x20)) {
        for (int i = 0; i <= 0x10 && a < 0; i++) if (!memcmp(f13 + i, "\xF7\x41\x18\x00\x00\x01", 6) && f13[i + 6] == 0) a = i;   /* test dword ptr [rcx+18h], 10000h */
        for (int i = 0; i < 0x40 && b < 0; i++) if (f14[i] == 0xFF && f14[i + 1] == 0x50 && f14[i + 2] == 0x68) b = i;           /* call [rax+68h]: slot 13 on itself */
        for (int i = 0; i < 0xC0 && c < 0; i++)                                                                                  /* mov r32,[r+3Ch]; sub r32,3; je; cmp r32,1; je */
            if (f14[i] == 0x8B && f14[i + 2] == 0x3C && f14[i + 3] == 0x83 && (f14[i + 4] & 0xF8) == 0xE8 && f14[i + 5] == 3 && f14[i + 6] == 0x74
                && f14[i + 8] == 0x83 && (f14[i + 9] & 0xF8) == 0xF8 && f14[i + 10] == 1 && f14[i + 11] == 0x74) c = i;
        for (int i = 0; i < 0x10 && d < 0; i++) if (f4[i] == 0x8B && f4[i + 1] == 0x41 && f4[i + 2] == 0x18) d = i;              /* mov eax,[rcx+18h] */
    }
    if (a >= 0 && b >= 0 && c > b && d >= 0) g_smooth = 1;
    if (cfg_log) logf_("charge: eMoveTask vtable %p: in-place re-aim %s (slot 13 started-test at +0x%X, slot 14 asks slot 13 at +0x%X and tests its state at +0x%X, slot 4 reads the flags at +0x%X)",
                       (void *)vt, g_smooth > 0 ? "ON" : "OFF, the methods do not look as expected: new orders as before", a, b, c, d);
    return g_smooth > 0;
}
/* 0.1.5 (Alex's 0.1.4 run of Nov 22 2026: 14 new run orders at the enemy a marine was already running at, where an in-place re-aim
 * was expected, and nothing in the log said why). Log only, no decision reads any of it: such an order gets a line
 * "  ^ new order, not in place: ..." naming the test that said no, a refused merge gets its own line, and the counts go on an
 * "hb: re-aims" line. smooth_why repeats the tests of smooth_can / smooth_front without changing anything. */
enum { SW_NONE, SW_STALL, SW_OFF, SW_DOWN, SW_NORUN, SW_HOLD, SW_NOFRONT, SW_OTHER, SW_NOTSTARTED, SW_TRY, SW_PLAN, SW_REFUSED, SW_NOSCAN, SW_N };
typedef struct { int why, hold_why, hold_st, state, mine; uint32_t age, hold_age, flags; void **fvt; } swhy_t;
#define SWLINES 150                         /* "not in place" / "refused" lines per mission */
static uint32_t st_sw[SW_N], st_sw_same, g_sw_clock;   /* st_sw: new orders by test (SW_STALL..SW_TRY), holds started by cause (SW_PLAN..SW_NOSCAN) */
static int g_swlines;
#ifdef MS_TEST
static int cfg_replace = 0;                 /* the offline test's older cases were written for appended orders; its 0.1.7 block switches the rule on */
#else
static int cfg_replace = 1;                 /* 0.1.7 [Charge] ReplaceOwn */
#endif
static uint32_t st_repl, st_repl_late;      /* 0.1.6: orders that took the place of the order in front; 0.1.7: not given for want of a scan */
static uint32_t st_skip[3], st_stop;        /* 0.1.8: orders not given, one already waiting behind (someone else's order, its own fight); queues cancelled at stance off */
static const char *sw_hold_txt(int w)
{
    return w == SW_PLAN ? "its run order stayed in planning" : w == SW_REFUSED ? "its run order refused the merge"
         : w == SW_NOSCAN ? "no weapon-pick scan came by to do it inside the quant" : "the cause was not recorded";
}
static void sw_refused(const uint8_t *unit, const uint8_t *tgt, const uint8_t *fo, const last_t *l, int st, uint32_t now)
{
    if (!cfg_log || g_swlines >= SWLINES) return;
    g_swlines++;
    logf_("charge: [%u ms] unit %p -> enemy %p: the run order refused the in-place re-aim (flags 0x%X, state %d, ordered %u ms ago): new orders for %u ms",
          now, (void *)(uintptr_t)unit, (void *)(uintptr_t)tgt, *(const uint32_t *)(fo + 0x18), st, (uint32_t)(now - l->ms), (uint32_t)SMOOTH_HOLD_MS);
}
static void sw_hb(void)
{
    static uint32_t seen;
    uint32_t sum = st_smooth + st_smooth_wait + st_smooth_no + st_sw_same + st_sw[SW_NOSCAN] + st_repl + st_repl_late + st_skip[0] + st_skip[1] + st_stop;
    if (sum == seen) return;
    seen = sum;
    logf_("hb: re-aims [%u ms]: %u in place, %u waits on a planning order, %u tries given up (planning %u, refused %u), %u kept for a scan that did not come"
          " | new run orders at the enemy the unit was running at %u: held off %u, another order in front %u, no front order %u, run order not started %u,"
          " no run order on record %u, stall %u, off %u, unit down %u, try gave up %u"
          " | orders that took the place of the dll's own run order %u; not given, one already waiting behind: someone else's order %u, its own fight %u; appended for want of a scan %u; queues cancelled at stance off %u",
          g_clock ? *g_clock : 0, st_smooth, st_smooth_wait, st_smooth_no, st_sw[SW_PLAN], st_sw[SW_REFUSED], st_sw[SW_NOSCAN],
          st_sw_same, st_sw[SW_HOLD], st_sw[SW_OTHER], st_sw[SW_NOFRONT], st_sw[SW_NOTSTARTED], st_sw[SW_NORUN], st_sw[SW_STALL], st_sw[SW_OFF], st_sw[SW_DOWN], st_sw[SW_TRY], st_repl, st_skip[0], st_skip[1], st_repl_late, st_stop);
}
/* the unit's front order when its goal can be moved in place: the run order the dll gave THIS unit last (last_t.run_order, not
 * any address in the dll's order ring: a freed order's address comes back for other orders), started */
static int queue_has(const uint8_t *ent, const void *o);
static uint8_t *smooth_front(const uint8_t *ent, const last_t *l, uint32_t now)
{
    if (!cfg_smooth || g_smooth < 0 || !l || !l->run_order || (l->nosmooth_ms && (uint32_t)(now - l->nosmooth_ms) < SMOOTH_HOLD_MS)) return NULL;
    uint8_t *fo = (uint8_t *)front_order(ent);
    if (!fo || fo != (uint8_t *)l->run_order || !smooth_vt(*(void ***)fo) || !(*(const uint32_t *)(fo + 0x18) & 0x10000)) return NULL;
    if (!l->last_o || !queue_has(ent, l->last_o)) return NULL;   /* gem_melee 0.1.21: the dll's newest order left the queue (it was cancelled or ran out): the front order at the run order's old address is someone else's */
    return fo;
}
/* 1 = smooth_reaim would try this one: the same tests, nothing changed */
static int smooth_can(uint8_t *unit, const uint8_t *tgt, uint32_t now)
{
    last_t *l = last_of(unit, 0);
    if (!l || l->phase != 1 || !l->has_ref || ref_ent(l->tref) != (const void *)tgt || !g_mkmove) return 0;
    if (is_down(unit)) return 0;
    return smooth_front(unit, l, now) != NULL;
}
/* 1 = the running order took the new goal; -1 = not now (it is not moving yet, or it refused: the old limits for a while); 0 = give a new order */
static int smooth_reaim(uint8_t *unit, const uint8_t *tgt, const float xy[2], uint32_t now)
{
    last_t *l = last_of(unit, 0);
    if (!l || l->phase != 1 || !l->has_ref || ref_ent(l->tref) != (const void *)tgt || !g_mkmove) return 0;   /* not the re-aim of a run at this enemy */
    if (is_down(unit)) return 0;                              /* downed: nothing of its orders is touched (AddOrder refuses it) */
    uint8_t *fo = smooth_front(unit, l, now);
    if (!fo) return 0;
    int st = *(const int32_t *)(fo + 0x3C);
    if (st != 3 && st != 4) {                                   /* planning its path (also after a goal its planner refused): a merge now would restart it towards the old goal */
        if (!l->wait_ms) l->wait_ms = now ? now : 1;
        if ((uint32_t)(now - l->wait_ms) < SMOOTH_WAIT_MS) { st_smooth_wait++; return -1; }
        l->hold_why = SW_PLAN; l->hold_st = st; st_sw[SW_PLAN]++;   /* 0.1.5: for the log */
        l->nosmooth_ms = now ? now : 1; st_smooth_no++;         /* stuck in planning: a new order, and the old limits for a while */
        return 0;
    }
    l->wait_ms = 0;
    uint8_t *tmp = (uint8_t *)g_mkmove(xy, 0);
    if (!tmp) return 0;
    *(uint16_t *)(tmp + 0x18) = 4;
    void **vt = *(void ***)fo, **tvt = *(void ***)tmp;
    int ok = ((canmerge_t)vt[13])(fo, tmp) != 0;
    if (ok) ((merge_t)vt[14])(fo, tmp);
    ((vfn1_t)tvt[4])(tmp);                                      /* as the engine does with the carrier order: released ... */
    ((vdel_t)tvt[0])(tmp, 1);                                   /* ... and deleted */
    if (ok) { st_smooth++; return 1; }
    l->hold_why = SW_REFUSED; l->hold_st = st; st_sw[SW_REFUSED]++; sw_refused(unit, tgt, fo, l, st, now);   /* 0.1.5: for the log */
    l->nosmooth_ms = now ? now : 1; st_smooth_no++;             /* refused: nothing now, and the old limits for a while */
    return -1;
}
/* 0.1.5: which test keeps the run of p->unit at p->tgt from being re-aimed in place right now (SW_NONE: it was not running at this
 * enemy, so the new order is a first order or another enemy's). Called where a new run order is about to be given; reads only. */
static int smooth_why(const pend_t *p, uint32_t now, swhy_t *w)
{
    memset(w, 0, sizeof *w);
    if (now < g_sw_clock) g_swlines = 0;                        /* the sim clock went back: a new mission, the line budget again */
    g_sw_clock = now;
    const last_t *l = last_of(p->unit, 0);
    if (!l || l->phase != 1 || !l->has_ref || ref_ent(l->tref) != (const void *)p->tgt) return SW_NONE;
    w->age = (uint32_t)(now - l->ms);
    if (p->stalled) return w->why = SW_STALL;
    if (!g_mkmove || !cfg_smooth || g_smooth < 0) return w->why = SW_OFF;
    if (is_down(p->unit)) return w->why = SW_DOWN;
    if (!l->run_order) return w->why = SW_NORUN;
    if (l->nosmooth_ms && (uint32_t)(now - l->nosmooth_ms) < SMOOTH_HOLD_MS) {
        w->hold_why = l->hold_why; w->hold_st = l->hold_st; w->hold_age = (uint32_t)(now - l->nosmooth_ms);
        return w->why = SW_HOLD;
    }
    const uint8_t *fo = (const uint8_t *)front_order(p->unit);
    if (!fo) return w->why = SW_NOFRONT;
    if (fo != (const uint8_t *)l->run_order) { w->fvt = *(void **const *)fo; w->mine = front_is_mine(p->unit); return w->why = SW_OTHER; }
    w->flags = *(const uint32_t *)(fo + 0x18); w->state = *(const int32_t *)(fo + 0x3C);
    return w->why = (w->flags & 0x10000) ? SW_TRY : SW_NOTSTARTED;
}
static void sw_log(const swhy_t *w)
{
    if (!w->why || g_swlines >= SWLINES) return;
    g_swlines++;
    const char *nm;
    switch (w->why) {
    case SW_STALL:      logf_("  ^ new order, not in place: a stall re-order is always a new order; the last order was %u ms ago", w->age); break;
    case SW_OFF:        logf_("  ^ new order, not in place: the in-place re-aim is off; the last order was %u ms ago", w->age); break;
    case SW_DOWN:       logf_("  ^ new order, not in place: the unit is down; the last order was %u ms ago", w->age); break;
    case SW_NORUN:      logf_("  ^ new order, not in place: no run order of the dll's on record for this unit; the last order was %u ms ago", w->age); break;
    case SW_HOLD:       if (w->hold_why == SW_NOSCAN)
                            logf_("  ^ new order, not in place: held off since %u ms ago because %s, in place again in %u ms; the last order was %u ms ago",
                                  w->hold_age, sw_hold_txt(w->hold_why), (uint32_t)(SMOOTH_HOLD_MS - w->hold_age), w->age);
                        else
                            logf_("  ^ new order, not in place: held off since %u ms ago because %s (order state then %d), in place again in %u ms; the last order was %u ms ago",
                                  w->hold_age, sw_hold_txt(w->hold_why), w->hold_st, (uint32_t)(SMOOTH_HOLD_MS - w->hold_age), w->age);
                        break;
    case SW_NOFRONT:    logf_("  ^ new order, not in place: the unit has no front order (the run order is gone); the last order was %u ms ago", w->age); break;
    case SW_OTHER:      nm = vt_name(w->fvt);
                        logf_("  ^ new order, not in place: another order is in front, not the run order (%s, %s); the last order was %u ms ago",
                              nm ? nm : "class unknown", w->mine ? "one of the dll's own" : "not the dll's", w->age); break;
    case SW_NOTSTARTED: logf_("  ^ new order, not in place: the run order has not started (flags 0x%X, state %d); the last order was %u ms ago", w->flags, w->state, w->age); break;
    default:            logf_("  ^ new order, not in place: every test passes now (flags 0x%X, state %d), the try itself gave up; the last order was %u ms ago", w->flags, w->state, w->age); break;
    }
}
/* 0.1.6 (Alex's 0.1.5 run of Nov 22 2026: all 25 new run orders at the same enemy had "another order is in front"; "Yes, build it").
 * eActor::AddOrder's flags word: 1 = append the order to the END of the unit's queue (what the dll passed for every order since
 * MeleeStance 0.6), 2 = insert at the front, 4 = cancel the queue first; a normal click passes 5 (read in the three 1.069 exes,
 * tools\re_addorder_flags.py). So a new charge order for a unit still on an older run order of the dll's waited until that run had
 * arrived, and a melee order inside CloseDistance waited for the run to end. Now the first order of a new charge order goes in with
 * flags 5 when the unit's front order is a run order of the dll's own chain: the newest order the dll added to the unit
 * (last_t.last_o) is still in its queue, so nobody cancelled the queue since, and the front order is one of that chain (own[]) and
 * not a fight / attack order. Anything else - an empty queue, a player's or the bot's order in front, the dll's own fight order in
 * front - is appended as before. Orders are cancelled inside the quant only (a scan flush, like the in-place merge); when no scan
 * comes for SMOOTH_DEFER_MS the order is appended after all. [Charge] ReplaceOwn */
static int queue_has(const uint8_t *ent, const void *o)
{
    const uint8_t *b = *(const uint8_t *const *)(ent + 0xDC8);
    if (!b || !o) return 0;
    if (!(*(const uint32_t *)(b + 0x39C) & 0x1000)) return *(void *const *)(b + 0xF0) == o;
    int32_t n = *(const int32_t *)(b + 0x88);
    uint64_t off = *(const uint64_t *)(b + 0x80), ms = *(const uint64_t *)(b + 0x78);
    void **const *map = *(void **const *const *)(b + 0x70);
    if (n <= 0 || n > 64 || !map || !ms || (ms & (ms - 1)) || ms > 0x100000) return 0;
    for (int32_t i = 0; i < n; i++) {
        void **blk = map[((off + (uint64_t)i) >> 1) & (ms - 1)];
        if (blk && blk[(off + (uint64_t)i) & 1] == o) return 1;
    }
    return 0;
}
/* 0.1.7 / 0.1.8 (Alex on 0.1.6: "dudes are bugging out running off the map", and one switched to ranged "is still running around"; his
 * log: `melee stance switched off ... unit now has 33 order(s)`). 0.1.6 appended an order whenever someone else's order was in front (his
 * attack click, an engine order): one every 1-3 s, and they ran later, one outdated goal after the other. 0.1.7 gave nothing while
 * another order was in front; the engine keeps an eComplexOrder of its own in front of a fighting unit nearly all the time, so the
 * marines hardly charged (150 orders not given in 16 s; Alex: "that was bad. 1.6 was way better, we just need to fix those dangling
 * orders"). 0.1.8 = the 0.1.6 rule with one limit. What the unit's front order is (front_kind):
 *   0 none                       the order is added
 *   1 the dll's own run order    the order takes its place (flags 5; a run at the same enemy is re-aimed in place before that)
 *   2 the dll's own fight order  the order is appended behind it ...
 *   3 someone's attack order     ... or behind this ...
 *   4 any other order            ... or this, as in 0.1.6, but only while no order of the dll is waiting there already: at most ONE
 *                                waits. When it comes to the front it is the dll's own run order, and the next order replaces it. */
static int front_kind(const uint8_t *ent, last_t *l)
{
    const uint8_t *fo = (const uint8_t *)front_order(ent);
    if (!fo) { if (l) { l->own_n = 0; l->last_o = NULL; } return 0; }   /* gem_melee 0.1.21: an empty queue holds none of the dll's orders */
    void **vt = *(void **const *)fo;
    int atk = vt == g_vt_fight || vt == g_vt_attack || vt == g_vt_attackb, mine = 0;
    int shoot = vt == g_vt_attack || vt == g_vt_attackb;      /* gem_melee 0.1.20: someone's attack order (not a hand fight) */
    if (l && l->last_o) {
        if (!queue_has(ent, l->last_o)) { l->own_n = 0; l->last_o = NULL; }
        else {                                                  /* gem_melee 0.1.21: an order that left the queue is forgotten: a freed order's address comes back for other orders,
                                                                   and someone else's order at an old address was taken for the dll's own (and replaced with flags 5) */
            int k = 0;
            for (int i = 0; i < l->own_n; i++) if (queue_has(ent, l->own[i])) l->own[k++] = l->own[i];
            l->own_n = k;
            for (int i = 0; i < l->own_n; i++) if (l->own[i] == (const void *)fo) mine = 1;
        }
    }
    return mine ? (atk ? 2 : 1) : (shoot ? 5 : atk ? 3 : 4);  /* 0.1.20: 5 = someone else's eAttack: a stance unit cannot shoot, so that order never ends and the dll's order takes its place */
}
/* 0.1.55 (test_knives, Dec 25 2026: six prone Blood Pact crawled up to their men, knife in hand, and never struck: 30 stares): the engine
 * has no melee attack from the ground. A man lying down gets the engine's own stand-up order, eMovementChange(0 stand, -1 pace as it is,
 * wait), in front of the dll's attack order; a run order stands him up with its own movement change. The posture (0 stand, 1 lie, 2 squat,
 * 3 swim) is read where the engine reads it for that same order (find_pose). */
static uint32_t g_pose_off, g_pose_fld;        /* human -> posture state pointer, posture field in it; 0 = not found: nobody is stood up */
static uint32_t st_up, st_up_wait; static int g_uplines;
static int pose_of(const uint8_t *u)
{
    if (!g_pose_off || !readable(u + g_pose_off, 8)) return -1;
    const uint8_t *s = *(const uint8_t *const *)(u + g_pose_off);
    return s && readable(s + g_pose_fld, 4) ? *(const int32_t *)(s + g_pose_fld) : -1;
}
static int rising(const uint8_t *u, const last_t *l, uint32_t now)        /* the dll's stand-up order is still in front */
{
    return l && l->up_o && (uint32_t)(now - l->up_ms) < 2500 && front_order(u) == l->up_o;
}
/* the charge order of p is not given: one order of the dll already waits behind the order in front (why = its front_kind, 2..4) */
static void sw_skip(const pend_t *p, int why, uint32_t now)
{
    st_skip[why == 2 || why == 1 ? 1 : 0]++;
    if (!cfg_log || g_swlines >= SWLINES) return;
    g_swlines++;
    const uint8_t *fo = (const uint8_t *)front_order(p->unit);
    const char *nm = fo ? vt_name(*(void **const *)fo) : NULL;
    logf_("charge: [%u ms] unit %p -> enemy %p at %.0f: no order, one of the dll's already waits behind %s (%s)", now, (void *)p->unit, (void *)p->tgt, p->dist,
          why == 2 ? "its own fight order" : why == 1 ? "its own run order (no scan came by to replace it)" : "the order in front", nm ? nm : fo ? "class unknown" : "none");
}
/* 0.1.56 (test_knives_a, Dec 26 2026: men ordered away got a fight order behind the move order and ran back to the fight from 19 m, knife
 * in hand): 1 = somebody else's move order is in front (its movement change comes first). No fight order is put behind it: an enemy who is
 * still in range when he gets there is found by the next poll. */
static uint32_t st_mv_skip, st_gb_own; static int g_gblines;
static int is_move_name(const char *nm)
{
    static const char *const mv[] = { "eAdvance", "eMoveTask", "eMove", "eMoveSmooth", "eMoveToCover", "eMoveToPlace", "eCoverMove", "eBoard", "eBindForBoard", "eMovementChange" };
    if (strncmp(nm, ".?AU", 4)) return 0;
    for (unsigned i = 0; i < sizeof mv / sizeof *mv; i++) { size_t k = strlen(mv[i]); if (!strncmp(nm + 4, mv[i], k) && nm[4 + k] == '@') return 1; }
    return 0;
}
static int moving_on(const uint8_t *u)
{
    const uint8_t *fo = (const uint8_t *)front_order(u);
    if (!fo || is_mine(u, fo)) return 0;
    const char *nm = vt_name(*(void **const *)fo);
    if (!nm) return 0;
    if (!strcmp(nm, ".?AUeAdvance@Order@@") || !strcmp(nm, ".?AUeMoveTask@Order@@") || !strcmp(nm, ".?AUeMovementChange@Order@@")) return 1;
    if (!player_owned(u) || tag_stance(u)) return 0;
    /* 0.1.57: a player's man: also on his way to cover, a place, a seat; and the men who follow their leader (the move sits inside an eComplexOrder: its own order deque at +0x30) */
    if (!strcmp(nm, ".?AVeComplexOrder@@")) {
        if (!readable(fo + 0x30, 0x20)) return 0;
        void **const *map = *(void **const *const *)(fo + 0x30); uint64_t ms = *(const uint64_t *)(fo + 0x38), off = *(const uint64_t *)(fo + 0x40), n = *(const uint64_t *)(fo + 0x48);
        if (!map || !n || n > 64 || !ms || (ms & (ms - 1)) || ms > 0x10000) return 0;
        void **blk = map[(off >> 1) & (ms - 1)]; const uint8_t *c = blk ? (const uint8_t *)blk[off & 1] : NULL;
        nm = c && readable(c, 8) ? vt_name(*(void **const *)c) : NULL;
        if (!nm) return 0;
    }
    return is_move_name(nm);
}
/* a player's man outside the stance with a move order: he finishes the move first, also while he stops and shoots on the way (Alex,
 * Dec 26 2026: no knife that costs him the rest of the move; 0.1.57 let him draw after a second on the spot). The engine takes the
 * order away when he is there: then he defends himself. His own order counts also while an order of the engine's (grenade) is on top.
 * In a squad the leader has the click order and the others follow him without an order of their own: such a man is on his way as long
 * as the leader's move runs or he is not at his own place yet (brain +0x138 / +0x13C). Follower = the engine's own test (game exe+0x962C6A and +0x91B310, the same in editor and server): brain
 * +0x39C bit 0x200, squad brain +0x100, its leader +0xA8, not he himself. Any other move (the engine's battle moves) counts for a
 * second on the spot, as in 0.1.57. "way:" lines = he stands on such an order with a target. */
static const uint8_t *own_move(const uint8_t *u)                                /* the move order his own queue (whatever is on top of it) begins with, not the dll's; getting out of a seat or ending an animation may stand before it */
{
    const uint8_t *b = *(const uint8_t *const *)(u + 0xDC8);
    if (!b) return NULL;
    int32_t n = *(const int32_t *)(b + 0x88);
    uint64_t off = *(const uint64_t *)(b + 0x80), ms = *(const uint64_t *)(b + 0x78);
    void **const *map = *(void **const *const *)(b + 0x70);
    if (n <= 0 || n > 64 || !map || !ms || (ms & (ms - 1)) || ms > 0x100000) return NULL;
    for (int32_t i = 0; i < n && i < 3; i++) {
        void **blk = map[((off + (uint64_t)i) >> 1) & (ms - 1)];
        const uint8_t *o = blk ? (const uint8_t *)blk[(off + (uint64_t)i) & 1] : NULL;
        const char *nm = o && !is_mine(u, o) ? vt_name(*(void **const *)o) : NULL;
        if (!nm) return NULL;
        if (is_move_name(nm)) return o;
        if (strcmp(nm, ".?AUeLeave@Order@@") && strcmp(nm, ".?AUePlayAnimation@Order@@")) return NULL;
    }
    return NULL;
}
#define PLACE_DIST 60.0f                                                       /* 3 m */
static int follows_moving(const uint8_t *u)
{
    const uint8_t *b = *(const uint8_t *const *)(u + 0xDC8);
    if (!b || !(*(const uint32_t *)(b + 0x39C) & 0x200)) return 0;
    const uint8_t *q = *(const uint8_t *const *)(b + 0x100);
    if (!q || !readable(q + 0xA8, 8)) return 0;
    const uint8_t *l = *(const uint8_t *const *)(q + 0xA8);
    if (!l || l == u || !readable(l, 0xDD0) || !(l[0x30] & 0x02) || l[0xDA8] != u[0xDA8]) return 0;
    float dx = *(const float *)(u + 0x74) - *(const float *)(b + 0x138), dy = *(const float *)(u + 0x78) - *(const float *)(b + 0x13C);
    if (dx * dx + dy * dy > PLACE_DIST * PLACE_DIST) return 1;                  /* the leader may be there: he is not */
    const uint8_t *lb = *(const uint8_t *const *)(l + 0xDC8);
    return lb && readable(lb, 0x3A0) && own_move(l);
}
static uint32_t st_way, st_way_follow; static int g_waylines;
static int on_his_way(const uint8_t *u)
{
    if (!player_owned(u) || tag_stance(u)) return 0;
    const uint8_t *own = own_move(u); int fol = !own && follows_moving(u);
    if (!own && !fol && !moving_on(u)) return 0;
    unit_t *s = unit_of(u, 1); uint32_t now = now_ms(); const uint8_t *fo = own ? own : (const uint8_t *)front_order(u);
    float x = *(const float *)(u + 0x74), y = *(const float *)(u + 0x78), dx = x - s->wx, dy = y - s->wy;
    if (!fo) return fol;                                                        /* a follower between two follow orders */
    if (s->wo != fo || dx * dx + dy * dy > 64.0f) { s->wo = fo; s->wo_ms = now; s->wx = x; s->wy = y; s->wo_n = 0; return 1; }
    static const uint32_t at[] = { 1000, 5000, 15000, 40000 }; uint32_t st = now - s->wo_ms;
    int r = own || fol || st < 1000;
    if (s->wo_n < 4 && st >= at[s->wo_n]) {
        while (s->wo_n < 4 && st >= at[s->wo_n]) s->wo_n++;
        if (r) { st_way++; st_way_follow += fol; }
        if (cfg_log && g_waylines < 80) {
            const char *nm = vt_name(*(void **const *)fo); float gd = -1.0f; g_waylines++;
            if (nm && !strcmp(nm, ".?AUeAdvance@Order@@") && readable(fo + 0x5C, 8)) { float gx = *(const float *)(fo + 0x5C) - x, gy = *(const float *)(fo + 0x60) - y; gd = sqrtf(gx * gx + gy * gy); }
            logf_("way: [%u ms] unit %p stands for %u ms, %s (%s, goal %.0f away): %s (%u)", now, (const void *)u, st, own ? "his own move order" : fol ? "his leader's move runs" : "a move of the engine's",
                  nm ? nm : "?", gd, r ? "no knife, the move comes first" : "he may draw", st_way);
        }
    }
    return r;
}
static int on_way_pick(const uint8_t *u)                                        /* for the weapon pick: asked once per unit and tick, a pick looks at many rows */
{
    unit_t *s = unit_of(u, 1); uint32_t now = now_ms();
    if (s->wp_ms != now + 1) { s->wp_r = (own_move(u) || follows_moving(u)) && on_his_way(u); s->wp_ms = now + 1; }   /* a move of the engine's: the draw waits (scan_note), the pick stays the engine's */
    return s->wp_r;
}
/* 0.1.57 seated men, 0.1.58 on his way: 1 = the knife was refused for 10 s and no gun was picked in between: his gun is empty or gone */
static int g_gunwait;
static int gun_silent(unit_t *g, uint32_t n)
{
    if (!g->seat_ms || (uint32_t)(n - g->seat_last) > 5000) g->seat_ms = n ? n : 1;
    g->seat_last = n; g_gunwait = 1;
    return (uint32_t)(n - g->seat_ms) >= 10000;
}
/* 0.1.7: the stance is switched off: 5 = the order given now cancels the queue first, because an order of the dll's is still in it
 * (0.1.8: also when someone else's order is in front of it; what the unit was doing ends with the stance) */
static uint32_t stop_flags(const uint8_t *u)
{
    last_t *l = last_of(u, 0);
    if (!cfg_replace || !l || !l->last_o) return 1;
    int alive = queue_has(u, l->last_o);
    l->own_n = 0; l->last_o = NULL;
    if (!alive) return 1;
    st_stop++;
    return 5;
}
/* ... and when no gun goes back into his hand (he never drew): a movement change that cancels the charge order */
static void charge_stop(uint8_t *u)
{
    if (!g_mvchange || !g_addorder || !g_ordstamp || cfg_runmode < 0 || stop_flags(u) != 5) return;
    uint32_t params[2] = { 5, *g_ordstamp };
    void *mc = g_mvchange(-1, cfg_runmode, 0);
    if (mc) g_addorder(u, mc, params);
    if (cfg_log && g_swlines < SWLINES) { g_swlines++; logf_("ranged: [%u ms] unit %p melee stance switched off: its charge order cancelled", now_ms(), (void *)u); }
}
static void own_note(last_t *l, void *o)
{
    int cap = (int)(sizeof l->own / sizeof l->own[0]);
    if (!o) return;
    if (l->own_n >= cap) { memmove(l->own, l->own + 1, (size_t)(cap - 1) * sizeof l->own[0]); l->own_n = cap - 1; }
    l->own[l->own_n++] = o;
    l->last_o = o;
}
/* after an in-place re-aim: the new goal and when it was set. The order's own clock (last_t.ms), the stall samples and the stall count
 * stay as they are (no last_order()): the stall re-order and the switch to a much closer enemy are timed from the last real order and
 * must go on working while the goal follows a moving enemy every SmoothMs (review of S25). */
static void smooth_done(const pend_t *p, const float xy[2], float led, uint32_t now)
{
    last_t *l = last_of(p->unit, 0);
    if (!l) return;
    float rx = *(const float *)(p->unit + 0x74) - l->ux, ry = *(const float *)(p->unit + 0x78) - l->uy, ran = sqrtf(rx * rx + ry * ry);
    uint32_t el = l->chk_ms ? now - l->chk_ms : 0;
    l->ox = xy[0]; l->oy = xy[1]; l->lead_s = 0.0f;
    l->sm_ms = now ? now : 1;      /* the order's own clock stays */
    l->defer_ms = 0;
    st_charge_go++;
    if (cfg_log && g_smlines < 120) {
        g_smlines++;
        logf_("charge: [%u ms] unit %p -> enemy %p at %.0f run re-aimed in place (%u so far): goal %.0f units ahead of the enemy; the unit ran %.0f units in the %u ms before (%.0f units/s)",
              now, (void *)p->unit, (void *)p->tgt, p->dist, st_smooth, led, ran, el, el ? ran * 1000.0f / (float)el : 0.0f);
    }
}
/* 1 = the run of ent at tgt should get a new goal; *gate = the earliest that may happen after the last order */
static int run_reaim(const uint8_t *ent, const uint8_t *tgt, const last_t *l, float d, int veh, uint32_t now, uint32_t *gate)
{
    float gp[2] = { *(const float *)(tgt + 0x74), *(const float *)(tgt + 0x78) };
    if (veh) return goal_moved(d, gp[0] - l->ox, gp[1] - l->oy);
    if (smooth_front(ent, l, now)) {                            /* the goal can move inside the running order: follow the aim point */
        if (l->sm_ms && (uint32_t)(now - l->sm_ms) < cfg_smooth_ms) return 0;
        if (!lead_held(l, now)) lead_point(ent, tgt, now, gp, NULL, NULL);
        float thr = d * cfg_smooth_frac > cfg_refresh ? d * cfg_smooth_frac : cfg_refresh, mx = gp[0] - l->ox, my = gp[1] - l->oy;
        if (mx * mx + my * my <= thr * thr) return 0;
        *gate = cfg_smooth_ms;
        return 1;
    }
    float rem = l->lead_s - (float)(uint32_t)(now - l->ms) / 1000.0f;       /* a new order costs a stop: the order's own prediction while its lead time lasts ... */
    if (rem > 0.0f) lead_ahead(tgt, now, rem, gp);
    else if (!lead_held(l, now)) lead_point(ent, tgt, now, gp, NULL, NULL);  /* ... then the goal a new order would get */
    return goal_moved(d, gp[0] - l->ox, gp[1] - l->oy);
}
/* issue the queued orders recorded on an earlier tick, except for the unit being scanned right now */
static uint8_t *g_draw_action;
static int draw_melee(uint8_t *action, void **vt, uint8_t *u);
static int reload_cancel(uint8_t *u);                    /* 0.7.1 */

static const char *queue_info(const uint8_t *u, char *buf, size_t cap);
static int g_reflines;                      /* gem_melee 0.1.21: "not given" detail lines per mission */
/* 0.1.49: with WeaponAttack the close order is eAttack, which walks to where the enemy WAS, stands 0.3-0.5 s, looks again, and gives up
 * after 3 walks; inside fight/distance (5 m) it starts eFight. So the run, which follows the enemy, goes on until fight range. */
static float close_of(const uint8_t *u, int veh)
{
    if (veh) return cfg_close_veh;
    if (cfg_stare && cfg_weapon_attack && cfg_fight_on && cfg_ad_dist < cfg_close && vec_has(u + cfg_enttags, g_ctagl, 1) == 1) return cfg_ad_dist;
    return cfg_close;
}
/* 0.1.49: 1 = no new fight order for this unit yet. After a step: until the step has ended; after the charge run: RefreshMs. */
static int fight_wait(const uint8_t *u, const last_t *fl, const uint8_t *tgt, uint32_t now)
{
    if (!fl || !fl->ms || fl->tgt != tgt) return 0;
    uint32_t age = now - fl->ms;
    if (cfg_stare && fl->phase == 3) return age < 100 || (age < 1500 && front_is_mine(u));
    if (cfg_stare && cfg_weapon_attack && fl->phase == 1) return age < cfg_refresh_ms;
    return age < cfg_fight_cd;
}
/* 0.1.49: the hand fight the unit is in: its front order, or the one its attack order started (order +0x30) */
static const uint8_t *fight_order_of(const uint8_t *o)
{
    if (!o || !g_vt_fight) return NULL;
    void **vt = *(void **const *)o;
    if (vt == g_vt_fight) return o;
    if (vt != g_vt_attack && vt != g_vt_attackb) return NULL;
    const uint8_t *c = *(const uint8_t *const *)(o + 0x30);
    return c && readable(c, 0xE0) && *(void **const *)c == g_vt_fight ? c : NULL;
}
static int stare_busy(const uint8_t *u, const uint8_t *fo)       /* a blow is playing (eFight state 3) or the swing animation runs */
{
    return (fo && *(const uint32_t *)(fo + 0x38) == 3) || vec_has(u + cfg_enttags, cfg_stare_busy, n_stare_busy) == 1;
}
/* 0.1.50: the engine's close switch gave him the attack order within KeepMs */
static int cs_has(const uint8_t *u, uint32_t now);                               /* body after known_note */
static int gave_up(const uint8_t *u, uint32_t now);                              /* 0.1.53: body before enemy_within */
static void charge_flush(const uint8_t *scanning)
{
    uint32_t now = *g_clock;
    for (int i = 0; i < NPEND; i++) {
        pend_t *p = &g_pend[i];
        if (!p->used || p->clock == now) continue;
        if (p->unit == scanning) {                                  /* gem_melee 0.1.21: its own entry cannot be given during its own scan; when it waits for the quant, a later scan of this quant
                                                                       flushes it (the hook cleared g_sm_defer before this call, so the first scanner's kept entry was never flushed inside the quant) */
            const last_t *sl = g_flush_inquant ? last_of(p->unit, 0) : NULL;
            if (sl && (sl->defer_ms || sl->rdefer_ms)) g_sm_defer++;
            continue;
        }
        void *u = ref_ent(p->uref), *t = ref_ent(p->tref);
        if (u == p->unit && t == p->tgt && !is_linked(p->unit) && !in_manual(p->unit) && may_melee(p->unit) && !is_friend(p->unit, p->tgt, "order flush")
            && !vs_state(p->unit) && !((p->tgt[0x30] & 0x02) && (vs_state(p->tgt) & VS_DEAD))     /* gem_melee 0.1.41-g6: the unit takes no orders (dead / AddOrder's other state), or the enemy died since it was queued */
            && !is_down(p->unit) && !((p->tgt[0x30] & 0x04) && is_down(p->tgt))) {   /* 0.1.57: nor at a man who went down since; 0.7.11: taken over since it was queued -> dropped (0.7.42: or may not melee any more; gem_melee 0.1.21: or is down, AddOrder refuses a downed unit) */
            /* a direct attack order fires whatever the unit HOLDS (it bypasses the ammo.set choice the stance filters),
             * so a unit whose melee weapon is not in hand yet (no charge tag, set by skin_weapon.inc for the held
             * melee weapon) gets a plain move order to the enemy instead; near it, the stance choice draws the melee
             * weapon, the tag appears and the next charge order is the attack order (0.7.1 video: stance marines ran
             * in and fired flamers / bolt pistols) */
            /* 0.6.7 video + log: an attack order on an enemy 800 units out does not make a stance marine run at it (no
             * usable weapon at that range: guns refused, sword out of reach), the unit shuffles and stands. So the far part
             * of the charge is a plain move order to the enemy's position (units run), refreshed when the enemy moves;
             * the attack order (the double-click) is given only inside CloseDistance, where the engine fights with the sword. */
            int noweap = vec_has(p->unit + cfg_enttags, g_ctagl, 1) != 1;   /* melee weapon not in hand */
            float xy[2] = { *(const float *)(p->tgt + 0x74), *(const float *)(p->tgt + 0x78) };
            float close = close_of(p->unit, p->veh);
            if (p->force) {                                             /* 0.1.49: a recovery is dropped when a swing began or another order came since */
                const uint8_t *fo_ = (const uint8_t *)front_order(p->unit);
                if (noweap || stare_busy(p->unit, fight_order_of(fo_)) || (fo_ && front_kind(p->unit, last_of(p->unit, 1)) == 4)) { st_stare_drop++; goto pend_done; }
            }
            if (rising(p->unit, last_of(p->unit, 0), now)) { st_up_wait++; goto pend_done; }   /* 0.1.55: the attack order waits behind it already */
            int up = pose_of(p->unit) == 1;                             /* 0.1.55: prone */
            int mv = (g_uimove || g_mkmove) && close > 0 && p->dist > close && !(p->veh && p->stalled);
            if (p->step) { if (!(g_uimove || g_mkmove)) goto pend_done; mv = 1; xy[0] = p->sx; xy[1] = p->sy; }   /* 0.1.49 */
            float led = 0.0f, lspd = 0.0f; uint32_t lkept = 0; void *run_o = NULL; swhy_t sw; sw.why = SW_NONE; int repl = 0, waited = 0, late = 0; void *own_mc = NULL, *any_o = NULL;                    /* gem_melee S24: the run goes to where the enemy will be */
            if (mv && !p->veh && !p->stalled && !lead_held(last_of(p->unit, 0), now)) led = lead_point(p->unit, p->tgt, now, xy, &lspd, &lkept);
            if (mv && (xy[0] * xy[0] + xy[1] * xy[1]) < 1.0f) mv = 0;        /* engine asserts "Moving to zero bug!" */
            void *ok;
            const char *kind;
            int phase = 0;
            if (noweap && !p->ff && cfg_charge_inhand && !tag_stance(p->unit)) { st_charge_drop++; goto pend_done; }   /* gem_melee 0.1.21: outside the stance only a unit with its melee weapon in hand is queued (charge_note); it has put the weapon away since (the stance was switched off): no draw, no order */
            int built = 1;                                              /* gem_melee 0.1.21: 0 = the order maker returned no order (log) */
            if (noweap && g_draw_action && !p->ff) {                    /* draw the melee weapon first (take-item order); next charge = move/attack */
                int issued = draw_melee(g_draw_action, *(void ***)g_draw_action, p->unit);
                ok = (void *)1; kind = issued ? "draw" : "draw-wait"; mv = 0;   /* draw-wait: a take-item order is still running (DrawCooldownMs) */
            } else {
                uint32_t params[2] = { 1, *g_ordstamp };
                void *order;
                int sm = 0;                                                 /* gem_melee S25: 1 = the running order took the new goal, -1 = not now; a stall re-order is always a new order */
                if (mv && !p->stalled && smooth_can(p->unit, p->tgt, now)) {
                    last_t *dl = last_of(p->unit, 0);
                    if (g_flush_inquant) sm = smooth_reaim(p->unit, p->tgt, xy, now);
                    else {                                                  /* the tick, outside the quant: kept for the next scan */
                        if (!dl->defer_ms) dl->defer_ms = now ? now : 1;
                        if ((uint32_t)(now - dl->defer_ms) < SMOOTH_DEFER_MS) { g_sm_defer++; continue; }
                        dl->hold_why = SW_NOSCAN; dl->hold_st = 0; st_sw[SW_NOSCAN]++; dl->nosmooth_ms = now ? now : 1; dl->defer_ms = 0; waited = 1;   /* no scan came by: a new order, and the old limits for a while */
                    }
                }
                if (sm > 0) smooth_done(p, xy, led, now);
                if (sm) goto pend_done;
                if (mv) smooth_why(p, now, &sw);                    /* 0.1.5: a run at the enemy it was already running at gets a new order: which test said no (log only) */
                {   /* 0.1.8 (front_kind): the dll's own run order in front is replaced (AddOrder flags 5, inside the quant); behind any other order the order is appended, but only one of the dll's waits there */
                    last_t *rl = last_of(p->unit, 1);
                    int fk = cfg_replace ? front_kind(p->unit, rl) : 0;
                    if (!p->force && fk >= 2 && fk != 5 && rl->last_o && front_order(p->unit) != rl->last_o) { sw_skip(p, fk, now); goto pend_done; }
                    if (fk == 4 && (!mv || player_owned(p->unit)) && !p->force && !p->veh && !p->pl && moving_on(p->unit)) { st_mv_skip++; goto pend_done; }
                    if (!p->force && on_his_way(p->unit)) { st_mv_skip++; goto pend_done; }   /* 0.1.58: nor at an Ogryn (veh) */   /* 0.1.56; 0.1.57: a player's man: no run order either (5 to 7.5 m) */
                    repl = fk == 1 || fk == 5 || (p->force && (fk == 2 || fk == 3)); late = fk;                 /* gem_melee 0.1.20; 0.1.49: a stuck fight order gives way */
                    if (repl && !g_flush_inquant) {
                        if (!waited) { if (!rl->rdefer_ms) rl->rdefer_ms = now ? now : 1; if ((uint32_t)(now - rl->rdefer_ms) < SMOOTH_DEFER_MS) { g_sm_defer++; continue; } }
                        repl = 0; rl->rdefer_ms = 0;
                        if (p->force) { st_stare_drop++; goto pend_done; }      /* 0.1.49: behind the stuck order it would never run */
                        if (!(rl->last_o && front_order(p->unit) != rl->last_o)) st_repl_late++;
                        if (rl->last_o && front_order(p->unit) != rl->last_o) { sw_skip(p, fk == 5 ? 3 : 1, now); goto pend_done; }   /* gem_melee 0.1.21: also behind the dll's own run order (fk 1): it appended one pair per round, up to 16 orders */   /* 0.1.20: could not take its place: at most one waits, as 0.1.8 */                /* no scan came by: appended, as 0.1.6 */
                    }
                    if (repl) params[0] = 5;
                }
                if (mv) {                                     /* the player's double-click: movement mode, then eMoveTask */
                    /* 0.6.9 test: the UI click-move order is Order::eAdvance, which queues its own eMovementChange(mode 1, wait)
                     * = the slow weapon-up walk, overriding any mode set before it. The double-click path of Action::e_move
                     * uses MakeMove = Order::eMoveTask (the AI's run order) instead, so that is the far charge now. */
                    if (g_mvchange && cfg_runmode >= 0) {
                        void *mc = g_mvchange(up ? 0 : -1, cfg_runmode, (uint8_t)up);
                        void **mv_vt = order_vt(mc);
                        if (mc && g_addorder(p->unit, mc, params)) mine_add(p->unit, mc, mv_vt);   /* 0.7.29: ours too (zerg re-order test) */
                        if (mc) { params[0] = 1; own_mc = mc; }                    /* 0.1.6: the run order goes behind its own movement change */
                        if (mc && up) { last_t *ul = last_of(p->unit, 1); ul->up_o = mc; ul->up_ms = now; st_up++; }
                    }
                    order = g_mkmove ? g_mkmove(xy, 0) : g_uimove(xy, 1);
                    if (order) *(uint16_t *)((uint8_t *)order + 0x18) = 4;   /* as Action::e_move does on every click move */
                    kind = p->step ? "step" : g_mkmove ? "run" : "advance"; phase = p->step ? 3 : 1;
                } else {                                      /* the attack_melee order (eFight); attack order if the finder failed */
                    int usefight = g_fight && !(p->veh && cfg_veh_attack);   /* vehicles: the attack order (eFight is the hand fight) */
                    /* gem_melee 0.1.41-g8 (Gustavo, Dec 19 2026: 18 cultists given eFight on one marine stood around him): eFight is the
                     * engine's hand fight - the blow, one pair at a time. A unit that holds its melee weapon attacks with the weapon: the
                     * attack order, as against vehicles and fauna. It can still be the target of someone else's eFight. */
                    if (usefight && cfg_weapon_attack && !p->veh && vec_has(p->unit + cfg_enttags, g_ctagl, 1) == 1) { usefight = 0; st_weapon_attack++; }
                    if (usefight && cfg_no_blow) { usefight = 0; st_no_blow++; }   /* 0.1.50: no hand fight for a man without the weapon either; guns are held off, so the attack order takes it out */
                    if (up && g_mvchange) {                                      /* 0.1.55 */
                        void *mc = g_mvchange(0, -1, 1);
                        void **mv_vt = order_vt(mc);
                        if (mc && g_addorder(p->unit, mc, params)) mine_add(p->unit, mc, mv_vt);
                        if (mc) { last_t *ul = last_of(p->unit, 1); params[0] = 1; own_mc = mc; ul->up_o = mc; ul->up_ms = now; st_up++; }
                        if (mc && cfg_log && g_uplines < 20) { g_uplines++; logf_("charge: [%u ms] unit %p lies prone: stands up before the attack order (%u so far)", now, (void *)p->unit, st_up); }
                    }
                    order = usefight ? g_fight(p->tgt) : g_mkatk(p->tref, p->veh ? 1 : 0);   /* 0.7.1: vehicles get the double-click attack (flag -> order+0xC1) */
                    kind = usefight ? "melee" : (p->veh ? "attack-vehicle" : "attack"); phase = 2;
                }
                built = order != NULL;
                void **ovt = order_vt(order);
                ok = order ? g_addorder(p->unit, order, params) : NULL;
                if (ok) { mine_add(p->unit, order, ovt); if (phase == 1) run_o = order; }   /* gem_melee S25 */
                if (ok) any_o = order;                                        /* 0.1.6 */
            }
            last_t *l = last_of(p->unit, 1);
            last_order(l, p->tgt, p->dist, now);
            l->phase = phase;
            l->pl = p->pl;
            l->ox = xy[0]; l->oy = xy[1];
            l->lead_s = phase == 1 && led > 0.0f && lspd > 0.0f ? led / lspd : 0.0f;   /* gem_melee S24: how far ahead in time this run is aimed ... */
            if (p->stalled && !p->step) l->nolead_ms = now ? now : 1;                         /* ... and stalled on the way: straight at the enemy for a while */
            l->run_order = run_o; l->sm_ms = l->wait_ms = l->defer_ms = 0;                     /* gem_melee S25: the run order an in-place re-aim may use */
            if (ok && phase == 1 && sw.why) { st_sw_same++; st_sw[sw.why]++; }                  /* 0.1.5 */
            if (repl && any_o) { l->own_n = 0; st_repl++; }                                     /* 0.1.6: the old chain was cancelled */
            if (any_o) { own_note(l, own_mc); own_note(l, any_o); }
            l->rdefer_ms = 0;
            if (ok) st_charge_go++; else st_charge_drop++;
            int plog = player_owned(p->unit) && g_pclines < PLINES;    /* 0.7.39: a human player's units keep their own line budget */
            if (cfg_log && (g_clines < CLINES || plog)) {
                if (g_clines < CLINES) g_clines++; else g_pclines++;
                logf_("charge: [%u ms] unit %p -> enemy %p at %.0f %s %s (orders %u, refused %u)", now, (void *)p->unit, (void *)p->tgt,
                      p->dist, kind, ok ? "ordered" : built ? "REFUSED by AddOrder" : "NOT BUILT (the order maker returned none)", st_charge_go, st_charge_drop);
                if (!ok && g_reflines < 40) { char qi[160]; g_reflines++; logf_("  ^ not given: unit now has %s", queue_info(p->unit, qi, sizeof qi)); }   /* gem_melee 0.1.21 */
                if (plog) logf_("  ^ player unit%s", p->pl ? ", on the enemy the player ordered" : "");
                if (led > 0.0f && phase == 1 && g_leadlines < 60) { g_leadlines++; logf_("  ^ lead: run goal %.0f units ahead of the enemy (it moves at %.0f units/s, on its heading for %u ms)", led, lspd, lkept); }   /* gem_melee S24 */
                if (phase == 1) sw_log(&sw);                                                        /* 0.1.5 */
                if ((repl || late >= 2) && g_swlines < SWLINES) { g_swlines++; logf_("%s", repl ? (late == 5 ? "  ^ takes the place of the attack order in front (AddOrder flags 5)" : "  ^ takes the place of the dll's own run order in front (AddOrder flags 5)") : late == 2 ? "  ^ appended behind its own fight order" : "  ^ appended behind someone else's order in front"); }   /* 0.1.8 */
            }
        } else st_charge_drop++;
pend_done:                                                    /* gem_melee S25 */
        ref_free(p->uref); ref_free(p->tref);
        p->used = 0;
    }
}

static int g_pend_ff;
static int g_pend_pl;                       /* 0.7.39: the next pend_push is for the player's ordered target */
/* queue a charge / fight order for a later tick (0.7.18: shared by charge_note and the order poll) */
static void pend_push(uint8_t *ent, uint8_t *tgt, float d, int veh, int stalled, uint32_t now)
{
    pend_t *free_ = NULL;
    if (is_friend(ent, tgt, "order queue")) return;         /* gem_melee 0.1.30: no order of the dll against an ally */
    for (int i = 0; i < NPEND; i++) {
        pend_t *p = &g_pend[i];
        if (p->used && p->unit == ent) {
            if (p->force) return;                             /* 0.1.49: a recovery is waiting */
            if (veh && !p->veh) return;                       /* infantry already queued: it wins */
            if (veh == p->veh && d >= p->dist) return;        /* already queued a nearer enemy */
            ref_free(p->tref); ref_make(p->tref, tgt);
            p->tgt = tgt; p->dist = d; p->clock = now; p->veh = veh; p->stalled = stalled; p->ff = g_pend_ff; p->pl = g_pend_pl; p->force = p->step = 0;
            return;
        }
        if (!p->used && !free_) free_ = p;
    }
    if (!free_) return;
    ref_make(free_->uref, ent); ref_make(free_->tref, tgt);
    free_->unit = ent; free_->tgt = tgt; free_->dist = d; free_->clock = now; free_->used = 1; free_->veh = veh; free_->stalled = stalled; free_->ff = g_pend_ff; free_->pl = g_pend_pl; free_->force = free_->step = 0;
    st_charge_q++;
}
/* 0.1.49 [Stare]: queue a recovery (it replaces what is queued for the unit); xy = where to step, NULL = the fight / run order on tgt */
static int stare_push(uint8_t *u, uint8_t *tgt, float d, const float *xy, int pl, uint32_t now)
{
    if (is_friend(u, tgt, "stare")) return 0;
    for (int i = 0; i < NPEND; i++) {
        pend_t *p = &g_pend[i];
        if (!p->used || p->unit != u) continue;
        if (p->force) return 0;
        ref_free(p->uref); ref_free(p->tref); p->used = 0;
    }
    pend_push(u, tgt, d, 0, 1, now);
    for (int i = 0; i < NPEND; i++) {
        pend_t *p = &g_pend[i];
        if (!p->used || p->unit != u) continue;
        p->force = 1; p->pl = pl;
        if (xy) { p->step = 1; p->sx = xy[0]; p->sy = xy[1]; }
        return 1;
    }
    return 0;
}

/* a scan found melee ammo usable vs this enemy: queue an attack order if the enemy is out of reach */
static void charge_note(const uint8_t *ctx, int inhand, int stance)
{
    uint8_t *ent = *(uint8_t *const *)(ctx + 8);
    const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
    const uint8_t *ammo = *(const uint8_t *const *)ctx;
    if (!ent || !ti || !ammo || !(ent[0x30] & 0x04) || is_linked(ent)) return;
    if (in_manual(ent)) return;                                /* 0.7.11: no charge orders for a unit under direct control */
    if (is_down(ent)) return;   /* gem_melee 0.1.21: the unit itself is down */
    uint8_t *tgt = *(uint8_t *const *)(ti + 0x18);
    if (!tgt || tgt == ent || !(tgt[0x30] & 0x02)) return;
    if (is_friend(ent, tgt, "charge")) return;               /* same owner player or (0.1.30) an ally: never charge a friend */
    if ((tgt[0x30] & 0x04) && linked_raw(tgt)) return;        /* 0.7.3: crew / passengers can't be fought, don't charge them */
    int veh = is_vehicle(tgt), ts = tag_stance(ent), stalled = 0;
    if (veh && !(cfg_veh_on && ts) && !is_fauna(tgt)) return;   /* vehicles: stance units only (ms_decide already applied infantry-first); 0.1.32: fauna as infantry */
    if (is_down(tgt)) return;   /* downed */
    if (ignored_target(tgt)) return;                           /* 0.7.40: IgnoreTargetTags (waiting call-ins, hidden units) are never charged */
    if (!stance && vec_has(ent + cfg_enttags, g_ctagl, 1) != 1) return;
    if (!stance && cfg_charge_inhand && !inhand) return;
    if (!cfg_charge_player) {
        const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
        if (br && (br[0x398] & 3) == 1) return;
    }
    if (vec_has(ammo + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags) != 1) return;
    if (!ts && !may_melee(ent)) return;                        /* 0.7.42: no stance, no AutoMeleeTag: never charged */
    if (!ts && gave_up(ent, *g_clock) && !is_fauna(tgt)) return;   /* 0.1.53 */
    float dx = *(const float *)(ent + 0x74) - *(const float *)(ti + 0x28);
    float dy = *(const float *)(ent + 0x78) - *(const float *)(ti + 0x2C);
    float dz = *(const float *)(ent + 0x7C) - *(const float *)(ti + 0x30);
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    /* 0.7.41 (Alex: the corner move orders "were clearly broken / null"): the distance above is to where the unit's sensor
     * record says the enemy is (target info +0x28); the orders (run goal, eFight) go to the ENTITY, whose own position can be
     * somewhere else entirely - MP parks inactive entities (the server log has "inactive" humans), and a stale record of one
     * sent the unit across the map while it read as an enemy 5 m away. A target whose real position is not where the record
     * has it is not charged. */
    {
        float de = dist3(ent, tgt), gap = de > d ? de - d : d - de;
        if (cfg_ghost && gap > 300.0f && gap > 0.5f * d) {
            st_ghost++;
            if (cfg_log && g_ghostlines < 60) { g_ghostlines++; logf_("charge: [%u ms] unit %p: enemy %p is recorded at %.0f but the entity is at %.0f (%.0f %.0f): not charged (ghosts %u)", *g_clock, (void *)ent, (void *)tgt, d, de, *(const float *)(tgt + 0x74), *(const float *)(tgt + 0x78), st_ghost); }
            return;
        }
    }
    /* 0.7.40 (Alex, Nov 15 2026 on 0.7.39: "my guys in melee stance ignore my orders to attack people when I right click
     * them"): 0.7.39 only kept his attack order, and an attack order alone does not move a stance unit (guns refused, the
     * sword out of reach: it stands). Now the charge itself goes to the enemy he ordered - draw, run, melee order - whatever
     * the scan picked, at any distance, and stays on it while it lives (last_t.pl) or until he gives another order. */
    int ptgt = 0;
    {
        const uint8_t *pt = explicit_target(ent);
        last_t *lp = last_of(ent, 0);
        if (!pt && lp && lp->pl) {
            if (front_order(ent) && !front_is_mine(ent)) lp->pl = 0;          /* another order of his since (move, stop ...) */
            else if (lp->has_ref) pt = (const uint8_t *)ref_ent(lp->tref);
        }
        if (pt && pt != ent && (pt[0x30] & 0x02) && pt[0xDA8] != ent[0xDA8] && !((pt[0x30] & 0x04) && linked_raw(pt))
            && !is_down(pt)) {
            int pveh = is_vehicle(pt);
            if (!pveh || (cfg_veh_on && ts) || is_fauna(pt)) {
                if (pt != tgt) {
                    st_redirect++;
                    if (cfg_log && g_xlines < 80) { g_xlines++; logf_("charge: [%u ms] unit %p: the scan chose %p, the player ordered %p: charging that one, at %.0f (redirects %u)", *g_clock, (void *)ent, (void *)tgt, (const void *)pt, dist3(ent, pt), st_redirect); }
                    tgt = (uint8_t *)(uintptr_t)pt; veh = pveh; d = dist3(ent, tgt);
                }
                ptgt = 1;
            }
        }
    }
    if (cfg_veh_on) {                                        /* on a vehicle (player order, or 0.7.1: the dll's own): stay on it, infantry only when much closer */
        const uint8_t *et = order_target(ent, 1);
        if (et && is_vehicle(et) && et != tgt && (veh || d > dist3(ent, et) * cfg_switch)) return;
        /* 0.7.2 (Alex: units kept getting move orders around the tank): an attack order on THIS vehicle is left alone until the
         * engine ends it (vehicle dead / gone): no stall re-order (the unit beside a hull is never "in reach" of the vehicle's
         * centre, so every stall sample re-issued the order and the unit re-pathed), no run refresh. Then the normal rules pick
         * the next target. */
        if (veh && et == tgt) {
            /* 0.7.3 hull contact: sampled once a second; the unit stands still but is still out of reach of the centre */
            last_t *l = last_of(ent, 1);
            uint32_t now2 = *g_clock;
            if ((uint32_t)(now2 - l->vchk_ms) >= PROGRESS_SAMPLE_MS) {
                float ux = *(const float *)(ent + 0x74), uy = *(const float *)(ent + 0x78);
                float mx = ux - l->vux, my = uy - l->vuy; int had = l->vchk_ms != 0;
                l->vchk_ms = now2; l->vux = ux; l->vuy = uy; if (g_range) l->vreach = g_range((void *)ammo);   /* p2 */
                if (had && mx * mx + my * my < cfg_progress * cfg_progress && d < cfg_adj_extra) {
                    if (l->adj_tgt != tgt || (int32_t)(l->adj_until - now2) <= 0) {
                        st_adj++;
                        if (cfg_log && g_adjlines < CLINES) { g_adjlines++; logf_("vehicles: [%u ms] unit %p pressed against %p at %.0f from its centre: range measured from the hull for %u ms", now2, (void *)ent, (void *)tgt, d, cfg_adj_ms); }
                    }
                    l->adj_tgt = tgt; l->adj_until = now2 + cfg_adj_ms; if (!l->adj_until) l->adj_until = 1;
                }
            }
            return;
        }
    }
    {   /* log every change of "melee weapon in hand" on a charging unit (0.6.6 test: units holstered mid-charge) */
        last_t *lh = last_of(ent, 1);
        int h = vec_has(ent + cfg_enttags, g_ctagl, 1) == 1 ? 1 : 2;
        if (lh->held != h) {
            lh->held = h;
            if (cfg_log && g_hlines < CLINES) { g_hlines++; logf_("held: [%u ms] unit %p melee weapon %s at %.0f", *g_clock, (void *)ent, h == 1 ? "IN HAND" : "PUT AWAY", d); }
        }
    }
    if (!ts && d > ad_dist_for(tgt) && pl_defend(ent)) return;   /* 0.1.54: he defends himself, he does not charge */
    if (!ts) {                                                /* melee in hand through the auto-draw: fight what is close, no long charges */
        unit_t *us = unit_of(ent, 0);
        if (us && us->auto_drawn) {
            if (vec_has(ent + cfg_enttags, g_ctagl, 1) != 1 && !auto_active(ent)) us->auto_drawn = 0;
            else if (d > ad_dist_for(tgt)) return;           /* 0.7.26: fight range only (was 2 x): beyond it the unit goes back to its gun */
        }
    }
    uint32_t now = *g_clock;
    if (!veh) vel_note(tgt, now);                             /* gem_melee S24: the charge target's own position sample (the scan hook takes the rest) */
    if (cfg_fight_on && !veh && d <= cfg_ad_dist) {          /* 0.7.16: fight range -> the melee order (eFight), in reach too */
        if (fight_running(ent, tgt)) return;                 /* already fighting this enemy */
        const uint8_t *xt = explicit_target(ent);
        if (xt && xt != tgt) return;                         /* the player sent it at another enemy: his order stands */
        last_t *fl = last_of(ent, 0);
        if (fl && fl->pl && fl->has_ref) {                   /* 0.7.39: ... also once the dll's own run / melee order replaced it */
            const void *pc = ref_ent(fl->tref);
            if (pc && pc != (const void *)tgt) return;
        }
        if (fight_wait(ent, fl, tgt, now)) return;           /* just ordered (or drawing) */
        if (cs_has(ent, now)) return;                        /* 0.1.50: the engine's own close switch has him */
        st_fight_q++;
        goto queue;                                          /* flush: draw first if not in hand, else eFight (d < CloseDistance) */
    }
    {   /* 0.7.39 (Alex, Nov 15 2026: "in melee stance they aren't attacking stuff when I order it"): beyond fight range the
         * charge went to whatever enemy the scan chose and its order replaced the player's attack order. His order on
         * another enemy now stands at every range, as it did inside fight range since 0.7.16. */
        const uint8_t *xt = explicit_target(ent);
        if (xt && xt != tgt) {
            st_explicit++;
            if (cfg_log && g_xlines < 60) { g_xlines++; logf_("charge: [%u ms] unit %p has an attack order on %p: no charge at %p at %.0f (kept %u)", now, (void *)ent, (const void *)xt, (void *)tgt, d, st_explicit); }
            return;
        }
    }
    float reach = g_range((void *)ammo);
    if (d <= reach * 1.1f + 1.0f || d < cfg_charge_min) return;   /* in reach / already fighting: the engine attacks on its own */
    if (!ptgt) {                                              /* his own target has no distance limit */
        if (cfg_charge_max > 0 && d > cfg_charge_max) return;
        /* 0.7.40 (Alex: stance units "randomly get move orders to the absolute corner of the map and refuse to fight people
         * nearby"; 0.7.39 log: 13 of 43 run orders of his squad went to enemies 800-1771 units = 40-90 m away) */
        if (cfg_charge_pmax > 0 && d > cfg_charge_pmax && player_owned(ent)) return;
    }
    last_t *l = last_of(ent, 0);
    if (veh && l && l->sg_veh && l->phase == 3 && l->has_ref && ref_ent(l->tref) == (void *)tgt && (uint32_t)(now - l->ms) < 4000) return;   /* 0.1.49: on a step; the order poll gives the attack order after it */
    if (l && l->ms) {
        /* one order per enemy: a new AddOrder restarts the running attack order (the unit stops and re-paths), so while
         * the unit is still closing on the enemy it was sent at, nothing is re-issued. A re-order only when the unit has
         * stalled (no progress since the last check, after CooldownMs), the enemy is gone, or another enemy is much closer. */
        uint32_t age = now - l->ms;
        const uint8_t *cur = l->has_ref ? (const uint8_t *)ref_ent(l->tref) : NULL;
        /* 0.7.1: the last order was a draw (or a wait for one) and the melee weapon is in hand now: the run / melee order
         * at once. Before, the draw sat under the same cooldown + progress test as a real order, and that test read the
         * ENEMY walking up as the unit closing in: 0.7.0 log, five marines stood 7-17 s after IN HAND (stop-and-stare). */
        int drawn = l->phase == 0 && age >= 200 && vec_has(ent + cfg_enttags, g_ctagl, 1) == 1;
        /* 0.7.29 zerg: the charge order is no longer in front (the bot's Lua gave the squad a move / hold order, or the run
         * ended): give it again at once, no stall wait */
        if (!drawn && !ts && !veh && age >= cfg_zerg_reorder && zerg_unit(ent, ti) && !front_is_mine(ent)) {
            drawn = 1; st_zerg_reorder++;
            if (cfg_log && g_zlines < 80) { g_zlines++; logf_("zerg: [%u ms] unit %p charge order replaced (front %s): ordered again (re-orders %ld)", now, (void *)ent, front_order(ent) ? "another order" : "none", (long)st_zerg_reorder); }
        }
        if (!drawn) {
            int renew = 0;
            uint32_t gate = cfg_refresh_ms;                                  /* gem_melee S25: an in-place re-aim has its own (SmoothMs) */
            if (cur && cur == tgt && l->phase == 1) {                       /* running at it under a move order */
                int moved = d > close_of(ent, veh) && run_reaim(ent, tgt, l, d, veh, now, &gate);   /* gem_melee S24 / S25: the aim point has left the goal */
                if (d <= close_of(ent, veh)) renew = 1;       /* close enough: switch to the attack order (0.7.8: vehicles earlier) */
                else if (moved) renew = 1;                                   /* enemy moved: new destination (gem_melee S24 / S25: run_reaim) */
            }
            if (renew) { if (age < gate) return; }                           /* 0.7.9: re-aim at the same enemy on its own, faster gate (gem_melee S25: SmoothMs in place) */
            else if (age < cfg_retarget) return;
            if (cur && cur == tgt) {
                if (!renew) {
                    /* stall test: sampled once a second; the unit counts as charging while IT moved ProgressUnits or the
                     * distance closed by as much (0.7.1: its own position, so an approaching enemy is no longer "progress");
                     * STALL_SAMPLES stalled samples in a row and CooldownMs since the order -> re-issue */
                    if ((uint32_t)(now - l->chk_ms) < PROGRESS_SAMPLE_MS) return;
                    float ux = *(const float *)(ent + 0x74), uy = *(const float *)(ent + 0x78);
                    float mx = ux - l->ux, my = uy - l->uy, prev = l->lastd;
                    l->lastd = d; l->chk_ms = now; l->ux = ux; l->uy = uy;
                    if (mx * mx + my * my >= cfg_progress * cfg_progress || d < prev - cfg_progress) { l->stalls = 0; return; }
                    if (++l->stalls < STALL_SAMPLES) return;
                    if (age < cfg_charge_cd) return;
                    if (cfg_log && g_clines < CLINES) { g_clines++; logf_("charge: [%u ms] unit %p stalled at %.0f from enemy %p (phase %d, %d samples): re-ordering", now, (void *)ent, d, (void *)tgt, l->phase, l->stalls); }
                    l->stalls = 0; stalled = 1;
                }
            } else if (cur) {
                if (l->pl) return;                                          /* 0.7.39: on the enemy the player ordered: no switch while it lives */
                int cveh = is_vehicle(cur);
                if (veh && !cveh) return;                                   /* never leave infantry for a vehicle */
                if (d > dist3(ent, cur) * cfg_switch) return;               /* current enemy still there and not much farther (0.7.1: vehicles too; "gives way at once" sent units off) */
            }
        }
    }
queue:;
    {   /* 0.7.39: is this the enemy the player ordered (his order is still in front, or the dll already took it over)? */
        const uint8_t *xq = explicit_target(ent);
        last_t *lq = last_of(ent, 0);
        g_pend_pl = (xq && xq == tgt) || (lq && lq->pl && lq->has_ref && ref_ent(lq->tref) == (void *)tgt);
    }
    pend_push(ent, tgt, d, veh, stalled, now);
    g_pend_pl = 0;
}

/* ---------------------------------------------------------------- auto-draw queue */
/* take-item orders for the auto-draw are queued in the scan and added on a later tick from another unit's scan, like
 * the charge orders. Item tags = a TagContainer holding "melee" (the word the melee_toggle button's {item} matches;
 * it comes from the stuff\melee folder name), built once with the engine's own TagContainer ctor + FromString. */
typedef void (*tcctor_t)(void *tc);
typedef void (*tcfromstr_t)(void *tc, void *str, char sep);
typedef void *(*takeitem_t)(void *itemtags);
static takeitem_t g_takeitem;
static uint32_t cfg_draw_cd = 3000;            /* ms: no second take-item order for a unit while the first may still be running */
static tcctor_t g_tcctor;
static tcfromstr_t g_tcfromstr;
static uint8_t *g_melee_tc;
static char cfg_ad_item[TLEN] = "melee";
typedef struct { __attribute__((aligned(16))) uint8_t uref[REFSZ]; uint8_t *unit; uint32_t clock; int used; } dpend_t;
#define NDPEND 32
static dpend_t g_dpend[NDPEND];
static int g_adlines;

static void *melee_tags(void)
{
    if (g_melee_tc) return g_melee_tc;
    if (!g_tcctor || !g_tcfromstr) return NULL;
    uint8_t *tc = (uint8_t *)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);   /* kept for the session */
    if (!tc) return NULL;
    g_tcctor(tc);
    __attribute__((aligned(16))) uint8_t s[0x20];                   /* MSVC std::string, small-buffer form */
    memset(s, 0, sizeof s);
    size_t n = strlen(cfg_ad_item); if (n > 15) n = 15;
    memcpy(s, cfg_ad_item, n);
    *(uint64_t *)(s + 0x10) = n; *(uint64_t *)(s + 0x18) = 15;
    g_tcfromstr(tc, s, ' ');
    char got[200]; vec_str(tc + TAGS_VEC, got, sizeof got);
    if (cfg_log) logf_("auto-draw: item tags built: \"%s\"", got);
    if (!got[0]) return NULL;
    g_melee_tc = tc;
    return tc;
}

/* queue one take-item (draw) order for a later tick, unless the melee weapon is in hand, one is queued, or one went out within
 * DrawCooldownMs (0.7.18: shared by the scan's auto-draw and the order poll); 1 = queued */
static int dpend_push(uint8_t *ent, unit_t *s, uint32_t now)
{
    if (vec_has(ent + cfg_enttags, g_ctagl, 1) == 1) return 0;                  /* melee already in hand */
    if (s->ad_draw_ms && (uint32_t)(now - s->ad_draw_ms) < cfg_draw_cd) return 0;
    if (!g_takeitem) return 0;
    dpend_t *free_ = NULL;
    for (int i = 0; i < NDPEND; i++) {
        if (g_dpend[i].used && g_dpend[i].unit == ent) return 0;
        if (!g_dpend[i].used && !free_) free_ = &g_dpend[i];
    }
    if (!free_) return 0;
    ref_make(free_->uref, ent); free_->unit = ent; free_->clock = now; free_->used = 1;
    s->ad_draw_ms = now;                                                        /* one queued order per cooldown */
    return 1;
}

static int g_rc_force;                     /* 0.7.24: reload_cancel ignores KeepTags (fight-range draws) */
static int held_weapon_name(uint8_t *u, char *out, size_t cap);
static int gun_for_back(uint8_t *u, char *out, size_t cap);
static uint32_t st_gun_mem;            /* 0.1.50: draws that took the gun from the poll's note */
static void gun_seen(uint8_t *u, uint32_t now);
static const char *queue_info(const uint8_t *u, char *buf, size_t cap);
static void autodraw_flush(const uint8_t *scanning)
{
    uint32_t now = *g_clock;
    for (int i = 0; i < NDPEND; i++) {
        dpend_t *p = &g_dpend[i];
        if (!p->used || p->clock == now || p->unit == scanning) continue;
        void *u = ref_ent(p->uref);
        int done = 0;
        if (u == p->unit && on_his_way(p->unit)) { unit_t *ws = unit_of(p->unit, 1); ws->ad_until = 0; ws->ad_draw_ms = 0; ref_free(p->uref); p->used = 0; continue; }   /* 0.1.57: sent away since: gun free again, a new draw at once when he is there */
        if (u == p->unit && !is_linked(p->unit) && !in_manual(p->unit) && vec_has(p->unit + cfg_enttags, g_ctagl, 1) != 1   /* still no melee in hand (0.7.11: not under direct control) */
            && may_melee(p->unit)) {                                                                                       /* 0.7.42: still allowed to melee */
            void *tags = melee_tags();
            unit_t *fs = unit_of(p->unit, 1);
            { char gn[72]; if (gun_for_back(p->unit, gn, sizeof gn)) memcpy(fs->gun, gn, sizeof fs->gun); }   /* 0.7.26; 0.1.50: or the last gun seen */
            g_rc_force = fs->fr_ms && (uint32_t)(now - fs->fr_ms) < 2000;   /* 0.7.24: fight range - heavy weapons give way too (Alex) */
            if (tags && g_takeitem) reload_cancel(p->unit);          /* 0.7.1 */
            g_rc_force = 0;
            void *o = tags && g_takeitem ? g_takeitem(tags) : NULL;
            uint32_t params[2] = { 1, *g_ordstamp };
            void *ok = o ? g_addorder(p->unit, o, params) : NULL;
            unit_t *s = unit_of(p->unit, 1);
            if (ok) { st_ad_draw++; s->ad_draw_ms = now; s->auto_drawn = s->gun[0] || !cfg_zerg_tag[0][0] || vec_has(p->unit + cfg_enttags, cfg_zerg_tag, 1) != 1; }   /* 0.1.52: a [Zerg] man without a gun has nothing to go back to: he keeps his long charge */
            done = 1;
            if (cfg_log && g_adlines < 40) { g_adlines++; char qi[160]; logf_("auto-draw: [%u ms] unit %p take-item order %s (auto draws %u, holds %u) | unit now has %s | gun to go back to: \"%s\" (from memory so far: %u)", now, (void *)p->unit, ok ? "added" : "REFUSED / no item tags", st_ad_draw, st_ad_hold, queue_info(p->unit, qi, sizeof qi), s->gun, st_gun_mem); }
        }
        (void)done;
        ref_free(p->uref);
        p->used = 0;
    }
}

/* every enemy the scan looks at (before the ammo decision): infantry sightings for the vehicle rule, and the auto-draw */
static void scan_note(const uint8_t *ctx)
{
    uint8_t *ent = *(uint8_t *const *)(ctx + 8);
    const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
    if (g_clock) log_epoch(*g_clock);                                            /* 0.7.13 */
    if (!ent || !ti || !(ent[0x30] & 0x04) || is_linked(ent)) return;
    if (in_manual(ent)) return;                                                 /* 0.7.11: no auto-draw under direct control */
    const uint8_t *tgt = *(const uint8_t *const *)(ti + 0x18);
    int fa = is_fauna(tgt);                                                     /* 0.1.32 */
    if (!tgt || tgt == ent || (!(tgt[0x30] & 0x04) && !fa)) return;            /* enemy infantry only (0.1.32: and fauna) */
    if (tgt[0xDA8] == ent[0xDA8]) return;
    if (fa && is_friend(ent, tgt, "fauna scan")) return;
    if (!fa && linked_raw(tgt)) return;                                         /* 0.7.3: a gun's / vehicle's crew is not "infantry seen" (it kept stance units off cannons) */
    const float ad = fa ? cfg_ad_dist + cfg_fm_extra : cfg_ad_dist;
    if (is_down(tgt)) return;
    if (!may_melee(ent)) return;                                                /* 0.7.42: never probed, held or drawn for (infantry seen only feeds the stance vehicle rule) */
    float dx = *(const float *)(ent + 0x74) - *(const float *)(ti + 0x28);
    float dy = *(const float *)(ent + 0x78) - *(const float *)(ti + 0x2C);
    float dz = *(const float *)(ent + 0x7C) - *(const float *)(ti + 0x30);
    float d2 = dx * dx + dy * dy + dz * dz;
    uint32_t now = *g_clock;
    if (!fa && gave_up(ent, now)) return;                                       /* 0.1.53 */
    int in_inf = cfg_veh_on && !fa && d2 <= cfg_inf_range * cfg_inf_range;
    int in_ad = cfg_ad_on && d2 <= ad * ad && has_melee(ent);   /* 0.7.18: long memory */
    if (in_ad && on_his_way(ent)) in_ad = 0;   /* 0.1.57: a player's man on his way: the draw cancels every order he has */
    if ((in_ad || (cfg_ad_on && !fa && d2 <= ad * ad && !has_melee(ent))) && !can_reach(ent, tgt)) return;   /* 0.1.57 */
    if (in_ad && (ad_player_skip(ent) || (player_owned(ent) && tag_stance(ent)))) in_ad = 0;   /* 0.1.54: in the stance the draw is the toggle's, as with PlayerUnits=0 */
    /* gem_melee 0.1.41-g7: an enemy fauna in range counts as "an enemy in fight range" for the gun-back rule. The order poll
     * (order_poll: enemy_within, nearest hostile) lists humans only, so with a fauna in front of him a unit that had drawn its
     * melee weapon was told "nobody in fight range" in the same tick it got its attack order on the fauna, took the gun back,
     * drew again... (Dec 19 2026 editor log: 6 re-draws in 7 s, front order changed 5 times in 2.4 s). ranged_back() holds off
     * while fr_ms is younger than [AutoDraw] HoldMs; this scan runs at every weapon pick against the fauna and keeps it fresh.
     * Range as the draw (Distance + [FaunaMelee] DrawExtra), times LeaveFactor once the blade is in hand, as for infantry. */
    if (fa && cfg_ad_on && has_melee(ent)) {
        unit_t *fs = unit_of(ent, 0);
        float fr = ad * ((cfg_leave > 1.0f && fs && fs->gun[0] && vec_has(ent + cfg_enttags, g_ctagl, 1) == 1) ? cfg_leave : 1.0f);
        if (d2 <= fr * fr && can_reach(ent, tgt)) { fs = unit_of(ent, 1); if (fs) { fs->fr_ms = now; st_fauna_fr++; } }
    }
    if (cfg_log && cfg_ad_on && d2 <= ad * ad) {                               /* 0.7.15: enemy infantry in auto-draw range - log each state change */
        const uint8_t *br = *(const uint8_t *const *)(ent + 0xDC8);
        int st = (has_melee(ent) ? 1 : 0) | (vec_has(ent + cfg_enttags, g_ctagl, 1) == 1 ? 2 : 0) | (in_ad ? 4 : 0)
               | (br && (br[0x398] & 3) == 1 ? 8 : 0) | (tag_stance(ent) ? 16 : 0);
        unit_t *ds = unit_of(ent, 1);
        if (ds->ad_diag != st + 1 && g_addiag < 120) {
            ds->ad_diag = st + 1; g_addiag++;
            logf_("adiag: [%u ms] unit %p enemy %p at %.0f (draw range %.0f): melee offered recently %d, melee in hand %d, player unit %d, stance %d -> %s",
                  now, (void *)ent, (const void *)tgt, sqrtf(d2), ad, st & 1, (st >> 1) & 1, (st >> 3) & 1, (st >> 4) & 1,
                  !(st & 1) ? "NO DRAW (engine never offered this unit's melee ammo in the last 20 s)"
                  : (st & 2) ? "nothing to do (in hand)" : (st & 4) ? "draw" : "NO DRAW (PlayerUnits=0, hold fire or stance)");
        }
    }
    if (cfg_ad_on && cfg_probe_on && (cfg_probe_any || d2 <= ad * ad) && !has_melee(ent) && !tag_stance(ent)
        && vec_has(ent + cfg_enttags, g_ctagl, 1) != 1) {                       /* 0.7.16: enemy close (0.7.18: any enemy), melee unknown -> probe */
        if (!ad_player_skip(ent) && !on_his_way(ent)) {
            unit_t *ps = unit_of(ent, 1);
            if (ps->probe_ms) {
                uint32_t age = now - ps->probe_ms;
                if (age >= cfg_probe_ms && ps->probe_rej) {                       /* only guns offered during the probe */
                    ps->probe_ms = 0; st_probe_fail++;
                    ps->nomelee_until = now + cfg_nomelee_ms; if (!ps->nomelee_until) ps->nomelee_until = 1;
                    if (cfg_log && g_plines < 60) { g_plines++; logf_("probe: [%u ms] unit %p no melee weapon (%d guns refused, none offered): guns kept for %u ms (found %u, none %u)", now, (void *)ent, ps->probe_rej, cfg_nomelee_ms, st_probe_ok, st_probe_fail); }
                } else if (age >= cfg_probe_ms * 4) ps->probe_ms = 0;            /* no weapon pick seen at all: drop it quietly */
            } else if (!(ps->nomelee_until && (int32_t)(ps->nomelee_until - now) > 0)
                       && !(ps->probe_last && (uint32_t)(now - ps->probe_last) < cfg_probe_cd)) {
                ps->probe_ms = now ? now : 1; ps->probe_last = ps->probe_ms; ps->probe_rej = 0; st_probe++;
                if (cfg_log && g_plines < 60) { g_plines++; logf_("probe: [%u ms] unit %p enemy %p at %.0f, no melee seen: guns refused for one pick (probes %u)", now, (void *)ent, (const void *)tgt, sqrtf(d2), st_probe); }
            }
        }
    }
    if (!in_inf && !in_ad) return;
    unit_t *s = unit_of(ent, 1);
    if (in_inf) s->inf_ms = now;
    if (!in_ad) return;
    if (!s->ad_until || (int32_t)(s->ad_until - now) <= 0) st_ad_hold++;
    s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;
    dpend_push(ent, s, now);
}

/* 0.7.3: while the unit is pressed against this vehicle, the engine's range test gets a target point at reach x 0.8 in front of
 * the unit (the hull is where it stands); the ti point is restored right after the match. 1 = shifted, saved[] holds the original. */
static int adj_shift(uint8_t *ctx, float *saved)
{
    if (!cfg_veh_on || !cfg_adj_ms || !g_range || !g_clock) return 0;
    uint8_t *ent = *(uint8_t **)(ctx + 8), *ti = *(uint8_t **)(ctx + 0x10); const uint8_t *ammo = *(const uint8_t *const *)ctx;
    if (!ent || !ti || !ammo) return 0;
    const uint8_t *tgt = *(const uint8_t *const *)(ti + 0x18);
    if (!is_vehicle(tgt)) return 0;
    float *pt = (float *)(ti + 0x28);
    float dx = pt[0] - *(float *)(ent + 0x74), dy = pt[1] - *(float *)(ent + 0x78), dz = pt[2] - *(float *)(ent + 0x7C);
    float dist = sqrtf(dx * dx + dy * dy + dz * dz), want = ADJ_AHEAD;
    (void)ammo;
    last_t *l = last_of(ent, 0);
    int marked = l && l->adj_tgt == tgt && ((int32_t)(l->adj_until - *g_clock) > 0
                                            || (dist < cfg_adj_extra * 2.0f && order_target(ent, 1) == tgt));   /* 0.7.6: armed for the whole attack */
    if (!marked && n_contacttag && dist < cfg_adj_extra && vec_has(ent + cfg_enttags, cfg_contacttag, n_contacttag) == 1
        && (order_target(ent, 1) == tgt || dist < cfg_adj_extra * 0.5f)) {
        /* 0.7.4: the script saw this unit touch a vehicle's ram volume (tag): hull contact at once, no stall sample needed */
        l = last_of(ent, 1);
        if (l->adj_tgt != tgt) { st_adj++; if (cfg_log && g_adjlines < 40) { g_adjlines++; logf_("vehicles: [%u ms] unit %p touches %p at %.0f from its centre (%s tag): range measured from the hull", *g_clock, (void *)ent, (void *)tgt, dist, cfg_contacttag[0]); } }
        l->adj_tgt = tgt; l->adj_until = *g_clock + cfg_adj_ms; if (!l->adj_until) l->adj_until = 1;
        marked = 1;
    }
    if (!marked) return 0;
    if (dist <= want || dist < 1.0f) return 0;
    saved[0] = pt[0]; saved[1] = pt[1]; saved[2] = pt[2];
    float k = want / dist;
    pt[0] = *(float *)(ent + 0x74) + dx * k; pt[1] = *(float *)(ent + 0x78) + dy * k; pt[2] = *(float *)(ent + 0x7C) + dz * k;
    st_adj_shift++;
    return 1;
}

/* gem_melee 0.1.10 (Alex: dreadnoughts walked up to a Baneblade and did not swing; ogryns hit a dreadnought only once it clipped
 * into them): a vehicle-brain unit (walker, fauna) has no hull-contact rule, and the engine's range test runs unit -> target
 * point = the target's centre, which a wide hull keeps out of a melee weapon's range. For its melee ammo (MeleeAmmoTags) against a
 * vehicle the target point of this one match is the nearest volume centre of the target (core_hull_point, the pen module's volume
 * frames), restored right after the match. 1 = shifted, saved[] holds the original. Humans keep adj_shift. */
static uint32_t st_vshift;
static int veh_shift(uint8_t *ctx, float *saved)
{
    if (!core_hull_point) return 0;
    const uint8_t *ammo = *(const uint8_t *const *)ctx; uint8_t *ent = *(uint8_t **)(ctx + 8), *ti = *(uint8_t **)(ctx + 0x10);
    if (!ammo || !ent || !ti || (ent[0x30] & 0x04) || !(ent[0x30] & 0x02)) return 0;
    const uint8_t *tgt = *(const uint8_t *const *)(ti + 0x18);
    if (!is_vehicle(tgt) || tgt == ent) return 0;
    if (vec_has(ammo + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags) != 1) return 0;
    float *pt = (float *)(ti + 0x28), np[3], *up = (float *)(ent + 0x74);
    /* gem_melee 0.1.34-g1 ([meleechase] aimer_reach, Gustavo: "the distance of the aimer range of the weapon towards the nearest
     * volume of its target"): the same measure as chase's reach hooks - from the unit's melee aimer (core_melee_origin) to the
     * outline of the target's nearest volume (core_hull_near: also sphere / cylinder volumes, which had no hull here). The match
     * measures from the unit's own origin, so the point goes that distance from the origin, towards the nearest point, at the
     * origin's height: the match then sees the distance the aimer has. */
    int g1 = core_hull_near && core_melee_origin;
    float h;
    if (g1) { float o[3]; core_melee_origin(ent, o); h = core_hull_near(o, ent, tgt, np); }
    else h = core_hull_point(ent, tgt, np);
    float dx = pt[0] - up[0], dy = pt[1] - up[1];
    if (h < 0.0f || !(h < sqrtf(dx * dx + dy * dy) - 1.0f)) return 0;           /* the centre is the nearest point already */
    if (g1) {
        float nx = np[0] - up[0], ny = np[1] - up[1], nl = sqrtf(nx * nx + ny * ny);
        if (!(nl > 1e-3f)) { nx = dx; ny = dy; nl = sqrtf(dx * dx + dy * dy); }   /* the nearest point is at the unit's own origin: towards the target's */
        if (nl > 1e-3f) { np[0] = up[0] + nx * (h / nl); np[1] = up[1] + ny * (h / nl); np[2] = up[2]; }
    }
    saved[0] = pt[0]; saved[1] = pt[1]; saved[2] = pt[2];
    pt[0] = np[0]; pt[1] = np[1]; pt[2] = np[2];
    st_vshift++;
    return 1;
}

/* 0.7.17 weapon picks from ORDERS (Alex's Nov 9 snapshot: under his right-click attack order the Sternguard punched with the
 * bolter within 5 m; the dll had logged nothing for him after 82 s because the auto-draw / probe / fight order only ran from the
 * engine's enemy scan, which a unit with an explicit order does not run). Calls from anywhere but the scan are checked here. */
static int cfg_order_on = 1;         /* [AutoDraw] OrderPicks */
static int g_olines, g_rawlines;
static uint8_t *g_exe_lo;            /* exe base, for the caller RVA in the log (set at install) */

/* Whether a weapon pick made for an ORDER (not the AI scan) against enemy infantry inside fight range goes melee (probe /
 * auto-draw hold / eFight) instead of keeping the engine's own choice (the gun).
 *   ent            the unit;   tgt  the enemy;   d  distance in world units (20 = 1 m), already <= [AutoDraw] Distance
 *   player_ordered 1 = the player's (or a script's) own attack order is on THIS enemy (not a dll order)
 *   stance         1 = the unit is in melee stance (toggle / AlwaysTag)
 *   heavy          1 = the gun in hand carries a [ReloadCancel] KeepTags tag (heavy bolter, flamer, lascannon, ...)
 * Alex (Nov 9 2026): "always pull out a melee weapon if possible when ordered to attack within fight range or when the AI is
 * using them" - every unit, ordered or not, heavy weapons too. "If possible" = the probe: no melee weapon -> the gun stays.
 * The inputs stay (logged on every order: line) in case a unit class needs an exception later. */
static int order_goes_melee(const uint8_t *ent, const uint8_t *tgt, float d, int player_ordered, int stance, int heavy)
{
    (void)ent; (void)tgt; (void)d; (void)player_ordered; (void)stance; (void)heavy;
    return 1;
}

static int holds_keep_weapon(uint8_t *u);   /* [ReloadCancel] KeepTags test on the weapon in hand (below) */
/* 1 = this order-path pick is against enemy infantry in fight range and the policy says melee; logs each new (unit, enemy) */
static int order_pick(const uint8_t *ctx, const uint8_t *ret)
{
    if (!cfg_order_on || !cfg_ad_on || !g_clock) return 0;
    uint8_t *ent = *(uint8_t *const *)(ctx + 8);
    const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
    if (!ent || !ti || !(ent[0x30] & 0x04) || is_linked(ent) || in_manual(ent)) return 0;
    if (ad_player_skip(ent) && !tag_stance(ent)) return 0;                      /* 0.7.36 */
    const uint8_t *tgt = *(const uint8_t *const *)(ti + 0x18);
    int ofa = is_fauna(tgt);                                                    /* 0.1.32 */
    if (!tgt || tgt == ent || (!(tgt[0x30] & 0x04) && !ofa) || tgt[0xDA8] == ent[0xDA8] || (!ofa && linked_raw(tgt))) return 0;
    float dx = *(const float *)(ent + 0x74) - *(const float *)(ti + 0x28);
    float dy = *(const float *)(ent + 0x78) - *(const float *)(ti + 0x2C);
    float dz = *(const float *)(ent + 0x7C) - *(const float *)(ti + 0x30);
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (d > (ofa ? cfg_ad_dist + cfg_fm_extra : cfg_ad_dist)) return 0;
    if (!may_melee(ent)) return 0;                                              /* 0.7.42: no probe / hold / fight order from an order's pick */
    if (vec_has(ent + cfg_enttags, g_ctagl, 1) != 1 && !can_reach(ent, tgt)) return 0;   /* 0.1.57 */
    int po = explicit_target(ent) == tgt, st = tag_stance(ent), hv = holds_keep_weapon(ent);
    int go = order_goes_melee(ent, tgt, d, po, st, hv);
    last_t *l = last_of(ent, 1);
    if (cfg_log && g_olines < 60 && (l->otgt != tgt || l->ogo != go + 1)) {
        g_olines++;
        const uint8_t *ammo = *(const uint8_t *const *)ctx; char nm[200]; vec_str(ammo + cfg_namtags + TAGS_VEC, nm, sizeof nm);
        logf_("order: [%u ms] unit %p weapon pick outside the scan (caller exe+0x%llX) vs enemy %p at %.0f, \"%s\", player order %d stance %d heavy %d -> %s",
              *g_clock, (void *)ent, (unsigned long long)(g_exe_lo && ret > g_exe_lo ? ret - g_exe_lo : 0), (const void *)tgt, d, nm, po, st, hv,
              go ? "melee (probe / hold / fight order)" : "engine's choice");
    }
    l->otgt = tgt; l->ogo = go + 1;
    return go;
}

/* 0.7.18 order poll. Alex's 0.7.17 test: a right-click attack order inside fight range still punched with the bolter, and the
 * dll logged no weapon pick at all for the unit (no `order:` line, snapshot: one unit ever tracked). Under an explicit attack
 * order the engine does not re-pick the weapon through MatchAmmo once it has one, so nothing the dll hooks runs for that unit.
 * So the dll looks at the units itself: every human that ran an enemy scan is remembered (weak refs, KnownUnits slots, least
 * recently seen replaced), and every PollMs, from some other unit's scan, each one whose front order is an explicit attack
 * (eAttack / eAttackBasic, not the dll's own) on enemy infantry inside [AutoDraw] Distance is handled like a scan pick in
 * fight range: melee in hand -> the fight order (eFight); known to carry melee -> drawn (take-item, then the scan path gives
 * the fight order); melee unknown / none -> left alone (the engine's choice; the probe answers that from the unit's scans). */
/* 0.7.20: class name of an engine object's vtable through its MSVC RTTI (vt[-1] = CompleteObjectLocator: +0x0C type descriptor
 * RVA, +0x14 its own RVA; name at type descriptor +0x10, e.g. ".?AUeAttack@Order@@"), every read checked; cached per vtable */
#define NVTNAME 64
static void **g_vtn_vt[NVTNAME]; static const char *g_vtn_nm[NVTNAME]; static int g_vtn_n;
static const char *vt_name(void **vt)
{
    if (!vt) return NULL;
    for (int i = 0; i < g_vtn_n; i++) if (g_vtn_vt[i] == vt) return g_vtn_nm[i];
    const char *nm = NULL;
    if (readable(vt - 1, 8)) {
        const uint8_t *col = (const uint8_t *)vt[-1];
        if (col && readable(col, 0x18) && *(const uint32_t *)col == 1) {
            const uint8_t *base = col - *(const uint32_t *)(col + 0x14);
            const char *n = (const char *)(base + *(const uint32_t *)(col + 0x0C) + 0x10);
            if (readable(n, 64) && n[0] == '.' && n[1] == '?') nm = n;
        }
    }
    if (g_vtn_n < NVTNAME) { g_vtn_vt[g_vtn_n] = vt; g_vtn_nm[g_vtn_n] = nm; g_vtn_n++; }
    return nm;
}

static uint32_t g_poll_last;
#define NKNOWN 256
typedef struct { __attribute__((aligned(16))) uint8_t ref[REFSZ]; uint8_t *unit; uint32_t ms; int used; } known_t;
static known_t g_known[NKNOWN];
static int cfg_poll_on = 1;                /* [AutoDraw] OrderPoll */
static uint32_t cfg_poll_ms = 250;         /* [AutoDraw] PollMs */
static uint32_t cfg_blind_ms = 8000;       /* 0.7.19 [AutoDraw] BlindCheckMs: a draw tried without knowing is judged after this */
static uint32_t st_poll_fight, st_poll_draw, st_poll_unknown, st_poll_player, st_poll_nomm;   /* 0.7.42: st_poll_nomm */
static uint32_t st_poll_dead, st_poll_down;      /* gem_melee 0.1.41-g6: dead units taken off the list, units in the other no-order state left alone for a round */
static int g_polllines, g_ovtlines, g_deadlines, g_downlines;
/* 0.7.35: known_note() runs twice per weapon pick (the scanning unit and its target) and searched all NKNOWN slots each time
 * (288 bytes apart: ~70 KB walked twice a call; Alex's Nov 10 Beta 3 match: 2.6 million picks, 22 us of dll time each against
 * 0.6 us for the engine's own MatchAmmo). A direct-mapped table of "noted at" times in front of it: a unit noted less than
 * KCACHE_MS ago is not looked up again (its slot's time is at most that stale, which the least-recently-seen eviction does not
 * notice). A unit dropped from the table inside that window is simply noted again after it. */
#define NKCACHE 1024
#define KCACHE_MS 200
static struct { const uint8_t *unit; uint32_t ms; } g_kcache[NKCACHE];
static int cfg_kcache = 1;                 /* [MeleeStance] FastPass */
static void known_note(uint8_t *ent, uint32_t now)
{
    if (cfg_kcache) {
        uint32_t ch = (uint32_t)(((uintptr_t)ent >> 4) * 2654435761u) % NKCACHE;
        if (g_kcache[ch].unit == ent && (uint32_t)(now - g_kcache[ch].ms) < KCACHE_MS) return;
        g_kcache[ch].unit = ent; g_kcache[ch].ms = now;
    }
    known_t *free_ = NULL, *old = NULL;
    for (int i = 0; i < NKNOWN; i++) {
        known_t *k = &g_known[i];
        if (k->used && k->unit == ent) { k->ms = now; return; }
        if (!k->used) { if (!free_) free_ = k; }
        else if (!old || (int32_t)(k->ms - old->ms) < 0) old = k;
    }
    known_t *k = free_ ? free_ : old;
    if (!k) return;
    if (k->used) ref_free(k->ref);
    ref_make(k->ref, ent); k->unit = ent; k->ms = now; k->used = 1;
}
/* 0.1.50: he has the close switch's order (within KeepMs). 0.1.51: over when that enemy is gone, dead or down, so the next one gets his
 * order at once. 0.1.52: that enemy is read only while the poll list's weak ref still names him: a deleted man keeps his id and
 * reads as alive until his memory is used again. */
static int cs_has(const uint8_t *u, uint32_t now)
{
    unit_t *s = cfg_cs_on ? unit_of(u, 0) : NULL;
    if (!s || !s->cs_ms || (uint32_t)(now - s->cs_ms) >= cfg_cs_keep) return 0;
    const uint8_t *t = NULL;
    for (int i = 0; i < NKNOWN; i++)
        if (g_known[i].used && g_known[i].unit == s->cs_tgt) { if (ref_ent(g_known[i].ref) == (const void *)s->cs_tgt) t = s->cs_tgt; break; }
    if (t && readable(t, 0xDB0) && *(const uint32_t *)(t + 0xC0) == s->cs_id && !((t[0x30] & 0x02) && (vs_state(t) & VS_DEAD))
        && !is_down(t)) return 1;
    s->cs_ms = 0; s->cs_tgt = NULL;
    return 0;
}
/* 0.7.22 wanted fights: the poll drew a melee weapon for a unit ordered onto an enemy in fight range; as soon as the weapon is
 * in hand the unit gets the fight order on that enemy, whatever became of the attack order meanwhile (the take-item order may
 * replace it). Weak refs; dropped after WANT_MS or when the unit / enemy is gone. */
#define NWANT 256                         /* 0.1.57: was 32: the 33rd man ordered onto a far enemy lost his order */
#define WANT_MS 12000
typedef struct { __attribute__((aligned(16))) uint8_t uref[REFSZ]; __attribute__((aligned(16))) uint8_t tref[REFSZ];
                 uint8_t *unit, *tgt; uint32_t ms; int used, esc, kind; } want_t;   /* kind 1 (0.7.26): attack order once the melee weapon is away */
static want_t g_want[NWANT];
static uint32_t st_want_fight, st_want_esc;
/* 0.7.24: which owner players have been seen hostile to each other (an enemy scan's target, an attack order's target): the
 * fight-range search only pairs units of such owners (a different owner alone may be an ally) */
static uint8_t g_hostile[256][32];
static void hostile_set(uint8_t a, uint8_t b) { if (a != b) { g_hostile[a][b >> 3] |= (uint8_t)(1 << (b & 7)); g_hostile[b][a >> 3] |= (uint8_t)(1 << (a & 7)); } }
static int hostile_is(uint8_t a, uint8_t b) { return a != b && (g_hostile[a][b >> 3] >> (b & 7)) & 1; }
static int cfg_prox_on = 1;                /* [AutoDraw] Proximity */
static float cfg_leave = 1.5f;             /* 0.7.27 [AutoDraw] LeaveFactor: a unit the dll put into melee stays in it until the enemy is beyond
                                            * Distance x this (Alex's 0.7.26 log: target at 116 -> gun, 3 s later at 96 -> knife again) */
static uint32_t cfg_esc_ms = 1500;         /* [AutoDraw] EscalateMs: knife still not in hand this long after the draw -> the fight order anyway */
/* g_pend_ff (declared above pend_push): the next pend_push gives the fight order even without the melee weapon in hand */
static const char *queue_info(const uint8_t *u, char *buf, size_t cap)
{
    const uint8_t *b = *(const uint8_t *const *)(u + 0xDC8);
    const uint8_t *o = (const uint8_t *)front_order(u);
    const char *nm = o ? vt_name(*(void **const *)o) : NULL;
    int cnt = b && (*(const uint32_t *)(b + 0x39C) & 0x1000) ? *(const int32_t *)(b + 0x88) : (o ? 1 : 0);
    snprintf(buf, cap, "%d order(s), front %s%s", cnt, o ? (nm ? nm : "?") : "none", holds_keep_weapon((uint8_t *)u) ? ", heavy weapon in hand" : "");
    return buf;
}
static void want_drop(const uint8_t *u)
{
    for (int i = 0; i < NWANT; i++)
        if (g_want[i].used && g_want[i].unit == u) { ref_free(g_want[i].uref); ref_free(g_want[i].tref); g_want[i].used = 0; }
}
static int want_add_k(uint8_t *u, uint8_t *tgt, uint32_t now, int kind)      /* 0 = no room */
{
    want_t *free_ = NULL;
    for (int i = 0; i < NWANT; i++) {
        want_t *w = &g_want[i];
        if (w->used && w->unit == u) {
            if (w->tgt != tgt) { ref_free(w->tref); ref_make(w->tref, tgt); w->tgt = tgt; }
            if (w->kind != kind) { w->kind = kind; w->esc = 0; }
            w->ms = now; return 1;
        }
        if (!w->used && !free_) free_ = w;
    }
    if (!free_) return 0;
    ref_make(free_->uref, u); ref_make(free_->tref, tgt);
    free_->unit = u; free_->tgt = tgt; free_->ms = now; free_->used = 1; free_->esc = 0; free_->kind = kind;
    return 1;
}
static void want_add(uint8_t *u, uint8_t *tgt, uint32_t now) { want_add_k(u, tgt, now, 0); }
static uint32_t st_gun_try, st_gun_draw, st_atk_back, st_gun_kept;
/* 0.1.53: a man with a gun to go back to who tried MaxSteps ways and never swung (a wall, another floor, a trench edge) uses the gun for
 * NOREACH_MS, on everyone: no draw, no guns held off, no charge. 0.1.51 / 0.1.52 kept a list of enemies instead: with two or more of them
 * side by side he went from one to the next and never got the gun. Not in the melee stance, not for the player's own target. */
static int g_gb;                             /* 0.1.52: a unit's gb_ms is set */
#define NOREACH_MS 15000
#define SERIES_MS 10000                      /* tries further apart than this are not one series */
static uint32_t st_noreach;
static int gave_up(const uint8_t *u, uint32_t now)
{
    const unit_t *s = unit_of(u, 0);
    return s && s->nr_until && (int32_t)(s->nr_until - now) > 0 && !tag_stance(u);
}
static void give_up(unit_t *s, uint32_t now)
{
    if (s->nr_until && (int32_t)(now - s->nr_until) > 60000) s->nr_n = 0;       /* long ago */
    s->nr_until = now + NOREACH_MS * (s->nr_n ? 4u : 1u); if (!s->nr_until) s->nr_until = 1;   /* 0.1.57: the second time in a row 60 s (tank traps, wire: knife, gun, knife ...) */
    if (s->nr_n < 9) s->nr_n++;
    if (!s->gun[0]) memcpy(s->gun, s->last_gun, sizeof s->gun);                 /* the engine drew the blade itself: the last gun seen in his hand */
    s->ad_until = 0; s->gb_ms = now ? now : 1; g_gb = 1; st_noreach++;
}
/* gem_melee 0.1.26: a known hostile human (not linked, not downed, not ignored) within rng of u; live / self as in order_poll */
static int enemy_within(uint8_t *u, int self, uint8_t *const *live, float rng)
{
    if (gave_up(u, *g_clock)) return 0;                           /* 0.1.53 */
    for (int j = 0; j < NKNOWN; j++) {
        uint8_t *v = live[j];
        if (!v || j == self || !hostile_is(u[0xDA8], v[0xDA8]) || !(v[0x30] & 0x04) || linked_raw(v)) continue;
        if (dist3(u, v) > rng) continue;
        if (is_friend(u, v, "blade kept")) continue;              /* gem_melee 0.1.30 */
        if (is_down(v)) continue;
        if (ignored_target(v)) continue;
        if (!can_reach(u, v)) continue;                           /* 0.1.57 */
        return 1;
    }
    return 0;
}
static int g_rblines;
static int ranged_back(uint8_t *u, uint32_t now, uint8_t *atk_tgt);
static void gunback_flush(const uint8_t *scanning);
static void want_poll(const uint8_t *scanning, uint32_t now)
{
    for (int i = 0; i < NWANT; i++) {
        want_t *w = &g_want[i];
        if (!w->used) continue;
        uint8_t *u = (uint8_t *)ref_ent(w->uref), *t = (uint8_t *)ref_ent(w->tref);
        if (u != w->unit || t != w->tgt || (uint32_t)(now - w->ms) > WANT_MS) { ref_free(w->uref); ref_free(w->tref); w->used = 0; continue; }
        if ((vs_state(u) & VS_DEAD) || ((t[0x30] & 0x02) && (vs_state(t) & VS_DEAD))) { ref_free(w->uref); ref_free(w->tref); w->used = 0; continue; }   /* gem_melee 0.1.41-g6: one of them died */
        if (u == scanning || is_linked(u) || in_manual(u)) continue;
        if (is_down(t)) { ref_free(w->uref); ref_free(w->tref); w->used = 0; continue; }
        if (w->kind == 1) {                                                     /* 0.7.26: the attack order the dll took away comes back */
            if (on_his_way(u)) { ref_free(w->uref); ref_free(w->tref); w->used = 0; continue; }   /* 0.1.57: not behind a newer move order */
            if (vec_has(u + cfg_enttags, g_ctagl, 1) == 1 && (uint32_t)(now - w->ms) < 4000) continue;   /* melee weapon still in hand */
            uint32_t params[2] = { 1, *g_ordstamp };
            void *o = g_mkatk ? g_mkatk(w->tref, 0) : NULL, *ok = o ? g_addorder(u, o, params) : NULL;
            st_atk_back++;
            if (cfg_log && g_rblines < 60) { g_rblines++; logf_("ranged: [%u ms] unit %p attack order on enemy %p at %.0f given back %s (%u)", now, (void *)u, (void *)t, dist3(u, t), ok ? "" : "- REFUSED", st_atk_back); }
            ref_free(w->uref); ref_free(w->tref); w->used = 0; continue;
        }
        if (!may_melee(u)) { ref_free(w->uref); ref_free(w->tref); w->used = 0; continue; }   /* 0.7.42: no hold, no fight order */
        if (is_friend(u, t, "draw then fight")) { ref_free(w->uref); ref_free(w->tref); w->used = 0; continue; }   /* gem_melee 0.1.30 */
        unit_t *s = unit_of(u, 1);
        if (on_his_way(u)) {                                                    /* 0.1.57: sent away in mid-draw (12 s with neither gun nor blade) */
            if (vec_has(u + cfg_enttags, g_ctagl, 1) != 1) s->ad_until = 0;
            ref_free(w->uref); ref_free(w->tref); w->used = 0; continue;
        }
        if (vec_has(u + cfg_enttags, g_ctagl, 1) != 1 && !tag_stance(u)) {      /* 0.1.57: ordered onto another enemy in mid-draw, or this one is out of reach by now: the gun */
            const uint8_t *ot = player_owned(u) ? explicit_target(u) : NULL;
            if ((ot && ot != t) || ((uint32_t)(now - s->fr_ms) >= cfg_ad_hold && !can_reach(u, t))) {
                s->ad_until = 0; ref_free(w->uref); ref_free(w->tref); w->used = 0; continue;
            }
        }
        s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;     /* guns stay refused while the draw runs */
        if (vec_has(u + cfg_enttags, g_ctagl, 1) != 1) {                        /* not in hand yet */
            /* 0.7.24: 0.7.23 log - take-item "added" under an eAttack order, nothing in hand 2.6 s later, eAttack still in
             * front. If the draw has not shown after EscalateMs, give the fight order anyway (it replaces the gun attack) and
             * log what the unit's order queue looks like, so the next log says what the take-item order was waiting behind. */
            if (!w->esc && cfg_esc_ms && (uint32_t)(now - w->ms) >= cfg_esc_ms && dist3(u, t) <= cfg_ad_dist * 2.0f) {
                char qi[160]; w->esc = 1; st_want_esc++;
                g_pend_ff = 1; pend_push(u, t, dist3(u, t), 0, 0, now); g_pend_ff = 0;
                if (cfg_log && g_polllines < 80) { g_polllines++; logf_("poll: [%u ms] unit %p melee weapon still not in hand %u ms after the draw (%s): fight order on %p anyway (escalations %u)", now, (void *)u, now - w->ms, queue_info(u, qi, sizeof qi), (void *)t, st_want_esc); }
            }
            continue;
        }
        const uint8_t *xt = explicit_target(u);
        float d = dist3(u, t);
        if (!fight_running(u, t) && (!xt || xt == t) && d <= cfg_ad_dist * 3.0f && (tag_stance(u) || can_reach(u, t))) {
            pend_push(u, t, d, 0, 0, now); st_want_fight++; st_fight_q++;
            if (cfg_log && g_polllines < 80) { g_polllines++; logf_("poll: [%u ms] unit %p melee weapon in hand: fight order on enemy %p at %.0f queued (wanted fights %u)", now, (void *)u, (void *)t, d, st_want_fight); }
        }
        if (s->blind_ms) { s->blind_ms = 0; melee_known(u); }
        ref_free(w->uref); ref_free(w->tref); w->used = 0;
    }
}
int stance_order_poll_state(void) { return !cfg_poll_on ? 0 : !cfg_ad_on ? -1 : (!g_vt_attack && !g_vt_attackb) ? -2 : 1; }   /* gem_melee S21: order_poll's own early return (read-only, link's R4 attach line) */
/* 0.1.49 [Stare]: u holds its melee weapon, tgt is the enemy it fights or should fight, o its front order. It has stood within 10 units
 * for StareMs with no swing: it is sent to a point StepUnits from the enemy, further round him each time (even / odd unit ids go
 * opposite ways, so a squad spreads), and the fight order follows when it gets there. After MaxSteps: the next enemy near, else a rest. */
static int stare_check(uint8_t *u, int self, uint8_t *const *live, uint8_t *tgt, const uint8_t *o, uint32_t now)
{
    if (!cfg_stare || !tgt || tgt == u || !(tgt[0x30] & 0x04) || vec_has(u + cfg_enttags, g_ctagl, 1) != 1) return 0;
    last_t *l = last_of(u, 1);
    const uint8_t *fo = fight_order_of(o);
    float d = dist3(u, tgt), ux = *(const float *)(u + 0x74), uy = *(const float *)(u + 0x78);
    int fresh = !l->sg_poll || (uint32_t)(now - l->sg_poll) > cfg_poll_ms * 3 + 200;          /* not looked at for a while (other orders, out of range) */
    l->sg_poll = now ? now : 1;
    if (rising(u, l, now)) { l->sg_ms = now ? now : 1; return 0; }                            /* 0.1.55: getting up, not staring */
    int busy = stare_busy(u, fo);
    if (busy) {
        if (l->sg_fix && (uint32_t)(now - l->sg_fix) < 4000) st_stare_ok++;
        l->sg_n = 0; l->sg_fix = 0;
        unit_t *bu = unit_of(u, 0); if (bu) bu->nr_n = 0;                                     /* 0.1.57 */
    }
    float mx = ux - l->sg_x, my = uy - l->sg_y;
    if (busy || fresh || !l->sg_ms || mx * mx + my * my > 100.0f || d > cfg_close * 1.1f) {
        l->sg_ms = now ? now : 1; l->sg_x = ux; l->sg_y = uy; return 0;
    }
    uint32_t still = now - l->sg_ms;
    if (still < cfg_stare_ms) return 0;
    if (l->sg_rest) { if ((uint32_t)(now - l->sg_rest) < cfg_stare_rest) return 0; l->sg_rest = 0; l->sg_n = 0; }
    float tx = *(const float *)(tgt + 0x74), ty = *(const float *)(tgt + 0x78);
    const uint8_t *xt = explicit_target(u);
    int pl = (l->pl && l->tgt == tgt) || (xt == tgt && player_owned(u));                      /* the player's own target: never swapped */
    const char *what; float xy[2]; uint8_t *to = tgt; int done;
    st_stare++;
    if (l->sg_n && l->sg_last != tgt) {                                                       /* 0.1.53: the enemy of the last try is dead, down or gone: a new count */
        int on = !l->sg_last;
        for (int j = 0; !on && j < NKNOWN; j++) on = live[j] && (const void *)live[j] == l->sg_last && !vs_state(live[j]) && !is_down(live[j]);
        if (!on) l->sg_n = 0;
    }
    if (l->sg_n && l->sg_fix && (uint32_t)(now - l->sg_fix) > SERIES_MS) l->sg_n = 0;
    l->sg_last = tgt;
    unit_t *us = unit_of(u, 0);
    if (l->sg_n < cfg_stare_max) {
        static const float turn[] = { 0.0f, 0.87f, -0.87f, 1.75f, -1.75f, 2.6f, -2.6f };      /* 0, 50, 100, 150 degrees */
        int k = l->sg_n + (d <= 60.0f ? 1 : 0); if (k > 6) k = 6;                             /* 60 = the picker's reach: closer than that, going straight in changes nothing */
        float a = (d > 1.0f ? atan2f(uy - ty, ux - tx) : 0.0f) + ((*(const uint32_t *)(u + 0xC0) & 1) ? -turn[k] : turn[k]);
        xy[0] = tx + cfg_stare_step * cosf(a); xy[1] = ty + cfg_stare_step * sinf(a);
        done = stare_push(u, tgt, d, xy, pl, now); if (done) st_stare_step++;
        what = k ? "steps round him" : "runs right up to him";
    } else if (!pl && us && (us->gun[0] || us->last_gun[0]) && !tag_stance(u)) {                                   /* 0.1.53: he has a gun: that, and no other enemy first */
        give_up(us, now); done = 1; st_stare_rest++; l->sg_rest = now ? now : 1; what = "no way found: back to his gun";
    } else {
        float bd = 160.0f; uint8_t *v2 = NULL;
        for (int j = 0; !pl && j < NKNOWN; j++) {
            uint8_t *v = live[j];
            if (!v || j == self || v == tgt || !hostile_is(u[0xDA8], v[0xDA8]) || !(v[0x30] & 0x04) || linked_raw(v)) continue;
            float vd = dist3(u, v);
            if (vd >= bd || is_friend(u, v, "stare other") || ignored_target(v) || is_down(v) || !can_reach(u, v)) continue;
            v2 = v; bd = vd;
        }
        if (v2) { to = v2; done = stare_push(u, v2, bd, NULL, 0, now); if (done) { st_stare_other++; l->sg_n = 0; } what = "takes another enemy"; }
        else { done = 1; st_stare_rest++; l->sg_rest = now ? now : 1; what = "no way found: left alone for RestMs"; }
    }
    if (cfg_log && g_starelines < 200) {
        static const char *const pw[] = { "none seen", "ray blocked by", "ray never cast / off the target", "no blow: angle", "no blow: reach", "no blow: tags", "a blow" };
        float dx = tx - ux, dy = ty - uy, off = atan2f(dy, dx) - atan2f(*(const float *)(u + 0x54), *(const float *)(u + 0x50));
        while (off > 3.14159f) off -= 6.28319f;
        while (off < -3.14159f) off += 6.28319f;
        const char *on = o ? vt_name(*(void **const *)o) : "none";
        char by[40]; by[0] = 0;
        if (l->pk_why == 1) snprintf(by, sizeof by, " %p%s", l->pk_by, l->pk_by && hostile_is(u[0xDA8], ((const uint8_t *)l->pk_by)[0xDA8]) ? "" : " (not an enemy)");
        g_starelines++;
        logf_("stare: [%u ms] %sunit %p stood %u ms at %.0f from enemy %p (%.0f up, %.0f deg off his heading) | front %s, fight state %d | last blow pick: %s%s, %u ms ago | %s%s %p (%d in a row; stares %u, swings after a recovery %u)",
              now, player_owned(u) ? "player " : "", (void *)u, still, d, (void *)tgt, *(const float *)(tgt + 0x7C) - *(const float *)(u + 0x7C), off * 57.2958f, on ? on : "?",
              fo ? (int)*(const uint32_t *)(fo + 0x38) : -1, pw[l->pk_why], by, l->pk_ms ? now - l->pk_ms : 0, what, done ? "" : " (not queued)", (void *)to, l->sg_n + 1, st_stare, st_stare_ok);
    }
    if (done && !l->sg_rest && to == tgt) l->sg_n++;
    l->sg_fix = now ? now : 1;
    l->sg_ms = now ? now : 1; l->sg_x = ux; l->sg_y = uy;
    return done && !l->sg_rest;
}
/* 0.1.49: the spot for try n. First straight in to the hull; from there (or when he already stands at it) the nearest place round the
 * vehicle, further round each time, where its CENTRE is inside the blade's range; none (a Knight, a Baneblade): round the hull. */
#define VEH_PART_Z 40.0f                    /* a part higher than this above his feet (a gun barrel) is not the hull he can stand at */
static int veh_spot_at(const uint8_t *u, const uint8_t *t, int n, float reach, float *xy, const char **what)
{
    static const float turn[] = { 0.0f, 0.87f, -0.87f, 1.75f, -1.75f, 2.6f, -2.6f };
    float ux = *(const float *)(u + 0x74), uy = *(const float *)(u + 0x78), uz = *(const float *)(u + 0x7C);
    float tx = *(const float *)(t + 0x74), ty = *(const float *)(t + 0x78), np[3] = { 0, 0, 0 };
    if (!(reach > 20.0f && reach < 400.0f)) reach = 66.0f;                    /* sword.pattern: 3.3 m */
    float wide = core_wide_reach ? core_wide_reach(t) : 0.0f;                 /* 0.1.49: a Knight: he cannot walk nearer than its circle */
    if (wide > 0.0f) {
        if (n > 6) n = 6;
        float du = sqrtf((ux - tx) * (ux - tx) + (uy - ty) * (uy - ty));
        if (n == 0 && du <= wide) return 0;                                   /* close enough on this side: another one */
        float a = atan2f(uy - ty, ux - tx) + ((*(const uint32_t *)(u + 0xC0) & 1) ? -turn[n] : turn[n]), r = wide * 0.95f;
        xy[0] = tx + r * cosf(a); xy[1] = ty + r * sinf(a); *what = n ? "steps round the walker" : "steps in to the walker"; return 1;
    }
    if (n == 0 && core_hull_near) {
        float from[3] = { ux, uy, uz }, h = core_hull_near(from, u, t, np);
        if (h > cfg_stare_clear + 10.0f && np[2] - uz <= VEH_PART_Z) {
            float k = cfg_stare_clear / h;
            xy[0] = np[0] + (ux - np[0]) * k; xy[1] = np[1] + (uy - np[1]) * k; *what = "steps in to the hull"; return 1;
        }
    }
    if (n > 6) n = 6;
    float b = atan2f(uy - ty, ux - tx) + ((*(const uint32_t *)(u + 0xC0) & 1) ? -turn[n] : turn[n]);
    for (int pass = 0; pass < 2; pass++) {
        float r = reach * (pass ? 0.95f : 0.85f);
        for (int i = 0; i < 13; i++) {
            float a = b + (float)((i & 1) ? (i + 1) / 2 : -(i / 2)) * 0.26f;
            float q[3] = { tx + r * cosf(a), ty + r * sinf(a), uz }, mx = q[0] - ux, my = q[1] - uy;
            if (mx * mx + my * my < 100.0f) continue;                        /* he stands there already */
            float h = core_hull_near ? core_hull_near(q, u, t, np) : -1.0f;
            if (h >= 0.0f && h < cfg_stare_clear * 0.7f) continue;           /* inside the hull */
            xy[0] = q[0]; xy[1] = q[1]; *what = "steps to where the blade reaches the centre"; return 1;
        }
    }
    if (core_hull_near) {
        float f[3] = { tx + 300.0f * cosf(b), ty + 300.0f * sinf(b), uz }, h = core_hull_near(f, u, t, np);
        if (h > cfg_stare_clear && np[2] - uz <= VEH_PART_Z) {
            float k = cfg_stare_clear / h;
            xy[0] = np[0] + (f[0] - np[0]) * k; xy[1] = np[1] + (f[1] - np[1]) * k;
            float mx = xy[0] - ux, my = xy[1] - uy;
            if (mx * mx + my * my >= 100.0f) { *what = "steps round the hull"; return 1; }
        }
    }
    return 0;
}
static int veh_spot(const uint8_t *u, const uint8_t *t, int n, float reach, float *xy, const char **what)
{
    for (; n < 7; n++) if (veh_spot_at(u, t, n, reach, xy, what)) return 1;   /* he stands at the first one already: the next */
    return 0;
}
/* 0.1.49 [Stare] Vehicles: u is in the stance, its melee weapon in hand, and attacks a vehicle (or has just stepped at one). Still for
 * VehicleStareMs without a swing: a step (veh_spot), then the attack order again. MaxSteps in a row without a swing: RestMs of rest.
 * 1 = the unit was dealt with this round. */
static int stare_veh(uint8_t *u, const uint8_t *o, uint32_t now)
{
    static char air[1][TLEN] = { "air_vehicle" };
    if (!cfg_stare || !cfg_stare_veh || !cfg_veh_on || !tag_stance(u) || vec_has(u + cfg_enttags, g_ctagl, 1) != 1) return 0;
    last_t *l = last_of(u, 0);
    uint8_t *t = (uint8_t *)(uintptr_t)order_target(u, 1);
    int after = 0;
    if (!t && l && l->sg_veh && l->phase == 3 && l->has_ref) { t = (uint8_t *)ref_ent(l->tref); after = 1; }
    if (!t || t == u || !is_vehicle(t) || (vs_state(t) & VS_DEAD) || ignored_target(t) || vec_has(t + cfg_enttags, air, 1) == 1) return 0;
    float d = dist3(u, t);
    if (after) {
        uint32_t age = now - l->ms;
        if (age >= 4000) { l->sg_veh = 0; return 0; }
        if (age < 100 || (age < 2500 && o && front_is_mine(u))) return 1;    /* on his way */
        g_pend_pl = l->pl; pend_push(u, t, d, 1, 1, now); g_pend_pl = 0;
        return 1;
    }
    l = last_of(u, 1);
    int fresh = l->sg_vt != t || !l->sg_poll || (uint32_t)(now - l->sg_poll) > cfg_poll_ms * 3 + 200;
    if (l->sg_vt != t) { l->sg_vt = t; l->sg_n = 0; l->sg_rest = 0; l->sg_fix = 0; }
    l->sg_poll = now ? now : 1;
    int busy = stare_busy(u, fight_order_of(o));
    if (busy) {
        if (l->sg_fix && (uint32_t)(now - l->sg_fix) < 6000) st_vstare_ok++;
        l->sg_n = 0; l->sg_fix = 0;
    }
    float ux = *(const float *)(u + 0x74), uy = *(const float *)(u + 0x78), mx = ux - l->sg_x, my = uy - l->sg_y;
    if (busy || fresh || !l->sg_ms || mx * mx + my * my > 100.0f || d > 300.0f) { l->sg_ms = now ? now : 1; l->sg_x = ux; l->sg_y = uy; return 0; }
    uint32_t still = now - l->sg_ms;
    if (still < cfg_stare_vms) return 0;
    if (l->sg_rest) { if ((uint32_t)(now - l->sg_rest) < cfg_stare_rest) return 0; l->sg_rest = 0; l->sg_n = 0; }
    float xy[2] = { 0, 0 }, np[3], from[3] = { ux, uy, *(const float *)(u + 0x7C) };
    const char *what = "no way found: left alone for RestMs"; int done = 0, n = l->sg_n;
    st_vstare++;
    if (n < cfg_stare_max && veh_spot(u, t, n, l->vreach, xy, &what)) {
        done = stare_push(u, t, d, xy, (l->pl && l->tgt == t) || (explicit_target(u) == t && player_owned(u)), now);
        if (done) { st_vstare_step++; l->sg_n++; l->sg_veh = 1; }
    } else { st_vstare_rest++; l->sg_rest = now ? now : 1; }
    if (cfg_log && g_vstarelines < 200) {
        g_vstarelines++;
        logf_("stare vehicle: [%u ms] %sunit %p stood %u ms at %p, %.0f from its centre, %.0f from its hull (blade %.0f) | %s%s at (%.0f %.0f from the centre) (%d in a row; stares %u, swings after a step %u)",
              now, player_owned(u) ? "player " : "", (void *)u, still, (void *)t, d, core_hull_near ? core_hull_near(from, u, t, np) : -1.0f, l->vreach, what, done || l->sg_rest ? "" : " (not queued)",
              xy[0] - *(const float *)(t + 0x74), xy[1] - *(const float *)(t + 0x78), l->sg_n, st_vstare, st_vstare_ok);
    }
    l->sg_fix = now ? now : 1; l->sg_ms = now ? now : 1; l->sg_x = ux; l->sg_y = uy;
    return done;
}
/* 0.1.57: an order that has left its unit's queue is no longer noted as the dll's: the engine reuses the address, and the next order there,
 * the player's right click, was taken for the dll's own (cancelled when the gun came back). A unit off the poll list: kept 20 s. */
static uint32_t st_mine_gone;
static int queue_any(const uint8_t *ent, const void *o)                         /* queue_has, but the unit's own queue also while an order of the AI's is in front of it */
{
    const uint8_t *b = *(const uint8_t *const *)(ent + 0xDC8);
    if (!b || !o) return 0;
    if (*(void *const *)(b + 0xF0) == o) return 1;
    int32_t n = *(const int32_t *)(b + 0x88);
    uint64_t off = *(const uint64_t *)(b + 0x80), ms = *(const uint64_t *)(b + 0x78);
    void **const *map = *(void **const *const *)(b + 0x70);
    if (n <= 0 || n > 64 || !map || !ms || (ms & (ms - 1)) || ms > 0x100000) return 0;
    for (int32_t i = 0; i < n; i++) {
        void **blk = map[((off + (uint64_t)i) >> 1) & (ms - 1)];
        if (blk && blk[(off + (uint64_t)i) & 1] == o) return 1;
    }
    return 0;
}
static void mine_purge(uint8_t *const *live, uint32_t now)
{
    for (int i = 0; i < NMINE; i++) {
        mine_t *m = &g_mine[i];
        if (!m->o || (uint32_t)(now - m->ms) < 500) continue;
        int on = 0;
        for (int j = 0; j < NKNOWN && !on; j++) on = (const void *)live[j] == m->unit;
        if (on && queue_any((const uint8_t *)m->unit, m->o)) { m->seen = now; continue; }
        if (!on && (uint32_t)(now - m->seen) < 20000) continue;
        memset(m, 0, sizeof *m); st_mine_gone++;
    }
}
static void order_poll(const uint8_t *scanning, uint32_t now)
{
    if (!cfg_poll_on || !cfg_ad_on || (!g_vt_attack && !g_vt_attackb)) return;
    if (g_poll_last && (uint32_t)(now - g_poll_last) < cfg_poll_ms) return;
    g_poll_last = now ? now : 1;
    st_hk_polls++;
    want_poll(scanning, now);                                                   /* 0.7.22 */
    static uint8_t *live[NKNOWN];                                               /* 0.7.25: each unit resolved once per poll */
    for (int i = 0; i < NKNOWN; i++) {
        known_t *k = &g_known[i]; live[i] = NULL;
        if (!k->used) continue;
        uint8_t *v = (uint8_t *)ref_ent(k->ref);
        if (v != k->unit) { ref_free(k->ref); k->used = 0; continue; }          /* entity gone */
        if (!readable(v, 0xDB0)) { k->used = 0; continue; }                     /* 0.7.31: freed with its scene (ref not cleared) */
        /* gem_melee 0.1.41-g6 (vit_state.h): a dead unit is no longer listed. Its entity (the body) stays in the scene with its
         * weak ref intact, so it was polled like a live unit - every order refused by AddOrder - and stayed the "nearest hostile"
         * of every live unit near the body: guns held off, the blade kept, melee orders on a dead man. Off the list it is
         * neither. known_note() lists a unit again only when a weapon pick names it, which the engine does not do for the dead. */
        if ((v[0x30] & 0x02) && (vs_state(v) & VS_DEAD)) {
            st_poll_dead++;
            if (cfg_log && g_deadlines < 12) { g_deadlines++; logf_("poll: [%u ms] unit %p is dead: taken off the poll list (%u so far)", now, (void *)v, st_poll_dead); }
            ref_free(k->ref); k->used = 0; continue;
        }
        live[i] = v;
    }
    mine_purge(live, now);                                                      /* 0.1.57 */
    for (int i = 0; i < NKNOWN; i++) {
        uint8_t *u = live[i];
        if (!u) continue;
        if (u == scanning || !(u[0x30] & 0x04) || is_linked(u) || in_manual(u)) continue;
        gun_seen(u, now);                                                       /* 0.1.50 */
        if (ad_player_skip(u) && !tag_stance(u)) {                              /* 0.7.36: still listed (he is others' enemy), left alone */
            unit_t *hs = unit_of(u, 0); st_poll_player++;
            if (hs && hs->gun[0] && !vs_state(u) && !is_down(u)) ranged_back(u, now, NULL);   /* 0.1.54: put on hold fire with the blade out: the gun comes back */
            continue;
        }
        const uint8_t *o = (const uint8_t *)front_order(u);
        void **vt = o ? *(void **const *)o : NULL;
        /* 0.7.20 (0.7.19 test: no poll line for a unit on a right-click attack order): log every change of a unit's front order
         * class (RTTI name) with its target, and accept any class named *Attack* / *Fight* (not only eAttack / eAttackBasic) */
        const char *onm = vt_name(vt);
        int tty = o && readable(o + 0x48, 0x18) ? (int)*(const uint32_t *)(o + 0x48) : -1;
        uint8_t *tgt = tty == 1 ? *(uint8_t *const *)(o + 0x58) : NULL;
        if (tgt && !readable(tgt, 0xDB0)) tgt = NULL;
        {
            unit_t *ls = unit_of(u, 1);
            if (ls->ovt != (const void *)vt) CORE_NOTE_FRONT(u, (const void *)vt, onm, now);   /* gem_melee: R4 front-order change (independent of the log cap) */
            if (ls->ovt != (const void *)vt && cfg_log && g_ovtlines < 150) {
                g_ovtlines++;
                logf_("orders: [%u ms] unit %p front order now %s (vt exe+0x%llX)%s, target type %d %p%s, at %.0f",
                      now, (void *)u, onm ? onm : (o ? "?" : "none"), (unsigned long long)(vt && g_exe_lo && (uint8_t *)vt > g_exe_lo ? (uint8_t *)vt - g_exe_lo : 0),
                      vt == g_vt_attack ? " = eAttack" : vt == g_vt_attackb ? " = eAttackBasic" : vt == g_vt_fight ? " = eFight" : "",
                      tty, (void *)tgt, tgt && (tgt[0x30] & 0x04) ? " (human)" : "", tgt ? dist3(u, tgt) : -1.0f);
            }
            ls->ovt = (const void *)vt;
        }
        /* gem_melee 0.1.41-g6: the other vitality state AddOrder refuses an order for (bit 1; knocked down, as far as the engine
         * code was read): nothing is queued for the unit this round; it stays listed, and an enemy for the others. Below the
         * orders: logger, as the no-melee test. */
        if (vs_state(u)) {
            st_poll_down++;
            if (cfg_log && g_downlines < 4) { g_downlines++; logf_("poll: [%u ms] unit %p takes no orders now (vitality state %u, not dead: AddOrder refuses it): left alone this round (%u so far)", now, (void *)u, vs_state(u), st_poll_down); }
            continue;
        }
        /* 0.7.42: never drawn for, held or sent a fight order; a melee weapon the dll drew while it could (stance since switched off)
         * still goes back for the gun. Below the orders: logger (review) so a no-melee unit's front-order flips stay in the log. */
        if (!may_melee(u)) {
            unit_t *gs = unit_of(u, 0); st_poll_nomm++;
            if (gs && gs->gun[0] && !is_down(u)) ranged_back(u, now, NULL);
            continue;
        }
        /* 0.7.24 fight-range stance (Alex: "put them in that stance when they are in fight range, then after there's no target
         * in fight range they go back to range stance"). The enemy is the unit's attack-order target when that is within
         * [AutoDraw] Distance, else the nearest known hostile human within it - for a unit that is idle, on an attack order, or
         * on one of the dll's own orders (a player / AI move order is left alone). In range: guns held off, melee weapon drawn,
         * then the fight order; nobody in range any more: the hold runs out after HoldMs and the unit shoots again. */
        if (is_down(u)) continue;
        if (vt && vt == g_vt_fight) {                                           /* fighting: stay in the stance */
            unit_t *fs = unit_of(u, 1); fs->ad_until = now + cfg_ad_hold; if (!fs->ad_until) fs->ad_until = 1; fs->fr_ms = now;
            stare_check(u, i, live, tgt, o, now);                               /* 0.1.49 */
            continue;
        }
        /* order classes in the 1.067 exes that attack a target (eAirAttack / eAttackProximityCharge / eSuppressionFire left out) */
        int attackish = vt == g_vt_attack || vt == g_vt_attackb
                     || (onm && (!strcmp(onm, ".?AUeAttack@Order@@") || !strcmp(onm, ".?AUeAttackBasic@Order@@")
                                 || !strcmp(onm, ".?AUeAttackBySelector@Order@@") || !strcmp(onm, ".?AUeWeaponFire@Order@@")
                                 || !strcmp(onm, ".?AUeWeaponAimTarget@Order@@")));
        int mine = is_mine(u, o);
        if (o && !attackish && !mine) {                                       /* moving / other order: not ours to interrupt (0.7.26: but the gun comes back) */
            /* gem_melee 0.1.26 (Alex's Nov 30 2026 test: 7 of 11 AI units took the gun back 0.35-0.94 s after the draw, enemy 1.5-2.6 m
             * away): the draw's own take-item and the engine's eComplexOrder (AI units carry it nearly always) land here, before the
             * scan below stamps fr_ms, so the hold read as run out. An enemy inside the leave range keeps the blade. */
            { last_t *lv = last_of(u, 0); if (lv && lv->sg_veh && !(onm && strstr(onm, "eComplexOrder"))) lv->sg_veh = 0; }   /* 0.1.49: sent elsewhere: no attack order after the step */
            unit_t *ks = unit_of(u, 0);
            float krng = cfg_ad_dist * ((cfg_leave > 1.0f && ks && ks->gun[0] && vec_has(u + cfg_enttags, g_ctagl, 1) == 1) ? cfg_leave : 1.0f);
            if (enemy_within(u, i, live, krng)) { unit_t *kf = unit_of(u, 1); if (kf) kf->fr_ms = now; st_gun_kept++; continue; }
            ranged_back(u, now, NULL); continue;
        }
        uint8_t *otgt = (o && attackish && !mine && tgt && tgt != u && (tgt[0x30] & 0x04) && !is_friend(u, tgt, "attack order target") && !linked_raw(tgt)
                         && !is_down(tgt) && !ignored_target(tgt)) ? tgt : NULL;
        if (otgt) { hostile_set(u[0xDA8], otgt[0xDA8]); known_note(otgt, now); }
        uint8_t *mtgt = (mine && attackish) ? tgt : NULL;                       /* 0.1.49: the enemy of the dll's own attack order */
        float d = 1e9f; tgt = NULL;
        /* 0.7.27: in at Distance, out at Distance x LeaveFactor (only for a unit holding the melee weapon the dll drew) */
        unit_t *hs = unit_of(u, 0);
        float rng = cfg_ad_dist * ((cfg_leave > 1.0f && hs && hs->gun[0] && vec_has(u + cfg_enttags, g_ctagl, 1) == 1) ? cfg_leave : 1.0f);
        if (otgt) { float od = dist3(u, otgt); if (od <= rng && !gave_up(u, now) && (tag_stance(u) || can_reach(u, otgt))) { tgt = otgt; d = od; }
            else { if (od > rng || !hs || (uint32_t)(now - hs->fr_ms) >= cfg_ad_hold) ranged_back(u, now, otgt); continue; } }   /* ordered onto a far enemy: his call, with his gun (0.7.26) */
        if (!tgt && cfg_prox_on && !gave_up(u, now)) {
            for (int j = 0; j < NKNOWN; j++) {
                uint8_t *v = live[j];
                if (!v || j == i || !hostile_is(u[0xDA8], v[0xDA8]) || !(v[0x30] & 0x04) || linked_raw(v)) continue;
                float dd = dist3(u, v);
                if (dd > rng || dd >= d) continue;
                if (is_friend(u, v, "nearest hostile")) continue;      /* gem_melee 0.1.30 */
                if (is_down(v)) continue;
                if (ignored_target(v)) continue;                                /* 0.7.28 */
                if (!can_reach(u, v)) continue;                                 /* 0.1.57 */
                tgt = v; d = dd;
            }
        }
        if (!tgt && mtgt && vec_has(u + cfg_enttags, g_ctagl, 1) == 1 && (tag_stance(u) || !(hs && (hs->gun[0] || hs->last_gun[0]))) && stare_check(u, i, live, mtgt, o, now)) continue;   /* 0.1.57: no gun to go back to: he looks for a way or for another enemy */
        if (!tgt && stare_veh(u, o, now)) continue;                            /* 0.1.49 */
        if (!tgt) { ranged_back(u, now, NULL); continue; }
        unit_of(u, 1)->fr_ms = now;
        if (!order_goes_melee(u, tgt, d, 1, tag_stance(u), holds_keep_weapon(u))) continue;
        unit_t *s = unit_of(u, 1);
        int inhand = vec_has(u + cfg_enttags, g_ctagl, 1) == 1;
        const char *what;
        if (inhand) {
            if (s->blind_ms) { s->blind_ms = 0; melee_known(u); }                 /* 0.7.19: the blind draw worked */
            s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;   /* 0.7.24: stance held while an enemy is in range */
            if (stare_check(u, i, live, mtgt ? mtgt : tgt, o, now)) continue;      /* 0.1.49 */
            if (gave_up(u, now)) continue;                                        /* 0.1.53: just now: no new order, the gun comes back */
            if (fight_running(u, tgt)) continue;
            last_t *fl = last_of(u, 0);
            if (fight_wait(u, fl, tgt, now)) continue;
            if (cs_has(u, now)) continue;                                         /* 0.1.50 */
            pend_push(u, tgt, d, 0, 0, now); st_poll_fight++; st_fight_q++;
            what = "melee in hand: fight order queued";
        } else if (has_melee(u)) {
            s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;   /* guns refused if the engine does re-pick */
            want_add(u, tgt, now);                                                /* 0.7.22: fight order once it is in hand */
            if (!dpend_push(u, s, now)) continue;                                 /* in hand / queued / within DrawCooldownMs */
            st_poll_draw++;
            what = "carries melee: draw queued (then the fight order)";
        } else if (s->nomelee_until && (int32_t)(s->nomelee_until - now) > 0) {
            st_poll_unknown++;
            if (s->poll_ms && (uint32_t)(now - s->poll_ms) < 5000) continue;      /* log it once in a while only */
            what = "no melee weapon (probe / button / draw): keeps the gun";
        } else if (!s->blind_ms) {
            /* 0.7.19: nothing knows yet (never scanned, no toggle click this session): do what the toggle does - order the draw -
             * and look again after BlindCheckMs */
            if (!dpend_push(u, s, now)) continue;
            want_add(u, tgt, now);                                                /* 0.7.22 */
            s->blind_ord = otgt == tgt;
            s->blind_ms = now ? now : 1; st_poll_unknown++; st_poll_draw++;
            what = "melee unknown: draw tried like the toggle (checked again in BlindCheckMs)";
        } else {
            /* 0.7.26: over as soon as the take-item order has left the queue (1.2 s minimum), not only after BlindCheckMs */
            int taking = onm && !strcmp(onm, ".?AUeTakeItem@Order@@");
            if ((uint32_t)(now - s->blind_ms) < cfg_blind_ms && ((uint32_t)(now - s->blind_ms) < 1200 || taking)) continue;
            if (s->blind_ord) want_add_k(u, tgt, now, 1); else want_drop(u);       /* the draw dropped his attack order: give it back */
            s->blind_ord = 0;
            s->blind_ms = 0; s->nomelee_until = now + cfg_nomelee_ms; if (!s->nomelee_until) s->nomelee_until = 1;
            what = "draw tried, nothing in hand: no melee weapon, keeps the gun";
        }
        s->poll_ms = now ? now : 1;
        if (cfg_log && g_polllines < 80) {
            g_polllines++;
            logf_("poll: [%u ms] unit %p enemy %p in fight range at %.0f (%s): %s (fights %u, draws %u, unknown %u)",
                  now, (void *)u, (void *)tgt, d, otgt == tgt ? "his attack order's target" : "nearest hostile", what, st_poll_fight, st_poll_draw, st_poll_unknown);
        }
    }
}

/* ---------------------------------------------------------------- gem_melee 0.1.50: [CloseSwitch] */
/* The infantry battle AI (eOutdoorsBattle, update game exe+0x963110) has a close-range switch: an enemy human it has seen within 5 s
 * and nearer than the unit's `fight/distance` -> helper game exe+0x964520 (state, enemy): can he be reached; then for up to 10 s (or
 * until the enemy is beyond 2 x that distance) the state runs its own chain: run mode, eFight = the hand fight (the blow), done. The mod
 * has fight/distance 0, which switches it off, and with it the blow that eAttack starts inside that distance.
 * Here the switch is back with the weapon: cs_range gives the battle state (only it) Distance where the def has 0, cs_fight
 * stands before the helper, and cs_order builds the attack order (eAttack) where the helper asked for eFight. Weapon on the belt: the
 * draw is queued, guns are held off and the switch says no; the engine asks again on its next update. No melee weapon, not allowed to melee
 * (may_melee, a human player's unit outside the stance), linked, under direct control, a friend / downed / ignored enemy: no switch, he
 * goes on shooting. eAttack itself still reads 0, so it never turns into the blow. */
typedef float   (*csrange_t)(void *brain, void *name, float def);
typedef uint8_t (*csfight_t)(uint8_t *state, uint8_t *tgt);
float cs_range(void *brain, void *name, float def); void *cs_order(void *tgt); uint8_t cs_fight(uint8_t *state, uint8_t *tgt);   /* the install test names them */
static csrange_t g_cs_range;
static csfight_t g_cs_fight;
static const uint8_t *g_cs_unit;               /* the unit whose helper runs now: its eFight becomes the attack order */
float cs_range(void *brain, void *name, float def)
{
    float r = g_cs_range(brain, name, def);
    const uint8_t *u = *(const uint8_t *const *)((uint8_t *)brain + 0x38);
    if (r > 0.0f || !u || !(u[0x30] & 0x04)) return r;
    st_cs_rng++;
    return cfg_cs_dist;
}
void *cs_order(void *tgt)
{
    if (!g_cs_unit || !g_mkatk) return g_fight(tgt);
    __attribute__((aligned(16))) uint8_t ref[REFSZ];
    ref_make(ref, tgt);
    void *o = g_mkatk(ref, 0);
    ref_free(ref);
    st_cs_atk++;
    return o;
}
uint8_t cs_fight(uint8_t *state, uint8_t *tgt)
{
    const uint8_t *br = *(const uint8_t *const *)(state + 0x30);
    uint8_t *u = br ? *(uint8_t *const *)(br + 0x38) : NULL;
    if (!u || !(u[0x30] & 0x04)) return g_cs_fight(state, tgt);                 /* no human: as the engine has it */
    uint32_t now = now_ms();
    st_cs_call++;
    if (!tgt || tgt == u || !may_melee(u) || (ad_player_skip(u) && !tag_stance(u)) || linked_raw(u) || linked_raw(tgt) || in_manual(u)
        || is_friend(u, tgt, "close switch") || ignored_target(tgt) || gave_up(u, now) || vs_state(u) || dist3(u, tgt) > cfg_cs_dist * 1.5f
        || is_down(u) || is_down(tgt) || !can_reach(u, tgt) || on_his_way(u)) { st_cs_no++; return 0; }   /* 0.1.57: can_reach; 0.1.58: the move first */
    const uint8_t *o = (const uint8_t *)front_order(u);
    if ((o && is_mine(u, o)) || fight_running(u, tgt)) return 0;                /* on the dll's own order, or at him already */
    const char *what;
    unit_t *s = unit_of(u, 1);
    uint8_t r = 0;
    if (vec_has(u + cfg_enttags, g_ctagl, 1) == 1) {
        g_cs_unit = u; r = g_cs_fight(state, tgt); g_cs_unit = NULL;
        if (!r) return 0;                                                       /* cannot be reached: the engine tries again */
        s->cs_ms = now ? now : 1; s->cs_tgt = tgt; s->cs_id = *(const uint32_t *)(tgt + 0xC0); st_cs_go++;
        what = "melee weapon in hand: the engine's close switch gives the attack order";
    } else if (has_melee(u)) {
        if (dpend_push(u, s, now)) { st_cs_draw++; what = "carries a melee weapon: draw queued"; } else what = NULL;
    } else { st_cs_none++; return 0; }                                          /* no melee weapon known: he shoots */
    s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;
    s->fr_ms = now;
    hostile_set(u[0xDA8], tgt[0xDA8]); known_note(u, now); known_note(tgt, now);
    if (what && cfg_log && g_cslines < 80) {
        g_cslines++;
        logf_("close switch: [%u ms] unit %p, enemy %p at %.0f: %s (switches %u, draws %u)", now, (void *)u, (void *)tgt, dist3(u, tgt), what, st_cs_go, st_cs_draw);
    }
    return r;
}

/* ---------------------------------------------------------------- gem_melee 0.1.31: [Jump] AI jump pack jumps */
/* (Alex, Dec 4 2026: bots only, at enemy infantry and vehicles, inside the two existing dlls.) GEM Teleport 0.2.15 exports
 * gem_teleport_can_jump / gem_teleport_jump (entity, landing point): the second gives the unit the engine's own custom-action order
 * of the jetpack action, so its effect, the {teleport} instruction, the cooldown tag and the net events run as for a player's click.
 * This part decides who jumps where. jump_note() sees every (unit, enemy) pair of the enemy scan (weapon-pick hook, before the fast
 * pass): a human carrying UnitTag that is not a human player's unit (PlayerUnits=0), not seated, not under direct control or a
 * SkipTags tag, not downed and without CooldownTag, against an enemy (owner byte + the engine's live relation, 0.1.30) infantryman
 * or vehicle that is not downed, on no ignore list, and where the sensor record says it is (the 0.7.41 ghost test). Landing point =
 * the enemy's position, led LeadSeconds along its measured course (at most half the distance), pulled back StandOff toward the
 * jumper. The jump length must lie in MinDistance..MaxDistance, at most MaxPerTarget jumps go at one enemy per TargetWindowMs, and
 * GEM Teleport is asked first (can_jump is silent: no cooldown popup for an AI unit). The jump is queued with weak refs and given by
 * jump_flush() from a LATER weapon pick of another unit: inside the quant, never from the quant-start tick, never during the
 * jumper's own scan. After the landing (Follow), once Teleport's order lock is off and the enemy it jumped at is within
 * FollowDistance, the jumper gets what the fight-range poll gives a unit with an enemy beside it: melee weapon in hand = the
 * charge / fight order, on the belt = the draw and then the fight order. Vehicle targets get no order (the engine's weapon choice).
 * 0.1.48-g1: a unit carrying LeapTag (the Lictor) jumps by the same rules with its own LeapMinDistance / LeapMaxDistance, LeapStandOff
 * (infantry) and LeapLeadSeconds: its action (ability_tyr_leap.set) is a shorter, quicker {teleport} than the jetpack's, and GEM Teleport
 * 0.2.17+ picks the action that applies to the unit. UnitTag wins when a unit carries both. */
typedef int (*tpjump_t)(void *entity, const float *xyz);
static tpjump_t g_tp_can, g_tp_jump;        /* gem_teleport.dll exports, set by jump_bg_step (the self-test sets fakes) */
static volatile LONG g_jump_link;           /* 0 = still looking for them, 1 = both found, -1 = given up (feature off) */
static int   cfg_jump_on = 1, cfg_jump_player = 0, cfg_jump_inf = 1, cfg_jump_veh = 1, cfg_jump_follow = 1, cfg_jump_log = 1;
static char  cfg_jump_utag[1][TLEN] = { "jetpack_unit" }, cfg_jump_cdtag[1][TLEN] = { "tp_cooldown" };
static char  cfg_jump_vskip[8][TLEN] = { "air_vehicle", "chassis_halt" }, cfg_jump_vprop[4][TLEN] = { "superheavy" };
static char  cfg_jump_ign[8][TLEN] = { "no_target", "forcefield" };
static int   n_jump_cdtag = 1, n_jump_vskip = 2, n_jump_vprop = 1, n_jump_ign = 2;
static float cfg_jump_min = 440.0f, cfg_jump_max = 900.0f;         /* jump length, world units (20 = 1 m); the action allows 400..1000 */
static float cfg_jump_so_inf = 50.0f, cfg_jump_so_veh = 140.0f;    /* landing point this far short of the enemy */
static float cfg_jump_lead = 2.9f;                                 /* s: jetpack.set pre_use_delay 0.5 + flight_time 2.4 */
static float cfg_jump_fdist = 300.0f;
static char  cfg_jump_ftag[1][TLEN] = { "tp_ai" };
static float cfg_jump_fmax = 1200.0f, cfg_jump_flead = 3.5f;
static char  cfg_jump_ltag[1][TLEN] = { "tyr_lictor_tx_00" };                 /* 0.1.48-g1: the Lictor's leap (action: 8..30 m, lands 1.75 s after the order) */
static float cfg_jump_lmin = 200.0f, cfg_jump_lmax = 560.0f, cfg_jump_lso = 20.0f, cfg_jump_llead = 1.75f;
static void fauna_jump_note(uint8_t *ent, uint8_t *tgt, int wide);   /* gem_melee 0.1.33 */
static uint32_t cfg_jump_per = 5, cfg_jump_win = 6000, cfg_jump_retry = 1000;
#define JUMP_BUSY_MS    5000u               /* after an accepted jump: no new decision for the unit (order lock 3.7 s; the cooldown tag appears at teleport_begin) */
#define JUMP_STALE_MS   1500u               /* a queued jump no later pick has given in this time is dropped (its landing point is old) */
#define JUMP_FOLLOW_MIN 2000u               /* the follow-up is not looked at sooner after the jump order ... */
#define JUMP_FOLLOW_MAX 12000u              /* ... and given up this long after it */
#define NJREC  256
#define NJPEND 32
#define NJLOG  64
typedef struct {
    const void *unit; uint32_t id, touch;
    uint32_t retry_ms;                      /* no new decision before this clock value (0 = none) */
    uint32_t jumped_ms;                     /* the last jump the engine accepted */
    const void *seen; uint32_t seen_clk;    /* this (unit, enemy) pair was judged at clock value seen_clk - 1 */
    uint32_t f_clk; int follow;             /* follow: fref names the enemy it jumped at */
    int why;                                /* last refusal reason logged (Log=2) */
    __attribute__((aligned(16))) uint8_t fref[REFSZ];
} jrec_t;
typedef struct {
    uint8_t *unit, *tgt; uint32_t clock; int used, veh;
    float xyz[3], dist, len, lead;
    __attribute__((aligned(16))) uint8_t uref[REFSZ];
    __attribute__((aligned(16))) uint8_t tref[REFSZ];
} jpend_t;
typedef struct { const void *tgt; uint32_t id, ms; } jlog_t;
static jrec_t  g_jrec[NJREC];
static jpend_t g_jpend[NJPEND];
static jlog_t  g_jlog[NJLOG];
static int g_jpend_n, g_jlog_i, g_jlines, g_jvlines;
static uint32_t st_jump_q, st_jump_go, st_jump_ref, st_jump_drop, st_jump_follow;

static int split_list(const char *src, char out[][TLEN], int max);     /* below, with load_ini */
static void jump_load_ini(const char *ini)
{
    char b[256];
    cfg_jump_on     = GetPrivateProfileIntA("Jump", "Enabled", 1, ini);
    cfg_jump_player = GetPrivateProfileIntA("Jump", "PlayerUnits", 0, ini);
    cfg_jump_inf    = GetPrivateProfileIntA("Jump", "Infantry", 1, ini);
    cfg_jump_veh    = GetPrivateProfileIntA("Jump", "Vehicles", 1, ini);
    cfg_jump_follow = GetPrivateProfileIntA("Jump", "Follow", 1, ini);
    cfg_jump_log    = GetPrivateProfileIntA("Jump", "Log", 1, ini);
    cfg_jump_per    = (uint32_t)GetPrivateProfileIntA("Jump", "MaxPerTarget", 5, ini);
    cfg_jump_win    = (uint32_t)GetPrivateProfileIntA("Jump", "TargetWindowMs", 6000, ini);
    cfg_jump_retry  = (uint32_t)GetPrivateProfileIntA("Jump", "UnitRetryMs", 1000, ini);
    GetPrivateProfileStringA("Jump", "UnitTag", "jetpack_unit", b, sizeof b, ini);
    if (!split_list(b, cfg_jump_utag, 1)) cfg_jump_utag[0][0] = 0;
    GetPrivateProfileStringA("Jump", "LeapTag", "tyr_lictor_tx_00", b, sizeof b, ini);   /* gem_melee 0.1.48-g1 */
    if (!split_list(b, cfg_jump_ltag, 1)) cfg_jump_ltag[0][0] = 0;
    if (!cfg_jump_utag[0][0] && !cfg_jump_ltag[0][0]) cfg_jump_on = 0;           /* no tag = nobody jumps */
    GetPrivateProfileStringA("Jump", "LeapMinDistance", "200", b, sizeof b, ini);   cfg_jump_lmin = (float)atof(b);
    GetPrivateProfileStringA("Jump", "LeapMaxDistance", "560", b, sizeof b, ini);   cfg_jump_lmax = (float)atof(b);
    GetPrivateProfileStringA("Jump", "LeapStandOff", "20", b, sizeof b, ini);       cfg_jump_lso = (float)atof(b);
    GetPrivateProfileStringA("Jump", "LeapLeadSeconds", "1.75", b, sizeof b, ini);  cfg_jump_llead = (float)atof(b);
    if (!(cfg_jump_lmin >= 0.0f)) cfg_jump_lmin = 0.0f;
    if (!(cfg_jump_lmax >= cfg_jump_lmin)) cfg_jump_lmax = cfg_jump_lmin;
    if (!(cfg_jump_lso >= 0.0f)) cfg_jump_lso = 0.0f;
    if (!(cfg_jump_llead >= 0.0f)) cfg_jump_llead = 0.0f;
    if (cfg_jump_llead > 10.0f) cfg_jump_llead = 10.0f;
    GetPrivateProfileStringA("Jump", "CooldownTag", "tp_cooldown", b, sizeof b, ini);
    n_jump_cdtag = split_list(b, cfg_jump_cdtag, 1);
    GetPrivateProfileStringA("Jump", "VehicleSkipTags", "air_vehicle,chassis_halt", b, sizeof b, ini);
    n_jump_vskip = split_list(b, cfg_jump_vskip, 8);
    GetPrivateProfileStringA("Jump", "VehicleSkipProps", "superheavy", b, sizeof b, ini);
    n_jump_vprop = split_list(b, cfg_jump_vprop, 4);
    GetPrivateProfileStringA("Jump", "IgnoreTargetTags", "no_target,forcefield", b, sizeof b, ini);
    n_jump_ign = split_list(b, cfg_jump_ign, 8);
    GetPrivateProfileStringA("Jump", "MinDistance", "440", b, sizeof b, ini);       cfg_jump_min = (float)atof(b);
    GetPrivateProfileStringA("Jump", "MaxDistance", "900", b, sizeof b, ini);       cfg_jump_max = (float)atof(b);
    GetPrivateProfileStringA("Jump", "StandOffInfantry", "50", b, sizeof b, ini);   cfg_jump_so_inf = (float)atof(b);
    GetPrivateProfileStringA("Jump", "StandOffVehicle", "140", b, sizeof b, ini);   cfg_jump_so_veh = (float)atof(b);
    GetPrivateProfileStringA("Jump", "LeadSeconds", "2.9", b, sizeof b, ini);       cfg_jump_lead = (float)atof(b);
    GetPrivateProfileStringA("Jump", "FollowDistance", "300", b, sizeof b, ini);    cfg_jump_fdist = (float)atof(b);
    GetPrivateProfileStringA("Jump", "FaunaTag", "tp_ai", b, sizeof b, ini);        /* gem_melee 0.1.33 */
    if (!split_list(b, cfg_jump_ftag, 1)) cfg_jump_ftag[0][0] = 0;
    GetPrivateProfileStringA("Jump", "FaunaMaxDistance", "1200", b, sizeof b, ini); cfg_jump_fmax = (float)atof(b);
    GetPrivateProfileStringA("Jump", "FaunaLeadSeconds", "3.5", b, sizeof b, ini);  cfg_jump_flead = (float)atof(b);
    if (!(cfg_jump_fmax >= 0.0f)) cfg_jump_fmax = 0.0f;
    if (!(cfg_jump_flead >= 0.0f)) cfg_jump_flead = 0.0f;
    if (cfg_jump_flead > 10.0f) cfg_jump_flead = 10.0f;
    if (!(cfg_jump_min >= 0.0f)) cfg_jump_min = 0.0f;
    if (!(cfg_jump_max >= cfg_jump_min)) cfg_jump_max = cfg_jump_min;
    if (!(cfg_jump_so_inf >= 0.0f)) cfg_jump_so_inf = 0.0f;
    if (!(cfg_jump_so_veh >= 0.0f)) cfg_jump_so_veh = 0.0f;
    if (!(cfg_jump_lead >= 0.0f)) cfg_jump_lead = 0.0f;
    if (cfg_jump_lead > 10.0f) cfg_jump_lead = 10.0f;
    if (!(cfg_jump_fdist >= 0.0f)) cfg_jump_fdist = 0.0f;
    if (cfg_jump_win > 600000) cfg_jump_win = 600000;
}

static void jrec_unfollow(jrec_t *r) { if (r->follow) { ref_free(r->fref); r->follow = 0; } }
static jrec_t *jrec_of(const uint8_t *u, int make)
{
    uint32_t id = *(const uint32_t *)(u + 0xC0), h = ptr_hash(u, id) % NJREC, now = now_ms();
    jrec_t *old = NULL;
    for (int i = 0; i < 16; i++) {
        jrec_t *r = &g_jrec[(h + i) % NJREC];
        if (r->unit == u && r->id == id) { r->touch = now ? now : 1; return r; }
        if (!old && (!r->unit || (uint32_t)(now - r->touch) > 60000)) old = r;
    }
    if (!make) return NULL;
    if (!old) old = &g_jrec[h];
    jrec_unfollow(old);
    memset(old, 0, sizeof *old);
    old->unit = u; old->id = id; old->touch = now ? now : 1;
    return old;
}
/* a new mission (mission_flush): the refs are let go by the same rule as the other tables', then everything is wiped */
static void jump_reset(void)
{
    if (g_reflist_off && g_refdtor && g_tagdtor) {
        for (int i = 0; i < NJPEND; i++) if (g_jpend[i].used) { ref_free(g_jpend[i].uref); ref_free(g_jpend[i].tref); }
        for (int i = 0; i < NJREC; i++) if (g_jrec[i].follow) ref_free(g_jrec[i].fref);
    }
    memset(g_jpend, 0, sizeof g_jpend); memset(g_jrec, 0, sizeof g_jrec); memset(g_jlog, 0, sizeof g_jlog);
    memset(g_jump_hold, 0, sizeof g_jump_hold);
    g_jpend_n = g_jlog_i = g_jlines = g_jvlines = g_jump_hold_i = 0; g_jump_hold_last = 0;
}
/* the helper thread's step (no engine calls): GEM Teleport loads after this dll, so its two exports are looked for for a minute */
static void jump_bg_step(void)
{
    static int tries, said;
    if (!cfg_jump_on) { if (!said) { said = 1; logf_("jump: AI jump pack jumps off (ini [Jump] Enabled=0, or UnitTag and LeapTag empty)"); } return; }
    if (g_jump_link || tries >= 600 || (++tries % 10)) return;
    HMODULE m = GetModuleHandleA("gem_teleport.dll");
    tpjump_t can = m ? (tpjump_t)(void *)GetProcAddress(m, "gem_teleport_can_jump") : NULL;
    tpjump_t go  = m ? (tpjump_t)(void *)GetProcAddress(m, "gem_teleport_jump") : NULL;
    if (can && go) {
        g_tp_can = can; g_tp_jump = go; InterlockedExchange(&g_jump_link, 1);
        core_fauna_jump = fauna_jump_note;                                      /* gem_melee 0.1.33 */
        logf_("jump: fauna (0.1.34): vehicle-class units tagged %s (any priority) teleport at an enemy %.0f..%.0f away, lead %.1f s (needs GEM Teleport 0.2.17)",
              cfg_jump_ftag[0], cfg_jump_min, cfg_jump_fmax, cfg_jump_flead);
        logf_("jump: leap (0.1.48-g1): soldiers tagged %s leap at an enemy, length %.0f..%.0f, stand-off %.0f, lead %.2f s (needs GEM Teleport 0.2.17 and a {teleport} action for them)",
              cfg_jump_ltag[0][0] ? cfg_jump_ltag[0] : "-", cfg_jump_lmin, cfg_jump_lmax, cfg_jump_lso, cfg_jump_llead);
        logf_("jump: AI jump pack jumps ON (GEM Teleport's gem_teleport_can_jump / gem_teleport_jump found) | UnitTag=%s CooldownTag=%s PlayerUnits=%d "
              "Infantry=%d Vehicles=%d | jump length %.0f..%.0f, stand-off %.0f / %.0f, lead %.1f s | MaxPerTarget=%u per %u ms, UnitRetryMs=%u, "
              "Follow=%d within %.0f | vehicle def props %s | Log=%d",
              cfg_jump_utag[0], n_jump_cdtag ? cfg_jump_cdtag[0] : "-", cfg_jump_player, cfg_jump_inf, cfg_jump_veh, cfg_jump_min, cfg_jump_max,
              cfg_jump_so_inf, cfg_jump_so_veh, cfg_jump_lead, cfg_jump_per, cfg_jump_win, cfg_jump_retry, cfg_jump_follow, cfg_jump_fdist,
              !n_jump_vprop ? "not asked (VehicleSkipProps empty)" : core_def_has_prop ? "read (VehicleSkipProps)" : "NOT readable (chase's def finder is off): VehicleSkipProps ignored",
              cfg_jump_log);
    } else if (tries == 600) {
        InterlockedExchange(&g_jump_link, -1);
        logf_("jump: AI jump pack jumps OFF: gem_teleport.dll %s (GEM Teleport 0.2.15 or newer is needed)",
              m ? "has no gem_teleport_can_jump / gem_teleport_jump export" : "is not loaded");
    }
}
static const char *jump_code_txt(int c)
{
    switch (c) {
    case 1:  return "yes";
    case 0:  return "GEM Teleport: AI jump off, or no jetpack action known yet";
    case -1: return "GEM Teleport: not a living human";
    case -2: return "GEM Teleport: already jumping";
    case -3: return "GEM Teleport: cooldown tag";
    case -4: return "GEM Teleport: nearer than the action's min_radius";
    case -5: return "GEM Teleport: beyond the action's max_radius";
    case -6: return "GEM Teleport: the engine says the action does not apply to this unit";
    case -7: return "GEM Teleport: the engine refused the order";
    case -8: return "GEM Teleport: wrong thread";
    default: return "GEM Teleport: unknown answer";
    }
}
/* Log=2: why a jump unit does not jump at the enemy it looks at, once per change of reason per unit */
static void jump_why(jrec_t *r, const uint8_t *ent, const uint8_t *tgt, float d, int why, const char *txt)
{
    if (cfg_jump_log < 2 || r->why == why || g_jvlines >= 400) return;
    r->why = why; g_jvlines++;
    logf_("jump: [%u ms] unit %u (%p) -> enemy %u (%p) at %.0f: no jump - %s", now_ms(), *(const uint32_t *)(ent + 0xC0), (const void *)ent,
          *(const uint32_t *)(tgt + 0xC0), (const void *)tgt, d, txt);
}
/* jumps given at this enemy within TargetWindowMs, and the ones still queued */
static uint32_t jump_at_target(const uint8_t *tgt, uint32_t now)
{
    uint32_t n = 0, id = *(const uint32_t *)(tgt + 0xC0);
    for (int i = 0; i < NJLOG; i++) if (g_jlog[i].tgt == tgt && g_jlog[i].id == id && g_jlog[i].ms && (uint32_t)(now - g_jlog[i].ms) < cfg_jump_win) n++;
    for (int i = 0; i < NJPEND; i++) if (g_jpend[i].used && g_jpend[i].tgt == tgt) n++;
    return n;
}
/* the landing: what the fight-range poll would do for a unit with this enemy beside it (see the block comment) */
static void jump_follow(uint8_t *ent, jrec_t *r, uint32_t now)
{
    uint32_t age = now - r->jumped_ms;
    if (age < JUMP_FOLLOW_MIN) return;
    uint8_t *tgt = (uint8_t *)ref_ent(r->fref);
    const char *what; float d = tgt ? dist3(ent, tgt) : 0.0f;
    if (age > JUMP_FOLLOW_MAX) what = "given up: the unit was not free in time";
    else if (!tgt || !(tgt[0x30] & 0x04) || linked_raw(tgt) || is_down(tgt) || ignored_target(tgt)
             || tgt[0xDA8] == ent[0xDA8] || (core_not_ally && !core_not_ally((void *)ent, (void *)tgt))) what = "the enemy it jumped at is gone, down or no enemy any more";
    else {
        if (linked_raw(ent) || in_manual(ent)) return;                          /* still in the jump (tp_jetpack) */
        float pos[3] = { *(const float *)(ent + 0x74), *(const float *)(ent + 0x78), *(const float *)(ent + 0x7C) };
        if (g_tp_can && g_tp_can(ent, pos) == -2) return;                       /* GEM Teleport's order lock is still on */
        int inhand = vec_has(ent + cfg_enttags, g_ctagl, 1) == 1;
        if (is_down(ent)) what = "the jumper is down";
        else if (d > cfg_jump_fdist) what = "the enemy is beyond FollowDistance: left to the engine";
        else if (!cfg_charge || !may_melee(ent)) what = "no melee for this unit ([Charge] off or the AutoMeleeTag rule): left to the engine";
        else if (inhand) {
            unit_t *s = unit_of(ent, 1); s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;
            pend_push(ent, tgt, d, 0, 0, now); st_jump_follow++;
            what = "melee weapon in hand: charge / fight order queued";
        } else if (cfg_ad_on && has_melee(ent)) {
            unit_t *s = unit_of(ent, 1); s->ad_until = now + cfg_ad_hold; if (!s->ad_until) s->ad_until = 1;
            want_add(ent, tgt, now); dpend_push(ent, s, now); st_jump_follow++;
            what = "melee weapon on the belt: draw queued, then the fight order";
        } else what = "no melee weapon known: the engine's own weapon choice";
    }
    if (cfg_jump_log && g_jlines < 300) {
        g_jlines++;
        logf_("jump: [%u ms] unit %u (%p) landed %u ms after the order, enemy %u (%p) at %.0f: %s (follow-ups %u)", now, *(const uint32_t *)(ent + 0xC0),
              (void *)ent, age, tgt ? *(const uint32_t *)(tgt + 0xC0) : 0, (void *)tgt, d, what, st_jump_follow);
    }
    jrec_unfollow(r);
}
static void jump_push(jrec_t *r, uint8_t *ent, uint8_t *tgt, int veh, const float *xyz, float d, float len, float lead, uint32_t now)
{
    jpend_t *free_ = NULL;
    for (int i = 0; i < NJPEND; i++) {
        jpend_t *p = &g_jpend[i];
        if (p->used && p->unit == ent) {
            if (p->tgt == tgt || len >= p->len) return;                         /* already queued, at this enemy or a nearer landing */
            ref_free(p->tref); ref_make(p->tref, tgt);
            p->tgt = tgt; p->veh = veh; p->clock = now; p->dist = d; p->len = len; p->lead = lead; memcpy(p->xyz, xyz, sizeof p->xyz);
            return;
        }
        if (!p->used && !free_) free_ = p;
    }
    if (!free_) { jump_why(r, ent, tgt, d, 20, "the jump queue is full"); return; }
    ref_make(free_->uref, ent); ref_make(free_->tref, tgt);
    free_->unit = ent; free_->tgt = tgt; free_->veh = veh; free_->clock = now; free_->used = 1; free_->dist = d; free_->len = len; free_->lead = lead;
    memcpy(free_->xyz, xyz, sizeof free_->xyz);
    g_jpend_n++; st_jump_q++;
}
/* one (unit, enemy) pair of the enemy scan: queue a jump when every rule of the block comment holds */
static void jump_note(const uint8_t *ctx)
{
    uint8_t *ent = *(uint8_t *const *)(ctx + 8);
    const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
    if (g_jump_link != 1 || !g_tp_can || !g_tp_jump || !g_clock || !ent || !ti || !(ent[0x30] & 0x04)) return;
    if (!cfg_jump_player && player_owned(ent)) return;                          /* PlayerUnits=0: bots only */
    int leap = !cfg_jump_utag[0][0] || vec_has(ent + cfg_enttags, cfg_jump_utag, 1) != 1;
    if (leap && (!cfg_jump_ltag[0][0] || vec_has(ent + cfg_enttags, cfg_jump_ltag, 1) != 1)) return;   /* 0.1.48-g1 */
    const float jmin = leap ? cfg_jump_lmin : cfg_jump_min, jmax = leap ? cfg_jump_lmax : cfg_jump_max;
    const float jso = leap ? cfg_jump_lso : cfg_jump_so_inf, jlead = leap ? cfg_jump_llead : cfg_jump_lead;
    if (!g_refvt || !g_tagctor || !g_refinit || !g_setent || !g_refdtor || !g_tagdtor) return;   /* no weak refs (the charge finders) */
    uint8_t *tgt = *(uint8_t *const *)(ti + 0x18);
    if (!tgt || tgt == ent || !(tgt[0x30] & 0x02)) return;
    uint32_t now = *g_clock;
    jrec_t *r = jrec_of(ent, 1);
    if (r->follow && r->f_clk != now + 1) { r->f_clk = now + 1; jump_follow(ent, r, now); }
    if (r->seen == tgt && r->seen_clk == now + 1) return;                       /* this pair was judged at this clock value */
    r->seen = tgt; r->seen_clk = now + 1;
    if (r->retry_ms) { if ((int32_t)(r->retry_ms - now) > 0) return; r->retry_ms = 0; }
    if (linked_raw(ent)) return;                                                /* seated in a vehicle / on a gun */
    int veh = is_vehicle(tgt);
    if (veh ? !cfg_jump_veh : !cfg_jump_inf) return;
    if (!veh && linked_raw(tgt)) return;                                        /* crew and passengers are no landing spot */
    if (tgt[0xDA8] == ent[0xDA8]) return;
    if (is_down(tgt)) return;
    if (ignored_target(tgt) || (n_jump_ign && vec_has(tgt + cfg_enttags, cfg_jump_ign, n_jump_ign) == 1)) return;
    float ex = *(const float *)(ent + 0x74), ey = *(const float *)(ent + 0x78);
    float tx = *(const float *)(tgt + 0x74), ty = *(const float *)(tgt + 0x78), tz = *(const float *)(tgt + 0x7C);
    float de = dist3(ent, tgt);
    {   /* the 0.7.41 ghost test: the sensor record and the entity must be in the same place */
        float dx = ex - *(const float *)(ti + 0x28), dy = ey - *(const float *)(ti + 0x2C), dz = *(const float *)(ent + 0x7C) - *(const float *)(ti + 0x30);
        float d = sqrtf(dx * dx + dy * dy + dz * dz), gap = de > d ? de - d : d - de;
        if (cfg_ghost && gap > 300.0f && gap > 0.5f * d) { jump_why(r, ent, tgt, d, 5, "the entity is not where the sensor record has it"); return; }
    }
    float lx = 0.0f, ly = 0.0f, lead = 0.0f;
    if (jlead > 0.0f) {                                                         /* vehicles are only sampled here; humans by the hook as well */
        vel_note(tgt, now);
        const vel_t *v = vel_known(tgt, now);
        if (v) {
            float cap = 0.5f * sqrtf((tx - ex) * (tx - ex) + (ty - ey) * (ty - ey));
            lx = v->vx * jlead; ly = v->vy * jlead; lead = sqrtf(lx * lx + ly * ly);
            if (lead > cap && lead > 0.0f) { lx *= cap / lead; ly *= cap / lead; lead = cap; }
        }
    }
    float px = tx + lx, py = ty + ly, ux = ex - px, uy = ey - py, ul = sqrtf(ux * ux + uy * uy);
    float so = veh ? cfg_jump_so_veh : jso, len = ul - so;
    if (ul < 1.0f || len < jmin) { jump_why(r, ent, tgt, de, 6, "nearer than MinDistance"); return; }
    if (len > jmax) { jump_why(r, ent, tgt, de, 7, "beyond MaxDistance"); return; }
    float xyz[3] = { px + ux / ul * so, py + uy / ul * so, tz };
    if (xyz[0] * xyz[0] + xyz[1] * xyz[1] < 1.0f) return;                       /* the world origin is no goal (engine assert on a move there) */
    if (in_manual(ent)) return;                                                 /* direct control, SkipTags (tp_jetpack: in a jump), a jump just ordered */
    if (is_down(ent)) return;
    if (n_jump_cdtag && vec_has(ent + cfg_enttags, cfg_jump_cdtag, 1) == 1) {
        r->retry_ms = now + cfg_jump_retry; if (!r->retry_ms) r->retry_ms = 1;
        jump_why(r, ent, tgt, de, 1, "the unit carries CooldownTag"); return;
    }
    if (veh) {
        if (n_jump_vskip && vec_has(tgt + cfg_enttags, cfg_jump_vskip, n_jump_vskip) == 1) { jump_why(r, ent, tgt, de, 2, "the vehicle carries a VehicleSkipTags tag"); return; }
        if (core_def_has_prop) for (int i = 0; i < n_jump_vprop; i++)
            if (core_def_has_prop(tgt, cfg_jump_vprop[i])) { jump_why(r, ent, tgt, de, 3, "the vehicle's def has a VehicleSkipProps prop"); return; }
    }
    if (core_not_ally && !core_not_ally((void *)ent, (void *)tgt)) return;      /* own, ally or untargetable by the engine's live relation */
    if (cfg_jump_per && jump_at_target(tgt, now) >= cfg_jump_per) { jump_why(r, ent, tgt, de, 8, "MaxPerTarget jumps already went at this enemy"); return; }
    int c = g_tp_can(ent, xyz);
    if (c != 1) {
        r->retry_ms = now + cfg_jump_retry; if (!r->retry_ms) r->retry_ms = 1;
        jump_why(r, ent, tgt, de, 40 - c, jump_code_txt(c)); return;
    }
    jump_push(r, ent, tgt, veh, xyz, de, len, lead, now);
}
/* gem_melee 0.1.33: [Jump] for fauna (Alex, Dec 6 2026: bots teleport melee Terminators like the assault marines). Called by
 * chase's vehicle-brain tick (core_fauna_jump) with a melee-priority vehicle-class unit and its target entity: the rules of
 * jump_note without the human parts (no sensor record, no seat / direct-control test, no follow-up order: the unit's own brain
 * attacks after the landing). The unit must carry FaunaTag; the jump goes into the same queue and GEM Teleport 0.2.17 picks the
 * action that applies to the unit. Queued jumps are also given from here (another unit's brain tick, inside the quant). */
static void jump_flush(const uint8_t *scanning);
static void fauna_jump_note(uint8_t *ent, uint8_t *tgt, int wide)
{
    if (!cfg_jump_on || g_jump_link != 1 || !g_tp_can || !g_tp_jump || !g_clock || !ent || !tgt || tgt == ent) return;
    if ((ent[0x30] & 0x06) != 0x02 || !(tgt[0x30] & 0x02)) return;              /* a living vehicle-class unit, a living target */
    if (g_jpend_n) jump_flush(ent);
    if (!cfg_jump_ftag[0][0] || vec_has(ent + cfg_enttags, cfg_jump_ftag, 1) != 1) return;
    if (!cfg_jump_player && player_owned(ent)) return;                          /* PlayerUnits=0: bots only */
    if (!g_refvt || !g_tagctor || !g_refinit || !g_setent || !g_refdtor || !g_tagdtor) return;
    uint32_t now = *g_clock;
    jrec_t *r = jrec_of(ent, 1);
    if (r->seen == tgt && r->seen_clk == now + 1) return;
    r->seen = tgt; r->seen_clk = now + 1;
    if (r->retry_ms) { if ((int32_t)(r->retry_ms - now) > 0) return; r->retry_ms = 0; }
    if (jump_busy(ent)) return;
    int veh = is_vehicle(tgt);
    if (veh ? !cfg_jump_veh : !cfg_jump_inf) return;
    if (!veh && linked_raw(tgt)) return;
    if (tgt[0xDA8] == ent[0xDA8]) return;
    if (is_down(tgt)) return;
    if (ignored_target(tgt) || (n_jump_ign && vec_has(tgt + cfg_enttags, cfg_jump_ign, n_jump_ign) == 1)) return;
    float ex = *(const float *)(ent + 0x74), ey = *(const float *)(ent + 0x78);
    float tx = *(const float *)(tgt + 0x74), ty = *(const float *)(tgt + 0x78), tz = *(const float *)(tgt + 0x7C);
    float de = dist3(ent, tgt);
    float lx = 0.0f, ly = 0.0f, lead = 0.0f;
    if (cfg_jump_flead > 0.0f) {
        vel_note(tgt, now);
        const vel_t *v = vel_known(tgt, now);
        if (v) {
            float cap = 0.5f * sqrtf((tx - ex) * (tx - ex) + (ty - ey) * (ty - ey));
            lx = v->vx * cfg_jump_flead; ly = v->vy * cfg_jump_flead; lead = sqrtf(lx * lx + ly * ly);
            if (lead > cap && lead > 0.0f) { lx *= cap / lead; ly *= cap / lead; lead = cap; }
        }
    }
    float px = tx + lx, py = ty + ly, ux = ex - px, uy = ey - py, ul = sqrtf(ux * ux + uy * uy);
    float so = (veh || wide) ? cfg_jump_so_veh : cfg_jump_so_inf, len = ul - so;
    if (ul < 1.0f || len < cfg_jump_min) { jump_why(r, ent, tgt, de, 6, "nearer than MinDistance"); return; }
    if (len > cfg_jump_fmax) { jump_why(r, ent, tgt, de, 7, "beyond FaunaMaxDistance"); return; }
    float xyz[3] = { px + ux / ul * so, py + uy / ul * so, tz };
    if (xyz[0] * xyz[0] + xyz[1] * xyz[1] < 1.0f) return;
    if (n_jump_cdtag && vec_has(ent + cfg_enttags, cfg_jump_cdtag, 1) == 1) {
        r->retry_ms = now + cfg_jump_retry; if (!r->retry_ms) r->retry_ms = 1;
        jump_why(r, ent, tgt, de, 1, "the unit carries CooldownTag"); return;
    }
    if (veh) {
        if (n_jump_vskip && vec_has(tgt + cfg_enttags, cfg_jump_vskip, n_jump_vskip) == 1) { jump_why(r, ent, tgt, de, 2, "the vehicle carries a VehicleSkipTags tag"); return; }
        if (core_def_has_prop) for (int i = 0; i < n_jump_vprop; i++)
            if (core_def_has_prop(tgt, cfg_jump_vprop[i])) { jump_why(r, ent, tgt, de, 3, "the vehicle's def has a VehicleSkipProps prop"); return; }
    }
    if (core_not_ally && !core_not_ally((void *)ent, (void *)tgt)) return;
    if (cfg_jump_per && jump_at_target(tgt, now) >= cfg_jump_per) { jump_why(r, ent, tgt, de, 8, "MaxPerTarget jumps already went at this enemy"); return; }
    int c = g_tp_can(ent, xyz);
    if (c != 1) {
        r->retry_ms = now + cfg_jump_retry; if (!r->retry_ms) r->retry_ms = 1;
        jump_why(r, ent, tgt, de, 40 - c, jump_code_txt(c)); return;
    }
    jump_push(r, ent, tgt, 1, xyz, de, len, lead, now);                         /* veh = 1: no follow-up order */
}
/* give the queued jumps: only called from a weapon pick of the enemy scan (inside the quant); `scanning` is the unit whose scan it is */
static void jump_flush(const uint8_t *scanning)
{
    uint32_t now = *g_clock;
    for (int i = 0; i < NJPEND && g_jpend_n > 0; i++) {
        jpend_t *p = &g_jpend[i];
        if (!p->used || p->clock == now) continue;
        int stale = (uint32_t)(now - p->clock) > JUMP_STALE_MS;
        if (p->unit == scanning && !stale) continue;                            /* never during its own scan: a later pick of another unit gives it */
        uint8_t *u = (uint8_t *)ref_ent(p->uref), *t = (uint8_t *)ref_ent(p->tref);
        const char *drop = NULL; int c = 0;
        if (u != p->unit || t != p->tgt) drop = "the unit or the enemy is gone";
        else if (stale) drop = "no weapon pick of another unit came by in time";
        else if ((u[0x30] & 0x04) && (linked_raw(u) || in_manual(u))) drop = "the unit was seated or taken over since";   /* 0.1.33: humans only */
        else if (is_down(u) || is_down(t)) drop = "the unit or the enemy went down since";
        else if (n_jump_cdtag && vec_has(u + cfg_enttags, cfg_jump_cdtag, 1) == 1) drop = "the unit carries CooldownTag now";
        else if (u[0xDA8] == t[0xDA8] || (core_not_ally && !core_not_ally((void *)u, (void *)t))) drop = "no enemy any more";
        if (drop) {
            st_jump_drop++;
            if (cfg_jump_log >= 2 && g_jvlines < 400) { g_jvlines++; logf_("jump: [%u ms] queued jump of unit %p at enemy %p dropped: %s (dropped %u)", now, (void *)p->unit, (void *)p->tgt, drop, st_jump_drop); }
        } else {
            jrec_t *r = jrec_of(u, 1);
            c = g_tp_jump(u, p->xyz);
            if (c == 1) {
                st_jump_go++;
                r->jumped_ms = now ? now : 1; r->retry_ms = now + JUMP_BUSY_MS; if (!r->retry_ms) r->retry_ms = 1;
                jrec_unfollow(r);
                if (cfg_jump_follow && !p->veh) { ref_make(r->fref, t); r->follow = 1; r->f_clk = 0; }
                g_jlog[g_jlog_i].tgt = t; g_jlog[g_jlog_i].id = *(const uint32_t *)(t + 0xC0); g_jlog[g_jlog_i].ms = now ? now : 1; g_jlog_i = (g_jlog_i + 1) % NJLOG;
                g_jump_hold[g_jump_hold_i].unit = u; g_jump_hold[g_jump_hold_i].ms = now; g_jump_hold_i = (g_jump_hold_i + 1) % NJHOLD; g_jump_hold_last = now ? now : 1;
                for (int k = 0; k < NPEND; k++) if (g_pend[k].used && g_pend[k].unit == u) { ref_free(g_pend[k].uref); ref_free(g_pend[k].tref); g_pend[k].used = 0; }   /* its queued charge / draw would land behind the jump order */
                for (int k = 0; k < NDPEND; k++) if (g_dpend[k].used && g_dpend[k].unit == u) { ref_free(g_dpend[k].uref); g_dpend[k].used = 0; }
                want_drop(u);
                { unit_t *js = unit_of(u, 0); if (js) js->nr_until = js->gb_ms = 0; last_t *jl = last_of(u, 0); if (jl) { jl->sg_n = 0; jl->sg_rest = 0; } }   /* 0.1.53: he leaves the place he gave up at */
            } else {
                st_jump_ref++;
                r->retry_ms = now + cfg_jump_retry; if (!r->retry_ms) r->retry_ms = 1;
            }
            if (cfg_jump_log && g_jlines < 300) {
                g_jlines++;
                logf_("jump: [%u ms] unit %u (%p) -> enemy %u (%p, %s) at %.0f: landing (%.0f %.0f %.0f), jump length %.0f, lead %.0f: %s%s (jumps %u, refused %u, dropped %u)",
                      now, *(const uint32_t *)(u + 0xC0), (void *)u, *(const uint32_t *)(t + 0xC0), (void *)t, p->veh ? "vehicle" : "infantry", p->dist,
                      p->xyz[0], p->xyz[1], p->xyz[2], p->len, p->lead, c == 1 ? "ORDERED" : "REFUSED - ", c == 1 ? "" : jump_code_txt(c),
                      st_jump_go, st_jump_ref, st_jump_drop);
            }
        }
        ref_free(p->uref); ref_free(p->tref);
        p->used = 0; g_jpend_n--;
    }
}

/* 0.7.22 own tick. Alex's 0.7.21 heartbeat: ONE hook call in a whole session with a unit under an attack order - the engine
 * asks for a weapon so rarely there that nothing hanging off the hook (queue flushes, the order poll) ever ran. The dll now
 * ticks itself on the game's main thread: a WH_GETMESSAGE hook on the thread that owns the game window, woken by a posted
 * thread message every TickMs from the helper thread. The message pump runs between frames, the place the engine handles UI
 * clicks from (the melee toggle gives its take-item order from there). Interlock: the tick only acts on a thread the dll has
 * seen the engine use (the scan hook or a button click), and only while the sim clock advances. */
static int cfg_tick_on = 1;                /* [AutoDraw] Tick */
static uint32_t cfg_tick_ms = 100;         /* [AutoDraw] TickMs */
static volatile DWORD g_sim_tid, g_ui_tid;
static volatile LONG g_in_hook, g_in_tick, st_ticks, st_tick_wrongthread;
static DWORD g_tick_wall; static uint32_t g_tick_clock;
static int cfg_gate = 1;                   /* 0.7.35 [MeleeStance] ClientGate */
static volatile LONG g_gate_open;          /* 0.1.42: a weapon pick was seen in THIS battle (was: ever in this process, so a hosted
                                            * game played after a single-player battle left the gate open on the client) */
static volatile LONG st_tick_gated;
static volatile LONG64 st_tick_us;         /* 0.7.25: time spent in the tick's work, microseconds (heartbeat) */
static volatile LONG st_tick_us_max;
static void ms_tick(void)
{
    if (!cfg_tick_on || !g_clock || g_in_hook || g_in_tick) return;
    /* 0.7.35 client gate: the engine has not asked this process for one weapon pick = the simulation runs somewhere else (the
     * client of a hosted game: Alex's Nov 10 client log, hook calls 0, yet 19000 polls fed by 72000 order events cost 1.5 ms a
     * tick). Nothing the tick does can have an effect there. The first pick opens the gate for the rest of the session. */
    if (cfg_gate && !g_gate_open) { st_tick_gated++; return; }
    DWORD t = GetTickCount();
    if (t - g_tick_wall < cfg_tick_ms / 2) return;
    g_tick_wall = t;
    uint32_t now = *g_clock;
    if (!now || now == g_tick_clock) return;                    /* no mission running / paused */
    DWORD tid = GetCurrentThreadId();
    if (!g_sim_tid && !g_ui_tid) return;                        /* engine thread not seen yet */
    if (tid != g_sim_tid && tid != g_ui_tid) { st_tick_wrongthread++; return; }
    g_tick_clock = now;
    g_in_tick = 1; st_ticks++;
    LARGE_INTEGER q0, q1, qf; QueryPerformanceCounter(&q0);
    log_epoch(now);
    if (cfg_charge && g_addorder && g_ordstamp) charge_flush(NULL);
    if ((cfg_ad_on || cfg_veh_on) && g_addorder && g_ordstamp) autodraw_flush(NULL);
    order_poll(NULL, now);
    QueryPerformanceCounter(&q1); QueryPerformanceFrequency(&qf);
    LONG us = (LONG)((q1.QuadPart - q0.QuadPart) * 1000000 / qf.QuadPart);
    st_tick_us += us; if (us > st_tick_us_max) st_tick_us_max = us;
    g_in_tick = 0;
}
/* 0.7.23 frame hook. 0.7.22's message-pump tick never ran: the window thread (22432 in Alex's log) is not the engine thread
 * (32836: scan hook, button clicks and order events all arrive there). The engine thread is a worker loop (editor exe+0x93F80:
 * wait, `call [rax+8]`, signal, repeat) whose job is one frame (editor exe+0x40CAB0, the "main_loop" scopes), reached through a
 * vtable slot. That slot is found at run time from the engine thread's own stack, with no signature: the three outermost exe
 * return addresses are thread start / worker loop / frame function; the worker's must follow an indirect `call [reg+d8]`, and
 * the frame function's address must sit in exactly one pointer slot of the image with a vtable header before it. The slot is
 * then pointed at frame_hook: tick first (frame start, nothing being iterated), then the engine's function. */
typedef void *(__attribute__((ms_abi)) *frame_fn_t)(void *, void *, void *, void *);
static frame_fn_t g_frame_orig;
static volatile LONG g_frame_state;        /* 0 not tried, 1 hooked, 2 failed */
/* 0.7.24 export for the other GEM dlls (GEM Teleport 0.2.7 asked: it needs an engine-thread call every quant to notice the
 * jump cursor being cancelled): callbacks run once per quant on the engine thread, right after this dll's own tick, from the
 * quant hook (so only once that hook is installed: after the first enemy scan or order event of the session). Up to 4,
 * NULL / duplicates ignored, registration lock-free and allowed at any time. Callbacks must not give orders. */
typedef void (__attribute__((ms_abi)) *quant_cb_t)(void);
#define NQUANTCB 4
static void *volatile g_quant_cb[NQUANTCB];
static volatile int g_ms_guarded;  /* gem_melee: stance_set_guarded() */
__declspec(dllexport) __attribute__((ms_abi)) void gem_quant_listen(quant_cb_t cb)
{
    if (!cb) return;
    if (g_ms_guarded) {                                         /* gem_melee: an old gem_meleestance.dll runs the quant hook: pass the registration on (S19) */
        HMODULE m = GetModuleHandleA("gem_meleestance.dll");
        void (*fwd)(quant_cb_t) = m ? (void (*)(quant_cb_t))(void *)GetProcAddress(m, "gem_quant_listen") : NULL;
        if (fwd && (void *)fwd != (void *)gem_quant_listen) { fwd(cb); return; }
    }
    for (int i = 0; i < NQUANTCB; i++) if (g_quant_cb[i] == (void *)cb) return;
    for (int i = 0; i < NQUANTCB; i++)
        if (InterlockedCompareExchangePointer((void *volatile *)&g_quant_cb[i], (void *)cb, NULL) == NULL) {
            logf_("quant listeners: callback %p registered (slot %d of %d); live %s", (void *)cb, i + 1, NQUANTCB,
                  g_frame_state == 1 ? "now" : "once the quant hook is installed");
            return;
        }
}
static __attribute__((ms_abi, used, noinline)) void *frame_hook(void *a, void *b, void *c, void *d)
{
    core_on_quant();                                            /* gem_melee: core new-battle poll, then stance's flush check at quant start (S3) */
    if (g_clock && *g_clock && !(cfg_gate && !g_gate_open) && !g_in_hook && !g_in_tick && (GetCurrentThreadId() == g_sim_tid || GetCurrentThreadId() == g_ui_tid)) log_epoch(*g_clock);   /* ms_tick's tests, ms:1736 / 1740-1748 */
    ms_tick();
    for (int i = 0; i < NQUANTCB; i++) { quant_cb_t cb = (quant_cb_t)g_quant_cb[i]; if (cb) cb(); }
    return g_frame_orig(a, b, c, d);
}
static int ret_after_call(const uint8_t *r, int *indirect_d8)
{
    *indirect_d8 = 0;
    if (r[-5] == 0xE8) return 1;
    if (r[-6] == 0xFF && r[-5] == 0x15) return 1;
    if (r[-3] == 0xFF && (r[-2] & 0xF8) == 0x50) { *indirect_d8 = 1; return 1; }      /* call [reg+d8] */
    if (r[-2] == 0xFF && ((r[-1] & 0xF8) == 0xD0 || (r[-1] & 0xF8) == 0x10)) return 1;
    if (r[-6] == 0xFF && (r[-5] & 0xF8) == 0x90) return 1;
    return 0;
}
/* 0.1.42: in a campaign battle the first order can come while the mission still loads (sim clock 50), on the loading thread under
 * Core::eMainThread. That used to end the search for the whole session (9 of Alex's logs). Now such a thread is noted and skipped and
 * the next order / scan on another thread tries again, FRAME_TRIES in all. */
#define FRAME_TRIES 8
static volatile DWORD g_frame_bad[FRAME_TRIES]; static volatile LONG g_frame_nbad;
static int frame_bad_tid(DWORD tid) { for (LONG i = 0; i < g_frame_nbad && i < FRAME_TRIES; i++) if (g_frame_bad[i] == tid) return 1; return 0; }
static void frame_hook_try(void)
{
    if (!cfg_tick_on || g_frame_state || frame_bad_tid(GetCurrentThreadId())) return;
    if (InterlockedCompareExchange(&g_frame_state, 2, 0) != 0) return;                  /* 2 unless it succeeds */
    uint8_t *img = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(img + ((IMAGE_DOS_HEADER *)img)->e_lfanew);
    uint8_t *img_end = img + nt->OptionalHeader.SizeOfImage;
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    uint8_t *tlo = NULL, *thi = NULL;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!memcmp(sec[i].Name, ".text", 5)) { tlo = img + sec[i].VirtualAddress; thi = tlo + sec[i].Misc.VirtualSize; }
    if (!tlo) { logf_("tick: no .text section, frame hook off"); return; }
    volatile uintptr_t marker = 0;
    uintptr_t *sp = (uintptr_t *)(((uintptr_t)&marker + 7) & ~(uintptr_t)7), *base = (uintptr_t *)__readgsqword(0x08);
    uint8_t *ret[3] = { 0, 0, 0 }; int ind[3] = { 0, 0, 0 };                              /* [0] outermost */
    for (uintptr_t *p = base - 1; p >= sp; p--) {                                          /* from the stack base inwards */
        uint8_t *v = (uint8_t *)*p; int d8;
        if (v < tlo + 8 || v >= thi) continue;
        DWORD64 ib; if (!RtlLookupFunctionEntry((DWORD64)v, &ib, NULL)) continue;
        if (!ret_after_call(v, &d8)) continue;
        int n = !ret[0] ? 0 : !ret[1] ? 1 : 2;
        ret[n] = v; ind[n] = d8;
        if (n == 2) break;
    }
    if (!ret[2]) { logf_("tick: engine thread stack has fewer than 3 exe frames, frame hook off"); return; }
    DWORD64 ib = 0; RUNTIME_FUNCTION *rf = RtlLookupFunctionEntry((DWORD64)ret[2], &ib, NULL);
    uint8_t *fn = rf ? (uint8_t *)ib + rf->BeginAddress : NULL;
    if (!fn || !ind[1]) {
        logf_("tick: outer frames exe+0x%llX / exe+0x%llX / exe+0x%llX do not look like thread start / worker loop (indirect call %d) / frame function, frame hook off",
              (unsigned long long)(ret[0] - img), (unsigned long long)(ret[1] - img), (unsigned long long)(ret[2] - img), ind[1]);
        return;
    }
    uint8_t **slot = NULL; int hits = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
        uint8_t **a = (uint8_t **)(img + sec[i].VirtualAddress), **e = a + sec[i].Misc.VirtualSize / 8;
        if (!readable(a, (size_t)((uint8_t *)e - (uint8_t *)a))) continue;
        for (; a < e; a++) if (*a == fn) { slot = a; hits++; }
    }
    if (hits != 1 || slot[-2] < img || slot[-2] >= img_end) {
        logf_("tick: frame function exe+0x%llX has %d pointer slots (need 1 with a vtable header), frame hook off", (unsigned long long)(fn - img), hits);
        return;
    }
    /* the slot's class must be the engine's quant executor (Scene::eQuantExecutor in all three 1.067 exes: vt[1] = run one quant) */
    const char *cls = vt_name((void **)(slot - 1));
    if (!cls || !strstr(cls, "QuantExecutor")) {
        LONG nb = g_frame_nbad;
        logf_("tick: slot exe+0x%llX belongs to %s, not the quant executor (thread %lu, try %ld of %d)%s", (unsigned long long)((uint8_t *)slot - img), cls ? cls : "an unnamed class",
              GetCurrentThreadId(), nb + 1, FRAME_TRIES, nb + 1 < FRAME_TRIES ? ": tried again from another thread" : ", frame hook off");
        g_frame_bad[nb] = GetCurrentThreadId(); g_frame_nbad = nb + 1;                  /* only the thread that holds state 2 writes here */
        if (nb + 1 < FRAME_TRIES) InterlockedExchange(&g_frame_state, 0);
        return;
    }
    g_frame_orig = (frame_fn_t)(void *)fn;                     /* gem_melee: write through the core registry (expected = the frame function) */
    if (!core_patch_ptr(CORE_MOD_STANCE, "H2 quant executor slot", (void **)slot, fn, (void *)frame_hook, NULL)) {
        g_frame_orig = NULL;
        logf_("tick: cannot write the vtable slot (see the core patch table), frame hook off"); return;
    }
    g_frame_state = 1;
    logf_("tick: %s run-quant function exe+0x%llX (worker loop exe+0x%llX, thread start exe+0x%llX), vtable slot exe+0x%llX hooked: the dll ticks at the start of each quant on engine thread %lu",
          cls, (unsigned long long)(fn - img), (unsigned long long)(ret[1] - img), (unsigned long long)(ret[0] - img),
          (unsigned long long)((uint8_t *)slot - img), GetCurrentThreadId());
}
/* order events from GEM Teleport's GiveOrder hook, when that dll exports gem_order_listen (0.2.3+): the unit is put on the poll
 * list the moment it is given any order and the next tick polls at once. Nothing is ordered from inside the callback. */
static volatile LONG st_order_events;
static void order_event(void *entity, void *order)
{
    (void)order;
    uint8_t *e = (uint8_t *)entity;
    if (!e || g_in_tick || g_in_hook || !g_clock || !cfg_poll_on) return;
    if (!readable(e, 0xDB0) || !(e[0x30] & 0x04) || is_linked(e)) return;
    frame_hook_try();                                           /* 0.7.23: first call on the engine thread finds the frame function */
    if (!g_ui_tid && !frame_bad_tid(GetCurrentThreadId())) g_ui_tid = GetCurrentThreadId();   /* 0.1.42: never the loading thread */
    st_order_events++;
    if (cfg_gate && !g_gate_open) return;                       /* 0.7.35: see ms_tick (the quant hook above still goes in: other dlls' quant callbacks) */
    known_note(e, *g_clock);
    g_poll_last = 0;                                            /* poll on the next tick, not after PollMs */
}
/* 0.7.34 hook timing ([MeleeStance] HookTiming). The heartbeat timed the tick only; in Alex's Nov 10 hosted games the server
 * took 6700 MatchAmmo hook calls a second (24000 at the peak) and nothing said what one costs. Now: the dll's own time per
 * outermost hook call (QueryPerformanceCounter around the body, minus the time inside the engine's MatchAmmo it calls on),
 * the share of it spent in the order poll run from the scan, and the engine's share, all on the hb: line. Counter units
 * are kept raw and converted when the line is written. Cost: 4-6 counter reads a call (about 0.15 us). */
static int cfg_hooktime = 1;
static volatile LONG64 st_hook_qpc, st_orig_qpc, st_hpoll_qpc;
static volatile LONG st_hook_qpc_max, st_hook_timed;
static inline LONGLONG qpc_now(void) { LARGE_INTEGER q; QueryPerformanceCounter(&q); return q.QuadPart; }
static void *orig_timed(uint8_t *ctx)
{
    if (!cfg_hooktime) return g_orig(ctx);
    LONGLONG a = qpc_now();
    void *r = g_orig(ctx);
    st_orig_qpc += qpc_now() - a;
    return r;
}
/* gem_melee: the helper thread is the core's; this step runs every ~100 ms on it (was hb_thread's loop body, ms:1896-1928). No engine
 * calls. The Teleport link now runs whatever Log says; the hb: line still needs Log=1. */
static void stance_bg_step(void)
{
    static LONG last = -1, lastt = -1; static int lines = 0, listen = 0, tries = 0; static DWORD hbwall;
    if (!hbwall) hbwall = GetTickCount();
    if (!listen && tries < 600 && (++tries % 10) == 0) {    /* teleport loads after this dll: look for it for a minute */
        HMODULE m = GetModuleHandleA("gem_teleport.dll");
        void (*reg)(void (*)(void *, void *)) = m ? (void (*)(void (*)(void *, void *)))(void *)GetProcAddress(m, "gem_order_listen") : NULL;
        if (reg) { reg(order_event); listen = 1; logf_("orders: listening to GEM Teleport's GiveOrder hook (gem_order_listen)"); }
        else if (tries == 600) logf_("orders: no gem_order_listen export in gem_teleport.dll (0.2.3+): order poll only");
    }
    jump_bg_step();                                             /* gem_melee 0.1.31 */
    if (!cfg_log) return;
    if (GetTickCount() - hbwall < (lines < 400 ? 5000u : 60000u)) return;   /* 0.1.43: after 400 lines one a minute; it ended there, half an hour into a session */
    hbwall = GetTickCount();
    LONG all = st_hk_all, tk = st_ticks;
    if (all == last && tk == lastt) return;
    last = all; lastt = tk; lines++;
    int known = 0; for (int i = 0; i < NKNOWN; i++) if (g_known[i].used) known++;
    LONG mx = InterlockedExchange(&st_tick_us_max, 0);
    LARGE_INTEGER qf; QueryPerformanceFrequency(&qf);
    LONG hmx = InterlockedExchange(&st_hook_qpc_max, 0), hn = st_hook_timed;
    long long hq = st_hook_qpc, oq = st_orig_qpc, pq = st_hpoll_qpc, f = qf.QuadPart ? qf.QuadPart : 1;
    if (st_stare) logf_("hb stare: stares %u | steps %u, other enemy %u, rests %u, dropped %u | swings after a recovery %u", st_stare, st_stare_step, st_stare_other, st_stare_rest, st_stare_drop, st_stare_ok);   /* 0.1.49 */
    logf_("hb reach: not in sight %u, another floor %u, knife at a seated man refused %u | not put behind a move order %u, own order cancelled for the gun %u, noted orders gone %u | on his way: stood with a target %u (followers %u), knife picks refused %u",
          st_nosight, st_nolevel, st_seatknife, st_mv_skip, st_gb_own, st_mine_gone, st_way, st_way_follow, st_way_pick);   /* 0.1.57 */
    if (st_cs_call || st_cs_rng) logf_("hb close switch: battles with the range %u | asked %u: switched %u (attack orders %u), draws %u, not allowed %u, no melee weapon %u | blow orders replaced %u", st_cs_rng, st_cs_call, st_cs_go, st_cs_atk, st_cs_draw, st_cs_no, st_cs_none, st_no_blow);   /* 0.1.50 */
    if (st_vstare) logf_("hb stare vehicle: stares %u | steps %u, rests %u | swings after a step %u", st_vstare, st_vstare_step, st_vstare_rest, st_vstare_ok);   /* 0.1.49 */
    logf_("hb: [%u ms] hook calls %ld (scan %ld, humans %ld, human vs enemy human %ld, fast pass %ld, no-melee refused %ld, may-melee cache hits %ld) | frame hook %s, ticks %ld (gated %ld, wrong thread %ld; sim %lu ui %lu) polls %ld, order events %ld, units on the poll list %d | tick cost: %lld us total, %ld us average, %ld us worst since the last line"
          " | hook cost: %lld us total over %ld timed calls (%lld us of it the order poll), %lld ns average, %lld us worst since the last line; engine MatchAmmo %lld us total"
          " | blow ray: passed %u, through shield %u, blocked %u",
          g_clock ? *g_clock : 0, all, (LONG)st_hk_scan, (LONG)st_hk_human, (LONG)st_hk_enemy, (LONG)st_fast, (LONG)st_nomm, (LONG)st_mmc_hit,
          g_frame_state == 1 ? "ON" : g_frame_state == 2 ? "FAILED" : "not tried yet", tk, (LONG)st_tick_gated, (LONG)st_tick_wrongthread,
          (DWORD)g_sim_tid, (DWORD)g_ui_tid, (LONG)st_hk_polls, (LONG)st_order_events, known,
          (long long)st_tick_us, tk ? (LONG)(st_tick_us / tk) : 0, mx,
          hq * 1000000 / f, hn, pq * 1000000 / f, hn ? hq * 1000000000 / f / hn : 0, (long long)hmx * 1000000 / f, oq * 1000000 / f,
          st_ray_pass, st_ray_skip, st_ray_block);
    if (cfg_probe)
        for (int i = 1; i >= 0; i--)
            logf_("hb probe: %s attackers: picks past the ray %u, blows looked at %u, melee tag ok %u, not excluded %u, hand tag ok %u, angle ok %u, reach ok %u, blow chosen %u",
                  i ? "shielded" : "other", st_pk[i][0], st_pk[i][1], st_pk[i][2], st_pk[i][3], st_pk[i][4], st_pk[i][5], st_pk[i][6], st_pk[i][7]);
    sw_hb();                                                    /* 0.1.5: the re-aim counters, when they moved */
}
static void hook_leave(int *x) { (void)x; g_in_hook--; }
/* 0.7.35 fast pass. Most units in a match carry no melee weapon, and for them every branch below ends in "engine's choice":
 * the probe / button already said so (nomelee_until, NoMeleeMs) and nothing is pending. Such a pick goes to the engine after
 * the checks that concern the TARGET (ignored / downed) and the known-units upkeep (he is still somebody's enemy); scan_note,
 * the order-pick path, the direct-control test and ms_decide are skipped. A melee ammo candidate is never fast: that is how a
 * unit that picked a sword up is noticed (melee_known clears nomelee_until). [MeleeStance] FastPass */
static int fast_known_none(const uint8_t *ent)
{
    unit_t *s = unit_of(ent, 0);
    uint32_t now = *g_clock;
    if (!s || !s->nomelee_until || (int32_t)(s->nomelee_until - now) <= 0) return 0;
    if (s->probe_ms || s->blind_ms) return 0;
    if (s->ad_until && (int32_t)(s->ad_until - now) > 0) return 0;
    if (s->melee_until && (int32_t)(s->melee_until - now) > 0) return 0;
    return 1;
}
static int fast_nomelee(const uint8_t *ctx)
{
    if (!cfg_kcache || !cfg_enabled || !g_clock) return 0;
    const uint8_t *ammo = *(const uint8_t *const *)ctx, *ent = *(const uint8_t *const *)(ctx + 8);
    if (!ammo || !ent || !(ent[0x30] & 0x04)) return 0;
    /* 0.7.42: or a unit that may not melee (no stance, no AutoMeleeTag): the full path ends in "engine's choice" for every gun it
     * offers, whatever probe / hold state it may still have from a time it could melee (its melee candidates are never fast) */
    if (!fast_known_none(ent) && (!n_amtag || may_melee(ent))) return 0;
    if (vec_has(ammo + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags) != 0) return 0;
    return 1;
}
/* 0.7.42: a melee candidate against an IgnoreTargetTags target (the pick goes straight to the engine) of a human that may not
 * melee: refused there too ("whatever the target"); direct control / linked as in ms_decide */
static int nomm_cand(const uint8_t *ctx)
{
    if (!n_amtag || !cfg_enabled) return 0;
    const uint8_t *ammo = *(const uint8_t *const *)ctx, *ent = *(const uint8_t *const *)(ctx + 8);
    if (!ammo || !ent || !(ent[0x30] & 0x04) || is_linked(ent)) return 0;
    if (vec_has(ammo + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags) != 1) return 0;
    if (may_melee(ent) || in_manual(ent)) return 0;
    nomm_refused(ctx, " (an IgnoreTargetTags target)");
    return 1;
}

static void *ms_hook_body(uint8_t *ctx, uint8_t *ret);
__attribute__((used, ms_abi, noinline)) void *ms_hook(uint8_t *ctx)
{
    uint8_t *ret = (uint8_t *)__builtin_return_address(0);
    if (!cfg_hooktime || g_in_hook) return ms_hook_body(ctx, ret);          /* a nested call is inside the outer one's time */
    LONGLONG a = qpc_now(); LONG64 o0 = st_orig_qpc;
    void *r = ms_hook_body(ctx, ret);
    LONGLONG own = (qpc_now() - a) - (LONGLONG)(st_orig_qpc - o0);          /* the dll's part: not the engine's MatchAmmo */
    if (own < 0) own = 0;
    st_hook_qpc += own; st_hook_timed++;
    if (own > st_hook_qpc_max) st_hook_qpc_max = own > 0x7FFFFFFF ? 0x7FFFFFFF : (LONG)own;
    return r;
}
static __attribute__((noinline)) void *ms_hook_body(uint8_t *ctx, uint8_t *ret)
{
    int from_scan = g_clock && g_scan_lo && ret >= g_scan_lo && ret < g_scan_hi;
    g_in_hook++; int hook_guard __attribute__((cleanup(hook_leave), unused)) = 0;   /* 0.7.22: no tick inside the hook */
    if (from_scan && !g_sim_tid) g_sim_tid = GetCurrentThreadId();
    if (from_scan) frame_hook_try();                           /* 0.7.23 */
    if (g_clock) log_epoch(*g_clock);                          /* 0.7.35: before any per-unit state is read (was in scan_note only) */
    { const uint8_t *ru = *(const uint8_t *const *)(ctx + 8); if (ru && (ru[0x30] & 0x04)) reuse_check(ru); }   /* 0.1.43 */
    /* 0.7.35: with the quant hook in, ms_tick() flushes both queues and runs the order poll at the start of every quant, so the
     * hook no longer walks them on every pick (64 + 32 slots, each a weak-ref check); without it (hook not found) as before */
    int ticking = g_frame_state == 1 && cfg_tick_on;
    int fast = fast_nomelee(ctx);
    {   /* 0.7.28: a target the dll must ignore (hidden / melee_disabled / call-ins) -> the engine picks on its own */
        const uint8_t *iti = *(const uint8_t *const *)(ctx + 0x10);
        const uint8_t *itg = iti ? *(const uint8_t *const *)(iti + 0x18) : NULL;
        if (itg && (itg[0x30] & 0x02) && ignored_target(itg)) {
            st_hk_all++; st_tgt_ignored++; g_gate_open = 1;
            if (nomm_cand(ctx)) return NULL;                   /* 0.7.42 */
            return orig_timed(ctx);
        }
    }
    if (from_scan && cfg_charge && (!ticking || g_sm_defer)) { g_sm_defer = 0; g_flush_inquant = 1; charge_flush(*(uint8_t **)(ctx + 8)); g_flush_inquant = 0; }   /* gem_melee S25: a scan is inside the quant */
    if (from_scan && g_gb) gunback_flush(*(uint8_t **)(ctx + 8));                /* 0.1.52 */
    if (from_scan && (cfg_ad_on || cfg_veh_on)) { if (!ticking) autodraw_flush(*(uint8_t **)(ctx + 8)); if (!fast) scan_note(ctx); }
    if (from_scan && cfg_jump_on && g_jump_link == 1) { if (g_jpend_n) jump_flush(*(uint8_t **)(ctx + 8)); jump_note(ctx); }   /* gem_melee 0.1.31: [Jump], also on the fast pass */
    g_gate_open = 1; st_hk_all++; if (from_scan) st_hk_scan++;                  /* 0.7.21 heartbeat counters */
    {
        const uint8_t *he = *(const uint8_t *const *)(ctx + 8), *hti = *(const uint8_t *const *)(ctx + 0x10);
        if (he && (he[0x30] & 0x04)) {
            st_hk_human++;
            const uint8_t *ht = hti ? *(const uint8_t *const *)(hti + 0x18) : NULL;
            if (ht && (ht[0x30] & 0x04) && ht[0xDA8] != he[0xDA8]) st_hk_enemy++;
        }
    }
    if (from_scan && g_clock) {                                /* 0.7.18: remember the scanning unit; poll the ordered ones */
        uint8_t *su = *(uint8_t **)(ctx + 8);
        if (su && (su[0x30] & 0x04) && cfg_poll_on) known_note(su, *g_clock);
        const uint8_t *sti = *(const uint8_t *const *)(ctx + 0x10);              /* 0.7.19: the scan's target too - a unit on an */
        uint8_t *st = sti ? *(uint8_t *const *)(sti + 0x18) : NULL;              /* order never scans, but the enemy's scans see it */
        if (st && st != su && (st[0x30] & 0x04) && !linked_raw(st) && cfg_poll_on) known_note(st, *g_clock);
        if (st && st != su && (st[0x30] & 0x04)) vel_note(st, *g_clock);          /* gem_melee S24: position sample of every scanned human */
        if (su && st && st != su && (su[0x30] & 0x04) && (st[0x30] & 0x04) && !is_friend(su, st, "scan pair")) hostile_set(su[0xDA8], st[0xDA8]);   /* 0.7.24: an enemy scan's target is hostile (0.1.30: unless the engine says ally) */
        if (ticking) { }                                       /* 0.7.35: the tick polls */
        else if (cfg_hooktime) { LONGLONG pa = qpc_now(); order_poll(su, *g_clock); st_hpoll_qpc += qpc_now() - pa; }
        else order_poll(su, *g_clock);
    }
    if (!from_scan && cfg_log && g_rawlines < 40) {            /* 0.7.18: what reaches the hook from outside the scan, unfiltered */
        g_rawlines++;
        const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
        logf_("raw: [%u ms] hook call from exe+0x%llX: unit %p ti %p target %p", g_clock ? *g_clock : 0,
              (unsigned long long)(g_exe_lo && ret > g_exe_lo ? ret - g_exe_lo : 0), *(void **)(ctx + 8), (const void *)ti,
              ti ? *(void *const *)(ti + 0x18) : NULL);
    }
    if (!from_scan && g_clock && cfg_poll_on) {                /* 0.7.19: a unit seen picking a weapon for an order is polled too */
        uint8_t *ou = *(uint8_t **)(ctx + 8);
        if (ou && (ou[0x30] & 0x04) && !is_linked(ou)) known_note(ou, *g_clock);
    }
    int ord = !fast && !from_scan && order_pick(ctx, ret);     /* 0.7.17: an order's pick in fight range -> same path as the scan */
    if (ord) scan_note(ctx);
    if (cfg_down_on) {                                        /* downed (personage) target: no weapon is usable against it */
        const uint8_t *ti = *(const uint8_t *const *)(ctx + 0x10);
        const uint8_t *tg = ti ? *(const uint8_t *const *)(ti + 0x18) : NULL;
        if (tg && (tg[0x30] & 0x04) && vec_has(tg + cfg_enttags, cfg_downtag, 1) == 1) { st_down++; CORE_TRACE_PICK(CORE_MOD_STANCE, ctx, CORE_PICK_DOWNED); return NULL; }   /* gem_melee: R5 trace */
    }
    if (fast) { st_fast++; CORE_TRACE_PICK(CORE_MOD_STANCE, ctx, CORE_PICK_FAST); return orig_timed(ctx); }           /* 0.7.35; gem_melee: R5 trace */
    uint8_t ready = ctx[0x18];
    int d = ms_decide(ctx);
    CORE_NOTE_PICK(CORE_MOD_STANCE, ctx, d | (g_nm_ref ? CORE_PICK_NOMELEE : 0));    /* gem_melee: R4 verdict note (suspects only), R5 trace */
    CORE_TRACE_PICK(CORE_MOD_STANCE, ctx, d | (g_nm_ref ? CORE_PICK_NOMELEE : 0));
    void *r;
    if (d == REJECT) {
        if (g_nm_ref) return NULL;                             /* 0.7.42: a no-melee refusal, counted and logged as such (no-melee:) */
        st_reject++;
        if (cfg_log && g_lines < 40) {
            g_lines++;
            char nm[200];
            vec_str(*(uint8_t **)ctx + cfg_namtags + TAGS_VEC, nm, sizeof nm);
            logf_("stance: unit %p refused \"%s\" (refused %u, melee picks %u)", *(void **)(ctx + 8), nm, st_reject, st_allow);
        }
        return NULL;
    }
    if (d == MELEE) {
        if (cfg_lift_ready) ctx[0x18] = 1;
        float saved[3]; int shifted = adj_shift(ctx, saved);
        r = orig_timed(ctx);
        if (shifted) { float *pt = (float *)(*(uint8_t **)(ctx + 0x10) + 0x28); pt[0] = saved[0]; pt[1] = saved[1]; pt[2] = saved[2]; }
        ctx[0x18] = ready;
        if (r) {
            st_allow++;
            if (cfg_log && g_lines < 40) {
                g_lines++;
                char nm[200];
                vec_str(*(uint8_t **)ctx + cfg_namtags + TAGS_VEC, nm, sizeof nm);
                logf_("stance: unit %p takes \"%s\" (refused %u, melee picks %u)", *(void **)(ctx + 8), nm, st_reject, st_allow);
            }
        }
    } else {
        float vs[3]; int vsh = veh_shift(ctx, vs);                 /* gem_melee 0.1.10: a vehicle brain's melee ammo against a wide target */
        r = orig_timed(ctx);
        if (vsh) { float *pt = (float *)(*(uint8_t **)(ctx + 0x10) + 0x28); pt[0] = vs[0]; pt[1] = vs[1]; pt[2] = vs[2]; }
        if (r && g_gunwait) {                                      /* 0.1.57: a gun was picked: his gun works */
            unit_t *gs = unit_of(*(void **)(ctx + 8), 0);
            if (gs && gs->seat_ms && vec_has(*(const uint8_t *const *)ctx + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags) != 1) gs->seat_ms = 0;
        }
    }
    if ((from_scan || ord) && cfg_charge && r) charge_note(ctx, ready != 0, d == MELEE);
    return r;
}

/* ---------------------------------------------------------------- instant buttons on several units */
/* Vanilla runs an {instant} button only when exactly one selected unit can use it (GetActor). For actions with
 * {apply_to_all}, when GetActor finds none/several, run the vanilla ExecuteInstant once per eligible unit with
 * GetActor answering that unit (the action's vptr points at a copy of its vtable for the call), so each unit gets
 * exactly what a single-unit click gives it. */
typedef void  (*exinst_t)(void *action, void *list);
typedef void *(*getactor_t)(void *action, void *list);
typedef void *(*expand_t)(void *out, void *list);
typedef uint8_t (*canapply_t)(void *action, void *unit, void *zero);
static int cfg_multi = 1;
static exinst_t g_exinst;
static uint32_t g_off_apply, g_off_getactor, g_off_canapply;
static expand_t g_expand;
static void *g_cur_actor;
static uint32_t st_multi_clicks, st_multi_units;
#define VTCOPY 64
static struct { void **orig; void **copy; } g_vtc[16];

__attribute__((used, ms_abi)) void *ms_getactor_cur(void *action, void *list) { (void)action; (void)list; return g_cur_actor; }

static void **vt_copy(void **vt)
{
    for (int i = 0; i < 16; i++) if (g_vtc[i].orig == vt) return g_vtc[i].copy;
    for (int i = 0; i < 16; i++)
        if (!g_vtc[i].orig) {
            void **c = (void **)VirtualAlloc(NULL, VTCOPY * 8, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!c) return NULL;
            memcpy(c, vt, VTCOPY * 8);
            c[g_off_getactor / 8] = (void *)ms_getactor_cur;
            g_vtc[i].orig = vt; g_vtc[i].copy = c;
            return c;
        }
    return NULL;
}

/* Draw the melee weapon when the stance turns ON: melee_toggle.set has {item "melee"} {item_in_box} and
 * {item "melee"}; for a unit being switched on (not tagged with the stance tags) that does not hold a melee weapon (no
 * charge tag), the dll gives it the engine's take-item order for the action's {item} tags (Order::eTakeItem, the order
 * `{take_item}` builds: the held item already matches = done, else the first matching inventory item goes TakeToRight)
 * + AddOrder(unit, order, {1, stamp}). 0.6.3 ran the action's {instructions} through CreateOrder instead, but
 * eCustomActionOrder first checks the click target (action vt+0x58: no {target} = fails) and silently drops itself.
 * Button name = std::string at action+0x60 (confirmed in game). */
typedef void *(*pickctor_t)(void *buf);
static pickctor_t g_pickctor;
static uint32_t g_off_item;
/* ---------------------------------------------------------------- 0.7.1 reload cancel */
/* Order::eTakeItem::Update (game exe+0x8EA920) keeps waiting while Human::InventoryBusy (exe+0x7CCEB0: the human's inventory
 * op list [ops+0x80..0x88] is not empty); a running reload is such an op (the magazine transfer, eInventoryTransferCommand),
 * so a melee draw given mid-reload stood until the reload ended (Alex: "they get stuck holding the weapon"). Before a draw
 * the dll calls Human::CancelInventoryOps (exe+0xB67C30: brain event 0x707, then Inventory::CancelAll exe+0x7CABB0 on
 * Human::InvOps exe+0x7CCD50; the host sends eInventoryTransferCancelCommand) unless the weapon in hand (GetCurrentWeapon
 * exe+0x806340 on the holder at human+0xDD8, params +0x98, tags +0xEC8) carries one of [ReloadCancel] KeepTags. */
typedef int   (*invbusy_t)(const void *human);
typedef void  (*invcancel_t)(void *unused, void *human);
typedef void *(*curweap_t)(void *holder);
static invbusy_t   g_invbusy;
static invcancel_t g_invcancel;
static curweap_t   g_curweap;
static int  cfg_rc_on = 1, n_keep = 12, g_rclines;
static char cfg_keep[MAXT][TLEN] = { "mgun", "hmg_shell", "stubber", "lascannon", "plasmacannon", "sm_weapon_plasmacannon",
                                     "sm_weapon_heavybolter", "rocketlauncher", "heavy_flamethrower", "grenadelauncher", "at_rifle", "ogryn_weapon" };
static uint32_t st_rc_cancel, st_rc_keep;

static int reload_cancel(uint8_t *u)
{
    if (!cfg_rc_on || !g_invbusy || !g_invcancel || !u || !(u[0x30] & 0x04)) return 0;
    if (!g_invbusy(u)) return 0;
    const uint8_t *w = g_curweap ? (const uint8_t *)g_curweap(*(void **)(u + 0xDD8)) : NULL;
    const uint8_t *prm = w ? *(const uint8_t *const *)(w + 0x98) : NULL;
    /* 0.7.5 gated the cancel on the weapon's reload record (weapon+0xB0, +0x10 start clock != 0) because InventoryBusy was true
     * for every toggled unit at once (0.7.4 log). Wrong: 0.7.5 log, a reloading unit was "left alone" four times and never drew
     * (eWeaponPreload::Update also waits on the record's +0x14 flag bits 0x14, which that gate ignored). 0.7.7: cancel whenever
     * the inventory is busy, as 0.7.4 did (swaps worked), and only LOG what the record says (flags / start clock) for the next read. */
    const uint8_t *rb = w ? *(const uint8_t *const *)(w + 0xB0) : NULL;
    uint32_t rflags = rb ? rb[0x14] : 0, rstart = rb ? *(const uint32_t *)(rb + 0x10) : 0;
    if (!g_rc_force && prm && n_keep && vec_has(prm + cfg_ammotags + TAGS_VEC, cfg_keep, n_keep) == 1) {
        st_rc_keep++;
        if (cfg_log && g_rclines < 40) { g_rclines++; logf_("reload: [%u ms] unit %p keeps its reload (held weapon has a KeepTags tag) (cancelled %u, kept %u)", now_ms(), (void *)u, st_rc_cancel, st_rc_keep); }
        return 0;
    }
    g_invcancel(NULL, u);
    st_rc_cancel++;
    if (cfg_log && g_rclines < 40) { g_rclines++; logf_("reload: [%u ms] unit %p inventory ops cancelled before the melee draw (weapon reload record: flags 0x%02X start %u) (cancelled %u, kept %u)", now_ms(), (void *)u, rflags, rstart, st_rc_cancel, st_rc_keep); }
    return 1;
}
/* 0.7.26: name words of the weapon in hand (its stuff name Tags, like an ammo's): the take-item {item} words that bring it back */
static int held_weapon_name(uint8_t *u, char *out, size_t cap)
{
    out[0] = 0;
    if (!g_curweap || !u || !*(void **)(u + 0xDD8)) return 0;
    const uint8_t *w = (const uint8_t *)g_curweap(*(void **)(u + 0xDD8));
    const uint8_t *prm = w ? *(const uint8_t *const *)(w + 0x98) : NULL;
    if (!prm || !readable(prm + cfg_namtags + TAGS_VEC, 16)) return 0;
    vec_str(prm + cfg_namtags + TAGS_VEC, out, cap);
    return out[0] != 0;
}
/* 0.1.50 (knives for every guardsman, Dec 25 2026): a man drawn for while a repair kit, a bandage or nothing is in his hand had no gun
 * to go back to and kept the blade. The order poll notes the gun in every listed man's hand (once a second); the draw takes the
 * weapon in hand when it is a gun, else that note. A blade, a grenade or a mine is never "the gun". */
static int gun_in_hand(uint8_t *u, char *out, size_t cap)
{
    static char no[5][TLEN] = { "melee", "grenade", "mine", "throwable", "thrower" };   /* 0.1.51: "thrower hand" = the hand that holds a grenade */
    if (!held_weapon_name(u, out, cap)) return 0;
    const uint8_t *w = (const uint8_t *)g_curweap(*(void **)(u + 0xDD8));
    const uint8_t *prm = w ? *(const uint8_t *const *)(w + 0x98) : NULL;
    if (prm && vec_has(prm + cfg_ammotags + TAGS_VEC, no, 5) != 1) return 1;
    out[0] = 0;
    return 0;
}
static void gun_seen(uint8_t *u, uint32_t now)
{
    unit_t *s = unit_of(u, 0); char gn[72];
    if (!s || (s->last_gun_ms && (uint32_t)(now - s->last_gun_ms) < 1000)) return;
    if (!gun_in_hand(u, gn, sizeof gn)) return;
    memcpy(s->last_gun, gn, sizeof s->last_gun); s->last_gun_ms = now ? now : 1;
}
static int gun_for_back(uint8_t *u, char *out, size_t cap)
{
    if (gun_in_hand(u, out, cap)) return 1;
    const unit_t *s = unit_of(u, 0);
    if (!s || !s->last_gun[0]) return 0;
    snprintf(out, cap, "%s", s->last_gun); st_gun_mem++;
    return 1;
}
/* item tags for a weapon name, built once per name with the engine's TagContainer (as melee_tags) and kept for the session */
#define NGUNTC 128                        /* gem_melee S22: was 32; the toggle's switch-off click adds names too */
static struct { char name[72]; uint8_t *tc; } g_guntc[NGUNTC];
static int n_guntc;
static void *gun_tags(const char *name)
{
    for (int i = 0; i < n_guntc; i++) if (!strcmp(g_guntc[i].name, name)) return g_guntc[i].tc;
    if (n_guntc >= NGUNTC || !g_tcctor || !g_tcfromstr || !name[0]) return NULL;
    uint8_t *tc = (uint8_t *)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!tc) return NULL;
    snprintf(g_guntc[n_guntc].name, sizeof g_guntc[n_guntc].name, "%s", name);
    const char *keep = g_guntc[n_guntc].name; size_t n = strlen(keep);
    g_tcctor(tc);
    __attribute__((aligned(16))) uint8_t str[0x20];                 /* MSVC std::string: inline up to 15 chars, else a pointer */
    memset(str, 0, sizeof str);
    if (n < 16) { memcpy(str, keep, n); *(uint64_t *)(str + 0x18) = 15; }
    else { *(const char **)str = keep; *(uint64_t *)(str + 0x18) = n; }
    *(uint64_t *)(str + 0x10) = n;
    g_tcfromstr(tc, str, ' ');
    char got[200]; vec_str(tc + TAGS_VEC, got, sizeof got);
    if (cfg_log) logf_("ranged: item tags built for \"%s\": \"%s\"", keep, got);
    g_guntc[n_guntc].tc = got[0] ? tc : NULL;
    return g_guntc[n_guntc++].tc;
}
/* 0.7.26 back to the gun (Alex's 0.7.25 test: after the fight he ordered an attack on enemies 8-18 m away and the unit ran at
 * them with the knife - an attack order uses whatever is in hand). A unit whose melee weapon the dll drew, not in melee
 * stance, with nobody in fight range, gets a take-item order for the gun it held before: at once when it has an attack order
 * on a far enemy (atk_tgt; that order is dropped so the take-item runs first, and given back when the knife is away), else
 * HoldMs after the last enemy in range. 1 = ordered. */
static int gun_order(uint8_t *u, unit_t *s, uint32_t now, uint8_t *atk_tgt, uint32_t flags);
static int ranged_back(uint8_t *u, uint32_t now, uint8_t *atk_tgt)
{
    unit_t *s = unit_of(u, 0);
    if (!s || !s->gun[0] || tag_stance(u)) return 0;
    if (vec_has(u + cfg_enttags, g_ctagl, 1) != 1) {                             /* melee weapon not in hand */
        if (!auto_active(u) && (uint32_t)(now - s->ad_draw_ms) > 5000) { s->gun[0] = 0; s->auto_drawn = 0; }   /* and no draw running: he is on a gun again */
        return 0;
    }
    if (!atk_tgt && (uint32_t)(now - s->fr_ms) < cfg_ad_hold) return 0;         /* an enemy was in range a moment ago */
    if (s->gun_ms && (uint32_t)(now - s->gun_ms) < 2500) return 0;              /* one order per swap */
    /* 0.1.56 (test_knives_a, Dec 26 2026): the dll's own attack order on a man who got away never ends and the take-item stood behind it
     * (up to 12 orders deep, knife in hand): that order goes, at the next scan. No scan by the next try: appended, as before. */
    if (!atk_tgt && cfg_replace && !s->gb_try && is_mine(u, front_order(u))) {
        s->gb_try = 1; s->gb_ms = s->gun_ms = now ? now : 1; g_gb = 1; st_gb_own++;
        if (cfg_log && g_gblines < 30) { g_gblines++; logf_("ranged: [%u ms] unit %p nobody in fight range, the dll's own order still in front: it goes at the next scan (%u so far, fight orders not put behind a move order %u)", now, (void *)u, st_gb_own, st_mv_skip); }
        return 1;
    }
    return gun_order(u, s, now, atk_tgt, 1);
}
static int gun_order(uint8_t *u, unit_t *s, uint32_t now, uint8_t *atk_tgt, uint32_t flags)
{
    st_gun_try++;
    void *tags = g_takeitem ? gun_tags(s->gun) : NULL;
    if (!tags) return 0;
    s->gb_try = 0; s->gun_ms = now ? now : 1; s->ad_until = 0;                                 /* 0.1.51: auto_drawn stays until the blade is away: cleared here, the next scan sent him on a far charge (MaxDistance 2000) in front of the take-item */
    if (atk_tgt && want_add_k(u, atk_tgt, now, 1) && g_invcancel) g_invcancel(NULL, u);   /* 0.1.57: his order goes only when it is noted */
    uint32_t params[2] = { flags, *g_ordstamp };
    void *o = g_takeitem(tags), *ok = o ? g_addorder(u, o, params) : NULL;
    if (ok) st_gun_draw++;
    if (cfg_log && g_rblines < 60) { char qi[160]; g_rblines++; logf_("ranged: [%u ms] unit %p nobody in fight range%s: take-item order for \"%s\" %s | unit now has %s (re-draws %u, kept for an enemy in range %u)", now, (void *)u, atk_tgt ? " and an attack order on a far enemy" : flags == 5 ? " he can get at (his own order cancelled)" : "", s->gun, ok ? "added" : "REFUSED", queue_info(u, qi, sizeof qi), st_gun_draw, st_gun_kept); }
    return ok != NULL;
}
/* 0.1.52: the men [Stare] gave up for get the gun now. The take-item stood behind the dll's own attack / step order at the enemy he cannot
 * reach (old log: 18 s, 9 orders deep), so that order is cancelled (flags 5). Only from another unit's weapon-pick scan, as charge_flush:
 * a cancel belongs inside the quant. No scan within 3 s: ranged_back's appended order is all he gets. */
static void gunback_flush(const uint8_t *scanning)
{
    uint32_t now = *g_clock; int left = 0;
    if (!g_addorder || !g_ordstamp) return;
    g_gb = 0;
    for (int i = 0; i < NKNOWN; i++) {
        known_t *k = &g_known[i];
        if (!k->used) continue;
        uint8_t *u = (uint8_t *)ref_ent(k->ref);
        if (!u || u != k->unit || !readable(u, 0xDE0)) continue;
        unit_t *s = unit_of(u, 0);
        if (!s || !s->gb_ms) continue;
        if ((uint32_t)(now - s->gb_ms) > 3000) { s->gb_ms = 0; continue; }
        if (u == scanning) { left = 1; continue; }
        s->gb_ms = 0;
        if (!s->gun[0] || is_linked(u) || in_manual(u) || vs_state(u) || tag_stance(u) || vec_has(u + cfg_enttags, g_ctagl, 1) != 1
            || is_down(u)) continue;
        uint32_t fl = 1;
        if (is_mine(u, front_order(u))) { stop_flags(u); fl = cfg_replace ? 5 : 1; }   /* 0.1.56: 5 also when the last noted order has gone and an older one of the dll's is in front */
        gun_order(u, s, now, NULL, fl);
    }
    if (left) g_gb = 1;
}
/* 0.7.17: the weapon in hand carries a [ReloadCancel] KeepTags tag (heavy weapon) */
static int holds_keep_weapon(uint8_t *u)
{
    if (!g_curweap || !n_keep || !u || !*(void **)(u + 0xDD8)) return 0;
    const uint8_t *w = (const uint8_t *)g_curweap(*(void **)(u + 0xDD8));
    const uint8_t *prm = w ? *(const uint8_t *const *)(w + 0x98) : NULL;
    return prm && vec_has(prm + cfg_ammotags + TAGS_VEC, cfg_keep, n_keep) == 1;
}

static char cfg_drawbtn[TLEN] = "melee_toggle";
static int cfg_draw = 1, g_names_logged, g_dlines;
/* 0.7.13: every log cap counted per game process; Alex's Nov 8 log spent all 200 charge + 200 held lines in the first mission and the
 * later ones (the "units aren't charging" test) left nothing. The caps now restart when the sim clock goes backwards (a new mission). */
static uint32_t g_epoch_last;
/* 0.7.31: every per-mission unit table is wiped when a new mission starts. Alex's Nov 9 3v3: the dedicated server crashed one
 * second after "Exit game mode" (ACCESS_VIOLATION in order_poll's nearest-enemy loop, +0x5ce3 in 0.7.30): the battle scene is
 * freed as a whole, the engine never clears our weak refs then (ref+8 stays 1), so 6 dead units were still "live" on the poll
 * list. Plain memset, no ref_free: the refs' entities and ref lists went with the old scene.
 * 0.7.37: not always. A player's Nov 12 conquest crash (second battle of the session, 11.6 min in, 0.7.33; game exe+0x7E6F6B,
 * read at 8): an entity told its listed refs about an event and one of them was g_known[206].ref with every byte 0, vtable
 * included. Only this wipe leaves a registered ref like that, so it ran after a ref had been made on an entity of the NEW
 * mission (order events and button clicks reach known_note() without passing log_epoch(), and the tick's own log_epoch() sits
 * behind its throttles). Every ref in use now goes through ref_free() first: one its entity still lists is unlinked, one whose
 * entity went with the old scene is zeroed with no unlink (the 0.7.33 test). Without the list offset that test cannot be made
 * and RefDtor on a freed entity is the 0.7.33 crash, so then the tables are only wiped, as before. */
static uint32_t st_flush_refs;
static void flush_ref(uint8_t *ref) { st_flush_refs++; ref_free(ref); }
static void mission_flush(void)
{
    if (g_reflist_off && g_refdtor && g_tagdtor) {
        for (int i = 0; i < NPEND; i++) if (g_pend[i].used) { flush_ref(g_pend[i].uref); flush_ref(g_pend[i].tref); }
        for (int i = 0; i < NLAST; i++) if (g_last[i].has_ref) flush_ref(g_last[i].tref);
        for (int i = 0; i < NDPEND; i++) if (g_dpend[i].used) flush_ref(g_dpend[i].uref);
        for (int i = 0; i < NKNOWN; i++) if (g_known[i].used) flush_ref(g_known[i].ref);
        for (int i = 0; i < NWANT; i++) if (g_want[i].used) { flush_ref(g_want[i].uref); flush_ref(g_want[i].tref); }
    }
    memset(g_seen, 0, sizeof g_seen);
    memset(g_unit, 0, sizeof g_unit);
    memset(g_pend, 0, sizeof g_pend);
    memset(g_last, 0, sizeof g_last);
    memset(g_dpend, 0, sizeof g_dpend);
    memset(g_known, 0, sizeof g_known);
    memset(g_kcache, 0, sizeof g_kcache);
    memset(g_rc, 0, sizeof g_rc); memset(g_rl, 0, sizeof g_rl);                     /* 0.1.57 */
    memset(g_mmc, 0, sizeof g_mmc);                                                 /* 0.7.42: the clock restarts, a new entity may reuse an address */
    memset(g_vc, 0, sizeof g_vc);                                                   /* gem_melee 0.1.11: the same for the tag-scan cache */
    memset(g_want, 0, sizeof g_want);
    memset(g_mine, 0, sizeof g_mine);
    memset(g_ids, 0, sizeof g_ids);                                                 /* 0.1.43 */
    memset(g_hostile, 0, sizeof g_hostile);
    memset(g_vel, 0, sizeof g_vel);                                                 /* gem_melee 0.1.21: the lead samples and the per-mission line budgets too */
    g_swlines = g_smlines = g_leadlines = g_reflines = 0;
    g_poll_last = 0;
    g_gate_open = 0;                                                                /* 0.1.42: the first pick of the new battle opens it */
    jump_reset();                                                                   /* gem_melee 0.1.31 */
}
static uint32_t g_core_seen, st_epoch_flushes; static int g_core_init;   /* gem_melee: core new-battle counter last acted on */
static void log_epoch(uint32_t now)
{
    uint32_t ce = core_epoch_poll(CORE_MOD_STANCE);             /* gem_melee: reads the core clock itself; `now` stays stance's own */
    if (!g_core_init) { g_core_init = 1; g_core_seen = ce; }    /* first call: no earlier battle is held, no core flush */
    int own = g_epoch_last && now + 5000 < g_epoch_last;        /* ms:2274, unchanged rule */
    if (own || ce != g_core_seen) {
        if (!own && cfg_log) logf_("flush for core new battle %u (own rule did not fire)", ce);
        mission_flush();
        g_pclines = g_xlines = g_vfreelines = g_ghostlines = 0;                    /* 0.7.39 */
        g_nmlines = 0;                                                             /* 0.7.42 */
        g_frlines = 0;                                                             /* gem_melee 0.1.30 */
        g_deadlines = g_downlines = 0;                                             /* gem_melee 0.1.41-g6 */
        g_starelines = g_vstarelines = g_cslines = g_gblines = g_rblines = g_reachlines = g_reachyes = g_waylines = 0;                                                          /* 0.1.49 */
        g_lines = g_clines = g_hlines = g_vlines = g_vreflines = g_adjlines = g_adlines = g_rclines = g_dlines = g_mlines = g_mdiag = g_seenlines = g_addiag = g_plines = g_skiplines = g_olines = g_rawlines = g_polllines = g_ovtlines = g_rblines = g_reflines = 0;
        if (cfg_log) logf_("--- clock %u -> %u: new mission, log line caps reset, unit tables cleared (%u weak refs released, %u of them stale so far)", g_epoch_last, now, st_flush_refs, st_ref_stale);
        st_epoch_flushes++;                                     /* gem_melee: stance_epoch_probe */
    }
    g_core_seen = ce;                                           /* gem_melee */
    g_epoch_last = now;
}
/* gem_melee: test-only entry (gem_melee_itest --epoch case 7, S3 / CS-3), never called in the dll: one frame_hook call with a fake
 * engine frame function (ms_abi), stance's clock pointer at clk, the client gate open and the tick off (ms_tick returns at once), on
 * a thread that is (sim = 1) or is not (sim = 0) stance's engine thread; every static it sets is restored; returns stance's flushes */
uint32_t stance_test_frame(volatile uint32_t *clk, void *orig, int sim)
{
    volatile uint32_t *c0 = g_clock; frame_fn_t f0 = g_frame_orig; int g0 = cfg_gate, t0 = cfg_tick_on; DWORD s0 = g_sim_tid, u0 = g_ui_tid;
    g_clock = clk; g_frame_orig = (frame_fn_t)orig; cfg_gate = 0; cfg_tick_on = 0; g_sim_tid = GetCurrentThreadId() + (sim ? 0 : 1); g_ui_tid = 0;
    frame_hook(NULL, NULL, NULL, NULL);
    g_clock = c0; g_frame_orig = f0; cfg_gate = g0; cfg_tick_on = t0; g_sim_tid = s0; g_ui_tid = u0;
    return st_epoch_flushes;
}
static uint8_t *g_draw_action;                 /* the melee_toggle action, remembered from its first click (actions live for the whole session) */
static uint32_t st_draws, st_draw_drop, st_draw_wait;
#define OFF_BUTTONNAME  0x60

static int is_draw_action(uint8_t *action)
{
    if (!cfg_draw || !g_takeitem || !g_ordstamp || !g_addorder) return 0;
    size_t n; const char *s = str_get(action + OFF_BUTTONNAME, &n);
    if (s && eq_ci(s, n, cfg_drawbtn)) {
        if (cfg_log && !g_names_logged) { g_names_logged = 1; logf_("draw: toggle action %p found (button \"%.*s\", {item} tags +0x%X)", (void *)action, (int)n, s, g_off_item); }
        g_draw_action = action; return 1;
    }
    return 0;
}
/* 0.7.19: 1 = the melee_toggle button applies to this unit (it carries a melee item), 0 = it does not, -1 = unknown (the action is
 * only known after its first click in the session, or the CanApply slot was not found) */
static int melee_by_button(const void *u)
{
    if (!g_draw_action || !g_off_canapply || !u) return -1;
    void **vt = *(void ***)g_draw_action;
    if (!vt) return -1;
    canapply_t can = (canapply_t)vt[g_off_canapply / 8];
    return can(g_draw_action, (void *)u, NULL) ? 1 : 0;
}
static int wants_draw(const uint8_t *u)
{
    return u && (u[0x30] & 0x04) && vec_has(u + cfg_enttags, g_tagl, n_tagl) != 1 && vec_has(u + cfg_enttags, g_ctagl, 1) != 1;
}
/* 1 = a take-item order was added, 0 = skipped (linked, cooldown) or refused. Re-adding the order restarts the take
 * (stage 0 clears the running take op), so a unit gets at most one per DrawCooldownMs. */
static int draw_melee(uint8_t *action, void **vt, uint8_t *u)
{
    (void)vt;
    if (!g_takeitem || !g_addorder || !u || is_linked(u)) return 0;
    /* 0.7.26: a unit another dll is driving (SkipTags, e.g. mid jetpack jump): no draw now. The reload cancel below drops the
     * unit's orders (CancelInventoryOps = brain vt+0x98, mask 0x707), which would kill the running jump order. */
    if (n_skiptags && vec_has(u + cfg_enttags, cfg_skiptags, n_skiptags) == 1) return 0;
    uint32_t now = g_clock ? *g_clock : 0;
    last_t *l = now ? last_of(u, 1) : NULL;
    if (l && l->draw_ms && (uint32_t)(now - l->draw_ms) < cfg_draw_cd) { st_draw_wait++; return 0; }
    reload_cancel(u);                                        /* 0.7.1: a running reload would hold the take-item order */
    void *o = g_takeitem(action + g_off_item);
    uint32_t params[2] = { 1, *g_ordstamp };
    void *ok = o ? g_addorder(u, o, params) : NULL;
    if (ok) { st_draws++; if (l) l->draw_ms = now; } else st_draw_drop++;
    if (cfg_log && g_dlines < 40) {
        g_dlines++;
        logf_("draw: [%u ms] unit %p take-item order %p %s (draws %u, refused %u, waited %u)", now, (void *)u, o, ok ? "added" : "REFUSED by AddOrder", st_draws, st_draw_drop, st_draw_wait);
    }
    return ok != NULL;
}

/* gem_melee S22 (Alex, Nov 21 2026: "switching back to ranged, the Astartes do not switch back to ranged weapons until they engage in
 * combat"). The toggle only drew on the way in: on the way out nothing asked for the gun (ranged_back only knows a gun the auto-draw
 * put away, and the order poll never runs for a human player's unit outside the stance, [AutoDraw] PlayerUnits=0). Now the click
 * that switches the stance on remembers the weapon in hand, and the click that switches it off gives the take-item order for it,
 * the way the switch-on click gives the one for the melee weapon. The name sits in a table of its own (unit pointer + entity id),
 * not in unit_t.gun, so nothing the order poll reads changes. toggle_pre: 1 = this click ends the stance of a unit that holds its
 * melee weapon (or whose draw is still running) and has a gun to go back to. A unit with an order in front takes the gun after it. */
#define NTGUN 256
static struct { const void *unit; uint32_t id; char gun[72]; } g_tgun[NTGUN];
static int g_tblines; static uint32_t g_tgun_clock;
static int tgun_slot(const uint8_t *u, int make)
{
    uint32_t id = *(const uint32_t *)(u + 0xC0), h = ptr_hash(u, id) % NTGUN, now = now_ms();   /* S24 review: ptr_hash, 8 probes */
    if (now < g_tgun_clock) memset(g_tgun, 0, sizeof g_tgun);                  /* the sim clock went back: a new mission, other entities */
    g_tgun_clock = now;
    for (uint32_t i = 0; i < 8; i++) { uint32_t k = (h + i) % NTGUN; if (g_tgun[k].unit == u && g_tgun[k].id == id) return (int)k; }
    if (!make) return -1;
    for (uint32_t i = 0; i < 8; i++) { uint32_t k = (h + i) % NTGUN; if (!g_tgun[k].unit) { h = k; break; } }
    g_tgun[h].unit = u; g_tgun[h].id = id; g_tgun[h].gun[0] = 0;
    return (int)h;
}
static int toggle_pre(uint8_t *u, int d)
{
    if (!u || !(u[0x30] & 0x04)) return 0;
    if (d) { char gn[72]; if (gun_for_back(u, gn, sizeof gn)) memcpy(g_tgun[tgun_slot(u, 1)].gun, gn, sizeof gn); return 0; }   /* the switch-on click that draws */
    if (!g_takeitem || !g_addorder || !g_ordstamp || is_linked(u)) return 0;
    if (vec_has(u + cfg_enttags, g_tagl, 1) != 1 || (n_tagl > 1 && vec_has(u + cfg_enttags, g_tagl + 1, 1) == 1)) return 0;      /* no stance to end (AlwaysTag stays) */
    if (n_skiptags && vec_has(u + cfg_enttags, cfg_skiptags, n_skiptags) == 1) return 0;                                       /* another dll drives him (mid jump) */
    if (vec_has(u + cfg_enttags, g_ctagl, 1) != 1) {                                                                           /* melee weapon not in hand ... */
        const last_t *l = last_of(u, 0); uint32_t now = now_ms();
        if (!l || !l->draw_ms || !now || (uint32_t)(now - l->draw_ms) >= cfg_draw_cd) return 0;                                /* ... and no draw of it running */
    }
    int k = tgun_slot(u, 0);
    return k >= 0 && g_tgun[k].gun[0];
}
/* 0.1.7: this click ends the unit's stance (the tag is still there before the click) */
static int stance_ending(const uint8_t *u)
{
    return u && (u[0x30] & 0x04) && vec_has(u + cfg_enttags, g_tagl, 1) == 1 && !(n_tagl > 1 && vec_has(u + cfg_enttags, g_tagl + 1, 1) == 1);
}
static void toggle_gun_back(uint8_t *u)
{
    int k = tgun_slot(u, 0);
    if (k < 0) return;
    uint32_t now = now_ms(), params[2] = { stop_flags(u), *g_ordstamp };   /* 0.1.7: 5 = the dll's own orders still queued are cancelled first */
    void *tags = gun_tags(g_tgun[k].gun), *o = tags ? g_takeitem(tags) : NULL, *ok = o ? g_addorder(u, o, params) : NULL;
    unit_t *s = unit_of(u, 0);
    if (ok && s) { s->ad_until = 0; s->auto_drawn = 0; }                                                                       /* as ranged_back: no auto-draw hold left over */
    if (cfg_log && g_tblines < 60) { char qi[160]; g_tblines++; logf_("ranged: [%u ms] unit %p melee stance switched off: take-item order for \"%s\" %s | unit now has %s", now, (void *)u, g_tgun[k].gun, ok ? "added" : tags ? "REFUSED" : "not built (no item tags)", queue_info(u, qi, sizeof qi)); }
    if (ok) g_tgun[k].unit = NULL;                                               /* used up: the next switch-on click records again */
}
__attribute__((used, ms_abi)) void ms_exinst(uint8_t *action, void *list)
{
    if (!g_ui_tid) g_ui_tid = GetCurrentThreadId();           /* 0.7.22: the thread the engine runs button clicks on */
    if (!cfg_multi || !action || !list || !action[g_off_apply]) { g_exinst(action, list); return; }
    void **vt = *(void ***)action;
    int drawact = is_draw_action(action);
    uint8_t *one = (uint8_t *)((getactor_t)vt[g_off_getactor / 8])(action, list);
    if (one) {                                                 /* vanilla single-unit case */
        int d = drawact && wants_draw(one);
        int b = drawact && toggle_pre(one, d);                  /* gem_melee S22 */
        int off = drawact && !d && stance_ending(one);          /* 0.1.7 */
        g_exinst(action, list);
        if (d) draw_melee(action, vt, one);
        if (b) toggle_gun_back(one);                            /* gem_melee S22 */
        else if (off) charge_stop(one);                         /* 0.1.7 */
        return;
    }
    struct { void **b, **e, **c; } units = { 0, 0, 0 };
    g_expand(&units, list);                                    /* selection, squad card expanded (vector leaks, a few bytes per click) */
    if (!units.b || units.e <= units.b || units.e - units.b > 256) { g_exinst(action, list); return; }
    void **cp = vt_copy(vt);
    if (!cp) { g_exinst(action, list); return; }
    canapply_t can = (canapply_t)vt[g_off_canapply / 8];
    int n = 0;
    for (void **u = units.b; u < units.e; u++) {
        if (!*u || !can(action, *u, NULL)) continue;
        int d = drawact && wants_draw((uint8_t *)*u);
        int b = drawact && toggle_pre((uint8_t *)*u, d);        /* gem_melee S22 */
        int off = drawact && !d && stance_ending((uint8_t *)*u);   /* 0.1.7 */
        g_cur_actor = *u;
        *(void ***)action = cp;
        g_exinst(action, list);
        *(void ***)action = vt;
        if (d) draw_melee(action, vt, (uint8_t *)*u);
        if (b) toggle_gun_back((uint8_t *)*u);                  /* gem_melee S22 */
        else if (off) charge_stop((uint8_t *)*u);               /* 0.1.7 */
        n++;
    }
    g_cur_actor = NULL;
    st_multi_clicks++; st_multi_units += n;
    if (cfg_log && g_lines < 40) {
        g_lines++;
        logf_("instant: button on %d of %d selected units (clicks %u, units %u)", n, (int)(units.e - units.b), st_multi_clicks, st_multi_units);
    }
}

/* ---------------------------------------------------------------- melee through a linked shield */
/* Before a paired blow starts, the engine casts a ray attacker -> target (query 0x6003, the bullet volumes) into a
 * global hit list (0x48-byte records sorted by distance, entity at +0x18) and drops the blow unless the FIRST hit
 * is the target (blow picker, game exe+0x95E5C2). A forcefield is its own entity linked to the wearer, so it is hit
 * first and the wearer can never be meleed. ms_ray_ok: walk the hits in order, skip entities linked to the target
 * (its shield, its kit) or carrying <SeeThroughTag>, then the target must come next; anything else still blocks. */
static int cfg_ray = 0;          /* off by default since 0.6.1 (Alex: 0.6 behaviour); [ShieldMelee] Enabled=1 turns the 0.7 ray patch back on */
static char cfg_seetag[1][TLEN] = { "forcefield" };
static uint8_t *g_ray_hits;

static const uint8_t *link_holder(const uint8_t *e)
{
    if (!((*(const uint32_t *)(e + cfg_linkoff) >> cfg_linkbit) & 1)) return NULL;
    const uint8_t *lk = *(const uint8_t *const *)(e + 0x560);
    return lk ? *(const uint8_t *const *)(lk + 8) : NULL;
}

__attribute__((used, ms_abi, force_align_arg_pointer)) int ms_ray_ok(const uint8_t *target)
{
    const uint8_t *b = *(const uint8_t *const *)g_ray_hits, *e = *(const uint8_t *const *)(g_ray_hits + 8);
    if (!b || e <= b || (uintptr_t)(e - b) % 0x48 || (uintptr_t)(e - b) > 0x48 * 256) return 0;
    if (*(const uint8_t *const *)(b + 0x18) == target) { st_ray_pass++; if (g_pk_in) g_pk_ray = 1; return 1; }   /* vanilla pass */
    if (!cfg_ray || !target) return 0;
    int skipped = 0;
    for (const uint8_t *r = b; r < e; r += 0x48) {
        const uint8_t *ent = *(const uint8_t *const *)(r + 0x18);
        if (ent == target) {
            st_ray_skip++; if (g_pk_in) g_pk_ray = 1;
            if (cfg_log && g_rlines < 200) { g_rlines++; logf_("melee ray: target %p reached through %d attached hit(s) (passed %u, through shield %u, blocked %u)", (void *)target, skipped, st_ray_pass, st_ray_skip, st_ray_block); }
            return 1;
        }
        if (!ent) break;
        const uint8_t *h = link_holder(ent);
        int tagged = vec_has(ent + cfg_enttags, cfg_seetag, 1) == 1;
        if (g_pk_in && h && h == g_pk_att) g_pk_attff = 1;                      /* 0.1.47 probe: the attacker's own kit is on the ray */
        if (h == target || tagged) { skipped++; if (g_pk_in && h == target) g_pk_tgtff = 1; continue; }
        st_ray_block++; if (g_pk_in) g_pk_blk = ent;
        if (cfg_log && g_rlines < 200) { g_rlines++; logf_("melee ray: target %p blocked by %p (linked to %p, tag %d) after %d attached hit(s) (passed %u, through shield %u, blocked %u)", (void *)target, (void *)ent, (void *)h, tagged, skipped, st_ray_pass, st_ray_skip, st_ray_block); }
        return 0;
    }
    st_ray_block++;
    if (cfg_log && g_rlines < 200) { g_rlines++; logf_("melee ray: target %p not on the ray after %d attached hit(s) (passed %u, through shield %u, blocked %u)", (void *)target, skipped, st_ray_pass, st_ray_skip, st_ray_block); }
    return 0;
}

/* 0.1.47 blow probe. The picker (editor exe+0x7F8130) after the ray: for every blow def, (1) the blow's tags +0x60 vs the
 * attacker's "Melee" set, (2) none of its +0x728 tags and (3) one of its +0x3F8 tags in the tags (+0xEC8) of the item in the
 * attacker's "hand_right" slot, (4) angle, (5) reach (exe+0x7F7900); one of the survivors at random. TagContainer vector +0x318. */
typedef uint8_t (*pk_tchk_t)(const uint8_t *, const uint8_t *);
typedef void *(*pk_geom_t)(void *, void *, void *);
typedef void *(*pk_pick_t)(const uint8_t *, const uint8_t *, uint64_t);
static pk_tchk_t g_pk_tchk; static pk_geom_t g_pk_geomf; static pk_pick_t g_pk_pickf;
static void pk_tags(const uint8_t *tc, char *out, size_t cap)
{
    out[0] = 0;
    if (!tc) { snprintf(out, cap, "(none)"); return; }
    const uint8_t *b = *(const uint8_t *const *)(tc + 0x318), *e = *(const uint8_t *const *)(tc + 0x320);
    if (!b || e <= b) { snprintf(out, cap, "(empty)"); return; }
    if ((uintptr_t)(e - b) % 0x60 || (uintptr_t)(e - b) > 0x60 * 256) { snprintf(out, cap, "(bad)"); return; }
    size_t o = 0;
    for (const uint8_t *t = b; t < e && o + 2 < cap; t += 0x60) {
        size_t k; const char *s = str_get(t + 0x40, &k);
        if (!s) continue;
        int w = snprintf(out + o, cap - o, "%s%.*s", o ? " " : "", (int)(k > 40 ? 40 : k), s);
        if (w < 0) break; o += (size_t)w; if (o >= cap) { o = cap - 1; break; }
    }
}
__attribute__((used, ms_abi)) uint8_t pk_s1(const uint8_t *blow, const uint8_t *att)
{
    uint8_t r = g_pk_tchk(blow, att);
    if (g_pk_in) { g_pk_n[5]++; if (r) g_pk_n[0]++; if (!g_pk_mtag[0]) pk_tags(att, g_pk_mtag, sizeof g_pk_mtag); }
    return r;
}
__attribute__((used, ms_abi)) uint8_t pk_s2(const uint8_t *hand, const uint8_t *blow)
{
    uint8_t r = g_pk_tchk(hand, blow);
    if (g_pk_in) { if (r) g_pk_n[1]++; if (!g_pk_htag[0]) { g_pk_hand = hand - 0xEC8; pk_tags(hand, g_pk_htag, sizeof g_pk_htag); } }
    return r;
}
__attribute__((used, ms_abi)) uint8_t pk_s3(const uint8_t *hand, const uint8_t *blow)
{
    uint8_t r = g_pk_tchk(hand, blow);
    if (g_pk_in && r) g_pk_n[2]++;
    return r;
}
__attribute__((used, ms_abi)) void *pk_geom(void *blow, void *att, void *tgt)
{
    void *r = g_pk_geomf(blow, att, tgt);
    if (g_pk_in) { g_pk_n[3]++; if (r) g_pk_n[4]++; }
    return r;
}
__attribute__((used, ms_abi)) void *pk_pick(const uint8_t *att, const uint8_t *tgt, uint64_t flag)
{
    if (g_pk_in) return g_pk_pickf(att, tgt, flag);
    g_pk_in = 1; g_pk_att = att; g_pk_tgt = tgt; g_pk_ray = 0; g_pk_attff = g_pk_tgtff = 0; g_pk_hand = NULL; g_pk_blk = NULL;
    memset(g_pk_n, 0, sizeof g_pk_n); g_pk_mtag[0] = g_pk_htag[0] = 0;
    void *r = g_pk_pickf(att, tgt, flag);
    g_pk_in = 0;
    {   /* 0.1.49: for the stare: lines */
        last_t *pl_ = last_of(att, 0);
        if (pl_) { pl_->pk_ms = now_ms(); pl_->pk_by = g_pk_blk; pl_->pk_why = r ? 6 : g_pk_blk ? 1 : g_pk_ray != 1 ? 2 : !g_pk_n[2] ? 5 : !g_pk_n[3] ? 3 : 4; }
    }
    if (g_pk_ray != 1) return r;                               /* stopped before the ray, or the ray blocked (melee ray: lines) */
    static const char ffl[][TLEN] = { "forcefield", "iron_halo", "psyker", "iron_halo_ff", "psyker_ff" };
    int ff = g_pk_attff || vec_has(att + cfg_enttags, (char (*)[TLEN])ffl, 5) == 1;
    uint32_t *c = st_pk[ff ? 1 : 0];
    c[0]++; c[1] += g_pk_n[5]; c[2] += g_pk_n[0]; c[3] += g_pk_n[0] - g_pk_n[1]; c[4] += g_pk_n[2]; c[5] += g_pk_n[3]; c[6] += g_pk_n[4]; if (r) c[7]++;
    int *cat = &g_pk_cat[ff ? 1 : 0][r ? 1 : 0];
    if (cfg_log && g_plines < 300 && *cat < 30) {
        g_plines++; (*cat)++;
        char at[240]; at[0] = 0;
        const uint8_t *eb = *(const uint8_t *const *)(att + cfg_enttags), *ee = *(const uint8_t *const *)(att + cfg_enttags + 8);
        if (eb && ee > eb && !((uintptr_t)(ee - eb) % 0x60) && (uintptr_t)(ee - eb) <= 0x60 * 256) {
            size_t o = 0;
            for (const uint8_t *t = eb; t < ee && o + 2 < sizeof at; t += 0x60) {
                size_t k; const char *s = str_get(t + 0x40, &k); if (!s) continue;
                int w = snprintf(at + o, sizeof at - o, "%s%.*s", o ? " " : "", (int)(k > 40 ? 40 : k), s);
                if (w < 0) break; o += (size_t)w; if (o >= sizeof at) { o = sizeof at - 1; break; }
            }
        }
        logf_("blow pick: attacker %p (shield %s) -> target %p (shield %s): blows %d, melee tag ok %d, not excluded %d, hand tag ok %d, "
              "angle ok %d, reach ok %d -> %s %p | Melee tags [%s] | hand_right item %p tags [%s] | attacker tags [%s]",
              (void *)att, g_pk_attff ? "on the ray" : ff ? "by tag" : "no", (void *)tgt, g_pk_tgtff ? "on the ray" : "no",
              g_pk_n[5], g_pk_n[0], g_pk_n[0] - g_pk_n[1], g_pk_n[2], g_pk_n[3], g_pk_n[4], r ? "blow" : "NO BLOW", r,
              g_pk_mtag[0] ? g_pk_mtag : "(not read)", (void *)g_pk_hand, g_pk_htag[0] ? g_pk_htag : "(not read)", at);
    }
    return r;
}

/* ---------------------------------------------------------------- finders */
#define W 0x100
/* body: movzx e?x,byte[r?+394h]; test ?l,1Ch  (row flags: enable_for_ai/user/human_user) */
static const uint16_t SIG_FLAGS[] = { 0x0F, 0xB6, W, 0x94, 0x03, 0x00, 0x00, 0xF6, W, 0x1C };
/* prologue: mov [rsp+20h],rbx; push rbp; push rsi; push rdi; push r12; push r13; push r14; push r15 */
static const uint8_t PROLOG[] = { 0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
#define PATCH 14       /* through push r14 */
/* ammo {tag} offset: add rcx,imm32 ; call */
static const uint16_t SIG_ADDTAGS[] = { 0x48, 0x81, 0xC1, W, W, 0x00, 0x00, 0xE8 };
/* linked bit: mov eax,[r?+1C0h]; shr eax,1Ch; test al,1 */
static const uint16_t SIG_LINK[] = { 0x8B, W, 0xC0, 0x01, 0x00, 0x00, 0xC1, 0xE8, 0x1C, 0xA8, 0x01 };
/* range: movaps xmm6,xmm0; call Range; comiss xmm0,xmm6 */
static const uint16_t SIG_RANGE[] = { 0x0F, 0x28, 0xF0, 0xE8, W, W, W, W, 0x0F, 0x2F, 0xC6 };
/* MakeAttack: mov byte [rbx+0C1h],dil (unique) */
static const uint16_t SIG_C1[] = { 0x40, 0x88, 0xBB, 0xC1, 0x00, 0x00, 0x00 };
/* after MakeAttack: mov rdx,rax; lea r8,[rsp+20h]; mov rcx,r64; call AddOrder */
static const uint16_t SIG_ADD[] = { 0x48, 0x8B, 0xD0, 0x4C, 0x8D, 0x44, 0x24, 0x20, 0x48, 0x8B, W, 0xE8 };
/* MakeRef: lea r8,[rsi+30h]; mov rdx,rbx; mov rcx,rdi; call SetEntity */
static const uint16_t SIG_SETENT[] = { 0x4C, 0x8D, 0x46, 0x30, 0x48, 0x8B, 0xD3, 0x48, 0x8B, 0xCF, 0xE8 };
/* MakeRef: mov rcx,rdi; call RefInit */
static const uint16_t SIG_REFINIT[] = { 0x48, 0x8B, 0xCF, 0xE8 };
/* MakeRef: lea rcx,[rdi+20h] */
static const uint16_t SIG_TAG20[] = { 0x48, 0x8D, 0x4F, 0x20 };
/* 0.7.1 reload cancel (function starts; W = rip-relative displacements, which differ per exe) */
/* Human::InventoryBusy: sub rsp,28h; test rcx,rcx; je; mov rax,[rcx+578h]; mov rcx,[rax+28h]; test; jne; lea rcx,[rip]; lea rdx,[rip];
 * call Find; test rax; je; mov rcx,[rax+88h]; cmp [rax+80h],rcx; je; mov al,1 */
static const uint16_t SIG_INVBUSY[] = { 0x48, 0x83, 0xEC, 0x28, 0x48, 0x85, 0xC9, 0x74, 0x10, 0x48, 0x8B, 0x81, 0x78, 0x05, 0x00, 0x00,
    0x48, 0x8B, 0x48, 0x28, 0x48, 0x85, 0xC9, 0x75, 0x07, 0x48, 0x8D, 0x0D, W, W, W, W, 0x48, 0x8D, 0x15, W, W, W, W, 0xE8, W, W, W, W,
    0x48, 0x85, 0xC0, 0x74, 0x17, 0x48, 0x8B, 0x88, 0x88, 0x00, 0x00, 0x00, 0x48, 0x39, 0x88, 0x80, 0x00, 0x00, 0x00, 0x74, 0x07, 0xB0, 0x01 };
/* Human::CancelInventoryOps(?, human): push rbx; sub rsp,20h; mov rcx,[rdx+DC8h]; mov rbx,rdx; mov edx,707h; mov rax,[rcx]; call [rax+98h];
 * mov rcx,rbx; call InvOps; mov rcx,rax; add rsp,20h; pop rbx; jmp CancelAll */
static const uint16_t SIG_INVCANCEL[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x8A, 0xC8, 0x0D, 0x00, 0x00, 0x48, 0x8B, 0xDA,
    0xBA, 0x07, 0x07, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF, 0x90, 0x98, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xCB, 0xE8, W, W, W, W,
    0x48, 0x8B, 0xC8, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0xE9 };
/* GetCurrentWeapon(holder) (game exe+0x806340, also in GEM MeleeChase): movsxd rax,[rcx+4Ch]; test eax,eax; js; ... */
static const uint16_t SIG_CURWEAP[] = { 0x48, 0x63, 0x41, 0x4C, 0x85, 0xC0, 0x78, 0x1C, 0x48, 0x8B, 0xD0, 0x48, 0x8B, 0x41, 0x18, 0x48, 0x8B, 0x04, 0xD0,
    0x48, 0x85, 0xC0, 0x74, 0x0C, 0x48, 0x8B, 0x80, 0xB8, 0x02, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x75, 0x10, 0x48, 0x8B, 0x41, 0x30, 0x48, 0x3B, 0x41, 0x38,
    0x75, 0x03, 0x33, 0xC0 };
/* 0.7.11 eActor::IsManualControlled (game exe+0x7EF8A0 / editor 0x671970 / server 0x605E10): push rbx; sub rsp,20h; mov rbx,rcx;
 * mov rcx,[rcx+DE0h]; call PropNonZero; test al,al; jne; mov rax,[rbx+DD8h]; mov ecx,[rax+70h]; shr ecx,1; test cl,1 */
static const uint16_t SIG_ISMANUAL[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x89, 0xE0, 0x0D, 0x00, 0x00, 0xE8, W, W, W, W,
    0x84, 0xC0, 0x75, W, 0x48, 0x8B, 0x83, 0xD8, 0x0D, 0x00, 0x00, 0x8B, 0x48, 0x70, 0xD1, 0xE9, 0xF6, 0xC1, 0x01 };
/* 0.7.12 manual-control manager global (game exe+0x1E93B6): mov rcx,[rip+g]; call IsActive; test al,al; je; mov rcx,[rip+g];
 * call GetActor; cmp byte [rax+16h],0 - both rip loads must name the same global, GetActor must be `mov rax,[rcx+3B0h]; ret` */
static const uint16_t SIG_MGRACT[] = { 0x48, 0x8B, 0x0D, W, W, W, W, 0xE8, W, W, W, W, 0x84, 0xC0, 0x74, W, 0x48, 0x8B, 0x0D, W, W, W, W,
    0xE8, W, W, W, W, 0x80, 0x78, 0x16, 0x00 };
static const uint8_t MGR_GETACTOR[] = { 0x48, 0x8B, 0x81, 0xB0, 0x03, 0x00, 0x00, 0xC3 };
/* sim clock: brain timers `mov ebx,[rdi+X]; call GetClock; cmp eax,ebx; jb` (from GEM BoardFilter) */
static const uint16_t SIG_CLK[] = { 0x8B, 0x9F, W, W, 0x00, 0x00, 0xE8, W, W, W, W, 0x3B, 0xC3, 0x0F, 0x82 };

static int match(const uint8_t *p, const uint16_t *sig, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (sig[i] != W && p[i] != sig[i]) return 0;
    return 1;
}
#define MATCH(p, s) match(p, s, sizeof s / 2)
static uint8_t *rel32(uint8_t *at) { return at + 4 + *(int32_t *)at; }

typedef struct {
    uint8_t *fn; uint32_t ammotags; int linksites;
    /* charge */
    uint8_t *mkmove;
    uint32_t pose_off, pose_fld;             /* 0.1.55 */
    uint8_t *fight, *mvchange, *uimove;      /* 0.6.9: eFight factory, eMovementChange factory, the UI click-move factory */
    uint8_t *range, *scan_lo, *scan_hi, *mkatk, *addorder, *mkref, *setent, *refinit, *tagctor, *refvt,
            *refdtor, *tagdtor, *ordstamp, *clock;
    uint32_t reflist;                        /* 0.7.33: entity offset of its back-ref list, from RefDtor (0 = not found) */
    const char *charge_err;
    /* blow reach table (near/medium/far) */
    float *blowtab; uint8_t *blowfn;
    /* instant buttons on a multi-unit selection */
    uint8_t *exinst, *getactor, *expand, *pickctor, *takeitem; uint32_t off_apply, off_getactor, off_canapply, off_item;
    uint8_t **exslots[32]; int nexslots; const char *inst_err; int64_t vt_delta;
    /* melee line-of-reach ray (blow start) */
    uint8_t *ray_site, *ray_ok, *ray_fail, *ray_hits; int ray_reg; const char *ray_err;
    /* 0.7 auto-draw: TagContainer ctor + FromString (from the {tags} action, as GEM TeamTags finds them) */
    uint8_t *tcctor, *tcfromstr; const char *tc_err;
    void **vt_attack, **vt_attackb, **vt_fight;   /* 0.7 explicit-order check: Order::eAttack / eAttackBasic / eFight */
    uint8_t *invbusy, *invcancel, *curweap; const char *rc_err;   /* 0.7.1 reload cancel */
    uint8_t *ismanual; const char *manual_err;                     /* 0.7.11 direct control */
    uint8_t **mgr; const char *mgr_err;                            /* 0.7.12 manual-control manager global */
    uint8_t *pk_fn, *pk_s[3], *pk_geom; const char *pk_err;          /* 0.1.47 blow probe: picker entry, tag-check calls, reach call */
    uint8_t *cs_call, *cs_fn, *cs_inner, *cs_rcall, *cs_rfn; uint32_t cs_off; const char *cs_err;   /* 0.1.50 close switch: the three calls and what two of them reach */
} sites_t;

typedef struct { uint8_t *base, *lo, *hi; RUNTIME_FUNCTION *rf; size_t nrf; } img_t;

static RUNTIME_FUNCTION *func_of(img_t *im, uint8_t *p)
{
    uint32_t rva = (uint32_t)(p - im->base);
    size_t a = 0, b = im->nrf;
    while (a < b) { size_t m = (a + b) / 2; if (im->rf[m].BeginAddress <= rva) a = m + 1; else b = m; }
    if (!a) return NULL;
    RUNTIME_FUNCTION *f = &im->rf[a - 1];
    return rva < f->EndAddress ? f : NULL;
}
static int in_text(img_t *im, uint8_t *p) { return p >= im->lo && p < im->hi; }

/* next E8 call target at or after p within n bytes (NULL if none) */
static uint8_t *next_call(img_t *im, uint8_t *p, int n, uint8_t **at)
{
    for (int i = 0; i < n; i++)
        if (p[i] == 0xE8) {
            uint8_t *t = rel32(p + i + 1);
            if (in_text(im, t)) { if (at) *at = p + i; return t; }
        }
    return NULL;
}

static const char *find_charge(img_t *im, sites_t *s)
{
    uint8_t *lo = im->lo, *hi = im->hi;
    /* range call inside MatchAmmo */
    RUNTIME_FUNCTION *mf = func_of(im, s->fn);
    for (uint8_t *p = s->fn; p + 11 <= im->base + mf->EndAddress; p++)
        if (MATCH(p, SIG_RANGE)) { s->range = rel32(p + 4); break; }
    if (!s->range || !in_text(im, s->range)) return "range call not found in the ammo match";
    /* enemy scan = the only function that calls MatchAmmo twice */
    RUNTIME_FUNCTION *cand[16]; int cnt[16], nc = 0;
    for (uint8_t *p = lo; p + 5 <= hi; p++) {
        if (*p != 0xE8 || rel32(p + 1) != s->fn) continue;
        RUNTIME_FUNCTION *f = func_of(im, p);
        if (!f) continue;
        int i = 0; while (i < nc && cand[i] != f) i++;
        if (i == nc) { if (nc == 16) continue; cand[nc] = f; cnt[nc++] = 0; }
        cnt[i]++;
    }
    RUNTIME_FUNCTION *scan = NULL;
    for (int i = 0; i < nc; i++) if (cnt[i] == 2) { if (scan) return "enemy scan not unique"; scan = cand[i]; }
    if (!scan) return "enemy scan not found";
    s->scan_lo = im->base + scan->BeginAddress; s->scan_hi = im->base + scan->EndAddress;
    /* MakeAttack: function holding the unique +0xC1 flag store */
    uint8_t *c1 = NULL; int nc1 = 0;
    for (uint8_t *p = lo; p + 7 <= hi; p++) if (MATCH(p, SIG_C1)) { c1 = p; nc1++; }
    if (nc1 != 1) return "attack order factory not found";
    RUNTIME_FUNCTION *af = func_of(im, c1);
    if (!af) return "attack order factory has no function entry";
    s->mkatk = im->base + af->BeginAddress;
    /* its UI call site: ... call MakeAttack; [nop] mov rdx,rax; lea r8,[rsp+20h]; mov rcx,r; call AddOrder */
    uint8_t *site = NULL;
    for (uint8_t *p = lo; p + 24 <= hi; p++) {
        if (*p != 0xE8 || rel32(p + 1) != s->mkatk) continue;
        uint8_t *q = p + 5; while (*q == 0x90) q++;
        if (!MATCH(q, SIG_ADD)) continue;
        if (site) return "attack command site not unique";
        site = p;
        s->addorder = rel32(q + 12);
    }
    if (!site || !in_text(im, s->addorder)) return "attack command site not found";
    /* MakeRef: the last call before MakeAttack (within 0x40) whose body has the SetEntity sequence */
    for (uint8_t *p = site - 0x40; p < site; p++) {
        if (*p != 0xE8) continue;
        uint8_t *f = rel32(p + 1);
        if (!in_text(im, f)) continue;
        for (int i = 0; i < 0x70; i++)
            if (MATCH(f + i, SIG_SETENT)) { s->mkref = f; s->setent = rel32(f + i + 11); break; }
    }
    if (!s->mkref) return "target ref builder not found";
    uint8_t *mr = s->mkref, *at;
    for (int i = 0; i < 0x60 && !s->refvt; i++)          /* lea rax,[rip+vt]; mov [rdi],rax */
        if (mr[i] == 0x48 && mr[i + 1] == 0x8D && mr[i + 2] == 0x05 && mr[i + 7] == 0x48 && mr[i + 8] == 0x89 && mr[i + 9] == 0x07)
            s->refvt = rel32(mr + i + 3);
    for (int i = 0; i < 0x60 && !s->tagctor; i++)
        if (MATCH(mr + i, SIG_TAG20)) s->tagctor = next_call(im, mr + i + 4, 16, NULL);
    for (int i = 0; i < 0x70 && !s->refinit; i++)
        if (MATCH(mr + i, SIG_REFINIT) && in_text(im, rel32(mr + i + 4)) && rel32(mr + i + 4) != s->tagctor) s->refinit = rel32(mr + i + 4);
    if (!s->refvt || !s->tagctor || !s->refinit) return "target ref builder layout unexpected";
    /* after AddOrder: RefDtor then TagDtor */
    uint8_t *q = site + 5; while (*q == 0x90) q++;
    q += 17;
    s->refdtor = next_call(im, q, 0x30, &at);
    if (!s->refdtor) return "ref destructor not found";
    for (int i = 0; i < 0x60 && !s->reflist; i++) {      /* add rcx,imm32; mov rdx,rbx; call unlink */
        const uint8_t *d = s->refdtor + i;
        if (d[0] == 0x48 && d[1] == 0x81 && d[2] == 0xC1 && d[7] == 0x48 && d[8] == 0x8B && d[9] == 0xD3 && d[10] == 0xE8
            && *(const uint32_t *)(d + 3) < 0x1000) s->reflist = *(const uint32_t *)(d + 3);
    }
    s->tagdtor = next_call(im, at + 5, 0x20, NULL);
    if (!s->tagdtor) return "tag destructor not found";
    /* order stamp: mov e?x,[rip+g] within 0x40 bytes before MakeAttack */
    for (uint8_t *p = site - 0x40; p < site; p++)
        if (p[0] == 0x8B && (p[1] & 0xC7) == 0x05 && p[-1] != 0x0F) {
            uint8_t *g = rel32(p + 2);
            if (g >= hi && g < im->base + 0x4000000) s->ordstamp = g;
        }
    if (!s->ordstamp) return "order stamp global not found";
    /* AI clock */
    uint8_t *cg[8] = { 0 }; int cc[8] = { 0 }, ncg = 0;
    for (uint8_t *p = lo; p + sizeof SIG_CLK / 2 <= hi; p++) {
        if (!MATCH(p, SIG_CLK)) continue;
        uint8_t *t = rel32(p + 7);
        if (t < lo || t + 7 > hi || t[0] != 0x8B || t[1] != 0x05 || t[6] != 0xC3) continue;
        uint8_t *g = rel32(t + 2);
        int i = 0; while (i < ncg && cg[i] != g) i++;
        if (i == ncg) { if (ncg == 8) continue; cg[ncg++] = g; }
        cc[i]++;
    }
    int best = -1;
    for (int i = 0; i < ncg; i++) if (best < 0 || cc[i] > cc[best]) best = i;
    if (best < 0 || cc[best] < 5) return "AI clock not found";
    s->clock = cg[best];
    /* eFight factory: the attack_melee action's "call Fight; mov r8,[rsp+50h]; mov rdx,rax; mov rcx,rbx; call AddOrder" */
    for (uint8_t *p = lo; p + 21 <= hi; p++) {
        if (p[0] != 0xE8 || memcmp(p + 5, "\x4C\x8B\x44\x24\x50\x48\x8B\xD0\x48\x8B\xCB\xE8", 12)) continue;
        if (rel32(p + 17) != s->addorder) continue;
        uint8_t *f = rel32(p + 1);
        if (!in_text(im, f)) continue;
        int alloc = 0;
        for (int i = 0; i < 0x40; i++) if (!memcmp(f + i, "\xB9\xE0\x00\x00\x00", 5)) { alloc = 1; break; }
        if (!alloc) continue;
        if (s->fight && s->fight != f) { s->fight = NULL; break; }
        s->fight = f;
    }
    /* eMovementChange factory: every "mov edx,[rax+rdx*4]; call X" (the mode table lookups) must agree, X allocates 0x48 */
    for (uint8_t *p = lo; p + 8 <= hi; p++) {
        if (memcmp(p, "\x8B\x14\x90\xE8", 4)) continue;
        uint8_t *f = rel32(p + 4);
        if (!in_text(im, f)) continue;
        int alloc = 0;
        for (int i = 0; i < 0x60; i++) if (!memcmp(f + i, "\xB9\x48\x00\x00\x00", 5)) { alloc = 1; break; }
        if (!alloc) continue;
        if (s->mvchange && s->mvchange != f) { s->mvchange = NULL; break; }
        s->mvchange = f;
    }
    /* 0.1.55 posture: the engine's "not standing: eMovementChange(0, -1, 1)": mov r8d,<human off>; test rax,rax; cmove rcx,r8;
     * mov rax,[rcx]; cmp dword [rax+<field>],0; je; mov r8b,1; mov edx,-1; xor ecx,ecx; call mvchange. Every such site must agree */
    for (uint8_t *p = lo + 0x20; s->mvchange && p + 15 <= hi; p++) {
        if (memcmp(p, "\x41\xB0\x01\xBA\xFF\xFF\xFF\xFF\x33\xC9\xE8", 11) || rel32(p + 11) != s->mvchange) continue;
        if (p[-2] != 0x74) continue;
        uint32_t off, fld;
        if (p[-6] == 0x83 && p[-5] == 0x78 && p[-3] == 0 && !memcmp(p - 9, "\x48\x8B\x01", 3)                        /* editor: cmp [rax+fld],0 */
            && !memcmp(p - 16, "\x48\x85\xC0\x49\x0F\x44\xC8", 7) && !memcmp(p - 22, "\x41\xB8", 2)) { fld = p[-4]; memcpy(&off, p - 20, 4); }
        else if (p[-5] == 0x39 && (p[-4] & 0xC7) == 0x40 && !memcmp(p - 12, "\x49\x0F\x44\xC8\x48\x8B\x01", 7)        /* game, server: cmp [rax+fld],<zero reg>, the lea after the test */
            && !memcmp(p - 22, "\x48\x85\xC0\x48\x8D\x88", 6) && !memcmp(p - 28, "\x41\xB8", 2)) { fld = p[-3]; memcpy(&off, p - 26, 4); }
        else continue;
        if (off < 0x800 || off > 0x1500 || (off & 7) || (s->pose_off && (s->pose_off != off || s->pose_fld != fld))) { s->pose_off = 0; break; }
        s->pose_off = off; s->pose_fld = fld;
    }
    /* UI click-move factory: alloc 0xF8, then within 0x40 bytes "movsd [rax+5Ch],xmm0", "mov qword [rax+40h],0", "mov [rax+38h],bl" */
    for (uint8_t *p = lo; p + 0x50 <= hi; p++) {
        if (memcmp(p, "\xB9\xF8\x00\x00\x00\xE8", 6)) continue;
        int a = 0, b = 0, c = 0;
        for (int i = 6; i < 0x40; i++) {
            if (!memcmp(p + i, "\xF2\x0F\x11\x40\x5C", 5)) a = 1;
            if (!memcmp(p + i, "\x48\xC7\x40\x40\x00\x00\x00\x00", 8)) b = 1;
            if (!memcmp(p + i, "\x88\x58\x38", 3)) c = 1;
        }
        if (!(a && b && c)) continue;
        RUNTIME_FUNCTION *rf = func_of(im, p);
        if (!rf) continue;
        uint8_t *f = im->base + rf->BeginAddress;
        if (s->uimove && s->uimove != f) { s->uimove = NULL; break; }
        s->uimove = f;
    }
    return NULL;
}

/* Action::ExecuteInstant (action vtable slot, game exe+0xB5E260): runs the {instant} block on the ONE unit
 * GetActor returns (vtable +0xF0, game exe+0xB73E90: expands the selection, returns a unit only when exactly
 * one passes CanApply = vtable +0xD8). Body: mov rax,[rcx+0x870]; cmp [rcx+0x868],rax; ...; call [rax+0xF0]. */
static const char *find_instant(img_t *im, sites_t *s)
{
    uint8_t *f = NULL; int n = 0;
    for (uint8_t *p = im->lo; p + 0x40 <= im->hi; p++) {
        /* cmp qword [rcx+0x868],rax */
        if (!(p[0] == 0x48 && p[1] == 0x39 && p[2] == 0x81 && *(uint32_t *)(p + 3) == 0x868)) continue;
        int has_call = 0;
        for (int i = 0; i < 0x30; i++) if (p[i] == 0xFF && p[i + 1] == 0x90 && *(uint32_t *)(p + i + 2) == 0xF0) { has_call = 1; break; }
        if (!has_call) continue;
        RUNTIME_FUNCTION *rf = func_of(im, p);
        if (!rf || p - (im->base + rf->BeginAddress) > 0x40) continue;
        uint8_t *fn = im->base + rf->BeginAddress;
        if (fn == f) continue;
        f = fn; n++;
    }
    if (n != 1) return n ? "ExecuteInstant not unique" : "ExecuteInstant not found";
    s->exinst = f; s->off_getactor = 0xF0;
    for (int i = 0; i < 0x140 && !s->pickctor; i++)              /* first direct call in ExecuteInstant = pick ctor */
        if (f[i] == 0xE8 && in_text(im, rel32(f + i + 1))) s->pickctor = rel32(f + i + 1);
    /* vtable slots holding it (outside .text) */
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(im->base + ((IMAGE_DOS_HEADER *)im->base)->e_lfanew);
    uint8_t *end = im->base + nt->OptionalHeader.SizeOfImage;
    uint64_t want = (uint64_t)(uintptr_t)f;
    uint64_t want2 = (uint64_t)(f - im->base) + nt->OptionalHeader.ImageBase;   /* image mapped without relocations (offline test) */
    s->vt_delta = (int64_t)(want2 - want);
    uint8_t **apply_slot = NULL;
    for (uint8_t *p = (uint8_t *)(((uintptr_t)im->hi + 7) & ~(uintptr_t)7); p + 8 <= end && s->nexslots < 32; p += 8) {
        uint64_t v = *(uint64_t *)p;
        if (v != want && v != want2) continue;
        if (v == want) s->vt_delta = 0;
        s->exslots[s->nexslots++] = (uint8_t **)p;
        if (!apply_slot) apply_slot = (uint8_t **)(p - 8);
    }
    if (!s->nexslots) return "no vtable holds ExecuteInstant";
    /* apply_to_all byte: the previous slot (Apply, game exe+0xB740F0) opens with cmp byte [rcx+X],0 */
#define VTP(x) ((uint8_t *)((uint64_t)(uintptr_t)(x) - (uint64_t)s->vt_delta))
    uint8_t *ap = VTP(*apply_slot);
    if (!in_text(im, ap)) return "Apply slot not code";
    for (int i = 0; i < 0x30; i++)
        if (ap[i] == 0x80 && ap[i + 1] == 0xB9 && ap[i + 6] == 0x00) { s->off_apply = *(uint32_t *)(ap + i + 2); break; }
    if (s->off_apply < 0x100 || s->off_apply > 0x2000) return "apply_to_all offset not found";
    /* GetActor = vtable[+0xF0]; its first call = selection expand; its call [rax+X] = CanApply */
    uint8_t **vt = s->exslots[0] - 19;                        /* slot 19 in every build seen; checked below */
    if (VTP(vt[19]) != f) return "vtable layout unexpected";
    s->getactor = VTP(vt[s->off_getactor / 8]);
    if (!in_text(im, s->getactor)) return "GetActor slot not code";
    for (int i = 0; i < 0x60 && !s->expand; i++)
        if (s->getactor[i] == 0xE8 && in_text(im, rel32(s->getactor + i + 1))) s->expand = rel32(s->getactor + i + 1);
    for (int i = 0; i < 0x90; i++)
        if (s->getactor[i] == 0xFF && s->getactor[i + 1] == 0x90 && *(uint32_t *)(s->getactor + i + 2) < 0x400) {
            s->off_canapply = *(uint32_t *)(s->getactor + i + 2); break;
        }
    if (!s->expand || !s->off_canapply) return "GetActor layout unexpected";
    return NULL;
}

/* Order::eTakeItem factory (game exe+0x8EA160, (Tags *item) -> order): the `{take_item}` order instruction's exec
 * (instruction vtable slot 3, game exe+0xB5DC30) = lea rcx,[rdx+X] (X = the action's {item} Tags, +0xC8); call it.
 * The instruction table in .rdata pairs the name pointer "take_item" with the factory (lea rcx,[rip+vt]). */
static const char *find_takeitem(img_t *im, sites_t *s)
{
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(im->base + ((IMAGE_DOS_HEADER *)im->base)->e_lfanew);
    uint8_t *end = im->base + nt->OptionalHeader.SizeOfImage;
    static const char nm[] = "take_item";
    uint8_t *str = NULL;
    for (uint8_t *p = im->hi; p + sizeof nm <= end; p++)
        if (p[-1] == 0 && !memcmp(p, nm, sizeof nm)) { str = p; break; }
    if (!str) return "take_item name not found";
    uint64_t w1 = (uint64_t)(uintptr_t)str, w2 = (uint64_t)(str - im->base) + nt->OptionalHeader.ImageBase;
    for (uint8_t *p = (uint8_t *)(((uintptr_t)im->hi + 7) & ~(uintptr_t)7); p + 16 <= end; p += 8) {
        uint64_t v = *(uint64_t *)p;
        if (v != w1 && v != w2) continue;
        int64_t dl = v == w1 ? 0 : (int64_t)(w2 - w1);
        uint8_t *fac = (uint8_t *)(uintptr_t)(*(uint64_t *)(p + 8) - (uint64_t)dl);
        if (!in_text(im, fac)) continue;
        for (int i = 0; i < 0x30; i++) {
            if (!(fac[i] == 0x48 && fac[i + 1] == 0x8D && fac[i + 2] == 0x0D)) continue;   /* lea rcx,[rip+vt] */
            uint8_t **vt = (uint8_t **)rel32(fac + i + 3);
            if ((uint8_t *)vt < im->hi || (uint8_t *)vt + 0x20 > end) break;
            uint8_t *ex = (uint8_t *)(uintptr_t)((uint64_t)(uintptr_t)vt[3] - (uint64_t)dl);
            if (!in_text(im, ex)) break;
            for (int j = 0; j < 0x20; j++)
                if (ex[j] == 0x48 && ex[j + 1] == 0x8D && ex[j + 2] == 0x8A) {           /* lea rcx,[rdx+X] */
                    s->off_item = *(uint32_t *)(ex + j + 3);
                    s->takeitem = next_call(im, ex + j + 7, 0x10, NULL);
                    break;
                }
            break;
        }
        if (s->takeitem) break;
    }
    if (!s->takeitem || s->off_item < 0x40 || s->off_item > 0x1000) return "take_item order factory not found";
    return NULL;
}

/* TagContainer ctor + FromString: the {tags} action's instruction-table entry pairs a pointer to "tags" with its factory;
 * the factory builds the action (lea vt; mov [rbx],rax; call TagContainer::ctor -> mov byte [rcx+0x300],0), its parse
 * (vtable slot 5) calls FromString(container, std::string*, ' ') after mov r8b,0x20 (FromString reads [rcx+0x318]) */
static const char *find_tagcont(img_t *im, sites_t *s)
{
    uint8_t *base = im->base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    uint8_t *end = base + nt->OptionalHeader.SizeOfImage, *ctor = NULL; int hits = 0;
    uint64_t pref = nt->OptionalHeader.ImageBase, size = nt->OptionalHeader.SizeOfImage;
#define FIXP(x) ((uint8_t *)(((uint64_t)(uintptr_t)(x) - pref < size) ? (uintptr_t)(base + ((uint64_t)(uintptr_t)(x) - pref)) : (uintptr_t)(x)))   /* offline test: image mapped without relocations */
    for (int k = 0; k < nt->FileHeader.NumberOfSections; k++, sec++) {
        if (!memcmp(sec->Name, ".text", 5)) continue;
        uint8_t *lo = base + sec->VirtualAddress, *hi = lo + sec->Misc.VirtualSize;
        for (uint8_t *q = lo; q + 16 <= hi; q += 8) {
            uint8_t *str = FIXP(*(uint8_t **)q), *fn = FIXP(*(uint8_t **)(q + 8));
            if (str <= base || str + 5 > end || !in_text(im, fn)) continue;
            if (in_text(im, str) || memcmp(str, "tags", 5) || str[-1] != 0) continue;
            if (ctor != fn) { ctor = fn; hits++; }
        }
    }
    if (hits != 1) return hits ? "tags action entry ambiguous" : "tags action entry not found";
    uint8_t *vt = NULL, *after = NULL;
    for (uint8_t *p = ctor; p < ctor + 0x80; p++)
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D && (p[2] & 0xC7) == 0x05) {
            uint8_t *t = rel32(p + 3);
            if (t > base && t < end && !in_text(im, t)) { vt = t; after = p + 7; break; }
        }
    if (!vt) return "tags action vtable not found";
    static const uint8_t ctor_sig[] = { 0xC6, 0x81, 0x00, 0x03, 0x00, 0x00, 0x00 };   /* mov byte [rcx+0x300],0 */
    uint8_t *cc = next_call(im, after, 0x20, NULL);
    int ok = 0;
    for (uint8_t *q = cc; cc && q < cc + 0x20; q++) if (!memcmp(q, ctor_sig, sizeof ctor_sig)) ok = 1;
    if (!ok) return "TagContainer ctor not recognised";
    uint8_t *ps = FIXP(((uint8_t **)vt)[5]), *fs = NULL;
#undef FIXP
    if (!in_text(im, ps)) return "tags action parse not in .text";
    for (uint8_t *q = ps; q < ps + 0x180 && !fs; q++)
        if (q[0] == 0x41 && q[1] == 0xB0 && q[2] == 0x20) fs = next_call(im, q + 3, 0x10, NULL);
    if (!fs) return "FromString not found";
    ok = 0;
    for (uint8_t *q = fs; q < fs + 0x40; q++)
        if ((q[0] & 0xFB) == 0x48 && q[1] == 0x8B && (q[2] & 0xC7) == 0x81 && *(uint32_t *)(q + 3) == TAGS_VEC) ok = 1;
    if (!ok) return "FromString not recognised";
    s->tcctor = cc; s->tcfromstr = fs;
    return NULL;
}

/* vtable of a class by RTTI name: type descriptor (name at +0x10) -> complete object locator (sig 1, offset 0, +0xC type
 * descriptor rva, +0x14 self rva) -> the qword pointing at it sits right before the vtable. Pointers are compared as
 * live and as preferred-base addresses (offline test maps the exe without relocations). */
static void **find_vtable_rtti(img_t *im, const char *name)
{
    uint8_t *base = im->base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    size_t size = nt->OptionalHeader.SizeOfImage, n = strlen(name) + 1;
    uint64_t pref = nt->OptionalHeader.ImageBase;
    uint8_t *td = NULL;
    for (uint8_t *p = im->hi; p + n <= base + size; p++)
        if (*p == '.' && !memcmp(p, name, n)) { td = p - 0x10; break; }
    if (!td) return NULL;
    uint32_t tdr = (uint32_t)(td - base);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (int k = 0; k < nt->FileHeader.NumberOfSections; k++, sec++) {
        if (!memcmp(sec->Name, ".text", 5)) continue;
        uint8_t *lo = base + sec->VirtualAddress, *hi = lo + sec->Misc.VirtualSize;
        for (uint8_t *p = lo; p + 24 <= hi; p += 4) {
            const uint32_t *col = (const uint32_t *)p;
            if (col[0] != 1 || col[1] != 0 || col[3] != tdr || col[5] != (uint32_t)(p - base)) continue;
            uint64_t va1 = (uint64_t)(uintptr_t)p, va2 = (uint64_t)(p - base) + pref;
            IMAGE_SECTION_HEADER *s2 = IMAGE_FIRST_SECTION(nt);
            for (int j = 0; j < nt->FileHeader.NumberOfSections; j++, s2++) {
                if (!memcmp(s2->Name, ".text", 5)) continue;
                uint8_t *l2 = base + s2->VirtualAddress, *h2 = l2 + s2->Misc.VirtualSize;
                for (uint8_t *q = l2; q + 16 <= h2; q += 8)
                    if (*(uint64_t *)q == va1 || *(uint64_t *)q == va2) return (void **)(q + 8);
            }
        }
    }
    return NULL;
}

/* 0.1.50 close switch: (1) the battle update's call of the helper, (2) the helper's one eFight call, (3) the battle state's own read of
 * fight/distance: mov rcx,[rdi+30h]; call getter; ... movss [rdi+X],xmm0, X = the field the update compares */
static const char *find_close(img_t *im, sites_t *s)
{
    static const uint8_t A[] = { 0x44,0x0F,0x2F,0xC0, 0x76,0x1F, 0x48,0x8B,0x57,0x18, 0x48,0x85,0xD2, 0x74,0x16, 0xF6,0x42,0x30,0x04, 0x74,0x10, 0x48,0x8B,0xCE, 0xE8 };
    int n = 0;
    for (uint8_t *p = im->lo; p + 40 <= im->hi; p++)
        if (!memcmp(p, A, sizeof A) && p[29] == 0x84 && p[30] == 0xC0 && p[31] == 0x0F && p[32] == 0x85) { s->cs_call = p + 24; n++; }
    if (n != 1) return n ? "battle switch call not unique" : "battle switch call not found";
    s->cs_fn = rel32(s->cs_call + 1);
    RUNTIME_FUNCTION *f = in_text(im, s->cs_fn) ? func_of(im, s->cs_fn) : NULL;
    if (!f || im->base + f->BeginAddress != s->cs_fn) return "battle switch helper is no function start";
    if (!s->fight) return "no eFight factory";
    n = 0;
    for (uint8_t *p = s->cs_fn; p + 5 <= im->base + f->EndAddress; p++)
        if (p[0] == 0xE8 && rel32(p + 1) == s->fight) { s->cs_inner = p; n++; }
    if (n != 1) return n ? "helper's eFight call not unique" : "helper's eFight call not found";
    /* the update's compare, a little before the call: movss xmm1,[rsi+X]; comiss xmm1,xmm6 */
    for (uint8_t *p = s->cs_call - 0x80; p < s->cs_call && !s->cs_off; p++)
        if (!memcmp(p, "\xF3\x0F\x10\x8E", 4) && !memcmp(p + 8, "\x0F\x2F\xCE", 3)) s->cs_off = *(uint32_t *)(p + 4);
    if (!s->cs_off) return "battle state's fight distance field not found";
    n = 0;
    for (uint8_t *p = im->lo; p + 0x28 <= im->hi; p++) {
        if (memcmp(p, "\x48\x8B\x4F\x30\xE8", 5)) continue;
        for (uint8_t *q = p + 9; q < p + 9 + 8; q++)
            if (!memcmp(q, "\xF3\x0F\x11\x87", 4) && *(uint32_t *)(q + 4) == s->cs_off) {
                int name = 0;                                                   /* lea rdx,["fight/distance"] just before */
                for (uint8_t *l = p - 0x40; l < p; l++) if (l[0] == 0x48 && l[1] == 0x8D && l[2] == 0x15 && !memcmp(rel32(l + 3), "fight/distance", 15)) name = 1;
                if (name) { s->cs_rcall = p + 4; n++; }
                break;
            }
    }
    if (n != 1) return n ? "fight/distance read not unique" : "fight/distance read not found";
    s->cs_rfn = rel32(s->cs_rcall + 1);
    return in_text(im, s->cs_rfn) ? NULL : "fight/distance getter not in the code";
}
static const char *find_all(uint8_t *base, sites_t *s)
{
    IMAGE_DOS_HEADER *d = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + d->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    img_t im = { base, NULL, NULL, NULL, 0 };
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++)
        if (!memcmp(sec->Name, ".text", 5)) { im.lo = base + sec->VirtualAddress; im.hi = im.lo + sec->Misc.VirtualSize; break; }
    if (!im.lo) return "no .text section";
    IMAGE_DATA_DIRECTORY *ex = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!ex->VirtualAddress || !ex->Size) return "no exception directory";
    im.rf = (RUNTIME_FUNCTION *)(base + ex->VirtualAddress);
    im.nrf = ex->Size / sizeof *im.rf;

    memset(s, 0, sizeof *s);
    int found = 0;
    for (uint8_t *p = im.lo; p + sizeof SIG_FLAGS / 2 <= im.hi; p++) {
        if (!MATCH(p, SIG_FLAGS)) continue;
        RUNTIME_FUNCTION *f = func_of(&im, p);
        if (!f) continue;
        uint8_t *fn = base + f->BeginAddress, *fe = base + f->EndAddress;
        if (memcmp(fn, PROLOG, sizeof PROLOG)) continue;
        if (fe - fn > 0x600) continue;
        uint32_t off = 0;
        for (uint8_t *q = fn; q + sizeof SIG_ADDTAGS / 2 <= fe; q++)
            if (MATCH(q, SIG_ADDTAGS)) { off = *(uint32_t *)(q + 3); break; }
        if (off < 0x400 || off > 0x3000) continue;
        if (s->fn == fn) continue;
        if (s->fn) return "ammo match function not unique";
        s->fn = fn; s->ammotags = off; found++;
    }
    if (!found) return "ammo match function not found (unknown exe build, or already patched)";
    for (uint8_t *p = im.lo; p + sizeof SIG_LINK / 2 <= im.hi; p++)
        if (MATCH(p, SIG_LINK)) s->linksites++;
    s->charge_err = find_charge(&im, s);
    s->inst_err = find_instant(&im, s);
    if (!s->inst_err) s->inst_err = find_takeitem(&im, s);
    s->tc_err = find_tagcont(&im, s);
    s->vt_attack  = find_vtable_rtti(&im, ".?AUeAttack@Order@@");
    s->vt_attackb = find_vtable_rtti(&im, ".?AUeAttackBasic@Order@@");
    s->vt_fight   = find_vtable_rtti(&im, ".?AUeFight@Order@@");
    s->cs_err = s->charge_err ? s->charge_err : find_close(&im, s);             /* 0.1.50 */
    /* MakeMove(xy, flag): the function holding the "Moving to zero bug!" assert (game exe+0x8F3600,
     * editor 0x779730 opens mov [rsp+10h],rbx, server 0x708330) */
    {
        IMAGE_NT_HEADERS64 *nt2 = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
        uint8_t *end = base + nt2->OptionalHeader.SizeOfImage, *str = NULL;
        static const char msg[] = "Moving to zero bug!";
        for (uint8_t *q = im.hi; q + sizeof msg + 1 <= end && !str; q++)
            if (q[0] == 0 && !memcmp(q + 1, msg, sizeof msg)) str = q + 1;
        uint8_t *ref = NULL;
        for (uint8_t *q = im.lo; str && q + 7 <= im.hi && !ref; q++)
            if ((q[0] == 0x48 || q[0] == 0x4C) && q[1] == 0x8D && (q[2] & 0xC7) == 0x05 && rel32(q + 3) == str) ref = q;
        RUNTIME_FUNCTION *rf = ref ? func_of(&im, ref) : NULL;
        uint8_t *f = rf ? base + rf->BeginAddress : NULL;
        if (f && ref - f < 0x100 && f[0] == 0x48 && f[1] == 0x89 && f[2] == 0x5C && f[3] == 0x24 && (f[4] == 0x08 || f[4] == 0x10)) s->mkmove = f;
    }
    /* blow start ray check: mov rax,[rip+hits]; cmp rax,[rip+hits+8]; je fail; cmp [rax+18h],rTarget; jne fail */
    {
        int n = 0;
        for (uint8_t *p = im.lo; p + 30 <= im.hi; p++) {
            if (p[0] != 0x48 || p[1] != 0x8B || p[2] != 0x05 || p[7] != 0x48 || p[8] != 0x3B || p[9] != 0x05) continue;
            if (p[14] != 0x0F || p[15] != 0x84 || p[20] != 0x4C || p[21] != 0x39 || (p[22] & 0xC7) != 0x40 || p[23] != 0x18) continue;
            if (p[24] != 0x0F || p[25] != 0x85) continue;
            uint8_t *g1 = rel32(p + 3), *g2 = rel32(p + 10);
            if (g2 != g1 + 8) continue;
            uint8_t *f1 = rel32(p + 16), *f2 = rel32(p + 26);
            if (f1 != f2) continue;
            n++;
            s->ray_site = p; s->ray_hits = g1; s->ray_fail = f1; s->ray_ok = p + 30; s->ray_reg = 8 + ((p[22] >> 3) & 7);
        }
        s->ray_err = n == 1 ? NULL : (n ? "melee ray check not unique" : "melee ray check not found");
    }
    /* 0.1.47 blow probe: the picker holding the ray test (15 movable entry bytes), its 3 calls of the tag test (call; test al,al)
     * after the ray, and the reach test (first call; test rax,rax after them) */
    s->pk_err = "no ray site";
    if (!s->ray_err) {
        RUNTIME_FUNCTION *f = func_of(&im, s->ray_site);
        static const uint8_t PK_A[15] = { 0x44,0x88,0x44,0x24,0x18, 0x48,0x89,0x54,0x24,0x10, 0x48,0x89,0x4C,0x24,0x08 };
        static const uint8_t PK_B[15] = { 0x48,0x8B,0xC4, 0x44,0x88,0x40,0x18, 0x48,0x89,0x50,0x10, 0x48,0x89,0x48,0x08 };
        s->pk_err = "picker function not found";
        if (f) {
            uint8_t *fn = im.base + f->BeginAddress, *end = im.base + f->EndAddress;
            for (int ch = 0; ch < 4; ch++) {   /* game / server: the loop is in chained chunks right after the entry chunk */
                RUNTIME_FUNCTION *nx = func_of(&im, end);
                if (!nx || im.base + nx->BeginAddress != end || !((im.base[nx->UnwindData] >> 3) & 4)) break;
                end = im.base + nx->EndAddress;
            }
            s->pk_err = "picker entry bytes unknown";
            if (!memcmp(fn, PK_A, 15) || !memcmp(fn, PK_B, 15)) {
                uint8_t *cs[16], *ct[16]; int nc = 0;
                for (uint8_t *p = s->ray_site + 30; p + 7 < end && nc < 16; p++)
                    if (p[0] == 0xE8 && p[5] == 0x84 && p[6] == 0xC0) { cs[nc] = p; ct[nc] = rel32(p + 1); nc++; }
                uint8_t *tt = NULL; int k = 0;
                for (int i = 0; i < nc && !tt; i++) { int m = 0; for (int j = 0; j < nc; j++) if (ct[j] == ct[i]) m++; if (m == 3) tt = ct[i]; }
                s->pk_err = "tag test calls not found";
                if (tt) {
                    for (int i = 0; i < nc; i++) if (ct[i] == tt) s->pk_s[k++] = cs[i];
                    s->pk_geom = NULL;
                    for (uint8_t *p = s->pk_s[2] + 5; p + 8 < end; p++)
                        if (p[0] == 0xE8 && p[5] == 0x48 && p[6] == 0x85 && p[7] == 0xC0) { s->pk_geom = p; break; }
                    s->pk_err = s->pk_geom && in_text(&im, rel32(s->pk_geom + 1)) ? NULL : "reach call not found";
                    if (!s->pk_err) s->pk_fn = fn;
                }
            }
        }
    }
    /* blow reach: GetBlowDistance = movsxd rax,ecx; lea r,[rip+table]; movss xmm0,[r+rax*4]; ret,
     * table holds the vanilla 17 / 29 / 35 (near / medium / far, world units) */
    for (uint8_t *p = im.lo; p + 17 <= im.hi; p++) {
        if (p[0] != 0x48 || p[1] != 0x63 || p[2] != 0xC1 || p[3] != 0x48 || p[4] != 0x8D || (p[5] & 0xC7) != 0x05) continue;
        int reg = (p[5] >> 3) & 7;
        if (p[10] != 0xF3 || p[11] != 0x0F || p[12] != 0x10 || p[13] != 0x04 || p[14] != (0x80 | reg) || p[15] != 0xC3) continue;
        float *t = (float *)rel32(p + 6);
        if (t[0] != 17.0f || t[1] != 29.0f || t[2] != 35.0f) continue;
        if (s->blowfn) { s->blowfn = NULL; s->blowtab = NULL; break; }   /* not unique: leave it alone */
        s->blowfn = p; s->blowtab = t;
    }
    /* 0.7.1 reload cancel: three function starts by signature, each must be unique */
    {
        int nb = 0, nc = 0, nw = 0, nm = 0, ng = 0;
        for (uint8_t *p = im.lo; p + 80 <= im.hi; p++) {
            if (MATCH(p, SIG_INVBUSY))   { s->invbusy = p; nb++; }
            if (MATCH(p, SIG_INVCANCEL)) { s->invcancel = p; nc++; }
            if (MATCH(p, SIG_CURWEAP))   { s->curweap = p; nw++; }
            if (MATCH(p, SIG_ISMANUAL))  { s->ismanual = p; nm++; }           /* 0.7.11 */
            if (MATCH(p, SIG_MGRACT)) {                                         /* 0.7.12 */
                uint8_t *g1 = p + 7 + *(const int32_t *)(p + 3), *g2 = p + 16 + 7 + *(const int32_t *)(p + 16 + 3);
                uint8_t *fn = p + 16 + 7 + 5 + *(const int32_t *)(p + 16 + 7 + 1);
                if (g1 == g2 && in_text(&im, fn) && memcmp(fn, MGR_GETACTOR, sizeof MGR_GETACTOR) == 0) { s->mgr = (uint8_t **)g1; ng++; }
            }
        }
        if (nm != 1) { s->manual_err = nm ? "IsManualControlled not unique" : "IsManualControlled not found"; s->ismanual = NULL; }
        if (ng != 1) { s->mgr_err = ng ? "manual-control manager not unique" : "manual-control manager not found"; s->mgr = NULL; }
        if (nb != 1 || nc != 1 || nw != 1) {
            s->rc_err = nb != 1 ? (nb ? "inventory busy test not unique" : "inventory busy test not found")
                      : nc != 1 ? (nc ? "inventory cancel-all not unique" : "inventory cancel-all not found")
                      : (nw ? "GetCurrentWeapon not unique" : "GetCurrentWeapon not found");
            s->invbusy = s->invcancel = s->curweap = NULL;
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------- ini */
static int split_list(const char *src, char out[][TLEN], int max)
{
    int n = 0; const char *p = src;
    while (*p && n < max) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        int k = 0;
        while (*p && *p != ',' && *p != ' ' && *p != '\t' && k < TLEN - 1) out[n][k++] = lc(*p++);
        while (*p && *p != ',' && *p != ' ' && *p != '\t') p++;
        out[n][k] = 0;
        if (k) n++;
    }
    return n;
}

static void load_ini(const char *ini)
{
    char buf[1024];
    cfg_enabled     = GetPrivateProfileIntA("MeleeStance", "Enabled", 1, ini);
    cfg_log         = GetPrivateProfileIntA("MeleeStance", "Log", 1, ini);
    cfg_skip_linked = GetPrivateProfileIntA("MeleeStance", "SkipLinked", 1, ini);
    cfg_lift_ready  = GetPrivateProfileIntA("MeleeStance", "DrawFromBelt", 1, ini);
    cfg_manual_skip = GetPrivateProfileIntA("MeleeStance", "SkipDirectControl", 1, ini);   /* 0.7.11 */
    {   char sk[256]; GetPrivateProfileStringA("MeleeStance", "SkipTags", "tp_jetpack,hidden,melee_disabled,disable_melee,valkyrie,sensor_off,tp_leap", sk, sizeof sk, ini);   /* 0.7.17 */
        n_skiptags = split_list(sk, cfg_skiptags, 8);
        GetPrivateProfileStringA("MeleeStance", "IgnoreTargetTags", "hidden,melee_disabled,valkyrie,sensor_off", sk, sizeof sk, ini);   /* 0.7.28 */
        n_tgttags = split_list(sk, cfg_tgttags, 8); }
    cfg_order_on = GetPrivateProfileIntA("AutoDraw", "OrderPicks", 1, ini);                  /* 0.7.17 */
    cfg_manual_diag = GetPrivateProfileIntA("MeleeStance", "DiagManual", 0, ini);          /* 0.7.14 */
    cfg_hooktime = GetPrivateProfileIntA("MeleeStance", "HookTiming", 1, ini);             /* 0.7.34 */
    cfg_kcache = GetPrivateProfileIntA("MeleeStance", "FastPass", 1, ini);                 /* 0.7.35 */
    cfg_gate = GetPrivateProfileIntA("MeleeStance", "ClientGate", 1, ini);                 /* 0.7.35 */
    GetPrivateProfileStringA("MeleeStance", "Tag", "melee_stance", cfg_tag, sizeof cfg_tag, ini);
    GetPrivateProfileStringA("MeleeStance", "MeleeAmmoTags",
        "melee_light,melee_heavy,medium_inf_melee_target,medium_veh_melee_target,heavy_veh_melee_target", buf, sizeof buf, ini);
    n_mtags = split_list(buf, cfg_mtags, MAXT);
    cfg_charge        = GetPrivateProfileIntA("Charge", "Enabled", 1, ini);
    GetPrivateProfileStringA("Charge", "Tag", "has_melee_weapon", cfg_ctag, sizeof cfg_ctag, ini);
    cfg_charge_inhand = GetPrivateProfileIntA("Charge", "MeleeInHand", 1, ini);
    cfg_weapon_attack = GetPrivateProfileIntA("Charge", "WeaponAttack", 1, ini);    /* gem_melee 0.1.41-g8 */
    cfg_charge_player = GetPrivateProfileIntA("Charge", "PlayerUnits", 1, ini);
    cfg_zerg_on = GetPrivateProfileIntA("Zerg", "Enabled", 1, ini);                          /* 0.7.29 */
    cfg_zerg_dist = (float)GetPrivateProfileIntA("Zerg", "Distance", 1600, ini);
    cfg_zerg_reorder = GetPrivateProfileIntA("Zerg", "ReorderMs", 700, ini);
    {   char zt[TLEN]; GetPrivateProfileStringA("Zerg", "Tag", "melee_infantry", zt, sizeof zt, ini);   /* 0.7.30 */
        cfg_zerg_tag[0][0] = 0; split_list(zt, cfg_zerg_tag, 1); }
    cfg_charge_cd     = (uint32_t)GetPrivateProfileIntA("Charge", "CooldownMs", 4000, ini);
    cfg_retarget      = (uint32_t)GetPrivateProfileIntA("Charge", "RetargetMs", 1500, ini);
    cfg_refresh_ms    = (uint32_t)GetPrivateProfileIntA("Charge", "RefreshMs", 400, ini);
    {
        char b2[64];
        GetPrivateProfileStringA("Charge", "SwitchRatio", "0.6", b2, sizeof b2, ini);
        cfg_switch = (float)atof(b2); if (cfg_switch < 0.1f) cfg_switch = 0.1f; if (cfg_switch > 1.0f) cfg_switch = 1.0f;
        GetPrivateProfileStringA("Charge", "ProgressUnits", "10", b2, sizeof b2, ini);
        cfg_progress = (float)atof(b2); if (cfg_progress < 0.0f) cfg_progress = 0.0f;
        GetPrivateProfileStringA("Charge", "CloseDistance", "200", b2, sizeof b2, ini);
        cfg_close = (float)atof(b2); if (cfg_close < 0.0f) cfg_close = 0.0f;
        cfg_runmode = GetPrivateProfileIntA("Charge", "RunMode", 2, ini); if (cfg_runmode > 3) cfg_runmode = 3;
        GetPrivateProfileStringA("Charge", "MoveRefreshUnits", "40", b2, sizeof b2, ini);
        cfg_refresh = (float)atof(b2); if (cfg_refresh < 10.0f) cfg_refresh = 10.0f;
        GetPrivateProfileStringA("Charge", "MoveRefreshFraction", "0.4", b2, sizeof b2, ini);                 /* 0.7.13 */
        cfg_refresh_frac = (float)atof(b2); if (cfg_refresh_frac < 0.0f) cfg_refresh_frac = 0.0f; if (cfg_refresh_frac > 1.0f) cfg_refresh_frac = 1.0f;
        GetPrivateProfileStringA("Charge", "MoveRefreshMaxUnits", "200", b2, sizeof b2, ini);                 /* gem_melee S23 */
        cfg_refresh_max = (float)atof(b2); if (cfg_refresh_max < 0.0f) cfg_refresh_max = 0.0f; if (cfg_refresh_max > 0.0f && cfg_refresh_max < cfg_refresh) cfg_refresh_max = cfg_refresh;
    }
    cfg_lead = GetPrivateProfileIntA("Charge", "Lead", 1, ini);                                                  /* gem_melee S24 */
    GetPrivateProfileStringA("Charge", "LeadSeconds", "3", buf, sizeof buf, ini);
    cfg_lead_s = (float)atof(buf); if (cfg_lead_s < 0.0f) cfg_lead_s = 0.0f; if (cfg_lead_s > 10.0f) cfg_lead_s = 10.0f;
    GetPrivateProfileStringA("Charge", "LeadKeep", "0.5", buf, sizeof buf, ini);
    cfg_lead_keep = (float)atof(buf); if (cfg_lead_keep < 0.0f) cfg_lead_keep = 0.0f;
    GetPrivateProfileStringA("Charge", "LeadRunSpeed", "120", buf, sizeof buf, ini);
    cfg_lead_run = (float)atof(buf); if (cfg_lead_run < 20.0f) cfg_lead_run = 20.0f; if (cfg_lead_run > 1000.0f) cfg_lead_run = 1000.0f;
    GetPrivateProfileStringA("Charge", "LeadMaxFraction", "0.5", buf, sizeof buf, ini);
    cfg_lead_frac = (float)atof(buf); if (cfg_lead_frac < 0.0f) cfg_lead_frac = 0.0f; if (cfg_lead_frac > 1.0f) cfg_lead_frac = 1.0f;
    cfg_smooth = GetPrivateProfileIntA("Charge", "Smooth", 1, ini);                                              /* gem_melee S25 */
    cfg_replace = GetPrivateProfileIntA("Charge", "ReplaceOwn", 1, ini);                                         /* gem_melee 0.1.6 */
    cfg_smooth_ms = (uint32_t)GetPrivateProfileIntA("Charge", "SmoothMs", 600, ini); if (cfg_smooth_ms < 100) cfg_smooth_ms = 100;
    GetPrivateProfileStringA("Charge", "SmoothFraction", "0.1", buf, sizeof buf, ini);
    cfg_smooth_frac = (float)atof(buf); if (cfg_smooth_frac < 0.0f) cfg_smooth_frac = 0.0f; if (cfg_smooth_frac > 1.0f) cfg_smooth_frac = 1.0f;
    GetPrivateProfileStringA("Charge", "MaxDistance", "2000", buf, sizeof buf, ini);
    cfg_charge_max = (float)atof(buf);
    GetPrivateProfileStringA("Charge", "PlayerMaxDistance", "1000", buf, sizeof buf, ini);
    cfg_charge_pmax = (float)atof(buf);
    GetPrivateProfileStringA("Charge", "MinDistance", "60", buf, sizeof buf, ini);
    cfg_charge_min = (float)atof(buf);
    cfg_multi = GetPrivateProfileIntA("MultiSelect", "Enabled", 1, ini);
    cfg_draw  = GetPrivateProfileIntA("MeleeStance", "DrawOnToggle", 1, ini);
    cfg_draw_cd = (uint32_t)GetPrivateProfileIntA("MeleeStance", "DrawCooldownMs", 3000, ini);
    GetPrivateProfileStringA("MeleeStance", "DrawButton", "melee_toggle", cfg_drawbtn, sizeof cfg_drawbtn, ini);
    cfg_ray = GetPrivateProfileIntA("ShieldMelee", "Enabled", 0, ini);
    cfg_probe = GetPrivateProfileIntA("ShieldMelee", "BlowProbe", 0, ini);
    cfg_stare      = GetPrivateProfileIntA("Stare", "Enabled", 1, ini);                             /* 0.1.49 */
    cfg_stare_ms   = (uint32_t)GetPrivateProfileIntA("Stare", "StareMs", 1000, ini); if (cfg_stare_ms < 300) cfg_stare_ms = 300;
    cfg_stare_rest = (uint32_t)GetPrivateProfileIntA("Stare", "RestMs", 4000, ini);
    cfg_stare_max  = GetPrivateProfileIntA("Stare", "MaxSteps", 4, ini); if (cfg_stare_max < 0) cfg_stare_max = 0; if (cfg_stare_max > 6) cfg_stare_max = 6;
    { char sb[32]; GetPrivateProfileStringA("Stare", "StepUnits", "32", sb, sizeof sb, ini); cfg_stare_step = (float)atof(sb); if (cfg_stare_step < 20.0f) cfg_stare_step = 20.0f; if (cfg_stare_step > 45.0f) cfg_stare_step = 45.0f; }
    cfg_stare_veh  = GetPrivateProfileIntA("Stare", "Vehicles", 1, ini);                            /* 0.1.49 */
    cfg_stare_vms  = (uint32_t)GetPrivateProfileIntA("Stare", "VehicleStareMs", 1500, ini); if (cfg_stare_vms < 500) cfg_stare_vms = 500;
    { char sb[32]; GetPrivateProfileStringA("Stare", "ClearUnits", "14", sb, sizeof sb, ini); cfg_stare_clear = (float)atof(sb); if (!(cfg_stare_clear >= 6.0f)) cfg_stare_clear = 6.0f; if (cfg_stare_clear > 40.0f) cfg_stare_clear = 40.0f; }
    GetPrivateProfileStringA("Stare", "BusyTags", "sc_request_tag_fight_attack", buf, sizeof buf, ini);
    n_stare_busy = split_list(buf, cfg_stare_busy, 2);
    GetPrivateProfileStringA("ShieldMelee", "SeeThroughTag", "forcefield", buf, sizeof buf, ini);
    split_list(buf, cfg_seetag, 1);
    cfg_down_on = GetPrivateProfileIntA("Downed", "Enabled", 1, ini);
    GetPrivateProfileStringA("Downed", "Tag", "start_personage", buf, sizeof buf, ini);
    split_list(buf, cfg_downtag, 1);
    cfg_blow_on = GetPrivateProfileIntA("BlowReach", "Enabled", 1, ini);
    static const char *bk[3] = { "Near", "Medium", "Far" }, *bd[3] = { "45", "45", "45" };
    for (int i = 0; i < 3; i++) {
        GetPrivateProfileStringA("BlowReach", bk[i], bd[i], buf, sizeof buf, ini);
        cfg_blow[i] = (float)atof(buf[0] ? buf : bd[i]);      /* 0.1.43: an empty value = the default, not 2 units */
        if (cfg_blow[i] < 2.0f) cfg_blow[i] = 2.0f;           /* the engine skips targets closer than 2 units */
    }
    GetPrivateProfileStringA("MeleeStance", "AlwaysTag", "melee_always", cfg_atag, sizeof cfg_atag, ini);
    GetPrivateProfileStringA("MeleeStance", "AutoMeleeTag", "melee_infantry", cfg_amtag, sizeof cfg_amtag, ini);   /* 0.7.42 (empty = 0.7.41) */
    cfg_am_ai     = GetPrivateProfileIntA("MeleeStance", "AutoMeleeAI", 0, ini);                /* gem_melee 0.1.25 */
    cfg_ad_on     = GetPrivateProfileIntA("AutoDraw", "Enabled", 1, ini);
    cfg_ad_player = GetPrivateProfileIntA("AutoDraw", "PlayerUnits", 0, ini);
    cfg_ad_hold   = (uint32_t)GetPrivateProfileIntA("AutoDraw", "HoldMs", 3000, ini);
    GetPrivateProfileStringA("AutoDraw", "Distance", "100", buf, sizeof buf, ini);
    cfg_ad_dist = (float)atof(buf); if (cfg_ad_dist < 0.0f) cfg_ad_dist = 0.0f;
    GetPrivateProfileStringA("AutoDraw", "Item", "melee", cfg_ad_item, sizeof cfg_ad_item, ini);
    cfg_probe_on   = GetPrivateProfileIntA("AutoDraw", "Probe", 1, ini);                       /* 0.7.16 */
    cfg_probe_ms   = (uint32_t)GetPrivateProfileIntA("AutoDraw", "ProbeMs", 300, ini);
    cfg_probe_cd   = (uint32_t)GetPrivateProfileIntA("AutoDraw", "ProbeCooldownMs", 4000, ini);
    cfg_nomelee_ms = (uint32_t)GetPrivateProfileIntA("AutoDraw", "NoMeleeMs", 20000, ini);
    cfg_probe_any  = GetPrivateProfileIntA("AutoDraw", "ProbeAnyRange", 1, ini);                /* 0.7.18 */
    cfg_known_ms   = (uint32_t)GetPrivateProfileIntA("AutoDraw", "KnownMs", 300000, ini);
    cfg_poll_on    = GetPrivateProfileIntA("AutoDraw", "OrderPoll", 1, ini);
    cfg_poll_ms    = (uint32_t)GetPrivateProfileIntA("AutoDraw", "PollMs", 250, ini);
    cfg_blind_ms   = (uint32_t)GetPrivateProfileIntA("AutoDraw", "BlindCheckMs", 8000, ini);      /* 0.7.19; 0.7.24: 8000 */
    cfg_sight      = GetPrivateProfileIntA("AutoDraw", "NeedSight", 1, ini);                        /* 0.1.57 */
    cfg_maxup      = (float)GetPrivateProfileIntA("AutoDraw", "MaxHeight", 40, ini);
    cfg_prox_on    = GetPrivateProfileIntA("AutoDraw", "Proximity", 1, ini);                        /* 0.7.24 */
    cfg_esc_ms     = (uint32_t)GetPrivateProfileIntA("AutoDraw", "EscalateMs", 1500, ini);
    { char lf[32]; GetPrivateProfileStringA("AutoDraw", "LeaveFactor", "1.5", lf, sizeof lf, ini); cfg_leave = (float)atof(lf); if (cfg_leave < 1.0f) cfg_leave = 1.0f; }   /* 0.7.27 */
    cfg_tick_on    = GetPrivateProfileIntA("AutoDraw", "Tick", 1, ini);                             /* 0.7.22 */
    cfg_tick_ms    = (uint32_t)GetPrivateProfileIntA("AutoDraw", "TickMs", 100, ini);
    if (cfg_tick_ms < 20) cfg_tick_ms = 20;
    cfg_fight_on   = GetPrivateProfileIntA("AutoDraw", "FightOrder", 1, ini);
    cfg_no_blow    = GetPrivateProfileIntA("Charge", "NoBlow", 1, ini);                             /* 0.1.50 */
    cfg_cs_on      = GetPrivateProfileIntA("CloseSwitch", "Enabled", 1, ini);
    cfg_cs_keep    = (uint32_t)GetPrivateProfileIntA("CloseSwitch", "KeepMs", 4000, ini);
    { char cd[32]; GetPrivateProfileStringA("CloseSwitch", "Distance", "100", cd, sizeof cd, ini); cfg_cs_dist = (float)atof(cd); if (!(cfg_cs_dist > 0.0f)) cfg_cs_on = 0; }
    cfg_fight_cd   = (uint32_t)GetPrivateProfileIntA("AutoDraw", "FightCooldownMs", 1500, ini);
    if (!cfg_probe_ms) cfg_probe_ms = 1;
    cfg_veh_on     = GetPrivateProfileIntA("Vehicles", "Enabled", 1, ini);
    cfg_fm_on      = GetPrivateProfileIntA("FaunaMelee", "Enabled", 1, ini);                    /* gem_melee 0.1.32 */
    GetPrivateProfileStringA("FaunaMelee", "Prop", "fauna_main", cfg_fm_prop, sizeof cfg_fm_prop, ini);
    GetPrivateProfileStringA("FaunaMelee", "DrawExtra", "60", buf, sizeof buf, ini);
    cfg_fm_extra = (float)atof(buf); if (cfg_fm_extra < 0.0f) cfg_fm_extra = 0.0f;
    cfg_inf_ms     = (uint32_t)GetPrivateProfileIntA("Vehicles", "InfantryMs", 500, ini);
    GetPrivateProfileStringA("Vehicles", "InfantryRange", "400", buf, sizeof buf, ini);
    cfg_inf_range = (float)atof(buf); if (cfg_inf_range < 0.0f) cfg_inf_range = 0.0f;
    GetPrivateProfileStringA("Vehicles", "CloseDistance", "400", buf, sizeof buf, ini);
    cfg_close_veh = (float)atof(buf); if (cfg_close_veh < 0.0f) cfg_close_veh = 0.0f;
    cfg_veh_attack = GetPrivateProfileIntA("Vehicles", "CloseAttackOrder", 1, ini);
    GetPrivateProfileStringA("Vehicles", "VehicleMeleeTags", "melee_light,melee_heavy", buf, sizeof buf, ini);
    n_vtags = split_list(buf, cfg_vtags, MAXT);
    cfg_adj_ms = (uint32_t)GetPrivateProfileIntA("Vehicles", "AdjacentMs", 1500, ini);
    GetPrivateProfileStringA("Vehicles", "ContactTag", "hull_contact", buf, sizeof buf, ini);
    n_contacttag = split_list(buf, cfg_contacttag, 1);
    GetPrivateProfileStringA("Vehicles", "AdjacentMax", "120", buf, sizeof buf, ini);
    cfg_adj_extra = (float)atof(buf); if (cfg_adj_extra < 0.0f) cfg_adj_extra = 0.0f;
    cfg_rc_on = GetPrivateProfileIntA("ReloadCancel", "Enabled", 1, ini);
    GetPrivateProfileStringA("ReloadCancel", "KeepTags",
        "mgun,hmg_shell,stubber,lascannon,plasmacannon,sm_weapon_plasmacannon,sm_weapon_heavybolter,rocketlauncher,heavy_flamethrower,grenadelauncher,at_rifle,ogryn_weapon",
        buf, sizeof buf, ini);
    n_keep = split_list(buf, cfg_keep, MAXT);
    jump_load_ini(ini);                                                             /* gem_melee 0.1.31: [Jump] */
}

static void init_tag(void)
{
    char tmp[1][TLEN];
    split_list(cfg_tag, g_tagl, 1);
    n_tagl = 1;
    if (split_list(cfg_atag, tmp, 1)) { strcpy(g_tagl[1], tmp[0]); n_tagl = 2; }
    split_list(cfg_ctag, g_ctagl, 1);
    n_amtag = split_list(cfg_amtag, g_amtag, NAMT);                                 /* 0.7.42 (review: a list) */
    g_amtag_s[0] = 0;
    for (int i = 0; i < n_amtag; i++) { if (i) strcat(g_amtag_s, ","); strcat(g_amtag_s, g_amtag[i]); }
    memset(g_vc, 0, sizeof g_vc);                                                   /* gem_melee 0.1.11: the lists' words changed */
    n_mml = 0;
    for (int i = 0; i < n_tagl; i++) strcpy(g_mml[n_mml++], g_tagl[i]);
    for (int i = 0; i < n_amtag; i++) strcpy(g_mml[n_mml++], g_amtag[i]);
    memset(g_mmc, 0, sizeof g_mmc);
}

/* ---------------------------------------------------------------- gem_melee API (src/core/core.h) */
static int g_installed;                                         /* H1 written */
void stance_cost_read(int64_t *hook_qpc, int64_t *orig_qpc, long *timed, int64_t *poll_qpc)
{ *hook_qpc = st_hook_qpc; *orig_qpc = st_orig_qpc; *timed = st_hook_timed; *poll_qpc = st_hpoll_qpc; }
void *stance_clock_ptr(void) { return (void *)g_clock; }
uint32_t stance_name_vec_off(void) { return cfg_namtags + TAGS_VEC; }
uint32_t stance_enttags_off(void) { return cfg_enttags; }
void stance_set_guarded(void) { g_ms_guarded = 1; }
uint32_t stance_epoch_probe(uint32_t now) { log_epoch(now); return st_epoch_flushes; }

#ifndef MS_TEST
/* ---------------------------------------------------------------- install */
static uint8_t *emit(uint8_t *p, const void *b, size_t n) { memcpy(p, b, n); return p + n; }
static uint8_t *emit_absjmp(uint8_t *p, const void *to)
{
    static const uint8_t j[6] = { 0xFF, 0x25, 0, 0, 0, 0 };
    p = emit(p, j, 6);
    uint64_t t = (uint64_t)(uintptr_t)to;
    return emit(p, &t, 8);
}

/* one page within 2 GB of the exe, for call thunks */
static uint8_t *near_page(uint8_t *at)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity, start = (uintptr_t)at;
    for (uintptr_t d = gran; d < 0x70000000; d += gran)
        for (int sg = -1; sg <= 1; sg += 2) {
            uintptr_t a = sg < 0 ? (start > d ? (start - d) & ~(gran - 1) : 0) : (start + d) & ~(gran - 1);
            MEMORY_BASIC_INFORMATION mb;
            if (!a || !VirtualQuery((void *)a, &mb, sizeof mb) || mb.State != MEM_FREE) continue;
            uint8_t *pg = (uint8_t *)VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (pg) return pg;
        }
    return NULL;
}
static void install_close(const sites_t *s, const uint8_t *base)              /* 0.1.50 */
{
    if (!cfg_cs_on) { logf_("  close switch OFF ([CloseSwitch] Enabled=0 or Distance 0)"); return; }
    const char *why = s->cs_err ? s->cs_err : !cfg_ad_on ? "auto-draw is off" : NULL;
    uint8_t *pg = why ? NULL : near_page(s->cs_call);
    if (!why && !pg) why = "no memory within 2 GB of the exe";
    if (why) { cfg_cs_on = 0; logf_("  close switch OFF: %s", why); return; }
    g_cs_range = (csrange_t)s->cs_rfn; g_cs_fight = (csfight_t)s->cs_fn;
    /* the range goes in last: without it the engine never asks, so a refused patch leaves the switch off */
    static const char *nm[3] = { "P6 close switch order call", "P7 close switch call", "P8 battle fight/distance read" };
    void *to[3] = { (void *)cs_order, (void *)cs_fight, (void *)cs_range };
    uint8_t *site[3] = { s->cs_inner, s->cs_call, s->cs_rcall };
    for (int i = 0; i < 3; i++) emit_absjmp(pg + 16 * i, to[i]);
    FlushInstructionCache(GetCurrentProcess(), pg, 64);
    for (int i = 0; i < 3; i++) {
        uint8_t cp[5]; cp[0] = 0xE8; int32_t d = (int32_t)(pg + 16 * i - (site[i] + 5)); memcpy(cp + 1, &d, 4);
        if (!core_patch_code(CORE_MOD_STANCE, nm[i], site[i], 5, site[i], cp)) { cfg_cs_on = 0; logf_("  close switch OFF: %s refused (see the core patch table)", nm[i]); return; }
    }
    logf_("  close switch ON: Distance=%.0f KeepMs=%u | battle AI call exe+0x%llX -> helper exe+0x%llX, its eFight call exe+0x%llX gives eAttack, fight/distance read exe+0x%llX (state +0x%X)%s",
          cfg_cs_dist, cfg_cs_keep, (unsigned long long)(s->cs_call - base), (unsigned long long)(s->cs_fn - base), (unsigned long long)(s->cs_inner - base),
          (unsigned long long)(s->cs_rcall - base), s->cs_off, cfg_no_blow ? " | NoBlow: the dll gives no eFight either" : "");
}
static void install(void)
{
    uint8_t *base = core_exe_base();                            /* gem_melee: the core's exe image (the itest dry run maps one) */
    sites_t s;
    init_tag();
    if (!cfg_enabled) { logf_("[GEM MeleeStance %s] Enabled=0, not installed", MS_VERSION); return; }
    const char *err = find_all(base, &s);
    if (err) { logf_("[GEM MeleeStance %s] NOT installed: %s", MS_VERSION, err); return; }
    if (s.linksites < 20) {
        cfg_skip_linked = 0;
        logf_("  linked flag test not found (%d sites), SkipLinked off: crews in stance would not fire", s.linksites);
    }
    cfg_ammotags = s.ammotags;
    if (s.clock) g_clock = (volatile uint32_t *)s.clock;     /* also used by the stance (melee carried check) */
    if (cfg_charge && s.charge_err) { cfg_charge = 0; logf_("  charge OFF: %s", s.charge_err); }
    if (s.charge_err && (cfg_ad_on || cfg_veh_on)) { cfg_ad_on = 0; logf_("  auto-draw OFF (needs the charge finders): %s", s.charge_err); }
    if (!s.charge_err) {                       /* engine pointers: charge, auto-draw and the vehicle rule share them */
        g_range = (range_t)s.range; g_scan_lo = s.scan_lo; g_scan_hi = s.scan_hi;
        g_exe_lo = base;                                                            /* 0.7.17: caller RVAs in the order: log */
        g_mkatk = (mkatk_t)s.mkatk; g_addorder = (addord_t)s.addorder; g_setent = (setent_t)s.setent;
        {   /* gem_melee 0.1.41-g6: the vitality state AddOrder refuses an order for, from its own entry (vit_state.h) */
            const char *ve = vs_find(s.addorder, 0x60, &g_vs);
            if (ve) logf_("  dead units: AddOrder's vitality state test NOT recognised (%s) - dead units stay on the order poll list, as before 0.1.41-g6", ve);
            else logf_("  dead units leave the order poll list; a unit in AddOrder's other no-order state gets no order (AddOrder exe+0x%llX: state byte [[unit+0x%X]+0x%X]+0x%X, mask %u; bit 0 = dead)",
                       (unsigned long long)(s.addorder - base), g_vs.act, g_vs.vit, g_vs.st, g_vs.mask);
        }
        g_mkmove = (mkmove_t)s.mkmove;
        g_fight = (fight_t)s.fight; g_mvchange = (mvchange_t)s.mvchange; g_uimove = (uimove_t)s.uimove;
        g_pose_off = s.pose_off; g_pose_fld = s.pose_fld;                                          /* 0.1.55 */
        logf_("  prone men stand up before a melee order %s (0.1.55): posture human+0x%X -> +0x%X", g_pose_off && g_mvchange ? "ON" : "off: posture not found", g_pose_off, g_pose_fld);
        logf_("  stare watchdog %s (0.1.49): StareMs=%u StepUnits=%.0f MaxSteps=%d RestMs=%u BusyTags=%s%s%s | close order from %.0f units", cfg_stare ? "ON" : "off", cfg_stare_ms, cfg_stare_step, cfg_stare_max, cfg_stare_rest,
              n_stare_busy ? cfg_stare_busy[0] : "", n_stare_busy > 1 ? "," : "", n_stare_busy > 1 ? cfg_stare_busy[1] : "", cfg_stare && cfg_weapon_attack && cfg_fight_on && cfg_ad_dist < cfg_close ? cfg_ad_dist : cfg_close);
        logf_("  stare watchdog against vehicles %s (0.1.49): VehicleStareMs=%u ClearUnits=%.0f, hull outline %s", cfg_stare && cfg_stare_veh && cfg_veh_on ? "ON" : "off", cfg_stare_vms, cfg_stare_clear, core_hull_near ? "known" : "not known (yet)");
        logf_("  charge: melee order on an enemy human: %s", cfg_weapon_attack ? "attack order (eAttack) for a unit holding its melee weapon - it strikes with the weapon; eFight (the hand fight) only without one ([Charge] WeaponAttack=1, 0.1.41-g8)" : "eFight, the hand fight ([Charge] WeaponAttack=0)");
        if (!s.mkmove && !s.uimove) logf_("  charge: no move order factory found, the far part of the charge is the attack order too");
        else logf_("  charge: beyond CloseDistance=%.0f: %s (exe+0x%llX)%s, refreshed when the enemy moves %.0f or %.0f%% of the distance (at most %.0f; 0 = no limit); inside: %s (exe+0x%llX)",
                   cfg_close, s.mkmove ? "eMoveTask, the double-click run" : "eAdvance, the click walk", (unsigned long long)((s.mkmove ? s.mkmove : s.uimove) - base),
                   s.mvchange && cfg_runmode >= 0 ? " after eMovementChange" : " (no movement-mode order)", cfg_refresh, cfg_refresh_frac * 100.0f, cfg_refresh_max,
                   s.fight ? "eFight melee order" : "attack order (eFight not found)", (unsigned long long)((s.fight ? s.fight : s.mkatk) - base));
        if (s.mvchange) logf_("  charge: eMovementChange exe+0x%llX, RunMode=%d", (unsigned long long)(s.mvchange - base), cfg_runmode);
        if (cfg_lead && cfg_lead_s > 0.0f) logf_("  charge lead ON: the run at enemy infantry goes to where the enemy will be | LeadSeconds=%.1f LeadKeep=%.2f LeadRunSpeed=%.0f LeadMaxFraction=%.2f, velocity from position samples %u ms apart", cfg_lead_s, cfg_lead_keep, cfg_lead_run, cfg_lead_frac, VEL_MS);   /* gem_melee S24 */
        if (cfg_smooth) logf_("  charge re-aim in place ON: a running charge run gets its new goal inside its own order (the engine's squad-follow way; checked at the first run order) | SmoothMs=%u SmoothFraction=%.2f", cfg_smooth_ms, cfg_smooth_frac);   /* gem_melee S25 */
        logf_("  charge order on a unit still on the dll's own run order: %s", cfg_replace ? "takes its place (AddOrder flags 5, inside the quant); behind any other order one order of the dll's waits, never more; stance off cancels the queue | ReplaceOwn=1" : "appended behind it, as before 0.1.6 | ReplaceOwn=0");
        g_refinit = (vfn1_t)s.refinit; g_tagctor = (vfn1_t)s.tagctor; g_refvt = s.refvt;
        g_refdtor = (vfn1_t)s.refdtor; g_tagdtor = (vfn1_t)s.tagdtor;
        g_reflist_off = s.reflist;
        if (s.reflist) logf_("  refs: entity ref list at +0x%X, stale refs are dropped without unlink", s.reflist);
        else logf_("  refs: entity ref list offset not found in RefDtor, stale-ref check OFF");
        g_ordstamp = (volatile uint32_t *)s.ordstamp; g_clock = (volatile uint32_t *)s.clock;
    }

    uint8_t *tr = (uint8_t *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) { logf_("[GEM MeleeStance] VirtualAlloc failed (%lu)", GetLastError()); return; }
    uint8_t *q = emit(tr, s.fn, PATCH);
    emit_absjmp(q, s.fn + PATCH);
    FlushInstructionCache(GetCurrentProcess(), tr, 64);
    g_orig = (match_t)tr;

    uint8_t patch[PATCH];
    emit_absjmp(patch, (void *)ms_hook);
    if (!core_patch_code(CORE_MOD_STANCE, "H1 MatchAmmo prologue", s.fn, PATCH, PROLOG, patch)) {   /* gem_melee: core registry, expected = the 14 prologue bytes the finder matched */
        logf_("[GEM MeleeStance %s] NOT installed: MatchAmmo prologue patch refused (see the core patch table)", MS_VERSION); return;
    }
    g_installed = 1;

    char ml[600] = "";
    for (int i = 0; i < n_mtags; i++) { strcat(ml, cfg_mtags[i]); if (i + 1 < n_mtags) strcat(ml, ","); }
    core_bg_register(CORE_MOD_STANCE, stance_bg_step);                             /* 0.7.21; gem_melee: a step of the core thread, also at Log=0 */
    logf_("[GEM MeleeStance %s] installed: ammo match exe+0x%llX, ammo tags +0x%X, linked +0x%X bit %u (%d sites) | "
          "Tag=%s AlwaysTag=%s MeleeAmmoTags=%s SkipLinked=%d DrawFromBelt=%d Log=%d",
          MS_VERSION, (unsigned long long)(s.fn - base), cfg_ammotags, cfg_linkoff, cfg_linkbit, s.linksites,
          g_tagl[0], n_tagl > 1 ? g_tagl[1] : "-", ml, cfg_skip_linked, cfg_lift_ready, cfg_log);
    if (n_amtag)                                                                    /* 0.7.42 */
        logf_("  no-melee rule ON: AutoMeleeTag=%s | a human neither in melee stance (%s / %s) nor carrying one of these tags never takes melee "
              "ammo (every melee candidate refused, any target, an ordered vehicle too) and keeps the engine's choice of gun; it is never probed, "
              "auto-drawn for, held off its guns, sent a fight order or charged ([Zerg] included); direct control / linked units as before (log no-melee:)",
              g_amtag_s, g_tagl[0], n_tagl > 1 ? g_tagl[1] : "-");
    else logf_("  no-melee rule OFF (AutoMeleeTag empty): every human carrying a melee weapon may be switched to it (0.7.41)");
    if (n_amtag && cfg_am_ai)                                                       /* gem_melee 0.1.25 */
        logf_("  no-melee rule for human players' units only (AutoMeleeAI=1): every AI-controlled human may melee (fight-range auto-draw, charge with a melee weapon in hand); [Zerg] still needs its Tag");
    if (cfg_charge)
        logf_("  charge ON: Tag=%s MeleeInHand=%d PlayerUnits=%d CooldownMs=%u RetargetMs=%u RefreshMs=%u MinDistance=%.0f MaxDistance=%.0f | scan exe+0x%llX, "
              "MakeAttack exe+0x%llX, AddOrder exe+0x%llX, ref vt exe+0x%llX, range exe+0x%llX, clock exe+0x%llX, stamp exe+0x%llX",
              g_ctagl[0], cfg_charge_inhand, cfg_charge_player, cfg_charge_cd, cfg_retarget, cfg_refresh_ms, cfg_charge_min, cfg_charge_max,
              (unsigned long long)(s.scan_lo - base), (unsigned long long)(s.mkatk - base), (unsigned long long)(s.addorder - base),
              (unsigned long long)(s.refvt - base), (unsigned long long)(s.range - base), (unsigned long long)(s.clock - base),
              (unsigned long long)(s.ordstamp - base));
    /* melee through linked shields: replace the blow picker's "first ray hit is the target" test with ms_ray_ok */
    if (cfg_ray) {
        if (s.ray_err) logf_("  melee through shields OFF: %s", s.ray_err);
        else {
            g_ray_hits = s.ray_hits;
            uint8_t *st = tr + 512, *q2 = st;
            /* mid-function site: rsp is already 16-aligned there (game/editor/server prologues), so reserve exactly
             * the 0x20 shadow space; 0x28 (right at a function entry) misaligned the call and crashed in the CRT */
            static const uint8_t sub28[] = { 0x48, 0x83, 0xEC, 0x20 }, add28[] = { 0x48, 0x83, 0xC4, 0x20 };
            static const uint8_t calrax[] = { 0xFF, 0xD0 }, testal[] = { 0x84, 0xC0, 0x74, 0x0E };
            uint8_t movrcx[3] = { (uint8_t)(s.ray_reg >= 8 ? 0x4C : 0x48), 0x89, (uint8_t)(0xC1 | ((s.ray_reg & 7) << 3)) };
            uint8_t movrax[2] = { 0x48, 0xB8 }; uint64_t fn = (uint64_t)(uintptr_t)ms_ray_ok;
            q2 = emit(q2, sub28, 4); q2 = emit(q2, movrcx, 3); q2 = emit(q2, movrax, 2); q2 = emit(q2, &fn, 8);
            q2 = emit(q2, calrax, 2); q2 = emit(q2, add28, 4); q2 = emit(q2, testal, 4);
            q2 = emit_absjmp(q2, s.ray_ok);                          /* al != 0: carry on with the blow */
            emit_absjmp(q2, s.ray_fail);                              /* al == 0: vanilla "blocked" path */
            FlushInstructionCache(GetCurrentProcess(), st, 64);
            uint8_t rp[30]; memset(rp, 0x90, sizeof rp);
            emit_absjmp(rp, st);
            if (core_patch_code(CORE_MOD_STANCE, "H5 blow ray test", s.ray_site, 30, NULL, rp)) {   /* gem_melee: through the core registry */
                logf_("  melee through shields ON: blow ray test exe+0x%llX (hits exe+0x%llX, target r%d), skips hits linked to the target or tagged %s",
                      (unsigned long long)(s.ray_site - base), (unsigned long long)(s.ray_hits - base), s.ray_reg, cfg_seetag[0]);
            } else logf_("  melee through shields OFF: patch refused or failed (see the core patch table)");
        }
    }
    /* 0.1.47 blow probe: needs the ray patch (it tells the probe the ray passed) */
    if (cfg_probe && cfg_ray && !s.ray_err) {
        if (s.pk_err) logf_("  blow probe OFF: %s", s.pk_err);
        else {
            uint8_t *pt = tr + 1024, *pad = NULL;
            emit_absjmp(emit(pt, s.pk_fn, 15), s.pk_fn + 15);
            FlushInstructionCache(GetCurrentProcess(), pt, 32);
            g_pk_pickf = (pk_pick_t)pt; g_pk_tchk = (pk_tchk_t)rel32(s.pk_s[0] + 1); g_pk_geomf = (pk_geom_t)rel32(s.pk_geom + 1);
            {
                SYSTEM_INFO si; GetSystemInfo(&si);
                uintptr_t gran = si.dwAllocationGranularity, start = (uintptr_t)s.pk_fn;
                for (uintptr_t d = gran; d < 0x70000000 && !pad; d += gran)
                    for (int sg = -1; sg <= 1 && !pad; sg += 2) {
                        uintptr_t a = sg < 0 ? (start > d ? (start - d) & ~(gran - 1) : 0) : (start + d) & ~(gran - 1);
                        MEMORY_BASIC_INFORMATION mb;
                        if (!a || !VirtualQuery((void *)a, &mb, sizeof mb) || mb.State != MEM_FREE) continue;
                        pad = (uint8_t *)VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
                    }
            }
            if (!pad) logf_("  blow probe OFF: no memory within 2 GB of the exe");
            else {
                static const char *nm[4] = { "P2 blow melee-tag call", "P3 blow hand-exclude call", "P4 blow hand-tag call", "P5 blow reach call" };
                void *to[4] = { (void *)pk_s1, (void *)pk_s2, (void *)pk_s3, (void *)pk_geom };
                uint8_t *site[4] = { s.pk_s[0], s.pk_s[1], s.pk_s[2], s.pk_geom };
                int ok = 0;
                for (int i = 0; i < 4; i++) {
                    uint8_t *pp = pad + 16 * i; emit_absjmp(pp, to[i]);
                    uint8_t cp[5]; cp[0] = 0xE8; int32_t d = (int32_t)(pp - (site[i] + 5)); memcpy(cp + 1, &d, 4);
                    if (core_patch_code(CORE_MOD_STANCE, nm[i], site[i], 5, site[i], cp)) ok++;
                }
                FlushInstructionCache(GetCurrentProcess(), pad, 64);
                uint8_t ep[15]; memset(ep, 0x90, sizeof ep); emit_absjmp(ep, (void *)pk_pick);
                if (core_patch_code(CORE_MOD_STANCE, "P1 blow picker entry", s.pk_fn, 15, s.pk_fn, ep)) ok++;
                logf_("  blow probe ON (%d/5 patches): picker exe+0x%llX, tag test calls exe+0x%llX / +0x%llX / +0x%llX, reach call exe+0x%llX; "
                      "\"blow pick:\" lines (30 per shielded / other x blow / no blow) and an \"hb probe:\" line",
                      ok, (unsigned long long)(s.pk_fn - base), (unsigned long long)(s.pk_s[0] - base), (unsigned long long)(s.pk_s[1] - base),
                      (unsigned long long)(s.pk_s[2] - base), (unsigned long long)(s.pk_geom - base));
            }
        }
    }
    /* instant buttons on several units: point every vtable slot of ExecuteInstant at ms_exinst */
    if (cfg_multi) {
        if (s.inst_err) logf_("  multi-unit instant buttons OFF: %s", s.inst_err);
        else {
            g_exinst = (exinst_t)s.exinst; g_expand = (expand_t)s.expand;
            g_pickctor = (pickctor_t)s.pickctor; g_ordstamp = (volatile uint32_t *)s.ordstamp;
            g_takeitem = (takeitem_t)s.takeitem; g_off_item = s.off_item;
            g_off_apply = s.off_apply; g_off_getactor = s.off_getactor; g_off_canapply = s.off_canapply;
            int ok = 0;
            for (int i = 0; i < s.nexslots; i++) if (core_patch_ptr(CORE_MOD_STANCE, "H3 ExecuteInstant slot", (void **)s.exslots[i], NULL, (void *)ms_exinst, NULL)) ok++;   /* gem_melee: core registry */
            logf_("  multi-unit instant buttons ON ({apply_to_all} actions): ExecuteInstant exe+0x%llX in %d/%d vtables, "
                  "apply_to_all +0x%X, GetActor +0x%X (exe+0x%llX), CanApply +0x%X, expand exe+0x%llX",
                  (unsigned long long)(s.exinst - base), ok, s.nexslots, s.off_apply, s.off_getactor,
                  (unsigned long long)(s.getactor - base), s.off_canapply, (unsigned long long)(s.expand - base));
        }
    }
    /* 0.7 auto-draw / vehicles */
    if (s.inst_err || !s.takeitem) { if (cfg_ad_on) logf_("  auto-draw: no take-item order (%s), the hold still refuses guns", s.inst_err ? s.inst_err : "factory not found"); }
    else { g_takeitem = (takeitem_t)s.takeitem; g_ordstamp = (volatile uint32_t *)s.ordstamp; }
    if (s.tc_err) { if (cfg_ad_on) logf_("  auto-draw: item tags cannot be built (%s), the hold still refuses guns", s.tc_err); }
    else { g_tcctor = (tcctor_t)s.tcctor; g_tcfromstr = (tcfromstr_t)s.tcfromstr; }
    if (cfg_ad_on) logf_("  auto-draw ON: Distance=%.0f HoldMs=%u PlayerUnits=%d Item=%s | TagContainer ctor exe+0x%llX FromString exe+0x%llX",
                         cfg_ad_dist, cfg_ad_hold, cfg_ad_player, cfg_ad_item,
                         (unsigned long long)(s.tcctor ? s.tcctor - base : 0), (unsigned long long)(s.tcfromstr ? s.tcfromstr - base : 0));
    if (cfg_ad_on) logf_("  fight range (0.7.16): Probe=%d ProbeMs=%u ProbeCooldownMs=%u NoMeleeMs=%u | FightOrder=%d FightCooldownMs=%u (eFight vt %s)",
                         cfg_probe_on, cfg_probe_ms, cfg_probe_cd, cfg_nomelee_ms, cfg_fight_on, cfg_fight_cd, s.vt_fight ? "found" : "NOT found: no 'already fighting' test");
    g_vt_attack = s.vt_attack; g_vt_attackb = s.vt_attackb; g_vt_fight = s.vt_fight;
    if (cfg_veh_on && !s.vt_attack && !s.vt_fight) logf_("  vehicles: order vtables not found, player attack orders on vehicles are not recognised");
    if (cfg_veh_on) logf_("  vehicles ON: stance units melee vehicles with %s ammo, infantry first (InfantryMs=%u within InfantryRange=%.0f, crews excluded), close order %s from CloseDistance=%.0f, "
                          "hull contact: a unit tagged %s (script: touching a ram volume) or stalled within AdjacentMax=%.0f of the vehicle centre has its melee range measured from where it stands for AdjacentMs=%u",
                          cfg_vtags[0], cfg_inf_ms, cfg_inf_range, cfg_veh_attack ? "attack" : "eFight", cfg_close_veh, n_contacttag ? cfg_contacttag[0] : "-", cfg_adj_extra, cfg_adj_ms);
    if (cfg_fm_on && cfg_fm_prop[0]) logf_("  fauna as infantry ON (0.1.32): an enemy vehicle-class unit with the def prop %s is meleed like infantry (auto-draw within Distance+%.0f, probe, order picks, charge; attack order, no eFight)", cfg_fm_prop, cfg_fm_extra);
    install_close(&s, base);                                  /* 0.1.50 */
    /* 0.7.1 reload cancel */
    if (cfg_rc_on) {
        if (s.rc_err) logf_("  reload cancel OFF: %s", s.rc_err);
        else {
            g_invbusy = (invbusy_t)s.invbusy; g_invcancel = (invcancel_t)s.invcancel; g_curweap = (curweap_t)s.curweap;
            char kl[800] = "";
            for (int i = 0; i < n_keep; i++) { strcat(kl, cfg_keep[i]); if (i + 1 < n_keep) strcat(kl, ","); }
            logf_("  reload cancel ON: a melee draw drops the unit's running inventory op (its reload) unless the held weapon carries one of KeepTags=%s | "
                  "busy exe+0x%llX, cancel exe+0x%llX, GetCurrentWeapon exe+0x%llX", kl,
                  (unsigned long long)(s.invbusy - base), (unsigned long long)(s.invcancel - base), (unsigned long long)(s.curweap - base));
        }
    }
    /* 0.7.11 direct control */
    if (cfg_manual_skip) {
        if (s.manual_err && s.mgr_err) logf_("  direct control: %s, %s - stance / charge / auto-draw also run for units under direct control", s.manual_err, s.mgr_err);
        else {
            g_ismanual = (ismanual_t)s.ismanual;
            g_mgr = s.mgr;
            char a[64], b[64];
            if (s.ismanual) snprintf(a, sizeof a, "IsManualControlled exe+0x%llX", (unsigned long long)(s.ismanual - base)); else snprintf(a, sizeof a, "%s", s.manual_err);
            if (s.mgr) snprintf(b, sizeof b, "manager exe+0x%llX (actor +0x3B0)", (unsigned long long)((uint8_t *)s.mgr - base)); else snprintf(b, sizeof b, "%s", s.mgr_err);
            logf_("  direct control: a unit under manual control is left alone (no stance ammo filter, charge, auto-draw or reload cancel) | %s | %s", a, b);
        }
    }
    /* blow reach: overwrite the engine's near/medium/far table */
    if (cfg_down_on) logf_("  downed targets ignored: no weapon is chosen against units tagged %s", cfg_downtag[0]);
    if (cfg_blow_on) {
        if (!s.blowtab) logf_("  blow reach OFF: table not found (unknown exe build, or already changed)");
        else {
            static const float vanilla[3] = { 17.0f, 29.0f, 35.0f };   /* gem_melee: core registry, expected = the vanilla table */
            if (core_patch_data(CORE_MOD_STANCE, "H4 blow reach table", s.blowtab, 12, vanilla, cfg_blow)) {
                logf_("  blow reach ON: near/medium/far 17/29/35 -> %.1f/%.1f/%.1f units (table exe+0x%llX, GetBlowDistance exe+0x%llX)",
                      cfg_blow[0], cfg_blow[1], cfg_blow[2], (unsigned long long)((uint8_t *)s.blowtab - base),
                      (unsigned long long)(s.blowfn - base));
            } else logf_("  blow reach OFF: patch refused or failed (see the core patch table)");
        }
    }
}

/* gem_melee: DllMain is the core's (src/core/core_dllmain.c); the ini path and the log come from the core */
int stance_attach(void)
{
    load_ini(core_ini_path());
    install();
    return g_installed;
}
#else
/* ---------------------------------------------------------------- offline test */
static void fake_str(uint8_t *p, const char *s)
{
    size_t n = strlen(s);
    memset(p, 0, 0x20);
    if (n <= 15) { memcpy(p, s, n); *(uint64_t *)(p + 0x18) = 15; }
    else { char *h = _strdup(s); *(char **)p = h; *(uint64_t *)(p + 0x18) = n; }
    *(uint64_t *)(p + 0x10) = n;
}
/* 0.7.42 review: "ms_test --amtag" (run by the first pass in a child process) repeats every case with AutoMeleeTag set and this tag
 * added to every fake unit's entity tags (the 4th slot of fake_t.tags): units that may melee must give the 0.7.41 results */
static int g_t_amtag;
#define T_AMTAG "mm_test"
static void fake_vec(uint8_t *at, uint8_t *store, const char *a, const char *b, const char *c)
{
    const char *t[3] = { a, b, c }; int n = 0;
    for (int i = 0; i < 3; i++) if (t[i]) fake_str(store + 0x60 * n++ + 0x40, t[i]);
    if (g_t_amtag && at + 0x1400 - cfg_enttags == store) fake_str(store + 0x60 * n++ + 0x40, T_AMTAG);   /* X.obj + cfg_enttags, X.tags */
    *(uint8_t **)at = store; *(uint8_t **)(at + 8) = store + 0x60 * n;
}
typedef struct { uint8_t obj[0x1400]; uint8_t tags[0x60 * 4]; uint8_t names[0x60 * 4]; } fake_t;

static void *g_seen_ready;
static __attribute__((ms_abi)) void *fake_orig(uint8_t *ctx) { g_seen_ready = (void *)(uintptr_t)ctx[0x18]; return (void *)0x1234; }
/* fake engine for the charge path */
static uint32_t f_clock = 1000, f_stamp = 77;
static int f_orders; static void *f_last_unit, *f_last_tgt;
static __attribute__((ms_abi)) void f_nop(void *p) { (void)p; }
static __attribute__((ms_abi)) void f_setent(void *ref, void *ent, void *tag) { (void)tag; *(uint32_t *)((uint8_t *)ref + 8) = 1; *(void **)((uint8_t *)ref + 0x18) = ent; }
static __attribute__((ms_abi)) void *f_mkatk(void *ref, uint8_t flag) { (void)flag; f_last_tgt = *(void **)((uint8_t *)ref + 0x18); return (void *)0x99; }
static uint32_t f_fl[8]; static int f_nfl;                                       /* 0.1.6: the AddOrder flags of the last orders */
static __attribute__((ms_abi)) void *f_add(void *a, void *o, void *pr) { uint32_t fl = ((uint32_t *)pr)[0]; f_orders++; f_last_unit = a; if (f_nfl < 8) f_fl[f_nfl++] = fl; return (fl == 1 || fl == 5) && ((uint32_t *)pr)[1] == 77 ? o : NULL; }
static __attribute__((ms_abi)) float f_range(void *s) { (void)s; return 3.5f; }
/* 0.1.50: the engine around the close switch: the distance getter, the helper (asks for its order through the patched call), eFight, take item */
static float f_cs_r; static int f_cs_n, f_cs_ret = 1, f_fights; static void *f_cs_o;
static float f_cs_range(void *b, void *n, float d) { (void)b; (void)n; (void)d; return f_cs_r; }
static void *f_cs_fight(void *t) { (void)t; f_fights++; return (void *)0x88; }
static uint8_t f_cs_helper(uint8_t *st, uint8_t *t) { (void)st; f_cs_n++; if (f_cs_ret) f_cs_o = cs_order(t); return (uint8_t)f_cs_ret; }
static __attribute__((ms_abi)) void *f_cs_take(void *t) { (void)t; return (void *)0x77; }
/* fake inventory for the reload cancel */
static int f_busy_v, f_cancels; static void *f_weap;
static __attribute__((ms_abi)) int   f_busy(const void *h) { (void)h; return f_busy_v; }
static __attribute__((ms_abi)) void  f_cancel(void *u, void *h) { (void)u; (void)h; f_cancels++; }
static __attribute__((ms_abi)) void *f_curweap(void *holder) { (void)holder; return f_weap; }
static int f_manual_v; static __attribute__((ms_abi)) unsigned char f_manual(const void *a) { (void)a; return (unsigned char)f_manual_v; }   /* 0.7.11 */
static __attribute__((ms_abi)) void *f_take(void *t) { (void)t; return (void *)0x98; }   /* 0.7.42: take-item order factory */
static uint8_t f_mvord[0x40]; static float f_mv_xy[2]; static int f_moves;                /* gem_melee S24: move order factory that keeps the goal */
static __attribute__((ms_abi)) void *f_mkmove(const float *xy, int flag) { (void)flag; f_mv_xy[0] = xy[0]; f_mv_xy[1] = xy[1]; f_moves++; return f_mvord; }
static uint8_t f_mcord[0x48]; static int f_mcp[3], f_nmc; static __attribute__((ms_abi)) void *f_mvch(int pose, int mode, uint8_t wait) { f_mcp[0] = pose; f_mcp[1] = mode; f_mcp[2] = wait; f_nmc++; return f_mcord; }   /* 0.1.6: the movement change in front of a run order */
static int f_cm_ret = 1, f_cms, f_merges, f_rels, f_dels; static void *f_merge_other;      /* gem_melee S25: fake eMoveTask methods (slots 13, 14, 4, 0) */
static __attribute__((ms_abi)) unsigned char f_canmerge(void *s, void *o) { (void)s; (void)o; f_cms++; return (unsigned char)f_cm_ret; }
static __attribute__((ms_abi)) void f_merge(void *s, void *o) { (void)s; f_merge_other = o; f_merges++; }
static __attribute__((ms_abi)) void f_rel(void *s) { (void)s; f_rels++; }
static __attribute__((ms_abi)) void *f_del(void *s, unsigned fl) { (void)fl; f_dels++; return s; }
static uint8_t *t42_ctx(uint8_t *cx, fake_t *a, fake_t *u, uint8_t *ti)                 /* 0.7.42: weapon pick context */
{
    memset(cx, 0, 0x20); *(void **)cx = a->obj; *(void **)(cx + 8) = u->obj; *(void **)(cx + 0x10) = ti;
    return cx;
}

static float t_hb_x, t_hb_y;                                       /* 0.1.49: fake core_hull_near: a box hull along the axes */
static float t_hull_box(const float *from, const uint8_t *unit, const uint8_t *t, float *pt)
{
    (void)unit; float x = from[0] - *(const float *)(t + 0x74), y = from[1] - *(const float *)(t + 0x78);
    float nx = x > t_hb_x ? t_hb_x : x < -t_hb_x ? -t_hb_x : x, ny = y > t_hb_y ? t_hb_y : y < -t_hb_y ? -t_hb_y : y;
    pt[0] = *(const float *)(t + 0x74) + nx; pt[1] = *(const float *)(t + 0x78) + ny; pt[2] = from[2];
    return sqrtf((x - nx) * (x - nx) + (y - ny) * (y - ny));
}
static float t_hull_d;                                             /* gem_melee 0.1.10: fake core_hull_point for the veh_shift test */
static uint8_t t_rel_ally34(void *a, void *b) { uint8_t x = ((uint8_t *)a)[0xDA8], y = ((uint8_t *)b)[0xDA8]; return !((x == 3 && y == 4) || (x == 4 && y == 3)); }   /* gem_melee 0.1.30: owners 3 + 4 allied */
static float t_hull(const uint8_t *f, const uint8_t *t, float *pt) { (void)f; (void)t; pt[0] = t_hull_d; pt[1] = 0.0f; pt[2] = 0.0f; return t_hull_d; }
/* gem_melee 0.1.31: fake GEM Teleport exports, a fake def prop reader and the queue lookup for the [Jump] cases */
static int t_can_ret = 1, t_jump_ret = 1, t_cans, t_jumps; static void *t_jump_ent; static float t_jump_xyz[3];
static int t_tp_can(void *e, const float *xyz) { (void)e; (void)xyz; t_cans++; return t_can_ret; }
static int t_tp_jump(void *e, const float *xyz) { t_jumps++; t_jump_ent = e; memcpy(t_jump_xyz, xyz, sizeof t_jump_xyz); return t_jump_ret; }
static const uint8_t *t_prop_ent;
static float t_wide105(const uint8_t *t) { (void)t; return 105.0f; }
static int t_def_prop(const uint8_t *e, const char *p) { return e == t_prop_ent && !strcmp(p, "superheavy"); }
static jpend_t *t_jq(const void *u) { for (int i = 0; i < NJPEND; i++) if (g_jpend[i].used && g_jpend[i].unit == u) return &g_jpend[i]; return NULL; }
static int t_pq(const void *u, const void *t) { for (int i = 0; i < NPEND; i++) if (g_pend[i].used && g_pend[i].unit == u && g_pend[i].tgt == t) return 1; return 0; }
int main(int argc, char **argv)
{
    int bad = 0;
    if (argc > 1 && !strcmp(argv[1], "--amtag")) {                              /* 0.7.42 review: second pass, no exe finders */
        g_t_amtag = 1; argc = 1;
        printf("--- second pass: AutoMeleeTag=\"melee_infantry, MM_Test\", every fake unit tagged " T_AMTAG " (0.7.42): 0.7.41 results expected ---\n");
    }
    for (int i = 1; i < argc; i++) {
        HMODULE m = LoadLibraryExA(argv[i], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[i], GetLastError()); bad = 1; continue; }
        uint8_t *base = (uint8_t *)m;
        sites_t s;
        const char *err = find_all(base, &s);
        if (err) { printf("%s: FAIL %s\n", argv[i], err); bad = 1; continue; }
        printf("%s\n  ammo match exe+0x%llX, ammo {tag} +0x%X, linked-flag sites %d\n", argv[i],
               (unsigned long long)(s.fn - base), s.ammotags, s.linksites);
        if (s.ammotags != 0xEC8 || s.linksites < 20) { printf("  FAIL unexpected offsets\n"); bad = 1; }
        if (s.ray_err) { printf("  FAIL shield melee: %s\n", s.ray_err); bad = 1; }
        else printf("  shield melee: ray test exe+0x%llX hits exe+0x%llX ok exe+0x%llX fail exe+0x%llX target r%d\n",
                    (unsigned long long)(s.ray_site - base), (unsigned long long)(s.ray_hits - base),
                    (unsigned long long)(s.ray_ok - base), (unsigned long long)(s.ray_fail - base), s.ray_reg);
        if (s.pk_err) { printf("  FAIL blow probe: %s\n", s.pk_err); bad = 1; }
        else printf("  blow probe: picker exe+0x%llX tag calls exe+0x%llX +0x%llX +0x%llX (-> exe+0x%llX) reach call exe+0x%llX (-> exe+0x%llX)\n",
                    (unsigned long long)(s.pk_fn - base), (unsigned long long)(s.pk_s[0] - base), (unsigned long long)(s.pk_s[1] - base),
                    (unsigned long long)(s.pk_s[2] - base), (unsigned long long)(rel32(s.pk_s[0] + 1) - base),
                    (unsigned long long)(s.pk_geom - base), (unsigned long long)(rel32(s.pk_geom + 1) - base));
        if (!s.takeitem) { printf("  FAIL take-item order factory not found\n"); bad = 1; }
        else printf("  draw: TakeItem order exe+0x%llX, action {item} +0x%X\n", (unsigned long long)(s.takeitem - base), s.off_item);
        if (s.tc_err) { printf("  FAIL auto-draw tags: %s\n", s.tc_err); bad = 1; }
        else printf("  auto-draw: TagContainer ctor exe+0x%llX FromString exe+0x%llX\n", (unsigned long long)(s.tcctor - base), (unsigned long long)(s.tcfromstr - base));
        printf("  orders: eAttack vt exe+0x%llX eAttackBasic vt exe+0x%llX eFight vt exe+0x%llX\n", (unsigned long long)(s.vt_attack ? (uint8_t *)s.vt_attack - base : 0), (unsigned long long)(s.vt_attackb ? (uint8_t *)s.vt_attackb - base : 0), (unsigned long long)(s.vt_fight ? (uint8_t *)s.vt_fight - base : 0));
        if (!s.vt_attack || !s.vt_attackb || !s.vt_fight) { printf("  FAIL order vtables\n"); bad = 1; }
        if (s.inst_err) { printf("  FAIL multi-select: %s\n", s.inst_err); bad = 1; }
        else printf("  multi-select: ExecuteInstant exe+0x%llX in %d vtables, apply_to_all +0x%X, GetActor exe+0x%llX (+0x%X), CanApply +0x%X, expand exe+0x%llX\n",
                    (unsigned long long)(s.exinst - base), s.nexslots, s.off_apply, (unsigned long long)(s.getactor - base),
                    s.off_getactor, s.off_canapply, (unsigned long long)(s.expand - base));
        if (!s.blowtab) { printf("  FAIL blow reach table not found\n"); bad = 1; }
        else printf("  blow reach: table exe+0x%llX = %.0f/%.0f/%.0f, GetBlowDistance exe+0x%llX\n",
                    (unsigned long long)((uint8_t *)s.blowtab - base), s.blowtab[0], s.blowtab[1], s.blowtab[2],
                    (unsigned long long)(s.blowfn - base));
        if (!s.mkmove) { printf("  FAIL move order (MakeMove) not found\n"); bad = 1; }
        else printf("  move: MakeMove exe+0x%llX\n", (unsigned long long)(s.mkmove - base));
        if (!s.fight) { printf("  FAIL eFight (attack_melee order) factory not found\n"); bad = 1; }
        else printf("  melee: eFight exe+0x%llX\n", (unsigned long long)(s.fight - base));
        if (!s.mvchange) { printf("  FAIL eMovementChange factory not found\n"); bad = 1; }
        else printf("  mode: eMovementChange exe+0x%llX\n", (unsigned long long)(s.mvchange - base));
        if (!s.pose_off) { printf("  FAIL posture field not found\n"); bad = 1; }
        else printf("  posture: human+0x%X -> +0x%X\n", s.pose_off, s.pose_fld);
        if (!s.uimove) { printf("  FAIL UI click-move factory not found\n"); bad = 1; }
        else printf("  click move: exe+0x%llX\n", (unsigned long long)(s.uimove - base));
        if (s.cs_err) { printf("  FAIL close switch: %s\n", s.cs_err); bad = 1; }
        else printf("  close switch: call exe+0x%llX -> helper exe+0x%llX, eFight call exe+0x%llX, distance read exe+0x%llX -> exe+0x%llX, state +0x%X\n",
                    (unsigned long long)(s.cs_call - base), (unsigned long long)(s.cs_fn - base), (unsigned long long)(s.cs_inner - base),
                    (unsigned long long)(s.cs_rcall - base), (unsigned long long)(s.cs_rfn - base), s.cs_off);
        if (s.rc_err) { printf("  FAIL reload cancel: %s\n", s.rc_err); bad = 1; }
        else printf("  reload cancel: InventoryBusy exe+0x%llX CancelInventoryOps exe+0x%llX GetCurrentWeapon exe+0x%llX\n",
                    (unsigned long long)(s.invbusy - base), (unsigned long long)(s.invcancel - base), (unsigned long long)(s.curweap - base));
        if (s.manual_err) { printf("  FAIL direct control: %s\n", s.manual_err); bad = 1; }
        else printf("  direct control: IsManualControlled exe+0x%llX\n", (unsigned long long)(s.ismanual - base));
        if (s.mgr_err) { if (strstr(argv[i], "server")) printf("  manual-control manager: %s (server exe: expected)\n", s.mgr_err); else { printf("  FAIL manual-control manager: %s\n", s.mgr_err); bad = 1; } }
        else printf("  manual-control manager: exe+0x%llX\n", (unsigned long long)((uint8_t *)s.mgr - base));
        if (s.charge_err) { printf("  FAIL charge: %s\n", s.charge_err); bad = 1; continue; }
#define R(x) (unsigned long long)((x) - base)
        printf("  charge: scan exe+0x%llX..0x%llX range exe+0x%llX MakeAttack exe+0x%llX AddOrder exe+0x%llX\n"
               "          MakeRef exe+0x%llX SetEntity exe+0x%llX RefInit exe+0x%llX TagCtor exe+0x%llX refvt exe+0x%llX\n"
               "          RefDtor exe+0x%llX TagDtor exe+0x%llX stamp exe+0x%llX clock exe+0x%llX\n",
               R(s.scan_lo), R(s.scan_hi), R(s.range), R(s.mkatk), R(s.addorder), R(s.mkref), R(s.setent), R(s.refinit),
               R(s.tagctor), R(s.refvt), R(s.refdtor), R(s.tagdtor), R(s.ordstamp), R(s.clock));
        if (s.reflist) printf("  refs: entity ref list at +0x%X\n", s.reflist);
        else { printf("  FAIL refs: entity ref list offset not found in RefDtor\n"); bad = 1; }
    }
    /* 0.7.42: the 0.7.41 cases run with AutoMeleeTag empty (their fakes are untagged units; the rule has its own block), and again in
     * the --amtag pass with the rule on and every fake unit carrying the list's 2nd tag (lowercased by split_list) */
    cfg_log = 0; if (g_t_amtag) strcpy(cfg_amtag, "melee_infantry, MM_Test"); else cfg_amtag[0] = 0;
    init_tag(); g_orig = (match_t)fake_orig;
    static fake_t man, sm_inst, crew, tank, sword, bolter, nade, hvy, enemy;
    memset(&man, 0, sizeof man); man.obj[0x30] = 6;
    fake_vec(man.obj + cfg_enttags, man.tags, "faction_sm", "Melee_Stance", NULL);
    memset(&sm_inst, 0, sizeof sm_inst); sm_inst.obj[0x30] = 6;
    fake_vec(sm_inst.obj + cfg_enttags, sm_inst.tags, "faction_sm", "has_melee_weapon", NULL);
    memset(&crew, 0, sizeof crew); crew.obj[0x30] = 6;
    fake_vec(crew.obj + cfg_enttags, crew.tags, "melee_stance", NULL, NULL);
    *(uint32_t *)(crew.obj + 0x1C0) = 1u << 28;
    memset(&tank, 0, sizeof tank); tank.obj[0x30] = 2;
    fake_vec(tank.obj + cfg_enttags, tank.tags, "melee_stance", NULL, NULL);
    memset(&sword, 0, sizeof sword);
    fake_vec(sword.obj + cfg_ammotags + TAGS_VEC, sword.tags, "melee_light", "pierce", NULL);
    memset(&hvy, 0, sizeof hvy);
    fake_vec(hvy.obj + cfg_ammotags + TAGS_VEC, hvy.tags, "pierce", "melee_heavy", NULL);
    memset(&bolter, 0, sizeof bolter);
    fake_vec(bolter.obj + cfg_ammotags + TAGS_VEC, bolter.tags, "bolt", "small_arms", "pierce");
    memset(&nade, 0, sizeof nade);
    fake_vec(nade.obj + cfg_ammotags + TAGS_VEC, nade.tags, "grenade", "fg", NULL);
    memset(&enemy, 0, sizeof enemy); enemy.obj[0x30] = 6; enemy.obj[0xDA8] = 1;
    struct { fake_t *u, *a; int want; const char *what; } c[] = {
        { &man, &sword, MELEE, "stance + chainsword ammo" },
        { &man, &hvy, MELEE, "stance + heavy melee ammo" },
        { &man, &bolter, REJECT, "stance + bolter ammo" },
        { &man, &nade, REJECT, "stance + grenade" },
        { &sm_inst, &bolter, PASS, "no stance + bolter" },
        { &sm_inst, &sword, PASS, "no stance + chainsword" },
        { &crew, &bolter, PASS, "stance but linked (crew)" },
        { &tank, &bolter, PASS, "non-human tagged" },
    };
    int fails = 0;
    cfg_charge = 0;
    cfg_probe_on = 0; cfg_fight_on = 0;                       /* 0.7.16 rules: own block at the end; the older cases test the old paths */
    cfg_known_ms = 0; cfg_poll_on = 0;                        /* 0.7.18: same (the old cases expect the 20 s melee memory) */
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        uint8_t ctx[0x20] = { 0 };
        *(void **)ctx = c[i].a->obj; *(void **)(ctx + 8) = c[i].u->obj;
        int got = ms_decide(ctx);
        if (got != c[i].want) { printf("  FAIL %s: got %d\n", c[i].what, got); fails++; }
    }
    {
        uint8_t ctx[0x20] = { 0 };
        *(void **)ctx = bolter.obj; *(void **)(ctx + 8) = man.obj;
        if (ms_hook(ctx) != NULL) { printf("  FAIL hook reject\n"); fails++; }
        *(void **)ctx = sword.obj; g_seen_ready = (void *)7;
        if (ms_hook(ctx) != (void *)0x1234 || g_seen_ready != (void *)1 || ctx[0x18] != 0) { printf("  FAIL hook melee/ready\n"); fails++; }
        *(void **)(ctx + 8) = sm_inst.obj; *(void **)ctx = bolter.obj; g_seen_ready = (void *)7;
        if (ms_hook(ctx) != (void *)0x1234 || g_seen_ready != (void *)0) { printf("  FAIL hook pass\n"); fails++; }
    }
    /* charge path on a fake engine (charge_note / charge_flush directly; the return-address gate is the finder's job) */
    {
        cfg_charge = 1; cfg_ghost = 0;
        g_tagctor = g_tagdtor = g_refinit = g_refdtor = (vfn1_t)f_nop; g_setent = (setent_t)f_setent;
        g_mkatk = (mkatk_t)f_mkatk; g_addorder = (addord_t)f_add; g_range = (range_t)f_range;
        g_clock = &f_clock; g_ordstamp = &f_stamp; g_refvt = (void *)0x55;
        uint8_t ti[0x40] = { 0 };
        *(void **)(ti + 0x18) = enemy.obj;
        *(float *)(ti + 0x28) = 100.0f;                      /* enemy 100 units away on X */
        uint8_t ctx[0x20] = { 0 };
        *(void **)ctx = sword.obj; *(void **)(ctx + 8) = sm_inst.obj; *(void **)(ctx + 0x10) = ti;
        charge_note(ctx, 0, 0);                              /* not in hand -> nothing */
        int q0 = (int)st_charge_q;
        charge_note(ctx, 1, 0);                              /* in hand, has_melee_weapon -> queued */
        int q1 = (int)st_charge_q;
        charge_flush(NULL);                                  /* same tick -> nothing yet */
        int o0 = f_orders;
        f_clock += 50;
        charge_flush(sm_inst.obj);                           /* the unit itself is scanning -> wait */
        int o1 = f_orders;
        charge_flush(man.obj);                               /* another unit's scan, later tick -> order */
        int o2 = f_orders;
        charge_note(ctx, 1, 0);                              /* same target inside the cooldown -> nothing */
        int q2 = (int)st_charge_q;
        *(float *)(ti + 0x28) = 3.0f;                        /* in reach */
        f_clock += 10000;
        charge_note(ctx, 1, 0);
        int q3 = (int)st_charge_q;
        *(void **)ctx = bolter.obj; *(float *)(ti + 0x28) = 100.0f;
        charge_note(ctx, 1, 0);                              /* ranged ammo -> nothing */
        int q4 = (int)st_charge_q;
        *(void **)ctx = sword.obj; *(void **)(ctx + 8) = man.obj;
        charge_note(ctx, 0, 1);                              /* stance unit, sword on the belt -> queued */
        int q5 = (int)st_charge_q;
        /* always tag counts as stance; beyond MaxDistance and inside MinDistance nothing */
        static fake_t brute; memset(&brute, 0, sizeof brute); brute.obj[0x30] = 6;
        fake_vec(brute.obj + cfg_enttags, brute.tags, "faction_tg", "melee_always", NULL);
        uint8_t c2[0x20] = { 0 };
        *(void **)c2 = sword.obj; *(void **)(c2 + 8) = brute.obj;
        ms_decide(c2);                                       /* his chainsword shows up in a scan */
        *(void **)c2 = bolter.obj;
        int al = ms_decide(c2) == REJECT;
        *(void **)c2 = sword.obj; *(void **)(c2 + 0x10) = ti;
        *(float *)(ti + 0x28) = 2500.0f; charge_note(c2, 0, 1);
        int q6 = (int)st_charge_q;
        *(float *)(ti + 0x28) = 40.0f; charge_note(c2, 0, 1);
        int q7 = (int)st_charge_q;
        *(float *)(ti + 0x28) = 1900.0f; charge_note(c2, 0, 1);
        int q8 = (int)st_charge_q;
        /* with a clock: a stance unit never seen with melee ammo keeps its guns */
        static fake_t lasgunner; memset(&lasgunner, 0, sizeof lasgunner); lasgunner.obj[0x30] = 6;
        fake_vec(lasgunner.obj + cfg_enttags, lasgunner.tags, "melee_stance", NULL, NULL);
        uint8_t c3[0x20] = { 0 };
        *(void **)c3 = bolter.obj; *(void **)(c3 + 8) = lasgunner.obj;
        int lg = ms_decide(c3) == PASS;
        *(void **)c3 = sword.obj; ms_decide(c3);             /* now he shows a melee weapon */
        *(void **)c3 = bolter.obj;
        int lg2 = ms_decide(c3) == REJECT;
        f_clock += SEEN_MS + 1;                              /* melee weapon gone for 20 s */
        int lg3 = ms_decide(c3) == PASS;
        int ok = q0 == 0 && q1 == 1 && o0 == 0 && o1 == 0 && o2 == 1 && f_last_unit == sm_inst.obj && f_last_tgt == enemy.obj
                 && q2 == 1 && q3 == 1 && q4 == 1 && q5 == 2 && al && q6 == 2 && q7 == 2 && q8 == 3 && lg && lg2 && lg3;
        if (!(lg && lg2 && lg3)) printf("  FAIL carried-melee gate %d %d %d\n", lg, lg2, lg3);
        /* 0.7.13 refresh threshold: 40 or 40 %% of the distance */
        int rf = !goal_moved(500.0f, 100.0f, 0.0f) && goal_moved(500.0f, 250.0f, 0.0f) && goal_moved(80.0f, 45.0f, 0.0f) && !goal_moved(80.0f, 30.0f, 0.0f);
        rf = rf && !goal_moved(1000.0f, 150.0f, 0.0f) && goal_moved(1000.0f, 250.0f, 0.0f);   /* gem_melee S23: never more than MoveRefreshMaxUnits 200 */
        { float m0 = cfg_refresh_max; cfg_refresh_max = 0.0f; rf = rf && !goal_moved(1000.0f, 250.0f, 0.0f); cfg_refresh_max = m0; }   /* 0 = the 0.7.42 rule */
        cfg_refresh_frac = 0.0f; rf = rf && goal_moved(500.0f, 100.0f, 0.0f); cfg_refresh_frac = 0.4f;
        printf("refresh threshold: %s\n", rf ? "OK" : "FAIL"); if (!rf) fails++;
        {   /* gem_melee S24: enemy velocity from position samples, the lead point, the led run order, its re-aim and the stall hold.
             * Prints only on a failure, so a passing run's output stays the 0.7.42 baseline; every table it touches is put back. */
            static fake_t lc, le, la; static pend_t sv_pend[NPEND]; static last_t sv_last[NLAST]; static mine_t sv_mine[NMINE];
            memset(&lc, 0, sizeof lc); memset(&le, 0, sizeof le); memset(&la, 0, sizeof la);
            lc.obj[0x30] = 6; fake_vec(lc.obj + cfg_enttags, lc.tags, "melee_stance", "has_melee_weapon", NULL);
            le.obj[0x30] = 6; le.obj[0xDA8] = 1; *(uint32_t *)(le.obj + 0xC0) = 0x4242;
            la.obj[0x30] = 6; la.obj[0xDA8] = 1; *(uint32_t *)(la.obj + 0xC0) = 0x4343;
            float *ex = (float *)(le.obj + 0x74), *ey = (float *)(le.obj + 0x78), *ax = (float *)(la.obj + 0x74), *ux = (float *)(lc.obj + 0x74), xy[2], spd = 0.0f, l1;
            uint32_t fc0 = f_clock, kept = 0, t = f_clock + 1000, q0s = st_charge_q, go0 = st_charge_go, dr0 = st_charge_drop; unsigned lf = 0; int fo0 = f_orders, mi0 = g_mine_i;
            void *lu0 = f_last_unit, *lt0 = f_last_tgt; mkmove_t mk0 = g_mkmove; uimove_t ui0 = g_uimove; mvchange_t mc0 = g_mvchange;
            memcpy(sv_pend, g_pend, sizeof g_pend); memcpy(sv_last, g_last, sizeof g_last); memcpy(sv_mine, g_mine, sizeof g_mine);
            memset(g_pend, 0, sizeof g_pend); memset(g_vel, 0, sizeof g_vel); g_vel_clock = 0;
            *ex = 1000.0f; *ey = 0.0f; *ax = 1000.0f; vel_note(le.obj, t); vel_note(la.obj, t);
            t += 250; *ey += 25.0f; *ax -= 25.0f; vel_note(le.obj, t); vel_note(la.obj, t);          /* one moving sample: no lead yet */
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) != 0.0f || xy[0] != 1000.0f || xy[1] != 25.0f) lf |= 1;
            t += 250; *ey += 25.0f; *ax -= 25.0f; vel_note(le.obj, t); vel_note(la.obj, t);          /* two: 500 ms on the heading -> 0.25 s -> 25 units */
            l1 = lead_point(lc.obj, le.obj, t, xy, &spd, &kept);
            if (l1 < 24.0f || l1 > 26.0f || kept != 500 || spd < 99.0f || spd > 101.0f || xy[0] != 1000.0f || xy[1] < 74.0f || xy[1] > 76.0f) lf |= 2;
            vel_note(le.obj, t + 100);                                                              /* inside VEL_MS: not a sample, the heading is 100 ms older */
            l1 = lead_point(lc.obj, le.obj, t + 100, xy, NULL, &kept); if (l1 < 29.0f || l1 > 31.0f || kept != 600) lf |= 2;
            for (int i = 0; i < 14; i++) { t += 250; *ey += 25.0f; *ax -= 25.0f; vel_note(le.obj, t); vel_note(la.obj, t); }
            l1 = lead_point(lc.obj, le.obj, t, xy, NULL, NULL);                                      /* 4 s on it: LeadKeep 0.5 -> 2 s (LeadSeconds 3) -> 200 units */
            if (l1 < 199.0f || l1 > 201.0f || xy[1] < 599.0f || xy[1] > 601.0f) lf |= 4;
            lead_ahead(le.obj, t, 1.5f, xy); if (xy[0] != 1000.0f || xy[1] < 549.0f || xy[1] > 551.0f) lf |= 4;      /* on its course for 1.5 s */
            lead_ahead(le.obj, t, -0.5f, xy); if (xy[0] != 1000.0f || xy[1] != *ey) lf |= 4;                         /* lead time used up: where it is */
            {   float k0 = cfg_lead_keep, f0 = cfg_lead_frac; int on0 = cfg_lead; vel_t *ve = vel_find(la.obj);
                cfg_lead_keep = 0.0f; l1 = lead_point(lc.obj, le.obj, t, xy, NULL, NULL); if (l1 < 299.0f || l1 > 301.0f) lf |= 8;     /* no keep limit: LeadSeconds */
                cfg_lead_frac = 0.1f; l1 = lead_point(lc.obj, le.obj, t, xy, NULL, NULL); if (l1 < 107.0f || l1 > 108.5f) lf |= 16;    /* a tenth of the 1077 to it */
                cfg_lead_frac = f0;
                l1 = lead_point(lc.obj, la.obj, t, xy, NULL, NULL);                                  /* comes straight at the runner: met after 600 / 220 s, at 327 */
                if (l1 < 271.0f || l1 > 274.5f || xy[0] < 325.5f || xy[0] > 329.0f || xy[1] != 0.0f) lf |= 32;
                cfg_lead_frac = 1.0f;
                if (ve) { ve->vx = 150.0f;                                                           /* by hand: away at 150, faster than the runner: never met -> LeadSeconds */
                    l1 = lead_point(lc.obj, la.obj, t, xy, NULL, NULL); if (l1 < 449.0f || l1 > 451.0f) lf |= 0x20000;
                    ve->vx = -150.0f;                                                                /* at the runner at 150: met after 600 / 270 s, 333 ahead */
                    l1 = lead_point(lc.obj, la.obj, t, xy, NULL, NULL); if (l1 < 332.0f || l1 > 334.5f || xy[0] < 265.5f || xy[0] > 268.0f) lf |= 0x20000;
                    cfg_lead_keep = k0; cfg_lead_frac = f0;
                    ve->vx = 100.0f; *ax = -200.0f; *ux = -1000.0f;                                  /* 2 s ahead of (-200, 0) is the world origin: not led */
                    if (lead_point(lc.obj, la.obj, t, xy, NULL, NULL) != 0.0f || xy[0] != -200.0f) lf |= 0x40000;
                    *ux = 0.0f;
                } else lf |= 0x20000;
                cfg_lead_keep = k0; cfg_lead_frac = f0;
                {   uint32_t id2 = 0x5000; while (ptr_hash(la.obj, id2) % NVEL != ptr_hash(la.obj, 0x4343) % NVEL) id2++;
                    *(uint32_t *)(la.obj + 0xC0) = id2; }                                            /* another entity at this address, on the same table slot: nothing known of it */
                if (vel_find(la.obj) || lead_point(lc.obj, la.obj, t, xy, NULL, NULL) != 0.0f) lf |= 0x80000;
                cfg_lead = 0; if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) != 0.0f || xy[1] != *ey) lf |= 64; cfg_lead = on0; }
            if (lead_point(lc.obj, le.obj, t + VEL_STALE_MS + 1, xy, NULL, NULL) != 0.0f) lf |= 128;  /* not looked at for 1.5 s: unknown */
            /* the run order through charge_note / charge_flush */
            g_mkmove = (mkmove_t)f_mkmove; g_uimove = NULL; g_mvchange = NULL;
            uint8_t ti2[0x40] = { 0 }, cx2[0x20] = { 0 };
            *(void **)(ti2 + 0x18) = le.obj; *(float *)(ti2 + 0x28) = *ex; *(float *)(ti2 + 0x2C) = *ey;
            *(void **)cx2 = sword.obj; *(void **)(cx2 + 8) = lc.obj; *(void **)(cx2 + 0x10) = ti2;
            f_clock = t; uint32_t q1s = st_charge_q; int m0 = f_moves;
            charge_note(cx2, 1, 1);
            f_clock += 50; charge_flush(NULL);                                                       /* 4.05 s on the heading: aimed 2.025 s = 202.5 ahead of (1000, 400) */
            {   const last_t *ol = last_of(lc.obj, 0);
                if (st_charge_q != q1s + 1 || f_moves != m0 + 1 || f_mv_xy[0] != 1000.0f || f_mv_xy[1] < 601.0f || f_mv_xy[1] > 604.0f || !ol || ol->lead_s < 2.0f || ol->lead_s > 2.05f) lf |= 256; }
            for (int i = 1; i <= 20; i++) {                                                          /* the enemy keeps its course, the unit runs (so it never counts as stalled) */
                f_clock = t + 250u * (uint32_t)i; *ey += 25.0f; *(float *)(ti2 + 0x2C) = *ey; *ux += 20.0f;
                uint32_t q = st_charge_q; charge_note(cx2, 1, 1);
                if ((st_charge_q != q) != (i == 9)) lf |= 512;                                        /* on course: the order holds for its 2.025 s; used up at 2.25 s: re-aimed; then 300 ahead: holds */
                if (i == 9) {
                    f_clock += 50; charge_flush(NULL);                                               /* 6.3 s on the heading: LeadSeconds 3 = 300 ahead of (1000, 625) */
                    const last_t *ol = last_of(lc.obj, 0);
                    if (f_moves != m0 + 2 || f_mv_xy[0] != 1000.0f || f_mv_xy[1] < 924.0f || f_mv_xy[1] > 926.0f || !ol || ol->lead_s < 2.99f || ol->lead_s > 3.01f) lf |= 1024;
                }
            }
            pend_push(lc.obj, le.obj, 1100.0f, 0, 1, f_clock);                                       /* a stall re-order: straight at the enemy, no lead time, the hold starts */
            f_clock += 50; charge_flush(NULL);
            {   last_t *hl = last_of(lc.obj, 0); int on0 = cfg_lead;
                if (f_moves != m0 + 3 || f_mv_xy[0] != *ex || f_mv_xy[1] != *ey || !hl || hl->lead_s != 0.0f || !lead_held(hl, f_clock) || !lead_held(hl, f_clock + LEAD_STALL_MS - 100)
                    || lead_held(hl, f_clock + LEAD_STALL_MS)) lf |= 2048;
                pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);   /* a plain re-aim inside the hold: still straight at it */
                if (f_moves != m0 + 4 || f_mv_xy[1] != *ey) lf |= 2048;
                if (hl) hl->nolead_ms = 0;                                                           /* the hold over: Lead=0 straight at it, Lead=1 led again */
                cfg_lead = 0; pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL); if (f_moves != m0 + 5 || f_mv_xy[1] != *ey) lf |= 0x100000;
                cfg_lead = on0; pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL); if (f_moves != m0 + 6 || f_mv_xy[1] < *ey + 100.0f) lf |= 0x100000; }
            {   /* gem_melee S25: the in-place re-aim on a fake running eMoveTask (its methods are fakes: the real bodies are checked by smooth_vt in game
                 * and by tools\smooth_check.py on the exe files) */
                static uint8_t fbrain[0x400], ford[0x80]; static void *fvt_store[24]; void **fvt = fvt_store + 1;
                void **vt0 = g_vt_mt; int sm0 = g_smooth, sn0 = cfg_smooth; uint32_t s1 = st_smooth, s2 = st_smooth_wait, s3 = st_smooth_no, gate = 7;
                last_t *sl = last_of(lc.obj, 0), tl;
                memset(fbrain, 0, sizeof fbrain); memset(ford, 0, sizeof ford); memset(&tl, 0, sizeof tl);
                fvt[0] = (void *)f_del; fvt[4] = (void *)f_rel; fvt[13] = (void *)f_canmerge; fvt[14] = (void *)f_merge;
                *(void ***)ford = fvt; *(uint32_t *)(ford + 0x18) = 0x10004; *(int32_t *)(ford + 0x3C) = 3;
                *(void ***)f_mvord = fvt;                                                            /* the carrier order is released and deleted through its vtable */
                *(uint8_t **)(lc.obj + 0xDC8) = fbrain; *(void **)(fbrain + 0xF0) = ford;
                g_vt_mt = fvt; g_smooth = 1; cfg_smooth = 1; g_flush_inquant = 1;
                if (!sl) lf |= 0x800000;
                else {
                sl->run_order = ford; sl->last_o = ford; sl->sm_ms = sl->wait_ms = sl->nosmooth_ms = 0;
                if (smooth_front(lc.obj, sl, f_clock) != ford) lf |= 0x800000;
                /* when to re-aim: la stands at (-200, 0) with nothing known of it, the unit 300 from it */
                *ux = -500.0f; tl.phase = 1; tl.ms = f_clock - 1000; tl.oy = 0.0f; tl.run_order = ford; tl.last_o = ford;
                tl.ox = -150.0f; if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 1 || gate != cfg_smooth_ms) lf |= 0x1000000;   /* 50 off: over max(40, 30) */
                gate = 7; tl.sm_ms = f_clock - 100; if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 0) lf |= 0x1000000;           /* re-aimed 100 ms ago: not yet */
                tl.sm_ms = 0; tl.ox = -165.0f; if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 0 || gate != 7) lf |= 0x1000000;   /* 35 off: stays */
                tl.ox = -150.0f; if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 1, f_clock, &gate) != 0) lf |= 0x1000000;                             /* a vehicle: the new-order limit (120) */
                tl.nosmooth_ms = f_clock; if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 0 || gate != 7) lf |= 0x2000000;       /* held: the new-order limit */
                tl.ox = -60.0f; if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 1 || gate != 7) lf |= 0x2000000;                 /* 140 off: a new order, its own gate */
                tl.nosmooth_ms = 0; tl.ox = -150.0f; *(uint32_t *)(ford + 0x18) = 4;                                                            /* the order has not started: new-order limit */
                if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 0) lf |= 0x2000000;
                *(uint32_t *)(ford + 0x18) = 0x10004; tl.run_order = fbrain;                                                                    /* not the order this unit was given: new-order limit */
                if (run_reaim(lc.obj, la.obj, &tl, 300.0f, 0, f_clock, &gate) != 0) lf |= 0x2000000;
                *ux = 340.0f;
                /* the order path: the running order takes the goal, no new order, and the order's own clock and stall samples stay */
                int o0 = f_orders, mv0 = f_moves, cm0 = f_cms, mg0 = f_merges, rl0 = f_rels, dl0 = f_dels; uint32_t msa = sl->ms, cka = sl->chk_ms;
                pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 || f_moves != mv0 + 1 || f_cms != cm0 + 1 || f_merges != mg0 + 1 || f_merge_other != (void *)f_mvord || f_rels != rl0 + 1 || f_dels != dl0 + 1
                    || sl->ms != msa || sl->chk_ms != cka || sl->sm_ms != f_clock || sl->phase != 1 || sl->ox != f_mv_xy[0] || sl->oy != f_mv_xy[1] || sl->lead_s != 0.0f
                    || st_smooth != s1 + 1) lf |= 0x4000000;
                {   /* outside the quant (the dll's tick): kept for the next scan; a new order when none comes for 0.6 s */
                    int mvd = f_moves, od = f_orders, mgd = f_merges; g_flush_inquant = 0; g_sm_defer = 0; sl->sm_ms = 0;
                    pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_moves != mvd || f_orders != od || f_merges != mgd || !g_sm_defer || !sl->defer_ms) lf |= 0x4000000;
                    g_flush_inquant = 1; f_clock += 50; charge_flush(NULL);                           /* the kept entry, inside the quant: in place */
                    if (f_merges != mgd + 1 || f_orders != od || sl->defer_ms) lf |= 0x4000000;
                    g_flush_inquant = 0; g_sm_defer = 0; sl->sm_ms = 0;
                    pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    f_clock += SMOOTH_DEFER_MS; charge_flush(NULL);                                   /* no scan for 0.6 s: a new order, in place off for a while */
                    if (f_merges != mgd + 1 || f_orders != od + 1 || !sl->nosmooth_ms) lf |= 0x4000000;
                    sl->nosmooth_ms = 0; sl->run_order = ford; sl->last_o = ford; g_flush_inquant = 1;
                    o0 = f_orders; mv0 = f_moves - 1; mg0 = f_merges - 1; }
                *(int32_t *)(ford + 0x3C) = 0;                                                        /* still planning its path: nothing now ... */
                pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 || f_moves != mv0 + 1 || f_merges != mg0 + 1 || !sl->wait_ms || st_smooth_wait != s2 + 1) lf |= 0x8000000;
                f_clock = sl->wait_ms + SMOOTH_WAIT_MS;                                               /* ... and after 1.5 s of that a new order, in place off for a while */
                pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 1 || f_moves != mv0 + 2 || f_merges != mg0 + 1 || !sl->nosmooth_ms || sl->run_order != (void *)f_mvord || sl->sm_ms || sl->wait_ms
                    || smooth_front(lc.obj, sl, f_clock)) lf |= 0x8000000;
                *(int32_t *)(ford + 0x3C) = 4; sl->nosmooth_ms = 0; sl->run_order = ford; sl->last_o = ford; f_cm_ret = 0; cm0 = f_cms; rl0 = f_rels; dl0 = f_dels;   /* the order refuses: nothing, carrier gone */
                pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 1 || f_cms != cm0 + 1 || f_merges != mg0 + 1 || f_rels != rl0 + 1 || f_dels != dl0 + 1 || !sl->nosmooth_ms) lf |= 0x10000000;
                f_cm_ret = 1; sl->nosmooth_ms = 0; cfg_smooth = 0;                                    /* Smooth=0: a new order */
                pend_push(lc.obj, le.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 2 || f_merges != mg0 + 1) lf |= 0x20000000;
                cfg_smooth = 1; sl->run_order = ford; sl->last_o = ford; sl->nolead_ms = 0;                              /* a stall re-order: a new order and the no-lead hold, never in place */
                pend_push(lc.obj, le.obj, 1100.0f, 0, 1, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 3 || f_merges != mg0 + 1 || !sl->nolead_ms) lf |= 0x20000000;
                sl->run_order = ford; sl->last_o = ford; sl->nolead_ms = 0;                                              /* a run at another enemy: a new order; that run again: in place */
                pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 4 || f_merges != mg0 + 1) lf |= 0x40000000;
                sl->run_order = ford; sl->last_o = ford;
                pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 4 || f_merges != mg0 + 2) lf |= 0x40000000;
                sl->run_order = fbrain; sl->sm_ms = 0;                                                /* the front order is not the one this unit was given: a new order */
                pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_orders != o0 + 5 || f_merges != mg0 + 2) lf |= 0x80000000u;
                sl->run_order = ford; sl->last_o = ford; sl->sm_ms = 0;                                                  /* the unit is downed: its running order is left alone */
                fake_vec(lc.obj + cfg_enttags, lc.tags, "melee_stance", "has_melee_weapon", "start_personage");
                pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                if (f_merges != mg0 + 2 || f_orders != o0 + 5) lf |= 0x80000000u;                     /* gem_melee 0.1.21: and gets no order at all (AddOrder refuses a downed unit) */
                fake_vec(lc.obj + cfg_enttags, lc.tags, "melee_stance", "has_melee_weapon", NULL);
                {   /* gem_melee 0.1.21: outside the stance a queued unit that has put its melee weapon away gets no draw and no order */
                    int og = f_orders;
                    fake_vec(lc.obj + cfg_enttags, lc.tags, "melee_infantry", "mm_test", NULL);
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != og) lf |= 0x80000000u;
                    fake_vec(lc.obj + cfg_enttags, lc.tags, "melee_stance", "has_melee_weapon", NULL);
                }
                {   /* 0.1.8: what the unit's front order is decides (front_kind). The fake brain gets a real order queue here: [ford, f_mvord] */
                    static void *fblk[2]; static void **fmap[1];
                    int sn1 = cfg_smooth, rp1 = cfg_replace, rm1 = cfg_runmode, o1; uint32_t r1 = st_repl, rl1 = st_repl_late, k0 = st_skip[0], k1 = st_skip[1], sp1 = st_stop; void **vf1 = g_vt_fight;
                    fblk[0] = ford; fblk[1] = f_mvord; fmap[0] = fblk; *(uint32_t *)(fbrain + 0x39C) = 0x1000;
                    *(void ****)(fbrain + 0x70) = fmap; *(uint64_t *)(fbrain + 0x78) = 1; *(uint64_t *)(fbrain + 0x80) = 0; *(int32_t *)(fbrain + 0x88) = 2;
                    cfg_smooth = 0; cfg_replace = 1; cfg_runmode = 2; g_mvchange = (mvchange_t)f_mvch; g_flush_inquant = 1; g_sm_defer = 0;   /* in place off: every case is a new order */
                    if (front_order(lc.obj) != (void *)ford || !queue_has(lc.obj, f_mvord) || queue_has(lc.obj, f_mcord)) lf |= 0x80000000u;
                    sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; f_nfl = 0; o1 = f_orders;                          /* its own run order in front: cancel, movement change, the run order behind it */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 + 2 || f_nfl != 2 || f_fl[0] != 5 || f_fl[1] != 1 || st_repl != r1 + 1 || sl->last_o != (void *)f_mvord || sl->own_n != 2 || sl->own[0] != (void *)f_mcord) lf |= 0x80000000u;
                    sl->last_o = NULL; sl->own_n = 0; f_nfl = 0; o1 = f_orders;                                             /* someone else's order in front, nothing of the dll waiting: appended (0.1.6) */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 + 2 || f_fl[0] != 1 || f_fl[1] != 1 || st_repl != r1 + 1 || st_skip[0] != k0) lf |= 0x80000000u;
                    sl->last_o = f_mvord; sl->own[0] = fbrain; sl->own_n = 1; o1 = f_orders;                                /* ... and one of the dll's already waiting behind it: nothing */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 || st_skip[0] != k0 + 1 || sl->last_o != (void *)f_mvord) lf |= 0x80000000u;
                    sl->last_o = fbrain; sl->own[0] = ford; sl->own_n = 1; f_nfl = 0; o1 = f_orders;                        /* its newest order is no longer queued: the order in front is not the dll's any more, appended */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 + 2 || f_fl[0] != 1 || f_fl[1] != 1 || st_repl != r1 + 1) lf |= 0x80000000u;
                    sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; f_nfl = 0; o1 = f_orders;                          /* a melee order (inside CloseDistance) on its own run order: cancel, fight now */
                    pend_push(lc.obj, la.obj, 100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 + 1 || f_fl[0] != 5 || st_repl != r1 + 2 || sl->phase != 2 || sl->own_n != 1) lf |= 0x80000000u;
                    {   /* 0.1.55: prone: stand-up order, then the attack order; none for a man standing, squatting or of unknown posture; one at a time */
                        static uint8_t ps[0x40]; uint32_t po = g_pose_off, pf = g_pose_fld, u0 = st_up, w0 = st_up_wait, r0 = st_repl; const uint32_t at = 0xDE0; void *k0_ = *(void **)(lc.obj + at);
                        *(void **)(lc.obj + at) = ps; g_pose_off = at; g_pose_fld = 0x2C;
                        for (int q = 0; q < 6; q++) {                      /* 0 stand 1 lie 2 squat 3 down | 4 posture not found | 5 lie, a run */
                            *(int32_t *)(ps + 0x2C) = q == 4 || q == 5 ? 1 : q; g_pose_off = q == 4 ? 0 : at;
                            sl->up_o = NULL; sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; f_nfl = 0; o1 = f_orders; f_nmc = 0;
                            pend_push(lc.obj, la.obj, q == 5 ? 1100.0f : 100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                            int want = q == 1 || q == 5;
                            if (f_nmc != want || f_orders != o1 + 1 + want || f_fl[0] != 5 || (want && (f_fl[1] != 1 || f_mcp[0] != 0 || f_mcp[1] != (q == 5 ? 2 : -1) || f_mcp[2] != 1 || sl->up_o != (void *)f_mcord
                                || sl->own_n != 2 || sl->own[0] != (void *)f_mcord)) || (!want && sl->up_o)) { lf |= 0x80000000u; fprintf(stderr, "0.1.55 posture case %d: changes %d orders %d flags %d %d pose %d mode %d wait %d\n", q, f_nmc, f_orders - o1, f_fl[0], f_fl[1], f_mcp[0], f_mcp[1], f_mcp[2]); }
                        }
                        if (st_up != u0 + 2) { lf |= 0x80000000u; fprintf(stderr, "0.1.55 stood up %u, want 2\n", st_up - u0); }
                        *(void ***)f_mcord = (void **)0x5555; fblk[0] = f_mcord; sl->up_o = f_mcord; sl->up_ms = f_clock; o1 = f_orders;                          /* still getting up: nothing new; no longer: the next order */
                        pend_push(lc.obj, la.obj, 100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                        if (f_orders != o1 || st_up_wait != w0 + 1) { lf |= 0x80000000u; fprintf(stderr, "0.1.55 getting up: orders %d waits %u\n", f_orders - o1, st_up_wait - w0); }
                        sl->up_ms = f_clock - 2600; pend_push(lc.obj, la.obj, 100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                        if (f_orders == o1 || st_up_wait != w0 + 1) { lf |= 0x80000000u; fprintf(stderr, "0.1.55 after getting up: orders %d waits %u\n", f_orders - o1, st_up_wait - w0); }
                        fblk[0] = ford; *(void ***)f_mcord = NULL; sl->up_o = NULL; sl->up_ms = 0; *(void **)(lc.obj + at) = k0_; g_pose_off = po; g_pose_fld = pf; st_up = u0; st_up_wait = w0; st_repl = r0; sl->rdefer_ms = 0;
                    }
                    g_vt_fight = fvt; sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; f_nfl = 0; o1 = f_orders;        /* the dll's own fight order in front: appended behind it, never cancelled */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 + 2 || f_fl[0] != 1 || f_fl[1] != 1 || st_repl != r1 + 2 || st_skip[1] != k1) lf |= 0x80000000u;
                    sl->last_o = f_mvord; sl->own[0] = ford; sl->own[1] = f_mvord; sl->own_n = 2; o1 = f_orders;            /* ... and one already waiting behind the fight: nothing */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 || st_skip[1] != k1 + 1) lf |= 0x80000000u;
                    g_vt_fight = vf1; cfg_replace = 0; sl->last_o = f_mvord; sl->own[0] = fbrain; sl->own_n = 1; f_nfl = 0; o1 = f_orders;   /* ReplaceOwn=0: appended whatever is queued (0.1.5) */
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    if (f_orders != o1 + 2 || f_fl[0] != 1 || f_fl[1] != 1 || st_repl != r1 + 2) lf |= 0x80000000u;
                    cfg_replace = 1; g_flush_inquant = 0; g_sm_defer = 0; sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; sl->rdefer_ms = 0; f_nfl = 0; o1 = f_orders;
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);                   /* outside the quant (the tick): kept for the next scan */
                    if (f_orders != o1 || !g_sm_defer || !sl->rdefer_ms) lf |= 0x80000000u;
                    g_flush_inquant = 1; f_clock += 50; charge_flush(NULL);                                                 /* the scan: cancel and order */
                    if (f_orders != o1 + 2 || f_fl[0] != 5 || f_fl[1] != 1 || sl->rdefer_ms || st_repl != r1 + 3) lf |= 0x80000000u;
                    g_flush_inquant = 0; g_sm_defer = 0; sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; f_nfl = 0; o1 = f_orders;
                    pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                    f_clock += SMOOTH_DEFER_MS; charge_flush(NULL);                                                         /* no scan for 0.6 s: appended, nothing cancelled outside the quant */
                    if (f_orders != o1 + 2 || f_fl[0] != 1 || f_fl[1] != 1 || st_repl_late != rl1 + 1 || st_repl != r1 + 3) lf |= 0x80000000u;
                    {   /* gem_melee 0.1.21 */
                        uint32_t kk1 = st_skip[1];                                                                         /* no scan for 0.6 s and one of the dll's orders already waits behind its own run order: nothing (it appended a pair per round) */
                        g_flush_inquant = 0; g_sm_defer = 0; sl->last_o = f_mvord; sl->own[0] = ford; sl->own[1] = f_mvord; sl->own_n = 2; sl->rdefer_ms = 0; o1 = f_orders;
                        pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                        f_clock += SMOOTH_DEFER_MS; charge_flush(NULL);
                        if (f_orders != o1 || st_skip[1] != kk1 + 1 || st_repl_late != rl1 + 1) lf |= 0x80000000u;
                        st_skip[1] = kk1;
                        g_flush_inquant = 0; g_sm_defer = 0; sl->last_o = ford; sl->own[0] = ford; sl->own_n = 1; sl->rdefer_ms = 0; f_nfl = 0; o1 = f_orders;   /* the scanning unit's own kept entry: not given during its own scan, the next scan of the quant is asked to flush */
                        pend_push(lc.obj, la.obj, 1100.0f, 0, 0, f_clock); f_clock += 50; charge_flush(NULL);
                        g_sm_defer = 0; g_flush_inquant = 1; f_clock += 50; charge_flush(lc.obj);
                        if (f_orders != o1 || !g_sm_defer) lf |= 0x80000000u;
                        g_sm_defer = 0; charge_flush(NULL);                                                                /* another unit's scan: cancel and order */
                        if (f_orders != o1 + 2 || f_fl[0] != 5 || st_repl != r1 + 4) lf |= 0x80000000u;
                        sl->last_o = f_mvord; sl->own[0] = fbrain; sl->own[1] = ford; sl->own_n = 2;                       /* front_kind forgets an order that left the queue */
                        if (front_kind(lc.obj, sl) != 1 || sl->own_n != 1 || sl->own[0] != (void *)ford) lf |= 0x80000000u;
                    }
                    sl->last_o = f_mvord; sl->own[0] = f_mvord; sl->own_n = 1;                                              /* the stance switched off: 5 while an order of the dll's is still queued (here behind someone else's), then 1 */
                    if (stop_flags(lc.obj) != 5 || sl->last_o || st_stop != sp1 + 1 || stop_flags(lc.obj) != 1) lf |= 0x80000000u;
                    sl->last_o = fbrain; sl->own_n = 0; if (stop_flags(lc.obj) != 1 || st_stop != sp1 + 1) lf |= 0x80000000u;
                    *(uint32_t *)(fbrain + 0x39C) = 0; *(void ****)(fbrain + 0x70) = NULL; *(uint64_t *)(fbrain + 0x78) = 0; *(int32_t *)(fbrain + 0x88) = 0;
                    cfg_smooth = sn1; cfg_replace = rp1; cfg_runmode = rm1; g_mvchange = NULL; g_vt_fight = vf1; st_repl = r1; st_repl_late = rl1; st_skip[0] = k0; st_skip[1] = k1; st_stop = sp1; g_sm_defer = 0; g_flush_inquant = 1;
                }
                }
                *(uint8_t **)(lc.obj + 0xDC8) = NULL; *(void ***)f_mvord = NULL; *ux = 340.0f;
                g_vt_mt = vt0; g_smooth = sm0; cfg_smooth = sn0; st_smooth = s1; st_smooth_wait = s2; st_smooth_no = s3; g_smlines = 0;
                g_flush_inquant = 0; g_sm_defer = 0;
            }
            /* standing, a gap in the samples, a turn, a jump, the clock going back */
            t = f_clock + 250; vel_note(le.obj, t);                                                  /* (the first look after this test's gap starts over) */
            t += 250; *ey += 25.0f; vel_note(le.obj, t); t += 250; *ey += 25.0f; vel_note(le.obj, t);
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) <= 0.0f) lf |= 8192;                   /* moving: two samples */
            t += 250; vel_note(le.obj, t);                                                           /* stood still for a sample: no velocity */
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) != 0.0f) lf |= 4096;
            t += 250; *ey += 25.0f; vel_note(le.obj, t); t += 250; *ey += 25.0f; vel_note(le.obj, t);   /* moving again: two samples */
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) <= 0.0f) lf |= 8192;
            t += VEL_STALE_MS + 100; *ey += 160.0f; vel_note(le.obj, t);                             /* not looked at for 1.6 s: starts over */
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) != 0.0f) lf |= 0x200000;
            t += 250; *ey += 25.0f; vel_note(le.obj, t); t += 250; *ey += 25.0f; vel_note(le.obj, t);
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) <= 0.0f) lf |= 0x200000;
            t += 250; *ex -= 25.0f; vel_note(le.obj, t);                                             /* a 90 degree turn: the heading starts over */
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) != 0.0f) lf |= 16384;
            t += 250; *ex -= 25.0f; vel_note(le.obj, t); if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) <= 0.0f) lf |= 16384;
            t += 250; *ex -= 5000.0f; vel_note(le.obj, t);                                           /* 250 m on along its heading in a quarter second: a jump */
            if (lead_point(lc.obj, le.obj, t, xy, NULL, NULL) != 0.0f) lf |= 32768;
            vel_note(la.obj, t); g_leadlines = 5;
            vel_note(le.obj, t - 1);                                                                 /* the sim clock went back: all forgotten, the log line count too */
            if (!vel_find(le.obj) || vel_find(le.obj)->n != 0 || vel_find(la.obj) || g_leadlines) lf |= 65536;
            {   uint32_t hs[64]; int same = 0;                                                       /* the hash: 64 objects 0x1000 apart spread out (the first one put them on 4 slots) */
                for (int i = 0; i < 64; i++) { hs[i] = ptr_hash((const void *)(uintptr_t)(0x10000000u + 0x1000u * (uint32_t)i), 7) % NVEL; for (int j = 0; j < i; j++) same += hs[j] == hs[i]; }
                if (same > 8 || ptr_hash(le.obj, 1) == ptr_hash(le.obj, 2)) lf |= 0x400000; }
            memset(g_vel, 0, sizeof g_vel); g_vel_clock = 0; g_leadlines = 0;
            memcpy(g_pend, sv_pend, sizeof g_pend); memcpy(g_last, sv_last, sizeof g_last); memcpy(g_mine, sv_mine, sizeof g_mine); g_mine_i = mi0;
            g_mkmove = mk0; g_uimove = ui0; g_mvchange = mc0; f_clock = fc0; f_orders = fo0; f_last_unit = lu0; f_last_tgt = lt0;
            st_charge_q = q0s; st_charge_go = go0; st_charge_drop = dr0;
            if (lf) { printf("  FAIL lead (S24) 0x%X\n", (unsigned)lf); fails++; }
        }
        /* 0.7.13 per-mission log caps */
        g_clines = 150; log_epoch(100000); log_epoch(100500); int ep1 = g_clines == 150; log_epoch(2000); int ep2 = g_clines == 0; g_epoch_last = 0;
        printf("log caps per mission: same %d reset %d -> %s\n", ep1, ep2, ep1 && ep2 ? "OK" : "FAIL"); if (!(ep1 && ep2)) fails++;
        printf("charge: queue %d/%d flush %d/%d/%d cooldown %d reach %d ranged %d stance %d always %d far %d close %d 95m %d -> %s\n",
               q0, q1, o0, o1, o2, q2, q3, q4, q5, al, q6, q7, q8, ok ? "OK" : "FAIL");
        if (!ok) fails++;
        {   /* 0.7.41: an enemy recorded 100 away whose entity sits 5000 away is not charged */
            cfg_ghost = 1; f_clock += 60000;
            *(void **)ctx = sword.obj; *(void **)(ctx + 8) = sm_inst.obj; *(void **)(ctx + 0x10) = ti;
            *(void **)(ti + 0x18) = enemy.obj; *(float *)(ti + 0x28) = 100.0f;
            *(float *)(enemy.obj + 0x74) = 5000.0f;
            uint32_t g0 = st_ghost, c0 = st_charge_q;
            charge_note(ctx, 1, 0);
            int gh1 = st_ghost == g0 + 1 && st_charge_q == c0;
            *(float *)(enemy.obj + 0x74) = 100.0f;                 /* where the record has it: charged */
            charge_note(ctx, 1, 0);
            int gh2 = st_ghost == g0 + 1;
            *(float *)(enemy.obj + 0x74) = 0.0f; cfg_ghost = 0;
            printf("0.7.41: parked entity not charged %d, entity at its recorded place passes %d -> %s\n", gh1, gh2, gh1 && gh2 ? "OK" : "FAIL");
            if (!(gh1 && gh2)) fails++;
        }
    }
    /* shield melee ray: [shield linked to target, target] passes; [wall, target] blocks; [target] passes; tagged item passes */
    {
        static fake_t tgt, shield, wall, kit; static uint8_t link[0x20];
        memset(&tgt, 0, sizeof tgt); memset(&shield, 0, sizeof shield); memset(&wall, 0, sizeof wall); memset(&kit, 0, sizeof kit);
        *(uint32_t *)(shield.obj + 0x1C0) = 1u << 28; *(uint8_t **)(shield.obj + 0x560) = link; *(uint8_t **)(link + 8) = tgt.obj;
        fake_vec(kit.obj + cfg_enttags, kit.tags, "forcefield", NULL, NULL);
        static uint8_t recs[0x48 * 3]; static uint8_t *vec[2];
        g_ray_hits = (uint8_t *)vec; cfg_ray = 1;
#define HITS(a, b2) do { memset(recs, 0, sizeof recs); *(void **)(recs + 0x18) = (a); *(void **)(recs + 0x48 + 0x18) = (b2); vec[0] = recs; vec[1] = recs + 0x48 * ((b2) ? 2 : 1); } while (0)
        HITS(shield.obj, tgt.obj); int r1 = ms_ray_ok(tgt.obj);
        HITS(wall.obj, tgt.obj);   int r2 = ms_ray_ok(tgt.obj);
        HITS(tgt.obj, NULL);       int r3 = ms_ray_ok(tgt.obj);
        HITS(kit.obj, tgt.obj);    int r4 = ms_ray_ok(tgt.obj);
        HITS(shield.obj, NULL);    int r5 = ms_ray_ok(tgt.obj);
        int ok = r1 == 1 && r2 == 0 && r3 == 1 && r4 == 1 && r5 == 0;
        printf("shield ray: shield+target %d wall+target %d target %d tagged+target %d shield-only %d -> %s\n", r1, r2, r3, r4, r5, ok ? "OK" : "FAIL");
        if (!ok) fails++;
    }
    /* 0.7 vehicles: only stance units melee a vehicle, infantry first, an explicit (not dll) order on it wins */
    {
        static fake_t veh, guard, foe; static uint8_t ti[0x40], brain[0x400], order[0x100]; static void *blk[2], *map[1];
        memset(&veh, 0, sizeof veh); veh.obj[0x30] = 2; veh.obj[0xDA8] = 1;
        memset(&foe, 0, sizeof foe); foe.obj[0x30] = 6; foe.obj[0xDA8] = 1;
        uint8_t cv[0x20] = { 0 };
        *(void **)(ti + 0x18) = veh.obj; *(void **)(cv + 0x10) = ti;
        *(void **)cv = hvy.obj;
        *(void **)(cv + 8) = sm_inst.obj; int v1 = ms_decide(cv) == REJECT;           /* no stance: refused */
        static fake_t st; memset(&st, 0, sizeof st); st.obj[0x30] = 6;
        fake_vec(st.obj + cfg_enttags, st.tags, "melee_stance", NULL, NULL);
        *(void **)(cv + 8) = st.obj; int v2 = ms_decide(cv) == MELEE;                  /* stance, no infantry seen */
        static uint8_t tf[0x40]; uint8_t cf[0x20] = { 0 };
        *(void **)(tf + 0x18) = foe.obj; *(float *)(tf + 0x28) = 300.0f;                /* 0.7.8: within InfantryRange 400 */
        *(void **)cf = hvy.obj; *(void **)(cf + 8) = st.obj; *(void **)(cf + 0x10) = tf;
        scan_note(cf);                                                                 /* enemy infantry at 300 */
        int v3a = ms_decide(cv) == MELEE;                                              /* 0.7.39: infantry seen, no charge on it: the vehicle is taken */
        last_order(last_of(st.obj, 1), foe.obj, 300.0f, f_clock);                      /* a charge on that infantry */
        int v3 = v3a && ms_decide(cv) == REJECT;                                       /* infantry first */
        printf("0.7.39: infantry seen without a charge -> vehicle %d, with a charge -> refused %d\n", v3a, v3);
        /* explicit order on the vehicle at the front of the brain queue */
        g_vt_attack = (void **)0x7777;
        *(void **)order = (void *)0x7777; *(uint32_t *)(order + 0x48) = 1; *(void **)(order + 0x58) = veh.obj;
        blk[0] = order; map[0] = blk;
        *(uint32_t *)(brain + 0x39C) = 0x1000; *(int32_t *)(brain + 0x88) = 1;
        *(void **)(brain + 0x70) = map; *(uint64_t *)(brain + 0x78) = 1; *(uint64_t *)(brain + 0x80) = 0;
        *(uint8_t **)(st.obj + 0xDC8) = brain;
        int v4 = ms_decide(cv) == MELEE;                                               /* ordered: melee it despite infantry */
        mine_add(st.obj, order, order_vt(order));
        int v5 = ms_decide(cv) == MELEE;                                               /* 0.7.1: the dll's own order commits too */
        f_clock += 3001;
        int v6 = ms_decide(cv) == MELEE;                                               /* infantry not seen for InfantryMs */
        /* auto-draw: a gunner with a knife and an enemy inside Distance refuses guns for HoldMs */
        memset(&guard, 0, sizeof guard); guard.obj[0x30] = 6;
        fake_vec(guard.obj + cfg_enttags, guard.tags, "faction_ig", NULL, NULL);
        uint8_t cg[0x20] = { 0 };
        *(void **)cg = sword.obj; *(void **)(cg + 8) = guard.obj; *(void **)(cg + 0x10) = tf;
        ms_decide(cg);                                                                 /* his knife shows up in a scan */
        *(void **)cg = bolter.obj;
        int a1 = ms_decide(cg) == PASS;                                                /* enemy at 500: keeps the gun */
        g_takeitem = (takeitem_t)(void *)f_nop;                                        /* only checked for non-NULL here */
        *(float *)(tf + 0x28) = 80.0f; scan_note(cg);
        int a2 = ms_decide(cg) == REJECT;                                              /* enemy at 80: gun refused */
        int a3 = 0; for (int i = 0; i < NDPEND; i++) if (g_dpend[i].used && g_dpend[i].unit == guard.obj) a3 = 1;   /* draw queued */
        f_clock += cfg_ad_hold + 1;
        int a4 = ms_decide(cg) == PASS;                                                /* hold ran out */
        int ok = v1 && v2 && v3 && v4 && v5 && v6 && a1 && a2 && a3 && a4;
        printf("vehicles: no-stance %d stance %d inf-first %d ordered %d own-order %d inf-gone %d | auto-draw: far %d close %d queued %d expired %d -> %s\n",
               v1, v2, v3, v4, v5, v6, a1, a2, a3, a4, ok ? "OK" : "FAIL");
        if (!ok) fails++;
        g_vt_attack = NULL;
    }
    /* 0.7.3 hull contact: the shift only while the unit is marked pressed against THIS vehicle, and only beyond reach x 0.8 */
    {
        static fake_t marine, tank2; static uint8_t ti2[0x40];
        memset(&marine, 0, sizeof marine); marine.obj[0x30] = 6;
        memset(&tank2, 0, sizeof tank2); tank2.obj[0x30] = 2; tank2.obj[0xDA8] = 1;
        *(void **)(ti2 + 0x18) = tank2.obj; *(float *)(ti2 + 0x28) = 88.0f;            /* unit at the origin, centre 88 units east */
        uint8_t ca[0x20] = { 0 };
        *(void **)ca = sword.obj; *(void **)(ca + 8) = marine.obj; *(void **)(ca + 0x10) = ti2;
        float sv[3];
        int h1 = adj_shift(ca, sv) == 0;                                                /* not marked */
        last_t *l = last_of(marine.obj, 1); l->adj_tgt = tank2.obj; l->adj_until = f_clock + 1500;
        int h2 = adj_shift(ca, sv) == 1 && sv[0] == 88.0f && *(float *)(ti2 + 0x28) > 9.9f && *(float *)(ti2 + 0x28) < 10.1f;   /* ADJ_AHEAD = 10 units in front */
        *(float *)(ti2 + 0x28) = 88.0f;
        f_clock += 1600; int h3 = adj_shift(ca, sv) == 0;                               /* window over */
        fake_vec(marine.obj + cfg_enttags, marine.tags, "hull_contact", NULL, NULL);     /* 0.7.4: script tag; no attack order on the fake, so the vehicle must be within AdjacentMax / 2 (0.7.6: 60) */
        int h4a = adj_shift(ca, sv) == 0;                                               /* 88 from the centre: too far without an order */
        *(float *)(ti2 + 0x28) = 50.0f;
        int h4 = h4a && adj_shift(ca, sv) == 1 && sv[0] == 50.0f;
        *(float *)(ti2 + 0x28) = 88.0f;
        {   /* gem_melee 0.1.10: a vehicle-brain unit's melee ammo against a vehicle: the target point becomes the nearest volume centre */
            static fake_t dread, mam;
            memset(&dread, 0, sizeof dread); dread.obj[0x30] = 2; memset(&mam, 0, sizeof mam);
            fake_vec(mam.obj + cfg_ammotags + TAGS_VEC, mam.tags, cfg_mtags[0], NULL, NULL);
            *(void **)ca = mam.obj; *(void **)(ca + 8) = dread.obj; *(float *)(ti2 + 0x28) = 88.0f;
            core_hull_point = t_hull; t_hull_d = 30.0f;
            int v1 = veh_shift(ca, sv) == 1 && sv[0] == 88.0f && *(float *)(ti2 + 0x28) == 30.0f; *(float *)(ti2 + 0x28) = 88.0f;
            t_hull_d = 88.0f; int v2 = veh_shift(ca, sv) == 0;                          /* the centre is the nearest point already */
            t_hull_d = -1.0f; int v3 = veh_shift(ca, sv) == 0;                          /* no volume known */
            t_hull_d = 30.0f; *(void **)(ca + 8) = marine.obj; int v4 = veh_shift(ca, sv) == 0;   /* a human: adj_shift's business */
            *(void **)(ca + 8) = dread.obj; *(void **)ca = sword.obj; int v5 = vec_has(sword.obj + cfg_ammotags + TAGS_VEC, cfg_mtags, n_mtags) == 1 || veh_shift(ca, sv) == 0;
            core_hull_point = NULL; *(void **)ca = mam.obj; int v6 = veh_shift(ca, sv) == 0;  /* pen module off */
            *(void **)ca = sword.obj; *(void **)(ca + 8) = marine.obj; *(float *)(ti2 + 0x28) = 88.0f;
            h4 = h4 && v1 && v2 && v3 && v4 && v5 && v6;
        }
        {   /* gem_melee 0.1.11: the tag-scan cache answers as the scan does; a tag more (the vector's end moves) is seen under the same clock */
            static fake_t vcu; memset(&vcu, 0, sizeof vcu); vcu.obj[0x30] = 6;
            int vc0 = cfg_vcache; DWORD st0 = g_sim_tid; cfg_vcache = 1; g_sim_tid = GetCurrentThreadId();
            fake_vec(vcu.obj + cfg_enttags, vcu.tags, "faction_sm", NULL, NULL);
            uint32_t ch0 = st_vc_hit, cm0 = st_vc_miss;
            int c1 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 0 && st_vc_miss == cm0 + 1;
            int c2 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 0 && st_vc_hit == ch0 + 1 && st_vc_miss == cm0 + 1;   /* asked again: from the cache */
            fake_vec(vcu.obj + cfg_enttags, vcu.tags, "faction_sm", cfg_downtag[0], NULL);
            int c3 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 1 && st_vc_miss == cm0 + 2;                             /* the end moved: scanned */
            fake_vec(vcu.obj + cfg_enttags, vcu.tags, "faction_sm", "something_else", NULL);
            int c4 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 1 && st_vc_hit == ch0 + 2;                              /* a same-size swap under one clock value: still the old answer */
            f_clock += 7;
            int c5 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 0 && st_vc_miss == cm0 + 3;                             /* the clock moved: scanned */
            int c6 = vec_has(vcu.obj + cfg_enttags, cfg_tgttags, n_tgttags) == 0 && st_vc_miss == cm0 + 4;                     /* another list: its own entry */
            cfg_vcache = 0; int c7 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 0 && st_vc_miss == cm0 + 4 && st_vc_hit == ch0 + 2;   /* off: plain scan */
            cfg_vcache = 1; g_sim_tid = GetCurrentThreadId() + 1;
            int c8 = vec_has(vcu.obj + cfg_enttags, cfg_downtag, 1) == 0 && st_vc_miss == cm0 + 4 && st_vc_hit == ch0 + 2;                   /* not the simulation thread: plain scan */
            cfg_vcache = vc0; g_sim_tid = st0;
            h4 = h4 && c1 && c2 && c3 && c4 && c5 && c6 && c7 && c8;
        }
        int ok = h1 && h2 && h3 && h4;
        printf("hull contact: unmarked %d shifted %d expired %d tagged %d -> %s\n", h1, h2, h3, h4, ok ? "OK" : "FAIL");
        if (!ok) fails++;
    }
    /* 0.7.11 direct control: a stance unit under manual control gets PASS for its guns and no charge; back to normal when it ends / disabled */
    {
        static fake_t dc; memset(&dc, 0, sizeof dc); dc.obj[0x30] = 6;
        fake_vec(dc.obj + cfg_enttags, dc.tags, "melee_stance", NULL, NULL);
        static uint8_t ti3[0x40]; memset(ti3, 0, sizeof ti3);
        *(void **)(ti3 + 0x18) = enemy.obj; *(float *)(ti3 + 0x28) = 300.0f;
        uint8_t ctx[0x20] = { 0 };
        *(void **)ctx = bolter.obj; *(void **)(ctx + 8) = dc.obj; *(void **)(ctx + 0x10) = ti3;
        g_ismanual = (ismanual_t)f_manual;
        /* 0.7.32: a unit missing either component IsManualControlled reads is never asked (the engine function would fault) */
        f_manual_v = 1; int m7 = !ismanual_safe(dc.obj);
        static uint8_t fcomp[0x80]; *(void **)(dc.obj + 0xDE0) = fcomp; int m7b = !ismanual_safe(dc.obj);   /* only one of the two */
        *(void **)(dc.obj + 0xDD8) = fcomp; int m7c = ismanual_safe(dc.obj) == 1;                                /* both: the engine is asked */
        f_manual_v = 0; *(void **)ctx = sword.obj; int m0 = ms_decide(ctx) == MELEE;                             /* carries melee (the filter only refuses guns of a unit seen with melee ammo) */
        f_manual_v = 1; *(void **)ctx = bolter.obj; int m1 = m0 && ms_decide(ctx) == PASS && st_manual == 1;
        *(void **)ctx = sword.obj; uint32_t q0 = st_charge_q; charge_note(ctx, 1, 1); int m2 = st_charge_q == q0;   /* no charge while driven */
        f_manual_v = 0; charge_note(ctx, 1, 1); int m2b = st_charge_q == q0 + 1;                                   /* same unit, released -> queued */
        *(void **)ctx = bolter.obj; int m3 = ms_decide(ctx) == REJECT;
        cfg_manual_skip = 0; f_manual_v = 1; int m4 = ms_decide(ctx) == REJECT; cfg_manual_skip = 1; f_manual_v = 0;
        static uint8_t fmgr[0x400]; static uint8_t *fmgr_p = fmgr; memset(fmgr, 0, sizeof fmgr);           /* 0.7.12: property off, manager drives dc */
        *(void **)(fmgr + 0x3B0) = dc.obj; g_mgr = &fmgr_p;
        int m5 = ms_decide(ctx) == PASS; q0 = st_charge_q; charge_note(ctx, 1, 1); int m5b = st_charge_q == q0;
        *(void **)(fmgr + 0x3B0) = enemy.obj; int m6 = ms_decide(ctx) == REJECT;                              /* another unit driven -> dc back to normal */
        g_mgr = NULL;
        g_ismanual = NULL;
        int ok = m1 && m2 && m2b && m3 && m4 && m5 && m5b && m6 && m7 && m7b && m7c;
        printf("direct control: guns pass %d no charge %d charge after %d normal %d disabled %d | manager: pass %d no charge %d other unit %d | missing component: none %d one %d both %d -> %s\n", m1, m2, m2b, m3, m4, m5, m5b, m6, m7, m7b, m7c, ok ? "OK" : "FAIL");
        if (!ok) fails++;
    }
    /* 0.7.1 reload cancel: idle inventory -> nothing; busy + heavy weapon in hand -> kept; busy + bolter -> cancelled */
    {
        static fake_t gunner, hbparams; static uint8_t weapon[0x100], rrec[0x20];
        memset(&gunner, 0, sizeof gunner); gunner.obj[0x30] = 6; *(void **)(gunner.obj + 0xDD8) = (void *)0x1;
        *(void **)(weapon + 0xB0) = rrec; *(uint32_t *)(rrec + 0x10) = 1234;                 /* reload running */
        memset(&hbparams, 0, sizeof hbparams);
        fake_vec(hbparams.obj + cfg_ammotags + TAGS_VEC, hbparams.tags, "bolt", "SM_Weapon_HeavyBolter", NULL);
        g_invbusy = (invbusy_t)f_busy; g_invcancel = (invcancel_t)f_cancel; g_curweap = (curweap_t)f_curweap;
        *(void **)(weapon + 0x98) = hbparams.obj; f_weap = weapon;
        f_busy_v = 0; int r1 = reload_cancel(gunner.obj) == 0 && f_cancels == 0;
        f_busy_v = 1; int r2 = reload_cancel(gunner.obj) == 0 && f_cancels == 0 && st_rc_keep == 1;
        *(void **)(weapon + 0x98) = bolter.obj; int r3 = reload_cancel(gunner.obj) == 1 && f_cancels == 1;
        *(uint32_t *)(rrec + 0x10) = 0; int r3b = reload_cancel(gunner.obj) == 1 && f_cancels == 2;   /* 0.7.7: busy -> cancel whatever the record says */
        *(uint32_t *)(rrec + 0x10) = 1234;
        {                                                                              /* 0.1.50: the gun to go back to */
            static fake_t gn_, bl_, u2; char o1[72], o2[72], o3[72], o4[72]; memset(&gn_, 0, sizeof gn_); memset(&bl_, 0, sizeof bl_); memset(&u2, 0, sizeof u2);
            u2.obj[0x30] = 6; *(void **)(u2.obj + 0xDD8) = (void *)0x1;
            fake_vec(gn_.obj + cfg_ammotags + TAGS_VEC, gn_.tags, "rifle", "guard_weapon", NULL);
            fake_vec(bl_.obj + cfg_ammotags + TAGS_VEC, bl_.tags, "weapon_guardknife", "melee", NULL);
            static fake_t nmg, nmb; memset(&nmg, 0, sizeof nmg); memset(&nmb, 0, sizeof nmb);
            fake_vec(gn_.obj + cfg_namtags + TAGS_VEC, nmg.tags, "lasgun_kantrael", NULL, NULL);
            fake_vec(bl_.obj + cfg_namtags + TAGS_VEC, nmb.tags, "ig_knife", NULL, NULL);
            void *keepw = f_weap, *keepp = *(void **)(weapon + 0x98); f_weap = weapon;
            unit_of(u2.obj, 1);
            *(void **)(weapon + 0x98) = bl_.obj; gun_seen(u2.obj, 1000); int a1 = !gun_for_back(u2.obj, o1, sizeof o1);      /* a blade is no gun */
            *(void **)(weapon + 0x98) = gn_.obj; gun_seen(u2.obj, 2000); int a2 = gun_for_back(u2.obj, o2, sizeof o2) && !strcmp(o2, "lasgun_kantrael");
            f_weap = NULL; gun_seen(u2.obj, 4000); int a3 = gun_for_back(u2.obj, o3, sizeof o3) && !strcmp(o3, "lasgun_kantrael");   /* nothing in hand: the note */
            f_weap = weapon; *(void **)(weapon + 0x98) = bl_.obj; gun_seen(u2.obj, 6000); int a4 = gun_for_back(u2.obj, o4, sizeof o4) && !strcmp(o4, "lasgun_kantrael");
            static fake_t th_, nmt; memset(&th_, 0, sizeof th_); memset(&nmt, 0, sizeof nmt); char o5[72];                          /* 0.1.51: a grenade in the hand */
            fake_vec(th_.obj + cfg_ammotags + TAGS_VEC, th_.tags, "thrower", "hand", NULL); fake_vec(th_.obj + cfg_namtags + TAGS_VEC, nmt.tags, "thrower", "hand", NULL);
            *(void **)(weapon + 0x98) = th_.obj; gun_seen(u2.obj, 8000); int a5 = gun_for_back(u2.obj, o5, sizeof o5) && !strcmp(o5, "lasgun_kantrael");
            f_weap = keepw; *(void **)(weapon + 0x98) = keepp;
            fprintf(stderr, "0.1.50 last gun: blade refused %d held gun %d empty hand %d blade in hand %d grenade in hand %d -> %s\n", a1, a2, a3, a4, a5, a1 && a2 && a3 && a4 && a5 ? "OK" : "FAIL");
            if (!(a1 && a2 && a3 && a4 && a5)) fails++;
        }
        f_weap = NULL; int r4 = reload_cancel(gunner.obj) == 1 && f_cancels == 3;      /* nothing in hand: cancel */
        cfg_rc_on = 0; int r5 = reload_cancel(gunner.obj) == 0 && f_cancels == 3; cfg_rc_on = 1;
        int ok = r1 && r2 && r3 && r3b && r4 && r5;
        printf("reload cancel: idle %d heavy-kept %d bolter-cancelled %d busy-no-record %d empty-hand %d disabled %d -> %s\n", r1, r2, r3, r3b, r4, r5, ok ? "OK" : "FAIL");
        if (!ok) fails++;
    }
    /* 0.7.16 probe + fight order */
    {
        g_ismanual = NULL; g_mgr = NULL; cfg_probe_on = 1; cfg_fight_on = 1; cfg_charge = 1;
        g_takeitem = (takeitem_t)(void *)f_nop;
        static fake_t kn, gn, ft; static uint8_t tp[0x40], fbrain[0x400], forder[0x100]; static void *fblk[2], *fmap[1];
        memset(&kn, 0, sizeof kn); kn.obj[0x30] = 6; fake_vec(kn.obj + cfg_enttags, kn.tags, "faction_sm", NULL, NULL);
        memset(&gn, 0, sizeof gn); gn.obj[0x30] = 6; fake_vec(gn.obj + cfg_enttags, gn.tags, "faction_ig", NULL, NULL);
        memset(tp, 0, sizeof tp); *(void **)(tp + 0x18) = enemy.obj; *(float *)(tp + 0x28) = 80.0f;   /* enemy 80 units out: fight range */
        uint8_t ck[0x20] = { 0 }, cn[0x20] = { 0 };
        *(void **)ck = bolter.obj; *(void **)(ck + 8) = kn.obj; *(void **)(ck + 0x10) = tp;
        *(void **)cn = bolter.obj; *(void **)(cn + 8) = gn.obj; *(void **)(cn + 0x10) = tp;
        f_clock += 100000;
        uint32_t s0 = st_probe;
        int p0 = ms_decide(ck) == PASS;                                                /* no probe yet: gun passes */
        scan_note(ck); int p1 = st_probe == s0 + 1;                                     /* enemy close, no melee seen -> probe */
        int p2 = ms_decide(ck) == REJECT;                                               /* bolter refused during the probe */
        *(void **)ck = sword.obj; int p3 = ms_decide(ck) == MELEE && carries_melee(kn.obj) && st_probe_ok == 1;   /* knife offered -> found */
        *(void **)ck = bolter.obj; scan_note(ck); int p4 = st_probe == s0 + 1;         /* carries melee now: no new probe (auto-draw hold) */
        scan_note(cn); int p5 = st_probe == s0 + 2;                                     /* the lasgunner: probe */
        int p6 = ms_decide(cn) == REJECT;
        f_clock += cfg_probe_ms; scan_note(cn); int p7 = st_probe_fail == 1;           /* only guns offered -> no melee */
        int p8 = ms_decide(cn) == PASS;                                                 /* keeps his gun */
        f_clock += cfg_probe_cd + 1; scan_note(cn); int p9 = st_probe == s0 + 2;       /* NoMeleeMs: no new probe */
        f_clock += cfg_nomelee_ms; scan_note(cn); int p10 = st_probe == s0 + 3;        /* after NoMeleeMs: probes again */
        /* fight order: knife in hand, enemy at 40 (in reach, under MinDistance) -> eFight queued */
        memset(&ft, 0, sizeof ft); ft.obj[0x30] = 6; fake_vec(ft.obj + cfg_enttags, ft.tags, "faction_sm", "has_melee_weapon", NULL);
        *(float *)(tp + 0x28) = 40.0f;
        uint8_t cf2[0x20] = { 0 }; *(void **)cf2 = sword.obj; *(void **)(cf2 + 8) = ft.obj; *(void **)(cf2 + 0x10) = tp;
        uint32_t fq0 = st_fight_q, cq0 = st_charge_q;
        charge_note(cf2, 1, 0); int f1 = st_fight_q == fq0 + 1 && st_charge_q == cq0 + 1;
        int o0 = f_orders; f_clock += 50; charge_flush(man.obj); int f2 = f_orders > o0;   /* order issued */
        charge_note(cf2, 1, 0); int f3 = st_fight_q == fq0 + 1;                        /* inside FightCooldownMs: nothing */
        g_vt_fight = (void **)0x8888;                                                   /* engine runs eFight on this enemy */
        *(void **)forder = (void *)0x8888; *(uint32_t *)(forder + 0x48) = 1; *(void **)(forder + 0x58) = enemy.obj;
        fblk[0] = forder; fmap[0] = fblk;
        *(uint32_t *)(fbrain + 0x39C) = 0x1000; *(int32_t *)(fbrain + 0x88) = 1;
        *(void **)(fbrain + 0x70) = fmap; *(uint64_t *)(fbrain + 0x78) = 1; *(uint64_t *)(fbrain + 0x80) = 0;
        *(uint8_t **)(ft.obj + 0xDC8) = fbrain;
        f_clock += cfg_fight_cd + 1; charge_note(cf2, 1, 0); int f4 = st_fight_q == fq0 + 1;   /* already fighting it: nothing */
        *(void **)(forder + 0x58) = man.obj;                                            /* fighting someone else (dll order) */
        mine_add(ft.obj, forder, order_vt(forder));
        charge_note(cf2, 1, 0); int f5 = st_fight_q == fq0 + 2;                        /* -> eFight on this one */
        g_vt_fight = NULL; *(uint8_t **)(ft.obj + 0xDC8) = NULL;
        cfg_fight_on = 0; *(float *)(tp + 0x28) = 40.0f; f_clock += 10000;
        uint32_t cq1 = st_charge_q; charge_note(cf2, 1, 0); int f6 = st_charge_q == cq1;   /* FightOrder=0: old rule, nothing in reach */
        cfg_fight_on = 1;
        /* 0.7.17 order picks: the hook called from outside the scan (g_scan_lo unset here = every call is "outside") */
        static fake_t ou, jp; static uint8_t to[0x40];
        memset(&ou, 0, sizeof ou); ou.obj[0x30] = 6; fake_vec(ou.obj + cfg_enttags, ou.tags, "faction_sm", NULL, NULL);
        memset(&jp, 0, sizeof jp); jp.obj[0x30] = 6; fake_vec(jp.obj + cfg_enttags, jp.tags, "faction_sm", "tp_jetpack", NULL);
        memset(to, 0, sizeof to); *(void **)(to + 0x18) = enemy.obj; *(float *)(to + 0x28) = 40.0f;
        uint8_t co[0x20] = { 0 }; *(void **)co = bolter.obj; *(void **)(co + 8) = ou.obj; *(void **)(co + 0x10) = to;
        f_clock += 100000; uint32_t s1 = st_probe, fq1 = st_fight_q;
        int o1 = ms_hook(co) == NULL && st_probe == s1 + 1;                              /* order pick at 40: probe, bolter refused */
        *(void **)co = sword.obj;
        int o2 = ms_hook(co) != NULL && st_fight_q == fq1 + 1;                           /* knife offered: melee + fight order queued */
        *(void **)co = bolter.obj; *(void **)(co + 8) = jp.obj;
        int o3 = ms_hook(co) != NULL && st_probe == s1 + 1;                              /* tp_jetpack: left alone, gun passes, no probe */
        *(float *)(to + 0x28) = 300.0f; *(void **)(co + 8) = ou.obj; f_clock += 10000;
        int o4 = ms_hook(co) != NULL;                                                    /* order pick at 300: engine's choice (knife seen, no hold) */
        /* 0.7.18 order poll: units with an explicit attack order run no scan; the dll checks their front order itself */
        cfg_known_ms = 300000; cfg_poll_on = 1; cfg_prox_on = 0; cfg_esc_ms = 0;
        static fake_t pa, pb, pc; static uint8_t pbrain[3][0x400], pord[3][0x100]; static void *pblk[3][2], *pmap[3][1];
        fake_t *pu[3] = { &pa, &pb, &pc };
        memset(&pa, 0, sizeof pa); pa.obj[0x30] = 6; fake_vec(pa.obj + cfg_enttags, pa.tags, "faction_sm", "has_melee_weapon", NULL);   /* knife in hand */
        memset(&pb, 0, sizeof pb); pb.obj[0x30] = 6; fake_vec(pb.obj + cfg_enttags, pb.tags, "faction_sm", NULL, NULL);                 /* knife on the belt, known */
        memset(&pc, 0, sizeof pc); pc.obj[0x30] = 6; fake_vec(pc.obj + cfg_enttags, pc.tags, "faction_ig", NULL, NULL);                 /* unknown */
        g_vt_attack = (void **)0x7777;
        *(float *)(enemy.obj + 0x74) = 40.0f;                                            /* enemy 40 units east of the origin */
        for (int i = 0; i < 3; i++) {
            *(void **)pord[i] = (void *)0x7777; *(uint32_t *)(pord[i] + 0x48) = 1; *(void **)(pord[i] + 0x58) = enemy.obj;
            pblk[i][0] = pord[i]; pmap[i][0] = pblk[i];
            *(uint32_t *)(pbrain[i] + 0x39C) = 0x1000; *(int32_t *)(pbrain[i] + 0x88) = 1;
            *(void **)(pbrain[i] + 0x70) = pmap[i]; *(uint64_t *)(pbrain[i] + 0x78) = 1; *(uint64_t *)(pbrain[i] + 0x80) = 0;
            *(uint8_t **)(pu[i]->obj + 0xDC8) = pbrain[i];
        }
        f_clock += 100000;
        melee_known(pb.obj);
        for (int i = 0; i < 3; i++) known_note(pu[i]->obj, f_clock);
        uint32_t pf0 = st_poll_fight, pd0 = st_poll_draw, pn0 = st_poll_unknown;
        order_poll(man.obj, f_clock);
        /* 0.7.19: pc (unknown) gets the blind draw: draws = known (pb) + blind (pc) */
        int q1 = st_poll_fight == pf0 + 1, q2 = st_poll_draw == pd0 + 2, q3 = st_poll_unknown == pn0 + 1 && unit_of(pc.obj, 0)->blind_ms;
        order_poll(man.obj, f_clock + 10);                                               /* inside PollMs: nothing */
        int q4 = st_poll_fight == pf0 + 1 && st_poll_draw == pd0 + 2;
        order_poll(man.obj, f_clock + cfg_blind_ms + 1);                                 /* blind draw judged: nothing in hand -> no melee */
        unit_t *bs = unit_of(pc.obj, 0);
        int q6 = bs && !bs->blind_ms && bs->nomelee_until && !has_melee(pc.obj);
        *(float *)(enemy.obj + 0x74) = 300.0f;                                           /* enemy out of fight range */
        order_poll(man.obj, f_clock + cfg_blind_ms + 1000);
        int q5 = st_poll_draw == pd0 + 2;
        /* 0.7.22: the dll's own tick (no hook call needed) + the wanted fight: pb's knife comes into his hand -> fight order */
        *(float *)(enemy.obj + 0x74) = 40.0f;
        fake_vec(pb.obj + cfg_enttags, pb.tags, "faction_sm", "has_melee_weapon", NULL);
        f_clock += cfg_blind_ms + 4000; g_sim_tid = GetCurrentThreadId(); g_tick_wall = 0;   /* 4 s after the last poll's want refresh */
        LONG tk0 = st_ticks; uint32_t wf0 = st_want_fight, cq9 = st_charge_q;
        ms_tick();
        int t1 = st_ticks == tk0 + 1 && st_want_fight == wf0 + 1 && st_charge_q > cq9;
        g_tick_wall = 0; ms_tick();                                                      /* clock did not advance: no second tick */
        int t2 = st_ticks == tk0 + 1;
        g_sim_tid = GetCurrentThreadId() + 1; f_clock += 500; g_tick_wall = 0; ms_tick(); /* not the engine's thread: nothing */
        int t3 = st_ticks == tk0 + 1 && st_tick_wrongthread == 1;
        g_sim_tid = 0;
        printf("own tick: tick+wanted fight %d paused %d wrong thread %d\n", t1, t2, t3);
        if (!(t1 && t2 && t3)) q1 = 0;
        /* 0.7.24 fight-range stance: an idle unit with a knife on the belt and a known hostile at 40 -> draw + wanted fight; a
         * friend at 40 does nothing; knife still not in hand after EscalateMs -> fight order anyway */
        {
            static fake_t px, py; cfg_prox_on = 1; cfg_esc_ms = 1500;
            memset(&px, 0, sizeof px); px.obj[0x30] = 6; fake_vec(px.obj + cfg_enttags, px.tags, "faction_sm", NULL, NULL);
            memset(&py, 0, sizeof py); py.obj[0x30] = 6; py.obj[0xDA8] = 7; fake_vec(py.obj + cfg_enttags, py.tags, "faction_ig", NULL, NULL);
            *(float *)(py.obj + 0x78) = 2000.0f;                                         /* owner 7, far from everyone, hostile to nobody */
            *(float *)(px.obj + 0x78) = 30.0f;                                           /* px: 30 north of the origin, enemy 40 east of it = 50 away */
            f_clock += 20000; known_note(px.obj, f_clock); known_note(py.obj, f_clock); known_note(enemy.obj, f_clock); melee_known(px.obj);
            int w0 = 0, w1 = 0, wy = 0;
            for (int i = 0; i < NWANT; i++) if (g_want[i].used && g_want[i].unit == px.obj) w0 = 1;
            g_poll_last = 0; order_poll(NULL, f_clock);
            for (int i = 0; i < NWANT; i++) { if (g_want[i].used && g_want[i].unit == px.obj && g_want[i].tgt == enemy.obj) w1 = 1; if (g_want[i].used && g_want[i].unit == py.obj) wy = 1; }
            uint32_t e0 = st_want_esc; g_poll_last = 0; order_poll(NULL, f_clock + 1600);
            int x3 = 0;                                                                  /* (the enemy, idle with px in his range, escalates too) */
            for (int i = 0; i < NWANT; i++) if (g_want[i].used && g_want[i].unit == px.obj && g_want[i].esc) x3 = st_want_esc > e0;
            printf("fight-range stance: draw+want %d friend-ignored %d escalated %d\n", !w0 && w1, !wy, x3);
            if (w0 || !w1 || wy || !x3) q1 = 0;
            {   /* gem_melee 0.1.30: owners 3 and 4 marked hostile (a poisoned pair), the engine says allies: no draw / want; without the
                 * engine test the old rule picks the ally (the reported bug) */
                static fake_t fa, fb; memset(&fa, 0, sizeof fa); memset(&fb, 0, sizeof fb);
                fa.obj[0x30] = 6; fa.obj[0xDA8] = 3; fake_vec(fa.obj + cfg_enttags, fa.tags, "faction_sm", NULL, NULL);
                fb.obj[0x30] = 6; fb.obj[0xDA8] = 4; fake_vec(fb.obj + cfg_enttags, fb.tags, "faction_sm", NULL, NULL);
                *(float *)(fa.obj + 0x74) = 9000.0f; *(float *)(fa.obj + 0x78) = 9000.0f; *(float *)(fb.obj + 0x74) = 9030.0f; *(float *)(fb.obj + 0x78) = 9000.0f;
                hostile_set(3, 4); f_clock += 20000; known_note(fa.obj, f_clock); known_note(fb.obj, f_clock); melee_known(fa.obj); melee_known(fb.obj);
                uint8_t (*svr)(void *, void *) = core_not_ally; core_not_ally = t_rel_ally34; LONG fr0 = st_friend;
                g_poll_last = 0; order_poll(NULL, f_clock);
                int fw = 0, ow = 0;
                for (int i = 0; i < NWANT; i++) if (g_want[i].used && (g_want[i].unit == fa.obj || g_want[i].unit == fb.obj)) fw = 1;
                int frf = st_friend > fr0, pq = is_friend(fa.obj, fb.obj, NULL) && !is_friend(fa.obj, enemy.obj, NULL);
                core_not_ally = NULL; g_poll_last = 0; order_poll(NULL, f_clock + 100);
                for (int i = 0; i < NWANT; i++) if (g_want[i].used && g_want[i].unit == fa.obj && g_want[i].tgt == fb.obj) ow = 1;
                core_not_ally = svr; want_drop(fa.obj); want_drop(fb.obj);
                fprintf(stderr, "gem_melee 0.1.30 ally by engine relation: no draw / want %d, refusals counted %d, pair test %d, old rule picks the ally %d\n", !fw, frf, pq, ow);   /* 0.1.31: on stderr (parity P-2 compares stdout with the 0.7.42 reference) */
                if (fw || !frf || !pq || !ow) q1 = 0;
            }
            /* 0.7.26: knife in hand from the dll, nobody in fight range for HoldMs -> the gun is asked for; melee stance: never */
            static fake_t pg; memset(&pg, 0, sizeof pg); pg.obj[0x30] = 6; fake_vec(pg.obj + cfg_enttags, pg.tags, "faction_sm", "has_melee_weapon", NULL);
            *(float *)(pg.obj + 0x78) = -3000.0f;                                        /* far from everyone */
            known_note(pg.obj, f_clock); unit_t *gs = unit_of(pg.obj, 1); snprintf(gs->gun, sizeof gs->gun, "sm_bolter"); gs->fr_ms = f_clock;
            uint32_t g0 = st_gun_try; g_poll_last = 0; order_poll(NULL, f_clock + 100);
            int y1 = st_gun_try == g0;                                                   /* an enemy was in range 100 ms ago: not yet */
            g_poll_last = 0; order_poll(NULL, f_clock + cfg_ad_hold + 200);
            int y2 = st_gun_try == g0 + 1;
            f_clock += 90000; unit_t *gs2 = unit_of(pg.obj, 0);
            int y3 = gs2 == gs && !strcmp(gs2->gun, "sm_bolter");                        /* state survives a quiet minute and a half */
            /* 0.7.27: knife in hand from the dll, enemy at 130 (beyond Distance 100, inside x1.5): stays in melee, no gun yet */
            *(float *)(pg.obj + 0x74) = *(float *)(enemy.obj + 0x74); *(float *)(pg.obj + 0x78) = 130.0f;
            uint32_t g1 = st_gun_try; int y4 = 0; g_poll_last = 0; order_poll(NULL, f_clock);
            for (int i = 0; i < NPEND; i++) if (g_pend[i].used && g_pend[i].unit == pg.obj) y4 = st_gun_try == g1;
            *(float *)(pg.obj + 0x78) = 170.0f; f_clock += 10000; g_poll_last = 0; order_poll(NULL, f_clock);   /* at 170: out, the gun is asked for */
            int y5 = st_gun_try == g1 + 1;
            printf("back to the gun: held %d asked %d state kept %d | range edge: stays at 130 %d leaves at 170 %d\n", y1, y2, y3, y4, y5);
            {   /* 0.1.51: the swap back keeps auto_drawn while the blade is in hand; an enemy he cannot get at does not keep it there */
                gs2->auto_drawn = 1; f_clock += 10000; g_poll_last = 0; uint32_t g2 = st_gun_try; order_poll(NULL, f_clock);
                int z1 = st_gun_try == g2 + 1 && gs2->auto_drawn == 1;
                *(float *)(pg.obj + 0x78) = 90.0f; f_clock += 10000; g_poll_last = 0; g2 = st_gun_try; order_poll(NULL, f_clock); int z2 = st_gun_try == g2;      /* in range: the blade stays */
                give_up(gs2, f_clock); f_clock += 5000; g_poll_last = 0; order_poll(NULL, f_clock); int z3 = st_gun_try == g2 + 1;              /* cannot be reached: the gun */
                int z4 = gave_up(pg.obj, f_clock) && !gave_up(enemy.obj, f_clock) && !gave_up(pg.obj, f_clock + NOREACH_MS); gs2->nr_until = gs2->gb_ms = 0; g_gb = 0;
                {   /* 0.1.53: the only enemy near is downed, no tag on him (AI-owned): the gun; stunned: still an enemy */
                    static uint8_t ab[0x40], vb[0x200]; vs_off_t gv = g_vs; void *k = *(void **)(enemy.obj + 0x578); memset(vb, 0, sizeof vb);
                    g_vs.act = 0x578; g_vs.vit = 0x18; g_vs.st = 0x174; g_vs.mask = 3; *(void **)(ab + 0x18) = vb; *(void **)(enemy.obj + 0x578) = ab;
                    vb[0x174] = 2; f_clock += 10000; g_poll_last = 0; g2 = st_gun_try; order_poll(NULL, f_clock); int w1 = st_gun_try == g2 && !is_down(enemy.obj);
                    vb[0x174] = 6; f_clock += 10000; g_poll_last = 0; g2 = st_gun_try; order_poll(NULL, f_clock); int w2 = st_gun_try == g2 + 1 && is_down(enemy.obj);
                    *(void **)(enemy.obj + 0x578) = k; g_vs = gv;
                    fprintf(stderr, "0.1.53 downed enemy without the tag: stunned kept %d downed left %d -> %s\n", w1, w2, w1 && w2 ? "OK" : "FAIL"); if (!(w1 && w2)) q1 = 0;
                }
                fprintf(stderr, "0.1.51 back to the gun: far charge blocked %d in range kept %d no way to him %d memory %d -> %s\n", z1, z2, z3, z4, z1 && z2 && z3 && z4 ? "OK" : "FAIL");
                if (!(z1 && z2 && z3 && z4)) q1 = 0;
            }
            if (!(y1 && y2 && y3 && y4 && y5)) q1 = 0;
            cfg_prox_on = 0; cfg_esc_ms = 0;
        }
        *(float *)(enemy.obj + 0x74) = 0.0f; g_vt_attack = NULL;
        for (int i = 0; i < 3; i++) *(uint8_t **)(pu[i]->obj + 0xDC8) = NULL;
        printf("order poll: fight %d draw %d blind %d interval %d far %d blind-judged %d\n", q1, q2, q3, q4, q5, q6);
        int ok = p0 && p1 && p2 && p3 && p4 && p5 && p6 && p7 && p8 && p9 && p10 && f1 && f2 && f3 && f4 && f5 && f6 && o1 && o2 && o3 && o4
              && q1 && q2 && q3 && q4 && q5 && q6;
        printf("order picks: probe %d melee+fight %d jetpack-skip %d far %d\n", o1, o2, o3, o4);
        printf("fight range: no-probe %d probe %d gun-refused %d melee-found %d no-reprobe %d probe2 %d refused2 %d none %d gun-kept %d no-melee-wait %d reprobe %d | fight queued %d ordered %d cooldown %d running %d other %d off %d -> %s\n",
               p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, f1, f2, f3, f4, f5, f6, ok ? "OK" : "FAIL");
        if (!ok) fails++;
    }
    {   /* 0.7.33 stale refs: listed -> alive and unlinked as before; not listed / broken list -> gone, zeroed before RefDtor */
        static fake_t re; memset(&re, 0, sizeof re);
        static uint8_t rlist[0x40]; __attribute__((aligned(16))) static uint8_t rr[REFSZ];
        memset(rlist, 0, sizeof rlist); memset(rr, 0, sizeof rr);
        g_reflist_off = 0x198;
        *(uint32_t *)(rr + 8) = 1; *(void **)(rr + 0x18) = re.obj;
        *(void **)(rlist + 0x18) = rr;                                       /* second entry names the ref */
        *(void **)(re.obj + 0x198 + 8) = rlist; *(void **)(re.obj + 0x198 + 0x10) = rlist + 0x20;
        uint32_t s0 = st_ref_stale;
        int r1 = ref_ent(rr) == re.obj;
        ref_free(rr); int r2 = st_ref_stale == s0 && *(void **)(rr + 0x18) == re.obj;        /* listed: left to RefDtor */
        int r1b = ref_ent(rr) == re.obj;
        *(void **)(rlist + 0x18) = NULL;
        int r3a = ref_ent(rr) == re.obj;                                     /* same clock value: the kept answer */
        f_clock++;
        int r3 = r1b && r3a && ref_ent(rr) == NULL;                          /* next clock value: entry gone */
        *(void **)(re.obj + 0x198 + 8) = (void *)GetModuleHandleA(NULL); *(void **)(re.obj + 0x198 + 0x10) = NULL;   /* the crash: begin in the image, end 0 */
        f_clock++;
        int r4 = ref_ent(rr) == NULL;
        ref_free(rr); int r5 = st_ref_stale == s0 + 1 && *(void **)(rr + 0x18) == NULL && *(uint32_t *)(rr + 8) == 0;
        *(void **)(rr + 0x18) = (void *)(uintptr_t)0x10; *(uint32_t *)(rr + 8) = 1;          /* entity memory unmapped */
        f_clock++;
        int r6 = ref_ent(rr) == NULL;
        g_reflist_off = 0; int r7 = ref_ent(rr) == (void *)(uintptr_t)0x10;                  /* offset unknown: no check, as 0.7.32 */
        printf("stale refs: listed %d kept %d unlisted %d broken-list %d zeroed %d unmapped %d check-off %d -> %s\n",
               r1, r2, r3, r4, r5, r6, r7, r1 && r2 && r3 && r4 && r5 && r6 && r7 ? "OK" : "FAIL");
        if (!(r1 && r2 && r3 && r4 && r5 && r6 && r7)) fails++;
    }
    {   /* 0.7.35 self-test: fast pass, known-units cache, client gate, queues left to the tick */
        static fake_t fu, fv; static uint8_t tf[0x40];
        memset(&fu, 0, sizeof fu); fu.obj[0x30] = 6; fake_vec(fu.obj + cfg_enttags, fu.tags, "faction_ig", NULL, NULL);
        memset(&fv, 0, sizeof fv); fv.obj[0x30] = 6; fake_vec(fv.obj + cfg_enttags, fv.tags, "faction_ig", NULL, NULL);
        memset(tf, 0, sizeof tf); *(void **)(tf + 0x18) = enemy.obj; *(float *)(tf + 0x28) = 40.0f;
        uint8_t cx[0x20] = { 0 }; *(void **)cx = bolter.obj; *(void **)(cx + 8) = fu.obj; *(void **)(cx + 0x10) = tf;
        g_clock = &f_clock; f_clock += 100000;
        unit_t *us = unit_of(fu.obj, 1); us->nomelee_until = f_clock + 20000;
        LONG fa = st_fast; uint32_t pr = st_probe;
        int q1 = ms_hook(cx) == (void *)0x1234 && st_fast == fa + 1 && st_probe == pr;      /* known "no melee": engine's choice, no probe */
        *(void **)cx = sword.obj;
        int q2 = ms_hook(cx) != NULL && st_fast == fa + 1 && unit_of(fu.obj, 1)->nomelee_until == 0;   /* melee ammo: full path, learnt */
        *(void **)cx = bolter.obj; ms_hook(cx);
        int q3 = st_fast == fa + 1;                                                          /* carries melee now: never fast */
        cfg_kcache = 0; us = unit_of(fv.obj, 1); us->nomelee_until = f_clock + 20000; *(void **)(cx + 8) = fv.obj;
        ms_hook(cx); int q4 = st_fast == fa + 1;                                             /* FastPass=0: full path */
        cfg_kcache = 1;
        /* known-units cache */
        f_clock += 1000; known_note(fu.obj, f_clock);
        int ks = -1; for (int i = 0; i < NKNOWN; i++) if (g_known[i].used && g_known[i].unit == fu.obj) ks = i;
        int k1 = ks >= 0;
        if (ks >= 0) { ref_free(g_known[ks].ref); g_known[ks].used = 0; }
        known_note(fu.obj, f_clock + 10);
        int k2 = 1; for (int i = 0; i < NKNOWN; i++) if (g_known[i].used && g_known[i].unit == fu.obj) k2 = 0;   /* inside KCACHE_MS: not looked up */
        known_note(fu.obj, f_clock + KCACHE_MS);
        int k3 = 0; for (int i = 0; i < NKNOWN; i++) if (g_known[i].used && g_known[i].unit == fu.obj) k3 = 1;   /* after it: noted again */
        /* client gate: no weapon pick seen in this process -> the tick does nothing */
        LONG all0 = g_gate_open, tk0 = st_ticks, gt0 = st_tick_gated;
        cfg_tick_on = 1; g_sim_tid = GetCurrentThreadId(); f_clock += 1000;
        g_gate_open = 0; g_tick_wall = 0; g_tick_clock = 0;
        ms_tick(); int g1 = st_ticks == tk0 && st_tick_gated == gt0 + 1;
        g_gate_open = 1; g_tick_wall = 0;
        ms_tick(); int g2 = st_ticks == tk0 + 1;
        g_gate_open = all0;
        /* with the quant hook in, a scan pick leaves the charge queue to the tick; without it the hook flushes as before */
        memset(g_pend, 0, sizeof g_pend);
        pend_push(fu.obj, enemy.obj, 40.0f, 0, 0, f_clock);
        int pi = -1; for (int i = 0; i < NPEND; i++) if (g_pend[i].used && g_pend[i].unit == fu.obj) pi = i;
        g_scan_lo = (uint8_t *)1; g_scan_hi = (uint8_t *)(~(uintptr_t)0);                    /* every call counts as "from the scan" */
        *(void **)(cx + 8) = fv.obj; f_clock += 50;
        g_frame_state = 1; ms_hook(cx);
        int t1 = pi >= 0 && g_pend[pi].used;                                                 /* ticking: still queued */
        g_frame_state = 2; f_clock += 50; ms_hook(cx);
        int t2 = pi >= 0 && !g_pend[pi].used;                                                /* no quant hook: flushed from the scan */
        g_frame_state = 0; g_scan_lo = g_scan_hi = NULL;
        int ok35 = q1 && q2 && q3 && q4 && k1 && k2 && k3 && g1 && g2 && t1 && t2;
        printf("0.7.35: fast %d learn %d not-fast %d off %d | cache add %d hit %d expire %d | gate closed %d open %d | queue kept %d flushed %d -> %s\n",
               q1, q2, q3, q4, k1, k2, k3, g1, g2, t1, t2, ok35 ? "OK" : "FAIL");
        if (!ok35) fails++;
    }
    {   /* 0.1.42 self-test: 600 units in runs of the engine's human spacing (0x1510), four allocation blocks: no living unit may lose its record */
        static unit_t sv[NUNIT]; static last_t svl[NLAST]; static seen_t svs[NSEEN];
        memcpy(sv, g_unit, sizeof sv); memcpy(svl, g_last, sizeof svl); memcpy(svs, g_seen, sizeof svs);
        memset(g_unit, 0, sizeof g_unit); memset(g_last, 0, sizeof g_last); memset(g_seen, 0, sizeof g_seen);
        static const uintptr_t blk[4] = { 0x48D22A470u, 0x5259E7000u, 0x48D800B40u, 0x52C0017F0u };
        int lost = 0, lostl = 0, losts = 0; uint32_t c0 = f_clock;
        for (int pass = 0; pass < 3; pass++, f_clock += 300)
            for (int i = 0; i < 600; i++) {
                const void *u = (const void *)(blk[i & 3] + (uintptr_t)(i >> 2) * 0x1510u);
                unit_t *a = unit_of(u, 1); last_t *l = last_of(u, 1);
                if (!pass) { a->ad_draw_ms = 1000u + (uint32_t)i; l->stalls = i + 1; l->ms = f_clock; }
                else { lost += a->ad_draw_ms != 1000u + (uint32_t)i; lostl += l->stalls != i + 1; losts += !carries_melee(u); }
                melee_seen(u);
            }
        f_clock = c0;
        memcpy(g_unit, sv, sizeof sv); memcpy(g_last, svl, sizeof svl); memcpy(g_seen, svs, sizeof svs);
        printf("0.1.42: 600 units: unit records lost %d, charge records lost %d, melee-seen lost %d -> %s\n", lost, lostl, losts, lost || lostl || losts ? "FAIL" : "OK");
        if (lost || lostl || losts) fails++;
    }
    {   /* 0.1.43 self-test: a new unit at a dead one's address starts clean; an order is the dll's only with the same class and unit */
        static fake_t ru; static uint8_t ro[0x100];
        memset(&ru, 0, sizeof ru); ru.obj[0x30] = 6; *(uint32_t *)(ru.obj + 0xC0) = 901;
        reuse_check(ru.obj);
        unit_of(ru.obj, 1)->ad_draw_ms = 77; last_of(ru.obj, 1)->stalls = 5; melee_seen(ru.obj);
        reuse_check(ru.obj);
        int r1 = unit_of(ru.obj, 0) && unit_of(ru.obj, 0)->ad_draw_ms == 77 && last_of(ru.obj, 0)->stalls == 5 && carries_melee(ru.obj);
        *(uint32_t *)(ru.obj + 0xC0) = 902; reuse_check(ru.obj);
        int r2 = !unit_of(ru.obj, 0) && !last_of(ru.obj, 0) && !carries_melee(ru.obj);
        *(void **)ro = (void *)0x7171; mine_add(ru.obj, ro, order_vt(ro));
        int r3 = is_mine(ru.obj, ro) && !is_mine(ru.obj + 8, ro);
        *(void **)ro = (void *)0x7272; int r4 = !is_mine(ru.obj, ro);
        printf("0.1.43: same unit keeps its records %d, new unit at the address starts clean %d, own order %d, other class there %d -> %s\n", r1, r2, r3, r4, r1 && r2 && r3 && r4 ? "OK" : "FAIL");
        if (!(r1 && r2 && r3 && r4)) fails++;
    }
    {   /* 0.1.42 self-test: the client gate closes with a new battle and opens with its first weapon pick */
        LONG go0 = g_gate_open; g_gate_open = 0; int c1 = cfg_gate && !g_gate_open;
        g_gate_open = 1; int c2 = !(cfg_gate && !g_gate_open); g_gate_open = go0;
        DWORD me = GetCurrentThreadId(); LONG nb0 = g_frame_nbad; DWORD b0 = g_frame_bad[0];
        int f1 = !frame_bad_tid(me + 1); g_frame_bad[0] = me; g_frame_nbad = 1; int f2 = frame_bad_tid(me), f3 = !frame_bad_tid(me + 1);
        LONG st0 = g_frame_state; int t0 = cfg_tick_on; cfg_tick_on = 1; g_frame_state = 0; frame_hook_try(); int f4 = g_frame_state == 0;   /* a noted thread leaves it untried */
        g_frame_state = st0; cfg_tick_on = t0; g_frame_nbad = nb0; g_frame_bad[0] = b0;
        printf("0.1.42: gate %d %d, loading thread skipped %d %d %d %d -> %s\n", c1, c2, f1, f2, f3, f4, c1 && c2 && f1 && f2 && f3 && f4 ? "OK" : "FAIL");
        if (!(c1 && c2 && f1 && f2 && f3 && f4)) fails++;
    }
    {   /* 0.7.36 self-test: PlayerUnits=0 - a human player's unit is not probed / swapped on the order-pick path or by the poll */
        static fake_t pw; static uint8_t pwb[0x400], tw[0x40];
        memset(&pw, 0, sizeof pw); pw.obj[0x30] = 6; fake_vec(pw.obj + cfg_enttags, pw.tags, "faction_sm", NULL, NULL);
        memset(pwb, 0, sizeof pwb); pwb[0x398] = 1; *(uint8_t **)(pw.obj + 0xDC8) = pwb;      /* brain control = user */
        memset(tw, 0, sizeof tw); *(void **)(tw + 0x18) = enemy.obj; *(float *)(tw + 0x28) = 40.0f;
        uint8_t cw[0x20] = { 0 }; *(void **)cw = bolter.obj; *(void **)(cw + 8) = pw.obj; *(void **)(cw + 0x10) = tw;
        g_clock = &f_clock; f_clock += 100000;
        int sv = cfg_ad_player; uint32_t pr0 = st_probe, pp0 = st_poll_player;
        cfg_ad_player = 0;
        int w1 = ms_hook(cw) == (void *)0x1234 && st_probe == pr0;                           /* enemy at 2 m: gun passes, no probe */
        cfg_poll_on = 1; cfg_ad_on = 1; g_poll_last = 0; known_note(pw.obj, f_clock);
        if (!g_vt_attack) g_vt_attack = (void **)0x7777;
        order_poll(NULL, f_clock);
        int w2 = st_poll_player == pp0 + 1 && !unit_of(pw.obj, 1)->blind_ms && !unit_of(pw.obj, 1)->ad_until;   /* poll: listed, left alone */
        cfg_ad_player = 1; f_clock += 10000;
        int w3 = ms_hook(cw) == NULL && st_probe == pr0 + 1;                                 /* PlayerUnits=1: probed as before */
        cfg_ad_player = sv;
        printf("0.7.36: player unit pick left alone %d, poll left alone %d, PlayerUnits=1 probes %d -> %s\n", w1, w2, w3, w1 && w2 && w3 ? "OK" : "FAIL");
        if (!(w1 && w2 && w3)) fails++;
    }
    {   /* 0.7.37 self-test: the new-mission wipe unlinks a ref its entity still lists and drops a stale one without RefDtor's unlink */
        static fake_t fe; memset(&fe, 0, sizeof fe);
        static uint8_t fl[0x40]; memset(fl, 0, sizeof fl);
        memset(g_known, 0, sizeof g_known); memset(g_pend, 0, sizeof g_pend); memset(g_last, 0, sizeof g_last);   /* earlier cases' leftovers */
        memset(g_dpend, 0, sizeof g_dpend); memset(g_want, 0, sizeof g_want);
        g_reflist_off = 0x198;
        uint8_t *ra = g_known[3].ref, *rb = g_known[7].ref;
        *(void **)ra = g_refvt; *(uint32_t *)(ra + 8) = 1; *(void **)(ra + 0x18) = fe.obj; g_known[3].used = 1;    /* listed */
        *(void **)rb = g_refvt; *(uint32_t *)(rb + 8) = 1; *(void **)(rb + 0x18) = fe.obj; g_known[7].used = 1;    /* not listed */
        *(void **)(fl + 0x18) = ra;
        *(void **)(fe.obj + 0x198 + 8) = fl; *(void **)(fe.obj + 0x198 + 0x10) = fl + 0x20;
        uint32_t n0 = st_flush_refs, s0 = st_ref_stale;
        g_epoch_last = 0; log_epoch(900000); log_epoch(1000);
        int z = 1; for (size_t i = 0; i < sizeof g_known; i++) if (((uint8_t *)g_known)[i]) z = 0;
        int m1 = st_flush_refs == n0 + 2, m2 = st_ref_stale == s0 + 1;
        g_known[3].used = 1; g_reflist_off = 0; n0 = st_flush_refs;
        g_epoch_last = 0; log_epoch(900000); log_epoch(1000);
        int m3 = st_flush_refs == n0 && !g_known[3].used;                                    /* offset unknown: plain wipe, as 0.7.36 */
        g_epoch_last = 0;
        printf("0.7.37: mission wipe released 2 refs %d, 1 stale %d, table clear %d, no list offset = plain wipe %d -> %s\n", m1, m2, z, m3, m1 && m2 && z && m3 ? "OK" : "FAIL");
        if (!(m1 && m2 && z && m3)) fails++;
    }
    {   /* 0.7.42 self-test: AutoMeleeTag=melee_infantry - only units in melee stance or tagged melee_infantry are ever switched to melee
         * (a) untagged AI unit: knife refused vs infantry / vehicle / an ordered vehicle, guns pass, nothing started or issued
         * (b) melee_infantry: 0.7.41 results (engine's choice, zerg, probe)   (c) stance: melee   (d) AutoMeleeTag empty: 0.7.41
         * (e) review: a list, and the cache sees a tag change under one clock value. The full 0.7.41 suite with the rule on: --amtag */
        static fake_t na, nh, mi, mz, mp, sn, nd, ne, hid, cr, mc, nv;
        static uint8_t tn[0x40], tv[0x40], th[0x40], nbrain[0x400], nord[0x100], zbrain[0x400], mcomp[0x80], ftc[0x400];
        static void *nblk[2], *nmap[1]; uint8_t cx[0x20];
        fake_t *hu[] = { &na, &nh, &mi, &mz, &mp, &sn, &nd, &ne, &hid, &cr, &mc };
        for (size_t i = 0; i < sizeof hu / sizeof hu[0]; i++) { memset(hu[i], 0, sizeof *hu[i]); hu[i]->obj[0x30] = 6; }
        fake_vec(na.obj + cfg_enttags, na.tags, "faction_csm", NULL, NULL);                      /* Black Legion bolter marine, knife on the belt */
        fake_vec(nh.obj + cfg_enttags, nh.tags, "faction_csm", "has_melee_weapon", NULL);        /* the same with the knife in hand */
        fake_vec(mi.obj + cfg_enttags, mi.tags, "faction_csm", "Melee_Infantry", NULL);
        fake_vec(mz.obj + cfg_enttags, mz.tags, "melee_infantry", "has_melee_weapon", NULL);
        fake_vec(mp.obj + cfg_enttags, mp.tags, "faction_csm", "melee_infantry", NULL);
        fake_vec(sn.obj + cfg_enttags, sn.tags, "faction_csm", "melee_stance", NULL);
        fake_vec(nd.obj + cfg_enttags, nd.tags, "faction_csm", NULL, NULL);
        fake_vec(ne.obj + cfg_enttags, ne.tags, "faction_csm", NULL, NULL);
        fake_vec(hid.obj + cfg_enttags, hid.tags, "hidden", NULL, NULL); hid.obj[0xDA8] = 1;     /* an IgnoreTargetTags enemy */
        fake_vec(cr.obj + cfg_enttags, cr.tags, "faction_csm", NULL, NULL); *(uint32_t *)(cr.obj + 0x1C0) = 1u << 28;   /* crew */
        fake_vec(mc.obj + cfg_enttags, mc.tags, "faction_csm", NULL, NULL); *(void **)(mc.obj + 0xDE0) = mcomp; *(void **)(mc.obj + 0xDD8) = mcomp;
        memset(zbrain, 0, sizeof zbrain); *(uint8_t **)(mz.obj + 0xDC8) = zbrain;               /* AI brain: zerg skips a player's units */
        memset(&nv, 0, sizeof nv); nv.obj[0x30] = 2; nv.obj[0xDA8] = 1;                          /* the hostile dreadnought */
        memset(tn, 0, sizeof tn); *(void **)(tn + 0x18) = enemy.obj; *(float *)(tn + 0x28) = 40.0f;   /* enemy infantry 2 m out */
        memset(tv, 0, sizeof tv); *(void **)(tv + 0x18) = nv.obj; *(float *)(tv + 0x28) = 60.0f;
        memset(th, 0, sizeof th); *(void **)(th + 0x18) = hid.obj; *(float *)(th + 0x28) = 40.0f;
        strcpy(cfg_amtag, "melee_infantry"); init_tag();
        g_clock = &f_clock; f_clock += 100000; g_ismanual = NULL; g_mgr = NULL; g_vt_attack = NULL; g_vt_fight = NULL; cfg_ghost = 0;
        cfg_probe_on = 1; cfg_fight_on = 1; cfg_charge = 1; cfg_ad_on = 1; cfg_veh_on = 1; cfg_poll_on = 1; cfg_ad_player = 0; cfg_kcache = 1;
        memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_want, 0, sizeof g_want); memset(g_known, 0, sizeof g_known);
        /* (a) */
        LONG n0 = st_nomm, fa0 = st_fast; uint32_t pr0 = st_probe;
        int a1 = ms_decide(t42_ctx(cx, &sword, &na, tn)) == REJECT && st_nomm == n0 + 1 && !carries_melee(na.obj);   /* knife vs infantry */
        int a2 = ms_decide(t42_ctx(cx, &hvy, &na, tv)) == REJECT;                                  /* vs the dreadnought */
        g_vt_attack = (void **)0x7777;                                                              /* ordered onto it (front order, not the dll's) */
        memset(nord, 0, sizeof nord); *(void **)nord = (void *)0x7777; *(uint32_t *)(nord + 0x48) = 1; *(void **)(nord + 0x58) = nv.obj;
        nblk[0] = nord; nmap[0] = nblk; memset(nbrain, 0, sizeof nbrain);
        *(uint32_t *)(nbrain + 0x39C) = 0x1000; *(int32_t *)(nbrain + 0x88) = 1;
        *(void **)(nbrain + 0x70) = nmap; *(uint64_t *)(nbrain + 0x78) = 1; *(uint64_t *)(nbrain + 0x80) = 0;
        *(uint8_t **)(na.obj + 0xDC8) = nbrain;
        int a3 = veh_ordered(na.obj, nv.obj) && ms_decide(t42_ctx(cx, &hvy, &na, tv)) == REJECT;
        int a4 = ms_decide(t42_ctx(cx, &bolter, &na, tn)) == PASS;                                 /* gun: the engine's choice */
        unit_t *ns = unit_of(na.obj, 1); ns->probe_ms = f_clock; ns->ad_until = f_clock + 3000;    /* probe / hold left from a time it could melee */
        int a5 = ms_decide(t42_ctx(cx, &bolter, &na, tn)) == PASS && ms_decide(t42_ctx(cx, &sword, &na, tn)) == REJECT;
        ns->probe_ms = 0; ns->ad_until = 0;
        scan_note(t42_ctx(cx, &bolter, &na, tn)); scan_note(t42_ctx(cx, &sword, &na, tn));         /* enemy at 2 m: no probe, no hold, no draw */
        int dq = 0; for (int i = 0; i < NDPEND; i++) if (g_dpend[i].used && g_dpend[i].unit == na.obj) dq = 1;
        int a6 = st_probe == pr0 && !ns->probe_ms && !ns->ad_until && !dq;
        uint32_t rj0 = st_reject; n0 = st_nomm;
        int a7 = ms_hook(t42_ctx(cx, &sword, &na, tn)) == NULL && st_nomm == n0 + 1 && st_reject == rj0;   /* own counter, not "stance:" */
        int a8 = ms_hook(t42_ctx(cx, &bolter, &na, tn)) == (void *)0x1234 && st_fast == fa0 + 1 && st_probe == pr0;   /* fast pass */
        uint32_t cq0 = st_charge_q, fq0 = st_fight_q;
        charge_note(t42_ctx(cx, &sword, &nh, tn), 1, 0);                                            /* knife in hand, enemy at 2 m */
        int a9 = st_charge_q == cq0 && st_fight_q == fq0 && ms_decide(t42_ctx(cx, &sword, &nh, tn)) == REJECT;
        pend_push(nh.obj, enemy.obj, 40.0f, 0, 0, f_clock);                                         /* queued while it could melee */
        int o0 = f_orders; uint32_t dr0 = st_charge_drop; f_clock += 50; charge_flush(NULL);
        int a10 = f_orders == o0 && st_charge_drop == dr0 + 1;
        g_melee_tc = ftc; g_takeitem = (takeitem_t)f_take;
        int dq1 = dpend_push(na.obj, unit_of(na.obj, 1), f_clock);
        o0 = f_orders; uint32_t ad0 = st_ad_draw; f_clock += 50; autodraw_flush(NULL);
        dq = 0; for (int i = 0; i < NDPEND; i++) if (g_dpend[i].used && g_dpend[i].unit == na.obj) dq = 1;
        int a11 = dq1 && !dq && f_orders == o0 && st_ad_draw == ad0;
        want_add(na.obj, enemy.obj, f_clock);
        uint32_t wf0 = st_want_fight; cq0 = st_charge_q; f_clock += 50; want_poll(NULL, f_clock);
        int wq = 0; for (int i = 0; i < NWANT; i++) if (g_want[i].used && g_want[i].unit == na.obj) wq = 1;
        int a12 = !wq && st_want_fight == wf0 && st_charge_q == cq0 && !ns->ad_until;
        *(void **)(nord + 0x58) = enemy.obj; *(float *)(enemy.obj + 0x74) = 40.0f;                  /* attack order on infantry 2 m away */
        g_poll_last = 0; known_note(na.obj, f_clock);
        uint32_t pn0 = st_poll_nomm, pd0 = st_poll_draw, pf0 = st_poll_fight; cq0 = st_charge_q;
        order_poll(NULL, f_clock);
        wq = 0; for (int i = 0; i < NWANT; i++) if (g_want[i].used && g_want[i].unit == na.obj) wq = 1;
        dq = 0; for (int i = 0; i < NDPEND; i++) if (g_dpend[i].used && g_dpend[i].unit == na.obj) dq = 1;
        int a13 = st_poll_nomm > pn0 && st_poll_draw == pd0 && st_poll_fight == pf0 && st_charge_q == cq0 && !wq && !dq && !ns->ad_until && !ns->blind_ms;
        n0 = st_nomm;
        int a14 = ms_hook(t42_ctx(cx, &sword, &na, th)) == NULL && st_nomm == n0 + 1 && ms_hook(t42_ctx(cx, &bolter, &na, th)) == (void *)0x1234;
        int a15 = ms_decide(t42_ctx(cx, &sword, &cr, tn)) == PASS;                                  /* crew: as before */
        g_ismanual = (ismanual_t)f_manual; f_manual_v = 1;
        int a16 = ms_decide(t42_ctx(cx, &sword, &mc, tn)) == PASS;                                  /* direct control: as before */
        f_manual_v = 0; g_ismanual = NULL;
        int oka = a1 && a2 && a3 && a4 && a5 && a6 && a7 && a8 && a9 && a10 && a11 && a12 && a13 && a14 && a15 && a16;
        printf("0.7.42 (a) untagged: knife vs infantry %d vs vehicle %d vs ordered vehicle %d | gun %d gun under old probe/hold %d | no probe/hold/draw %d | hook: knife %d gun fast %d | "
               "no charge %d queued charge dropped %d queued draw dropped %d want dropped %d poll left alone %d ignored target %d | crew %d direct control %d -> %s\n",
               a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, oka ? "OK" : "FAIL");
        /* (b) melee_infantry */
        LONG z0 = st_zerg;
        int b1 = ms_decide(t42_ctx(cx, &sword, &mi, tn)) == PASS && carries_melee(mi.obj);         /* engine's choice, melee recorded */
        int b2 = ms_decide(t42_ctx(cx, &bolter, &mi, tn)) == PASS;
        int b3 = ms_decide(t42_ctx(cx, &sword, &mz, tn)) == MELEE && ms_decide(t42_ctx(cx, &bolter, &mz, tn)) == REJECT && st_zerg == z0 + 2;
        fq0 = st_fight_q; charge_note(t42_ctx(cx, &sword, &mz, tn), 1, 1);                         /* zerg: fight order queued and issued */
        o0 = f_orders; f_clock += 50; charge_flush(NULL);
        int b4 = st_fight_q == fq0 + 1 && f_orders == o0 + 1 && f_last_unit == mz.obj;
        pr0 = st_probe; scan_note(t42_ctx(cx, &bolter, &mp, tn));
        int b5 = st_probe == pr0 + 1 && ms_decide(t42_ctx(cx, &bolter, &mp, tn)) == REJECT;        /* probed like any AI unit in 0.7.41 */
        /* (c) stance */
        int c1 = ms_decide(t42_ctx(cx, &sword, &sn, tn)) == MELEE && ms_decide(t42_ctx(cx, &bolter, &sn, tn)) == REJECT;
        int c2 = ms_decide(t42_ctx(cx, &hvy, &sn, tv)) == MELEE;
        {   /* 0.1.53: given up: no blade from the engine's own choice, guns free, also for a [Zerg] man */
            unit_t *g1 = unit_of(mi.obj, 1), *g2 = unit_of(mz.obj, 1); uint32_t a1_ = g1->ad_until, a2_ = g2->ad_until; give_up(g1, f_clock); give_up(g2, f_clock);
            int g = ms_decide(t42_ctx(cx, &sword, &mi, tn)) == REJECT && ms_decide(t42_ctx(cx, &bolter, &mi, tn)) == PASS && ms_decide(t42_ctx(cx, &sword, &mz, tn)) == REJECT && ms_decide(t42_ctx(cx, &bolter, &mz, tn)) == PASS;
            g1->nr_until = g1->gb_ms = g2->nr_until = g2->gb_ms = 0; g_gb = 0; g1->ad_until = a1_; g2->ad_until = a2_;
            g = g && ms_decide(t42_ctx(cx, &sword, &mi, tn)) == PASS && ms_decide(t42_ctx(cx, &sword, &mz, tn)) == MELEE;
            fprintf(stderr, "0.1.53 weapon choice while given up: %s\n", g ? "OK" : "FAIL"); if (!g) fails++;
        }
        {   /* 0.1.54: a human player's man outside the stance, [AutoDraw] PlayerUnits=1 */
            static fake_t pd, ph; static uint8_t pb[0x400], tf[0x40]; int sv = cfg_ad_player;
            memset(&pd, 0, sizeof pd); memset(&ph, 0, sizeof ph); memset(pb, 0, sizeof pb); pd.obj[0x30] = ph.obj[0x30] = 6; pb[0x398] = 1;
            fake_vec(pd.obj + cfg_enttags, pd.tags, "faction_ig", NULL, NULL); fake_vec(ph.obj + cfg_enttags, ph.tags, "faction_ig", "has_melee_weapon", NULL);
            *(uint8_t **)(pd.obj + 0xDC8) = *(uint8_t **)(ph.obj + 0xDC8) = pb;
            float ex = *(float *)(enemy.obj + 0x74); unit_t *ps_ = unit_of(pd.obj, 1);
#define P54_LEFT (st_probe == q0 && !ps_->ad_until && !ps_->probe_ms && !ps_->blind_ms)
            memset(tf, 0, sizeof tf); *(void **)(tf + 0x18) = enemy.obj; *(float *)(tf + 0x28) = 200.0f;     /* 10 m */
            f_clock += 5000; cfg_ad_player = 1;
            int p1 = ms_decide(t42_ctx(cx, &sword, &pd, tn)) == PASS && ms_decide(t42_ctx(cx, &bolter, &pd, tn)) == PASS;
            int p2 = ms_decide(t42_ctx(cx, &sword, &pd, tf)) == REJECT && ms_decide(t42_ctx(cx, &bolter, &pd, tf)) == PASS;
            int p3 = ms_decide(t42_ctx(cx, &sword, &pd, tv)) == REJECT && ms_decide(t42_ctx(cx, &hvy, &pd, tv)) == REJECT;
            uint32_t q0 = st_probe; scan_note(t42_ctx(cx, &bolter, &pd, tf)); int p4 = P54_LEFT && has_melee(pd.obj);        /* 10 m: left alone */
            pb[0x399] |= 1 << 2;                                                                               /* hold fire */
            scan_note(t42_ctx(cx, &bolter, &pd, tn)); int p5 = P54_LEFT && ms_decide(t42_ctx(cx, &sword, &pd, tn)) == REJECT;
            pb[0x399] = 2 << 2;                                                                                /* return fire */
            scan_note(t42_ctx(cx, &bolter, &pd, tn)); p5 = p5 && P54_LEFT && ms_decide(t42_ctx(cx, &sword, &pd, tn)) == REJECT;
            pb[0x399] = 1 << 4;                                                                                /* hold position, free to fire */
            scan_note(t42_ctx(cx, &bolter, &pd, tn)); int p6 = ps_->ad_until != 0 && ms_decide(t42_ctx(cx, &bolter, &pd, tn)) == REJECT;
            ps_->ad_until = 0;
            pb[0x399] = 0;
            /* blade in hand: 10 m off no charge, at 2 m the fight order */
            memset(g_pend, 0, sizeof g_pend); *(float *)(enemy.obj + 0x74) = 200.0f;
            uint32_t c0 = st_charge_q, h0_ = st_fight_q; charge_note(t42_ctx(cx, &sword, &ph, tf), 1, 0); int p7 = st_charge_q == c0 && st_fight_q == h0_;
            *(float *)(enemy.obj + 0x74) = 40.0f; f_clock += 5000; charge_note(t42_ctx(cx, &sword, &ph, tn), 1, 0); int p8 = st_charge_q + st_fight_q > c0 + h0_;
            memset(g_pend, 0, sizeof g_pend);
            /* put on hold fire with the dll's blade out: the gun comes back; free to fire with the enemy at 2 m: it stays */
            unit_t *hs = unit_of(ph.obj, 1); void *tc_ = g_melee_tc; takeitem_t ti_ = g_takeitem; g_takeitem = (takeitem_t)f_take; g_melee_tc = ftc;
            strcpy(hs->gun, "lasgun"); hs->gun_ms = hs->fr_ms = 0; hs->ad_until = 0; hs->ad_draw_ms = f_clock; memset(g_known, 0, sizeof g_known); known_note(ph.obj, f_clock);
            pb[0x399] = 1 << 2; uint32_t g0 = st_gun_try; f_clock += 6000; g_poll_last = 0; order_poll(NULL, f_clock); int p9 = st_gun_try == g0 + 1;
            pb[0x399] = 0; hs->gun_ms = 0; hs->fr_ms = f_clock + 6000; g0 = st_gun_try; f_clock += 6000; g_poll_last = 0; order_poll(NULL, f_clock); int p10 = st_gun_try == g0;
            hs->gun[0] = 0; memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); memset(g_dpend, 0, sizeof g_dpend); memset(g_pend, 0, sizeof g_pend);
            g_takeitem = ti_; g_melee_tc = tc_;
            /* in the stance nothing changes; PlayerUnits=0 = 0.1.53 */
            fake_vec(pd.obj + cfg_enttags, pd.tags, "faction_ig", "melee_stance", NULL); f_clock += 5000;
            int p11 = ms_decide(t42_ctx(cx, &sword, &pd, tf)) == MELEE && !pl_defend(pd.obj);
            fake_vec(pd.obj + cfg_enttags, pd.tags, "faction_ig", NULL, NULL); cfg_ad_player = 0; f_clock += 5000;
            q0 = st_probe; scan_note(t42_ctx(cx, &bolter, &pd, tn)); int p12 = P54_LEFT && ms_decide(t42_ctx(cx, &sword, &pd, tn)) == REJECT;
            cfg_ad_player = sv; *(float *)(enemy.obj + 0x74) = ex;
            int ok = p1 && p2 && p3 && p4 && p5 && p6 && p7 && p8 && p9 && p10 && p11 && p12;
            {   /* 0.1.57: sight and level */
                static fake_t ra, rb; static uint8_t sa_[0x300], sb2[0x300], qa[0x40], qb[0x40]; static uint8_t *la[1], *lb[1]; int xf = 0;
                memset(&ra, 0, sizeof ra); memset(&rb, 0, sizeof rb); memset(sa_, 0, sizeof sa_); memset(sb2, 0, sizeof sb2); memset(qa, 0, sizeof qa); memset(qb, 0, sizeof qb);
                ra.obj[0x30] = rb.obj[0x30] = 6; *(float *)(rb.obj + 0x74) = 60.0f;
                if (!can_reach0(ra.obj, rb.obj)) xf |= 1;                                                       /* no sensor on either: as before */
                *(uint8_t **)(ra.obj + 0xDD0) = sa_; *(uint8_t **)(rb.obj + 0xDD0) = sb2;
                if (can_reach0(ra.obj, rb.obj)) xf |= 2;                                                        /* nobody knows of the other */
                la[0] = qa; lb[0] = qb; *(void **)(qa + 0x18) = rb.obj; *(void **)(qb + 0x18) = ra.obj;
                *(uint8_t ***)(sa_ + 0x280) = la; *(uint8_t ***)(sa_ + 0x288) = la + 1; *(uint8_t ***)(sb2 + 0x280) = lb; *(uint8_t ***)(sb2 + 0x288) = lb + 1;
                *(uint32_t *)(qa + 0x10) = 1u << 28 | 1u << 17; if (can_reach0(ra.obj, rb.obj)) xf |= 4;        /* knows where he is, does not see him */
                *(uint32_t *)(qa + 0x10) |= 1u << 29; if (!can_reach0(ra.obj, rb.obj) || !can_reach0(rb.obj, ra.obj)) xf |= 8;
                *(uint32_t *)(qa + 0x10) = 0; *(uint32_t *)(qb + 0x10) = 1u << 29; if (!can_reach0(ra.obj, rb.obj)) xf |= 16;   /* only the other one sees */
                sb2[0x18] = 1; if (can_reach0(ra.obj, rb.obj)) xf |= 32;                                        /* a sensor that is off tells nothing */
                sb2[0x18] = 0; cfg_sight = 0; *(uint32_t *)(qb + 0x10) = 0; if (!can_reach0(ra.obj, rb.obj)) xf |= 64; cfg_sight = 1;
                *(uint32_t *)(qa + 0x10) = 1u << 29; *(float *)(ra.obj + 0x7C) = 56.0f; if (can_reach0(ra.obj, rb.obj)) xf |= 128;   /* 2.8 m up, 3 m off */
                *(float *)(ra.obj + 0x7C) = 30.0f; if (!can_reach0(ra.obj, rb.obj)) xf |= 256;                  /* a step / slope */
                *(float *)(ra.obj + 0x7C) = 56.0f; *(float *)(rb.obj + 0x74) = 98.0f; if (!can_reach0(ra.obj, rb.obj)) xf |= 512;    /* a steep hill, 30 degrees */
                f_clock += 50; if (!can_reach(ra.obj, rb.obj)) xf |= 32768; *(float *)(ra.obj + 0x7C) = 400.0f; if (!can_reach(ra.obj, rb.obj)) xf |= 32768; f_clock += 50; if (can_reach(ra.obj, rb.obj)) xf |= 32768;   /* one answer per quant */
                {   /* knife at a seated man: refused for 10 s without a gun pick, then his */
                    static fake_t sd; memset(&sd, 0, sizeof sd); sd.obj[0x30] = 6; *(uint32_t *)(sd.obj + cfg_linkoff) |= 1u << cfg_linkbit; static uint8_t ts_[0x40]; memset(ts_, 0, sizeof ts_); *(void **)(ts_ + 0x18) = sd.obj; *(float *)(ts_ + 0x28) = *(float *)(sd.obj + 0x74) = 40.0f;
                    static fake_t ai; memset(&ai, 0, sizeof ai); ai.obj[0x30] = 6; fake_vec(ai.obj + cfg_enttags, ai.tags, "faction_ig", NULL, NULL); int am_ = cfg_am_ai; cfg_am_ai = 1; if (!may_melee(ai.obj)) xf |= 1 << 23; unit_t *au = unit_of(ai.obj, 1); strcpy(au->last_gun, "lasgun"); au->nr_until = 0;
                    if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) != REJECT) xf |= 1 << 16;
                    for (int q = 0; q < 9; q++) { f_clock += 1000; if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) != REJECT) xf |= 1 << 17; }
                    f_clock += 1500; if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) == REJECT) xf |= 1 << 18;
                    f_clock += 9000; if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) != REJECT) xf |= 1 << 19;                /* a new fight later: from the start */
                    au->last_gun[0] = 0; if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) == REJECT) xf |= 1 << 20;            /* no gun at all: the knife */
                    /* a wall: an AI man with a gun does not take the knife for the man behind it, one without a gun does */
                    static fake_t wl; memset(&wl, 0, sizeof wl); wl.obj[0x30] = 6; *(float *)(wl.obj + 0x74) = 40.0f; memset(qa, 0, sizeof qa); memset(sa_, 0, 0x280); *(uint8_t **)(ai.obj + 0xDD0) = sa_; *(uint8_t **)(wl.obj + 0xDD0) = sb2; memset(qb, 0, sizeof qb);
                    *(void **)(ts_ + 0x18) = wl.obj; strcpy(au->last_gun, "lasgun"); f_clock += 50; if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) != REJECT) xf |= 1 << 21;
                    au->last_gun[0] = 0; f_clock += 50; if (ms_decide(t42_ctx(cx, &sword, &ai, ts_)) == REJECT) xf |= 1 << 22; cfg_am_ai = am_;
                }
                {   /* on his way: a move in front, standing or not; a follower's move inside an eComplexOrder; the stance: front order only */
                    static uint8_t oa[0x80], oc[0x80], ch[0x80]; static void *bl_[2], *mp_[1]; uint8_t *qb_ = *(uint8_t **)(pd.obj + 0xDC8); void *of = *(void **)(qb_ + 0xF0); uint32_t f39 = *(uint32_t *)(qb_ + 0x39C); int vn = g_vtn_n;
                    float px = *(float *)(pd.obj + 0x74); void **vm = (void **)0xA008, **vc = (void **)0xA010, **vr = (void **)0xA018;
                    g_vtn_vt[g_vtn_n] = vm; g_vtn_nm[g_vtn_n++] = ".?AUeMoveTask@Order@@"; g_vtn_vt[g_vtn_n] = vc; g_vtn_nm[g_vtn_n++] = ".?AVeComplexOrder@@"; g_vtn_vt[g_vtn_n] = vr; g_vtn_nm[g_vtn_n++] = ".?AUeRepair@Order@@";
                    *(uint32_t *)(qb_ + 0x39C) &= ~0x1000u; *(void **)(qb_ + 0xF0) = NULL; if (on_his_way(pd.obj)) xf |= 1 << 24;
                    *(void ***)oa = vm; *(void **)(qb_ + 0xF0) = oa; if (!on_his_way(pd.obj)) xf |= 1 << 25;    /* just sent */
                    f_clock += 500; if (!on_his_way(pd.obj)) xf |= 1 << 25;
                    f_clock += 600; if (on_his_way(pd.obj)) xf |= 1 << 26;                                     /* a move of the engine's (not in his own queue): a second on the spot */
                    *(void **)(qb_ + 0xF0) = NULL; if (on_his_way(pd.obj)) xf |= 1 << 26; *(void **)(qb_ + 0xF0) = oa;   /* there: the order is gone */
                    *(float *)(pd.obj + 0x74) += 10.0f; if (!on_his_way(pd.obj)) xf |= 1 << 27;                /* runs on */
                    *(void ***)oc = vc; *(void ***)ch = vm; bl_[0] = ch; mp_[0] = bl_; *(void **)(oc + 0x30) = mp_; *(uint64_t *)(oc + 0x38) = 1; *(uint64_t *)(oc + 0x40) = 0; *(uint64_t *)(oc + 0x48) = 1;
                    *(void **)(qb_ + 0xF0) = oc; if (!on_his_way(pd.obj)) xf |= 1 << 28;                       /* follows his leader */
                    *(void ***)ch = vr; if (on_his_way(pd.obj)) xf |= 1 << 29;                                 /* repairs: defends himself */
                    *(void ***)ch = vm; fake_vec(pd.obj + cfg_enttags, pd.tags, "faction_ig", "melee_stance", NULL); f_clock += 50; if (on_his_way(pd.obj) || moving_on(pd.obj)) xf |= 1 << 30;   /* in the stance: the front order only, as before */
                    fake_vec(pd.obj + cfg_enttags, pd.tags, "faction_ig", NULL, NULL); f_clock += 50;
                    *(void **)(qb_ + 0xF0) = of; *(uint32_t *)(qb_ + 0x39C) = f39; *(float *)(pd.obj + 0x74) = px; g_vtn_n = vn;
                }
                {   /* noted orders: an order gone from the queue is forgotten, one still in it stays; more than 4 in a bucket: the ring goes on */
                    static mine_t kp[NMINE]; memcpy(kp, g_mine, sizeof kp); static uint8_t o1[0x40], o2[0x40]; *(void **)o1 = *(void **)o2 = (void *)0x8888;
                    uint8_t *qb_ = *(uint8_t **)(pd.obj + 0xDC8); void *of = *(void **)(qb_ + 0xF0); uint32_t f39 = *(uint32_t *)(qb_ + 0x39C); *(uint32_t *)(qb_ + 0x39C) &= ~0x1000u; *(void **)(qb_ + 0xF0) = o1;
                    memset(g_mine, 0, sizeof g_mine); memset(g_known, 0, sizeof g_known); static uint8_t *lv[NKNOWN]; memset(lv, 0, sizeof lv); lv[3] = pd.obj; mine_add(pd.obj, o1, (void **)0x8888); mine_add(pd.obj, o2, (void **)0x8888);
                    if (!is_mine(pd.obj, o1) || !is_mine(pd.obj, o2) || is_mine(ph.obj, o1)) xf |= 1024;
                    mine_purge(lv, f_clock + 100); if (!is_mine(pd.obj, o2)) xf |= 2048;
                    mine_purge(lv, f_clock + 600); if (!is_mine(pd.obj, o1) || is_mine(pd.obj, o2)) xf |= 4096;
                    lv[3] = NULL; mine_purge(lv, f_clock + 5000); if (!is_mine(pd.obj, o1)) xf |= 8192;
                    mine_purge(lv, f_clock + 21000); if (is_mine(pd.obj, o1)) xf |= 16384;
                    *(void **)(qb_ + 0xF0) = of; *(uint32_t *)(qb_ + 0x39C) = f39; memcpy(g_mine, kp, sizeof kp);
                }
                fprintf(stderr, "0.1.57 sight, level, noted orders: failures 0x%X -> %s\n", xf, xf ? "FAIL" : "OK"); if (xf) fails++;
                {   /* 0.1.58: the move comes first */
                    uint32_t wf = 0; int vn = g_vtn_n, aa = cfg_ad_on, apl = cfg_ad_player, nam = n_amtag; cfg_ad_on = cfg_ad_player = 1; if (!n_amtag) n_amtag = 1; static fake_t wm, wl; static uint8_t wb[0x400], lb[0x400], sq[0x200], oa[0x80], oc[0x80], oh[0x80], ch[0x80], ol[0x80]; static void *qk[2], *qm[1], *lk[2], *lm[1], *ck_[2], *cm_[1];
                    void **vm = (void **)0xB008, **vc = (void **)0xB010, **vr = (void **)0xB018, **va = (void **)0xB020, **vl = (void **)0xB028;
                    g_vtn_vt[g_vtn_n] = vm; g_vtn_nm[g_vtn_n++] = ".?AUeMoveTask@Order@@"; g_vtn_vt[g_vtn_n] = vc; g_vtn_nm[g_vtn_n++] = ".?AVeComplexOrder@@"; g_vtn_vt[g_vtn_n] = vr; g_vtn_nm[g_vtn_n++] = ".?AUeAvoidGrenade@Order@@"; g_vtn_vt[g_vtn_n] = va; g_vtn_nm[g_vtn_n++] = ".?AUeAdvance@Order@@"; g_vtn_vt[g_vtn_n] = vl; g_vtn_nm[g_vtn_n++] = ".?AUeLeave@Order@@";
                    memset(&wm, 0, sizeof wm); memset(&wl, 0, sizeof wl); memset(wb, 0, sizeof wb); memset(lb, 0, sizeof lb); memset(sq, 0, sizeof sq); wm.obj[0x30] = wl.obj[0x30] = 6;
                    memcpy(wm.obj + 0xDA8, pd.obj + 0xDA8, 8); memcpy(wl.obj + 0xDA8, pd.obj + 0xDA8, 8); fake_vec(wm.obj + cfg_enttags, wm.tags, "faction_ig", NULL, NULL); fake_vec(wl.obj + cfg_enttags, wl.tags, "faction_ig", NULL, NULL);
                    *(uint8_t **)(wm.obj + 0xDC8) = wb; *(uint8_t **)(wl.obj + 0xDC8) = lb; *(uint32_t *)(wb + 0x398) = *(uint32_t *)(lb + 0x398) = 1; *(uint8_t **)(wb + 0x38) = wm.obj; *(uint8_t **)(lb + 0x38) = wl.obj;
                    *(uint8_t **)(wb + 0x100) = *(uint8_t **)(lb + 0x100) = sq; *(uint8_t **)(sq + 0xA8) = wl.obj;
                    *(void ***)oa = va; *(void ***)oc = vc; *(void ***)oh = vr; *(void ***)ch = vm;
                    #define QUE(b_, k_, m_, o_) (k_[0] = (o_), m_[0] = k_, *(void **)((b_) + 0x70) = m_, *(uint64_t *)((b_) + 0x78) = 1, *(uint64_t *)((b_) + 0x80) = 0, *(int32_t *)((b_) + 0x88) = (o_) ? 1 : 0, *(uint32_t *)((b_) + 0x39C) = (o_) ? 0x1000 : 0)
                    #define LONG20 (f_clock += 50, on_his_way(wm.obj), f_clock += 20000, on_his_way(wm.obj))
                    QUE(lb, lk, lm, (void *)oa); QUE(wb, qk, qm, NULL); *(uint32_t *)(wb + 0x39C) = 0x200; *(void **)(wb + 0xF0) = oc;                              /* the leader on a click order, he follows */
                    if (!LONG20) wf |= 1;
                    *(uint32_t *)(wb + 0x39C) = 0; if (LONG20) wf |= 2; *(uint32_t *)(wb + 0x39C) = 0x200;                             /* in the squad, does not follow */
                    *(uint8_t **)(sq + 0xA8) = wm.obj; if (LONG20) wf |= 2; *(uint8_t **)(sq + 0xA8) = NULL; if (LONG20) wf |= 2; *(uint8_t **)(sq + 0xA8) = wl.obj; *(void **)(wb + 0x100) = NULL; if (LONG20) wf |= 2; *(void **)(wb + 0x100) = sq;   /* leader himself, no leader, no squad */
                    QUE(lb, lk, lm, NULL); if (LONG20) wf |= 4;                                                                    /* the leader is there, he too */
                    *(float *)(wb + 0x138) = *(float *)(wm.obj + 0x74) + 100.0f; if (!LONG20) wf |= 4; *(float *)(wb + 0x138) = *(float *)(wm.obj + 0x74);   /* the leader is there, he is 5 m behind */
                    QUE(lb, lk, lm, (void *)oa); lb[0x398] = 2; *(uint32_t *)(lb + 0x398) = 1; wl.obj[0xDA8] ^= 1; if (LONG20) wf |= 8; wl.obj[0xDA8] ^= 1;   /* somebody else's leader */
                    QUE(lb, lk, lm, NULL); ck_[0] = ch; cm_[0] = ck_; *(void **)(oc + 0x30) = cm_; *(uint64_t *)(oc + 0x38) = 1; *(uint64_t *)(oc + 0x40) = 0; *(uint64_t *)(oc + 0x48) = 1;
                    unit_of(wm.obj, 1)->wo = NULL; f_clock += 50; if (!on_his_way(wm.obj)) wf |= 16; f_clock += 900; if (!on_his_way(wm.obj)) wf |= 16; f_clock += 300; if (on_his_way(wm.obj)) wf |= 32;   /* a move of the engine's: a second */
                    unit_of(wm.obj, 1)->wo = NULL; unit_of(wm.obj, 1)->wp_ms = 0; f_clock += 50; if (!on_his_way(wm.obj) || on_way_pick(wm.obj)) wf |= 65536;              /* and never for the weapon pick */
                    *(uint64_t *)(oc + 0x48) = 0;
                    QUE(wb, qk, qm, (void *)oa); if (!LONG20) wf |= 64; *(void ***)ol = vl; qk[0] = ol; qk[1] = oa; *(int32_t *)(wb + 0x88) = 2; if (!LONG20) wf |= 64; qk[1] = oh; if (LONG20) wf |= 64; QUE(wb, qk, qm, (void *)oa);   /* also behind getting out of a seat */                                                            /* his own click order */
                    *(uint32_t *)(wb + 0x39C) = 0; *(void **)(wb + 0xF0) = oh; if (!LONG20) wf |= 128;                             /* a grenade: the engine's order on top */
                    /* the weapon pick: guns free at once, the knife refused, after 10 s without a gun the knife */
                    unit_t *wu = unit_of(wm.obj, 1); strcpy(wu->last_gun, "lasgun"); wu->seat_ms = 0; f_clock += 50; wu->ad_until = f_clock + 2000; wu->probe_ms = f_clock; uint32_t wp0 = st_way_pick;
                    if (mm_tags(wm.obj)) goto wf_done;                                                                             /* the --amtag run: he may melee anyway */
                    if (!pl_defend(wm.obj)) wf |= 256;
                    if (ms_decide(t42_ctx(cx, &bolter, &wm, tn)) != PASS || wu->ad_until || wu->probe_ms) wf |= 512;
                    if (ms_decide(t42_ctx(cx, &sword, &wm, tn)) != REJECT || st_way_pick != wp0 + 1) wf |= 1024;
                    for (int q = 0; q < 9; q++) { f_clock += 1000; ms_decide(t42_ctx(cx, &sword, &wm, tn)); } if (st_way_pick != wp0 + 10) wf |= 2048;
                    f_clock += 1500; ms_decide(t42_ctx(cx, &sword, &wm, tn)); if (st_way_pick != wp0 + 10) wf |= 4096;             /* empty gun */
                    wu->last_gun[0] = 0; wu->seat_ms = 0; f_clock += 50; ms_decide(t42_ctx(cx, &sword, &wm, tn)); if (st_way_pick != wp0 + 10) wf |= 8192;   /* no gun */
                    strcpy(wu->last_gun, "lasgun"); *(void **)(wb + 0xF0) = NULL; QUE(wb, qk, qm, NULL); wu->ad_until = f_clock + 3000; f_clock += 50; ms_decide(t42_ctx(cx, &sword, &wm, tn)); if (st_way_pick != wp0 + 10 || !wu->ad_until) wf |= 16384;   /* there: as before */
                    *(uint32_t *)(wb + 0x398) = 2; QUE(wb, qk, qm, (void *)oa); if (on_his_way(wm.obj)) wf |= 32768;               /* an AI man: never */
                wf_done:
                    g_vtn_n = vn; cfg_ad_on = aa; cfg_ad_player = apl; n_amtag = nam; wu->ad_until = 0; wu->last_gun[0] = 0;
                    fprintf(stderr, "0.1.58 the move comes first: failures 0x%X -> %s\n", wf, wf ? "FAIL" : "OK"); if (wf) fails++;
                }
            }
            fprintf(stderr, "0.1.54 player's man defends himself: near %d far %d vehicle %d far scan %d hold/return fire %d draw %d | no far charge %d near fight %d | gun back on hold fire %d kept %d | stance %d off %d -> %s\n",
                    p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, ok ? "OK" : "FAIL"); if (!ok) fails++;
#undef P54_LEFT
        }
        int okb = b1 && b2 && b3 && b4 && b5 && c1 && c2;
        printf("0.7.42 (b) melee_infantry: knife engine's choice %d gun %d zerg %d zerg fight order issued %d probed %d | (c) stance: knife %d vehicle %d -> %s\n",
               b1, b2, b3, b4, b5, c1, c2, okb ? "OK" : "FAIL");
        /* (e) review: AutoMeleeTag is a list (any entry is enough, split and lowercased); a tag added or removed under one clock value is
         * seen at the next pick (the cache key holds the tag vector's begin / end) */
        static fake_t ma; memset(&ma, 0, sizeof ma); ma.obj[0x30] = 6;
        fake_vec(ma.obj + cfg_enttags, ma.tags, "faction_csm", "melee_auto", NULL);
        strcpy(cfg_amtag, " Melee_Infantry ,melee_auto"); init_tag();
        int e1 = n_amtag == 2 && !strcmp(g_amtag_s, "melee_infantry,melee_auto")
              && ms_decide(t42_ctx(cx, &sword, &ma, tn)) == PASS && ms_decide(t42_ctx(cx, &sword, &mi, tn)) == PASS
              && ms_decide(t42_ctx(cx, &sword, &nd, tn)) == REJECT;
        f_clock += 10;
        LONG h0 = st_mmc_hit;
        int e2 = !may_melee(nd.obj) && !may_melee(nd.obj) && st_mmc_hit == h0 + 1;                  /* read once per clock value */
        fake_vec(nd.obj + cfg_enttags, nd.tags, "faction_csm", "melee_stance", NULL);              /* the toggle click, same clock */
        h0 = st_mmc_hit;
        int e3 = may_melee(nd.obj) && st_mmc_hit == h0 && ms_decide(t42_ctx(cx, &sword, &nd, tn)) == MELEE;
        fake_vec(nd.obj + cfg_enttags, nd.tags, "faction_csm", NULL, NULL);                        /* and off again, same clock */
        int e4 = !may_melee(nd.obj) && ms_decide(t42_ctx(cx, &sword, &nd, tn)) == REJECT;
        int oke = e1 && e2 && e3 && e4;
        printf("0.7.42 (e) AutoMeleeTag list %d | may-melee cache: hit %d tag added under the same clock %d removed %d -> %s\n",
               e1, e2, e3, e4, oke ? "OK" : "FAIL");
        /* (d) AutoMeleeTag empty: the untagged unit is back on the 0.7.41 rules */
        cfg_amtag[0] = 0; init_tag(); f_clock += 5000;
        *(void **)(nord + 0x58) = nv.obj;
        int d1 = ms_decide(t42_ctx(cx, &sword, &nd, tn)) == PASS;                                   /* engine's choice */
        int d2 = ms_decide(t42_ctx(cx, &hvy, &na, tv)) == PASS;                                     /* ordered onto the vehicle */
        pr0 = st_probe; scan_note(t42_ctx(cx, &bolter, &ne, tn)); int d3 = st_probe == pr0 + 1;    /* probe */
        dpend_push(na.obj, unit_of(na.obj, 1), f_clock);
        o0 = f_orders; ad0 = st_ad_draw; f_clock += 50; autodraw_flush(NULL);
        int d4 = f_orders == o0 + 1 && st_ad_draw == ad0 + 1;                                       /* draw issued */
        pend_push(nh.obj, enemy.obj, 40.0f, 0, 0, f_clock);
        o0 = f_orders; f_clock += 50; charge_flush(NULL); int d5 = f_orders == o0 + 1 && f_last_unit == nh.obj;   /* charge issued */
        int d6 = ms_hook(t42_ctx(cx, &sword, &na, th)) == (void *)0x1234;                           /* ignored target: the engine's */
        int okd = d1 && d2 && d3 && d4 && d5 && d6;
        printf("0.7.42 (d) AutoMeleeTag empty: knife %d ordered vehicle %d probe %d draw issued %d charge issued %d ignored target %d -> %s\n",
               d1, d2, d3, d4, d5, d6, okd ? "OK" : "FAIL");
        if (!(oka && okb && oke && okd)) fails++;
        g_melee_tc = NULL; g_takeitem = (takeitem_t)(void *)f_nop; g_vt_attack = NULL; *(float *)(enemy.obj + 0x74) = 0.0f;
        *(uint8_t **)(na.obj + 0xDC8) = NULL;
    }
    {   /* 0.1.49 [Stare] */
        static fake_t sm, se, sf; static uint8_t sb_[0x400], so[0x100], sa[0x100]; static void *sk[2], *sp[1];
        void **vf = g_vt_fight, **va = g_vt_attack; mkmove_t mk = g_mkmove; mvchange_t mc = g_mvchange; int wa = cfg_weapon_attack, pr = cfg_prox_on, rp = cfg_replace, fail = 0; uint8_t (*na_)(void *, void *) = core_not_ally;
        memset(&sm, 0, sizeof sm); memset(&se, 0, sizeof se); memset(&sf, 0, sizeof sf); memset(sb_, 0, sizeof sb_); memset(so, 0, sizeof so); memset(sa, 0, sizeof sa);
        memset(g_pend, 0, sizeof g_pend); memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); core_not_ally = NULL;
        sm.obj[0x30] = se.obj[0x30] = sf.obj[0x30] = 6; sm.obj[0xDA8] = 1; se.obj[0xDA8] = 2; sf.obj[0xDA8] = 2; *(uint32_t *)(sm.obj + 0xC0) = 40; *(uint32_t *)(se.obj + 0xC0) = 41; *(uint32_t *)(sf.obj + 0xC0) = 42;
        fake_vec(sm.obj + cfg_enttags, sm.tags, "melee_stance", "has_melee_weapon", NULL); fake_vec(se.obj + cfg_enttags, se.tags, "faction_x", NULL, NULL); fake_vec(sf.obj + cfg_enttags, sf.tags, "faction_x", NULL, NULL);
        *(float *)(sm.obj + 0x74) = 1045.0f; *(float *)(sm.obj + 0x78) = 1000.0f; *(float *)(se.obj + 0x74) = 1000.0f; *(float *)(se.obj + 0x78) = 1000.0f; *(float *)(sf.obj + 0x74) = 1045.0f; *(float *)(sf.obj + 0x78) = 1130.0f;
        *(float *)(sm.obj + 0x50) = -1.0f;
        g_vt_fight = (void **)0x8888; g_vt_attack = (void **)0x7777; g_mkmove = f_mkmove; g_mvchange = NULL; g_flush_inquant = 1; cfg_replace = 1; cfg_prox_on = 1; cfg_stare = 1; cfg_weapon_attack = 0;
        *(void **)so = (void *)0x8888; *(uint32_t *)(so + 0x38) = 1; *(uint32_t *)(so + 0x48) = 1; *(void **)(so + 0x58) = se.obj;
        sk[0] = so; sp[0] = sk; *(uint32_t *)(sb_ + 0x39C) = 0x1000; *(int32_t *)(sb_ + 0x88) = 1; *(void **)(sb_ + 0x70) = sp; *(uint64_t *)(sb_ + 0x78) = 1; *(uint8_t **)(sm.obj + 0xDC8) = sb_;
        hostile_set(1, 2); f_clock += 200000; g_poll_last = 0;
        known_note(sm.obj, f_clock); known_note(se.obj, f_clock); known_note(sf.obj, f_clock); mine_add(sm.obj, so, order_vt(so)); last_t *sl = last_of(sm.obj, 1); own_note(sl, so);
#define SPOLL(ms) (f_clock += (ms), g_poll_last = 0, order_poll(NULL, f_clock))
#define SFLUSH() (f_clock += 50, f_nfl = 0, charge_flush(NULL))
        uint32_t n0 = st_stare; int m0;
        /* (a) the picker loop at 45: nothing before StareMs, then one step round him, put in the place of the stuck fight order */
        SPOLL(250); SPOLL(250); SPOLL(250); SPOLL(250); if (st_stare != n0) fail |= 1;
        SPOLL(250); if (st_stare != n0 + 1) fail |= 2;
        m0 = f_moves; SFLUSH();
        float gx = f_mv_xy[0] - 1000.0f, gy = f_mv_xy[1] - 1000.0f, gr = sqrtf(gx * gx + gy * gy);
        if (f_moves != m0 + 1 || f_nfl != 1 || f_fl[0] != 5 || fabsf(gr - 32.0f) > 0.1f || fabsf(atan2f(gy, gx) - 0.87f) > 0.01f || sl->phase != 3) fail |= 4;
        /* (b) while the step runs: no fight order; when it has ended: at once, without the 1.5 s wait */
        sk[0] = f_mvord; { uint32_t q0 = st_fight_q; SPOLL(150); SPOLL(100); if (st_fight_q != q0) fail |= 8; *(int32_t *)(sb_ + 0x88) = 0; SPOLL(50); if (st_fight_q != q0 + 1) fail |= 16; }
        memset(g_pend, 0, sizeof g_pend); *(int32_t *)(sb_ + 0x88) = 1; sk[0] = so; own_note(sl, so);
        /* (c) a swing is never cut: blow playing (state 3), or the animation's tag */
        *(uint32_t *)(so + 0x38) = 3; n0 = st_stare; for (int i = 0; i < 12; i++) SPOLL(250);
        if (st_stare != n0 || sl->sg_n) fail |= 32;
        *(uint32_t *)(so + 0x38) = 1; fake_vec(sm.obj + cfg_enttags, sm.tags, "melee_stance", "has_melee_weapon", "sc_request_tag_fight_attack");
        for (int i = 0; i < 12; i++) SPOLL(250);
        if (st_stare != n0) fail |= 64;
        fake_vec(sm.obj + cfg_enttags, sm.tags, "melee_stance", "has_melee_weapon", NULL);
        /* (d) a swing that starts between the look and the order: the step is dropped */
        for (int i = 0; i < 5; i++) SPOLL(250);
        if (st_stare != n0 + 1) fail |= 128;
        *(uint32_t *)(so + 0x38) = 3; m0 = f_moves; { uint32_t x0 = st_stare_drop; SFLUSH(); if (f_moves != m0 || st_stare_drop != x0 + 1) fail |= 256; }
        /* (e) a unit that moves is left alone */
        *(uint32_t *)(so + 0x38) = 1; sl->sg_n = 0; n0 = st_stare; for (int i = 0; i < 12; i++) { *(float *)(sm.obj + 0x78) += 11.0f; *(float *)(se.obj + 0x78) += 11.0f; SPOLL(250); }
        if (st_stare != n0) fail |= 512;
        *(float *)(sm.obj + 0x78) = *(float *)(se.obj + 0x78) = 1000.0f;
        /* (f) MaxSteps in a row without a swing: the next enemy near (sf at 130), and with the player's own target a rest instead */
        SPOLL(250); { uint32_t s0 = st_stare_step, h0 = st_stare_other; for (int i = 0; i < 40 && st_stare_other == h0; i++) { SPOLL(250); if (st_stare_other == h0) memset(g_pend, 0, sizeof g_pend); }
            if (st_stare_step != s0 + (uint32_t)cfg_stare_max || st_stare_other != h0 + 1) fail |= 1024;
            m0 = f_orders; f_last_tgt = NULL; cfg_weapon_attack = 1; g_vt_attack = (void **)0x7777; SFLUSH(); if (f_moves < 1 || f_orders != m0 + 1 || f_fl[0] != 5) fail |= 2048; }
        last_order(sl, se.obj, 45.0f, f_clock); sl->pl = 1; sl->phase = 2; sl->sg_n = cfg_stare_max; { uint32_t r0 = st_stare_rest, h0 = st_stare_other, z0 = st_stare; for (int i = 0; i < 5; i++) SPOLL(250);
            if (st_stare_rest != r0 + 1 || st_stare_other != h0) fail |= 4096; for (int i = 0; i < 10; i++) SPOLL(250); if (st_stare != z0 + 1) fail |= 8192; }
        /* (g) the hand fight inside an attack order counts the same; the stand-off order (some other order in front) is not touched */
        *(void **)sa = (void *)0x7777; *(void **)(sa + 0x30) = so; if (fight_order_of(sa) != so || fight_order_of(so) != so || fight_order_of(f_mvord)) fail |= 16384;
        /* (h) WeaponAttack: the run goes on to fight range, the old distance without it or without the weapon in hand */
        if (close_of(sm.obj, 0) != cfg_ad_dist || close_of(se.obj, 0) != cfg_close || close_of(sm.obj, 1) != cfg_close_veh) fail |= 32768;
        cfg_weapon_attack = 0; if (close_of(sm.obj, 0) != cfg_close) fail |= 65536;
        {   /* (j) 0.1.52: given up on: only by a man with a gun, only after a whole series at that enemy; the gun order cancels the dll's own */
            int jf = 0, aa = cfg_am_ai; takeitem_t ti = g_takeitem; unit_t *mu = unit_of(sm.obj, 1); float sfy = *(float *)(sf.obj + 0x78); char gk[72]; memcpy(gk, mu->gun, sizeof gk);
            cfg_am_ai = 1; g_takeitem = (takeitem_t)f_cs_take; *(void **)so = (void *)0x8888; *(uint32_t *)(so + 0x38) = 1; *(void **)(so + 0x58) = se.obj; sk[0] = so; *(int32_t *)(sb_ + 0x88) = 1;
            fake_vec(sm.obj + cfg_enttags, sm.tags, "faction_sm", "has_melee_weapon", NULL); *(float *)(sf.obj + 0x78) = 9000.0f;
#define GIVEUP(g) do { snprintf(mu->gun, sizeof mu->gun, "%s", g); mu->nr_until = mu->gb_ms = 0; g_gb = 0; sl->pl = 0; f_clock += 9000; known_note(sm.obj, f_clock); known_note(se.obj, f_clock); known_note(sf.obj, f_clock); \
            sl->sg_rest = 0; SPOLL(250); sl->sg_n = cfg_stare_max; sl->sg_last = se.obj; sl->sg_fix = f_clock; for (int i = 0; i < 5 && !sl->sg_rest && sl->sg_n; i++) SPOLL(250); } while (0)
            static uint8_t gt_[0x10]; int gn0 = n_guntc; snprintf(g_guntc[gn0].name, sizeof g_guntc[gn0].name, "lasgun"); g_guntc[gn0].tc = gt_; n_guntc = gn0 + 1;   /* item tags: the engine's builder is not here */
            mine_add(sm.obj, so, order_vt(so));
            mu->last_gun[0] = 0; GIVEUP(""); if (gave_up(sm.obj, f_clock) || mu->gb_ms || !sl->sg_rest) jf |= 1;                                          /* no gun: the old rest */
            fake_vec(sm.obj + cfg_enttags, sm.tags, "melee_stance", "has_melee_weapon", NULL); GIVEUP("lasgun"); if (mu->nr_until || mu->gb_ms || !sl->sg_rest) jf |= 2;   /* in the stance: the old rest */
            fake_vec(sm.obj + cfg_enttags, sm.tags, "faction_sm", "has_melee_weapon", NULL);
            GIVEUP("lasgun"); if (!gave_up(sm.obj, f_clock) || !mu->gb_ms || !g_gb || !sl->sg_rest) jf |= 4;
            own_note(sl, so); f_nfl = 0; int o0 = f_orders; gunback_flush(sm.obj); if (f_orders != o0 || !g_gb || !mu->gb_ms) jf |= 8;   /* never in his own scan */
            gunback_flush(NULL); if (f_orders != o0 + 1 || f_nfl != 1 || f_fl[0] != 5 || g_gb || mu->gb_ms) jf |= 16;
            gunback_flush(NULL); if (f_orders != o0 + 1) jf |= 32;
            mu->gb_ms = f_clock; g_gb = 1; f_nfl = 0; *(void **)so = (void *)0x9999; gunback_flush(NULL); if (f_nfl != 1 || f_fl[0] != 1) jf |= 64;   /* someone else's order in front: not cancelled */
            *(void **)so = (void *)0x8888; mu->gb_ms = f_clock; g_gb = 1; f_nfl = 0; f_clock += 3100; gunback_flush(NULL); if (f_nfl || mu->gb_ms || g_gb) jf |= 128;
            {   /* 0.1.56: the enemy got away, the dll's own attack order still in front: asked for once, then given with flags 5; no scan: appended */
                int kf = 0; float ey = *(float *)(se.obj + 0x78); unit_t *u_ = unit_of(sm.obj, 1); last_t *kl = last_of(sm.obj, 1); void *lo = kl->last_o; int on = kl->own_n;
                *(float *)(se.obj + 0x78) = 8000.0f; *(void **)so = (void *)0x8888; own_note(kl, so); u_->nr_until = u_->gb_ms = 0; g_gb = 0; u_->gb_try = 0; u_->gun_ms = 0; snprintf(u_->gun, sizeof u_->gun, "lasgun");
                f_clock += 9000; int q0 = f_orders; f_nfl = 0;
                if (ranged_back(sm.obj, f_clock, NULL) != 1 || f_orders != q0 || !u_->gb_ms || !g_gb) kf |= 1;
                gunback_flush(NULL); if (f_orders != q0 + 1 || f_nfl != 1 || f_fl[0] != 5 || u_->gb_try) kf |= 2;
                f_clock += 9000; f_nfl = 0; own_note(kl, so); ranged_back(sm.obj, f_clock, NULL); f_clock += 3100; gunback_flush(NULL); if (f_nfl) kf |= 4;
                ranged_back(sm.obj, f_clock, NULL); if (f_nfl != 1 || f_fl[0] != 1) kf |= 8;                       /* no scan came by: appended */
                f_clock += 9000; f_nfl = 0; *(void **)so = (void *)0x9999; ranged_back(sm.obj, f_clock, NULL); if (f_nfl != 1 || f_fl[0] != 1) kf |= 16;   /* somebody else's order: never cancelled */
                if (moving_on(sm.obj)) kf |= 32;
                *(void **)so = (void *)0x8888; if (moving_on(sm.obj)) kf |= 64;
                *(float *)(se.obj + 0x78) = ey; kl->last_o = lo; kl->own_n = on; u_->gb_ms = 0; g_gb = 0; u_->gb_try = 0; f_nfl = 0;
                fprintf(stderr, "0.1.56 own order gives way to the gun: failures 0x%X -> %s\n", kf, kf ? "FAIL" : "OK"); if (kf) fails++;
            }
            /* two men behind a wall, the nearest changes at every look: he gets the gun after one series */
            *(float *)(sf.obj + 0x74) = 1000.0f; *(float *)(sf.obj + 0x78) = 1030.0f; mu->nr_until = mu->gb_ms = 0; g_gb = 0; sl->sg_n = 0; sl->sg_rest = 0; sl->sg_last = NULL;
            { int n = 0; for (; n < 60 && !gave_up(sm.obj, f_clock); n++) { *(void **)(so + 0x58) = (n / 5) & 1 ? sf.obj : se.obj; memset(g_pend, 0, sizeof g_pend); known_note(sm.obj, f_clock); known_note(se.obj, f_clock); known_note(sf.obj, f_clock); SPOLL(250); }
              if (n >= 60 || !mu->gb_ms) jf |= 256; else if (n > 32) jf |= 512; }
            /* the enemy of the earlier tries is dead, or they were long ago: a new count, no giving up */
            *(void **)(so + 0x58) = se.obj; *(float *)(sf.obj + 0x78) = 9000.0f; mu->nr_until = mu->gb_ms = 0; g_gb = 0;
#define ONESTARE(last, ago) do { mu->nr_until = mu->gb_ms = 0; sl->sg_rest = 0; memset(g_pend, 0, sizeof g_pend); known_note(sm.obj, f_clock); known_note(se.obj, f_clock); SPOLL(250); sl->sg_ms = f_clock; sl->sg_n = cfg_stare_max; sl->sg_last = (last); \
            uint32_t q0 = st_stare; for (int i = 0; i < 8 && st_stare == q0; i++) { sl->sg_fix = f_clock + 250 - (ago); SPOLL(250); } } while (0)
            ONESTARE((void *)0x1234, 500); if (gave_up(sm.obj, f_clock) || sl->sg_n != 1) jf |= 1024;
            ONESTARE(se.obj, SERIES_MS + 500); if (gave_up(sm.obj, f_clock) || sl->sg_n != 1) jf |= 2048;
            ONESTARE(se.obj, 500); if (!gave_up(sm.obj, f_clock)) jf |= 4096;
            {   /* the last enemy is down but listed: a new count; standing: the old one. The engine drew the blade: the last gun seen */
                static uint8_t ab[0x40], vb[0x200]; vs_off_t gv = g_vs; void *k = *(void **)(sf.obj + 0x578); char lg[72]; memcpy(lg, mu->last_gun, sizeof lg); memset(vb, 0, sizeof vb);
                g_vs.act = 0x578; g_vs.vit = 0x18; g_vs.st = 0x174; g_vs.mask = 3; *(void **)(ab + 0x18) = vb; *(void **)(sf.obj + 0x578) = ab;
                vb[0x174] = 6; known_note(sf.obj, f_clock); ONESTARE(sf.obj, 500); if (gave_up(sm.obj, f_clock) || sl->sg_n != 1) jf |= 8192;
                vb[0x174] = 0; known_note(sf.obj, f_clock); mu->gun[0] = 0; snprintf(mu->last_gun, sizeof mu->last_gun, "lasgun"); ONESTARE(sf.obj, 500); if (!gave_up(sm.obj, f_clock) || strcmp(mu->gun, "lasgun")) jf |= 16384;
                *(void **)(sf.obj + 0x578) = k; g_vs = gv; memcpy(mu->last_gun, lg, sizeof lg);
            }
#undef ONESTARE
            fprintf(stderr, "0.1.53 given up on: failures 0x%X -> %s\n", jf, jf ? "FAIL" : "OK"); if (jf) fails++;
#undef GIVEUP
            n_guntc = gn0; memset(&g_guntc[gn0], 0, sizeof g_guntc[gn0]);
            mu->nr_until = mu->gb_ms = 0; g_gb = 0; *(float *)(sf.obj + 0x74) = 1045.0f; memcpy(mu->gun, gk, sizeof gk); cfg_am_ai = aa; g_takeitem = ti; *(float *)(sf.obj + 0x78) = sfy; memset(g_pend, 0, sizeof g_pend);
        }
        /* (i) off: nothing */
        cfg_stare = 0; sl->sg_rest = 0; n0 = st_stare; for (int i = 0; i < 12; i++) SPOLL(250);
        if (st_stare != n0) fail |= 131072;
        printf("0.1.49 stare watchdog: failures 0x%X -> %s\n", fail, fail ? "FAIL" : "OK"); if (fail) fails++;
#undef SPOLL
#undef SFLUSH
        g_vt_fight = vf; g_vt_attack = va; g_mkmove = mk; g_mvchange = mc; cfg_weapon_attack = wa; cfg_prox_on = pr; cfg_replace = rp; core_not_ally = na_; g_flush_inquant = 0; g_sm_defer = 0;
        memset(g_pend, 0, sizeof g_pend); memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); *(uint8_t **)(sm.obj + 0xDC8) = NULL;
    }
    {   /* 0.1.50 [CloseSwitch] */
        static fake_t cu, ce; static uint8_t cb[0x400], cst[0x500], cfo[0x100]; static void *ck[2], *cp_[1]; int fail = 0;
        void **vf = g_vt_fight, **va = g_vt_attack; fight_t gf_ = g_fight; takeitem_t ti_ = g_takeitem; int wa = cfg_weapon_attack, nb = cfg_no_blow, pl = cfg_ad_player, ads = cfg_ad_on; uint8_t (*na_)(void *, void *) = core_not_ally;
        char am[sizeof cfg_amtag]; memcpy(am, cfg_amtag, sizeof am); int ai = cfg_am_ai;
        memset(&cu, 0, sizeof cu); memset(&ce, 0, sizeof ce); memset(cb, 0, sizeof cb); memset(cst, 0, sizeof cst); memset(cfo, 0, sizeof cfo);
        memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); core_not_ally = NULL;
        cu.obj[0x30] = ce.obj[0x30] = 6; cu.obj[0xDA8] = 1; ce.obj[0xDA8] = 2; *(uint32_t *)(cu.obj + 0xC0) = 50; *(uint32_t *)(ce.obj + 0xC0) = 51;
        *(float *)(cu.obj + 0x74) = 1080.0f; *(float *)(cu.obj + 0x78) = 1000.0f; *(float *)(ce.obj + 0x74) = 1000.0f; *(float *)(ce.obj + 0x78) = 1000.0f;
        *(void **)(cst + 0x30) = cb; *(void **)(cb + 0x38) = cu.obj; *(uint8_t **)(cu.obj + 0xDC8) = cb;
        ck[0] = cfo; cp_[0] = ck; *(uint32_t *)(cb + 0x39C) = 0x1000; *(void **)(cb + 0x70) = cp_; *(uint64_t *)(cb + 0x78) = 1; *(int32_t *)(cb + 0x88) = 0;
        g_vt_fight = (void **)0x8888; g_vt_attack = (void **)0x7777; g_takeitem = (takeitem_t)f_cs_take; g_cs_range = f_cs_range; g_cs_fight = f_cs_helper; g_fight = (fight_t)f_cs_fight;
        cfg_cs_on = 1; cfg_ad_on = 1; cfg_ad_player = 0; cfg_am_ai = 1; strcpy(cfg_amtag, "melee_infantry"); init_tag(); f_clock += 200000;
#define CSRUN() (f_clock += 1000, f_cs_n = 0, f_cs_o = NULL, f_last_tgt = NULL, cs_fight(cst, ce.obj))
#define CSPEND() ({ int n_ = 0; for (int i_ = 0; i_ < NDPEND; i_++) n_ += g_dpend[i_].used; n_; })
        /* (a) the range: 0 in the def -> Distance, a value of its own stays, no human -> untouched */
        f_cs_r = 0.0f; if (cs_range(cb, NULL, 1.0f) != cfg_cs_dist) fail |= 1;
        f_cs_r = 60.0f; if (cs_range(cb, NULL, 1.0f) != 60.0f) fail |= 2;
        f_cs_r = 0.0f; cu.obj[0x30] = 2; if (cs_range(cb, NULL, 1.0f) != 0.0f) fail |= 4;
        /* (b) no human: the engine's helper, with its own eFight */
        f_fights = 0; if (CSRUN() != 1 || f_cs_n != 1 || f_cs_o != (void *)0x88 || f_fights != 1) fail |= 8;
        cu.obj[0x30] = 6;
        /* (c) weapon in hand: the helper runs, its order is the attack order on that enemy, guns held off */
        fake_vec(cu.obj + cfg_enttags, cu.tags, "faction_x", "has_melee_weapon", NULL); fake_vec(ce.obj + cfg_enttags, ce.tags, "faction_y", NULL, NULL);
        f_fights = 0; uint32_t g0 = st_cs_go;
        if (CSRUN() != 1 || f_cs_n != 1 || f_cs_o != (void *)0x99 || f_last_tgt != ce.obj || f_fights || st_cs_go != g0 + 1 || g_cs_unit) fail |= 16;
        if (!cs_has(cu.obj, f_clock) || cs_has(cu.obj, f_clock + cfg_cs_keep) || !auto_active(cu.obj)) fail |= 32;
        {   /* 0.1.51: the hold ends with its enemy; one he cannot get at is not switched to */
            unit_t *hu = unit_of(cu.obj, 1); known_t *kk = NULL; for (int i = 0; i < NKNOWN; i++) if (g_known[i].used && g_known[i].unit == ce.obj) kk = &g_known[i];
#define CSHOLD() (hu->cs_ms = f_clock, hu->cs_tgt = ce.obj, hu->cs_id = 51)
            if (!kk) fail |= 1 << 19;
            fake_vec(ce.obj + cfg_enttags, ce.tags, "faction_y", cfg_downtag[0], NULL); if (cfg_down_on && (cs_has(cu.obj, f_clock) || hu->cs_ms)) fail |= 1 << 20;
            fake_vec(ce.obj + cfg_enttags, ce.tags, "faction_y", NULL, NULL); CSHOLD(); if (!cs_has(cu.obj, f_clock)) fail |= 1 << 21;
            *(uint32_t *)(ce.obj + 0xC0) = 99; if (cs_has(cu.obj, f_clock)) fail |= 1 << 22; *(uint32_t *)(ce.obj + 0xC0) = 51;
            if (kk) { uint32_t r8 = *(uint32_t *)(kk->ref + 8); CSHOLD(); *(uint32_t *)(kk->ref + 8) = 0; if (cs_has(cu.obj, f_clock)) fail |= 1 << 24; *(uint32_t *)(kk->ref + 8) = r8; }   /* deleted: his memory and id are still there */
#undef CSHOLD
            unit_t *nu = unit_of(cu.obj, 1); uint32_t ka = nu->ad_until; give_up(nu, f_clock); if (CSRUN() != 0 || f_cs_n) fail |= 1 << 23;
            nu->nr_until = nu->gb_ms = 0; g_gb = 0; nu->ad_until = ka;
        }
        /* (d) he cannot be reached: no switch, nothing marked */
        f_cs_ret = 0; unit_of(cu.obj, 1)->cs_ms = 0; if (CSRUN() != 0 || f_cs_n != 1 || cs_has(cu.obj, f_clock)) fail |= 64; f_cs_ret = 1;
        /* (e) weapon on the belt: one draw, helper not run, guns held off */
        fake_vec(cu.obj + cfg_enttags, cu.tags, "faction_x", NULL, NULL); melee_known(cu.obj); unit_of(cu.obj, 1)->ad_until = 0; unit_of(cu.obj, 1)->ad_draw_ms = 0;
        if (CSRUN() != 0 || f_cs_n || CSPEND() != 1 || !auto_active(cu.obj)) fail |= 128;
        if (CSRUN() != 0 || CSPEND() != 1) fail |= 256;
        memset(g_dpend, 0, sizeof g_dpend);
        /* (f) no melee weapon: nothing, and his guns are not held off */
        { unit_t *us = unit_of(cu.obj, 1); us->melee_until = 0; us->nomelee_until = f_clock + 60000; us->ad_until = 0; us->ad_draw_ms = 0; }
        if (CSRUN() != 0 || f_cs_n || CSPEND() || auto_active(cu.obj)) fail |= 512;
        /* (g) a human player's unit outside the stance: nothing; in the stance: yes */
        *(uint32_t *)(cb + 0x398) = 1; fake_vec(cu.obj + cfg_enttags, cu.tags, "faction_x", "has_melee_weapon", NULL);
        if (CSRUN() != 0 || f_cs_n) fail |= 1024;
        fake_vec(cu.obj + cfg_enttags, cu.tags, "melee_stance", "has_melee_weapon", NULL); if (CSRUN() != 1 || f_cs_o != (void *)0x99) fail |= 2048;
        *(uint32_t *)(cb + 0x398) = 0;
        /* (h) downed enemy, same owner, too far away (the engine's record is old) */
        { int dn = cfg_down_on; cfg_down_on = 1; fake_vec(ce.obj + cfg_enttags, ce.tags, cfg_downtag[0], NULL, NULL); if (CSRUN() != 0 || f_cs_n) fail |= 4096; cfg_down_on = dn; }
        fake_vec(ce.obj + cfg_enttags, ce.tags, "faction_y", NULL, NULL);
        ce.obj[0xDA8] = 1; if (CSRUN() != 0 || f_cs_n) fail |= 8192; ce.obj[0xDA8] = 2;
        *(float *)(cu.obj + 0x74) = 1160.0f; if (CSRUN() != 0 || f_cs_n) fail |= 16384; *(float *)(cu.obj + 0x74) = 1080.0f;
        /* (i) already on an attack order at him: not again */
        *(void **)cfo = (void *)0x7777; *(uint32_t *)(cfo + 0x48) = 1; *(void **)(cfo + 0x58) = ce.obj; *(int32_t *)(cb + 0x88) = 1; cfg_weapon_attack = 1;
        if (CSRUN() != 0 || f_cs_n) fail |= 32768; *(int32_t *)(cb + 0x88) = 0;
        /* (j) NoBlow: a man without the weapon in hand gets the attack order from the dll, not eFight; without NoBlow eFight as before */
        fake_vec(cu.obj + cfg_enttags, cu.tags, "faction_x", NULL, NULL); melee_known(cu.obj);
        for (int k = 0; k < 2; k++) {
            cfg_no_blow = k; f_fights = 0; f_last_tgt = NULL; memset(g_pend, 0, sizeof g_pend); f_clock += 5000;
            g_pend_ff = 1; pend_push(cu.obj, ce.obj, 80.0f, 0, 0, f_clock); g_pend_ff = 0; f_clock += 50; charge_flush(NULL);
            if (k ? (f_fights || f_last_tgt != ce.obj) : f_fights != 1) fail |= 65536 << k;
        }
        printf("0.1.50 close switch: failures 0x%X -> %s\n", fail, fail ? "FAIL" : "OK"); if (fail) fails++;
#undef CSRUN
#undef CSPEND
        g_vt_fight = vf; g_vt_attack = va; g_takeitem = ti_; g_fight = gf_; cfg_cs_on = 0; cfg_weapon_attack = wa; cfg_no_blow = nb; cfg_ad_player = pl; cfg_ad_on = ads; cfg_am_ai = ai; memcpy(cfg_amtag, am, sizeof am); init_tag(); core_not_ally = na_;
        memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); *(uint8_t **)(cu.obj + 0xDC8) = NULL;
    }
    {   /* 0.1.49 [Stare] Vehicles: a hull of 140 x 72 round (1000, 1000), its long side along x */
        static fake_t vm, vt_; static uint8_t vb[0x400], vo[0x100]; static void *vk[2], *vp[1];
        void **vf = g_vt_fight, **va = g_vt_attack; mkmove_t mk = g_mkmove; mvchange_t mc = g_mvchange; int rp = cfg_replace, vo_ = cfg_veh_on, fail = 0; uint8_t (*na_)(void *, void *) = core_not_ally;
        float (*hn)(const float *, const uint8_t *, const uint8_t *, float *) = core_hull_near;
        memset(&vm, 0, sizeof vm); memset(&vt_, 0, sizeof vt_); memset(vb, 0, sizeof vb); memset(vo, 0, sizeof vo);
        memset(g_pend, 0, sizeof g_pend); memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); core_not_ally = NULL; core_hull_near = t_hull_box; t_hb_x = 70.0f; t_hb_y = 36.0f;
        vm.obj[0x30] = 6; vt_.obj[0x30] = 2; vm.obj[0xDA8] = 1; vt_.obj[0xDA8] = 2; *(uint32_t *)(vm.obj + 0xC0) = 40; *(uint32_t *)(vt_.obj + 0xC0) = 41;
        fake_vec(vm.obj + cfg_enttags, vm.tags, "melee_stance", "has_melee_weapon", NULL); fake_vec(vt_.obj + cfg_enttags, vt_.tags, "tank", NULL, NULL);
        *(float *)(vt_.obj + 0x74) = *(float *)(vt_.obj + 0x78) = 1000.0f; *(float *)(vm.obj + 0x74) = 1079.0f; *(float *)(vm.obj + 0x78) = 1000.0f;
        g_vt_fight = (void **)0x8888; g_vt_attack = (void **)0x7777; g_mkmove = f_mkmove; g_mvchange = NULL; g_flush_inquant = 1; cfg_replace = 1; cfg_stare = cfg_stare_veh = cfg_veh_on = 1;
        *(void **)vo = (void *)0x7777; *(uint32_t *)(vo + 0x48) = 1; *(void **)(vo + 0x58) = vt_.obj;
        vk[0] = vo; vp[0] = vk; *(uint32_t *)(vb + 0x39C) = 0x1000; *(int32_t *)(vb + 0x88) = 1; *(void **)(vb + 0x70) = vp; *(uint64_t *)(vb + 0x78) = 1; *(uint8_t **)(vm.obj + 0xDC8) = vb;
        f_clock += 200000; g_poll_last = 0; known_note(vm.obj, f_clock); mine_add(vm.obj, vo, order_vt(vo)); last_t *vl = last_of(vm.obj, 1); last_order(vl, vt_.obj, 79.0f, f_clock); vl->phase = 2; own_note(vl, vo);
#define VPOLL(ms) (f_clock += (ms), g_poll_last = 0, order_poll(NULL, f_clock))
#define VFLUSH() (f_clock += 50, f_nfl = 0, charge_flush(NULL))
        /* (a) 79 in front of the tank, 9 from its nose: nothing before VehicleStareMs, then to its side, inside the blade's range, clear of the hull */
        uint32_t n0 = st_vstare; int m0 = f_moves; float np[3], q[3], r;
        for (int i = 0; i < 6; i++) VPOLL(250);
        if (st_vstare != n0) fail |= 1;
        VPOLL(250); if (st_vstare != n0 + 1) fail |= 2;
        VFLUSH(); q[0] = f_mv_xy[0]; q[1] = f_mv_xy[1]; q[2] = 0.0f; r = sqrtf((q[0] - 1000.0f) * (q[0] - 1000.0f) + (q[1] - 1000.0f) * (q[1] - 1000.0f));
        if (f_moves != m0 + 1 || f_nfl != 1 || f_fl[0] != 5 || vl->phase != 3 || r > 64.0f || t_hull_box(q, NULL, vt_.obj, np) < 9.0f) fail |= 4;
        /* (b) while the step runs: nothing; when it is over: the attack order on the vehicle, once */
        vk[0] = f_mvord; m0 = f_orders; VPOLL(150); VFLUSH(); if (f_nfl) fail |= 8;
        *(int32_t *)(vb + 0x88) = 0; VPOLL(50); VFLUSH(); if (f_nfl != 1 || f_moves != 0 + f_moves || vl->phase != 2 || f_orders != m0 + 1) fail |= 16;
        *(int32_t *)(vb + 0x88) = 1; vk[0] = vo; own_note(vl, vo); VPOLL(250); VFLUSH(); if (f_nfl) fail |= 32;
        /* (c) 40 from the side of the hull: straight in, ClearUnits from it */
        vl->sg_n = 0; *(float *)(vm.obj + 0x74) = 1000.0f; *(float *)(vm.obj + 0x78) = 1076.0f; for (int i = 0; i < 8; i++) VPOLL(250);
        VFLUSH(); if (fabsf(f_mv_xy[0] - 1000.0f) > 0.1f || fabsf(f_mv_xy[1] - 1050.0f) > 0.1f) fail |= 64;
        /* (d) sent elsewhere by the player during the step: no attack order after it */
        static uint8_t om[0x100]; *(void **)om = (void *)0x9999; vk[0] = om; VPOLL(250); *(int32_t *)(vb + 0x88) = 0; VPOLL(250); VFLUSH(); if (f_nfl || vl->sg_veh) fail |= 128;
        *(int32_t *)(vb + 0x88) = 1; vk[0] = vo; vl->phase = 2; own_note(vl, vo);
        /* (e) a swing: never cut, and it counts as one after a step */
        fake_vec(vm.obj + cfg_enttags, vm.tags, "melee_stance", "has_melee_weapon", "sc_request_tag_fight_attack"); n0 = st_vstare; vl->sg_fix = f_clock; { uint32_t k0 = st_vstare_ok; for (int i = 0; i < 12; i++) VPOLL(250);
            if (st_vstare != n0 || vl->sg_n || st_vstare_ok != k0 + 1) fail |= 256; }
        fake_vec(vm.obj + cfg_enttags, vm.tags, "melee_stance", "has_melee_weapon", NULL);
        /* (f) a hull too wide for the blade (Knight, Baneblade): round the hull, MaxSteps, then the rest */
        t_hb_x = t_hb_y = 90.0f; *(float *)(vm.obj + 0x78) = 1097.0f; { uint32_t s0 = st_vstare_step, r0 = st_vstare_rest; for (int i = 0; i < 60 && st_vstare_rest == r0; i++) { VPOLL(250); if (st_vstare_step != s0 && g_pend[0].used && t_hull_box((float[3]){ g_pend[0].sx, g_pend[0].sy, 0 }, NULL, vt_.obj, np) < 10.0f) fail |= 512; memset(g_pend, 0, sizeof g_pend); }
            if (st_vstare_step != s0 + (uint32_t)cfg_stare_max || st_vstare_rest != r0 + 1) fail |= 1024; n0 = st_vstare; for (int i = 0; i < 12; i++) VPOLL(250); if (st_vstare != n0) fail |= 2048; }
        /* (h) 0.1.49 a Knight (reach 105 to its centre): from 111 straight in to 100, from 98 round it on the same circle */
        core_wide_reach = t_wide105; vl->sg_rest = 0; vl->sg_n = 0; *(float *)(vm.obj + 0x74) = 1000.0f; *(float *)(vm.obj + 0x78) = 1111.0f;
        { float w[2]; const char *ww = ""; if (!veh_spot(vm.obj, vt_.obj, 0, 66.0f, w, &ww) || fabsf(w[0] - 1000.0f) > 0.1f || fabsf(w[1] - 1099.75f) > 0.1f) fail |= 65536;
          *(float *)(vm.obj + 0x78) = 1098.0f; if (!veh_spot(vm.obj, vt_.obj, 0, 66.0f, w, &ww)) fail |= 131072;
          float wx = w[0] - 1000.0f, wy = w[1] - 1000.0f, wr = sqrtf(wx * wx + wy * wy); if (wr < 97.0f || wr > 105.0f || fabsf(w[0] - 1000.0f) < 50.0f) fail |= 262144; }
        core_wide_reach = NULL; *(float *)(vm.obj + 0x78) = 1097.0f;
        /* (g) not in the stance, an aircraft, switched off: nothing */
        vl->sg_rest = 0; fake_vec(vm.obj + cfg_enttags, vm.tags, "has_melee_weapon", NULL, NULL); n0 = st_vstare; for (int i = 0; i < 12; i++) VPOLL(250); if (st_vstare != n0) fail |= 4096;
        fake_vec(vm.obj + cfg_enttags, vm.tags, "melee_stance", "has_melee_weapon", NULL); fake_vec(vt_.obj + cfg_enttags, vt_.tags, "air_vehicle", NULL, NULL); for (int i = 0; i < 12; i++) VPOLL(250); if (st_vstare != n0) fail |= 8192;
        fake_vec(vt_.obj + cfg_enttags, vt_.tags, "tank", NULL, NULL); cfg_stare_veh = 0; for (int i = 0; i < 12; i++) VPOLL(250); if (st_vstare != n0) fail |= 16384;
        cfg_stare_veh = 1; for (int i = 0; i < 12; i++) VPOLL(250); if (st_vstare == n0) fail |= 32768;
        printf("0.1.49 stare watchdog against vehicles: failures 0x%X -> %s\n", fail, fail ? "FAIL" : "OK"); if (fail) fails++;
#undef VPOLL
#undef VFLUSH
        g_vt_fight = vf; g_vt_attack = va; g_mkmove = mk; g_mvchange = mc; cfg_replace = rp; cfg_veh_on = vo_; cfg_stare = cfg_stare_veh = 0; core_not_ally = na_; core_hull_near = hn; g_flush_inquant = 0; g_sm_defer = 0;
        memset(g_pend, 0, sizeof g_pend); memset(g_known, 0, sizeof g_known); memset(g_want, 0, sizeof g_want); *(uint8_t **)(vm.obj + 0xDC8) = NULL;
    }
    {   /* gem_melee 0.1.31: [Jump] AI jump pack jumps, against fake GEM Teleport exports */
        static fake_t jm, je, jt, jp, jx[6]; static uint8_t tie[0x40], tit[0x40], pbr[0x400]; uint8_t cj[0x20];
#define JPOS(f, x, y) do { *(float *)((f).obj + 0x74) = (x); *(float *)((f).obj + 0x78) = (y); *(float *)((f).obj + 0x7C) = 10.0f; } while (0)
#define JTI(ti, f) do { memset((ti), 0, sizeof (ti)); *(void **)((ti) + 0x18) = (f).obj; memcpy((ti) + 0x28, (f).obj + 0x74, 12); } while (0)
#define JNOTE(u, ti) jump_note(t42_ctx(cj, &bolter, &(u), (ti)))
#define JTRY(u, ti) (jump_reset(), f_clock += 50, JNOTE(u, ti), t_jq((u).obj) != NULL)
        int sv_ghost = cfg_ghost, sv_lead = cfg_lead; uint8_t (*sv_rel)(void *, void *) = core_not_ally; int (*sv_prop)(const uint8_t *, const char *) = core_def_has_prop;
        uint32_t sv_known = cfg_known_ms; cfg_known_ms = 300000;
        cfg_ghost = 1; cfg_lead = 1; core_not_ally = NULL; core_def_has_prop = NULL; g_ismanual = NULL; g_mgr = NULL;
        cfg_jump_on = 1; cfg_jump_player = 0; cfg_jump_inf = cfg_jump_veh = cfg_jump_follow = 1; cfg_jump_log = 0; cfg_charge = 1; cfg_ad_on = 1;
        g_tp_can = t_tp_can; g_tp_jump = t_tp_jump; g_jump_link = 1; t_can_ret = t_jump_ret = 1;
        g_clock = &f_clock; f_clock += 100000; jump_reset();
        memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_want, 0, sizeof g_want); memset(g_vel, 0, sizeof g_vel);
        memset(&jm, 0, sizeof jm); jm.obj[0x30] = 6; *(uint32_t *)(jm.obj + 0xC0) = 501; fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", NULL, NULL); JPOS(jm, 5000.0f, 5000.0f);
        memset(&je, 0, sizeof je); je.obj[0x30] = 6; je.obj[0xDA8] = 1; *(uint32_t *)(je.obj + 0xC0) = 502; fake_vec(je.obj + cfg_enttags, je.tags, "faction_x", NULL, NULL); JPOS(je, 5600.0f, 5000.0f); JTI(tie, je);
        memset(&jt, 0, sizeof jt); jt.obj[0x30] = 2; jt.obj[0xDA8] = 1; *(uint32_t *)(jt.obj + 0xC0) = 503; fake_vec(jt.obj + cfg_enttags, jt.tags, "tank", NULL, NULL); JPOS(jt, 5000.0f, 5700.0f); JTI(tit, jt);
        /* (a) an enemy infantryman 30 m out: queued once, landing 2.5 m short of him, GEM Teleport asked once */
        int c0 = t_cans; JNOTE(jm, tie);
        jpend_t *q = t_jq(jm.obj);
        int a1 = q && g_jpend_n == 1 && t_cans == c0 + 1 && q->tgt == je.obj && !q->veh && fabsf(q->xyz[0] - 5550.0f) < 0.01f && fabsf(q->xyz[1] - 5000.0f) < 0.01f
              && q->xyz[2] == 10.0f && fabsf(q->len - 550.0f) < 0.01f;
        JNOTE(jm, tie); int a2 = t_cans == c0 + 1 && g_jpend_n == 1;                          /* the same pair at the same clock value: not judged twice */
        /* (b) given only by a later pick of another unit */
        int n0 = t_jumps; jump_flush(je.obj); int b1 = t_jumps == n0 && g_jpend_n == 1;       /* the clock value it was queued at */
        f_clock += 50; jump_flush(jm.obj); int b2 = t_jumps == n0 && g_jpend_n == 1;          /* its own scan */
        unit_t *ju = unit_of(jm.obj, 1); give_up(ju, f_clock);                                  /* 0.1.53: the jump ends the giving up */
        jump_flush(je.obj);
        int b3 = !ju->nr_until && !ju->gb_ms && t_jumps == n0 + 1 && t_jump_ent == jm.obj && fabsf(t_jump_xyz[0] - 5550.0f) < 0.01f && g_jpend_n == 0 && st_jump_go >= 1 && in_manual(jm.obj);
        /* (c) the landing: too early, GEM Teleport's lock still on, then the charge / fight order for a unit with its blade out */
        jrec_t *jr = jrec_of(jm.obj, 0);
        JPOS(jm, 5560.0f, 5000.0f); fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", "has_melee_weapon", NULL);
        f_clock += 1500; JNOTE(jm, tie); int l1 = jr && jr->follow && !t_pq(jm.obj, je.obj);
        f_clock += 1500; t_can_ret = -2; JNOTE(jm, tie); int l2 = jr && jr->follow && !t_pq(jm.obj, je.obj);
        t_can_ret = 1; f_clock += 700; JNOTE(jm, tie); int l3 = jr && !jr->follow && t_pq(jm.obj, je.obj) && !t_jq(jm.obj);
        memset(g_pend, 0, sizeof g_pend);
        /* (d) no new jump while the last one runs, under the cooldown tag, or before UnitRetryMs is over */
        JPOS(jm, 5000.0f, 5000.0f); fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", NULL, NULL);
        c0 = t_cans; f_clock += 50; JNOTE(jm, tie); int d1 = !t_jq(jm.obj) && t_cans == c0;   /* 3.8 s after the order */
        f_clock += 2000; fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", "tp_cooldown", NULL);
        JNOTE(jm, tie); int d2 = !t_jq(jm.obj) && t_cans == c0;
        f_clock += 500; fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", NULL, NULL);
        JNOTE(jm, tie); int d3 = !t_jq(jm.obj) && t_cans == c0;
        f_clock += 600; JNOTE(jm, tie); int d4 = t_jq(jm.obj) != NULL && t_cans == c0 + 1;
        uint32_t rf0 = st_jump_ref; n0 = t_jumps; t_jump_ret = -7; f_clock += 50; jump_flush(je.obj); t_jump_ret = 1;
        int d5 = t_jumps == n0 + 1 && st_jump_ref == rf0 + 1 && g_jpend_n == 0 && !in_manual(jm.obj);   /* refused by the engine: counted, nothing held */
        f_clock += 500; JNOTE(jm, tie); int d6 = !t_jq(jm.obj);                                /* and not asked again before UnitRetryMs */
        /* (e) a human player's unit: PlayerUnits */
        memset(&jp, 0, sizeof jp); jp.obj[0x30] = 6; *(uint32_t *)(jp.obj + 0xC0) = 510; fake_vec(jp.obj + cfg_enttags, jp.tags, "jetpack_unit", NULL, NULL); JPOS(jp, 5000.0f, 5000.0f);
        memset(pbr, 0, sizeof pbr); pbr[0x398] = 1; *(uint8_t **)(jp.obj + 0xDC8) = pbr;
        int e1 = !JTRY(jp, tie); cfg_jump_player = 1; int e2 = JTRY(jp, tie); cfg_jump_player = 0;
        /* (f) who does not jump, and at whom */
        int f0 = JTRY(jm, tie);                                                                /* the plain case again */
        JPOS(je, 5300.0f, 5000.0f); JTI(tie, je); int f1 = !JTRY(jm, tie);                    /* jump length 250: under MinDistance */
        JPOS(je, 6200.0f, 5000.0f); JTI(tie, je); int f2 = !JTRY(jm, tie);                    /* 1150: over MaxDistance */
        JPOS(je, 5600.0f, 5000.0f); JTI(tie, je);
        fake_vec(jm.obj + cfg_enttags, jm.tags, "faction_sm", NULL, NULL); int f3 = !JTRY(jm, tie);   /* no UnitTag */
        fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", "start_personage", NULL); int f4 = !JTRY(jm, tie);   /* the jumper is down */
        fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", "tp_jetpack", NULL); int f5 = !JTRY(jm, tie);        /* in a jump (SkipTags) */
        fake_vec(jm.obj + cfg_enttags, jm.tags, "jetpack_unit", NULL, NULL);
        *(uint32_t *)(jm.obj + 0x1C0) = 1u << 28; int f6 = !JTRY(jm, tie); *(uint32_t *)(jm.obj + 0x1C0) = 0;       /* seated */
        *(void **)(jm.obj + 0xDE0) = jm.obj; *(void **)(jm.obj + 0xDD8) = jm.obj; g_ismanual = (ismanual_t)f_manual; f_manual_v = 1;
        int f7 = !JTRY(jm, tie); f_manual_v = 0; int f7b = JTRY(jm, tie); f7 = f7 && f7b; g_ismanual = NULL;       /* direct control */
        *(void **)(jm.obj + 0xDE0) = NULL; *(void **)(jm.obj + 0xDD8) = NULL;
        je.obj[0xDA8] = 0; int f8 = !JTRY(jm, tie); je.obj[0xDA8] = 1;                         /* same owner */
        jm.obj[0xDA8] = 3; je.obj[0xDA8] = 4; core_not_ally = t_rel_ally34; int f9 = !JTRY(jm, tie);   /* an ally by the engine's live relation */
        core_not_ally = NULL; int f10 = JTRY(jm, tie); jm.obj[0xDA8] = 0; je.obj[0xDA8] = 1;
        fake_vec(je.obj + cfg_enttags, je.tags, "start_personage", NULL, NULL); int f11 = !JTRY(jm, tie);            /* the enemy is down */
        fake_vec(je.obj + cfg_enttags, je.tags, "forcefield", NULL, NULL); int f12 = !JTRY(jm, tie);                 /* [Jump] IgnoreTargetTags */
        fake_vec(je.obj + cfg_enttags, je.tags, "no_target", NULL, NULL); f12 = f12 && !JTRY(jm, tie);
        fake_vec(je.obj + cfg_enttags, je.tags, "hidden", NULL, NULL); int f13 = !JTRY(jm, tie);                     /* the stance list */
        fake_vec(je.obj + cfg_enttags, je.tags, "faction_x", NULL, NULL);
        *(uint32_t *)(je.obj + 0x1C0) = 1u << 28; int f14 = !JTRY(jm, tie); *(uint32_t *)(je.obj + 0x1C0) = 0;       /* crew / passenger */
        *(float *)(tie + 0x28) = 7600.0f; int f15 = !JTRY(jm, tie); cfg_ghost = 0; f15 = f15 && JTRY(jm, tie); cfg_ghost = 1; JTI(tie, je);   /* ghost record */
        t_can_ret = -3; int f16 = !JTRY(jm, tie); t_can_ret = 1; f_clock += 500; JNOTE(jm, tie); f16 = f16 && !t_jq(jm.obj);   /* GEM Teleport says no: UnitRetryMs */
        f_clock += 600; JNOTE(jm, tie); f16 = f16 && t_jq(jm.obj) != NULL;
        g_jump_link = -1; int f17 = !JTRY(jm, tie); g_jump_link = 1;                           /* no exports: nothing */
        cfg_jump_inf = 0; int f18 = !JTRY(jm, tie); cfg_jump_inf = 1;
        /* (g) vehicles: landing 7 m short; walkers / aircraft (tags), superheavies (def prop) and Vehicles=0 are left out */
        int g1 = JTRY(jm, tit); q = t_jq(jm.obj);
        g1 = g1 && q && q->veh && fabsf(q->xyz[0] - 5000.0f) < 0.01f && fabsf(q->xyz[1] - 5560.0f) < 0.01f && fabsf(q->len - 560.0f) < 0.01f;
        fake_vec(jt.obj + cfg_enttags, jt.tags, "tank", "chassis_halt", NULL); int g2 = !JTRY(jm, tit);
        fake_vec(jt.obj + cfg_enttags, jt.tags, "air_vehicle", NULL, NULL); g2 = g2 && !JTRY(jm, tit);
        fake_vec(jt.obj + cfg_enttags, jt.tags, "tank", NULL, NULL);
        core_def_has_prop = t_def_prop; t_prop_ent = jt.obj; int g3 = !JTRY(jm, tit); t_prop_ent = NULL; g3 = g3 && JTRY(jm, tit); core_def_has_prop = NULL;
        cfg_jump_veh = 0; int g4 = !JTRY(jm, tit); cfg_jump_veh = 1;
        /* (h) MaxPerTarget: five jumps at one enemy per TargetWindowMs, queued ones counted */
        jump_reset(); f_clock += 50;
        for (int i = 0; i < 6; i++) {
            memset(&jx[i], 0, sizeof jx[i]); jx[i].obj[0x30] = 6; *(uint32_t *)(jx[i].obj + 0xC0) = 520 + (uint32_t)i;
            fake_vec(jx[i].obj + cfg_enttags, jx[i].tags, "jetpack_unit", NULL, NULL); JPOS(jx[i], 5000.0f, 5000.0f + 10.0f * (float)i);
            JNOTE(jx[i], tie);
        }
        int h1 = g_jpend_n == 5 && !t_jq(jx[5].obj);
        n0 = t_jumps; f_clock += 50; jump_flush(je.obj); int h2 = t_jumps == n0 + 5 && g_jpend_n == 0;
        f_clock += 50; JNOTE(jx[5], tie); int h3 = !t_jq(jx[5].obj);
        f_clock += 6100; JNOTE(jx[5], tie); int h4 = t_jq(jx[5].obj) != NULL;
        /* (i) a moving enemy is led LeadSeconds along its course */
        jump_reset(); memset(g_vel, 0, sizeof g_vel); f_clock += 5000; vel_note(je.obj, f_clock);
        for (int k = 1; k <= 3; k++) { f_clock += 500; JPOS(je, 5600.0f, 5000.0f + 50.0f * (float)k); vel_note(je.obj, f_clock); }
        JTI(tie, je); int i1 = JTRY(jm, tie); q = t_jq(jm.obj);
        i1 = i1 && q && q->lead > 280.0f && q->lead < 300.0f && q->xyz[1] > 5400.0f && q->xyz[0] < 5600.0f;
        JPOS(je, 5600.0f, 5000.0f); JTI(tie, je); memset(g_vel, 0, sizeof g_vel);
        /* (j) a queued jump no pick gave in time is dropped */
        int j1 = JTRY(jm, tie); uint32_t dr0 = st_jump_drop; n0 = t_jumps; f_clock += 2000; jump_flush(je.obj);
        j1 = j1 && t_jumps == n0 && st_jump_drop == dr0 + 1 && g_jpend_n == 0;
        /* (k) the landing, blade on the belt: the draw and the wanted fight order */
        jump_reset(); memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_want, 0, sizeof g_want);
        f_clock += 50; JNOTE(jm, tie); f_clock += 50; jump_flush(je.obj);
        JPOS(jm, 5560.0f, 5000.0f); melee_known(jm.obj); unit_of(jm.obj, 1)->ad_draw_ms = 0; f_clock += 4000; JNOTE(jm, tie);
        int k1 = 0, k2 = 0;
        for (int i = 0; i < NWANT; i++) if (g_want[i].used && g_want[i].unit == jm.obj && g_want[i].tgt == je.obj) k1 = 1;
        for (int i = 0; i < NDPEND; i++) if (g_dpend[i].used && g_dpend[i].unit == jm.obj) k2 = 1;
        JPOS(jm, 5000.0f, 5000.0f);
        /* (l) through the hook: a scan pick queues the jump, a later pick of another unit gives it */
        jump_reset(); memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_want, 0, sizeof g_want);
        g_scan_lo = (uint8_t *)1; g_scan_hi = (uint8_t *)(~(uintptr_t)0); g_frame_state = 2;
        f_clock += 20000; ms_hook(t42_ctx(cj, &bolter, &jm, tie)); int m1 = t_jq(jm.obj) != NULL;
        n0 = t_jumps; f_clock += 50; { static uint8_t tim[0x40]; JTI(tim, jm); ms_hook(t42_ctx(cj, &bolter, &je, tim)); }
        int m2 = t_jumps == n0 + 1 && t_jump_ent == jm.obj && g_jpend_n == 0;
        g_frame_state = 0; g_scan_lo = g_scan_hi = NULL;
        /* (n) 0.1.48-g1: LeapTag units (the Lictor): own distances, stand-off and lead; the jump pack's stay as they are */
        jump_reset(); memset(g_vel, 0, sizeof g_vel); f_clock += 5000;
        fake_vec(jm.obj + cfg_enttags, jm.tags, "soldier", "tyr_lictor_tx_00", NULL);
        JPOS(je, 5300.0f, 5000.0f); JTI(tie, je); int p1 = JTRY(jm, tie); q = t_jq(jm.obj);        /* 15 m: too near for a jump pack (f1), a leap */
        p1 = p1 && q && fabsf(q->xyz[0] - 5280.0f) < 0.01f && fabsf(q->len - 280.0f) < 0.01f && !q->veh;
        JPOS(je, 5210.0f, 5000.0f); JTI(tie, je); int p2 = !JTRY(jm, tie);                        /* 190: under LeapMinDistance */
        JPOS(je, 5600.0f, 5000.0f); JTI(tie, je); int p3 = !JTRY(jm, tie);                        /* 580: over LeapMaxDistance */
        JPOS(je, 5300.0f, 5000.0f); JTI(tie, je);
        fake_vec(jm.obj + cfg_enttags, jm.tags, "tyr_lictor_tx_00", "tp_leap", NULL); int p4 = !JTRY(jm, tie);       /* in a leap (SkipTags) */
        fake_vec(jm.obj + cfg_enttags, jm.tags, "tyr_lictor_tx_00", "tp_cooldown", NULL); int p5 = !JTRY(jm, tie);
        fake_vec(jm.obj + cfg_enttags, jm.tags, "tyr_lictor_tx_00", "jetpack_unit", NULL); int p6 = !JTRY(jm, tie);  /* both tags: the jump pack's rules */
        fake_vec(jm.obj + cfg_enttags, jm.tags, "tyr_lictor_tx_00", NULL, NULL);
        memset(pbr, 0, sizeof pbr); pbr[0x398] = 1; *(uint8_t **)(jm.obj + 0xDC8) = pbr; int p7 = !JTRY(jm, tie); *(uint8_t **)(jm.obj + 0xDC8) = NULL;   /* a player's Lictor */
        char lt0 = cfg_jump_ltag[0][0]; cfg_jump_ltag[0][0] = 0; int p8 = !JTRY(jm, tie); cfg_jump_ltag[0][0] = lt0;        /* LeapTag empty */
        char ut0 = cfg_jump_utag[0][0]; cfg_jump_utag[0][0] = 0; int p9 = JTRY(jm, tie); cfg_jump_utag[0][0] = ut0;         /* UnitTag empty: leaps go on */
        jump_reset(); memset(g_vel, 0, sizeof g_vel); f_clock += 5000; JPOS(je, 5400.0f, 5000.0f); vel_note(je.obj, f_clock);
        for (int k = 1; k <= 3; k++) { f_clock += 500; JPOS(je, 5400.0f, 5000.0f + 50.0f * (float)k); vel_note(je.obj, f_clock); }
        JTI(tie, je); int p10 = JTRY(jm, tie); q = t_jq(jm.obj); p10 = p10 && q && q->lead > 170.0f && q->lead < 180.0f;    /* 100 units/s x 1.75 s */
        JPOS(jt, 5000.0f, 5400.0f); JTI(tit, jt); int p11 = JTRY(jm, tit); q = t_jq(jm.obj); p11 = p11 && q && q->veh && fabsf(q->len - 260.0f) < 0.01f;   /* a vehicle: StandOffVehicle */
        int okp = p1 && p2 && p3 && p4 && p5 && p6 && p7 && p8 && p9 && p10 && p11;
        fprintf(stderr, "gem_melee 0.1.48-g1 leap: 15 m %d near %d far %d leaping %d cooldown %d both tags %d player's %d LeapTag= %d UnitTag= %d lead %d vehicle %d -> %s\n",
                p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, okp ? "OK" : "FAIL");
        if (!okp) fails++;
        int okj = a1 && a2 && b1 && b2 && b3 && l1 && l2 && l3 && d1 && d2 && d3 && d4 && d5 && d6 && e1 && e2 && f0 && f1 && f2 && f3 && f4 && f5 && f6 && f7 && f8
               && f9 && f10 && f11 && f12 && f13 && f14 && f15 && f16 && f17 && f18 && g1 && g2 && g3 && g4 && h1 && h2 && h3 && h4 && i1 && j1 && k1 && k2 && m1 && m2;
        /* on stderr: the test's stdout must stay the 0.7.42 reference line for line (parity P-2); build.py prints stderr */
        fprintf(stderr, "gem_melee 0.1.31 jump: queued %d once %d | given: same clock %d own scan %d other pick %d | landing: early %d locked %d fight order %d belt draw %d%d | "
               "busy %d cooldown %d retry %d again %d engine refusal %d%d | player unit %d PlayerUnits=1 %d | plain %d near %d far %d no tag %d down %d jumping %d seated %d "
               "direct %d own %d ally %d not ally %d enemy down %d ignore %d stance ignore %d crew %d ghost %d teleport no %d no exports %d Infantry=0 %d | "
               "vehicle %d skip tags %d skip prop %d Vehicles=0 %d | per target: queued %d given %d full %d window %d | lead %d | stale %d | hook: queued %d given %d -> %s\n",
               a1, a2, b1, b2, b3, l1, l2, l3, k1, k2, d1, d2, d3, d4, d5, d6, e1, e2, f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15, f16, f17, f18,
               g1, g2, g3, g4, h1, h2, h3, h4, i1, j1, m1, m2, okj ? "OK" : "FAIL");
        if (!okj) fails++;
        jump_reset(); memset(g_pend, 0, sizeof g_pend); memset(g_dpend, 0, sizeof g_dpend); memset(g_want, 0, sizeof g_want); memset(g_vel, 0, sizeof g_vel);
        g_tp_can = g_tp_jump = NULL; g_jump_link = 0; cfg_ghost = sv_ghost; cfg_lead = sv_lead; core_not_ally = sv_rel; core_def_has_prop = sv_prop; cfg_known_ms = sv_known;
#undef JPOS
#undef JTI
#undef JNOTE
#undef JTRY
    }
    /* gem_melee 0.1.32: fauna as infantry */
    {
        static fake_t fa, fu; static uint8_t fti[0x40]; uint8_t fc[0x20] = { 0 };
        int (*sv_prop)(const uint8_t *, const char *) = core_def_has_prop; takeitem_t sv_take = g_takeitem;
        memset(&fa, 0, sizeof fa); fa.obj[0x30] = 2; fa.obj[0xDA8] = 1;
        memset(&fu, 0, sizeof fu); fu.obj[0x30] = 6;
        fake_vec(fu.obj + cfg_enttags, fu.tags, "faction_ig", NULL, NULL);
        *(void **)(fti + 0x18) = fa.obj; *(float *)(fti + 0x28) = 140.0f;
        *(void **)(fc + 8) = fu.obj; *(void **)(fc + 0x10) = fti;
        f_clock += 60000; g_takeitem = (takeitem_t)(void *)f_nop;
        core_def_has_prop = NULL;
        *(void **)fc = hvy.obj;    int q1 = ms_decide(fc) == REJECT;                    /* a plain vehicle: no stance, refused */
        core_def_has_prop = t_def_prop; t_prop_ent = fa.obj; strcpy(cfg_fm_prop, "superheavy");
        int q2 = is_fauna(fa.obj) && ms_decide(fc) == PASS;                             /* fauna, far: engine's choice, melee seen */
        *(void **)fc = bolter.obj; int q3 = ms_decide(fc) == PASS;                      /* at 140 before any scan: gun kept */
        scan_note(fc);                                                                  /* 140 <= Distance 100 + DrawExtra 60 */
        int q4 = ms_decide(fc) == REJECT;                                               /* hold: gun refused */
        *(void **)fc = hvy.obj;    int q5 = ms_decide(fc) == MELEE;                     /* ... and the blade is taken */
        f_clock += 60000;
        *(float *)(fti + 0x28) = 200.0f; scan_note(fc);
        *(void **)fc = bolter.obj; int q6 = ms_decide(fc) == PASS;                      /* beyond the draw range: gun again */
        cfg_fm_on = 0; *(float *)(fti + 0x28) = 140.0f; scan_note(fc);
        int q7 = ms_decide(fc) == PASS; *(void **)fc = hvy.obj; q7 = q7 && ms_decide(fc) == REJECT;   /* Enabled=0: the vehicle rule */
        cfg_fm_on = 1; strcpy(cfg_fm_prop, "fauna_main"); t_prop_ent = NULL; core_def_has_prop = sv_prop; g_takeitem = sv_take;
        memset(g_dpend, 0, sizeof g_dpend);
        int okf = q1 && q2 && q3 && q4 && q5 && q6 && q7;
        fprintf(stderr, "gem_melee 0.1.32 fauna: vehicle refused %d | fauna far %d gun kept %d | in draw range: gun refused %d blade %d | out of range %d | off %d -> %s\n",
                q1, q2, q3, q4, q5, q6, q7, okf ? "OK" : "FAIL");
        if (!okf) fails++;
    }
    printf("filter: %zu cases + 3 hook cases + charge, %d failed\n", sizeof c / sizeof c[0], fails);
    if (fails) bad = 1;
    if (!g_t_amtag) {   /* 0.7.42 review: every case again in a fresh process (clean tables and counters) with AutoMeleeTag on */
        char me[MAX_PATH], cmd[MAX_PATH + 16]; DWORD ec = 1, le = 0;
        STARTUPINFOA si; PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE); si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE); si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        fflush(stdout); fflush(stderr);
        DWORD ml = GetModuleFileNameA(NULL, me, MAX_PATH);
        if (ml && ml < MAX_PATH) {
            snprintf(cmd, sizeof cmd, "\"%s\" --amtag", me);
            if (CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &ec);
                CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            } else le = GetLastError();
        }
        if (le) printf("second pass: could not start (%lu)\n", le);
        printf("second pass (AutoMeleeTag on, every fake unit tagged): %s\n", ec ? "FAILED" : "OK");
        if (ec) bad = 1;
    }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad;
}
#endif
