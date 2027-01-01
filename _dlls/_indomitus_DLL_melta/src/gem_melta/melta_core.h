/*
 * GEM Melta core: the cone blast decisions, with no engine access (the bench runs this file on fake data).
 * Units are engine units (20 = 1 m) unless a name says Mm.
 *
 * MELTA_BREAK=<n> builds a copy that is wrong on purpose; the bench must fail on each (run_tests.sh).
 */
#ifndef MELTA_CORE_H
#define MELTA_CORE_H
#include <math.h>
#include <string.h>

#ifndef MELTA_BREAK
#define MELTA_BREAK 0
#endif

typedef struct {
    double len, full;       /* reach, full-power distance */
    double tanHalf;         /* tan(half angle) */
    double b1, b2;          /* band 1 / band 2 end, as a share of (len - full) */
    double nearR, tanNear;  /* 0.1.6 muzzle column: half width at least min(nearR, ahead * tanNear); nearR 0 = a plain cone */
} MCone;

/* band of a hit at distance d from the apex: 0 full power .. 3 scorch, -1 out of reach (or not a distance) */
static int mc_band(const MCone *c, double d)
{
    double span = c->len - c->full;
    if (span < 0) span = 0;
    if (!(d >= 0) || !(d <= c->len)) return -1;
#if MELTA_BREAK == 1
    if (d <= c->full + c->b1 * span) return 0;      /* broken: band 1 counted as full power */
#endif
    if (d <= c->full) return 0;
    if (d <= c->full + c->b1 * span) return 1;
    if (d <= c->full + c->b2 * span) return 2;
    return 3;
}

/* is the point p (a body centre with radius r) touched by the cone from apex a along the unit axis x?
   The reach is tested against the body's surface (centre distance - r); the band comes later from the entry point.
   The widening by r shrinks towards the muzzle (never more than half the distance ahead): a unit standing beside the
   gun is not in the cone.
   out: straight distance apex -> p, tangent of its angle off the axis */
static int mc_inside(const MCone *c, const double *a, const double *x, const double *p, double r, double *dist, double *offTan)
{
    double v[3] = { p[0] - a[0], p[1] - a[1], p[2] - a[2] };
    double ax = v[0]*x[0] + v[1]*x[1] + v[2]*x[2];
    double d2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
    if (!(ax > 0) || !(d2 < 1e14)) return 0;
    double d = sqrt(d2);
    if (d > c->len + r) return 0;
    double perp2 = d2 - ax * ax, perp = perp2 > 0 ? sqrt(perp2) : 0;
#if MELTA_BREAK == 11
    double w = r;                                   /* broken 11: full widening at the muzzle, the neighbour is "in the cone" */
#else
    double w = r < 0.5 * ax ? r : 0.5 * ax;
#endif
    double half = ax * c->tanHalf;
#if MELTA_BREAK != 12
    if (c->nearR > 0) {                             /* the blast leaves the muzzle as a column: opens at tanNear, nearR wide until the cone is wider */
        double nr = ax * c->tanNear;
        if (nr > c->nearR) nr = c->nearR;
        if (nr > half) half = nr;
    }
#endif                                              /* broken 12: no muzzle column */
#if MELTA_BREAK != 2
    if (perp > half + w) return 0;
#endif                                              /* broken 2: no angle test, a half space */
    *dist = d; *offTan = perp / ax;
    return 1;
}

/* one thing a line meets, front to back */
enum { MH_TERRAIN = 1, MH_SELF, MH_MAN, MH_UNIT, MH_PROP, MH_FLORA };       /* MH_FLORA: a plant, the blast passes it and it gets its event */
typedef struct {
    int cls;                /* MH_* */
    float dist;             /* from the line's start */
    float pt[3];            /* where */
    const void *ent, *vol;
    float thickMm;          /* MH_PROP: armour of the volume; below 0 = could not be read: it blocks */
} MHit;

#define MC_PROPS 8
#define MC_VOLS  192     /* = the most hits a line can carry (M_HITS): the walk can always tell a volume it has met */
typedef struct {
    int reached;            /* the candidate was met before anything blocked */
    int entry;              /* index of the first hit on the candidate, -1 */
    int stop;               /* index of the hit that blocked the line, -1 = nothing */
    const void *props[MC_PROPS]; int nprops;    /* light cover burned through */
    double burnedMm;
    double lastMan;         /* distance of the last man the line passed before the entry / stop, -1 = none (0.1.7) */
} MWalk;

