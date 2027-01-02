/* GEM UnitHistory page test (0.52): the dll's own source, not its self test build, between a made-up engine and a made-up clock.
   Kills go through hk_kill_human / hk_kill_actor, the loaded army through hk_view_event, the page's own update and clicks through its hooks, the
   record through its file.
   uh_page_test.exe <empty folder> [campaigns [seed]] ; build.bat test runs it */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static ULONGLONG h_tick = 1000000;
static ULONGLONG h_now(void) { return h_tick; }
#define GetTickCount64 h_now
#define DllMain uh_DllMain
#include <io.h>
static int h_full;                                                        /* 1 = the drive is full */
static int h_commit(int fd) { (void)fd; return h_full ? -1 : 0; }
#define _commit h_commit
#include "gem_unithistory.c"
#undef GetTickCount64
#include "uh_test_pool.inc"

/* ---- the made-up engine: squads with places ---- */
enum { MAN, TERM, VEH, GUN };
/* breed "" = empty place ; out = the body is deleted ; tag = marked by the possession handler, in this battle or an earlier one ; noown = without the player's tag ; foe = the enemy's: his number ; in = sits in the vehicle of this squad (+ 1) ;
   told = the game has counted the loss of this vehicle, it does that once ; sunk = never brought home ; used = it has used itself up: 1 = it has the tag, 2 = and it is player 0's ; dead = the engine's flag (a vehicle: destroyed) ; t = who he is, -1 and -2 an enemy */
typedef struct { uint32_t id; int kind, battles, marked, kills, there, out, tag, noown, foe, in, told, sunk, used, dead, t; char breed[48], who[24], extra_tag[24]; } HU;
typedef struct { char unit[40]; int np; HU u[14]; } HS;
typedef struct { int n; HS s[120]; } HA;
static HA hP;                                                             /* the squads as the engine has them now */
#define HE 1800
enum { E_SZ = 0x800 };
static void *h_vtS[4], *h_vtA[4], *h_vtH[4], *h_vtV[64], *h_vtX[4], *h_vtP[80];
static uint8_t h_squads[0x100], h_recs[130][0x108], h_unit[130][0x100], h_view[0x2000], h_panel[0x2000], h_pts[16][0x100], *h_ents, *h_tags;
static uint32_t h_memb[130 * 14];
static HU *h_of[HE]; static int h_ne; static char h_tagtxt[HE][24], h_camp[64];
static uint8_t *h_ent(int i) { return h_ents + (size_t)i * E_SZ; }
static uint8_t *h_objof(const HU *u) { for (int i = 0; i < h_ne; i++) if (h_of[i] == u) return h_ent(i); return NULL; }
static HU *h_loose;                                                       /* a unit in no squad that stays on the map from one kill to the next */
static void *h_byId(const uint32_t *id) { for (int i = 0; i < h_ne; i++) if (h_of[i]->id == *id && !h_of[i]->out) return h_of[i]->there ? h_ent(i) : NULL; return NULL; }
static void *h_name(const uint8_t *human, MsString *s)
{
    const char *w = h_of[(human - h_ents) / E_SZ]->who; size_t n = strlen(w);
    if (n < 16) { memcpy(s->u.buf, w, n + 1); s->cap = 15; } else { s->u.ptr = w; s->cap = 0x1000; }
    s->size = n;
    return s;
}
static void h_freed(void *p, size_t n) { (void)p; (void)n; }
#define H_UC 60000
static int h_uc[H_UC]; static char h_uctxt[HE][16];                       /* the purchase tag of a unit (unit limits), by who he is */
static int h_inb;                                                         /* 1 = a battle: who is sent in is player 2's ; who is not, and everybody on the page, player 0's (seen in the saves) ; 2 = the army is home and player 0's again, whoever is not in it is still there */
static uint8_t h_local; static int h_me = 2, h_pageNo;                    /* the engine's "local player", its value in a battle, on the page */
static uint8_t *h_put(HU *u, int in)                                      /* in = he is in the battle, whatever his marker says */
{
    int i = h_ne++; uint8_t *e = h_ent(i), *c = e + o_tags, *t = h_tags + (size_t)i * 12 * TAG_SIZE; int human = u->kind == MAN, n = 0;
#define H_TAG(x) ms_view((MsString *)(t + TAG_SIZE * n++ + TAG_STR), x)
    memset(e, 0, E_SZ); h_of[i] = u;
    VT(e) = human ? h_vtH : h_vtA; U8(e, O_ENT_FLAGS) = (uint8_t)(ENT_ACTOR | (human ? ENT_HUMAN : ENT_VEHICLE));
    ms_view((MsString *)(e + (human ? O_HUMAN_BREED : O_ENT_NAME)), u->breed); U32(e, O_ENT_ID) = u->id;
    *(uint8_t **)(e + O_STATS) = e + 0x1A0; I32(e, 0x1A0 + STAT_INF) = u->kills;
    I32(e, O_HUMAN_NAMEID) = u->who[0] ? 1 : -1; I32(e, O_HUMAN_NAMEID + 4) = 1; U8(e, O_OWNER) = (uint8_t)(u->t < 0 ? 1 : u->used > 1 ? 0 : u->foe ? u->foe : (h_inb && in) || (h_inb == 1 && u->marked) ? h_me : 0);
    if (human) { PTR(e, O_ENT_BODY) = e + 0x600; PTR(e + 0x600, O_BODY_LIFE) = e + 0x640; U32(e + 0x640, O_LIFE_FLAGS) = 0x5A04u | (uint32_t)u->dead; }
    *(uint8_t **)(c + TC_SELF_A) = c; *(uint8_t **)(c + TC_SELF_B) = c;
    if (u->t >= 0 && !u->noown) H_TAG(cfg_usertag);
    if (u->battles) { snprintf(h_tagtxt[i], 24, "uh_b_%d", u->battles); H_TAG(h_tagtxt[i]); }
    if (u->marked) H_TAG(cfg_marker);
    if (u->extra_tag[0]) H_TAG(u->extra_tag);
    if (u->kind == GUN) H_TAG(cfg_emptag);
    if (u->tag) H_TAG(u->kind == VEH || u->kind == GUN ? cfg_posstag : cfg_posscrew);
    if (!human && u->dead) H_TAG("destroyed");
    if (u->sunk) H_TAG("no_scavenge");
    if (u->used) H_TAG("pod_spent");
    if (u->t > 0 && u->t < H_UC && h_uc[u->t]) { snprintf(h_uctxt[i], 16, "uc_%d", h_uc[u->t]); H_TAG(h_uctxt[i]); }
#undef H_TAG
    *(uint8_t **)(c + TC_VEC_BEG) = t; *(uint8_t **)(c + TC_VEC_END) = t + TAG_SIZE * n;
    return e;
}
/* hP into the engine's objects ; list 0 = there is no squad list (a page that is loading) */
static int h_ever;                                                        /* the program has had an army: its list of squads is emptied from then on, never missing */
static void h_build(int list)
{
    uint32_t *m = h_memb; h_ne = 0; h_ever |= list && hP.n; if (h_inb) h_local = (uint8_t)h_me;
    for (int s = 0; s < hP.n; s++) {
        HS *q = &hP.s[s]; uint8_t *r = h_recs[s]; memset(r, 0, 0x108); I32(r, 0) = s + 7; PTR(r, O_REC_MEMB) = (uint8_t *)m;
        for (int p = 0; p < q->np; p++) { int is = q->u[p].breed[0] && !q->u[p].out; *m++ = is ? q->u[p].id : NOBODY; if (is) h_put(&q->u[p], 0); }
        PTR(r, O_REC_MEMB + 8) = (uint8_t *)m; ms_view((MsString *)(h_unit[s] + O_UNIT_NAME), q->unit); PTR(r, O_REC_UNIT) = h_unit[s];
    }
    PTR(h_squads, SQ_VEC) = list && hP.n ? h_recs[0] : NULL; PTR(h_squads, SQ_VEC + 8) = list && hP.n ? h_recs[hP.n] : NULL;
    if (h_loose) h_put(h_loose, 1);
    for (int i = 0; i < h_ne; i++) {                                      /* the seats */
        uint8_t *e = h_ent(i), *v = h_of[i]->in && h_of[i]->in <= hP.n ? h_objof(&hP.s[h_of[i]->in - 1].u[0]) : NULL;
        if (v) { U32(e, O_LINK_FLAGS) = 1u << 28; PTR(e, O_LINK) = e + 0x780; PTR(e + 0x780, O_LINK_TO) = v; }
    }
}
/* the possession handler ("possessed_vehicle" in 40k_vehicle_main.inc): the vehicle of squad s, everybody in it and the dead in their seats are marked, lose the player's tag and are the enemy's */
static int h_side = 1;                                                    /* his number: 1 or 3 */
static void h_turnv(int s) { for (int k = 0; k < hP.n; k++) for (int p = 0; p < hP.s[k].np; p++) { HU *u = &hP.s[k].u[p]; if (u->breed[0] && !u->out && ((k == s && !p) || u->in == s + 1)) { u->tag = u->noown = 1; u->foe = h_side; } } h_build(1); }
static void h_turn(HS *q, int out) { int s = (int)(q - hP.s); for (int p = 1; p < q->np; p++) q->u[p].in = out >> p & 1 ? 0 : s + 1; h_turnv(s); }      /* with its own crew ; out = the places that are outside */
/* dcg/players_units: whoever is not the computer's gets the player's tag, those who turned as well (seen: 10 of 10 men, 3 of 4 vehicles) */
static void h_back(int hull) { for (int k = 0; k < hP.n; k++) for (int p = 0; p < hP.s[k].np; p++) { HU *u = &hP.s[k].u[p]; if (u->foe && u->tag && !u->dead && (hull || (u->kind != VEH && u->kind != GUN))) u->noown = 0; } h_build(1); }
static void h_word(HU *u, const char *w) { uint8_t *e = h_objof(u); if (!e) return; uint8_t *c = e + o_tags, *t = PTR(c, TC_VEC_END); ms_view((MsString *)(t + TAG_STR), w); PTR(c, TC_VEC_END) = t + TAG_SIZE; }
static void h_died(HU *u) { uint8_t *e = h_objof(u); u->dead = 1; if (u->kind != MAN) h_word(u, "destroyed"); else if (e) U32(e + 0x640, O_LIFE_FLAGS) |= 1; }      /* the engine's flag, on the object too */
static void h_sank(HU *u) { u->sunk = 1; h_word(u, "no_scavenge"); }
static void h_lose(HU *u, int kind);
/* "pod_dead" in 40k_spawners/astartes.inc: the pod gets the tag, is lost for the game, then it is player 0's and a wreck ; pod = 0: a Cyclops blows itself up, without a tag */
static void h_useup(HU *u, int pod) { if (pod) { u->used = 1; h_word(u, "pod_spent"); } h_lose(u, EV_LOST); if (pod) { u->used = 2; if (h_objof(u)) U8(h_objof(u), O_OWNER) = 0; } h_died(u); }
static int h_att;                                                         /* the session's flag: the next battle is an attack. The engine turns it round after every battle */
static void h_ses(const char *camp, int games, int won)
{
    uint8_t *s = h_view + O_VIEW_SESSION; snprintf(h_camp, sizeof h_camp, "%s", camp); U8(s, O_SES_ATTACK) = (uint8_t)h_att;
    I32(s, O_SES_GAMES) = games; I32(s, O_SES_WON) = won; ms_view((MsString *)(s + O_SES_NAME), h_camp);
    for (int i = 0; i < 10; i++) { memset(h_pts[i], 0, 0x100); ms_view((MsString *)(h_pts[i] + O_PT_OWNER + NAMEOBJ_STR), i < 3 ? "a" : "b"); }
    PTR(s, O_SES_POINTS) = camp[0] ? h_pts[0] : NULL; PTR(s, O_SES_POINTS + 8) = camp[0] ? h_pts[10] : NULL;
}
static void h_look(int ms, int bind) { h_tick += (ULONGLONG)ms; h_build(1); observe(h_view, bind); }
/* the page updates itself. A relic's free squad comes with that: 1 = the hook of GEM CampaignLink is inside ours, 2 = around it ; it buys, and that updates the page again */
static int h_gift; static HS h_giftSq;
static void h_give(void) { h_gift = 0; hP.s[hP.n++] = h_giftSq; h_build(1); hk_view_update(h_view, NULL, NULL, NULL); }
static void *h_viewUpdate(void *view, void *b, void *c, void *d) { (void)b; (void)c; (void)d; if (h_gift == 1) h_give(); return view; }
static void h_update(void) { g_convertAt = h_tick; hk_view_update(h_view, NULL, NULL, NULL); if (h_gift == 2) h_give(); }
/* the engine's handler of the event: on 1 the army is there, the page updates itself inside */
static const HA *h_coming; static int h_nested = 1;
static void *h_viewEvent(void *view, void *ev, void *a3, void *a4)
{
    (void)a3; (void)a4;
    if (U32(ev, EV_ID) == EV_ARMY && U32(ev, EV_VALUE) == 1 && view == h_view) { hP = *h_coming; h_build(1); if (h_nested) h_update(); }
    return view;
}
static void *h_quiet(void *a, void *b, void *c, void *d) { (void)b; (void)c; (void)d; return a; }
static void *h_nochild(void *d, MsString *s) { (void)d; (void)s; return NULL; }
/* a click on the page (0) or in one of its panels (1), so many ms after the last one: the engine changes the army and updates the page, all in its own handler */
static const HA *h_then;
static void *h_clicked(void *v, void *b, void *c, void *d) { (void)b; (void)c; (void)d; if (h_then) { hP = *h_then; h_then = NULL; h_build(1); h_update(); } return v; }
static void h_click(int ms, int panel, const HA *then)
{
    uint8_t ev[0x60]; memset(ev, 0, sizeof ev); U32(ev, EV_ID) = 9; h_tick += (ULONGLONG)ms; g_convertAt = h_tick; h_then = then;
    if (panel) hk_panel_notify2(h_panel, ev, NULL, NULL); else hk_view_notify(h_view, ev, NULL, NULL);
}
static void h_event(void *view, uint32_t id, uint32_t value) { uint8_t ev[0x60]; memset(ev, 0, sizeof ev); U32(ev, EV_ID) = id; U32(ev, EV_VALUE) = value; hk_view_event(view, ev, NULL, NULL); }
/* a campaign page opens as in the game: bound with an empty session, then the session, but no army yet: the list of squads is empty (nul = not there) */
static void h_first(const char *camp, int games, int won, int nul)
{
    h_inb = 0; h_local = (uint8_t)h_pageNo; h_ses("", 0, 0); hP.n = 0; h_build(0); h_tick += 700; observe(h_view, 1);
    h_event(h_view, EV_ARMY, 0);
    h_ses(camp, games, won); PTR(h_squads, SQ_VEC) = PTR(h_squads, SQ_VEC + 8) = h_ever && !nul ? h_recs[0] : NULL; h_tick += 300; observe(h_view, 0);
}
/* and on: looks while it loads, the army. The list is there and empty at one opening, not there at the next: the cases run twice, so that each one sees both (0.52)
   how: 1 = with the event ; 2 = looks while it loads see the list without its units ; 4 = more looks ; 8 = one right before the event */
