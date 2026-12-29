# GEM KillReward 0.3.2

Conquest only. Kills earn points, and a store on the campaign page trades them for ammo, manpower and research. Each
faction has its own name for the points: Requisition, Skulls, Biomass, WAAAGH!, Zeal.

**Status:** 0.3.0 cross-built with zig 0.17.1 (rebuild with `build.bat` for the payload). Its checks pass on the 1.069 game,
editor and server exes (`test_expected.txt`). **0.3.0 is not yet run in game.**

**0.3.2 (Dec 28, 19:09): fauna size 2 gives +3** (`FaunaSizePoints=1,1,3,5,10,25,50,100`, built-in default and ini; an
older `.ini` in the payload with the old line would still give 1 - copy `dist\gem_killreward.ini` too).

**0.3.1 (Dec 28, 18:57): the store's prices follow the campaign's Resources setting.**

| Resources | one "+" of ammo | one "+" of manpower | one research |
|---|---|---|---|
| Rich (very high) | 125 for 25 | 100 for 25 | 250 |
| Abundant (high) | 100 for 25 | 75 for 25 | 300 |
| Average (standard) | 75 for 25 | 50 for 25 | 350 |
| Scarce (low) | 50 for 25 | 25 for 25 | 400 |

- Ini: `EconomyPrices=1` and `PricesVeryHigh` / `PricesHigh` / `PricesStandard` / `PricesLow` = `ammo:points, manpower:points,
  research:points`. `EconomyPrices=0` goes back to `AmmoStep` .. `ResearchCost` for every campaign.
- The dll reads the setting from the campaign (session +0x21C) each time the page opens; rows, tooltip and "+" follow.
  An order made at other prices is cleared. Log: `prices: campaign Resources setting N = ...`.
- **To confirm in game:** that the number is 0 Scarce, 1 Average, 2 Abundant, 3 Rich. That order is taken from the game's
  file names (low, standard, high, very_high), not yet seen in a log. If a campaign shows the wrong row, the log line
  tells which number it has; swap the ini lines accordingly.
- Copy the new ini with the dll. Offline checks pass; not yet run in game.

**0.3.0 (Dec 28, 02:46): co-op partners' kills count.** In a co-op conquest battle 0.2.3 banked the host's kills only: the
engine keeps one statistics record per player and the dll read the local player's. Now, with `CountCoop=1` (default), the
kills of every other **human** player on your team are read from their own records and go into the same bank - the one on
the PC that writes the campaign save (the host's). Bots on your team (the Defender AI, call-in bots, GEM HiveSwarm's Hive
Fleet) still give nothing. Who is human and on your team comes from the battle's player table (the same table GEM
UserControl reads: number, name, team, bot byte). The log says at the first kill of each battle who is counted
(`battle: counted: #2 guga666555 (you), #4 penguin (ally, human) | not counted: #1 AI Bot (enemy, bot), #3 Defender AI (ally,
bot)`) and names the killer on each `kill by ...` line. `CountCoop=0` gives the 0.2.3 behaviour. Nothing else changed:
same `.pot`, same layout.

**0.2.3 (Dec 21, 22:42): a line per faction in the "?" tooltip.** Its second line, right under the title, is the text
`gem_kr_quote_<army>` of the `.pot` (`ig`, `sm`, `tg`, `csm`, `tyr`, `ork`, `sob`: the same ids as the names). The file ships
a placeholder for each: write your own there. No text for an army, or an empty one, means no line. The dll has no built-in
quotes. In the tooltip template (`gem_kr_info`) the line is `%3%`. The template no longer contains written quotation marks
(`[+]` / `[-]` instead of `\"+\"`): do not put `"` inside a `.pot` text. **The `.pot` has to be copied again.**

