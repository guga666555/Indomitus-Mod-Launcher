/* GEM Melee 0.1.41-g6 - host test of src/stance/vit_state.h (the vitality state AddOrder tests: dead, and its other no-order state).
 *
 *   1. vs_find on byte strings: the 1.069 code, the same code with other registers, and code it must refuse (the test
 *      twice, another mask, a missing jump, offsets out of range, too short);
 *   2. vs_state on fake units: offsets not found, no vitality, alive, dead, the other no-order state, both;
 *   3. for every exe given: Actor::AddOrder is located through the engine's own message "Attempt add order %s to linked
 *      or inactive entity" (the function that holds the reference), vs_find runs on its first 0x60 bytes, and the result
 *      must be actor +0x578, vitality +0x18, state +0x174, mask 3 (1.069). The entry it prints is the address the stance
 *      part logs as "AddOrder exe+0x...".
 *
 * build + run (any gcc / clang / zig cc, no windows.h):
 *   cc -O1 -Wall -Wextra -I src -o out/vit_state_test tools/vit_state_test.c
 *   out/vit_state_test <call_to_arms.exe> <call_to_arms_ed.exe> <call_to_arms_server.exe>
 * Without an exe only parts 1 and 2 run. Exit code 0 = all passed.
 */
#include <stdio.h>
#include <stdlib.h>
#include "stance/vit_state.h"

static int g_fail, g_n;
static void check(int ok, const char *what) { g_n++; if (!ok) g_fail++; printf("  %-4s %s\n", ok ? "OK" : "FAIL", what); }

/* the refusal test with the given registers and values, n bytes of filler in front */
static size_t emit(uint8_t *b, size_t pre, int r0, int r1, int r2, uint32_t act, uint8_t vit, uint32_t st, uint8_t mask, int shortjne)
{
    size_t n = 0;
    for (size_t i = 0; i < pre; i++) b[n++] = 0x90;
    b[n++] = 0x48; b[n++] = 0x8B; b[n++] = (uint8_t)(0x80 | (r1 << 3) | r0); memcpy(b + n, &act, 4); n += 4;
    b[n++] = 0x48; b[n++] = 0x8B; b[n++] = (uint8_t)(0x40 | (r2 << 3) | r1); b[n++] = vit;
    b[n++] = 0x48; b[n++] = 0x85; b[n++] = (uint8_t)(0xC0 | (r2 << 3) | r2);
    b[n++] = 0x74; b[n++] = 0x0D;
    b[n++] = 0xF6; b[n++] = (uint8_t)(0x80 | r2); memcpy(b + n, &st, 4); n += 4; b[n++] = mask;
    if (shortjne) { b[n++] = 0x75; b[n++] = 0x10; } else { b[n++] = 0x0F; b[n++] = 0x85; b[n++] = 0x07; b[n++] = 0x01; b[n++] = 0; b[n++] = 0; }
    for (int i = 0; i < 8; i++) b[n++] = 0x90;
    return n;
}

