/* GEM Teleport 0.3 - portals: the {portal_call} instruction (Dec 27-28 2026)
 * Part of the unity build: #included by gem_teleport.c after teleport.c, not compiled on its own.
 * The finders and the layout facts build in the TP_TEST exe too (tests/run_offline_check.*); the runtime does not.
 *
 * The idea (Gustavo, Dec 27 2026, "DoW1 webway gates"):
 *   - a gate is a mod entity (rooted fauna, human_carrier) with hidden seats. Units ENTER it with the engine's own
 *     board order (click the gate like a truck) - nothing to do here. GEM BoardFilter decides who may board.
 *   - every gate of a player is one network: {portal_call} on gate B (a button on the gate's own panel, a custom
 *     interface action, so it travels as a normal networked command and runs inside the simulation where the orders
 *     run) takes the passengers out of the player's OTHER gates and puts them at B. The script side then plays the
 *     10 s "emerging" countdown at B ("portal_arrive_outside": hide, lock, come up after 10 s).
 *   - nothing is stored between ticks except a running order: no pair table, nothing to rebuild after a load.
 *
 *   {action
 *       {button "portal_call"} {Key "actions/portal_call"}  ; on the gate's panel (no target: it runs on the gate)
 *       {instant                                             ; INSTANT: with {instructions} and no {target} the press never reaches execute (Dec 30 2026)
 *           {portal_call {gate_tag tyr_gate_ready} {max_units 10} {max_range 0} {pre_use_delay 0} {allies 0}}
 *       }
 *   }
 *
 *   gate_tag       script tag every READY gate of this network carries (set by the gate's script at the end of its
 *                  build clip, removed on death). The gate running the instruction must carry it too. A BARE WORD.
 *   max_units      most units moved by one press. Default 10.
 *   max_range      metres: only gates within this distance of the caller are drained (0 = the whole map). Default 0.
 *   pre_use_delay  seconds between the press and the move (the "travel"); the units stay seated where they are
 *                  meanwhile, so there is no limbo state. Default 0 = at once.
 *   allies         1 = gates of allied players are part of the network too. Default 0.  (NOT IMPLEMENTED: the ally
 *                  test needs the relation function; the parameter is parsed and logged only)
 *
 * Events (named, net: clients run them too):
 *   on each moved unit     "portal_arrive"          the tick he left his gate (he is already at the called gate)
 *                          "portal_arrive_outside"  one settle tick later: he stands at the called gate, unseen - the
 *                                                   script digs him up there (10 s)
 *   on the calling gate    "portal_call_begin" (pre_use_delay > 0), then "portal_call_done" / "portal_call_empty"
 *   on each drained gate   "portal_call_taken"
 *
 * ---- HOW THE MOVE IS DONE, and why it is multiplayer-safe (exe reading of Dec 28 2026, 1.069 editor / game / server) ----
 *   The engine keeps a vehicle's seats in an ePlacer object: vehicle+0x568 -> places object, whose std::vector of places
 *   (0x298 bytes each) is at +0x28 / +0x30; a place's occupant is at +0x280, the reserving unit at +0x290. The boarder
 *   (walker) object is at vehicle+0x570 (its owner at +0x58).
 *   LEAVING a seat is the engine's own instant exit, the very function the script {unlink} runs (the Ravener deep strike
 *   uses it): eBoarder "emit instant" = Exit(boarder, &out, placeIndex, NULL, &float3{0,0,0}) -> bool. It picks a door
 *   (the function that logs " ] NO DOOR"), starts the walker's exit and - when this peer is the network host - SENDS THE
 *   ENGINE'S OWN NET COMMAND for it, so every client takes the man out of the seat the same way. That is why the dll does
 *   not touch the seat memory itself: a seat written by hand on the host is a seat the clients never hear about.
 *   PUTTING him into the called gate's seat has no instant engine primitive: the only ways in are the walk-in transition
 *   (eBoarder::StartIn, driven by the board order) or writing ePlacer::Include by hand - which the clients would not see.
 *   So the man is NOT re-seated: after the exit he is moved with Entity::SetPos (positions are state the clients receive)
 *   onto the called gate and the script's 10 s dig starts there. The called gate's panel does not list him; the second
 *   click of the DoW1 model is folded into the call. (Re-seating stays a possible 0.4: StartIn with a reserved place and a
 *   door descriptor, all networked by the engine; see README.)
 *   The SetPos is done twice: right after the exit, and again one settle tick later (ini portal_settle_ms, default 100)
 *   from the sub-order's own engine timer, in case the walker's exit transition writes his position after the exit call.
 *   The settle tick also fires "portal_arrive_outside". Units are tracked by entity id across that tick (the id -> entity
 *   map), never by a stale pointer.
 *
 * ---- FINDERS (no RVAs in the ini any more; all three exes of Nov 17 2026 resolve) ----
 *   pick      the function holding the only 'lea' of the string " ] NO DOOR" (eBoarder::PickReservedPlace)
 *   Tag       the first three calls of pick: Tag ctor, Tag assign, Tag dtor (the exit's out buffer holds a Tag at +8)
 *   exit      the caller of pick whose prologue spills r8w to [rsp+0x18] (mov word ptr [rsp+18h], r8w): the place index
 *   emit      the last call inside exit (the walker's exit start, eGameEntityBoarderWalker: sends the net command)
 *   net host  inside emit: 'call X; test al,al; je; movzx eax, word ptr [reg+0DAAh]' -> X (logged only: it is false in
 *             single player, so it must not gate the move)
 *   The seat layout (0x568 / 0x28 / 0x298 / 0x280 / 0x570) is read by hand from the exe (GetPlace, PickReservedPlace,
 *   the {unlink} handler) and checked at run time: a places vector that is not a whole number of 0x298-byte places, or
 *   more than 64 of them, is not walked. ini keys portal_* override every offset.
 */

