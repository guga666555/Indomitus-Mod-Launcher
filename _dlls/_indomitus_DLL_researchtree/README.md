# GEM ResearchTree 0.4 (Dec 13 2026)

## 0.9 (Dec 31 2026): the buttons are written in the research file
Alex: button rows without a launcher release per tree edit. A comment behind the unit a button jumps to:

    {"dk_ammo_crate"  requires "..."  costs 0  position 4 83}   ;button Krieg Emplacements ;//4
    {"ig_ogryn_shotgun"  requires "..."  costs 1  position 4 47}   ;button Squads ;//1

- `;button <Category>` = the category's own button. `;button <Regiment> <Category>` = where that category goes while the
  regiment is selected. The row is the unit's own row, so the button follows the unit. Several per unit are allowed.
- A file with at least one mark uses none of the ini's `[tabs]` / `[doctrines]` lines. A file without marks uses them as
  before, so a mod version from before 0.9 keeps its buttons.
- A category without its own mark starts at its topmost regiment row. Buttons stand in the order of their rows. At most
  8 categories and 6 regiments. A row above 0 counts as the top.
- Capitals, blanks and `_` do not matter ("SteelLegion" = "Steel Legion"). Known names show the game's text
  (`gem_rt_tab_<name>`, `gem_rt_doc_<name>`), new ones the words as typed. The last word is the category; a new category
  of two words is written with `_` ("Heavy_Weapons", shown with a blank).
- Read by the `;any` hook at load (needs `any_of_marks=1`); no new hook, no new finder. `button_marks=0` switches it off.
- Log: `buttons: unit_research_ig.set: 6 categories from the file (...)` and one line per regiment. Wrong marks are named with their line.
- `check_marks.py` lists the buttons of a file and warns about wrong, double and unknown names.
- Offline tests pass on the 1.069 exes; the C reader and check_marks.py agree on 603 files (600 damaged). **Not run in game.**

