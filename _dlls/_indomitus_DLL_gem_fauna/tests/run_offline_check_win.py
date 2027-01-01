"""Windows counterpart of tests/run_offline_check.sh (no Linux / WSL needed), with zig cc:
  1. build dist\\gem_fauna.dll exactly as build.bat does (+ gem_fauna.ini), and once more with -Werror
  2. fx_test.exe (FX_TEST build; tests\\win\\sys\\mman.h maps each exe at its image base with VirtualAlloc, the test exe
     itself is linked at another base) run against every exe given -> every finder, incl. "head icon finders"
  3. tests\\headicon_gate_test.c against this source (expectations of 0.12.2 and later) and, if given, against an older source
     folder with -DEXPECT_0121
  4. tests\\iconheight_test.c (0.13.0): the icon height rule and stub on fake objects, then finder + patch on every exe
     given (an exe whose name holds _server must answer "nothing to hook")
  5. tests\\autobandage_gate_test.c (0.13.1): who bandages by itself under fauna_auto_bandage_who = all /
     no_direct_control, on fake units (the real bandage.c)
  6. tests\\soldier_flee_test.c (0.14.0): which units a soldier still gets out of the way of under
     fauna_soldier_flee_min_size, on fake units (the real dodge.c and fauna.c)
  7. tests\\crush_rule_test.c (0.14.1 - 0.14.8): the can_crush rule, the direct-control object rule under
     fauna_dc_crush_objects 0 / 1, the crush log, the collision step and the hooks' originals, the contact trace and
     the kept collider profile, on a fake engine (the real contact.c and fauna.c)
  8. tests\\stamina_bar_test.c (0.14.8): which fauna get a stamina bar / direct-control stamina row (a vitality
     {Stamina} block, fauna_stamina_bar), on a fake vitality extender (the real fauna.c)
  9. tests\\kill_as_man_test.c (0.15.0): which dead fauna are handed to the engine as an infantry kill, under
     fauna_kill_as_man_max_size, for the kill credit and the multiplayer casualty statistics (the real kills.c)
 10. tests\\def_cache_test.c (0.15.1): the two per-def caches (is_fauna, def_size_info) - 400 defs on the 64 slots, then
     two threads on two defs that share a slot (the real fauna.c and dodge.c)
 11. tests\\fsm_weapons_test.c (0.15.2): the two FSM hooks on a fake unit - owner calibration, fauna / human / inactive
     FSM, which engine callers are answered without the FSM (the real fsmweapons.c)
 12. tests\\vault_test.c (0.16.0): which fauna get the vault bit on their path query, what the engine's obstacle cost is
     handed (a copy with the borrowed profile, the real query untouched), the per-def animation cache (the real vault.c)
 13. tests\\footik_core_test.c, footik_clip_test.c, footik_units_test.c, footik_stub_test.c (0.17.0, 0.17.1): the foot IK
     leg solve on the Hierophant skeleton (flat ground, slopes, lifted feet, limits), its walk and turn clips played
     whole on slopes (tests\\footik_clips.bin: no jumps, feet on the ground), the unit list / hooks / off-ground rule
     (the real footik.c), and the entry stub's bytes executed with integer, float and stack arguments
 14. tests\\resupply_test.c (0.18.0, 0.18.1): the conquest Resupply heal and its price on a fake army
     (the real resupply.c and fauna.c)
usage: python -B tests\\run_offline_check_win.py <zig.exe> <old source dir or -> <exe> [<exe> ...]
Output goes to stdout; the caller keeps it (out\\test_output.txt).
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WARN = ["-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-missing-field-initializers"]


def run(args, cwd=HERE):
    r = subprocess.run(args, cwd=cwd, capture_output=True)
    text = (r.stdout + r.stderr).decode("utf-8", "replace")
    return r.returncode, text


def main():
    zig, old, exes = sys.argv[1], sys.argv[2], sys.argv[3:]
    ok = True
    os.makedirs(os.path.join(HERE, "dist"), exist_ok=True)
    os.makedirs(os.path.join(HERE, "out"), exist_ok=True)
    print("=== 1. dll build (build.bat flags)")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-s", "-shared"] + WARN +
                ["-o", r"dist\gem_fauna.dll", r"src\gem_fauna.c", "-lkernel32", "-luser32"])
    print("exit", rc, "| compiler output:", t.strip() or "none (no warnings)")
    ok &= rc == 0
    for f in os.listdir(os.path.join(HERE, "dist")):
        if f.endswith((".lib", ".pdb")):
            os.remove(os.path.join(HERE, "dist", f))
    ini = open(os.path.join(HERE, "gem_fauna.ini"), "rb").read()
    with open(os.path.join(HERE, "dist", "gem_fauna.ini.tmp"), "wb") as f:
        f.write(ini)
    os.replace(os.path.join(HERE, "dist", "gem_fauna.ini.tmp"), os.path.join(HERE, "dist", "gem_fauna.ini"))
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-shared"] + WARN + ["-Werror", "-o", r"out\werror_check.dll", r"src\gem_fauna.c", "-lkernel32", "-luser32"])
    print("-Werror build: exit", rc, t.strip() or "(no warnings)")
    ok &= rc == 0

    print("=== 2. finder check (FX_TEST)")
    fx = os.path.join(HERE, "out", "fx_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-DFX_TEST", "-I", r"tests\win", "-Wall", "-Wextra",
                 "-Wno-unused-parameter", "-Wno-unused-function", "-Wno-unused-variable",
                 "-Wl,--image-base=0x10000000", "-o", fx, r"src\gem_fauna.c", "-lkernel32"])
    print("fx_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    for exe in exes:
        rc, t = run([fx, exe])
        print("--- %s: exit %d" % (exe, rc))
        print(t.rstrip())
        ok &= rc == 0

    print("=== 3. head icon gate test")
    cases = [("this source", os.path.join(HERE, "src"), [])]
    if old != "-":
        cases.append(("old source " + old, os.path.join(old, "src"), ["-DEXPECT_0121"]))
    for i, (what, inc, extra) in enumerate(cases):
        exe = os.path.join(HERE, "out", "headicon_gate_test%d.exe" % i)
        src_name = os.path.join(inc, "fx", "headicon.c").replace("\\", "/")
        rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                     "-Wno-unused-function", "-I", inc, '-DFX_HEADICON_SRC="%s"' % src_name] + extra +
                    ["-o", exe, r"tests\headicon_gate_test.c"])
        print("--- build against", what, ": exit", rc, t.strip() or "")
        ok &= rc == 0
        rc, t = run([exe])
        print(t.rstrip())
        ok &= rc == 0
    print("=== 4. icon height test")
    iht = os.path.join(HERE, "out", "iconheight_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-Wno-missing-field-initializers", "-I", "src",
                 "-Wl,--image-base=0x10000000", "-o", iht, r"tests\iconheight_test.c", "-lkernel32", "-luser32"])
    print("iconheight_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    for args in [[]] + [[e] + (["none"] if "_server" in os.path.basename(e).lower() else []) for e in exes]:
        rc, t = run([iht] + args)
        print("--- iconheight_test %s: exit %d" % (" ".join(args) or "(rule + stub)", rc))
        print(t.rstrip())
        ok &= rc == 0
    print("=== 5. auto bandage gate test")
    abt = os.path.join(HERE, "out", "autobandage_gate_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-Wno-missing-field-initializers", "-I", "src",
                 "-o", abt, r"tests\autobandage_gate_test.c", "-lkernel32", "-luser32"])
    print("autobandage_gate_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([abt])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 6. soldier flee test")
    sft = os.path.join(HERE, "out", "soldier_flee_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", sft, r"tests\soldier_flee_test.c"])
    print("soldier_flee_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([sft])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 7. crush rule test")
    crt = os.path.join(HERE, "out", "crush_rule_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", crt, r"tests\crush_rule_test.c"])
    print("crush_rule_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([crt])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 8. stamina bar test")
    sbt = os.path.join(HERE, "out", "stamina_bar_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", sbt, r"tests\stamina_bar_test.c"])
    print("stamina_bar_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([sbt])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 9. kill as man test")
    kmt = os.path.join(HERE, "out", "kill_as_man_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", kmt, r"tests\kill_as_man_test.c"])
    print("kill_as_man_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([kmt])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 10. def cache test")
    dct = os.path.join(HERE, "out", "def_cache_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", dct, r"tests\def_cache_test.c"])
    print("def_cache_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([dct])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 11. fsm weapons test")
    fwt = os.path.join(HERE, "out", "fsm_weapons_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", fwt, r"tests\fsm_weapons_test.c"])
    print("fsm_weapons_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([fwt])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 12. vault test")
    vlt = os.path.join(HERE, "out", "vault_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", vlt, r"tests\vault_test.c"])
    print("vault_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([vlt])
    print(t.rstrip())
    ok &= rc == 0
    print("=== 13. foot IK tests")
    for name, opt, extra in (("footik_core_test", "-O2", []),
                             ("footik_clip_test", "-O2", []),
                             ("footik_units_test", "-O1", ["-Wno-unused-parameter", "-Wno-unused-function", "-Wno-unused-variable", "-I", "src"]),
                             ("footik_stub_test", "-O1", [])):
        exe = os.path.join(HERE, "out", name + ".exe")
        rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", opt, "-Wall", "-Wextra"] + extra + ["-o", exe, os.path.join("tests", name + ".c")])
        print("%s build: exit" % name, rc, t.strip() or "")
        ok &= rc == 0
        rc, t = run([exe])
        print(t.rstrip())
        ok &= rc == 0
    print("=== 14. conquest resupply test")
    rst = os.path.join(HERE, "out", "resupply_test.exe")
    rc, t = run([zig, "cc", "-target", "x86_64-windows-gnu", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter",
                 "-Wno-unused-function", "-Wno-unused-variable", "-I", "src", "-o", rst, r"tests\resupply_test.c"])
    print("resupply_test build: exit", rc, t.strip() or "")
    ok &= rc == 0
    rc, t = run([rst])
    print(t.rstrip())
    ok &= rc == 0
    for f in os.listdir(os.path.join(HERE, "out")):
        if f.endswith((".pdb", ".lib")) or f == "werror_check.dll":
            os.remove(os.path.join(HERE, "out", f))
    print("RESULT:", "ALL OK" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
