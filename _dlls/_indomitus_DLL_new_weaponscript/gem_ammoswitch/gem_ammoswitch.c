/*
 * GEM AmmoSwitch 1.0  -  Call to Arms: Gates of Hell (GEM engine)  -  module of gem_weaponscript.dll (Indomitus Launcher payload)
 * "Switch ammo" (Space) for single-round launchers in direct control.
 *
 * The problem (vanilla 1.069 too, Alex tested Dec 17 2026): in direct control the Space key does nothing on a rocket
 * launcher or rifle grenade launcher with a round loaded; outside direct control the same command works.
 *
 * Engine path (static read of game 1.069; the editor and server exes have the same code, found the same way):
 *   key control_manual/next_ammo -> Interface::eControl command type 0xD, mode byte cmd+0x42 = 2 (3 = ammo by name).
 *   Its handler (table of {handler, type} pairs in .data; game exe+0xB9ADA0) walks the command's units and calls
 *   NextAmmo(loader) (exe+0x821230) for mode 2 -> SetAmmo(loader, ammo, force=0) (exe+0x821270).
 *   SetAmmo first unloads the loaded round (exe+0x821AF0). With a round in the weapon that unload asks the soldier's
 *   FSM for the "unload" request (exe+0x7945A0, weapon def tag) unless loader flag 0x40 ("FSM request granted")
 *   is already set; when the FSM refuses, nothing happens. In direct control the bazooka aim state refuses it.
 *   The unload and the reload themselves run on the loader's own timer (exe+0x822B00 sets it, the loader quant
 *   finishes them, then clears 0x40 and releases the FSM request), so they do not need the animation.
 *
 * Hook: SetAmmo (entry), active only while the 0xD command handler (also hooked) runs, i.e. a player's switch
 * command, on the machine that executes it (single player / host / server). When the engine refused and the
 * magazine holds at most MaxMagazine rounds, the dll sets loader flag 0x40 and calls SetAmmo once more: the swap
 * then runs on the engine's own timers (reload time, sound, network event) without the unload animation.
 * If the second call also starts nothing, the flag is put back.
 *
 * 1.0.2 (Dec 17 2026): the 1.1.19 trace showed that in direct control the key never becomes a command at all (no
 * 0xD command ran; outside direct control the same press switched with no help). The game-control key handler
 * (eGameControl vt[10], game exe+0xB1BA00) only reaches its next_ammo check (+0x200 key slot) on some paths.
 * Hook: that key handler. When its key event is the next_ammo binding, direct control is on (+0x3B0 manual control)
 * and the engine built no 0xD command during the call, the dll builds and sends the same command the engine's own
 * branch builds (builder, mode 2, flag 0x40 as the engine sets it, vt[0] send, destructor): it then runs through the
 * engine's command system (network included) like the press outside direct control. ini DirectControlKey=0 = off.
 */
#define GEM_NAME    "GEM AmmoSwitch"
#define GEM_VERSION "1.0.2"
#define GEM_SECT    L"ammoswitch"
#include "../common/gem_common.h"

typedef void  (*CmdHandlerFn)(void *cmd);
typedef void  (*SetAmmoFn)(void *loader, void *ammo, char force);
typedef void *(*LoaderItemFn)(void *loader);

static CmdHandlerFn g_cmdOrig;
static SetAmmoFn    g_setOrig;
static uint8_t *g_cmdFn, *g_setFn;
static uint32_t g_flagOff;          /* loader: flags word (0x40 = FSM request granted, 0x10 = reload, 0x04 = unload) */
static uint32_t g_wantOff;          /* loaded item: wanted ammo pointer */
static uint32_t g_weapOwnerOff = 0x90;  /* weapon: owner entity (logged only) */
#define CMD_MODE    0x42            /* eControl: switch mode byte (2 = next ammo, 3 = by name) */
#define ITEM_COUNT  0xDC            /* loaded item: live round count (exe+0x7DC450) */
#define ITEM_MAG    0x58            /* loaded item: magazine size */
#define OWNER_FSM   0x568           /* entity: FSM (logged only) */
#define FL_UNLOAD   0x04
#define FL_RELOAD   0x10
#define FL_GRANTED  0x40

