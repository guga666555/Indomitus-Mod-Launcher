/* GEM Fauna - weapon choice trace (0.14.9, diagnostic: log only, changes nothing)
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 *
 * Why: a biovore (curved spore mortar + 5 m melee weapon, ai_prioritize_ranged) walks into melee, a stranglethorn carnifex
 * (direct-fire gun + claws) keeps its distance. No log showed which weapon the engine picks for a target, so this one does.
 *
 * Engine (editor 1.069 offsets; every address is found at startup, see find_weapon_trace):
 *   target evaluation exe+0x828240 (brain): approach range (brain +0x3D4) = -1, then per target record
 *     pick = exe+0x8294D0(brain, record, level, out, mode) and, when the target is beyond the picked weapon's range
 *     (exe+0x699EA0), approach range = that range: the unit walks to it.
 *   pick: per weapon record (brain +0x3B8..+0x3C0, stride 0x1B8, weapon at +8) the aim test exe+0x6AECD0(aimer = weapon
 *     +0xA8, target, out, 1): 7 = aimed, 3 = can aim (solve within the props' {aimingTolerance}), 6 = cannot -> the weapon
 *     is skipped for this target. The others are ranked by ammo.set; the record of the winner goes to out[0].
 *   aim test: context on its stack (ctx = rsp+0x40); its third call is the solve exe+0x6B10A0(ctx). After it:
 *     ctx +0x110 = the aim-type solution exists (aimer slot 17: for {aimtype curved} the high arc, 50..85 degrees),
 *     +0x111 = the bone chain solved, +0x112 = blocked, +0x118 = angle left between the barrel and the wanted direction
 *     (radians), compared with props +0x15E8 (the tolerance, radians). Aim type = props +0x1608 (aimer slot 21 getter).
 * Hooks (none of these sites is patched by GEM Melee / PenFilter / MeleeStance, which patch the aim test's CALL in the
 *   pick, the ammo matcher and the evaluation's range call):
 *   - the pick call in the evaluation (call redirect): the trace is armed for fauna only, one line per (unit, target)
 *     at most every 2 s, or at once when the picked weapon changes;
 *   - the aim test's entry (5-byte jmp): its real answer per weapon;
 *   - the solve call inside the aim test (call redirect): the four values above.
 * ini: fauna_weapon_trace=1 (default 0), fauna_weapon_trace_lines = most lines per run (default 600).
 */

static uint8_t *g_wtEval, *g_wtPickSite, *g_wtPick, *g_wtAim, *g_wtSolveSite, *g_wtAimTypeFn, *g_wtRangeFn;
static uint32_t o_wtApproach, o_wtBrainEnt, o_wtWlist, o_wtWstride, o_wtAimer, o_wtCtx, o_wtSol, o_wtErr, o_wtTol, o_wtProps;
static int g_wtAimTypeSlot = -1;

/* the pick call in the evaluation: 'mov rdx,r14 ; mov rcx,rsi ; call P' (all three 1.069 exes) */
static const uint8_t WT_PICK_CALL[] = { 0x49, 0x8B, 0xD6, 0x48, 0x8B, 0xCE, 0xE8 };

