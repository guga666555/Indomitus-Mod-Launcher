/* 0.1.59: test_ammo_icon.exe <exe> ... : maps each exe, installs the two call patches, then runs the PATCHED call bytes on fake men */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CORE_MOD_LINK 4
#define LK_TAG 0x60
#define LK_TAGNAME 0x40
static char cfg_mtag[48] = "melee"; static size_t cfg_mtag_len = 5;
static uint8_t *g_x; static uint8_t *g_at[4]; static int g_np;
static uint8_t *core_exe_base(void) { return g_x; }
static int core_ini_int(const char *s, const char *k, int d) { (void)s; (void)k; return d; }
static void core_log(int m, const char *f, ...) { (void)m; va_list a; va_start(a, f); printf("  "); vprintf(f, a); printf("\n"); va_end(a); }
static int core_patch_code(int m, const char *n, void *a, size_t l, const void *e, const void *b)
{ (void)m; (void)n; (void)e; DWORD o; if (!VirtualProtect(a, l, PAGE_EXECUTE_READWRITE, &o)) return 0; memcpy(a, b, l); VirtualProtect(a, l, o, &o); g_at[g_np++] = a; return 1; }
#include "../link/ammo_icon.h"
static int bad; static void ck(int c, const char *w) { printf("  %-78s %s\n", w, c ? "OK" : "FAIL"); if (!c) bad++; }
static uint8_t tags[8][3 * LK_TAG], defs[8][0x1200], items[8][0x100], man[0x600], comp[0x40], part[0x100], inv[0x40]; static uint8_t *list[8];
static void tag(int i, int k, const char *s)
{ uint8_t *t = tags[i] + k * LK_TAG + LK_TAGNAME; size_t n = strlen(s); static char lg[8][64]; static int q;
  if (n > 15) { strcpy(lg[q], s); *(char **)t = lg[q++]; *(size_t *)(t + 0x18) = 31; } else { memcpy(t, s, n + 1); *(size_t *)(t + 0x18) = 15; }
  *(size_t *)(t + 0x10) = n; }
static void item(int i, const char *a, const char *b, const char *c, int rounds)
{ tag(i, 0, a); tag(i, 1, b); tag(i, 2, c); *(uint8_t **)(defs[i] + 0x11E0) = tags[i]; *(uint8_t **)(defs[i] + 0x11E8) = tags[i] + sizeof tags[i];
  *(uint8_t **)(items[i] + 0x40) = defs[i]; *(int *)(items[i] + 0xDC) = rounds; }
static void carry(int n, const int *k) { for (int i = 0; i < n; i++) list[i] = items[k[i]]; *(uint8_t ***)(inv + 0x10) = list; *(uint8_t ***)(inv + 0x18) = list + n; }
static int tot(void *u, uint8_t *i) { (void)u; return *(int *)(i + 0xDC); }
/* run the call bytes at a site as the engine does: item in rcx, man in r13 (A) / man in rcx, item in rdx (B) */
static int run(uint8_t *site, void *rcx, void *rdx, void *r13)
{ uint8_t *t = site + 5 + *(int32_t *)(site + 1); int r;
  __asm__ volatile("subq $48,%%rsp\n movq %4,%%r13\n call *%%rax\n addq $48,%%rsp" : "=a"(r), "+c"(rcx), "+d"(rdx) : "0"(t), "r"(r13)
                   : "r8", "r9", "r10", "r11", "r13", "cc", "memory", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5"); return r; }
int main(int c, char **v)
{
    enum { KNIFE, RIFLE, PISTOL, GRENADE, DRYKNIFE };
    item(KNIFE, "weapon", "weapon_guardknife", "melee", 999); item(RIFLE, "weapon", "rifle", "bullet", 0); item(PISTOL, "weapon", "a_name_longer_than_15", "pistol", 7);
    item(GRENADE, "grenade", "throwing", "explosive", 1); item(DRYKNIFE, "weapon", "MELEE", "pistol", 0);
    *(uint8_t **)(man + 0x578) = comp; *(uint8_t **)(comp + 0x28) = part; *(uint8_t **)(part + 0xA0) = inv; man[0x30] = 4;
    for (int i = 1; i < c; i++) {
        printf("%s\n", v[i]); g_np = 0; g_x = (uint8_t *)LoadLibraryExA(v[i], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!g_x) { ck(0, "exe mapped"); continue; }
        ck(ai_attach() == 2 && g_np == 2, "both calls found and repointed");
        if (g_np != 2) continue;
        ck(g_ai_comp == 0x578 && g_ai_c2 == 0x28 && g_ai_inv == 0xA0, "inventory offsets 578 / 28 / A0");
        g_ai_total = tot;
        #define A(k) run(g_at[0], items[k], (void *)0x1234, man)
        #define B(k) run(g_at[1], man, items[k], NULL)
        carry(2, (int[]){ RIFLE, KNIFE });
        ck(A(KNIFE) == 0 && A(RIFLE) == 0, "dry rifle + knife: nothing loaded, so the marker shows");
        ck(B(KNIFE) == 0, "dry rifle + knife: the knife gives no pistol icon");
        *(int *)(items[RIFLE] + 0xDC) = 30;
        ck(A(RIFLE) == 30 && B(RIFLE) == 30 && B(KNIFE) == 0, "loaded rifle + knife: the rifle counts, the knife does not");
        *(int *)(items[RIFLE] + 0xDC) = 0;
        carry(2, (int[]){ KNIFE, PISTOL });
        ck(A(KNIFE) == 0 && A(PISTOL) == 7 && B(PISTOL) == 7, "blade + loaded pistol (commissar): the real pistol counts");
        carry(1, (int[]){ KNIFE });
        ck(A(KNIFE) == 999 && B(KNIFE) == 999, "blade only: engine's answer, no marker");
        carry(2, (int[]){ KNIFE, GRENADE });
        ck(A(KNIFE) == 999 && B(KNIFE) == 999, "blade + grenades: engine's answer, no marker");
        carry(2, (int[]){ RIFLE, DRYKNIFE });
        ck(A(DRYKNIFE) == 0, "empty blade, tag in capitals");
        man[0x30] = 0; carry(2, (int[]){ RIFLE, KNIFE });
        ck(A(KNIFE) == 999 && B(KNIFE) == 999, "not a man (vehicle, walker): engine's answer"); man[0x30] = 4;
        ck(run(g_at[0], items[KNIFE], NULL, NULL) == 999 && *(int *)(items[KNIFE] + 0xDC) == 999, "no unit: engine's answer; the rounds are never changed");
        g_np = 0; ck(ai_attach() == 0 && g_np == 0, "a second patch is refused");
    }
    printf(bad ? "FAILED %d\n" : "ALL OK\n", bad); return bad != 0;
}