static int g_maxMag = 1;
static int g_logLeft = 20;
static volatile long g_inCmd;
static volatile uintptr_t g_cmdThread;
static int g_cmdMode;
static int g_trace = 60;            /* 1.1.19: trace lines left (every switch command and every SetAmmo call) */
static int g_cmdSets;
typedef char  (*CanFn)(void *loader);
typedef void *(*PickFn)(void *loader);
typedef void  (*NextFn)(void *loader);
static uint8_t *g_nextSite;         /* the handler's call NextAmmo (E8) */
static NextFn g_nextFn; static CanFn g_canFn; static PickFn g_pickFn;

/* 1.0.2: the key path */
typedef char     (*KeyFn)(void *ctl, void *ev, void *a3, void *a4);
typedef uint8_t *(*BuildFn)(void *buf, uint8_t type);
typedef void     (*DtorFn)(void *buf);
typedef uint32_t (*KeyConvFn)(void *ev);
typedef char     (*KeyMatchFn)(uint32_t code, uint32_t bind);
static KeyFn g_keyOrig; static BuildFn g_buildOrig; static DtorFn g_dtor; static KeyConvFn g_keyConv; static KeyMatchFn g_keyMatch;
static uint8_t *g_keyFn, *g_buildFn, *g_lastMode;
static uint32_t g_nextKeyOff, g_manualOff;
static int g_keyFix = 1;
static volatile long g_builtD;
static volatile uintptr_t g_keyThread;
#define CMD_TYPE_SWITCH 0x0D
#define CMD_FLAGS       0x18

#ifdef GEM_TEST
static uintptr_t cur_thread(void) { return 1; }
#else
static uintptr_t cur_thread(void) { return (uintptr_t)GetCurrentThreadId(); }
#endif

static void *loaded_item(uint8_t *ld) { return (*(LoaderItemFn **)ld)[1](ld); }   /* the engine's own getter, vt[1] */

static int switched(uint8_t *ld, void *ammo)
{
    uint8_t *it = loaded_item(ld);
    return it && (*(uint16_t *)(ld + g_flagOff) & FL_RELOAD) && *(void **)(it + g_wantOff) == ammo;
}

static void hk_cmd(void *cmd)
{
    if (g_inCmd) { g_cmdOrig(cmd); return; }          /* nested (not expected): leave the outer context alone */
    g_cmdMode = *((uint8_t *)cmd + CMD_MODE);
    g_cmdThread = cur_thread();
    g_inCmd = 1; g_cmdSets = 0;
    g_cmdOrig(cmd);
    g_inCmd = 0;
    if (g_trace > 0) { g_trace--; logf_("trace: switch command, mode %d, flags 0x%X, SetAmmo calls inside: %d", g_cmdMode, *(uint16_t *)((uint8_t *)cmd + 0x18), g_cmdSets); }
}

/* 1.1.19 trace: the handler's call to NextAmmo, redirected here while TraceLog > 0 */
static void next_trace(void *loader)
{
    if (g_trace > 0 && loader) {
        uint8_t *ld = loader, *ti = loaded_item(ld), *w = *(uint8_t **)(ld + 8), *def = w ? *(uint8_t **)(w + 0x98) : NULL;
        char can = g_canFn(ld);
        void *pick = can ? g_pickFn(ld) : NULL;
        g_trace--;
        logf_("trace: NextAmmo, can switch %d, next ammo %s, rounds %d, magazine %d, flags 0x%X, def +0x470 %d +0x474 %d",
              can, pick ? (pick == *(void **)((uint8_t *)ti + g_wantOff) ? "= wanted already" : "found") : "NONE",
              ti ? *(int *)(ti + ITEM_COUNT) : -1, ti ? *(int *)(ti + ITEM_MAG) : -1, *(uint16_t *)(ld + g_flagOff),
              def ? *(int *)(def + 0x470) : -1, def ? *(int *)(def + 0x474) : -1);
    }
    g_nextFn(loader);
}
#ifndef GEM_TEST
static int install_next_trace(void)
{
    uint8_t *pg = NULL;
    for (uint64_t a = ((uint64_t)g_base & ~0xFFFFull) - 0x10000; a > (uint64_t)g_base - 0x70000000ull && !pg; a -= 0x10000)
        pg = VirtualAlloc((void *)a, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!pg) { logf_("trace: no page near the exe - NextAmmo not traced"); return 0; }
    pg[0] = 0xFF; pg[1] = 0x25; *(uint32_t *)(pg + 2) = 0; *(uint64_t *)(pg + 6) = (uint64_t)next_trace;
    int64_t d = (int64_t)(pg - (g_nextSite + 5));
    if (d != (int32_t)d) { logf_("trace: page out of reach"); return 0; }
    int32_t d32 = (int32_t)d;
    if (!patch_code(g_nextSite + 1, (uint8_t *)&d32, 4, "NextAmmo call")) return 0;
    logf_("trace: NextAmmo call at exe+0x%llX traced", (unsigned long long)(g_nextSite - g_base));
    return 1;
}
#endif

