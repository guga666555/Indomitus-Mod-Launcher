/*
 * GEM ResearchTree 0.9  -  Call to Arms: Gates of Hell (GEM 2, game 1.069), Dynamic Campaign ("Conquest") research tree
 * Invictus mod, Indomitus Launcher payload dll. ini section [researchtree], log gem_researchtree.log next to the dll.
 *
 * Stage 1 = the parity port: every RESEARCH TREE feature of Guga's two dlls, in one dll.
 *   from gem_conquestui 0.4.3:  unit preview in the tree (inspector start, library guard), zoom
 *   from gem_researchpath 0.4.0: hover path highlight, glow widget, path line retexture + colour, "Requires:" tooltip
 * The army-page features of gem_conquestui (unlocked portraits, mode button) are NOT here: they stay in that dll.
 * Stage 2 (0.2) = four new features, each with its own ini switch and its own finder units:
 *   any-of prerequisites ([anyof]), section tabs ([tabs]), preview toggle, per-army background.
 * 0.3 = two more:
 *   any-of written in the research file: `;any` after an entry of unit_research_<army>.set (rt_marks.c)
 *   section bands: a tinted band per [tabs] section behind the icons, its label, the active tab marked (rt_sec.c)
 * 0.4 = doctrine buttons ([doctrines]: a toggle per doctrine; a tab click goes to that doctrine's rows of the section);
 *   the section bands are off by default and out of the staged layout (the active tab mark stays); the strip's zoom
 *   hint is hidden while its row has no room for it (rt_ui.c)
 * 0.8 = unit cost line: a unit click also writes its MP and CP (what the army page's buy card shows, which it hides
 *   while the unit is not researched) into the layout strip "unit_cost" (rt_preview.c; finder unit "unit price")
 * 0.9 = the tab and regiment buttons written in the research file: `;button Krieg Squads` after an entry (rt_marks.c);
 *   the ini's [tabs] / [doctrines] count only for a file without such a mark
 *
 * Files (unity build: this file includes the others; build.bat compiles only this one):
 *   rt_core.h     log, ini, PE / signature helpers, the function resolver, engine types
 *   rt_find.c     finder module: one unit per group of engine facts (FD_*)
 *   rt_preview.c  feature: unit preview + library guard
 *   rt_zoom.c     feature: zoom
 *   rt_ui.c       0.2 features: section tabs, preview toggle, army background; army played, [tabs] / [anyof] lists;
 *                 0.4: doctrine buttons ([doctrines]), zoom hint fit
 *   rt_path.c     features: path highlight, glow, path lines, line texture, tooltip
 *   rt_sec.c      0.3 features: section bands, section labels, active tab mark
 *   rt_anyof.c    0.2 feature: any-of prerequisites (two entry hooks)
 *   rt_marks.c    0.3 feature: ";any" marks of the research file (one entry hook on the research row parser)
 *   rt_hooks.c    hook module: feature table, one chained hook per vtable slot, Guga check, installer
 *   rt_test.c     offline test (RT_TEST)
 *
 * Rules kept (rules\dll_dev.md): functions are found by byte signature in .text and their vtable slot by pointer
 * equality; what a slot holds is never read as code; every hook is a vtable slot swap that chains whatever the slot
 * held. The any-of rule alone patches code: entry hooks, one aligned 8-byte store each - the research row parser at
 * start (any_of_marks=1), the two predicates when [anyof] names a unit or the first ";any" mark is found. Editor / dedicated server: one log line, nothing patched. UI only: nothing touches the simulation.
 *
 * Build: build.bat (zig cc).  Offline test: build.bat test <binaries\x64>.  Never run in game.
 */
#include <windows.h>
#undef RT_VERSION            /* winuser.h has a resource type of this name */
#define RT_VERSION "0.9"
#define RT_NAME    "GEM ResearchTree"
#define RT_SECT    "researchtree"

#include "rt_core.h"

/* features; g_on[] is what the hooks look at (set once, at the end of install) */
enum { FE_GUARD, FE_PREVIEW, FE_ZOOM, FE_HIGHLIGHT, FE_GLOW, FE_LINES, FE_LINETEX, FE_TOOLTIP,
       FE_ANYOF, FE_TABS, FE_TOGGLE, FE_BG,
       FE_MARKS, FE_SECTIONS, FE_SECLABELS, FE_TABMARK,           /* 0.3 */
       FE_DOCS,                                                   /* 0.4 */
       FE_COST,                                                   /* 0.8 */
       FE_N };
static int g_on[FE_N];

/* which exe: only the game has the campaign UI */
enum { EXE_OTHER, EXE_GAME, EXE_EDITOR, EXE_SERVER };
static int exe_kind(const wchar_t *name)
{
    if (_wcsnicmp(name, L"call_to_arms", 12)) return EXE_OTHER;
    if (wcsstr(name, L"_ed")) return EXE_EDITOR;
    if (wcsstr(name, L"_server")) return EXE_SERVER;
    return EXE_GAME;
}

#include "rt_find.c"
#include "rt_preview.c"
#include "rt_zoom.c"
#include "rt_ui.c"
#include "rt_sec.c"
#include "rt_path.c"
#include "rt_anyof.c"
#include "rt_marks.c"
#include "rt_hooks.c"

#ifndef RT_TEST
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {                 /* always TRUE: the launcher kills the game when a payload dll is missing */
        DisableThreadLibraryCalls(inst);
        wchar_t path[MAX_PATH], exe[MAX_PATH];
        DWORD n = GetModuleFileNameW(inst, path, MAX_PATH);
        if (!n || n >= MAX_PATH - 16) return TRUE;
        wchar_t *dot = wcsrchr(path, L'.');
        if (dot) *dot = 0;
        n = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if (!n || n >= MAX_PATH) return TRUE;
        wchar_t *nm = wcsrchr(exe, L'\\'); nm = nm ? nm + 1 : exe;
        int kind = exe_kind(nm);
        _snwprintf(g_ini, MAX_PATH, L"%ls.ini", path); g_ini[MAX_PATH - 1] = 0;
        _snwprintf(g_logpath, MAX_PATH, L"%ls%ls.log", path, kind == EXE_EDITOR ? L"_editor" : kind == EXE_SERVER ? L"_server" : L""); g_logpath[MAX_PATH - 1] = 0;
        g_logfile = ini_int("log", 1) != 0; g_console = ini_int("console", 0) != 0; g_verbose = ini_int("verbose", 1) != 0;
        if (g_console && kind == EXE_GAME) { AllocConsole(); SetConsoleTitleA(RT_NAME); freopen("CONOUT$", "w", stdout); }
        else g_console = 0;
        install(nm, exe);
    }
    return TRUE;
}
#else
#include "rt_test.c"
#endif
