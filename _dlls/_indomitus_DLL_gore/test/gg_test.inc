/* offline test
   gg_test                 the shape, the rules and the ini reader
   gg_test <exe>           the finder on that exe mapped from disk, then the patch on the copy, then no second find */
static int t_bad;
static void ok(int c, const char *w) { printf("  %-78s %s\n", w, c ? "OK" : "FAIL"); if (!c) t_bad = 1; }
static double det(const double *m) { return m[0]*(m[4]*m[8]-m[5]*m[7]) - m[1]*(m[3]*m[8]-m[5]*m[6]) + m[2]*(m[3]*m[7]-m[4]*m[6]); }

typedef struct { __attribute__((aligned(16))) uint8_t b[0x200]; } TBone;
static int t_calls; static uint8_t *t_order[16];
static void t_setlocal(uint8_t *b, const double *m, char q)
{
    (void)q; if (t_calls < 16) t_order[t_calls] = b;
    t_calls++;
    if (*(uint16_t *)(b + B_FLAGS) & 4) memcpy(b + B_LOCALD, m, 96);
}
static void t_bone(TBone *b, const char *name, double x, double y, double z, uint8_t **kids, int n)
{
    memset(b, 0, sizeof *b); *(uint16_t *)(b->b + B_FLAGS) = 4;
    double L[12] = { 0.6, 0.8, 0, -0.8, 0.6, 0, 0, 0, 1, x, y, z }; memcpy(b->b + B_LOCALD, L, 96);
    MsString *s = (MsString *)(b->b + B_NAME); s->size = strlen(name); s->cap = 15;
    if (s->size > 15) { s->u.ptr = (char *)name; s->cap = s->size; } else memcpy(s->u.buf, name, s->size + 1);
    uint8_t **e = kids + n; memcpy(b->b + B_KIDS, &kids, 8); memcpy(b->b + B_KIDSE, &e, 8);
}
static uint8_t *map_file(const char *path)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *raw = malloc((size_t)sz); size_t got = fread(raw, 1, (size_t)sz, f); fclose(f);
    if (got != (size_t)sz) return NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(raw + ((IMAGE_DOS_HEADER *)raw)->e_lfanew);
    size_t img = nt->OptionalHeader.SizeOfImage;
    uint8_t *base = VirtualAlloc(NULL, img, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); if (!base) return NULL;
    memcpy(base, raw, nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        size_t n = sh[i].SizeOfRawData; if (n > sh[i].Misc.VirtualSize) n = sh[i].Misc.VirtualSize;
        if (sh[i].PointerToRawData + n <= (size_t)sz && sh[i].VirtualAddress + n <= img) memcpy(base + sh[i].VirtualAddress, raw + sh[i].PointerToRawData, n);
    }
    free(raw); return base;
}

