/* the engine's pool of unit ids, copied step by step (1.069: constructor exe+0x562F00, allocate 0x5632C0, take 0x5630B0, release 0x563120, clock 0xA7E990 = +1 per step
   of the simulation, delay 0xA7FAA0, rebase 0x5634A0). A binary tree over 1024 leaves of 32 ids: every node knows how many are free below it and when the last release
   there is forgotten (60000 steps, some 20 minutes) ; the search takes the child whose release is longer ago, the left one if both are forgotten. So a freed id is
   the last one to come back. The ids here are relative: 0 = 0x8000. Page test only */
#define P_COUNT 0x7FFF
#define P_LEV 10
#define P_DELAY 60000
typedef struct { uint32_t bits[1024]; struct { int free, stamp; } n[2048]; int now; } Pool;
static void p_count(Pool *p, int node, int level)
{
    int size = 32 << (P_LEV - level), n = P_COUNT - (node - ((1 << level) - 1)) * size;
    p->n[node].free = n > size ? size : n < 0 ? 0 : n; p->n[node].stamp = 0;
    if (level < P_LEV) { p_count(p, 2 * node + 1, level + 1); p_count(p, 2 * node + 2, level + 1); }
}
static int p_take(Pool *p, int id)                                        /* 0 = it is not free */
{
    uint32_t b = 1u << (id & 31);
    if (id < 0 || id >= P_COUNT || p->bits[id >> 5] & b) return 0;
    p->bits[id >> 5] |= b;
    for (int n = (id >> 5) + 1023; ; n = (n - 1) >> 1) { p->n[n].free--; if (!n) return 1; }
}
static void p_init(Pool *p) { memset(p, 0, sizeof *p); p_count(p, 0, 0); p_take(p, 0); }
static int p_get(Pool *p, int node, int level)
{
    if (!p->n[node].free) return -1;
    if (level == P_LEV) {
        int w = node - 1023, b = 0;
        while (p->bits[w] >> b & 1) b++;
        p->bits[w] |= 1u << b; p->n[node].free--;
        return w * 32 + b;
    }
    int l = 2 * node + 1, a = p->n[l].stamp - p->now, b = p->n[l + 1].stamp - p->now, right = (b > 0 ? b : 0) < (a > 0 ? a : 0), id = p_get(p, l + right, level + 1);
    if (id < 0) id = p_get(p, l + !right, level + 1);
    if (id >= 0) p->n[node].free--;
    return id;
}
static int p_new(Pool *p) { return p_get(p, 0, 0); }
static void p_free(Pool *p, int id)
{
    uint32_t b = 1u << (id & 31);
    if (id < 0 || id >= P_COUNT || !(p->bits[id >> 5] & b)) return;
    p->bits[id >> 5] &= ~b;
    for (int n = (id >> 5) + 1023; ; n = (n - 1) >> 1) { p->n[n].free++; p->n[n].stamp = p->now + P_DELAY; if (!n) return; }
}
static void p_step(Pool *p, int steps)
{
    p->now += steps;
    if (p->now <= P_DELAY) return;
    for (int i = 0; i < 2047; i++) p->n[i].stamp = p->n[i].stamp > p->now ? p->n[i].stamp - p->now : 0;
    p->now = 0;
}
