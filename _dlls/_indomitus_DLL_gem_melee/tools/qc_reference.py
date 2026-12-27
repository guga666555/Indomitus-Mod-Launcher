"""Reference paths move with GOH_BIN. Original binaries and baseline files stay unchanged."""
from pathlib import Path

OLD = b"C:/Program Files (x86)/Steam/steamapps/common/Call to Arms - Gates of Hell/binaries/x64/"
STANCE = (
    b"0.1.42: 600 units: unit records lost 0, charge records lost 0, melee-seen lost 0 -> OK\n"
    b"0.1.43: same unit keeps its records 1, new unit at the address starts clean 1, own order 1, other class there 1 -> OK\n"
    b"0.1.42: gate 1 1, loading thread skipped 1 1 1 1 -> OK\n"
)
HULL = {
    b"10E3540": (b"10E3390", b"10E34B0"),
    b"F3C330": (b"F3C180", b"F3C2A0"),
    b"DE1C70": (b"DE1AC0", b"DE1BE0"),
}


def original(path, exes):
    data = Path(path).read_bytes().replace(b"\r\n", b"\n")
    for exe in exes:
        data = data.replace(OLD + Path(exe).name.encode("ascii"), exe.encode("mbcs"))
    return data


def merged(data, module):
    # An exact expectation for each new line. Never strip diagnostics from the actual output.
    if module == "stance":
        marker = b"\n0.7.36: player unit pick"
        if data.count(marker) != 2:
            raise ValueError("Expected two stance passes (default and AutoMeleeTag)")
        return data.replace(marker, b"\n" + STANCE + marker[1:])
    if module == "pen":
        for poly, (sphere, cylinder) in HULL.items():
            marker = b"  ePolyhedron vtable exe+0x" + poly + b"\n"
            if data.count(marker) != 1:
                raise ValueError("Missing or duplicate pen reference " + repr(poly))
            data = data.replace(marker, marker + b"  eSphere vtable exe+0x" + sphere +
                                b", eCylinder vtable exe+0x" + cylinder + b" (gem_melee 0.1.34-g1, hull reach)\n")
    return data
