/* GEM Fauna - offline test of "who bandages by itself" (auto_bandage_skip in src/fx/bandage.c, 0.13.1), Windows x64
 * Builds the real sources up to bandage.c and asks the gate about fake units:
 *   fauna_auto_bandage_who=legacy             skipped when the brain's controller kind (brain flags bits 0-1) is 1 = a
 *                                             unit of a human player in multiplayer / conquest (the 0.10.0-0.12.3 test)
 *   fauna_auto_bandage_who=no_direct_control  skipped when the chassis' manual flag is set (0.12.4)
 *   fauna_auto_bandage_who=all                nobody is skipped (0.12.5)
 * The heal itself (inventory walk, UseItem, multiplayer commands) is the engine's and is not run here.
 * build + run: tests/run_offline_check_win.py (step 5), or
 *   zig cc -target x86_64-windows-gnu -O2 -I src -o out/autobandage_gate_test.exe tests/autobandage_gate_test.c -lkernel32 -luser32
 */
#include <windows.h>
#include <tlhelp32.h>
#include <wchar.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>

#define FX_VERSION "test"
#define FX_NAME    "GEM Fauna"
#define FX_INI     L"\\gem_fauna.ini"
#define FX_LOG     L"\\gem_fauna.log"
#define FX_SECT    L"fauna"
#include "fx/core.c"
#include "fx/engine.c"
#include "fx/patch.c"
#include "fx/fauna.c"
#include "fx/squads.c"
#include "fx/sprint.c"
#include "fx/contact.c"
#include "fx/dodge.c"
#include "fx/follow.c"
#include "fx/bandage.c"

static __attribute__((aligned(16))) uint8_t t_ent[0x2000], t_brain[0x800], t_ch[0x800];
static int g_n, g_fail;

static void check(const char *what, int who, uint32_t flags, int manual, int want)
{
    static const char *const wn[3] = { "legacy", "no_direct_control", "all" };
    g_autoWho = who;
    if (g_brainFlagsOff) *(uint32_t *)(t_brain + g_brainFlagsOff) = flags;
    if (g_chManualOff)   *(int32_t *)(t_ch + g_chManualOff) = manual;
    if (g_footManualOff) *(int32_t *)(t_ch + g_footManualOff) = manual;
    int got = auto_bandage_skip(t_ent), ok = got == want;
    g_n++; if (!ok) g_fail++;
    printf("  %-4s who=%-17s %-44s brain flags 0x%04X manual %d -> %s%s\n", ok ? "OK" : "FAIL", wn[who], what, flags, manual,
           got ? "skipped" : "bandages", ok ? "" : want ? "   WANTED skipped" : "   WANTED bandages");
}

static void layout(int brain, int pair, int foot)
{
    g_brainOff = brain ? 0xDC8 : 0; g_brainFlagsOff = brain ? 0x398 : 0;
    g_pairChassisOff = pair ? 0xDE0 : 0; g_chManualOff = pair ? 0x18 : 0;
    g_entChassisOff = foot ? 0xDE0 : 0; g_footManualOff = foot ? 0x18 : 0;
    memset(t_ent, 0, sizeof t_ent); memset(t_brain, 0, sizeof t_brain); memset(t_ch, 0, sizeof t_ch);
    *(uint8_t **)(t_ent + 0xDC8) = t_brain;
    *(uint8_t **)(t_ent + 0xDE0) = t_ch;
}

int main(void)
{
    g_console = 1; g_logfile = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("auto bandage gate test (fauna_auto_bandage_who)\n");
    layout(1, 1, 1);
    static const struct { const char *what; uint32_t flags; } kinds[] = {
        { "bot's unit (controller kind 0)", 0x0000 }, { "human player's unit (kind 1)", 0x0001 },
        { "kind 1, other flag bits set", 0x3001 }, { "kind 2", 0x0002 }, { "kind 3", 0x1003 },
    };
    for (int who = AB_LEGACY; who <= AB_ALL; who++)
        for (size_t k = 0; k < sizeof kinds / sizeof *kinds; k++)
            for (int manual = 0; manual <= 1; manual++) {
                int kind1 = (kinds[k].flags & 3) == 1;
                int want = who == AB_LEGACY ? kind1 : who == AB_NO_DIRECT ? manual : 0;
                check(kinds[k].what, who, kinds[k].flags, manual, want);
            }
    /* offsets the finders did not give: the rule that needs them lets everyone bandage, as the released code does */
    layout(0, 1, 1);
    check("brain layout unknown, human player's unit", AB_LEGACY, 0x0001, 0, 0);
    layout(1, 0, 1);
    check("only the foot chassis finder ran, direct control", AB_NO_DIRECT, 0x0001, 1, 1);
    check("only the foot chassis finder ran, not driven", AB_NO_DIRECT, 0x0001, 0, 0);
    layout(1, 1, 0);
    check("only the ally filter finder ran, direct control", AB_NO_DIRECT, 0x0000, 1, 1);
    layout(1, 0, 0);
    check("no manual flag known, direct control", AB_NO_DIRECT, 0x0001, 1, 0);
    check("no manual flag known", AB_ALL, 0x0001, 1, 0);
    layout(1, 1, 1);
    *(uint8_t **)(t_ent + 0xDC8) = NULL;
    check("unit without a brain", AB_LEGACY, 0x0001, 0, 0);
    *(uint8_t **)(t_ent + 0xDE0) = NULL;
    check("unit without a chassis", AB_NO_DIRECT, 0x0000, 1, 0);
    check("unit without a chassis or brain", AB_ALL, 0x0000, 1, 0);
    printf("%d checks, %d failed: %s\n", g_n, g_fail, g_fail ? "FAILED" : "ALL OK");
    return g_fail != 0;
}