/* ------------------------------------------------------------------------------------ */
/* engine addresses and layout                                                          */
/* ------------------------------------------------------------------------------------ */
typedef void *(*PtTagFn)(void *tag);
typedef uint8_t (*PtExitFn)(void *boarder, void *out, uint16_t placeIdx, void *anim, const float *at);
typedef uint8_t (*PtIsNetHostFn)(void);
static uint8_t *g_ptPick, *g_ptEmit;
static PtTagFn g_ptTagCtor, g_ptTagDtor; static PtExitFn g_ptExit; static PtIsNetHostFn g_ptIsNetHost;
static uint32_t g_ptBoarderOff = 0x570, g_ptPlacesOff = 0x568, g_ptVecOff = 0x28, g_ptPlaceStride = 0x298, g_ptOccOff = 0x280, g_ptPlayerOff = 0xDA8;

/* E8 call sites inside .text whose target is 'target' (bounded) */
static int pt_callers(const uint8_t *target, uint8_t **sites, int max)
{
    int n = 0;
    for (uint8_t *q = g_text.p; q + 5 <= g_text.p + g_text.n && n < max; q++)
        if (q[0] == 0xE8 && q + 5 + *(int32_t *)(q + 1) == target) sites[n++] = q;
    return n;
}
static uint8_t *pt_func_end(const uint8_t *start)
{
    const FxRtf *f = rtf_find((uint32_t)(start - g_base));
    return f && g_base + f->b == start ? g_base + f->e : NULL;
}
/* the exe side: pick, Tag ctor/dtor, exit, emit, net host. Returns 1 when the move can run. */
static int find_portal_engine(void)
{
    g_ptPick = g_ptEmit = NULL; g_ptTagCtor = g_ptTagDtor = NULL; g_ptExit = NULL; g_ptIsNetHost = NULL;
    uint8_t *str = find_cstr(" ] NO DOOR");
    if (!str) { logf_("portal finder: string \" ] NO DOOR\" not in .rdata"); return 0; }
    uint8_t *ref = find_lea_to(str, 0);
    if (!ref || find_lea_to(str, 1)) { logf_("portal finder: \" ] NO DOOR\" has %s reference", ref ? "more than one" : "no"); return 0; }
    g_ptPick = g_base + func_of(ref);
    if (g_ptPick == g_base) { logf_("portal finder: no function holds the \" ] NO DOOR\" reference"); return 0; }
    /* Tag ctor / assign / dtor: the first three calls of pick */
    uint8_t *site = NULL, *p = g_ptPick, *c[3] = { 0 };
    for (int k = 0; k < 3; k++) { c[k] = next_call(p, 0x80, &site); if (!c[k]) { logf_("portal finder: pick exe+0x%llX has fewer than three calls", EXE_OFF(g_ptPick)); return 0; } p = site + 5; }
    if (c[0] == c[2] || c[0] == c[1]) { logf_("portal finder: pick's first calls are not ctor / assign / dtor"); return 0; }
    g_ptTagCtor = (PtTagFn)c[0]; g_ptTagDtor = (PtTagFn)c[2];
    /* exit: the caller of pick that spills r8w to [rsp+0x18] in its prologue */
    uint8_t *sites[16]; int n = pt_callers(g_ptPick, sites, 16), hits = 0;
    static const uint8_t spill[] = { 0x66, 0x44, 0x89, 0x44, 0x24, 0x18 };
    for (int k = 0; k < n; k++) {
        uint8_t *f = g_base + func_of(sites[k]);
        if (f == g_base || f == g_ptPick) continue;
        if (find_bytes(f, 0x20, spill, sizeof spill)) { if (!hits++) g_ptExit = (PtExitFn)f; else if ((uint8_t *)g_ptExit != f) hits = 99; }
    }
    if (hits != 1) { logf_("portal finder: %d exit candidates among %d callers of pick exe+0x%llX", hits, n, EXE_OFF(g_ptPick)); g_ptExit = NULL; return 0; }
    /* emit: the last call inside exit */
    uint8_t *end = pt_func_end((const uint8_t *)g_ptExit);
    if (!end) { logf_("portal finder: exit exe+0x%llX has no unwind entry", EXE_OFF(g_ptExit)); return 0; }
    for (uint8_t *q = (uint8_t *)g_ptExit; q + 5 <= end; q++) {
        if (q[0] != 0xE8) continue;
        uint8_t *t = q + 5 + *(int32_t *)(q + 1);
        if (in_text(t) && t != g_ptPick) g_ptEmit = t;
    }
    if (!g_ptEmit) { logf_("portal finder: no emit call inside exit exe+0x%llX", EXE_OFF(g_ptExit)); return 0; }
    /* net host predicate (optional): call X; test al,al; je short; [REX] movzx eax, word ptr [reg+0xDAA] */
    uint8_t *eend = pt_func_end(g_ptEmit);
    for (uint8_t *q = g_ptEmit; eend && q + 20 <= eend; q++) {
        if (!(q[0] == 0xE8 && q[5] == 0x84 && q[6] == 0xC0 && q[7] == 0x74)) continue;
        uint8_t *m = q + 9; if ((m[0] & 0xF0) == 0x40) m++;
        if (m[0] == 0x0F && m[1] == 0xB7 && (m[2] & 0xC0) == 0x80 && *(uint32_t *)(m + 3) == 0xDAA) { g_ptIsNetHost = (PtIsNetHostFn)(q + 5 + *(int32_t *)(q + 1)); break; }
    }
    logf_("portal: pick exe+0x%llX, exit exe+0x%llX, emit exe+0x%llX, Tag ctor exe+0x%llX dtor exe+0x%llX, net host %s",
          EXE_OFF(g_ptPick), EXE_OFF(g_ptExit), EXE_OFF(g_ptEmit), EXE_OFF(g_ptTagCtor), EXE_OFF(g_ptTagDtor),
          g_ptIsNetHost ? "found" : "not found (logging only)");
    return 1;
}

