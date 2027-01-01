/*
 * GEM Fauna  -  Call to Arms: Gates of Hell (GEM engine; checked on 1.069)
 *
 * Fauna = vehicle-class units whose def carries the fauna prop ({props "fauna_main"}). The engine treats
 * them as vehicles everywhere the HUD and squad code decide "human or not", so a fauna unit has no health
 * row, no squad strip item and a fauna squad has no leader. This DLL gives them the infantry behaviour:
 *   ui      health row in the vehicle selection panel (bar_health / txt_health / pnl_health from the
 *           mod's layout), squad strip items with hp bar and circle icon, mixed human + fauna squads
 *   squads  a real squad leader (box-select selects the leader, orders go to the squad), members take
 *           the leader's walk/run pace and keep their formation slot      [simulation: every MP peer]
 *   bandage double-clicking a bandage in a fauna inventory uses it: +15% of max health  [simulation; in MP the host
 *           uses it and sends the result with the engine's inventory-remove and medic-heal commands]
 *   resupply  conquest: Resupply on the army page also gives fauna full health, 1 ammo each  [the campaign page, game only]
 *   kills   small fauna are booked as infantry kills, not vehicle kills (veterancy and multiplayer tabs)
 *   vault   small fauna with props "fauna_can_vault" vault fences and low walls like soldiers  [simulation: every MP peer]
 *   footik  units whose model has foot markers ("footik_<leg>" bones) keep their feet on sloped ground: the legs
 *           are bent after the animation step, each foot by the ground under it          [simulation: every MP peer]
 *   diag    crash log, ui_debug tracing
 *
 * Every address is re-derived at startup from strings, RTTI and byte patterns (nothing is hard-coded
 * per exe); if a finder fails, that feature stays off and gem_fauna.log says why. The same DLL works in
 * the game, the editor and the dedicated server. Injected by the Indomitus launcher (no dbghelp proxy).
 * Split out of GEM ScriptExt 0.7.0 (ScriptExt 0.8.0 patches none of these sites: both load together).
 *
 * Layout (unity build: this file is the only translation unit; the order below is the dependency order):
 *   fx/core.c        logging, ini, PE / .pdata / pattern / RTTI helpers
 *   fx/engine.c      Tag ctor, condition tables, def props, vitality (health) getters
 *   fx/patch.c       thread-safe code patching: inline hooks, call redirection, vtable hooks (ScriptExt 0.8.1 rules)
 *   fx/fauna.c       "is this unit fauna", vitality access
 *   fx/squads.c      squad leaders (ElectLeader entry hook), box-select (whole squad / loose units), pace
 *   fx/sprint.c      fauna sprint (foot chassis mode commit)
 *   fx/contact.c     foot-chassis fauna: direct-control collision step, collider profile, AI vs allies, crush log
 *   fx/dodge.c       AI fauna dodge bigger units; soldiers and small fauna
 *   fx/kills.c       small fauna count as infantry kills (veterancy counters / experience, multiplayer statistics)
 *   fx/vault.c       small fauna with props "fauna_can_vault" vault fences and low walls like soldiers (pather + move order)
 *   fx/fsmweapons.c  foot fauna: the weapons no longer drive the unit's engine FSM (aim / fire / recoil / reload requests)
 *   fx/follow.c      fauna followers keep their formation slot (vehicle follow handler re-targeted)
 *   fx/bandage.c     double-clicking a bandage in a fauna inventory heals it (UseItem operation wrapped)
 *   fx/resupply.c    conquest army page: Resupply also heals fauna, 1 ammo per wounded one (part of the squad's price)
 *   fx/ui.c          vehicle panel health row + squad strip, ui_debug selection trace
 *   fx/dcview.c      direct-control HUD rows (health; stamina only with a vitality {Stamina} block) for fauna
 *   fx/headicon.c    over-head marker icon from a def prop "icon_<name>"
 *   fx/iconheight.c  height of that marker from a def prop "iconheight_<N>" (any non-human unit)
 *   fx/footik.c      foot IK: the unit list (eActor ctor / dtor), the hook after the animation stage, ini
 *   fx/footik_core.c foot IK: the leg solve (no engine, no Windows; tests/footik_core_test.c)
 *   fx/crashlog.c    crash / process-exit logging
 *   fx/main.c        init sequence, DllMain
 *   fx/test_main.c   FX_TEST only: offline finder check against exe files (tests/run_offline_check.sh)
 *
 * Build: build.bat (zig cc).  Offline check: sh tests/run_offline_check.sh <game> <editor> <server>
 */
#ifndef FX_TEST
#include <windows.h>
#include <tlhelp32.h>
#include <wchar.h>
#include <stdlib.h>
#else
#include <stdlib.h>
#include <sys/mman.h>
#endif
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>

#define FX_VERSION "0.18.1"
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
#include "fx/kills.c"
#include "fx/vault.c"
#include "fx/fsmweapons.c"
#include "fx/follow.c"
#include "fx/bandage.c"
#include "fx/resupply.c"
#include "fx/ui.c"
#include "fx/dcview.c"
#include "fx/headicon.c"
#include "fx/iconheight.c"
#include "fx/footik.c"
#include "fx/crashlog.c"
#include "fx/main.c"
#include "fx/test_main.c"
