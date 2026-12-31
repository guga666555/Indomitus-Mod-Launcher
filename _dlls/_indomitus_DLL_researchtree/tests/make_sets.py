# GEM ResearchTree test data: copies of the mod's research files for "rt_test.exe sets <dir>" (build.bat test).
#   python make_sets.py "<mod>\resource\set\dynamic_campaign"
# Reads the mod (never writes there, never run with the mod as cwd). Writes next to this script:
#   sets\unit_research_<army>.set          byte copies of the live files (today: ig, tg, sm; there is no csm file)
#   sets\marked\unit_research_ig.set       the ig copy with test marks (8 marks in 8 spellings, 1 near miss, 1 orphan
#                                          mark, 1 mark after the total)
#   sets\stop\unit_research_ig.set         the ig copy with hellhound's mark typed WITHOUT its ";" (`}  any ;//14`):
#                                          the game stops reading at that line
#   sets\broken\unit_research_ig.set       the ig copy with hellhound's mark typed BEFORE the closing brace
#                                          (`... 86 ;any}`): the comment hides the brace, the game fails on the file
#   sets\inrow\unit_research_ig.set        the same without the ";" (`... 86 any}`): a word the row grammar does not
#                                          know, the game fails on the file
#   sets\bom\unit_research_ig.set          the ig copy saved with a UTF-8 BOM: the game reads no entry
#   sets\SHA256.txt                        what was copied
#   sets\expect.txt                        what mod\check_marks.py (the Python port of the dll's mark reader) finds in
#                                          each copy; rt_test.exe must find the same
import hashlib, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "mod"))
import check_marks

def expect(out):
    exp = []
    rels = ["unit_research_ig.set", "unit_research_tg.set", "unit_research_sm.set", "unit_research_csm.set"] + \
           [os.path.join(sub, "unit_research_ig.set") for sub in ("marked", "stop", "broken", "inrow", "bom")]
    for rel in rels:
        p = os.path.join(out, rel)
        if not os.path.isfile(p):
            exp.append("%s missing" % rel)
            continue
        r = check_marks.read_marks(open(p, "rb").read())
        kinds = [w[0] for w in r["warn"]]
        exp.append("%s rows=%d marks=%s near=%d orphan=%d single=%d after=%d dropped=%d warnlines=%s lf=%d crlf=%d cr=%d first=%d buttons=%s stop=%s" % (
            rel, r["rows"], ",".join(m[0].decode("ascii") for m in r["marks"]) or "-", kinds.count("near"),
            kinds.count("orphan") + kinds.count("inside"), kinds.count("single"), kinds.count("after"), r["dropped"],
            ",".join(str(w[1]) for w in r["warn"]) or "-", r["lf"], r["crlf"], r["cr"], r["first_row_end"], ",".join("%s@%g" % (b[0], b[1]) for b in r["buttons"]) or "-",
            "%s:%d:%d:%s" % (r["stop"], r["stop_line"], r["lost"], r["stop_word"]) if r["stop"] else "-"))
    open(os.path.join(out, "expect.txt"), "wb").write(("\r\n".join(exp) + "\r\n").encode("ascii"))
    print("\n".join(exp))
    return rels