static int find_weapon_trace(void)
{
    /* 1. the evaluation: the only 'mov dword [rcx+A],-1.0' with A in 0x300..0x600 (the approach range) */
    uint8_t *hit = NULL; int n = 0;
    for (uint8_t *p = g_text.p; p + 10 <= g_text.p + g_text.n; p++)
        if (p[0] == 0xC7 && p[1] == 0x81 && p[6] == 0 && p[7] == 0 && p[8] == 0x80 && p[9] == 0xBF) {
            uint32_t a = *(uint32_t *)(p + 2);
            if (a >= 0x300 && a <= 0x600) { if (!n) { hit = p; o_wtApproach = a; } n++; }
        }
    if (n != 1) { logf_("weapon trace: target evaluation not found (%d candidates)", n); return 0; }
    uint32_t ev = func_of(hit);
    if (!ev) { logf_("weapon trace: target evaluation has no function entry"); return 0; }
    g_wtEval = g_base + ev;
    /* 2. the pick call, once in that function */
    n = 0;
    for (uint8_t *p = g_wtEval; p < g_wtEval + 0x800; p++)
        if (!memcmp(p, WT_PICK_CALL, sizeof WT_PICK_CALL) && func_of(p) == ev) { if (!n) g_wtPickSite = p + 6; n++; }
    if (n != 1) { logf_("weapon trace: pick call not found once in the evaluation (%d)", n); return 0; }
    g_wtPick = g_wtPickSite + 5 + *(int32_t *)(g_wtPickSite + 1);
    if (!in_text(g_wtPick) || func_of(g_wtPick) != (uint32_t)(g_wtPick - g_base)) {
        logf_("weapon trace: the pick call at exe+0x%llX is already redirected by another dll - not traced", EXE_OFF(g_wtPickSite));
        return 0;
    }
    /* 3. brain -> entity: 'mov rcx,[rsi+E]' followed within 12 bytes by 'movss xmm2,[rcx+0x74]' (the unit's position) */
    for (uint8_t *p = g_wtEval; p < g_wtEval + 0x800 && !o_wtBrainEnt; p++)
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x4E && p[3] >= 0x10 && p[3] < 0x80)
            for (int k = 4; k <= 12; k++)
                if (p[k] == 0xF3 && p[k + 1] == 0x0F && p[k + 2] == 0x10 && p[k + 3] == 0x51 && p[k + 4] == 0x74) { o_wtBrainEnt = p[3]; break; }
    /* 4. in the pick: the weapon records 'mov rdi,[r15+W] ... mov r12,[r15+W+8]', the stride 'add rdi,S' and the aimer
          'mov rcx,[rcx+A] ; call' */
    for (uint8_t *p = g_wtPick; p < g_wtPick + 0x140 && !o_wtWlist; p++)
        if (p[0] == 0x49 && p[1] == 0x8B && p[2] == 0xBF) {
            uint32_t w = *(uint32_t *)(p + 3);
            for (uint8_t *q = g_wtPick; q < g_wtPick + 0x140; q++)
                if (q[0] == 0x4D && q[1] == 0x8B && q[2] == 0xA7 && *(uint32_t *)(q + 3) == w + 8) { o_wtWlist = w; break; }
        }
    for (uint8_t *p = g_wtPick; p < g_wtPick + 0x500 && !o_wtWstride; p++)
        if (p[0] == 0x48 && p[1] == 0x81 && p[2] == 0xC7 && *(uint32_t *)(p + 3) >= 0x100 && *(uint32_t *)(p + 3) <= 0x400) o_wtWstride = *(uint32_t *)(p + 3);
    /* the aim test call: 'mov rcx,[rcx+A] ; call', with 'mov r9b,1' in the 20 bytes before and 'mov ebx,eax' after (the same
       test GEM Melee uses for that call site) */
    for (uint8_t *p = g_wtPick + 24; p < g_wtPick + 0x500 && !o_wtAimer; p++)
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x89 && p[7] == 0xE8 && *(uint32_t *)(p + 3) >= 0x40 && *(uint32_t *)(p + 3) < 0x200) {
            int r9 = 0, bx = 0;
            for (int k = 3; k <= 20; k++) if (p[-k] == 0x41 && p[-k + 1] == 0xB1 && p[-k + 2] == 0x01) r9 = 1;
            for (int k = 12; k <= 26; k++) if (p[k] == 0x8B && p[k + 1] == 0xD8) bx = 1;
            if (r9 && bx) o_wtAimer = *(uint32_t *)(p + 3);
        }
    if (!o_wtBrainEnt || !o_wtWlist || !o_wtWstride || !o_wtAimer) {
        logf_("weapon trace: pick layout not recognised (brain entity +0x%X, weapons +0x%X stride 0x%X, aimer +0x%X)", o_wtBrainEnt, o_wtWlist, o_wtWstride, o_wtAimer);
        return 0;
    }
    /* 5. the aim test, by its own code (the call to it in the pick is redirected by GEM Melee): 'cmp byte [rsp+F],0' and
          'cmp byte [rsp+F+2],0' 10 bytes apart, then 'movss xmm0,[rcx+T]', 'comiss xmm0,[rsp+F+8]', 'mov ebx,3', 'mov ebx,6' */
    n = 0;
    for (uint8_t *p = g_text.p; p + 0x60 <= g_text.p + g_text.n; p++) {
        if (p[0] != 0x80 || p[1] != 0xBC || p[2] != 0x24 || p[7] != 0) continue;
        uint32_t f = *(uint32_t *)(p + 3);
        if (f < 0x100 || f > 0x400 || p[10] != 0x80 || p[11] != 0xBC || p[12] != 0x24 || *(uint32_t *)(p + 13) != f + 2 || p[17] != 0) continue;
        uint32_t tol = 0; int cmpE = 0, b3 = 0, b6 = 0;
        for (uint8_t *q = p + 18; q < p + 0x50; q++) {
            if (q[0] == 0xF3 && q[1] == 0x0F && q[2] == 0x10 && q[3] == 0x81) tol = *(uint32_t *)(q + 4);
            if (q[0] == 0x0F && q[1] == 0x2F && q[2] == 0x84 && q[3] == 0x24 && *(uint32_t *)(q + 4) == f + 8) cmpE = 1;
            if (q[0] == 0xBB && *(uint32_t *)(q + 1) == 3) b3 = 1;
            if (q[0] == 0xBB && *(uint32_t *)(q + 1) == 6) b6 = 1;
        }
        if (!tol || !cmpE || !b3 || !b6) continue;
        uint32_t fn = func_of(p);
        if (!fn) continue;
        if (!n) { g_wtAim = g_base + fn; o_wtTol = tol; o_wtSol = f; o_wtErr = f + 8; }
        n++;
    }
    if (n != 1) { logf_("weapon trace: aim test not found once (%d)", n); return 0; }
    {   /* the pick's own call, when nobody redirected it yet, must reach the same function */
        uint8_t *c = NULL;
        for (uint8_t *p = g_wtPick; p < g_wtPick + 0x500 && !c; p++)
            if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x89 && *(uint32_t *)(p + 3) == o_wtAimer && p[7] == 0xE8) c = p + 7;
        uint8_t *t = c ? c + 5 + *(int32_t *)(c + 1) : NULL;
        if (c && in_text(t) && t != g_wtAim) { logf_("weapon trace: the pick calls exe+0x%llX, not the aim test found (exe+0x%llX)", EXE_OFF(t), EXE_OFF(g_wtAim)); return 0; }
    }
    /* 6. inside the aim test: the third call to a function entry is the solve; 'lea rcx,[rsp+X]' between the second and
          the third gives the context; 'mov rcx,[rax+P]' the weapon props; the weapon is at aimer +0x10 ('mov rdx,[rsi+0x10]') */
    {
        uint8_t *calls[3]; int k = 0;
        for (uint8_t *p = g_wtAim; p < g_wtAim + 0x120 && k < 3; p++)
            if (p[0] == 0xE8) {
                uint8_t *t = p + 5 + *(int32_t *)(p + 1);
                if (in_text(t) && func_of(t) == (uint32_t)(t - g_base)) { calls[k++] = p; p += 4; }
            }
        if (k < 3) { logf_("weapon trace: aim test calls not recognised"); return 0; }
        g_wtSolveSite = calls[2];
        for (uint8_t *p = calls[1] + 5; p < calls[2]; p++)
            if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x4C && p[3] == 0x24) { o_wtCtx = p[4]; break; }
        int wOff = 0;
        for (uint8_t *p = g_wtAim; p < g_wtAim + 0x60; p++) if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x56 && p[3] == 0x10) wOff = 1;
        for (uint8_t *p = g_wtAim; p < g_wtAim + 0x140 && !o_wtProps; p++)     /* 'mov rcx,[rax+P]' then, within 16 bytes, the tolerance read */
            if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x88 && *(uint32_t *)(p + 3) >= 0x40 && *(uint32_t *)(p + 3) < 0x200)
                for (uint8_t *q = p + 7; q < p + 23; q++)
                    if (q[0] == 0xF3 && q[1] == 0x0F && q[2] == 0x10 && q[3] == 0x81 && *(uint32_t *)(q + 4) == o_wtTol) { o_wtProps = *(uint32_t *)(p + 3); break; }
        if (!o_wtCtx || o_wtCtx >= o_wtSol || !wOff || !o_wtProps) {
            logf_("weapon trace: aim test layout not recognised (context rsp+0x%X, weapon at aimer +0x10 %s, props +0x%X)", o_wtCtx, wOff ? "yes" : "no", o_wtProps);
            return 0;
        }
        o_wtSol -= o_wtCtx; o_wtErr -= o_wtCtx;
        uint8_t *st = g_wtSolveSite + 5 + *(int32_t *)(g_wtSolveSite + 1);
        if (!in_text(st)) { logf_("weapon trace: the solve call at exe+0x%llX is already redirected by another dll", EXE_OFF(g_wtSolveSite)); return 0; }
    }
    /* 7. optional: the aim type getter (aimer slot: mov rax,[rcx+0x10] ; mov rax,[rax+P] ; mov eax,[rax+T] ; ret) and its slot in
          the bullet aimer's vtable; the weapon range getter (the evaluation's 'mov rcx,rdi ; call R' before 'movaps xmm6,xmm0') */
    for (uint8_t *p = g_text.p; p + 18 <= g_text.p + g_text.n && !g_wtAimTypeFn; p++)
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x41 && p[3] == 0x10 && p[4] == 0x48 && p[5] == 0x8B && p[6] == 0x80 &&
            *(uint32_t *)(p + 7) == o_wtProps && p[11] == 0x8B && p[12] == 0x80 && p[17] == 0xC3) g_wtAimTypeFn = p;
    void **vt = g_wtAimTypeFn ? find_vtable_rtti(".?AVeBulletAimer@Weapon@Actor@@") : NULL;
    for (int i = 0; vt && i < 48; i++) if (vt[i] == (void *)g_wtAimTypeFn) { g_wtAimTypeSlot = i; break; }
    for (uint8_t *q = g_wtEval; q < g_wtEval + 0x800 && !g_wtRangeFn; q++) {
        if (q[0] != 0x48 || q[1] != 0x8B || q[2] != 0xCF || q[3] != 0xE8) continue;
        int a = q[8] == 0x48 && q[9] == 0x8B && q[10] == 0x4E && q[12] == 0x0F && q[13] == 0x28 && q[14] == 0xF0;
        int b = q[8] == 0x0F && q[9] == 0x28 && q[10] == 0xF0 && q[11] == 0x48 && q[12] == 0x8B && q[13] == 0x4E;
        uint8_t *t = q + 8 + *(int32_t *)(q + 4);
        if ((a || b) && in_text(t)) g_wtRangeFn = t;
    }
    logf_("weapon trace: evaluation exe+0x%llX (approach range brain +0x%X, brain -> unit +0x%X), pick call exe+0x%llX -> exe+0x%llX "
          "(weapons brain +0x%X, stride 0x%X, aimer +0x%X); aim test exe+0x%llX (props +0x%X, tolerance +0x%X), solve call exe+0x%llX "
          "(context rsp+0x%X: solution +0x%X, error +0x%X); aim type getter %s slot %d; range getter %s",
          EXE_OFF(g_wtEval), o_wtApproach, o_wtBrainEnt, EXE_OFF(g_wtPickSite), EXE_OFF(g_wtPick), o_wtWlist, o_wtWstride, o_wtAimer,
          EXE_OFF(g_wtAim), o_wtProps, o_wtTol, EXE_OFF(g_wtSolveSite), o_wtCtx, o_wtSol, o_wtErr,
          g_wtAimTypeFn ? "found" : "not found", g_wtAimTypeSlot, g_wtRangeFn ? "found" : "not found (another dll redirected that call - no ranges in the lines)");
    return 1;
}

