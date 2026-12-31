# GEM ResearchTree 0.9 - lists the ";any" and ";button" marks of a research file the way the dll reads them, and says when the
# GAME will not read the file to its end.
#   python check_marks.py "<mod>\resource\set\dynamic_campaign\unit_research_ig.set" [more files ...]
# Read only. Pass full paths; never run it with the mod folder as the working directory.
# Run it after EVERY hand edit and after every planner save of a research file.
# Prints per file: entries, the marked entries (line, name, number of prerequisites), every line the dll would warn
# about, notes, and the line endings.
# Exit code 1 when:
#   - the game stops reading the file early: text outside a block (a mark typed without its ";", a UTF-8 BOM, a
#     stray "}"), an entry whose closing brace is hidden by a ";" typed in front of it, or the mark word typed
#     inside an entry's braces without a ";";
#   - a mark is ignored (typo, wrong place);
#   - a line end is not CRLF (the mod's rule for every GEM file).
# 0 otherwise. Notes (a mark after the total, a marked entry with one prerequisite) do not change the exit code.
#
# The mark: `;any` after the entry's closing brace, on the same line, BEFORE the planner's total:
#     {"hellhound"  requires "sentinel_fl_rl sentinel_mm_rl"  costs 2  position 6 86}   ;any ;//14
# Also read as the mark: `; any`, `;//any`, `;ANY`, `;any_of`, `;anyof`, `;any of`, `;any one`, `;any one of`, each
# also with `:` or `.` at its end; before or after another comment piece.
# NOT a mark: `;//14 any` (logged by the dll as a near miss).
#
# The buttons (0.9): `;button Krieg Squads` / `;button Squads` behind the entry the button goes to, any order with the
# other comments, several per entry allowed. A name that is no text key yet is only noted: check its spelling.
#
# read_marks() is a line-for-line port of marks_read() in src\rt_marks.c; rt_test.exe compares the two on the copies
# in tests\sets (tests\make_sets.py writes what this file finds into tests\sets\expect.txt).
import re
import sys