#ifndef FX_TEST
static float ini_def(const char *key, float def, float lo, float hi);   /* main.c */
/* ------------------------------------------------------------------------------------ */
/* settings (ini, all under [teleport], prefix portal_)                                 */
/* ------------------------------------------------------------------------------------ */
static int g_ptOn = 1, g_okPortal, g_ptLogged, g_ptSettleMs = 100;
static int g_ptDefMax = 10; static float g_ptDefRange = 0.0f, g_ptDefPre = 0.0f;

/* ------------------------------------------------------------------------------------ */
/* instruction object                                                                   */
/* ------------------------------------------------------------------------------------ */
typedef struct PtInstr {
    void **vt;
    uint8_t nocheck, pad[7];                 /* +8: written by the engine's parser ("nocheck") */
    char gateTag[48];
    int32_t maxUnits;
    float rangeM, preS;
    int32_t allies;
    uint32_t magic;
} PtInstr;
#define PT_MAGIC 0x4C545250u                 /* 'PRTL' */
#define PT_MAX_MOVED 64
static void *g_ptInstrVtStorage[5]; static void **const g_ptInstrVt = g_ptInstrVtStorage + 1;
static struct { const char *name; void *(*ctor)(void); } g_ptInstrEntry;
static void **g_ptInstrNode; static volatile int g_ptInstrInstalled;