/* walk the hits of one line. cand = the unit this line is for (NULL = the axis line: nothing to reach).
   Men pass. A prop passes while its volume is at most lightMm thick and the line has not burned more than budgetMm.
   Terrain, any other unit, thicker props and props of unknown thickness block. */
static void mc_walk(const MHit *h, int n, const void *cand, double lightMm, double budgetMm, MWalk *w)
{
    const void *vols[MC_VOLS]; int nv = 0;
    memset(w, 0, sizeof *w); w->entry = w->stop = -1; w->lastMan = -1;
    for (int i = 0; i < n; i++) {
        if (h[i].cls == MH_SELF) continue;
        if (cand && h[i].ent == cand) { w->reached = 1; w->entry = i; return; }
        if (h[i].cls == MH_TERRAIN || h[i].cls == MH_UNIT) { w->stop = i; return; }
#if MELTA_BREAK == 3
        if (h[i].cls == MH_MAN) { w->stop = i; return; }       /* broken: the first man absorbs the blast */
#endif
        if (h[i].cls == MH_MAN) { w->lastMan = h[i].dist; continue; }
        int k;
        if (h[i].cls == MH_FLORA) {
            k = 0; while (k < w->nprops && w->props[k] != h[i].ent) k++;
            if (k == w->nprops && w->nprops < MC_PROPS) w->props[w->nprops++] = h[i].ent;
            continue;
        }
        /* a prop volume: count each volume once */
        k = 0; while (k < nv && vols[k] != h[i].vol) k++;
        if (k < nv) continue;
        double t = h[i].thickMm;
#if MELTA_BREAK == 4
        if (!(t >= 0) || t > lightMm) { w->stop = i; return; }  /* broken: no burn budget */
#else
        if (!(t >= 0) || t > lightMm || w->burnedMm + t > budgetMm || nv == MC_VOLS) { w->stop = i; return; }
#endif
        w->burnedMm += t;
        if (nv < MC_VOLS) vols[nv++] = h[i].vol;
        k = 0; while (k < w->nprops && w->props[k] != h[i].ent) k++;
        if (k == w->nprops && w->nprops < MC_PROPS) w->props[w->nprops++] = h[i].ent;
    }
}

/* a unit the blast reached */
typedef struct {
    const void *ent;
    int cls;                /* MH_MAN or MH_UNIT */
    int band;
    double dist;            /* apex -> entry point */
    double offTan;          /* tangent of the angle of its centre off the axis */
    float pt[3];            /* entry point */
    double lastMan;         /* last man its line passed before the entry, -1 = none (0.1.7) */
} MVictim;

/* keep the cap nearest victims, each entity once (at its nearest entry), ordered by entry distance. 1 = v went in */
static int mc_add_victim(MVictim *a, int *n, int cap, const MVictim *v)
{
    for (int i = 0; i < *n; i++) if (a[i].ent == v->ent) {
#if MELTA_BREAK != 10
        if (!(v->dist < a[i].dist)) return 0;
        for (int k = i; k + 1 < *n; k++) a[k] = a[k + 1];       /* met again nearer: out, and back in at its place */
        (*n)--;
        break;
#else
        return 0;                                   /* broken 10: the first entry of a unit stays */
#endif
    }
    if (cap < 1) return 0;
#if MELTA_BREAK != 8
    if (*n >= cap) { if (!(v->dist < a[cap - 1].dist)) return 0; *n = cap - 1; }
#endif                                              /* broken 8: the cap is ignored (the bench array has room) */
    int i = (*n)++;
    while (i > 0 && a[i - 1].dist > v->dist) { a[i] = a[i - 1]; i--; }
    a[i] = *v;
    return 1;
}

/* is a the better target for the round: the smaller angle off the axis, ties the nearer one */
static int mc_better(const MVictim *a, const MVictim *b)
{
    return a->offTan < b->offTan - 1e-9 || (fabs(a->offTan - b->offTan) <= 1e-9 && a->dist < b->dist);
}

/* among reached units that are not men: the best target. -1 = none */
static int mc_pick(const MVictim *v, int n)
{
    int best = -1;
    for (int i = 0; i < n; i++) {
#if MELTA_BREAK != 5
        if (v[i].cls != MH_UNIT) continue;
#endif                                              /* broken 5: a man may take the round */
        if (best < 0 || mc_better(&v[i], &v[best])) best = i;
    }
    return best;
}

