/* GEM Fauna - small fauna vault over fences and low walls (0.16.0)
 * Part of the unity build: #included by gem_fauna.c after kills.c (it uses is_fauna, def_has_prop, def_size_info).
 *
 * A fauna whose def has {props "fauna_can_vault"} (ini fauna_vault_prop) and a size prop "fauna_size1" or "fauna_size2"
 * (up to fauna_vault_max_size; 40k_fauna.inc gives size00 / size01 -> fauna_size1, size02 -> fauna_size2) vaults what a
 * soldier vaults: the objects whose obstacle type has {flag_vaultable} in obstacles.reg (fences, low walls), with the
 * soldier's vault cost and the soldier's 45-degree rule. Every other obstacle type keeps the fauna's own cost.
 *
 * How the engine vaults (editor 1.069 offsets; game and server have the same code, found by bytes):
 *   - Pather query context (ctx): ctor exe+0x75CD50 = SetProfile(ctx, entity pather byte +0xDB4) exe+0x75CE70, then the
 *     builder exe+0x75CF90(ctx, entity). SetProfile: ctx+0xC8 = profile index, ctx+0xD0 = profile, ctx+0xE8 bit 0x40 =
 *     the profile's CanVault (flags +0xF0, bit 8). The builder keeps bit 0x40 only if the unit's chassis has a vault
 *     animation (chassis vtable +0xF8 returns a Tag; empty name for every chassis but foot "getover_middle" and horse).
 *   - Obstacle cost exe+0x7401C0(ctx, dir, obstacle) (2 callers): type = types[obstacle+0x3F]; if profile CanVault and
 *     type {flag_vaultable} (+0x20 bit 0x10): blocked unless ctx bit 0x40, a non-zero direction, a box shape, a cost
 *     for the profile, and a crossing within 45 degrees of straight on; else the cost. Otherwise the ordinary cost.
 *   - Both callers (segment traces exe+0x73EE70 and exe+0x740510) record a crossing as a vault link (kind 2) when
 *     ctx bit 0x40 is set and the type is vaultable - they do not look at the profile again. The move order then runs
 *     the vault step exe+0x78B8C0 at that link: chassis Tag, the animation's forward movement (exe+0x44BA30 on the
 *     entity's animation holder, at least 1e-5 horizontally), then Order::ePlayAnimation for the Tag's name. A failed
 *     step ends the move ("UNIT_MOVE.end.blocked_obstacle").
 *   - The direct-control collision step calls the builder itself (not through the ctor): soldiers there use the
 *     "human_tpc" profile, which has no CanVault.
 *
 * This module (3 call redirections + 1 read-only one):
 *   1. the ctor's builder call: after the engine's builder, a vault fauna gets ctx bit 0x40 - its chassis must have a
 *      vault animation that moves it forward (the vault step's own test, cached per def). The direct-control collision
 *      step's own builder call is NOT redirected, so a driven fauna is not let through fences by that step.
 *      A ctx with bit 0x40 whose profile has no CanVault can only come from here: that is the mark.
 *   2. both calls of the obstacle cost: for a marked ctx and a vaultable type, the engine evaluates a copy of the ctx
 *      that carries the borrowed profile (ini fauna_vault_profile, default "human") and its index - the soldier's
 *      vault rule and cost. Other types: the fauna's own ctx, so its own cost (the bit changes nothing there).
 *   3. (diagnostics) the move order's vault step call: a failed vault of a fauna is logged.
 * No pather data file needs to change. Simulation: decided from def props and animation data, the same on every peer.
 */

typedef void (*VBuildFn)(void *ctx, void *ent);
typedef float (*VCostFn)(void *ctx, const float *dir, const uint8_t *obst);
typedef void *(*VChassisTagFn)(void *chassis);
typedef uint8_t (*VAnimMoveFn)(void *holder, void *tag, float *vec3);
typedef uint8_t (*VStepFn)(void *order, void *link);

#define V_VAULT_BIT     0x40u              /* ctx flags: vault allowed (builder: mov ecx,40h ; and eax,0FFFFFFBFh) */
#define V_PROF_CANVAULT 0x08u              /* profile flags: {CanVault} (test byte [profile+F0h],8) */
#define V_TYPE_VAULT    0x10u              /* obstacle type flags: {flag_vaultable} (test byte [type+20h],10h) */
#define V_TYPE_SIZE     0x40u              /* obstacle types: 0x40 bytes each (shl r,6) */
#define V_CTX_MAX       0x100u             /* the ctx copy: flags dword + 4 bytes, at most this */
#define V_MIN_MOVE2     1e-10f             /* the vault step: horizontal movement of the animation >= 1e-5 */
#define V_SITES_MAX     4
#define V_COST_BLOCKED  100000.0f          /* the cost function's "blocked" */