/* ------------------------------------------------------------------------------------ */
/* engine data access                                                                   */
/* ------------------------------------------------------------------------------------ */
static int pt_is_gate(const uint8_t *e, const char *tag)
{
    return e && (e[ENT_FLAGS] & 2) && (e[ENT_FLAGS] & 8) && tp_has_tag(e, tag);     /* alive, vehicle-class, ready */
}
static uint8_t pt_player(const uint8_t *e) { return e[g_ptPlayerOff]; }

/* the places (seats) of a vehicle: begin / count. vehicle+0x568 -> places object -> vector at +0x28/+0x30 of 0x298-byte
   places. Sanity-checked like the tag vector (never walk garbage). */
static int pt_places(const uint8_t *vehicle, uint8_t **begin, int *count)
{
    *begin = NULL; *count = 0;
    uint8_t *obj = NULL;
    if (!rd_mem(vehicle + g_ptPlacesOff, &obj, sizeof obj) || !obj) return 0;
    uint8_t *b = NULL, *e = NULL;
    if (!rd_mem(obj + g_ptVecOff, &b, sizeof b) || !rd_mem(obj + g_ptVecOff + 8, &e, sizeof e)) return 0;
    if (!b || e < b) return 0;
    uintptr_t len = (uintptr_t)(e - b);
    if (len % g_ptPlaceStride || len > (uintptr_t)g_ptPlaceStride * 64) return 0;
    *begin = b; *count = (int)(len / g_ptPlaceStride);
    return 1;
}
static uint8_t *pt_place_occupant(const uint8_t *place)
{
    uint8_t *occ = NULL;
    if (!rd_mem(place + g_ptOccOff, &occ, sizeof occ)) return NULL;
    return occ;
}
/* the engine's instant exit (what {unlink} does): the man steps out of place 'idx' of 'gate' through a door, and the
   engine's own net command follows when this peer is the network host */
static int pt_exit(uint8_t *gate, int idx)
{
    uint8_t *boarder = NULL;
    if (!rd_mem(gate + g_ptBoarderOff, &boarder, sizeof boarder) || !boarder) return 0;
    struct { void *human; uint8_t tag[0x80]; } out __attribute__((aligned(16)));
    memset(&out, 0, sizeof out);
    g_ptTagCtor(out.tag);
    float at[3] = { 0.0f, 0.0f, 0.0f };
    uint8_t ok = g_ptExit(boarder, &out, (uint16_t)idx, NULL, at);
    g_ptTagDtor(out.tag);
    return ok != 0;
}

/* every entity of the engine's id -> entity map (std::map in-order walk, MSVC layout: head = sentinel, head->parent =
   root, head->left = leftmost). cb returns 1 to stop. Bounded: a corrupt tree ends the walk, never a crash loop. */
typedef int (*PtEntityCb)(uint8_t *entity, void *arg);
static int pt_each_entity(PtEntityCb cb, void *arg)
{
    if (!g_entMap) return 0;
    TpMapNode *head = *g_entMap;
    if (!head || !head->isnil) return 0;
    TpMapNode *n = head->left; int steps = 0;
    while (n && n != head && !n->isnil && steps++ < 65536) {
        if (n->val && cb(n->val, arg)) return 1;
        if (n->right && !n->right->isnil) { n = n->right; while (n->left && !n->left->isnil) n = n->left; }
        else { TpMapNode *p = n->parent; while (p && !p->isnil && n == p->right) { n = p; p = p->parent; } n = p; }
    }
    return 0;
}
static uint8_t *pt_entity_by_id(uint32_t id)
{
    if (!g_entMap) return NULL;
    TpMapNode *head = *g_entMap;
    if (!head || !head->isnil) return NULL;
    TpMapNode *nd = head->parent, *best = head;
    for (int n = 0; nd && !nd->isnil && n < 64; n++) { if (nd->key >= id) { best = nd; nd = nd->left; } else nd = nd->right; }
    return !best->isnil && best->key == id ? best->val : NULL;
}