static int h_nul;
static void h_open(const char *camp, int games, int won, const HA *army, int how)
{
    static HA in; in = *army; h_coming = &in;
    h_first(camp, games, won, h_nul = !h_nul);
    if (how & 2) { hP = in; for (int s = 0; s < hP.n; s++) for (int p = 0; p < hP.s[s].np; p++) hP.s[s].u[p].there = p > 1; h_build(1); h_tick += 900; observe(h_view, 0); if (how & 4) { h_tick += 2500; observe(h_view, 0); } }
    h_tick += how & 4 ? 14000 : 4000;
    if (how & 8) { h_look(0, 0); h_tick += 50; }
    if (how & 1) h_event(h_view, EV_ARMY, 1); else { hP = in; h_look(0, 0); }
}
#define H_FOE "mp/tg/warhammer/e%d"
static int h_foe, h_kinf, h_kveh;                                         /* the number of the last enemy who killed ; what the player's units have killed */
/* what the engine does with a loss (exe+0xA77450): it goes to the loss counters of the players 0 to 17, then to their units' statistics: whoever did it gets a kill if the two are enemies */
static uint8_t h_cnt[PLAYERS][0x60]; static int h_told, h_order, h_twice, h_say, h_flag; /* h_order 1 = the kill comes first ; h_twice 1 = a vehicle is counted as often as it is knocked out: neither is so in the game ; h_flag 1 = a man has the engine's dead flag before anybody is told */
static int h_rel(const uint8_t *a, const uint8_t *b) { return *a == *b ? 2 : !*a || !*b || *a >= PLAYERS || *b >= PLAYERS ? 0 : (*a ^ *b) & 1 ? 1 : 2; }      /* player 0 is neutral (exe+0xD2B8xx) */
static void *h_counted(void *self, void *ev, void *a3, void *a4) { (void)ev; (void)a3; (void)a4; h_told++; return self; }
static int h_publish(int kind, uint8_t *v, uint8_t *k)                    /* 1 = k has a kill more */
{
    static uint8_t ev[0x280]; memset(ev, 0, sizeof ev); I32(ev, 0) = kind; PTR(ev, O_EV_UNIT) = v;
    int kill = k && h_rel(&U8(k, O_OWNER), &U8(v, O_OWNER)) == 1, was = h_told;
    for (int go = 0; go < 2; go++) {
        if (go != h_order) { if (kill && VT(v) == h_vtH) hk_kill_human(k, v, NULL, NULL); else if (kill) hk_kill_actor(k, v, NULL, NULL); }
        else for (int p = 0; p < PLAYERS && g_okCount; p++) { U8(h_cnt[p], O_CNT_PLAYER) = (uint8_t)p; if (hk_count(h_cnt[p], ev, NULL, NULL) != h_cnt[p]) h_told = -1; }
    }
    if (h_say && kind == EV_LOST) { const HU *a = h_of[(v - h_ents) / E_SZ], *b = k ? h_of[(k - h_ents) / E_SZ] : NULL; printf("       at %llu: %s \"%s\" (id %x, tag %d, noown %d, owner %d) by %s \"%s\" (tag %d, noown %d, owner %d): %s ; on record %d %d\n", h_tick, a->breed, a->who, a->id, a->tag, a->noown, U8(v, O_OWNER), b ? b->breed : "-", b ? b->who : "", b ? b->tag : 0, b ? b->noown : 0, k ? U8(k, O_OWNER) : -1, kill ? "a kill" : "no kill", g_acc.kinf, g_acc.kveh); }
    if (g_okCount && h_told != was + PLAYERS) { printf("the game's own count was not asked\n"); exit(4); }
    return kill;
}
static void h_hurt(uint8_t *v) { if (g_okCount) h_publish(5, v, NULL); }
static int h_kill(HU *killer, HU *victim)                                 /* killer NULL = an enemy. The number of the enemy who has the kill, -1 = one of the player's or an ally's, 0 = nobody */
{
    static HU en; if (victim == h_loose) h_build(1);
    uint8_t *v = h_objof(victim), *k = killer ? h_objof(killer) : NULL; int n = h_ne;
    if ((victim->kind == VEH || victim->kind == GUN) && victim->told && !h_twice) { if (v) h_hurt(v); return 0; }
    memset(&en, 0, sizeof en); en.t = -1; en.id = 0xFFF1; en.kind = MAN; en.there = 1; snprintf(en.breed, sizeof en.breed, H_FOE, killer ? 0 : h_foe + 1);
    if (!v) v = h_put(victim, 1);                                         /* not in a squad: a call-in ; -2 = an enemy */
    if (!k) k = h_put(killer ? killer : &en, 1);
    victim->told = 1; h_hurt(v); uint8_t *life = victim->kind == MAN ? PTR(PTR(v, O_ENT_BODY), O_BODY_LIFE) : NULL; uint32_t lf = life ? U32(life, O_LIFE_FLAGS) : 0; if (life && h_flag) U32(life, O_LIFE_FLAGS) = lf | 1;
    int kill = h_publish(EV_LOST, v, k); if (life) U32(life, O_LIFE_FLAGS) = lf; h_ne = n;
    if (kill && killer && killer->t >= 0 && !killer->noown && !killer->foe) { if (victim->kind == MAN) h_kinf++; else h_kveh++; }
    return !kill ? 0 : killer ? -1 : ++h_foe;
}
static void h_lose(HU *u, int kind)                                       /* lost, and nobody gets the kill */
{
    if (u == h_loose) h_build(1);
    uint8_t *v = h_objof(u); int n = h_ne; if ((u->kind == VEH || u->kind == GUN) && u->told && !h_twice) { if (v) h_hurt(v); return; }
    if (!v) v = h_put(u, 1);
    u->told = 1; h_hurt(v); h_publish(kind, v, NULL); h_ne = n;
}
/* time goes by, and something happens somewhere: somebody is hurt, or (if the dll could not find the game's count) an ally kills an enemy */
static void h_clock(int ms)
{
    static HU ally, e; h_tick += (ULONGLONG)ms; if (g_okCount) { h_publish(12, h_ne ? h_ent(0) : NULL, NULL); return; }
    memset(&ally, 0, sizeof ally); ally.id = 0xFFF3; ally.kind = MAN; ally.there = ally.noown = 1; ally.foe = 4; strcpy(ally.breed, "mp/sm/ally"); e = ally; e.id = 0xFFF2; e.foe = 0; e.t = -2; h_kill(&ally, &e);
}
static void *h_look0(const void *tag) { (void)tag; return NULL; }              /* nobody has a price */
static void h_init(const char *dir)
{
    snprintf(g_storeDir, sizeof g_storeDir, "%s\\rec", dir); snprintf(g_logpath, sizeof g_logpath, "%s\\page_test.log", dir); CreateDirectoryA(g_storeDir, NULL);
    InitializeCriticalSection(&g_accLock);
    V_SQUADS = h_vtS; V_ACTOR = h_vtA; V_HUMAN = h_vtH; V_VIEW = h_vtV; VT(h_view) = h_vtV;
    g_okSquads = g_okStats = g_okTags = g_okSession = g_okFields = g_okRec = g_okPName = g_okEvent = g_okAttack = 1; g_okBreedPic = 0;
    O_REC_SIZE = 0x108; O_REC_MEMB = 0x90; O_REC_STAGE = 0x68; O_REC_UNIT = 0x70; O_UNIT_NAME = 0x48;
    O_ENT_BODY = 0x560; O_BODY_LIFE = 0x18; O_LIFE_FLAGS = 0x74; g_okDead = 1;
    g_okCount = 1; g_relation = h_rel; g_localNo = &h_local; o_count = h_counted; O_EV_UNIT = 0x10; O_CNT_PLAYER = 8; O_OWNER = 0x760; O_LINK_FLAGS = 0x764; O_LINK = 0x768;
    O_ENT_FLAGS = 0x30; O_ENT_NAME = 0xF0; O_HUMAN_BREED = 0x140; O_STATS = 0x180; O_HUMAN_NAMEID = 0x190; o_tags = 0x200;
    O_VIEW_SESSION = 0x400; O_SES_GAMES = 0x10; O_SES_WON = 0x14; O_SES_POINTS = 0x20; O_PT_SIZE = 0x100; O_PT_OWNER = 0x40; O_SES_NAME = 0x80; O_SES_ATTACK = 0x18; O_PANEL_OWNER = 0x1000;
    g_entityById = h_byId; g_humanName = h_name; g_opDelete = (OpDeleteFn)h_freed; o_viewEvent = h_viewEvent; o_viewUpdate = h_viewUpdate; o_viewNotify = h_clicked;
    o_panelNotify[2] = h_clicked; V_PANELR[0] = h_vtP; VT(h_panel) = h_vtP; PTR(h_panel, O_PANEL_OWNER) = h_view; g_findChild = (void *)h_nochild;
    o_killActor = o_killHuman = h_quiet; g_tagFromStr = (void *)h_quiet; g_tagDtor = (void *)h_quiet; g_configLookup = (void *)h_look0;
    g_squads = h_squads; *(void ***)h_squads = h_vtS; cfg_bestkill = 0;
    h_ents = calloc(HE, E_SZ); h_tags = calloc(HE, 12 * TAG_SIZE);
}
/* the game is closed and started again */
static void h_restart(void)
{
    memset(&g_last, 0, sizeof g_last); g_nbat = g_nfall = 0; memset(&g_acc, 0, sizeof g_acc); g_storeName[0] = 0; g_recOld = 0;
    memset(&g_pre, 0, sizeof g_pre); memset(&g_aft, 0, sizeof g_aft); g_preGames = -1; g_preCamp[0] = 0; g_seen = g_aftOk = 0; g_none = -1; g_armyIn = 0; g_nOff = g_nBid = 0; memset(g_off, 0, sizeof g_off); memset(g_bid, 0, sizeof g_bid); g_held = g_dirty = 0; g_savedAt = 0; g_heldAt = -1; g_rdOf = 0; g_heldLow = g_preHeldGames = -1; g_heldBase.valid = 0; g_hAcc.calls = 0; g_late = 0; g_st.on = 0; h_loose = NULL; h_ever = h_inb = h_twice = h_order = 0; h_side = 1;
    memset(&g_settle, 0, sizeof g_settle); memset(&g_oldSettle, 0, sizeof g_oldSettle); g_bindSeen = g_armyOf = 0; memset(&g_armyBase, 0, sizeof g_armyBase); memset(&g_firstLook, 0, sizeof g_firstLook);
    g_observedAt = 0; g_lines = 0; h_tick += 60000;
}
static void h_del(const char *c) { char p[MAX_PATH + 80]; store_path(c, p, sizeof p); DeleteFileA(p); }

/* ---- the cases ---- */
static int h_tests, h_bads;
static void T(int ok, const char *what) { h_tests++; h_bads += !ok; printf("  %-4s %s\n", ok ? "ok" : "FAIL", what); }
#define PD "mp/ig/warhammer/ig_pdf_autogun"
#define CR "mp/ig/warhammer/ig_crewman"
static HS *h_sq(HA *a, const char *unit) { HS *q = &a->s[a->n++]; memset(q, 0, sizeof *q); strcpy(q->unit, unit); return q; }
static HU *h_u(HS *q, uint32_t id, int kind, const char *breed, const char *who) { HU *u = &q->u[q->np++]; memset(u, 0, sizeof *u); u->id = id; u->kind = kind; u->there = 1; strcpy(u->breed, breed); strcpy(u->who, who); return u; }
static void h_none(HU *u) { memset(u, 0, sizeof *u); }
static void h_army(HA *a, int men)                                        /* a squad of men, a Chimera with two men */
{
    a->n = 0; HS *q = h_sq(a, "squad_pdf"); for (int i = 0; i < men; i++) { char w[24]; snprintf(w, sizeof w, "Man %d", i); h_u(q, 0x8000u + (uint32_t)i, MAN, PD, w); }
    q = h_sq(a, "chimera"); h_u(q, 0x9000, VEH, "chimera_ac", ""); h_u(q, 0x9001, MAN, CR, "Crew 1"); h_u(q, 0x9002, MAN, CR, "Crew 2");
}
static void h_fight(HA *a) { h_inb = 1; for (int s = 0; s < a->n; s++) for (int p = 0; p < a->s[s].np; p++) if (a->s[s].u[p].breed[0]) { a->s[s].u[p].battles += a->s[s].u[p].marked; a->s[s].u[p].marked = 1; } }
static void h_drop(HA *a) { int k = 0; for (int s = 0; s < a->n; s++) { int any = 0; for (int p = 0; p < a->s[s].np; p++) any |= a->s[s].u[p].breed[0]; if (any) { if (k != s) a->s[k] = a->s[s]; k++; } } a->n = k; }
static const Battle *h_bat(int n) { for (int i = 0; i < g_nbat; i++) if (g_bat[i].n == n) return &g_bat[i]; return NULL; }
static int h_cards(int n, char type) { int c = 0; for (int i = 0; i < g_nfall; i++) c += g_fall[i].n == n && g_fall[i].type == type; return c; }
static int h_has(int n, const char *who, int seen) { int c = 0; for (int i = 0; i < g_nfall; i++) c += g_fall[i].n == n && !strcmp(g_fall[i].pname, who) && (g_fall[i].ktype != '-') == seen; return c; }
static int h_by(int n, const char *who, int k) { for (int i = 0; i < g_nfall; i++) if (g_fall[i].n == n && !strcmp(g_fall[i].pname, who) && !k--) { int e = 0; sscanf(g_fall[i].killer, H_FOE, &e); return e; } return -1; }      /* the enemy on the card */
static int h_lines(const char *c, char *out, size_t cap) { char p[MAX_PATH + 80]; store_path(c, p, sizeof p); FILE *f = fopen(p, "rb"); if (!f) return 0; size_t n = fread(out, 1, cap - 1, f); fclose(f); out[n] = 0; return (int)n; }
static int h_ok(int n, int men, int veh) { const Battle *b = h_bat(n); return b && b->fm == men && b->fv == veh && h_cards(n, 'h') == men && h_cards(n, 'v') == veh; }

/* A battle told in steps of 1.5 seconds. A letter with squad and place: E shot dead by the enemy, e shot, and up again, p shot dead by the player's Man 0, q shot by him, and up again, b burns, s sinks, S sinks and the game does not count it,
   l its crew blows it up, a own fire, and it is repaired, x his body is deleted. The tank is squad 2:
   T it turns with everybody in it but the places after an o, r = Man 6 rides in it, c = Man 5 and 6 are its crew, K the Chimera turns with Tanker 3 in it, B the enemy boards the tank, U it is the player's again, n nobody of it has the player's tag,
   y they have it. d a drop pod whose men are out, D the gun of an armed one is shot by the enemy, C (first) the tank is a Cyclops. X he shoots an ally's man, k an enemy is shot, w a minute, ! from here on it goes fast.
   old = 1 it has the marks of an earlier battle, 2 = no crew of its own. want = who is on the list: + with a killer, - without. back = who turned and has the player's tag again a moment later: 1 the men, 2 the vehicle too.
   The battle after it is an ordinary one */
static int h_tale(const char *t, int old, const char *want, int back)
{
    static HA a, b; int out = 0, ms = 1500, men = 0, veh = 0, ok, turned = 0; char w[64]; static HU foe; memset(&foe, 0, sizeof foe); foe.t = -2; foe.id = 0xFFF2; foe.kind = MAN; foe.there = 1; strcpy(foe.breed, "mp/tg/warhammer/bp_rifle"); static HU ally; ally = foe; ally.t = 0; ally.id = 0xFFF3; ally.foe = 4; ally.noown = 1;
    h_restart(); h_del("T"); h_army(&a, 8); HS *q = h_sq(&a, "bp_lr"); h_u(q, 0x9400, VEH, t[0] == 'C' ? "ely_cyclops" : "bp_lr", ""); for (int i = 0; i < 4; i++) { snprintf(w, sizeof w, "Tanker %d", i); h_u(q, 0x9401u + (uint32_t)i, MAN, CR, w); if (old & 2) h_none(&q->u[i + 1]); }
    for (int i = 0; i < 5; i++) q->u[i].tag = (old & 1) && q->u[i].breed[0];
    h_open("T", 5, 3, &a, 1); h_fight(&a); hP = a; for (int i = 1; i < 5; i++) { hP.s[2].u[i].in = 3; if (i < 3) hP.s[1].u[i].in = 2; }
    h_build(1); h_tick += 5000; q = &hP.s[2]; h_kinf = h_kveh = 0; h_side = 1 + 2 * (back == 1);
    for (const char *c = t; *c; c++) {
        HU *u = strchr("EepqbsSlaxXdD", *c) ? &hP.s[c[1] - '0'].u[c[2] - '0'] : NULL, *me = &hP.s[0].u[0];
        if (*c == ' ') continue;
        if (turned && ++turned == 3 && back) h_back(back == 2);
        if (*c == '!') ms = 20;
        if (*c == 'E' || *c == 'e') h_kill(NULL, u); else if (*c == 'p' || *c == 'q') h_kill(me, u); else if (*c == 'k') h_kill(me, &foe); else if (*c == 'X') h_kill(u, &ally); else if (strchr("bsa", *c)) h_lose(u, EV_LOST); else if (*c == 'l') h_lose(u, EV_LEFT);
        if (*c == 'd') h_useup(u, 1); else if (*c == 'D') { u->used = 1; h_word(u, "pod_spent"); h_kill(NULL, u); u->used = 2; }
        if (strchr("EpblD", *c)) u->dead = 1;
        if (*c == 's' || *c == 'S') u->sunk = 1;
        if (*c == 'x') u->out = 1;
        if (*c == 'o') out |= 1 << (*++c - '0');
        if (*c == 'r') hP.s[0].u[6].in = 3;
        if (*c == 'c') hP.s[0].u[5].in = hP.s[0].u[6].in = 3;
        if (*c == 'T') { h_turn(q, out); turned = 1; }
        if (*c == 'K') { q->u[4].in = 2; h_turnv(1); turned = 1; }
        if (*c == 'B' || *c == 'U') { q->u[0].noown = *c == 'B'; q->u[0].foe = *c == 'B' ? h_side : 0; }
        if (*c == 'n' || *c == 'y') for (int i = 0; i < 5; i++) q->u[i].noown = *c == 'n';
        if (*c == 'w') h_tick += 60000;
        if (u) c += 2;
        h_build(1); if (g_okCount) h_clock(ms); else h_tick += (ULONGLONG)ms;
    }
    b = hP; for (int s = 0; s < b.n; s++) for (int p = 0; p < b.s[s].np; p++) { HU *u = &b.s[s].u[p]; if (u->dead || u->sunk) h_none(u); else u->noown = u->out = u->foe = u->in = u->told = u->used = 0; }
    h_drop(&b); h_open("T", 6, 4, &b, 1); const Battle *r = h_bat(6); ok = r && r->kinf == h_kinf && r->kveh == h_kveh;
    for (const char *c = want; *c; ) {
        int n = (int)strcspn(c, ","), seen = c[n - 1] == '+'; snprintf(w, sizeof w, "%.*s", n - 1, c); c += n + (c[n] == ',');
        if (!strcmp(w, "tank")) { veh++; for (int i = 0; i < g_nfall; i++) if (g_fall[i].n == 6 && g_fall[i].type == 'v') ok &= (g_fall[i].ktype != '-') == seen; } else { men++; ok &= h_has(6, w, seen) == 1; }
    }
    ok &= h_ok(6, men, veh); if (!ok) { printf("       %s: killed %d %d, want %d %d\n", t, r ? r->kinf : -1, r ? r->kveh : -1, h_kinf, h_kveh); for (int i = 0; i < g_nfall; i++) printf("       %c \"%s\" by %s\n", g_fall[i].type, g_fall[i].pname, g_fall[i].killer); }
    h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[0]); h_none(&b.s[0].u[0]); h_none(&b.s[0].u[4]); h_open("T", 7, 5, &b, 1);
    return ok && h_ok(7, 2, 0) && h_has(7, "Man 0", 1) && h_has(7, "Man 4", 0) && h_ok(6, men, veh);
}
/* the purchase file (unit limits): the few engine calls that put a tag on a unit */
static uint8_t h_pool8[64][8 * TAG_SIZE]; static char h_pooltxt[64][64]; static int h_npool;
static void h_push(uint8_t *c, const char *x) { uint8_t *e = PTR(c, TC_VEC_END); ms_view((MsString *)(e + TAG_STR), x); PTR(c, TC_VEC_END) = e + TAG_SIZE; }
static void *h_ctor(void *c) { memset(c, 0, TC_SIZE); PTR(c, TC_SELF_A) = PTR(c, TC_SELF_B) = c; PTR(c, TC_VEC_BEG) = PTR(c, TC_VEC_END) = h_pool8[h_npool++ % 64]; return c; }
static void h_addall(void *d, const void *s) { for (uint8_t *t = PTR(s, TC_VEC_BEG); t < PTR(s, TC_VEC_END); t += TAG_SIZE) h_push(d, ms_text((MsString *)(t + TAG_STR), 64)); }
static void *h_copy(void *d, const void *s) { h_ctor(d); h_addall(d, s); return d; }
static void h_rmall(void *d, const void *s) { (void)d; (void)s; }
static void *h_fromstr(void *c, const MsString *s, int sep) { (void)sep; char *w = h_pooltxt[(h_npool - 1) % 64]; snprintf(w, 64, "%.*s", (int)s->size, s->cap > 15 ? s->u.ptr : s->u.buf); h_push(c, w); return c; }
static void h_dtor(void *c) { (void)c; }
static void h_settags(void *e, const void *c) { int i = (int)(((uint8_t *)e - h_ents) / E_SZ), t = h_of[i]->t; for (uint8_t *x = PTR(c, TC_VEC_BEG); x < PTR(c, TC_VEC_END); x += TAG_SIZE) { const char *w = ms_text((MsString *)(x + TAG_STR), 64); if (w && !strncmp(w, "uc_", 3) && t > 0 && t < H_UC) { h_uc[t] = atoi(w + 3); snprintf(h_uctxt[i], 16, "%s", w); h_push((uint8_t *)e + o_tags, h_uctxt[i]); } } }
static void h_ucday(void) { h_restart(); g_ucCamp[0] = 0; g_nucb = 0; g_ucNext = 1; g_ucValid = 0; }
static int h_bought(const char *c) { char p[MAX_PATH + 80], l[256]; int n = 0; uc_path(c, p, sizeof p); FILE *f = fopen(p, "r"); if (!f) return -1; while (fgets(l, sizeof l, f)) n += l[0] == 'p'; fclose(f); return n; }      /* squads on file */
static int h_nomore(void) { char w[200]; return uc_block("sm_chapter_master(sm)", g_ucPresent, g_ucUsed, g_ucLimitsOn, w, sizeof w) != 0; }

