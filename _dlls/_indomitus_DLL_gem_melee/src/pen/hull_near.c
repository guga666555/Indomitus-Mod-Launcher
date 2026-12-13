/* GEM Melee 0.1.34-g1 - melee reach to the nearest VOLUME of the target, measured from the weapon's aimer
 * Part of pen.c (#included there, right after pf_hull_point); not compiled on its own. src/test/test_hull_near.c builds it
 * alone with stand-ins for the few pen.c names it uses.
 *
 * Gustavo, Dec 11 2026: "melee units do not engage a few units due to limited range, but that only occurs because units
 * using melee weapons try to target their target pivot node, so even if volumes they can target are in range they still
 * don't"; "the volume distance i'm talking is the distance of the aimer range of the weapon towards the nearest volume of
 * its target".
 *
 * pf_hull_point (0.1.10) measures from the unit's origin to the nearest volume CENTRE and knows TraceVolume::eBox and
 * ePolyhedron only. His tyranids are built from other shapes (carnifex: eight {Cylinder}, hormagaunt: two {Sphere}), so a
 * unit attacking them had no hull at all and was left with the pivot. pf_hull_near measures the way the engine's own shot
 * range test does (BulletShooter vt[0x60]: flat, x and y only, from the aimer) but to the nearest point of the target's
 * volumes instead of its origin:
 *   from     a world point, given by the caller (chase: the melee weapon's aimer position, else the unit's origin)
 *   answer   the flat distance from that point to the outline of the nearest volume, 0 when the point is over / inside
 *            one; pt = that nearest point, at the height of `from` held inside the volume's own height span.
 *            -1 = the target has no volume this can measure (callers then keep the engine's own answer, as before).
 *   shapes   eBox (half sizes at the trace volume +0x58 / +0x5C / +0x60), eSphere (radius +0x58), eCylinder (axis = local
 *            z, half length +0x58, radius +0x5C), ePolyhedron (corner points: vector of 12-byte x, y, z at +0x78 / +0x80).
 *            Read in the 1.069 game, editor and server exe: every one of these classes compares / builds its shape from
 *            exactly those fields (eBox vt[4..6], eSphere vt[3..6], eCylinder vt[3..5], ePolyhedron vt[5]); the three
 *            exes agree. A size that is not a sane number makes that volume a point at its centre (what 0.1.10 measured).
 *   outline  the corner points of the volume (box: 8; cylinder: 12 on each end rim; polyhedron: its vertices) are put in
 *            the world through the volume's own world->local matrix (volume +0x58+0x30, the one vol_frame reads), dropped
 *            flat and wrapped in their convex hull. A sphere is a disc.
 *   left out the same parts pf_hull_point leaves out (tagged no_target, centre more than 8 m above or below, centre over
 *            30 m from the target's own position) and the [PenFilter] SkipVolumes ones (ram, select: clear helper boxes
 *            that are much wider than the body; with centres they did little harm, with outlines they would).
 * Reads entity memory only and calls nothing in the engine: no lock, any module may call it through core_hull_near.
 * Simulation state only (volume matrices and def shapes), the same on every machine.
 */
#define HN_BOX     1
#define HN_POLY    2
#define HN_SPHERE  3
#define HN_CYL     4
#define HN_MAXPT   256                      /* corner points taken from one volume (a polyhedron with more is sampled evenly) */
#define HN_RIM     12                       /* points on each end rim of a cylinder */
#define HN_DIM_MAX 4000.0f                  /* a box / sphere / cylinder size of 200 m or more is not a size */
#define HN_XYZ_MAX 100000.0f                /* nor is a polyhedron corner 5 km from its volume's origin */

typedef struct { float x, y; } HnP;
typedef struct { float r[3][3], t[3], k[3], smax; } HnFrame;   /* world->local rows, translation, 1 / |row|^2, largest local->world scale */
typedef struct { int kind; float d[3]; const float *v; int nv; } HnShape;   /* d: box half sizes | sphere radius | cylinder half length, radius; v / nv: polyhedron corners */

