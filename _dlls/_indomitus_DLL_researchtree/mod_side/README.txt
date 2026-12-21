GEM ResearchTree 0.4 - mod side (as it is in Invictus DEV, Dec 13 2026)

DynamicCampaignResearchTree.xml  -> resource\interface\layout\views\
    the strip rt_bar: rt_tab_1..8, rt_zoom_hint, rt_preview_toggle, row rt_doc_row with rt_doc_1..6.
    Tree 70% / inspector 30%. A DockPanel keeps one child per placement: keep each side in ONE FlowPanel.
UnitPortraitView.xml             -> resource\interface\layout\views\
    card_back = opaque plate behind every portrait, so the research lines do not show through dimmed cards.
card_back.png                    -> resource\interface\scene\portrait_squad\
dlg_frontend.pot.fragment        -> three keys for localizations\default\interface\text\dlg_frontend.pot
    (gem_rt_preview_hide, gem_rt_preview_show, gem_rt_zoom_hint)
progress_line_selected.tga       -> unchanged, the one of _indomitus_DLL_research_path\mod_side
check_marks.py                   -> python check_marks.py <unit_research_X.set>: checks the ";any" marks of a research file

Tabs and doctrine buttons are set per army in gem_researchtree.ini ([tabs], [doctrines]); the rows are the
second number of a research entry's position. Move a block in unit_research_<army>.set = update the rows.

0.8 (Dec 21 2026): MultiplayerLibraryView.xml -> resource\interface\layout\views\
    the strip unit_cost (texts unit_cost_mp, unit_cost_cp) over the preview's 3D view, top right: the unit price line
    of ResearchTree 0.8 and UnitHistory 0.48. Without it both dlls show no price line.