#ifndef FX_TEST
static int g_wantWeaponTrace, g_wtMaxLines = 600;
static volatile LONG g_wtLines;
typedef uint64_t (*WtPickFn)(void *brain, void *rec, uint64_t level, void **out, uint64_t mode);
typedef uint64_t (*WtAimFn)(void *aimer, void *target, void *out, uint64_t flag);
typedef uint64_t (*WtSolveFn)(uint8_t *ctx);
typedef int (*WtAimTypeFn)(void *aimer);
typedef float (*WtRangeFn)(void *weapon);
static WtPickFn g_wtPickOrig;
static WtAimFn g_wtAimOrig;
static WtSolveFn g_wtSolveOrig;

#define WT_MAXW 8
typedef struct { uint8_t *w; uint32_t ans; int solved; uint8_t sol, chain, blk; float err; } WtAim;
static _Thread_local int t_wtOn, t_wtN;
static _Thread_local WtAim t_wtA[WT_MAXW];
static _Thread_local int t_wtSolved; static _Thread_local uint8_t t_wtSol, t_wtChain, t_wtBlk; static _Thread_local float t_wtErr;

static uint64_t wt_solve(uint8_t *ctx)
{
    uint64_t r = g_wtSolveOrig(ctx);
    if (t_wtOn && ctx) { t_wtSolved = 1; t_wtSol = ctx[o_wtSol]; t_wtChain = ctx[o_wtSol + 1]; t_wtBlk = ctx[o_wtSol + 2]; t_wtErr = *(float *)(ctx + o_wtErr); }
    return r;
}