static void hk_set(void *loader, void *ammo, char force)
{
    void *ret = __builtin_return_address(0);
    uint16_t fl0 = loader ? *(uint16_t *)((uint8_t *)loader + g_flagOff) : 0;
    g_setOrig(loader, ammo, force);
    if (g_inCmd && g_cmdThread == cur_thread()) g_cmdSets++;
    if (g_trace > 0 && loader) {
        uint8_t *ti = loaded_item(loader);
        g_trace--;
        logf_("trace: SetAmmo from exe+0x%llX, in command %d, force %d, rounds %d, magazine %d, flags 0x%X -> 0x%X, switched %d",
              (unsigned long long)((uint8_t *)ret - g_base), g_inCmd, force, ti ? *(int *)(ti + ITEM_COUNT) : -1, ti ? *(int *)(ti + ITEM_MAG) : -1,
              fl0, *(uint16_t *)((uint8_t *)loader + g_flagOff), ammo ? switched(loader, ammo) : -1);
    }
    if (!g_inCmd || g_cmdThread != cur_thread() || force || !ammo) return;
    uint8_t *ld = loader, *it = loaded_item(ld);
    if (!it || switched(ld, ammo)) return;            /* the engine did it, or there is nothing loaded */
    uint16_t *fl = (uint16_t *)(ld + g_flagOff), before = *fl;
    int count = *(int *)(it + ITEM_COUNT), mag = *(int *)(it + ITEM_MAG);
    if (count <= 0 || (before & FL_GRANTED) || (g_maxMag > 0 && mag > g_maxMag)) {
        if (g_logLeft > 0) { g_logLeft--; logf_("switch refused by the engine, left alone (mode %d, rounds %d, magazine %d, flags 0x%X)", g_cmdMode, count, mag, before); }
        return;
    }
    uint8_t fsmB[2] = { 0, 0 }; uint8_t *weap = *(uint8_t **)(ld + 8), *own = NULL, *fsm = NULL;
    if (weap && rd_mem(weap + g_weapOwnerOff, &own, 8) && own && rd_mem(own + OWNER_FSM, &fsm, 8) && fsm) rd_mem(fsm + 0x48, fsmB, 2);
    *fl |= FL_GRANTED;
    g_setOrig(loader, ammo, force);
    int ok = switched(ld, ammo);
    uint16_t after = *fl;
    if (!ok && !(after & (FL_UNLOAD | FL_RELOAD))) *fl &= (uint16_t)~FL_GRANTED;
    if (g_logLeft > 0) {
        g_logLeft--;
        logf_("switch %s (mode %d, rounds %d, magazine %d, flags 0x%X -> 0x%X, fsm busy %d / active %d)",
              ok ? "forced past the unload animation" : "still refused after the retry", g_cmdMode, count, mag, before, after, fsmB[0], fsmB[1]);
    }
}

/* 1.0.2: count the 0xD commands the engine builds while the key handler runs */
static uint8_t *hk_build(void *buf, uint8_t type)
{
    uint8_t *r = g_buildOrig(buf, type);
    if (type == CMD_TYPE_SWITCH && g_keyThread == cur_thread()) {
        g_builtD++;
        if (g_trace > 0 && r) { g_trace--; logf_("trace: switch command built by the engine, units %d", (int)((*(uint8_t **)(r + 0x28) - *(uint8_t **)(r + 0x20)) / 8)); }
    }
    return r;
}

