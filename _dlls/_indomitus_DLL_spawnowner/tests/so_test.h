/* offline test (Linux, x86-64): maps the real exe at its own base, runs the finders, patches the image and runs the engine's
 * real word parser, SourceOf, record copy / ctor and dynamic_cast through the hooks. Only the text reader, the script error call,
 * the entity create and the "fill from a unit" name lookup are stand-ins. */
#include <sys/mman.h>
#define PASS(c, name) do { int ok_ = !!(c); printf("  %-74s %s\n", name, ok_ ? "ok" : "FAIL"); if (!ok_) bad++; } while (0)
static int bad;
typedef struct { uint64_t w[4]; } str_t;
static void sset(str_t *s, const char *z) { memset(s, 0, sizeof *s); s->w[2] = strlen(z); s->w[3] = 15; memcpy(s, z, s->w[2]); }
static const char **T; static int f_errs, f_tails, f_axis; static str_t f_s;       /* tokens: a leading ' = quoted string */
static MS uint64_t fk_name(void *r, str_t *o) { (void)r; sset(o, *T + 1); T++; return 0; }
static MS uint64_t fk_peek(void *r, int k, int x) { (void)r; (void)x; if (!*T) return 0; return k == 3 ? **T == '\'' : k == 1 ? **T != '\'' : 0; }
static MS str_t *fk_word(void *r, int f) { (void)r; (void)f; sset(&f_s, *T); T++; return &f_s; }
static MS str_t *fk_quoted(void *r) { (void)r; sset(&f_s, *T + 1); T++; return &f_s; }
static MS uint64_t fk_nop(void) { return 0; }
static MS uint64_t fk_axis(void *a, void *r) { (void)a; (void)r; if (*T && strlen(*T) == 1 && **T >= 'x' && **T <= 'z') { T++; f_axis++; } return 0; }
static MS uint64_t fk_tail(void) { f_tails++; return 0; }
static MS uint64_t fk_err(const char *f, uint64_t l, const char *t, uint64_t c) { (void)f; (void)l; if (!strcmp(t, "invalid parameter") && (uint32_t)c == 0xBAD0001) f_errs++; return 0; }
static MS uint64_t fk_imp(void) { return 1; }
static MS void fk_fill(uint8_t *r, uint8_t *a) { if (!a) { r[0x10] = 0xFF; return; } r[0x10] = a[OFF_PLAYER]; memcpy(r + 0x80, "unit", 5); r[0x90] = 4; }
static int f_dtors; static MS void *fk_dtor(void *s, uint64_t f) { (void)f; f_dtors++; return s; }
static uint8_t *B;
static void jmpto(uint32_t rva, const void *f) { put_abs(B + rva, f); }

static uint8_t *load(const char *path)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    uint8_t *d = malloc(n); if (fread(d, 1, n, f) != (size_t)n) return NULL; fclose(f);
    uint8_t *nt = d + rd32(d + 0x3C); uint32_t sz = rd32(nt + 0x50); uint64_t pref; memcpy(&pref, nt + 0x30, 8);
    uint8_t *m = mmap((void *)pref, sz, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (m != (uint8_t *)pref) return NULL;
    memcpy(m, d, rd32(nt + 0x54));
    int k = nt[6]; uint8_t *s = nt + 0x18 + (nt[0x14] | nt[0x15] << 8);
    for (int i = 0; i < k; i++, s += 40) memcpy(m + rd32(s + 12), d + rd32(s + 20), rd32(s + 16) < rd32(s + 8) ? rd32(s + 16) : rd32(s + 8));
    uint8_t *id = m + rd32(nt + 0x18 + 0x78);                       /* every import -> a stub that returns 1 */
    for (; rd32(id + 12); id += 20) for (uint64_t *t = (uint64_t *)(m + rd32(id + 16)); *t; t++) *t = (uint64_t)(uintptr_t)fk_imp;
    free(d); return m;
}
/* fake entities */
typedef struct { uint8_t b[0x1400]; } ent_t;
static uint8_t g_blk0[0x40]; static uint8_t g_nolink[0x80]; static uint32_t g_id = 0x100;
static ent_t *ent(uint32_t kind, int player) { ent_t *e = calloc(1, sizeof *e); *(uint32_t *)(e->b + OFF_KIND) = kind; e->b[OFF_PLAYER] = (uint8_t)player;
    *(uint32_t *)(e->b + OFF_ID) = g_id++; *(void **)(e->b + OFF_EXT) = g_blk0; *(void **)(e->b + OFF_LINK) = g_nolink; *(void **)(e->b + OFF_DEF) = g_nolink; return e; }