static uint8_t *g_vBuildFn, *g_vBuildSite, *g_vSetProfile, *g_vCostFn, *g_vCostSites[V_SITES_MAX];
static int g_vCostSiteN;
static VBuildFn g_vBuildOrig;
static VCostFn g_vCostOrig;
static uint32_t g_vChassisOff, g_vChassisSlot, g_vTagSizeOff, g_vEntPatherOff;
static uint32_t g_vProfFlagsOff, g_vCtxFlagsOff, g_vCtxProfOff, g_vCtxIdxOff, g_vProfStride, g_vTypeFlagsOff, g_vObstIdOff;
static uint8_t **g_vProfiles, **g_vTypes;
static uint8_t *g_vStepFn, *g_vStepSite;
static VStepFn g_vStepOrig;
static uint32_t g_vStepOrderEntOff; static int32_t g_vStepEntAdj;      /* entity = [order+OFF] + ADJ (ADJ < 0) */
static uint32_t g_vHolderOff1, g_vHolderOff2;                         /* animation holder = [[entity+OFF1]+OFF2] */
static VAnimMoveFn g_vAnimMove;
static int g_okVaultFind, g_okVault, g_okVaultStep;
static int g_wantVault = 1, g_vaultMaxSize = 2, g_vaultLog = 1;
static char g_vaultProp[48] = "fauna_can_vault", g_vaultProfile[48] = "human";

/* ---- finders (also built into the offline check) */

/* the std::vector {begin, end} a small engine function reads: its rip-relative qword loads (mov / add r64,[rip+X]) up
   to the first ret. The lowest is `begin`; the only other one allowed is `end` = begin + 8. (Same rule as contact.c's
   vector_global, kept here so this module does not depend on contact.c.) */
static uint8_t **v_vector_of(uint8_t *fn, size_t n)
{
    uint8_t *lo = NULL, *hi = NULL;
    for (uint8_t *q = fn; q + 7 <= fn + n; q++) {
        if (q[0] == 0xC3 && q[1] == 0xCC) break;
        if ((q[0] & 0xFB) != 0x48 || (q[1] != 0x8B && q[1] != 0x03) || (q[2] & 0xC7) != 0x05) continue;
        uint8_t *g = q + 7 + *(int32_t *)(q + 3);
        if (!in_data(g)) return NULL;
        if (!lo || g < lo) lo = g;
        if (!hi || g > hi) hi = g;
        q += 6;
    }
    return lo && (hi == lo || hi == lo + 8) ? (uint8_t **)lo : NULL;
}

/* 1. the builder, by its vault test:
     test byte [r+PF],8 ; je ; mov rcx,[r+CHASSIS] ; mov rax,[rcx] ; call [rax+SLOT] ; ... mov ecx,40h ...
     cmp qword [rax+TAG],0 | cmp [rax+TAG],r64 ; ... mov eax,[r+CTXFLAGS] ; and eax,0FFFFFFBFh            */