/* ------------------------------------------------------------------------------------ */
/* the call: take the passengers out of the other gates of the network, put them here    */
/* ------------------------------------------------------------------------------------ */
typedef struct PtCall {
    uint8_t *gate;                           /* the calling gate (B) */
    const PtInstr *i;
    uint8_t player;
    float rangeUnits;
    int want;                                /* units still to move */
    int moved, drained, refused;
    uint32_t ids[PT_MAX_MOVED];
} PtCall;

static int pt_transfer(PtCall *c, uint8_t *from, int idx, uint8_t *human)
{
    uint32_t id = *(uint32_t *)(human + ENT_ID);
    if (!pt_exit(from, idx)) {
        c->refused++;
        if (g_ptLogged < 40) { g_ptLogged++; logf_("portal: unit %p (id %u) did not leave gate %p (exit refused: no door?)", human, id, from); }
        return 0;
    }
    float at[3]; memcpy(at, c->gate + ENT_POS, sizeof at);
    g_setPos(human, at, 0);
    fire_net(human, "portal_arrive");
    if (c->moved < PT_MAX_MOVED) c->ids[c->moved] = id;
    return 1;
}
static int pt_drain_cb(uint8_t *e, void *arg)
{
    PtCall *c = (PtCall *)arg;
    if (c->want <= 0) return 1;
    if (e == c->gate || !pt_is_gate(e, c->i->gateTag) || pt_player(e) != c->player) return 0;   /* allies: see header */
    if (c->rangeUnits > 0.0f && tp_dist2d(e, (const float *)(c->gate + ENT_POS)) > c->rangeUnits) return 0;
    uint8_t *b; int n;
    if (!pt_places(e, &b, &n)) return 0;
    int took = 0;
    for (int k = 0; k < n && c->want > 0; k++) {
        uint8_t *occ = pt_place_occupant(b + (size_t)k * g_ptPlaceStride);
        if (!occ || !(occ[ENT_FLAGS] & 2) || !(occ[ENT_FLAGS] & 4)) continue;     /* a living human */
        if (pt_transfer(c, e, k, occ)) { c->want--; c->moved++; took++; }
    }
    if (took) { c->drained++; fire_net(e, "portal_call_taken"); }
    return 0;
}
static void pt_call_run(PtCall *c, uint8_t *gate, const PtInstr *i)
{
    memset(c, 0, sizeof *c);
    c->gate = gate; c->i = i; c->player = pt_player(gate); c->rangeUnits = i->rangeM * *g_worldScale;
    c->want = i->maxUnits > PT_MAX_MOVED ? PT_MAX_MOVED : i->maxUnits;
    pt_each_entity(pt_drain_cb, c);
    if (g_ptLogged < 40) { g_ptLogged++; logf_("portal: gate %p (player %u) called: %d unit(s) from %d gate(s), %d refused%s", gate, c->player, c->moved, c->drained, c->refused,
                                              g_ptIsNetHost ? (g_ptIsNetHost() ? " (network host: the engine's exit commands went to the clients)" : "") : ""); }
    if (!c->moved) fire_net(gate, "portal_call_empty");
}
/* the settle tick: the men again at the gate (the walker's exit may have placed them at a door meanwhile), then the
   script's dig ("portal_arrive_outside") and the gate's "portal_call_done" */
static void pt_call_settle(PtCall *c)
{
    float at[3]; memcpy(at, c->gate + ENT_POS, sizeof at);
    int n = c->moved < PT_MAX_MOVED ? c->moved : PT_MAX_MOVED, there = 0;
    for (int k = 0; k < n; k++) {
        uint8_t *e = pt_entity_by_id(c->ids[k]);
        if (!e || !(e[ENT_FLAGS] & 2) || !(e[ENT_FLAGS] & 4)) continue;
        g_setPos(e, at, 0);
        fire_net(e, "portal_arrive_outside");
        there++;
    }
    if (g_verbose && g_ptLogged < 40) { g_ptLogged++; logf_("portal: gate %p settled: %d of %d unit(s) placed", c->gate, there, c->moved); }
    fire_net(c->gate, "portal_call_done");
}

