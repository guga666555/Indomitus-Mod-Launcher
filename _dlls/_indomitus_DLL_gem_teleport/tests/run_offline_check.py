"""GEM Teleport offline check on Windows (0.2.15; tests\\run_offline_check.sh is the Linux / WSL twin).

usage: python -B tests\\run_offline_check.py [folder with the three exes]
       (default: the environment variable GOH_BIN, else the D: install below)
       zig: .\\zig\\zig.exe, else the launcher's ..\\..\\zig\\zig.exe, else ZIG_EXE, else zig on PATH

1. builds out\\tp_test.exe (zig cc, -DTP_TEST: the finders + tp\\test_main.c, no hooks) with its own image base moved out of
   the way, and runs it on call_to_arms.exe, call_to_arms_ed.exe and call_to_arms_server.exe: each exe is mapped at ITS image
   base and every finder runs twice (vanilla, then with the patches of the DLLs that load before GEM Teleport simulated);
2. compiles the real dll once more with build.bat's warnings turned into errors (-Werror), into out\\ (dist\\ is not touched).
Prints each run and "OFFLINE CHECK OK", else "OFFLINE CHECK FAILED" (exit 1). Reads the exes only; writes only out\\.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

def find_zig():
    """zig as build.bat finds it: .\\zig, the launcher's ..\\..\\zig, the zig.exe named by ZIG_EXE, zig on PATH; else Alex's own path"""
    for p in (os.path.join(HERE, "zig", "zig.exe"), os.path.join(HERE, "..", "..", "zig", "zig.exe"), os.environ.get("ZIG_EXE", "")):
        if p and os.path.isfile(p):
            return os.path.normpath(p)
    return shutil.which("zig") or r"C:\Users\alex_\Documents\IndomitusLauncher\zig\zig.exe"


ZIG = find_zig()
DEFAULT_BIN = r"D:\SteamLibrary\steamapps\common\Call to Arms - Gates of Hell\binaries\x64"
EXES = ["call_to_arms.exe", "call_to_arms_ed.exe", "call_to_arms_server.exe"]
WARN = ["-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-missing-field-initializers"]


def run(cmd, cwd):
    env = dict(os.environ)
    env["ZIG_LOCAL_CACHE_DIR"] = os.path.join(HERE, "_work", "zigcache", "local")
    env["ZIG_GLOBAL_CACHE_DIR"] = os.path.join(HERE, "_work", "zigcache", "global")
    p = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True)
    return p.returncode, (p.stdout or "") + (p.stderr or "")


def main():
    bin_dir = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("GOH_BIN", DEFAULT_BIN)
    out = os.path.join(HERE, "out")
    os.makedirs(out, exist_ok=True)
    bad = 0
    test_exe = os.path.join(out, "tp_test.exe")
    # the test exe must not sit at 0x140000000 itself: that is where the game exes are mapped
    rc, txt = run([ZIG, "cc", "-target", "x86_64-windows-gnu", "-O1", "-DTP_TEST"] + WARN +
                  ["-Wno-unused-function", "-Wno-unused-variable", "-Wl,--image-base=0x7E0000000",
                   "-o", test_exe, os.path.join("src", "gem_teleport.c"), "-lm"], HERE)
    print("build out\\tp_test.exe: exit %d%s" % (rc, (" " + txt.strip()) if txt.strip() else ""))
    if rc != 0 or not os.path.isfile(test_exe):
        print("OFFLINE CHECK FAILED")
        return 1
    for name in EXES:
        path = os.path.join(bin_dir, name)
        if not os.path.isfile(path):
            print("MISSING " + path)
            bad += 1
            continue
        p = subprocess.run([test_exe, path], capture_output=True, text=True, cwd=out)
        print((p.stdout or "") + (p.stderr or ""), end="")
        print("== %s: exit %d" % (name, p.returncode))
        if p.returncode != 0:
            bad += 1
    rc, txt = run([ZIG, "cc", "-target", "x86_64-windows-gnu", "-O2", "-s", "-shared"] + WARN + ["-Werror", "-o", os.path.join(out, "werror_check.dll"),
                   os.path.join("src", "gem_teleport.c"), "-lkernel32", "-luser32", "-lm"], HERE)
    print("dll build with -Werror: exit %d%s" % (rc, (" " + txt.strip()) if txt.strip() else " (no warnings)"))
    if rc != 0:
        bad += 1
    for f in os.listdir(out):
        if f.lower().endswith((".lib", ".pdb")):
            os.remove(os.path.join(out, f))
    print("OFFLINE CHECK FAILED" if bad else "OFFLINE CHECK OK")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
