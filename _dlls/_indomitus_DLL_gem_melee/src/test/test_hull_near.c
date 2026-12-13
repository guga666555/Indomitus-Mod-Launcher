/* GEM Melee 0.1.34-g1 - host test of src/pen/hull_near.c (the reach to the nearest volume outline).
 * hull_near.c is part of pen.c; here it is built alone, on any 64-bit host, with stand-ins for the pen.c names it uses and
 * faked engine memory (target volume list at +0x510 / +0x518, volume: info +0x30, trace volume +0x50, world->local matrix
 * +0x58+0x30; trace volume: vtable +0, sizes +0x58.., polyhedron corners +0x78 / +0x80).
 *   cc -O1 -Wall -Wextra -o test_hull_near src/test/test_hull_near.c -lm && ./test_hull_near
 * Exit 0 and "ALL OK" when every check passes. Not part of the dll and not built by build.bat.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

typedef int LONG;
static LONG InterlockedIncrement(volatile LONG *p) { return ++*p; }
static struct { uint8_t *box_vt, *poly_vt, *sph_vt, *cyl_vt; } S;
#define HP_DZ   160.0f
#define HP_SPAN 600.0f
static int g_lines;
static void logf_(const char *fmt, ...) { (void)fmt; g_lines++; }
static uint32_t ent_id(const uint8_t *e) { return *(const uint32_t *)(e + 0xC0); }
static uint32_t vol_index(const uint8_t *target, const void *vol)
{
    uint8_t **b = *(uint8_t ***)(target + 0x510), **e = *(uint8_t ***)(target + 0x518);
    for (uint8_t **v = b; v < e; v++) if (*v == vol) return (uint32_t)(v - b);
    return UINT32_MAX;
}
static void vol_desc(const uint8_t *vol, uint32_t idx, char *out, size_t cap) { (void)vol; snprintf(out, cap, "vol#%u", idx); }
static void ent_desc(const uint8_t *e, char *out, size_t cap) { snprintf(out, cap, "0x%X", ent_id(e)); }
/* the fake volume info is a small struct: byte 0 = no_target, byte 1 = SkipVolumes name */
static int hp_notarget(const uint8_t *vol) { const uint8_t *i = *(const uint8_t *const *)(vol + 0x30); return i && i[0]; }

#include "../pen/hull_near.c"

static int vol_skip(const uint8_t *vol) { const uint8_t *i = *(const uint8_t *const *)(vol + 0x30); return i && i[1]; }

static int g_fail, g_checks;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static int near_(float a, float b, float tol) { return fabsf(a - b) <= tol; }

static uint8_t vt_box[8], vt_poly[8], vt_sph[8], vt_cyl[8], vt_other[8];
typedef struct { uint8_t vol[0x58 + 0x60]; uint8_t tv[0x90]; uint8_t info[8]; } FakeVol;
static uint8_t g_target[0x600];
static uint8_t *g_list[64];

/* world = c + s * (lx * ex + ly * ey + lz * ez) */
static void set_matrix(FakeVol *v, const float ex[3], const float ey[3], const float ez[3], const float c[3], float s)
{
    float *m = (float *)(v->vol + 0x58 + 0x30);
    const float *e[3] = { ex, ey, ez };
    for (int i = 0; i < 3; i++) {
        m[i] = e[i][0] / s; m[3 + i] = e[i][1] / s; m[6 + i] = e[i][2] / s;
        m[9 + i] = -(e[i][0] * c[0] + e[i][1] * c[1] + e[i][2] * c[2]) / s;
    }
}
static void mk(FakeVol *v, uint8_t *vt, float d0, float d1, float d2, float cx, float cy, float cz, float yaw_deg, float s)
{
    memset(v, 0, sizeof *v);
    *(uint8_t **)(v->vol + 0x30) = v->info;
    *(uint8_t **)(v->vol + 0x50) = v->tv;
    *(uint8_t **)v->tv = vt;
    float *q = (float *)(v->tv + 0x58); q[0] = d0; q[1] = d1; q[2] = d2;
    float a = yaw_deg * 3.14159265f / 180.0f, ex[3] = { cosf(a), sinf(a), 0 }, ey[3] = { -sinf(a), cosf(a), 0 }, ez[3] = { 0, 0, 1 }, c[3] = { cx, cy, cz };
    set_matrix(v, ex, ey, ez, c, s);
}
static void set_list(FakeVol **v, int n)
{
    for (int i = 0; i < n; i++) g_list[i] = v[i]->vol;
    *(uint8_t ***)(g_target + 0x510) = g_list; *(uint8_t ***)(g_target + 0x518) = g_list + n;
}
static float one(FakeVol *v, float fx, float fy, float fz, float *pt)
{
    FakeVol *l[1] = { v }; float from[3] = { fx, fy, fz };
    set_list(l, 1);
    return pf_hull_near(from, NULL, g_target, pt);
}
/* brute force: flat distance from q to the convex hull of pts = the least distance to any segment between two of them
   (true while q is outside the hull) */