/* ------------------------------------------------------------------------------------ */
/* the sub-order: pre_use_delay (engine ms countdown), the move, one settle tick          */
/* ------------------------------------------------------------------------------------ */
typedef struct PtOrder {
    uint8_t base[ORD_SIZE];                  /* eSingleOrder: vptr, actor, link, flags, result, wait, retry, sub */
    uint8_t *gate; uint32_t gateId;
    const PtInstr *i;
    int32_t preMs, state;
    PtCall call;
    uint32_t magic;
} PtOrder;
static void *g_ptOrderVtStorage[21]; static void **const g_ptOrderVt = g_ptOrderVtStorage + 1;
static int pt_order_update(PtOrder *o, int phase)            /* slot 19: 0 running, 1 done, 2 failed */
{
    if (phase == 2) return 0;
    if (!tp_alive(o->gate, o->gateId) || !(o->gate[ENT_FLAGS] & 2)) return 2;
    if (phase == 0 && o->state == 0) { o->state = 1; if (o->preMs > 0) { tp_order_wait((TpOrder *)o, o->preMs); return 0; } }
    if (o->state == 1) {
        if (!pt_is_gate(o->gate, o->i->gateTag)) { if (g_verbose) logf_("portal: gate %p lost its ready tag before the call ran", o->gate); return 2; }
        pt_call_run(&o->call, o->gate, o->i);
        if (!o->call.moved) return 1;
        o->state = 2;
        if (g_ptSettleMs > 0) { tp_order_wait((TpOrder *)o, g_ptSettleMs); return 0; }
    }
    pt_call_settle(&o->call);
    return 1;
}
static void *pt_order_dtor(PtOrder *o, unsigned flags)
{
    g_singleOrderDtor(o, 0);
    if (flags & 1) g_engineDelete(o, sizeof *o);
    return o;
}

