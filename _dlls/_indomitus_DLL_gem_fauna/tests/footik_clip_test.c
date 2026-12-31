/* GEM Fauna 0.17.1 - whole-clip test of the foot IK: the Hierophant's walk and turn clips played at the quant rate
 * (30 a second) on the fake engine, the body walking or turning over flat ground, a 15 degree slope and a slope with
 * bumps, the real core solving every quant. What is checked is what shows in the game as a glitch:
 *   - flat ground: nothing is written at all
 *   - a foot the clip plants stays on the ground, a foot the clip lifts stays that high above it
 *   - the leg's pose does not jump: the move of the joints from one quant to the next stays small
 *   - the foot gets no jolts the clip does not have (acceleration added to the clip's)
 * The same clips with the 0.17.0 solve gave: feet up to 1.06 m off, joints jumping up to 9 m in one quant, 1392 m/s2.
 * Fixture: tests/footik_clips.bin = the local matrices of the 23 bones above the four markers (float32), made from
 * the mod's walk_fwd_v01 (speed 0.4) and turn_90_lwd (speed 0.5).
 *   gcc -O2 -o footik_clip_test tests/footik_clip_test.c -lm && ./footik_clip_test tests/footik_clips.bin
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../src/fx/footik_core.c"
#include "footik_hiero_data.h"
#include "footik_fake.h"

#define MAXQ 256
static int g_terrain; static double g_tan15;
static double hashn(int ix, int iy) { unsigned h = (unsigned)ix * 374761393u + (unsigned)iy * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0 - 0.5; }
static double grid_h(int ix, int iy)
{
    double x = ix * 40.0, y = iy * 40.0, z = 0;
    if (g_terrain == 1 || g_terrain == 3) z += g_tan15 * x;
    if (g_terrain == 2) z += g_tan15 * y;
    if (g_terrain == 3) z += 30.0 * sin(x / 260.0) * cos(y / 310.0) + 12.0 * sin(x / 75.0 + 1.0) * sin(y / 90.0) + 6.0 * hashn(ix, iy);
    return floor(z * 10.0 + 0.5) / 10.0;
}
static float clip_height(const float *p)            /* bilinear on a 2 m grid, like a heightmap */
{
    double gx = p[0] / 40.0, gy = p[1] / 40.0; int ix = (int)floor(gx), iy = (int)floor(gy); double u = gx - ix, v = gy - iy;
    if (g_terrain == 0) return 0;
    return (float)(grid_h(ix, iy) * (1 - u) * (1 - v) + grid_h(ix + 1, iy) * u * (1 - v) + grid_h(ix, iy + 1) * (1 - u) * v + grid_h(ix + 1, iy + 1) * u * v);
}
static double H(double x, double y) { float f[3]; f[0] = (float)x; f[1] = (float)y; f[2] = 0; return clip_height(f); }

static int g_nsel, g_sel[HD_NBONES]; static const float *g_frame; static FkM34 g_E;
static int is_wrapper(const char *n) { return !strncmp(n, "footik_", 7) && strchr(n + 7, '_'); }
static void clip_local(int i, FkM34 *l)
{
    int k, q;
    if (is_wrapper(hd_name[i])) { fk_ident(l); return; }
    for (k = 0; k < g_nsel; k++) if (g_sel[k] == i) { for (q = 0; q < 12; q++) l->m[q] = g_frame[k * 12 + q]; return; }
    memcpy(l->m, hd_idle0[i], 96);
}
static void clip_world(int i, FkM34 *w)
{
    FkM34 l, pw;
    clip_local(i, &l);
    if (hd_parent[i] < 0) { fk_mul(w, &l, &g_E); return; }
    clip_world(hd_parent[i], &pw); fk_mul(w, &l, &pw);
}
static int g_bad;
static void limit(const char *what, double got, double max, const char *unit)
{
    printf("    %-58s %8.1f %-5s (limit %.0f)%s\n", what, got, unit, max, got <= max ? "" : "   FAILED");
    if (!(got <= max)) g_bad++;
}