static int find_vault_builder(void)
{
    uint8_t *hit = NULL; int n = 0;
    uint32_t pf = 0, ch = 0, slot = 0, tag = 0, cf = 0;
    for (uint8_t *p = g_text.p; p + 0x60 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0xF6 || (p[1] & 0xF8) != 0x80 || (p[1] & 7) == 4 || p[6] != V_PROF_CANVAULT) continue;
        uint32_t d = *(uint32_t *)(p + 2);
        if (d < 0x40 || d > 0x400) continue;
        uint8_t *q = p + 7;
        if (q[0] == 0x74) q += 2; else if (q[0] == 0x0F && q[1] == 0x84) q += 6; else continue;
        if (q[0] != 0x48 || q[1] != 0x8B || (q[2] & 0xF8) != 0x88 || (q[2] & 7) == 4) continue;     /* mov rcx,[r+disp32] */
        if (q[7] != 0x48 || q[8] != 0x8B || q[9] != 0x01 || q[10] != 0xFF || q[11] != 0x90) continue; /* mov rax,[rcx] ; call [rax+d32] */
        uint32_t c = *(uint32_t *)(q + 3), s = *(uint32_t *)(q + 12), t = 0, f = 0; int b40 = 0;
        for (uint8_t *z = q + 16; z < q + 16 + 0x28; z++) {
            if (z[0] == 0xB9 && *(uint32_t *)(z + 1) == V_VAULT_BIT) b40 = 1;
            if (!t && z[0] == 0x48 && z[1] == 0x83 && z[2] == 0x78 && z[4] == 0) t = z[3];
            if (!t && z[0] == 0x48 && z[1] == 0x39 && (z[2] & 0xC7) == 0x40) t = z[3];
            if (!f && z[0] == 0x83 && z[1] == 0xE0 && z[2] == (uint8_t)~V_VAULT_BIT && z[-6] == 0x8B && (z[-5] & 0xF8) == 0x80 && (z[-5] & 7) != 4)
                f = *(uint32_t *)(z - 4);
        }
        if (!b40 || !t || !f) continue;
        if (!n++) { hit = p; pf = d; ch = c; slot = s; tag = t; cf = f; }
    }
    if (n != 1) { logf_("vault: the pather query builder's vault test was not found (%d candidates)", n); return 0; }
    uint32_t fb = func_of(hit);
    if (!fb || ch < 0x100 || ch > 0x4000 || slot < 8 || slot > 0x800 || (slot & 7) || tag < 0x10 || cf < 0x40 || cf + 4 > V_CTX_MAX) {
        logf_("vault: the builder's vault test (exe+0x%llX) has unexpected operands (chassis +0x%X, slot +0x%X, name size +0x%X, ctx flags +0x%X)",
              EXE_OFF(hit), ch, slot, tag, cf);
        return 0;
    }
    g_vBuildFn = g_base + fb; g_vProfFlagsOff = pf; g_vChassisOff = ch; g_vChassisSlot = slot; g_vTagSizeOff = tag; g_vCtxFlagsOff = cf;
    /* its caller in the ctx constructor: movzx edx,byte [rdx+PATHER] ; call SetProfile ; ... ; call builder */
    uint8_t *sites[4]; int k = calls_to(g_vBuildFn, sites, 4), m = 0;
    if (k < 1 || k > 4) { logf_("vault: the builder exe+0x%X has %d callers (expected 1-4)", fb, k); return 0; }
    for (int i = 0; i < k; i++)
        for (uint8_t *q = sites[i] - 0x20; q < sites[i] - 11; q++) {
            if (q[0] != 0x0F || q[1] != 0xB6 || q[2] != 0x92 || q[7] != 0xE8) continue;
            uint8_t *sp = q + 12 + *(int32_t *)(q + 8);
            uint32_t po = *(uint32_t *)(q + 3);
            if (!in_text(sp) || po < 0x200 || po > 0x2000) continue;
            if (!m++) { g_vBuildSite = sites[i]; g_vSetProfile = sp; g_vEntPatherOff = po; }
            break;
        }
    if (m != 1) { logf_("vault: the builder's call in the query constructor was not found (%d of %d callers match)", m, k); return 0; }
    /* SetProfile: mov [rcx+IDX],dl ; ... imul r,r,STRIDE ; the profiles vector */
    uint8_t *sp = g_vSetProfile;
    for (uint8_t *q = sp; q < sp + 0x10 && !g_vCtxIdxOff; q++) if (q[0] == 0x88 && q[1] == 0x91) g_vCtxIdxOff = *(uint32_t *)(q + 2);
    for (uint8_t *q = sp; q < sp + 0x100 && !g_vProfStride; q++)
        if ((q[0] & 0xF0) == 0x40 && q[1] == 0x69 && (q[2] & 0xC0) == 0xC0 && *(uint32_t *)(q + 3) >= 0x40 && *(uint32_t *)(q + 3) <= 0x400) g_vProfStride = *(uint32_t *)(q + 3);
    g_vProfiles = v_vector_of(sp, 0x100);
    if (!g_vCtxIdxOff || g_vCtxIdxOff + 1 > g_vCtxFlagsOff || !g_vProfStride || g_vProfStride < g_vProfFlagsOff + 4 || !g_vProfiles) {
        logf_("vault: SetProfile exe+0x%llX not recognised (ctx index +0x%X, stride 0x%X, profiles %s)", EXE_OFF(sp), g_vCtxIdxOff, g_vProfStride, g_vProfiles ? "found" : "not found");
        return 0;
    }
    logf_("vault: pather query builder exe+0x%X (CanVault = profile +0x%X bit 8; chassis [unit+0x%X] slot +0x%X, vault name size +0x%X; ctx flags +0x%X bit 0x40)",
          fb, pf, ch, slot, tag, cf);
    logf_("vault: constructor's builder call @ exe+0x%llX, SetProfile exe+0x%llX (unit pather byte +0x%X, ctx index +0x%X), profiles @ exe+0x%llX (0x%X bytes each)",
          EXE_OFF(g_vBuildSite), EXE_OFF(sp), g_vEntPatherOff, g_vCtxIdxOff, EXE_OFF(g_vProfiles), g_vProfStride);
    return 1;
}

/* 2. the obstacle cost, by its vault branch:
     mov rax,[r+CTXPROF] ; test byte [rax+PF],8 ; jz ; test byte [r+TF],10h ; jz ; test dl,40h          */