/* the engine's own next_ammo branch, rebuilt: builder(0xD), mode 2, flag 0x40 when the last mode was not 2, send, destructor */
static int send_switch(void)
{
    __attribute__((aligned(16))) uint8_t buf[0x200];
    memset(buf, 0, sizeof buf);
    uint8_t *cmd = g_buildOrig(buf, CMD_TYPE_SWITCH);
    if (!cmd) return 0;
    cmd[CMD_MODE] = 2;
    uint16_t f = *(uint16_t *)(cmd + CMD_FLAGS) & 0xFFBF;
    if (*g_lastMode != 2) f |= 0x40;
    *(uint16_t *)(cmd + CMD_FLAGS) = f;
    (**(void (***)(void *))cmd)(cmd);
    g_dtor(cmd);
    return 1;
}

static char hk_key(void *ctl, void *ev, void *a3, void *a4)
{
    uintptr_t th = cur_thread(), prevTh = g_keyThread;
    long b0 = g_builtD;
    g_keyThread = th;
    char r = g_keyOrig(ctl, ev, a3, a4);
    g_keyThread = prevTh;
    if (!ctl || !ev || !g_keyMatch(g_keyConv(ev), *(uint32_t *)((uint8_t *)ctl + g_nextKeyOff))) return r;
    int dc = *(void **)((uint8_t *)ctl + g_manualOff) != NULL;
    long built = g_builtD - b0;
    int sent = 0;
    if (dc && !built && g_keyFix) sent = send_switch();
    if (g_trace > 0) {
        g_trace--;
        logf_("trace: next_ammo key, event %d, direct control %d, key handler returned %d, engine built %ld switch command(s), dll sent %d",
              *(int *)((uint8_t *)ev + 0x18), dc, r, built, sent);
    } else if (sent && g_logLeft > 0) { g_logLeft--; logf_("direct control: next_ammo key sent as a switch command (the engine dropped it)"); }
    return sent ? 1 : r;
}