static void run(const char *title, const float *frames, int T, double dt, double v, double yawrate, int terrain)
{
    static const char *ids[4] = { "fl", "fr", "hl", "hr" };
    static double ik[MAXQ][4][3], cl[MAXQ][4][3], err[MAXQ][4], pen[MAXQ][4], hclip[MAXQ][4], bend[MAXQ][4][3];
    FkEngine eng = ENG; FkConfig cfg; FkLegInfo info[FK_MAX_LEGS];
    double x = 0, y = 0, yaw = 0.3, planted = 0, lifted = 0, inground = 0, jump = 0, acc = 0, off = 0, turn = 0, sole = 0;
    int t, k, i, mi[4], writes0;
    if (T > MAXQ) T = MAXQ;
    g_terrain = terrain; eng.get_height = clip_height; fk_default_config(&cfg);
    build(hd_idle0, NULL, NULL, NULL); writes0 = g_setlocal;
    for (k = 0; k < 4; k++) { char nm[32]; snprintf(nm, sizeof nm, "footik_%s", ids[k]); mi[k] = find(nm); }
    for (t = 0; t < T; t++) {
        FkM34 w, l; FkV3 pos; int legs;
        x += v * 20.0 * dt * cos(yaw); y += v * 20.0 * dt * sin(yaw); yaw += yawrate * 3.14159265358979 / 180.0 * dt;
        pos = fk_v(x, y, H(x, y));
        fk_ident(&g_E); g_E.m[0] = cos(yaw); g_E.m[1] = sin(yaw); g_E.m[3] = -sin(yaw); g_E.m[4] = cos(yaw); g_E.m[9] = pos.x; g_E.m[10] = pos.y; g_E.m[11] = pos.z;
        g_frame = frames + (size_t)t * g_nsel * 12;
        for (i = 0; i < HD_NBONES; i++) {                  /* what the animation step does: every bone but the wrappers */
            if (is_wrapper(hd_name[i])) continue;
            clip_local(i, &l);
            if (i == 0) { FkM34 r; fk_mul(&r, &l, &g_E); l = r; }
            memcpy(g_b[i] + OFF.local, l.m, 96);
        }
        mark_dirty(g_b[0]);
        memset(info, 0, sizeof info);
        legs = fk_update_skeleton(&eng, &cfg, g_b[0], pos, fk_v(0, 0, 1), dt, info, FK_MAX_LEGS);
        for (k = 0; k < 4; k++) {
            FkV3 p, c; int q;
            fk_world(&eng, g_b[mi[k]], &w); p = fk_row(&w, 3);
            clip_world(mi[k], &w); c = fk_row(&w, 3);
            ik[t][k][0] = p.x; ik[t][k][1] = p.y; ik[t][k][2] = p.z; cl[t][k][0] = c.x; cl[t][k][1] = c.y; cl[t][k][2] = c.z;
            hclip[t][k] = c.z - pos.z;
            err[t][k] = p.z - (H(p.x, p.y) + hclip[t][k]);
            pen[t][k] = H(p.x, p.y) - p.z + (hclip[t][k] < 0 ? hclip[t][k] : 0);
            for (q = 0; q < legs; q++) if (!strcmp(info[q].id, ids[k])) {
                int z;
                for (z = 0; z < 3; z++) { bend[t][k][z] = info[q].bend[z]; if (info[q].angle[z] > turn) turn = info[q].angle[z]; }
                if (info[q].off_axis > off) off = info[q].off_axis;
                if (info[q].sole > sole) sole = info[q].sole;
            }
        }
    }
    printf("%s (%d quants of %.0f ms)\n", title, T, dt * 1000.0);
    if (terrain == 0) { limit("wrapper matrices written", g_setlocal - writes0, 0, ""); return; }
    for (k = 0; k < 4; k++) for (t = 30; t < T - 1; t++) {  /* the first second is the easing in from the clip pose */
        double a2 = 0, dj = 0; int q;
        if (hclip[t][k] < 5.0) { if (fabs(err[t][k]) > planted) planted = fabs(err[t][k]); }
        else if (fabs(err[t][k]) > lifted) lifted = fabs(err[t][k]);
        if (pen[t][k] > inground) inground = pen[t][k];
        for (q = 0; q < 3; q++) {
            double ai = ik[t + 1][k][q] - 2 * ik[t][k][q] + ik[t - 1][k][q], ac = cl[t + 1][k][q] - 2 * cl[t][k][q] + cl[t - 1][k][q];
            a2 += (ai - ac) * (ai - ac);
            dj += (bend[t][k][q] - bend[t - 1][k][q]) * (bend[t][k][q] - bend[t - 1][k][q]);
        }
        dj = sqrt(dj); if (dj > jump) jump = dj;
        a2 = sqrt(a2) / (dt * dt) / 20.0; if (a2 > acc) acc = a2;
    }
    limit("planted foot off the ground by", planted * 5.0, 3.0, "cm");
    limit("lifted foot off its animated height by", lifted * 5.0, 5.0, "cm");
    limit("foot inside the ground by", inground * 5.0, 3.0, "cm");
    limit("joints moved by the solve, change in one quant", jump * 5.0, 100.0, "cm");
    limit("acceleration added to the foot", acc, 150.0, "m/s2");
    limit("largest joint turn", turn * 57.29578, 60.0, "deg");
    printf("    (knee / ankle turned off its own bend axis by up to %.0f deg, sole turned by up to %.0f deg)\n", off * 57.29578, sole * 57.29578);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "tests/footik_clips.bin";
    FILE *f = fopen(path, "rb"); char magic[4]; int nclips, c;
    (void)wpos; (void)g_fail;
    if (!f) { printf("cannot open %s\n", path); return 2; }
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "FKCL", 4) || fread(&g_nsel, 4, 1, f) != 1 || fread(&nclips, 4, 1, f) != 1 ||
        g_nsel < 1 || g_nsel > HD_NBONES || fread(g_sel, 4, (size_t)g_nsel, f) != (size_t)g_nsel) { printf("bad fixture %s\n", path); return 2; }
    g_tan15 = tan(15.0 * 3.14159265358979 / 180.0);
    for (c = 0; c < nclips; c++) {
        char name[17] = { 0 }, title[96]; int T; float dt, v, yawrate; float *fr;
        if (fread(name, 1, 16, f) != 16 || fread(&T, 4, 1, f) != 1 || fread(&dt, 4, 1, f) != 1 || fread(&v, 4, 1, f) != 1 || fread(&yawrate, 4, 1, f) != 1) { printf("bad fixture\n"); return 2; }
        fr = malloc((size_t)T * g_nsel * 12 * sizeof(float));
        if (fread(fr, sizeof(float), (size_t)T * g_nsel * 12, f) != (size_t)T * g_nsel * 12) { printf("short fixture\n"); return 2; }
        printf("== %s: body moving %.1f m/s, turning %.1f deg/s\n", name, v, yawrate);
        snprintf(title, sizeof title, "  flat ground"); run(title, fr, T, dt, v, yawrate, 0);
        snprintf(title, sizeof title, "  15 degree slope, along"); run(title, fr, T, dt, v, yawrate, 1);
        snprintf(title, sizeof title, "  15 degree slope, across"); run(title, fr, T, dt, v, yawrate, 2);
        snprintf(title, sizeof title, "  15 degree slope with bumps"); run(title, fr, T, dt, v, yawrate, 3);
        free(fr);
    }
    fclose(f);
    printf(g_bad ? "\nfootik_clip_test: FAILED (%d)\n" : "\nfootik_clip_test: ALL OK\n", g_bad);
    return g_bad ? 1 : 0;
}