static void hold(ent_t *e, ent_t *h) { uint8_t *l = calloc(1, 0x80); *(void **)(l + 8) = h; *(void **)(e->b + OFF_LINK) = l; }
static uint8_t *stuff(ent_t *e) { uint8_t *k = calloc(1, 0x40), *x = calloc(1, 0x200); *(void **)(k + 0x20) = x; *(const void **)x = g_stuffVt; static uint8_t item[0x80], idef[0x1400]; *(void **)(item + 0x40) = idef;
    *(void **)(x + EXT_ITEM) = item; *(void **)(e->b + OFF_EXT) = k; e_ctor(x + EXT_REC); return x; }
static ent_t *f_new; static void *f_act2; static void **f_ctx2; static ent_t *f_new2;
static MS uint8_t *fk_create(uint8_t *d) { (void)d; return f_new ? f_new->b : NULL; }
static MS uint64_t fk_exec(void *self, void **ctx, void *c, void *d)
{
    (void)self; (void)ctx; (void)c; (void)d;
    if (f_act2) { void *a = f_act2; ent_t *n = f_new; f_act2 = NULL; f_new = f_new2; hk_exec(a, f_ctx2, 0, 0); f_new = n; }   /* nested spawn first */
    hk_create(NULL); return 0;
}
static int who(ent_t *e) { uint8_t rec[REC_SIZE] __attribute__((aligned(16))); e_ctor(rec); ((source_fn)(o_source ? (void *)hk_source : 0))(rec, e->b); int p = rec[0x10]; return p; }
static void spawn(void *act, ent_t *self, ent_t *e) { void *ctx[64] = { self ? self->b : NULL }; f_new = e; hk_exec(act, ctx, 0, 0); }

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int which = argc > 2 ? atoi(argv[2]) : 0;
    /* calls of the word parser in each exe: name, peek, quoted, axis, tail, tag from string / assign / dtor, string free */
    static const uint32_t R[3][9] = {
        { 0x687050, 0x67EE50, 0x67F3A0, 0x769270, 0x767EC0, 0x564F30, 0x565020, 0x565010, 0xDA1E38 },
        { 0x4F4DF0, 0x4EC6C0, 0x4ECC20, 0x5DEA60, 0x5DD500, 0x3E45E0, 0x3E46F0, 0x3E46E0, 0xB8FE6C },
        { 0x49A860, 0x492660, 0x492BB0, 0x57C5B0, 0x57B200, 0x37D5A0, 0x37D690, 0x37D680, 0xAE4360 } };
    B = load(argv[1]); if (!B) { puts("load failed"); return 2; }
    printf("%s\n", argv[1]);
    static sites_t s; const char *err = find_all(B, &s);
    if (err) { printf("  FAIL finder: %s\n", err); return 1; }