/* ---- finders --------------------------------------------------------------------------- */
static uint32_t rd32u(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *rel(const uint8_t *p, int at, int len) { return (uint8_t *)p + len + (int32_t)rd32u(p + at); }

/* the command handler table: {handler, type} pairs, types 3 5 6 4 D E 1 7 2 8 B A C 9 in a row (game, editor, server) */
static uint8_t *find_cmd_handler(void)
{
    static const uint8_t seq[] = { 3, 5, 6, 4, 0xD, 0xE, 1, 7, 2, 8, 0xB, 0xA, 0xC, 9 };
    uint8_t *hit = NULL; int n = 0;
    for (size_t i = 0; i + 16 * sizeof seq <= g_data.n; i += 8) {
        uint8_t *t = g_data.p + i; size_t k = 0;
        for (; k < sizeof seq; k++) if (t[16 * k + 8] != seq[k] || !in_text(*(uint8_t **)(t + 16 * k))) break;
        if (k == sizeof seq) { hit = *(uint8_t **)(t + 16 * 4); n++; }
    }
    if (n != 1) { logf_("command handler table %s", n ? "ambiguous" : "not found"); return NULL; }
    return hit;
}

/* NextAmmo:  40 53 48 83 EC 20 48 8B D9 E8 <can> 84 C0 74 20 48 8B CB E8 <pick> 48 85 C0 74 13 45 33 C0 48 8B D0 48 8B CB
              48 83 C4 20 5B E9 <SetAmmo>    called from the handler's mode 2 branch: mov rcx,[r14+0xB0] ; call NextAmmo ; jmp */
static int is_next_ammo(const uint8_t *f)
{
    static const uint8_t a[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0xE8 };
    static const uint8_t b[] = { 0x84, 0xC0, 0x74, 0x20, 0x48, 0x8B, 0xCB, 0xE8 };
    static const uint8_t c[] = { 0x48, 0x85, 0xC0, 0x74, 0x13, 0x45, 0x33, 0xC0, 0x48, 0x8B, 0xD0, 0x48, 0x8B, 0xCB, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0xE9 };
    return in_text(f) && in_text(f + 0x40) && !memcmp(f, a, sizeof a) && !memcmp(f + 14, b, sizeof b) && !memcmp(f + 26, c, sizeof c);
}

static int find_all(void)
{
    g_cmdFn = g_setFn = NULL; g_flagOff = g_wantOff = 0;
    uint8_t *h = find_cmd_handler();
    if (!h) return 0;
    uint8_t *body = hk_body(h), *next = NULL; int n = 0;
    static const uint8_t call[] = { 0x49, 0x8B, 0x8E, 0xB0, 0x00, 0x00, 0x00, 0xE8 };
    for (uint8_t *p = body; p < body + 0x600 && in_text(p + 13); p++)
        if (!memcmp(p, call, sizeof call) && p[12] == 0xEB && is_next_ammo(rel(p, 8, 12))) { next = rel(p, 8, 12); g_nextSite = p + 7; n++; }
    if (n != 1) { logf_("next-ammo call in the command handler %s", n ? "ambiguous" : "not found"); return 0; }
    int modeOk = 0;
    for (uint8_t *p = body; p < body + 0x600 && in_text(p + 6); p++)
        if ((p[0] == 0x0F && p[1] == 0xB6 && (p[2] & 0xC7) == 0x47 && p[3] == CMD_MODE) ||
            (p[0] == 0x41 && p[1] == 0x0F && p[2] == 0xB6 && p[3] == 0x4C && p[4] == 0x24 && p[5] == CMD_MODE)) { modeOk = 1; break; }
    if (!modeOk) { logf_("command handler does not read the mode byte +0x%X", CMD_MODE); return 0; }
    uint8_t *set = rel(next, 0x2E, 0x32);
    static const uint8_t pro[] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x70, 0x48, 0x8B, 0xFA, 0x48, 0x8B, 0xD9, 0x45, 0x84, 0xC0 };
    uint8_t chk[sizeof pro];
    if (!in_text(set) || !orig_bytes(set, chk, sizeof chk) || memcmp(chk, pro, sizeof pro)) { logf_("SetAmmo not recognised"); return 0; }
    /* SetAmmo body: test byte [rbx+F],0x40 ... or word [rbx+F],0x40 ; mov rax,[rbx] ; mov rcx,rbx ; call [rax+8] ;
       mov rcx,rbx ; mov [rax+W],rdi ; ... or word [rbx+F],0x10 */
    uint8_t *sb = hk_body(set); uint32_t f40 = 0, f10 = 0, tst = 0, want = 0;
    for (uint8_t *p = sb; p < set + 0x170; p++) {
        if (!f40 && p[0] == 0x66 && p[1] == 0x83 && p[2] == 0x4B && p[4] == FL_GRANTED) f40 = p[3];
        if (!f10 && p[0] == 0x66 && p[1] == 0x83 && p[2] == 0x4B && p[4] == FL_RELOAD) f10 = p[3];
        if (!tst && p[0] == 0xF6 && p[1] == 0x43 && p[3] == FL_GRANTED) tst = p[2];
        if (!want && p[0] == 0xFF && p[1] == 0x50 && p[2] == 0x08 && p[3] == 0x48 && p[4] == 0x8B && p[5] == 0xCB && p[6] == 0x48 && p[7] == 0x89 && p[8] == 0x78) want = p[9];
    }
    if (!f40 || f40 != f10 || f40 != tst || !want) { logf_("SetAmmo flag / wanted-ammo offsets not found (0x%X 0x%X 0x%X 0x%X)", f40, f10, tst, want); return 0; }
    g_cmdFn = h; g_setFn = set; g_flagOff = f40; g_wantOff = want;
    g_nextFn = (NextFn)next; g_canFn = (CanFn)rel(next, 10, 14); g_pickFn = (PickFn)rel(next, 22, 26);
    logf_("switch-ammo handler exe+0x%llX, NextAmmo exe+0x%llX, SetAmmo exe+0x%llX (loader flags +0x%X, wanted ammo +0x%X)",
          (unsigned long long)(h - g_base), (unsigned long long)(next - g_base), (unsigned long long)(set - g_base), g_flagOff, g_wantOff);
    return 1;
}

/* the key handler's next_ammo branch (game exe+0xB1C385; editor, server the same):
   mov edx,[rsi+K] ; mov ecx,r15d ; call keymatch ; test al,al ; je x ; mov dl,0xD ; lea rcx,[rbp-0x20] ; call builder
   ... mov byte [rax+0x42],2 ; cmp byte [rip+last],2 ... call [vt] ; lea rcx,[rbp-0x20] ; call destructor */