static int find_vault_cost(void)
{
    uint8_t *hit = NULL; int n = 0;
    for (uint8_t *p = g_text.p; p + 0x40 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x48 || p[1] != 0x8B || (p[2] & 0xF8) != 0x80 || (p[2] & 7) == 4) continue;
        if (p[7] != 0xF6 || p[8] != 0x80 || *(uint32_t *)(p + 9) != g_vProfFlagsOff || p[13] != V_PROF_CANVAULT) continue;
        if (p[14] != 0x0F || p[15] != 0x84 || p[20] != 0xF6 || (p[21] & 0xF8) != 0x40 || (p[21] & 7) == 4 || p[23] != V_TYPE_VAULT) continue;
        if (p[24] != 0x0F || p[25] != 0x84 || p[30] != 0xF6 || (p[31] & 0xF8) != 0xC0 || p[32] != V_VAULT_BIT) continue;
        if (!n++) hit = p;
    }
    if (n != 1) { logf_("vault: the obstacle cost's vault branch was not found (%d candidates)", n); return 0; }
    uint32_t fb = func_of(hit);
    if (!fb || hit - (g_base + fb) > 0x400) { logf_("vault: the vault branch exe+0x%llX is not inside a known function", EXE_OFF(hit)); return 0; }
    uint8_t *fn = g_base + fb;
    g_vCtxProfOff = *(uint32_t *)(hit + 3); g_vTypeFlagsOff = hit[22];
    /* backwards: mov edx,[r+CTXFLAGS] (same offset as the builder's) and the type lookup call (movzx ecx,... ; call) */
    uint32_t cf = 0; uint8_t *tl = NULL;
    for (uint8_t *q = hit - 6; q > hit - 0x60 && q > fn + 4; q--) {
        if (!cf && q[0] == 0x8B && (q[1] & 0xF8) == 0x90 && (q[1] & 7) != 4) cf = *(uint32_t *)(q + 2);
        if (!tl && q[0] == 0xE8 && ((q[-3] == 0x0F && q[-2] == 0xB6 && (q[-1] & 0x38) == 0x08) || (q[-4] == 0x0F && q[-3] == 0xB6 && (q[-2] & 0x38) == 0x08))) {
            uint8_t *t = q + 5 + *(int32_t *)(q + 1);
            if (in_text(t)) tl = t;
        }
    }
    /* forwards: movzx ecx,byte [r+IDX] (the profile index the cost table is read with) */
    uint32_t ci = 0;
    for (uint8_t *q = hit + 33; q < hit + 0x90 && !ci; q++)
        if (q[0] == 0x0F && q[1] == 0xB6 && (q[2] & 0xF8) == 0x88 && (q[2] & 7) != 4) ci = *(uint32_t *)(q + 3);
    /* the obstacle's type byte: lea rax,[r8+ID] ; cmp byte [rax],0FFh  |  cmp byte [r8+ID],0FFh  (start of the function) */
    uint32_t oid = 0;
    for (uint8_t *q = fn; q < fn + 0x30 && !oid; q++) {
        if (q[0] == 0x49 && q[1] == 0x8D && q[2] == 0x40 && q[4] == 0x80 && q[5] == 0x38 && q[6] == 0xFF) oid = q[3];
        else if (q[0] == 0x41 && q[1] == 0x80 && q[2] == 0x78 && q[4] == 0xFF) oid = q[3];
    }
    g_vTypes = tl ? v_vector_of(tl, 0x60) : NULL;
    int shl6 = 0;
    for (uint8_t *q = tl; tl && q < tl + 0x60 && !shl6; q++) { if (q[0] == 0xC3 && q[1] == 0xCC) break; if (q[0] == 0x48 && q[1] == 0xC1 && (q[2] & 0xF8) == 0xE0 && q[3] == 6) shl6 = 1; }
    if (cf != g_vCtxFlagsOff || ci != g_vCtxIdxOff || !oid || oid >= 0x80 || !g_vTypes || !shl6 || g_vTypeFlagsOff + 4 > V_TYPE_SIZE || g_vCtxProfOff + 8 > g_vCtxFlagsOff) {
        logf_("vault: the obstacle cost exe+0x%X is not the code expected (ctx flags +0x%X / builder +0x%X, index +0x%X / SetProfile +0x%X, type byte +0x%X, types %s)",
              fb, cf, g_vCtxFlagsOff, ci, g_vCtxIdxOff, oid, g_vTypes && shl6 ? "found" : "not found");
        return 0;
    }
    g_vObstIdOff = oid; g_vCostFn = fn;
    g_vCostSiteN = calls_to(fn, g_vCostSites, V_SITES_MAX);
    if (g_vCostSiteN < 1 || g_vCostSiteN > V_SITES_MAX) { logf_("vault: the obstacle cost exe+0x%X has %d callers (expected 1-%d)", fb, g_vCostSiteN, V_SITES_MAX); return 0; }
    logf_("vault: obstacle cost exe+0x%X (%d calls; ctx profile +0x%X, index +0x%X; obstacle type byte +0x%X; types @ exe+0x%llX, flags +0x%X bit 0x10)",
          fb, g_vCostSiteN, g_vCtxProfOff, g_vCtxIdxOff, g_vObstIdOff, EXE_OFF(g_vTypes), g_vTypeFlagsOff);
    return 1;
}