int main(int argc, char **argv)
{
    int bad;
    cfg_log = 0;
    if (argc > 1) {
        uint8_t *b = map_file(argv[1]), *site, *again; if (!b) { printf("%s: cannot be read\n", argv[1]); return 1; }
        const char *e = find_site(b, &site);
        if (e) { printf("%s: FAIL %s\n", argv[1], e); return 1; }
        printf("%s:\n  truncate call exe+0x%llX -> SetLocal exe+0x%llX\n", argv[1], OFF(site), OFF(rel32(site, 5)));
        uint8_t before[64], *want = rel32(site, 5); memcpy(before, site - 24, 64);
        e = patch_site(site); ok(!e, e ? e : "patch written");
        ok(f_setlocal == (SetLocalFn)want, "the engine's SetLocal is kept as the function to call");
        uint8_t *j = rel32(site, 5); void *h; memcpy(&h, j + 6, 8);
        ok(j[0] == 0xFF && j[1] == 0x25 && h == (void *)hk_setlocal, "the call lands on the dll's function");
        int same = 1; for (int i = 0; i < 64; i++) if ((i < 25 || i > 28) && before[i] != (site - 24)[i]) same = 0;
        ok(same, "only the 4 address bytes of the call changed");
        ok(find_site(b, &again) != NULL, "a second search finds nothing to patch");
        return t_bad;
    }
    parse_ini("", 0, &bad); ok(!bad && g_rules == 10, "built-in cut lines (no ini)");
    #define M(n) match(n, (int)strlen(n))
    ok(!strcmp(M("#wrr_rig-bip01_R_Calf")->name, "calf"), "name part, any case");
    ok(!strcmp(M("#trm_rig-bone_lower_arm_r")->name, "lower_arm"), "lower_arm");
    ok(M("#lic_rig-bip01_r_hoof")->kind == K_POINT, "hoof = point");
    ok(!strcmp(M("gun_barrel")->name, "*"), "any other bone takes the * line");
    static const char ini[] = "\xEF\xBB\xBF[Gore]\r\nTorn = 0\r\nLog=0 ; x\r\n[Cuts]\r\n#a_calf = 1,2 3 1 5 6\r\ncalf=stock\r\nfoot = point 0.5\r\nbad = 1 2\r\n\"Hand\" = 9 0 -1 9 999 999\r\n";
    parse_ini(ini, sizeof ini - 1, &bad);
    ok(cfg_torn == 0 && g_rules == 4 && bad == 8, "ini: switches, 4 lines read, the bad line reported");
    ok(M("x#A_CALF_1")->kind == K_TORN && M("b_calf")->kind == K_STOCK, "ini: the longest name wins; stock");
    ok(M("foot1")->kind == K_POINT && M("foot1")->at == 0.5f, "ini: point with a place");
    ok(M("hand")->at == 4 && M("hand")->length == 0.001f && M("hand")->tilt == 90, "ini: values are kept in range");
    ok(M("zzz") == NULL, "ini: without a * line other bones stay stock");
    cfg_torn = 1; parse_ini("", 0, &bad);

    /* the shape: finite, same handedness, inside the size the line allows, always different, never moves the joint line */
    double L[12] = { 0.6, 0.8, 0, -0.8, 0.6, 0, 0, 0, -1, 9, 3, -2 }, x[3] = { 1, 0, 0 }, o[12], first[12]; int fin = 1, side = 1, size = 1, diff = 0, pos = 1;
    const Rule *r = M("calf");
    for (int i = 0; i < 20000; i++) {
        torn_matrix(L, x, r, o); if (!i) memcpy(first, o, 96); else if (memcmp(first, o, 96)) diff++;
        if (!sane(o)) fin = 0;
        if (det(o) * det(L) <= 0) side = 0;
        if (len3(o) > r->length * 1.0001 || len3(o + 3) > r->width * 1.0001 || len3(o + 6) > r->width * 1.0001) size = 0;
        for (int k = 0; k < 3; k++) if (o[9 + k] < L[9 + k] * r->at - 1e-9 || o[9 + k] > L[9 + k] * r->at + 1e-9) pos = 0;
    }
    ok(fin, "shape: 20000 random stumps, all finite"); ok(side, "shape: never turned inside out");
    ok(size, "shape: never larger than length / width"); ok(pos, "shape: sits where 'at' says"); ok(diff > 19000, "shape: differs from cut to cut");
    double s, c, w = 0; for (int i = -180; i <= 180; i++) { sincos_(i * 3.14159265358979 / 180, &s, &c); double e = __builtin_fabs(s * s + c * c - 1); if (e > w) w = e; }
    sincos_(3.14159265358979 / 6, &s, &c); ok(w < 1e-9 && __builtin_fabs(s - 0.5) < 1e-9, "sine / cosine");

    /* the hook on fake bones */
    static TBone thigh, calf, fx, foot; uint8_t *k1[] = { calf.b, fx.b }, *k2[] = { foot.b };
    f_setlocal = t_setlocal;
    t_bone(&thigh, "#wrr_rig-bip01_r_thigh", 0, 0, -4.5, k1, 2); t_bone(&calf, "#wrr_rig-bip01_r_calf", 11.7, 0, 0, k2, 1);
    t_bone(&fx, "fx", 0, 0.1, 0, NULL, 0); t_bone(&foot, "foot", 8, 0, 0, NULL, 0);
    double stock[12] = { 7 }; double foot0[12]; memcpy(foot0, foot.b + B_LOCALD, 96);
    hk_setlocal(calf.b, stock, 0);
    double *cl = (double *)(calf.b + B_LOCALD), *fl = (double *)(foot.b + B_LOCALD);
    ok(t_calls == 2 && t_order[0] == foot.b && t_order[1] == calf.b, "hook: the bone below first, then the cut bone");
    ok(__builtin_fabs(cl[9] - 11.7 * 1.15) < 1e-5 && len3(fl) < 0.0011 && fl[9] == 8, "hook: calf torn at 1.15, foot a point at its joint");
    *(uint16_t *)(calf.b + B_FLAGS) = 0; *(uint16_t *)(foot.b + B_FLAGS) = 0;      /* what EnableBone(false) does */
    double keep[12]; memcpy(keep, cl, 96); t_calls = 0;
    hk_setlocal(thigh.b, stock, 0);
    ok(t_calls == 2 && t_order[0] == fx.b && !memcmp(keep, cl, 96), "hook: a leg cut again higher up leaves the first stump alone");
    t_bone(&thigh, "#wrr_rig-bip01_r_thigh", 0, 0, -4.5, k1, 2); cfg_torn = 0; t_calls = 0; hk_setlocal(thigh.b, stock, 0);
    ok(t_calls == 1 && ((double *)(thigh.b + B_LOCALD))[0] == 7, "hook: Torn=0 passes the engine's matrix on unchanged");
    cfg_torn = 1; double nan = __builtin_nan(""); memcpy(thigh.b + B_LOCALD, &nan, 8); t_calls = 0; hk_setlocal(thigh.b, stock, 0);
    ok(t_calls == 1, "hook: a broken matrix is left to the engine");
    printf("%s\n", t_bad ? "FAILED" : "ALL OK");
    return t_bad;
}