static int find_key_path(void)
{
    static const uint8_t kc[] = { 0x44, 0x0F, 0xB6, 0x01, 0x8B, 0x51, 0x08, 0x8B, 0x49, 0x04, 0x41, 0xC0, 0xE8, 0x02, 0x41, 0x80, 0xE0, 0x01, 0xE9 };
    static const uint8_t km[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0xC2, 0x8B, 0xD9, 0x83, 0xE8, 0x10 };
    uint8_t *conv = find_bytes(g_text.p, g_text.n, kc, sizeof kc), *match = find_bytes(g_text.p, g_text.n, km, sizeof km);
    if (!conv || !match || find_bytes(conv + 1, g_text.n - (size_t)(conv + 1 - g_text.p), kc, sizeof kc)
        || find_bytes(match + 1, g_text.n - (size_t)(match + 1 - g_text.p), km, sizeof km)) { logf_("key helpers not found"); return 0; }
    uint8_t *site = NULL; int n = 0;
    for (uint8_t *p = g_text.p; p + 0x60 < g_text.p + g_text.n; p++) {
        if (p[0] != 0x8B || p[1] != 0x96 || p[6] != 0x41 || p[7] != 0x8B || p[8] != 0xCF || p[9] != 0xE8 || p[14] != 0x84 || p[15] != 0xC0
            || p[16] != 0x74 || p[18] != 0xB2 || p[19] != CMD_TYPE_SWITCH || p[20] != 0x48 || p[21] != 0x8D || p[22] != 0x4D || p[23] != 0xE0 || p[24] != 0xE8) continue;
        if (rel(p, 10, 14) != match) continue;
        int mode2 = 0;
        for (uint8_t *q = p + 29; q < p + 29 + 0x20; q++) if (q[0] == 0xC6 && q[1] == 0x40 && q[2] == CMD_MODE && q[3] == 2) mode2 = 1;
        if (!mode2) continue;
        site = p; n++;
    }
    if (n != 1) { logf_("next_ammo key branch %s", n ? "ambiguous" : "not found"); return 0; }
    uint8_t *build = rel(site, 25, 29), *last = NULL, *dtor = NULL;
    for (uint8_t *q = site + 29; q < site + 29 + 0x20 && !last; q++) if (q[0] == 0x80 && q[1] == 0x3D && q[6] == 2) last = rel(q, 2, 7);
    for (uint8_t *q = site + 29; q < site + 29 + 0x50 && !dtor; q++)
        if (q[0] == 0x48 && q[1] == 0x8D && q[2] == 0x4D && q[3] == 0xE0 && q[4] == 0xE8) dtor = rel(q, 5, 9);
    if (!last || !in_data(last) || !dtor || !in_text(dtor) || !in_text(build)) { logf_("next_ammo key branch: builder / last mode / destructor not found"); return 0; }
    uint8_t *fn = func_start_of(site, 0x2000);
    static const uint8_t pro[] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
    uint8_t chk[sizeof pro];
    if (!fn || !orig_bytes(fn, chk, sizeof chk) || memcmp(chk, pro, sizeof pro)) { logf_("game-control key handler not recognised"); return 0; }
    uint8_t *vt = find_vtable(".?AVeGameControl@@");
    if (vt && *(uint8_t **)(vt + 10 * 8) != fn) { logf_("game-control key handler is not eGameControl vt[10]"); return 0; }
    uint32_t man = 0;          /* call "cmp qword [rcx+M],0 ; setne al ; ret" (manual control on) */
    for (uint8_t *q = hk_body(fn); q < site && !man; q++)
        if (q[0] == 0xE8) {
            uint8_t *t = rel(q, 1, 5);
            if (in_text(t) && t[0] == 0x48 && t[1] == 0x83 && t[2] == 0xB9 && t[7] == 0 && t[8] == 0x0F && t[9] == 0x95 && t[10] == 0xC0 && t[11] == 0xC3) man = rd32u(t + 3);
        }
    if (!man) { logf_("direct-control check not found in the key handler"); return 0; }
    g_keyFn = fn; g_buildFn = build; g_dtor = (DtorFn)dtor; g_lastMode = last; g_keyConv = (KeyConvFn)conv; g_keyMatch = (KeyMatchFn)match;
    g_nextKeyOff = rd32u(site + 2); g_manualOff = man;
    logf_("key handler exe+0x%llX (next_ammo key +0x%X, direct control +0x%X), command builder exe+0x%llX",
          (unsigned long long)(fn - g_base), g_nextKeyOff, g_manualOff, (unsigned long long)(build - g_base));
    return 1;
}