static void h_bout(const HA *a, HA *b, int shot, int burned, int up);
static void cases(void)
{
    static HA a, b; char p[MAX_PATH + 80];
    {
        h_restart(); h_del("A"); h_army(&a, 8); h_open("A", 2, 1, &a, 1);
        T(g_pre.men == 10 && g_preGames == 2 && !g_nbat, "a campaign opens: its army is known at once");
        h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]);
        h_open("A", 3, 2, &b, 1);
        T(h_ok(3, 2, 0) && h_has(3, "Man 1", 1) && h_has(3, "Man 2", 0) && h_bat(3)->men1 == 8 && !g_armyOf && g_preGames == 3, "one shot, one burned: both are on the list the moment the page is back");
        h_open("A", 3, 2, &b, 1);
        T(h_ok(3, 2, 0) && g_nbat == 1, "the page opens again: nothing changes");
        h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[0]); h_none(&b.s[0].u[0]); h_none(&b.s[0].u[4]); h_open("A", 4, 3, &b, 11);
        T(h_ok(4, 2, 0) && h_bat(4)->men1 == 6 && !g_armyOf && g_preGames == 4, "a look 50 ms before the army is there: it is read as it comes all the same");
    }
    {   /* the first click is RESUPPLY, the second the next battle */
        h_restart(); h_del("B"); h_army(&a, 8); h_open("B", 2, 1, &a, 1);
        h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]);
        h_open("B", 3, 2, &b, 1);
        for (int i = 1; i < 3; i++) { HU *u = &b.s[0].u[i]; u->id = 0x8000u + (uint32_t)i; u->there = 1; strcpy(u->breed, PD); snprintf(u->who, sizeof u->who, "Man %d", i); }   /* the dead men's names and ids */
        hP = b; h_look(300, 0);
        h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[0]); h_none(&b.s[0].u[0]); h_none(&b.s[0].u[2]);
        h_open("B", 4, 3, &b, 1);
        T(h_ok(3, 2, 0) && h_ok(4, 2, 0) && h_has(4, "Man 0", 1) && h_has(4, "Man 2", 0), "RESUPPLY and on to the next battle at once: 2 and 2 dead, also with the names and ids of the dead men");
    }
    for (int k = 0; k < 2; k++) {                                          /* an old record */
        h_restart(); h_del("C"); store_path("C", p, sizeof p); FILE *f = fopen(p, "wb");
        fputs("v\t1\tGEM UnitHistory 0.49 battle record: s = the army as last seen\ns\t3\t2\t9\t1\t3\t10\t0\t0\nb\t3\t1\t2\t9\t9\t1\t1\t0\t0\t3\t3\t1797973628\t0\t-\t-\t-\t1\t0\t0\nf\t3\th\t" PD "\t0\t0\t-\t-\tsquad_pdf\t-\tMan~3\n", f); fclose(f);
        h_army(&a, 8); for (int s = 0; s < a.n; s++) for (int i = 0; i < a.s[s].np; i++) a.s[s].u[i].battles = 3;
        if (k) { h_open("C", 3, 2, &a, 2); T(g_recOld && h_cards(3, 'h') == 1, "an old record is opened, the game is closed before it is put right"); h_restart(); }
        h_open("C", 3, 2, &a, 1);
        T(!g_recOld && h_ok(3, 0, 0), k ? "the next time: the living man is off the list" : "an old record is put right as the page opens");
        g_recOld = 0; store_load("C"); T(!g_recOld && !g_nfall, "and written");
    }
    {   /* Player 2 keeps the wave and its kills. Only recruited Krieg soldiers are fallen. */
        const char *tags[] = { "support_ig_dk", "dk_wave_new", "dk_wave" };
        const char *dk = "mp/ig/warhammer/dk_at_light";
        h_restart(); h_del("DK"); h_army(&a, 5);
        for (int i = 0; i < 4; i++) strcpy(a.s[0].u[i].breed, dk);
        strcpy(a.s[0].u[1].extra_tag, "dk_wave");
        strcpy(a.s[0].u[2].extra_tag, "dk_wave_target");
        h_open("DK", 2, 1, &a, 1);
        T(g_pre.men == 6, "Krieg: only the wave is excluded from the missing-man check");
        h_fight(&a); hP = a; h_build(1);
        int ok = 1;
        for (int i = 0; i < 3; i++) {
            HU wave = a.s[0].u[0]; wave.id = 0x9700u + (uint32_t)i;
            strcpy(wave.who, "Wave"); strcpy(wave.extra_tag, tags[i]);
            if (i == 2) {
                HU enemy = wave; enemy.id = 0xFFF2; enemy.t = -2; enemy.extra_tag[0] = 0;
                strcpy(enemy.breed, "mp/tg/warhammer/e1");
                ok &= h_kill(&wave, &enemy) == -1 && g_acc.kinf == 1;
            }
            ok &= h_kill(NULL, &wave) > 0 && !g_acc.nf;
        }
        T(ok, "Krieg: three temporary wave tags, zero fallen, kill credit preserved");
        h_kill(NULL, &hP.s[0].u[0]); h_kill(NULL, &hP.s[0].u[2]);
        b = a; for (int i = 0; i < 4; i++) h_none(&b.s[0].u[i]);
        h_open("DK", 3, 2, &b, 1);
        T(h_ok(3, 3, 0) && h_has(3, "Man 0", 1) && h_has(3, "Man 2", 1) && h_has(3, "Man 3", 0) && h_bat(3)->kinf == 1,
          "Krieg: recruited men of the same breed and dk_wave_target still count, wave deaths stay out of the totals");
        h_restart(); h_del("DK2"); h_army(&a, 4); h_open("DK2", 2, 1, &a, 1);
        h_fight(&a); hP = a; h_build(1);
        int kills = 0;
        for (int i = 0; i < 20; i++) {
            HU wave = a.s[0].u[0]; wave.id = 0x9800u + (uint32_t)i;
            strcpy(wave.breed, dk); strcpy(wave.extra_tag, tags[i < 2 ? i : 2]);
            if (i == 19) h_lose(&wave, EV_LOST);
            else kills += h_kill(NULL, &wave) > 0;
        }
        h_open("DK2", 3, 2, &a, 1);
        T(kills == 19 && h_ok(3, 0, 0), "Krieg: 20 wave deaths including one without a killer, zero fallen");
        h_restart(); h_open("DK2", 3, 2, &a, 1);
        T(h_ok(3, 0, 0), "Krieg: still zero fallen when the combat log is reopened");
    }
    {   /* 0.55.1-g1: the Hive Fleet Swarm, men and creatures. The same creature without the tag is a loss as ever */
        const char *br[] = { "mp/tyr/warhammer/termagaunt", "tyr_hormagaunt_1" }; int sent = 0, ok = 1;
        h_restart(); h_del("HFS"); h_army(&a, 4); h_open("HFS", 2, 1, &a, 1);
        h_fight(&a); hP = a; h_build(1);
        for (int i = 0; i < 20; i++) {
            HU sw = a.s[0].u[0]; sw.id = 0x9900u + (uint32_t)i; sw.kind = i & 1 ? VEH : MAN;
            strcpy(sw.breed, br[i & 1]); sw.who[0] = 0; strcpy(sw.extra_tag, "hfs_unit");
            if (i == 18) { HU foe = sw; foe.id = 0xFFF3; foe.t = -2; foe.kind = MAN; foe.extra_tag[0] = 0; strcpy(foe.breed, "mp/tg/warhammer/e1"); ok &= h_kill(&sw, &foe) == -1 && g_acc.kinf == 1; }
            if (i == 19) h_lose(&sw, EV_LOST); else sent += h_kill(NULL, &sw) > 0;
        }
        T(ok && sent == 19 && !g_acc.nf, "Hive Fleet Swarm: 20 dead men and creatures, zero fallen, its kills count");
        HU own = a.s[0].u[0]; own.id = 0x9A00u; own.kind = VEH; strcpy(own.breed, br[1]); own.who[0] = 0;
        h_kill(NULL, &own);
        T(g_acc.nf == 1, "Hive Fleet Swarm: the same creature without the tag is a loss");
    }
    {   /* an older save */
        h_restart(); h_del("E"); h_army(&a, 8); h_open("E", 2, 1, &a, 1);
        static HA was; was = a; h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_open("E", 3, 2, &b, 1);
        h_open("E", 2, 1, &was, 1); T(!g_nbat && !g_nfall && g_pre.men == 10 && g_preGames == 2, "an older save is loaded: its last battle is off the record");
        b = was; h_fight(&b); h_none(&b.s[0].u[7]); h_open("E", 3, 1, &b, 1); T(h_ok(3, 1, 0) && h_has(3, "Man 7", 0), "fought again: other dead");
        hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[3]); h_kill(NULL, &hP.s[1].u[0]);
        h_open("E", 3, 1, &b, 1); T(g_nbat == 1 && h_ok(3, 1, 0), "a battle that is left and loaded again: its dead do not count");
        h_fight(&b); h_none(&b.s[0].u[4]); h_open("E", 4, 1, &b, 1); T(h_ok(4, 1, 0) && h_has(4, "Man 4", 0), "nor in the next battle");
    }
    {   /* another campaign in between */
        h_restart(); h_del("F1"); h_del("F2"); h_army(&a, 8); h_open("F1", 2, 1, &a, 1);
        h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_kill(NULL, &hP.s[1].u[0]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_none(&b.s[1].u[0]);
        static HA two; h_army(&two, 3); h_open("F2", 3, 1, &two, 1); T(!g_nbat && !g_nfall, "another campaign with as many battles is loaded after a battle: it does not get the dead");
        h_open("F1", 3, 2, &b, 1); T(h_bat(3) != NULL, "and the first one again"); printf("       (battle 3: %d men, %d vehicles on the list)\n", h_cards(3, 'h'), h_cards(3, 'v'));
    }
    {   /* a campaign that was played on without the dll ; the page of another campaign gets the event */
        h_restart(); h_del("F1"); h_del("F2"); h_army(&a, 3); h_open("F2", 2, 1, &a, 1); h_army(&b, 8); h_open("F1", 2, 1, &b, 1); h_none(&a.s[0].u[1]); h_open("F2", 3, 1, &a, 1);
        T(h_ok(3, 0, 0) && h_bat(3)->men1 == 4, "a battle of one campaign, the last army seen was another one's: only the kill log counts");
        static uint8_t other[sizeof h_view]; memcpy(other, h_view, sizeof other); VT(other) = h_vtX; I32(other + O_VIEW_SESSION, O_SES_GAMES) = 5; int nb = g_nbat;
        h_event(other, EV_ARMY, 1); T(g_nbat == nb && g_last.games == 3, "the event of a page of another kind does nothing");
    }
    {   /* names of the battle ; while it loads */
        h_restart(); h_del("R"); h_army(&a, 8); h_open("R", 2, 1, &a, 1); h_fight(&a); hP = a; strcpy(hP.s[0].u[1].who, "Another"); hP.s[0].u[1].id = 0x8800; h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]);
        h_open("R", 3, 2, &b, 1); T(h_ok(3, 1, 0) && h_has(3, "Man 1", 1), "the list has the name he had in the army, not the one of the battle"); h_restart(); store_load("R"); T(h_ok(3, 1, 0) && h_has(3, "Man 1", 1), "in the file too");
        h_restart(); h_del("R"); h_ses("R", 4, 1); hP.n = 0; h_build(0); h_tick += 900; observe(h_view, 0); T(!g_last.valid, "a page that is loading has no army yet: not believed");
    }
    {   /* a hull that was still to be looked for when the game was closed */
        for (int k = 0; k < 2; k++) {
            h_restart(); h_del("Q"); store_path("Q", p, sizeof p); FILE *f = fopen(p, "wb");
            fputs("v\t1\tGEM UnitHistory 0.51 battle record: s = the army as last seen\ns\t3\t2\t9\t1\t3\t10\t0\t0\nb\t3\t1\t2\t9\t9\t1\t1\t0\t0\t3\t3\t1797973628\t0\t-\t-\t-\t0\t1\t0\nf\t3\tv\tchimera_ac\t0\t0\th\tmp/tg/x\tchimera\t-\t-\t9000\n", f); fclose(f);
            h_army(&a, 4); if (k) { a.s[1].u[0].id = 0x9500; a.s[0].u[2].id = 0x9000; } h_open("Q", 3, 2, &a, 1);
            T(k ? h_ok(3, 0, 1) : h_ok(3, 0, 0), k ? "a man has its id: it stays on the list" : "a lost vehicle of the last session is in the army: off the list");
        }
    }
    for (int k = 0; k < 3; k++) {                                          /* nobody comes back */
        h_restart(); h_del("W"); h_army(&a, 12); h_open("W", 0, 0, &a, 1);
        h_fight(&a); hP = a; h_build(1); for (int i = 0; i < 9; i++) h_kill(NULL, &hP.s[0].u[i]); if (k == 2) h_kill(NULL, &hP.s[1].u[0]);
        b.n = 0; h_open("W", 1, 0, &b, 1);
        T(h_ok(1, 14, k == 2) && h_bat(1)->men1 == 0, k == 2 ? "nobody comes back: 14 men and the Chimera" : k ? "the same once more" : "nobody comes back: all 14 men are on the list");
        HS *q = h_sq(&b, k == 2 ? "chimera" : "squad_pdf"); if (k == 2) { h_u(q, 0x9000, VEH, "chimera_ac", ""); h_u(q, 0x9001, MAN, CR, "Crew 1"); h_u(q, 0x9002, MAN, CR, "Crew 2"); } else for (int i = 0; i < 12; i++) { char w[24]; snprintf(w, sizeof w, "Man %d", i); h_u(q, 0x8000u + (uint32_t)i, MAN, PD, w); }
        hP = b; h_look(1500, 0); h_look(5000, 0); h_look(20000, 0);
        T(h_ok(1, 14, k == 2), "the first purchase has their ids and names: the list stays");
        h_fight(&b); h_none(&b.s[0].u[1]); h_open("W", 2, 0, &b, 1);
        T(h_ok(2, 1, 0) && h_ok(1, 14, k == 2), "and the next battle is right");
    }
    {   /* possessed ; a call-in ; hulls */
        h_restart(); h_del("P"); h_army(&a, 6); HS *q = h_sq(&a, "chimera"); h_u(q, 0x9100, VEH, "chimera_ac", ""); h_u(q, 0x9101, MAN, CR, "Crew 3"); h_u(q, 0x9102, MAN, CR, "Crew 4"); h_open("P", 4, 1, &a, 1);
        h_fight(&a); hP = a; h_turn(&hP.s[1], 0); h_back(0); h_tick += 5000; HU *me = &hP.s[0].u[0];
        HU c; memset(&c, 0, sizeof c); c.id = 0xA000; c.kind = MAN; c.there = 1; strcpy(c.breed, PD); strcpy(c.who, "Man 3");
        h_kill(NULL, &c); h_kill(me, &hP.s[1].u[1]); h_kill(me, &hP.s[1].u[0]); h_kill(NULL, &hP.s[2].u[0]); h_kill(NULL, &hP.s[2].u[1]);
        b = a; b.s[1] = b.s[2]; b.n = 2; h_none(&b.s[1].u[1]); h_open("P", 5, 2, &b, 1);
        T(h_ok(5, 2, 0) && h_has(5, "Crew 3", 1) && h_has(5, "Man 3", 1) && !h_has(5, "Crew 1", 0) && !h_has(5, "Crew 2", 0), "a possessed Chimera and its crew are no loss, a call-in is one, a hull that is back is none");
        h_fight(&b); hP = b; h_build(1); c.id = 0x8101; h_kill(NULL, &c); h_kill(NULL, &c); c.id = 0x8102; h_kill(NULL, &c); h_open("P", 6, 3, &b, 1);
        T(h_ok(6, 2, 0) && h_has(6, "Man 3", 1), "a call-in goes down twice, another one with his name is killed: two cards"); T(h_ok(5, 2, 0), "the battle before keeps its two");
        h_open("P", 5, 2, &b, 1); T(h_ok(5, 2, 0), "the page opens again: the same");
    }
    {   /* a captured vehicle ; a hull gone */
        h_restart(); h_del("H"); h_army(&a, 4); h_open("H", 4, 1, &a, 1); h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[1].u[0]); h_kill(NULL, &hP.s[1].u[1]);
        b = a; b.n = 1; HS *q = h_sq(&b, "dg_tank"); h_u(q, 0x9000, VEH, "dg_tank", ""); h_none(h_u(q, 0, MAN, "x", "")); h_open("H", 5, 2, &b, 1);
        T(h_ok(5, 2, 1) && h_has(5, "Crew 1", 1) && h_has(5, "Crew 2", 0), "the Chimera and its crew are gone, a captured tank has its id: they are on the list");
    }
    {   /* the way into a battle deals new ids: the one of the lost Chimera is another vehicle's in the battle */
        h_restart(); h_del("I"); h_army(&a, 4); HS *q = h_sq(&a, "chimera"); h_u(q, 0x9100, VEH, "chimera_ac", ""); h_u(q, 0x9101, MAN, CR, "Crew 3"); h_u(q, 0x9102, MAN, CR, "Crew 4"); h_open("I", 4, 1, &a, 1);
        h_fight(&a); a.s[2].u[0].id = 0x9000; a.s[1].u[0].id = 0x9100; hP = a; h_build(1); h_kill(NULL, &hP.s[1].u[0]); h_kill(NULL, &hP.s[1].u[1]); h_kill(NULL, &hP.s[1].u[2]);
        b = a; b.s[1] = b.s[2]; b.n = 2; h_open("I", 5, 2, &b, 1); T(h_ok(5, 2, 1) && h_has(5, "Crew 1", 1) && h_has(5, "Crew 2", 1), "two Chimeras change their ids for the battle: the one that was shot is on the list, not the other");
        h_restart(); h_del("I"); a.n = 0; for (int s = 0; s < 2; s++) { q = h_sq(&a, "terminators"); for (int i = 0; i < 3; i++) h_u(q, 0x8600u + (uint32_t)(s * 16 + i), TERM, "sm_terminator_tactical_1", ""); } h_army(&b, 2); a.s[2] = b.s[0]; a.n = 3; h_open("I", 4, 1, &a, 1);
        h_fight(&a); for (int s = 0; s < 2; s++) for (int i = 0; i < 3; i++) a.s[s].u[i].id += 0x400; hP = a; h_build(1); h_kill(NULL, &hP.s[2].u[0]);
        b = a; b.s[0] = b.s[1]; b.s[1] = b.s[2]; b.n = 2; h_none(&b.s[1].u[0]); a.s[0].u[0].kills = 9; h_open("I", 5, 2, &b, 1); T(h_ok(5, 4, 0) && g_idSame == 4 && !g_idOther, "of two Terminator squads one burns, nobody has a name: told by the ids of the battle");
    }
    for (int k = 1; k < 3; k++) {                                          /* a relic's free squad, of the kind of the one that is lost ; the page's own update */
        h_restart(); h_del("G"); h_army(&a, 8); HS *q = h_sq(&a, "chimera"); h_u(q, 0x9100, VEH, "chimera_ac", ""); h_u(q, 0x9101, MAN, CR, "Crew 3"); h_u(q, 0x9102, MAN, CR, "Crew 4"); h_open("G", 5, 3, &a, 1);
        h_fight(&a); hP = a; h_build(1); for (int i = 0; i < 3; i++) h_kill(NULL, &hP.s[1].u[i]); h_kill(NULL, &hP.s[0].u[2]);
        b = a; b.s[1] = b.s[2]; b.n = 2; h_none(&b.s[0].u[2]);
        static HA g; g.n = 0; q = h_sq(&g, "chimera"); h_u(q, 0x9000, VEH, "chimera_ac", ""); h_u(q, 0x9001, MAN, CR, "Crew 1"); h_u(q, 0x9002, MAN, CR, "Crew 8"); h_giftSq = *q; h_gift = k;
        h_open("G", 6, 4, &b, 1); T(!h_gift && h_ok(6, 3, 1) && h_has(6, "Crew 1", 1) && h_has(6, "Crew 2", 1) && h_bat(6)->men1 == 9 && h_bat(6)->veh1 == 1, k == 1 ? "a relic gives a free Chimera as the page comes back: the lost one and its crew stay on the list" : "the same with the other dll's hook around this one");
        a = hP; h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[2].u[1]); b = a; h_none(&b.s[2].u[1]); h_open("G", 7, 5, &b, 1); T(h_ok(7, 1, 0) && h_has(7, "Crew 1", 1), "and it is in the army for the next battle");
    }
    for (int k = 0; k < 2; k++) {                                          /* quick clicks, then START */
        h_restart(); h_del("K"); h_army(&a, 8); h_none(&a.s[0].u[3]); h_open("K", 5, 3, &a, 1); h_tick += 5000;
        h_click(0, k, &a); b = a; h_army(&a, 8); h_click(120, k, &a); T(g_pre.men == 10, k ? "a man comes 120 ms after another click (double click on a card): he is in the army" : "the same with two clicks on the page");
        HS *q = h_sq(&a, "chimera"); h_u(q, 0x9100, VEH, "chimera_ac", ""); h_u(q, 0x9101, MAN, CR, "Crew 3"); h_u(q, 0x9102, MAN, CR, "Crew 4"); h_click(90, k, &a); T(g_pre.men == 12 && g_pre.sq == 3, "a squad bought 90 ms later too"); h_tick += 4000;
        h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[1].u[1]); b = a; h_none(&b.s[1].u[1]); h_none(&b.s[1].u[2]); h_none(&b.s[0].u[3]); h_open("K", 6, 4, &b, 1); T(h_ok(6, 3, 0) && h_has(6, "Man 3", 0) && h_has(6, "Crew 2", 0) && h_has(6, "Crew 1", 1), "and START at once: the dead are right");
    }
    {   /* a squad comes without a click, right after a look */
        h_restart(); h_del("Y"); h_army(&a, 8); h_open("Y", 5, 3, &a, 1); h_look(900, 0); HS *q = h_sq(&a, "sniper"); h_u(q, 0x9300, MAN, PD, "Man 20"); hP = a; h_look(20, 0); T(g_pre.men == 11 && g_pre.sq == 3, "a squad comes 20 ms after a look: looked at again at once");
        int l = (int)g_observedAt; h_look(20, 0); T(l == (int)g_observedAt, "nothing came: no look");
    }
    {   /* the army is another one than at the last look */
        h_restart(); h_del("Z"); h_army(&a, 8); h_open("Z", 5, 3, &a, 1); HS *q = h_sq(&a, "chimera"); h_u(q, 0x9100, VEH, "chimera_ac", ""); h_u(q, 0x9101, MAN, CR, "Crew 3"); h_u(q, 0x9102, MAN, CR, "Crew 4"); h_fight(&a); hP = a; h_build(1);
        h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_open("Z", 6, 4, &b, 1); T(h_ok(6, 1, 0), "a squad came that no look has seen: no army check, the kill log alone counts");
    }
    {   /* a battle that is left ; then an older save, then the same name again */
        h_restart(); h_del("V"); h_army(&a, 8); h_open("V", 5, 3, &a, 1); static HA was; was = a; h_fight(&a); h_none(&a.s[0].u[7]); h_open("V", 6, 4, &a, 1); T(h_ok(6, 1, 0), "a battle");
        h_fight(&a); hP = a; h_build(1); for (int i = 0; i < 3; i++) h_kill(NULL, &hP.s[0].u[i]); h_kill(NULL, &hP.s[1].u[0]);                       /* battle 7, left for the save before battle 6 */
        h_open("V", 5, 3, &was, 1); b = was; h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[5]); h_none(&b.s[0].u[5]); h_open("V", 6, 4, &b, 1); T(h_ok(6, 1, 0) && h_has(6, "Man 5", 1), "a battle is left, an older save loaded: the next battle has its own dead only");
        h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_army(&a, 6); h_open("V", 0, 0, &a, 1); T(!g_nbat && !g_nfall && !g_acc.calls, "a new campaign with the old name begins with an empty record");
        h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[2]); b = a; h_none(&b.s[0].u[2]); h_open("V", 1, 0, &b, 1); T(h_ok(1, 1, 0) && h_has(1, "Man 2", 1), "and its first battle is right");
        h_del("V2"); h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[3]); h_army(&a, 6); h_open("V2", 3, 1, &a, 1); h_open("V", 2, 0, &b, 1); T(g_nbat == 2, "a battle, another campaign, back"); h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[4]); h_none(&b.s[0].u[4]); h_open("V", 3, 0, &b, 1); T(h_ok(3, 1, 0) && h_has(3, "Man 4", 1), "the battle after it is right");
    }
    {   /* the record's file: another program has it, then a full drive */
        static char was[20000], is[20000]; char full[MAX_PATH + 96]; h_restart(); h_del("L"); h_army(&a, 8); h_open("L", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_none(&a.s[0].u[1]); h_none(&a.s[0].u[2]); h_open("L", 6, 4, &a, 1);
        T(h_ok(6, 2, 0) && h_lines("L", was, sizeof was) > 200, "a battle on file"); store_path("L", p, sizeof p); snprintf(full, sizeof full, "%s.new", p);
        for (int k = 0; k < 2; k++) {
            h_restart(); HANDLE h = CreateFileA(p, GENERIC_READ, k ? FILE_SHARE_WRITE | FILE_SHARE_DELETE : 0, NULL, OPEN_EXISTING, 0, NULL); h_open("L", 6, 4, &a, 1); h_look(900, 0); int no = g_held && !g_nbat; CloseHandle(h);
            T(no && h_lines("L", is, sizeof is) && !strcmp(was, is), k ? "the same when it could be written" : "another program has the record's file: nothing is written"); h_look(900, 0); T(!g_held && h_ok(6, 2, 0), "then it is free: the record is there");
        }
        h_restart(); HANDLE h = CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); h_open("L", 6, 4, &a, 1); b = a; h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[4]); h_none(&b.s[0].u[4]); h_none(&b.s[0].u[6]); h_open("L", 7, 4, &b, 1); CloseHandle(h);
        h_look(900, 0); h_look(3000, 0); T(h_ok(6, 2, 0) && h_ok(7, 2, 0) && h_has(7, "Man 4", 1) && h_has(7, "Man 6", 0), "it is not free until a battle later: that one is on the record too");
        h_lines("L", was, sizeof was); a = b; h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[5]); h_none(&a.s[0].u[5]); h_full = 1; h_open("L", 8, 5, &a, 1);
        T(h_lines("L", is, sizeof is) && !strcmp(was, is) && GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES, "the drive is full: the old file stays whole, nothing lies about"); h_full = 0; h_look(3500, 0); h_restart(); h_open("L", 8, 5, &a, 1);
        T(h_ok(8, 1, 0) && h_ok(7, 2, 0) && h_ok(6, 2, 0), "there is room again: the battle is written");
    }
    {   /* the id of a deleted wreck comes back after 20 minutes */
        h_restart(); h_del("U"); h_army(&a, 4); h_open("U", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[1].u[0]); int own = h_foe; hP.s[1].u[0].out = 1; h_build(1);
        static HU c; memset(&c, 0, sizeof c); c.id = 0x9000; c.kind = VEH; c.there = 1; strcpy(c.breed, "dg_tank"); h_kill(NULL, &c); int its = h_foe; b = a; h_none(&b.s[1].u[0]); h_open("U", 6, 4, &b, 1);
        T(h_ok(6, 0, 2) && ((h_by(6, "", 0) == own && h_by(6, "", 1) == its) || (h_by(6, "", 0) == its && h_by(6, "", 1) == own)), "a captured tank gets the id of the lost Chimera's wreck and is lost as well: two cards, each with its own enemy");
    }
    for (int k = 0; k < 9; k++) {                                          /* a captured vehicle, in no squad on the map */
        h_restart(); h_del("J"); h_army(&a, 4); h_open("J", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); static HU c; memset(&c, 0, sizeof c); c.id = 0x9700; c.kind = VEH; c.there = 1; strcpy(c.breed, "dg_tank"); if (k == 3) c.tag = c.noown = c.foe = 1; h_loose = &c;
        HU *me = &hP.s[0].u[0]; h_twice = k < 5; if (k < 7) h_kill(k == 3 ? me : NULL, &c); else if (k == 7) h_lose(&c, EV_LOST); else { h_lose(&c, EV_LOST); h_kill(NULL, &hP.s[1].u[0]); h_clock(1500); }
        h_tick += 1500; if (k > 3 && k < 7) c.tag = c.noown = c.foe = 1; if (k == 6) c.noown = 0; if (k && k < 7) h_kill(k > 2 ? me : NULL, &c); h_clock(1500);
        int last = h_foe; b = a; if (k == 1) { HS *q = h_sq(&b, "dg_tank"); *h_u(q, 0, VEH, "x", "") = c; h_none(h_u(q, 0, MAN, "x", "")); } if (k == 8) h_none(&b.s[1].u[0]); h_loose = NULL; h_open("J", 6, 4, &b, 1);
        T(k == 1 || (k > 2 && k < 8) ? h_ok(6, 0, 0) : h_ok(6, 0, 1) && h_by(6, "", 0) == last && (k < 8 || !strcmp(g_fall[g_nfall - 1].name, "chimera_ac")),
          k == 0 ? "a captured tank is lost: one card" : k == 1 ? "knocked out twice, repaired and brought home: none" : k == 2 ? "knocked out twice and lost: one card, with the last one who did it" : k == 3 ? "one that is possessed: none"
          : k == 4 ? "knocked out, repaired, possessed and destroyed: none" : k == 5 ? "the same, and the game does not count it a second time: none" : k == 6 ? "nor when it has the player's tag again" : k == 7 ? "it is lost and nobody gets the kill, as a drop pod that is done: none" : "the same, and the own Chimera is shot: that one only");
    }
    {   /* a vehicle that was possessed once and taken back ; who killed it last */
        h_restart(); h_del("O"); h_army(&a, 4); for (int i = 0; i < 3; i++) a.s[1].u[i].tag = 1; HS *q = h_sq(&a, "chimera"); h_u(q, 0x9100, VEH, "chimera_ac", ""); h_u(q, 0x9101, MAN, CR, "Crew 3"); h_u(q, 0x9102, MAN, CR, "Crew 4"); h_open("O", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1);
        h_twice = 1; h_kill(NULL, &hP.s[1].u[0]); h_kill(NULL, &hP.s[1].u[0]); int last = h_foe; h_kill(NULL, &hP.s[1].u[1]); h_tick += 2000; h_turn(&hP.s[2], 0); h_back(1); h_kill(&hP.s[0].u[0], &hP.s[2].u[1]); h_kill(&hP.s[0].u[0], &hP.s[2].u[0]); b = a; b.n = 1; h_open("O", 6, 4, &b, 1);
        T(h_ok(6, 2, 1) && h_by(6, "", 0) == last && h_has(6, "Crew 1", 1) && h_has(6, "Crew 2", 0) && !h_has(6, "Crew 3", 0) && !h_has(6, "Crew 3", 1), "a Chimera with the tag of an earlier battle is lost like any other, the one possessed in this battle is not");
    }
    {   /* possessed or boarded: who went over to the enemy, and who is lost */
        static const struct { int old; const char *t, *want, *what; int own; } TT[] = {                        /* own = 1: nobody can tell by the tags alone */
            { 0, "E01 b02 T k", "Man 1+,Man 2-", "a tank turns and lives to the end: it is home again, with its crew", 0 },
            { 0, "E01 b02 e20 w T k p20 p21 p22 p23 p24", "Man 1+,Man 2-", "knocked out and repaired, turned, destroyed by the player: no loss", 0 },
            { 0, "E01 b02 T k p20 p21 p22 p23 p24", "Man 1+,Man 2-", "the same, and never knocked out before", 0 },
            { 0, "E01 b02 e22 w T k p21 p22 x22 p23 p24 p20 x20", "Man 1+,Man 2-", "one of the crew went down and was bandaged, then it turned", 0 },
            { 0, "E01 b02 e20 e22 w T k", "Man 1+,Man 2-", "the same, and it lives", 0 },
            { 0, "E01 b02 e20 e21 w T k b20 b21 b22 b23 b24", "Man 1+,Man 2-", "it turns and burns out, nobody gets a kill", 0 },
            { 0, "E01 b02 T k s20 b21 b22 b23 b24 k", "Man 1+,Man 2-", "it turns and sinks", 0 },
            { 0, "E01 b02 k ! T b21 b20 b22 b23 b24", "Man 1+,Man 2-", "it turns and blows up at once", 1 },
            { 0, "E01 b02 E21 b22 w T k p23 p24 p20", "Man 1+,Man 2-,Tanker 0+,Tanker 1-", "one shot and one burned before it turns, dead in their seats: they are lost", 0 },
            { 0, "E01 b02 E21 x21 w T k p22 p23 p24 p20", "Man 1+,Man 2-,Tanker 0+", "the same, his body is gone", 0 },
            { 1, "E01 b02 T k p20 p21 p22 p23 p24", "Man 1+,Man 2-", "turned in an earlier battle and now again: no loss", 1 },
            { 1, "T p20 p21 p22 p23 p24", "", "the same, and the first kill of the battle is the tank", 1 },
            { 1, "E01 b02 ! k T p20 p21 p22 p23 p24", "Man 1+,Man 2-", "the same, destroyed as it turns, a moment after another kill", 1 },
            { 1, "T p21 p22 p23 p24", "", "the same, its crew first, the hull comes home", 1 },
            { 1, "E01 b02 E21 b22 k w T k p20 p23 p24", "Man 1+,Man 2-,Tanker 0+,Tanker 1-", "the second time, after one was shot and one burned", 1 },
            { 1, "E01 b02 k E22", "Man 1+,Man 2-,Tanker 1+", "marked in an earlier battle, not turned: a man of its crew is shot", 0 },
            { 1, "b21 b22 E20 k", "Tanker 0-,Tanker 1-,tank+", "the same: the tank is lost with two of its crew", 0 },
            { 0, "E01 b02 E21 E22 E23 E24 w B k p20", "Man 1+,Man 2-,Tanker 0+,Tanker 1+,Tanker 2+,Tanker 3+,tank+", "its crew is shot, the enemy boards it, the player destroys it: lost, and a kill for him", 0 },
            { 1, "E01 b02 E21 E22 E23 E24 w B k p20", "Man 1+,Man 2-,Tanker 0+,Tanker 1+,Tanker 2+,Tanker 3+,tank+", "the same with the marks of an earlier battle", 0 },
            { 1, "E21 E22 E23 E24 w B b20 k", "Tanker 0+,Tanker 1+,Tanker 2+,Tanker 3+,tank-", "and it burns out in the enemy's hands", 0 },
            { 1, "E01 b02 b21 b22 E23 E24 w B k", "Man 1+,Man 2-,Tanker 0-,Tanker 1-,Tanker 2+,Tanker 3+", "and the enemy has it to the end: it comes home", 0 },
            { 1, "E01 b02 K k E21 E22 E23 w B k p20", "Man 1+,Man 2-,Tanker 0+,Tanker 1+,Tanker 2+,tank+", "one of its crew turns in the Chimera, then the enemy boards it, the player destroys it: lost", 0 },
            { 1, "E21 E22 E23 k ! K B p20 p10", "Tanker 0+,Tanker 1+,Tanker 2+,tank+", "the same in a moment, and the Chimera is no loss", 1 },
            { 0, "E01 b02 T k p21 p22 p23 p24 w U w k E20", "Man 1+,Man 2-,tank+", "turned, its crew shot, taken back and lost", 1 },
            { 0, "T k p21 p22 p23 p24 w U w k b20 k", "tank-", "taken back and burned out", 1 },
            { 0, "T k q20 p21 p22 p23 p24 w U w k S20 k", "tank-", "knocked out by the player, taken back, sunk", 1 },
            { 0, "E01 b02 e20 T k p21 p22 p23 p24 w U w k", "Man 1+,Man 2-", "taken back and brought home", 0 },
            { 0, "T k p21 p22 p23 p24 w U w k w B k p20", "tank+", "taken back, then the enemy boards it, the player destroys it", 1 },
            { 0, "E01 b02 o4 T k p21 p22 p23 p20 w E24", "Man 1+,Man 2-,Tanker 3+", "one of the crew was not in it when it turned: he is shot later", 0 },
            { 0, "E01 b02 r T k p20 p21 p22 p23 p24 p06 E05", "Man 1+,Man 2-,Man 5+", "a passenger turns with it", 0 },
            { 2, "E01 b02 c w T k p20 p05 p06", "Man 1+,Man 2-", "a captured tank with a crew from another squad turns", 0 },
            { 3, "E01 b02 c w T k p20 p05 p06", "Man 1+,Man 2-", "the same, and it did that in an earlier battle, too", 1 },
            { 3, "E01 b02 c w T k p05 p06 b20", "Man 1+,Man 2-", "and its crew is shot before it burns out", 1 },
            { 0, "n E21 E20 y E01 b02", "Tanker 0+,tank+,Man 1+,Man 2-", "shot before they have the player's tag", 0 },
            { 1, "n E21 E20 y E01 b02", "Tanker 0+,tank+,Man 1+,Man 2-", "the same, marked in an earlier battle", 0 },
            { 1, "n b21 b20 k y E01 b02", "Tanker 0-,tank-,Man 1+,Man 2-", "burned before they have it", 0 },
            { 1, "n E01 b02 k w y k E21 b22 E20", "Man 1+,Man 2-,Tanker 0+,Tanker 1-,tank+", "marked in an earlier battle and sent in late", 0 },
            { 1, "n E01 b02 k w k", "Man 1+,Man 2-", "and not sent in at all", 0 },
            { 0, "E01 b02 T k X21 X22 k", "Man 1+,Man 2-", "two who turned shoot an ally's men: no kills of the player's", 1 },
            { 1, "! E21 E22 E23 E24 B p20", "Tanker 0+,Tanker 1+,Tanker 2+,Tanker 3+,tank+", "marks of an earlier battle, its crew is shot, the enemy boards it, the player destroys it, all within a second", 0 },
            { 0, "a20 ! T b20 w k", "", "own fire knocks it out, it is repaired, turns and burns out within a second", 1 },
            { 0, "E01 b02 b20 k", "Man 1+,Man 2-,tank-", "it burns out, nobody gets the kill: lost", 0 },
            { 0, "E01 p20 p02 k", "Man 1+,Man 2-,tank-", "own fire destroys it, and a man: both are lost, and no kill", 0 },
            { 0, "E01 a20 w k", "Man 1+", "own fire knocks it out, it is repaired and comes home", 0 },
            { 0, "a20 w E20 E24 k", "tank-,Tanker 3+", "own fire knocks it out, it is repaired and shot: the game counts it once, nobody knows by whom", 0 },
            { 0, "e20 w b20 k", "tank+", "knocked out by the enemy, repaired, burned out: he has it", 0 },
            { 0, "k s20 k", "tank-", "it sinks", 0 }, { 0, "k S20 k", "tank-", "it sinks, and the game does not count it", 0 }, { 0, "e20 w S20 k", "tank+", "the same, knocked out before", 0 },
            { 0, "E01 b02 d20 k w k", "Man 1+,Man 2-", "a drop pod, its men are out: lost for the game, no loss", 0 }, { 0, "k ! d20 k k k w k", "", "a moment before the next kill", 0 }, { 0, "k D20 k", "tank+", "the gun of an armed one is shot: lost", 0 },
            { 0, "C k b20 x20 k w k", "", "a Cyclops blows itself up: no loss", 0 }, { 0, "C k b20 k w k", "", "and its wreck stays", 0 }, { 0, "C k E20 k", "tank+", "it is shot: lost", 0 },
            { 0, "k l20 k", "tank-", "its crew blows it up", 0 }, { 0, "k ! l20 k k k w k", "tank-", "a moment before the next kill", 0 } };
        for (int tags = 0; tags < 2; tags++) {
            g_okCount = !tags;
            for (int i = 0; i < (int)(sizeof TT / sizeof TT[0]); i++) if (!tags || !TT[i].own) {
                int turns = strchr(TT[i].t, 'T') || strchr(TT[i].t, 'K'), ok = 1; for (int back = 0; back < (turns ? 6 : 2); back++) { h_flag = back & 1; ok &= h_tale(TT[i].t, TT[i].old, TT[i].want, back >> 1); } h_flag = 0;
                char w[200]; snprintf(w, sizeof w, "%s%s", tags ? "by the tags alone: " : "", TT[i].what); T(ok, w);
            }
        }
        g_okCount = 1;
    }
    {   /* the kill comes before the count ; a loss on the page ; a battle in which nobody of the army is so far */
        h_restart(); h_del("OR"); h_army(&a, 4); h_open("OR", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); h_order = 1; int k = h_kill(NULL, &hP.s[1].u[0]); h_order = 0; b = a; h_none(&b.s[1].u[0]); h_open("OR", 6, 4, &b, 1); T(h_ok(6, 0, 1) && h_by(6, "", 0) == k, "the kill comes before the count: the killer stays");
        h_lose(&hP.s[1].u[1], EV_LOST); h_lose(&hP.s[0].u[1], EV_LOST); h_clock(5000); T(!g_acc.calls, "a unit is deleted on the page (dismissed): no battle begins");
        a = b; for (int s = 0; s < 2; s++) for (int i = 0; i < a.s[s].np; i++) a.s[s].u[i].id += 0x400; h_inb = 1; static HU e; memset(&e, 0, sizeof e); e.t = -2; e.id = 0xFFF2; e.kind = VEH; e.there = 1; strcpy(e.breed, "dg_tank"); h_lose(&e, EV_LOST); int none = !g_acc.nsq;
        h_fight(&a); hP = a; h_build(1); h_clock(5000); none &= !g_acc.nsq; h_kill(NULL, &hP.s[0].u[1]); T(none && g_acc.nsq == 2 && g_acc.bid[0] == 0x8400, "an enemy is lost before anybody of the army is on the map: the ids of the battle are read later");
        b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_open("OR", 7, 5, &b, 1); T(h_ok(7, 2, 0) && g_idSame == 4 && !g_idOther, "and the battle is right");
    }
    {   /* a look that finds nobody does not hold up the next one: a call-in is done before the army is there, a moment later a captured tank is shot. It is repaired, turns and is gone, and nobody else is lost */
        h_restart(); h_del("LN"); h_army(&a, 4); h_open("LN", 5, 3, &a, 1); h_inb = 1; hP = a; h_build(1); h_tick += 5000; static HU pod, c; memset(&pod, 0, sizeof pod); pod.id = 0x9600; pod.kind = VEH; pod.there = 1; strcpy(pod.breed, "sm_drop_pod");
        h_lose(&pod, EV_LOST); int none = !g_acc.nsq; h_fight(&a); hP = a; h_build(1); h_tick += 100; memset(&c, 0, sizeof c); c.id = 0x9700; c.kind = VEH; c.there = 1; strcpy(c.breed, "dg_tank"); h_loose = &c; h_kill(NULL, &c);
        h_tick += 5000; c.tag = c.noown = c.foe = 1; h_build(1); h_clock(1100); h_loose = NULL; h_open("LN", 6, 4, &a, 1); T(none && h_ok(6, 0, 0), "a captured tank is shot a moment after a look that found nobody, then it turns: no loss");
    }
    for (int v = 0; v < 2; v++) {                                          /* shot after the homecoming, 20 to 160 ms before the simulation stops: the captured tank is in the army already, the campaign is saved ; they are the player's still, or player 0's */
        h_restart(); h_del("DD"); h_army(&a, 8); h_open("DD", 5, 3, &a, 1); h_fight(&a); for (int s = 0; s < 2; s++) for (int i = 0; i < a.s[s].np; i++) a.s[s].u[i].id += 0x400;
        hP = a; strcpy(hP.s[0].u[4].who, "Another"); h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = hP; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); HS *q = h_sq(&b, "dg_tank"); h_u(q, 0x9700, VEH, "dg_tank", ""); h_none(h_u(q, 0, MAN, "x", ""));
        hP = b; h_inb = 1 + v; h_build(1); h_tick += 1500; h_kill(NULL, &hP.s[0].u[4]); h_kill(NULL, &hP.s[1].u[0]); h_open("DD", 6, 3, &b, 1);
        T(h_ok(6, 2, 0) && h_has(6, "Man 1", 1) && h_has(6, "Man 2", 0) && g_idSame == 9 && !g_idOther, "a man and the Chimera are shot after the homecoming: they are in the army, and the ids of the battle still count");
    }
    {   /* a call-in whose nation has no name left for him ; a captured tank whose wreck is gone, and the next one with its id */
        h_restart(); h_del("NN"); h_army(&a, 4); h_open("NN", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); static HU c; memset(&c, 0, sizeof c); c.id = 0xA000; c.kind = MAN; c.there = 1; strcpy(c.breed, PD);
        h_kill(NULL, &c); h_tick += 9000; h_kill(NULL, &c); int last = h_foe; c.id = 0xA010; h_kill(NULL, &c); h_open("NN", 6, 4, &a, 1); T(h_ok(6, 2, 0) && h_by(6, "", 0) == last, "a call-in without a name goes down twice, another one once: a card for each");
        h_fight(&a); hP = a; h_twice = 1; c.id = 0x9700; c.kind = VEH; strcpy(c.breed, "dg_tank"); h_loose = &c; h_kill(NULL, &c); h_tick += 1500; h_kill(NULL, &c); h_loose = NULL; h_build(1); h_tick += 60000; h_kill(NULL, &hP.s[0].u[1]);
        strcpy(c.breed, "bp_chimera"); h_loose = &c; h_kill(NULL, &c); h_loose = NULL; b = a; h_none(&b.s[0].u[1]); HS *q = h_sq(&b, "bp_chimera"); *h_u(q, 0, VEH, "x", "") = c; h_none(h_u(q, 0, MAN, "x", ""));
        h_open("NN", 7, 5, &b, 1); T(h_ok(7, 1, 1) && h_cards(7, 'v') == 1 && strcmp(g_fall[g_nfall - 1].name, "bp_chimera"), "a captured tank is lost, a captured Chimera gets the id of its wreck and comes home: the tank is on the list");
    }
    for (int k = 0; k < 2; k++) {                                          /* the own Chimera and its crew are shot */
        h_restart(); h_del("SC"); h_army(&a, 4); h_open("SC", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); for (int i = 0; i < 3; i++) h_kill(NULL, &hP.s[1].u[i]);
        if (!k) { hP.s[1].u[0].out = 1; h_build(1); h_tick += 1300000; } h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[1].u[1]); h_none(&b.s[1].u[2]);
        if (!k) b.s[1].u[0].battles = b.s[1].u[0].marked = 0; h_open("SC", 6, 4, &b, 1);
        T(h_ok(6, 3, !k), k ? "the Chimera and its crew are shot, the hull comes home: no loss" : "its wreck is deleted, a captured one of its kind gets the id and comes home as a squad like it: the own one is lost");
    }
    {   /* the whole army is shot: its numbers are those of the first look, 0 and 0 */
        h_restart(); h_del("AL"); h_army(&a, 4); h_open("AL", 2, 1, &a, 1); h_fight(&a); strcpy(a.s[0].u[1].who, "Another"); hP = a; h_build(1); int men = 0;
        for (int s = 0; s < 2; s++) for (int i = 0; i < a.s[s].np; i++) if (a.s[s].u[i].breed[0]) { men += a.s[s].u[i].kind == MAN; h_kill(NULL, &hP.s[s].u[i]); }
        b.n = 0; h_open("AL", 3, 2, &b, 1); h_restart(); store_load("AL"); T(h_ok(3, men, 1) && h_has(3, "Man 1", 1), "all of them shot, one has another name in the battle: his name in the army is in the file");
    }
    {   /* nobody is shot between the two */
        h_restart(); h_del("NI"); h_army(&a, 4); h_open("NI", 5, 3, &a, 1); h_fight(&a); hP = a; h_build(1); static HU c; memset(&c, 0, sizeof c); c.id = 0x9700; c.kind = VEH; c.there = 1; strcpy(c.breed, "dg_tank"); h_loose = &c; h_twice = 1;
        h_kill(NULL, &c); h_kill(NULL, &c); int f1 = h_foe; h_tick += 1300000; strcpy(c.breed, "bp_chimera"); h_kill(NULL, &c); h_loose = NULL; h_open("NI", 6, 4, &a, 1);
        T(h_ok(6, 0, 2) && h_by(6, "", 0) == f1 && h_by(6, "", 1) == f1 + 1, "a captured tank is lost, the next kill is a captured Chimera with the id of its wreck: both are on the list");
    }
    for (int k = 0; k < 5; k++) {                                          /* the battle is on file, and before the army is there the game ends, or the page is left */
        static HA two, was; static char buf[60000]; h_restart(); h_del("S"); h_del("S2"); h_army(&a, 8); HS *q = h_sq(&a, "terminators"); for (int i = 0; i < 3; i++) h_u(q, 0x8600u + (uint32_t)i, TERM, "sm_terminator_tactical_1", "");
        q = h_sq(&a, "bp_lr"); h_u(q, 0x9400, VEH, "bp_lr", ""); h_u(q, 0x9401, MAN, CR, "Tanker 0"); h_open("S", 5, 3, &a, 1); was = a; h_fight(&a); for (int s = 0; s < a.n; s++) for (int i = 0; i < a.s[s].np; i++) a.s[s].u[i].id += 0x400;
        strcpy(a.s[0].u[1].who, "Another"); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_kill(NULL, &hP.s[0].u[3]); h_kill(NULL, &hP.s[1].u[0]); h_kill(NULL, &hP.s[2].u[0]); h_kill(NULL, &hP.s[3].u[1]); h_tick += 2000; h_turn(&hP.s[3], 0); h_kill(NULL, &hP.s[0].u[1]);
        b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_none(&b.s[1].u[0]); h_none(&b.s[2].u[0]); h_none(&b.s[2].u[1]); b.n = 3; h_army(&two, 3);
        h_first("S", 6, 4, 0); if (k == 2) h_open("S2", 1, 1, &two, 1); else h_restart(); if (k == 1) { h_first("S", 6, 4, 0); h_restart(); }
        if (k != 3) {
            store_path("S", p, sizeof p); HANDLE h = k == 4 ? CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE; h_open("S", 6, 4, &b, 1);
            if (k == 4) { CloseHandle(h); for (int i = 1; i < 3; i++) { HU *u = &b.s[0].u[i]; u->id = 0x8000u + (uint32_t)i; u->there = 1; strcpy(u->breed, PD); snprintf(u->who, sizeof u->who, "New %d", i); } h_click(1000, 0, &b); }
            h_lines("S", buf, sizeof buf);
            T(h_ok(6, 4, 1) && h_has(6, "Man 1", 1) == 1 && h_has(6, "Man 2", 0) == 1 && h_has(6, "", 1) == 2 && h_has(6, "", 0) == 1 && g_idSame == 9 && !g_idOther && g_over == 2 && !strstr(buf, "\na\t") && !strstr(buf, "\np\t"),
              k == 0 ? "the game ends before the army of a battle is there: the next day the list is right" : k == 1 ? "it ends there twice" : k == 2 ? "another campaign is opened instead" : "the next day another program has the record as the campaign opens, the first click is RESUPPLY");
        } else {
            h_open("S", 5, 3, &was, 1); int none = !g_nbat && !g_nfall; h_fight(&was); hP = was; h_build(1); h_kill(NULL, &hP.s[0].u[7]); h_none(&was.s[0].u[7]); h_open("S", 6, 4, &was, 1);
            T(none && h_ok(6, 1, 0) && h_has(6, "Man 7", 1), "the next day an older save is loaded: nothing of that battle is left");
        }
    }
    {   /* the record's file can not be read from the opening of the campaign on: a battle that is left, one that is fought, RESUPPLY, the next one */
        static HA was; h_restart(); h_del("HL"); h_army(&a, 8); h_open("HL", 2, 1, &a, 1); h_restart(); store_path("HL", p, sizeof p); HANDLE h = CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); h_open("HL", 2, 1, &a, 1);
        was = a; h_fight(&a); hP = a; h_build(1); static HU c; memset(&c, 0, sizeof c); c.id = 0xB000; c.kind = MAN; c.there = 1; strcpy(c.breed, PD); strcpy(c.who, "Call-in"); h_kill(NULL, &c); h_kill(NULL, &hP.s[0].u[5]); a = was; h_open("HL", 2, 1, &a, 1);
        h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_kill(NULL, &hP.s[0].u[3]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_open("HL", 3, 2, &b, 1); CloseHandle(h);
        for (int i = 1; i < 3; i++) { HU *u = &b.s[0].u[i]; u->id = 0x8000u + (uint32_t)i; u->there = 1; strcpy(u->breed, PD); snprintf(u->who, sizeof u->who, "New %d", i); } h_click(1000, 0, &b); h_click(1000, 0, &b);
        h_fight(&b); hP = b; h_build(1); h_kill(NULL, &hP.s[0].u[4]); h_none(&b.s[0].u[4]); h_none(&b.s[0].u[5]); h_open("HL", 4, 3, &b, 1);
        T(h_ok(3, 2, 0) && h_has(3, "Man 1", 1) && h_has(3, "Man 2", 0) && h_ok(4, 2, 0) && h_has(4, "Man 4", 1) && h_has(4, "Man 5", 0), "another program has the record's file until the first battle is over: both battles are right, the one that was left is not in them");
    }
    for (int k = 0; k < 3; k++) {                                          /* written, but another program has the old file open, so it can not be replaced */
        static HA two; char full[MAX_PATH + 96]; h_restart(); h_del("NW"); h_del("NW2"); h_army(&a, 8); h_army(&two, 3); h_open("NW", 2, 1, &a, 1); h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]);
        store_path("NW", p, sizeof p); snprintf(full, sizeof full, "%s.new", p); HANDLE h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); h_open("NW", 3, 2, &b, 1);
        if (k) h_restart(); else h_open("NW2", 1, 1, &two, 1);
        CloseHandle(h); if (k == 2) { FILE *f = fopen(full, "rb+"); if (f) { fseek(f, 0, SEEK_END); _chsize(_fileno(f), ftell(f) - 3); fclose(f); } }
        h_open("NW", 3, 2, &b, 1);
        T(k < 2 ? h_ok(3, 2, 0) && h_has(3, "Man 1", 1) && h_has(3, "Man 2", 0) && GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES : g_nbat == 1 && !h_cards(3, 'h'),
          k == 0 ? "the file can not be replaced, another campaign is opened: the battle is there all the same" : k == 1 ? "the same, the game is closed" : "the new file is not whole: the old one counts");
    }
    {   /* battles fought where this record is not: the saves are in the Steam cloud */
        h_restart(); h_del("PC"); h_army(&a, 8); h_open("PC", 2, 1, &a, 1); h_restart(); h_open("PC", 5, 3, &a, 1); int one = g_nbat == 1 && h_bat(5)->won == -1; h_restart(); h_open("PC", 5, 3, &a, 1);
        T(one && h_bat(5)->won == -1, "three battles fought on another PC, two of them won: the result of the last one is not known"); h_open("PC", 7, 5, &a, 1); h_open("PC", 9, 5, &a, 1); h_open("PC", 10, 6, &a, 1); T(h_bat(7)->won == 1 && !h_bat(9)->won && h_bat(10)->won == 1, "both won, both lost: known");
    }
    {   /* the purchase file of the unit limits can not be written as a hero is bought */
        snprintf(g_ucDir, sizeof g_ucDir, "%s\\caps", g_storeDir); CreateDirectoryA(g_ucDir, NULL); InitializeCriticalSection(&g_ucLock); f_tcctor = (void *)h_ctor; f_tccopy = (void *)h_copy; f_addall = (void *)h_addall; f_rmall = (void *)h_rmall;
        f_fromstr = (void *)h_fromstr; f_settags = (void *)h_settags; f_tcdtor = (void *)h_dtor; O_SES_ARMY = 0x100; g_ucOn = g_ucLimitsOn = 1; g_ucModDone = 1; uc_parse_section("chapter=0,1,sm_chapter_master*\0");
        for (int k = 0; k < 3; k++) {
            char full[MAX_PATH + 96]; h_del("UC"); h_del("UC2"); uc_path("UC", p, sizeof p); DeleteFileA(p); snprintf(full, sizeof full, "%s.new", p); DeleteFileA(full); h_ucday(); memset(h_uc, 0, sizeof h_uc);
            h_army(&a, 6); h_open("UC", 2, 1, &a, 1); h_click(1000, 1, &a); uc_save(); HS *q = h_sq(&a, "sm_chapter_master(sm)"); for (int i = 0; i < 2; i++) { char w[24]; snprintf(w, sizeof w, "Hero %d", i); h_u(q, 0xA000u + (uint32_t)i, MAN, PD, w)->t = i + 1; }
            HANDLE h = k == 2 ? CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE; h_full = k < 2; h_click(1000, 1, &a); int none = !h_bought("UC") && h_nomore(); h_full = 0; if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            if (k == 1) { static HA two; h_army(&two, 3); h_open("UC2", 1, 1, &two, 1); h_click(1000, 1, &two); } else if (!k) for (int i = 0; i < 3; i++) h_click(2000, 0, &a);
            int there = k == 2 || h_bought("UC") == 1; h_ucday(); h_open("UC", 2, 1, &a, 1); h_click(1000, 1, &a); b = a; b.n = 2; h_fight(&b); h_open("UC", 3, 2, &b, 1); h_click(1000, 1, &b);
            T(none && there && h_nomore() && h_bought("UC") == 1, k == 0 ? "the drive is full as a hero is bought: written later, he counts when he has fallen" : k == 1 ? "the same, another campaign is opened before that" : "another program has the purchase file, the game is closed: the same");
        }
        h_ucday(); uc_path("UC", p, sizeof p); HANDLE h = CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); h_open("UC", 3, 2, &b, 1); h_click(1000, 1, &b); CloseHandle(h); int kept = h_bought("UC") == 1; h_click(1000, 1, &b);
        T(kept && h_nomore() && h_bought("UC") == 1, "another program has the purchase file as the campaign opens: read as soon as it can be, he still counts");
        g_ucOn = g_ucLimitsOn = 0; memset(h_uc, 0, sizeof h_uc); g_ucCamp[0] = 0;
    }
    {   /* attack or defence */
        h_restart(); h_del("M"); h_army(&a, 4); h_att = 1; h_open("M", 0, 0, &a, 1); h_att = 0; h_open("M", 1, 1, &a, 1); h_att = 1; h_open("M", 2, 1, &a, 1); T(h_bat(1)->kind == 'a' && h_bat(2)->kind == 'd', "the engine turns the flag round as a battle ends: the first was an attack, the second a defence");
        h_restart(); h_open("M", 2, 1, &a, 1); T(h_bat(1)->kind == 'a' && h_bat(2)->kind == 'd', "in the file too"); h_att = 0;
        h_restart(); h_del("M"); store_path("M", p, sizeof p); FILE *f = fopen(p, "wb"); fputs("v\t1\tGEM UnitHistory 0.50 battle record: s = the army as last seen\ns\t6\t3\t4\t1\t3\t10\t0\t0\n", f);
        static const struct { int won, g0, g1; char was, is; } B[6] = { { 1, 3, 4, 'd', 'a' }, { 0, 4, 4, 'd', 'a' }, { 1, 4, 4, 'a', 'd' }, { 0, 4, 3, 'a', 'd' }, { 1, 0, 0, 'a', 0 }, { 0, 5, 5, 0, 'a' } };
        for (int i = 0; i < 6; i++) { fprintf(f, "b\t%d\t%d\t2\t5\t5\t1\t1\t0\t0\t%d\t%d\t1797973628\t0\t-\t-\t-\t0\t0\t0", i + 1, B[i].won, B[i].g0, B[i].g1); if (B[i].was) fprintf(f, "\t%c", B[i].was); fputc('\n', f); } fclose(f);
        int ok = 1; for (int k = 0; k < 2; k++) { h_restart(); h_open("M", 6, 3, &a, 1); for (int i = 0; i < 6; i++) ok &= h_bat(i + 1)->kind == B[i].is; } T(ok, "battles written up to 0.50 had it the wrong way round: put right by the ground, and once only");
        g_okAttack = 0; h_open("M", 7, 3, &a, 1); T(h_bat(7)->kind == 'a', "an engine without the flag: by the ground"); g_okAttack = 1;
    }
    {   /* without the event ; other events */
        h_restart(); h_del("N"); h_army(&a, 8); h_open("N", 2, 1, &a, 6); h_look(400, 0); h_look(3000, 0); T(g_pre.men == 10 && g_preGames == 2, "an engine without the event: the army is known after a look");
        h_fight(&a); hP = a; strcpy(hP.s[0].u[1].who, "Another"); h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]);
        h_open("N", 3, 2, &b, 0); h_look(500, 0); h_look(2600, 0); h_look(2600, 0); h_restart(); store_load("N"); T(h_ok(3, 1, 0) && h_has(3, "Man 1", 1), "the check comes later: his name in the army is in the file too"); h_none(&b.s[0].u[2]);
        h_restart(); h_del("N"); h_open("N", 2, 1, &a, 6); h_look(400, 0); h_look(3000, 0); h_fight(&a); h_fight(&b); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_open("N", 3, 2, &b, 6);
        T(g_armyOf == 3, "the check waits until the army stands still"); h_look(500, 0); h_look(2600, 0); h_look(2600, 0); T(h_ok(3, 2, 0) && h_bat(3)->men1 == 8, "then it is as right, a first look without all units is replaced");
        h_restart(); h_del("N"); h_open("N", 2, 1, &a, 0); h_look(3000, 0); hP.n = 0; h_build(0); int l = g_lines;
        h_event(h_view, 0x1020, 1); h_event(h_view, EV_ARMY, 0); void *x[8] = { h_vtX }; h_event(x, EV_ARMY, 1);
        T(g_none == -1 && l == g_lines, "other events, the start of a load and other pages do nothing");
    }
    {   /* a new campaign without a unit ; the switches */
        h_restart(); h_del("0"); a.n = 0; h_open("0", 0, 0, &a, 1); T(g_last.valid && !g_nbat, "a new campaign without a unit"); h_army(&a, 3); hP = a; h_look(900, 0); T(g_pre.men == 5, "its first purchase");
        h_fight(&a); b = a; h_none(&b.s[0].u[0]); h_open("0", 1, 1, &b, 1); T(h_ok(1, 1, 0), "its first battle");
        cfg_armycheck = 0; h_restart(); h_del("X"); h_army(&a, 8); h_open("X", 2, 1, &a, 1); h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_open("X", 3, 2, &b, 1);
        T(h_ok(3, 1, 0) && h_bat(3)->men1 == 8, "ArmyCheck=0: only the kill log"); cfg_armycheck = 1;
        cfg_record = 0; h_restart(); h_del("X"); h_open("X", 2, 1, &a, 1); T(!g_last.valid && !g_nbat, "Record=0: nothing"); cfg_record = 1;
        for (int k = 0; k < 2; k++) {
            cfg_lostveh = k; h_restart(); h_del("X"); h_army(&a, 8); h_open("X", 2, 1, &a, 1); h_fight(&a); hP = a; h_build(1); h_lose(&hP.s[1].u[0], EV_LOST); h_died(&hP.s[1].u[0]); h_clock(3000); b = a; h_none(&b.s[1].u[0]); h_open("X", 3, 2, &b, 1); int one = h_ok(3, 0, k);
            h_bout(&b, &a, 1, -1, -1); h_open("X", 4, 2, &a, 1); T(one && h_ok(4, 1, 0), k ? "LostVehicles=1: a vehicle that burned out is on the list" : "LostVehicles=0: only with a kill, as before 0.52");
        }
        cfg_names = 0; h_restart(); h_del("X"); h_army(&a, 8); h_open("X", 2, 1, &a, 1); h_fight(&a); hP = a; h_build(1); h_kill(NULL, &hP.s[0].u[1]); h_kill(NULL, &hP.s[0].u[5]); b = a; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); h_open("X", 3, 2, &b, 1);
        T(h_ok(3, 2, 0), "names switched off: the one who went down and lives is still told from the dead"); cfg_names = 1;
    }
}

