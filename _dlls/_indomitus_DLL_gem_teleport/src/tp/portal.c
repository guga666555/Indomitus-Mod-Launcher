/* GEM Teleport 0.3 - portals: the {portal_call} instruction (SKETCH, Dec 27 2026)
 * Part of the unity build: #included by gem_teleport.c after teleport.c, not compiled on its own.
 *
 * The idea (Gustavo, Dec 27 2026, "DoW1 webway gates"):
 *   - a gate is a mod entity (rooted fauna, human_carrier) with hidden seats. Units ENTER it with the engine's own
 *     board order (click the gate like a truck) - nothing to do here. GEM BoardFilter decides who may board.
 *   - every gate of a player is one network: {portal_call} on gate B (a button on the gate's own panel, a custom
 *     interface action, so it travels as a normal networked command and runs inside the simulation on every peer)
 *     moves the passengers of the player's OTHER gates into B's free seats. B's native vehicle panel then lists them
 *     and the player unboards them there with the normal click. The 10 s "emerging" countdown after that click is
 *     script side ({on board out} of the gate's passengers: hide, lock, emerge after 10 s).
 *   - nothing is stored between ticks except a running order: no pair table, nothing to rebuild after a load.
 *
 *   {action
 *       {button "portal_call"} {Key "actions/portal_call"}  ; on the gate's panel (no target: it runs on the gate)
 *       {instructions
 *           {portal_call {gate_tag "tyr_gate_ready"} {max_units 10} {max_range 0} {pre_use_delay 0} {allies 0}}
 *       }
 *   }
 *
 *   gate_tag       script tag every READY gate of this network carries (set by the gate's script at the end of its
 *                  build clip, removed on death). The gate running the instruction must carry it too.
 *   max_units      most units moved by one press (<= free seats of this gate). Default 10.
 *   max_range      metres: only gates within this distance of the caller are drained (0 = the whole map). Default 0.
 *   pre_use_delay  seconds between the press and the arrival (the "travel"); the units stay seated where they are
 *                  meanwhile, so there is no limbo state. Default 0 = at once.
 *   allies         1 = gates of allied players are part of the network too. Default 0.  (NOT IMPLEMENTED in the
 *                  sketch: the ally test needs the relation function; the parameter is parsed and logged only)
 *
 * Events (named, net: clients run them too): on each moved unit "portal_arrive" (after it sits in the new gate), on the
 * calling gate "portal_call_done" / "portal_call_empty", on each drained gate "portal_call_taken".
 *
 * ---- WHAT THE SKETCH DOES NOT KNOW YET (the exe reading list; see README "Portals") -------------------------------
 *   P1  the vehicle's place (seat) list: placer pointer at vehicle+0x570 (1.067, GEM BoardFilter), places are 0x298
 *       bytes apart with the occupant entity at +0x280 - but WHERE the places vector (begin/end) lives inside the placer
 *       is not read yet. ini portal_places=<offset in the placer of the begin pointer> (0 = unknown -> portals OFF).
 *   P2  the boarder's instant exit, what the script {unlink} does to a seated human (editor 1.069: handler 0x5C9E40 ->
 *       exit 0x60DF90, found for the Ravener deep strike). Signature assumed (human) -> int. ini portal_exit_rva_<exe
 *       timestamp>=0x... until a finder exists.
 *   P3  seating a human into a given place without the walk (what the board order does on arrival, right after GEM
 *       BoardFilter's wrapper A says yes; eOrderBoard.cpp). Signature assumed (vehicle, place, human) -> int.
 *       ini portal_seat_rva_<exe timestamp>=0x... until a finder exists. Fallback idea if it is nasty: exit at A,
 *       SetPos next to B, give the engine's own board order (the unit steps in visibly).
 *   P4  the player byte: entity+0xDA8 in 1.067 (BoardFilter's layout reader lifts it from CanCrew's code); ini
 *       portal_player=0x... to confirm for 1.069.
 *   The rest is known code: instruction registry, reader, SetPos, world scale, events, tags, the id -> entity map, the
 *   eSingleOrder clone for the delay.
 */