## 0.8 (Dec 21 2026): unit price in the preview
Alex: "Can we add the unit cost to the preview window for locked units".
- A click on a unit node writes `<MP> [mp icon] | <CP> [cp icon]` into the strip `unit_cost` (texts `unit_cost_mp`,
  `unit_cost_cp`) at the top right of the preview's 3D view (MultiplayerLibraryView.xml, copy in `mod_side`). Tech nodes
  and an empty selection hide it. MP = eUnit::GetCost (the card's full price), CP = the unit's float at +0x3C0, both
  found by signature. Ini `unit_cost`, `cost_panel`, `cost_mp`, `cost_cp`. UnitHistory 0.48 fills the same strip on the
  army page. Offline ALL TESTS PASSED on 1.069.

## 0.7 (Dec 16 2026): every word from the language files
Alex: "All of it" (move every conquest dll text into `dlg_conquest_dlls`).
- "Requires:" tooltip: `req_loc()` in rt_path.c looks up `gem_rt_requires`, `gem_rt_requires_any` and `gem_rt_more`
  once, at the first tooltip after the ini is read. Prefix = "\n<text> "; more = ", <text>", only with exactly one `%d`.
  A key the game has no text for keeps the ini's `tooltip_prefix` / `_anyof_prefix` / `_more`. The log line
  `tooltip: language texts: ...` says which were taken.
- The ini `[tabs]` and `[doctrines]` labels are now keys:
  - Tabs: `main_menu2/dynamic_campaign/gem_rt_tab_<slug>` (11 keys).
  - Doctrines: `gem_rt_doc_<slug>` (6 keys).
  - A doctrine line names its tabs by the same keys.
  - `ui_label()` already showed keys as text, so the dll needed no change for this.
- The test's shipped-ini check now expects the keys and the green active-tab colour `80fc90`. The 0.6 ini already
  had the green, but the test still expected the 0.4 gold `ffd24a`. When the check fails, it now prints which part.
- Offline test ALL OK on the 1.069 exes. dll sha256 a5621a5f9287adf0..., 184,320 bytes.
- TESTED in game Dec 17 2026 (Alex: "planet names and research tree all tested"; launcher sha 9fd4662e...). Not
  checked: whether the longer ru tab labels fit.
- Source before is in `old\pre0.7src`; the 0.6 dll + ini are in `old\0.6`.

## 0.5 (Dec 14 2026): `no_lines`
0.4 + one ini key. `no_lines=_pod,thunderhawk,deepstrike` in `[researchtree]`: a unit whose research key contains one of the texts (comma list, at most 16, 3-31 characters each) gets no link drawn to its prerequisites; it still needs them and its tooltip still lists them. Done in `tree_bind` (rt_path.c): the line widget's visible flag is cleared. Offline test ALL TESTS PASSED; **never run in game**. `old\0.4\` keeps 0.4. The text below describes 0.4.


Status: built, offline test ALL TESTS PASSED on the 1.069 game exe (timestamp 6AFC6D57). **0.4 has never run in game.** 0.3 ran in game on Dec 12-13 2026 (payload log: pitch 168, tabs, toggle and active tab mark worked, no error line).

## 0.4 = 0.3 + three changes (Alex, Dec 13 2026)
**A. The "Show preview" button sat on the first tab.** Cause, read in the engine (1.069), not guessed: a DockPanel keeps ONE child per placement. `eDockLayout::AddChild` (vt[1], exe+0x3283C0; vtable exe+0x10716A0) maps the `placement` word to a number (center 0, top 1, left 2, right 3, bottom 4; none / unknown -1) and stores the child in a `std::map<int, dialog>` at layout+0x10 (`operator[]` exe+0x329680, then assign). A second child with the same placement replaces the first; the replaced one is still a drawn child but `Arrange` (vt[4], exe+0x328CA0) never places it, so it stays at 0,0. 0.3's `rt_bar` had the toggle button and the zoom hint panel both on `placement="right"`. Fixed in the LAYOUT (`mod\INSTALL.md`): hint and button share one FlowPanel docked right, the tabs one docked left. `mod\check_layout.py` now tests that rule on every DockPanel of the file (vanilla itself has 7 DockPanels with a doubled placement, so the vocabulary check could not see it).
- Arrange order: top, bottom, right, left, center; a child that is not visible is skipped (also in `GetPreferredSize`, vt[3], exe+0x328780); right gets x = right edge - preferred width, left x = left edge; **nothing is clamped**: left + right wider than the panel overlap. `eFlowLayout` (vt exe+0x1071938: pref exe+0x32C190, arrange exe+0x32C2D0) and `eStackLayout` skip hidden children too.
- Because of "nothing is clamped": `zoom_hint_fit=1`. Each frame the tree draws, the dll compares the width of the tabs' panel + the hint's panel with their row; while they do not fit it hides `rt_zoom_hint` (the text), and shows it again when it fits with 16 px to spare. `eDialog::OnVisibilityChanged` (slot 5, exe+0xAC2510) invalidates the parents' layout itself, so no extra call. Estimated (font files; the font a FrameButton uses was not read): tabs 666 px, hint + toggle 370 px; the tree panel is 896 px at 1280, 1344 at 1920, 1792 at 2560. So the hint should only go at 1280 wide; with the preview hidden (tree = whole screen) it comes back.

**B. Section bands off.** `sections=0`, `section_labels=0` are now the defaults (dll and ini), and the staged layout no longer has `rt_sec_canvas` / `rt_sec_N` / `rt_sec_label_N` / `rt_secbg_N`; the 8 `rt_sec_N.tga` go out of the mod. The band code is still in the dll (dormant; `sections=1` with no canvas in the layout logs that once and does nothing). The **active tab mark stays**: it needs the `[tabs]` rows, the row pitch and the scroll position only (`sec_which` / `sec_at` in `rt_sec.c`), no band widget and not `sections`.

**C. Doctrine buttons.** `[doctrines]` in the ini, one line per doctrine: `<army>=Label;Tab:row;Tab:row;...` (at most 6 per army; Tab = a label of that army's `[tabs]` line, case ignored). Layout: FrameButtons `rt_doc_1..6` in `rt_doc_row`, a second row inside `rt_bar` (hidden in the XML; shown while the army has doctrines; a hidden row takes no height).
- A doctrine button is a switch. At most one is selected per army; clicking the selected one deselects it. The selected one shows `tab_active_format` (also with `tab_active=0`).
- With a doctrine selected, a tab click scrolls to that doctrine's row for the tab; a tab the doctrine does not list goes to its own `[tabs]` row. Selecting a doctrine also scrolls at once to its row of the section in view (if it has one); deselecting never scrolls. The horizontal scroll is never changed.
- The selection is kept per army while the game runs (not across restarts; reading the ini again forgets it).
- The active tab is still decided by the `[tabs]` rows alone. A jump (tab or doctrine) pins the section it went to until the scroll moves, the same rule as 0.3's clicked tab, so a doctrine row near the end of its section can not flip the mark. With the shipped rows it would not flip anyway (pitch 168, line 25 % down a 1300 px view: 0 of 216 cases over all zoom steps; e.g. Elysian Vehicles row 103 -> scroll 17304, Vehicles starts at 14448 and is the last section).
- Clicks arrive through the tree's Notify like the tabs' (codes 0x47540020..25). No new finder, no new hook slot; tree[30] Draw is now also hooked when only the tabs are on (for the zoom hint).
- **Command rows: shipped WITHOUT a Command item.** The four doctrine officer techs sit on rows 2 / 4 / 6 / 8 (tg 2.5 / 4.5), right under the defence / reinforcement techs of rows 0-1; the Command section is 10 rows (1680 px at 100 %). Sending the Command tab to row 6 would cut rows 0-5 off for no gain, so the Command tab always goes to row 0. To change that add e.g. `Command:6` to a line (the ini comment says the rows).
- `[tabs]`: `Support` now starts at the firesupport row (ig 10, tg 6; were 11 / 7): the basic / light / medium ... firesupport techs belong to Support.

`old\0.3\` keeps the 0.3 dll + ini + sources + layout + band textures.

Not seen in game (0.4): the two-row strip (heights, the 2 px gap, row 2 hidden = no height), hint + toggle side by side on the right, the real widths at 1280 / 1920, the doctrine buttons' look and their colour-tag mark, a doctrine jump.

## 0.3 (Dec 12 2026)

What has run in game: 0.2, once (Dec 12 2026 15:36-15:43, log in the launcher payload). Preview, zoom, path highlight, tooltip and the preview toggle ran without a crash. The army read FAILED in that run (`army: no army name at view+0x2B8 (size 2, capacity 31)`): the game keeps the army name as a heap std::string and 0.2 only read an in-place one. So 0.2's tabs, army background and any-of have never executed in game, and neither has anything of 0.3. Fixed in this build (the heap string is read); the first game run exercises all of that for the first time. **First thing to look for in the log when the tree opens: `army played: "ig"`** (or tg). Without that line nothing of tabs / bands / any-of can work.

Fix round of Dec 12 2026 (review findings, still version 0.3): army read (heap string); a research file the game does not read to its end is now reported (a mark typed without its `;`, a `;` in front of the closing brace, a BOM); the dll compares its own entry count with the engine's; more mark spellings; label text style guard; bands as wide as the view; labels move off icons; check scripts usable after the install; band labels in the mod's own font.

0.3 = 0.2 + two features, each behind its own ini switch and its own finders:
- **Any-of in the research file**: an entry marked `;any` in `unit_research_<army>.set` needs only ONE of its prerequisites. (0.2 could only do this from the ini.)
- **Section bands**: every `[tabs]` section of the tree gets a tinted band behind its icons, with the section name on it, and the tab of the section in view is highlighted.

`old\0.2\` keeps the 0.2 dll + ini, `old\0.1\` the stage 1 ones.

Stage 2 (0.2) = stage 1 + four features (any-of prerequisites from the ini, section tabs, preview toggle, army background). Stage 1 = parity port: one dll with every research tree feature of Guga's `gem_conquestui` (0.4.3: preview, zoom, library guard) and `gem_researchpath` (0.4.0: highlight, glow, lines, tooltip). The army page features of ConquestUI (portrait filter, mode button) are not here and stay in that dll.

## What the player gets
- Click a unit in the tree: it shows in the 3D inspector. Researched units stay clickable (preview only).
- Ctrl + mouse wheel zooms the tree around the mouse (40-150 %, kept while the game runs).
- Hover a locked unit: it and every prerequisite still missing use the hover frame, their glow widget shows, and the links between them switch to `progress_line_selected`.
- A locked unit's tooltip ends with `Requires: A, B, C` (research order, deepest first).
- 0.2 `any_of`: an any-of unit needs only ONE of its prerequisites researched (ticked in the same purchase also counts for "can I tick this"). Its tooltip reads `Requires any of: A, B` (direct prerequisites); the path highlight follows only its cheapest missing prerequisite (own cost + what that one still needs; a tie = the first in the set file).
- 0.3 `any_of_marks`: which units are any-of is written in the research file itself with `;any` (next section). The ini `[anyof]` list still works and is added to the marks.
- 0.2 `tabs`: up to 8 buttons above the tree, labelled per army from `[tabs]`; a click scrolls the tree to that row at any zoom.
- 0.4 `doctrines`: up to 6 buttons under the tabs, one per `[doctrines]` line of the army; a switch: with one selected the tabs jump to that doctrine's rows (section 0.4 above).
- 0.3 `sections` (**off since 0.4**, widgets out of the layout): each `[tabs]` section has its own tinted band behind the icons, from its first row to the next section's first row, across the whole tree. The bands scroll and zoom with the tree. `section_labels`: the section's name at the top left of its band. `tab_active`: the tab of the section you are looking at is drawn in another colour.
- 0.2 `preview_toggle`: a button gives the inspector's 30 % to the tree and back; kept while the game runs.
- 0.2 `background`: shows the layout widget `rt_bg_<army>` if there is one.

## Any-of in the research file (Alex: how to mark an entry)
File: `resource\set\dynamic_campaign\unit_research_<army>.set` in the mod. Type `;any` after the entry's closing `}`, on the same line, before the `;//total`. No mark = the entry needs ALL its `requires` units (the game's rule). With the mark = any ONE of them is enough.

Three real ig entries (lines 519, 541, 631 today), before and after:
```
	{"hellhound"                          requires "sentinel_fl_rl sentinel_mm_rl"                        costs  2   position    6 86}        ;//14
	{"hellhound"                          requires "sentinel_fl_rl sentinel_mm_rl"                        costs  2   position    6 86}        ;any ;//14

	{"baneblade"                          requires "rg_bc_mg macharius_ac_hkm"                            costs 2    position   14 88}        ;//65
	{"baneblade"                          requires "rg_bc_mg macharius_ac_hkm"                            costs 2    position   14 88}        ;any ;//65

	{"dk_hellhammer"                      requires "dk_lr_dc_hb_eng malcador_bc"                          costs 5    position   12 100}       ;//66
	{"dk_hellhammer"                      requires "dk_lr_dc_hb_eng malcador_bc"                          costs 5    position   12 100}       ;any ;//66
```
Hellhound then unlocks with either Sentinel, the Baneblade with `rg_bc_mg` or `macharius_ac_hkm`, the Hellhammer with `dk_lr_dc_hb_eng` or `malcador_bc`.

Rules:
- **One spelling: `;any`, typed AFTER the closing `}` and BEFORE the `;//total`** (as in the three examples). Use only that.
- **Run `python mod\check_marks.py "<full path of the .set>"` after EVERY hand edit and after every planner save** (read only; run it from a folder that is not the mod). It lists what the dll will read, and it ends with exit code 1 and an `ERROR:` line when the GAME would not read the file to its end.
- The mark only works as a comment. Three slips break the FILE, not just the mark (all three are caught by `check_marks.py` and named in the dll's log with the line):
  - the `;` left out or mistyped after the brace (`}   any ;//14`, `//any`, `:any`): the game stops reading the research file at that line, silently. Every entry below it is not loaded (for hellhound's line: 153 of 524 ig entries), and entries above that need one of them have a prerequisite that does not exist (8 such entries for that line; the review read a null dereference for a missing prerequisite icon at exe+0xDF645, i.e. a crash when the tree is built; not run, not re-read in this round).
  - `;any` typed in FRONT of the closing brace (`... position 6 86 ;any}`): the `;` comments the brace out, the entry never closes, the game's reader fails on the file there.
  - `any` typed in front of the closing brace without the `;` (`... position 6 86 any}`): a word the entry grammar does not know, the reader fails there.
  What the engine's error handler does after such a reader failure in the release exe was not read: treat it as "the tree is broken / may crash". The same goes for a file saved with a UTF-8 BOM (the game reads none of its entries) and any other text outside a block.
- The mark is for the entry's whole `requires` list. There is no "A and (B or C)".
- Tolerated spellings (the dll and the checker take them, do not rely on them): `; any`, `;ANY`, `;//any`, `;any_of`, `;anyof`, `;any of`, `;any one`, `;any one of`, each also with a `:` or `.` behind it. The mark AFTER the total (`;//14 ;any`) also works for the dll, but the planner then no longer updates that entry's total, for good: `check_marks.py` prints a note for it. NOT a mark: `;//14 any`, `;any of these` (logged as a near miss, exit code 1), a mark on the line above or below the entry, a mark on a `{positions}` entry.
- `tech` entries can be marked the same way. Careful with entries whose second prerequisite is a gate on purpose (regiment officer, doctrine techs): the mark lets the player skip the gate.
- An entry with one prerequisite can be marked; it changes nothing (logged as a note).
- Keep the file CRLF (`check_marks.py` exits 1 on any LF-only or CR-only line end) and ANSI / cp1252 (no BOM). Nothing else changes: names, costs, positions, the planner's `;//total`.
- Research planner (`research_forge.html`): **after typing marks by hand, open the .set again in the planner (Open .set) before the next planner save.** The planner keeps a draft of every open file in the browser and restores it at start; a planner tab that was opened before the hand edit still holds the old lines and writes them back, without the marks, without a word (READ in its `saveDraft` / `loadDraft`; the reviewer ran it in a browser). A file the planner has freshly opened keeps a mark that stands before the `;//total` through cost edits and moves (reviewer's browser run). An entry marked with no total (`} ;any`) gets its total appended on any planner save. The planner does not know any-of: its totals and its issue list stay "all of them", new entries never get a mark. [Dec 18 2026: superseded. The Forge now reads / writes `;any`, totals any-of entries by the cheapest path, and asks before overwriting a file changed on disk: `_notes\research_tree.md`, "Research Forge learns the dll".]
- Needs: the dll loaded, `any_of=1`, `any_of_marks=1`. With the dll or the feature off, marked entries silently need all their prerequisites again.
- The file is read when the game loads it (new campaign, loading a save, battle start). Whether an edit made while the game runs is picked up without a restart was not checked.

## How it works
Vtable slot swaps, plus up to three function-entry hooks (any-of). Every function is found by a byte signature in `.text`; its slot by pointer equality. A slot's content is never read as code. A slot that already holds another dll's hook is chained; one that holds other engine code is refused.

| Slot | Hook does | Features |
|---|---|---|
| tree[0] dtor, tree[62] Close | drop path / preview / zoom / section state, then the original | all tree features |
| tree[19] LayoutInit | original, then zoom capture + apply, then path graph build, 0.3: first fit of the bands | zoom, highlight, tooltip, sections |
| tree[69] Bind | original, then start the inspector; 0.3: find the band widgets | preview, sections |
| tree[34] Notify | icon toggle / deselect -> preview | preview |
| tree[30] Draw | follow the hovered icon; 0.3: refit the bands when zoom / sizes changed, find the section in view | highlight, glow, lines, sections, active tab |
| icon[73] IsDisabled | researched tree icons clickable | preview |
| icon[86] StateMap | researched look, then the path frame | preview, highlight |
| icon[74] LockedHint | append `Requires:` | tooltip |
| library[1] OnEvent | guard, then scene ready / unload | guard, preview |
| pane[51] OnMouseWheel | zoom instead of scroll | zoom |
| panelayout[4] Arrange | put the scroll back after a zoom | zoom |
| library[30] Draw (0.2) | nothing is drawn for the inspector the toggle hid | preview toggle |

0.3 adds no vtable hook. 0.2 additions to existing hooks: tree[69] Bind also finds the army, `rt_bar`, the tab buttons, the toggle, the background; tree[19] LayoutInit also reads the row pitch, retries the toggle bind, opens any-of icons on first paint; tree[34] Notify swallows our own click codes (`0x47540001` toggle, `0x47540010..17` tabs; buttons are wired with the engine's AddNotifyMapping).

Any-of entry hooks: `PrereqsMet` exe+0xE2480 and `CanResearchNow` exe+0xE2210 (1.069). Both start with the 5-byte `mov [rsp+8],rbx`; that is swapped for `jmp rel32` to a thunk page allocated within 2 GB (one 8-byte interlocked write; trampoline = the 5 bytes + jump to entry+5; ported from `gem_forcefield`). Refused when the entry's first bytes are not the engine's (another dll's patch). A unit that is not any-of, another army, or bad data = the engine's own function runs, unchanged.

0.3 row parser hook (file marks): the research row parser exe+0xDE440 (called once per entry by Research::Load) gets the same kind of entry hook; its first 5 bytes are `mov [rsp+10],dl` + `push rbp` (two whole instructions), so it is only patched at dll start. The hook is a pass-through: on the first entry of a load it reads, out of the engine's own reader (ctx[0] -> first lexer of its stack), the whole file text (std::string at lexer+0x98), the file name (lexer+0xC0, gives the army) and the cursor (lexer+0x40), finds the `;any` marks with a small lexer of its own, publishes the army's list, and always calls the engine's parser. No disk access, no engine call, no engine data written. Every pointer is VirtualQuery-checked first; any mismatch = no marks for that load + one log line.

What the mark reader knows about the game's loader (READ in the exe: Research::Load continues only while the next token is `{`; an entry's block must close right after its position): outside a block anything but `{`, blanks, `=`, a `;` comment, a `( )` directive or a `{# }` block ends the game's read, so the reader stops counting entries and taking marks there and reports the line (`text outside a block ("any") - the game stops reading the file here, N entries below are NOT loaded`). An entry that is still open when the next `{` or the end of the file comes, or that holds the bare word any / any_of / anyof, is where the game's reader fails (`entry "x" is not closed ...` / `entry "x" has the mark word inside its braces ...`). The reader does not check the rest of an entry's grammar (a missing `requires`, a string or an unknown block inside an entry).

The catch-all for everything the reader does not know: the hook counts its own calls per load = the entries the ENGINE parsed. When the next load starts or the tree opens, a difference to the reader's count is logged once, e.g. `any-of: unit_research_ig.set: the game parsed 372 entries, the dll counts 524 in the file (the research tree opened) - the game did not read the whole file: run mod\check_marks.py on it`. No such line = the engine made exactly as many row parser calls as the dll counts entries.

A row parser call whose reader can not be read takes out only the file marks of the army read last (its ini names stay; the other armies keep their marks; its next good load brings them back). A file whose name is not `unit_research_<army>.set` is passed through and changes no army's marks.

When each entry is patched:
- `any_of=1`, `any_of_marks=1` (shipped): row parser at start. The two predicates at start if `[anyof]` names a unit, otherwise when the first `;any` mark is read (the startup line says `ARMED`).
- `any_of_marks=0`: 0.2's behaviour (predicates at start only if `[anyof]` names a unit; nothing patched otherwise).
- Row parser not recognised or already patched by another dll: file marks OFF (logged), the ini list still works.

The any-of list of an army = ini `[anyof]` names + the file's marks. The file part is replaced at every load of that army's file; the ini part is fixed for the session.

Section bands: the staged layout puts a `<Panel id="rt_sec_canvas">` (no layout manager) as the first child of the tree's scroll content, holding 8 hidden pictures `rt_sec_1..8` and 8 hidden labels `rt_sec_label_1..8`. The content's stack layout stretches the panel to the whole sheet and draws it first (behind lines and icons); a panel without a layout never moves its children, so the dll places them: band k from `row_k x pitch x zoom - margin` to the next section's top, the last to the sheet's bottom, full sheet width. The dll pins the panel's preferred size to 1 x 1 (so the bands can not grow the scroll range) and clears the mouse-target bit of every band and label (byte +0x4C bit 2, what the engine does itself for panels and static texts), so hit-testing is what it is today. Where the tree view reaches past the sheet (a sheet narrower than the view at low zoom) the bands are made as wide as the view: the dll adds up the positions from the sheet to the scroll pane and extends the bands left / right to the pane's edges. A label whose place is under an icon of its row is moved to the right of that icon (+12 px); with no free place it keeps the ini position. Button texts and label sizes are only set on a widget whose own LayoutInit has run (its text style object, dialog+0x100 on 1.069, found by signature, is not null): the engine's text refresh reads that pointer without a null test. Per frame the Draw hook compares zoom, pitch, sheet size, offsets and the view's edges with the last fit and only refits on a change; it also reads the scroll position to find the section in view (the one at 25 % down the visible tree) and marks its tab by setting the button text to `<c(ffd24a)>Name`.

Finders are 30 units (21 from stage 1; 0.2: any-of predicates, army played, buttons + texts, research data (IconGap), percent panel shares, library draw; 0.3: research file row parser, section band widgets, section label widgets) (`rt_find.c`, `FD_*`), plus one soft finder that no feature depends on: the dialog's text style field (two signatures that must name the same offset, eDialog::LayoutInit exe+0xABC660 = eDialog vtable slot 19 and the text refresh at exe+0xAC9339; not found = the "LayoutInit has run" check is off, logged, texts are set as 0.2 did). A feature is ON only if its ini key is 1, all its units succeeded, and all its slots could be taken; otherwise only that feature is off and the log names the failed finder.

## Guga's dlls
At start the dll looks for `gem_conquestui.dll` and `gem_researchpath.dll` in the process and looks whose code sits in the feature's slots (we load after both, and no dll between them and us swaps these slots). The slots decide; their ini is read for the log, and for ResearchPath to tell highlight from tooltip (it installs the same hooks for both). Our feature stays OFF (logged with `!!!`) when:
- preview: ConquestUI's hook is in tree[69] / tree[34] / icon[73]
- zoom: ConquestUI's hook is in pane[51] / panelayout[4]
- highlight (+ glow, lines) / tooltip: ResearchPath's hook is in tree[30] / icon[74] and its `highlight` / `tooltip` is not 0

An ini that says on while the hooks are not in the slots (his finder or VirtualProtect failed) is not a clash: the log says `... ini says ... on but its hooks are not in the slots: ours stays ON`. Not covered: ResearchPath hooked with `highlight=1` but its hover finder failed (it then runs the tooltip only): ours stays off and nobody draws the highlight; its own log says `path highlight OFF (hovered dialog not found)`.

**So for this dll to do anything in a launcher build: set `research_preview=0` and `research_zoom=0` in `gem_conquestui.ini`, and take `gem_researchpath.dll` + `.ini` out of the payload.**

## Mod files it needs
- Stage 1 features: `id="inspector"` in `DynamicCampaignResearchTree.xml`, `rp_glow` in `UnitPortraitView.xml`, `progress_line_selected.tga` (all in the mod; `mod\check_mod.py`).
- 0.2 tabs / toggle: the `rt_bar` strip and two pot entries. Already in the mod (Dec 12 2026).
- 0.4: the staged layout (`mod\INSTALL.md`): new strip with `rt_doc_row` / `rt_doc_1..6`, band widgets out; the 8 `rt_sec_N.tga` are deleted from the mod. **Not installed** (the lead installs it). With the 0.3 layout the 0.4 dll logs `doctrines: the tree layout has no rt_doc_1 FrameButton` once and the tabs work as before.
- (0.3, no longer staged) section bands: the layout blocks (`rt_sec_canvas` + `rt_secbg_1..8`) and 8 textures `rt_sec_1..8.tga`: `mod\INSTALL.md` (staged under `mod\stage\`, checked by `mod\check_layout.py`; **not installed**). Without them the log says `sections: the tree layout has no "rt_sec_canvas" Panel ... - no bands` and nothing else changes.
- 0.3 any-of marks: no file. Alex types the marks (section above).

## ini `[researchtree]`
| Key | Default | Meaning |
|---|---|---|
| enabled, log, console, verbose | 1, 1, 0, 1 | as the other GEM dlls |
| research_preview | 1 | unit preview |
| inspector | inspector | id of the library dialog in the tree layout |
| library_guard | 1 | the guard ConquestUI always had |
| research_zoom | 1 | zoom |
| zoom_modifier | ctrl | ctrl / shift / alt / none |
| zoom_min, zoom_max, zoom_step | 40, 150, 20 | percent |
| zoom_delay | 150 | ms between two levels |
| zoom_remember | 1 | keep the zoom between openings |
| highlight, highlight_frame | 1, 1 | path highlight; frame 0-3 |
| glow, glow_widget | 1, rp_glow | glow widget per icon |
| lines | 1 | switch the path's links |
| line_texture, line_texture_check | progress_line_selected, 1 | link texture; check the file exists |
| line_color | FFFFFFFF | AARRGGBB |
| line_to_researched | 1 | also links back to researched units |
| tooltip, tooltip_prefix, tooltip_separator, tooltip_max_names, tooltip_more | 1, `\nRequires:\s`, `,\s`, 4, `,\s+%d more` | tooltip text |
| any_of | 1 | any-of prerequisites (file marks + `[anyof]`); 0 = off, nothing patched |
| any_of_marks | 1 | **0.3**: read the `;any` marks of `unit_research_<army>.set` as the game loads it; 0 = only the `[anyof]` list (0.2 behaviour) |
| tooltip_anyof_prefix | `\nRequires any of:\s` | tooltip text for an any-of unit with 2+ prerequisites |
| tabs | 1 | 0.2: section tabs; off when `[tabs]` has no army line |
| tab_row_pitch | 0 | pixels per tree row at 100 %; 0 = icon height + the set file's `IconGap` |
| doctrines | 1 | **0.4**: doctrine buttons (needs `tabs`); off when `[doctrines]` has no usable line |
| zoom_hint_fit | 1 | **0.4**: hide `rt_zoom_hint` while the strip's first row is too narrow for it; 0 = leave it alone |
| sections | 0 | **0.3**, default 0 since 0.4 (was 1): 0 off, 1 scrolling bands, 2 fixed backdrop that changes with the section in view (`rt_secbg_N`); off when `[tabs]` has no army line; works with `tabs=0` |
| section_canvas, section_prefix, section_backdrop_prefix | rt_sec_canvas, rt_sec_, rt_secbg_ | **0.3**: widget ids in the layout (letters, digits, `_`) |
| section_top_margin | -1 | **0.3**: how far a band starts above its first row, px at 100 %; -1 = half the IconGap; 0..4096 |
| section_labels | 0 | **0.3**, default 0 since 0.4 (was 1): the section name on its band (needs `sections=1`) |
| section_label_prefix, section_label_x, section_label_y | rt_sec_label_, 12, 4 | **0.3**: label widget ids; label position from the band's left edge / below the top of the section's first row, px, -4096..4096 |
| tab_active | 1 | **0.3**: mark the tab of the section in view (needs `tabs`; does not need `sections`) |
| tab_active_format | `<c(ffd24a)>%s` | **0.3**: the active tab's text (0.4: also the selected doctrine button's), exactly one `%s`. If the tag shows as plain text in game use `[ %s ]` |
| tab_active_line | 25 | **0.3**: a section is "in view" when it reaches this far down the visible tree, percent 0..90 |
| preview_toggle | 1 | 0.2: the hide / show preview button |
| preview_start_hidden | 0 | 1 = the preview starts hidden each game start |
| preview_hide_label, preview_show_label | `main_menu2/dynamic_campaign/gem_rt_preview_hide`, `..._show` | button text: localisation key (has `/`, no space) or plain text |
| preview_hide_text, preview_show_text | Hide preview, Show preview | English used when the game has no text for the key |
| background, background_prefix | 1, `rt_bg_` | 0.2: show the widget `<prefix><army>` |

`[anyof]`: `<army>=unit_a,unit_b,unit_c` (comma separated research entry names, as in `unit_research_<army>.set`; 1-63 characters each, at most 128 per army, 8 armies; a second line for the same army is ignored and logged). Added to the file's `;any` marks. Shipped empty: mark the entries in the file instead. A name with no icon in the tree is ignored and named in the log when the tree opens.

`[tabs]`: `<army>=Label:row,Label:row,...` (at most 8). Row = the second number of a research entry's `position` (decimals allowed, e.g. `33.5`); malformed items are skipped and counted in the log. Army = the name the campaign loads the research set by (`ig`, `tg`...). 0.3: the same lines are the sections of the bands; band N / label N / texture `rt_sec_N` = the N-th entry of the line.

## Limits
- Game exe only; editor / server: one log line, nothing patched.
- Zoom memory is per game session.
- 1024 icons for the zoom, 2048 icons / 4096 links for the path (more are left alone, logged).
- Any-of covers the two engine predicates and the first paint only (see "Not proven"). One mark = the entry's whole requires list. Mutually exclusive groups are not in this version.
- Marks: 128 any-of units per army (ini + marks), names up to 63 characters, 8 armies, file text up to 4 MB; marks inside an `(include)`d file are not read (none exists).
- Tabs scroll vertically only; the scroll pane clamps the last tabs to the end of the tree.
- Marks, what `check_marks.py` and the dll's reader do NOT catch: a broken entry that is not one of the three slips above (a missing `requires`, a quoted word or an unknown block inside an entry, `{anyof "x"}` as a block of its own). In game the "the game parsed X entries, the dll counts Y" log line catches those; offline nothing does. A file with a BOM gives no log line at all (the game reads no entry, so the hook is never called): only `check_marks.py` says it.
- Bands: 8 per army; a section whose first row is past the end of the sheet gets no band; rows above the first section's row get no band. Armies without a `[tabs]` line (sm, csm) get none.
- Bands at low zoom: the sheet (icon extent) is 2772 px wide for ig and 2632 px for tg at 100 %; at the zoom steps 83 / 69 / 58 / 48 / 40 % that is 2310 / 1925 / 1604 / 1337 / 1109 px (ig) and 2193 / 1828 / 1523 / 1269 / 1053 px (tg). The tree view is about 1886 px wide on a 1920 screen, so the sheet is narrower than the view from 58 % down (ig) / 69 % down (tg). The dll then widens the bands to the view's edges. NOT SEEN: where the engine puts a sheet narrower than the view (left or centred), and whether a band that reaches outside the sheet is drawn or clipped by the sheet. If it is clipped, the bands end with the sheet at those zoom steps (as before this fix): look at 40 % in the test.

`[doctrines]` (0.4): `<army>=Label;Tab:row;Tab:row;...`, one line per doctrine, several lines per army, at most 6 per army. Label = plain text or a localisation key (a `/` and no space), 1-63 characters. Tab = the label of one of that army's `[tabs]` entries as written there (upper / lower case ignored); row as in `[tabs]`. Read after `[tabs]` wherever it stands in the file. Skipped and logged (counted per army): a Tab that is not in `[tabs]`, an item that is not `Tab:row`, a bad row, a second row for the same tab. Refused and logged: a line with no label, a doctrine with no usable item, the same doctrine name twice, a 7th doctrine, an army with no `[tabs]` line. Shipped:
```
ig=Cadian;Specialists:17;Squads:39;Emplacements:60;Vehicles:86
ig=Krieg;Specialists:22;Squads:45;Emplacements:68;Vehicles:95
ig=Elysian;Specialists:27;Squads:51;Emplacements:74;Vehicles:103
ig=Steel Legion;Specialists:32;Squads:55;Emplacements:80;Vehicles:113
tg=Blood Pact;Specialists:13;Squads:24;Emplacements:33.5;Vehicles:47
tg=Death Guard;Specialists:18;Squads:28;Emplacements:40;Vehicles:58
```
All 24 rows were checked against the live `unit_research_ig.set` / `_tg.set` on Dec 13 2026 (each is the first row of that doctrine's block in that section). When the research file's rows move, these have to follow.

Log lines of 0.4 (verbose=1 unless noted): `doctrine buttons: ON (6 doctrine(s) for 2 army/armies; ...)` at start; when the tree opens `doctrines: 4 doctrine(s) for army "ig" on 6 layout buttons, none selected` (verbose 6); a click (verbose 20) `doctrines: "Elysian" selected` then `tabs: "Vehicles" of doctrine "Elysian" -> row 103, scroll y 17304 (zoom 100%, was 14448)`; `zoom hint: hidden: no room beside the tabs (row 894 px, tabs 666 px, hint + toggle panel 370 px, hint 217 px)` (verbose 12) gives the REAL widths. Problems: `doctrines: the tree layout has no rt_doc_1 FrameButton` (old layout), `ini [doctrines] ...` lines (bad items), `zoom hint: rt_zoom_hint's panel and the tabs' panel are not two children of one row` (layout edited; the hint is then left alone).

## Files
- `src\gem_researchtree.c` unity file (version, features, DllMain); `rt_core.h` helpers + resolver; `rt_find.c` finders; `rt_preview.c`, `rt_zoom.c`, `rt_path.c` features; `rt_ui.c` (0.2: army, `[tabs]` / `[anyof]` parsing, tabs, toggle, background; 0.3: the any-of list in use = ini + marks), `rt_anyof.c` (0.2: predicates, first paint, entry patch); `rt_marks.c` (0.3: mark reader, row parser hook, lazy predicate install); `rt_sec.c` (0.3: bands, labels, active tab, backdrop mode; 0.4: the section in view for the doctrine buttons); `rt_ui.c` also holds 0.4's `[doctrines]` parser, doctrine buttons and zoom hint check; `rt_hooks.c` feature table, merged hooks, Guga check, installer; `rt_test.c` offline test.
- `src\gem_researchtree.ini`, `build.bat`, `dist\`, `tests\` (`sets\` = copies of the mod's research files for the test, plus `marked\`, `stop\`, `broken\`, `inrow\`, `bom\` = the ig copy with test marks / with one typing slip each; `make_sets.py` refreshes them), `mod\` (`check_marks.py`, `check_layout.py` and `check_mod.py` (both usable before and after the install), stage, install notes), `launcher\card.txt`, `old\`, `re\` (RE scripts; `re\dis.py` shadows Python's `dis`, so run capstone scripts from another folder).
- The launcher builder (`make_invictus.py`) wants the dll newer than every `.c` / `.h` in `src` except `rt_test.c`: always run `build.bat` after editing any source file.

## Log (`gem_researchtree.log` next to the dll)
- `GEM ResearchTree 0.3 loaded into call_to_arms.exe (timestamp ...)`
- `engine:` lines = every found address / offset
- `gem_conquestui.dll is loaded: ...` and `!!!` lines when one of Guga's dlls still does a feature
- `hooks (slot <- what it held, chained): ...`
- one line per feature (16 now, printed as a table: name, then the status; shown below as `name: status`): `ON ...`, `off (ini)`, `OFF (engine code not recognised)` + the failed finder names, `OFF (gem_conquestui.dll still does this ...)`, `OFF (VirtualProtect failed)`
- 0.2 feature lines: `section tabs: ON (2 army line(s); buttons rt_tab_1..rt_tab_8; row pitch icon height + IconGap)`; `preview toggle: ON (button rt_preview_toggle; starts shown)`; `army background: ON (widget rt_bg_<army>)`
- 0.3 feature lines with the shipped ini:
  - `any-of prerequisites: ARMED (no [anyof] name; the predicates are entry-hooked when the first ";any" mark is found)` (with ini names: `ON (N ini name(s) for M army/armies + the ";any" marks; PrereqsMet exe+0x... and CanResearchNow exe+0x... entry-hooked)`)
  - `any-of file marks: ON (";any" marks of unit_research_<army>.set read at load; row parser exe+0xDE440 entry-hooked)`
  - `section bands: ON (scrolling bands; "rt_sec_canvas" + rt_sec_1..8; top margin IconGap/2)`
  - `section labels: ON (rt_sec_label_1..8 at +12,+4)`
  - `active tab mark: ON (format "<c(ffd24a)>%s", line 25%)`
- when the tree opens (verbose=1, capped): `army played: "ig"`, `tabs: 6 tab(s) for army "ig" on 8 layout buttons`, `tabs: row pitch N px (icon height H + IconGap G)`, `preview toggle: bound (...)`, `background: the tree layout has no "rt_bg_ig" - nothing shown`, 0.3: `sections: 8 band picture(s), 8 label(s) for army "ig" (6 section(s))`

## Load order
Alphabetical: `gem_campaignlink`, `gem_conquestui`, `gem_researchpath` load before, `gem_unithistory` after. CampaignLink repoints the battle-start research load call (exe+0x431FFE on 1.069) to its own page before our finders run: the "army played" finder reads only that site's `lea rdx,[rdi+ARMY]` operand (site known by its first call, the research getter) and takes Research::Load and the string offset from the file-name literal's own reference, so a repointed call is accepted when it leaves the exe image (logged: `research load call at exe+0x... is repointed by another dll`). A call repointed to other engine code fails that unit only. Offline test: both cases. ConquestUI's library guard is already in library[1] when we look: it is chained (shown in the `hooks` line). The 0.3 row parser finder does not follow any call another dll may repoint: the parser is found by its own signature and the `requires` literal's reference; the calls inside it are only compared with independently found functions when they still point into the exe.

## Build / test
```
build.bat
build.bat test "D:\SteamLibrary\steamapps\common\Call to Arms - Gates of Hell\binaries\x64"
```
zig 0.14.0, `-Wall -Wextra` clean for both targets. The test ends `ALL TESTS PASSED`; output kept in `tests\test_1069.txt`. `dist\rt_test.exe set <file>` prints what the dll reads in one research file; `dist\rt_test.exe raw <file ...>` prints the same in a form a script can compare with `check_marks.py` (the text ends at a no-access page: a read past its end faults). After the test run `build.bat` once more if a source file was edited in between (launcher builder's age check).

## First things to check in the log for 0.3 (in this order)
0. **When the tree opens: `army played: "ig"`** (verbose=1). This is the line the only game run so far did not give. If instead `army: no army name at view+0x2B8 (size N, capacity M, ...) - army unknown: tabs, backgrounds, sections and any-of do nothing`: stop there and send the log; nothing below can work. (The line also names the research file last read, as a hint only; the dll never takes the army from it.)
1. The five 0.3 feature lines above. `any-of file marks: OFF (...) - only the ini [anyof] list is used` = the row parser was not recognised or is already patched; marks then do nothing. Among the `engine:` lines: `eDialog::LayoutInit exe+0xABC660` and `dlg.textStyle 0x100`; `dialog text style field not recognised - ...` instead = the text guard is off (not a failure of any feature).
2. On loading a campaign / save (before the tree is opened), one line per research file: `any-of: unit_research_ig.set: 524 entries, 0 marked ";any" + 0 from ini [anyof] = 0 any-of unit(s) for army "ig"`. This line shows the hook reads the engine's reader and what the DLL counts in the file's text (524 for ig, 285 for tg today). It is not by itself proof that the game read 524 entries: that is the absence of a `the game parsed X entries, the dll counts Y in the file` line when the tree opens (the dll compares its count with the number of row parser calls the engine made; with verbose=8 the equal case is logged too: `... the game parsed 524 entries, the same as the dll counts in the file`). If instead `any-of marks: the reader's text could not be read (<which check>) - no marks for this load; the file marks of army "ig" (read last) are taken out, other armies keep theirs`: an offset is wrong; marks do nothing, nothing else is affected. No such line at all for ig / tg = the hook is not called (or the file has a BOM: the game reads no entry of it).
3. After Alex marks an entry: the same line names it, e.g. `... 1 marked ";any" (hellhound) + 0 from ini [anyof] = 1 any-of unit(s) for army "ig"`, followed once by `any-of prerequisites: ON (first ";any" mark; PrereqsMet exe+0xE2480 and CanResearchNow exe+0xE2210 entry-hooked)`. A file the game does not read to its end: `any-of: unit_research_ig.set line 519: text outside a block ("any") - the game stops reading the file here, 153 entries below are NOT loaded`, `... line 519: entry "hellhound" is not closed (a ";" in front of its closing brace hides the brace) - the game's reader FAILS on this file here, 153 entries below it not read`, `... entry "hellhound" has the mark word inside its braces with no ";" in front ...`. Ignored marks: `any-of: unit_research_ig.set line N: comment mentions "any" but is not the mark ";any" - ignored` / `... ";any" with no research entry before it on that line - ignored`.
4. When the tree opens, after line 0: `any-of: army "ig": N of M listed units are in this tree, K switched from locked to researchable`. With verbose=6 also `army played: the research file last read is unit_research_ig.set (the same army)`.
5. Bands, when the tree opens: `sections: 8 band picture(s), 8 label(s) for army "ig" (6 section(s))`. Any of these instead = no bands, tree as before: `sections: the tree layout has no "rt_sec_canvas" Panel` (layout not installed), `... is not a plain Panel`, `... is not the first thing inside the scroll content`, `... has a layout manager`, `sections: row pitch unknown - bands hidden; set tab_row_pitch in the ini`, `sections: band N kept size WxH (asked WxH)` (the engine clamped a band).
6. With `verbose=1` also: `sections: 6 band(s) fitted (layout): zoom 100%, pitch 168, sheet WxH, bands x X0..X1, tops 0, 1834, 2506, 6202, 10066, 14434` (ig, if the row pitch is 168; `bands x` = 0..sheet width, or the view's edges where the view is wider than the sheet) and `tabs: active section "Support" (scroll y N)` while scrolling. `sections: label N moved right to x X (an icon stands on its place at x 12)` when a label was moved off an icon.
7. Text guard: `buttons: N text(s) set after the tree's LayoutInit (the buttons were not initialised at Bind)` (verbose) is fine. `buttons: N button(s) have no text style after the tree's LayoutInit - a tab stays hidden, the toggle without text` or `sections: label N is not initialised yet (no text style) - not shown until it is` that never goes away = that widget never got its LayoutInit: send the log.

0.2's list still applies:
1. `army played: "<army>"` (line 0 above). If instead `army: no army name at view+0x2B8 ...` or `army: the research tree's owner is not the campaign view`: tabs, bands, backgrounds and any-of then do nothing (stage 1 features are not affected).
2. `tabs: row pitch N px (icon height H + IconGap G)`: G must be the set file's IconGap (28 for ig). `tabs: row pitch unknown` = set `tab_row_pitch` in the ini. The bands use the same pitch.
3. A tab click at verbose 20: `tabs: "Support" -> row 10, scroll y N (zoom Z%, was M)`. If the tree lands a constant amount off, put the difference into `tab_row_pitch` or the rows.
4. `preview toggle: bound (...)` (shares 0.30 / 0.70). `preview toggle: <reason> - no toggle (button stays hidden)` names what was not as expected.
5. Toggle click at verbose 20: `preview toggle: preview hidden (shares: tree side 1.00, inspector 0.00)`. If the log says that and the screen does not change, the relayout call is the wrong one (UNTESTED, below).

## UNTESTED in game: preview toggle relayout
READ: the PercentPanel's shares live in its layout object (panel+0x110 -> std::map at +0x18, node: child +0x20, share float +0x30; worker exe+0x37B820). Hiding writes inspector share 0 and tree side 1.0 (their sum), inspector min size 0, clears the inspector's visible flag, then calls the panel's InvalidateLayout slot; showing writes all of it back. INFERRED: that InvalidateLayout makes the panel arrange again on the next frame, and that a share of 0 gives a zero-size child without a divide problem. The PercentPanel is `direction="vertical"` (READ, tree layout line 10: the tree's DockPanel 0.7 above, the inspector 0.3 below), so hiding the preview gives the tree more HEIGHT, not width. What to look for: the tree grows to the full window height and the preview disappears at once; if the tree only grows after a zoom step or a window resize, the invalidate does not reach the panel; if the 3D unit still shows over the tree, the library Draw hook does not cover it. Fallback if it misbehaves: `preview_toggle=0`. (The 0.2 game run of Dec 12 logged a toggle hide / show without a crash; what the screen did was not reported.)

## Test in game for 0.4 (Alex)
Needs: the launcher rebuilt with the 0.4 dll + ini, the staged layout installed, the game restarted.
1. Open the ig tree at your normal resolution. Row 1: six tabs on the left; on the right the text "Ctrl + mouse wheel: zoom" and, right of it, the "Hide preview" button. Nothing on top of anything. Row 2: Cadian, Krieg, Elysian, Steel Legion, left aligned, same look as the tabs.
2. The tree background is the plain map again (no coloured bands, no section names). The tab of the section in view is still amber while you scroll.
3. Click Elysian: it turns amber. Click Vehicles: the tree jumps to the Elysian vehicles (row 103); the Vehicles tab is amber. Click Squads, Specialists, Emplacements: each goes to the Elysian rows. Support and Command go to their usual place.
4. With Vehicles in view click Krieg: Elysian goes back to normal, Krieg is amber, the tree jumps to the Krieg vehicles at once. Click Krieg again: no button amber, the tree does not move, the tabs go to their own rows again.
5. Close the tree, open it again: the doctrine picked before is still amber. Start a tg campaign: Blood Pact / Death Guard only, none picked.
6. Hide the preview and show it again: the strip stays in order (the right group follows the right edge).
7. If you can, run once at 1280 x 720 (or a narrow window): the zoom text should disappear instead of lying over the tabs, and the log line `zoom hint: hidden ...` gives the real pixel widths.
If a button text shows the raw `<c(ffd24a)>` tag: set `tab_active_format=[ %s ]` in the ini.

## Test in game (0.3 list, Alex)
1. Launcher build with the dll, ConquestUI ini `research_preview=0`, `research_zoom=0`, no `gem_researchpath`.
2. Log: all 16 feature lines `ON` (any-of prerequisites: `ARMED`), no `!!!` line. Open the tree once BEFORE installing anything: the log must say `army played: "ig"` (line 0 above) and the six tabs must show with their names (0.2's tabs have never been seen in game either). If the army line is missing, stop and send the log.
3. 0.3 bands: install the 9 staged files (`mod\INSTALL.md`), restart the game. Open the ig tree: six tinted bands with their names, behind the icons and lines; scroll through the whole tree; Ctrl+wheel to 150 % and down to 40 % (bands must follow the icons exactly). **Look at 40 %**: the sheet is then narrower than the view; the bands should reach both edges of the view. If they end where the icons end, the engine clips them to the sheet (not seen so far): tell Claude which side the sheet sits on. Wheel scroll and drag over an empty band area must work as before; click every tab (the section's first row lands at the top, inside its own band; the clicked tab changes colour); toggle the preview (the tree gets taller; the bands must not move or change); close and reopen; tg tree (its "Squads" label should stand to the right of the first icon, not under it). If the bands look wrong but the tree is fine: `sections=2` (fixed backdrop) or `sections=0` in the ini. The label font is the mod's `techno_narrow` 25 in gold `F0B85A` (a string the mod's campaign map layout already uses): Alex's call whether that is the look wanted.
4. 0.3 marks: mark one entry (e.g. hellhound: `;any` after the `}`, before the `;//14`), run `check_marks.py` (must end with exit code 0 and list hellhound), load the campaign, read log lines 2 and 3 above, open the tree (no `the game parsed X entries, the dll counts Y` line), research ONE of its two prerequisites: the entry must unlock, be tickable and buyable, show `Requires any of:` while locked, and still be unlocked after a save / load and after a battle.
5. 0.2: click every tab at 40 / 100 / 150 % zoom; toggle the preview with a unit shown, with none, click a unit while hidden, toggle back, close and reopen the tree, switch army (new campaign).
6. Conquest research tree: click units (locked, researchable, researched), Ctrl+wheel in / out / to the limits, close and reopen, hover a deep locked unit, read its tooltip, switch army pages and back, leave to the main menu and reload a save.

## Seen in game / never run
- SEEN (0.2, Dec 12 2026 15:36-15:43, READ in the live log; no minidump from that session): the dll loads, the finders and hooks install beside ConquestUI and CampaignLink (`research load call at exe+0x431FFE is repointed by another dll`), the tree opens with 525 icons / 533 lines bound, zoom 83 / 100 / 120 %, the preview shows, the toggle hides and shows (its FrameButton got its text at Bind), the tree is released. What the screen looked like was not reported.
- DISPROVED by that run: "the army name is an in-place std::string". It is heap-allocated in game (size 2, capacity 31). The read now follows the pointer after a VirtualQuery check, as the engine does (Research::Load exe+0xDC9EC: `cmp qword [rdi+0x18],0xF ; jbe ; mov rdi,[rdi]`).
- NEVER RUN in game: 0.2's tabs (button SetText + AddNotifyMapping at Bind, IconGap read), army background, any-of from the ini (the two predicate entry hooks, the first-paint state change); everything of 0.3 (row parser hook, marks, bands, labels, active tab); everything of this fix round. The first game run after this build exercises all of them together.

## Not proven (static RE only)
This fix round, only a game run can settle:
- Army: that the heap string at view+0x2B8 is the army name (`ig` / `tg`) when the tree is bound. The log line of the 0.2 run gives its size (2) and capacity (31), not its text.
- Text style guard: that dialog+0x100 is non-null for the XML's tab buttons / labels by the time the tree's Bind / LayoutInit runs (READ: only the widget's own LayoutInit fills it). A label that never gets it stays hidden and is logged.
- Bands as wide as the view: that the positions summed from the sheet up to the scroll pane give the view's left edge in the sheet's coordinates (INFERRED from the engine scrolling by moving the content; where a narrow content is put is not read), and that a band reaching past the sheet is drawn.
- Labels moved off icons: uses the label's measured width; the font metrics were not measured offline.
- The entry-count comparison: that Research::Load makes exactly one row parser call per entry (READ in the loader; RUN only against the emulation of the loader, 524 / 285 / 0 for the live ig / tg / sm files).
- What the game does after a reader failure in a research file (the error handler was not read).

0.3, only a game run can settle:
- Marks: that the hook really sees the reader / lexer as read from the bytes (offsets 0x18 / 0x20 / 0x40 / 0x98 / 0xC0 are READ and found by signature; at run time every pointer is checked, a mismatch = no marks + a log line; that it can not crash is a design claim, tested only against fake and broken readers offline). That the file name in the lexer still holds `unit_research_<army>.set`. Which thread loads research and that two loads never overlap (the hook has an interlocked busy flag and passes straight through when busy).
- Marks: the lazy predicate patch at run time (first mark found while the game is loading a campaign). Offline it was run on the mapped exe image only.
- Marks: the row parser entry patch itself in the live process (two instructions moved to a trampoline; RUN on the mapped image, calls through it only with a stub in place of the engine's parser body).
- Marks: with `any_of_marks=1` the row parser is always entry-hooked, also when no entry is marked.
- Marks: whether the engine re-reads an edited loose file in the same session. (The planner round trip was run in a browser by the reviewer on scratch copies: marks before the total survive; see the planner rule above.)
- Bands: the XML. A layout-less Panel with children inside the ScrollableContent has no vanilla example (every element pair has). Worst case the layout does not load or the children are dropped.
- Bands: that they draw stretched, clipped and behind the icons, including bands taller than 4096 px (ig Vehicles is 5880 px at 100 %). Tint strength (alpha blending of the new TGAs not read). What a missing `rt_sec_N.tga` does (install all 9 files together).
- Bands: wheel zoom, wheel scroll and drag scroll over a band behave as before (the mouse-target bit is cleared for that; READ logic, not run).
- Bands: pinning the canvas' preferred size keeps the scroll range unchanged.
- Labels: a StaticText sized and placed by the dll in a layout-less panel draws; that a label does not sit behind icons (ig first rows start at column 3.5; tg "Squads" has an entry in column 1 and its label is moved right of it by the dll; `section_label_x / _y`, or `section_labels=0`).
- Active tab: that `<c(ffd24a)>` colours a FrameButton's text instead of showing literally (one vanilla precedent, `button/close_lost`). If literal: `tab_active_format=[ %s ]`.
- Everything below, because bands and marks stand on it: row pitch, the army string, the zoom port.

0.2, only a game run can settle:
- Army: the name the research set is loaded by sits at campaign view +0x1D8 (session) +0xA0 (READ: `lea rsi,[r15+0x1D8]` / `lea rdx,[r15+0x278]` before Research::Load at exe+0x1122C7; the loader does `add rdi,0x40` and formats `unit_research_%1%.set` with it), so the std::string is at view+0x2B8. SEEN in the 0.2 run: the tree's owner IS that view at Bind (the vtable check passed) and a string of size 2, capacity 31 (heap) is there; 0.2 refused it, this build reads it. Its text has not been seen. 0.3 gives a cross-check: the army in the `any-of: unit_research_<army>.set ...` line comes from the file name and is certain (logged beside `army played` at verbose 6; never used in its place).
- Any-of: whether the two predicates are the ONLY all-of checks. READ: PrereqsMet has 6 call sites, CanResearchNow 1. INFERRED: the buy itself and the state recompute after a purchase go through them. If an any-of unit shows researchable but the buy is refused, or it falls back to locked after buying something else, another check exists. The first-paint fix (state 3 -> 2) only runs at LayoutInit.
- Tabs: row pitch = icon height + IconGap (READ exe+0xE0CA5..0xE0D0F); the ScrollPane's 16 px inset and the canvas origin are not added, so a tab may land up to a few px off; the scroll setter clamps.
- Toggle: the relayout = clear the panel's layout-valid bit (+0x48 bit 0), then panel slot 4, as the engine's slot 5 does (READ exe+0xAC24E0, exe+0xAC257F); see UNTESTED above; also whether hiding an inspector whose scene is loading is safe (the dll does not stop the library, it only hides it and skips its Draw).
- Buttons: eFrameButton slot 25 = SetText, text object at button+0x78, `or byte [btn+0x180],1` before AddNotifyMapping (READ at tree Bind); that a button hidden in XML and shown later lays out in the FlowPanel; that `<StackPanel placement="top">` as first child docks above the tree.
- Label fallback: Localization returns the key itself for a missing entry (ConquestUI's rule).

Everything in game. The offline test proves the finders, the slot and entry handling and the logic on fake objects, not the behaviour inside the engine.

## 0.6 (Dec 15 2026)
- Limit frames: at tree bind each icon asks gem_unithistory.dll `GemUH_LimitKind(key)` and shows `uc_limited` (gold) or `uc_rare` (purple) inside the icon (UnitPortraitView.xml). Ini `limit_frames=1`, `limit_widget`, `rare_widget`. dll sha256 A19F960CF1058ADD, `old\0.6`. Untested in game.
