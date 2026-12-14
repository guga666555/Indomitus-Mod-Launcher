GEM ResearchTree offline test
  source   ..\src\rt_test.c (compiled into dist\rt_test.exe with -DRT_TEST; unity build with the dll's own code)
  run      ..\build.bat test "<game>\binaries\x64"     -> dist\test.txt   (or set GOH_BIN and run "build.bat test")
  kept     test_1069.txt = the passing output of 0.4 on game 1.069 (exe timestamp 6AFC6D57), Dec 13 2026
Modes: no argument = logic on fake objects; <game exe> = finders + pre-hooked pass + hook install on the mapped image
+ the research load call repointed outside the exe (what gem_campaignlink does before we load) and to other engine code;
<server|editor exe> none = must be refused; ini <file> = the ini as the dll reads it. Engine functions are never called, except Research::Afford (a pure compare of two 4-float blocks) and, in the any-of entry-patch
pass, the patched PrereqsMet / CanResearchNow with a fake icon the hook answers itself (the engine body is not reached).

0.3
  no argument   + the ";any" mark reader on strings, the row parser hook on a fake reader / lexer (26 broken readers),
                section bands / labels / active tab / fixed backdrop on fake widgets, the new ini keys and clamps
  <game exe>    + the three 0.3 finder units against the 1.069 reference values; the row parser entry patch on the mapped
                image; calls THROUGH that patched entry with a fake reader (the trampoline is swapped for a stub, the
                engine's parser body does not run); the lazy predicate hooks; the install policy (7 cases); each 0.3
                finder with one byte / one slot wrong (only its own feature goes off)
  sets <dir>    sets\ = copies of the mod's unit_research_<army>.set (make_sets.py; SHA256.txt). The dll's C reader must
                give what mod\check_marks.py gave (expect.txt): entries, marks, warnings, line ends, where the game stops.
                No mark today and the any-of list = the ini list (0.2's result). sets\marked\ = the ig copy with 8 test
                marks (8 spellings), one near miss, one stray mark, two marks after the total. sets\stop\, broken\,
                inrow\, bom\ = the ig copy with ONE slip each that makes the game stop reading it (hellhound's mark
                without its ";", ";any" in front of the closing brace, "any" in front of it, a UTF-8 BOM): the reader
                must name the line and count the entries lost. There is no csm research file in the mod (reported,
                not a failure).
  set <file>    prints entries / marks / warnings of one research file (by hand; mod\check_marks.py does the same in Python)
  raw <file..>  the same per file in a machine-readable form (names as hex); the text is placed so that it ends at a
                no-access page. Used to compare the C reader with check_marks.py on generated files.

Fix round of Dec 12 2026 (review findings), added to the modes above
  no argument   + the army name as a heap std::string (the form the game holds it in), unreadable / odd strings;
                buttons and labels whose own LayoutInit has not run (no text style object): no SetText / no measure
                until it has; the mark's other spellings; a mark after the total (note); a file the game stops
                reading (text outside a block, an unclosed entry, the mark word inside an entry, a BOM); the hook's
                own call count against the reader's entry count; an unreadable reader takes out only the marks of the
                army read last; a label moved off an icon; bands as wide as the view when the sheet is narrower
  <game exe>    + the text style field finder (eDialog::LayoutInit exe+0xABC660, dlg.textStyle 0x100) against the
                reference and with 5 single changes (the check goes off, nothing else changes)
  make_sets.py  python make_sets.py "<mod>\resource\set\dynamic_campaign"   refreshes sets\ (run it from outside the mod;
                it only reads the mod). Run it again after Alex changes a research file, then "build.bat test".

0.4
  no argument   + the [doctrines] parser (the shipped lines; tab names in any case, blanks, unknown tabs, bad rows, a
                second row for a tab, no label, a doctrine twice, a 7th doctrine, an army without [tabs]);
                the row / scroll arithmetic with the real numbers (pitch 168: Elysian Vehicles row 103 -> 17304, at 120 %
                20765; every shipped doctrine row inside its own [tabs] section at every zoom step, 216 cases);
                the doctrine buttons on fake widgets: bind, labels, spare buttons hidden, rt_doc_row shown / hidden,
                select / switch / deselect, the jump to the section in view, tabs going to the doctrine's rows, the
                horizontal scroll kept, the active tab not flipping after a jump (tall view, clamped scroll), the
                selection kept per army over Close, doctrines=0 / tabs=0 / tab_active=0, a layout without the buttons,
                late button texts; the active tab mark with sections=0 and NO rt_sec widget in the layout;
                the zoom hint giving way in a narrow row and coming back; the 0.4 ini defaults (bands off)
  <game exe>    unchanged: 0.4 adds no finder and no hook slot (tree[30] Draw is now also installed for the tabs alone)
  ini <file>    the shipped ini: sections=0, section_labels=0, Support:10 / Support:6, the six [doctrines] lines