#ifndef FX_TEST
static float ini_def(const char *key, float def, float lo, float hi);   /* main.c */
/* ------------------------------------------------------------------------------------ */
/* settings (ini, all under [teleport], prefix portal_)                                 */
/* ------------------------------------------------------------------------------------ */
static int g_ptOn = 1, g_okPortal, g_ptLogged;
static uint32_t g_ptPlacerOff = 0x570, g_ptPlacesOff = 0, g_ptPlaceStride = 0x298, g_ptOccOff = 0x280, g_ptPlayerOff = 0xDA8;
static int g_ptDefMax = 10; static float g_ptDefRange = 0.0f, g_ptDefPre = 0.0f;
typedef int (*PtExitFn)(void *human);                                   /* P2 - assumed */
typedef int (*PtSeatFn)(void *vehicle, void *place, void *human);       /* P3 - assumed */
static PtExitFn g_ptExit; static PtSeatFn g_ptSeat;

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

/* the places of a vehicle: begin / count. P1: the vector offset inside the placer is an ini value until it is read
   from the exe; 0 = unknown. Sanity-checked like the tag vector (never walk garbage). */
static int pt_places(const uint8_t *vehicle, uint8_t **begin, int *count)
{
    *begin = NULL; *count = 0;
    if (!g_ptPlacesOff) return 0;
    uint8_t *placer = NULL;
    if (!rd_mem(vehicle + g_ptPlacerOff, &placer, sizeof placer) || !placer) return 0;
    uint8_t *b = NULL, *e = NULL;
    if (!rd_mem(placer + g_ptPlacesOff, &b, sizeof b) || !rd_mem(placer + g_ptPlacesOff + 8, &e, sizeof e)) return 0;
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
static int pt_free_seats(const uint8_t *vehicle)
{
    uint8_t *b; int n, free_ = 0;
    if (!pt_places(vehicle, &b, &n)) return 0;
    for (int k = 0; k < n; k++) if (!pt_place_occupant(b + (size_t)k * g_ptPlaceStride)) free_++;
    return free_;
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

/* ------------------------------------------------------------------------------------ */
/* the call: drain the other gates of the network into the caller                       */
/* ------------------------------------------------------------------------------------ */
typedef struct PtCall {
    uint8_t *gate;                           /* the calling gate (B) */
    const PtInstr *i;
    uint8_t player;
    float rangeUnits;
    int want;                                /* seats still to fill */
    int moved, drained;
} PtCall;

/* move one seated human from gate A to a free place of gate B: exit (P2) - the engine puts him at A's door - SetPos
   next to B - seat (P3). Done inside one simulation tick on every peer: nobody sees him outside. */
static int pt_transfer(PtCall *c, uint8_t *from, uint8_t *human)
{
    uint8_t *b; int n;
    if (!pt_places(c->gate, &b, &n)) return 0;
    uint8_t *place = NULL;
    for (int k = 0; k < n; k++) { uint8_t *p = b + (size_t)k * g_ptPlaceStride; if (!pt_place_occupant(p)) { place = p; break; } }
    if (!place) return 0;
    if (!g_ptExit(human)) { if (g_ptLogged < 40) { g_ptLogged++; logf_("portal: unit %p did not leave gate %p (exit refused: no free door?)", human, from); } return 0; }
    float at[3]; memcpy(at, c->gate + ENT_POS, sizeof at);
    g_setPos(human, at, 0);
    if (!g_ptSeat(c->gate, place, human)) {
        if (g_ptLogged < 40) { g_ptLogged++; logf_("portal: unit %p left gate %p but gate %p refused the seat - he stands at the gate", human, from, c->gate); }
        fire_net(human, "portal_arrive_outside");
        return 1;                            /* he moved, just not into the seat */
    }
    fire_net(human, "portal_arrive");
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
        if (pt_transfer(c, e, occ)) { c->want--; c->moved++; took++; }
    }
    if (took) { c->drained++; fire_net(e, "portal_call_taken"); }
    return 0;
}
static void pt_call_run(uint8_t *gate, const PtInstr *i)
{
    PtCall c; memset(&c, 0, sizeof c);
    c.gate = gate; c.i = i; c.player = pt_player(gate); c.rangeUnits = i->rangeM * *g_worldScale;
    c.want = pt_free_seats(gate); if (c.want > i->maxUnits) c.want = i->maxUnits;
    if (c.want > 0) pt_each_entity(pt_drain_cb, &c);
    if (g_verbose && g_ptLogged < 40) { g_ptLogged++; logf_("portal: gate %p (player %u) called: %d unit(s) from %d gate(s), %d seat(s) left to fill", gate, c.player, c.moved, c.drained, c.want); }
    fire_net(gate, c.moved ? "portal_call_done" : "portal_call_empty");
}

/* ------------------------------------------------------------------------------------ */
/* the sub-order (pre_use_delay > 0): wait on the engine's own ms countdown, then call   */
/* ------------------------------------------------------------------------------------ */
typedef struct PtOrder {
    uint8_t base[ORD_SIZE];                  /* eSingleOrder: vptr, actor, link, flags, result, wait, retry, sub */
    uint8_t *gate; uint32_t gateId;
    const PtInstr *i;
    int32_t preMs, state;
    uint32_t magic;
} PtOrder;
static void *g_ptOrderVtStorage[21]; static void **const g_ptOrderVt = g_ptOrderVtStorage + 1;
static int pt_order_update(PtOrder *o, int phase)            /* slot 19: 0 running, 1 done, 2 failed */
{
    if (phase == 2) return 0;
    if (!tp_alive(o->gate, o->gateId) || !(o->gate[ENT_FLAGS] & 2)) return 2;
    if (phase == 0 && o->state == 0) { o->state = 1; if (o->preMs > 0) { tp_order_wait((TpOrder *)o, o->preMs); return 0; } }
    if (!pt_is_gate(o->gate, o->i->gateTag)) { if (g_verbose) logf_("portal: gate %p lost its ready tag before the call ran", o->gate); return 2; }
    pt_call_run(o->gate, o->i);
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
    if (i->maxUnits < 1 || i->maxUnits > 64) i->maxUnits = g_ptDefMax;
    if (!(i->rangeM >= 0.0f) || i->rangeM > 100000.0f) i->rangeM = g_ptDefRange;
    if (!(i->preS >= 0.0f) || i->preS > 600.0f) i->preS = g_ptDefPre;
    if (i->allies) logf_("{portal_call}: allies 1 is not implemented in this sketch (own gates only)");
    logf_("{portal_call} parsed: gate_tag \"%s\", max_units %d, max_range %g m (0 = map), pre_use_delay %g s", i->gateTag, i->maxUnits, i->rangeM, i->preS);
}
/* slot 3: execute(this, action, order, entity, target, flagF0) -> bool. entity = the gate the button was pressed on. */
static uint8_t pt_instr_execute(PtInstr *i, uint8_t *action, uint8_t *order, uint8_t *entity, uint8_t *target, uint8_t *f0)
{
    (void)action; (void)target; (void)f0;
    if (!g_okPortal) { logf_("{portal_call}: portals are OFF (see the 'portals' line at start-up) - action failed"); return 0; }
    if (!order || !i->gateTag[0] || !pt_is_gate(entity, i->gateTag)) {
        if (g_verbose) logf_("{portal_call}: entity %p is not a ready gate (alive, vehicle-class, tag \"%s\") - action failed", entity, i->gateTag);
        return 0;
    }
    if (i->preS <= 0.0f) { pt_call_run(entity, i); return 1; }
    PtOrder *o = (PtOrder *)g_engineNew(sizeof *o);
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    *(void ***)o->base = g_ptOrderVt;
    o->gate = entity; o->gateId = *(uint32_t *)(entity + ENT_ID); o->i = i;
    o->preMs = (int32_t)(i->preS * 1000.0f + 0.5f); o->magic = PT_MAGIC;
    g_setSubOrder(order, o);
    fire_net(entity, "portal_call_begin");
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
/* start-up: ini, the four unknowns, vtables, registry node                             */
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
static void *pt_ini_rva(const char *what)                     /* portal_<what>_rva_<exe timestamp> = 0x... (RVA in the exe) */
{
    char key[64], h[32]; snprintf(key, sizeof key, "portal_%s_rva_%08X", what, g_timestamp);
    ini_str(key, "", h, sizeof h);
    if (!h[0]) return NULL;
    unsigned long v = strtoul(h, NULL, 0);
    uint8_t *p = g_base + v;
    if (!v || !in_text(p)) { logf_("ini: %s=%s is not inside the exe's code - ignored", key, h); return NULL; }
    return p;
}
static void find_portal(void)
{
    g_okPortal = 0;
    g_ptOn = ini_int("portal", 1);
    if (!g_ptOn) { logf_("portals ({portal_call})       off (ini portal=0)"); return; }
    g_ptPlacerOff   = pt_ini_off("portal_placer", 0x570, 0x100, 0x4000);
    g_ptPlacesOff   = pt_ini_off("portal_places", 0, 0, 0x1000);
    g_ptPlaceStride = pt_ini_off("portal_place_stride", 0x298, 0x40, 0x1000);
    g_ptOccOff      = pt_ini_off("portal_place_occupant", 0x280, 0, 0x1000);
    g_ptPlayerOff   = pt_ini_off("portal_player", 0xDA8, 0x100, 0x4000);
    g_ptDefMax      = ini_int("portal_default_max_units", 10); if (g_ptDefMax < 1 || g_ptDefMax > 64) g_ptDefMax = 10;
    g_ptDefRange    = ini_def("portal_default_max_range", 0.0f, 0.0f, 100000.0f);
    g_ptDefPre      = ini_def("portal_default_pre_use_delay", 0.0f, 0.0f, 600.0f);
    g_ptExit = (PtExitFn)pt_ini_rva("exit");                  /* P2 */
    g_ptSeat = (PtSeatFn)pt_ini_rva("seat");                  /* P3 */
    logf_("portals: exe timestamp %08X; placer +0x%X, places vector +0x%X (0 = unknown), place stride 0x%X, occupant +0x%X, player byte +0x%X",
          g_timestamp, g_ptPlacerOff, g_ptPlacesOff, g_ptPlaceStride, g_ptOccOff, g_ptPlayerOff);
    if (!g_entMap) find_entity_map();                          /* main.c runs it only for the aim events (ini aim_events): the gate walk needs it too */
    const char *miss = NULL;
    if (!g_entMap) miss = "the id -> entity map (find_entity_map failed)";
    else if (!g_ptPlacesOff) miss = "P1 the places vector offset (ini portal_places)";
    else if (!g_ptExit) miss = "P2 the boarder exit (ini portal_exit_rva_<timestamp>)";
    else if (!g_ptSeat) miss = "P3 the seat function (ini portal_seat_rva_<timestamp>)";
    if (miss) { logf_("portals ({portal_call})       OFF - missing: %s. The instruction still parses; the button does nothing", miss); return; }
    g_okPortal = 1;
    logf_("portals ({portal_call})       ON (exit exe+0x%llX, seat exe+0x%llX) - SKETCH: signatures of both are assumed, first run in the editor only",
          EXE_OFF(g_ptExit), EXE_OFF(g_ptSeat));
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