static uint64_t wt_aim(void *aimer, void *target, void *out, uint64_t flag)
{
    if (!t_wtOn) return g_wtAimOrig(aimer, target, out, flag);
    t_wtSolved = 0;
    uint64_t r = g_wtAimOrig(aimer, target, out, flag);
    if (t_wtN < WT_MAXW) {
        WtAim *a = &t_wtA[t_wtN++];
        a->w = aimer ? *(uint8_t **)((uint8_t *)aimer + 0x10) : NULL; a->ans = (uint32_t)r; a->solved = t_wtSolved;
        a->sol = t_wtSol; a->chain = t_wtChain; a->blk = t_wtBlk; a->err = t_wtErr;
    }
    return r;
}

/* one line per (unit, target) every 2 s, or at once when the picked weapon changes */
#define WT_PAIRS 64
static struct { void *e, *t; uint64_t ms; void *picked; } g_wtPair[WT_PAIRS];
static CRITICAL_SECTION g_wtCs;
static int wt_should_log(void *e, void *t, void *picked)
{
    uint64_t now = GetTickCount64(); int log = 0;
    EnterCriticalSection(&g_wtCs);
    unsigned h = (unsigned)((((uintptr_t)e >> 4) ^ ((uintptr_t)t >> 3)) % WT_PAIRS);
    if (g_wtPair[h].e != e || g_wtPair[h].t != t || g_wtPair[h].picked != picked || now - g_wtPair[h].ms >= 2000) {
        g_wtPair[h].e = e; g_wtPair[h].t = t; g_wtPair[h].picked = picked; g_wtPair[h].ms = now; log = 1;
    }
    LeaveCriticalSection(&g_wtCs);
    return log;
}

