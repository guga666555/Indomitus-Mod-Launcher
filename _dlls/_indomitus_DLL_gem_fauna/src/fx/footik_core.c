/* GEM Fauna - foot IK core (no Windows, no engine calls except through FkEngine).
 *
 * Rig convention (mod side):
 *   {bone "footik_<leg>"}            marker under the last leg bone, at the point that touches the ground
 *   {bone "footik_<leg>_<n>"}        empty wrapper bones (no matrix) around the leg bones that may bend,
 *                                    any ancestors of the marker; the nearest FK_MAX_JOINTS are used
 * Every quant, after the animation step: the pose the clips give (wrappers = identity) is rebuilt from the
 * bone locals, the leg is solved so the marker keeps its animated height above the ground under it, and the
 * wrappers' local matrices are written with the engine's SetLocal.
 *
 * The solve (0.17.1): the marker is moved straight up or down, with the smallest joint turns that do it.
 *   2 or 3 wrappers  least squares over the turns of all joints (any axis; a turn off a joint's own bend axis
 *                    costs 1 + FK_BEND_COST times as much), taken in FK_STEPS equal steps from the clip pose plus
 *                    FK_POLISH closing steps. Each step is one 3x3 linear solve: no search, no accept / reject,
 *                    no early exit. So the same clip pose and ground always give the same leg pose, and a small
 *                    change of either gives a small change of the leg.
 *   1 wrapper        the whole leg swings about the hip, about the horizontal axis across the hip-to-foot line.
 * 0.17.0 searched for a pose with a weighted goal (height, sideways drift, sole direction, small angles): the
 * best pose of that goal can jump between two shapes of the leg from one quant to the next (seen on the
 * Hierophant's hind legs in its turn clip: joint targets 30 to 50 degrees apart on neighbouring quants).
 * Nothing is remembered between quants: the easing starts from the matrix each wrapper holds.
 *
 * Matrices are the engine's: 12 doubles, rows X, Y, Z, T; row vectors, world = local * parent.
 */
#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#ifndef FK_MAX_JOINTS
#define FK_MAX_JOINTS 3
#endif
#define FK_MAX_LEGS   16
#define FK_MAX_CHAIN  24            /* bones between the top wrapper and the marker */
#define FK_MAX_BONES  4096
#define FK_PREFIX     "footik_"
#define FK_PREFIX_LEN 7
#define FK_STEPS      6             /* equal steps from the clip pose to the wanted height */
#define FK_POLISH     2             /* closing steps on what is left */
#define FK_BEND_COST  1.0           /* a turn off a joint's own bend axis costs 1 + this, a turn about it 1.
                                       Measured on the Hierophant's clips: 4 keeps knees nearer their axis in the walk
                                       (2 against 5 degrees) but makes the folded hind legs swing fast in the turn clip */
#define FK_DAMP       1e-4          /* damping of the step (share of the mean lever): a straight leg cannot blow up */

typedef struct { double m[12]; } FkM34;
typedef struct { double x, y, z; } FkV3;

/* engine bone layout (checked by the finders in footik.c) */
typedef struct FkOffsets {
    int flags;        /* u16: bit 0 = world dirty, bit 2 = local may be set */
    int local;        /* double[12] */
    int world;        /* double[12] */
    int parent;       /* eBone* */
    int ch_begin;     /* eBone** */
    int ch_end;       /* eBone** */
    int name;         /* std::string (MSVC) */
} FkOffsets;

typedef struct FkEngine {
    FkOffsets o;
    void  (*set_local)(void *bone, const double *m12, unsigned char quiet);
    void  (*update_world)(void *bone);
    float (*get_height)(const float *pos3);
} FkEngine;

typedef struct FkConfig {
    double max_angle;       /* rad, per joint */
    double max_reach;       /* world units, vertical correction per leg */
    double max_reach_frac;  /* and as a fraction of the leg length */
    double speed;           /* rad per second the joints may turn */
    double up_min;          /* skip when the body's up axis leans more than this (cos) */
} FkConfig;