/* ---- 0.52: the record's file can not be read for a long time, or the game ends at a bad moment (found by the third review) ---- */
static HANDLE h_hold(const char *camp, const char *more, int reads) { char p[MAX_PATH + 80], q[MAX_PATH + 96]; store_path(camp, p, sizeof p); snprintf(q, sizeof q, "%s%s", p, more); return CreateFileA(q, GENERIC_READ, reads ? FILE_SHARE_READ | FILE_SHARE_WRITE : 0, NULL, OPEN_EXISTING, 0, NULL); }
static void h_new(HA *b) { for (int i = 1; i < 8; i++) { HU *u = &b->s[0].u[i]; if (u->breed[0]) continue; h_none(u); u->id = 0x8000u + (uint32_t)i; u->kind = MAN; u->there = 1; strcpy(u->breed, PD); snprintf(u->who, sizeof u->who, "New %d", i); } }      /* RESUPPLY: new men with the ids of the dead */
static int h_two(int n, const char *shot, const char *burned) { int ok = h_ok(n, 2, 0) && h_has(n, shot, 1) == 1 && h_has(n, burned, 0) == 1; if (!ok) { const Battle *b = h_bat(n); printf("       battle %d: %d men %d vehicles\n", n, b ? b->fm : -1, b ? b->fv : -1); for (int i = 0; i < g_nfall; i++) if (g_fall[i].n == n) printf("       %c \"%s\" by %s\n", g_fall[i].type, g_fall[i].pname, g_fall[i].killer); } return ok; }
/* a battle: shot = the men who are shot dead, burned = who burns, up = who is shot and lives (-1 = nobody) */
static void h_bout(const HA *a, HA *b, int shot, int burned, int up) { static HA w; w = *a; h_fight(&w); hP = w; h_build(1); h_kill(NULL, &hP.s[0].u[shot]); if (up >= 0) h_kill(NULL, &hP.s[0].u[up]); *b = w; h_none(&b->s[0].u[shot]); if (burned >= 0) h_none(&b->s[0].u[burned]); }
static void h_wait(const HA *b) { h_click(1000, 0, b); h_click(3100, 0, b); h_click(3100, 0, b); }
static void held_cases(const char *dir)
{
    static HA a, b, c, z; HANDLE h = INVALID_HANDLE_VALUE; char p[MAX_PATH + 80], pn[MAX_PATH + 96];
    printf("the record's file in use for long\n");
    for (int k = 0; k < 8; k++) {                                          /* two loads of the page at one battle count, RESUPPLY between them */
        int early = k < 6 ? k / 3 : k - 6, how = k < 6 ? k % 3 : 3; static HA in;
        static const char *w[] = { "in use as the campaign opens: battle 3, free after it, then RESUPPLY", "  the same, in use until the page has loaded again (a battle that was left)", "  the same, free exactly as it loads again",
                                   "the game ended before the army came, then in use: free after it, then RESUPPLY", "  the same, in use until the page has loaded again", "  the same, free exactly as it loads again",
                                   "in use as the campaign opens, free as the page loads again, before the army is there", "the game ended before the army came, then in use: free as the page loads again, before the army is there" };
        h_restart(); h_del("H"); h_army(&a, 8); h_open("H", 2, 1, &a, 1); if (!early) { h_restart(); h = h_hold("H", "", 0); h_open("H", 2, 1, &a, 1); }
        h_bout(&a, &b, 1, 2, 3); if (early) { h_first("H", 3, 2, 0); h_restart(); h = h_hold("H", "", 0); }
        h_open("H", 3, 2, &b, 1); if (!how) CloseHandle(h);
        h_new(&b); h_click(1000, 0, &b);
        if (how) {
            c = b; h_fight(&c); hP = c; h_build(1); h_inb = 0;             /* START saves the army as it is, battle 4 is left to the page */
            if (how == 2) CloseHandle(h);
            if (how == 3) { h_first("H", 3, 2, 0); CloseHandle(h); h_tick += 4000; in = b; h_coming = &in; h_event(h_view, EV_ARMY, 1); } else h_open("H", 3, 2, &b, 1);
            if (how == 1) CloseHandle(h);
        }
        h_wait(&b); T(h_two(3, "Man 1", "Man 2"), w[k]);
    }
    for (int k = 0; k < 2; k++) {
        h_restart(); h_del("H"); h_army(&a, 8); h_open("H", 2, 1, &a, 1); h_restart(); h = h_hold("H", "", 0); h_open("H", 2, 1, &a, 1);
        h_bout(&a, &b, 1, -1, -1); h_open("H", 3, 2, &b, 1); h_click(900, 0, &b); if (!k) { CloseHandle(h); h_click(1000, 0, &b); } h_click(3000, 0, &b);
        h_bout(&b, &c, 2, 3, 4); h_open("H", 4, 2, &c, 1); if (k) CloseHandle(h); h_wait(&c);
        T(h_two(4, "Man 2", "Man 3") && (k || (h_ok(3, 1, 0) && h_has(3, "Man 1", 1))), k ? "in use over two battles: the last one is right" : "in use over one battle: this one and the next are right");
    }
    for (int k = 0; k < 3; k++) {
        static const char *w[] = { "back while it is in use, the next battle is begun and left, free before the page is back", "  the same, free after it", "  no next battle" };
        h_restart(); h_del("H"); h_army(&a, 8); h_open("H", 2, 1, &a, 1); h_restart(); h = h_hold("H", "", 0); h_open("H", 2, 1, &a, 1);
        c = a; h_fight(&c); hP = c; h_build(1); int e1 = h_kill(NULL, &hP.s[0].u[1]), e2 = h_kill(NULL, &hP.s[1].u[0]); h_kill(NULL, &hP.s[0].u[3]);
        b = c; h_none(&b.s[0].u[1]); h_none(&b.s[0].u[2]); for (int i = 0; i < 3; i++) h_none(&b.s[1].u[i]); h_drop(&b);
        h_open("H", 3, 2, &b, 1); h_click(900, 0, &b);
        if (k < 2) { c = b; h_fight(&c); hP = c; h_build(1); h_kill(NULL, &hP.s[0].u[4]); if (!k) CloseHandle(h); h_open("H", 3, 2, &b, 1); if (k) CloseHandle(h); } else CloseHandle(h);
        h_wait(&b); int veh = 0; for (int i = 0; i < g_nfall; i++) { int e = 0; if (g_fall[i].n == 3 && g_fall[i].type == 'v') veh = sscanf(g_fall[i].killer, H_FOE, &e) == 1 && e == e2; }
        T(h_ok(3, 4, 1) && h_by(3, "Man 1", 0) == e1 && veh && h_has(3, "Man 2", 0) && h_has(3, "Crew 1", 0) && h_has(3, "Crew 2", 0), w[k]);
    }
    for (int k = 0; k < 3; k++) {
        static const char *w[] = { "back while it is in use, another campaign is opened, free by then", "  the same, and a battle of that one", "  no other campaign" };
        h_restart(); h_del("H"); h_del("Z"); h_army(&z, 5); h_open("Z", 4, 2, &z, 1); h_army(&a, 8); h_open("H", 2, 1, &a, 1); h_restart(); h = h_hold("H", "", 0); h_open("H", 2, 1, &a, 1);
        h_bout(&a, &b, 1, 2, 3); h_open("H", 3, 2, &b, 1); h_click(900, 0, &b);
        if (k < 2) { h_open("Z", 4, 2, &z, 1); CloseHandle(h); if (k) { h_bout(&z, &c, 1, -1, -1); h_open("Z", 5, 3, &c, 1); } h_open("H", 3, 2, &b, 1); } else CloseHandle(h);
        h_wait(&b); T(h_two(3, "Man 1", "Man 2"), w[k]);
    }
    for (int k = 0; k < 3; k++) {
        static const char *w[] = { "a new campaign with the name of an old one, whose file is in use until after its first battle", "  the same, free in the battle", "  never in use" };
        h_restart(); h_del("N"); h_army(&a, 8); h_open("N", 0, 0, &a, 1); for (int g = 1; g <= 3; g++) { h_bout(&a, &b, g, -1, -1); a = b; h_open("N", g, g, &a, 1); }
        h_restart(); if (k < 2) h = h_hold("N", "", 0); h_army(&b, 8); h_open("N", 0, 0, &b, 1); h_click(900, 0, &b);
        h_bout(&b, &c, 6, 7, -1); if (k == 1) CloseHandle(h); h_open("N", 1, 1, &c, 1); if (!k) CloseHandle(h);
        h_wait(&c); T(g_nbat == 1 && h_two(1, "Man 6", "Man 7"), w[k]);
    }
    for (int k = 0; k < 2; k++) {
        h_restart(); h_del("H"); store_path("H", p, sizeof p); snprintf(pn, sizeof pn, "%s.new", p); DeleteFileA(pn); h_army(&a, 8); h_open("H", 2, 1, &a, 1);
        h_bout(&a, &b, 1, 2, -1); h = h_hold("H", "", 1); h_open("H", 3, 2, &b, 1); h_wait(&b); CloseHandle(h); int left = GetFileAttributesA(pn) != INVALID_FILE_ATTRIBUTES;
        h_restart(); if (!k) h = h_hold("H", ".new", 0); h_open("H", 3, 2, &b, 1); if (!k) CloseHandle(h); h_wait(&b); int ok = left && h_two(3, "Man 1", "Man 2");
        h_restart(); h_open("H", 3, 2, &b, 1); T(ok && h_two(3, "Man 1", "Man 2"), k ? "  nothing in use then" : "the old file could not be replaced, and at the next start the new one is in use");
    }
    for (int k = 0; k < 3; k++) {
        static const char *w[] = { "the game ended as a record was written for the first time: the new file is empty", "  it is half there", "  half a new file beside a whole old one" };
        h_restart(); h_del("H"); store_path("H", p, sizeof p); snprintf(pn, sizeof pn, "%s.new", p); DeleteFileA(pn); h_army(&a, 8); if (k == 2) { h_open("H", 0, 0, &a, 1); h_restart(); }
        FILE *f = fopen(pn, "wb"); if (k) fputs("v\t1\tGEM UnitHistory 0.51 battle record: s = the army as last se", f); fclose(f);
        for (int n = 0; n < 3; n++) { h_restart(); h_open("H", n, n, &a, 1); h_wait(&a); h_bout(&a, &b, n, -1, -1); h_open("H", n + 1, n + 1, &b, 1); h_wait(&b); a = b; }
        h_restart(); h_open("H", 3, 3, &a, 1); T(!g_held && g_nbat == 3 && g_nfall == 3, w[k]);
    }
    for (int k = 0; k < 6; k++) {                                          /* two PCs, the saves are in the Steam cloud */
        static const char *w[] = { "the game ended before the army came, opened again", "  RESUPPLY on another PC between", "  only opened on another PC between" }; char t[120], A[MAX_PATH], B[MAX_PATH], old[MAX_PATH]; int how = k / 2;
        snprintf(old, sizeof old, "%s", g_storeDir); snprintf(A, sizeof A, "%s\\pcA", dir); snprintf(B, sizeof B, "%s\\pcB", dir); CreateDirectoryA(A, NULL); CreateDirectoryA(B, NULL); snprintf(t, sizeof t, "%s%s", w[how], k & 1 ? " (veterans)" : "");
        snprintf(g_storeDir, sizeof g_storeDir, "%s", B); h_del("H"); snprintf(g_storeDir, sizeof g_storeDir, "%s", A); h_del("H"); h_restart();
        h_army(&a, 8); if (k & 1) for (int s = 0; s < a.n; s++) for (int i = 0; i < a.s[s].np; i++) a.s[s].u[i].battles = 2;
        h_open("H", 2, 1, &a, 1); h_bout(&a, &b, 1, 2, 3); h_first("H", 3, 2, 0); h_restart();
        if (how) { snprintf(g_storeDir, sizeof g_storeDir, "%s", B); h_open("H", 3, 2, &b, 1); h_click(900, 0, &b); if (how == 1) { h_new(&b); h_click(900, 0, &b); } h_restart(); snprintf(g_storeDir, sizeof g_storeDir, "%s", A); }
        h_open("H", 3, 2, &b, 1); h_wait(&b); T(h_two(3, "Man 1", "Man 2"), t); snprintf(g_storeDir, sizeof g_storeDir, "%s", old);
    }
    for (int k = 0; k < 8; k++) {                                          /* two units of one kind: one is sent in and lost, the other stays at home, and the map gives it another id or name ; new men in a squad that stays at home */
        char t[160]; int tank = k < 4 && !(k & 2), v = k & 1 ? 3 : k < 4 ? 0 : k / 2 - 1; snprintf(t, sizeof t, "the game ended before the army came: a %s is lost, the one at home has %s", tank ? "dreadnought" : "sniper", v == 3 ? "a new id and a new name" : v == 2 ? "a new name" : v ? "a new id" : "nothing new");
        a.n = 0; for (int i = 0; i < 2; i++) { HS *q = h_sq(&a, tank ? "dread" : "sniper"); h_u(q, 0x9100u + 0x100u * (uint32_t)i, tank ? VEH : MAN, tank ? "sm_dreadnought" : "mp/ig/sniper", tank ? "" : i ? "Stays" : "Gone"); }
        for (int s = 0; s < 2; s++) { HS *q = h_sq(&a, "squad_pdf"); for (int i = 0; i < 6; i++) { char m[24]; snprintf(m, sizeof m, "%s %d", s ? "Two" : "Man", i); h_u(q, 0x8000u + 0x100u * (uint32_t)s + (uint32_t)i, MAN, PD, m); } }
        for (int s = 0; s < a.n; s++) for (int i = 0; i < a.s[s].np; i++) a.s[s].u[i].battles = 2; for (int i = 3; i < 6; i++) a.s[2].u[i].battles = 0;
        h_restart(); h_del("H"); h_open("H", 2, 1, &a, 1); hP = a; if (v & 1) hP.s[1].u[0].id = 0x8456; if (v & 2 && !tank) strcpy(hP.s[1].u[0].who, "Renamed");
        hP.s[0].u[0].marked = 1; for (int i = 0; i < 6; i++) hP.s[3].u[i].marked = 1;
        h_inb = 1; h_build(1); h_tick += 30000; h_kill(NULL, &hP.s[3].u[0]); h_tick += 3000; h_kill(NULL, &hP.s[0].u[0]);
        b = hP; h_none(&b.s[0].u[0]); h_none(&b.s[3].u[0]); h_drop(&b); h_first("H", 3, 2, 0); h_restart(); h_open("H", 3, 2, &b, 1); h_wait(&b);
        T(h_ok(3, tank ? 1 : 2, tank) && h_has(3, "Two 0", 1) == 1 && (tank || h_has(3, "Gone", 1) == 1), t);
    }
    for (int k = 0; k < 4; k++) {
        static const char *w[] = { "an older save, and the battle is fought again", "  and nobody waits for the army of the older save", "in use from the first time on: an older save, and the battle is fought again", "  and nobody waits for the army of the older save" };
        h_restart(); h_del("H"); h_army(&a, 8); h_open("H", 2, 1, &a, 1); h_click(3100, 0, &a); if (k >= 2) { h_restart(); h = h_hold("H", "", 0); h_open("H", 2, 1, &a, 1); }
        h_bout(&a, &b, 1, 2, -1); h_open("H", 3, 2, &b, 1); h_open("H", 2, 1, &a, k & 1 ? 0 : 1); h_bout(&a, &b, 5, 6, -1); h_open("H", 3, 2, &b, 1); if (k >= 2) CloseHandle(h);
        h_wait(&b); T(h_two(3, "Man 5", "Man 6"), w[k]);
    }
    /* the Windows user has a name with letters that the system's code page lacks: the dll's own start, in such a folder */
    static const wchar_t *nm[] = { L"Plain", L"M\u00FCller", L"\u0418\u0433\u043E\u0440\u044C", L"Pawe\u0142", L"\u738B\u4F1F" }; static const char *say[] = { "Plain", "u umlaut", "Cyrillic", "Polish l", "Chinese" };
    wchar_t w0[MAX_PATH], src[MAX_PATH], d[MAX_PATH], q[MAX_PATH + 40], root[MAX_PATH]; char store[MAX_PATH], t[80]; int cl = cfg_log; uh_w(dir, w0); GetSystemDirectoryW(src, MAX_PATH - 20); wcscat(src, L"\\version.dll");
    for (int i = 0; i < 5; i++) {
        swprintf(d, MAX_PATH, L"%ls\\%ls", w0, nm[i]); CreateDirectoryW(d, NULL); wcscat(d, L"\\Indomitus Launcher"); CreateDirectoryW(d, NULL); wcscpy(root, d); wcscat(d, L"\\payload"); CreateDirectoryW(d, NULL); wcscat(d, L"\\abcd1234"); CreateDirectoryW(d, NULL);
        swprintf(q, MAX_PATH + 40, L"%ls\\gem_unithistory.dll", d); CopyFileW(src, q, FALSE); HMODULE m = LoadLibraryExW(q, NULL, DONT_RESOLVE_DLL_REFERENCES);
        swprintf(q, MAX_PATH + 40, L"%ls\\gem_unithistory.ini", d); FILE *f = _wfopen(q, L"wb"); fputs("[UnitHistory]\r\nLostVehicles=0\r\nEmplacementTag=other\r\n", f); fclose(f);
        if (g_log) fclose(g_log); g_log = NULL; g_lines = 0; g_storeDir[0] = 0; DllMain((HINSTANCE)m, DLL_PROCESS_ATTACH, NULL); int ini = !cfg_lostveh && !strcmp(cfg_emptag, "other"); snprintf(store, sizeof store, "%s", g_storeDir); install("call_to_arms_ed.exe");
        if (g_log) fclose(g_log); g_log = NULL; swprintf(q, MAX_PATH + 40, L"%ls\\gem_unithistory.log", d); int log = GetFileAttributesW(q) != INVALID_FILE_ATTRIBUTES;
        load_ini(""); h_init(dir); cfg_log = 0; snprintf(g_storeDir, sizeof g_storeDir, "%s", store); h_restart(); h_del("H");
        h_army(&a, 8); h_open("H", 2, 1, &a, 1); h_bout(&a, &b, 1, -1, -1); h_open("H", 3, 2, &b, 1); h_wait(&b); swprintf(q, MAX_PATH + 40, L"%ls\\combat_log\\H.txt", root); int file = GetFileAttributesW(q) != INVALID_FILE_ATTRIBUTES;
        h_restart(); h_open("H", 3, 2, &b, 1); snprintf(t, sizeof t, "a Windows user folder with letters of another alphabet: %s", say[i]); if (!(m && ini && log && file)) printf("       loaded %d, ini %d, log %d, record %d\n", m != NULL, ini, log, file);
        T(m && ini && log && file && h_ok(3, 1, 0), t); FreeLibrary(m);
    }
    load_ini(""); h_init(dir); cfg_log = cl;
    {   /* the ini reads as with the ANSI calls ; a folder's name in the system's code page is found, too */
        typedef DWORD (WINAPI *SecFn)(const char *, char *, DWORD, const char *); typedef DWORD (WINAPI *StrFn)(const char *, const char *, const char *, char *, DWORD, const char *); typedef UINT (WINAPI *IntFn)(const char *, const char *, INT, const char *);
        HMODULE k32 = GetModuleHandleA("kernel32.dll"); SecFn sec = (SecFn)(void *)GetProcAddress(k32, "GetPrivateProfileSectionA"); StrFn str = (StrFn)(void *)GetProcAddress(k32, "GetPrivateProfileStringA"); IntFn num = (IntFn)(void *)GetProcAddress(k32, "GetPrivateProfileIntA");
        static char x[40000], y[40000]; char ini[MAX_PATH]; int same = 1, cuts = 0; snprintf(ini, sizeof ini, "%s\\wide.ini", dir); FILE *f = fopen(ini, "wb"); fputs("[S]\r\nA=1\r\nB=  two words \r\nC=\"quoted \"\r\nD=\r\nE=M\xFCller \xC3\xBC \x80 \x98 \x81\r\nF=-7\r\nG=12x\r\n[UnitCaps]\r\n", f);
        for (int i = 0; i < 700; i++) fprintf(f, "unit_%d_\xE9(ig) = %d ; Pool %d\r\n", i, i % 9, i / 7); fputs("[Z]\r\nQ=9\r\n", f); fclose(f);
        static const DWORD cap[] = { 40000, 16384, 1000, 64, 3 }; static const char *key[] = { "A", "B", "C", "D", "E", "F", "G", "none" };
        for (int s = 0; s < 3; s++) for (int i = 0; i < 5; i++) { static const char *sn[] = { "UnitCaps", "S", "none" }; memset(x, 1, sizeof x); memset(y, 1, sizeof y); DWORD m = sec(sn[s], x, cap[i], ini), n = GetPrivateProfileSectionA(sn[s], y, cap[i], ini); int e = m == n && !memcmp(x, y, m + 2); cuts += e && n == cap[i] - 2; if (!e) printf("       section %s, %lu bytes: %lu, want %lu\n", sn[s], cap[i], n, m); same &= e; }
        for (int k = 0; k < 8; k++) { for (int i = 2; i < 5; i++) { DWORD m = str("S", key[k], "d\xE9 f", x, cap[i], ini), n = GetPrivateProfileStringA("S", key[k], "d\xE9 f", y, cap[i], ini); int e = m == n && !strcmp(x, y); if (!e) printf("       %s, %lu bytes: \"%s\" (%lu), want \"%s\" (%lu)\n", key[k], cap[i], y, n, x, m); same &= e; } same &= num("S", key[k], 5, ini) == GetPrivateProfileIntA("S", key[k], 5, ini); }
        T(same && cuts >= 3, "the ini reads as with the ANSI calls, a section longer than the buffer is cut the same");
        wchar_t u[UH_PW], v[UH_PW], a1[UH_PW]; uh_w("C:\\\xD0\x98 \xE7\x8E\x8B", u); uh_w("C:\\M\xFCller", v); MultiByteToWideChar(CP_ACP, 0, "C:\\M\xFCller", -1, a1, UH_PW);
        T(!wcscmp(u, L"C:\\\u0418 \u738B") && !wcscmp(v, a1), "a path in UTF-8, and one in the system's code page");
    }
}