static const char *wt_aimtype(uint8_t *w)
{
    if (g_wtAimTypeSlot < 0 || !w) return "?";
    void *aimer = *(void **)(w + o_wtAimer);
    if (!aimer || (*(void ***)aimer)[g_wtAimTypeSlot] != (void *)g_wtAimTypeFn) return "-";
    int t = ((WtAimTypeFn)g_wtAimTypeFn)(aimer);
    return t == 0 ? "direct" : t == 1 ? "curved" : t == 2 ? "adaptive" : t == 3 ? "nocurve" : "?";
}

static uint64_t wt_pick(void *brain, void *rec, uint64_t level, void **out, uint64_t mode)
{
    uint8_t *e = brain ? *(uint8_t **)((uint8_t *)brain + o_wtBrainEnt) : NULL;
    if (!e || !rec || !out || g_wtLines >= g_wtMaxLines || !is_fauna(e)) return g_wtPickOrig(brain, rec, level, out, mode);
    t_wtOn = 1; t_wtN = 0;
    uint64_t r = g_wtPickOrig(brain, rec, level, out, mode);
    t_wtOn = 0;
    uint8_t *t = *(uint8_t **)((uint8_t *)rec + 0x18), *pickedRec = out[0];
    uint8_t *picked = pickedRec ? *(uint8_t **)(pickedRec + 8) : NULL;
    if (!wt_should_log(e, t, picked)) return r;
    LONG line = InterlockedIncrement(&g_wtLines);
    if (line > g_wtMaxLines) return r;
    const float *p = (const float *)(e + 0x74), *q = (const float *)((uint8_t *)rec + 0x28);
    float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2], d = __builtin_sqrtf(dx * dx + dy * dy + dz * dz) / 20.0f;
    char buf[1400]; int o = 0;
    o += snprintf(buf + o, sizeof buf - o, "weapon pick: fauna %p (id 0x%X) vs %s %p (id 0x%X) %.1f m (mode %u, found %u):", (void *)e, *(uint32_t *)(e + 0xC0),
                  !t ? "target" : (t[ENT_FLAGS] & 4) ? "soldier" : is_fauna(t) ? "fauna" : (t[ENT_FLAGS] & 2) ? "vehicle" : "object",
                  (void *)t, t ? *(uint32_t *)(t + 0xC0) : 0, d, (unsigned)mode, (unsigned)(r & 0xFF));
    uint8_t *b = *(uint8_t **)((uint8_t *)brain + o_wtWlist), *en = *(uint8_t **)((uint8_t *)brain + o_wtWlist + 8);
    int wi = 0, pi = -1; float prng = -1.0f;
    for (uint8_t *x = b; b && x + o_wtWstride <= en && wi < WT_MAXW && o < (int)sizeof buf - 200; x += o_wtWstride, wi++) {
        uint8_t *w = *(uint8_t **)(x + 8);
        float rng = g_wtRangeFn && w ? ((WtRangeFn)g_wtRangeFn)(w) / 20.0f : -1.0f;
        if (x == pickedRec) { pi = wi; prng = rng; }
        o += snprintf(buf + o, sizeof buf - o, " [w%d %s", wi, wt_aimtype(w));
        if (rng >= 0) o += snprintf(buf + o, sizeof buf - o, " %.0f m", rng);
        if (x[0]) o += snprintf(buf + o, sizeof buf - o, ": record off]");
        else {
            const WtAim *a = NULL;
            for (int k = 0; k < t_wtN; k++) if (t_wtA[k].w == w) a = &t_wtA[k];
            if (!a) o += snprintf(buf + o, sizeof buf - o, ": not aim-tested]");
            else {
                uint8_t *props = *(uint8_t **)(w + o_wtProps);
                float tol = props ? *(float *)(props + o_wtTol) * 57.29578f : -1.0f;
                o += snprintf(buf + o, sizeof buf - o, ": aim %u%s", a->ans, a->ans == 7 ? " aimed" : a->ans == 3 ? " can aim" : a->ans == 6 ? " CANNOT aim" : "");
                if (a->solved) o += snprintf(buf + o, sizeof buf - o, " (solution %u, bones %u, blocked %u, off %.1f deg, tolerance %.1f)]", a->sol, a->chain, a->blk, a->err * 57.29578f, tol);
                else o += snprintf(buf + o, sizeof buf - o, " (no solve)]");
            }
        }
    }
    if (pi >= 0) o += snprintf(buf + o, sizeof buf - o, " -> picked w%d%s", pi, prng >= 0 && d >= prng ? " (beyond its range: the unit walks in)" : "");
    else o += snprintf(buf + o, sizeof buf - o, " -> no weapon picked");
    logf_("%s", buf);
    if (line == g_wtMaxLines) logf_("weapon trace: %d lines written - no more (ini fauna_weapon_trace_lines)", g_wtMaxLines);
    return r;
}

static int install_weapon_trace(void)
{
    InitializeCriticalSection(&g_wtCs);
    if (!redirect_call(g_wtSolveSite, (void *)wt_solve, (void **)&g_wtSolveOrig, "weapon trace (solve call)")) return 0;
    if (!install_jmp5(g_wtAim, (void *)wt_aim, (void **)&g_wtAimOrig, "weapon trace (aim test)")) return 0;
    return redirect_call(g_wtPickSite, (void *)wt_pick, (void **)&g_wtPickOrig, "weapon trace (pick call)");
}
#endif /* FX_TEST */