static float brute(const float (*w)[3], int n, float qx, float qy)
{
    float best = 1e30f;
    for (int i = 0; i < n; i++) for (int j = i; j < n; j++) {
        HnP a = { w[i][0], w[i][1] }, b = { w[j][0], w[j][1] }; float x, y, d = hn_seg(a, b, qx, qy, &x, &y);
        if (d < best) best = d;
    }
    return best;
}
static uint32_t g_rng = 12345;
static float rnd(void) { g_rng = g_rng * 1664525u + 1013904223u; return (float)(g_rng >> 8) / 16777216.0f; }

int main(void)
{
    S.box_vt = vt_box; S.poly_vt = vt_poly; S.sph_vt = vt_sph; S.cyl_vt = vt_cyl;
    *(uint32_t *)(g_target + 0xC0) = 0xBEEF;
    float pt[3] = { 0, 0, 0 };

    /* ---- hull and polygon distance ---- */
    {
        HnP p[8] = { {0,0}, {10,0}, {10,10}, {0,10}, {5,5}, {5,0}, {10,10}, {2,7} }, h[16]; float x = 0, y = 0;
        int m = hn_hull(p, 8, h);
        CHECK(m == 4, "square hull has %d points", m);
        CHECK(hn_poly(h, m, 5, 5, &x, &y) == 0.0f && x == 5 && y == 5, "inside the square");
        CHECK(near_(hn_poly(h, m, 15, 5, &x, &y), 5.0f, 1e-5f) && near_(x, 10, 1e-5f) && near_(y, 5, 1e-5f), "beside the square");
        CHECK(near_(hn_poly(h, m, 13, 14, &x, &y), 5.0f, 1e-5f) && near_(x, 10, 1e-5f) && near_(y, 10, 1e-5f), "off the square's corner");
        HnP l[4] = { {0,0}, {4,4}, {2,2}, {6,6} };
        m = hn_hull(l, 4, h);
        CHECK(m == 2, "points on a line: %d hull points", m);
        CHECK(near_(hn_poly(h, m, 3, 3, &x, &y), 0.0f, 1e-5f), "on the line");
        CHECK(near_(hn_poly(h, m, 9, 9, &x, &y), sqrtf(18.0f), 1e-4f), "past the line's end");
        HnP s1[3] = { {7,7}, {7,7}, {7,7} };
        m = hn_hull(s1, 3, h);
        CHECK(m >= 1 && near_(hn_poly(h, m, 10, 11, &x, &y), 5.0f, 1e-5f), "three equal points: %d", m);
        HnP s0[1] = { {1,2} };
        m = hn_hull(s0, 1, h);
        CHECK(m == 1 && near_(hn_poly(h, m, 4, 6, &x, &y), 5.0f, 1e-5f), "one point");
        CHECK(hn_poly(h, 0, 0, 0, &x, &y) < 0.0f, "no point");
    }
    /* ---- box, axis aligned: half sizes 40 x 20 x 10, centre (100, 0, 30) ---- */
    {
        FakeVol b; mk(&b, vt_box, 40, 20, 10, 100, 0, 30, 0, 1);
        CHECK(near_(one(&b, 0, 0, 0, pt), 60.0f, 1e-3f), "box from the west: %.3f", one(&b, 0, 0, 0, pt));
        CHECK(near_(pt[0], 60, 1e-3f) && near_(pt[1], 0, 1e-3f) && near_(pt[2], 20, 1e-3f), "its nearest point %.2f %.2f %.2f", pt[0], pt[1], pt[2]);
        CHECK(near_(one(&b, 100, 50, 30, pt), 30.0f, 1e-3f) && near_(pt[2], 30, 1e-3f), "box from the north");
        CHECK(one(&b, 110, 5, 0, pt) == 0.0f && pt[0] == 110 && pt[1] == 5, "over the box");
        CHECK(near_(one(&b, 200, 60, 100, pt), sqrtf(60.0f * 60.0f + 40.0f * 40.0f), 1e-3f) && near_(pt[2], 40, 1e-3f), "off the box's corner");
        /* the centre measure of 0.1.10 would have said 100 from the west */
    }
    /* ---- box turned 45 degrees and scaled x2: half sizes 10 -> 20 in the world; corner towards +x at 20 * sqrt(2) ---- */
    {
        FakeVol b; mk(&b, vt_box, 10, 10, 10, 0, 0, 0, 45, 2);
        float want = 100.0f - 20.0f * sqrtf(2.0f);
        CHECK(near_(one(&b, 100, 0, 0, pt), want, 1e-2f), "turned, scaled box: %.3f want %.3f", one(&b, 100, 0, 0, pt), want);
        CHECK(near_(pt[2], 0, 1e-3f), "height inside the box");
        CHECK(near_(one(&b, 0, 0, 100, pt), 0.0f, 1e-6f) && near_(pt[2], 20, 1e-2f), "over it: height held at the box top (%.2f)", pt[2]);
    }
    /* ---- sphere: radius 30 at (0, 0, 50) ---- */
    {
        FakeVol s; mk(&s, vt_sph, 30, 0, 0, 0, 0, 50, 0, 1);
        CHECK(near_(one(&s, 100, 0, 0, pt), 70.0f, 1e-3f) && near_(pt[0], 30, 1e-3f) && near_(pt[2], 20, 1e-3f), "sphere: %.3f", one(&s, 100, 0, 0, pt));
        CHECK(one(&s, 10, -10, 50, pt) == 0.0f, "over the sphere");
        FakeVol s2; mk(&s2, vt_sph, 30, 0, 0, 0, 0, 50, 0, 3);
        CHECK(near_(one(&s2, 100, 0, 50, pt), 10.0f, 1e-3f), "sphere scaled x3");
    }
    /* ---- cylinder: axis = local z, half length 70 (+0x58), radius 30 (+0x5C) ---- */
    {
        FakeVol c; mk(&c, vt_cyl, 70, 30, 0, 0, 0, 0, 0, 1);
        CHECK(near_(one(&c, 100, 0, 0, pt), 70.0f, 1e-3f), "upright cylinder along a rim point: %.3f", one(&c, 100, 0, 0, pt));
        float a = 15.0f * 3.14159265f / 180.0f, d = one(&c, 100 * cosf(a), 100 * sinf(a), 0, pt);
        CHECK(d >= 70.0f - 1e-3f && d <= 70.0f + 30.0f * (1.0f - cosf(a)) + 1e-2f, "upright cylinder between two rim points: %.3f (70 .. 71.03)", d);
        CHECK(near_(one(&c, 0, 0, 150, pt), 0.0f, 1e-6f) && near_(pt[2], 70, 1e-3f), "over the cylinder: height %.2f", pt[2]);
        /* lying down: local z -> world x */
        float ex[3] = { 0, 0, -1 }, ey[3] = { 0, 1, 0 }, ez[3] = { 1, 0, 0 }, cc[3] = { 0, 0, 40 };
        set_matrix(&c, ex, ey, ez, cc, 1);
        CHECK(near_(one(&c, 200, 0, 40, pt), 130.0f, 1e-3f), "lying cylinder from its end: %.3f", one(&c, 200, 0, 40, pt));
        CHECK(near_(one(&c, 0, 100, 40, pt), 70.0f, 1e-3f), "lying cylinder from the side: %.3f", one(&c, 0, 100, 40, pt));
        CHECK(near_(one(&c, 100, 100, 40, pt), sqrtf(30.0f * 30.0f + 70.0f * 70.0f), 1e-2f), "lying cylinder off its corner: %.3f", one(&c, 100, 100, 40, pt));
    }
    /* ---- polyhedron = the same 40 x 20 x 10 box given as 8 corners: equal answers; random hulls against brute force ---- */
    {
        static float cube[8][3];
        for (int i = 0; i < 8; i++) { cube[i][0] = (i & 1) ? 40 : -40; cube[i][1] = (i & 2) ? 20 : -20; cube[i][2] = (i & 4) ? 10 : -10; }
        FakeVol p, b; mk(&p, vt_poly, 0, 0, 0, 100, 0, 30, 30, 1); mk(&b, vt_box, 40, 20, 10, 100, 0, 30, 30, 1);
        *(float **)(p.tv + 0x78) = &cube[0][0]; *(float **)(p.tv + 0x80) = &cube[0][0] + 24;
        int same = 1;
        for (int k = 0; k < 200; k++) {
            float fx = rnd() * 600 - 300, fy = rnd() * 600 - 300, p1[3], p2[3], d1 = one(&p, fx, fy, 30, p1), d2 = one(&b, fx, fy, 30, p2);
            if (!near_(d1, d2, 1e-3f)) same = 0;
        }
        CHECK(same, "polyhedron cube and box disagree");
        static float cloud[40][3], world[40][3];
        int bad = 0, inside = 0;
        for (int t = 0; t < 300; t++) {
            int n = 4 + (int)(rnd() * 36);
            for (int i = 0; i < n; i++) { cloud[i][0] = rnd() * 80 - 40; cloud[i][1] = rnd() * 80 - 40; cloud[i][2] = rnd() * 80 - 40; }
            float yaw = rnd() * 360, cx = rnd() * 100, cy = rnd() * 100;
            mk(&p, vt_poly, 0, 0, 0, cx, cy, 0, yaw, 1);
            *(float **)(p.tv + 0x78) = &cloud[0][0]; *(float **)(p.tv + 0x80) = &cloud[0][0] + 3 * n;
            float a = yaw * 3.14159265f / 180.0f;
            for (int i = 0; i < n; i++) { world[i][0] = cx + cloud[i][0] * cosf(a) - cloud[i][1] * sinf(a); world[i][1] = cy + cloud[i][0] * sinf(a) + cloud[i][1] * cosf(a); world[i][2] = cloud[i][2]; }
            float qa = rnd() * 6.2831853f, qr = 130 + rnd() * 300, qx = cx + qr * cosf(qa), qy = cy + qr * sinf(qa);   /* outside: the cloud is within 57 of its centre */
            float d = one(&p, qx, qy, 0, pt), bf = brute((const float (*)[3])world, n, qx, qy);
            if (!near_(d, bf, 2e-2f)) { if (!bad) printf("  cloud %d: %.4f, brute force %.4f\n", t, d, bf); bad++; }
            if (one(&p, world[0][0], world[0][1], 0, pt) > 1e-2f) inside++;       /* a corner itself is never outside */
        }
        CHECK(!bad, "%d of 300 random polyhedra differ from brute force", bad);
        CHECK(!inside, "%d corners measured outside their own hull", inside);
        /* more corners than HN_MAXPT: sampled evenly, never nearer than the full hull says */
        static float big[1000][3];
        for (int i = 0; i < 1000; i++) { float a = (float)i * 0.00628318f; big[i][0] = 50 * cosf(a); big[i][1] = 50 * sinf(a); big[i][2] = (float)(i % 7); }
        mk(&p, vt_poly, 0, 0, 0, 0, 0, 0, 0, 1);
        *(float **)(p.tv + 0x78) = &big[0][0]; *(float **)(p.tv + 0x80) = &big[0][0] + 3000;
        float d = one(&p, 200, 0, 0, pt);
        CHECK(d >= 150.0f - 1e-3f && d <= 150.5f, "1000-corner ring: %.3f (150 .. 150.5)", d);
    }
    /* ---- many parts: the lower bound that passes parts over never changes the answer ---- */
    {
        static FakeVol part[24]; static float verts[24][12][3]; FakeVol *fw[24], *bw[24];
        int bad = 0, lbbad = 0;
        for (int t = 0; t < 200; t++) {
            int n = 2 + (int)(rnd() * 22);
            for (int i = 0; i < n; i++) {
                int kind = (int)(rnd() * 4);
                float cx = rnd() * 400 - 200, cy = rnd() * 400 - 200, cz = rnd() * 60, yaw = rnd() * 360, sc = 0.5f + rnd() * 2.0f;
                if (kind == 0) mk(&part[i], vt_box, 5 + rnd() * 60, 5 + rnd() * 40, 5 + rnd() * 20, cx, cy, cz, yaw, sc);
                else if (kind == 1) mk(&part[i], vt_sph, 5 + rnd() * 40, 0, 0, cx, cy, cz, yaw, sc);
                else if (kind == 2) mk(&part[i], vt_cyl, 5 + rnd() * 70, 5 + rnd() * 30, 0, cx, cy, cz, yaw, sc);
                else {
                    mk(&part[i], vt_poly, 0, 0, 0, cx, cy, cz, yaw, sc);
                    for (int k = 0; k < 12; k++) { verts[i][k][0] = rnd() * 100 - 50; verts[i][k][1] = rnd() * 100 - 50; verts[i][k][2] = rnd() * 40 - 20; }
                    *(float **)(part[i].tv + 0x78) = &verts[i][0][0]; *(float **)(part[i].tv + 0x80) = &verts[i][0][0] + 36;
                }
                fw[i] = &part[i]; bw[n - 1 - i] = &part[i];
            }
            float from[3] = { rnd() * 1000 - 500, rnd() * 1000 - 500, 30 }, p1[3], p2[3], all = -1.0f;
            set_list(fw, n); float d1 = pf_hull_near(from, NULL, g_target, p1);
            set_list(bw, n); float d2 = pf_hull_near(from, NULL, g_target, p2);
            for (int i = 0; i < n; i++) {                                  /* each part alone, no part passed over */
                HnFrame f; HnShape s; float c[3], q[3];
                if (!hn_shape(part[i].vol, &f, &s)) continue;
                hn_world(&f, 0, 0, 0, c);
                float d = hn_shape_dist(&f, &s, from, -1.0f, q);
                if (d >= 0.0f && (all < 0.0f || d < all)) all = d;
                if (d >= 0.0f && hn_lower(&f, &s, from, c) > d + 1e-2f) lbbad++;
            }
            if (d1 != d2 || !near_(d1, all, 1e-4f)) { if (!bad) printf("  set %d: %.4f forward, %.4f backward, %.4f each alone\n", t, d1, d2, all); bad++; }
        }
        CHECK(!bad, "%d of 200 random targets: the answer depends on the order of the parts or on the passing over", bad);
        CHECK(!lbbad, "%d parts whose lower bound is above their real distance", lbbad);
    }
    /* ---- what does not count ---- */
    {
        FakeVol a, b, o; mk(&a, vt_box, 10, 10, 10, 100, 0, 0, 0, 1); mk(&b, vt_box, 10, 10, 10, 300, 0, 0, 0, 1); mk(&o, vt_other, 10, 10, 10, 20, 0, 0, 0, 1);
        FakeVol *l2[3] = { &a, &b, &o }, *l2r[3] = { &o, &b, &a }; float from[3] = { 0, 0, 0 };
        set_list(l2, 3);  float d1 = pf_hull_near(from, NULL, g_target, pt);
        set_list(l2r, 3); float d2 = pf_hull_near(from, NULL, g_target, pt);
        CHECK(near_(d1, 90.0f, 1e-3f) && d1 == d2, "nearest of two, either order: %.3f %.3f (a shape it does not know is passed over)", d1, d2);
        a.info[0] = 1; set_list(l2, 3);
        CHECK(near_(pf_hull_near(from, NULL, g_target, pt), 290.0f, 1e-3f), "a no_target part is left out");
        a.info[0] = 0; a.info[1] = 1;
        CHECK(near_(pf_hull_near(from, NULL, g_target, pt), 290.0f, 1e-3f), "a SkipVolumes part is left out");
        a.info[1] = 0;
        float up[3] = { 0, 0, 200 }, dn[3] = { 0, 0, -200 };
        CHECK(pf_hull_near(up, NULL, g_target, pt) < 0.0f && pf_hull_near(dn, NULL, g_target, pt) < 0.0f, "parts more than 8 m above or below");
        ((float *)(g_target + 0x74))[0] = 800.0f;
        CHECK(near_(pf_hull_near(from, NULL, g_target, pt), 290.0f, 1e-3f), "a part over 30 m from the target's own position is left out");
        ((float *)(g_target + 0x74))[0] = 0.0f;
        CHECK(one(&o, 0, 0, 0, pt) < 0.0f, "only an unknown shape: -1");
        *(uint8_t ***)(g_target + 0x510) = NULL;
        CHECK(pf_hull_near(from, NULL, g_target, pt) < 0.0f, "no volume list: -1");
        CHECK(pf_hull_near(NULL, NULL, g_target, pt) < 0.0f && pf_hull_near(from, NULL, NULL, pt) < 0.0f, "NULL arguments: -1");
        S.sph_vt = NULL; FakeVol s; mk(&s, vt_sph, 30, 0, 0, 100, 0, 0, 0, 1);
        CHECK(one(&s, 0, 0, 0, pt) < 0.0f, "sphere vtable not found: spheres stay out");
        S.sph_vt = vt_sph;
        uint8_t *bx = S.box_vt; S.box_vt = NULL;
        CHECK(one(&a, 0, 0, 0, pt) < 0.0f, "finders not run: -1");
        S.box_vt = bx;
    }
    /* ---- sizes that are not sizes: the volume counts as a point at its centre ---- */
    {
        FakeVol b; mk(&b, vt_box, 40, -5, 10, 100, 0, 0, 0, 1);
        CHECK(near_(one(&b, 0, 0, 0, pt), 100.0f, 1e-3f), "negative half size: centre");
        mk(&b, vt_box, 40, NAN, 10, 100, 0, 0, 0, 1);
        CHECK(near_(one(&b, 0, 0, 0, pt), 100.0f, 1e-3f), "NaN half size: centre");
        mk(&b, vt_cyl, 70, 1e9f, 0, 100, 0, 0, 0, 1);
        CHECK(near_(one(&b, 0, 0, 0, pt), 100.0f, 1e-3f), "huge radius: centre");
        mk(&b, vt_poly, 0, 0, 0, 100, 0, 0, 0, 1);
        CHECK(near_(one(&b, 0, 0, 0, pt), 100.0f, 1e-3f), "polyhedron without a corner list: centre");
        static float one_bad[2][3] = { { NAN, 0, 0 }, { 10, 0, 0 } };
        *(float **)(b.tv + 0x78) = &one_bad[0][0]; *(float **)(b.tv + 0x80) = &one_bad[0][0] + 6;
        CHECK(near_(one(&b, 0, 0, 0, pt), 110.0f, 1e-3f), "a NaN corner is passed over: %.3f", one(&b, 0, 0, 0, pt));
        *(float **)(b.tv + 0x80) = &one_bad[0][0] + 5;                                    /* not a multiple of 12 bytes */
        *(uint8_t **)(b.tv + 0x80) = (uint8_t *)&one_bad[0][0] + 13;
        CHECK(near_(one(&b, 0, 0, 0, pt), 100.0f, 1e-3f), "corner list of a broken length: centre");
        mk(&b, vt_box, 40, 20, 10, 100, 0, 0, 0, 1);
        float *m = (float *)(b.vol + 0x58 + 0x30); m[0] = m[3] = m[6] = 0.0f;
        CHECK(one(&b, 0, 0, 0, pt) < 0.0f, "degenerate matrix: the volume is passed over");
        float c3[3]; mk(&b, vt_cyl, 70, 30, 0, 12, 34, 56, 77, 1);
        CHECK(hn_centre(b.vol, c3) && near_(c3[0], 12, 1e-3f) && near_(c3[1], 34, 1e-3f) && near_(c3[2], 56, 1e-3f), "hn_centre of a cylinder");
        mk(&b, vt_other, 1, 1, 1, 0, 0, 0, 0, 1);
        CHECK(!hn_centre(b.vol, c3) && !hn_centre(NULL, c3), "hn_centre of an unknown shape / NULL");
    }
    /* ---- his carnifex: chest {Cylinder 30 70}, a 3.3 m claw whose aimer is 2.0 m from the pivot ---- */
    {
        FakeVol c; mk(&c, vt_cyl, 70, 30, 0, 0, 0, 60, 0, 1);
        float d = one(&c, 90, 0, 60, pt);
        CHECK(near_(d, 60.0f, 1e-3f), "carnifex chest from 4.5 m: %.1f m to the outline (the pivot is 4.5 m away, out of a 3.3 m reach)", d / 20.0f);
    }
    CHECK(g_lines > 0 && g_lines <= 40, "log lines: %d", g_lines);
    printf("%d checks, %d failed\n", g_checks, g_fail);
    if (!g_fail) printf("ALL OK\n");
    return g_fail ? 1 : 0;
}
