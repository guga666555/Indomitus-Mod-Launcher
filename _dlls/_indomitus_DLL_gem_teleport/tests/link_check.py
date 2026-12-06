r"""GEM Teleport 0.2.15: the export lookup GEM Melee 0.1.31 does, through the real Windows loader.

A copy of dist\gem_teleport.dll (+ ini) is loaded into this python process from a scratch folder given on the command
line (the dll writes its log next to itself; python.exe is not a game exe, so its finders fail and every feature stays
off). Then, exactly as gem_melee's jump_bg_step: GetModuleHandleA("gem_teleport.dll") + GetProcAddress for
gem_teleport_can_jump / gem_teleport_jump; both must be found and, with the feature off, answer 0 for any argument.

usage: python -B link_check.py <scratch folder>
"""
import ctypes
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DIST = os.path.join(os.path.dirname(HERE), "dist")


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    work = os.path.join(sys.argv[1], "tp_link_check")
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(work)
    for f in ("gem_teleport.dll", "gem_teleport.ini"):
        shutil.copy2(os.path.join(DIST, f), os.path.join(work, f))
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.GetModuleHandleA.restype = ctypes.c_void_p
    k32.GetModuleHandleA.argtypes = [ctypes.c_char_p]
    k32.GetProcAddress.restype = ctypes.c_void_p
    k32.GetProcAddress.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    assert not k32.GetModuleHandleA(b"gem_teleport.dll"), "already loaded"
    dll = ctypes.WinDLL(os.path.join(work, "gem_teleport.dll"))
    h = k32.GetModuleHandleA(b"gem_teleport.dll")
    print("GetModuleHandleA(\"gem_teleport.dll\") = %#x" % (h or 0))
    ok = bool(h)
    proto = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_float))
    xyz = (ctypes.c_float * 3)(100.0, 200.0, 0.0)
    fake = ctypes.create_string_buffer(0x2000)
    for name in (b"gem_teleport_can_jump", b"gem_teleport_jump"):
        p = k32.GetProcAddress(h, name) if h else None
        if not p:
            print("  %s: NOT FOUND" % name.decode())
            ok = False
            continue
        fn = proto(p)
        r0, r1 = fn(None, xyz), fn(ctypes.addressof(fake), xyz)
        print("  %s at dll+%#x: (NULL, xyz) -> %d, (dummy, xyz) -> %d (feature off in python.exe: 0 expected)"
              % (name.decode(), p - h, r0, r1))
        ok = ok and r0 == 0 and r1 == 0
    assert not k32.GetProcAddress(h, b"gem_teleport_no_such_export")
    log = [f for f in os.listdir(work) if f.lower().endswith(".log")]
    for f in log:
        text = open(os.path.join(work, f), "r", errors="replace").read().splitlines()
        print("  log %s: %d lines; first: %s" % (f, len(text), text[0][:150] if text else ""))
        for ln in text:
            if "AI jump" in ln or "ai jump" in ln:
                print("     " + ln[:200])
    del dll
    print("LINK CHECK OK" if ok else "LINK CHECK FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