typedef struct FkLegInfo {       /* filled for the log / tests */
    char   id[16];
    int    joints;
    double want;            /* vertical correction asked for (world units) */
    double gap;             /* height error left after the solve (target pose) */
    double drift;           /* horizontal move of the marker */
    double angle[FK_MAX_JOINTS];   /* how far each wrapper is turned in the target pose (rad, never negative) */
    double leg_len;
    int    wrote;
    double corr[3];         /* where the solve moves the marker, against the clip pose */
    double bend[3];         /* sum of the moves of the joint pivots: a jump here = the leg's pose jumped */
    double sole;            /* how far the last segment is turned against the clip (rad) */
    double off_axis;        /* the most a knee or ankle is turned off its own bend axis (rad) */
} FkLegInfo;

static void fk_default_config(FkConfig *c)
{
    c->max_angle = 60.0 * 3.14159265358979323846 / 180.0;
    c->max_reach = 100.0; c->max_reach_frac = 0.35;
    c->speed = 240.0 * 3.14159265358979323846 / 180.0;
    c->up_min = 0.5;
}

/* ------------------------------------------------------------------ small math */
static FkV3 fk_v(double x, double y, double z) { FkV3 r = { x, y, z }; return r; }
static FkV3 fk_add(FkV3 a, FkV3 b) { return fk_v(a.x + b.x, a.y + b.y, a.z + b.z); }
static FkV3 fk_sub(FkV3 a, FkV3 b) { return fk_v(a.x - b.x, a.y - b.y, a.z - b.z); }
static FkV3 fk_mulf(FkV3 a, double s) { return fk_v(a.x * s, a.y * s, a.z * s); }
static double fk_dot(FkV3 a, FkV3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static FkV3 fk_cross(FkV3 a, FkV3 b) { return fk_v(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static double fk_len(FkV3 a) { return sqrt(fk_dot(a, a)); }
static int fk_norm(FkV3 *a) { double l = fk_len(*a); if (l < 1e-9) return 0; *a = fk_mulf(*a, 1.0 / l); return 1; }

static void fk_ident(FkM34 *m) { memset(m, 0, sizeof *m); m->m[0] = m->m[4] = m->m[8] = 1.0; }
static FkV3 fk_row(const FkM34 *m, int r) { return fk_v(m->m[r * 3], m->m[r * 3 + 1], m->m[r * 3 + 2]); }
/* a * b: apply a, then b */
static void fk_mul(FkM34 *out, const FkM34 *a, const FkM34 *b)
{
    FkM34 r; int i, j, k;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 3; j++) {
            double s = 0;
            for (k = 0; k < 3; k++) s += a->m[i * 3 + k] * b->m[k * 3 + j];
            if (i == 3) s += b->m[9 + j];
            r.m[i * 3 + j] = s;
        }
    *out = r;
}
static int fk_inv(FkM34 *out, const FkM34 *a)
{
    const double *m = a->m; FkM34 r; int j;
    double c00 = m[4] * m[8] - m[5] * m[7], c01 = m[5] * m[6] - m[3] * m[8], c02 = m[3] * m[7] - m[4] * m[6];
    double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (fabs(det) < 1e-12) return 0;
    r.m[0] = c00 / det; r.m[1] = (m[2] * m[7] - m[1] * m[8]) / det; r.m[2] = (m[1] * m[5] - m[2] * m[4]) / det;
    r.m[3] = c01 / det; r.m[4] = (m[0] * m[8] - m[2] * m[6]) / det; r.m[5] = (m[2] * m[3] - m[0] * m[5]) / det;
    r.m[6] = c02 / det; r.m[7] = (m[1] * m[6] - m[0] * m[7]) / det; r.m[8] = (m[0] * m[4] - m[1] * m[3]) / det;
    for (j = 0; j < 3; j++) r.m[9 + j] = -(m[9] * r.m[j] + m[10] * r.m[3 + j] + m[11] * r.m[6 + j]);
    *out = r; return 1;
}
static FkV3 fk_xf_vec(FkV3 v, const double *r9)          /* v * R (row vector) */
{
    return fk_v(v.x * r9[0] + v.y * r9[3] + v.z * r9[6], v.x * r9[1] + v.y * r9[4] + v.z * r9[7], v.x * r9[2] + v.y * r9[5] + v.z * r9[8]);
}
/* rotation by ang about the unit axis, as a row-vector 3x3 (p' = p * R) */
static void fk_rot(double *r9, FkV3 a, double ang)
{
    double c = cos(ang), s = sin(ang), t = 1 - c;
    /* column-vector Rodrigues, transposed */
    r9[0] = t * a.x * a.x + c;       r9[3] = t * a.x * a.y - s * a.z; r9[6] = t * a.x * a.z + s * a.y;
    r9[1] = t * a.x * a.y + s * a.z; r9[4] = t * a.y * a.y + c;       r9[7] = t * a.y * a.z - s * a.x;
    r9[2] = t * a.x * a.z - s * a.y; r9[5] = t * a.y * a.z + s * a.x; r9[8] = t * a.z * a.z + c;
}
static FkV3 fk_rot_pt(FkV3 p, FkV3 c, const double *r9) { return fk_add(c, fk_xf_vec(fk_sub(p, c), r9)); }
static void fk_rot_about(FkM34 *m, FkV3 c, const double *r9)
{
    FkV3 t; memcpy(m->m, r9, 9 * sizeof(double));
    t = fk_sub(c, fk_xf_vec(c, r9)); m->m[9] = t.x; m->m[10] = t.y; m->m[11] = t.z;
}
static void fk_r9_mul(double *out, const double *a, const double *b)   /* a then b */
{
    double r[9]; int i, j, k;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { double s = 0; for (k = 0; k < 3; k++) s += a[i * 3 + k] * b[k * 3 + j]; r[i * 3 + j] = s; }
    memcpy(out, r, sizeof r);
}
static void fk_r9_tr(double *out, const double *a)
{
    double r[9]; int i, j; for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) r[i * 3 + j] = a[j * 3 + i];
    memcpy(out, r, sizeof r);
}
/* nearest pure rotation of a 3x3 with rows as axes (Gram-Schmidt); 0 when degenerate */
static int fk_r9_ortho(double *r9)
{
    FkV3 x = fk_v(r9[0], r9[1], r9[2]), y = fk_v(r9[3], r9[4], r9[5]), z;
    if (!fk_norm(&x)) return 0;
    y = fk_sub(y, fk_mulf(x, fk_dot(x, y))); if (!fk_norm(&y)) return 0;
    z = fk_cross(x, y);
    if (fk_dot(z, fk_v(r9[6], r9[7], r9[8])) < 0) return 0;         /* mirrored: not a rotation */
    r9[0] = x.x; r9[1] = x.y; r9[2] = x.z; r9[3] = y.x; r9[4] = y.y; r9[5] = y.z; r9[6] = z.x; r9[7] = z.y; r9[8] = z.z;
    return 1;
}
/* axis and angle (0..pi) of a row-vector rotation matrix */
static double fk_r9_axis_angle(const double *r9, FkV3 *axis)
{
    double tr = r9[0] + r9[4] + r9[8], c = (tr - 1) * 0.5, ang;
    FkV3 a;
    if (c > 1) c = 1;
    if (c < -1) c = -1;
    ang = acos(c);
    /* column-vector matrix = transpose; its skew part gives the axis */
    a = fk_v(r9[5] - r9[7], r9[6] - r9[2], r9[1] - r9[3]);
    if (!fk_norm(&a)) { a = fk_v(0, 0, 1); if (ang > 3.0) {           /* 180 degrees: take the largest diagonal */
            double xx = (r9[0] + 1) * 0.5, yy = (r9[4] + 1) * 0.5, zz = (r9[8] + 1) * 0.5;
            if (xx >= yy && xx >= zz) a = fk_v(sqrt(xx), r9[1] / (2 * sqrt(xx)), r9[2] / (2 * sqrt(xx)));
            else if (yy >= zz) a = fk_v(r9[3] / (2 * sqrt(yy)), sqrt(yy), r9[5] / (2 * sqrt(yy)));
            else a = fk_v(r9[6] / (2 * sqrt(zz)), r9[7] / (2 * sqrt(zz)), sqrt(zz));
            fk_norm(&a); } }
    *axis = a; return ang;
}

/* ------------------------------------------------------------------ engine bone access */
#define FK_P(b, off, T) (*(T *)((char *)(b) + (off)))
static void *fk_parent(const FkEngine *e, void *b) { return FK_P(b, e->o.parent, void *); }
static const char *fk_name(const FkEngine *e, void *b, size_t *len)
{
    char *s = (char *)b + e->o.name;
    size_t n = *(size_t *)(s + 0x10), cap = *(size_t *)(s + 0x18);
    if (n > 255 || cap < n) { *len = 0; return ""; }
    *len = n; return cap > 15 ? *(char **)s : s;
}
static void fk_local(const FkEngine *e, void *b, FkM34 *m) { memcpy(m->m, (char *)b + e->o.local, sizeof m->m); }
static void fk_world(const FkEngine *e, void *b, FkM34 *m)
{
    if (FK_P(b, e->o.flags, uint16_t) & 1) e->update_world(b);
    memcpy(m->m, (char *)b + e->o.world, sizeof m->m);
}
static int fk_finite12(const double *m) { int i; for (i = 0; i < 12; i++) if (!(m[i] == m[i]) || fabs(m[i]) > 1e9) return 0; return 1; }

/* A x = b, 3x3, Gaussian elimination with pivoting; 0 when singular */
static int fk_solve3(double A[3][3], double *b, double *x)
{
    int i, j, k;
    for (i = 0; i < 3; i++) {
        int p = i; double mx = fabs(A[i][i]);
        for (k = i + 1; k < 3; k++) if (fabs(A[k][i]) > mx) { mx = fabs(A[k][i]); p = k; }
        if (mx < 1e-300) return 0;
        if (p != i) { double t; for (j = 0; j < 3; j++) { t = A[i][j]; A[i][j] = A[p][j]; A[p][j] = t; } t = b[i]; b[i] = b[p]; b[p] = t; }
        for (k = i + 1; k < 3; k++) { double f = A[k][i] / A[i][i]; for (j = i; j < 3; j++) A[k][j] -= f * A[i][j]; b[k] -= f * b[i]; }
    }
    for (i = 2; i >= 0; i--) { double t = b[i]; for (j = i + 1; j < 3; j++) t -= A[i][j] * x[j]; x[i] = t / A[i][i]; }
    return 1;
}

/* ------------------------------------------------------------------ the leg solve */
static void fk_r9_ident(double *r9) { memset(r9, 0, 9 * sizeof(double)); r9[0] = r9[4] = r9[8] = 1.0; }
static double fk_r9_angle(const double *r9) { FkV3 a; return fk_r9_axis_angle(r9, &a); }
static double fk_smoothstep(double lo, double hi, double x)
{
    double t = (x - lo) / (hi - lo); if (t <= 0) return 0; if (t >= 1) return 1; return t * t * (3 - 2 * t);
}
/* the turn about the unit axis ax, nearest to none, that gives v the height zt (as near as it gets) */
static double fk_hinge(FkV3 v, FkV3 ax, double zt)
{
    double c = ax.z * fk_dot(ax, v), a = v.z - c, b = fk_cross(ax, v).z, r = sqrt(a * a + b * b), q, ph, d1, d2;
    const double pi = 3.14159265358979323846;
    if (r < 1e-9) return 0;
    q = (zt - c) / r; if (q > 1) q = 1; if (q < -1) q = -1;
    ph = atan2(b, a); q = acos(q);
    d1 = ph - q; d2 = ph + q;
    while (d1 > pi) d1 -= 2 * pi;
    while (d1 < -pi) d1 += 2 * pi;
    while (d2 > pi) d2 -= 2 * pi;
    while (d2 < -pi) d2 += 2 * pi;
    return fabs(d1) <= fabs(d2) ? d1 : d2;
}
typedef struct FkSol {
    double R[FK_MAX_JOINTS][9];       /* turn of each wrapper about its (moved) pivot, world, row vectors */
    double ang[FK_MAX_JOINTS];
    FkV3   piv[FK_MAX_JOINTS];        /* where the pivots end up */
    FkV3   tip;
    double sole;                      /* how far the last segment is turned against the clip (rad) */
    double off_axis;                  /* the most a joint below the first is turned off its own bend axis (rad) */
} FkSol;
/* inverse of a joint's turn cost, applied to v: turns about the joint's own bend axis ax cost 1, turns off it
   cost 1 + kap (kap = 0: every axis costs the same) */
static FkV3 fk_minv(FkV3 v, FkV3 ax, double kap)
{
    return fk_mulf(fk_add(v, fk_mulf(ax, kap * fk_dot(ax, v))), 1.0 / (1.0 + kap));
}
/* One step: the smallest set of joint turns (least squares, weighted as above) that moves the marker by D.
   A turn w of joint j moves the marker by w x r, r = marker - pivot. With the cost above the answer is
   w_j = Minv_j (r_j x lam), where (sum of the joints' lever matrices) lam = D: one 3x3 solve.
   p = pivots, S = how far the segment below each joint is turned so far, ax0 = bend axes in the clip pose. */
static void fk_minrot_step(int n, FkV3 *p, FkV3 *tip, double S[][9], const FkV3 *ax0, const double *kap, FkV3 D)
{
    FkV3 r[FK_MAX_JOINTS], a[FK_MAX_JOINTS], lam; double A[3][3], b[3], x[3], tr; int j, c, i;
    for (j = 0; j < n; j++) {
        r[j] = fk_sub(*tip, p[j]);
        a[j] = j ? fk_xf_vec(ax0[j], S[j - 1]) : fk_v(0, 0, 0);
    }
    for (c = 0; c < 3; c++) {
        FkV3 e = fk_v(c == 0, c == 1, c == 2), acc = fk_v(0, 0, 0);
        for (j = 0; j < n; j++) acc = fk_add(acc, fk_cross(fk_minv(fk_cross(r[j], e), a[j], kap[j]), r[j]));
        A[0][c] = acc.x; A[1][c] = acc.y; A[2][c] = acc.z;
    }
    tr = (A[0][0] + A[1][1] + A[2][2]) / 3.0;
    for (i = 0; i < 3; i++) A[i][i] += FK_DAMP * tr + 1e-12;
    b[0] = D.x; b[1] = D.y; b[2] = D.z;
    if (!fk_solve3(A, b, x)) return;
    lam = fk_v(x[0], x[1], x[2]);
    for (j = 0; j < n; j++) {
        FkV3 w = fk_minv(fk_cross(r[j], lam), a[j], kap[j]); double ang = fk_len(w), dR[9];
        if (ang < 1e-12) continue;
        fk_rot(dR, fk_mulf(w, 1.0 / ang), ang);
        for (i = j + 1; i < n; i++) p[i] = fk_rot_pt(p[i], p[j], dR);
        *tip = fk_rot_pt(*tip, p[j], dR);
        for (i = j; i < n; i++) fk_r9_mul(S[i], S[i], dR);
    }
}
/* move the marker straight up or down by w */
static void fk_solve_once(int n, const FkV3 *piv, FkV3 tip, FkV3 lift, double w, FkSol *o)
{
    int j, k;
    for (j = 0; j < n; j++) { fk_r9_ident(o->R[j]); o->piv[j] = piv[j]; }
    o->tip = tip; o->sole = 0; o->off_axis = 0;
    if (n == 1) {
        FkV3 v = fk_sub(tip, piv[0]);
        fk_rot(o->R[0], lift, fk_hinge(v, lift, v.z + w));
        o->tip = fk_add(piv[0], fk_xf_vec(v, o->R[0]));
    } else {
        double S[FK_MAX_JOINTS][9], kap[FK_MAX_JOINTS]; FkV3 ax[FK_MAX_JOINTS], tgt = fk_v(tip.x, tip.y, tip.z + w);
        for (j = 0; j < n; j++) {
            fk_r9_ident(S[j]); kap[j] = 0; ax[j] = fk_v(0, 0, 0);
            if (j) {                                              /* bend axis: normal of the two segments the joint joins */
                FkV3 nxt = (j + 1 < n) ? piv[j + 1] : tip, s1 = fk_sub(piv[j], piv[j - 1]), s2 = fk_sub(nxt, piv[j]), cr;
                double l1 = fk_len(s1), l2 = fk_len(s2), sb;
                if (l1 > 1e-6 && l2 > 1e-6) {
                    cr = fk_mulf(fk_cross(s1, s2), 1.0 / (l1 * l2)); sb = fk_len(cr);
                    if (sb > 1e-9) { ax[j] = fk_mulf(cr, 1.0 / sb); kap[j] = FK_BEND_COST * fk_smoothstep(0.05, 0.25, sb); }
                }
            }
        }
        for (k = 0; k < FK_STEPS; k++) fk_minrot_step(n, o->piv, &o->tip, S, ax, kap, fk_mulf(fk_sub(tgt, o->tip), 1.0 / (FK_STEPS - k)));
        for (k = 0; k < FK_POLISH; k++) fk_minrot_step(n, o->piv, &o->tip, S, ax, kap, fk_sub(tgt, o->tip));
        memcpy(o->R[0], S[0], sizeof S[0]);
        for (j = 1; j < n; j++) { double St[9]; fk_r9_tr(St, S[j - 1]); fk_r9_mul(o->R[j], St, S[j]); }
        o->sole = fk_r9_angle(S[n - 1]);
        for (j = 1; j < n; j++) {
            FkV3 u = fk_xf_vec(ax[j], S[j - 1]), l = fk_xf_vec(ax[j], S[j]); double c = fk_dot(u, l), a;
            if (fk_len(ax[j]) < 0.5) continue;
            a = c >= 1 ? 0 : c <= -1 ? 3.14159265358979 : acos(c);
            if (a > o->off_axis) o->off_axis = a;
        }
    }
    for (j = 0; j < n; j++) o->ang[j] = fk_r9_angle(o->R[j]);
}
/* ... by as much of w as the joint limit allows (the share is found by halving, so it changes smoothly with w) */
static void fk_solve_leg(int n, const FkV3 *piv, FkV3 tip, FkV3 lift, double w, double max_angle, FkSol *o)
{
    double lo = 0, hi = 1; int it, j, over = 0;
    fk_solve_once(n, piv, tip, lift, w, o);
    for (j = 0; j < n; j++) if (o->ang[j] > max_angle) over = 1;
    if (!over) return;
    for (it = 0; it < 14; it++) {
        double mid = 0.5 * (lo + hi);
        fk_solve_once(n, piv, tip, lift, w * mid, o);
        for (over = 0, j = 0; j < n; j++) if (o->ang[j] > max_angle) over = 1;
        if (over) hi = mid; else lo = mid;
    }
    fk_solve_once(n, piv, tip, lift, w * lo, o);
}
static double fk_ground(const FkEngine *e, FkV3 p)
{
    float f[3]; f[0] = (float)p.x; f[1] = (float)p.y; f[2] = (float)p.z; return (double)e->get_height(f);
}

/* ------------------------------------------------------------------ one leg */
typedef struct FkLeg {
    void *marker;
    char  id[16]; size_t idlen;
    void *chain[FK_MAX_CHAIN];        /* top wrapper ... marker */
    int   is_joint[FK_MAX_CHAIN];
    int   nchain;
} FkLeg;

static int fk_is_joint_of(const FkEngine *e, void *b, const FkLeg *leg)
{
    size_t n; const char *s = fk_name(e, b, &n);
    return n > FK_PREFIX_LEN + leg->idlen + 1 && !memcmp(s, FK_PREFIX, FK_PREFIX_LEN)
        && !memcmp(s + FK_PREFIX_LEN, leg->id, leg->idlen) && s[FK_PREFIX_LEN + leg->idlen] == '_';
}
/* marker = "footik_<id>", id without '_' */
static int fk_is_marker(const FkEngine *e, void *b, FkLeg *leg)
{
    size_t n, i; const char *s = fk_name(e, b, &n);
    if (n <= FK_PREFIX_LEN || n - FK_PREFIX_LEN >= sizeof leg->id || memcmp(s, FK_PREFIX, FK_PREFIX_LEN)) return 0;
    for (i = FK_PREFIX_LEN; i < n; i++) if (s[i] == '_') return 0;
    memcpy(leg->id, s + FK_PREFIX_LEN, n - FK_PREFIX_LEN); leg->id[n - FK_PREFIX_LEN] = 0; leg->idlen = n - FK_PREFIX_LEN;
    leg->marker = b; return 1;
}
/* the bones from the top wrapper down to the marker; 0 when the leg has no wrapper */
static int fk_build_chain(const FkEngine *e, FkLeg *leg)
{
    void *up[FK_MAX_CHAIN]; int n = 0, top = -1, joints = 0, i; void *b = leg->marker;
    while (b && n < FK_MAX_CHAIN) {
        up[n] = b;
        if (n > 0 && fk_is_joint_of(e, b, leg)) { if (joints < FK_MAX_JOINTS) { top = n; joints++; } }
        n++; b = fk_parent(e, b);
    }
    if (top < 1) return 0;
    leg->nchain = top + 1;
    for (i = 0; i <= top; i++) {
        leg->chain[i] = up[top - i];
        leg->is_joint[i] = (i < top) && fk_is_joint_of(e, up[top - i], leg);
    }
    /* wrappers above the ones we use (more than FK_MAX_JOINTS) are not in the chain; a wrapper needs a child */
    leg->is_joint[top] = 0;
    return joints;
}

/* Returns 1 when the leg was solved (info filled). dt in seconds. ent = body position, up = its up axis. */
static int fk_leg_update(const FkEngine *e, const FkConfig *cfg, FkLeg *leg, FkV3 ent, FkV3 up, double dt, FkLegInfo *info)
{
    FkM34 Wtop, W0[FK_MAX_CHAIN], L, cur[FK_MAX_JOINTS];
    FkV3 piv[FK_MAX_JOINTS], tip, lift, prev;
    FkSol sol; int ji[FK_MAX_JOINTS], i, j, n = 0;
    double leglen = 0, h, want, w, reach;
    void *par = fk_parent(e, leg->chain[0]);

    if (par) fk_world(e, par, &Wtop); else fk_ident(&Wtop);
    if (!fk_finite12(Wtop.m)) return 0;
    /* the pose the clips give: every wrapper of this leg at identity */
    for (i = 0; i < leg->nchain; i++) {
        const FkM34 *pw = i ? &W0[i - 1] : &Wtop;
        if (leg->is_joint[i]) { W0[i] = *pw; fk_local(e, leg->chain[i], &cur[n]); ji[n++] = i; }
        else { fk_local(e, leg->chain[i], &L); if (!fk_finite12(L.m)) return 0; fk_mul(&W0[i], &L, pw); }
    }
    if (n < 1 || leg->nchain < 2) return 0;
    tip = fk_row(&W0[leg->nchain - 1], 3);
    for (j = 0; j < n; j++) piv[j] = fk_row(&W0[ji[j] + 1], 3);         /* the wrapped bone's own origin */
    prev = piv[0];
    for (j = 1; j < n; j++) { leglen += fk_len(fk_sub(piv[j], prev)); prev = piv[j]; }
    leglen += fk_len(fk_sub(tip, prev));
    if (leglen < 1e-3) return 0;
    /* the axis a leg lifts about: horizontal, across the hip-to-foot line */
    lift = fk_cross(up, fk_sub(tip, piv[0]));
    if (!fk_norm(&lift)) { lift = fk_cross(up, fk_v(1, 0, 0)); if (!fk_norm(&lift)) return 0; }
    /* the marker keeps its animated height above the body's base plane, now above the ground under it; the move is
       limited to the reach. Second pass: where the leg could not get there (straight leg, joint limit) the marker
       may have ended a little to the side, so the ground is read again under where it ended. */
    h = fk_dot(fk_sub(tip, ent), up);
    reach = cfg->max_reach; if (reach > cfg->max_reach_frac * leglen) reach = cfg->max_reach_frac * leglen;
    want = fk_ground(e, tip) + h - tip.z;
    w = want; if (w > reach) w = reach; if (w < -reach) w = -reach;
    fk_solve_leg(n, piv, tip, lift, w, cfg->max_angle, &sol);
    w = fk_ground(e, sol.tip) + h - tip.z; if (w > reach) w = reach; if (w < -reach) w = -reach;
    fk_solve_leg(n, piv, tip, lift, w, cfg->max_angle, &sol);
    if (info) {
        double tz = fk_ground(e, sol.tip) + h;
        if (tz > tip.z + reach) tz = tip.z + reach;
        if (tz < tip.z - reach) tz = tip.z - reach;
        memset(info, 0, sizeof *info); memcpy(info->id, leg->id, sizeof info->id); info->joints = n;
        info->want = want; info->gap = sol.tip.z - tz; info->leg_len = leglen;
        info->drift = sqrt((sol.tip.x - tip.x) * (sol.tip.x - tip.x) + (sol.tip.y - tip.y) * (sol.tip.y - tip.y));
        info->sole = sol.sole; info->off_axis = sol.off_axis;
        info->corr[0] = sol.tip.x - tip.x; info->corr[1] = sol.tip.y - tip.y; info->corr[2] = sol.tip.z - tip.z;
        for (j = 0; j < n; j++) {
            info->angle[j] = sol.ang[j];
            info->bend[0] += sol.piv[j].x - piv[j].x; info->bend[1] += sol.piv[j].y - piv[j].y; info->bend[2] += sol.piv[j].z - piv[j].z;
        }
    }
    /* write the wrappers, top down, each eased from what it holds now */
    {
        FkM34 acc; double step = cfg->speed * dt;
        fk_ident(&acc);                                   /* world transform the joints above have applied */
        for (j = 0; j < n; j++) {
            FkM34 Wp, Wpi, M, Mcur, Lnew, tmp; double rt[9], rc[9], rel[9], rct[9]; FkV3 p, ra; double ang; int k, same = 1;
            /* this wrapper's parent in the pose being written, and its pivot there */
            fk_mul(&Wp, &W0[ji[j]], &acc);
            p = fk_add(fk_xf_vec(piv[j], acc.m), fk_row(&acc, 3));
            memcpy(rt, sol.R[j], sizeof rt);
            if (!fk_inv(&Wpi, &Wp)) return 0;
            /* rotation the wrapper applies now, in world terms: Wp^-1 * Lcur * Wp */
            fk_mul(&tmp, &Wpi, &cur[j]); fk_mul(&Mcur, &tmp, &Wp);
            memcpy(rc, Mcur.m, sizeof rc);
            if (fk_finite12(cur[j].m) && fk_r9_ortho(rc)) {
                fk_r9_tr(rct, rc); fk_r9_mul(rel, rct, rt);            /* from current to target */
                ang = fk_r9_axis_angle(rel, &ra);
                if (ang > step && step >= 0) { double rs[9]; fk_rot(rs, ra, step); fk_r9_mul(rt, rc, rs); }
            }
            fk_rot_about(&M, p, rt);
            /* local = Wp * M * Wp^-1 */
            fk_mul(&tmp, &Wp, &M); fk_mul(&Lnew, &tmp, &Wpi);
            if (!fk_finite12(Lnew.m)) return 0;
            for (k = 0; k < 12; k++) if (fabs(Lnew.m[k] - cur[j].m[k]) > 1e-9) { same = 0; break; }
            if (!same) { e->set_local(leg->chain[ji[j]], Lnew.m, 1); if (info) info->wrote++; }
            fk_mul(&acc, &acc, &M);
        }
    }
    return 1;
}

/* All legs of one skeleton. Returns the number of legs solved, -1 when the skeleton has no marker at all
   (the caller may remember that). */
static int fk_update_skeleton(const FkEngine *e, const FkConfig *cfg, void *root, FkV3 ent, FkV3 up, double dt,
                              FkLegInfo *info, int max_info)
{
    void *stack[1024]; int sp = 0, seen = 0, legs = 0, markers = 0;
    if (!root) return -1;
    if (!fk_norm(&up) || up.z < cfg->up_min) return 0;
    stack[sp++] = root;
    while (sp > 0 && seen < FK_MAX_BONES) {
        void *b = stack[--sp]; void **cb, **ce; FkLeg leg;
        seen++;
        if (fk_is_marker(e, b, &leg)) {
            markers++;
            if (legs < FK_MAX_LEGS && fk_build_chain(e, &leg) > 0)
                if (fk_leg_update(e, cfg, &leg, ent, up, dt, (info && legs < max_info) ? &info[legs] : 0)) legs++;
        }
        cb = FK_P(b, e->o.ch_begin, void **); ce = FK_P(b, e->o.ch_end, void **);
        if (cb && ce > cb && (size_t)(ce - cb) < 1024)
            for (; cb < ce; cb++) if (*cb && sp < 1024) stack[sp++] = *cb;
    }
    return markers ? legs : -1;
}