static float hn_cross(HnP o, HnP a, HnP b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

/* by x, then y. Shell sort: no libc qsort, so the order (and with it which of two equal points stays) is the same everywhere */
static void hn_sort(HnP *p, int n)
{
    for (int gap = n / 2; gap > 0; gap /= 2)
        for (int i = gap; i < n; i++) {
            HnP t = p[i]; int j = i;
            for (; j >= gap && (p[j - gap].x > t.x || (p[j - gap].x == t.x && p[j - gap].y > t.y)); j -= gap) p[j] = p[j - gap];
            p[j] = t;
        }
}
/* convex hull of p[0..n) (Andrew's monotone chain): counter-clockwise, the first point not repeated. h needs room for
   2 * n points; p is sorted in place. Returns the number of hull points (1 for a single point, 2 for points on one line). */
static int hn_hull(HnP *p, int n, HnP *h)
{
    if (n <= 0) return 0;
    if (n == 1) { h[0] = p[0]; return 1; }
    hn_sort(p, n);
    int k = 0;
    for (int i = 0; i < n; i++) { while (k >= 2 && hn_cross(h[k - 2], h[k - 1], p[i]) <= 0.0f) k--; h[k++] = p[i]; }
    for (int i = n - 2, lo = k + 1; i >= 0; i--) { while (k >= lo && hn_cross(h[k - 2], h[k - 1], p[i]) <= 0.0f) k--; h[k++] = p[i]; }
    return k - 1;
}
static float hn_seg(HnP a, HnP b, float qx, float qy, float *nx, float *ny)
{
    float ex = b.x - a.x, ey = b.y - a.y, l2 = ex * ex + ey * ey, t = 0.0f;
    if (l2 > 0.0f) { t = ((qx - a.x) * ex + (qy - a.y) * ey) / l2; if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f; }
    *nx = a.x + ex * t; *ny = a.y + ey * t;
    float dx = qx - *nx, dy = qy - *ny;
    return sqrtf(dx * dx + dy * dy);
}
/* flat distance from (qx, qy) to the convex polygon h[0..m) as hn_hull gives it; 0 inside. (nx, ny) = the nearest point */
static float hn_poly(const HnP *h, int m, float qx, float qy, float *nx, float *ny)
{
    if (m <= 0) return -1.0f;
    if (m >= 3) {
        HnP q = { qx, qy }; int in = 1;
        for (int i = 0; i < m && in; i++) if (hn_cross(h[i], h[i + 1 < m ? i + 1 : 0], q) < 0.0f) in = 0;
        if (in) { *nx = qx; *ny = qy; return 0.0f; }
    }
    float best = -1.0f;
    for (int i = 0; i < m; i++) {
        float x, y, d = hn_seg(h[i], h[i + 1 < m ? i + 1 : 0], qx, qy, &x, &y);
        if (best < 0.0f || d < best) { best = d; *nx = x; *ny = y; }
    }
    return best;
}

/* m = the 12 floats at volume+0x58+0x30: local = (m[0]*x + m[3]*y + m[6]*z + m[9], m[1].. + m[10], m[2].. + m[11]).
   0 = not a matrix (vol_frame's own bounds on the row lengths). The rows are taken as square to each other, as vol_frame does. */
static int hn_frame(const float *m, HnFrame *f)
{
    f->smax = 0.0f;
    for (int i = 0; i < 3; i++) {
        f->r[i][0] = m[i]; f->r[i][1] = m[3 + i]; f->r[i][2] = m[6 + i]; f->t[i] = m[9 + i];
        float l2 = f->r[i][0] * f->r[i][0] + f->r[i][1] * f->r[i][1] + f->r[i][2] * f->r[i][2];
        if (!(l2 > 1e-12f) || !(l2 < 1e12f) || !(f->t[i] > -1e9f) || !(f->t[i] < 1e9f)) return 0;
        f->k[i] = 1.0f / l2;
        float s = 1.0f / sqrtf(l2);
        if (s > f->smax) f->smax = s;
    }
    return 1;
}
/* a point of the volume's own space, in the world */
static void hn_world(const HnFrame *f, float lx, float ly, float lz, float w[3])
{
    float a = (lx - f->t[0]) * f->k[0], b = (ly - f->t[1]) * f->k[1], c = (lz - f->t[2]) * f->k[2];
    for (int j = 0; j < 3; j++) w[j] = a * f->r[0][j] + b * f->r[1][j] + c * f->r[2][j];
}

/* how far a polyhedron's corners reach from its volume's origin (in the volume's own units). Kept per thread for the last
   corner lists seen (the list's address and length, checked against its first and last corner), so a target with many
   polyhedron parts is not walked corner by corner on every call; the value is the same whether it comes from here or is
   counted afresh. */
static float hn_poly_reach(const float *v, int n)
{
    static __thread struct { const float *v; int n; float a[3], z[3], r; } rc[32];
    if (!v || n <= 0) return 0.0f;
    const float *last = v + 3 * (size_t)(n - 1);
    unsigned k = (unsigned)((((uintptr_t)v >> 4) * 2654435761u) >> 27) & 31u;
    if (rc[k].v == v && rc[k].n == n && !memcmp(rc[k].a, v, sizeof rc[k].a) && !memcmp(rc[k].z, last, sizeof rc[k].z)) return rc[k].r;
    float r2 = 0.0f;
    for (int i = 0; i < n; i++) {
        const float *q = v + 3 * (size_t)i;
        if (!(q[0] > -HN_XYZ_MAX && q[0] < HN_XYZ_MAX && q[1] > -HN_XYZ_MAX && q[1] < HN_XYZ_MAX && q[2] > -HN_XYZ_MAX && q[2] < HN_XYZ_MAX)) continue;
        float d2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
        if (d2 > r2) r2 = d2;
    }
    rc[k].v = v; rc[k].n = n; memcpy(rc[k].a, v, sizeof rc[k].a); memcpy(rc[k].z, last, sizeof rc[k].z); rc[k].r = sqrtf(r2);
    return rc[k].r;
}
/* a distance the shape cannot be nearer than: from `from` to the volume's centre c, less the shape's own reach from it.
   Cheap (no corner is touched), so pf_hull_near can pass over the parts that cannot beat the nearest one found so far. */
static float hn_lower(const HnFrame *f, const HnShape *s, const float *from, const float *c)
{
    float r = s->kind == HN_BOX ? sqrtf(s->d[0] * s->d[0] + s->d[1] * s->d[1] + s->d[2] * s->d[2])
            : s->kind == HN_CYL ? sqrtf(s->d[0] * s->d[0] + s->d[1] * s->d[1])
            : s->kind == HN_POLY ? hn_poly_reach(s->v, s->nv) : s->d[0];
    float dx = from[0] - c[0], dy = from[1] - c[1], l = sqrtf(dx * dx + dy * dy) - r * f->smax;
    return l > 0.0f ? l : 0.0f;
}
/* one corner point of a volume: into the world, onto the flat list, into the bounds */
typedef struct { int n; float xlo, xhi, ylo, yhi, zlo, zhi; } HnBox;
static void hn_add(const HnFrame *f, float lx, float ly, float lz, HnP *p, HnBox *b)
{
    float w[3];
    hn_world(f, lx, ly, lz, w);
    if (!b->n) { b->xlo = b->xhi = w[0]; b->ylo = b->yhi = w[1]; b->zlo = b->zhi = w[2]; }
    else {
        if (w[0] < b->xlo) b->xlo = w[0];
        if (w[0] > b->xhi) b->xhi = w[0];
        if (w[1] < b->ylo) b->ylo = w[1];
        if (w[1] > b->yhi) b->yhi = w[1];
        if (w[2] < b->zlo) b->zlo = w[2];
        if (w[2] > b->zhi) b->zhi = w[2];
    }
    p[b->n].x = w[0]; p[b->n].y = w[1]; b->n++;
}
/* flat distance from `from` (world x, y, z) to shape s placed by f, pt = the nearest point; 0 when `from` is over it.
   limit >= 0: the caller has a nearer answer than limit already - a shape whose bounding rectangle is not inside limit
   answers with that rectangle's distance (>= limit) and leaves pt alone. -1 = no usable corner point. */
static float hn_shape_dist(const HnFrame *f, const HnShape *s, const float *from, float limit, float *pt)
{
    static const float co[HN_RIM] = { 1.0f, 0.8660254f, 0.5f, 0.0f, -0.5f, -0.8660254f, -1.0f, -0.8660254f, -0.5f, 0.0f, 0.5f, 0.8660254f };
    static const float si[HN_RIM] = { 0.0f, 0.5f, 0.8660254f, 1.0f, 0.8660254f, 0.5f, 0.0f, -0.5f, -0.8660254f, -1.0f, -0.8660254f, -0.5f };
    float w[3], zlo, zhi;
    if (s->kind == HN_SPHERE) {
        hn_world(f, 0.0f, 0.0f, 0.0f, w);
        float R = s->d[0] * f->smax, dx = from[0] - w[0], dy = from[1] - w[1], l = sqrtf(dx * dx + dy * dy), d = l - R;
        zlo = w[2] - R; zhi = w[2] + R;
        if (!(d > 0.0f)) { d = 0.0f; pt[0] = from[0]; pt[1] = from[1]; }
        else { pt[0] = w[0] + dx * (R / l); pt[1] = w[1] + dy * (R / l); }
        pt[2] = from[2] < zlo ? zlo : from[2] > zhi ? zhi : from[2];
        return d;
    }
    HnP p[HN_MAXPT], h[2 * HN_MAXPT];
    HnBox bb = { 0, 0, 0, 0, 0, 0, 0 };
    if (s->kind == HN_BOX) {
        for (int i = 0; i < 8; i++) hn_add(f, (i & 1) ? s->d[0] : -s->d[0], (i & 2) ? s->d[1] : -s->d[1], (i & 4) ? s->d[2] : -s->d[2], p, &bb);
    } else if (s->kind == HN_CYL) {
        for (int i = 0; i < HN_RIM; i++) {
            hn_add(f, s->d[1] * co[i], s->d[1] * si[i], s->d[0], p, &bb);
            hn_add(f, s->d[1] * co[i], s->d[1] * si[i], -s->d[0], p, &bb);
        }
    } else if (s->kind == HN_POLY && s->v && s->nv > 0) {
        int step = (s->nv + HN_MAXPT - 1) / HN_MAXPT;
        for (int i = 0; i < s->nv && bb.n < HN_MAXPT; i += step) {
            const float *v = s->v + 3 * (size_t)i;
            if (!(v[0] > -HN_XYZ_MAX && v[0] < HN_XYZ_MAX && v[1] > -HN_XYZ_MAX && v[1] < HN_XYZ_MAX && v[2] > -HN_XYZ_MAX && v[2] < HN_XYZ_MAX)) continue;
            hn_add(f, v[0], v[1], v[2], p, &bb);
        }
    }
    int n = bb.n;
    float xlo = bb.xlo, xhi = bb.xhi, ylo = bb.ylo, yhi = bb.yhi;
    zlo = bb.zlo; zhi = bb.zhi;
    if (!n) return -1.0f;
    {   /* the bounding rectangle first: most volumes of a target are farther than the nearest one found so far */
        float bx = from[0] < xlo ? xlo - from[0] : from[0] > xhi ? from[0] - xhi : 0.0f;
        float by = from[1] < ylo ? ylo - from[1] : from[1] > yhi ? from[1] - yhi : 0.0f;
        float lb = sqrtf(bx * bx + by * by);
        if (limit >= 0.0f && lb >= limit) return lb;
    }
    float nx = from[0], ny = from[1], d = hn_poly(h, hn_hull(p, n, h), from[0], from[1], &nx, &ny);
    if (d < 0.0f) return -1.0f;
    pt[0] = nx; pt[1] = ny; pt[2] = from[2] < zlo ? zlo : from[2] > zhi ? zhi : from[2];
    return d;
}

/* ---------------------------------------------------------------- the engine's volumes */
static int vol_skip(const uint8_t *vol);                              /* pen.c, [PenFilter] SkipVolumes */

/* frame and shape of a target volume; 0 = a shape this does not know (eConvex, eObject) or a degenerate matrix */
static int hn_shape(const uint8_t *vol, HnFrame *f, HnShape *s)
{
    const uint8_t *tv = *(const uint8_t *const *)(vol + 0x50);
    if (!tv || !S.box_vt) return 0;
    const uint8_t *vt = *(const uint8_t *const *)tv;
    int kind = vt == S.box_vt ? HN_BOX : (S.poly_vt && vt == S.poly_vt) ? HN_POLY : (S.sph_vt && vt == S.sph_vt) ? HN_SPHERE : (S.cyl_vt && vt == S.cyl_vt) ? HN_CYL : 0;
    if (!kind || !hn_frame((const float *)(vol + 0x58 + 0x30), f)) return 0;
    s->kind = kind; s->v = NULL; s->nv = 0; s->d[0] = s->d[1] = s->d[2] = 0.0f;
    if (kind == HN_POLY) {
        const uint8_t *vb = *(const uint8_t *const *)(tv + 0x78), *ve = *(const uint8_t *const *)(tv + 0x80);
        if (vb && ve > vb && !((size_t)(ve - vb) % 12) && (size_t)(ve - vb) <= 12u * 65536u) { s->v = (const float *)vb; s->nv = (int)((size_t)(ve - vb) / 12); }
        else s->kind = HN_SPHERE;                                     /* no corner list: its centre, as before */
    } else {
        const float *q = (const float *)(tv + 0x58);
        int nd = kind == HN_BOX ? 3 : kind == HN_CYL ? 2 : 1, ok = 1;
        for (int i = 0; i < nd; i++) { if (q[i] >= 0.0f && q[i] < HN_DIM_MAX) s->d[i] = q[i]; else ok = 0; }
        if (!ok) { s->kind = HN_SPHERE; s->d[0] = s->d[1] = s->d[2] = 0.0f; }   /* not a size: its centre */
    }
    return kind;
}
/* the centre of a volume of any shape this knows (the picker's nearest-parts cut for a vehicle-brain melee pick) */
static int hn_centre(const uint8_t *vol, float c[3])
{
    HnFrame f; HnShape s;
    if (!vol || !hn_shape(vol, &f, &s)) return 0;
    hn_world(&f, 0.0f, 0.0f, 0.0f, c);
    return 1;
}

/* log only: the first 40 (target, volume) pairs this answers with */
static volatile LONG g_hnLogged;
static struct { uint32_t id, vi; } g_hnSeen[40];
static void hn_log(const float *from, const uint8_t *unit, const uint8_t *target, const uint8_t *vol, int kind, float d, const float *q)
{
    uint32_t id = ent_id(target), vi = vol_index(target, vol);
    LONG n = g_hnLogged;
    for (LONG i = 0; i < n && i < 40; i++) if (g_hnSeen[i].id == id && g_hnSeen[i].vi == vi) return;
    LONG k = InterlockedIncrement(&g_hnLogged) - 1;
    if (k >= 40) return;
    g_hnSeen[k].id = id; g_hnSeen[k].vi = vi;
    char vd[128], td[128];
    vol_desc(vol, vi, vd, sizeof vd); ent_desc(target, td, sizeof td);
    const float *tp = (const float *)(target + 0x74);
    float cx = from[0] - tp[0], cy = from[1] - tp[1], ox = 0.0f, oy = 0.0f;
    if (unit) { const float *up = (const float *)(unit + 0x74); ox = from[0] - up[0]; oy = from[1] - up[1]; }
    logf_("hull reach: unit 0x%X -> target %s: nearest part %s (%s) is %.1f m from the measuring point (the target's origin is %.1f m from it; "
          "the point is %.1f m from the unit's own origin, %+.1f m above the nearest point's height)",
          unit ? ent_id(unit) : 0u, td, vd, kind == HN_BOX ? "box" : kind == HN_POLY ? "polyhedron" : kind == HN_SPHERE ? "sphere" : "cylinder",
          d / 20.0f, sqrtf(cx * cx + cy * cy) / 20.0f, sqrtf(ox * ox + oy * oy) / 20.0f, (from[2] - q[2]) / 20.0f);
}

static float pf_hull_near(const float *from, const uint8_t *unit, const uint8_t *target, float *pt)
{
    if (!from || !target || !S.box_vt) return -1.0f;
    uint8_t **b = *(uint8_t ***)(target + 0x510), **e = *(uint8_t ***)(target + 0x518);
    if (!b || e < b || e - b > 4096) return -1.0f;
    const float *tp = (const float *)(target + 0x74);
    float best = -1.0f, bq[3] = { 0, 0, 0 };
    const uint8_t *bv = NULL; int bk = 0;
    for (uint8_t **v = b; v < e; v++) {
        HnFrame f; HnShape s; float c[3], q[3] = { 0, 0, 0 };
        int kind = *v ? hn_shape(*v, &f, &s) : 0;
        if (!kind) continue;
        hn_world(&f, 0.0f, 0.0f, 0.0f, c);
        float sx = c[0] - tp[0], sy = c[1] - tp[1];
        if (!(c[2] - from[2] <= HP_DZ) || !(from[2] - c[2] <= HP_DZ) || !(sx * sx + sy * sy <= HP_SPAN * HP_SPAN)) continue;
        if (best >= 0.0f && hn_lower(&f, &s, from, c) >= best) continue;          /* cannot be nearer than the one already found */
        if (hp_notarget(*v) || vol_skip(*v)) continue;
        float d = hn_shape_dist(&f, &s, from, best, q);
        if (d >= 0.0f && (best < 0.0f || d < best)) { best = d; bv = *v; bk = kind; bq[0] = q[0]; bq[1] = q[1]; bq[2] = q[2]; }
    }
    if (bv && pt) { pt[0] = bq[0]; pt[1] = bq[1]; pt[2] = bq[2]; }
    if (bv && g_hnLogged < 40) hn_log(from, unit, target, bv, bk, best, bq);
    return best;
}