#define V(p) (unsigned)((uint8_t *)(p) - B)
    printf("  Read %X Execute %X | word call %X -> %X, error call %X -> %X, create call %X -> %X\n  source %X copy %X fill %X ctor %X stuff vt %X\n",
           V(s.read), V(s.exec), V(s.wordsite), V(s.word), V(s.errsite), V(s.err), V(s.createsite), V(s.create), V(s.source), V(s.copy), V(s.fill), V(s.ctor), V(s.stuff));
    uint8_t *page = mmap(B - 0x100000, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    patch(&s, page);
    PASS(calltgt(s.wordsite) == page && calltgt(s.errsite) == page + 0x10 && calltgt(s.createsite) == page + 0x20 && calltgt(s.source) == page + 0x30, "call sites and entry point at the stubs");
    { sites_t t; PASS(find_all(B, &t) != NULL, "a second install on the same exe is refused"); }
    /* 1. real SourceOf / copy / ctor / dynamic_cast */
    jmpto(V(s.fill), fk_fill);
    ent_t *man = ent(7, 2), *gun = ent(1, 0xFF), *tank = ent(3, 5), *ctc = ent(3, 0xFF), *flame = ent(1, 0xFF), *blood = ent(1, 0xFF), *rock = ent(1, 0xFF);
    uint8_t *cx = stuff(ctc); uint8_t *gx = stuff(gun); hold(gun, man);
    gx[EXT_REC + 0x10] = 9;                                         /* a gun someone else once dropped */
    static uint8_t A1[0x120], A2[0x120], A3[0x120]; sset((str_t *)(A1 + 0x50), "melee"); sset((str_t *)(A2 + 0x50), "flame"); sset((str_t *)(A3 + 0x50), "blood");
    PASS(who(man) == 2, "vanilla: a unit touching something is its own source");
    PASS(who(ctc) == 0xFF, "vanilla: a contactor has no owner (world crush)");
    o_exec = fk_exec; o_create = fk_create;
    mark_set(A1); mark_set(A2);
    spawn(A1, man, ctc);   PASS(who(ctc) == 2 && cx[EXT_REC + 0x10] == 2, "melee contactor with owner: the soldier's (item slot)");
    spawn(A2, gun, flame); PASS(who(flame) == 2, "flame piece fired from the gun's script: the gun's holder (table)");
    spawn(A3, man, blood); PASS(who(blood) == 0xFF, "spawn without the word: nobody");
    ent_t *f2 = ent(1, 0xFF); spawn(A2, tank, f2); PASS(who(f2) == 5, "vehicle flamer: the vehicle");
    ent_t *c2 = ent(1, 0xFF); spawn(A2, ctc, c2); PASS(who(c2) == 2, "owned contactor spawning with owner: passes the soldier on");
    ent_t *c3 = ent(1, 0xFF); spawn(A3, ctc, c3); PASS(who(c3) == 0xFF, "owned contactor spawning without owner: nobody");
    ent_t *c4 = ent(1, 0xFF); spawn(A2, flame, c4); PASS(who(c4) == 2, "owned flame spawning with owner: passes the soldier on");
    ent_t *c5 = ent(1, 0xFF); spawn(A2, rock, c5); PASS(who(c5) == 0xFF, "scenery spawning with owner: nobody, no crash");
    spawn(A2, NULL, c5); PASS(who(c5) == 0xFF, "no script entity: nobody, no crash");
    spawn(A3, man, flame); PASS(who(flame) == 0xFF, "entity address and id reused by an unowned spawn: old owner gone");
    { ent_t *n1 = ent(1, 0xFF), *n2 = ent(1, 0xFF); void *cc[64] = { man->b }; f_act2 = A3; f_ctx2 = cc; f_new2 = n2; spawn(A2, tank, n1);
      PASS(who(n1) == 5 && who(n2) == 0xFF, "a plain spawn inside an owned one: outer owned, inner not"); }
    { ent_t *n1 = ent(1, 0xFF), *n2 = ent(1, 0xFF); void *cc[64] = { man->b }; f_act2 = A2; f_ctx2 = cc; f_new2 = n2; spawn(A3, tank, n1);
      PASS(who(n1) == 0xFF && who(n2) == 2, "an owned spawn inside a plain one: inner owned, outer not"); }
    { ent_t *np = ent(0, 0xFF); *(void **)(np->b + OFF_EXT) = (void *)0x10; spawn(A2, man, np); PASS(own_get(np->b) == NULL, "non-physical entity (pure effect): skipped"); }
    f_new = NULL; { void *cc[64] = { man->b }; hk_exec(A2, cc, 0, 0); } PASS(1, "engine created nothing: no crash");
    { int lg = cfg_log; cfg_log = 0; ent_t *first = ent(1, 0xFF), *last = NULL; spawn(A2, man, first); int ok = who(first) == 2;
      for (int i = 0; i < 20000; i++) { ent_t *n = i % 2 ? ent(1, 0xFF) : last ? last : ent(1, 0xFF); spawn(A2, i & 4 ? man : tank, n); if (who(n) != (i & 4 ? 2 : 5)) ok = 0; last = n; }
      PASS(ok && who(first) == 0xFF, "20000 owned pieces: newest always right, oldest forgotten"); cfg_log = lg; }
    { /* the mark list against a plain model: random add / remove over addresses 0x10 and 0x170 apart */
      enum { M = 60000 }; static uint8_t in[M]; uint8_t *mem = calloc(M, 0x170); uint32_t n0 = g_marks, cnt = 0, x = 12345; int ok = 1;
      for (int i = 0; i < 3000000; i++) { x = x * 1664525u + 1013904223u; uint32_t k = (x >> 8) % M; void *a = mem + (size_t)k * (k & 1 ? 0x170 : 0x10) + (k & 1 ? 0 : 8 * 0);
        if (!(k & 1) && k * 0x10 % 0x170 == 0) continue;                                  /* would share an address with an odd one */
        if ((x >> 3) & 1) { ok &= mark_set(a); cnt += !in[k]; in[k] = 1; } else { mark_clear(a); cnt -= in[k]; in[k] = 0; }
        if (!(i & 63)) ok &= (mark_find(a) >= 0) == in[k] && g_marks == n0 + cnt; }
      for (uint32_t k = 0; k < M; k++) { if (!(k & 1) && k * 0x10 % 0x170 == 0) continue; void *a = mem + (size_t)k * (k & 1 ? 0x170 : 0x10); ok &= (mark_find(a) >= 0) == in[k]; mark_clear(a); }
      PASS(ok && g_marks == n0 && mark_find(A1) >= 0 && mark_find(A2) >= 0, "mark list = model over 3000000 random adds / removes"); free(mem); }
    /* 2. the engine's real word loop, fed by a stand-in text reader */
    const uint32_t *r = R[which];
    jmpto(r[0], fk_name); jmpto(r[1], fk_peek); jmpto(r[2], fk_quoted); jmpto(r[3], fk_axis); jmpto(r[4], fk_tail);
    jmpto(r[5], fk_nop); jmpto(r[6], fk_nop); jmpto(r[7], fk_nop); jmpto(r[8], fk_nop); jmpto(V(s.word), fk_word); jmpto(V(s.err), fk_err);
    static uint8_t act[0x200];
#define P(name, want_mark, want_err, chk, ...) do { const char *tk[] = { __VA_ARGS__, NULL }; T = tk; memset(act, 0, sizeof act); f_errs = f_tails = 0; \
        hk_read(act, act, 0, 0); PASS((mark_find(act) >= 0) == want_mark && f_errs == want_err && f_tails == 1 && !*T && (chk), name); } while (0)
    P("parse \"m\" \"bone\" x owner", 1, 0, 1, "'m", "'bone", "x", "owner");
    P("parse \"m\" \"bone\" x  (same action read again: mark cleared)", 0, 0, 1, "'m", "'bone", "x");
    P("parse \"m\" \"bone\" owner", 1, 0, 1, "'m", "'bone", "owner");
    P("parse \"m\" owner", 1, 0, 1, "'m", "owner");
    P("parse \"m\" \"bone\" x no_position owner local", 1, 0, act[0x41] == 0 && act[0x48] == 1, "'m", "'bone", "x", "no_position", "owner", "local");
    P("parse \"m\" owner dir_velocity", 1, 0, act[0x44] == 1, "'m", "owner", "dir_velocity");
    P("parse \"m\" \"bone\" x bogus: still a script error", 0, 1, 1, "'m", "'bone", "x", "bogus");
    P("parse \"m\" owner bogus: owned, and still one error", 1, 1, 1, "'m", "owner", "bogus");
    P("parse \"m\" owners: not the word", 0, 1, 1, "'m", "owners");
    { static const int N[2] = { 23868, 200000 };
      for (int q = 0; q < 2; q++) { int n = N[q], got = 0; uint8_t *pool = calloc(n, 0x170); f_errs = 0;
        for (int i = 0; i < n; i++) { const char *tk[] = { "'m", "'bone", "x", "owner", NULL }; T = tk; hk_read(pool + (size_t)i * 0x170, pool, 0, 0); }
        for (int i = 0; i < n; i++) got += mark_find(pool + (size_t)i * 0x170) >= 0;
        char nm[96]; snprintf(nm, sizeof nm, "%d owner spawns read by the engine: %d owned, %d not", n, got, n - got); PASS(got == n, nm);
        o_dtor = fk_dtor; for (int i = 0; i < n; i++) hk_dtor(pool + (size_t)i * 0x170, 0);
        PASS(g_marks == 2 && f_dtors == n, "  scripts unloaded (engine deletes them): list back to what it was"); f_dtors = 0;
        free(pool); }
      uint32_t cap = g_markCap; int ok = 1; uint8_t *pool = calloc(23868, 0x170);          /* 50 map loads, every other one without the word */
      for (int r = 0; r < 50; r++) { for (int i = 0; i < 23868; i++) { const char *t1[] = { "'m", "'bone", "x", "owner", NULL }, *t2[] = { "'m", "'bone", "x", NULL }; T = r & 1 ? t2 : t1; hk_read(pool + (size_t)i * 0x170, pool, 0, 0); }
        ok &= g_marks == (r & 1 ? 2u : 23870u); if (!(r & 1) && r % 4 == 0) for (int i = 0; i < 23868; i++) hk_dtor(pool + (size_t)i * 0x170, 1); }
      PASS(ok && g_markCap == cap, "50 script loads on the same addresses: exact, list does not grow"); free(pool); }
    printf(bad ? "SOME FAILED\n" : "ALL OK\n");
    return bad != 0;
}
