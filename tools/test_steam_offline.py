"""Compile the actual Steam wait, button handling and direct-start checks against fake Steam and a virtual clock."""
from pathlib import Path
import argparse, shutil, subprocess, tempfile
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("repo", nargs="?", default=".", help="patched launcher repository root")
parser.add_argument("--zig", help="path to zig.exe (defaults to repo/zig/zig.exe or PATH)")
args = parser.parse_args()
root = Path(args.repo).resolve()
bundled = root / "zig" / "zig.exe"
zig = args.zig or (str(bundled) if bundled.is_file() else shutil.which("zig"))
if not zig:
    parser.error("Provide --zig with the path to zig.exe")
zig = str(Path(zig).resolve())
src = (root / "launcher" / "main.cpp").read_text(encoding="utf8")
if "CanTrySteamLaunch" not in src:
    parser.error("Apply steam-offline.patch first")
def part(a,b):
    start=src.index(a)
    return src[start:src.index(b,start)]
text=r'''
#include <atomic>
#include <string>
#include <cassert>
#include <cstdio>
#define WINAPI
using DWORD=unsigned;
using LPVOID=void*;
using WPARAM=unsigned long long;
using HANDLE=void*;
enum {WM_SET_STATUS,WM_LAUNCH_ABORTED,WM_LAUNCH_DONE,WM_PROCESS_EXITED};
''' + part('enum SteamState','static DWORD RegDword') + part('static bool CanTrySteamLaunch','static bool StartSteamClient') + part('enum Action {','static const wchar_t* kTitle') + part('enum { OFFLINE_HIDDEN','static bool g_quitWhenIdle') + r'''
struct Config {
  bool requireSteam=true,steamAutostart=true,waitForExit=false;
  DWORD steamTimeoutMs=120000;
  std::wstring exe=L"game",editorExe=L"editor",dlls=L"yes",args,appid;
} g_cfg;
bool g_busy=true,g_cancel=false,g_updateBlocked=false;
int g_wnd,scenario,offers,starts,aborts,autostarts;
DWORD elapsed;
bool editing;
bool PathFileExistsW(const wchar_t*){return true;}
void SetStatus(const wchar_t*){}
void Log(const wchar_t*, ...){}
DWORD GetTickCount(){return elapsed;}
SteamState GetSteamState(){
  if (scenario==0 || (scenario==1 && elapsed>=1500) || (scenario==2 && elapsed>=6000)) return STEAM_READY;
  if (scenario==3 || (scenario==4 && elapsed<2000) || (scenario==8 && elapsed>=3500) || scenario==9) return STEAM_NOT_RUNNING;
  return STEAM_NOT_LOGGED_IN;
}
bool StartSteamClient(){autostarts++;return scenario!=9;}
void PostMessageW(int,int type,WPARAM key,int){
  if(type==WM_LAUNCH_ABORTED) aborts++;
  if(type==WM_SET_STATUS && std::wstring((const wchar_t*)key)==L"st_steam_offline"){
    offers++; assert(elapsed==(scenario==4?5000:3000));
  }
}
''' + part('static bool ButtonEnabled','static int HitTest') + '''
void Click(int i) {
''' + part('        int expected = i;', '        if (g_busy || g_modList)') + r'''
}
void Sleep(DWORD ms){
  assert(elapsed<125000);
  if (g_offlineAction>=0) {
    int action=editing?ACT_EDITOR:ACT_GAME;
    assert(ButtonEnabled(action) && !ButtonEnabled(1-action) && !ButtonEnabled(ACT_MOD_LIST));
    Click(1-action);
    assert(g_offlineAction==action);
    if(scenario==5 || scenario==4 || scenario==8){
       Click(action); Click(action);
       assert(!ButtonEnabled(action) && g_offlineAction==OFFLINE_REQUESTED);
    }
    if(scenario==7) g_cancel=true;
  }
  elapsed+=ms;
}
int StartAndInject(std::wstring exe,std::wstring,std::wstring,std::wstring,HANDLE&){
  assert(exe==(editing?L"editor":L"game"));
  assert(GetSteamState()!=STEAM_NOT_RUNNING);
  starts++;return 0;
}
int WaitAndLogExit(HANDLE){return 0;}
void CloseHandle(HANDLE){}
''' + part('struct LaunchJob {','// ---- auto-update (window side)') + r'''
int Fail(int n,const wchar_t*){return n;}
int direct(bool steamOffline){
  Config cfg;
''' + part('        if (cfg.requireSteam && steamOffline)', '        rc = StartAndInject(target') + r'''
  return 0;
}
int main(){
  for(int i=0;i<2;i++){
    editing=i;
    for(scenario=0;scenario<10;scenario++){
      elapsed=offers=starts=aborts=autostarts=0;g_cancel=false;
      LaunchThread(new LaunchJob{editing});
      assert(g_offlineAction==OFFLINE_HIDDEN);
      assert(starts==(scenario<=2 || scenario==4 || scenario==5));
      assert(aborts+starts==1);
      assert(offers==(scenario==2 || (scenario>=4 && scenario<=8)));
      assert(autostarts==(scenario==3 || scenario==4 || scenario==9));
      if(scenario==0)assert(elapsed==0);
      if(scenario==1)assert(elapsed==4500);
      if(scenario==2)assert(elapsed==9000);
      if(scenario==3 || scenario==6)assert(elapsed==120500);
      if(scenario==5)assert(elapsed==3500);
      printf("%s case %d OK - %u ms, %d offers, %d launches\n",editing?"editor":"game",scenario,elapsed,offers,starts);
    }
  }
  elapsed=0;scenario=0;assert(direct(false)==0 && direct(true)==0);
  scenario=3;assert(direct(true)==10);
  scenario=5;assert(direct(true)==0 && direct(false)==10);
  puts("PASS 20 UI simulations and 5 command-line checks");
}
'''
with tempfile.TemporaryDirectory(prefix="invictus-steam-") as tmp:
    here = Path(tmp)
    (here / "test.cpp").write_text(text, encoding="utf8")
    subprocess.run([zig, "c++", "-std=c++17", "-O0", "-s", "test.cpp", "-o", "test.exe"],
                   cwd=here, check=True)
    subprocess.run([here / "test.exe"], cwd=here, check=True, timeout=15)