**0.2.2 (Dec 21, 21:16): a "-" for each row.** `kr_sub_ammo` / `kr_sub_mp` / `kr_sub_rp` (red `small3`, like RESET) take
one step off that row's order; greyed out while nothing of the row is ordered. Layout and dll go together.
- **Layout of 21:45 (no dll change): "-" sits beside "+", not under it.** The first version stacked them and made each row
  42 px high; the store window grew by 30 px and covered the frames below it (Gustavo, 21:42: "your expansion ended up
  eating the bellow frames"). **The page does not make room: the top row has to keep its height.** Rows are 32 px again,
  the window is as high as before, the two buttons are 28 x 26 each in a 58 px cell. The row texts keep `y.` (centred).
- Seen in game at 21:40 (payload `be8b2452`): 0.2.2 starts, `unit classes: def props readable`, the income line and the
  prices read from the ini. No battle with it yet.

**0.2.1 (Dec 21, 21:07): RESET, and "+" as text.**
- A **RESET** button under CONFIRM (`kr_reset`, the red `button/window/small3` skin the page uses for "unstage"): it
  clears the order and buys nothing. Greyed out while nothing is ordered. Its text is `gem_kr_reset` in the `.pot`.
  Shift + CONFIRM still clears as well.
- The three **"+"** are text buttons now (`FrameButton`, the green `button/window/small` skin, the skin's own font) instead
  of the `window_add` picture tiles. They grey out through the button's normal disabled state, so `window_add_03.tga` is
  no longer needed (it stays in `mod_side`, unused).
- Both are in the page layout: the new `DynamicCampaignOverview.xml` is already in Indomitus_002. Layout and dll go
  together: with the old dll the RESET button would do nothing.

**0.2.0 (Dec 21, night): a kill is worth what died, and the new prices** (Gustavo's table of 20:52).

| income | points | how the dll knows |
|---|---|---|
| infantry | 1 | the unit's class |
| fauna size 0-1 / 2 / 3 / 4 / 5 / 6 / 7 | 1 / 3 / 5 / 10 / 25 / 50 / 100 | def prop `fauna_main`, size from `fauna_size<N>` |
| cars, guns, aircraft | 5 | any other vehicle-class unit |
| light / medium / heavy / super heavy tanks | 20 / 40 / 80 / 125 | def props `tank_l_mm` / `tank_m_mm` / `tank_h_mm` / `tank_sh_mm` |

| store | per "+" |
|---|---|
| ammo, 1 point each | +25 for 25 |
| manpower, 2 points each | +25 for 50 |
| research, 300 points each | +1 for 300 |

- The tank weights come from the mod's **minimap props**, which every tank def already carries (checked on Chimera,
  Hellhound, Leman Russ, Malcador, Macharius, Baneblade). Nothing has to be added to the defs.
- **Not in the table, so 5 points until you say otherwise:** tank destroyers (`td_mm`: Sentinel, Destroyer), self-propelled
  guns (`spg_mm`: Basilisk), walkers and heavy transports (`vehicle_mm`: Gorgon, stalk tank). One ini line changes that,
  e.g. `Class5=20: td_mm spg_mm`.
- All of it is the ini: `HumanPoints`, `VehiclePoints`, `FaunaSizePoints`, `Class1`..`Class12` (`points: prop prop ...`,
  first line that fits wins). A prop of your own on one def plus a line for it values that unit alone.
- The log shows every counted kill with its props and the rule that valued it:
  `kill: vehicle class, +80 (prop tank_h_mm) | props: ... | this battle: 143 points from 33 infantry + 4 vehicle-class kills`.
- The "?" tooltip lists the new numbers. The bank file and the page are unchanged; points already banked stay.
- Copy **both** `dist\gem_killreward.dll` and `dist\gem_killreward.ini` into `launcher\payload`: the old ini still has the old
  prices and `VehiclePoints=3`.
- Checked: the offline checks (the whole table, with the props of the real defs; the props read from a unit's memory
  layout), the finder on the three exes (it gives the same offsets GEM Fauna logs in game: unit +0x548, props at def
  +0x330). **Not yet run in game.**

**0.1.4 confirmed in game (Dec 21 20:47-21:01, "conquest 127", ork vs ig):** `battle points booked: 33`, then `battle paid
out: ... 33 points (lost, PayOnLoss=1) | bank 33`. The name fix works; the store sits after GEM UnitHistory 0.48 on the page.

**0.1.4 (Dec 21, evening): the points of a battle were never added to the bank. Fixed.** The first real battle (log of
Dec 21 01:30-01:39, "Conquest 126", ork vs ig) counted 15 points and paid none. The campaign page knows the campaign as
you typed it (`Conquest 126`); the engine writes its save in lower case (`conquest 126.sav`). 0.1.3 compared the two names
exactly, so the save written after the battle was taken for another campaign (`save written: "conquest 126" - not the
campaign the page showed last ("Conquest 126")`) and nothing was booked. Campaign names are now compared without case
(folded to lower case wherever they are read), and the bank file is named after the lower-case name. The 15 points of that
battle are gone: they were only in the game's memory. Checks added with the real names of that log. What the battle of
Dec 21 already showed: the statistics do run in Conquest, your kills are told from your losses, and the save is written
before the battle and again after it.

**0.1.3:** the window follows the second mockup. A header bar (`frame/window2`, the one the Specifications panels use) shows
the faction's name; the points, their skull icon and the "?" sit at its right end. Each trade is a row in columns: icon,
name, amount, cost in gold, and a "+" tile (`button/window_add`, a picture button). Thin lines separate the rows, and a
vertical line separates them from a normal-sized CONFIRM. An ordered row reads e.g. `Ammo x2 | +50 | 20 pts`.
A picture button can only be greyed out if its picture set has a frame `_03`, and `window_add` has none (without one the
engine shows the green hover picture for "disabled"). `mod_side` ships a dimmed `window_add_03.tga`; without it the "+"
stays lit and a click the points don't cover does nothing.

Layout fix (Dec 21 01:35, no dll change): the rows no longer run into the frame. The content box of a header frame is
the whole frame under the header, borders included, so the content now has insets of 28 px at the sides and 26 px at the
bottom; the window is 12 px taller. The points number is centred beside its icon (`y.` in its TextStyle), and the "?" has
the insets every frame button needs (without them its skin was drawn as a 4 px strip).

**0.1.2:** the "+" buttons do the spending, and the rows are labels that show the price: `Ammo +25 for 10 pts` while
nothing is ordered, then the order, e.g. `Ammo +75 for 30 pts (x3)`. **Shift + CONFIRM** clears the order. The logo
box is out of the layout (the dll still fills a `kr_logo` picture if a layout has one). A small **"?"** in the top-right
corner explains the store in its tooltip, with the ini's numbers: what kills give, when they are paid, what each trade costs. The ork points are called "WAAAGH!",
without "Meter". The row text keys are new (`gem_kr_row_price` / `gem_kr_row_order`), so a 0.1.x .pot that is already
installed can't override them; its `gem_kr_name_ork` still says "WAAAGH! Meter" until the new .pot replaces it.

**0.1.1:** 0.1.0 didn't install in game ("the session's won / played counters ... are not recognised"). GEM CampaignLink loads
first and repoints the battle-end call, so 0.1.0 followed it into CampaignLink's code. The finders now read the exe file from
disk, mapped the way Windows loads it, so code other dlls have patched can't hide what they look for. The page layout was fixed
too: a DockPanel drew the points line and the three rows on top of each other, so that column is a vertical FlowPanel now.

## How it works

**In a battle.** Whose kill it is comes from the engine's own battle statistics, the numbers on the multiplayer stats
tabs: your player's kills of **enemy** units count, and (0.3.0, `CountCoop=1`) those of the other human players on your
team - never a bot's, never an ally's loss. What the kill is worth comes from the dead unit (0.2.0): its def
props are looked up in the ini's `Class` lines, then infantry = `HumanPoints`, a fauna = `FaunaSizePoints` by its size, any
other vehicle-class unit = `VehiclePoints`. The table is at the top of this file.

- Infantry counts when it dies. Wounded soldiers don't count.
- Vehicles, guns, walkers and fauna count when they are destroyed. A tank whose crew bailed out is not destroyed yet:
  each crewman gives +1 when he dies, and the tank gives its own value when it is destroyed.
- GEM Fauna books size 1-3 fauna as infantry in the engine's statistics. That no longer matters for the points: a size 3
  fauna gives its 5 either way.
- Your own units, allied units and allied AI kills don't count. No unit counts twice.

**When the campaign is saved.** The engine saves the campaign at the start and at the end of every battle, and when you
press Save. When that save is written, the battle's points are booked, and the bank is written next to it in
`<launcher data>\killreward\<profile>_<campaign>_<hash>.txt`. The bank belongs to that save: loading an older save
also brings back the bank saved with it.

**On the campaign page.** When the page opens after a battle, the booked points are paid in. This happens if you won, or
if you lost with `PayOnLoss=1`. The store window on the page has:

- the header: the faction's name for its points, and at the right end the points left with their icon. While something
  is ordered the number reads `90 (-35)`, meaning 90 left after an order that costs 35.
- "?" (in the header): hover it for what the store is and does, the points per kill and the prices (from the ini).
- three rows, Ammo / Manpower / Research: icon, name, amount, cost and a "+". A "+" adds one step to the order (by default
  +25 ammo for 10 points, +25 manpower for 25, +1 research for 100). A row shows one step while nothing of it is ordered,
  then the whole order (`Ammo x2`, `+50`, `20 pts`).
- CONFIRM: pays for the whole order. The resources go onto the campaign, into the same numbers the engine's own Buy
  takes from. The page then refreshes like it does after an engine buy, and the army's confirm voice plays.
  Shift + CONFIRM clears the order instead.
- "+" is greyed out when the points left don't cover another step (this needs `window_add_03.tga`, see Install). CONFIRM
  is greyed out when nothing is ordered.

The bank changes like any other change on the page (buying units, for example): it is kept when the campaign is saved.
If you leave without saving, the resources go back, and so do the points.

## Install

1. **The dll.** Run `build.bat`, or use `dist\gem_killreward.dll` (built here with the same zig). Put `gem_killreward.dll` and
   `gem_killreward.ini` in `launcher\payload` and rebuild the launcher. `build_all_dlls.bat` has no row for this folder yet.
   The dll loads only in the game exe. In the editor and the server it returns without doing anything.
2. **The page.** `mod_side\resource\interface\layout\views\DynamicCampaignOverview.xml` is your current file from
   **Indomitus_001**, with one change: the top banner now shares its row with the store window. The store has the same
   width as the Reinforcements column below (0.33, at least 420), and the banner gets the rest (0.67). The progress bar
   stretches over what is left, so it is shorter. Everything else in the file is unchanged, including the UnitHistory
   pages.
   - Put it in Indomitus_002 to override 001, or ask Alex to take the change into 001. A copy in 002 hides his later
     edits of 001's file.
   - The change is the block marked `GEM KillReward` near the top. Copy that block alone if you merge by hand.
3. **The texts.** Put `mod_side\localizations\default\interface\text\dlg_gem_killreward.pot` into
   `mods\Indomitus_002\localizations\default\interface\text\`. Without it the English defaults are used.
4. **The dimmed "+".** Put `mod_side\resource\interface\skin\game\button\window_add_03.tga` into
   `mods\Indomitus_002\resource\interface\skin\game\button\`. It is the "disabled" frame of the mod's `window_add` tile
   (frames `_00`..`_02` are in Indomitus_001). Without it a "+" you can't afford is not greyed out.
5. **Sounds (optional).** On CONFIRM it plays `sound\gui\kr\confirm_<army>_1..3.wav`. If those are missing it plays GEM
   CampaignLink's `sound\gui\cl\confirm_<army>_1..3.wav`, which you already have for ig / sm / tg / csm / tyr / ork / eld.
   A `sound\gui\kr\` folder needs a `folder.set` with `("gui")`, like `cl`.

## After a merge or a mod update: putting the store back

Written Dec 21 before a merge. A copy of everything below is also in the kit zip `KillReward_readd_kit_2026-12-21.zip`.

- **This folder.** When GitHub Desktop pulls while there is uncommitted work, it moves that work into its stash first, new
  files included (that is what happened to Fauna and Melee on Dec 20). If this folder is gone after the pull, it is in the
  stash, and in the kit zip. Committing it before the pull avoids that.
- **The payload.** `dist\gem_killreward.dll` and `dist\gem_killreward.ini` go into `launcher\payload` again, then rebuild
  the launcher. A merge that brings Alex's payload does not have them.
- **The page.** When Alex's `DynamicCampaignOverview.xml` (Indomitus_001) changes, the old copy in Indomitus_002 must not be
  kept: it would hide his changes. Make a new one from his file:

      python tools\kr_layout.py apply "<Indomitus_001>\resource\interface\layout\views\DynamicCampaignOverview.xml" ^
             mod_side\resource\interface\layout\views\DynamicCampaignOverview.xml ^
             "<Indomitus_002>\resource\interface\layout\views\DynamicCampaignOverview.xml"

  It takes his file, moves his banner into the store's row and changes nothing else, byte for byte. It writes nothing and
  says why when his banner is not where it was, or when the file already has a store. `python tools\kr_layout.py check
  <file>` says whether a file has the store. Checked on Dec 21: applied to Alex's current file it gives exactly the file
  that is in Indomitus_002 now, and `strip` gives his file back.
- **The texts.** `mod_side\localizations\default\interface\text\dlg_gem_killreward.pot` now carries your faction names
  (Planetary Recognition, Crusade Requisition, Skulls For The Throne, Available Biomass, WAAAAAAGH! Fervour, Zeal
  Requisition) on top of the 0.1.3 texts. The copy installed in Indomitus_002 on Dec 21 is the older, shorter file with
  the same names: the columns and the "?" tooltip use the dll's built-in English until the full file is copied in.
- **The dimmed "+" tile** (`window_add_03.tga`) is not needed since 0.2.1: the "+" are text buttons.

## Settings (`src\gem_killreward.ini`, copied to `dist\` by build.bat)

| key | default | |
|---|---|---|
| `CountCoop` | 1 | 0.3.0: 1 = in co-op the kills of the other human players on your team count too (into the bank of the PC that saves the campaign); 0 = your own kills only |
| `HumanPoints` / `VehiclePoints` | 1 / 5 | infantry / any vehicle-class unit no other rule values |
| `FaunaProp` / `FaunaSizeProp` | `fauna_main` / `fauna_size` | what marks a fauna and its size (`fauna_size3`) |
| `FaunaSizePoints` | `1,1,3,5,10,25,50,100` | points by fauna size, size 0 (no size prop) first |
| `Class1`..`Class12` | `125: tank_sh_mm superheavy`, `80: tank_h_mm`, `40: tank_m_mm`, `20: tank_l_mm` | `points: prop prop ...`; the first line naming one of the dead unit's def props wins. Any `Class` line in the ini replaces all built-in ones |
| `MaxPerBattle` | 0 | most points one battle can give (0 = no limit), e.g. against swarm farming |
| `PayOnLoss` | 1 | 0 = only won battles pay |
| `AmmoStep` / `AmmoCost` | 25 / 25 | one "+" on the ammo row |
| `ManpowerStep` / `ManpowerCost` | 25 / 50 | |
| `ResearchStep` / `ResearchCost` | 1 / 300 | |
| `MaxStepsPerRow` | 99 | |
| `ConfirmVoices` | 3 | variants of the confirm voice (0 = effect only) |
| `LogKills` | 40 | the first N counted kills of each battle go to the log |

Texts (`dlg_gem_killreward.pot`): `gem_kr_name_<army>` (the header), `gem_kr_points_num` (`%2%`), the row columns
`gem_kr_col_name` (`%1%`), `gem_kr_col_name_order` (`%1% x%4%`), `gem_kr_col_amount` (`+%2%`), `gem_kr_col_cost`
(`%3% pts`), `gem_kr_ammo`, `gem_kr_manpower`, `gem_kr_research`, `gem_kr_confirm`, and the "?" tooltip:
`gem_kr_info_short` (the layout's, before the dll fills it), `gem_kr_info`, `gem_kr_info_paid_all` / `_paid_won`,
`gem_kr_info_cap`, `gem_kr_row_price` (its trade lines). The Sisters' entry is `gem_kr_name_sob`; rename it to their army
id once they have a conquest army.

Widgets the dll looks for (all optional): `kr_title`, `kr_points`, `kr_info`, `kr_confirm`, and per trade (`ammo`, `mp`,
`rp`) `kr_row_*`, `kr_amt_*`, `kr_cost_*`, `kr_add_*`. Buttons can be `FrameButton` or `PictureButton`. A layout without
`kr_title` / `kr_amt_*` gets the one-line texts of 0.1.2; `kr_logo` (a picture) still gets `kc_<army>`.

## What the first test should show (`gem_killreward.log`)

- `[GEM KillReward 0.3.2] exe 0x6AFC6D57 ...` (ending in `code read from the exe on disk`), then `campaign saves ON`, `battle points ON (statistics slot ... was
  wrapped by gem_fauna.dll)` and `store on the page ON`.
- Opening a campaign: `campaign "<name>" (<army> vs <enemy>, ...): bank ...`.
- At start, two new lines: `unit classes: def props readable (unit +0x548 -> def, props = Tags at def+0x330..+0x338)` and
  `income: infantry 1 | vehicle class 5 | fauna ... | class lines ...` with the table the ini gave.
- At start: `co-op: CountCoop=1 - the kills of every human player on your team count (players table: game object exe+0x15D6080,
  vector +0x160..+0x168, number +0x4, team +0x28, bot byte +0x1E1)`. `co-op: the players table is NOT readable (...)` means
  the finder failed on this exe: only your own kills count then.
- In a battle, first `battle: counted: #2 <you> (you), #4 <partner> (ally, human) | not counted: ...` (0.3.0; in single
  player only you are counted), then the first 40 counted kills: `kill by you: vehicle class, +80 (prop tank_h_mm) | props:
  muzzle_122mm_128mm tank_h_mm ... | this battle: 143 points from 33 infantry + 4 vehicle-class kills` (`kill by #4 penguin
  (co-op): ...` for a partner's). The first five deaths that were not credited to your team are listed too (`death not
  credited to ...`), and the first five kills by players who are not counted (`kill not counted: by player #3 Defender AI (a
  bot on your team) ...`). **Please look at what a tank, a gun, an aircraft and a big fauna
  give, and at artillery, airstrikes, mines, fire and abandoned vehicles.** A vehicle that shows `(vehicle)` with `+5`
  although it is a tank is missing its minimap prop: the props are in the line.
- Leaving the battle: `save written: "<name>" | bank ..., pending ...` and `battle points booked: ...`, then on the page
  `battle paid out: ...`. Names are shown in lower case. A line `save written: ... - not the campaign the page showed last`
  for the campaign you are playing would mean the two names still differ (0.1.3's fault): send the log.
- No `kill event` lines at all in a conquest battle would mean the statistics don't run there (then the kill credit,
  which GEM Fauna hooks, is the fallback for 0.2).
- No `save written` line when leaving a battle would mean the engine wrote the save another way.

## Engine (1.069; everything found by signature or RTTI at start, nothing patched unless all of it is found)

- **Statistics:** `Scene::Stats::eCasualtyProcessor` slot 4 `Process(record, event)` exe+0xA75450. There is one record
  per player, with its player at `+8`. Event kind 3 = destroy, the unit is at `[evt+0x10]`, and its class bits at
  `[unit+0x30]` pick the block: vehicle `+0x30`, man `+0x0C`. Inside a block: `+0` enemy kills, `+4` ally kills, `+8` own,
  `+0xC` losses. GEM Fauna swaps the same slot in its DllMain. This dll wraps whatever is there and reads the counters of
  the local player's record after the call, so the order doesn't matter.
- **Local player:** `GetLocalPlayer` exe+0xA65060.
- **Page:** `eGUI_DynamicCampaignView` (vtable exe+0x102F6E0):
  - Bind vt[69], Update vt[20], Notify vt[34] (event id at `+8`).
  - The session is at page+0x1D8; the page's own buy (exe+0x1125B0) reads the resources at page+0x3E0 = session+0x208
    (mp sp ap rp).
  - Session fields: name `+0x80` (the save's file name, see the save path builder exe+0x4441C0), army / enemy `+0xA0` /
    `+0x100`, won `+0x270`, played `+0x274`.
  - After its buy the page calls its vt[20] and `SendNotify(page, 0x12)` (exe+0xAC2970); after ours the dll does the same.
- **Buttons:**
  - `or byte [btn+0x180],1` and `AddNotifyMapping(btn, page, 7, code)` exe+0xAC2C50; the dll's codes are 0x4B52xxxx.
  - SetText vt[25] (text at `+0x78`) for eStaticText and eFrameButton.
  - eDialog flags `+0x48`: bit2 = enabled, then vt[6]. This is how the layout's `Active` property is applied (exe+0xAC0470).
- **Picture buttons:** `ePicturebutton` (vtable exe+0x102F3B0); its click (vt[70]) is the frame button's. Pictures are
  layers at `+0x178`, one per state: frame `_00` -> layer 0, `_01` -> 2 (hover), `_02` -> 1 (pressed), `_03` -> 4 (disabled),
  `_04` -> 3, each only if the set has that frame. The state setter (vt[72]) falls back to layer 2 when a state has none.
- **Tooltips:** the dialog's hint string at `+0xA8`, then vt[17], as GEM CampaignLink sets its map hints.
- **Pictures and sounds:** the same functions GEM CampaignLink uses.
- **Saves:** KERNEL32!CreateFileW in the exe's import table (exe+0x100D198). A write of `...\campaign\<name>.sav` books
  and writes the bank; a read marks a load.
- **Load order:** the page and statistics slots are swapped from a worker thread. It waits until GEM ConquestUI has loaded
  (ConquestUI checks the code behind the page's slots), then 5 s more, as GEM CampaignLink does (3 s). The import table
  hook goes in at once.

## Not done / to know

- Co-op conquest (0.3.0): the partners' kills count on the host, whose save carries the bank. A partner who also runs the
  launcher counts the same kills on his PC, but only a PC that writes the campaign's `.sav` books them - whether the guest's
  game writes one is not known; if it does, he gets a bank of his own with the same numbers. Not yet tested in game.
- Allied AI kills could be added (`CountAllies`) if you want them (today only humans count).
- A tooltip with the last battle's breakdown is only in the log for now.