/* ------------------------------------------------------------------------------------ */
/* instruction vtable                                                                   */
/* ------------------------------------------------------------------------------------ */
static void *pt_instr_dtor(PtInstr *i, unsigned flags) { if (flags & 1) g_engineDelete(i, sizeof *i); return i; }
static uint8_t pt_instr_ready(PtInstr *i) { (void)i; return 1; }
static void pt_instr_parse(PtInstr *i, void *reader)
{
    int n = 0;
    while (g_rdPeek(reader, 4, 0) && n++ < 16) {
        g_rdEnter(reader);
        const MsString *w = (const MsString *)g_rdWord(reader, 1);
        const char *s = w ? ms_cstr(w) : "";
        if (!_stricmp(s, "gate_tag")) {
            /* a bare word only: {gate_tag tyr_tunnel_ready}. ReadWord(reader, 1) is the engine's identifier reader; on a quoted value it
               throws "Identifier expected!" and the game stops at load (seen Dec 27 2026 with {gate_tag "tyr_tunnel_ready"}). The finders
               have no quoted-string reader, so a quoted value is reported and left to the engine, which names the file in its exception. */
            if (g_rdPeek(reader, 3, 0)) logf_("{portal_call}: gate_tag must be a bare word, no quotes: {gate_tag tyr_tunnel_ready}. The engine will stop at this file");
            if (g_rdPeek(reader, 1, 0)) {
                const MsString *v = (const MsString *)g_rdWord(reader, 1);
                if (v) { strncpy(i->gateTag, ms_cstr(v), sizeof i->gateTag - 1); i->gateTag[sizeof i->gateTag - 1] = 0; }
            } else logf_("{portal_call}: gate_tag needs a name (a bare word)");
        } else {
            float *dst = NULL; int *idst = NULL;
            if (!_stricmp(s, "max_units")) idst = &i->maxUnits;
            else if (!_stricmp(s, "max_range")) dst = &i->rangeM;
            else if (!_stricmp(s, "pre_use_delay")) dst = &i->preS;
            else if (!_stricmp(s, "allies")) idst = &i->allies;
            else logf_("{portal_call}: unknown parameter \"%s\" (gate_tag, max_units, max_range, pre_use_delay, allies)", s);
            if (g_rdPeek(reader, 9, 0)) { float v = g_rdFloat(reader); if (dst) *dst = v; if (idst) *idst = (int)(v + 0.5f); }
            else if (dst || idst) logf_("{portal_call}: \"%s\" needs a number", s);
        }
        g_rdLeave(reader);
    }
    if (!i->gateTag[0]) logf_("{portal_call}: no gate_tag - the instruction will refuse to run");
    if (i->maxUnits < 1 || i->maxUnits > PT_MAX_MOVED) i->maxUnits = g_ptDefMax;
    if (!(i->rangeM >= 0.0f) || i->rangeM > 100000.0f) i->rangeM = g_ptDefRange;
    if (!(i->preS >= 0.0f) || i->preS > 600.0f) i->preS = g_ptDefPre;
    if (i->allies) logf_("{portal_call}: allies 1 is not implemented (own gates only)");
    logf_("{portal_call} parsed: gate_tag \"%s\", max_units %d, max_range %g m (0 = map), pre_use_delay %g s", i->gateTag, i->maxUnits, i->rangeM, i->preS);
}
/* slot 3: execute(this, action, order, entity, target, flagF0) -> bool. entity = the gate the button was pressed on. */
static uint8_t pt_instr_execute(PtInstr *i, uint8_t *action, uint8_t *order, uint8_t *entity, uint8_t *target, uint8_t *f0)
{
    (void)action; (void)target; (void)f0;
    if (g_ptLogged < 40) { g_ptLogged++; logf_("{portal_call}: pressed on entity %p (flags 0x%02X%s, order %p)", entity, entity ? entity[ENT_FLAGS] : 0,
                                              entity && i->gateTag[0] && tp_has_tag(entity, i->gateTag) ? ", ready tag present" : ", ready tag ABSENT", order); }
    if (!g_okPortal) { logf_("{portal_call}: portals are OFF (see the 'portals' line at start-up) - action failed"); return 0; }
    if (!i->gateTag[0] || !entity || !pt_is_gate(entity, i->gateTag)) {
        logf_("{portal_call}: entity %p is not a ready gate (needs alive + vehicle-class flags, got 0x%02X, and the tag \"%s\") - action failed", entity, entity ? entity[ENT_FLAGS] : 0, i->gateTag);
        return 0;
    }
    if (!order) {                            /* no order to hang the sub-order on: move and settle in this tick */
        PtCall c; pt_call_run(&c, entity, i);
        if (c.moved) pt_call_settle(&c);
        return 1;
    }
    PtOrder *o = (PtOrder *)g_engineNew(sizeof *o);
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    *(void ***)o->base = g_ptOrderVt;
    o->gate = entity; o->gateId = *(uint32_t *)(entity + ENT_ID); o->i = i;
    o->preMs = (int32_t)(i->preS * 1000.0f + 0.5f); o->magic = PT_MAGIC;
    g_setSubOrder(order, o);
    if (o->preMs > 0) fire_net(entity, "portal_call_begin");
    return 1;
}
static void *pt_instr_ctor(void)
{
    PtInstr *i = (PtInstr *)g_engineNew(sizeof *i);
    if (!i) return NULL;
    memset(i, 0, sizeof *i);
    i->vt = g_ptInstrVt; i->maxUnits = g_ptDefMax; i->rangeM = g_ptDefRange; i->preS = g_ptDefPre; i->magic = PT_MAGIC;
    return i;
}