/* ---- whole campaigns against the truth ---- */
/* by the rules of the engine: ids and names are dealt anew only as the army goes into a battle (h_load), nothing changes on the way home ; whoever is new, on the page or in the battle, gets a free
   id from the engine's pool (uh_test_pool.inc) and the first free name, often those of the dead: a body that is deleted frees them and leaves its place in the squad empty. A freed id comes back
   last, after some 20 minutes ; in half of the campaigns at once (h_dense), as if every battle was as long as that */
static unsigned h_seed = 51; static int R(int n) { h_seed = h_seed * 1103515245u + 12345u; return (int)((h_seed >> 16) % (unsigned)n); }
typedef struct { const char *unit; int nat; const char *br[12]; int k0; } HK;                                             /* nat 1 = Krieg (125 names), 0 = Cadia, 2 = no names ; k0 = the kind of place 0 */
static const HK H_K[] = {
    { "squad_pdf", 0, { PD "_sgt", PD, PD, PD, PD, PD, PD, PD, PD "2", PD "2" }, MAN }, { "squad_dk", 1, { "mp/ig/dk_sgt", "mp/ig/dk", "mp/ig/dk", "mp/ig/dk", "mp/ig/dk", "mp/ig/dk", "mp/ig/dk", "mp/ig/dk", "mp/ig/dk_mg" }, MAN },
    { "chimera", 0, { "chimera_ac", CR "_c", CR, CR }, VEH }, { "leman", 1, { "leman_russ", "mp/ig/dk_crew_c", "mp/ig/dk_crew", "mp/ig/dk_crew", "mp/ig/dk_crew" }, VEH }, { "mortar_team", 0, { "mortar_80", PD, PD }, GUN },
    { "terminators", 2, { "sm_terminator_sgt_1", "sm_terminator_tactical_1", "sm_terminator_tactical_1", "sm_terminator_tactical_1", "sm_terminator_tactical_1" }, TERM }, { "sniper", 0, { "mp/ig/sniper" }, MAN }, { "dread", 2, { "sm_dreadnought" }, VEH },
    { "tac_pod", 0, { "drop_pod_crew", "mp/sm/tac_sgt", "mp/sm/tac", "mp/sm/tac", "mp/sm/tac" }, VEH }, { "cyclops", 2, { "ely_cyclops" }, VEH },
    { "dg_tank", 1, { "dg_tank", "mp/ig/dk_crew_c", "mp/ig/dk_crew", "mp/ig/dk_crew", "mp/ig/dk_crew" }, VEH }, { "dg_rhino", 0, { "dg_rhino", CR, CR, CR, CR }, VEH } };
