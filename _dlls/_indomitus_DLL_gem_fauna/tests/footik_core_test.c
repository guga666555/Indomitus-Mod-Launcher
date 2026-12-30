/* Offline test of the foot IK core: a fake engine (bones laid out like the game's eBone, SetLocal,
 * UpdateWorld, GetHeight) carrying the Hierophant skeleton with its foot IK bones, in three clip poses,
 * on flat ground and on 15 degree slopes.   gcc -O2 -o footik_core_test tests/footik_core_test.c -lm
 * 0.17.1 (least-rotation solve): the marker goes straight up or down, so "moved sideways" must stay near 0;
 * whole clips are in footik_clip_test.c.
 */
#include <stdio.h>
#include <stdlib.h>
#include "../src/fx/footik_core.c"
#include "footik_hiero_data.h"

#include "footik_fake.h"

static void check(int cond, const char *what, double v)
{
    if (!cond) { g_fail++; printf("    FAIL %s (%.4f)\n", what, v); }
}

/* one scenario: returns the worst height error over the legs */
static double scenario(const char *title, const double pose[][12], double sx, double sy, int ticks, double dt,
                       const FkConfig *cfg, const double *rootxf, const char *ren_from, const char *ren_to,
                       double tol, int expect_legs, int verbose)
{
    static const char *ids[4] = { "footik_fl", "footik_fr", "footik_hl", "footik_hr" };
    FkLegInfo info[FK_MAX_LEGS]; FkV3 tip0[4], ent = fk_v(0, 0, 0), up = fk_v(0, 0, 1); double worst = 0, h0[4];
    int i, t, legs = 0, wrote_last = 0;
    g_slope_x = sx; g_slope_y = sy; g_ground0 = 0;
    build(pose, rootxf, ren_from, ren_to);
    if (rootxf) { ent = fk_v(rootxf[9], rootxf[10], rootxf[11]); up = fk_v(rootxf[6], rootxf[7], rootxf[8]); fk_norm(&up); g_ground0 = ent.z - sx * ent.x - sy * ent.y; }
    for (i = 0; i < 4; i++) { tip0[i] = wpos(ids[i]); h0[i] = fk_dot(fk_sub(tip0[i], ent), up); }
    g_setlocal = 0;
    for (t = 0; t < ticks; t++) {
        memset(info, 0, sizeof info);
        legs = fk_update_skeleton(&ENG, cfg, g_b[0], ent, up, dt, info, FK_MAX_LEGS);
        wrote_last = 0; for (i = 0; i < legs && i < FK_MAX_LEGS; i++) wrote_last += info[i].wrote;
    }
    printf("%-46s legs %d, SetLocal calls %d (last tick %d)\n", title, legs, g_setlocal, wrote_last);
    check(legs == expect_legs, "leg count", legs);
    for (i = 0; i < 4; i++) {
        FkV3 p = wpos(ids[i]); float f[3] = { (float)p.x, (float)p.y, (float)p.z };
        double err = p.z - t_get_height(f) - h0[i];
        double drift = sqrt((p.x - tip0[i].x) * (p.x - tip0[i].x) + (p.y - tip0[i].y) * (p.y - tip0[i].y));
        if (fabs(err) > worst) worst = fabs(err);
        if (verbose) {
            int k, li = -1; for (k = 0; k < legs && k < FK_MAX_LEGS; k++) if (!strcmp(info[k].id, ids[i] + 7)) li = k;
            printf("    %s  animated height %6.2f  height error %7.3f  moved sideways %5.2f", ids[i] + 7, h0[i], err, drift);
            if (li >= 0) printf("  asked %7.2f  joints %d  angles %6.1f %6.1f %6.1f", info[li].want, info[li].joints,
                                info[li].angle[0] * 57.29578, info[li].angle[1] * 57.29578, info[li].angle[2] * 57.29578);
            printf("\n");
        }
    }
    check(worst <= tol, "height error", worst);
    check(wrote_last == 0, "still writing after settling", wrote_last);
    if (!rootxf && !ren_from) for (i = 0; i < 4; i++) {
        FkV3 p = wpos(ids[i]); double drift = sqrt((p.x - tip0[i].x) * (p.x - tip0[i].x) + (p.y - tip0[i].y) * (p.y - tip0[i].y));
        check(drift <= 0.05, "moved sideways", drift);
    }
    return worst;
}