/* 3. the move order's vault step, by the string the move order logs when it fails right after calling it:
     call STEP ; test al,al ; jne ; lea r,"UNIT_MOVE.end.blocked_obstacle..."
   In the step: call HOLDER ; mov rcx,rax ; lea r8,[rsp+X] ; mov rdx,rbp ; call ANIMMOVE ; test al,al
   HOLDER = mov rax,[rcx+O1] ; mov rax,[rax+O2] ; ret. Before it: mov rdx,[rbx+OE] ; lea rcx,[rdx-ADJ] (the unit). */
static int find_vault_step(void)
{
    static const char want[] = "UNIT_MOVE.end.blocked_obstacle";
    uint8_t *s = NULL;
    for (uint8_t *p = g_rdata.p; (p = find_bytes(p, g_rdata.p + g_rdata.n - p, (const uint8_t *)want, sizeof want - 1)); p++)
        if (p == g_rdata.p || p[-1] == 0) { s = p; break; }
    if (!s) { logf_("vault: the move order's \"%s\" string was not found", want); return 0; }
    uint8_t *step = NULL, *site = NULL; int n = 0;
    for (int k = 0; k < 8; k++) {
        uint8_t *lea = find_lea_to(s, k);
        if (!lea) break;
        for (uint8_t *q = lea - 0x14; q <= lea - 9; q++)
            if (q[0] == 0xE8 && q[5] == 0x84 && q[6] == 0xC0 && (q[7] == 0x75 || (q[7] == 0x0F && q[8] == 0x85))) {
                uint8_t *t = q + 5 + *(int32_t *)(q + 1);
                if (in_text(t) && (!step || t == step)) { if (!step) site = q; step = t; n++; }
                break;
            }
    }
    if (!step || n != 1) { logf_("vault: the move order's vault step was not found (%d calls before the string)", n); return 0; }
    int slotOk = 0;
    for (uint8_t *q = step; q < step + 0x60 && !slotOk; q++) if (q[0] == 0xFF && q[1] == 0x90 && *(uint32_t *)(q + 2) == g_vChassisSlot) slotOk = 1;
    uint8_t *holder = NULL, *anim = NULL, *hcall = NULL;
    for (uint8_t *q = step; q < step + 0x200 && !anim; q++) {
        if (q[0] != 0xE8 || q[5] != 0x48 || q[6] != 0x8B || q[7] != 0xC8 || q[8] != 0x4C || q[9] != 0x8D || q[10] != 0x44 || q[11] != 0x24) continue;
        if (q[13] != 0x48 || q[14] != 0x8B || q[15] != 0xD5 || q[16] != 0xE8 || q[21] != 0x84 || q[22] != 0xC0) continue;
        holder = q + 5 + *(int32_t *)(q + 1); anim = q + 21 + *(int32_t *)(q + 17); hcall = q;
    }
    if (!slotOk || !holder || !anim || !in_text(holder) || !in_text(anim)) {
        logf_("vault: the vault step exe+0x%llX is not the code expected (chassis slot %s, animation test %s)", EXE_OFF(step), slotOk ? "ok" : "not found", anim ? "found" : "not found");
        return 0;
    }
    if (holder[0] != 0x48 || holder[1] != 0x8B || holder[2] != 0x81 || holder[7] != 0x48 || holder[8] != 0x8B || holder[9] != 0x80 || holder[14] != 0xC3) {
        logf_("vault: the animation holder getter exe+0x%llX is not the code expected", EXE_OFF(holder)); return 0;
    }
    g_vHolderOff1 = *(uint32_t *)(holder + 3); g_vHolderOff2 = *(uint32_t *)(holder + 10);
    g_vAnimMove = (VAnimMoveFn)(void *)anim;
    g_vStepFn = step; g_vStepSite = site; g_vStepOrderEntOff = 0; g_vStepEntAdj = 0;
    /* the unit: lea rcx,[r-ADJ] (ADJ > 0) shortly before the holder call, r loaded just before with mov r,[order+OE] */
    for (uint8_t *q = hcall - 7; q > hcall - 0x20 && !g_vStepOrderEntOff; q--) {
        if (q[0] != 0x48 || q[1] != 0x8D || (q[2] & 0xC0) != 0x80 || ((q[2] >> 3) & 7) != 1 || (q[2] & 7) == 4 || *(int32_t *)(q + 3) >= 0) continue;
        for (uint8_t *m = q - 4; m > q - 0x14; m--)
            if (m[0] == 0x48 && m[1] == 0x8B && (m[2] & 0xC0) == 0x40 && ((m[2] >> 3) & 7) == (q[2] & 7) && (m[2] & 7) != 4) {
                g_vStepOrderEntOff = m[3]; g_vStepEntAdj = *(int32_t *)(q + 3); break;
            }
    }
    logf_("vault: move order vault step exe+0x%llX (call @ exe+0x%llX), animation holder [[unit+0x%X]+0x%X], forward-movement test exe+0x%llX; %s",
          EXE_OFF(step), EXE_OFF(site), g_vHolderOff1, g_vHolderOff2, EXE_OFF(anim), g_vStepOrderEntOff ? "unit = [order+OE] - ADJ, see below" : "unit of the order not found: no failure log");
    if (g_vStepOrderEntOff) logf_("vault: the order's unit = [order+0x%X] - 0x%X", g_vStepOrderEntOff, (unsigned)-g_vStepEntAdj);
    return 1;
}