static int setup(int install)
{
    int ok = find_all();
    if (ok && install) {
        if (!install_hook_at("switch-ammo handler", g_cmdFn, (void *)hk_cmd, (void **)&g_cmdOrig)) ok = 0;
        else if (!install_hook_at("SetAmmo", g_setFn, (void *)hk_set, (void **)&g_setOrig)) ok = 0;   /* handler hook stays: it only sets a flag */
        if (ok && g_keyFix && find_key_path()) {
            if (!install_hook_at("command builder", g_buildFn, (void *)hk_build, (void **)&g_buildOrig)
                || !install_hook_at("game-control key handler", g_keyFn, (void *)hk_key, (void **)&g_keyOrig)) { g_keyFix = 0; logf_("direct-control next_ammo key OFF (hook failed)"); }
        } else if (g_keyFix) { g_keyFix = 0; logf_("direct-control next_ammo key OFF (engine code not recognised)"); }
#ifndef GEM_TEST
        if (ok && g_trace > 0) install_next_trace();
#endif
    }
    if (!ok) { logf_("direct-control ammo switch      OFF (engine code not recognised)"); return 0; }
    logf_("direct-control ammo switch      ON (player switch commands the FSM refuses: forced for magazines of %d round(s) or less%s; next_ammo key in direct control %s)",
          g_maxMag, g_maxMag > 0 ? "" : " - any magazine", g_keyFix ? "sent by the dll when the engine drops it" : "OFF");
    return 1;
}

static void read_config(void)
{
    g_maxMag = ini_int("MaxMagazine", 1);
    g_logLeft = g_verbose ? ini_int("LogSwitches", 20) : 0;
    g_trace = ini_int("TraceLog", 60);
    g_keyFix = ini_int("DirectControlKey", 1) != 0;
}

#ifndef GEM_TEST
int ammoswitch_init(void)
{
    int on = 0;
    if (gem_module_open()) { read_config(); on = setup(1); }
    gem_module_close();
    return on;
}
#else
int ammoswitch_selftest(uint8_t *base, const char *exePath, void ***hooked, int *nhooked, GemFound *found)
{
    gem_test_reset();
    g_testExe = exePath;
    get_sections(base);
    read_config();
    int r = setup(1);
    *hooked = g_hooked; *nhooked = g_nhooked;
    memset(found, 0, sizeof *found);
    return r;
}