static void part_find(void)
{
    uint8_t b[256]; vs_off_t o; size_t n; const char *e;
    printf("1. vs_find\n");
    /* game exe+0x8047C0, the bytes of 1.069 */
    static const uint8_t game[] = { 0x48,0x89,0x5C,0x24,0x18, 0x57, 0x48,0x81,0xEC,0xA0,0x00,0x00,0x00, 0x48,0x8B,0xF9, 0x48,0x8B,0xDA,
                                    0x48,0x8B,0x89,0xC8,0x0D,0x00,0x00, 0x48,0x85,0xC9, 0x0F,0x84,0x24,0x01,0x00,0x00,
                                    0x48,0x8B,0x87,0x78,0x05,0x00,0x00, 0x48,0x8B,0x50,0x18, 0x48,0x85,0xD2, 0x74,0x0D,
                                    0xF6,0x82,0x74,0x01,0x00,0x00,0x03, 0x0F,0x85,0x07,0x01,0x00,0x00, 0x8B,0x47,0x38, 0xC1,0xE8,0x09, 0xA8,0x01 };
    memset(&o, 0, sizeof o); e = vs_find(game, sizeof game, &o);
    check(!e && o.act == 0x578 && o.vit == 0x18 && o.st == 0x174 && o.mask == 3, "the 1.069 entry bytes: actor +0x578, vitality +0x18, state +0x174, mask 3");
    memset(&o, 0, sizeof o); n = emit(b, 20, 6, 1, 0, 0x600, 0x20, 0x180, 1, 1); e = vs_find(b, n, &o);
    check(!e && o.act == 0x600 && o.vit == 0x20 && o.st == 0x180 && o.mask == 1, "other registers (rsi, rcx, rax), mask 1, short jne");
    memset(&o, 0xEE, sizeof o); n = emit(b, 4, 7, 0, 2, 0x578, 0x18, 0x174, 3, 0); n += emit(b + n, 3, 7, 0, 2, 0x578, 0x18, 0x174, 3, 0); e = vs_find(b, n, &o);
    check(e && o.act == 0xEEEEEEEE, "the test twice: refused, the offsets are left alone");
    memset(&o, 0, sizeof o); n = emit(b, 4, 7, 0, 2, 0x578, 0x18, 0x174, 2, 0); check(vs_find(b, n, &o) && !o.act, "mask 2 (no dead bit): refused");
    n = emit(b, 4, 7, 0, 2, 0x578, 0x18, 0x174, 7, 0); check(vs_find(b, n, &o) && !o.act, "mask 7: refused");
    n = emit(b, 4, 7, 0, 2, 0x578, 0x18, 0x174, 3, 0); b[4 + 23] = 0x90; b[4 + 24] = 0x90; check(vs_find(b, n, &o) && !o.act, "no jump after the test: refused");
    n = emit(b, 4, 7, 0, 2, 0x578, 0x18, 0x174, 3, 0); b[4 + 14] = 0x75; check(vs_find(b, n, &o) && !o.act, "jne instead of je after the null test: refused");
    n = emit(b, 4, 7, 0, 2, 0x40, 0x18, 0x174, 3, 0); check(vs_find(b, n, &o) && !o.act, "actor block offset 0x40: refused");
    n = emit(b, 4, 7, 0, 2, 0x578, 0x1C, 0x174, 3, 0); check(vs_find(b, n, &o) && !o.act, "vitality offset not a pointer slot (0x1C): refused");
    n = emit(b, 4, 7, 0, 2, 0x578, 0x18, 0x10, 3, 0); check(vs_find(b, n, &o) && !o.act, "state offset 0x10: refused");
    n = emit(b, 4, 7, 0, 3, 0x578, 0x18, 0x174, 3, 0); b[4 + 13] = 0xD2; check(vs_find(b, n, &o) && !o.act, "null test on another register: refused");
    n = emit(b, 0, 7, 0, 2, 0x578, 0x18, 0x174, 3, 0); check(vs_find(b, 24, &o) && !o.act, "24 bytes (cut inside the jump): refused");
    check(vs_find(NULL, 100, &o) != NULL, "no AddOrder: refused");
    memset(b, 0xCC, sizeof b); check(vs_find(b, sizeof b, &o) && !o.act, "padding only: refused");
}

static void part_state(void)
{
    static uint8_t unit[0x800], actor[0x100], vit[0x400];
    printf("2. vs_state\n");
    memset(&g_vs, 0, sizeof g_vs);
    *(uint8_t **)(unit + 0x578) = actor; *(uint8_t **)(actor + 0x18) = vit; vit[0x174] = 1;
    check(vs_state(unit) == 0, "offsets not found: every unit answers 0 (a dead one too) - the dll behaves as before");
    g_vs.act = 0x578; g_vs.vit = 0x18; g_vs.st = 0x174; g_vs.mask = 3;
    check(vs_state(unit) == VS_DEAD, "dead (state 1)");
    vit[0x174] = 0; check(vs_state(unit) == 0, "alive (state 0)");
    vit[0x174] = 2; check(vs_state(unit) == 2 && !(vs_state(unit) & VS_DEAD), "state 2 (the other no-order state): refused by AddOrder, not dead");
    vit[0x174] = 3; check(vs_state(unit) == 3, "state 3: dead");
    vit[0x174] = 0xFC; check(vs_state(unit) == 0, "other bits of the byte are not read (0xFC)");
    vit[0x174] = 0xFD; check(vs_state(unit) == VS_DEAD, "0xFD: dead");
    *(uint8_t **)(actor + 0x18) = NULL; check(vs_state(unit) == 0, "no vitality extender: 0 (AddOrder skips the test too)");
    *(uint8_t **)(unit + 0x578) = NULL; check(vs_state(unit) == 0, "no actor block: 0");
    g_vs.mask = 1; *(uint8_t **)(unit + 0x578) = actor; *(uint8_t **)(actor + 0x18) = vit; vit[0x174] = 2;
    check(vs_state(unit) == 0, "a build whose AddOrder tests mask 1 only: state 2 answers 0");
    memset(&g_vs, 0, sizeof g_vs);
}