static int find_vault(void)
{
    g_okVaultFind = 0;
    if (!find_vault_builder() || !find_vault_cost() || !find_vault_step()) return 0;
    return g_okVaultFind = 1;
}

#ifndef FX_TEST
static __attribute__((aligned(16))) uint8_t g_vaultPropTag[0x80];
static uint64_t g_vaultPropId;

/* element idx of an engine std::vector {begin, end} of `stride` bytes; NULL if the vector does not look right */
static const uint8_t *v_vec_at(uint8_t **vec, uint32_t stride, unsigned idx)
{
    const uint8_t *b = vec ? __atomic_load_n(&vec[0], __ATOMIC_RELAXED) : NULL, *e = vec ? __atomic_load_n(&vec[1], __ATOMIC_RELAXED) : NULL;
    if (!b || e <= b || !stride) return NULL;
    size_t bytes = (size_t)(e - b);
    if (bytes % stride || bytes / stride > 256 || bytes / stride <= idx) return NULL;          /* ids are one byte */
    return b + (size_t)idx * stride;
}
static int v_name_is(const uint8_t *elem, const char *want)                                  /* MsString name first */
{
    const MsString *s = (const MsString *)elem;
    size_t n = strlen(want);
    if (!s || s->size != n || s->cap < 15 || s->size > s->cap) return 0;
    return !memcmp(ms_cstr(s), want, n);
}

/* the borrowed profile's index: looked up by name once the profiles are loaded (they are empty when the dll starts),
   again if the vector moves. -1 = not there, or it has no {CanVault}. */
static int g_vBorrowIdx = -1;
static const uint8_t *g_vBorrowBegin;
static int vault_borrow(void)
{
    const uint8_t *b = __atomic_load_n(&g_vProfiles[0], __ATOMIC_RELAXED);
    if (!b) return -1;
    if (__atomic_load_n(&g_vBorrowBegin, __ATOMIC_ACQUIRE) == b) return __atomic_load_n(&g_vBorrowIdx, __ATOMIC_RELAXED);
    int idx = -1, canVault = 0;
    for (unsigned i = 0; i < 256; i++) {
        const uint8_t *p = v_vec_at(g_vProfiles, g_vProfStride, i);
        if (!p) break;
        if (v_name_is(p, g_vaultProfile)) { idx = (int)i; canVault = (*(const uint32_t *)(p + g_vProfFlagsOff) & V_PROF_CANVAULT) != 0; break; }
    }
    static int logged;
    if (idx < 0) { if (logged++ < 2) logf_("vault: pather profile \"%s\" (fauna_vault_profile) not found in PATHER.SET - no fauna vaults", g_vaultProfile); }
    else if (!canVault) { if (logged++ < 2) logf_("vault: pather profile \"%s\" has no {CanVault} - no fauna vaults (pick a profile with {CanVault}, e.g. \"human\")", g_vaultProfile); idx = -1; }
    else if (logged++ < 2) logf_("vault: vaultable obstacle types are judged for fauna as for pather profile \"%s\" (class %d)", g_vaultProfile, idx);
    __atomic_store_n(&g_vBorrowIdx, idx, __ATOMIC_RELAXED);
    __atomic_store_n(&g_vBorrowBegin, b, __ATOMIC_RELEASE);
    return idx;
}

/* the chassis' vault animation Tag (eChassisFoot: "getover_middle"); NULL if the chassis has none */
static void *vault_tag(const uint8_t *e)
{
    void *ch = *(void *const *)(e + g_vChassisOff);
    if (!ch || !*(void **)ch) return NULL;
    VChassisTagFn f = (VChassisTagFn)((void **)*(void **)ch)[g_vChassisSlot / 8];
    void *tag = f ? f(ch) : NULL;
    return tag && *(const uint64_t *)((const uint8_t *)tag + g_vTagSizeOff) ? tag : NULL;
}
static const char *vault_tag_name(void *tag, char *buf, size_t n)
{
    buf[0] = 0;
    const MsString *s = tag ? (const MsString *)((const uint8_t *)tag + g_vTagSizeOff - 0x10) : NULL;   /* the name: a std::string, size at +0x10 */
    if (s && s->size && s->size < n && s->size <= s->cap && s->cap >= 15) { memcpy(buf, ms_cstr(s), s->size); buf[s->size] = 0; }
    return buf;
}