/* ------------------------------------------------------------------------------------ */
/* start-up: ini, the finders, vtables, registry node                                   */
/* ------------------------------------------------------------------------------------ */
static uint32_t pt_ini_off(const char *key, uint32_t def, uint32_t lo, uint32_t hi)
{
    char h[32]; ini_str(key, "", h, sizeof h);
    if (!h[0]) return def;
    unsigned long v = strtoul(h, NULL, 0);
    if (v >= lo && v <= hi) return (uint32_t)v;
    logf_("ini: %s=%s is not between 0x%X and 0x%X: 0x%X used", key, h, lo, hi, def);
    return def;
}
static void find_portal(void)
{
    g_okPortal = 0;
    g_ptOn = ini_int("portal", 1);
    if (!g_ptOn) { logf_("portals ({portal_call})       off (ini portal=0)"); return; }
    g_ptBoarderOff  = pt_ini_off("portal_boarder", 0x570, 0x100, 0x4000);
    g_ptPlacesOff   = pt_ini_off("portal_places", 0x568, 0x100, 0x4000);
    g_ptVecOff      = pt_ini_off("portal_places_vector", 0x28, 0, 0x1000);
    g_ptPlaceStride = pt_ini_off("portal_place_stride", 0x298, 0x40, 0x1000);
    g_ptOccOff      = pt_ini_off("portal_place_occupant", 0x280, 0, 0x1000);
    g_ptPlayerOff   = pt_ini_off("portal_player", 0xDA8, 0x100, 0x4000);
    g_ptSettleMs    = ini_int("portal_settle_ms", 100); if (g_ptSettleMs < 0 || g_ptSettleMs > 5000) g_ptSettleMs = 100;
    g_ptDefMax      = ini_int("portal_default_max_units", 10); if (g_ptDefMax < 1 || g_ptDefMax > PT_MAX_MOVED) g_ptDefMax = 10;
    g_ptDefRange    = ini_def("portal_default_max_range", 0.0f, 0.0f, 100000.0f);
    g_ptDefPre      = ini_def("portal_default_pre_use_delay", 0.0f, 0.0f, 600.0f);
    logf_("portals: exe timestamp %08X; boarder +0x%X, places +0x%X vector +0x%X, place stride 0x%X, occupant +0x%X, player byte +0x%X, settle %d ms",
          g_timestamp, g_ptBoarderOff, g_ptPlacesOff, g_ptVecOff, g_ptPlaceStride, g_ptOccOff, g_ptPlayerOff, g_ptSettleMs);
    if (!g_entMap) find_entity_map();                          /* main.c runs it only for the aim events (ini aim_events): the gate walk needs it too */
    int engine = find_portal_engine();
    const char *miss = NULL;
    if (!g_entMap) miss = "the id -> entity map (find_entity_map failed)";
    else if (!engine) miss = "the engine's seat exit (see the 'portal finder' line above)";
    if (miss) { logf_("portals ({portal_call})       OFF - missing: %s. The instruction still parses; the button does nothing", miss); return; }
    g_okPortal = 1;
    logf_("portals ({portal_call})       ON (the engine's own {unlink} exit, networked by the engine; the men stand at the called gate - no re-seat)");
}
static void pt_install_vtables(void)
{
    g_ptInstrVt[0] = (void *)pt_instr_dtor; g_ptInstrVt[1] = (void *)pt_instr_parse; g_ptInstrVt[2] = (void *)pt_instr_ready; g_ptInstrVt[3] = (void *)pt_instr_execute;
    g_ptInstrVt[-1] = g_instrVt[-1];                         /* same RTTI locator as {teleport} */
    memcpy(g_ptOrderVt, g_vtSingleOrder, 20 * sizeof(void *));
    g_ptOrderVt[-1] = g_vtSingleOrder[-1];
    g_ptOrderVt[0] = (void *)pt_order_dtor; g_ptOrderVt[19] = (void *)pt_order_update;     /* Tick and Finish stay the engine's */
    g_ptInstrEntry.name = "portal_call"; g_ptInstrEntry.ctor = pt_instr_ctor;
}
/* registry: a second node, same rules as {teleport}'s (teleport.c install_instruction / check_instruction) */
static void pt_install_instruction(void)
{
    if (!g_ptOn) { g_ptInstrInstalled = 1; return; }
    void **node = (void **)g_engineNew(0x10);
    if (!node) { logf_("{portal_call}: engine allocation failed"); g_ptInstrInstalled = 1; return; }
    node[1] = &g_ptInstrEntry;
    if (!instr_insert(node)) { logf_("{portal_call}: registry is empty - not registered"); g_ptInstrInstalled = 1; return; }
    g_ptInstrNode = node;
    logf_("{portal_call} instruction      ON (registered)");
    g_ptInstrInstalled = 1;
}
static int pt_check_instruction(void)
{
    if (!g_ptInstrNode) return 1;                            /* nothing to keep alive (off or failed): never block the watch */
    int st = instr_listed(g_ptInstrNode);
    if (st < 0) return 0;
    if (st == 1) return 1;
    if (!instr_insert(g_ptInstrNode)) return 0;
    logf_("{portal_call}: lost to a concurrent engine registration - registered again");
    return 1;
}
#endif /* FX_TEST */