/* logic test on fake objects: SetAmmo replaced by a model of the engine's gate (refuses unless flag 0x40 is set) */
static uint8_t t_item[0x100], t_loader[0x40], t_weap[0x100];
static void *t_vt[2];
static int t_calls;
static void *t_item_get(void *ld) { (void)ld; return t_item; }
static void t_set(void *loader, void *ammo, char force)
{
    (void)force; t_calls++;
    uint8_t *ld = loader; uint16_t *fl = (uint16_t *)(ld + g_flagOff);
    if (*(int *)(t_item + ITEM_COUNT) > 0 && !(*fl & FL_GRANTED)) return;       /* the FSM refuses */
    *fl |= FL_UNLOAD | FL_RELOAD; *(void **)(t_item + g_wantOff) = ammo;
}
static void t_cmd(void *cmd) { (void)cmd; hk_set(t_loader, (void *)0x1234, 0); }
/* key path fakes */
static int tk_sent, tk_mode, tk_flags, tk_dtors, tk_engineBuilds;
static uint32_t tk_code;
static void tk_send(void *cmd) { uint8_t *c = cmd; tk_sent++; tk_mode = c[CMD_MODE]; tk_flags = *(uint16_t *)(c + CMD_FLAGS); }
static void *tk_vt[1] = { (void *)tk_send };
static uint8_t *tk_build(void *buf, uint8_t type) { uint8_t *b = buf; (void)type; *(void ***)b = tk_vt; *(uint16_t *)(b + CMD_FLAGS) = 0x40; return b; }
static void tk_dtor(void *buf) { (void)buf; tk_dtors++; }
static uint32_t tk_conv(void *ev) { (void)ev; return tk_code; }
static char tk_match(uint32_t code, uint32_t bind) { return code == bind; }
static char tk_key(void *ctl, void *ev, void *a3, void *a4) { (void)ctl; (void)ev; (void)a3; (void)a4; uint8_t b[0x200]; if (tk_engineBuilds) hk_build(b, CMD_TYPE_SWITCH); return 0; }
#define TK(key, dc, eng) do { tk_code = key; *(void **)(ctl + 0x3B0) = (dc) ? (void *)ctl : NULL; tk_engineBuilds = eng; tk_sent = tk_mode = tk_flags = tk_dtors = 0; hk_key(ctl, ev, NULL, NULL); } while (0)
int ammoswitch_logic_test(void)
{
    int bad = 0;
    g_flagOff = 0x14; g_wantOff = 0x50; g_maxMag = 1; g_logLeft = 0; g_trace = 0; g_setOrig = t_set; g_cmdOrig = t_cmd;
    t_vt[1] = (void *)t_item_get; *(void ***)t_loader = t_vt; *(uint8_t **)(t_loader + 8) = t_weap;
    uint8_t cmd[0x50] = { 0 }; cmd[CMD_MODE] = 2;
    #define RESET(cnt, mag, fl) do { memset(t_item, 0, sizeof t_item); *(int *)(t_item + ITEM_COUNT) = cnt; *(int *)(t_item + ITEM_MAG) = mag; *(uint16_t *)(t_loader + 0x14) = fl; t_calls = 0; } while (0)
    RESET(1, 1, 0); hk_cmd(cmd);
    if (!(*(void **)(t_item + 0x50) == (void *)0x1234 && t_calls == 2)) { printf("  logic: loaded launcher in a command was not switched\n"); bad++; }
    RESET(1, 1, 0); hk_set(t_loader, (void *)0x1234, 0);
    if (t_calls != 1 || *(uint16_t *)(t_loader + 0x14)) { printf("  logic: a call outside the command was retried\n"); bad++; }
    RESET(5, 30, 0); hk_cmd(cmd);
    if (t_calls != 1 || *(uint16_t *)(t_loader + 0x14)) { printf("  logic: a 30-round magazine was forced\n"); bad++; }
    RESET(0, 1, 0); hk_cmd(cmd);
    if (t_calls != 1) { printf("  logic: an empty launcher was called twice\n"); bad++; }
    /* 1.0.2 key path: fake key handler that builds (outside direct control) or not (direct control) */
    {
        static uint8_t ctl[0x400], ev[0x40], lastMode;
        g_keyConv = tk_conv; g_keyMatch = tk_match; g_buildOrig = tk_build; g_dtor = tk_dtor; g_keyOrig = tk_key;
        g_nextKeyOff = 0x200; g_manualOff = 0x3B0; g_lastMode = &lastMode; g_keyFix = 1; g_trace = 0; g_logLeft = 0;
        *(uint32_t *)(ctl + 0x200) = 0x59;
        TK(0x59, 1, 0);  if (tk_sent != 1 || tk_mode != 2 || tk_flags != 0x40 || tk_dtors != 1) { printf("  logic: direct control key not sent (%d %d 0x%X %d)\n", tk_sent, tk_mode, tk_flags, tk_dtors); bad++; }
        TK(0x59, 1, 1);  if (tk_sent != 0) { printf("  logic: sent although the engine built one\n"); bad++; }
        TK(0x59, 0, 0);  if (tk_sent != 0) { printf("  logic: sent outside direct control\n"); bad++; }
        TK(0x20, 1, 0);  if (tk_sent != 0) { printf("  logic: sent for another key\n"); bad++; }
        lastMode = 2; TK(0x59, 1, 0); if (tk_sent != 1 || tk_flags != 0) { printf("  logic: flag 0x40 wrong when the last mode was 2\n"); bad++; }
        g_keyFix = 0; lastMode = 0; TK(0x59, 1, 0); if (tk_sent != 0) { printf("  logic: sent with DirectControlKey=0\n"); bad++; }
    }
    printf("  logic test: %s\n", bad ? "FAILED" : "OK");
    return !bad;
}
#endif