#define NK (int)(sizeof H_K / sizeof H_K[0] - 2)                            /* the last two are only captured */
#define ND 700
typedef struct { int n, by[ND], nd; char type[ND], br[ND][48], who[ND][24], sq[ND][40], kind; int bt[ND], men1, veh1, kinf, kveh; } HTr;       /* by = the number of the last enemy, 0 = none, -1 = one of the player's own */
static HTr h_tr[24]; static int h_ntr;
static int h_t, h_dense; static Pool h_pool; static ULONGLONG h_poolAt;
static uint32_t h_newid(void)
{
    p_step(&h_pool, h_dense ? P_DELAY + 1 : (int)((h_tick - h_poolAt) / 20)); h_poolAt = h_tick;
    return 0x8000u + (uint32_t)p_new(&h_pool);
}
static void h_freeid(uint32_t id) { p_step(&h_pool, (int)((h_tick - h_poolAt) / 20)); h_poolAt = h_tick; p_free(&h_pool, (int)(id - 0x8000u)); }
static void h_scene(const HA *a) { p_init(&h_pool); h_poolAt = h_tick; for (int s = 0; s < a->n; s++) for (int p = 0; p < a->s[s].np; p++) if (a->s[s].u[p].breed[0]) p_take(&h_pool, (int)(a->s[s].u[p].id - 0x8000u)); }      /* a page with this army */
static int h_known(const HA *a, const char *w) { for (int s = 0; s < a->n; s++) for (int p = 0; p < a->s[s].np; p++) if (!strcmp(a->s[s].u[p].who, w)) return 1; return 0; }
static void h_newname(const HA *a, int nat, char *w)
{
    w[0] = 0; if (nat == 2) return;
    for (int k = 0; k < (nat ? 125 : 4000); k++) { char t[24]; snprintf(t, sizeof t, nat ? "%d" : "Cadian %d", (k * 37 + 11) % (nat ? 125 : 4001)); if (!h_known(a, t)) { strcpy(w, t); return; } }
}
static int h_kindof(const HK *K, int p) { return p ? (K->nat == 2 ? TERM : MAN) : K->k0; }
static const HK *h_kd(const char *unit) { for (int i = 0; i < NK + 2; i++) if (!strcmp(H_K[i].unit, unit)) return &H_K[i]; return NULL; }
static void h_fill(HA *a, HS *q, const HK *K, int p) { HU *u = &q->u[p]; memset(u, 0, sizeof *u); uint32_t id = h_newid(); char w[24]; h_newname(a, K->nat, w); u->id = id; u->kind = h_kindof(K, p); u->there = 1; u->t = ++h_t; strcpy(u->breed, K->br[p]); if (u->kind == MAN) strcpy(u->who, w); }
static void h_buy(HA *a) { if (a->n >= 24) return; const HK *K = &H_K[R(NK)]; HS *q = h_sq(a, K->unit); while (q->np < 12 && K->br[q->np]) q->np++; for (int p = 0; p < q->np; p++) h_fill(a, q, K, p); h_freeid(h_newid()); }      /* the page shows a unit and takes it away: the next squad is far from this one */
/* into a battle: the map's own units have their ids (from 0x8003 on, most maps a few hundred in a row) ; squad by squad, place by place: whose id is taken gets another one. 1 man in 25 has a name that is taken */
static void h_load(HA *a)
{
    int n = R(3) ? R(40) : R(600), at = R(2) ? 0 : R(300);
    h_inb = 1; p_init(&h_pool); h_poolAt = h_tick; for (int i = 0; i < n; i++) p_take(&h_pool, 3 + at + R(n + 9));
    for (int s = 0; s < a->n; s++) for (int p = 0; p < a->s[s].np; p++) {
        HU *u = &a->s[s].u[p]; if (!u->breed[0]) continue;
        if (!p_take(&h_pool, (int)(u->id - 0x8000u))) u->id = h_newid();
        u->noown = R(2);                                                  /* from the battle before */
        if (u->who[0] && R(25) == 0) { char w[24]; h_newname(a, h_kd(a->s[s].unit)->nat, w); strcpy(u->who, w); }
    }
}
static int h_dead[120][14], h_from[120][14];                                /* 1 shot, 2 nobody gets the kill, 3 a hull that comes back, 8 gone and no loss ; | 4 = went down before ; by: as HTr */
static int h_hull(const HU *u) { return u->kind == VEH || u->kind == GUN; }
static int h_fit(const HU *u) { return u->breed[0] && !u->dead && !u->out && !u->foe && !u->sunk; }                         /* there, alive and the player's */
static void h_gone(int s, int p) { HU *u = &hP.s[s].u[p]; u->out = 1; h_freeid(u->id); ((uint32_t *)PTR(h_recs[s], O_REC_MEMB))[p] = NOBODY; }      /* his body is deleted */
static void h_hit(int s, int p) { int k = h_kill(NULL, &hP.s[s].u[p]); if (k) h_from[s][p] = k; }
static HU *h_mine(void) { for (int k = 0; k < 200; k++) { HS *q = &hP.s[R(hP.n)]; HU *u = &q->u[R(q->np)]; if (h_fit(u) && u->marked && !u->noown) return u; } return NULL; }
static void h_foedies(void) { static HU e; memset(&e, 0, sizeof e); e.t = -2; e.id = 0xFFF2; e.kind = MAN; e.there = 1; strcpy(e.breed, "mp/tg/warhammer/bp_rifle"); h_tick += 1100; h_kill(h_mine(), &e); if (!g_okCount) h_clock(0); }                 /* and the dll looks at the army */
/* told = the game has counted this death. If not, a man's is counted now ; a vehicle is destroyed and nothing says so, burns or is destroyed by own fire, sinks, sinks and nothing says so, or its crew blows it up. The wreck stays for a while */
static struct { int own, sunk, mute, left, pods, bombs; } Z;
static void h_die(int s, int p, int how, int told)
{
    HU *u = &hP.s[s].u[p]; int way = told ? 0 : h_hull(u) ? R(5) : 1; h_dead[s][p] = (h_dead[s][p] & 4) | how;
    if (!told && h_hull(u)) { Z.own += way == 1; Z.sunk += way == 2; Z.mute += !way || way == 3; Z.left += way == 4; }
    if (way == 1 || way == 2) h_lose(u, EV_LOST); else if (way == 4) h_lose(u, EV_LEFT);
    if (h_hull(u)) h_tick += (ULONGLONG)R(12000);
    if (way == 2 || way == 3) h_sank(u); else h_died(u);
    if (h_hull(u)) h_clock(1000 + R(3000));
    if (h_hull(u) && !told && (!way || way == 3)) h_foedies();            /* somebody dies somewhere before the wreck is gone */
    if (R(2)) h_gone(s, p);
}
static struct { int turned, again, lived, empty, back, backlost, out, rider, alone, seat, boarded, boardlost; } Y;
/* the vehicle turns on the player, with everybody in it and the dead in their seats: it is shot with its crew, burns out, lives to the end, is taken back. Men of other squads can be in it, or be its whole crew */
#define ALL_IN(S) for (int k_ = 0; k_ < hP.n; k_++) for (int p_ = 0; p_ < hP.s[k_].np; p_++) if (hP.s[k_].u[p_].breed[0] && hP.s[k_].u[p_].in == (S) + 1)
static int h_turns(int s)
{
    HS *q = &hP.s[s]; HU *v = &q->u[0]; int live = 0, own = 0, r2 = R(3) == 0;
    if (R(3) == 0) { if (R(3)) h_hit(s, 0); else h_lose(v, EV_LOST); h_dead[s][0] = 4; h_tick += (ULONGLONG)R(9000); if (R(3) == 0) h_hit(s, 0); }           /* knocked out and repaired before */
    for (int p = 1; p < q->np; p++) {
        HU *u = &q->u[p]; int r = R(24); if (!h_fit(u)) continue;
        u->in = R(10) ? s + 1 : 0; h_tick += (ULONGLONG)R(4000); if (r < 7) h_hit(s, p); if (r < 4) h_dead[s][p] = 4;                               /* 0 to 3 down and up again, 4 to 6 shot, 7 to 9 burned */
        if (r > 3 && r < 10) { h_die(s, p, r < 7 ? 1 : 2, r < 7); if (R(2)) u->in = 0; } else { Y.out += !u->in; own += u->in > 0; }
    }
    if (r2 || !own) for (int k = 1 + R(3); k > 0; k--) {                   /* men of other squads, sent in with it or before: a squad goes in as a whole (22 of 22 in the saves) */
        int rs = R(hP.n), rp = R(hP.s[rs].np); HU *u = &hP.s[rs].u[rp]; if (rs == s || !h_fit(u) || h_hull(u) || u->in || (u->tag && !g_okCount)) continue;
        for (int p = 0; !u->marked && p < hP.s[rs].np; p++) if (p != rp && h_fit(&hP.s[rs].u[p])) { hP.s[rs].u[p].marked = 1; hP.s[rs].u[p].noown = 0; } if (!u->marked) { u->marked = 1; u->noown = 0; } u->in = s + 1; Y.rider++; Y.alone += !own;
    }
    h_build(1); h_tick += 60000; h_foedies();
    ALL_IN(s) { HU *u = &hP.s[k_].u[p_]; if (u->out) continue; live += !u->dead; Y.seat += u->dead; }
    if (!live) { ALL_IN(s) hP.s[k_].u[p_].in = 0; return 1; }             /* nobody in it who lives: it does not turn */
    Y.turned++; Y.again += v->tag; h_side = 1 + 2 * R(2); h_turnv(s);
    int f = R(20), first = R(2), tb = R(4); h_tick += 1000 + (ULONGLONG)R(4000); if (tb) h_back(tb > 1); h_tick += (ULONGLONG)R(30000); if (!g_okCount || R(3)) h_foedies();
#define FATE(S, P) do { HU *k = R(4) ? h_mine() : NULL; h_die(S, P, 8, k && h_kill(k, &hP.s[S].u[P])); h_tick += (ULONGLONG)R(2500); } while (0)              /* shot by the player, or burned */
    if (f < 4) Y.lived++;
    else {
        if (f < 12 && first) FATE(s, 0);
        ALL_IN(s) if (!hP.s[k_].u[p_].dead && !hP.s[k_].u[p_].out && (k_ == s || R(4))) FATE(k_, p_);
        if (f < 12 && !first) FATE(s, 0); else if (f >= 12) Y.empty++;
        if (f >= 15 && g_okCount) {                                       /* taken back: shot, burned out, brought home */
            Y.back++; h_tick += 30000; v->foe = v->noown = 0; h_build(1); h_foedies(); int g = R(3); if (!g) h_hit(s, 0);
            if (g < 2) { h_die(s, 0, g ? 2 : 1, !g); Y.backlost++; }
        }
    }
    for (int p = 1; p < q->np; p++) if (h_fit(&q->u[p]) && !q->u[p].in && R(2)) { h_tick += 5000; int r = R(3); if (r) h_hit(s, p); h_die(s, p, r ? 1 : 2, r); }
    return 1;
}
/* its crew is dead, the enemy boards it and the player's tag goes a moment later (dcg/user_error): the player destroys it, takes it back, or it is the enemy's to the end and comes home */
static int h_boarded(int s)
{
    HS *q = &hP.s[s]; HU *v = &q->u[0]; Y.boarded++; if (R(4) == 0) { h_hit(s, 0); h_dead[s][0] = 4; }
    for (int p = 1; p < q->np; p++) if (h_fit(&q->u[p])) { h_tick += (ULONGLONG)R(4000); int r = R(6); if (r) h_hit(s, p); h_die(s, p, r ? 1 : 2, r); }
    h_tick += 30000; v->foe = h_side = 1 + 2 * R(2); v->noown = !g_okCount; h_build(1); h_tick += (ULONGLONG)R(3500); if (R(3)) { if (R(2)) h_foedies(); v->noown = 1; h_build(1); h_tick += 3000; if (R(2)) h_foedies(); }
    int f = R(7);
    if (f < 3) { HU *k = h_mine(); int c = k ? h_kill(k, v) : 0; if (c) h_from[s][0] = c; h_die(s, 0, 1, c); Y.boardlost++; }
    else if (f == 3) { v->foe = v->noown = 0; h_build(1); h_tick += 3000; if (R(2)) { h_hit(s, 0); h_die(s, 0, 1, 1); } }
    else if (f == 4) h_die(s, 0, 2, 0);
    return 1;
}
typedef struct { int battles, dead, silent, up, wrong, hulls, wiped, all, calls, restarts, resupply, bought, aborted, older, capt, captlost, cards, gifts, full, other, early, locked, late; } HSum;
static void h_truth(HTr *t, int n) { memset(t, 0, sizeof *t); t->n = n; }
static void h_add(HTr *t, char type, const HU *page, const char *unit, int by) { if (t->nd == ND) { printf("too many dead\n"); exit(3); } int i = t->nd++; t->type[i] = type; t->by[i] = by; t->bt[i] = page->battles + page->marked; strcpy(t->br[i], page->breed); strcpy(t->who[i], page->who); strcpy(t->sq[i], unit); }
static int h_compare(int say)
{
    int bad = 0; static char used[MAX_FALL]; memset(used, 0, sizeof used);
    if (g_nbat != h_ntr) { if (say) printf("       %d battles on record, %d fought\n", g_nbat, h_ntr); return 1; }
    int all = 0;
    for (int k = 0; k < h_ntr; k++) {
        const HTr *t = &h_tr[k]; const Battle *b = h_bat(t->n); int m = 0, v = 0, e = 0;
        if (!b) { bad++; continue; }
        for (int i = 0; i < t->nd; i++) {
            int hit = -1; m += t->type[i] == 'h'; v += t->type[i] == 'v'; e += t->type[i] == 'e'; char by[48]; snprintf(by, sizeof by, t->by[i] > 0 ? H_FOE : "-", t->by[i]);
            for (int f = 0; f < g_nfall && hit < 0; f++) { const Fallen *c = &g_fall[f]; if (!used[f] && c->n == t->n && c->type == t->type[i] && !strcmp(c->name, t->br[i]) && !strcmp(c->pname, t->who[i]) && !strcmp(c->squad, t->sq[i]) && (t->by[i] < 0 ? c->ktype != '-' && strncmp(c->killer, H_FOE, 17) : !strcmp(c->killer, by)) && c->battles == t->bt[i]) hit = f; }
            if (hit < 0) { bad++; if (say) printf("       battle %d: %c %s \"%s\" (%s, %d battles, killer %s) is not on the list\n", t->n, t->type[i], t->br[i], t->who[i], t->sq[i], t->bt[i], by); } else used[hit] = 1;
        }
        all += t->nd;
        if (b->fm != m || b->fv != v || b->fe != e || b->men1 != t->men1 || b->veh1 != t->veh1 || b->kind != t->kind || b->kinf != t->kinf || b->kveh != t->kveh) { bad++; if (say) printf("       battle %d (%c): lost %d %d %d, want %d %d %d ; after it %d men %d vehicles, want %d %d ; %c ; killed %d %d, want %d %d\n", t->n, t->kind, b->fm, b->fv, b->fe, m, v, e, b->men1, b->veh1, t->men1, t->veh1, b->kind, b->kinf, b->kveh, t->kinf, t->kveh); }
    }
    if (g_nfall != all) { bad++; if (say) printf("       %d cards, want %d\n", g_nfall, all); }
    for (int f = 0; bad && say && f < g_nfall; f++) if (!used[f]) printf("       too many: battle %d %c %s \"%s\" (%s, %d battles, killer %s)\n", g_fall[f].n, g_fall[f].type, g_fall[f].name, g_fall[f].pname, g_fall[f].squad, g_fall[f].battles, g_fall[f].killer);
    return bad;
}
static int campaign(int no, HSum *S, int shown)
{
    static HA page, bt, home, prev; char camp[32]; int games = 0, won = 0, wrong = 0, prevwon = -1; snprintf(camp, sizeof camp, "camp %d", no & 7);
    h_restart(); h_del(camp); g_okCount = no % 6 != 5; h_me = no % 4 == 3 ? 6 : 2; h_pageNo = no % 3 ? no % 3 == 1 ? 2 : 0xFF : 0; h_flag = no % 5 == 2; page.n = 0; h_t = 0; h_ntr = 0; h_att = R(2); h_gift = 0; h_dense = R(2); h_scene(&page);
    int kinds = 2 + R(8); for (int i = 0; i < kinds; i++) h_buy(&page);
    h_open(camp, 0, 0, &page, 1 + 2 * R(4));
    for (int step = 0; step < 9 && !wrong; step++) {
        int n = games + 1;
        /* on the page: clicks, the last one can be right before START */
#define CLICK() h_click(R(3) ? R(250) : R(3000), R(2), &page)
        if (R(3) == 0) { for (int s = 0; s < page.n; s++) { HS *q = &page.s[s]; const HK *K = h_kd(q->unit); for (int p = K->k0 == VEH || K->k0 == GUN; p < q->np; p++) if (!q->u[p].breed[0]) h_fill(&page, q, K, p); } S->resupply++; CLICK(); }
        if (R(3) == 0 && page.n > 3) { int s = R(page.n); hP = page; h_build(1); for (int p = 0; p < hP.s[s].np; p++) if (hP.s[s].u[p].breed[0]) h_lose(&hP.s[s].u[p], EV_LOST); for (int p = 0; p < page.s[s].np; p++) if (page.s[s].u[p].breed[0]) h_freeid(page.s[s].u[p].id); memmove(&page.s[s], &page.s[s + 1], sizeof(HS) * (size_t)(page.n - s - 1)); page.n--; CLICK(); }
        while (page.n < 3 || (R(3) == 0 && page.n < 14)) { h_buy(&page); S->bought++; CLICK(); }
        for (int s = 0; s < page.n; s++) for (int p = 0; p < page.s[s].np; p++) if (page.s[s].u[p].marked) { page.s[s].u[p].battles++; page.s[s].u[p].marked = 0; }      /* convert_battles */
        if (R(2)) { hP = page; h_look(1100, 0); }
        /* the battle */
        int abort = R(12) == 0, all = R(15) == 0, cs = -1, cby = 0, cgone = 0; const char *ct = R(2) ? "dg_tank" : "dg_rhino"; static HU cv;
        h_loose = NULL; bt = page; h_load(&bt); hP = bt; h_build(1); h_tick += 20000; if (R(8) == 0) cs = R(bt.n);
        HTr *t = &h_tr[h_ntr]; h_truth(t, n); t->kind = h_att ? 'a' : 'd';
        memset(h_dead, 0, sizeof h_dead); memset(h_from, 0, sizeof h_from); h_kinf = h_kveh = 0;
        for (int s = 0; s < bt.n; s++) {
            HS *q = &hP.s[s]; int stay = !all && R(6) == 0, wipe = all || R(8) == 0, crewed = q->u[0].breed[0] && h_kindof(h_kd(q->unit), 0) == VEH && q->np > 1, old = 0, alive = 0; for (int p = 0; p < q->np && !g_okCount; p++) crewed &= !q->u[p].tag;
            if (s == cs && !h_mine()) cs = s + 1 < bt.n ? s + 1 : -1;      /* somebody of the army has to be there to take it */
            if (s == cs) {                                                 /* a vehicle taken from the enemy: in no squad on the map, knocked out there or not, possessed or not ; it comes home as a squad of its own, or is lost */
                memset(&cv, 0, sizeof cv); cv.id = h_newid(); cv.kind = VEH; cv.there = 1; cv.tag = g_okCount && R(6) == 0; strcpy(cv.breed, ct); h_loose = &cv; int turns = R(4) == 0;
                for (int k = R(3); k > 0; k--) { int c = R(5) ? h_kill(NULL, &cv) : (h_lose(&cv, EV_LOST), 0); if (c) cby = c; h_tick += (ULONGLONG)R(4000); }
                if (turns) { cv.tag = cv.noown = 1; cv.foe = 1 + 2 * R(2); h_build(1); h_tick += 30000; if (g_okCount && R(2)) cv.noown = 0; HU *k = h_mine(); if (k && R(2)) h_kill(k, &cv); h_build(1); h_clock(1100); }
                cgone = R(2); if (cgone && !turns && !cby && R(2)) h_lose(&cv, EV_LOST); if (cgone && !turns && cby) h_add(t, 'v', &cv, "-", cby);
                if (cgone) { h_freeid(cv.id); h_loose = NULL; h_build(1); S->captlost += cby && !turns; }
            }
            if (R(20) == 0) { static HU pod; memset(&pod, 0, sizeof pod); pod.id = h_newid(); pod.kind = VEH; pod.there = 1; strcpy(pod.breed, "sm_drop_pod"); h_lose(&pod, EV_LOST); h_freeid(pod.id); }      /* a drop pod is done: the game counts it, it is no loss */
            if (stay) continue;                                           /* not sent in */
            for (int p = 0; p < q->np; p++) if (h_fit(&q->u[p]) && !q->u[p].marked) { q->u[p].noown = q->u[p].tag && R(2); q->u[p].marked = 1; old |= q->u[p].tag; alive += p > 0; }
            h_build(1); if (R(3)) { h_tick += 3600; for (int p = 0; p < q->np; p++) if (h_fit(&q->u[p])) q->u[p].noown = 0; h_build(1); } if (old && R(2)) h_foedies();
            int pod = !strcmp(q->unit, "tac_pod"), bomb = !strcmp(q->unit, "cyclops");
            if ((pod || bomb) && h_fit(&q->u[0]) && R(5)) {               /* used up: the men of a drop pod are out, a Cyclops blows itself up. Now and then it is shot before that */
                h_tick += (ULONGLONG)R(5000); h_useup(&q->u[0], pod); h_dead[s][0] = 8; if (pod) Z.pods++; else Z.bombs++; if (R(2)) h_clock(R(3000)); if (bomb || R(2)) h_gone(s, 0);
            }
            if (!pod && crewed && h_fit(&q->u[0]) && (alive || R(2)) && !all && R(4) == 0 && (R(3) ? h_turns(s) : h_boarded(s))) continue;
            for (int p = 0; p < q->np; p++) {
                HU *u = &q->u[p]; if (!h_fit(u)) continue;
                int hull = u->kind == VEH || u->kind == GUN, r = R(100); h_tick += (ULONGLONG)R(4000);
                if (R(60) == 0) {                                          /* a call-in, now and then without a name */
                    static HU c; memset(&c, 0, sizeof c); c.id = h_newid(); c.kind = MAN; c.there = 1; strcpy(c.breed, PD); if (h_dense || R(4)) snprintf(c.who, sizeof c.who, "Drop %d", S->calls);
                    h_kill(NULL, &c); if (R(4) == 0) { h_tick += 3000; h_kill(NULL, &c); } h_add(t, 'h', &c, "-", h_foe); S->calls++; h_freeid(c.id);
                }
                if (!hull && R(12) == 0) { h_hit(s, p); h_dead[s][p] |= 4; if (R(5) == 0) h_hit(s, p); }                       /* goes down, gets up */
                int st = wipe ? (hull ? (r < 60 ? 1 : r < 78 ? 2 : 3) : r < 70 ? 1 : 2) : hull ? (r < 12 ? 1 : r < 25 ? 3 : r < 34 ? 2 : 0) : r < 18 ? 1 : r < 25 ? 2 : 0;
                if (bomb && st == 2) { h_useup(u, 0); h_dead[s][p] = 8; Z.bombs++; continue; }      /* nobody gets the kill: it was its own charge */
                if (hull && st < 3 && R(9) == 0) { if (bomb || R(2)) h_hit(s, p); else h_lose(u, EV_LOST); h_dead[s][p] |= 4; h_clock(R(9000)); }                       /* knocked out and repaired ; a Cyclops only if it was shot, else it is gone */
                if (st == 3 && R(3) == 0) h_lose(u, EV_LOST); else if (st == 1 || st == 3) { h_hit(s, p); if (hull && R(4) == 0) h_hit(s, p); }
                if (st == 3) h_dead[s][p] |= 3; else if (st) h_die(s, p, st, st == 1);
                if (!u->out && R(5) == 0) { static HU e; memset(&e, 0, sizeof e); e.t = -2; e.id = 0xFFF2; e.kind = MAN; e.there = 1; strcpy(e.breed, "mp/tg/warhammer/bp_rifle"); h_kill(u, &e); }
            }
        }
        if (abort) {                                                      /* the battle is left: its save is loaded again, or the one before the last battle */
            if (prevwon >= 0 && R(2)) { games--; won = prevwon; prevwon = -1; page = prev; h_att = !h_att; h_ntr--; S->older++; }
            h_open(camp, games, won, &page, 1 + 2 * R(4)); h_scene(&page); S->aborted++; wrong = h_compare(shown < 3); if (wrong) printf("       (after a battle that was left)\n"); continue;
        }
        /* the homecoming (exe+0x106B60): the dead leave their places, a captured vehicle gets a squad in the living list. The campaign is saved, and kills still count for a moment:
           whoever is shot now is in the army already */
        if (R(3) == 0) {
            static HA was; h_foedies(); was = hP; S->late++;                /* one kill at least in the battle itself: the army is known from it */
            for (int s = 0; s < hP.n; s++) for (int p = 0; p < hP.s[s].np; p++) { int d = h_dead[s][p]; if (d & 8 || (d & 3) == 1 || (d & 3) == 2) hP.s[s].u[p].out = 1; }
            if (cs >= 0 && !cgone) { HS *q = h_sq(&hP, h_kd(ct)->unit); q->np = 5; q->u[0] = cv; }
            for (int s = 0; s < hP.n; s++) for (int p = 0; p < hP.s[s].np; p++) hP.s[s].u[p].foe = 0;
            h_inb = 1 + R(2); h_loose = NULL; h_build(1);
            for (int k = 1 + R(3); k > 0; k--) {
                int what = R(10); HU *u = &hP.s[R(hP.n)].u[0]; u += what < 6 ? R(9) : 0; h_tick += (ULONGLONG)R(60);
                if (what < 7) { if (u->breed[0] && u->marked && !u->out && !u->dead) h_kill(R(4) ? NULL : h_mine(), u); }
                else if (what < 9) { h_foedies(); h_tick -= 1100; }
                else { static HU c; memset(&c, 0, sizeof c); c.id = h_newid(); c.kind = MAN; c.there = 1; strcpy(c.breed, PD); snprintf(c.who, sizeof c.who, "Drop %d", S->calls++); h_kill(NULL, &c); h_add(t, 'h', &c, "-", h_foe); h_freeid(c.id); }
            }
            hP = was;
        }
        h_loose = NULL; t->kinf = h_kinf; t->kveh = h_kveh;
        /* home */
        prev = page; prevwon = won; home = hP; int men1 = 0, veh1 = 0, wiped = 0;
        for (int s = 0; s < home.n; s++) for (int p = 0, left = 0; p <= home.s[s].np; p++) {
            if (p == home.s[s].np) { wiped += !left; continue; }
            HU *u = &home.s[s].u[p]; int d = h_dead[s][p], st = d & 3, hull = u->kind == VEH || u->kind == GUN; const HU *was = &page.s[s].u[p];
            if (!u->breed[0]) continue;
            u->there = 1; u->out = u->noown = u->dead = u->foe = u->in = u->told = u->sunk = u->used = 0;
            if (d & 8) { h_none(u); continue; }
            if (st == 1 || st == 2) { h_add(t, u->kind == VEH ? 'v' : u->kind == GUN ? 'e' : 'h', was, page.s[s].unit, h_from[s][p]); S->dead += st == 1; S->silent += st == 2; h_none(u); continue; }
            S->up += (d & 4) != 0; S->hulls += st == 3; left++; men1 += !hull; veh1 += u->kind == VEH;
        }
        S->wiped += wiped; h_drop(&home); S->all += !home.n;
        if (cs >= 0 && !cgone) { const HK *K = h_kd(ct); HS *q = h_sq(&home, K->unit); q->np = 5; q->u[0] = cv; q->u[0].noown = q->u[0].foe = q->u[0].told = 0; q->u[0].t = ++h_t; q->u[0].marked = R(2); veh1++; S->capt++; }      /* captured: only the vehicle */
        games++; won += R(2); h_att = !h_att; t->men1 = men1; t->veh1 = veh1; h_ntr++; S->battles++; S->cards += t->nd;
        h_scene(&home); if (R(8) == 0) { static HA g; g = home; h_buy(&g); if (g.n > home.n) { h_giftSq = g.s[home.n]; h_gift = 1 + R(2); S->gifts++; } }
        int how = 1 + 2 * R(4); HANDLE lock = INVALID_HANDLE_VALUE; h_nested = R(4) != 0; h_full = R(20) == 0;
        if (!h_full && R(15) == 0) { char f[MAX_PATH + 80]; store_path(camp, f, sizeof f); lock = CreateFileA(f, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); S->locked++; }      /* another program has the record's file open */
        if (!h_full && R(10) == 0) { h_first(camp, games, won, 0); if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock); lock = INVALID_HANDLE_VALUE; h_restart(); S->early++; }                                          /* the game ends before the army is there */
        h_open(camp, games, won, &home, how); h_nested = 1; if (h_gift) h_update();
        if (lock != INVALID_HANDLE_VALUE) { CloseHandle(lock); if (R(2)) { page = hP; S->other += g_idOther; h_restart(); h_open(camp, games, won, &page, 1); } else { h_tick += 3100; h_update(); } }
        page = hP; h_scene(&page); S->other += g_idOther; if (h_full) { h_full = 0; S->full++; h_tick += 3100; h_update(); }
        wrong = h_compare(shown < 3);
        if (!wrong && R(4) == 0) { h_restart(); h_open(camp, games, won, &page, 1); S->restarts++; wrong = h_compare(shown < 3); if (wrong) printf("       (after a restart)\n"); }
        if (wrong && shown < 3) {
            printf("       campaign %d, battle %d, %d squads:\n", no, n, bt.n);
            for (int s = 0; s < bt.n; s++) for (int p = 0; p < bt.s[s].np; p++) if (bt.s[s].u[p].breed[0]) printf("         %d.%d %-34s %-12s %04x -> %-12s %04x  %d battles %s%s%s\n", s, p, bt.s[s].u[p].breed, prev.s[s].u[p].who, prev.s[s].u[p].id, bt.s[s].u[p].who, bt.s[s].u[p].id, bt.s[s].u[p].battles, h_dead[s][p] & 8 ? "gone, no loss" : (h_dead[s][p] & 3) == 1 ? "shot" : (h_dead[s][p] & 3) == 2 ? "burned" : (h_dead[s][p] & 3) == 3 ? "hull back" : "", h_dead[s][p] & 4 ? " went down" : "", bt.s[s].u[p].tag ? " (old marks)" : home.n > s && hP.n > s && hP.s[s].u[p].tag ? " (marked)" : "");
            if (cs >= 0) printf("         captured %s %04x %s%s\n", ct, cv.id, cgone ? "lost" : "home", cv.tag ? " (tag)" : "");
        }
    }
    S->wrong += wrong != 0;
    return !wrong;
}