/* ---- part 3: the exe files */
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
typedef struct { char name[9]; uint32_t va, vs, ra, rs; } sec_t;
static int exe_check(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { printf("  FAIL %s: cannot open\n", path); return 0; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)sz);
    if (!d || fread(d, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(d); printf("  FAIL %s: cannot read\n", path); return 0; }
    fclose(f);
    uint32_t pe = rd32(d + 0x3C); int nsec = d[pe + 6] | (d[pe + 7] << 8), opt = d[pe + 20] | (d[pe + 21] << 8);
    sec_t s[32], *text = NULL; if (nsec > 32) nsec = 32;
    for (int i = 0; i < nsec; i++) {
        const uint8_t *h = d + pe + 24 + opt + 40 * i;
        memcpy(s[i].name, h, 8); s[i].name[8] = 0; s[i].vs = rd32(h + 8); s[i].va = rd32(h + 12); s[i].rs = rd32(h + 16); s[i].ra = rd32(h + 20);
        if (!strcmp(s[i].name, ".text")) text = &s[i];
    }
    static const char msg[] = "Attempt add order %s to linked or inactive entity";
    uint32_t msgRva = 0;
    for (long i = 0; i + (long)sizeof msg < sz && !msgRva; i++)
        if (d[i] == 'A' && !memcmp(d + i, msg, sizeof msg - 1))
            for (int k = 0; k < nsec; k++) if ((uint32_t)i >= s[k].ra && (uint32_t)i < s[k].ra + s[k].rs) msgRva = s[k].va + ((uint32_t)i - s[k].ra);
    int ok = 0;
    if (!text || !msgRva) printf("  FAIL %s: no .text / the engine's message was not found\n", path);
    else {
        const uint8_t *t = d + text->ra; uint32_t n = text->rs < text->vs ? text->rs : text->vs, xref = 0; int refs = 0;
        for (uint32_t i = 0; i + 7 <= n; i++)                                      /* lea r64,[rip+msg] */
            if ((t[i] & 0xFB) == 0x48 && t[i + 1] == 0x8D && (t[i + 2] & 0xC7) == 0x05 && text->va + i + 7 + rd32(t + i + 3) == msgRva) { if (!refs++) xref = i; }
        uint32_t entry = 0;                                                        /* the function start: aligned, after padding */
        for (uint32_t a = xref & ~15u; refs == 1 && a + 0x400 > xref && a >= 16 && !entry; a -= 16)
            if (t[a - 1] == 0xCC && t[a] != 0xCC) entry = a;
        vs_off_t o; memset(&o, 0, sizeof o);
        const char *e = entry ? vs_find(t + entry, 0x60, &o) : "the function that holds the message was not found";
        ok = !e && o.act == 0x578 && o.vit == 0x18 && o.st == 0x174 && o.mask == 3;
        if (e) printf("  FAIL %s: %s (message referenced %d time(s), entry exe+0x%X)\n", path, e, refs, entry ? text->va + entry : 0);
        else printf("  %-4s %s: AddOrder exe+0x%X: actor +0x%X, vitality +0x%X, state +0x%X, mask %u%s\n", ok ? "OK" : "FAIL", path, text->va + entry,
                    o.act, o.vit, o.st, o.mask, ok ? "" : "   (1.069 has +0x578 / +0x18 / +0x174 / 3: another game build?)");
    }
    free(d);
    return ok;
}

int main(int argc, char **argv)
{
    part_find();
    part_state();
    if (argc > 1) printf("3. the exe files\n");
    for (int i = 1; i < argc; i++) { g_n++; if (!exe_check(argv[i])) g_fail++; }
    printf("%d checks, %d failed: %s\n", g_n, g_fail, g_fail ? "FAILED" : "ALL OK");
    return g_fail ? 1 : 0;
}