def main():
    if sys.argv[1:] == ["expect"]:          # only expect.txt again, from the copies that are here
        expect(os.path.join(os.path.dirname(os.path.abspath(__file__)), "sets"))
        return
    if len(sys.argv) != 2:
        sys.exit("usage: python make_sets.py <mod>\\resource\\set\\dynamic_campaign")
    src = os.path.abspath(sys.argv[1])
    here = os.path.dirname(os.path.abspath(__file__))
    low = lambda q: os.path.abspath(q).lower().rstrip("\\") + "\\"
    if low(here).startswith(low(src)) or low(os.getcwd()).startswith(low(src)):
        sys.exit("run this from outside the mod folder")
    out = os.path.join(here, "sets")
    for sub in ("marked", "stop", "broken", "inrow", "bom"):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    lines = []
    for army in ("ig", "tg", "sm", "csm"):
        name = "unit_research_%s.set" % army
        p = os.path.join(src, name)
        if not os.path.isfile(p):
            lines.append("%-64s  %s (not in the mod)" % ("-", name))
            continue
        b = open(p, "rb").read()
        open(os.path.join(out, name), "wb").write(b)
        lines.append("%s  %s (%d bytes)" % (hashlib.sha256(b).hexdigest(), name, len(b)))
    ig = open(os.path.join(out, "unit_research_ig.set"), "rb").read()
    eol = lambda ln: b"\r\n" if ln.endswith(b"\r\n") else b"\n" if ln.endswith(b"\n") else b""
    rows = ig.splitlines(keepends=True)
    done = set()
    def edit(prefix, old, new, tag):
        for i, ln in enumerate(rows):
            if ln.lstrip(b"\t ").startswith(prefix):
                body = ln[:len(ln) - len(eol(ln))]
                if old is None:
                    body = body + new
                else:
                    assert body.count(old) == 1, (prefix, old, body)
                    body = body.replace(old, new)
                rows[i] = body + eol(ln)
                done.add(tag)
                return
        raise SystemExit("row not found: %r" % prefix)
    edit(b'{"hellhound" ', b"}        ;//14", b"}  ;any   ;//14", "hellhound")                 # the canonical form
    edit(b'{"baneblade" ', b";//65", b";//65 ;any", "baneblade")                                 # after the total
    edit(b'{"dk_hellhammer" ', b";//66", b";//any ;//66", "dk_hellhammer")                       # ;//any
    edit(b'{tech "prog_sq_cad_doctrine" ', None, b"  ; ANY", "prog_sq_cad_doctrine")             # a tech row, upper case
    edit(b'{"dk_taurox_gat" ', b";//18", b";//18 any of these", "near miss")                     # not a mark
    edit(b'{"krieg_wave_reinforcements" ', b";//7", b";any of ;//7", "krieg_wave_reinforcements")  # the spellings with a blank
    edit(b'{"griffon_airburst_barrage" ', b";//11", b";any one ;//11", "griffon_airburst_barrage")
    edit(b'{"ig_marauder_bomb" ', b";//20", b";any: ;//20", "ig_marauder_bomb")
    edit(b'{"ely_sentinel_custom" ', b";//14", b";Any One Of. ;//14", "ely_sentinel_custom")
    # a header comment line with a mark and no entry: line 13 of the live file
    assert rows[12].startswith(b";//") and b"Off Map Support" in rows[12], rows[12][:60]
    rows[12] = rows[12][:len(rows[12]) - len(eol(rows[12]))] + b" ;any" + eol(rows[12])
    marked = b"".join(rows)
    open(os.path.join(out, "marked", "unit_research_ig.set"), "wb").write(marked)
    lines.append("%s  marked\\unit_research_ig.set (%d bytes; marks: krieg_wave_reinforcements, griffon_airburst_barrage, ig_marauder_bomb, prog_sq_cad_doctrine, hellhound, baneblade, "
                 "dk_hellhammer, ely_sentinel_custom; near miss line of dk_taurox_gat; orphan mark line 13; baneblade's mark after its total)"
                 % (hashlib.sha256(marked).hexdigest(), len(marked)))
    # the files the GAME does not read to the end: one change each to hellhound's line of the plain copy
    hh = b'position    6 86}        ;//14'
    assert ig.count(hh) == 1
    variants = (("stop", ig.replace(hh, b'position    6 86}        any ;//14'), "hellhound's mark without its ';'"),
                ("broken", ig.replace(hh, b'position    6 86 ;any}        ;//14'), "hellhound's mark before the closing brace"),
                ("inrow", ig.replace(hh, b'position    6 86 any}        ;//14'), "hellhound's mark before the closing brace and without its ';'"),
                ("bom", b"\xef\xbb\xbf" + ig, "UTF-8 BOM"))
    for sub, data, what in variants:
        open(os.path.join(out, sub, "unit_research_ig.set"), "wb").write(data)
        lines.append("%s  %s\\unit_research_ig.set (%d bytes; %s)" % (hashlib.sha256(data).hexdigest(), sub, len(data), what))
    rels = expect(out)
    # check_marks.py's own verdict (its exit code is 1 when any file gives a non-zero count): the live copies pass,
    # every copy the game would not read to its end fails, and so does a copy with LF line ends
    import contextlib, io
    def verdict(p):
        with contextlib.redirect_stdout(io.StringIO()):
            return check_marks.report(p)
    lfcopy = os.path.join(out, "lf_scratch.set")
    open(lfcopy, "wb").write(ig.replace(b"\r\n", b"\n"))
    want = [(rel, 0) for rel in rels[:3] if os.path.isfile(os.path.join(out, rel))] + [(rel, 1) for rel in rels[4:]] + [("lf_scratch.set", 1)]
    wrong = [(rel, verdict(os.path.join(out, rel))) for rel, w in want if (verdict(os.path.join(out, rel)) != 0) != (w != 0)]
    os.remove(lfcopy)
    if wrong:
        raise SystemExit("check_marks.py verdict wrong for: %r" % wrong)
    print("check_marks.py verdicts: %d live copies pass (exit 0); marked / stop / broken / inrow / bom and an LF-only copy fail (exit 1)" % len([w for w in want if not w[1]]))
    open(os.path.join(out, "SHA256.txt"), "wb").write(("\r\n".join(lines) + "\r\n").encode("ascii"))
    print("\n".join(lines))

main()