/* the short list of units that may take the round: when it is full the worst target leaves, so the best one of all
   that were offered is always in it. 1 = v went in */
static int mc_add_hard(MVictim *a, int *n, int cap, const MVictim *v)
{
    for (int i = 0; i < *n; i++) if (a[i].ent == v->ent) return 0;
    if (cap < 1) return 0;
    if (*n < cap) { a[(*n)++] = *v; return 1; }
#if MELTA_BREAK == 9
    return 0;                                       /* broken 9: the first cap units stay */
#else
    int w = 0;
    for (int i = 1; i < *n; i++) if (mc_better(&a[w], &a[i])) w = i;
    if (!mc_better(v, &a[w])) return 0;
    a[w] = *v;
    return 1;
#endif
}

/* what takes the one real round. axisCls = class of what stopped the axis line (0 = the axis is clear).
   1 = the axis stop, 2 = the unit hv[*pick], 0 = nothing (the round is ended).
   A unit on the aim line always takes it. Terrain or a wall on the aim line takes it only when no vehicle / big creature
   was reached anywhere in the cone: the blast must not waste its one round on the ground in front of a tank. */
static int mc_target(int axisCls, const MVictim *hv, int nh, int *pick)
{
    *pick = -1;
    if (axisCls == MH_UNIT) return 1;
#if MELTA_BREAK == 7
    if (axisCls) return 1;                          /* broken: any wall on the aim line takes the round */
#endif
    int k = mc_pick(hv, nh);
    if (k >= 0) { *pick = k; return 2; }
    return axisCls ? 1 : 0;
}

/* where the real round is born and how it is rated: target point t, apex a (axis = the shot's own direction, used when
   t is the apex itself). The distance is measured here, apex -> t, not taken from the caller.
   born = standoff in front of t on the line a -> t (the apex itself when the target is nearer than the standoff),
   flown = the distance the engine must believe the round has already flown, limit = its distance limit. */
static void mc_delivery(const double *a, const float *t, double standoff, double pad, const double *axis, float *born, double *dir, float *flown, float *limit)
{
    double v[3] = { t[0] - a[0], t[1] - a[1], t[2] - a[2] };
    double n = sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
    if (!(n >= 1e-3)) { for (int i = 0; i < 3; i++) { dir[i] = axis[i]; born[i] = (float)a[i]; } n = 0; }
    else for (int i = 0; i < 3; i++) dir[i] = v[i] / n;
    double back = standoff < n ? standoff : n;
    if (n > 0) for (int i = 0; i < 3; i++) born[i] = (float)(t[i] - dir[i] * back);
#if MELTA_BREAK == 6
    *flown = 0;                                     /* broken: rated as a point-blank hit */
#else
    *flown = (float)(n - back);
#endif
    *limit = (float)(n + pad);
}

/* 0.1.7, the round travels: it is born at the apex and flies to t at its own speed, so it arrives when a blast of that
   speed would. With a man on the line (lastMan = distance of the last one before t, below 0 = none) it is born margin
   past him, never nearer to t than the standoff, and slowed by *speedK so that it still arrives at the same time, but
   never below minShare of its speed. flown = the distance it starts with: the engine adds the rest in flight. */
static void mc_travel(const double *a, const float *t, double standoff, double pad, const double *axis, double lastMan, double margin, double minShare,
                      float *born, double *dir, float *flown, float *limit, double *speedK)
{
    double v[3] = { t[0] - a[0], t[1] - a[1], t[2] - a[2] };
    double n = sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]), b = 0;
    if (!(n >= 1e-3)) { for (int i = 0; i < 3; i++) dir[i] = axis[i]; n = 0; }
    else for (int i = 0; i < 3; i++) dir[i] = v[i] / n;
    double back = standoff < n ? standoff : n;
#if MELTA_BREAK != 13
    if (lastMan >= 0) { b = lastMan + margin; if (b > n - back) b = n - back; if (b < 0) b = 0; }
#endif                                              /* broken 13: born at the muzzle with a man on the line: he takes the round */
    for (int i = 0; i < 3; i++) born[i] = (float)(a[i] + dir[i] * b);
    *flown = (float)b;
    *limit = (float)(n + pad);
    double k = n > 0 ? (n - b) / n : 1;
#if MELTA_BREAK != 14
    if (k < minShare) k = minShare;
#endif                                              /* broken 14: no floor, a round born at the standoff crawls */
    if (!(k <= 1)) k = 1;
    *speedK = k;
}

#endif