/* Has this unit's chassis a vault animation that moves it forward? The vault step's own test (same function, same
   threshold). Yes-answers are cached per def (with its PropSig); a no is asked again next time - a model that is not
   loaded yet must not switch vaulting off for good. One engine call at a time from here (try-lock: busy = "not now"). */
#define VAULT_CACHE_N 32
static struct { uintptr_t def; PropSig sig; } g_vaultCache[VAULT_CACHE_N];
static int g_vaultBusy;
static int vault_anim_ok(const uint8_t *e)
{
    const uint8_t *def = *(const uint8_t *const *)(e + g_entDefOff);
    if (!def) return 0;
    unsigned h = (unsigned)(((uintptr_t)def >> 4) % VAULT_CACHE_N);
    PropSig sig = prop_sig(def);
    if (__atomic_load_n(&g_vaultCache[h].def, __ATOMIC_ACQUIRE) == (uintptr_t)def) { PropSig c = sig_load(&g_vaultCache[h].sig); if (sig_same(&c, &sig)) return 1; }
    void *tag = vault_tag(e);
    const uint8_t *a = *(const uint8_t *const *)(e + g_vHolderOff1);
    void *holder = a ? *(void *const *)(a + g_vHolderOff2) : NULL;
    if (!tag || !holder) return 0;
    if (__atomic_exchange_n(&g_vaultBusy, 1, __ATOMIC_ACQUIRE)) return 0;          /* the fill and its log line: one thread at a time */
    float v[3] = { 0.0f, 0.0f, 0.0f };
    uint8_t r = g_vAnimMove(holder, tag, v);
    float m2 = v[0] * v[0] + v[1] * v[1];
    int yes = r && m2 >= V_MIN_MOVE2;
    static const uint8_t *seen[24]; static int nseen;
    int fresh = 1;
    for (int i = 0; i < nseen; i++) if (seen[i] == def) { fresh = 0; break; }
    if (fresh && g_vaultLog && nseen < 24) {
        char nm[48]; seen[nseen++] = def;
        if (yes) logf_("vault: fauna %p (def %p) - vault animation \"%s\" moves it %.2f forward: it vaults", e, def, vault_tag_name(tag, nm, sizeof nm), (double)__builtin_sqrtf(m2));
        else logf_("vault: fauna %p (def %p) has {props \"%s\"} but its animation \"%s\" is %s - it does NOT vault (add a sequence named \"%s\" to its animations)",
                   e, def, g_vaultProp, vault_tag_name(tag, nm, sizeof nm), r ? "missing or does not move it forward" : "not readable", nm);
    }
    if (yes) {
        __atomic_store_n(&g_vaultCache[h].def, (uintptr_t)0, __ATOMIC_RELEASE);
        sig_store(&g_vaultCache[h].sig, &sig);
        __atomic_store_n(&g_vaultCache[h].def, (uintptr_t)def, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&g_vaultBusy, 0, __ATOMIC_RELEASE);
    return yes;
}

/* a fauna this module lets vault: the prop, a size prop 1..max, a vault animation that moves it */
static int vault_unit(const uint8_t *e, int *sizeOut)
{
    if (!is_fauna(e) || !def_has_prop(e, g_vaultPropId)) return 0;
    int s, nv, tk; def_size_info(e, &s, &nv, &tk);
    if (sizeOut) *sizeOut = s;
    if (!s || s > g_vaultMaxSize) {
        static int logged;
        if (g_vaultLog && logged < 8) { logged++; logf_("vault: fauna %p has {props \"%s\"} but %s - it does not vault", e, g_vaultProp,
                                                        s ? "is bigger than fauna_vault_max_size" : "no size prop (\"fauna_size1\"..)"); }
        return 0;
    }
    return vault_anim_ok(e);
}

/* 1. the ctx constructor's builder call */
static void fx_vault_build(void *ctx, void *ent)
{
    g_vBuildOrig(ctx, ent);
    if (!ctx || !ent) return;
    uint32_t *fl = (uint32_t *)((uint8_t *)ctx + g_vCtxFlagsOff);
    if (*fl & V_VAULT_BIT) return;                                           /* the engine already lets this one vault */
    int s = 0;
    if (!vault_unit((const uint8_t *)ent, &s) || vault_borrow() < 0) return;
    *fl |= V_VAULT_BIT;
    static int logged;
    if (g_vaultLog && logged < 8) { logged++; logf_("vault: path query of fauna %p (size %d) may vault", ent, s); }
}

/* 2. the obstacle cost: a marked ctx on a vaultable type is judged with the borrowed profile, on a copy */
static float fx_vault_cost(void *ctx, const float *dir, const uint8_t *obst)
{
    const uint8_t *c = (const uint8_t *)ctx;
    if (!c || !obst || !(*(const uint32_t *)(c + g_vCtxFlagsOff) & V_VAULT_BIT)) return g_vCostOrig(ctx, dir, obst);
    const uint8_t *prof = *(const uint8_t *const *)(c + g_vCtxProfOff);
    if (!prof || (*(const uint32_t *)(prof + g_vProfFlagsOff) & V_PROF_CANVAULT)) return g_vCostOrig(ctx, dir, obst);   /* not ours */
    unsigned id = obst[g_vObstIdOff];
    const uint8_t *type = id == 0xFF ? NULL : v_vec_at(g_vTypes, V_TYPE_SIZE, id);
    if (!type || !(type[g_vTypeFlagsOff] & V_TYPE_VAULT)) return g_vCostOrig(ctx, dir, obst);
    int bi = __atomic_load_n(&g_vBorrowIdx, __ATOMIC_RELAXED);
    const uint8_t *bp = bi >= 0 ? v_vec_at(g_vProfiles, g_vProfStride, (unsigned)bi) : NULL;
    if (!bp) return g_vCostOrig(ctx, dir, obst);
    __attribute__((aligned(16))) uint8_t copy[V_CTX_MAX];
    memcpy(copy, c, g_vCtxFlagsOff + 4);
    *(const uint8_t **)(copy + g_vCtxProfOff) = bp;
    copy[g_vCtxIdxOff] = (uint8_t)bi;
    float r = g_vCostOrig(copy, dir, obst);
    static int logged;
    if (g_vaultLog && logged < 12) {
        logged++;
        const MsString *tn = (const MsString *)type; char nm[48] = "";
        if (tn->size && tn->size < sizeof nm && tn->size <= tn->cap && tn->cap >= 15) { memcpy(nm, ms_cstr(tn), tn->size); nm[tn->size] = 0; }
        if (r < V_COST_BLOCKED) logf_("vault: fauna path crosses obstacle type %u \"%s\" (vaultable) - vault, cost %g", id, nm, (double)r);
        else logf_("vault: fauna path meets obstacle type %u \"%s\" (vaultable) - no vault here (angle over 45 degrees, or no cost for \"%s\")", id, nm, g_vaultProfile);
    }
    return r;
}

/* 3. diagnostics: a fauna whose vault step fails (its move order ends at the obstacle) */
static uint8_t fx_vault_step(void *order, void *link)
{
    uint8_t r = g_vStepOrig(order, link);
    if (!r && order && g_vStepOrderEntOff && g_vaultLog) {
        const uint8_t *p = *(const uint8_t *const *)((const uint8_t *)order + g_vStepOrderEntOff);
        const uint8_t *e = p ? p + g_vStepEntAdj : NULL;
        static int logged;
        if (e && logged < 16 && is_fauna(e)) {
            logged++; char nm[48];
            logf_("vault: fauna %p could not vault (animation \"%s\" missing or not moving) - the engine ends its move at the obstacle",
                  e, vault_tag_name(vault_tag(e), nm, sizeof nm));
        }
    }
    return r;
}

static int install_vault(void)
{
    if (!g_tagCtorCStr) { logf_("vault: no tag constructor"); return 0; }
    size_tags_init();
    g_tagCtorCStr(g_vaultPropTag, g_vaultProp); g_vaultPropId = TAG_ID(g_vaultPropTag);
    /* the cost hooks first: a marked ctx must never reach the engine's cost unwrapped */
    for (int i = 0; i < g_vCostSiteN; i++)
        if (!redirect_call(g_vCostSites[i], (void *)fx_vault_cost, (void **)&g_vCostOrig, "vault (obstacle cost)")) {
            for (int j = 0; j < i; j++) patch_call_rel32(g_vCostSites[j], g_vCostFn, "vault (obstacle cost, undo)");
            return 0;
        }
    if (!redirect_call(g_vBuildSite, (void *)fx_vault_build, (void **)&g_vBuildOrig, "vault (query builder)")) {
        for (int j = 0; j < g_vCostSiteN; j++) patch_call_rel32(g_vCostSites[j], g_vCostFn, "vault (obstacle cost, undo)");
        return 0;
    }
    g_okVaultStep = g_vStepSite && redirect_call(g_vStepSite, (void *)fx_vault_step, (void **)&g_vStepOrig, "vault (vault step log)");
    return 1;
}
#endif /* FX_TEST */