int main(void)
{
    FkConfig cfg; double t15 = tan(15.0 * 3.14159265358979 / 180.0), w;
    int i;
    fk_default_config(&cfg);

    printf("== flat ground: nothing may be written\n");
    scenario("idle0, flat", hd_idle0, 0, 0, 5, 0.033, &cfg, 0, 0, 0, 1e-6, 4, 0);
    check(g_setlocal == 0, "writes on flat ground", g_setlocal);
    scenario("walk20, flat", hd_walk20, 0, 0, 5, 0.033, &cfg, 0, 0, 0, 1e-6, 4, 0);
    check(g_setlocal == 0, "writes on flat ground", g_setlocal);

    printf("== 15 degree slopes, eased at 240 deg/s, 90 quants of 33 ms\n");
    scenario("idle0, uphill", hd_idle0, t15, 0, 90, 0.033, &cfg, 0, 0, 0, 0.05, 4, 1);
    scenario("idle0, downhill", hd_idle0, -t15, 0, 90, 0.033, &cfg, 0, 0, 0, 0.05, 4, 1);
    scenario("idle0, across", hd_idle0, 0, t15, 90, 0.033, &cfg, 0, 0, 0, 0.05, 4, 1);
    scenario("walk20 (feet lifted), uphill", hd_walk20, t15, 0, 90, 0.033, &cfg, 0, 0, 0, 0.05, 4, 1);
    scenario("walk45 (feet lifted), across", hd_walk45, 0, t15, 90, 0.033, &cfg, 0, 0, 0, 0.05, 4, 1);

    printf("== easing: one quant may turn a joint by at most speed * dt\n");
    {
        FkLegInfo info[FK_MAX_LEGS]; FkM34 l; double r9[9], ang; FkV3 ax;
        g_slope_x = t15; g_slope_y = 0; g_ground0 = 0; build(hd_idle0, 0, 0, 0);
        fk_update_skeleton(&ENG, &cfg, g_b[0], fk_v(0, 0, 0), fk_v(0, 0, 1), 0.033, info, FK_MAX_LEGS);
        fk_local(&ENG, g_b[find("footik_hl_2")], &l); memcpy(r9, l.m, sizeof r9); fk_r9_ortho(r9);
        ang = fk_r9_axis_angle(r9, &ax) * 57.29578;
        printf("    footik_hl_2 after one quant: %.2f degrees (limit %.2f)\n", ang, cfg.speed * 57.29578 * 0.033);
        check(ang <= cfg.speed * 57.29578 * 0.033 + 1e-6 && ang > 1.0, "first-quant step", ang);
    }

    printf("== fewer joints (wrappers renamed so they are not found)\n");
    scenario("idle0, uphill, hl with 2 joints", hd_idle0, t15, 0, 90, 0.033, &cfg, 0, "footik_hl_1", "xootik_hl_1", 0.25, 4, 1);
    {
        /* one joint only (one rename cannot hide two wrappers): the solve directly. The leg swings about the hip. */
        FkSol so; FkV3 piv[1], tip = fk_v(116.8, 143.7, 0.24), lift;
        piv[0] = fk_v(54.5, 32.2, 149.7); lift = fk_cross(fk_v(0, 0, 1), fk_sub(tip, piv[0])); fk_norm(&lift);
        fk_solve_leg(1, piv, tip, lift, 30.0, cfg.max_angle, &so);
        w = so.tip.z - (tip.z + 30.0);
        printf("    one joint: asked +30.0, angle %.1f deg, height error %.4f, leg length kept to %.4f\n", so.ang[0] * 57.29578, w,
               fk_len(fk_sub(so.tip, piv[0])) - fk_len(fk_sub(tip, piv[0])));
        check(fabs(w) < 1e-6, "one-joint height", w);
        check(fabs(fk_len(fk_sub(so.tip, piv[0])) - fk_len(fk_sub(tip, piv[0]))) < 1e-9, "one-joint length", 0);
    }
    printf("== the solve itself: straight up or down, segment lengths kept, joint limit, small input change = small output change\n");
    {
        FkSol so, s2; FkV3 piv[3], tip, lift; double mx = 0, len0[3], d; int k;
        /* front-left leg of idle0 (world): hip, knee, ankle, marker */
        piv[0] = fk_v(54.5, 32.2, 149.7); piv[1] = fk_v(77.0, 100.0, 195.0); piv[2] = fk_v(104.0, 119.0, 74.0); tip = fk_v(116.8, 143.7, 0.24);
        lift = fk_cross(fk_v(0, 0, 1), fk_sub(tip, piv[0])); fk_norm(&lift);
        len0[0] = fk_len(fk_sub(piv[1], piv[0])); len0[1] = fk_len(fk_sub(piv[2], piv[1])); len0[2] = fk_len(fk_sub(tip, piv[2]));
        for (k = -8; k <= 8; k++) {
            double want = k * 10.0;
            fk_solve_leg(3, piv, tip, lift, want, 3.0, &so);
            d = fabs(so.tip.z - tip.z - want); if (d > mx) mx = d;
            d = sqrt((so.tip.x - tip.x) * (so.tip.x - tip.x) + (so.tip.y - tip.y) * (so.tip.y - tip.y)); if (d > mx) mx = d;
            d = fabs(fk_len(fk_sub(so.piv[1], so.piv[0])) - len0[0]); if (d > mx) mx = d;
            d = fabs(fk_len(fk_sub(so.piv[2], so.piv[1])) - len0[1]); if (d > mx) mx = d;
            d = fabs(fk_len(fk_sub(so.tip, so.piv[2])) - len0[2]); if (d > mx) mx = d;
        }
        printf("    -80 .. +80 units: worst height / sideways / length error %.2e units\n", mx);
        check(mx < 1e-3, "exact move", mx);
        fk_solve_leg(3, piv, tip, lift, 0.0, 3.0, &so);
        check(so.ang[0] + so.ang[1] + so.ang[2] < 1e-12, "no move asked = no turn", so.ang[0]);
        fk_solve_leg(3, piv, tip, lift, 80.0, 20.0 / 57.29578, &so);
        printf("    +80 units with a 20 degree joint limit: joints %.1f %.1f %.1f deg, foot raised %.1f\n", so.ang[0] * 57.29578, so.ang[1] * 57.29578, so.ang[2] * 57.29578, so.tip.z - tip.z);
        check(so.ang[0] <= 20.0 / 57.29578 + 1e-9 && so.ang[1] <= 20.0 / 57.29578 + 1e-9 && so.ang[2] <= 20.0 / 57.29578 + 1e-9, "joint limit", 0);
        check(so.tip.z - tip.z > 20.0 && so.tip.z - tip.z < 80.0, "joint limit gives a share of the move", so.tip.z - tip.z);
        /* continuity: nudging the knee of the clip pose or the wanted height by 0.01 units moves no joint pivot by more than 0.1 */
        fk_solve_leg(3, piv, tip, lift, 40.0, 3.0, &so);
        for (mx = 0, k = 0; k < 4; k++) {
            FkV3 q[3]; double want = 40.0; q[0] = piv[0]; q[1] = piv[1]; q[2] = piv[2];
            if (k == 0) q[1].x += 0.01; else if (k == 1) q[1].y += 0.01; else if (k == 2) q[2].z += 0.01; else want += 0.01;
            fk_solve_leg(3, q, tip, lift, want, 3.0, &s2);
            d = fk_len(fk_sub(s2.piv[1], so.piv[1])); if (d > mx) mx = d;
            d = fk_len(fk_sub(s2.piv[2], so.piv[2])); if (d > mx) mx = d;
        }
        printf("    0.01 unit nudges of the input move the solved joints by at most %.4f units\n", mx);
        check(mx < 0.1, "continuity", mx);
    }

    printf("== body moved, turned 40 degrees about up and scaled 1.5 (root transform)\n");
    {
        double c40 = cos(0.6981317), s40 = sin(0.6981317), k = 1.5;
        double xf[12] = { k * c40, k * s40, 0, -k * s40, k * c40, 0, 0, 0, k, 500, -300, 0 };
        xf[11] = t15 * 500;                             /* the body stands on the slope under its centre */
        cfg.max_reach = 200;                            /* the rig is 1.5 times bigger: let it reach */
        cfg.max_reach_frac = 0.5;
        scenario("idle0, uphill, moved / turned / scaled", hd_idle0, t15, 0, 120, 0.033, &cfg, xf, 0, 0, 0.08, 4, 1);
        fk_default_config(&cfg);
    }

    printf("== reach limit: on a 40 degree slope no foot is moved further than the limit\n");
    {
        FkLegInfo info[FK_MAX_LEGS]; int legs = 0; double t40 = tan(40.0 * 3.14159265358979 / 180.0), mx = 0;
        cfg.max_reach = 60;
        g_slope_x = t40; g_slope_y = 0; g_ground0 = 0; build(hd_idle0, 0, 0, 0);
        for (i = 0; i < 200; i++) legs = fk_update_skeleton(&ENG, &cfg, g_b[0], fk_v(0, 0, 0), fk_v(0, 0, 1), 0.033, info, FK_MAX_LEGS);
        for (i = 0; i < legs; i++) {
            char nm[64]; FkV3 p; double moved;
            snprintf(nm, sizeof nm, "footik_%.15s", info[i].id); p = wpos(nm);
            moved = p.z - 0.24;
            printf("    %s asked %.1f, foot moved %.1f (limit %.1f), joints turned %.0f %.0f %.0f deg\n", info[i].id, info[i].want, moved,
                   cfg.max_reach, info[i].angle[0] * 57.29578, info[i].angle[1] * 57.29578, info[i].angle[2] * 57.29578);
            if (fabs(moved) > mx) mx = fabs(moved);
        }
        check(mx <= cfg.max_reach + 0.5 && mx > cfg.max_reach - 0.5, "reach limit", mx);
        fk_default_config(&cfg);
    }

    printf("== a skeleton without markers answers -1; a tilted body is left alone\n");
    {
        int r;
        build(hd_idle0, 0, 0, 0);
        r = fk_update_skeleton(&ENG, &cfg, g_b[find("def-spine_011")], fk_v(0, 0, 0), fk_v(0, 0, 1), 0.033, 0, 0);
        check(r == -1, "no-marker answer", r);
        g_setlocal = 0; g_slope_x = t15;
        r = fk_update_skeleton(&ENG, &cfg, g_b[0], fk_v(0, 0, 0), fk_v(1, 0, 0.2), 0.033, 0, 0);
        check(r == 0 && g_setlocal == 0, "tilted body", r);
    }
    printf(g_fail ? "\n%d FAILED\n" : "\nALL OK\n", g_fail);
    return g_fail ? 1 : 0;
}
