#!/usr/bin/env python3
"""GEM KillReward - put the kill-points store back into a campaign page layout after someone else's update.

The store lives in DynamicCampaignOverview.xml, a file Alex also edits (it is his file from Indomitus_001; the copy
with the store sits in Indomitus_002 and hides his). When his file changes, the store has to be put into the NEW file
instead of keeping our old copy. This script does exactly the change that was made by hand on Dec 21 2026:

    the campaign banner   <FrameView resource=".../frame/window5" placement="top"> ... </FrameView>
    becomes               <PercentPanel placement="top">  [ store 0.33 | banner 0.67 ]  </PercentPanel>

Nothing else in the file is touched, byte for byte (line ends, tabs and all).

    python kr_layout.py apply <base.xml> <ours.xml> <out.xml>   store of ours.xml -> into base.xml (Alex's new file)
    python kr_layout.py strip <ours.xml> <out.xml>              take the store out again (= the file it was made from)
    python kr_layout.py check <file.xml>                        is the store in it? is the XML well formed?

"ours.xml" is any layout that has the store, e.g. mod_side\\resource\\interface\\layout\\views\\DynamicCampaignOverview.xml.
The script refuses (and writes nothing) when the banner is not where it expects it, when the base already has a
store, or when the result is not well-formed XML.
"""
import sys
import xml.etree.ElementTree as ET

MARK = b'<!-- GEM KillReward:'
STORE_ID = b'id="kr_store"'
BANNER_SKIN = b'frame/window5"'
TAIL = [b'</Children>', b'</DockPanel>', b'</Children>', b'</PercentPanel>']
EXTRA = b'\t\t\t'                      # the banner sits three levels deeper inside the row


class Refused(Exception):
    pass


def lines_of(data):
    return data.split(b'\n')           # a '\r' stays at the end of each line: CRLF files stay CRLF


def body(line):
    return line.strip()


def indent(line):
    return line[:len(line) - len(line.lstrip(b'\t '))]


def block_end(lines, start, tag):
    """index of the line that closes the element opened on lines[start]"""
    depth = 0
    op, cl = b'<' + tag, b'</' + tag + b'>'
    for i in range(start, len(lines)):
        s = lines[i]
        pos = 0
        while True:
            a = s.find(op, pos)
            if a < 0:
                break
            nxt = s[a + len(op):a + len(op) + 1]
            if nxt in (b' ', b'>', b'/', b'\r', b'\t', b''):
                end = s.find(b'>', a)
                if not (end > 0 and s[end - 1:end] == b'/'):     # not <Tag ... />
                    depth += 1
            pos = a + len(op)
        depth -= s.count(cl)
        if depth == 0:
            return i
        if depth < 0:
            break
    raise Refused('the <%s> opened on line %d is never closed' % (tag.decode(), start + 1))


def find_banner(lines, placement, first=0):
    want = b'placement="' + placement + b'"'
    for i in range(first, len(lines)):
        b = body(lines[i])
        if b.startswith(b'<FrameView') and BANNER_SKIN in b and want in b:
            return i
    return -1


def store_of(ours):
    """(head lines, tail lines, banner start, banner end, first line of the block) of a layout that has the store"""
    a = next((i for i, l in enumerate(ours) if MARK in l), -1)
    if a < 0 or not any(STORE_ID in l for l in ours):
        raise Refused('no store in this file (no "GEM KillReward" comment / no kr_store)')
    b = find_banner(ours, b'center', a)
    if b < 0:
        raise Refused('the store is there, but the banner (window5, placement="center") after it is not')
    e = block_end(ours, b, b'FrameView')
    tail = ours[e + 1:e + 1 + len(TAIL)]
    if [body(l) for l in tail] != TAIL:
        raise Refused('the lines after the banner are not the four closing lines of the store row (line %d)' % (e + 2))
    head = ours[a:b]
    if sum(1 for l in head if STORE_ID in l) != 1:
        raise Refused('kr_store is not inside the block before the banner')
    return head, tail, b, e, a


def well_formed(data, what):
    try:
        ET.fromstring(data)
    except ET.ParseError as x:
        raise Refused('%s is not well-formed XML: %s' % (what, x))


def apply(base_data, ours_data):
    base, ours = lines_of(base_data), lines_of(ours_data)
    if any(STORE_ID in l or MARK in l for l in base):
        raise Refused('the base file already has a store (kr_store): use it as it is, or strip it first')
    head, tail, _, _, _ = store_of(ours)
    i = find_banner(base, b'top')
    if i < 0:
        raise Refused('the base file has no banner <FrameView ... frame/window5" placement="top">: its top was changed, '
                      'the store has to be placed by hand')
    if find_banner(base, b'top', i + 1) >= 0:
        raise Refused('the base file has two window5 frames with placement="top": cannot tell which is the banner')
    j = block_end(base, i, b'FrameView')
    if indent(base[i]) != indent(head[0]):
        raise Refused('the banner is indented differently from the store block (line %d): place it by hand' % (i + 1))
    banner = [EXTRA + l if body(l) else l for l in base[i:j + 1]]
    banner[0] = banner[0].replace(b'placement="top"', b'placement="center"', 1)
    out = b'\n'.join(base[:i] + head + banner + tail + base[j + 1:])
    well_formed(out, 'the result')
    return out, (i + 1, j + 1, len(head) + len(tail))


def strip(ours_data):
    ours = lines_of(ours_data)
    _, tail, b, e, a = store_of(ours)
    banner = []
    for l in ours[b:e + 1]:
        if body(l) and not l.startswith(EXTRA):
            raise Refused('a banner line is not three tabs deep: the block was edited by hand')
        banner.append(l[len(EXTRA):] if body(l) else l)
    banner[0] = banner[0].replace(b'placement="center"', b'placement="top"', 1)
    out = b'\n'.join(ours[:a] + banner + ours[e + 1 + len(tail):])
    well_formed(out, 'the result')
    return out


def check(data):
    well_formed(data, 'the file')
    ls = lines_of(data)
    crlf = data.count(b'\r\n')
    kinds = 'CRLF' if crlf == data.count(b'\n') else 'LF' if crlf == 0 else 'mixed line ends'
    if any(STORE_ID in l for l in ls):
        head, _, b, e, a = store_of(ls)
        ids = sorted(set(p.split(b'"')[0].decode() for l in head for p in l.split(b'id="kr_')[1:]))
        return 'store: yes (block from line %d, banner lines %d-%d, widgets kr_: %s) | %d lines, %s' % (
            a + 1, b + 1, e + 1, ', '.join(ids), len(ls), kinds)
    i = find_banner(ls, b'top')
    return 'store: no | banner %s | %d lines, %s' % ('at line %d' % (i + 1) if i >= 0 else 'NOT FOUND', len(ls), kinds)


def main(argv):
    try:
        if len(argv) == 5 and argv[1] == 'apply':
            out, (i, j, n) = apply(open(argv[2], 'rb').read(), open(argv[3], 'rb').read())
            open(argv[4], 'wb').write(out)
            print('written %s: banner of the base (lines %d-%d) moved into the store row, %d lines added' % (argv[4], i, j, n))
        elif len(argv) == 4 and argv[1] == 'strip':
            open(argv[3], 'wb').write(strip(open(argv[2], 'rb').read()))
            print('written %s: the store taken out' % argv[3])
        elif len(argv) == 3 and argv[1] == 'check':
            print(check(open(argv[2], 'rb').read()))
        else:
            print(__doc__)
            return 2
    except Refused as x:
        print('REFUSED, nothing written: %s' % x)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