MAX_ANYOF = 128
NEAR, ORPHAN, INSIDE, SINGLE, LONG, MANY, AFTER = "near", "orphan", "inside", "single", "long", "many", "after"
BNAME, BPLACE, BROW, BMANY = "bname", "bplace", "brow", "bmany"
MAX_BTN = 64
TABS = "command support specialists squads emplacements vehicles marines terminators dreadnoughts tanks droppods".split()
DOCS = "cadian krieg elysian steellegion bloodpact deathguard".split()
STOPPED, BROKEN, INROW = "stop", "broken", "inrow"
WORDC = set(b"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
MARKS = (b"any", b"any_of", b"anyof")
STOP = set(b" \t\r\n={}();\"")
NOTES = (SINGLE, AFTER)                 # printed, not an error


def is_markword(s):
    return s.lower() in MARKS


def is_mark(s):
    """a comment piece without its leading / and blanks: any | any_of | anyof | any of | any one | any one of, a ':' or '.' at the end allowed"""
    w = [x for x in s.rstrip(b" \t:.").replace(b"\t", b" ").split(b" ") if x]
    if len(w) == 1:
        return is_markword(w[0])
    if len(w) < 2 or len(w) > 3 or w[0].lower() != b"any":
        return False
    if len(w) == 2:
        return w[1].lower() in (b"of", b"one")
    return w[1].lower() == b"one" and w[2].lower() == b"of"


def button_name(s):
    """a comment piece that starts with the word "button": the name behind it (may be empty); else None"""
    if s[:6].lower() != b"button" or (len(s) > 6 and s[6] not in b" \t:"):
        return None
    return s[6:].lstrip(b" \t:").rstrip(b" \t:.")


def key(s):
    return re.sub(r"[^a-z0-9]", "", s.lower())


def row_number(w):
    """0 .. 100000; a row above 0 = the top"""
    if w[:1] == b"-":
        return None if row_number(w[1:]) is None or w[1:2] == b"-" else 0.0
    if not re.fullmatch(rb"[0-9.]{1,23}", w) or w.count(b".") > 1 or w == b".":
        return None
    v = float(w)
    return v if v <= 100000 else None


def mentions(s):
    i, n = 0, len(s)
    while i < n:
        if s[i] not in WORDC:
            i += 1
            continue
        j = i
        while j < n and s[j] in WORDC:
            j += 1
        if is_markword(s[i:j]):
            return True
        i = j
    return False


def is_total(s):
    """the planner's total as its TOTAL_RE takes it: one number ("14", "3.5"; a range "17-20" is not one)"""
    return re.fullmatch(rb"-?[0-9]+(\.[0-9]+)?", s) is not None


def words(s):
    return len([w for w in s.split(b" ") if w])


def read_marks(t):
    """-> dict(rows, marks [(name, line, nreq)], dropped, warn [(kind, line, name, nreq)], first_row_end, lf, crlf, cr,
               stop (None / "stop" / "broken" / "inrow"), stop_line, stop_word, lost, bom)"""
    n = len(t)
    out = dict(rows=0, marks=[], buttons=[], dropped=0, warn=[], first_row_end=0, lf=0, crlf=0, cr=0,
               stop=None, stop_line=0, stop_word="", lost=0, bom=t[:3] == b"\xef\xbb\xbf")
    depth, line = 0, 1
    pos_n, row_y = 0, None              # words read after `position`; its second one
    line_row = None                     # (name, nreq, row): the last entry closed on this line
    tok, is_row, tech, want_req, nreq, name = 0, False, False, False, 0, None
    row_line, cmt_line = 0, 0           # the depth-1 block: the line it opened on; the line of the first ; comment after its last token
    fail_row = False                    # .. it is the entry the game's reader fails in (parsed, so counted)

    def stop(kind, ln, w):
        out["stop"], out["stop_line"] = kind, ln
        out["stop_word"] = "".join(chr(c) if 0x20 <= c < 0x7F else "?" for c in w[:63])

    def take(row, ln):
        nm, nr = row[:2]
        if not nm or len(nm) > 63:
            out["dropped"] += 1
            out["warn"].append((LONG, ln, nm[:63], nr))
            return
        if any(m[0] == nm for m in out["marks"]):
            return
        if len(out["marks"]) >= MAX_ANYOF:
            out["dropped"] += 1
            out["warn"].append((MANY, ln, nm, nr))
            return
        out["marks"].append((nm, ln, nr))
        if nr < 2:
            out["warn"].append((SINGLE, ln, nm, nr))

    def button(nm, ln):
        if depth > 0 or line_row is None:
            out["warn"].append((BPLACE, ln, b"", 0))
            return
        nm = re.sub(rb"[ \t]+", b" ", nm)
        if not re.fullmatch(rb"[A-Za-z0-9_ \-'.&]{1,63}", nm) or not re.search(rb"[A-Za-z0-9_]", nm):
            out["warn"].append((BNAME, ln, line_row[0][:63], line_row[1]))
        elif line_row[2] is None:
            out["warn"].append((BROW, ln, line_row[0][:63], line_row[1]))
        elif len(out["buttons"]) >= MAX_BTN:
            out["warn"].append((BMANY, ln, line_row[0][:63], line_row[1]))
        else:
            out["buttons"].append((nm.decode("ascii"), line_row[2], ln, line_row[0]))

    def comment(s, ln, in_row_block):
        marked = miss = total = total_before = last_total = False
        for piece in s.split(b";"):
            p = piece.lstrip(b"/ \t").rstrip(b" \t")
            if p:
                last_total = False
            b = button_name(p)
            if b is not None:
                button(b, ln)
                continue
            if is_mark(p):
                if not marked and total:
                    total_before = True
                marked = True
            elif piece.startswith(b"//") and is_total(p):
                total = last_total = True
            elif mentions(p):
                miss = True
        if marked:
            if depth > 0:
                out["warn"].append((INSIDE, ln, b"", 0))
            elif line_row is None:
                out["warn"].append((ORPHAN, ln, b"", 0))
            else:
                take(line_row, ln)
                if total_before and not last_total:
                    out["warn"].append((AFTER, ln, line_row[0][:63], line_row[1]))
        elif miss and (line_row is not None or in_row_block):
            out["warn"].append((NEAR, ln, line_row[0][:63] if line_row else b"", line_row[1] if line_row else 0))

    def eol_at(k):
        """line end at k: -> next index"""
        nonlocal line, line_row
        if t[k] == 13 and k + 1 < n and t[k + 1] == 10:
            out["crlf"] += 1
            k += 1
        elif t[k] == 13:
            out["cr"] += 1
        else:
            out["lf"] += 1
        line += 1
        line_row = None
        return k + 1

    def string_end(j):
        """j = index after the opening quote -> index of the closing quote / line end / end of text"""
        while j < n and t[j] and t[j] not in (34, 10, 13):
            if t[j] == 92 and j + 1 < n and t[j + 1] and t[j + 1] not in (10, 13):
                j += 1
            j += 1
        return j

    i = 0
    while i < n and t[i]:
        c = t[i]
        if c in (10, 13):
            i = eol_at(i)
            continue
        if c == 59:                                         # ; comment to the line end
            j = i + 1
            while j < n and t[j] and t[j] not in (10, 13):
                j += 1
            if not out["stop"]:
                comment(t[i + 1:j], line, depth == 1 and is_row)
            if depth == 1 and is_row and not cmt_line:
                cmt_line = line
            i = j
            continue
        if (c == 123 and i + 1 < n and t[i + 1] == 35) or (c == 40 and depth == 0):
            # {# ... } and, outside a block, a ( ... ) directive: skipped by the engine's reader
            d, j = 0, i + 1
            while j < n and t[j]:
                h = t[j]
                if h in (10, 13):
                    j = eol_at(j)
                    continue
                if h == 59:
                    while j + 1 < n and t[j + 1] and t[j + 1] not in (10, 13):
                        j += 1
                elif h == 34:
                    j = string_end(j + 1)
                    if not (j < n and t[j] == 34):
                        j -= 1
                elif h in (123, 40):
                    d += 1
                elif h in (125, 41):
                    if not d:
                        j += 1
                        break
                    d -= 1
                j += 1
            i = j
            continue
        if c in (40, 41, 32, 9, 61):
            i += 1
            continue
        if depth == 0 and not out["stop"] and c != 123:    # the loader takes only { here: the game stops reading
            j = i + 1
            if c == 34:
                while j < n and t[j] and t[j] not in (34, 10, 13):
                    j += 1
                if j < n and t[j] == 34:
                    j += 1
            elif c != 125:
                while j < n and t[j] and t[j] not in STOP:
                    j += 1
            stop(STOPPED, line, t[i:j])
        if c == 34:                                         # "string"
            j = string_end(i + 1)
            if depth == 1:
                tok += 1
                cmt_line = 0
                if want_req:
                    nreq = words(t[i + 1:j])
                    want_req = False
                elif tok == 1 or (tok == 2 and tech):
                    is_row = True
                    name = t[i + 1:j]
            if j < n and t[j] == 34:
                j += 1
            i = j
            continue
        if c == 123:
            if depth == 1 and is_row:                       # the entry before was never closed
                if not out["stop"]:
                    stop(BROKEN, cmt_line or row_line, name)
                    out["rows"] += 1                        # the engine parsed it, then fails
                elif fail_row:
                    out["rows"] += 1
                else:
                    out["lost"] += 1
                depth = 0                                   # counted on as if it had closed here
            if depth == 1:
                tok += 1
            depth += 1
            if depth == 1:
                tok, is_row, tech, want_req, nreq, name = 0, False, False, False, 0, None
                pos_n, row_y = 0, None
                row_line, cmt_line, fail_row = line, 0, False
            i += 1
            continue
        if c == 125:
            if depth == 1:
                if is_row and fail_row:
                    out["rows"] += 1
                elif is_row and out["stop"]:
                    out["lost"] += 1
                elif is_row:
                    out["rows"] += 1
                    line_row = (name, nreq, row_y)
                    if not out["first_row_end"]:
                        out["first_row_end"] = i + 1
                is_row = False
            if depth > 0:
                depth -= 1
            i += 1
            continue
        j = i
        while j < n and t[j] and t[j] not in STOP:
            j += 1
        if depth == 1:
            tok += 1
            cmt_line = 0
            w = t[i:j].lower()
            if tok == 1 and w == b"tech":
                tech = True
            elif is_row and w == b"requires":
                want_req = True
            elif is_row and w == b"position":
                pos_n = 1
            elif pos_n == 1:
                pos_n = 2
            elif pos_n == 2:
                row_y, pos_n = row_number(t[i:j]), 0
            elif is_row and not out["stop"] and is_markword(w):   # the mark as a bare word inside the entry
                stop(INROW, line, name)
                fail_row = True
        i = j
    if depth == 1 and is_row:                               # the file ends inside an entry
        if not out["stop"]:
            stop(BROKEN, cmt_line or row_line, name)
            out["rows"] += 1
        elif fail_row:
            out["rows"] += 1
        else:
            out["lost"] += 1
    return out


TEXT = {
    BNAME: '";button" needs a name behind it, letters and digits, at most 63 (;button Krieg Squads) - ignored',
    BPLACE: '";button" with no research entry before it on that line - ignored',
    BROW: '";button" on an entry whose row is not a number - ignored',
    BMANY: "more than %d \";button\" marks - not taken" % MAX_BTN,
    NEAR: 'comment mentions "any" but is not the mark ";any" - ignored',
    ORPHAN: '";any" with no research entry before it on that line - ignored',
    INSIDE: '";any" inside a block (it goes after the entry\'s closing brace) - ignored',
    SINGLE: 'note: marked ";any" but has fewer than two prerequisites - no effect',
    LONG: "marked entry with a name longer than 63 characters - not taken",
    MANY: "more than %d marked entries - not taken" % MAX_ANYOF,
    AFTER: 'note: ";any" stands after the total - it works, but the planner no longer updates that total: put the mark before it (;any ;//14)',
}


def stop_text(r):
    """the line for a file the game does not read to its end"""
    lost = r["lost"]
    ent = "entry is" if lost == 1 else "entries are"
    if r["stop"] == BROKEN:
        return ('entry "%s" is not closed (a ";" in front of its closing brace hides the brace) - '
                'the game\'s reader FAILS on this file here, %d %s below it not read' % (r["stop_word"], lost, "entry" if lost == 1 else "entries"))
    if r["stop"] == INROW:
        return ('entry "%s" has the mark word inside its braces with no ";" in front (the mark goes AFTER the closing brace, as ";any") - '
                'the game\'s reader FAILS on this file here, %d %s below it not read' % (r["stop_word"], lost, "entry" if lost == 1 else "entries"))
    if r["bom"]:
        return ("the file starts with a UTF-8 BOM - the game stops reading at once, NONE of its %d %s loaded "
                "(save the file as ANSI / cp1252)" % (lost, ent))
    s = ('text outside a block ("%s") - the game stops reading the file here, %d %s NOT loaded'
         % (r["stop_word"], lost, "entry below is" if lost == 1 else "entries below are"))
    w = r["stop_word"].lower()
    if w.lstrip(":,'#/.") in ("any", "anyof", "any_of") or w.startswith("/"):
        s += ' - did you mean ";any"? (the mark starts with ";")'
    return s


def report(path):
    t = open(path, "rb").read()
    r = read_marks(t)
    print("%s: %d bytes, %d entries, %d marked \";any\"" % (path, len(t), r["rows"], len(r["marks"])))
    for nm, ln, nr in r["marks"]:
        print("   line %-5d %-40s any ONE of its %d prerequisites" % (ln, nm.decode("cp1252"), nr))
    bad, seen = 0, {}
    for nm, y, ln, unit in r["buttons"]:
        k, note = key(nm), ""
        tab = next((c for c in sorted(TABS, key=len, reverse=True) if k.endswith(c)), None)
        if k in seen:
            note, bad = "   ERROR: line %d has this button already, that one counts" % seen[k], bad + 1
        elif not tab or (k != tab and k[:-len(tab)] not in DOCS):
            note = "   note: a new name - spelled right?"
        seen.setdefault(k, ln)
        print("   line %-5d %-40s button %s -> row %g%s" % (ln, unit.decode("cp1252"), nm, y, note))
    if r["stop"]:
        print("   line %-5d ERROR: %s" % (r["stop_line"], stop_text(r)))
        bad += 1
    for kind, ln, nm, nr in r["warn"]:
        print("   line %-5d %s%s" % (ln, ('"%s": ' % nm.decode("cp1252")) if nm else "", TEXT[kind]))
        bad += kind not in NOTES
    if r["lf"] or r["cr"]:
        print("   NOT CRLF: %d LF-only, %d CR-only line ends (%d CRLF) - convert the file back to CRLF" % (r["lf"], r["cr"], r["crlf"]))
        bad += 1
    else:
        print("   line ends: %d CRLF" % r["crlf"])
    return bad


def main():
    if len(sys.argv) < 2:
        sys.exit("usage: python check_marks.py <full path of unit_research_X.set> [more files ...]")
    bad = 0
    for p in sys.argv[1:]:
        bad += report(p)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
