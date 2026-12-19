/* GEM Teleport - landing height and aim slots
 * Part of the unity build: #included by gem_teleport.c, not compiled on its own.
 * 0.2.20: split off teleport.c (which the offline test does not compile) so tp_test runs this code as it is.
 */

/* 0.2.20: the height a human lands at. ground: what SetPos gives at the landing point; clickGround: what it gives at the
   clicked point; click: the height of the clicked point itself. SetPos knows the terrain only: a click more than half a metre
   (20 units = 1 m) off the terrain was on top of something else (a bridge, a roof, a platform), then the click's height stays, as
   before 0.2.20. clamped: the point is not the clicked one (far_clamp), always the ground. */
#define TP_ON_GROUND 10.0f
static float tp_land_z(float ground, float clickGround, float click, int clamped)
{
    float d = clickGround > click ? clickGround - click : click - clickGround;
    return clamped || d <= TP_ON_GROUND ? ground : click;
}

/* aim slots: filled by tp_aim (teleport.c), turned into {on "teleport_aim_begin"} / {on "teleport_aim_end"} here */
#define TP_MAXAIM 32
#define TP_AIM_FRESH 400
static int g_aimLogged;
static void fire_named(void *entity, const char *name);      /* teleport.c; the offline test has its own */
static struct { void *volatile entity; volatile ULONGLONG seen; int active; volatile uint32_t id; } g_aim[TP_MAXAIM];
/* 0.2.20: the slot outlives the call that stamped it, so the unit may be gone (dead and removed, battle left) when the scan
   runs. Its id must still lead to the same entity in the engine's id -> entity map; no map found at load: as before. */
static int tp_alive(const uint8_t *e, uint32_t id)
{
    if (!g_entMap) return 1;
    TpMapNode *head = *g_entMap;
    if (!head || !head->isnil) return 0;
    TpMapNode *nd = head->parent, *best = head;
    for (int n = 0; nd && !nd->isnil && n < 64; n++) { if (nd->key >= id) { best = nd; nd = nd->left; } else nd = nd->right; }
    return !best->isnil && best->key == id && best->val == e;
}
static void tp_aim_scan(void)
{
    ULONGLONG now = GetTickCount64();
    for (int k = 0; k < TP_MAXAIM; k++) {
        uint8_t *e = (uint8_t *)g_aim[k].entity;
        if (!e) continue;
        int fresh = now - g_aim[k].seen <= TP_AIM_FRESH;
        if (fresh != g_aim[k].active && !tp_alive(e, g_aim[k].id)) {        /* 0.2.20: an event is due, but the unit is gone */
            g_aim[k].active = 0; g_aim[k].entity = NULL;
            if (g_aimLogged < 12) { logf_("aim: unit %p (id %u) is gone, no event", e, g_aim[k].id); g_aimLogged++; }
            continue;
        }
        if (fresh && !g_aim[k].active) {
            g_aim[k].active = 1;
            if (g_aimLogged < 12) { logf_("aim: teleport_aim_begin -> unit %p", e); g_aimLogged++; }
            fire_named(e, "teleport_aim_begin");
        } else if (!fresh && g_aim[k].active) {
            g_aim[k].active = 0; g_aim[k].entity = NULL;
            if (g_aimLogged < 12) { logf_("aim: teleport_aim_end -> unit %p", e); g_aimLogged++; }
            fire_named(e, "teleport_aim_end");
        } else if (!fresh && !g_aim[k].active) {
            /* 0.2.13: stamped by the window thread, but no scan ran while the stamp was fresh (simulation paused, a
               loading stall, no quant tick registered yet). No begin event went out, so there is no end to send; the
               slot is just given back. Before, nothing freed it: the unit kept its slot until it was aimed with again,
               and after TP_MAXAIM such slots tp_aim() found no spare one and the aim events (range rings) stopped for
               every other unit until the game was restarted. A stamp that lands while this runs is not lost for
               long: the window thread stamps every frame and takes a new slot on the next one. */
            g_aim[k].entity = NULL;
        }
    }
}