int main(int argc, char **argv)
{
    int runs = argc > 2 ? atoi(argv[2]) : 1500, shown = 0; HSum S; memset(&S, 0, sizeof S);
    if (argc < 2) { printf("uh_page_test.exe <empty folder> [campaigns [seed [first campaign: no cases, and the log is on]]]\n"); return 2; }
    if (argc > 3) h_seed = (unsigned)strtoul(argv[3], NULL, 10);
    int first = argc > 4 ? atoi(argv[4]) : 0;
    CreateDirectoryA(argv[1], NULL); h_init(argv[1]); setvbuf(stdout, NULL, _IONBF, 0);
    printf("page test (" UH_NAME " " UH_VERSION "): cases\n"); if (!first) for (int k = 0; k < 2; k++) { h_nul = k; cases(); held_cases(argv[1]); }
    if (!first) cfg_log = 0; else h_say = 1;
    for (int i = first; i < first + runs; i++) { unsigned at = h_seed; if (!campaign(i, &S, shown)) { if (shown++ < 40) printf("       campaign %d is wrong: seed %u\n", i, at); } }
    printf("  %d campaigns, %d battles: %d shot, %d burned, %d went down and live, %d hulls came back, %d squads lost as a whole, %d whole armies, %d captured (%d more lost), %d call-ins ; %d cards ; %d restarts, %d times RESUPPLY, %d squads bought, %d free ones, %d battles left (%d for an older save), %d times the drive was full, %d times the file was in use, %d times the game ended before the army was there, %d times somebody was shot after the homecoming\n",
           runs, S.battles, S.dead, S.silent, S.up, S.hulls, S.wiped, S.all, S.capt, S.captlost, S.calls, S.cards, S.restarts, S.resupply, S.bought, S.gifts, S.aborted, S.older, S.full, S.locked, S.early, S.late);
    printf("  %d vehicles turned on the player (%d not for the first time): %d lived to the end, %d hulls came home without a crew, %d taken back (%d of them lost) ; %d of a crew were outside, %d dead in their seats, %d men of other squads (%d as its only crew) ; %d boarded by the enemy (%d destroyed)\n", Y.turned, Y.again, Y.lived, Y.empty, Y.back, Y.backlost, Y.out, Y.seat, Y.rider, Y.alone, Y.boarded, Y.boardlost);
    printf("  vehicles lost or turned and gone, and nobody had the kill: %d burned or by own fire, %d sunk, %d not counted by the game, %d blown up by their crew ; %d drop pods and %d Cyclops used up\n", Z.own, Z.sunk, Z.mute, Z.left, Z.pods, Z.bombs);
    T(!S.other, "everybody came home under his id of the battle");
    T(S.wrong * 5000 <= S.battles, "the record of every battle against the truth (at most 1 in 5000: where nobody can tell)"); printf("       %d of %d campaigns with a wrong battle\n", S.wrong, runs);
    printf("page test %s (%d checks, %d wrong)\n", h_bads ? "FAILED" : "OK", h_tests, h_bads);
    return h_bads != 0;
}
