/* GEM Melee 0.1.41-g6 - the vitality state the engine's AddOrder tests (stance part; #included by stance.c only).
 *
 * Actor::AddOrder (game exe+0x8047C0, editor exe+0x67E750, server exe+0x617FE0 in 1.069) opens with
 *
 *     mov rcx,[rcx+0xDC8] ; test rcx,rcx ; je refuse            no order queue
 *     mov rax,[rdi+0x578]                                         the unit's actor block
 *     mov rdx,[rax+0x18]                                          its vitality extender (may be none)
 *     test rdx,rdx ; je +
 *     test byte [rdx+0x174],3 ; jne refuse                        vitality state: bit 0 dead, bit 1 see below
 *
 * and "refuse" destroys the order and returns none, without a line in game.log. The {if dead} script condition reads the
 * same byte with mask 1 (game exe+0x76B640), and the engine sets bit 0 when a unit dies (exe+0x93D777). Bit 1 is a state
 * the engine switches on and off for a living unit (exe+0x93E230, sent to the clients with eVitalityStateSyncCommand, and
 * ended by the death code before it sets bit 0); from the code it reads as "knocked down", which was not checked in game.
 * This file only relies on what AddOrder does with it: no order is taken while it is set.
 *
 * A dead soldier's entity stays in the scene (the body) and the engine does not clear the weak refs to it, so for the
 * stance part's order poll a dead unit was a unit like any other: it was polled every round, its orders were refused one
 * after the other, and - worse - it stayed an enemy "in fight range" for every live unit near the body (Dec 17 2026 log:
 * 278 of 311 refused charge orders belonged to 10 units that never took an order again; live units got melee orders on
 * units that had been out for over a minute, and two bodies 5 m apart "fought" each other for 90 s).
 *
 * vs_find() reads the three offsets and the mask from AddOrder's own code, so nothing is assumed about the build; when
 * the code is not the shape above it reports why and the offsets stay 0: vs_state() then answers 0 for every unit and
 * the dll behaves exactly as before. No windows.h in here: tools/vit_state_test.c builds this file on any host.
 */
#ifndef GEM_MELEE_VIT_STATE_H
#define GEM_MELEE_VIT_STATE_H
#include <stdint.h>
#include <string.h>

#define VS_DEAD 1u                          /* bit 0 of the state byte: what {if dead} tests */

#define VS_DOWN 4u                          /* bit 2: downed, waiting for a medic (only SetDowned, game exe+0x93CE50, sets it; cleared on revive / death); bit 1 is also stun */
typedef struct { uint32_t act, vit, st; uint8_t mask; } vs_off_t;
static vs_off_t g_vs;                       /* all 0 = not found: vs_state() answers 0 */

/* The refusal test in the first `len` bytes of AddOrder (f). NULL = found, *o filled; else why not (*o untouched).
 *   q+0   48 8B /r d32     mov r1,[r0+ACT]        mod 10, no SIB
 *   q+7   48 8B /r d8      mov r2,[r1+VIT]        mod 01, no SIB
 *   q+11  48 85 /r         test r2,r2
 *   q+14  74 xx            je
 *   q+16  F6 /0 d32 ib     test byte [r2+ST],MASK mod 10, no SIB
 *   q+23  0F 85 / 75       jne refuse
 * Registers below r8 only (as in the three 1.069 exes); exactly one match; MASK must hold the dead bit. */
__attribute__((unused)) static const char *vs_find(const uint8_t *f, size_t len, vs_off_t *o)
{
    vs_off_t hit; int n = 0;
    memset(&hit, 0, sizeof hit);
    if (!f || len < 25) return "AddOrder not known";
    for (size_t i = 0; i + 25 <= len; i++) {
        const uint8_t *q = f + i;
        if (q[0] != 0x48 || q[1] != 0x8B || (q[2] & 0xC0) != 0x80 || (q[2] & 7) == 4) continue;
        int r1 = (q[2] >> 3) & 7;
        if (q[7] != 0x48 || q[8] != 0x8B || (q[9] & 0xC0) != 0x40 || (q[9] & 7) != r1 || r1 == 4) continue;
        int r2 = (q[9] >> 3) & 7;
        if (r2 == 4 || r2 == 5) continue;                                   /* rsp / rbp: not a plain [reg+d32] below */
        if (q[11] != 0x48 || q[12] != 0x85 || q[13] != (uint8_t)(0xC0 | (r2 << 3) | r2)) continue;
        if (q[14] != 0x74) continue;
        if (q[16] != 0xF6 || q[17] != (uint8_t)(0x80 | r2)) continue;
        if (!((q[23] == 0x0F && q[24] == 0x85) || q[23] == 0x75)) continue;
        uint32_t act, st; memcpy(&act, q + 3, 4); memcpy(&st, q + 18, 4);
        if (!n++) { hit.act = act; hit.vit = q[10]; hit.st = st; hit.mask = q[22]; }
    }
    if (n != 1) return n ? "AddOrder: more than one vitality state test" : "AddOrder: no vitality state test at its entry";
    if (hit.act < 0x100 || hit.act > 0x4000 || (hit.act & 7)) return "AddOrder: actor block offset out of range";
    if (hit.vit < 8 || hit.vit > 0x78 || (hit.vit & 7)) return "AddOrder: vitality offset out of range";
    if (hit.st < 0x40 || hit.st > 0x1000) return "AddOrder: state byte offset out of range";
    if (!(hit.mask & VS_DEAD) || (hit.mask & ~3u)) return "AddOrder: state mask is not 1 or 3";
    *o = hit;
    return NULL;
}

/* The state bits AddOrder refuses an order for: 0 = the unit takes orders (or the test was not found, or the unit has
 * no vitality), VS_DEAD set = dead, only another bit = alive but takes no order now. u: an actor (flags bit 1) the caller
 * may read. */
__attribute__((unused)) static unsigned vs_state(const uint8_t *u)
{
    if (!g_vs.act) return 0;
    const uint8_t *a = *(const uint8_t *const *)(u + g_vs.act);
    const uint8_t *v = a ? *(const uint8_t *const *)(a + g_vs.vit) : NULL;
    return v ? (unsigned)(v[g_vs.st] & g_vs.mask) : 0;
}
/* 0.1.53: u is downed, whoever owns him (the start_personage tag only reaches a human player's men). u as for vs_state. */
__attribute__((unused)) static int vs_down(const uint8_t *u)
{
    if (!g_vs.act) return 0;
    const uint8_t *a = *(const uint8_t *const *)(u + g_vs.act);
    const uint8_t *v = a ? *(const uint8_t *const *)(a + g_vs.vit) : NULL;
    return v && (v[g_vs.st] & VS_DOWN);
}
#endif
