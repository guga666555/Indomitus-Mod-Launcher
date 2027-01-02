/* GEM CampaignLink 0.41 - conquest: the campaign (research, resources, map point) and the battle talk to each other
 * (Call to Arms: Gates of Hell, GEM 2, 1.069; game exe and call_to_arms_server.exe)
 *
 * Campaign -> battle. At battle start the dll writes mission vars (prefix cl_, ini Prefix):
 *   cl_has_<research entry> = 1 for every unlocked entry of the user's research (a var that still says 1 for an
 *                             entry that is locked now is set back to 0; locked entries get no var, they read 0)
 *   cl_ready = 1 (written last), cl_mp / cl_sp / cl_ap / cl_rp, cl_games, cl_wins, cl_user_attacks,
 *   cl_difficulty (0 easy 1 normal 2 hard 3 heroic, -1 a name the dll does not know), cl_duration (0 short ..
 *   4 unlimited), cl_risk (0 none 1 low 2 standard 3 high), cl_reward (0 none 1 airfield 2 ammodepot 3 bonus
 *   4 factory 5 research), cl_point_col / cl_point_row (point_<col>_<row>; hq_a = 0 / 0, hq_b = 99 / 0),
 *   cl_points_user / cl_points_total, cl_research (number of unlocked entries)
 * Battle -> campaign. At battle end (the engine's own "game finished" call) the dll reads mission vars that
 * triggers or the Lua have set, applies them to the campaign and sets them back to 0:
 *   cl_unlock_<entry> / cl_lock_<entry>                 always
 *   cl_win_unlock_<entry> / cl_win_lock_<entry>         only when the user won
 *   cl_lose_unlock_<entry> / cl_lose_lock_<entry>       only when he lost
 *   cl_add_mp / _sp / _ap / _rp (+ cl_win_add_*, cl_lose_add_*)   added to the resource (negative = taken, floor 0)
 * Lua: BotApi.Scene:GetVar("@cl:ver") = 10 with this dll (0 without), "@cl:has:<entry>" = 1 / 0 straight from the
 * research, "@cl:sync" = write the vars now (returns the number of unlocked entries).
 *
 * Engine, 1.069 (found by byte signature; nothing is patched unless every signature is found):
 *   battle start: the level function (game exe+0x431F30) loads the user's research from the session,
 *     call exe+0x431FFE -> loader exe+0xDC980 (research, session+0xA0, session+0x2B0)
 *   battle end: call exe+0x43345D -> session.finish(session, won) exe+0xF8720 (won / played counters, win gain,
 *     map reward, owner of the map point)
 *   Lua GetVar registration: lea rcx,[GetVar] at exe+0x53109C (the function pointer the Lua binding stores)
 *   session: +0x208 mp sp ap rp (floats), +0x160 difficulty name object, +0x218 duration, +0x21C resources preset,
 *     +0x228 selected map point (std::string),
 *     +0x248 the user attacks, +0x270 won games, +0x274 played games, +0x2B0 vector<std::string> unlocked
 *     research, +0x2C8 vector of map points (0x210 each: +8 name, +0xE8 owner team name object (string at +0x40),
 *     +0x148 adjacent point names, +0x160 risk, +0x164 reward)
 *   session.addUnlocked(session, std::string*) exe+0xF8830
 *   research singleton getter exe+0xE4020: +0x10 std::map head; node +0x20 name, +0x41 unlocked byte
 *   mission vars: int GetVar(this, std::string *name) exe+0x543520, void SetVar(this, name, int) exe+0x5435A0
 * All three hooks are 4-byte displacement patches to a near thunk (two calls, one lea); no function body is
 * changed, so the finders of other dlls (GEM DefDoctrine) still match.
 *
 * 0.2, free campaign map (ini FreeMap; a fourth displacement patch, left out when its signatures are not found):
 *   the link function (game exe+0xF8300: neighbour pointers from the saved names, x / y / column from the region's
 *   point table) ends with  call availability (exe+0xFA560) ; jmp risk / reward (exe+0xFACA0).  The call at
 *   exe+0xF8462 is the only caller of the availability function, which is the only writer of the points' "can be
 *   fought over" byte (+0x1E8). Engine rule: the user attacks = an enemy point with a user neighbour whose column
 *   is at most lowest enemy column + 1 (the enemy headquarters: + 0); the user defends = his points with an enemy
 *   neighbour whose column is at least his highest column - 1 (his headquarters: - 0), of which ONE is kept
 *   (session RNG +0x280). Before that the function hands every point that has no chain of own points to its
 *   headquarters to the other side.
 *   The dll runs the engine's function, then: the user attacks -> every enemy point with a user neighbour can be
 *   attacked (ini AttackDepth = columns past the lowest enemy column, 0 = no limit; FreeHQ = the enemy
 *   headquarters too, else it keeps the engine's rule unless nothing else can be attacked); the user defends ->
 *   the attacked point is drawn from all his points with an enemy neighbour (ini AIFree, DefendDepth), with the
 *   session RNG, only when that set differs from the engine's.
 *   Links (ini section [Links], one key per duration): missing links are added to the points' saved neighbour
 *   names (point+0x148, engine operator new exe+0x373650 / delete exe+0xDA1E38), then the link function is run
 *   again; they are saved with the campaign.
 *   map point: +0x148 vector<std::string> neighbour names, +0x1E8 can be fought over, +0x1F4 column,
 *   +0x1F8 vector<point *> neighbours; session +0x218 duration (0 short .. 4 unlimited; 0.2 - 0.5 read +0x21C, which is
 *   the resources preset), +0x280 RNG state, +0x284 count
 *
 * 0.3, garrisons (ini section [Garrison]; a fifth displacement patch + two vtable slots of the map screen, each part
 * left out when its signatures are not found):
 *   every enemy map point has a garrison: a regiment (doctrine id of indomitus.lua), a primary force (1 infantry,
 *   2 armoured), a secondary force (0 none, 1 armoured, 2 anti-tank, 3 artillery, 4 anti-air) and a strength (1 light,
 *   2 standard, 3 heavy). It is worked out from the campaign (name, armies, the points and their maps) and the point's
 *   name alone, so it needs no storage and is the same on every machine; only what the user has scouted is kept, in
 *   <launcher data>\garrisons\<campaign>.txt.
 *   Strength: the link function ends with  jmp risk / reward (exe+0xFACA0), which rolls a risk for every point that
 *   can be fought over (the first three by order: low, standard, high). The jmp at exe+0xF8474 is repointed; after the
 *   engine's roll the dll writes the garrison's strength as the risk of every enemy point the user can attack
 *   (point+0x160: 0 low, 1 standard, 2 high). The bot Lua reads it as BotApi.Conquest.Risk, the map shows it as skulls.
 *   Battle: cl_gar = 1 with cl_gar_doctrine / _primary / _secondary / _strength / _scouted when the user attacks a
 *   point (0 on a defence). GEM DefDoctrine 0.5 asks the export cl_garrison_doctrine(session) for the placed men.
 *   Map screen (eCampaignMap, GUI2): vt[19] (shows the map: builds the point widgets, exe+0xDA5D0) and vt[34] (Notify,
 *   exe+0xDA720) are swapped, chained. The dll fills the StaticText "garrison" of every hover panel
 *   (DynamicCampaignMapPointLarge.xml; only points that can be fought over have one), the StaticText "garrison_info"
 *   and the MenuButton "btn_scout" of DynamicCampaignMap.xml (click = notification code 'GL' 1). A scout reveals the
 *   selected point's garrison; ini ScoutsPerTurn of them between two battles.
 *   map view: +0x1D0 the campaign view (its session is embedded at +0x1D8), +0x1E0 selected point widget, +0x248
 *   vector of point widgets; point widget: +0x1F8 the map point, +0x1F0 its hover panel; session: +0x80 campaign
 *   name, +0x100 enemy army name object
 *
 * 0.5, a bigger campaign map and garrison symbols on it (a sixth displacement patch; each part left out when its
 * signatures are not found):
 *   Map size: the map popup's constructor (eCampaignMap, game exe+0xD9B60) builds its layout path with
 *   Path() ; assign(path, "/interface/layout/views/DynamicCampaignMap.xml", 0x2E) ; normalise(path). The assign call
 *   (exe+0xD9BA3 -> exe+0xA6400) is repointed: the dll hands over DynamicCampaignMaM.xml (medium) or
 *   DynamicCampaignMaL.xml (large) instead, by the client size of the game window (ini MapLayout, MapLayoutMedium,
 *   MapLayoutLarge). The bigger files are only asked for when the game has the sector map's art
 *   (/interface/pages/main/dynamic_campaign/sector/nato/p_unknown_r), so an older mod keeps the game's own file.
 *   Symbols: the three layouts carry one set of empty PictureDialogs per map point, "gs<points on the map>_<point
 *   name>_p" (primary force), "_s" (secondary), "_a" (air support in reach), "_r" (artillery in reach). The dll sets
 *   their pictures with the engine's SetImage(picture + 0x148, 0, &path, 0) (exe+0xAC5800; path = std::string + a
 *   cached wide copy, 0x28 bytes) whenever it fills the map screen: sector/nato/p_<inf|arm>_<r|g>_<strength 1-3>,
 *   s_<arm|at|art|aa>_<r|g>, a_air, a_offmap, p_unknown_<r|g> for a point that can be attacked and is not scouted.
 *   r / g = the enemy's colour on the map (tg, csm red; ig, sm green). ini MapSymbols=0 = none.
 *   Path helpers: ctor exe+0x686CD0, assign exe+0xA6400, normalise exe+0x6874C0, destructor exe+0x686D30; "does the
 *   game have this picture" exe+0x63F3B0 (path, 0, 0).
 *
 * 0.6, the campaign map as a star cluster (no new patch; needs the free map's hook):
 *   Lanes (ini section [Lanes], one list per campaign length): when the campaign's points are exactly the points a
 *   list names, the dll makes the campaign's links exactly that list at every campaign load / new campaign: missing
 *   names are pushed into the points' saved neighbour names, names the list does not have are taken out, then the
 *   link function is run again. So the map's shape is the list, whatever the engine's generator linked (it links
 *   neighbouring columns only) and whatever an older save holds. A list is matched by its points, not by the
 *   session's duration number. The [Links] pairs of the campaign's length are kept on top of it.
 *   Cut off: the engine's availability function (exe+0xFA560) starts by handing every point that has no chain of
 *   own points to its own headquarters to the other side (flood from each headquarters through that side's points,
 *   callback exe+0xFBEF0; both sets are built before anything changes hands; a headquarters never changes hands
 *   there). Nothing is paid for it: session.finish (exe+0xF8720) pays the round gain (by the played-games count)
 *   and the reward of the fought point only. The dll changes none of that; it notes which points changed hands in
 *   the call (log line, and the map's bottom line "cut off" until the next battle).
 *   finish also leaves the fought point's owner alone when the duration is 4 (unlimited).
 *
 * 0.7, worlds: types shuffled at a new campaign, planet pictures by type, names, warp storms (two more displacement
 * patches, eight in all; each part left out when its signatures are not found):
 *   Shuffle: the campaign generator (exe+0xF8BC0; a new campaign only, never a load) builds every point from the
 *   region table (landscape = a name object at point+0x28, written with ctor exe+0x564F30(tmp, std::string) ; assign
 *   exe+0x565020(point+0x28, tmp) ; dtor exe+0x565010(tmp)), pushes the points into the session and then calls the
 *   map dealer (exe+0xF99A0 from exe+0xF9877), which gives every point a map whose landscape is the point's. That
 *   call is repointed: before the dealer runs the dll gives every SYSTEM of the map (ini [Worlds], one list of
 *   systems per campaign length, found by the campaign's points) one world type at random with the engine's own three
 *   functions: no type on more worlds than it has maps (Types=type:maps), every type on the map. The save keeps the
 *   result (the point's landscape), so nothing is stored.
 *   Planet pictures: the point widget's set-up (exe+0xEBBF0) builds "/interface/pages/main/dynamic_campaign/
 *   map_point_<reward>_<army>" and assigns it to a path (call exe+0xEBD78 -> exe+0xA6400) before the button loads it.
 *   The call goes to a 17-byte stub (mov r9,rdi ; jmp) that hands the widget on; for a world whose type has pictures
 *   in the mod (sector/world/<type>/map_point_none_ig is there) the dll assigns
 *   ".../sector/world/<type>/map_point_<reward>_<army>" instead. Headquarters pictures ("hq_<army>") are not touched.
 *   Names: every world gets a name from the pool of its type (ini Names_<type>), drawn by the campaign key and the
 *   point's name, kept in the store file (world=<point>=<name>) so it never changes. Map: StaticText slots
 *   "gs<points>_<point>_n" of the layouts (or "_m", one line lower, for a world that shows the game's own picture
 *   with its baked reward label), "world_name" of the hover panel, the bottom line. Other dlls:
 *   cl_world_name(session, point, out, cap), cl_battle_world(session, game, out, cap, &won) (the store also keeps
 *   fought=<games>=<won>=<point> per battle). Mission var cl_world = 1 agri, 2 forge, 3 hive (the order of Types).
 *   Warp storms (ini [Storms]): at most one; whether one blows at a played-games count and how long is worked out
 *   from the campaign key (the same after every load); its world is drawn at its first turn among the worlds on the
 *   front and kept in the store (storm=<first turn>=<point>). A stormed world cannot be attacked and nothing can
 *   attack out of it (attack and defence), applied after the free map; the engine's links are untouched, so a storm
 *   cuts nobody off. A storm that would leave the turn with nothing to fight over is not applied that turn. Map:
 *   the hidden PictureDialogs "gs<points>_<point>_w" / "_x" of the stormed world are shown, the bottom line says so.
 *
 * 0.12, nothing is rolled again at a load, and a sky per campaign (no new patch):
 *   The engine's risk / reward function (exe+0xFACA0) gives every point that can be fought over  reward = rng % 5  at
 *   EVERY run of the link function, so at every campaign load: saving and loading changed what a world pays. The dll
 *   now writes, after the engine's roll, the reward the campaign's key and the point's name give (ini FixedRewards,
 *   RewardWeights): fixed when the campaign is made, the same on every machine, nothing stored. Points that cannot be
 *   fought over keep the engine's "none". The point the enemy attacks (one of the user's, drawn with the session RNG
 *   at every load) is drawn from the key and the played-games count instead (ini FixedDefence); the storm's redraw too.
 *   Sky (ini MapSky): the map layouts' backdrop "banner" and cloud pictures "sky_neb_<slot>_<s|m|l>" get one of the
 *   mod's other pictures (sector/sky/bg_<n>, sector/sky/neb_<slot>_<n>_<size>; 0 = the layout's own), each drawn by
 *   the campaign's key, with SetImage when the map is shown.
 *
 * 0.13, alerts on the map (no new patch; ini [Garrison] MapAlerts):
 *   On a defence turn the StaticTexts "cl_headline" / "cl_headline2" get the headline ("++ ENEMY OFFENSIVE DETECTED ++",
 *   "<WORLD> UNDER ASSAULT  //  ALL FORCES TO DEFENSIVE STATIONS"), the attacked world's "gs<points>_<point>_e" a warning
 *   and its hidden ring picture "_f" is shown, and the hidden pictures "gl<points>_<a>__<b>" of the lanes between the
 *   attacked world and the enemy's worlds beside it (not a stormed one) are shown: the layout gives them a pulsing fx.
 *   The stormed world's "_v" gets the storm warning on every turn. Empty / hidden otherwise and without the dll.
 *
 * 0.14, the attacking force (no new patch; ini [Garrison] AttackForce):
 *   When the user defends, the enemy's attack has a force like a garrison's: regiment, primary, secondary, drawn with
 *   the garrison weights from the campaign's key and the played-games count (another one every turn, the same at every
 *   load); its strength = the attacked point's risk as the engine set it (the skulls). Battle start vars on a defence:
 *   cl_atk (1 = the others are valid), cl_atk_doctrine, cl_atk_primary, cl_atk_secondary, cl_atk_strength; the bot Lua
 *   takes its regiment and forces from them. Map: the attacked world shows the force's symbols and hints, its popup
 *   and the bottom line name it, with the support assets in reach.
 *
 * 0.15, forces the roster can buy (no new patch; ini [Garrison] UnlockGate, TanksFromGame, ArtilleryFromGame,
 * AntiAirFromGame, each with _<doctrine id> rows):
 *   The bot's research stage comes from the played games (ResearchStages of set\dynamic_campaign\duration_*.set) and
 *   its roster rows have a min_stage, so early in a campaign an "armoured" force had no tank to buy. A garrison or an
 *   attacking force is still drawn as before, then gated by the played games: an armoured primary counts as infantry
 *   and an armour / artillery / anti-air secondary as none until the regiment can buy such a unit (-1 = never). The
 *   map and the battle vars carry the gated force; a garrison becomes what it was drawn as once the games are played.
 *   The sky: up to 32 pictures per slot (12 before).
 *
 * 0.16, mechanised forces (no new patch; ini [Garrison] Primary / Primary_<id> take a third weight, MechanisedFromGame):
 *   A third primary force, 3 = mechanised (bot Lua "mechanized_force": squads in transports, light vehicles, towed
 *   guns). Infantry / armoured are drawn exactly as before, then one force in (third weight / sum of the three) is
 *   mechanised by a draw of its own, so a campaign in progress keeps its other garrisons. Gated like tanks: before
 *   MechanisedFromGame played games it counts as infantry. Symbol sector\nato\p_mech_<r|g>_<1-3>.png, names
 *   "Mechanized Company / Battalion / Regiment" (loc keys unit_3_<n>, prim_3).
 *
 * 0.17, air assault (no new patch; ini [Garrison] Primary takes a fourth weight, Secondary a sixth and a seventh,
 *   AirAssaultFromGame):
 *   Primary 4 = air assault (bot Lua "air_assault_force": squads landed by Valkyrie), secondary 5 = air assault
 *   support ("air_assault_support_force"), 6 = light vehicles ("light_vehicle_support_force"). The forces of before
 *   0.17 are drawn exactly as before; the new ones by draws of their own. Elysians: always air assault, with rare
 *   artillery or light vehicles, never mechanised (Alex). Before AirAssaultFromGame played games an air assault
 *   primary counts as infantry and the air assault support as none; light vehicles follow MechanisedFromGame.
 *   Symbols sector\nato\p_airaslt_<r|g>_<1-3>.png, s_airaslt_<r|g>.png, s_lveh_<r|g>.png; names "Air Assault
 *   Company / Battalion / Regiment", "with Air Assault Support", "with Light Vehicle Support" (loc keys unit_4_<n>,
 *   prim_4, sec_5, sec_6, with_5, with_6).
 *
 * 0.18, asset bases (no new patch; ini [Garrison] AssetCapture, AssetBases, AssetBasesDefence):
 *   The map marks the world an enemy support asset sits on (sector\nato\a_air_base.png / a_offmap_base.png in the
 *   world's "_a" / "_r" slots; a scouted world in reach of one keeps a_air / a_offmap). A turn the user attacks:
 *   on scouted worlds only (AssetBases=2, Alex Dec 11 2026). A turn the user defends: the bases of the assets in
 *   reach of the attacked world, scouted or not (AssetBasesDefence=1, Alex Dec 11 2026: "they should show on player
 *   defense if they are active too"). An asset is
 *   destroyed for the rest of the campaign when the world it sits on becomes the user's: a won attack on it, or the
 *   engine's hand-over of a cut off world after the battle. Worked out at the battle's end from where the assets sat
 *   as it began; kept in the store (dead=<games>=<kind>=<asset>, kind 0 air, 1 artillery) and counted only at a later
 *   played-games count, so an older save has the asset back and playing on from it forgets the record. Battle vars
 *   cl_sup_air_base / cl_sup_arty_base = the assets based on the fought world. Loc keys tip_air_base, tip_arty_base,
 *   sup_air_base, sup_arty_base, kill_air, kill_arty.
 *
 * 0.22, dotted links of the map symbols (no new patch, no ini key; Alex, Dec 11 2026: "a thin dotted line connecting
 *   the fires/air support to the planet they are based on", "connected to the main regiment via a dotted line"):
 *   the layout's hidden pictures gs<points>_<point>_ja / _jr (the regiment's frame to the air / artillery symbol) and
 *   _ka / _kr (that symbol to its world) are shown with the symbols: j when the regiment's symbol and the support's
 *   both show, k when the support's shows without a regiment symbol (an asset's base on a world not scouted).
 *
 * 0.23, scout counter (no new patch, no ini key; Alex, Dec 11 2026: "need a scout counter so i know how many i have
 *   left"): the layout's StaticText "cl_scouts" (left of the Scout button) gets "Scouts left: N" (text key
 *   gem_cl_scouts_left; N = this turn's scouts not yet used + the banked ones) on a turn the user attacks with
 *   scouting on, and is emptied otherwise. The old info line "garrison_info" (hidden by the mod's layouts) is unchanged.
 *   Also in 0.23: a btn_confirm sender check on notify 8 (the page closes, from Start or Back) was tried and did not
 *   fire on Start in game (Dec 12 2026); reverted: the Confirm sound plays on every close, as in 0.21.
 *
 * 0.34-g1 = Alex's 0.34 + map sound voices for any army (no new patch, no ini key; Gustavo, Dec 20 2026: "any audios with prefix
 *   confirm_ + faction name in sound\gui\cl play the audio automatically without needing me to recompile"): the voice
 *   line's <who> is now the army id of the save (army ig / tyr / ork ...: the name of set\multiplayer\armies\<id>.set),
 *   lower case, instead of the fixed list ig / sm / tg / csm. So sound\gui\cl\confirm_<army>_<n>.wav plays for every
 *   army that has the files; the variant count per event is still the ini's (Confirm=3,1: _1 to _3, every army).
 *   The briefing's army line and the warp traffic pictures keep the fixed list (map_armies). (First written Dec 20 22:45
 *   on top of 0.32 and run in game - tyr / ork lines played - then replaced by Alex's 0.33 merge; put back on top of it.
 *   Dec 21: Alex's own 0.34 (PR #15: inspect friendly worlds, relic seeding) does not have it; git merged it back in from
 *   the stash. Named 0.34-g1 so the log tells this build from Alex's 0.34.)
 *
 * 0.35, state kept over saves and restarts (no new patch, no ini key; Alex, Dec 22 2026, a player got a second STC tank: "run a QC
 *   check on the DLL to catch edge cases like this and update it"). On top of 0.34-g1.
 *   - A free relic squad was given a second time at every load of a save that held it already (same played-games count): whether the
 *     army has it was asked before the army was loaded. Asked with the army loaded now (rl_tick, rl_grant).
 *   - Whether a save is older than the grant is told by a note taken just before the grant (squads, squads of that unit, resources:
 *     three more fields at the end of the store's relic= line), not by "has the army such a unit" (rl_judge). A squad sold after a
 *     reload is not given again; one whose sale or grant was not saved is; an older squad of the same unit no longer hides it.
 *   - Two campaigns of the same name and armies wiped each other's store file: the second one gets <name>_<fid>_<key>.txt.
 *   - Invasion warnings and storms: the last 8 are kept by their turn, so opening an older save does not lose the newest one's. Later
 *     ones are dropped when a battle is fought from an older save; a plan whose worlds changed hands is drawn again.
 *   - An airfield win undone by an older save and then lost takes its banked scout back.
 *   - A store file that is locked for a moment is no longer taken for an empty one and written over.
 *   - Co-op: the host server's copy reads the game's store (read only) instead of an empty folder of its own. By a static read the
 *     host's own game counts the end of a co-op battle (session.finish asks for the session master's client); no log of one yet.
 *   - The map's STC line cut long ru / ua unit names.
 *   An older dll reads this store, but not the <name>_<fid>_<key>.txt of a second campaign of the same name: do not go back with one.
 *
 * 0.36, supply cache grows with the campaign (no new patch; Alex, Dec 24 2026: "scale supply cache up to 1000mp for lategame"):
 *   [Conditions] CacheMP = what it pays in the first battle, CacheMPLate = from CacheLateGame played games on, a straight line
 *   between, in steps of 50. Counted by the games played before the battle, so the map's line names what a win pays.
 *
 * 0.37, ammo cache (no new patch; Alex, Dec 24 2026: "add ammo caches too but I don't want every planet having something"):
 *   condition 4 = pays AP once, like the supply cache. AmmoChance = % of the worlds, a band of the same draw above Chance, so
 *   the conditions of a running campaign stay and only blank worlds get one. AmmoAP .. AmmoAPLate at CacheLateGame games.
 *   Loc key cond_ammo, picture badge/cond_ammo (cond_cache when the mod has none).
 *
 * 0.38 (no new patch; Alex, Dec 24 2026: ammo cache "1500,2000,3000"): AmmoAPMid = the pay at half of CacheLateGame.
 *
 * 0.39, the result screen names what the battle won (Alex, Dec 25 2026): hk_finish notes a paid cache or a claimed relic; the Update
 *   slot of eGUI_GameResult writes it into StaticText cl_battle_prize of GameResult.xml. Without the class or the text: no line.
 *
 * 0.40: column one never holds an STC. A cutoff claims each transferred STC at the pre-battle tier.
 *   No world income, cache, scout, battle result or extra turn for the handover.
 *
 * 0.41 (no new patch; Dec 28 2026): an attacked world is known once its battle has ENDED (hk_finish), no longer when it
 *   starts: starting and restarting or leaving a mission scouted the world for free.
 *
 * 0.41-g1 (no new patch; Gustavo, Dec 30 2026: "bring this to frontend code in the dynamic campaign folder ... the pool list for each
 *   faction's STCs (if none are found, no STCs for that faction), 2 arguments: the unit name and the chance of it showing"):
 *   STC pools as mod files. set\dynamic_campaign\stc_pool_<tag>.set of every mod folder (<game>\mods\<mod>\resource\[40k_]set\..., and the
 *   Workshop folder), <tag> = an army id or a regiment tag, lines {"<unit set entry>" <chance>} (optional: from <played games>).
 *   Such a file REPLACES the ini's Pool_<tag>; chance = the entry's weight among the pool's open entries (any tag, the Guard
 *   regiments' newest-first table is for ini pools only). A file without a valid line = no STC for that tag. Read once, at load,
 *   from the disk (the engine does not load these files): Workshop mods first, then <game>\mods by folder name, the last one wins.
 *   [Relics] ModPools=0 = ini pools only. MAX_RENT 16 -> 32. On top of Alex's 0.41.
 *   ONE file for all factions (Gustavo, same evening: "it should be per faction", then "make all be in one big stc_pool file"):
 *   set\dynamic_campaign\stc_pool.set = {stc_pool {faction "<army>" {"unit" chance} ... {doctrine "<tag>" {"unit" chance} ...}} ...}.
 *   A faction group replaces Pool_<army>, a doctrine group inside it Pool_<tag>. When several mods hold the file, the last mod that
 *   names a faction wins it. The stc_pool_<tag>.set files of the first two versions of this evening are NOT read any more.
 *
 * 0.42 (no new patch; Alex, Dec 30 2026: "that should be a frontend file i can tweak"): the played games from which a regiment has
 *   tanks / artillery / anti-air / mechanised / air assault forces also come from a mod file, set\dynamic_campaign\map_forces.set:
 *   {map_forces {regiment "cad" {tanks 11} {artillery 6} {anti_air 7} {mechanised 4} {air_assault never}} ...}. A number there
 *   replaces the ini's <Key>FromGame_<id> of that regiment, what the file does not name keeps the ini's. [Garrison] ModForces=0 =
 *   the ini only. The files of a mod that is switched on (options.set {mods ...}) are now read after those of the others, so they
 *   win: "invictus" sorted behind "invictus_dev" and its files won although only the second was on (also for stc_pool.set).
 *
 * 0.42-g1 (no new patch; Guga, Jan 1 2027): options.set is looked for in BOTH places the game keeps its profiles in,
 *   Documents\my games\gates of hell and %LocalAppData%\digitalmindsoft\gates of hell; the newest one counts, as in the launcher
 *   (main.cpp) and GEM SessionDump. 0.42 read only the second: on a PC of the first kind no mod counted as switched on.
 *
 * Build: build.bat    Offline test: build.bat test <binaries\x64>
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

#define CL_VERSION "0.42-g1"
#define CL_VERNUM  420
#define CL_SECT    "CampaignLink"
#define CL_LINKS   "Links"
#define CL_LANES   "Lanes"
#define CL_GAR     "Garrison"

#define S_NAME     0x80
#define S_ENEMY    0x100
#define P_MAP      0x168
#define MAX_DOC    8
#define MAX_GARMY  8
#define MAX_DOCID  32

#define S_DUR      0x218      /* 0 short .. 4 unlimited (the status file's "duration"; +0x21C is the resources preset) */
#define S_RNG      0x280
#define P_ADJN     0x148
#define P_AVAIL    0x1E8
#define P_COL      0x1F4
#define P_ADJ      0x1F8
#define MAX_PTS    256
#define MAX_LINKS  64
#define MAX_LANES  192
#define N_DUR      5

#define S_ARMY     0xA0
#define S_RES      0x208
#define S_DIFFN    0x160      /* difficulty: a name object like army / enemyArmy */
#define S_POINT    0x228
#define S_ATTACK   0x248
#define S_WON      0x270
#define S_GAMES    0x274
#define S_UNLOCK   0x2B0
#define S_POINTS   0x2C8
#define P_SIZE     0x210
#define P_NAME     0x08
#define P_OWNER    0xE8
#define P_RISK     0x160
#define P_REWARD   0x164
#define NAME_STR   0x40
#define R_HEAD     0x10
#define RN_KEY     0x20
#define RN_UNLOCK  0x41
#define RN_COST    0x50
#define RN_REQ     0x60

typedef struct { union { char buf[16]; char *ptr; } u; size_t size, cap; } MsString;
static const char *ms_cstr(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }
static int ms_ok(const MsString *s) { return s->size <= 200 && s->cap >= s->size && s->cap < 0x10000 && (s->cap <= 15 || s->u.ptr); }
static void ms_set(MsString *s, const char *text)
{
    size_t n = strlen(text);
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, text, n + 1); s->cap = 15; }
    else { s->u.ptr = (char *)text; s->cap = n; }
    s->size = n;
}

/* ---------------------------------------------------------------- config, log */
#define MAX_EXP 16
static int  cfg_enabled = 1, cfg_log = 1, cfg_early = 0, cfg_apply = 1;
static char cfg_prefix[16] = "cl_";
static char cfg_exp[MAX_EXP][48];
static int  cfg_nexp;
/* free map */
typedef struct { char a[40], b[40]; } Link;
static int  cfg_free = 1, cfg_aifree = 1, cfg_freehq = 0, cfg_adepth = 0, cfg_ddepth = 0, cfg_links = 1;
static Link cfg_link[N_DUR][MAX_LINKS];
static int  cfg_nlink[N_DUR];
/* 0.6: the whole map, one lane list per campaign length; a list is used when its points are the campaign's points */
static int  cfg_lanes = 1;
static Link cfg_lane[N_DUR][MAX_LANES];
static int  cfg_nlane[N_DUR];
static const char *const DUR_NAME[N_DUR] = { "short", "normal", "long", "verylong", "unlimited" };
/* garrisons */
typedef struct { char army[12]; int n, id[MAX_DOC], w[MAX_DOC]; } GarArmy;
static int  cfg_gar = 1, cfg_scouts = 1, cfg_hqstr = 3, cfg_mapui = 1;
static int  cfg_airscouts = 1;                                  /* scouts banked for a won battle on an airfield point */
/* support assets: how many (-1 = by the size of the map), reach in links, chance in % to move in a turn */
static int  cfg_nair = -1, cfg_narty = -1, cfg_suprange = 1, cfg_supmove = 50, cfg_suppts = 10;
/* 0.18: an asset dies when its world becomes the user's; the map marks an asset's world (1 always, 2 scouted worlds only) */
static int  cfg_supkill = 1, cfg_supbase = 2, cfg_supdef = 1;
static int  cfg_str[3] = { 30, 45, 25 };                        /* light, standard, heavy */
static int  cfg_prim[MAX_DOCID][4];                             /* [doctrine id]: infantry, armoured, mechanised (0.16), air assault (0.17); [0] = the default */
static int  cfg_sec[MAX_DOCID][7];                              /* none, armoured, anti-tank, artillery, anti-air, air assault, light vehicles (0.17) */
static GarArmy cfg_garmy[MAX_GARMY];
static int  cfg_ngarmy;
static char g_garDir[MAX_PATH];
static int g_garRo;                                     /* 0.35: the host server's copy: reads the game's store, never writes it */
/* 0.5: the map's layout by the game window (0 auto, 1 small, 2 medium, 3 large), garrison symbols */
static int  cfg_layout = 0, cfg_symbols = 1;
static int  cfg_popup = 1, cfg_hints = 1;                       /* 0.8: the popup beside its world, hints on the symbols */
/* 0.12: rewards and the enemy's attack fixed by the campaign's key (no re-roll at a load); a sky per campaign */
static int  cfg_fixrw = 1, cfg_fixdef = 1, cfg_sky = 1;
static int  cfg_alerts = 1;                                     /* 0.13: the defence headline, warnings over worlds, lane glows */
static int  cfg_atk = 1;                                        /* 0.14: the enemy's attack has a force the map shows */
/* 0.15: a force names only what the regiment's roster can buy by the played games */
#define FROM_UNSET (-0x7FFFFFFF)
static int  cfg_unlock = 1, cfg_modforces = 1;
static int  cfg_from[5][MAX_DOCID];                             /* [tanks, artillery, anti-air, mechanised, air assault][doctrine id, 0 = the default]: games; -1 = never */
static int  g_gs_games;                                         /* played games of the session gar_ensure saw last */
static int  cfg_rww[5] = { 1, 1, 1, 1, 1 };                     /* airfield, ammodepot, bonus, factory, research */
static int  cfg_lay_m[2] = { 1890, 1060 }, cfg_lay_l[2] = { 2500, 1390 };      /* least client size of the game window */

/* 0.7: worlds (types, names) and warp storms */
#define CL_WORLDS  "Worlds"
#define CL_STORMS  "Storms"
#define CL_COND    "Conditions"
#define P_LAND     0x28       /* a name object: the point's "landscape" = its world type (agri / forge / hive) */
#define MAX_WTYPE  6
#define MAX_WNAME  64
#define WN_LEN     24
#define MAX_WGRP   64
typedef struct { char type[16]; int supply, nname; char name[MAX_WNAME][WN_LEN]; } WType;
typedef struct { char pt[28]; int g; } WMem;
static void wn_lists_reset(void);                              /* 0.26: shown-name lists (below) */
static int   cfg_shuffle = 1, cfg_planets = 1, cfg_names = 1;
static WType cfg_wt[MAX_WTYPE];                                 /* Types=: a world type, how many conquest maps it has, its names */
static int   cfg_nwt;
static WMem  cfg_wm[N_DUR][MAX_PTS];                            /* the systems of a campaign length: point, system */
static int   cfg_nwm[N_DUR], cfg_ngrp[N_DUR];
static int   cfg_storm = 1, cfg_st_chance = 12, cfg_st_min = 2, cfg_st_max = 3, cfg_st_first = 2, cfg_st_gap = 2;
/* 0.19: battle conditions of a world (1 fortified, 2 supply cache): share in %, weights, the cache's manpower */
static int   cfg_cond = 1, cfg_cd_chance = 20, cfg_cdw[2] = { 1, 1 }, cfg_cachemp = 300, cfg_cachelate = 1000, cfg_cachegame = 20, cfg_ammoch = 10, cfg_ammoap = 1500, cfg_ammomid = 2000, cfg_ammolate = 3000;
static int   cfg_inv = 1;                                    /* 0.20: invasion warnings */
/* 0.24: relic worlds: a rare unit of the user's army; the first won battle there unlocks its research row and gives one free squad */
#define CL_RELIC   "Relics"
#define MAX_RPOOL  16
#define MAX_RENT   32
#define RL_NAME    64
static int   cfg_relic = 1, cfg_rl_chance = 7, cfg_rl_unlock = 1, cfg_rl_grant = 1, cfg_rl_modpools = 1;
/* 0.41-g1: mod = 1: read from a mod's stc_pool.set; w = the entry's chance x 100 (its weight among the open entries) */
static struct { char army[12]; int n; char e[MAX_RENT][RL_NAME]; int g[MAX_RENT]; int w[MAX_RENT]; int mod; } cfg_rpool[MAX_RPOOL];   /* g: played games from which the entry can be drawn (entry@N) */   /* army = Pool_<tag>: an army or a regiment tag */
static char g_rl_tag[12];                                      /* 0.24b: the pool in use */
static int  g_rl_tagok;
static int   cfg_nrpool;
typedef uint8_t (*BuyFn)(void *view, void *unit, int stage);
typedef void   *(*CostFn)(float *out, void *unit, void *squad);
typedef void   *(*LookupFn)(const void *tag);
typedef uint8_t *(*SquadsFn)(void);
static BuyFn    f_buy;
static CostFn   f_cost;
static LookupFn f_lookup;
static SquadsFn f_squads;
static uint32_t g_buy_res, g_buy_ses;                           /* view + res = the resources; view + ses = the session */
/* 0.21: campaign map sounds: sound\gui\cl\<event>_<who>_<n>.wav, who = ig / sm / tg / csm (voice) or fx */
enum { SE_ATTACK, SE_DEFEND, SE_INVASION, SE_STORM, SE_SCOUT, SE_CONFIRM, SE_N };
static const char *const SE_NAME[SE_N] = { "Attack", "Defend", "Invasion", "Storm", "Scout", "Confirm" };
static int   cfg_snd = 1, cfg_snd_n[SE_N][2];                   /* [event][0 voices, 1 effects] variant counts */

static char  g_logpath[MAX_PATH];
static FILE *g_log;
static int   g_lines;
static void logf_(const char *fmt, ...)
{
    if (g_lines > 6000) return;
#ifndef CL_TEST
    if (!g_log && g_logpath[0]) g_log = fopen(g_logpath, "w");
    if (!g_log) return;
    FILE *out = g_log;
#else
    FILE *out = stdout;
#endif
    va_list ap; va_start(ap, fmt);
    vfprintf(out, fmt, ap); fputc('\n', out); fflush(out);
    va_end(ap);
    g_lines++;
}

static void parse_export(const char *spec)
{
    cfg_nexp = 0;
    const char *p = spec;
    while (*p && cfg_nexp < MAX_EXP) {
        size_t n = 0; char w[48];
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        while (*p && *p != ',' && *p != ' ' && *p != '\t') { if (n < sizeof w - 1) w[n++] = (char)tolower((unsigned char)*p); p++; }
        w[n] = 0;
        if (n) strcpy(cfg_exp[cfg_nexp++], w);
    }
}

/* "point_1_1-point_3_1, point_2_1-point_2_2": pairs split at '-', list split at ',' / blanks */
static int parse_pairs(Link *out, int max, const char *spec)
{
    int cnt = 0;
    const char *p = spec;
    while (*p && cnt < max) {
        char w[96]; size_t n = 0;
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        while (*p && *p != ',' && *p != ' ' && *p != '\t') { if (n < sizeof w - 1) w[n++] = *p; p++; }
        w[n] = 0;
        char *dash = strchr(w, '-');
        if (!dash || dash == w || !dash[1] || strchr(dash + 1, '-')) continue;
        *dash = 0;
        if (strlen(w) >= sizeof out[0].a || strlen(dash + 1) >= sizeof out[0].b || !strcmp(w, dash + 1)) continue;
        strcpy(out[cnt].a, w); strcpy(out[cnt].b, dash + 1);
        cnt++;
    }
    return cnt;
}
static void parse_links(int d, const char *spec) { cfg_nlink[d] = parse_pairs(cfg_link[d], MAX_LINKS, spec); }
/* a lane list: the same pair twice (either way round) is kept once */
static void parse_lanes(int d, const char *spec)
{
    static Link tmp[MAX_LANES];
    int n = parse_pairs(tmp, MAX_LANES, spec), k = 0;
    for (int i = 0; i < n; i++) {
        int dup = 0;
        for (int j = 0; j < k && !dup; j++)
            dup = (!strcmp(cfg_lane[d][j].a, tmp[i].a) && !strcmp(cfg_lane[d][j].b, tmp[i].b))
               || (!strcmp(cfg_lane[d][j].a, tmp[i].b) && !strcmp(cfg_lane[d][j].b, tmp[i].a));
        if (!dup) cfg_lane[d][k++] = tmp[i];
    }
    cfg_nlane[d] = k;
}

/* "30, 45,25" -> out[0..n-1]; returns how many numbers were read (negative ones count as 0) */
static int parse_ints(const char *spec, int *out, int n)
{
    int k = 0;
    const char *p = spec;
    while (*p && k < n) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (!*p) break;
        char *e; long v = strtol(p, &e, 10);
        if (e == p) break;
        out[k++] = v < 0 ? 0 : v > 1000000 ? 1000000 : (int)v;
        p = e;
    }
    return k;
}
/* "1:1, 2:3" -> doctrine id : weight (a bare id has weight 1) */
static void parse_garmy(const char *army, const char *spec)
{
    GarArmy *a = NULL;
    for (int i = 0; i < cfg_ngarmy; i++) if (!_stricmp(cfg_garmy[i].army, army)) a = &cfg_garmy[i];
    if (!a) { if (cfg_ngarmy >= MAX_GARMY || strlen(army) >= sizeof a->army) return; a = &cfg_garmy[cfg_ngarmy++]; strcpy(a->army, army); }
    a->n = 0;
    const char *p = spec;
    while (*p && a->n < MAX_DOC) {
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (!*p) break;
        char *e; long id = strtol(p, &e, 10), w = 1;
        if (e == p) break;
        p = e;
        if (*p == ':') { w = strtol(p + 1, &e, 10); if (e == p + 1) break; p = e; }
        if (id <= 0 || id >= MAX_DOCID || w <= 0) continue;
        a->id[a->n] = (int)id; a->w[a->n] = w > 1000 ? 1000 : (int)w; a->n++;
    }
}
static void gar_key(const char *key, const char *val)
{
    int id = 0;
    if (!_strnicmp(key, "army_", 5) && key[5]) { parse_garmy(key + 5, val); return; }
    if (!_strnicmp(key, "Primary", 7) && (!key[7] || (key[7] == '_' && (id = atoi(key + 8)) > 0 && id < MAX_DOCID))) {
        int w[4] = { 0, 0, 0, 0 };                              /* two numbers = never mechanised, three = never air assault */
        if (parse_ints(val, w, 4) >= 2 && w[0] + w[1] + w[2] + w[3] > 0) memcpy(cfg_prim[id], w, sizeof w);
        return;
    }
    if (!_strnicmp(key, "Secondary", 9) && (!key[9] || (key[9] == '_' && (id = atoi(key + 10)) > 0 && id < MAX_DOCID))) {
        int w[7] = { 0, 0, 0, 0, 0, 0, 0 };                     /* five numbers = no air assault, no light vehicles */
        if (parse_ints(val, w, 7) >= 5 && w[0] + w[1] + w[2] + w[3] + w[4] + w[5] + w[6] > 0) memcpy(cfg_sec[id], w, sizeof w);
        return;
    }
    static const char *const FROM[5] = { "TanksFromGame", "ArtilleryFromGame", "AntiAirFromGame", "MechanisedFromGame", "AirAssaultFromGame" };
    for (int k = 0; k < 5; k++) {
        size_t n = strlen(FROM[k]);
        id = 0;
        if (!_strnicmp(key, FROM[k], n) && (!key[n] || (key[n] == '_' && (id = atoi(key + n + 1)) > 0 && id < MAX_DOCID))) {
            char *e; long v = strtol(val, &e, 10);
            if (e != val) cfg_from[k][id] = v < 0 ? -1 : v > 100000 ? 100000 : (int)v;
            return;
        }
    }
}
static void gar_defaults(void)
{
    cfg_gar = 1; cfg_scouts = 1; cfg_hqstr = 3; cfg_mapui = 1;
    cfg_airscouts = 1; cfg_nair = -1; cfg_narty = -1; cfg_suprange = 1; cfg_supmove = 50; cfg_suppts = 10;
    cfg_str[0] = 30; cfg_str[1] = 45; cfg_str[2] = 25;
    memset(cfg_prim, 0xFF, sizeof cfg_prim); memset(cfg_sec, 0xFF, sizeof cfg_sec);     /* -1 = the default row */
    cfg_ngarmy = 0;
    cfg_layout = 0; cfg_symbols = 1; cfg_popup = 1; cfg_hints = 1;
    cfg_fixrw = 1; cfg_fixdef = 1; cfg_sky = 1; cfg_alerts = 1; cfg_atk = 1;
    for (int i = 0; i < 5; i++) cfg_rww[i] = 1;
    cfg_lay_m[0] = 1890; cfg_lay_m[1] = 1060; cfg_lay_l[0] = 2500; cfg_lay_l[1] = 1390;
    gar_key("Primary", "2,2,1"); gar_key("Secondary", "3,1,0,1,1"); /* no anti-tank secondary (Alex, Dec 8 2026): its share went to none */
    gar_key("Primary_4", "0,0,0,1");                            /* Elysians: air assault, never mechanised (Alex, Dec 10 2026) */
    gar_key("Secondary_4", "6,0,0,1,0,0,1");                    /* ... with rare artillery or light vehicles */
    gar_key("Secondary_1", "3,1,0,1,1,1"); gar_key("Secondary_2", "3,1,0,1,1,1"); gar_key("Secondary_3", "3,1,0,1,1,1");    /* regiments with Valkyrie squads */
    gar_key("Primary_6", "1,1,2");                              /* Steel Legion: mechanised (DoctrineEmphasis.steel) */
    gar_key("Secondary_5", "2,1,0,2,1");                        /* Krieg: artillery (DoctrineEmphasis.krieg) */
    parse_garmy("tg", "1,2"); parse_garmy("ig", "3,4,5,6");
    /* 0.15: played games from which a regiment's conquest roster has a tank / artillery / anti-air unit (min_stage of
       its rows through ResearchStages "games:stage"; Dec 10 2026): tanks stage 7, howitzers 3-5, Hydras 5 */
    for (int k = 0; k < 5; k++) for (int i = 0; i < MAX_DOCID; i++) cfg_from[k][i] = FROM_UNSET;
    /* 0.17: the first squad in a Valkyrie (conquest rosters, mobility "Airmobile"): Elysians and Moebian 6th stage 5 =
       10 games, Cadians 9 = 20, Blood Pact 11 = 26; Krieg and the Steel Legion have none */
    gar_key("AirAssaultFromGame", "-1"); gar_key("AirAssaultFromGame_1", "26"); gar_key("AirAssaultFromGame_2", "10");
    gar_key("AirAssaultFromGame_3", "20"); gar_key("AirAssaultFromGame_4", "10");
    /* 0.16: the first squad in an armoured carrier (Chimera, Taurox, Salamander, Centaur, Venator): Steel Legion stage 5 =
       10 games; Blood Pact, Cadians, Elysians 3 = 6; Moebian 6th 2 = 3; Krieg 4 = 8 */
    gar_key("MechanisedFromGame", "10"); gar_key("MechanisedFromGame_1", "6"); gar_key("MechanisedFromGame_2", "3");
    gar_key("MechanisedFromGame_3", "6"); gar_key("MechanisedFromGame_4", "6"); gar_key("MechanisedFromGame_5", "8");
    gar_key("TanksFromGame", "15"); gar_key("ArtilleryFromGame", "10"); gar_key("AntiAirFromGame", "10");
    gar_key("TanksFromGame_4", "-1");                           /* Elysians have no tank row */
    gar_key("ArtilleryFromGame_2", "8"); gar_key("ArtilleryFromGame_4", "6"); gar_key("ArtilleryFromGame_5", "8");
    gar_key("AntiAirFromGame_2", "-1");                         /* Moebian 6th (dg) has no AirDefense row */
#ifdef CL_TEST
    cfg_unlock = 0;                                             /* the older tests draw forces at any games count */
    gar_key("Primary", "1,1"); gar_key("Primary_4", "2,1");     /* ... and know no mechanised force */
    memset(cfg_prim[6], 0xFF, sizeof cfg_prim[6]);
    for (int i = 1; i <= 4; i++) memset(cfg_sec[i], 0xFF, sizeof cfg_sec[i]);   /* ... nor the 0.17 secondaries */
#else
    cfg_unlock = 1;
#endif
}

/* ---- 0.7: [Worlds] / [Storms] */
static WType *wt_find(const char *type, int add)
{
    for (int i = 0; i < cfg_nwt; i++) if (!_stricmp(cfg_wt[i].type, type)) return &cfg_wt[i];
    if (!add || cfg_nwt >= MAX_WTYPE || !type[0] || strlen(type) >= sizeof cfg_wt[0].type) return NULL;
    WType *t = &cfg_wt[cfg_nwt++];
    memset(t, 0, sizeof *t);
    for (size_t i = 0; type[i]; i++) t->type[i] = (char)tolower((unsigned char)type[i]);
    return t;
}
/* "agri:15, forge:10, hive:8": world type : conquest maps of that type in the pool */
static void parse_wtypes(const char *spec)
{
    const char *p = spec;
    while (*p) {
        char w[48]; size_t n = 0;
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        while (*p && *p != ',' && *p != ' ' && *p != '\t') { if (n < sizeof w - 1) w[n++] = *p; p++; }
        w[n] = 0;
        char *c = strchr(w, ':');
        if (!c || c == w) continue;
        *c = 0;
        int plain = 1;
        for (char *q = w; *q; q++) plain &= isalnum((unsigned char)*q) || *q == '_';
        WType *t = plain ? wt_find(w, 1) : NULL;
        if (t) { int v = atoi(c + 1); t->supply = v < 0 ? 0 : v > MAX_PTS ? MAX_PTS : v; }
    }
}
/* "Verdance, Saint Orla, ...": the names of the worlds of one type (split at commas; blanks inside a name stay) */
static void parse_wnames(const char *type, const char *spec)
{
    WType *t = wt_find(type, 0);
    if (!t) return;
    t->nname = 0;
    const char *p = spec;
    while (*p && t->nname < MAX_WNAME) {
        char w[WN_LEN]; size_t n = 0; int longer = 0;
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        while (*p && *p != ',') { if (n < sizeof w - 1) w[n++] = *p; else longer = 1; p++; }
        while (n && (w[n - 1] == ' ' || w[n - 1] == '\t')) n--;
        w[n] = 0;
        if (!n || longer || strchr(w, '=')) continue;
        int dup = 0;
        for (int i = 0; i < t->nname; i++) dup |= !_stricmp(t->name[i], w);
        if (!dup) strcpy(t->name[t->nname++], w);
    }
}
/* "hq_a | point_1_1 point_2_1 | ...": the systems of one campaign length, split at '|' */
static void parse_wgroups(int d, const char *spec)
{
    int g = 0, any = 0;
    cfg_nwm[d] = 0; cfg_ngrp[d] = 0;
    const char *p = spec;
    while (*p) {
        char w[40]; size_t n = 0;
        while (*p == ' ' || *p == ',' || *p == '\t') p++;
        if (*p == '|') { if (any) { g++; any = 0; } p++; continue; }
        while (*p && *p != ',' && *p != ' ' && *p != '\t' && *p != '|') { if (n < sizeof w - 1) w[n++] = *p; p++; }
        w[n] = 0;
        if (!n || n >= sizeof cfg_wm[0][0].pt || cfg_nwm[d] >= MAX_PTS || g >= MAX_WGRP) continue;
        int dup = 0;
        for (int i = 0; i < cfg_nwm[d]; i++) dup |= !strcmp(cfg_wm[d][i].pt, w);
        if (dup) continue;
        strcpy(cfg_wm[d][cfg_nwm[d]].pt, w); cfg_wm[d][cfg_nwm[d]++].g = g; any = 1;
    }
    cfg_ngrp[d] = cfg_nwm[d] ? g + (any ? 1 : 0) : 0;
}
static void world_defaults(void)
{
    cfg_shuffle = 1; cfg_planets = 1; cfg_names = 1; cfg_nwt = 0;
    for (int d = 0; d < N_DUR; d++) cfg_nwm[d] = cfg_ngrp[d] = 0;
    cfg_storm = 1; cfg_st_chance = 12; cfg_st_min = 2; cfg_st_max = 3; cfg_st_first = 2; cfg_st_gap = 2;
    cfg_cond = 1; cfg_cd_chance = 20; cfg_cdw[0] = 1; cfg_cdw[1] = 1; cfg_cachemp = 300; cfg_cachelate = 1000; cfg_cachegame = 20; cfg_ammoch = 10; cfg_ammoap = 1500; cfg_ammomid = 2000; cfg_ammolate = 3000; cfg_inv = 1; cfg_snd = 1; memset(cfg_snd_n, 0, sizeof cfg_snd_n);
    cfg_relic = 1; cfg_rl_chance = 7; cfg_rl_unlock = 1; cfg_rl_grant = 1; cfg_rl_modpools = 1; cfg_nrpool = 0;
}
static int file_there(const char *path);
/* 0.24: "entry, entry, ..." -> the relic pool of an army (spaces around names are dropped) */
static void parse_rpool(const char *army, const char *spec)
{
    if (!army[0] || strlen(army) >= sizeof cfg_rpool[0].army || cfg_nrpool >= MAX_RPOOL) return;
    int i = cfg_nrpool;
    g_rl_tagok = 0;
    strcpy(cfg_rpool[i].army, army); cfg_rpool[i].n = 0; cfg_rpool[i].mod = 0;
    const char *c = spec;
    while (*c && cfg_rpool[i].n < MAX_RENT) {
        while (*c == ' ' || *c == ',' || *c == '\t') c++;
        const char *b = c;
        while (*c && *c != ',') c++;
        const char *e = c;
        while (e > b && (e[-1] == ' ' || e[-1] == '\t')) e--;
        int g = 0;
        for (const char *a = b; a < e; a++) if (*a == '@') { g = atoi(a + 1); if (g < 0) g = 0; e = a; while (e > b && (e[-1] == ' ' || e[-1] == '\t')) e--; break; }
        if (e > b && (size_t)(e - b) < RL_NAME) { memcpy(cfg_rpool[i].e[cfg_rpool[i].n], b, (size_t)(e - b)); cfg_rpool[i].e[cfg_rpool[i].n][e - b] = 0; cfg_rpool[i].w[cfg_rpool[i].n] = 0; cfg_rpool[i].g[cfg_rpool[i].n++] = g; }
    }
    if (cfg_rpool[i].n) cfg_nrpool++;
}
/* 0.41-g1: the unit lines of one faction or doctrine group of a mod's stc_pool.set -> the pool of <tag>, in place of the ini's Pool_<tag>.
       ; comment                                   (to the end of the line)
       {stc_pool
           {"<unit set entry>" <chance>}           chance > 0, the entry's weight among the pool's open entries
           {"<unit set entry>" <chance> from <N>}  open from N played games on
       }
   Only the {"name" number ...} groups are read; a group without a name, without a chance or with chance <= 0 is skipped
   (*skipped). No valid group: the tag has no pool (no STC for it). Returns the entries kept, -1 = not taken. `text` is changed. */
static int parse_mpool(const char *tag, char *text, int *skipped)
{
    static char pe[MAX_RENT][RL_NAME];
    int pg[MAX_RENT], pw[MAX_RENT], n = 0, sk = 0, q = 0;
    if (skipped) *skipped = 0;
    if (!tag[0] || strlen(tag) >= sizeof cfg_rpool[0].army) return -1;
    for (char *c = text; *c; c++) {
        if (*c == '"') q = !q;
        else if (*c == '\n' || *c == '\r') q = 0;
        else if (*c == ';' && !q) { while (*c && *c != '\n') *c++ = ' '; if (!*c) break; }
    }
    for (const char *c = text; (c = strchr(c, '{')) != NULL; ) {
        c++;
        while (*c == ' ' || *c == '\t') c++;
        if (*c != '"') continue;
        const char *b = ++c, *e = strchr(b, '"');
        if (!e) break;
        c = e + 1;
        while (b < e && (*b == ' ' || *b == '\t')) b++;
        while (e > b && (e[-1] == ' ' || e[-1] == '\t')) e--;
        char *end = NULL;
        double ch = strtod(c, &end);
        int from = 0;
        if (end && end != c) {
            const char *f = end;
            while (*f == ' ' || *f == '\t') f++;
            if (!_strnicmp(f, "from", 4)) { from = atoi(f + 4); if (from < 0) from = 0; }
        }
        if (e == b || (size_t)(e - b) >= RL_NAME || !end || end == c || !(ch > 0) || n >= MAX_RENT) { sk++; continue; }
        if (ch > 10000) ch = 10000;
        memcpy(pe[n], b, (size_t)(e - b)); pe[n][e - b] = 0;
        pw[n] = (int)(ch * 100 + 0.5); if (pw[n] < 1) pw[n] = 1;
        pg[n++] = from;
    }
    if (skipped) *skipped = sk;
    int i = 0;
    while (i < cfg_nrpool && strcmp(cfg_rpool[i].army, tag)) i++;
    g_rl_tagok = 0;
    if (!n) {                                                   /* the file takes the tag's pool away */
        if (i < cfg_nrpool) { for (int k = i; k + 1 < cfg_nrpool; k++) cfg_rpool[k] = cfg_rpool[k + 1]; cfg_nrpool--; }
        return 0;
    }
    if (i >= MAX_RPOOL) return -1;
    strcpy(cfg_rpool[i].army, tag); cfg_rpool[i].n = n; cfg_rpool[i].mod = 1;
    for (int k = 0; k < n; k++) { strcpy(cfg_rpool[i].e[k], pe[k]); cfg_rpool[i].g[k] = pg[k]; cfg_rpool[i].w[k] = pw[k]; }
    if (i == cfg_nrpool) cfg_nrpool++;
    return n;
}
/* 0.41-g1: the STC pools of a mod: ONE file, resource\set\dynamic_campaign\stc_pool.set (also under resource\40k_set):
       {stc_pool
           {faction "ig"                              the army id of the save; in place of Pool_ig
               {"unit" chance}                        the faction's own pool (no regiment researched)
               {doctrine "cad"  {"unit" chance} ...}  the pool of the regiment `cad` (rows under prog_*_cad_doctrine), in place of Pool_cad
           }
           {faction "tyr" {"unit" chance} ...}
       }
   Read from every mod folder under the game's root: Workshop mods first, then <root>\mods by folder name; inside a mod
   resource\set before resource\40k_set; applied in that order, so the last file that names a faction wins it. */
#define CL_APPID  "400750"
#define MP_MAX    48
#define MP_FILE   "stc_pool.set"
typedef struct { char key[96], mod[64], path[MAX_PATH]; } MpFile;
/* 0.42: the mods that are switched on: "<name>:<n>" lines of {mods ...} in the newest profiles\<id>\options.set of both profile
   places (0.42-g1); none read = no mod is treated differently. Workshop mods are called mod_<id> there, as MpFile.mod. */
static char g_on[MP_MAX][64];
static int  g_non;
static void on_parse(const char *t)
{
    const char *m = strstr(t, "{mods");
    g_non = 0;
    if (!m || isalnum((unsigned char)m[5]) || m[5] == '_') return;
    for (const char *c = m + 5; *c && *c != '}' && g_non < MP_MAX; ) {
        if (*c++ != '"') continue;
        size_t k = 0;
        while (c[k] && c[k] != '"' && c[k] != ':' && c[k] != '\n') k++;
        if (k && k < sizeof g_on[0]) {
            for (size_t i = 0; i < k; i++) g_on[g_non][i] = (char)tolower((unsigned char)c[i]);
            g_on[g_non++][k] = 0;
        }
        c += k;
        while (*c && *c != '"' && *c != '\n') c++;
        if (*c == '"') c++;
    }
}
static int on_has(const char *mod) { for (int i = 0; i < g_non; i++) if (!strcmp(g_on[i], mod)) return 1; return 0; }
/* 0.42-g1: the newest options.set below <root>\profiles, kept in best / bt when it is newer than what they hold */
#define ON_PATH (MAX_PATH + 300)
static void on_scan(const char *root, char best[ON_PATH], FILETIME *bt)
{
    char pat[MAX_PATH + 64];
    WIN32_FIND_DATAA fd, fo;
    if (snprintf(pat, sizeof pat, "%s\\profiles\\*", root) >= (int)sizeof pat) return;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char f[ON_PATH];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        if (snprintf(f, sizeof f, "%s\\profiles\\%s\\options.set", root, fd.cFileName) >= (int)sizeof f) continue;
        HANDLE o = FindFirstFileA(f, &fo);
        if (o == INVALID_HANDLE_VALUE) continue;
        FindClose(o);
        if (!best[0] || CompareFileTime(&fo.ftLastWriteTime, bt) > 0) { strcpy(best, f); *bt = fo.ftLastWriteTime; }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
/* the user's Documents folder (it may be moved, e.g. into OneDrive). Runs inside DllMain: registry only, no shell32 */
static int on_documents(char *out, DWORD cap)
{
    HKEY k; char raw[MAX_PATH]; DWORD sz = sizeof raw - 1, n = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return 0;
    if (RegQueryValueExA(k, "Personal", NULL, NULL, (BYTE *)raw, &sz) == ERROR_SUCCESS && sz < sizeof raw) { raw[sz] = 0; n = ExpandEnvironmentStringsA(raw, out, cap); }
    RegCloseKey(k);
    return n > 1 && n <= cap;
}
static char g_on_from[ON_PATH];                                 /* the options.set that was read, for the log */
static void on_load(void)
{
    static char buf[262144];
    char base[MAX_PATH], root[MAX_PATH + 64], best[ON_PATH] = "";
    FILETIME bt = { 0, 0 };
    g_non = 0; g_on_from[0] = 0;
    if (on_documents(base, sizeof base)) { snprintf(root, sizeof root, "%s\\my games\\gates of hell", base); on_scan(root, best, &bt); }
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
    if (n && n < sizeof base) { snprintf(root, sizeof root, "%s\\digitalmindsoft\\gates of hell", base); on_scan(root, best, &bt); }
    FILE *fp = best[0] ? fopen(best, "rb") : NULL;
    if (!fp) return;
    size_t got = fread(buf, 1, sizeof buf - 1, fp);
    fclose(fp);
    buf[got] = 0;
    for (size_t k = 0; k < got; k++) if (!buf[k]) buf[k] = ' ';
    on_parse(buf);
    strcpy(g_on_from, best);
}
static char g_mp_log[1600], g_mp_root[MAX_PATH];
static int  g_mp_files;
static int mp_cmp(const void *a, const void *b) { return strcmp(((const MpFile *)a)->key, ((const MpFile *)b)->key); }
static void mp_collect(const char *base, int workshop, const char *file, MpFile *f, int *n)
{
    static const char *const SUB[2] = { "resource\\set\\dynamic_campaign", "resource\\40k_set\\dynamic_campaign" };
    char pat[MAX_PATH];
    WIN32_FIND_DATAA fd;
    if (snprintf(pat, sizeof pat, "%s\\*", base) >= (int)sizeof pat) return;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        size_t ml = strlen(fd.cFileName);
        int good = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && ml && ml < 56;
        for (const char *c = fd.cFileName; *c && good; c++) good = isalnum((unsigned char)*c) || *c == '_' || *c == '-';   /* the names the game takes for a mod */
        if (!good) continue;
        for (int s = 0; s < 2 && *n < MP_MAX; s++) {
            MpFile *m = &f[*n];
            if (snprintf(m->path, sizeof m->path, "%s\\%s\\%s\\%s", base, fd.cFileName, SUB[s], file) >= (int)sizeof m->path) continue;
            DWORD at = GetFileAttributesA(m->path);
            if (at == INVALID_FILE_ATTRIBUTES || (at & FILE_ATTRIBUTE_DIRECTORY)) continue;
            snprintf(m->mod, sizeof m->mod, "%s%s", workshop ? "mod_" : "", fd.cFileName);
            for (char *c = m->mod; *c; c++) *c = (char)tolower((unsigned char)*c);
            snprintf(m->key, sizeof m->key, "%d%d%s|%d", on_has(m->mod), workshop ? 0 : 1, m->mod, s);    /* 0.42: a mod that is on = last */
            (*n)++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
/* ';' comments blanked, to the end of the line (not inside quotes) */
static void mp_strip(char *text)
{
    int q = 0;
    for (char *c = text; *c; c++) {
        if (*c == '"') q = !q;
        else if (*c == '\n' || *c == '\r') q = 0;
        else if (*c == ';' && !q) { while (*c && *c != '\n') *c++ = ' '; if (!*c) break; }
    }
}
/* the next group {<word> "<tag>" ...} from `from` on: [*s, *x) = the whole group, [*b, *e) = what follows the tag up to the closing
   brace (braces inside quotes do not count; an open group runs to the text's end), tag in lower case ("" = none, too long or
   other characters than letters, digits, _). Returns 0 when there is none. */
static int mp_group(char *from, const char *word, char **s, char **x, char **b, char **e, char tag[12])
{
    size_t wl = strlen(word);
    for (char *c = from; (c = strchr(c, '{')) != NULL; ) {
        char *s0 = c++, *w = c;
        while (*w == ' ' || *w == '\t') w++;
        if (_strnicmp(w, word, wl) || isalnum((unsigned char)w[wl]) || w[wl] == '_') continue;
        char *p = w + wl; int depth = 1, q = 0;
        for (; *p && depth; p++) {
            if (*p == '"') q = !q;
            else if (*p == '\n' || *p == '\r') q = 0;
            else if (!q && *p == '{') depth++;
            else if (!q && *p == '}') depth--;
        }
        char *end = depth ? p : p - 1, *t = w + wl;
        while (t < end && (*t == ' ' || *t == '\t' || *t == '\r' || *t == '\n')) t++;
        tag[0] = 0; *b = t;
        if (t < end && *t == '"') {
            char *t2 = t + 1; size_t k = 0; int good = 1;
            while (t2 < end && *t2 != '"') { if (k < 11) tag[k++] = (char)tolower((unsigned char)*t2); else good = 0; good &= isalnum((unsigned char)*t2) || *t2 == '_'; t2++; }
            tag[good ? k : 0] = 0;
            *b = t2 < end ? t2 + 1 : end;
        }
        *s = s0; *x = p; *e = end;
        return 1;
    }
    return 0;
}
static void mp_blank(char *s, char *x) { for (; s < x; s++) if (*s != '\n' && *s != '\r') *s = ' '; }
/* one faction's text: its {doctrine "<tag>" ...} groups become the pools of their tags, the rest the pool of `ftag`.
   What was read is written to `note`. `text` is changed. */
static void mp_faction(const char *ftag, char *text, char *note, size_t ncap)
{
    static char sub[32768];
    char docs[300] = "", tag[12], *s, *x, *b, *e;
    int sk = 0, skb = 0; size_t dn = 0;
    mp_strip(text);
    for (char *c = text; mp_group(c, "doctrine", &s, &x, &b, &e, tag); c = x) {
        if (!tag[0]) sk++;
        else {
            size_t bl = (size_t)(e - b);
            if (bl >= sizeof sub) bl = sizeof sub - 1;
            memcpy(sub, b, bl); sub[bl] = 0;
            int s1 = 0, kept = parse_mpool(tag, sub, &s1);
            sk += s1;
            if (dn + 40 < sizeof docs) dn += (size_t)snprintf(docs + dn, sizeof docs - dn, kept < 0 ? " %s NOT taken" : kept ? " %s %d" : " %s none", tag, kept);
        }
        mp_blank(s, x);
    }
    int kept = parse_mpool(ftag, text, &skb);
    sk += skb;
    size_t nn;
    if (kept < 0) nn = (size_t)snprintf(note, ncap, "%s NOT taken (%d pools already)", ftag, MAX_RPOOL);
    else if (!kept) nn = (size_t)snprintf(note, ncap, "%s none (no STC without a regiment)", ftag);
    else nn = (size_t)snprintf(note, ncap, "%s %d", ftag, kept);
    if (docs[0] && nn < ncap) nn += (size_t)snprintf(note + nn, ncap - nn, " + doctrines%s", docs);
    if (sk && nn < ncap) snprintf(note + nn, ncap - nn, " (%d line(s) skipped)", sk);
}
/* a whole stc_pool.set: every {faction "<army>" ...} group; unit lines outside one are not read (counted). `text` is changed. */
static void mp_file(char *text, char *note, size_t ncap)
{
    static char fac[32768];
    char one[420], tag[12], *s, *x, *b, *e;
    int stray = 0, nf = 0; size_t nn = 0;
    if (ncap) note[0] = 0;
    mp_strip(text);
    for (char *c = text; mp_group(c, "faction", &s, &x, &b, &e, tag); c = x) {
        if (!tag[0]) stray++;
        else {
            size_t bl = (size_t)(e - b);
            if (bl >= sizeof fac) bl = sizeof fac - 1;
            memcpy(fac, b, bl); fac[bl] = 0;
            mp_faction(tag, fac, one, sizeof one);
            if (nn + strlen(one) + 8 < ncap) nn += (size_t)snprintf(note + nn, ncap - nn, "%s%s", nf ? "; " : "", one);
            nf++;
        }
        mp_blank(s, x);
    }
    for (const char *c = text; (c = strchr(c, '{')) != NULL; ) { c++; while (*c == ' ' || *c == '\t') c++; stray += *c == '"'; }
    if (!nf && nn + 24 < ncap) nn += (size_t)snprintf(note + nn, ncap - nn, "no faction group");
    if (stray && nn + 60 < ncap) snprintf(note + nn, ncap - nn, " (%d line(s) outside a faction group: not read)", stray);
}
static void mod_pools_scan(const char *root)
{
    static MpFile f[MP_MAX];
    static char buf[65536];
    char base[MAX_PATH], note[1000];
    int n = 0; size_t ln = 0;
    g_mp_log[0] = 0; g_mp_files = 0;
    snprintf(g_mp_root, sizeof g_mp_root, "%s", root);
    if (snprintf(base, sizeof base, "%s\\..\\..\\workshop\\content\\" CL_APPID, root) < (int)sizeof base) mp_collect(base, 1, MP_FILE, f, &n);
    if (snprintf(base, sizeof base, "%s\\mods", root) < (int)sizeof base) mp_collect(base, 0, MP_FILE, f, &n);
    qsort(f, (size_t)n, sizeof f[0], mp_cmp);
    for (int i = 0; i < n; i++) {
        FILE *fp = fopen(f[i].path, "rb");
        if (!fp) continue;
        size_t got = fread(buf, 1, sizeof buf - 1, fp);
        fclose(fp);
        buf[got] = 0;
        for (size_t k = 0; k < got; k++) if (!buf[k]) buf[k] = ' ';
        g_mp_files++;
        mp_file(buf, note, sizeof note);
        if (ln + strlen(note) + 80 < sizeof g_mp_log) ln += (size_t)snprintf(g_mp_log + ln, sizeof g_mp_log - ln, "%s%s <- %s", ln ? " | " : "", note, f[i].mod);
    }
}
/* the game's root = the first folder above the exe that holds "mods" or "resource" (<root>\binaries\x64\<exe>) */
static int mod_root(char d[MAX_PATH])
{
    char t[MAX_PATH + 16];
    DWORD n = GetModuleFileNameA(NULL, d, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    for (int up = 0; up < 4; up++) {
        char *p = strrchr(d, '\\');
        if (!p) return 0;
        *p = 0;
        snprintf(t, sizeof t, "%s\\mods", d);
        int there = file_there(t);
        if (!there) { snprintf(t, sizeof t, "%s\\resource", d); there = file_there(t); }
        if (there) return 1;
    }
    return 0;
}
static void mod_pools_load(void)
{
    char d[MAX_PATH];
    g_mp_log[0] = 0; g_mp_files = 0; g_mp_root[0] = 0;
    if (mod_root(d)) mod_pools_scan(d);
}
/* 0.42: resource\set\dynamic_campaign\map_forces.set of a mod:
       {map_forces
           {regiment "cad" {tanks 11} {artillery 6} {anti_air 7} {mechanised 4} {air_assault never}}
       }
   = the played games from which the campaign map gives that regiment such a force ("never" or -1 = not at all), in place of the
   ini's TanksFromGame_<id> ...; a regiment or kind the file does not name keeps the ini's. Same folders and order as stc_pool.set. */
#define MF_FILE "map_forces.set"
static const char *const MF_REG[6] = { "bp", "dg", "cad", "ely", "dk", "sl" };              /* doctrine id - 1 */
static const char *const MF_KIND[5] = { "tanks", "artillery", "anti_air", "mechanised", "air_assault" };   /* = cfg_from[k] */
static char g_mf_log[800];
static int  g_mf_files;
/* returns the numbers taken; *skipped = groups that are no known kind with a number, or stand in no known regiment. `text` is changed. */
static int mf_parse(char *text, int *skipped)
{
    static char sub[8192];
    char tag[12], t2[12], *s, *x, *b, *e, *s2, *x2, *b2, *e2;
    int got = 0, bad = 0;
    mp_strip(text);
    for (char *c = text; mp_group(c, "regiment", &s, &x, &b, &e, tag); c = x) {
        int id = 0;
        for (int i = 0; i < 6; i++) if (!strcmp(tag, MF_REG[i])) id = i + 1;
        size_t bl = (size_t)(e - b);
        if (!id || bl >= sizeof sub) bad++;
        else {
            memcpy(sub, b, bl); sub[bl] = 0;
            for (int k = 0; k < 5; k++)
                for (char *q = sub; mp_group(q, MF_KIND[k], &s2, &x2, &b2, &e2, t2); q = x2) {
                    char *end = NULL; long v = 0; int ok_ = 0;
                    if (e2 - b2 >= 5 && !_strnicmp(b2, "never", 5)) { v = -1; end = b2 + 5; ok_ = 1; }
                    else { v = strtol(b2, &end, 10); ok_ = end != b2 && end <= e2 && v >= -1; }
                    while (ok_ && end < e2 && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) end++;
                    if (ok_ && end == e2) { cfg_from[k][id] = v > 100000 ? 100000 : (int)v; got++; mp_blank(s2, x2); }
                }
            for (char *q = sub; *q; q++) bad += *q == '{';
        }
        mp_blank(s, x);
    }
    int open = 0;
    for (char *q = text; *q; q++) open += *q == '{';
    bad += open > 1 ? open - 1 : 0;                             /* only {map_forces itself is left */
    if (skipped) *skipped = bad;
    return got;
}
static void mod_forces_scan(const char *root)
{
    static MpFile f[MP_MAX];
    static char buf[65536];
    char base[MAX_PATH];
    int n = 0; size_t ln = 0;
    g_mf_log[0] = 0; g_mf_files = 0;
    if (snprintf(base, sizeof base, "%s\\..\\..\\workshop\\content\\" CL_APPID, root) < (int)sizeof base) mp_collect(base, 1, MF_FILE, f, &n);
    if (snprintf(base, sizeof base, "%s\\mods", root) < (int)sizeof base) mp_collect(base, 0, MF_FILE, f, &n);
    qsort(f, (size_t)n, sizeof f[0], mp_cmp);
    for (int i = 0; i < n; i++) {
        FILE *fp = fopen(f[i].path, "rb");
        if (!fp) continue;
        size_t got = fread(buf, 1, sizeof buf - 1, fp);
        fclose(fp);
        buf[got] = 0;
        for (size_t k = 0; k < got; k++) if (!buf[k]) buf[k] = ' ';
        g_mf_files++;
        int bad = 0, kept = mf_parse(buf, &bad);
        if (ln + 160 < sizeof g_mf_log) {
            ln += (size_t)snprintf(g_mf_log + ln, sizeof g_mf_log - ln, "%s%d number(s) <- %s%s", ln ? " | " : "", kept, f[i].mod, on_has(f[i].mod) ? " (on)" : "");
            if (bad) ln += (size_t)snprintf(g_mf_log + ln, sizeof g_mf_log - ln, " (%d group(s) NOT read)", bad);
        }
    }
}
static void mod_forces_load(void)
{
    char d[MAX_PATH];
    g_mf_log[0] = 0; g_mf_files = 0;
    if (mod_root(d)) mod_forces_scan(d);
}
/* the numbers in force, for the log and the ini test */
static void mf_table(char *o, size_t cap)
{
    size_t n = 0;
    o[0] = 0;
    for (int i = 0; i < 6 && n + 40 < cap; i++) {
        n += (size_t)snprintf(o + n, cap - n, "%s%s", i ? ", " : "", MF_REG[i]);
        for (int k = 0; k < 5 && n + 12 < cap; k++) {
            int v = cfg_from[k][i + 1] == FROM_UNSET ? cfg_from[k][0] : cfg_from[k][i + 1];
            n += (size_t)snprintf(o + n, cap - n, "%c%d", k ? '/' : ' ', v == FROM_UNSET ? -1 : v);
        }
    }
}
static int ini_int(const char *sect, const char *key, int def, int lo, int hi, const char *ini)
{
    int v = (int)GetPrivateProfileIntA(sect, key, def, ini);
    return v < lo ? lo : v > hi ? hi : v;
}

static void load_ini(const char *ini)
{
    char v[256];
    static char big[8192];
    parse_export("*");
    for (int d = 0; d < N_DUR; d++) cfg_nlink[d] = cfg_nlane[d] = 0;
    gar_defaults();
    world_defaults();
    if (!ini) return;
    cfg_gar     = GetPrivateProfileIntA(CL_GAR, "Garrisons", 1, ini);
    cfg_mapui   = GetPrivateProfileIntA(CL_GAR, "MapUI", 1, ini);
    cfg_scouts  = (int)GetPrivateProfileIntA(CL_GAR, "ScoutsPerTurn", 1, ini);
    cfg_hqstr   = GetPrivateProfileIntA(CL_GAR, "HQStrength", 3, ini);
    if (cfg_hqstr < 0 || cfg_hqstr > 3) cfg_hqstr = 3;
    cfg_airscouts = (int)GetPrivateProfileIntA(CL_GAR, "AirfieldScouts", 1, ini);
    if (cfg_airscouts < 0) cfg_airscouts = 0;
    if (cfg_airscouts > 9) cfg_airscouts = 9;
    cfg_nair     = (int)GetPrivateProfileIntA(CL_GAR, "AirAssets", -1, ini);
    cfg_narty    = (int)GetPrivateProfileIntA(CL_GAR, "ArtilleryAssets", -1, ini);
    cfg_suppts   = (int)GetPrivateProfileIntA(CL_GAR, "AssetPoints", 10, ini);     /* 0.32: -1 = one per this many points */
    if (cfg_suppts < 1) cfg_suppts = 1;
    if (cfg_suppts > 100) cfg_suppts = 100;
    cfg_suprange = (int)GetPrivateProfileIntA(CL_GAR, "SupportRange", 1, ini);
    if (cfg_suprange < 0) cfg_suprange = 0;
    if (cfg_suprange > 8) cfg_suprange = 8;
    cfg_supmove  = (int)GetPrivateProfileIntA(CL_GAR, "SupportMove", 50, ini);
    if (cfg_supmove < 0) cfg_supmove = 0;
    if (cfg_supmove > 100) cfg_supmove = 100;
    cfg_supkill  = GetPrivateProfileIntA(CL_GAR, "AssetCapture", 1, ini) != 0;
    cfg_supbase  = (int)GetPrivateProfileIntA(CL_GAR, "AssetBases", 2, ini);
    if (cfg_supbase < 0 || cfg_supbase > 2) cfg_supbase = 2;
    cfg_supdef   = (int)GetPrivateProfileIntA(CL_GAR, "AssetBasesDefence", 1, ini);
    if (cfg_supdef < 0 || cfg_supdef > 2) cfg_supdef = 1;
    cfg_layout   = (int)GetPrivateProfileIntA(CL_GAR, "MapLayout", 0, ini);
    if (cfg_layout < 0 || cfg_layout > 3) cfg_layout = 0;
    cfg_symbols  = GetPrivateProfileIntA(CL_GAR, "MapSymbols", 1, ini);
    cfg_popup    = GetPrivateProfileIntA(CL_GAR, "MapPopup", 1, ini);
    cfg_hints    = GetPrivateProfileIntA(CL_GAR, "MapHints", 1, ini);
    cfg_sky      = GetPrivateProfileIntA(CL_GAR, "MapSky", 1, ini);
    cfg_alerts   = GetPrivateProfileIntA(CL_GAR, "MapAlerts", 1, ini);
    cfg_atk      = GetPrivateProfileIntA(CL_GAR, "AttackForce", 1, ini);
    cfg_unlock   = GetPrivateProfileIntA(CL_GAR, "UnlockGate", cfg_unlock, ini);
    GetPrivateProfileStringA(CL_GAR, "MapLayoutMedium", "", v, sizeof v, ini);
    { int w[2]; if (parse_ints(v, w, 2) == 2 && w[0] >= 640 && w[1] >= 480) memcpy(cfg_lay_m, w, sizeof w); }
    GetPrivateProfileStringA(CL_GAR, "MapLayoutLarge", "", v, sizeof v, ini);
    { int w[2]; if (parse_ints(v, w, 2) == 2 && w[0] >= 640 && w[1] >= 480) memcpy(cfg_lay_l, w, sizeof w); }
    GetPrivateProfileStringA(CL_GAR, "Strength", "", v, sizeof v, ini);
    { int w[3]; if (parse_ints(v, w, 3) == 3 && w[0] + w[1] + w[2] > 0) memcpy(cfg_str, w, sizeof w); }
    if (GetPrivateProfileSectionA(CL_GAR, big, sizeof big, ini) > 0)
        for (char *kv = big; *kv; kv += strlen(kv) + 1) {
            char *eq = strchr(kv, '=');
            if (!eq || kv[0] == ';') continue;
            char key[48]; size_t n = (size_t)(eq - kv);
            while (n && (kv[n - 1] == ' ' || kv[n - 1] == '\t')) n--;
            if (!n || n >= sizeof key) continue;
            memcpy(key, kv, n); key[n] = 0;
            gar_key(key, eq + 1);
        }
    on_load();                                                  /* 0.42 */
    cfg_modforces = GetPrivateProfileIntA(CL_GAR, "ModForces", 1, ini);
    if (cfg_modforces) mod_forces_load();
    else { g_mf_log[0] = 0; g_mf_files = 0; }
    cfg_free    = GetPrivateProfileIntA(CL_SECT, "FreeMap", 1, ini);
    cfg_aifree  = GetPrivateProfileIntA(CL_SECT, "AIFree", 1, ini);
    cfg_fixrw   = GetPrivateProfileIntA(CL_SECT, "FixedRewards", 1, ini);
    cfg_fixdef  = GetPrivateProfileIntA(CL_SECT, "FixedDefence", 1, ini);
    {
        char rv[96]; int w[5], sum = 0, bad = 0;
        GetPrivateProfileStringA(CL_SECT, "RewardWeights", "", rv, sizeof rv, ini);
        if (parse_ints(rv, w, 5) == 5) {
            for (int i = 0; i < 5; i++) { bad |= w[i] < 0 || w[i] > 1000; sum += w[i]; }
            if (!bad && sum > 0) memcpy(cfg_rww, w, sizeof w);
        }
    }
    cfg_freehq  = GetPrivateProfileIntA(CL_SECT, "FreeHQ", 0, ini);
    cfg_adepth  = GetPrivateProfileIntA(CL_SECT, "AttackDepth", 0, ini);
    cfg_ddepth  = GetPrivateProfileIntA(CL_SECT, "DefendDepth", 0, ini);
    cfg_links   = GetPrivateProfileIntA(CL_SECT, "Links", 1, ini);
    for (int d = 0; d < N_DUR; d++) {
        GetPrivateProfileStringA(CL_LINKS, DUR_NAME[d], "", big, sizeof big, ini);
        parse_links(d, big);
    }
    cfg_lanes   = GetPrivateProfileIntA(CL_SECT, "Lanes", 1, ini);
    for (int d = 0; d < N_DUR; d++) {
        GetPrivateProfileStringA(CL_LANES, DUR_NAME[d], "", big, sizeof big, ini);
        parse_lanes(d, big);
    }
    cfg_shuffle = GetPrivateProfileIntA(CL_WORLDS, "Shuffle", 1, ini);
    cfg_planets = GetPrivateProfileIntA(CL_WORLDS, "Planets", 1, ini);
    cfg_names   = GetPrivateProfileIntA(CL_WORLDS, "Names", 1, ini);
    wn_lists_reset();                                       /* 0.26: the shown-name lists follow the pools */
    GetPrivateProfileStringA(CL_WORLDS, "Types", "", big, sizeof big, ini);
    parse_wtypes(big);
    for (int i = 0; i < cfg_nwt; i++) {
        char key[32];
        snprintf(key, sizeof key, "Names_%s", cfg_wt[i].type);
        GetPrivateProfileStringA(CL_WORLDS, key, "", big, sizeof big, ini);
        parse_wnames(cfg_wt[i].type, big);
    }
    for (int d = 0; d < N_DUR; d++) {
        GetPrivateProfileStringA(CL_WORLDS, DUR_NAME[d], "", big, sizeof big, ini);
        parse_wgroups(d, big);
    }
    cfg_storm     = GetPrivateProfileIntA(CL_STORMS, "Storms", 1, ini);
    cfg_st_chance = ini_int(CL_STORMS, "Chance", 12, 0, 100, ini);
    cfg_st_min    = ini_int(CL_STORMS, "MinBattles", 2, 1, 20, ini);
    cfg_st_max    = ini_int(CL_STORMS, "MaxBattles", 3, cfg_st_min, 20, ini);
    cfg_st_first  = ini_int(CL_STORMS, "FirstBattle", 2, 0, 1000, ini);
    cfg_st_gap    = ini_int(CL_STORMS, "Gap", 2, 0, 1000, ini);
    cfg_cond      = GetPrivateProfileIntA(CL_COND, "Conditions", 1, ini);
    cfg_cd_chance = ini_int(CL_COND, "Chance", 20, 0, 100, ini);
    cfg_cdw[0]    = ini_int(CL_COND, "Fortified", 1, 0, 1000, ini);
    cfg_cdw[1]    = ini_int(CL_COND, "SupplyCache", 1, 0, 1000, ini);
    cfg_cachemp   = ini_int(CL_COND, "CacheMP", 300, 0, 100000, ini);
    cfg_cachelate = ini_int(CL_COND, "CacheMPLate", 1000, 0, 100000, ini);
    cfg_cachegame = ini_int(CL_COND, "CacheLateGame", 20, 1, 1000, ini);
    cfg_ammoch    = ini_int(CL_COND, "AmmoChance", 10, 0, 100, ini);
    cfg_ammoap    = ini_int(CL_COND, "AmmoAP", 1500, 0, 100000, ini);
    cfg_ammomid   = ini_int(CL_COND, "AmmoAPMid", 2000, 0, 100000, ini);
    cfg_ammolate  = ini_int(CL_COND, "AmmoAPLate", 3000, 0, 100000, ini);
    cfg_inv       = GetPrivateProfileIntA("Invasions", "Invasions", 1, ini);
    cfg_relic     = GetPrivateProfileIntA(CL_RELIC, "Relics", 1, ini);
    cfg_rl_chance = ini_int(CL_RELIC, "Chance", 7, 0, 100, ini);
    cfg_rl_unlock = GetPrivateProfileIntA(CL_RELIC, "Unlock", 1, ini);
    cfg_rl_grant  = GetPrivateProfileIntA(CL_RELIC, "Grant", 1, ini);
    {   /* Pool_<army> or Pool_<regiment tag> (0.24b) */
        static char sect[16384];
        cfg_nrpool = 0;
        DWORD sn = GetPrivateProfileSectionA(CL_RELIC, sect, sizeof sect, ini);
        for (char *l = sect; sn && *l; l += strlen(l) + 1) {
            char *eq = strchr(l, '=');
            if (_strnicmp(l, "Pool_", 5) || !eq || eq - l - 5 <= 0 || eq - l - 5 >= 12) continue;
            char tag[12]; memcpy(tag, l + 5, (size_t)(eq - l - 5)); tag[eq - l - 5] = 0;
            for (char *t = tag; *t; t++) *t = (char)tolower((unsigned char)*t);
            parse_rpool(tag, eq + 1);
        }
    }
    cfg_rl_modpools = GetPrivateProfileIntA(CL_RELIC, "ModPools", 1, ini);
    if (cfg_rl_modpools) mod_pools_load();                      /* 0.41-g1: a mod's stc_pool.set replaces the Pool_ lines of the factions it names */
    else { g_mp_log[0] = 0; g_mp_files = 0; g_mp_root[0] = 0; }
    cfg_snd       = GetPrivateProfileIntA("MapSounds", "MapSounds", 1, ini);
    for (int i = 0; i < SE_N; i++) {
        char v[32]; int a = 0, b = 0;
        GetPrivateProfileStringA("MapSounds", SE_NAME[i], "0,0", v, sizeof v, ini);
        if (sscanf(v, "%d,%d", &a, &b) != 2) a = b = 0;
        cfg_snd_n[i][0] = a < 0 ? 0 : a > 9 ? 9 : a; cfg_snd_n[i][1] = b < 0 ? 0 : b > 9 ? 9 : b;
    }
    cfg_enabled = GetPrivateProfileIntA(CL_SECT, "Enabled", 1, ini);
    cfg_log     = GetPrivateProfileIntA(CL_SECT, "Log", 1, ini);
    cfg_early   = GetPrivateProfileIntA(CL_SECT, "EarlySync", 0, ini);
    cfg_apply   = GetPrivateProfileIntA(CL_SECT, "Apply", 1, ini);
    GetPrivateProfileStringA(CL_SECT, "Prefix", cfg_prefix, v, sizeof v, ini);
    if (v[0] && strlen(v) < sizeof cfg_prefix) strcpy(cfg_prefix, v);
    GetPrivateProfileStringA(CL_SECT, "Export", "*", v, sizeof v, ini);
    parse_export(v);
}

/* '*' = any run of characters; case ignored */
static int glob(const char *p, const char *s, size_t n)
{
    const char *e = s + n, *star = NULL, *back = NULL;
    while (s < e) {
        if (*p == '*') { star = ++p; back = s; }
        else if (*p && tolower((unsigned char)*p) == tolower((unsigned char)*s)) { p++; s++; }
        else if (star) { p = star; s = ++back; }
        else return 0;
    }
    while (*p == '*') p++;
    return !*p;
}
static int exported(const char *name, size_t n)
{
    for (int i = 0; i < cfg_nexp; i++) if (glob(cfg_exp[i], name, n)) return 1;
    return 0;
}

/* ---------------------------------------------------------------- PE helpers */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base;

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = g_data.p = NULL;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
    }
    return g_text.p != NULL;
}
static int in_text(const void *a) { return (uint8_t *)a >= g_text.p && (uint8_t *)a < g_text.p + g_text.n; }
#define OFF(a) ((unsigned long long)((uint8_t *)(a) - g_base))
static uint8_t *rel32(uint8_t *at, int len) { return at + len + *(int32_t *)(at + len - 4); }

typedef struct { uint8_t b[224], m[224]; size_t n; } Pat;
static void pat_parse(Pat *p, const char *s)
{
    p->n = 0;
    while (*s && p->n < sizeof p->b) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[0] == '?') { p->b[p->n] = 0; p->m[p->n] = 0; }
        else { p->b[p->n] = (uint8_t)strtoul((char[]){ s[0], s[1], 0 }, NULL, 16); p->m[p->n] = 1; }
        p->n++; s += 2;
    }
}
static int pat_at(const Pat *p, const uint8_t *q)
{
    for (size_t i = 0; i < p->n; i++) if (p->m[i] && q[i] != p->b[i]) return 0;
    return 1;
}
static int pat_find(const char *text, uint8_t *lo, size_t n, uint8_t **first)
{
    Pat p; pat_parse(&p, text);
    int hits = 0; size_t k = 0;
    while (k < p.n && !p.m[k]) k++;
    if (k == p.n || p.n > n) return 0;
    for (size_t i = 0; i + p.n <= n; i++)
        if (lo[i + k] == p.b[k] && pat_at(&p, lo + i)) { if (!hits && first) *first = lo + i; hits++; }
    return hits;
}
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static __attribute__((unused)) int in_rdata(const void *a) { return (uint8_t *)a >= g_rdata.p && (uint8_t *)a < g_rdata.p + g_rdata.n; }
static uint8_t *find_bytes(uint8_t *p, size_t n, const void *pat, size_t m)
{
    const uint8_t *q = pat;
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == q[0] && !memcmp(p + i, q, m)) return p + i;
    return NULL;
}
/* RTTI: primary vtable of a class by its decorated name */
static void **find_vtable_rtti(const char *decorated)
{
    size_t m = strlen(decorated) + 1;
    uint8_t *td = NULL;
    if (!g_data.p || !g_rdata.p) return NULL;
    for (uint8_t *p = g_data.p; (p = find_bytes(p, (size_t)(g_data.p + g_data.n - p), decorated, m)); p++)
        if (p - g_data.p >= 16 && p[-1] == 0) { td = p - 16; break; }
    if (!td) return NULL;
    uint32_t tdRva = (uint32_t)(td - g_base);
    for (size_t i = 0; i + 24 <= g_rdata.n; i += 4) {
        uint8_t *col = g_rdata.p + i;
        if (rd32(col) != 1 || rd32(col + 12) != tdRva || rd32(col + 4) != 0) continue;
        if (g_base + rd32(col + 20) != col) continue;
        for (size_t j = 0; j + 16 <= g_rdata.n; j += 8)
            if (*(uint8_t **)(g_rdata.p + j) == col) return (void **)(g_rdata.p + j + 8);
    }
    return NULL;
}
static uint8_t *find_cstr(const char *s)
{
    size_t m = strlen(s) + 1;
    if (!g_rdata.p) return NULL;
    for (uint8_t *p = g_rdata.p; (p = find_bytes(p, (size_t)(g_rdata.p + g_rdata.n - p), s, m)); p++)
        if (p == g_rdata.p || p[-1] == 0) return p;
    return NULL;
}

/* ---------------------------------------------------------------- engine bindings */
typedef void *(*LoadFn)(uint8_t *research, uint8_t *army, uint8_t *list);
typedef void *(*FinishFn)(uint8_t *session, int won);
typedef void  (*AddFn)(uint8_t *session, const MsString *name);
typedef int   (*GetVarFn)(void *self, const MsString *name);
typedef void  (*SetVarFn)(void *self, const MsString *name, int value);
typedef uint8_t *(*ResFn)(void);

static uint8_t *g_site_load, *g_site_finish, *g_site_lua;      /* E8, E8, lea rcx,[rip+x] */
static LoadFn   f_load;
static FinishFn f_finish;
static AddFn    f_add;
static GetVarFn f_getvar;
static SetVarFn f_setvar;
static ResFn    f_research;

static const char SIG_LOAD[] =          /* mov rcx,rdi; call unlockedList; mov rbx,rax; call research; ... call loader */
    "48 8B CF E8 ?? ?? ?? ?? 48 8B D8 E8 ?? ?? ?? ?? 48 8B C8 48 8D 97 A0 00 00 00 4C 8B C3 E8 ?? ?? ?? ??";
static const char SIG_FINISH_SITE[] = "48 8B 8D 58 04 00 00 0F B6 D0 E8 ?? ?? ?? ?? E8 ?? ?? ?? ??";
static const char SIG_FINISH_TAIL[] =   /* resources: session+0x1F8 last gains, +0x208 totals */
    "48 8B 8D 58 04 00 00 48 8D 91 F8 01 00 00 48 81 C1 08 02 00 00 E8 ?? ?? ?? ??";
static const char SIG_FINISH_FN[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 30 0F B6 F2 48 8B F9 48 8D 91 28 02 00 00 E8 ?? ?? ?? ?? "
    "83 BF 18 02 00 00 04 48 8B E8 74 21 40 84 F6 48 8D 05 ?? ?? ?? ?? 48 8D 15 ?? ?? ?? ?? 48 0F 45 D0 "
    "48 8D 8D E8 00 00 00 E8 ?? ?? ?? ?? 40 84 F6 74 06 FF 87 70 02 00 00 FF 87 74 02 00 00 8B 9D 60 01 00 00 "
    "E8 ?? ?? ?? ?? 48 8B C8 8B D3 E8 ?? ?? ?? ?? 44 8B 8D 64 01 00 00 48 8D 8F C0 01 00 00 8B 97 74 02 00 00 "
    "44 0F B6 C6 F3 0F 10 40 08 F3 0F 11 44 24 20 E8 ?? ?? ?? ?? 80 BF 48 02 00 00 00";
static const char SIG_POINT_FN[] =
    "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B 99 C8 02 00 00 48 8B FA 48 8B B1 D0 02 00 00 48 3B DE 74 59 "
    "48 89 6C 24 30 48 8B 6A 18 4C 89 74 24 38 4C 8B 72 10 48 8B D7 48 83 FD 0F 76 03 48 8B 17 48 83 7B 20 0F "
    "48 8D 4B 08 76 03 48 8B 09 4C 8B 43 18 4D 3B C6 75 0E 4D 85 C0 74 15 E8 ?? ?? ?? ?? 85 C0 74 0C "
    "48 81 C3 10 02 00 00 48 3B DE 75 C3";
static const char SIG_ADD[] =
    "40 53 48 83 EC 20 48 8D 99 B0 02 00 00 48 8B 43 08 48 3B 43 10 74 13 48 8B C8 E8 ?? ?? ?? ?? 48 83 43 08 20 "
    "48 83 C4 20 5B C3 4C 8B C2 48 8B CB 48 8B D0 48 83 C4 20 5B E9 ?? ?? ?? ??";
static const char SIG_RES_ADD[] =       /* resources object +0x48 mp, +0x4C sp, +0x50 ap, +0x54 rp */
    "F3 0F 10 46 48 F3 0F 58 46 08 F3 0F 11 46 48 F3 0F 10 46 4C F3 0F 58 46 0C F3 0F 11 46 4C F3 0F 10 46 10 "
    "F3 0F 58 46 50 F3 0F 11 46 50 F3 0F 10 46 54 F3 0F 58 46 14 F3 0F 11 46 54";
static const char SIG_LUA_REG[] = "48 8D 0D ?? ?? ?? ?? 41 B8 01 00 00 00 48 8D 15 ?? ?? ?? ?? 48 89 08 48 8B CF";
static const char SIG_GETVAR[] =
    "40 53 48 81 EC 90 00 00 00 48 8D 4C 24 30 E8 ?? ?? ?? ?? 48 8D 54 24 30 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B C8 C7 44 24 20 00 00 00 00 4C 8D 0D ?? ?? ?? ?? 33 D2 4C 8D 05 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 4C 24 30 "
    "48 8B D8 E8 ?? ?? ?? ?? 48 85 DB 74 0C 8B 43 68 48 81 C4 90 00 00 00 5B C3 33 C0 48 81 C4 90 00 00 00 5B C3";
static const char SIG_SETVAR[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 81 EC B0 00 00 00 48 8D 4C 24 50 41 8B F8 48 8B F2 "
    "E8 ?? ?? ?? ?? 48 8D 54 24 50 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 33 ED 4C 8D 0D ?? ?? ?? ?? 48 8B C8 "
    "89 6C 24 20 4C 8D 05 ?? ?? ?? ?? 33 D2 E8 ?? ?? ?? ?? 48 8D 4C 24 50 48 8B D8 E8 ?? ?? ?? ?? 48 85 DB 74 08 "
    "89 7B 68 E9";
static const char SIG_RES_WALK_A[] = "48 8B 59 10 33 ED 8B F5 48 8B 1B 40 38 73 19";  /* [rcx+10h] head, node+19h nil */
static const char SIG_RES_WALK_B[] = "40 38 6B 41 48 8D 7B 20";                       /* node+41h unlocked, +20h name */
static const char SIG_RES_LEVEL[]  = "E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 89 ?? 4C 04 00 00";

static const char *find_all(uint8_t *base)
{
    uint8_t *p = NULL, *q = NULL;
    g_site_load = g_site_finish = g_site_lua = NULL;
    f_load = NULL; f_finish = NULL; f_add = NULL; f_getvar = NULL; f_setvar = NULL; f_research = NULL;
    if (!get_sections(base)) return "no .text section";

    int n = pat_find(SIG_LOAD, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "research load call ambiguous" : "research load call not found (no conquest code in this exe)";
    uint8_t *site_load = p + 29, *getter = rel32(p + 11, 5), *loader = rel32(site_load, 5);
    if (!in_text(getter) || !in_text(loader)) return "research getter / loader out of .text";
    /* the research map layout, read from the engine's own defence level reader */
    Pat lv; pat_parse(&lv, SIG_RES_LEVEL);
    int levels = 0;
    for (size_t i = 0; i + lv.n <= g_text.n; i++) {
        uint8_t *at = g_text.p + i;
        if (at[0] != 0xE8 || !pat_at(&lv, at) || rel32(at, 5) != getter) continue;
        uint8_t *walk = rel32(at + 8, 5);
        if (!in_text(walk) || (size_t)(g_text.p + g_text.n - walk) < 0x100) return "defence level reader not recognised";
        if (pat_find(SIG_RES_WALK_A, walk, 0x40, &q) != 1 || pat_find(SIG_RES_WALK_B, walk, 0x60, &q) != 1) return "research map walk not recognised";
        levels++;
    }
    if (levels < 1) return "defence level reader not found";

    if (pat_find(SIG_FINISH_SITE, g_text.p, g_text.n, &p) != 1) return "battle end call not found";
    uint8_t *site_finish = p + 10, *finish = rel32(site_finish, 5);
    if (!in_text(finish) || (size_t)(g_text.p + g_text.n - finish) < 0x200) return "session finish target out of .text";
    Pat fp; pat_parse(&fp, SIG_FINISH_FN);
    if (!pat_at(&fp, finish)) return "session finish function not recognised (session layout changed?)";
    uint8_t *point = rel32(finish + 33, 5);
    Pat pp; pat_parse(&pp, SIG_POINT_FN);
    if (!in_text(point) || !pat_at(&pp, point)) return "map point lookup not recognised (map point layout changed?)";
    if (pat_find(SIG_FINISH_TAIL, p, 0x100, NULL) != 1) return "resources block (session+0x208) not recognised";
    if (pat_find(SIG_RES_ADD, g_text.p, g_text.n, NULL) != 1) return "resource order (mp sp ap rp) not recognised";

    if (pat_find(SIG_ADD, g_text.p, g_text.n, &q) != 1) return "session.addUnlocked not found";
    uint8_t *add = q;

    uint8_t *gv = NULL, *sv = NULL;
    if (pat_find(SIG_GETVAR, g_text.p, g_text.n, &gv) != 1) return "mission var getter not found";
    if (pat_find(SIG_SETVAR, g_text.p, g_text.n, &sv) != 1) return "mission var setter not found";
    /* the Lua registration that stores GetVar: lea rcx,[rip+GetVar] */
    Pat lr; pat_parse(&lr, SIG_LUA_REG);
    uint8_t *lua = NULL; int regs = 0;
    for (size_t i = 0; i + lr.n <= g_text.n; i++) {
        uint8_t *at = g_text.p + i;
        if (at[0] != 0x48 || at[1] != 0x8D || at[2] != 0x0D || !pat_at(&lr, at)) continue;
        if (rel32(at, 7) == gv) { lua = at; regs++; }
    }
    if (regs != 1) return regs ? "Lua GetVar registration ambiguous" : "Lua GetVar registration not found";

    g_site_load = site_load; g_site_finish = site_finish; g_site_lua = lua;
    f_load = (LoadFn)loader; f_finish = (FinishFn)finish; f_add = (AddFn)add;
    f_getvar = (GetVarFn)gv; f_setvar = (SetVarFn)sv; f_research = (ResFn)getter;
    return NULL;
}

/* 0.24: the army page's buy, the cost it charges, the squads, the unit lookup (game exe only: no campaign page elsewhere) */
static const char SIG_BUY[] =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 50 48 8B EA 48 8B D9 48 8D 91 ?? ?? ?? ?? 41 8B F0 48 8B CD E8 ?? ?? ?? ?? "
    "84 C0 0F 84 ?? ?? ?? ?? 0F 10 83 ?? ?? ?? ?? 4C 8D 83 ?? ?? ?? ?? 48 8B D5 48 8D 4C 24 30 0F 11 44 24 20 E8 ?? ?? ?? ?? "
    "48 8D 54 24 38 48 8D 8B ?? ?? ?? ?? E8";
static const char SIG_AFFORD[]  = "40 53 48 83 EC 30 48 8B DA 45 33 C0 48 8B D1 48 8D 4C 24 20 E8 ?? ?? ?? ?? 48 8B D0 48 8B CB E8 ?? ?? ?? ?? 48 83 C4 30 5B C3";
static const char SIG_SQSTAGE[] = "E8 ?? ?? ?? ?? 48 8B C8 48 8B D6 E8 ?? ?? ?? ?? 39 78 68";     /* squads getter ; Find ; stage +0x68 */
static const char SIG_LOOKUP[]  = "48 83 EC 68 48 83 79 58 0F 48 8D 51 40 76 03 48 8B 12 4C 8B 41 50 0F 57 C0 48 8D 4C 24 40 48 89 5C 24 60";
static const char *find_relic(void)
{
    uint8_t *p = NULL, *q = NULL, *l = NULL;
    f_buy = NULL; f_cost = NULL; f_lookup = NULL; f_squads = NULL; g_buy_res = g_buy_ses = 0;
    if (!g_text.p) return "no .text section";
    if (pat_find(SIG_BUY, g_text.p, g_text.n, &p) != 1) return "the army page's buy is not recognised";
    uint32_t res = rd32(p + 29);
    if (rd32(p + 55) != res || rd32(p + 92) != res || res < S_RES + 0x100 || res > 0x2000) return "the buy's resources offset is not recognised";
    uint8_t *af = rel32(p + 39, 5);
    Pat a; pat_parse(&a, SIG_AFFORD);
    if (!in_text(af) || (size_t)(g_text.p + g_text.n - af) < a.n || !pat_at(&a, af)) return "the buy's resource check is not recognised";
    uint8_t *cost = rel32(af + 20, 5);
    if (!in_text(cost)) return "the unit cost function is outside the code";
    if (pat_find(SIG_SQSTAGE, g_text.p, g_text.n, &q) != 1) return "the squads getter is not recognised";
    uint8_t *sq = rel32(q, 5);
    if (!in_text(sq)) return "the squads getter is outside the code";
    if (pat_find(SIG_LOOKUP, g_text.p, g_text.n, &l) != 1) return "the unit lookup is not recognised";
    f_buy = (BuyFn)p; f_cost = (CostFn)cost; f_squads = (SquadsFn)sq; f_lookup = (LookupFn)l;
    g_buy_res = res; g_buy_ses = res - S_RES;
    return NULL;
}

/* ---------------------------------------------------------------- free map: engine bindings */
typedef void  (*MapFn)(uint8_t *session);
typedef void *(*AllocFn)(size_t n);
typedef void  (*FreeFn)(void *p, size_t n);
static uint8_t *g_site_avail;                                   /* E8 in the link function */
static MapFn   f_avail, f_relink;
static AllocFn f_alloc;
static FreeFn  f_free;

static const char SIG_AVAIL_SITE[] = "49 8B CC E8 ?? ?? ?? ?? 49 8B CC 48 83 C4 40 41 5F 41 5D 41 5C E9 ?? ?? ?? ??";
static const char SIG_RELINK_FN[]  =    /* point table +0x6C8, session +0x2C8 / +0x2D0 */
    "41 54 41 55 41 57 48 83 EC 40 4C 8B E1 E8 ?? ?? ?? ?? 4D 8B AC 24 C8 02 00 00 4C 8D B8 C8 06 00 00 49 8B 84 24 D0 02 00 00";
static const char SIG_ADJ_NAMES[]  = "48 8B B7 50 FF FF FF 48 8B 9F 48 FF FF FF 48 3B DE";     /* rdi = point+0x200: +0x148 names */
static const char SIG_AVAIL_FN[]   =
    "48 89 4C 24 08 55 53 56 41 55 48 8D 6C 24 C1 48 81 EC A8 00 00 00 48 8B F1 33 DB B9 40 00 00 00 48 89 5D CF E8 ?? ?? ?? ??";
static const char *const SIG_AVAIL_BODY[] = {
    "80 BE 48 02 00 00 00 48 8B CE 0F 84 ?? ?? ?? ??",                                      /* session+0x248 */
    "48 8B 9F F8 01 00 00 48 8B B7 00 02 00 00 48 3B DE",                                   /* point+0x1F8 neighbours */
    "32 C0 88 87 E8 01 00 00 48 81 C7 10 02 00 00",                                         /* point+0x1E8, stride */
    "43 8D 04 37 39 87 F4 01 00 00 7F DB B0 01",                                            /* attack: column rule */
    "69 81 80 02 00 00 ED A3 F8 7F FF 81 84 02 00 00 05 31 1D A0 2A 89 81 80 02 00 00",     /* session RNG */
    "33 C0 48 3B 75 77 0F 94 C0 83 C0 FE 41 03 C5 39 86 F4 01 00 00 0F 8C ?? ?? ?? ?? C6 86 E8 01 00 00 01",   /* defend rule */
};
static const char SIG_AVAIL_FREE[] = "48 8B 4D C7 BA 40 00 00 00 E8 ?? ?? ?? ??";
static const char SIG_NEW[]        = "48 8B D1 F0 48 FF 05 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 45 33 C0 48 8B 01 48 FF 60 20";
static const char SIG_DELETE[]     = "48 8B D1 F0 48 FF 05 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 8B 01 48 FF 60 30";

/* after find_all; NULL = found */
static const char *find_map(void)
{
    uint8_t *p = NULL, *q = NULL;
    g_site_avail = NULL; f_avail = NULL; f_relink = NULL; f_alloc = NULL; f_free = NULL;
    if (!g_text.p) return "no .text section";
    int n = pat_find(SIG_AVAIL_SITE, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "availability call ambiguous" : "availability call not found";
    uint8_t *site = p + 3, *avail = rel32(site, 5), *relink = p - 0x15F;
    Pat rp; pat_parse(&rp, SIG_RELINK_FN);
    if (relink < g_text.p || !pat_at(&rp, relink)) return "link function not recognised";
    if (pat_find(SIG_ADJ_NAMES, relink, 0x15F, NULL) != 1) return "neighbour names (point+0x148) not recognised";
    Pat ap; pat_parse(&ap, SIG_AVAIL_FN);
    if (!in_text(avail) || (size_t)(g_text.p + g_text.n - avail) < 0x800 || !pat_at(&ap, avail)) return "availability function not recognised";
    for (size_t i = 0; i < sizeof SIG_AVAIL_BODY / sizeof *SIG_AVAIL_BODY; i++)
        if (pat_find(SIG_AVAIL_BODY[i], avail, 0x740, NULL) != 1) return "availability rule not recognised (map point layout changed?)";
    if (pat_find(SIG_AVAIL_FREE, avail, 0x740, &q) != 1) return "operator delete call not recognised";
    uint8_t *al = rel32(avail + 36, 5), *fr = rel32(q + 9, 5);
    Pat np, dp; pat_parse(&np, SIG_NEW); pat_parse(&dp, SIG_DELETE);
    if (!in_text(al) || !pat_at(&np, al)) return "operator new not recognised";
    if (in_text(fr) && fr[0] == 0xE9) fr = rel32(fr, 5);
    if (!in_text(fr) || !pat_at(&dp, fr)) return "operator delete not recognised";
    g_site_avail = site; f_avail = (MapFn)avail; f_relink = (MapFn)relink;
    f_alloc = (AllocFn)al; f_free = (FreeFn)fr;
    return NULL;
}

/* ---------------------------------------------------------------- garrisons: engine bindings */
static uint8_t *g_site_risk;                                    /* E9 at the end of the link function */
static MapFn   f_risk;

static const char SIG_RISK_FN[] =       /* session +0x2D0 / +0x2C8 */
    "48 89 5C 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 83 EC 20 48 8B 81 D0 02 00 00 45 33 E4 48 8B A9 C8 02 00 00 4C 8B D1";
static const char SIG_RISK_NONE[]  = "C7 85 64 01 00 00 05 00 00 00 C7 85 60 01 00 00 03 00 00 00";   /* not fought over: reward 5, risk 3 */
static const char SIG_RISK_WRITE[] = "89 88 60 01 00 00";                                             /* point+0x160 = the rolled risk */

/* the session's text fields, read from the campaign status writer (the only user of "enemyArmy"):
   lea r,[r15+enemy] just before it, and lea r,[r15+enemy-0x60] (army) / [r15+enemy-0x80] (name) around it */
static const char *find_ses_fields(void)
{
    uint8_t *str = find_cstr("enemyArmy"), *site = NULL; int n = 0;
    if (!str) return "campaign status field names not found";
    for (uint8_t *p = g_text.p; p + 7 <= g_text.p + g_text.n; p++)
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x15 && rel32(p, 7) == str) { site = p; n++; }
    if (n != 1) return "campaign status writer not found";
    if (site - 0x400 < g_text.p || site + 0x400 > g_text.p + g_text.n) return "campaign status writer not found";
    uint32_t enemy = 0;
    for (uint8_t *q = site - 7; q > site - 0x60 && !enemy; q--)
        if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) enemy = rd32(q + 3);
    if (enemy != S_ENEMY) return "enemyArmy field (session+0x100) not recognised";
    int seen = 0;
    for (uint8_t *q = site - 0x400; q < site + 0x400; q++)
        if ((q[0] == 0x49 || q[0] == 0x4D) && q[1] == 0x8D && (q[2] & 0xC7) == 0x87) {
            uint32_t d = rd32(q + 3);
            if (d == S_ARMY) seen |= 1; else if (d == S_NAME) seen |= 2;
        }
    if (seen != 3) return "campaign name / army fields (session+0x80 / +0xA0) not recognised";
    return NULL;
}

/* after find_all; NULL = found */
static const char *find_gar(void)
{
    uint8_t *p = NULL;
    g_site_risk = NULL; f_risk = NULL;
    if (!g_text.p) return "no .text section";
    int n = pat_find(SIG_AVAIL_SITE, g_text.p, g_text.n, &p);
    if (n != 1) return n ? "link function tail ambiguous" : "link function tail not found";
    uint8_t *site = p + 21, *risk = rel32(site, 5);
    Pat rp; pat_parse(&rp, SIG_RISK_FN);
    if (site[0] != 0xE9 || !in_text(risk) || (size_t)(g_text.p + g_text.n - risk) < 0x400 || !pat_at(&rp, risk)) return "risk / reward function not recognised";
    if (pat_find(SIG_RISK_NONE, risk, 0x400, NULL) != 1 || pat_find(SIG_RISK_WRITE, risk, 0x400, NULL) < 1)
        return "risk / reward rule not recognised (map point layout changed?)";
    const char *err = find_ses_fields();
    if (err) return err;
    g_site_risk = site; f_risk = (MapFn)risk;
    return NULL;
}

static uint8_t *g_ses;                  /* the running battle's session (set at battle start) */
static const void *g_sesPt[2];          /* 0.28: its point list at battle start */
static uint8_t *live_ses(void);
static int g_pending, g_battles, g_inhook, g_relinking;

/* ---------------------------------------------------------------- mission vars */
static int  var_get(const char *name) { MsString s; ms_set(&s, name); return f_getvar(NULL, &s); }
static void var_set(const char *name, int v) { MsString s; ms_set(&s, name); f_setvar(NULL, &s, v); }
static char g_vn[400];
static const char *vn(const char *mid, const char *tail, size_t tn)
{
    snprintf(g_vn, sizeof g_vn, "%s%s%.*s", cfg_prefix, mid, (int)tn, tail);
    return g_vn;
}

/* ---------------------------------------------------------------- research map */
#define MAX_RES 4096
static uint8_t *g_rn[MAX_RES];
static int g_nrn;

static int collect_research(void)
{
    g_nrn = 0;
    uint8_t *res = f_research ? f_research() : NULL;
    uint8_t *head = res ? *(uint8_t **)(res + R_HEAD) : NULL;
    if (!head) return 0;
    uint8_t *stack[128], *root = *(uint8_t **)(head + 8);
    int sp = 0, seen = 0;
    if (root && !root[0x19]) stack[sp++] = root;
    while (sp && g_nrn < MAX_RES && seen < 4 * MAX_RES) {
        uint8_t *nd = stack[--sp]; seen++;
        const MsString *k = (const MsString *)(nd + RN_KEY);
        if (ms_ok(k) && k->size) g_rn[g_nrn++] = nd;
        uint8_t *l = *(uint8_t **)nd, *r = *(uint8_t **)(nd + 0x10);
        if (l && !l[0x19] && sp < 126) stack[sp++] = l;
        if (r && !r[0x19] && sp < 126) stack[sp++] = r;
    }
    return g_nrn;
}
static uint8_t *res_node(const char *name, size_t n)
{
    for (int i = 0; i < g_nrn; i++) {
        const MsString *k = (const MsString *)(g_rn[i] + RN_KEY);
        if (k->size == n && !_strnicmp(ms_cstr(k), name, n)) return g_rn[i];
    }
    return NULL;
}

/* ---------------------------------------------------------------- session */

/* the session's unlocked list: index of the name, -1 = not in it, -2 = the list looks wrong */
static int list_find(uint8_t *ses, const char *name, size_t n)
{
    MsString *b = *(MsString **)(ses + S_UNLOCK), *e = *(MsString **)(ses + S_UNLOCK + 8);
    if (!b && !e) return -1;
    if (!b || e < b || (size_t)((uint8_t *)e - (uint8_t *)b) % sizeof(MsString) || e - b > 100000) return -2;
    for (MsString *s = b; s < e; s++)
        if (ms_ok(s) && s->size == n && !_strnicmp(ms_cstr(s), name, n)) return (int)(s - b);
    return -1;
}
/* takes entry i out of the list: the last entry moves into its place (its text buffer is not freed) */
static void list_remove(uint8_t *ses, int i)
{
    MsString *b = *(MsString **)(ses + S_UNLOCK), *e = *(MsString **)(ses + S_UNLOCK + 8);
    if (i < 0 || b + i >= e) return;
    if (b + i != e - 1) memcpy(b + i, e - 1, sizeof(MsString));
    memset(e - 1, 0, sizeof(MsString)); e[-1].cap = 15;
    *(MsString **)(ses + S_UNLOCK + 8) = e - 1;
}

static uint8_t *point_of(uint8_t *ses, const MsString *name)
{
    uint8_t *b = *(uint8_t **)(ses + S_POINTS), *e = *(uint8_t **)(ses + S_POINTS + 8);
    if (!b || e < b || (size_t)(e - b) % P_SIZE || (size_t)(e - b) > 512 * P_SIZE) return NULL;
    for (; b < e; b += P_SIZE) {
        const MsString *pn = (const MsString *)(b + P_NAME);
        if (ms_ok(pn) && pn->size == name->size && !memcmp(ms_cstr(pn), ms_cstr(name), name->size)) return b;
    }
    return NULL;
}
static int f2i(float f) { return f != f ? 0 : f > 2e9f ? 2000000000 : f < -2e9f ? -2000000000 : (int)(f < 0 ? f - 0.5f : f + 0.5f); }

/* ---------------------------------------------------------------- garrisons */
typedef struct { int doc, prim, sec, str; } Gar;        /* doctrine id (0 = the army has no list), 1-2, 0-4, 1-3 */
#define SC_NAME 40
#define MAX_EARN 64
#define MAX_BANK 99
#define MAX_FOUGHT 512
#define MAX_DEAD 32
#define MAX_RL 32
#define MAX_HIST 8
typedef struct { int games; char a[SC_NAME], b[SC_NAME]; } Hist;        /* 0.35: one drawn storm / invasion, by its turn */
static struct {
    int      loaded;
    uint64_t key;                                       /* the campaign: name, armies, points and their maps */
    uint32_t fid;                                       /* name + armies: the store file's name */
    char     army[12], name[64], file[MAX_PATH];
    int      turn, used, nsc;                           /* scouts used at played-games count `turn`; scouted point names */
    char     sc[MAX_PTS][SC_NAME];
    int      bank, nearn, earn[MAX_EARN];               /* banked scouts; played-games counts whose battle has paid out */
    int      nwn;                                       /* 0.7: world names, kept so that a name never changes */
    struct { char pt[SC_NAME], name[WN_LEN]; } wn[MAX_PTS];
    int      st_start;                                  /* the warp storm that began at this played-games count: its world */
    char     st_pt[SC_NAME];
    int      nfo;                                       /* fought battles: played-games count as it began, won, world */
    struct { int games, won; char pt[SC_NAME]; } fo[MAX_FOUGHT];
    int      ndead;                                     /* 0.18: destroyed support assets: the battle's played-games count, kind, asset */
    struct { int games, kind, ix; } dead[MAX_DEAD];
    int      ncu;                                       /* 0.19: worlds whose supply cache has been taken */
    char     cu[MAX_PTS][SC_NAME];
    int      cug[MAX_PTS];                              /* 0.28: the played-games count after that battle (0 = from an older dll) */
    int      inv_games;                                 /* 0.20: the warned invasion: its defence turn's played-games count, */
    char     inv_t[SC_NAME], inv_s[SC_NAME];            /*       the user's world it hits, the enemy's world it comes from */
    int      nih, nsh;                                  /* 0.35: the last invasions and storms, so that an older save does not wipe the newest one's */
    Hist     ih[MAX_HIST], sh[MAX_HIST];
    int      locked;                                    /* 0.35: the store file is there but could not be read: never written over */
    char     uarmy[12];                                 /* 0.24: the user's army (ig, tg, sm, csm): the relic pool */
    int      nrl;                                       /* 0.24: claimed relics: world, unit, played-games count of the grant */
    struct { char pt[SC_NAME], e[RL_NAME]; int games, given; unsigned pid; int nw; uint32_t sq, w[4];
             int n0, had, r0[4]; } rl[MAX_RL];          /* 0.35: just before the grant: squads, squads of that unit, resources (n0 0 = not noted) */
} g_gs;
static int g_gar_on;                                    /* the risk patch is written */
static int inv_plan(uint8_t *ses);                      /* 0.20 */
static int inv_state(uint8_t *ses, const char *pt, size_t n);

#define FNV0 0xCBF29CE484222325ull
static uint64_t h64(uint64_t h, const void *d, size_t n) { const uint8_t *p = d; while (n--) { h ^= *p++; h *= 0x100000001B3ull; } return h; }
static uint64_t mix64(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull; x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull; x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
/* index drawn by weight (weights below 1 never win); 0 when nothing has a weight */
static int wpick(const int *w, int n, uint64_t r)
{
    int total = 0;
    for (int i = 0; i < n; i++) if (w[i] > 0) total += w[i];
    if (total <= 0) return 0;
    int x = (int)(r % (uint64_t)total);
    for (int i = 0; i < n; i++) {
        if (w[i] <= 0) continue;
        if (x < w[i]) return i;
        x -= w[i];
    }
    return 0;
}
/* 0.12: which of the mod's pictures a campaign shows in a slot of its sky (0 the backdrop, 1-5 the cloud slots):
   0 = the layout's own, 1..count = the others */
static int sky_pick(uint64_t key, int slot, int count)
{
    return count > 0 ? (int)(mix64(key ^ mix64(0x534B5900ull + (uint64_t)slot)) % (uint64_t)(count + 1)) : 0;
}
static int ms_any(const MsString *s, size_t max) { return s->size <= max && s->cap >= s->size && s->cap < 0x100000 && (s->cap <= 15 || s->u.ptr); }
static int ses_points(const uint8_t *ses, uint8_t **b, uint8_t **e)
{
    *b = *(uint8_t **)(ses + S_POINTS); *e = *(uint8_t **)(ses + S_POINTS + 8);
    return *b && *e > *b && (size_t)(*e - *b) % P_SIZE == 0 && (size_t)(*e - *b) <= (size_t)MAX_PTS * P_SIZE;
}
static int pt_enemy(const uint8_t *p)
{
    const MsString *o = (const MsString *)(p + P_OWNER + NAME_STR);
    return ms_ok(o) && o->size == 1 && ms_cstr(o)[0] == 'b';
}

/* which campaign this session is; 0 = the session does not look like one */
static int gar_ident(const uint8_t *ses, uint64_t *key, uint32_t *fid, char *army, char *name, size_t ncap)
{
    const MsString *nm = (const MsString *)(ses + S_NAME), *a = (const MsString *)(ses + S_ARMY + NAME_STR),
                   *en = (const MsString *)(ses + S_ENEMY + NAME_STR);
    uint8_t *b, *e;
    if (!ms_ok(nm) || !ms_ok(a) || !ms_ok(en) || !en->size || en->size >= 12 || !ses_points(ses, &b, &e)) return 0;
    uint64_t k = h64(FNV0, ms_cstr(nm), nm->size), sum = 0;
    k = h64(k, "|", 1); k = h64(k, ms_cstr(a), a->size); k = h64(k, "|", 1); k = h64(k, ms_cstr(en), en->size);
    for (; b < e; b += P_SIZE) {                                /* a sum: the order of the points does not matter */
        const MsString *pn = (const MsString *)(b + P_NAME), *pm = (const MsString *)(b + P_MAP);
        if (!ms_ok(pn) || !pn->size) return 0;
        uint64_t h = h64(h64(FNV0, ms_cstr(pn), pn->size), "=", 1);
        if (ms_any(pm, 1000)) h = h64(h, ms_cstr(pm), pm->size);
        sum += mix64(h);
    }
    *key = mix64(k + sum); if (!*key) *key = 1;
    *fid = (uint32_t)(mix64(k) >> 32);
    memcpy(army, ms_cstr(en), en->size); army[en->size] = 0;
    size_t n = 0;
    for (size_t i = 0; i < nm->size && n + 1 < ncap && n < 40; i++) {
        char c = ms_cstr(nm)[i];
        name[n++] = isalnum((unsigned char)c) || c == '-' ? c : '_';
    }
    name[n] = 0;
    return 1;
}

static int g_garOther;                                  /* 0.35: gar_load met another campaign's key */
/* 0.35: a short list by turn, rising; full = the lowest turn goes */
static void hist_put(Hist *h, int *n, int games, const char *a, const char *b)
{
    int i = 0;
    while (i < *n && h[i].games != games) i++;
    if (i == *n) {
        if (*n == MAX_HIST) { memmove(h, h + 1, sizeof *h * (MAX_HIST - 1)); --*n; }
        for (i = (*n)++; i > 0 && h[i - 1].games > games; i--) h[i] = h[i - 1];
    }
    h[i].games = games; snprintf(h[i].a, SC_NAME, "%s", a); snprintf(h[i].b, SC_NAME, "%s", b);
}
static const Hist *hist_get(const Hist *h, int n, int games)
{
    for (int i = 0; i < n; i++) if (h[i].games == games) return &h[i];
    return NULL;
}
static int hist_cut(Hist *h, int *n, int games)                 /* drops what belongs to a turn after `games` */
{
    int k = 0, was = *n;
    for (int i = 0; i < was; i++) if (h[i].games <= games) { if (k != i) h[k] = h[i]; k++; }
    *n = k;
    return was - k;
}
/* the invasion planned for that turn becomes the current one; 1 = there is one. g_inv_tmp: the current one replaces a stored plan that did not
   fit this save's map; it is stored when a battle is fought from the save (later_drop), so a look alone changes nothing */
static int g_inv_tmp;
static int inv_pick(int games)
{
    if (g_inv_tmp) { g_inv_tmp = 0; g_gs.inv_games = -1; g_gs.inv_t[0] = g_gs.inv_s[0] = 0; }
    if (g_gs.inv_t[0] && g_gs.inv_games == games) return 1;
    const Hist *h = hist_get(g_gs.ih, g_gs.nih, games);
    if (!h) return 0;
    if (g_gs.inv_t[0] && g_gs.inv_s[0]) { Hist x = *h; hist_put(g_gs.ih, &g_gs.nih, g_gs.inv_games, g_gs.inv_t, g_gs.inv_s); g_gs.inv_games = games; strcpy(g_gs.inv_t, x.a); strcpy(g_gs.inv_s, x.b); return 1; }
    g_gs.inv_games = games; strcpy(g_gs.inv_t, h->a); strcpy(g_gs.inv_s, h->b);
    return 1;
}
static int file_there(const char *path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }
/* 0.35: a file that is there but cannot be opened (a virus scanner has it) is tried again for a moment */
static FILE *gar_open(const char *path)
{
    FILE *f = fopen(path, "r");
    for (int t = 0; !f && t < 5 && file_there(path); t++) { Sleep(20); f = fopen(path, "r"); }
    return f;
}
/* the campaign a store file belongs to; 0 = no file, or no campaign line in it */
static uint64_t gar_file_key(const char *path)
{
    char ln[400]; unsigned long long k = 0;
    FILE *f = gar_open(path);
    if (!f) return 0;
    while (fgets(ln, sizeof ln, f)) if (sscanf(ln, "campaign=%llx", &k) == 1) break;
    fclose(f);
    return k;
}
/* 0.35: <launcher data>\payload\<fingerprint>\x.dll -> <launcher data>\garrisons: outlives a new launcher build. The host server's
   copy (...\<fingerprint>\server\x.dll) uses the same folder, read only: it had an empty one of its own. Any other place: beside the dll. */
static char *gar_payload(char *d)
{
    char *p = strrchr(d, '\\'), *q;
    if (!p) return NULL;
    *p = 0; q = strrchr(d, '\\'); *p = '\\';
    return q && !_strnicmp(q + 1, "payload\\", 8) ? q : NULL;
}
static void gar_dir_from(const char *dll, char *out, size_t cap, int *ro)
{
    char d[MAX_PATH], *p, *s;
    snprintf(d, sizeof d, "%s", dll); *ro = 0;
    if ((p = strrchr(d, '\\'))) *p = 0;
    p = gar_payload(d);
    if (!p && (s = strrchr(d, '\\')) && !_strnicmp(s + 1, "server", 6)) {
        *s = 0; p = gar_payload(d);
        if (p) *ro = 1; else *s = '\\';
    }
    if (p) *p = 0;
    snprintf(out, cap, "%.200s\\garrisons", d);
}

/* the store: only what the user has scouted. A file written for another campaign of the same name is not read. */
static void gar_load(void)
{
    g_gs.nih = g_gs.nsh = 0; g_gs.locked = 0; g_inv_tmp = 0; g_garOther = 0;
    g_gs.turn = -1; g_gs.used = 0; g_gs.nsc = 0; g_gs.bank = 0; g_gs.nearn = 0;
    g_gs.nwn = 0; g_gs.nfo = 0; g_gs.ndead = 0; g_gs.st_start = -1; g_gs.st_pt[0] = 0; g_gs.ncu = 0;
    g_gs.inv_games = -1; g_gs.inv_t[0] = 0; g_gs.inv_s[0] = 0; g_gs.nrl = 0;
    FILE *f = g_gs.file[0] ? gar_open(g_gs.file) : NULL;
    if (!f) {
        g_gs.locked = g_gs.file[0] && file_there(g_gs.file);
        if (g_gs.locked) logf_("garrisons: the store file is there but could NOT be read: nothing is written to it until the campaign is loaded again");
        return;
    }
    char ln[400]; int same = 0, v;
    while (fgets(ln, sizeof ln, f)) {
        size_t n = strlen(ln);
        while (n && (ln[n - 1] == '\n' || ln[n - 1] == '\r' || ln[n - 1] == ' ')) ln[--n] = 0;
        unsigned long long k; int t, u; char word[SC_NAME];
        if (sscanf(ln, "campaign=%llx", &k) == 1) { same = k == g_gs.key; if (!same) { g_garOther = 1; break; } }
        else if (!same) continue;
        else if (sscanf(ln, "turn=%d used=%d", &t, &u) == 2) { g_gs.turn = t; g_gs.used = u < 0 ? 0 : u; }
        else if (sscanf(ln, "bank=%d", &t) == 1) g_gs.bank = t < 0 ? 0 : t > MAX_BANK ? MAX_BANK : t;
        else if (sscanf(ln, "earned=%d", &t) == 1) { if (g_gs.nearn < MAX_EARN) g_gs.earn[g_gs.nearn++] = t; }
        else if (!strncmp(ln, "cache=", 6) && ln[6] && g_gs.ncu < MAX_PTS) {   /* cache=<world>[=<games>] */
            char *eq = strchr(ln + 6, '=');
            if (eq) *eq = 0;
            if (strlen(ln + 6) < SC_NAME) { g_gs.cug[g_gs.ncu] = eq ? atoi(eq + 1) : 0; strcpy(g_gs.cu[g_gs.ncu++], ln + 6); }
        }
        else if (!strncmp(ln, "scouted=", 8) && ln[8] && strlen(ln + 8) < SC_NAME && g_gs.nsc < MAX_PTS) strcpy(g_gs.sc[g_gs.nsc++], ln + 8);
        else if (!strncmp(ln, "world=", 6)) {
            char *eq = strchr(ln + 6, '=');
            size_t pn = eq ? (size_t)(eq - (ln + 6)) : 0;
            if (pn && pn < SC_NAME && eq[1] && strlen(eq + 1) < WN_LEN && g_gs.nwn < MAX_PTS) {
                memcpy(g_gs.wn[g_gs.nwn].pt, ln + 6, pn); g_gs.wn[g_gs.nwn].pt[pn] = 0;
                strcpy(g_gs.wn[g_gs.nwn++].name, eq + 1);
            }
        }
        else if (sscanf(ln, "storm=%d=%39s", &t, word) == 2) { g_gs.st_start = t; strcpy(g_gs.st_pt, word); hist_put(g_gs.sh, &g_gs.nsh, t, word, ""); }
        else if (!strncmp(ln, "invasion=", 9)) {                /* 0.20: invasion=<games>=<target>=<staging> */
            char a[SC_NAME], b2[SC_NAME];
            if (sscanf(ln + 9, "%d=%39[^=]=%39s", &t, a, b2) == 3) { g_gs.inv_games = t; strcpy(g_gs.inv_t, a); strcpy(g_gs.inv_s, b2); hist_put(g_gs.ih, &g_gs.nih, t, a, b2); }
        }
        else if (sscanf(ln, "fought=%d=%d=%39s", &t, &u, word) == 3) {
            if (g_gs.nfo < MAX_FOUGHT) { g_gs.fo[g_gs.nfo].games = t; g_gs.fo[g_gs.nfo].won = u != 0; strcpy(g_gs.fo[g_gs.nfo++].pt, word); }
        }
        else if (!strncmp(ln, "relic=", 6) && g_gs.nrl < MAX_RL) {     /* 0.24: relic=<games>=<given>=<world>=<unit>=<pid>=<squad>=<witnesses>, 0.35: =<squads>=<of that unit>=<mp,sp,ap,rp> before the grant */
            char a[SC_NAME], e[RL_NAME], w[64] = ""; unsigned pid = 0, sq = 0; int n0 = 0, had = 0, r0[4] = { 0 };
            int got = sscanf(ln + 6, "%d=%d=%39[^=]=%63[^=]=%u=%u=%63[^=]=%d=%d=%d,%d,%d,%d", &t, &u, a, e, &pid, &sq, w, &n0, &had, &r0[0], &r0[1], &r0[2], &r0[3]);
            if (got >= 4) {
                int k = g_gs.nrl++;
                memset(&g_gs.rl[k], 0, sizeof g_gs.rl[k]);
                g_gs.rl[k].games = t; g_gs.rl[k].given = u; strcpy(g_gs.rl[k].pt, a); strcpy(g_gs.rl[k].e, e);
                if (got >= 6) { g_gs.rl[k].pid = pid; g_gs.rl[k].sq = sq; }
                if (got >= 7) { char *c = w; while (*c && g_gs.rl[k].nw < 4) { g_gs.rl[k].w[g_gs.rl[k].nw++] = (uint32_t)strtoul(c, &c, 10); if (*c == ',') c++; else break; } }
                if (g_gs.rl[k].nw == 1 && !g_gs.rl[k].w[0]) g_gs.rl[k].nw = 0;      /* 0.35: "0" = none */
                if (got == 13 && n0 > 0) { g_gs.rl[k].n0 = n0; g_gs.rl[k].had = had; memcpy(g_gs.rl[k].r0, r0, sizeof r0); }
            }
        }
        else if (sscanf(ln, "dead=%d=%d=%d", &t, &u, &v) == 3) {
            if (g_gs.ndead < MAX_DEAD && (u == 0 || u == 1) && v >= 0) { g_gs.dead[g_gs.ndead].games = t; g_gs.dead[g_gs.ndead].kind = u; g_gs.dead[g_gs.ndead++].ix = v; }
        }
    }
    fclose(f);
    if (!same) { g_gs.nih = g_gs.nsh = 0; g_gs.turn = -1; g_gs.used = 0; g_gs.nsc = 0; g_gs.bank = 0; g_gs.nearn = 0; g_gs.nwn = 0; g_gs.nfo = 0; g_gs.ndead = 0; g_gs.st_start = -1; g_gs.st_pt[0] = 0; g_gs.ncu = 0; g_gs.inv_games = -1; g_gs.inv_t[0] = 0; g_gs.inv_s[0] = 0; g_gs.nrl = 0; }
}
static int gar_save(void)
{
    char tmp[MAX_PATH + 8];
    if (!g_gs.file[0]) return 0;
    if (g_garRo) return 1;                                      /* 0.35: the host server only reads */
    if (g_gs.locked) return 0;
    if (g_gs.st_pt[0]) hist_put(g_gs.sh, &g_gs.nsh, g_gs.st_start, g_gs.st_pt, "");
    if (g_gs.inv_t[0] && g_gs.inv_s[0] && !g_inv_tmp) hist_put(g_gs.ih, &g_gs.nih, g_gs.inv_games, g_gs.inv_t, g_gs.inv_s);
    CreateDirectoryA(g_garDir, NULL);
    snprintf(tmp, sizeof tmp, "%s.tmp", g_gs.file);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "GEM CampaignLink garrisons 1\ncampaign=%016llx\nturn=%d used=%d\nbank=%d\n", (unsigned long long)g_gs.key, g_gs.turn, g_gs.used, g_gs.bank);
    for (int i = 0; i < g_gs.nearn; i++) fprintf(f, "earned=%d\n", g_gs.earn[i]);
    for (int i = 0; i < g_gs.nsc; i++) fprintf(f, "scouted=%s\n", g_gs.sc[i]);
    for (int i = 0; i < g_gs.nsh; i++) fprintf(f, "storm=%d=%s\n", g_gs.sh[i].games, g_gs.sh[i].a);
    for (int i = 0; i < g_gs.nwn; i++) fprintf(f, "world=%s=%s\n", g_gs.wn[i].pt, g_gs.wn[i].name);
    for (int i = 0; i < g_gs.nfo; i++) fprintf(f, "fought=%d=%d=%s\n", g_gs.fo[i].games, g_gs.fo[i].won, g_gs.fo[i].pt);
    for (int i = 0; i < g_gs.ndead; i++) fprintf(f, "dead=%d=%d=%d\n", g_gs.dead[i].games, g_gs.dead[i].kind, g_gs.dead[i].ix);
    for (int i = 0; i < g_gs.ncu; i++) fprintf(f, "cache=%s=%d\n", g_gs.cu[i], g_gs.cug[i]);
    for (int i = 0; i < g_gs.nih; i++) fprintf(f, "invasion=%d=%s=%s\n", g_gs.ih[i].games, g_gs.ih[i].a, g_gs.ih[i].b);
    for (int i = 0; i < g_gs.nrl; i++) {
        fprintf(f, "relic=%d=%d=%s=%s=%u=%u=", g_gs.rl[i].games, g_gs.rl[i].given, g_gs.rl[i].pt, g_gs.rl[i].e, g_gs.rl[i].pid, (unsigned)g_gs.rl[i].sq);
        for (int j = 0; j < g_gs.rl[i].nw; j++) fprintf(f, "%s%u", j ? "," : "", (unsigned)g_gs.rl[i].w[j]);
        fprintf(f, "%s", g_gs.rl[i].nw ? "" : "0");
        if (g_gs.rl[i].n0 > 0) fprintf(f, "=%d=%d=%d,%d,%d,%d", g_gs.rl[i].n0, g_gs.rl[i].had, g_gs.rl[i].r0[0], g_gs.rl[i].r0[1], g_gs.rl[i].r0[2], g_gs.rl[i].r0[3]);
        fprintf(f, "\n");
    }
    int bad = ferror(f); bad |= fclose(f);
    int moved = !bad && MoveFileExA(tmp, g_gs.file, MOVEFILE_REPLACE_EXISTING);
    for (int t = 0; !bad && !moved && t < 5; t++) { Sleep(20); moved = MoveFileExA(tmp, g_gs.file, MOVEFILE_REPLACE_EXISTING); }     /* 0.35 */
    if (!moved) { DeleteFileA(tmp); return 0; }
    return 1;
}

/* 0.34: seed the map as soon as its campaign key exists. Same rolls as older saves.
   Research and battle count affect the unit pool only. Never draw from the session RNG. */
static struct { char name[SC_NAME]; uint64_t roll; } g_rl_world[MAX_PTS];
static uint64_t g_rl_key;
static int g_rl_count;
static uint64_t rl_roll(uint64_t key, const char *nm, size_t n)
{
    return mix64(key ^ mix64(0x52454C4943ull ^ h64(FNV0, nm, n)));
}
/* All Invictus durations start with InitiallyConqueredColumns 1. Battle sessions can lack P_COL.
   Use the permanent world id, even after a start world is lost or an enemy world is captured. */
static int rl_site(const char *nm, size_t n)
{
    return n && !(n >= 3 && !memcmp(nm, "hq_", 3)) && !(n >= 8 && !memcmp(nm, "point_1_", 8));
}
static void rl_seed(const uint8_t *ses, uint64_t key)
{
    uint8_t *p, *end;
    g_rl_key = key;
    g_rl_count = 0;
    if (!ses_points(ses, &p, &end)) return;
    for (; p < end; p += P_SIZE) {
        const MsString *pn = (const MsString *)(p + P_NAME);
        if (!ms_ok(pn) || !pn->size || pn->size >= SC_NAME) continue;
        const char *nm = ms_cstr(pn);
        if (!rl_site(nm, pn->size)) continue;
        int i = g_rl_count++;
        memcpy(g_rl_world[i].name, nm, pn->size);
        g_rl_world[i].name[pn->size] = 0;
        g_rl_world[i].roll = rl_roll(key, nm, pn->size);
    }
}
static uint64_t rl_seeded_roll(const char *nm, size_t n)
{
    if (g_rl_key == g_gs.key)
        for (int i = 0; i < g_rl_count; i++)
            if (strlen(g_rl_world[i].name) == n && !memcmp(g_rl_world[i].name, nm, n)) return g_rl_world[i].roll;
    return rl_roll(g_gs.key, nm, n);
}

/* makes g_gs this session's campaign; 0 = the session does not look like a campaign */
static int gar_ensure(const uint8_t *ses)
{
    uint64_t key; uint32_t fid; char army[12], name[64];
    if (!ses || !gar_ident(ses, &key, &fid, army, name, sizeof name)) return 0;
    g_gs_games = *(const int32_t *)(ses + S_GAMES);
    g_rl_tagok = 0;                                             /* 0.24b: the regiment is looked up again */
    {   /* 0.24: the user's army, for the relic pool (part of the key: fixed for a campaign) */
        const MsString *ua = (const MsString *)(ses + S_ARMY + NAME_STR);
        if (ms_ok(ua) && ua->size < sizeof g_gs.uarmy) { memcpy(g_gs.uarmy, ms_cstr(ua), ua->size); g_gs.uarmy[ua->size] = 0; }
    }
    if (g_gs.loaded && g_gs.key == key && g_gs.fid == fid) return 1;
    rl_seed(ses, key);
    g_gs.loaded = 1; g_gs.key = key; g_gs.fid = fid;
    strcpy(g_gs.army, army); strcpy(g_gs.name, name);
    char keyed[MAX_PATH] = "";
    if (g_garDir[0]) {
        uint64_t k;
        snprintf(g_gs.file, sizeof g_gs.file, "%s\\%s_%08x.txt", g_garDir, name, (unsigned)fid);
        /* 0.35: another campaign of the same name and armies has that file (they wiped each other): this one gets its own */
        snprintf(keyed, sizeof keyed, "%s\\%s_%08x_%016llx.txt", g_garDir, name, (unsigned)fid, (unsigned long long)key);
        if (file_there(keyed) || ((k = gar_file_key(g_gs.file)) && k != key)) strcpy(g_gs.file, keyed);
    } else g_gs.file[0] = 0;
    gar_load();
    if (g_garOther && keyed[0]) strcpy(g_gs.file, keyed);       /* it was locked when its key was asked for */
    if (cfg_log) logf_("garrisons: campaign %s (enemy army %s) key %016llx | %d point(s) scouted | %s",
                       name, army, (unsigned long long)key, g_gs.nsc, g_gs.file[0] ? g_gs.file : "no store folder");
    return 1;
}

/* 0.15: 1 = the regiment's roster has such a unit (k: 0 tanks, 1 artillery, 2 anti-air, 3 mounted squads) by that many played games */
static int gar_unlocked(int k, int doc, int games)
{
    int v = cfg_from[k][doc > 0 && doc < MAX_DOCID ? doc : 0];
    if (v == FROM_UNSET) v = cfg_from[k][0];
    return v != FROM_UNSET && v >= 0 && games >= v;
}
/* 0.15: the drawn force as the bot can field it now: an armoured primary counts as infantry, the support as none */
static void gar_gate(Gar *g, int games)
{
    if (!cfg_unlock) return;
    if (g->prim == 2 && !gar_unlocked(0, g->doc, games)) g->prim = 1;
    if (g->prim == 3 && !gar_unlocked(3, g->doc, games)) g->prim = 1;
    if (g->prim == 4 && !gar_unlocked(4, g->doc, games)) g->prim = 1;
    if ((g->sec == 1 && !gar_unlocked(0, g->doc, games)) || (g->sec == 3 && !gar_unlocked(1, g->doc, games))
        || (g->sec == 4 && !gar_unlocked(2, g->doc, games)) || (g->sec == 5 && !gar_unlocked(4, g->doc, games))
        || (g->sec == 6 && !gar_unlocked(3, g->doc, games))) g->sec = 0;
}

/* 0.16: the primary force. Infantry / armoured as before 0.16 (the same draw), then one force in pw[2] of the sum is
   mechanised by a draw of its own, so the other garrisons of a running campaign stay what they were */
static int prim_pick(const int *pw, uint64_t s)
{
    int p = 1 + wpick(pw, 2, mix64(s + 2));
    int sum = (pw[0] > 0 ? pw[0] : 0) + (pw[1] > 0 ? pw[1] : 0) + (pw[2] > 0 ? pw[2] : 0) + (pw[3] > 0 ? pw[3] : 0);
    if (pw[2] > 0 && (int)(mix64(s + 5) % (uint64_t)sum) < pw[2]) p = 3;
    if (pw[3] > 0 && (int)(mix64(s + 6) % (uint64_t)sum) < pw[3]) p = 4;     /* 0.17: air assault, the same way */
    return p;
}
/* 0.17: the secondary force. The five of before 0.17 by the same draw, then air assault (5) / light vehicles (6) by a
   draw of their own in (their weight / sum of the seven) */
static int sec_pick(const int *row, int prim, uint64_t s)
{
    int sw[7], sum = 0;
    memcpy(sw, row, sizeof sw);
    for (int i = 0; i < 7; i++) if (sw[i] < 0) sw[i] = 0;
    if (prim == 2) sw[1] = 0;                                   /* never armour behind armour */
    if (prim == 4) sw[5] = 0;                                   /* nor air assault behind air assault */
    int sec = wpick(sw, 5, mix64(s + 3));
    for (int i = 0; i < 7; i++) sum += sw[i];
    if (sum > 0 && sw[5] + sw[6] > 0) {
        int x = (int)(mix64(s + 7) % (uint64_t)sum);
        if (x < sw[5]) sec = 5;
        else if (x < sw[5] + sw[6]) sec = 6;
    }
    return sec;
}

/* the garrison of a point; after gar_ensure */
static void gar_of(const uint8_t *p, Gar *g)
{
    const MsString *pn = (const MsString *)(p + P_NAME);
    int hq = pn->size == 4 && (!memcmp(ms_cstr(pn), "hq_a", 4) || !memcmp(ms_cstr(pn), "hq_b", 4));
    uint64_t s = mix64(g_gs.key ^ h64(FNV0, ms_cstr(pn), pn->size));
    const GarArmy *a = NULL;
    for (int i = 0; i < cfg_ngarmy; i++) if (!_stricmp(cfg_garmy[i].army, g_gs.army)) a = &cfg_garmy[i];
    g->doc = a && a->n ? a->id[wpick(a->w, a->n, mix64(s + 1))] : 0;
    const int *pw = cfg_prim[g->doc][0] < 0 ? cfg_prim[0] : cfg_prim[g->doc];
    g->prim = prim_pick(pw, s);
    g->sec = sec_pick(cfg_sec[g->doc][0] < 0 ? cfg_sec[0] : cfg_sec[g->doc], g->prim, s);
    g->str = 1 + wpick(cfg_str, 3, mix64(s + 4));
    if (hq && cfg_hqstr >= 1 && cfg_hqstr <= 3) g->str = cfg_hqstr;
    gar_gate(g, g_gs_games);
}

/* 0.14: the user defends -> is the enemy's attack a force the map shows? */
static int atk_on(const uint8_t *ses)
{
    return cfg_atk && cfg_gar && g_gar_on && ses && !ses[S_ATTACK];
}
/* 0.14: the force the enemy attacks point p with this turn: drawn like a garrison, but from the campaign's key and the
   played-games count, so every turn brings another one and a load never changes it; its strength = the attacked
   point's risk as the engine set it (the skulls). After gar_ensure. */
static void atk_of(const uint8_t *ses, const uint8_t *p, Gar *g)
{
    uint64_t s = mix64(g_gs.key ^ mix64(0x41544B0000ull + (uint64_t)(uint32_t)*(const int32_t *)(ses + S_GAMES)));
    const GarArmy *a = NULL;
    for (int i = 0; i < cfg_ngarmy; i++) if (!_stricmp(cfg_garmy[i].army, g_gs.army)) a = &cfg_garmy[i];
    g->doc = a && a->n ? a->id[wpick(a->w, a->n, mix64(s + 1))] : 0;
    const int *pw = cfg_prim[g->doc][0] < 0 ? cfg_prim[0] : cfg_prim[g->doc];
    g->prim = prim_pick(pw, s);
    g->sec = sec_pick(cfg_sec[g->doc][0] < 0 ? cfg_sec[0] : cfg_sec[g->doc], g->prim, s);
    int32_t rk = *(const int32_t *)(p + P_RISK);
    g->str = rk >= 0 && rk <= 2 ? rk + 1 : 1;
    gar_gate(g, *(const int32_t *)(ses + S_GAMES));
}

static int gar_scouted(const char *name, size_t n)
{
    if (cfg_scouts < 0) return 1;
    for (int i = 0; i < g_gs.nsc; i++) if (strlen(g_gs.sc[i]) == n && !memcmp(g_gs.sc[i], name, n)) return 1;
    return 0;
}
/* this turn's own scouts that are left (a turn = a played-games count) */
static int gar_turn_left(const uint8_t *ses)
{
    if (cfg_scouts <= 0) return 0;
    int used = g_gs.turn == *(const int32_t *)(ses + S_GAMES) ? g_gs.used : 0;
    return used >= cfg_scouts ? 0 : cfg_scouts - used;
}
/* this turn's scouts plus the banked ones (airfields, cl_add_scouts) */
static int gar_scouts_left(const uint8_t *ses)
{
    return cfg_scouts < 0 ? 0 : gar_turn_left(ses) + g_gs.bank;
}
/* banked scouts +n (n may be negative); returns what was really added */
static int gar_bank_add(int n)
{
    int was = g_gs.bank, now = was + n;
    g_gs.bank = now < 0 ? 0 : now > MAX_BANK ? MAX_BANK : now;
    return g_gs.bank - was;
}
static int gar_mark(const char *name, size_t n)
{
    if (!n || n >= SC_NAME || g_gs.nsc >= MAX_PTS || memchr(name, '\n', n) || memchr(name, '\r', n)) return 0;
    memcpy(g_gs.sc[g_gs.nsc], name, n); g_gs.sc[g_gs.nsc][n] = 0; g_gs.nsc++;
    return 1;
}
/* spends a scout on a point: 1 scouted now, 2 was scouted already, 0 no scout left, -1 not possible; after gar_ensure */
static int gar_scout(const uint8_t *ses, const uint8_t *p)
{
    const MsString *pn = (const MsString *)(p + P_NAME);
    if (gar_scouted(ms_cstr(pn), pn->size)) return 2;
    if (!gar_scouts_left(ses)) return 0;
    int own = gar_turn_left(ses) > 0;                           /* the turn's own scouts go first, then the bank */
    if (!gar_mark(ms_cstr(pn), pn->size)) return -1;
    if (own) {
        int games = *(const int32_t *)(ses + S_GAMES);
        if (g_gs.turn != games) { g_gs.turn = games; g_gs.used = 0; }
        g_gs.used++;
    } else g_gs.bank--;
    if (!gar_save() && cfg_log) logf_("garrisons: the store file could not be written: this scouting is forgotten when the game closes");
    return 1;
}

/* battle end: scouts for a won battle on an airfield point (reward 0), attack or defence. A played-games count pays
   out once, so the same battle fought again from an older save earns nothing. Returns the scouts banked. */
static int gar_award(const uint8_t *ses, int won, int games, int reward, const char *pt)
{
    if (cfg_airscouts <= 0 || cfg_scouts < 0 || !gar_ensure(ses)) return 0;
    if (!won || reward != 0) {                                  /* 0.35: this turn's battle was won on an airfield before, and that win is undone */
        for (int i = 0; i < g_gs.nearn; i++) {
            if (g_gs.earn[i] != games) continue;
            if (g_gs.bank < cfg_airscouts) break;               /* spent already: stays paid, or each round would give a new one */
            memmove(g_gs.earn + i, g_gs.earn + i + 1, sizeof(int) * (size_t)(g_gs.nearn - i - 1)); g_gs.nearn--;
            g_gs.bank -= cfg_airscouts;
            gar_save();
            if (cfg_log) logf_("battle %d: turn %d was fought again without its airfield win: that scout is taken back, %d in the bank", g_battles, games, g_gs.bank);
            break;
        }
        return 0;
    }
    for (int i = 0; i < g_gs.nearn; i++)
        if (g_gs.earn[i] == games) {
            if (cfg_log) logf_("battle %d: airfield %s won again at turn %d: its scouts were banked before, nothing added", g_battles, pt, games);
            return 0;
        }
    if (g_gs.nearn >= MAX_EARN) { memmove(g_gs.earn, g_gs.earn + 1, sizeof(int) * (MAX_EARN - 1)); g_gs.nearn = MAX_EARN - 1; }
    g_gs.earn[g_gs.nearn++] = games;
    int add = gar_bank_add(cfg_airscouts);
    int saved = gar_save();
    if (cfg_log) logf_("battle %d: airfield %s won: +%d scout(s) banked, %d in the bank%s", g_battles, pt, add, g_gs.bank,
                       saved || !g_gs.file[0] ? "" : " | the store file could not be written");
    return add;
}

/* after the engine's risk / reward roll: the user attacks -> the risk of every enemy point he can attack is its
   garrison's strength. Returns the number of points written. `again` = a later check (the map screen is about to
   be shown): logged only when a risk had to be corrected. */
static int gar_apply_risk(uint8_t *ses, int again)
{
    uint8_t *b, *e; int n = 0, changed = 0;
    char line[700] = "";
    if (!ses[S_ATTACK] || !gar_ensure(ses) || !ses_points(ses, &b, &e)) return 0;
    for (; b < e; b += P_SIZE) {
        if (!b[P_AVAIL] || !pt_enemy(b)) continue;
        const MsString *pn = (const MsString *)(b + P_NAME);
        Gar g; gar_of(b, &g);
        changed += *(int32_t *)(b + P_RISK) != g.str - 1;
        *(int32_t *)(b + P_RISK) = g.str - 1;
        size_t k = strlen(line);
        if (k + pn->size + 40 < sizeof line)
            snprintf(line + k, sizeof line - k, "%s%.*s doctrine %d force %d+%d strength %d%s", n ? ", " : "", (int)pn->size, ms_cstr(pn),
                     g.doc, g.prim, g.sec, g.str, gar_scouted(ms_cstr(pn), pn->size) ? " (scouted)" : "");
        n++;
    }
    if (cfg_log && n && (!again || changed))
        logf_("garrisons: %d point(s) can be attacked%s | %s", n, again ? " (risk corrected before the map is shown: the campaign key changed since the load)" : "", line);
    return n;
}

/* 0.12: a point's reward, fixed by the campaign's key and the point's name (engine: 0 airfield, 1 ammodepot, 2 bonus,
   3 factory, 4 research); after gar_ensure */
static int rw_of(const uint8_t *p)
{
    const MsString *pn = (const MsString *)(p + P_NAME);
    return wpick(cfg_rww, 5, mix64(g_gs.key ^ mix64(0x5245574152ull ^ h64(FNV0, ms_cstr(pn), pn->size))));
}
/* 0.19: a world's battle condition, fixed by the campaign's key and the world's name: 0 none, 1 fortified, 2 supply
   cache (0 once the user has won a battle there). Never on a headquarters. After gar_ensure. */
enum { CD_NONE = 0, CD_FORT = 1, CD_CACHE = 2, CD_RELIC = 3, CD_AMMO = 4 };
/* 0.24: the relic of a world (a unit set entry of the user's army pool), fixed by the campaign's key and the world's
   name; NULL = none. Its own roll: the worlds' other conditions stay as they were. Never on a headquarters. */
/* 0.24c: the pool in use = the user's primary regiment, counted as GEM DefDoctrine counts it: every unlocked research
   row that hangs under prog_*_<tag>_doctrine (by its own name or through its requirements; under two: none) adds
   its cost to <tag>; most points, then most rows, then the ini order. No regiment row researched: Pool_<army>.
   Own walk and arrays: g_rn is left alone. Tags that are army names (ig tg sm csm) are not regiments. */
static uint8_t *g_dn[MAX_RES];
static int8_t g_dd[MAX_RES];
static int g_ndn;
static int rl_is_army(const char *t) { return !strcmp(t, "ig") || !strcmp(t, "tg") || !strcmp(t, "sm") || !strcmp(t, "csm"); }
static int rl_name_reg(const char *n, size_t len)
{
    if (len < 6 || _strnicmp(n, "prog_", 5)) return -1;
    for (int i = 0; i < cfg_nrpool; i++) {
        if (rl_is_army(cfg_rpool[i].army)) continue;
        char suf[40]; int sl = snprintf(suf, sizeof suf, "_%s_doctrine", cfg_rpool[i].army);
        if (sl > 0 && len > (size_t)sl && !_strnicmp(n + len - sl, suf, (size_t)sl)) return i;
    }
    return -1;
}
static int rl_dfind(const char *n, size_t len)
{
    for (int i = 0; i < g_ndn; i++) {
        const MsString *k = (const MsString *)(g_dn[i] + RN_KEY);
        if (k->size == len && !_strnicmp(ms_cstr(k), n, len)) return i;
    }
    return -1;
}
static int rl_reg_of(int i, int depth)
{
    if (g_dd[i] != -2) return g_dd[i] < 0 ? -1 : g_dd[i];
    const MsString *k = (const MsString *)(g_dn[i] + RN_KEY);
    int d = rl_name_reg(ms_cstr(k), k->size);
    if (d < 0 && depth < 24) {
        g_dd[i] = -3;
        const uint8_t *b = *(uint8_t *const *)(g_dn[i] + RN_REQ), *e = *(uint8_t *const *)(g_dn[i] + RN_REQ + 8);
        if (b && e >= b && (size_t)(e - b) <= 64 * sizeof(MsString) && (size_t)(e - b) % sizeof(MsString) == 0)
            for (; b < e; b += sizeof(MsString)) {
                const MsString *rq = (const MsString *)b;
                if (!ms_ok(rq) || !rq->size) continue;
                int j = rl_dfind(ms_cstr(rq), rq->size);
                int x = j < 0 ? -1 : rl_reg_of(j, depth + 1);
                if (x < 0) continue;
                if (d < 0) d = x;
                else if (d != x) { d = -1; break; }
            }
    }
    g_dd[i] = (int8_t)(d < 0 ? -1 : d);
    return g_dd[i];
}
static const char *rl_tag(void)
{
    if (g_rl_tagok) return g_rl_tag;
    snprintf(g_rl_tag, sizeof g_rl_tag, "%s", g_gs.uarmy);
    uint8_t *res = f_research ? f_research() : NULL;
    uint8_t *head = res ? *(uint8_t **)(res + R_HEAD) : NULL;
    if (!head) return g_rl_tag;                                 /* not cached: looked up again once there is research */
    float pts[MAX_RPOOL] = {0}; int cnt[MAX_RPOOL] = {0};
    uint8_t *stack[128], *root = *(uint8_t **)(head + 8);
    int sp = 0, seen = 0;
    g_ndn = 0;
    if (root && !root[0x19]) stack[sp++] = root;
    while (sp && g_ndn < MAX_RES && seen < 4 * MAX_RES) {
        uint8_t *nd = stack[--sp]; seen++;
        if (ms_ok((const MsString *)(nd + RN_KEY))) { g_dd[g_ndn] = -2; g_dn[g_ndn++] = nd; }
        uint8_t *l = *(uint8_t **)nd, *r = *(uint8_t **)(nd + 0x10);
        if (l && !l[0x19] && sp < 126) stack[sp++] = l;
        if (r && !r[0x19] && sp < 126) stack[sp++] = r;
    }
    for (int i = 0; i < g_ndn; i++) {
        if (!g_dn[i][RN_UNLOCK]) continue;
        int d = rl_reg_of(i, 0);
        if (d < 0) continue;
        float c = *(const float *)(g_dn[i] + RN_COST);
        if (c >= 0 && c < 1000) pts[d] += c;
        cnt[d]++;
    }
    int best = -1;
    for (int i = 0; i < cfg_nrpool; i++) {
        if (!cnt[i]) continue;
        if (best < 0 || pts[i] > pts[best] || (pts[i] == pts[best] && cnt[i] > cnt[best])) best = i;
    }
    if (best >= 0) snprintf(g_rl_tag, sizeof g_rl_tag, "%s", cfg_rpool[best].army);
    if (cfg_log) {
        char ln[400]; int k = 0; ln[0] = 0;
        for (int i = 0; i < cfg_nrpool && k < (int)sizeof ln - 40; i++)
            if (cnt[i]) k += snprintf(ln + k, sizeof ln - k, "%s%s %g pts / %d rows", k ? ", " : "", cfg_rpool[i].army, pts[i], cnt[i]);
        static char last[440];                                  /* 0.24d: only when it changes (it ran at every campaign call) */
        char all[440];
        snprintf(all, sizeof all, "%s|%s|%s", best >= 0 ? cfg_rpool[best].army : "none", g_rl_tag, k ? ln : "no regiment row");
        if (strcmp(all, last)) {
            snprintf(last, sizeof last, "%s", all);
            logf_("relics: regiment %s (pool Pool_%s) | researched: %s", best >= 0 ? cfg_rpool[best].army : "none", g_rl_tag, k ? ln : "no regiment row");
        }
    }
    g_rl_tagok = 1;
    return g_rl_tag;
}
/* 0.33: newest first, in half-percent units. Normalize the prefix until the eighth unlock.
   The last two unlocks redistribute only the oldest five percent. */
static int rl_choose(uint64_t roll, int m)
{
    static const int weights[3][10] = {
        {60,46,34,24,16,10,6,4,0,0},
        {60,46,34,24,16,10,5,3,2,0},
        {60,46,34,24,16,10,4,3,2,1}
    };
    if (m <= 1) return 0;
    if (m > 10) return (int)(roll % (uint64_t)m);
    const int *w = weights[m <= 8 ? 0 : m - 8];
    int total = 0;
    for (int i = 0; i < m; i++) total += w[i];
    int pick = (int)(roll % (uint64_t)total);
    for (int i = 0; i < m; i++) {
        if (pick < w[i]) return m - 1 - i;
        pick -= w[i];
    }
    return 0;
}
static const char *rl_at(const char *nm, size_t n, int games)
{
    if (!cfg_relic || cfg_rl_chance <= 0 || !rl_site(nm, n) || !g_gs.uarmy[0]) return NULL;
    uint64_t r = rl_seeded_roll(nm, n);
    if ((int)(r % 100) >= cfg_rl_chance) return NULL;
    int pi = -1;
    const char *tag = rl_tag();
    for (int i = 0; i < cfg_nrpool; i++) if (!strcmp(cfg_rpool[i].army, tag)) { pi = i; break; }
    if (pi < 0 || !cfg_rpool[pi].n) return NULL;
    int ok[MAX_RENT], m = 0;                                    /* 0.24b: only entries open by the played games (entry@N) */
    for (int j = 0; j < cfg_rpool[pi].n; j++) if (games >= cfg_rpool[pi].g[j]) ok[m++] = j;
    if (!m) return NULL;
    if (cfg_rpool[pi].mod) {                                    /* 0.41-g1: a mod file's pool: every entry by its own chance */
        uint64_t tot = 0, pick;
        for (int j = 0; j < m; j++) tot += (uint64_t)cfg_rpool[pi].w[ok[j]];
        if (!tot) return NULL;
        pick = (r >> 16) % tot;
        for (int j = 0; j < m; j++) {
            if (pick < (uint64_t)cfg_rpool[pi].w[ok[j]]) return cfg_rpool[pi].e[ok[j]];
            pick -= (uint64_t)cfg_rpool[pi].w[ok[j]];
        }
        return cfg_rpool[pi].e[ok[m - 1]];
    }
    /* Only the six Guard regiments use the new, chronological reward tables. */
    if (strcmp(tag, "cad") && strcmp(tag, "dk") && strcmp(tag, "ely") &&
        strcmp(tag, "sl") && strcmp(tag, "bp") && strcmp(tag, "dg"))
        return cfg_rpool[pi].e[ok[(r >> 16) % (uint64_t)m]];
    return cfg_rpool[pi].e[ok[rl_choose(r >> 16, m)]];
}
static const char *rl_raw(const char *nm, size_t n) { return rl_at(nm, n, g_gs_games); }
/* 0.28: an older save of the campaign is open: what was won in its later battles has not happened there. Such a relic or cache
   is open again (the save has neither the research row nor the manpower); the store keeps the entry until a battle is fought from
   the older save (later_drop), so looking into an old save costs the newest one nothing. */
static int later(int games) { return games > g_gs_games; }
static void later_drop(const uint8_t *ses, int games)
{
    if (!gar_ensure(ses)) return;
    int k = 0, c = 0;
    for (int i = 0; i < g_gs.nrl; i++) if (g_gs.rl[i].games <= games) { if (k != i) g_gs.rl[k] = g_gs.rl[i]; k++; }
    for (int i = 0; i < g_gs.ncu; i++) if (g_gs.cug[i] <= games) { if (c != i) { memmove(g_gs.cu[c], g_gs.cu[i], SC_NAME); g_gs.cug[c] = g_gs.cug[i]; } c++; }
    /* 0.35: an attack turn holds the plan of the turn after it: that one stays */
    int d = hist_cut(g_gs.ih, &g_gs.nih, games + 1) + hist_cut(g_gs.sh, &g_gs.nsh, games);
    if (g_inv_tmp && g_gs.inv_games == games + 1) { hist_put(g_gs.ih, &g_gs.nih, g_gs.inv_games, g_gs.inv_t, g_gs.inv_s); d++; }
    g_inv_tmp = 0;
    if (g_gs.inv_t[0] && g_gs.inv_games > games + 1) { g_gs.inv_games = -1; g_gs.inv_t[0] = g_gs.inv_s[0] = 0; d++; }
    if (g_gs.st_pt[0] && g_gs.st_start > games) { g_gs.st_start = -1; g_gs.st_pt[0] = 0; d++; }
    if (k == g_gs.nrl && c == g_gs.ncu) { if (d) gar_save(); return; }
    if (cfg_log) logf_("battle at turn %d, an older save played on: %d relic(s) and %d supply cache(s) of later turns are open again", games, g_gs.nrl - k, g_gs.ncu - c);
    g_gs.nrl = k; g_gs.ncu = c;
    gar_save();
}
static int rl_find(const char *nm, size_t n)
{
    for (int i = 0; i < g_gs.nrl; i++) if (!later(g_gs.rl[i].games) && strlen(g_gs.rl[i].pt) == n && !memcmp(g_gs.rl[i].pt, nm, n)) return i;
    return -1;
}
static int cd_raw(const char *nm, size_t n)
{
    if (n && !(n >= 3 && !memcmp(nm, "hq_", 3)) && rl_raw(nm, n)) return CD_RELIC;
    if (!cfg_cond || !n || (n >= 3 && !memcmp(nm, "hq_", 3))) return CD_NONE;
    uint64_t r = mix64(g_gs.key ^ mix64(0x434F4E44ull ^ h64(FNV0, nm, n)));
    int d = (int)(r % 100);
    if (d >= cfg_cd_chance) return d < cfg_cd_chance + cfg_ammoch ? CD_AMMO : CD_NONE;   /* 0.37 */
    if (cfg_cdw[0] <= 0 && cfg_cdw[1] <= 0) return CD_NONE;
    return 1 + wpick(cfg_cdw, 2, r >> 16);
}
static int cd_taken(const char *nm, size_t n)
{
    for (int i = 0; i < g_gs.ncu; i++) if (!later(g_gs.cug[i]) && strlen(g_gs.cu[i]) == n && !memcmp(g_gs.cu[i], nm, n)) return 1;
    return 0;
}
static int cd_of(const char *nm, size_t n)
{
    int c = cd_raw(nm, n);
    if (c == CD_RELIC) return rl_find(nm, n) >= 0 ? CD_NONE : c;           /* 0.24: claimed */
    return (c == CD_CACHE || c == CD_AMMO) && cd_taken(nm, n) ? CD_NONE : c;
}
__attribute__((unused)) static int cd_of_pt(const uint8_t *p)
{
    const MsString *pn = (const MsString *)(p + P_NAME);
    return ms_ok(pn) ? cd_of(ms_cstr(pn), pn->size) : CD_NONE;
}
/* 0.19 (Alex, Dec 11 2026: "only when scouted"): the map shows a condition on the user's own worlds and on scouted enemy
   worlds; the battle uses it either way */
static int cd_shown(const uint8_t *p)
{
    const MsString *pn = (const MsString *)(p + P_NAME);
    if (!ms_ok(pn)) return CD_NONE;
    if (pt_enemy(p) && !gar_scouted(ms_cstr(pn), pn->size)) return CD_NONE;
    return cd_of(ms_cstr(pn), pn->size);
}
/* 0.36: a payout that grows from a to b over `span` played battles, steps of 50 */
static int cache_ramp(int a, int b, double games, double span)
{
    if (games <= 0 || a == b) return a;
    if (games >= span) return b;
    return (int)((a + (b - a) * games / span) / 50.0 + 0.5) * 50;
}
static int cache_mp(int games) { return cache_ramp(cfg_cachemp, cfg_cachelate, games, cfg_cachegame); }
static int cache_ap(int games)                                  /* 0.37; 0.38: through AmmoAPMid at half way */
{
    double h = cfg_cachegame / 2.0;
    return games < h ? cache_ramp(cfg_ammoap, cfg_ammomid, games, h) : cache_ramp(cfg_ammomid, cfg_ammolate, games - h, h);
}
/* at the battle's end: a won battle on a world with a supply cache pays once; games = played before it; returns what it paid */
static int cd_award(uint8_t *ses, int won, int cond, const char *pt, int games)
{
    size_t n = strlen(pt);
    int ammo = cond == CD_AMMO;
    if ((cond != CD_CACHE && !ammo) || !n || n >= SC_NAME || !gar_ensure(ses) || cd_taken(pt, n)) return 0;
    if (!won) {
        if (cfg_log) logf_("battle %d: %s cache on %s: the battle was lost, the cache stays", g_battles, ammo ? "ammo" : "supply", pt);
        return 0;
    }
    float *r = (float *)(ses + S_RES);
    int pay = ammo ? cache_ap(games) : cache_mp(games);
    r += ammo ? 2 : 0;                                          /* mp sp ap rp */
    r[0] += (float)pay;
    if (g_gs.ncu < MAX_PTS) { g_gs.cug[g_gs.ncu] = *(const int32_t *)(ses + S_GAMES); strcpy(g_gs.cu[g_gs.ncu++], pt); }
    int saved = gar_save();
    if (cfg_log) logf_("battle %d: %s cache on %s taken: +%d %s, now %d%s", g_battles, ammo ? "ammo" : "supply", pt, pay, ammo ? "ammo" : "manpower", f2i(r[0]),
                       saved || !g_gs.file[0] ? "" : " | the store file could not be written (the cache would pay again)");
    return pay;
}
/* 0.24: unlocks the research row of a unit set entry (also tried as "<entry>(<army>)"); 1 unlocked now, 2 was unlocked,
   0 no such row, -1 the session's list looks wrong */
static int rl_unlock(uint8_t *ses, const char *e, char *row, size_t rcap)
{
    int n = collect_research();
    char alt[RL_NAME + 16];
    snprintf(alt, sizeof alt, "%s(%s)", e, g_gs.uarmy);
    for (int pass = 0; pass < 2; pass++) {
        const char *want = pass ? alt : e;
        size_t wn = strlen(want);
        for (int i = 0; i < n; i++) {
            const MsString *k = (const MsString *)(g_rn[i] + RN_KEY);
            if (k->size != wn || memcmp(ms_cstr(k), want, wn)) continue;
            snprintf(row, rcap, "%s", want);
            int at = list_find(ses, want, wn);
            if (at == -2) return -1;
            if (at < 0) { MsString s; ms_set(&s, want); f_add(ses, &s); }
            g_rn[i][RN_UNLOCK] = 1;
            return at < 0 ? 1 : 2;
        }
    }
    row[0] = 0;
    return 0;
}
/* 0.24: at the battle's end: the first won battle on a relic world claims it: its research row is unlocked (Unlock=1) and
   one free squad waits for the next map screen (Grant=1). Returns 1 when claimed. */
static int rl_award(uint8_t *ses, int won, int cond, const char *pt, int games, const char *e)   /* 0.27: e = the unit as it stood in the battle */
{
    size_t n = strlen(pt);
    if (cond != CD_RELIC || !n || n >= SC_NAME || !gar_ensure(ses) || rl_find(pt, n) >= 0) return 0;
    if (!e || !e[0]) return 0;
    if (!won) {
        if (cfg_log) logf_("battle %d: relic %s on %s: the battle was lost, the relic stays", g_battles, e, pt);
        return 0;
    }
    char row[RL_NAME + 16] = "";
    if (g_gs.nrl >= MAX_RL) { if (cfg_log) logf_("battle %d: relic %s on %s: the store holds %d relics already, NOT claimed", g_battles, e, pt, MAX_RL); return 0; }
    int u = cfg_rl_unlock ? rl_unlock(ses, e, row, sizeof row) : -2;
    int k = g_gs.nrl++;
    memset(&g_gs.rl[k], 0, sizeof g_gs.rl[k]);
    strcpy(g_gs.rl[k].pt, pt); snprintf(g_gs.rl[k].e, RL_NAME, "%s", e);
    g_gs.rl[k].games = games; g_gs.rl[k].given = cfg_rl_grant ? 0 : 2;     /* 0 waits for the map, 1 given, 2 not to give, 3 failed, 4 sold (0.27) */
    int saved = gar_save();
    if (cfg_log)
        logf_("battle %d: relic %s on %s CLAIMED | research: %s%s | free squad: %s%s", g_battles, e, pt,
              u == 1 ? "unlocked " : u == 2 ? "was unlocked already: " : u == 0 ? "no research row of that name" : u == -1 ? "the session's research list looks wrong, NOT unlocked" : "Unlock=0",
              u > 0 ? row : "", cfg_rl_grant ? "given on the next map screen" : "Grant=0",
              saved || !g_gs.file[0] ? "" : " | the store file could not be written (the relic could be claimed again)");
    return 1;
}

/* 0.40: the map loads before the army and regiment. Keep only names of actual b -> a
   handovers until the army page is ready. No engine pointers survive the load. */
static struct { uint64_t key; int games, n; char pt[MAX_PTS][SC_NAME]; } g_rl_cut;
static void rl_cut_claim(uint8_t *ses)
{
    if (!g_rl_cut.n || !cfg_relic || g_garRo || g_gs.locked ||
        g_rl_cut.key != g_gs.key || g_rl_cut.games != g_gs_games) return;
    int count = g_rl_cut.n, games = g_rl_cut.games;
    g_rl_cut.n = 0;
    /* Choose the entire batch before its first research unlock can change the regiment. */
    const char *units[MAX_PTS] = { 0 };
    for (int i = 0; i < count; i++) {
        MsString id; ms_set(&id, g_rl_cut.pt[i]);
        uint8_t *p = point_of(ses, &id);
        if (!p) continue;
        const MsString *o = (const MsString *)(p + P_OWNER + NAME_STR);
        if (ms_ok(o) && o->size == 1 && ms_cstr(o)[0] == 'a')
            units[i] = rl_at(g_rl_cut.pt[i], id.size, games - 1);
    }
    for (int i = 0; i < count; i++) {
        if (!units[i]) continue;
        const char *pt = g_rl_cut.pt[i];
        int k = rl_find(pt, strlen(pt));
        if (k >= 0) {
            /* The same post-battle save can predate the transfer and its research unlock.
               Restore that row only. The normal grant code checks the loaded squads. */
            if (cfg_rl_unlock && g_gs.rl[k].games == games) {
                char row[RL_NAME + 16];
                rl_unlock(ses, g_gs.rl[k].e, row, sizeof row);
            }
            continue;
        }
        /* Merely inspecting a pre-transfer save must not append a second claim to a newer campaign. */
        int future = 0;
        for (int j = 0; j < g_gs.nrl; j++)
            if (later(g_gs.rl[j].games) && !strcmp(g_gs.rl[j].pt, pt)) { future = 1; break; }
        if (!future && rl_award(ses, 1, CD_RELIC, pt, games, units[i]) && cfg_log)
            logf_("map: cutoff STC %s on %s, turn %d", units[i], pt, games);
    }
}

/* after the engine's risk / reward roll (rng % 5 at every load): every point that can be fought over gets its fixed
   reward. Returns the points written. `again` = a later check (the map is about to be shown). */
static int rw_apply(uint8_t *ses, int again)
{
    static const char *const NM[5] = { "airfield", "ammodepot", "bonus", "factory", "research" };
    uint8_t *b, *e; int n = 0, changed = 0;
    char line[600] = "";
    if (!cfg_fixrw || !gar_ensure(ses) || !ses_points(ses, &b, &e)) return 0;
    for (; b < e; b += P_SIZE) {
        const MsString *pn = (const MsString *)(b + P_NAME);
        int32_t *rw = (int32_t *)(b + P_REWARD);
        if (!b[P_AVAIL] || *rw < 0 || *rw > 4 || !ms_ok(pn) || !pn->size) continue;
        int w = rw_of(b);
        changed += *rw != w; *rw = w;
        size_t k = strlen(line);
        if (k + pn->size + 16 < sizeof line) snprintf(line + k, sizeof line - k, "%s%.*s %s", n ? ", " : "", (int)pn->size, ms_cstr(pn), NM[w]);
        n++;
    }
    if (cfg_log && n && (!again || changed))
        logf_("rewards: %d point(s) can be fought over, %d differed from the engine's roll%s | %s", n, changed,
              again ? " (corrected before the map is shown: the campaign key changed since the load)" : "", line);
    return n;
}

/* GEM DefDoctrine asks this when it places the defenders: the doctrine id of the garrison the user is attacking,
   0 = none (the user defends, garrisons off, no list for the enemy army). session NULL = the running battle's. */
__declspec(dllexport) int cl_garrison_doctrine(const uint8_t *session)
{
    const uint8_t *ses = session ? session : live_ses();
    if (!cfg_enabled || !cfg_gar || !g_gar_on || !ses || !ses[S_ATTACK]) return 0;
    const MsString *sel = (const MsString *)(ses + S_POINT);
    if (!ms_ok(sel) || !sel->size || !gar_ensure(ses)) return 0;
    const uint8_t *p = NULL; uint8_t *b, *e;
    if (!ses_points(ses, &b, &e)) return 0;
    for (; b < e && !p; b += P_SIZE) {
        const MsString *pn = (const MsString *)(b + P_NAME);
        if (ms_ok(pn) && pn->size == sel->size && !memcmp(ms_cstr(pn), ms_cstr(sel), sel->size)) p = b;
    }
    if (!p) return 0;
    Gar g; gar_of(p, &g);
    return g.doc;
}

/* ---------------------------------------------------------------- 0.7: world types, names, the battle record */
typedef void (*NameCtorFn)(void *self, const MsString *text);
typedef void (*NameAssignFn)(void *dst, const void *src);
typedef void (*NameDtorFn)(void *self);
static NameCtorFn   f_nameCtor;                                 /* the engine's name object: built from a std::string, */
static NameAssignFn f_nameAssign;                               /* assigned to another, destroyed (never copied by hand: */
static NameDtorFn   f_nameDtor;                                 /* it points into itself) */
static uint8_t     *g_site_deal;                                /* E8 in the campaign generator: the map dealer */
static MapFn        f_deal, orig_deal;
static uint64_t     g_seed_fix;                                 /* the offline test: a fixed seed */

/* a point's world type: its landscape name in lower case; 0 = none, or not a plain word */
static int land_of(const uint8_t *p, char *out, size_t cap)
{
    const MsString *s = (const MsString *)(p + P_LAND + NAME_STR);
    out[0] = 0;
    if (!ms_ok(s) || !s->size || s->size >= cap) return 0;
    for (size_t i = 0; i < s->size; i++) {
        char c = ms_cstr(s)[i];
        if (!isalnum((unsigned char)c) && c != '_') { out[0] = 0; return 0; }
        out[i] = (char)tolower((unsigned char)c);
    }
    out[s->size] = 0;
    return 1;
}
/* 1, 2, 3 ... in the order of the ini's Types (agri, forge, hive); 0 = another word */
static int wt_id(const char *type)
{
    for (int i = 0; i < cfg_nwt; i++) if (!strcmp(cfg_wt[i].type, type)) return i + 1;
    return 0;
}
static void name_set(uint8_t *obj, const char *text)
{
    __attribute__((aligned(16))) uint8_t tmp[0x80];
    MsString s; ms_set(&s, text);
    memset(tmp, 0, sizeof tmp);
    f_nameCtor(tmp, &s); f_nameAssign(obj, tmp); f_nameDtor(tmp);
}
static uint64_t world_seed(const uint8_t *ses)
{
    if (g_seed_fix) return g_seed_fix;
    LARGE_INTEGER q; q.QuadPart = 0; QueryPerformanceCounter(&q);
    return mix64((uint64_t)q.QuadPart ^ ((uint64_t)GetTickCount64() << 20) ^ ((uint64_t)GetCurrentProcessId() << 44) ^ *(const uint32_t *)(ses + S_RNG));
}
/* the [Worlds] system list whose points are exactly these n points; grp[i] = the system of point i; -1 = none */
static int wg_pick(const uint8_t *b, int n, int *grp)
{
    for (int d = 0; d < N_DUR; d++) {
        if (cfg_nwm[d] != n || cfg_ngrp[d] < 1) continue;
        int all = 1;
        for (int i = 0; i < n && all; i++) {
            const MsString *pn = (const MsString *)(b + (size_t)i * P_SIZE + P_NAME);
            int k = -1;
            for (int j = 0; j < n && k < 0; j++)
                if (strlen(cfg_wm[d][j].pt) == pn->size && !memcmp(cfg_wm[d][j].pt, ms_cstr(pn), pn->size)) k = j;
            if (k < 0) all = 0; else grp[i] = cfg_wm[d][k].g;
        }
        if (all) return d;
    }
    return -1;
}
/* one world type a system, at random: no type on more worlds than it has maps, and every type on the map when there
   are systems enough. type[g] = index into cfg_wt. Returns the try that fitted, 0 = none of 4000 did. */
static int wg_roll(const int *size, int ng, uint64_t seed, int *type)
{
    int ti[MAX_WTYPE], nt = 0;
    for (int i = 0; i < cfg_nwt; i++) if (cfg_wt[i].supply > 0) ti[nt++] = i;
    if (!nt || ng < 1 || ng > MAX_WGRP) return 0;
    for (int tr = 0; tr < 4000; tr++) {
        int cnt[MAX_WTYPE] = { 0 }, fits = 1, used = 0;
        for (int g = 0; g < ng; g++) {
            seed = mix64(seed + (uint64_t)g);
            type[g] = ti[(seed >> 16) % (uint64_t)nt];
            cnt[type[g]] += size[g];
        }
        for (int k = 0; k < nt; k++) { fits &= cnt[ti[k]] <= cfg_wt[ti[k]].supply; used += cnt[ti[k]] > 0; }
        if (fits && used == (ng < nt ? ng : nt)) return tr + 1;
    }
    return 0;
}
/* a new campaign, its points built and no map dealt yet: one world type per system */
static void world_shuffle(uint8_t *ses)
{
    uint8_t *b, *e;
    int grp[MAX_PTS], size[MAX_WGRP] = { 0 }, type[MAX_WGRP], cnt[MAX_WTYPE] = { 0 }, changed = 0;
    if (!f_nameCtor || !f_nameAssign || !f_nameDtor || !ses_points(ses, &b, &e)) return;
    int n = (int)((size_t)(e - b) / P_SIZE);
    for (int i = 0; i < n; i++) {
        const uint8_t *p = b + (size_t)i * P_SIZE;
        const MsString *pn = (const MsString *)(p + P_NAME), *ls = (const MsString *)(p + P_LAND + NAME_STR);
        if (!ms_ok(pn) || !pn->size || !ms_ok(ls)) { logf_("worlds: the new campaign's points look wrong: the world types stay as map_points.set has them"); return; }
    }
    int d = wg_pick(b, n, grp);
    if (d < 0) {
        if (cfg_log) logf_("worlds: no [Worlds] system list names exactly this new campaign's %d points: the world types stay as map_points.set has them", n);
        return;
    }
    for (int i = 0; i < n; i++) size[grp[i]]++;
    int tries = wg_roll(size, cfg_ngrp[d], world_seed(ses), type);
    if (!tries) {
        logf_("worlds: no layout of the %d systems of '%s' fits the maps per world type (Types=): the world types stay as map_points.set has them", cfg_ngrp[d], DUR_NAME[d]);
        return;
    }
    for (int i = 0; i < n; i++) {
        uint8_t *p = b + (size_t)i * P_SIZE;
        const WType *t = &cfg_wt[type[grp[i]]];
        char cur[16];
        cnt[type[grp[i]]]++;
        if (land_of(p, cur, sizeof cur) && !strcmp(cur, t->type)) continue;
        name_set(p + P_LAND, t->type); changed++;
    }
    if (cfg_log) {
        char line[200]; size_t k = 0; line[0] = 0;
        for (int i = 0; i < cfg_nwt && k < sizeof line - 40; i++)
            k += (size_t)snprintf(line + k, sizeof line - k, "%s%s %d of %d", i ? ", " : "", cfg_wt[i].type, cnt[i], cfg_wt[i].supply);
        logf_("worlds: new campaign, %d points in the %d systems of '%s': a world type drawn per system (try %d), %d point(s) changed | worlds of maps: %s",
              n, cfg_ngrp[d], DUR_NAME[d], tries, changed, line);
    }
}
/* the campaign generator's call of the map dealer */
static void hk_deal(uint8_t *ses)
{
    if (cfg_enabled && cfg_shuffle && ses) world_shuffle(ses);
    orig_deal(ses);
}

/* ---- names */
static const char *wn_get(const char *pt, size_t n)
{
    for (int i = 0; i < g_gs.nwn; i++) if (strlen(g_gs.wn[i].pt) == n && !memcmp(g_gs.wn[i].pt, pt, n)) return g_gs.wn[i].name;
    return NULL;
}
static int wn_used(const char *name)
{
    for (int i = 0; i < g_gs.nwn; i++) if (!_stricmp(g_gs.wn[i].name, name)) return 1;
    return 0;
}
static int wn_draw(const WType *u, uint64_t r, char *name)
{
    if (!u || !u->nname) return 0;
    int at = (int)(r % (uint64_t)u->nname);
    for (int i = 0; i < u->nname; i++) {
        const char *c = u->name[(at + i) % u->nname];
        if (!wn_used(c)) { strcpy(name, c); return 1; }
    }
    return 0;
}
/* after gar_ensure: every point of the campaign has a name. A name is drawn once, from the pool of the world's type,
   by the campaign key and the point's name, and kept in the store. Returns the names made in this call. */
static int wn_ensure(const uint8_t *ses)
{
    uint8_t *b, *e;
    if (!cfg_names || !ses_points(ses, &b, &e)) return 0;
    int n = (int)((size_t)(e - b) / P_SIZE), ord[MAX_PTS], made = 0;
    for (int i = 0; i < n; i++) {                               /* name order: the same on every machine */
        const MsString *x = (const MsString *)(b + (size_t)i * P_SIZE + P_NAME);
        if (!ms_ok(x) || !x->size || x->size >= SC_NAME) return 0;
        int j = i;
        for (; j > 0; j--) {
            const MsString *y = (const MsString *)(b + (size_t)ord[j - 1] * P_SIZE + P_NAME);
            size_t m = x->size < y->size ? x->size : y->size;
            int c = memcmp(ms_cstr(y), ms_cstr(x), m);
            if (c < 0 || (!c && y->size <= x->size)) break;
            ord[j] = ord[j - 1];
        }
        ord[j] = i;
    }
    for (int k = 0; k < n && g_gs.nwn < MAX_PTS; k++) {
        const uint8_t *p = b + (size_t)ord[k] * P_SIZE;
        const MsString *pn = (const MsString *)(p + P_NAME);
        if (wn_get(ms_cstr(pn), pn->size)) continue;
        char type[16], name[WN_LEN] = "";
        int id = land_of(p, type, sizeof type) ? wt_id(type) : 0;
        uint64_t r = mix64(g_gs.key ^ mix64(0x574E414D45ull ^ h64(FNV0, ms_cstr(pn), pn->size)));
        int got = wn_draw(id ? &cfg_wt[id - 1] : NULL, r, name);
        for (int ti = 0; ti < cfg_nwt && !got; ti++) got = wn_draw(&cfg_wt[ti], r, name);     /* its pool is used up: any pool */
        if (!got) {                                             /* no name left at all: the point's own number */
            int col = 0, row = 0; char pt[SC_NAME];
            memcpy(pt, ms_cstr(pn), pn->size); pt[pn->size] = 0;
            if (sscanf(pt, "point_%d_%d", &col, &row) == 2) snprintf(name, sizeof name, "World %d-%d", col, row);
            else snprintf(name, sizeof name, "%.20s", pt);
        }
        memcpy(g_gs.wn[g_gs.nwn].pt, ms_cstr(pn), pn->size); g_gs.wn[g_gs.nwn].pt[pn->size] = 0;
        strcpy(g_gs.wn[g_gs.nwn++].name, name);
        made++;
    }
    if (made) {
        int saved = gar_save();
        if (cfg_log) logf_("worlds: %d world name(s) drawn for this campaign, %d in all%s", made, g_gs.nwn,
                           saved ? ", kept in the store" : g_gs.file[0] ? " (the store could NOT be written)" : " (no store folder: drawn the same way again next time)");
    }
    return made;
}
/* the battle record: which world was fought over at which played-games count */
static void fo_note(const uint8_t *ses, int games, int won, const char *pt)
{
    if (!cfg_names || !pt[0] || strlen(pt) >= SC_NAME || !gar_ensure(ses)) return;
    int k = 0;
    for (int i = 0; i < g_gs.nfo; i++) if (g_gs.fo[i].games < games) g_gs.fo[k++] = g_gs.fo[i];      /* an older save was played on: its later battles are gone */
    g_gs.nfo = k;
    if (g_gs.nfo == MAX_FOUGHT) { memmove(g_gs.fo, g_gs.fo + 1, sizeof g_gs.fo[0] * (MAX_FOUGHT - 1)); g_gs.nfo--; }
    g_gs.fo[g_gs.nfo].games = games; g_gs.fo[g_gs.nfo].won = won != 0;
    strcpy(g_gs.fo[g_gs.nfo++].pt, pt);
    if (!wn_ensure(ses)) gar_save();
}

/* for other dlls: the name of a campaign world. point NULL or "" = the session's selected point (the fought world
   while a battle runs); session NULL = the running battle's. Returns the name's length, 0 = no name. */
__declspec(dllexport) int cl_world_name(const uint8_t *session, const char *point, char *out, int cap)
{
    const uint8_t *ses = session ? session : live_ses();
    if (out && cap > 0) out[0] = 0;
    if (!cfg_enabled || !cfg_names || !ses || !out || cap < 2 || !gar_ensure(ses)) return 0;
    char pt[SC_NAME];
    if (point && point[0]) { if (strlen(point) >= sizeof pt) return 0; strcpy(pt, point); }
    else {
        const MsString *sel = (const MsString *)(ses + S_POINT);
        if (!ms_ok(sel) || !sel->size || sel->size >= sizeof pt) return 0;
        memcpy(pt, ms_cstr(sel), sel->size); pt[sel->size] = 0;
    }
    wn_ensure(ses);
    const char *nm = wn_get(pt, strlen(pt));
    if (!nm) return 0;
    snprintf(out, (size_t)cap, "%s", nm);
    return (int)strlen(out);
}
/* for other dlls: the world of a fought battle of this campaign. game = the played-games count as that battle began
   (the campaign's first battle is 0), -1 = the last battle on record. *won (may be NULL): 1 = the user won it.
   Returns the name's length, 0 = no record of that battle. */
__declspec(dllexport) int cl_battle_world(const uint8_t *session, int game, char *out, int cap, int *won)
{
    const uint8_t *ses = session ? session : live_ses();
    if (out && cap > 0) out[0] = 0;
    if (!cfg_enabled || !cfg_names || !ses || !out || cap < 2 || !gar_ensure(ses)) return 0;
    int at = -1;
    for (int i = 0; i < g_gs.nfo; i++) if (game < 0 || g_gs.fo[i].games == game) at = i;
    if (at < 0) return 0;
    wn_ensure(ses);
    const char *nm = wn_get(g_gs.fo[at].pt, strlen(g_gs.fo[at].pt));
    snprintf(out, (size_t)cap, "%s", nm ? nm : g_gs.fo[at].pt);
    if (won) *won = g_gs.fo[at].won;
    return (int)strlen(out);
}

static int  sup_update(uint8_t *ses);
static void sup_of(const uint8_t *p, int *air, int *arty);
static void sup_here(const uint8_t *p, int *air, int *arty);
static void sup_where(char *out, size_t cap);

/* campaign -> battle: returns the number of unlocked entries */
/* the campaign's difficulty as a number: the session keeps its name ("normal" is the only one seen in a save) */
static int ses_difficulty(const uint8_t *ses)
{
    static const char *const names[] = { "easy", "normal", "hard", "heroic" };
    const MsString *d = (const MsString *)(ses + S_DIFFN + NAME_STR);
    if (!ms_ok(d) || !d->size) return -1;
    for (int i = 0; i < 4; i++) if (d->size == strlen(names[i]) && !_strnicmp(ms_cstr(d), names[i], d->size)) return i;
    return -1;
}
static int do_sync(uint8_t *ses, const char *why)
{
    int n = collect_research(), unlocked = 0, shown = 0, wrote = 0, sair = 0, sarty = 0, sairb = 0, sartyb = 0, son = 0;
    for (int i = 0; i < n; i++) {
        const MsString *k = (const MsString *)(g_rn[i] + RN_KEY);
        int u = g_rn[i][RN_UNLOCK] != 0;
        unlocked += u;
        if (!exported(ms_cstr(k), k->size)) continue;
        shown += u;
        const char *v = vn("has_", ms_cstr(k), k->size);
        if (var_get(v) != u) { var_set(v, u); wrote++; }
    }
    var_set(vn("research", "", 0), unlocked);
    char pt[64] = "?"; int col = -1, row = -1, risk = 0, reward = 0, mine = 0, total = 0, gon = 0, gsc = 0;
    int wtype = 0, cond = CD_NONE, inv = 0; char wname[WN_LEN] = "", wland[16] = "";
    Gar gar = { 0, 0, 0, 0 }, atk = { 0, 0, 0, 0 };
    int aon = 0;
    if (ses) {
        const float *r = (const float *)(ses + S_RES);
        var_set(vn("mp", "", 0), f2i(r[0])); var_set(vn("sp", "", 0), f2i(r[1]));
        var_set(vn("ap", "", 0), f2i(r[2])); var_set(vn("rp", "", 0), f2i(r[3]));
        var_set(vn("games", "", 0), *(int32_t *)(ses + S_GAMES));
        var_set(vn("wins", "", 0), *(int32_t *)(ses + S_WON));
        var_set(vn("user_attacks", "", 0), ses[S_ATTACK] != 0);
        var_set(vn("difficulty", "", 0), ses_difficulty(ses));
        var_set(vn("duration", "", 0), *(int32_t *)(ses + S_DUR));
        const MsString *sel = (const MsString *)(ses + S_POINT);
        if (ms_ok(sel) && sel->size && sel->size < sizeof pt) {
            memcpy(pt, ms_cstr(sel), sel->size); pt[sel->size] = 0;
            if (sscanf(pt, "point_%d_%d", &col, &row) != 2) { col = !strcmp(pt, "hq_a") ? 0 : !strcmp(pt, "hq_b") ? 99 : -1; row = col < 0 ? -1 : 0; }
            const uint8_t *p = point_of(ses, sel);
            if (p) {
                int32_t rk = *(const int32_t *)(p + P_RISK), rw = *(const int32_t *)(p + P_REWARD);
                risk = rk >= 0 && rk <= 2 ? rk + 1 : 0;         /* engine: low 0, standard 1, high 2 */
                reward = rw >= 0 && rw <= 4 ? rw + 1 : 0;       /* engine: airfield 0 .. research 4, none 5 */
            }
            if (p && cfg_gar && g_gar_on && ses[S_ATTACK] && gar_ensure(ses)) {
                gar_of(p, &gar); gon = 1; gsc = gar_scouted(pt, sel->size);     /* 0.41: made known by hk_finish */
            }
            if (p && atk_on(ses) && gar_ensure(ses)) { atk_of(ses, p, &atk); aon = 1; }      /* 0.14 */
            /* the enemy's support assets in reach of the battle, attack or defence */
            if (p && cfg_gar && g_gar_on && gar_ensure(ses) && sup_update(ses)) { sup_of(p, &sair, &sarty); sup_here(p, &sairb, &sartyb); son = 1; }
            if (p && land_of(p, wland, sizeof wland)) wtype = wt_id(wland);
            if (p && gar_ensure(ses)) cond = cd_of(pt, sel->size);                     /* 0.19 */
            if (p && !ses[S_ATTACK]) inv = inv_state(ses, pt, sel->size);              /* 0.20 */
            else if (p) inv_plan(ses);                                  /* 0.20: in case the map never planned it */
            if (p && cfg_names && gar_ensure(ses)) { wn_ensure(ses); const char *w = wn_get(pt, sel->size); if (w) strcpy(wname, w); }
        }
        var_set(vn("gar", "", 0), gon); var_set(vn("gar_doctrine", "", 0), gar.doc);
        var_set(vn("gar_primary", "", 0), gar.prim); var_set(vn("gar_secondary", "", 0), gar.sec);
        var_set(vn("gar_strength", "", 0), gar.str); var_set(vn("gar_scouted", "", 0), gsc);
        var_set(vn("sup_air", "", 0), sair); var_set(vn("sup_arty", "", 0), sarty);
        var_set(vn("sup_air_base", "", 0), sairb); var_set(vn("sup_arty_base", "", 0), sartyb);     /* 0.18 */
        var_set(vn("atk", "", 0), aon); var_set(vn("atk_doctrine", "", 0), atk.doc);
        var_set(vn("atk_primary", "", 0), atk.prim); var_set(vn("atk_secondary", "", 0), atk.sec);
        var_set(vn("atk_strength", "", 0), atk.str);
        var_set(vn("world", "", 0), wtype);
        var_set(vn("cond", "", 0), cond);                                           /* 0.19: 1 fortified, 2 supply cache */
        var_set(vn("inv", "", 0), inv);                                             /* 0.20: 1 warned invasion, 2 disrupted */
        uint8_t *b = *(uint8_t **)(ses + S_POINTS), *e = *(uint8_t **)(ses + S_POINTS + 8);
        if (b && e >= b && (size_t)(e - b) % P_SIZE == 0 && (size_t)(e - b) <= 512 * P_SIZE)
            for (; b < e; b += P_SIZE) {
                const MsString *o = (const MsString *)(b + P_OWNER + NAME_STR);
                total++;
                if (ms_ok(o) && o->size == 1 && ms_cstr(o)[0] == 'a') mine++;
            }
        var_set(vn("point_col", "", 0), col); var_set(vn("point_row", "", 0), row);
        var_set(vn("risk", "", 0), risk); var_set(vn("reward", "", 0), reward);
        var_set(vn("points_user", "", 0), mine); var_set(vn("points_total", "", 0), total);
    }
    var_set(vn("ready", "", 0), 1);
    if (cfg_log)
        logf_("battle %d: vars written (%s) | research: %d entries, %d unlocked, %d shown as %shas_*, %d vars changed | "
              "point %s (col %d row %d) risk %d reward %d | user attacks %d | points %d of %d | games %d wins %d | "
              "mp %d sp %d ap %d rp %d%s",
              g_battles, why, n, unlocked, shown, cfg_prefix, wrote, pt, col, row, risk, reward, ses ? ses[S_ATTACK] != 0 : -1, mine, total,
              ses ? *(int32_t *)(ses + S_GAMES) : -1, ses ? *(int32_t *)(ses + S_WON) : -1,
              ses ? f2i(((float *)(ses + S_RES))[0]) : -1, ses ? f2i(((float *)(ses + S_RES))[1]) : -1,
              ses ? f2i(((float *)(ses + S_RES))[2]) : -1, ses ? f2i(((float *)(ses + S_RES))[3]) : -1,
              ses ? "" : " | NO session yet: research vars only");
    if (cfg_log && ses && gon)
        logf_("battle %d: garrison of %s | doctrine %d | primary %d (1 infantry, 2 armoured, 3 mechanised, 4 air assault) | secondary %d (0 none, 1 armoured, 2 anti-tank, "
              "3 artillery, 4 anti-air, 5 air assault, 6 light vehicles) | strength %d | scouted before the battle %d", g_battles, pt, gar.doc, gar.prim, gar.sec, gar.str, gsc);
    if (cfg_log && ses && aon)
        logf_("battle %d: the enemy's attack on %s | doctrine %d | primary %d (1 infantry, 2 armoured, 3 mechanised, 4 air assault) | secondary %d (0 none, 1 armoured, 2 anti-tank, "
              "3 artillery, 4 anti-air, 5 air assault, 6 light vehicles) | strength %d (%satk, _doctrine, _primary, _secondary, _strength)", g_battles, pt, atk.doc, atk.prim, atk.sec, atk.str, cfg_prefix);
    if (cfg_log && ses && son) {
        char where[400];
        sup_where(where, sizeof where);
        logf_("battle %d: enemy support assets within %d link(s) of %s | air %d | artillery %d (cl_sup_air, cl_sup_arty) | based on it: air %d, artillery %d | %s",
              g_battles, cfg_suprange, pt, sair, sarty, sairb, sartyb, where);
    }
    if (cfg_log && ses && (wland[0] || wname[0]))
        logf_("battle %d: world %s%s%s | type %s (%sworld %d) | condition %s (%scond %d) | invasion warning %s (%sinv %d)", g_battles, pt, wname[0] ? " = " : "", wname, wland[0] ? wland : "?", cfg_prefix, wtype,
              cond == CD_FORT ? "fortified" : cond == CD_CACHE ? "supply cache" : cond == CD_AMMO ? "ammo cache" : cond == CD_RELIC ? "relic" : "none", cfg_prefix, cond,
              inv == 1 ? "for this world" : inv == 2 ? "disrupted" : "none", cfg_prefix, inv);
    return unlocked;
}

/* reads a request var and sets it back to 0; `on` = whether its condition holds */
static int take(const char *name, int on)
{
    int v = var_get(name);
    if (v) var_set(name, 0);
    return on ? v : 0;
}

/* battle -> campaign */
static void do_apply(uint8_t *ses, int won)
{
    int n = collect_research(), nu = 0, nl = 0;
    static const char *cond[3] = { "", "win_", "lose_" };
    char mid[32];
    for (int i = 0; i < n; i++) {
        const MsString *k = (const MsString *)(g_rn[i] + RN_KEY);
        const char *nm = ms_cstr(k);
        int unlock = 0, lock = 0;
        for (int c = 0; c < 3; c++) {
            int on = c == 0 || (c == 1) == (won != 0);
            snprintf(mid, sizeof mid, "%sunlock_", cond[c]); unlock |= take(vn(mid, nm, k->size), on) != 0;
            snprintf(mid, sizeof mid, "%slock_", cond[c]);   lock   |= take(vn(mid, nm, k->size), on) != 0;
        }
        if (!unlock && !lock) continue;
        int at = list_find(ses, nm, k->size);
        if (at == -2) { logf_("battle %d: the session's research list looks wrong: %.*s NOT changed", g_battles, (int)k->size, nm); continue; }
        if (lock) {                                             /* asked to lock and unlock: locked */
            if (at >= 0) list_remove(ses, at);
            g_rn[i][RN_UNLOCK] = 0; nl++;
            if (cfg_log) logf_("battle %d: research LOCKED %.*s%s", g_battles, (int)k->size, nm, at >= 0 ? "" : " (was not unlocked)");
        } else {
            if (at < 0) { char copy[208]; MsString s; memcpy(copy, nm, k->size); copy[k->size] = 0; ms_set(&s, copy); f_add(ses, &s); }
            g_rn[i][RN_UNLOCK] = 1; nu++;
            if (cfg_log) logf_("battle %d: research UNLOCKED %.*s%s", g_battles, (int)k->size, nm, at < 0 ? "" : " (was unlocked already)");
        }
    }
    static const char *rn[4] = { "mp", "sp", "ap", "rp" };
    float *r = (float *)(ses + S_RES);
    int d[4];
    for (int j = 0; j < 4; j++) {
        d[j] = 0;
        for (int c = 0; c < 3; c++) {
            int on = c == 0 || (c == 1) == (won != 0);
            snprintf(mid, sizeof mid, "%sadd_%s", cond[c], rn[j]);
            d[j] += take(vn(mid, "", 0), on);
        }
        if (d[j]) { float v = r[j] + (float)d[j]; r[j] = v < 0 ? 0 : v; }
    }
    /* scouts for the bank: cl_add_scouts, cl_win_add_scouts, cl_lose_add_scouts */
    int ds = 0;
    for (int c = 0; c < 3; c++) {
        int on = c == 0 || (c == 1) == (won != 0);
        snprintf(mid, sizeof mid, "%sadd_scouts", cond[c]);
        ds += take(vn(mid, "", 0), on);
    }
    if (ds && cfg_gar && g_gar_on && cfg_scouts >= 0 && gar_ensure(ses)) {
        int add = gar_bank_add(ds);
        gar_save();
        if (cfg_log) logf_("battle %d: scouts %+d asked by the mission -> %+d, %d in the bank", g_battles, ds, add, g_gs.bank);
    }
    if (cfg_log)
        logf_("battle %d: battle end, user %s | %d unlocked, %d locked | mp %+d sp %+d ap %+d rp %+d -> mp %d sp %d ap %d rp %d",
              g_battles, won ? "WON" : "lost", nu, nl, d[0], d[1], d[2], d[3], f2i(r[0]), f2i(r[1]), f2i(r[2]), f2i(r[3]));
}

/* ---------------------------------------------------------------- 0.24: relics, the free squad */
/* The army page's own buy (game exe 1.069 exe+0x1125B0, `bool Buy(campaign view, Multiplayer::eUnit *, stage)`, what a
   double click on a buy card ends in): checks the session's resources (view + RES = session+0x208) against the unit's
   cost, spawns the squad into the army (stage 0 = the veterans list), subtracts the cost, refreshes the page. The grant
   adds the cost first, so the squad is free; the resources are written back as they were. */
#define PTRV(o, off) (*(uint8_t **)((uint8_t *)(o) + (off)))
#define SQ_VEC  0x18                                            /* eCampaignSquads: records vector begin / end */
#define SQ_REC  0x108                                           /* record: +0 squad id, +0x70 the unit set entry */
#define SQ_UNIT 0x70

static int rl_squads(uint8_t **b, uint8_t **e)
{
    uint8_t *sq = f_squads ? f_squads() : NULL;
    if (!sq) return 0;
    *b = PTRV(sq, SQ_VEC); *e = PTRV(sq, SQ_VEC + 8);
    if (!*b || *e < *b || (size_t)(*e - *b) % SQ_REC || (size_t)(*e - *b) / SQ_REC > 4000) return 0;
    return 1;
}
static int rl_sq_has(uint32_t id)
{
    uint8_t *b, *e;
    if (!rl_squads(&b, &e)) return 0;
    for (; b < e; b += SQ_REC) if (*(uint32_t *)b == id) return 1;
    return 0;
}
static int rl_sq_unit(const void *unit)
{
    uint8_t *b, *e; int n = 0;
    if (!unit || !rl_squads(&b, &e)) return 0;
    for (; b < e; b += SQ_REC) n += PTRV(b, SQ_UNIT) == (uint8_t *)unit;
    return n;
}
/* the engine's unit by entry name, also as "<entry>(<army>)"; NULL = none */
static void *rl_unit(const char *e)
{
    if (!f_lookup || !f_nameCtor || !f_nameDtor) return NULL;
    char alt[RL_NAME + 16];
    snprintf(alt, sizeof alt, "%s(%s)", e, g_gs.uarmy);
    for (int pass = 0; pass < 2; pass++) {
        __attribute__((aligned(16))) uint8_t tag[0x80];
        MsString s; ms_set(&s, pass ? alt : e);
        memset(tag, 0, sizeof tag);
        f_nameCtor(tag, &s);
        void *u = f_lookup(tag);
        f_nameDtor(tag);
        if (u) return u;
    }
    return NULL;
}
static int rl_count(const void *unit)                           /* 0.35: the army's squads, NULL = of any unit */
{
    uint8_t *b, *e; int n = 0;
    if (!rl_squads(&b, &e)) return 0;
    for (; b < e; b += SQ_REC) n += *(uint32_t *)b != 0xFFFFFFFFu && (!unit || PTRV(b, SQ_UNIT) == (uint8_t *)unit);
    return n;
}
/* 0.35: every squad was lost in the battle: the free one waits for the first purchase, and that is paid before the page is updated. The one
   squad there = that purchase (its unit is returned): the note, and what is compared with it, are the resources from before it, without
   RP (research can be bought with no squad left). */
static float g_rl_e[4];
static int g_rl_ehas;
static int rl_near(float a, float b) { float d = a - b, t = 1.5f + 1e-5f * (a < 0 ? -a : a); return d <= t && d >= -t; }
static void *rl_first(const float *r)
{
    uint8_t *b, *e; float c[4] = { 0 };
    if (!g_rl_ehas || rl_count(NULL) != 1 || !rl_squads(&b, &e)) return NULL;
    while (b < e && *(uint32_t *)b == 0xFFFFFFFFu) b += SQ_REC;
    if (b >= e || !PTRV(b, SQ_UNIT)) return NULL;
    f_cost(c, PTRV(b, SQ_UNIT), NULL);
    for (int j = 0; j < 3; j++) if (!rl_near(g_rl_e[j] - c[j], r[j])) return NULL;
    return PTRV(b, SQ_UNIT);
}
/* was the army loaded again since the squad was given (another game process, or none of the squads there then is left)? */
static int rl_reloaded(int k)
{
    if (g_gs.rl[k].pid != (unsigned)GetCurrentProcessId()) return 1;
    if (rl_sq_has(g_gs.rl[k].sq)) return 0;
    if (!g_gs.rl[k].nw) return g_gs.rl[k].n0 > 0;               /* no witness: cannot tell, keep it given (0.35: rl_judge can) */
    for (int j = 0; j < g_gs.rl[k].nw; j++) if (rl_sq_has(g_gs.rl[k].w[j])) return 0;
    return 1;
}
/* 0.27: the given squad is gone while squads that stood beside it are still there and the army has no squad of that unit: the user
   sold or dismissed it. State 4, kept in the store, so a restart of the game no longer takes it for an older save. */
static int rl_sold(int k)
{
    int wit = 0;
    if (g_gs.rl[k].given != 1 || !g_gs.rl[k].sq || g_gs.rl[k].pid != (unsigned)GetCurrentProcessId() || rl_sq_has(g_gs.rl[k].sq)) return 0;
    for (int j = 0; j < g_gs.rl[k].nw; j++) wit |= rl_sq_has(g_gs.rl[k].w[j]);
    if (!wit) return 0;
    void *u = rl_unit(g_gs.rl[k].e);
    if (!u || rl_sq_unit(u)) return 0;
    g_gs.rl[k].given = 4;
    gar_save();
    if (cfg_log) logf_("relic %s of %s: the free squad (squad %u) was sold or dismissed: not given again", g_gs.rl[k].e, g_gs.rl[k].pt, (unsigned)g_gs.rl[k].sq);
    return 1;
}
/* 0.35: the army was loaded again at the grant's own played-games count: does it come from a save made BEFORE the grant? Only then is
   the squad given again: no more squads, none more of that unit, and the resources as noted just before the grant (a sale pays, so a
   squad sold and saved is never replaced; one whose sale was not saved is). A record without the note (an older dll): the army has no
   squad of that unit. Otherwise the squads there now are noted, so that a sale after this load is seen. Only with a loaded army. */
static int rl_judge(int k, const float *r)
{
    void *u = rl_unit(g_gs.rl[k].e);
    if (!u) return 0;
    int n = rl_count(NULL), own = rl_count(u), was = g_gs.rl[k].given, again, here, nr = 4;
    if (rl_first(r)) { n = own = 0; r = g_rl_e; nr = 3; }
    if (g_gs.rl[k].n0 > 0) {
        again = n <= g_gs.rl[k].n0 && own <= g_gs.rl[k].had;
        for (int j = 0; j < nr; j++) again &= rl_near(r[j], (float)g_gs.rl[k].r0[j]);
        here = was == 1 ? own > 0 : own > g_gs.rl[k].had;
    } else {
        if (was != 1) return 0;
        again = !own; here = 1;
    }
    if (again) {
        g_gs.rl[k].given = 0;
        if (cfg_log) logf_("relic %s of %s: the army was loaded from a save without it: given again", g_gs.rl[k].e, g_gs.rl[k].pt);
        return 1;
    }
    uint8_t *b, *e;
    if (!g_gs.rl[k].n0 && n > 0) { g_gs.rl[k].n0 = n - 1; g_gs.rl[k].had = own - 1; for (int j = 0; j < 4; j++) g_gs.rl[k].r0[j] = f2i(r[j]); }     /* an older dll's record: noted now */
    g_gs.rl[k].given = here ? 1 : 4; g_gs.rl[k].pid = (unsigned)GetCurrentProcessId(); g_gs.rl[k].sq = 0; g_gs.rl[k].nw = 0;
    if (rl_squads(&b, &e))
        for (uint8_t *q = b; q < e; q += SQ_REC) {
            uint32_t id = *(uint32_t *)q;
            if (id == 0xFFFFFFFFu) continue;
            if (PTRV(q, SQ_UNIT) == (uint8_t *)u) { if (id > g_gs.rl[k].sq) g_gs.rl[k].sq = id; }
            else if (g_gs.rl[k].nw < 4) g_gs.rl[k].w[g_gs.rl[k].nw++] = id;
        }
    gar_save();
    if (cfg_log) logf_("relic %s of %s: the army was loaded again, %s: nothing given | squads %d (%d before the grant), of that unit %d (%d), resources %d %d %d %d (%d %d %d %d)",
                       g_gs.rl[k].e, g_gs.rl[k].pt, here ? "the squad is there" : "the squad is gone and the save is newer than the grant", n, g_gs.rl[k].n0, own, g_gs.rl[k].had,
                       f2i(r[0]), f2i(r[1]), f2i(r[2]), f2i(r[3]), g_gs.rl[k].r0[0], g_gs.rl[k].r0[1], g_gs.rl[k].r0[2], g_gs.rl[k].r0[3]);
    return 0;
}
/* the campaign page, while it is open */
static void rl_watch(uint8_t *cv)
{
    if (!cfg_relic || !cfg_rl_grant || !cv || !g_buy_ses || !f_lookup || !f_squads || !gar_ensure(cv + g_buy_ses)) return;
    int games = *(int32_t *)(cv + g_buy_ses + S_GAMES);
    for (int k = 0; k < g_gs.nrl; k++) if (g_gs.rl[k].given == 1 && g_gs.rl[k].games == games) rl_sold(k);
}
static int g_rl_waitlog, g_rl_in;
/* on the campaign map, after it is shown: gives the free squad of every claimed relic not given yet; again when the
   army was loaded from a save that predates the grant (same played-games count, no squad of that unit in it).
   cv = the campaign view. Returns the squads given. */
static int rl_grant(uint8_t *cv)
{
    if (!cfg_relic || !cfg_rl_grant || !cv || !g_buy_res || !f_buy || !f_cost || !f_lookup || !f_squads || !f_nameCtor || !f_nameDtor) return 0;
    uint8_t *ses = cv + g_buy_ses;
    if (!gar_ensure(ses)) return 0;
    int games = *(int32_t *)(ses + S_GAMES), due = 0;
    float *r = (float *)(cv + g_buy_res);
    uint8_t *b, *e;
    int army = rl_squads(&b, &e) && b != e;                         /* 0.35: the army arrives after the session. Until then nothing can be said about
                                                                       its squads: every load took a given squad for missing and gave a second one */
    if (army) rl_cut_claim(ses);
    for (int k = 0; k < g_gs.nrl; k++) {
        if (later(g_gs.rl[k].games)) continue;                      /* 0.28 */
        if (g_gs.rl[k].given == 0) { due++; continue; }
        if (!army || (g_gs.rl[k].given != 1 && g_gs.rl[k].given != 4) || g_gs.rl[k].games != games) continue;
        if (rl_sold(k)) continue;                                   /* 0.27 */
        if (rl_reloaded(k)) due += rl_judge(k, r);
    }
    if (!due) return 0;
    if (!army) {                                                /* next time */
        if (cfg_log && g_rl_waitlog++ < 5) logf_("relics: %d free squad(s) wait: the army is not loaded yet", due);
        return 0;
    }
    int given = 0, n0 = rl_count(NULL);                         /* 0.35: one count for all that is given now */
    void *fu = rl_first(r);
    for (int k = 0; k < g_gs.nrl; k++) {
        if (g_gs.rl[k].given != 0 || later(g_gs.rl[k].games)) continue;
        void *u = rl_unit(g_gs.rl[k].e);
        if (!u) {
            g_gs.rl[k].given = 3;
            if (cfg_log) logf_("relic %s of %s: NO unit set entry of that name (also tried %s(%s)): no free squad", g_gs.rl[k].e, g_gs.rl[k].pt, g_gs.rl[k].e, g_gs.uarmy);
            continue;
        }
        float c[4] = { 0 }, keep[4];
        f_cost(c, u, NULL);
        int sane = 1;
        for (int j = 0; j < 4; j++) sane &= c[j] == c[j] && c[j] >= 0 && c[j] < 1e7f;
        if (!sane) { g_gs.rl[k].given = 3; if (cfg_log) logf_("relic %s of %s: the unit's cost reads wrong: no free squad", g_gs.rl[k].e, g_gs.rl[k].pt); continue; }
        uint32_t top = 0;
        if (rl_squads(&b, &e)) for (uint8_t *q = b; q < e; q += SQ_REC) if (*(uint32_t *)q != 0xFFFFFFFFu && *(uint32_t *)q > top) top = *(uint32_t *)q;
        memcpy(keep, r, sizeof keep);
        int had = rl_count(u) - (fu == u);
        for (int j = 0; j < 4; j++) r[j] += c[j];
        uint8_t okb = f_buy(cv, u, 0);
        memcpy(r, keep, sizeof keep);                            /* as before, also after a failed buy */
        if (!okb) { g_gs.rl[k].given = 3; if (cfg_log) logf_("relic %s of %s: the engine's buy REFUSED the squad", g_gs.rl[k].e, g_gs.rl[k].pt); continue; }
        g_gs.rl[k].given = 1; g_gs.rl[k].games = games; g_gs.rl[k].pid = (unsigned)GetCurrentProcessId();
        g_gs.rl[k].sq = 0; g_gs.rl[k].nw = 0;
        g_gs.rl[k].n0 = n0; g_gs.rl[k].had = had;
        for (int j = 0; j < 4; j++) g_gs.rl[k].r0[j] = f2i(fu ? g_rl_e[j] : keep[j]);
        if (rl_squads(&b, &e))
            for (uint8_t *q = b; q < e; q += SQ_REC) {
                uint32_t id = *(uint32_t *)q;
                if (id == 0xFFFFFFFFu) continue;
                if (PTRV(q, SQ_UNIT) == (uint8_t *)u && id > top && id > g_gs.rl[k].sq) g_gs.rl[k].sq = id;
                else if (id <= top && g_gs.rl[k].nw < 4) g_gs.rl[k].w[g_gs.rl[k].nw++] = id;
            }
        given++;
        if (cfg_log) logf_("relic %s of %s: free squad GIVEN (squad %u, cost %d mp %d sp %d ap paid back) | resources mp %d sp %d ap %d rp %d",
                           g_gs.rl[k].e, g_gs.rl[k].pt, (unsigned)g_gs.rl[k].sq, f2i(c[0]), f2i(c[1]), f2i(c[2]), f2i(r[0]), f2i(r[1]), f2i(r[2]), f2i(r[3]));
    }
    gar_save();
    return given;
}
/* 0.35: one Update of the campaign page. The page's first Update after a load comes with an empty army, the next one with the army: it
   stays armed until a loaded army was looked at, and the 250 ms pause does not hold back the Update in which the army arrives. */
static int g_rl_armed, g_rl_army = -1;
static ULONGLONG g_rl_at;
static int rl_tick(uint8_t *cv, ULONGLONG now)
{
    uint8_t *b, *e;
    int army = rl_squads(&b, &e) && b != e, wait = 0;
    if (army == g_rl_army && now - g_rl_at < 250) return 0;
    g_rl_at = now; g_rl_army = army;
    if (!army) { g_rl_armed = 1; if (g_buy_res) { memcpy(g_rl_e, cv + g_buy_res, sizeof g_rl_e); g_rl_ehas = 1; } }
    if (!g_rl_armed) { rl_watch(cv); return 0; }                /* 0.27: a sale is seen here, where it happens */
    int n = rl_grant(cv);
    if (army) g_rl_ehas = 0;
    for (int k = 0; k < g_gs.nrl; k++) wait += g_gs.rl[k].given == 0 && !later(g_gs.rl[k].games);
    if (!wait && army) g_rl_armed = 0;
    return n;
}

/* ---------------------------------------------------------------- free map */
typedef struct { uint8_t *p; int own, hq, col; } Pt;       /* own: 'a' user, 'b' enemy; hq: 1 hq_a, 2 hq_b */
static Pt  g_pt[MAX_PTS];
static int g_npt, g_map_bad;

static const MsString *pt_name(const uint8_t *p) { return (const MsString *)(p + P_NAME); }

/* the session's points with owner, column and checked neighbour pointers; 0 = something looks wrong */
static int g_pt_named;                                          /* the columns were taken from the point names */
static int pts_collect(uint8_t *ses)
{
    g_npt = 0;
    uint8_t *first = *(uint8_t **)(ses + S_POINTS), *end = *(uint8_t **)(ses + S_POINTS + 8);
    if (!first || end <= first || (size_t)(end - first) % P_SIZE || (size_t)(end - first) > (size_t)MAX_PTS * P_SIZE) return 0;
    for (uint8_t *b = first; b < end; b += P_SIZE) {
        const MsString *nm = pt_name(b), *o = (const MsString *)(b + P_OWNER + NAME_STR);
        if (!ms_ok(nm) || !nm->size || !ms_ok(o) || o->size != 1) return 0;
        Pt *t = &g_pt[g_npt++];
        t->p = b; t->col = *(int32_t *)(b + P_COL); t->own = ms_cstr(o)[0];
        if (t->own != 'a' && t->own != 'b') return 0;
        t->hq = nm->size != 4 ? 0 : !memcmp(ms_cstr(nm), "hq_a", 4) ? 1 : !memcmp(ms_cstr(nm), "hq_b", 4) ? 2 : 0;
        uint8_t **nb = *(uint8_t ***)(b + P_ADJ), **ne = *(uint8_t ***)(b + P_ADJ + 8);
        if (!nb && !ne) continue;
        if (!nb || ne < nb || ((uintptr_t)ne - (uintptr_t)nb) % 8 || ne - nb > 64) return 0;
        for (; nb < ne; nb++)
            if (*nb < first || *nb >= end || (size_t)(*nb - first) % P_SIZE) return 0;
    }
    /* a battle's session keeps no columns (all the same, seen Dec 11 2026): hq_a 0, point_C_R C, hq_b the highest + 1 */
    g_pt_named = 0;
    if (g_npt > 1) {
        int same = 1, top = 0, okn = 1, c, r;
        for (int i = 1; i < g_npt; i++) same &= g_pt[i].col == g_pt[0].col;
        for (int i = 0; same && okn && i < g_npt; i++) {
            const MsString *nm = pt_name(g_pt[i].p);
            char nb_[32];
            if (g_pt[i].hq) continue;
            if (nm->size >= sizeof nb_) { okn = 0; break; }
            memcpy(nb_, ms_cstr(nm), nm->size); nb_[nm->size] = 0;
            if (sscanf(nb_, "point_%d_%d", &c, &r) != 2 || c < 0 || c > 1000) okn = 0;
            else if (c > top) top = c;
        }
        if (same && okn) {
            for (int i = 0; i < g_npt; i++) {
                const MsString *nm = pt_name(g_pt[i].p);
                char nb_[32];
                if (g_pt[i].hq) { g_pt[i].col = g_pt[i].hq == 1 ? 0 : top + 1; continue; }
                memcpy(nb_, ms_cstr(nm), nm->size); nb_[nm->size] = 0;
                sscanf(nb_, "point_%d_%d", &c, &r); g_pt[i].col = c;
            }
            g_pt_named = 1;
        }
    }
    return g_npt;
}
/* 0.27: a battle's session holds no resolved links (P_ADJ empty), only the neighbour names; the campaign's lane list when those are
   gone too. Only the invasion warning asks this way (g_nb_names, set by inv_plan / inv_check): the map's own rules keep to the links. */
static int g_nb_names;
static int pt_beside(int a, int b);
static int pt_links_any(void)
{
    for (int i = 0; i < g_npt; i++) if (*(uint8_t ***)(g_pt[i].p + P_ADJ) != *(uint8_t ***)(g_pt[i].p + P_ADJ + 8)) return 1;
    return 0;
}
static int pt_has_neighbour(const Pt *t, int own)
{
    if (g_nb_names && !pt_links_any()) {
        for (int i = 0; i < g_npt; i++) if (g_pt[i].own == own && &g_pt[i] != t && pt_beside((int)(t - g_pt), i)) return 1;
        return 0;
    }
    uint8_t **nb = *(uint8_t ***)(t->p + P_ADJ), **ne = *(uint8_t ***)(t->p + P_ADJ + 8);
    for (; nb < ne; nb++) if (g_pt[(*nb - g_pt[0].p) / P_SIZE].own == own) return 1;
    return 0;
}
static void names_add(char *buf, size_t cap, const Pt *t)
{
    size_t n = strlen(buf);
    const MsString *nm = pt_name(t->p);
    if (n + nm->size + 2 < cap) snprintf(buf + n, cap - n, "%s%.*s", n ? " " : "", (int)nm->size, ms_cstr(nm));
}

/* after the engine's availability function: widens what it allowed */
static void free_map(uint8_t *ses)
{
    if (!pts_collect(ses)) {
        if (!g_map_bad++) logf_("map: the session's points look wrong: the engine's result is left as it is");
        return;
    }
    int attack = ses[S_ATTACK] != 0, engine = 0, added = 0;
    char names[512] = "";
    for (int i = 0; i < g_npt; i++) engine += g_pt[i].p[P_AVAIL] != 0;
    if (attack) {
        int lowest = 0x7FFFFFFF, hq_open = 0;
        for (int i = 0; i < g_npt; i++) if (g_pt[i].own != 'a' && g_pt[i].col < lowest) lowest = g_pt[i].col;
        for (int i = 0; i < g_npt; i++) {
            Pt *t = &g_pt[i];
            if (t->own != 'b' || t->p[P_AVAIL] || !pt_has_neighbour(t, 'a')) continue;
            if (t->hq == 2) { if (!cfg_freehq) continue; }
            else if (cfg_adepth > 0 && t->col > lowest + cfg_adepth) continue;
            t->p[P_AVAIL] = 1; added++; names_add(names, sizeof names, t);
        }
        if (!engine && !added)                                  /* nothing can be attacked: never leave the user stuck */
            for (int i = 0; i < g_npt; i++)
                if (g_pt[i].hq == 2 && g_pt[i].own == 'b' && pt_has_neighbour(&g_pt[i], 'a')) { g_pt[i].p[P_AVAIL] = 1; hq_open = 1; }
        if (cfg_log)
            logf_("map: the user attacks | %d points | engine: %d can be attacked | free map: +%d%s%s%s | AttackDepth=%d FreeHQ=%d",
                  g_npt, engine, added, added ? " (" : "", names, added ? ")" : "",
                  cfg_adepth, cfg_freehq);
        if (hq_open && cfg_log) logf_("map: nothing else can be attacked: the enemy headquarters is opened");
        return;
    }
    if (!cfg_aifree) return;
    int maxcol = -0x7FFFFFFF, nc = 0, ne = 0, same = 1, cand[MAX_PTS];
    for (int i = 0; i < g_npt; i++) if (g_pt[i].own != 'b' && g_pt[i].col > maxcol) maxcol = g_pt[i].col;
    for (int i = 0; i < g_npt; i++) {
        Pt *t = &g_pt[i];
        int front = t->own == 'a' && pt_has_neighbour(t, 'b');
        int e = front && t->col >= maxcol - (t->hq == 1 ? 0 : 1);       /* the engine's candidates */
        int c = front && (t->hq == 1 ? (cfg_freehq || e) : (cfg_ddepth <= 0 || t->col >= maxcol - cfg_ddepth));
        ne += e;
        if (c) { cand[nc++] = i; names_add(names, sizeof names, t); }
        if (e != c) same = 0;
    }
    if (same || !nc) {
        if (cfg_log) logf_("map: the user defends | %d points | %d candidate(s), the same as the engine's: its pick stands", g_npt, ne);
        return;
    }
    uint32_t s = *(uint32_t *)(ses + S_RNG) * 0x7FF8A3EDu + 0x2AA01D31u;    /* the engine's own draw */
    *(uint32_t *)(ses + S_RNG) = s; ++*(int32_t *)(ses + S_RNG + 4);
    int k = (int)((s >> 8) % (uint32_t)nc);
    for (int i = 0; i < g_npt; i++) g_pt[i].p[P_AVAIL] = 0;
    g_pt[cand[k]].p[P_AVAIL] = 1;
    if (cfg_log) {
        const MsString *nm = pt_name(g_pt[cand[k]].p);
        logf_("map: the user defends | %d points | engine: %d candidate(s) | free map: %d (%s) -> %.*s | DefendDepth=%d FreeHQ=%d",
              g_npt, ne, nc, names, (int)nm->size, ms_cstr(nm), cfg_ddepth, cfg_freehq);
    }
}

/* neighbour names of a point: 1 = has it, 0 = not, -1 = the vector looks wrong */
static int adj_has(uint8_t *p, const char *name, size_t n)
{
    MsString *b = *(MsString **)(p + P_ADJN), *e = *(MsString **)(p + P_ADJN + 8), *c = *(MsString **)(p + P_ADJN + 16);
    if (!b && !e && !c) return 0;
    if (!b || e < b || c < e || ((uintptr_t)e - (uintptr_t)b) % sizeof(MsString) || ((uintptr_t)c - (uintptr_t)b) % sizeof(MsString) || c - b > 100) return -1;
    for (; b < e; b++) {
        if (!ms_ok(b)) return -1;
        if (b->size == n && !memcmp(ms_cstr(b), name, n)) return 1;
    }
    return 0;
}
/* push_back of a std::string, with the engine's own allocator; only called after adj_has said 0 */
static int adj_push(uint8_t *p, const char *name, size_t n)
{
    MsString **v = (MsString **)(p + P_ADJN), *b = v[0], *e = v[1], *c = v[2];
    if (e == c) {
        size_t used = (size_t)(e - b), cap = (size_t)(c - b), ncap = cap + cap / 2;
        if (ncap < used + 1) ncap = used + 1;
        if (ncap * sizeof(MsString) >= 0x1000) return 0;       /* past that MSVC keeps a hidden header: never needed here */
        MsString *nb = (MsString *)f_alloc(ncap * sizeof(MsString));
        if (!nb) return 0;
        if (used) memcpy(nb, b, used * sizeof(MsString));
        if (b) f_free(b, cap * sizeof(MsString));
        v[0] = nb; v[1] = e = nb + used; v[2] = nb + ncap;
    }
    memset(e, 0, sizeof *e);
    if (n < 16) { memcpy(e->u.buf, name, n); e->cap = 15; }
    else {
        size_t cap = n | 15;
        char *h = (char *)f_alloc(cap + 1);
        if (!h) return 0;
        memcpy(h, name, n); h[n] = 0;
        e->u.ptr = h; e->cap = cap;
    }
    e->size = n;
    v[1] = e + 1;
    return 1;
}

/* adds the ini's links of this campaign's duration that the points do not have yet; returns the number of names added */
static int links_apply(uint8_t *ses)
{
    int d = *(int32_t *)(ses + S_DUR), added = 0, pairs = 0;
    if (d < 0 || d >= N_DUR || !cfg_nlink[d] || !f_alloc || !f_free) return 0;
    if (!pts_collect(ses)) return 0;
    for (int i = 0; i < cfg_nlink[d]; i++) {
        const Link *l = &cfg_link[d][i];
        size_t na = strlen(l->a), nb = strlen(l->b);
        uint8_t *pa = NULL, *pb = NULL;
        for (int k = 0; k < g_npt; k++) {
            const MsString *nm = pt_name(g_pt[k].p);
            if (nm->size == na && !memcmp(ms_cstr(nm), l->a, na)) pa = g_pt[k].p;
            if (nm->size == nb && !memcmp(ms_cstr(nm), l->b, nb)) pb = g_pt[k].p;
        }
        if (!pa || !pb) continue;                               /* a point this campaign does not have */
        int ha = adj_has(pa, l->b, nb), hb = adj_has(pb, l->a, na), now = 0;
        if (ha < 0 || hb < 0) { logf_("map: the neighbour names of %s / %s look wrong: link not added", l->a, l->b); continue; }
        if (!ha) now += adj_push(pa, l->b, nb);
        if (!hb) now += adj_push(pb, l->a, na);
        if (now) { pairs++; if (cfg_log) logf_("map: link added %s - %s (duration %s)", l->a, l->b, DUR_NAME[d]); }
        added += now;
    }
    (void)pairs;
    return added;
}

/* ---------------------------------------------------------------- 0.6: the map's lanes */
static int lane_is(const Link *l, const char *a, size_t na, const char *b, size_t nb)
{
    size_t la = strlen(l->a), lb = strlen(l->b);
    return (la == na && lb == nb && !memcmp(l->a, a, na) && !memcmp(l->b, b, nb))
        || (la == nb && lb == na && !memcmp(l->a, b, nb) && !memcmp(l->b, a, na));
}
static int pt_index(const char *name, size_t n)
{
    for (int k = 0; k < g_npt; k++) {
        const MsString *nm = pt_name(g_pt[k].p);
        if (nm->size == n && !memcmp(ms_cstr(nm), name, n)) return k;
    }
    return -1;
}
/* the lane list whose points are exactly this campaign's points and that joins them all; -1 = none. After pts_collect. */
static int lanes_pick(void)
{
    for (int d = 0; d < N_DUR; d++) {
        if (!cfg_nlane[d]) continue;
        uint8_t on[MAX_PTS] = { 0 }, seen[MAX_PTS] = { 0 };
        int ok = 1, grew = 1, reached = 1;
        for (int i = 0; i < cfg_nlane[d] && ok; i++) {
            int a = pt_index(cfg_lane[d][i].a, strlen(cfg_lane[d][i].a)), b = pt_index(cfg_lane[d][i].b, strlen(cfg_lane[d][i].b));
            if (a < 0 || b < 0) ok = 0; else on[a] = on[b] = 1;
        }
        for (int k = 0; k < g_npt && ok; k++) ok = on[k];
        if (!ok) continue;
        seen[0] = 1;                                            /* one piece: every point reached from the first */
        while (grew) {
            grew = 0;
            for (int i = 0; i < cfg_nlane[d]; i++) {
                int a = pt_index(cfg_lane[d][i].a, strlen(cfg_lane[d][i].a)), b = pt_index(cfg_lane[d][i].b, strlen(cfg_lane[d][i].b));
                if (seen[a] != seen[b]) { seen[a] = seen[b] = 1; grew = 1; reached++; }
            }
        }
        if (reached == g_npt) return d;
    }
    return -1;
}
/* 0.27: are two points neighbours by name (either one names the other), else by the lane list? After pts_collect. */
static int pt_beside(int a, int b)
{
    const MsString *na = pt_name(g_pt[a].p), *nb = pt_name(g_pt[b].p);
    if (adj_has(g_pt[a].p, ms_cstr(nb), nb->size) == 1 || adj_has(g_pt[b].p, ms_cstr(na), na->size) == 1) return 1;
    for (int i = 0; i < g_npt; i++) {                           /* names there at all? then they decide */
        MsString **v = (MsString **)(g_pt[i].p + P_ADJN);
        if (v[0] != v[1] && adj_has(g_pt[i].p, "", 0) >= 0) return 0;
    }
    int d = lanes_pick();
    for (int i = 0; d >= 0 && i < cfg_nlane[d]; i++) {
        int x = pt_index(cfg_lane[d][i].a, strlen(cfg_lane[d][i].a)), y = pt_index(cfg_lane[d][i].b, strlen(cfg_lane[d][i].b));
        if ((x == a && y == b) || (x == b && y == a)) return 1;
    }
    return 0;
}
/* takes one name out of a point's neighbour names (a std::string of the engine: its heap text is given back) */
static void adj_remove(uint8_t *p, MsString *at)
{
    MsString **v = (MsString **)(p + P_ADJN), *e = v[1];
    if (at->cap > 15 && at->u.ptr && at->cap + 1 < 0x1000) f_free(at->u.ptr, at->cap + 1);
    memmove(at, at + 1, (size_t)((uint8_t *)e - (uint8_t *)(at + 1)));
    memset(e - 1, 0, sizeof *e);
    (e - 1)->cap = 15;
    v[1] = e - 1;
}
static int g_lane_said = -2, g_lane_bad;
/* makes the campaign's links exactly its lane list (plus the [Links] pairs of its length);
   returns the number of names added and taken out, 0 = nothing to do */
static int lanes_apply(uint8_t *ses)
{
    if (!f_alloc || !f_free || !pts_collect(ses)) return 0;
    int d = lanes_pick(), sd = *(int32_t *)(ses + S_DUR), added = 0, removed = 0;
    if (d != g_lane_said) {
        g_lane_said = d;
        if (cfg_log && d >= 0) logf_("map: this campaign's %d points are the lane list '%s' (%d lanes): its links are made that list", g_npt, DUR_NAME[d], cfg_nlane[d]);
        else if (cfg_log) logf_("map: no lane list of the ini names exactly this campaign's %d points: its links stay as they are", g_npt);
    }
    if (d < 0) return 0;
    for (int k = 0; k < g_npt; k++)                             /* nothing is written unless every vector looks right */
        if (adj_has(g_pt[k].p, "", 0) < 0) {
            if (!g_lane_bad++) logf_("map: neighbour names that look wrong: the lanes are not applied");
            return 0;
        }
    for (int k = 0; k < g_npt; k++) {
        uint8_t *p = g_pt[k].p;
        const MsString *nm = pt_name(p);
        MsString **v = (MsString **)(p + P_ADJN);
        for (MsString *b = v[0]; b && b < v[1]; ) {
            int keep = 0;
            for (int i = 0; i < cfg_nlane[d] && !keep; i++) keep = lane_is(&cfg_lane[d][i], ms_cstr(nm), nm->size, ms_cstr(b), b->size);
            if (!keep && cfg_links && sd >= 0 && sd < N_DUR && pt_index(ms_cstr(b), b->size) >= 0)
                for (int i = 0; i < cfg_nlink[sd] && !keep; i++) keep = lane_is(&cfg_link[sd][i], ms_cstr(nm), nm->size, ms_cstr(b), b->size);
            if (keep) b++; else { adj_remove(p, b); removed++; }
        }
    }
    for (int i = 0; i < cfg_nlane[d]; i++) {
        const Link *l = &cfg_lane[d][i];
        size_t na = strlen(l->a), nb = strlen(l->b);
        uint8_t *pa = g_pt[pt_index(l->a, na)].p, *pb = g_pt[pt_index(l->b, nb)].p;
        if (adj_has(pa, l->b, nb) == 0) added += adj_push(pa, l->b, nb);
        if (adj_has(pb, l->a, na) == 0) added += adj_push(pb, l->a, na);
    }
    if ((added || removed) && cfg_log)
        logf_("map: lanes '%s': %d neighbour name(s) added, %d taken out", DUR_NAME[d], added, removed);
    return added + removed;
}

/* ---------------------------------------------------------------- 0.6: cut off points
   The engine's availability function hands a point with no chain of own points to its headquarters to the other side.
   Report the changes and collect STCs only on worlds gained by the player. */
static struct { int games, won, lost; char camp[64]; } g_cut = { -1, 0, 0, "" };

static int own_snapshot(const uint8_t *ses, char *own)
{
    const uint8_t *first = *(uint8_t *const *)(ses + S_POINTS), *end = *(uint8_t *const *)(ses + S_POINTS + 8);
    int n = 0;
    if (!first || end <= first || (size_t)(end - first) % P_SIZE || (size_t)(end - first) > (size_t)MAX_PTS * P_SIZE) return 0;
    for (const uint8_t *b = first; b < end; b += P_SIZE) {
        const MsString *o = (const MsString *)(b + P_OWNER + NAME_STR);
        if (!ms_ok(o) || o->size != 1) return 0;
        own[n++] = ms_cstr(o)[0];
    }
    return n;
}
static void camp_name(const uint8_t *ses, char *out, size_t cap)
{
    const MsString *nm = (const MsString *)(ses + S_NAME);
    out[0] = 0;
    if (ms_ok(nm) && nm->size) snprintf(out, cap, "%.*s", (int)nm->size, ms_cstr(nm));
}
static void cut_note(uint8_t *ses, const char *before, int n)
{
    char now[MAX_PTS], names[2][400] = { "", "" };
    int won = 0, lost = 0;
    if (own_snapshot(ses, now) != n) return;
    const uint8_t *first = *(uint8_t *const *)(ses + S_POINTS);
    for (int i = 0; i < n; i++) {
        if (now[i] == before[i]) continue;
        int w = now[i] == 'a';
        const MsString *nm = (const MsString *)(first + (size_t)i * P_SIZE + P_NAME);
        size_t k = strlen(names[w]);
        if (w) won++; else lost++;
        if (ms_ok(nm) && k + nm->size + 2 < sizeof names[w]) snprintf(names[w] + k, sizeof names[w] - k, "%s%.*s", k ? " " : "", (int)nm->size, ms_cstr(nm));
    }
    if (!won && !lost) return;
    g_cut.games = *(const int32_t *)(ses + S_GAMES); g_cut.won = won; g_cut.lost = lost;
    camp_name(ses, g_cut.camp, sizeof g_cut.camp);
    if (won && g_cut.games > 0 && cfg_relic && !g_garRo && gar_ensure(ses) && !g_gs.locked) {
        if (g_rl_cut.key != g_gs.key || g_rl_cut.games != g_cut.games) g_rl_cut.n = 0;
        g_rl_cut.key = g_gs.key; g_rl_cut.games = g_cut.games;
        for (int i = 0; i < n && g_rl_cut.n < MAX_PTS; i++) {
            if (before[i] != 'b' || now[i] != 'a') continue;
            const MsString *id = pt_name(first + (size_t)i * P_SIZE);
            if (!ms_ok(id) || id->size >= SC_NAME || !rl_site(ms_cstr(id), id->size)) continue;
            int j = 0;
            while (j < g_rl_cut.n && (strlen(g_rl_cut.pt[j]) != id->size || memcmp(g_rl_cut.pt[j], ms_cstr(id), id->size))) j++;
            if (j == g_rl_cut.n) {
                memcpy(g_rl_cut.pt[j], ms_cstr(id), id->size);
                g_rl_cut.pt[j][id->size] = 0;
                g_rl_cut.n++;
            }
        }
        if (!cfg_rl_grant || !f_buy) rl_cut_claim(ses);
        else if (g_rl_cut.n) { g_rl_armed = 1; g_rl_at = 0; }
    }
    if (cfg_log)
        logf_("map: cut off from their headquarters, handed over by the engine without a battle or resource rewards: %d to the user%s%s%s, %d to the enemy%s%s%s",
              won, won ? " (" : "", names[1], won ? ")" : "", lost, lost ? " (" : "", names[0], lost ? ")" : "");
}
/* 1 = points changed hands by being cut off since the last battle of this campaign: *won / *lost */
static int cut_shown(const uint8_t *ses, int *won, int *lost)
{
    char camp[64];
    camp_name(ses, camp, sizeof camp);
    if (g_cut.games != *(const int32_t *)(ses + S_GAMES) || strcmp(camp, g_cut.camp) || (!g_cut.won && !g_cut.lost)) return 0;
    *won = g_cut.won; *lost = g_cut.lost;
    return 1;
}

/* ---------------------------------------------------------------- 0.7: warp storms
   A storm sits on one world for a few battles: nothing can attack it and nothing can attack out of it (every lane to
   it is shut). The engine's links are not touched, so a storm cuts nobody off. Whether one blows at a played-games
   count, and for how long, is worked out from the campaign key alone (the same after every load); its world is drawn
   at its first turn among the worlds on the front and kept in the store. A storm that would leave the turn with
   nothing to fight over is not applied that turn. */
static struct { uint64_t key; int games, on, left, shut; char pt[SC_NAME]; } g_storm = { 0, -1, 0, 0, 0, "" };

/* is a storm blowing at this played-games count? its first turn and its length in battles */
static int storm_span(uint64_t key, int games, int *start, int *len)
{
    if (cfg_st_chance <= 0 || games < 0) return 0;
    if (games > 4000) games = 4000;
    for (int s = cfg_st_first < 0 ? 0 : cfg_st_first; s <= games; ) {
        uint64_t r = mix64(key ^ mix64(0x53544F524D00ull + (uint64_t)s));
        if ((int)(r % 100) >= cfg_st_chance) { s++; continue; }
        int span = cfg_st_max > cfg_st_min ? cfg_st_max - cfg_st_min + 1 : 1;
        int L = cfg_st_min + (int)((r >> 24) % (uint64_t)span);
        if (L < 1) L = 1;
        if (games < s + L) { *start = s; *len = L; return 1; }
        s += L + (cfg_st_gap > 0 ? cfg_st_gap : 0);
    }
    return 0;
}
static int pt_cmp(int a, int b)
{
    const MsString *x = pt_name(g_pt[a].p), *y = pt_name(g_pt[b].p);
    size_t n = x->size < y->size ? x->size : y->size;
    int c = memcmp(ms_cstr(x), ms_cstr(y), n);
    return c ? c : x->size < y->size ? -1 : x->size > y->size;
}
/* the world of the storm that began at `start` (index into g_pt), -1 = none; after pts_collect and gar_ensure */
static int storm_world(int start)
{
    if (!g_gs.st_pt[0] || g_gs.st_start != start) {             /* 0.35: drawn before, while another save was open */
        const Hist *h = hist_get(g_gs.sh, g_gs.nsh, start);
        if (h) {
            Hist x = *h;
            if (g_gs.st_pt[0]) hist_put(g_gs.sh, &g_gs.nsh, g_gs.st_start, g_gs.st_pt, "");
            g_gs.st_start = start; strcpy(g_gs.st_pt, x.a);
        }
    }
    if (g_gs.st_pt[0] && g_gs.st_start == start) {
        int k = pt_index(g_gs.st_pt, strlen(g_gs.st_pt));
        if (k >= 0 && !g_pt[k].hq) return k;
    }
    int cand[MAX_PTS], nc = 0;
    for (int pass = 0; pass < 2 && !nc; pass++)                 /* the worlds on the front; none there = any world */
        for (int i = 0; i < g_npt; i++) {
            if (g_pt[i].hq) continue;
            if (!pass && !pt_has_neighbour(&g_pt[i], g_pt[i].own == 'a' ? 'b' : 'a')) continue;
            int j = nc++;
            for (; j > 0 && pt_cmp(cand[j - 1], i) > 0; j--) cand[j] = cand[j - 1];
            cand[j] = i;
        }
    if (!nc) return -1;
    int k = cand[mix64(g_gs.key ^ mix64(0x5354574F00ull + (uint64_t)start)) % (uint64_t)nc];
    const MsString *nm = pt_name(g_pt[k].p);
    if (nm->size >= SC_NAME) return -1;
    if (g_gs.st_pt[0] && g_gs.st_start != start) hist_put(g_gs.sh, &g_gs.nsh, g_gs.st_start, g_gs.st_pt, "");
    memcpy(g_gs.st_pt, ms_cstr(nm), nm->size); g_gs.st_pt[nm->size] = 0; g_gs.st_start = start;
    gar_save();
    return k;
}
/* does the storm on st keep point i out of the turn? by = who attacks ('a' the user, 'b' the enemy): the point itself
   is stormed, or every point of the attacker beside it is */
static int storm_shuts(int i, int st, int by)
{
    if (i == st) return 1;
    int n = 0, open = 0;
    uint8_t **nb = *(uint8_t ***)(g_pt[i].p + P_ADJ), **ne = *(uint8_t ***)(g_pt[i].p + P_ADJ + 8);
    for (; nb < ne; nb++) {
        int k = (int)((size_t)(*nb - g_pt[0].p) / P_SIZE);
        if (g_pt[k].own != by) continue;
        n++; open += k != st;
    }
    return n > 0 && !open;
}
/* the user points the enemy may attack this turn: the free map's rule, or the engine's (free_map's defend branch) */
static int storm_defend_cands(int *cand)
{
    int maxcol = -0x7FFFFFFF, nc = 0;
    for (int i = 0; i < g_npt; i++) if (g_pt[i].own != 'b' && g_pt[i].col > maxcol) maxcol = g_pt[i].col;
    for (int i = 0; i < g_npt; i++) {
        Pt *t = &g_pt[i];
        int front = t->own == 'a' && pt_has_neighbour(t, 'b');
        int e = front && t->col >= maxcol - (t->hq == 1 ? 0 : 1);
        int c = !(cfg_free && cfg_aifree) ? e : front && (t->hq == 1 ? (cfg_freehq || e) : (cfg_ddepth <= 0 || t->col >= maxcol - cfg_ddepth));
        if (c) cand[nc++] = i;
    }
    return nc;
}
/* 0.12: one of the candidates, drawn by the campaign's key and a tag (the turn); the candidates are taken in the
   order of their names, so the order of the session's points does not matter. Returns the point's index. */
static int cand_pick(const int *cand, int nc, uint64_t tag)
{
    int o[MAX_PTS];
    for (int i = 0; i < nc; i++) {
        int j = i;
        const MsString *a = pt_name(g_pt[cand[i]].p);
        for (; j > 0; j--) {
            const MsString *b = pt_name(g_pt[o[j - 1]].p);
            size_t m = a->size < b->size ? a->size : b->size;
            int c = memcmp(ms_cstr(a), ms_cstr(b), m);
            if (c > 0 || (!c && a->size >= b->size)) break;
            o[j] = o[j - 1];
        }
        o[j] = cand[i];
    }
    return o[mix64(g_gs.key ^ mix64(tag)) % (uint64_t)nc];
}
/* 0.20: invasion warnings. On the user's attack turn the next turn's enemy attack is drawn now: the user's world it
   hits (one of this map's defence candidates) and the enemy's world beside it that it comes from ("staging"), kept in
   the store. On that defence turn the attack goes to the warned world when it still can (the user still holds it, it
   is still a candidate, the staging world is still the enemy's and beside it); otherwise it is DISRUPTED: the usual
   draw, and the battle var cl_inv = 2 (the bot Lua: one unit fewer per attack wave). */
static int pt_ix(const char *nm)
{
    size_t n = strlen(nm);
    for (int i = 0; i < g_npt; i++) { const MsString *a = pt_name(g_pt[i].p); if (a->size == n && !memcmp(ms_cstr(a), nm, n)) return i; }
    return -1;
}
static int pt_adjacent(int a, int b)
{
    if (g_nb_names && !pt_links_any()) return pt_beside(a, b);      /* 0.27 */
    uint8_t **nb = *(uint8_t ***)(g_pt[a].p + P_ADJ), **ne = *(uint8_t ***)(g_pt[a].p + P_ADJ + 8);
    for (; nb && nb < ne; nb++) if (*nb == g_pt[b].p) return 1;
    return 0;
}
/* the attack turn: plans the next turn's invasion once; 1 = a plan for games + 1 is there */
static int inv_plan2(uint8_t *ses)
{
    if (!cfg_inv || !ses[S_ATTACK] || !gar_ensure(ses) || !pts_collect(ses)) return 0;
    int next = *(int32_t *)(ses + S_GAMES) + 1, tmp = 0;
    if (inv_pick(next)) {                                           /* drawn already: a reload never draws again */
        int t = pt_ix(g_gs.inv_t), s = pt_ix(g_gs.inv_s);
        if (t >= 0 && s >= 0 && g_pt[t].own == 'a' && g_pt[s].own == 'b') return 1;
        if (cfg_log) logf_("invasion: the plan for battle %d (%s from %s) is from another course of the campaign: drawn again", next + 1, g_gs.inv_t, g_gs.inv_s);   /* 0.35 */
        tmp = 1;
    }
    int cand[MAX_PTS], nc = storm_defend_cands(cand), st[MAX_PTS], ns = 0;
    if (!nc) return 0;
    int k = cand_pick(cand, nc, 0x494E5600ull + (uint64_t)(uint32_t)next);
    for (int i = 0; i < g_npt; i++) if (g_pt[i].own == 'b' && pt_adjacent(k, i)) st[ns++] = i;
    if (!ns) return 0;
    int s = cand_pick(st, ns, 0x494E5700ull + (uint64_t)(uint32_t)next);
    const MsString *tn = pt_name(g_pt[k].p), *sn = pt_name(g_pt[s].p);
    if (tn->size >= SC_NAME || sn->size >= SC_NAME) return 0;
    if (g_gs.inv_t[0] && g_gs.inv_s[0] && g_gs.inv_games != next) hist_put(g_gs.ih, &g_gs.nih, g_gs.inv_games, g_gs.inv_t, g_gs.inv_s);     /* 0.35 */
    g_gs.inv_games = next;
    memcpy(g_gs.inv_t, ms_cstr(tn), tn->size); g_gs.inv_t[tn->size] = 0;
    memcpy(g_gs.inv_s, ms_cstr(sn), sn->size); g_gs.inv_s[sn->size] = 0;
    g_inv_tmp = tmp;
    if (!tmp) gar_save();
    if (cfg_log) logf_("invasion: warned for battle %d: %s from %s (%d candidate world(s), %d staging world(s))", next + 1, g_gs.inv_t, g_gs.inv_s, nc, ns);
    return 1;
}
static int inv_plan(uint8_t *ses) { g_nb_names = 1; int r = inv_plan2(ses); g_nb_names = 0; return r; }   /* 0.27 */
/* a defence turn (after pts_collect): 0 = no warning for it, 1 = the warned attack can go ahead (*target = its
   index), 2 = disrupted */
static int inv_check2(int games, int *target)
{
    *target = -1;
    if (!cfg_inv || !inv_pick(games)) return 0;
    int t = pt_ix(g_gs.inv_t), s = pt_ix(g_gs.inv_s);
    if (t < 0 || s < 0 || g_pt[t].own != 'a' || g_pt[s].own != 'b' || !pt_adjacent(t, s)) return 2;
    int cand[MAX_PTS], nc = storm_defend_cands(cand);
    for (int i = 0; i < nc; i++) if (cand[i] == t) { *target = t; return 1; }
    return 2;
}
static int inv_check(int games, int *target) { g_nb_names = 1; int r = inv_check2(games, target); g_nb_names = 0; return r; }   /* 0.27 */
/* the battle / the map of a defence turn: 1 = the warned invasion hits the attacked world `pt`, 2 = disrupted, 0 = none */
static int inv_state(uint8_t *ses, const char *pt, size_t n)
{
    int t;
    if (!cfg_inv || !ses || ses[S_ATTACK] || !gar_ensure(ses) || !pts_collect(ses)) return 0;
    int st = inv_check(*(int32_t *)(ses + S_GAMES), &t);
    if (st != 1) return st;
    const MsString *tn = pt_name(g_pt[t].p);
    return tn->size == n && !memcmp(ms_cstr(tn), pt, n) ? 1 : 2;      /* a storm sent it elsewhere: disrupted */
}
/* 0.12: the user defends -> the ONE point the enemy attacks is drawn from the campaign's key and the played-games
   count, not from the session RNG (the engine and the free map draw again at every load). After the free map. */
static void defend_fix(uint8_t *ses)
{
    if (!cfg_fixdef || ses[S_ATTACK] || !gar_ensure(ses) || !pts_collect(ses)) return;
    int cand[MAX_PTS], nc = storm_defend_cands(cand), was = -1;
    if (!nc) return;
    int games = *(int32_t *)(ses + S_GAMES);
    int k = cand_pick(cand, nc, 0x44454600ull + (uint64_t)(uint32_t)games), it, ist = inv_check(games, &it);
    if (ist == 1) k = it;                                       /* 0.20: the warned invasion */
    for (int i = 0; i < g_npt; i++) { if (g_pt[i].p[P_AVAIL] && was < 0) was = i; g_pt[i].p[P_AVAIL] = 0; }
    g_pt[k].p[P_AVAIL] = 1;
    if (cfg_log) {
        const MsString *nm = pt_name(g_pt[k].p);
        logf_("map: the user defends | FixedDefence: %d candidate(s), battle %d -> %.*s%s%s", nc, games + 1, (int)nm->size, ms_cstr(nm),
              was == k ? " (the RNG's pick too)" : " (the RNG had picked another)",
              ist == 1 ? " | the warned invasion" : ist == 2 ? " | the warned invasion is DISRUPTED" : "");
    }
}
/* after the engine's availability function and the free map: takes out what the storm shuts */
static void storm_apply(uint8_t *ses)
{
    g_storm.key = 0; g_storm.games = -1; g_storm.on = 0; g_storm.left = 0; g_storm.shut = 0; g_storm.pt[0] = 0;
    if (!cfg_storm || !gar_ensure(ses) || !pts_collect(ses)) return;
    int games = *(int32_t *)(ses + S_GAMES), start = 0, len = 0;
    if (!storm_span(g_gs.key, games, &start, &len)) return;
    int st = storm_world(start);
    if (st < 0) return;
    int attack = ses[S_ATTACK] != 0, shut = 0, open = 0, off = 0;
    uint8_t was[MAX_PTS];
    for (int i = 0; i < g_npt; i++) was[i] = g_pt[i].p[P_AVAIL];
    if (attack) {
        for (int i = 0; i < g_npt; i++) {
            if (!was[i]) continue;
            if (storm_shuts(i, st, 'a')) { g_pt[i].p[P_AVAIL] = 0; shut++; } else open++;
        }
        if (shut && !open) { for (int i = 0; i < g_npt; i++) g_pt[i].p[P_AVAIL] = was[i]; off = 1; }
    } else {
        int hit = 0;
        for (int i = 0; i < g_npt; i++) if (was[i] && storm_shuts(i, st, 'b')) hit = 1;
        if (hit) {                                              /* the point the enemy attacks is shut: another of its candidates */
            int cand[MAX_PTS], nc = storm_defend_cands(cand), k = 0;
            for (int j = 0; j < nc; j++) if (!storm_shuts(cand[j], st, 'b')) cand[k++] = cand[j];
            if (!k) off = 1;
            else {
                uint32_t s = *(uint32_t *)(ses + S_RNG) * 0x7FF8A3EDu + 0x2AA01D31u;      /* the engine's own draw */
                *(uint32_t *)(ses + S_RNG) = s; ++*(int32_t *)(ses + S_RNG + 4);
                for (int i = 0; i < g_npt; i++) g_pt[i].p[P_AVAIL] = 0;
                g_pt[cfg_fixdef ? cand_pick(cand, k, 0x44454601ull + (uint64_t)(uint32_t)games) : cand[(s >> 8) % (uint32_t)k]].p[P_AVAIL] = 1; shut = 1;
            }
        }
    }
    const MsString *nm = pt_name(g_pt[st].p);
    g_storm.key = g_gs.key; g_storm.games = games; g_storm.on = !off; g_storm.left = start + len - games; g_storm.shut = off ? 0 : shut;
    memcpy(g_storm.pt, ms_cstr(nm), nm->size); g_storm.pt[nm->size] = 0;
    if (cfg_log) {
        const char *wn = cfg_names ? wn_get(g_storm.pt, nm->size) : NULL;
        logf_("warp storm: over %s%s%s%s since battle %d, %d more battle(s) | the user %s | %s", g_storm.pt, wn ? " (" : "", wn ? wn : "", wn ? ")" : "",
              start + 1, g_storm.left, attack ? "attacks" : "defends",
              off ? "NOT applied this turn: it would leave nothing to fight over" : attack ? (shut ? "worlds it keeps out of this turn:" : "it shuts nothing that could be attacked") :
              shut ? "the enemy's attack went to another world" : "the enemy's attack is not touched");
        if (attack && !off && shut) {
            char names[400] = "";
            for (int i = 0; i < g_npt; i++) if (was[i] && !g_pt[i].p[P_AVAIL]) names_add(names, sizeof names, &g_pt[i]);
            logf_("warp storm: %d shut (%s)", shut, names);
        }
    }
}

/* ---------------------------------------------------------------- hooks */
static LoadFn   orig_load;
static FinishFn orig_finish;
static GetVarFn orig_getvar;
static MapFn    orig_avail, orig_risk;

/* ---------------------------------------------------------------- support assets */
/* The enemy's air and artillery support: a few assets that sit on enemy points and wander the map, one link a turn
   at most. Nothing is stored. An asset's walk is worked out from the campaign key: a start point in the enemy's half
   of the columns, then for every played game a hash decides "stay" or "to this neighbour", over the whole map. Where
   that walk stands on a point the enemy no longer holds, the asset is on the nearest enemy point. So a turn always
   gives the same places, on any PC and after any reload, and a lost point pushes its assets back. An asset supports
   battles within SupportRange links of where it sits (0 = only on its own point). */
#define MAX_ASSET 16
#define SUP_NB    64
static int      g_sup_n[2], g_sup_at[2][MAX_ASSET];     /* [0 air, 1 artillery]: indexes into g_pt */
static int      g_sup_ix[2][MAX_ASSET], g_sup_dead[2];  /* 0.18: which asset stands in a slot; how many are destroyed */
static int      g_sup_def;                              /* 0.18: the user defends this turn */
static uint8_t  g_sup_act[MAX_PTS];                     /* 0.18: a defence: the point is in reach of the attacked world */
static int      g_sup_rank[MAX_PTS];                    /* a point's place in name order */
static uint8_t  g_sup_nn[MAX_PTS];
static uint16_t g_sup_nb[MAX_PTS][SUP_NB];              /* neighbours, in name order */

static int      g_sup_src;                              /* the links: 0 the session's, 1 its neighbour names, 2 the lane list, 3 none */
static int sup_name_cmp(int a, int b)
{
    const MsString *x = pt_name(g_pt[a].p), *y = pt_name(g_pt[b].p);
    size_t n = x->size < y->size ? x->size : y->size;
    int c = memcmp(ms_cstr(x), ms_cstr(y), n);
    return c ? c : x->size < y->size ? -1 : x->size > y->size;
}
/* links from one point, breadth first */
static void sup_dist(int from, int *dist)
{
    int q[MAX_PTS], h = 0, t = 0;
    for (int i = 0; i < g_npt; i++) dist[i] = -1;
    dist[from] = 0; q[t++] = from;
    while (h < t) {
        int a = q[h++];
        for (int k = 0; k < g_sup_nn[a]; k++) { int b = g_sup_nb[a][k]; if (dist[b] < 0) { dist[b] = dist[a] + 1; q[t++] = b; } }
    }
}
/* one neighbour more, kept in name order, nothing twice */
static void sup_nb_add(int i, int b)
{
    int j = g_sup_nn[i];
    if (b == i || b < 0 || j >= SUP_NB) return;
    for (int m = 0; m < j; m++) if (g_sup_nb[i][m] == b) return;
    for (; j > 0 && g_sup_rank[g_sup_nb[i][j - 1]] > g_sup_rank[b]; j--) g_sup_nb[i][j] = g_sup_nb[i][j - 1];
    g_sup_nb[i][j] = (uint16_t)b; g_sup_nn[i]++;
}
static int sup_count(int kind)
{
    int n = kind ? cfg_narty : cfg_nair;
    if (n < 0) { n = (g_npt + cfg_suppts / 2) / cfg_suppts; if (n < 1) n = 1; }      /* by the size of the map: one per AssetPoints points (0.32; was ten) */
    return n > MAX_ASSET ? MAX_ASSET : n;
}
/* 0.18: destroyed in a battle that began before this played-games count */
static int sup_is_dead(int kind, int ix, int games)
{
    if (!cfg_supkill) return 0;
    for (int i = 0; i < g_gs.ndead; i++) if (g_gs.dead[i].kind == kind && g_gs.dead[i].ix == ix && g_gs.dead[i].games < games) return 1;
    return 0;
}
/* where the assets are this turn; 0 = no campaign map to work on (nothing placed) */
static int sup_update(uint8_t *ses)
{
    g_sup_n[0] = g_sup_n[1] = 0; g_sup_dead[0] = g_sup_dead[1] = 0;
    if (!ses || !gar_ensure(ses) || !pts_collect(ses)) return 0;
    int n = g_npt, ord[MAX_PTS], lo = 0x7FFFFFFF, hi = -0x7FFFFFFF, start[MAX_PTS], ns = 0, dist[MAX_PTS];
    uint8_t *first = g_pt[0].p;
    for (int i = 0; i < n; i++) {                               /* name order: the vector's order is not relied on */
        int j = i;
        for (; j > 0 && sup_name_cmp(ord[j - 1], i) > 0; j--) ord[j] = ord[j - 1];
        ord[j] = i;
    }
    for (int i = 0; i < n; i++) g_sup_rank[ord[i]] = i;
    for (int i = 0; i < n; i++) {
        int k = 0;
        uint8_t **nb = *(uint8_t ***)(g_pt[i].p + P_ADJ), **ne = *(uint8_t ***)(g_pt[i].p + P_ADJ + 8);
        for (; nb && nb < ne && k < SUP_NB; nb++) {
            int b = (int)((size_t)(*nb - first) / P_SIZE), j = k, dup = b == i;
            for (int m = 0; m < k; m++) dup |= g_sup_nb[i][m] == b;
            if (dup) continue;
            for (; j > 0 && g_sup_rank[g_sup_nb[i][j - 1]] > g_sup_rank[b]; j--) g_sup_nb[i][j] = g_sup_nb[i][j - 1];
            g_sup_nb[i][j] = (uint16_t)b; k++;
        }
        g_sup_nn[i] = (uint8_t)k;
        if (g_pt[i].col < lo) lo = g_pt[i].col;
        if (g_pt[i].col > hi) hi = g_pt[i].col;
    }
    /* a battle's session has no resolved links (seen Dec 11 2026: the bot was told other assets than the map showed):
       the neighbour names it still holds, else the campaign's lane list */
    int links = 0;
    for (int i = 0; i < n; i++) links += g_sup_nn[i];
    g_sup_src = 0;
    if (!links && n > 1) {
        for (int i = 0; i < n; i++) {
            if (adj_has(g_pt[i].p, "", 0) < 0) continue;
            MsString *b = *(MsString **)(g_pt[i].p + P_ADJN), *e = *(MsString **)(g_pt[i].p + P_ADJN + 8);
            for (; b && b < e; b++) { int k = pt_index(ms_cstr(b), b->size); if (k >= 0) { sup_nb_add(i, k); sup_nb_add(k, i); } }
        }
        for (int i = 0; i < n; i++) links += g_sup_nn[i];
        g_sup_src = 1;
        if (!links) {
            int d = lanes_pick();
            for (int i = 0; d >= 0 && i < cfg_nlane[d]; i++) {
                int a = pt_index(cfg_lane[d][i].a, strlen(cfg_lane[d][i].a)), b = pt_index(cfg_lane[d][i].b, strlen(cfg_lane[d][i].b));
                sup_nb_add(a, b); sup_nb_add(b, a);
            }
            for (int i = 0; i < n; i++) links += g_sup_nn[i];
            g_sup_src = links ? 2 : 3;
        }
    }
    for (int i = 0; i < n; i++) if (2 * (long long)g_pt[ord[i]].col >= (long long)lo + hi + 1) start[ns++] = ord[i];
    if (!ns) for (int i = 0; i < n; i++) start[ns++] = ord[i];
    if (!ns) return 0;                                         /* never take a remainder with an empty start set */
    int turns = *(int32_t *)(ses + S_GAMES);
    if (turns < 0) turns = 0;
    if (turns > 2000) turns = 2000;
    for (int kind = 0; kind < 2; kind++) {
        int cnt = sup_count(kind);
        for (int a = 0; a < cnt; a++) {
            if (sup_is_dead(kind, a, *(int32_t *)(ses + S_GAMES))) { g_sup_dead[kind]++; continue; }
            uint64_t s = mix64(g_gs.key ^ mix64(0x53555000ull + (uint64_t)kind * 256 + (uint64_t)a));
            int at = start[mix64(s) % (uint64_t)ns];
            for (int t = 1; t <= turns; t++) {
                uint64_t r = mix64(s + (uint64_t)t * 0x9E3779B97F4A7C15ull);
                if ((int)(r % 100) >= cfg_supmove || !g_sup_nn[at]) continue;
                at = g_sup_nb[at][(r >> 16) % g_sup_nn[at]];
            }
            if (g_pt[at].own != 'b') {                          /* the walk stands on a lost point: the nearest enemy point */
                int best = -1;
                sup_dist(at, dist);
                for (int i = 0; i < n; i++) {
                    if (g_pt[i].own != 'b' || dist[i] < 0) continue;
                    if (best < 0 || dist[i] < dist[best] || (dist[i] == dist[best] && g_sup_rank[i] < g_sup_rank[best])) best = i;
                }
                if (best < 0) continue;                         /* the enemy holds nothing the walk can reach */
                at = best;
            }
            g_sup_ix[kind][g_sup_n[kind]] = a;
            g_sup_at[kind][g_sup_n[kind]++] = at;
        }
    }
    /* 0.18: a defence: the points whose assets reach the world the enemy attacks */
    g_sup_def = !ses[S_ATTACK];
    memset(g_sup_act, 0, sizeof g_sup_act);
    for (int i = 0; g_sup_def && i < n; i++) {
        if (!g_pt[i].p[P_AVAIL] || g_pt[i].own == 'b') continue;
        sup_dist(i, dist);
        for (int j = 0; j < n; j++) if (dist[j] >= 0 && dist[j] <= cfg_suprange) g_sup_act[j] = 1;
    }
    return 1;
}
/* the enemy assets that reach a point; after sup_update */
static void sup_of(const uint8_t *p, int *air, int *arty)
{
    int dist[MAX_PTS], out[2] = { 0, 0 };
    *air = *arty = 0;
    if (!g_npt || p < g_pt[0].p || (size_t)(p - g_pt[0].p) % P_SIZE || (size_t)(p - g_pt[0].p) / P_SIZE >= (size_t)g_npt) return;
    sup_dist((int)((size_t)(p - g_pt[0].p) / P_SIZE), dist);
    for (int kind = 0; kind < 2; kind++)
        for (int a = 0; a < g_sup_n[kind]; a++) {
            int d = dist[g_sup_at[kind][a]];
            out[kind] += d >= 0 && d <= cfg_suprange;
        }
    *air = out[0]; *arty = out[1];
}
/* 0.18: the enemy assets that sit on a point; after sup_update */
static void sup_here(const uint8_t *p, int *air, int *arty)
{
    int out[2] = { 0, 0 };
    *air = *arty = 0;
    if (!g_npt || p < g_pt[0].p || (size_t)(p - g_pt[0].p) % P_SIZE || (size_t)(p - g_pt[0].p) / P_SIZE >= (size_t)g_npt) return;
    int at = (int)((size_t)(p - g_pt[0].p) / P_SIZE);
    for (int kind = 0; kind < 2; kind++)
        for (int a = 0; a < g_sup_n[kind]; a++) out[kind] += g_sup_at[kind][a] == at;
    *air = out[0]; *arty = out[1];
}
/* where the assets sit and where the links and columns came from, for the log; after sup_update */
static void sup_where(char *out, size_t cap)
{
    static const char *const SRC[] = { "the session's links", "links from the neighbour names", "links from the lane list", "NO links found" };
    size_t k = 0;
    out[0] = 0;
    for (int kind = 0; kind < 2; kind++) {
        k += (size_t)snprintf(out + k, k < cap ? cap - k : 0, "%s on", kind ? " | artillery" : "air");
        if (!g_sup_n[kind]) k += (size_t)snprintf(out + k, k < cap ? cap - k : 0, " nothing");
        for (int a = 0; a < g_sup_n[kind] && k < cap; a++) {
            const MsString *pn = pt_name(g_pt[g_sup_at[kind][a]].p);
            k += (size_t)snprintf(out + k, k < cap ? cap - k : 0, "%s %.*s", a ? "," : "", (int)pn->size, ms_cstr(pn));
        }
    }
    if (k < cap) snprintf(out + k, cap - k, " | %s, columns from the %s", SRC[g_sup_src & 3], g_pt_named ? "point names" : "session");
}
/* 0.18: the assets on a point that the map marks as based there. A turn the user attacks: AssetBases (1 every enemy
   world, 2 scouted ones). A defence: only the assets in reach of the attacked world, AssetBasesDefence (1 scouted or
   not, 2 scouted ones). After sup_update. */
static void sup_base(const uint8_t *p, int scouted, int *ab, int *rb)
{
    *ab = *rb = 0;
    if (g_sup_def) {
        if (!g_npt || p < g_pt[0].p || (size_t)(p - g_pt[0].p) % P_SIZE || (size_t)(p - g_pt[0].p) / P_SIZE >= (size_t)g_npt) return;
        if (!g_sup_act[(size_t)(p - g_pt[0].p) / P_SIZE]) return;
        if (cfg_supdef == 1 || (cfg_supdef == 2 && scouted)) sup_here(p, ab, rb);
        return;
    }
    if (cfg_supbase == 1 || (cfg_supbase == 2 && scouted)) sup_here(p, ab, rb);
}
/* 0.18: an asset is destroyed when the world it sits on becomes the user's. sup_pre (battle end, before the engine's
   function) notes where the live assets sit; sup_reap (after it, and after every later hand-over of cut off worlds
   at the next played-games count) destroys those whose world is now the user's. */
static struct { uint64_t key; int games, n; struct { int kind, ix; char pt[SC_NAME]; } a[2 * MAX_ASSET]; } g_supPre;
static void sup_pre(uint8_t *ses, int games)
{
    g_supPre.n = 0; g_supPre.key = 0;
    if (!cfg_supkill || !cfg_gar || !g_gar_on || !sup_update(ses)) return;
    int k = 0;
    for (int i = 0; i < g_gs.ndead; i++) if (g_gs.dead[i].games < games) g_gs.dead[k++] = g_gs.dead[i];     /* an older save was played on */
    if (k != g_gs.ndead) {
        if (cfg_log) logf_("support assets: battle at turn %d, an older save played on: %d destroyed asset(s) of later turns are back", games, g_gs.ndead - k);
        g_gs.ndead = k; gar_save();
    }
    g_supPre.key = g_gs.key; g_supPre.games = games;
    for (int kind = 0; kind < 2; kind++)
        for (int a = 0; a < g_sup_n[kind]; a++) {
            const MsString *pn = pt_name(g_pt[g_sup_at[kind][a]].p);
            if (pn->size >= SC_NAME) continue;
            g_supPre.a[g_supPre.n].kind = kind; g_supPre.a[g_supPre.n].ix = g_sup_ix[kind][a];
            memcpy(g_supPre.a[g_supPre.n].pt, ms_cstr(pn), pn->size); g_supPre.a[g_supPre.n++].pt[pn->size] = 0;
        }
}
static int sup_reap(uint8_t *ses, const char *why)
{
    uint8_t *b, *e;
    int hit[2] = { 0, 0 };
    char names[240] = "";
    if (!g_supPre.n || !cfg_supkill || !ses || !gar_ensure(ses) || g_gs.key != g_supPre.key) return 0;
    if (*(int32_t *)(ses + S_GAMES) != g_supPre.games + 1 || !ses_points(ses, &b, &e)) return 0;
    for (int i = 0; i < g_supPre.n; i++) {
        int kind = g_supPre.a[i].kind, ix = g_supPre.a[i].ix, mine = 0, dup = 0;
        size_t ln = strlen(g_supPre.a[i].pt);
        for (uint8_t *p = b; p < e; p += P_SIZE) {
            const MsString *pn = (const MsString *)(p + P_NAME), *o = (const MsString *)(p + P_OWNER + NAME_STR);
            if (!ms_ok(pn) || pn->size != ln || memcmp(ms_cstr(pn), g_supPre.a[i].pt, ln)) continue;
            mine = ms_ok(o) && o->size == 1 && ms_cstr(o)[0] == 'a';
            break;
        }
        for (int k = 0; k < g_gs.ndead; k++) dup |= g_gs.dead[k].kind == kind && g_gs.dead[k].ix == ix;
        if (!mine || dup || g_gs.ndead >= MAX_DEAD) continue;
        g_gs.dead[g_gs.ndead].games = g_supPre.games; g_gs.dead[g_gs.ndead].kind = kind; g_gs.dead[g_gs.ndead++].ix = ix;
        hit[kind]++;
        size_t k = strlen(names);
        if (k + ln + 20 < sizeof names) snprintf(names + k, sizeof names - k, "%s%s %d on %s", k ? ", " : "", kind ? "artillery" : "air", ix + 1, g_supPre.a[i].pt);
    }
    if (!hit[0] && !hit[1]) return 0;
    int saved = gar_save();
    if (cfg_log) logf_("support assets: destroyed with the world they sat on at turn %d (%s): %s | destroyed in all: %d%s", g_supPre.games, why, names, g_gs.ndead,
                       saved || !g_gs.file[0] ? "" : " | the store file could not be written: forgotten when the game closes");
    return hit[0] + hit[1];
}
/* destroyed in the battle before this played-games count: for the map's bottom line */
static void sup_killed_now(int games, int *air, int *arty)
{
    *air = *arty = 0;
    if (!cfg_supkill) return;
    for (int i = 0; i < g_gs.ndead; i++) if (g_gs.dead[i].games == games - 1) { if (g_gs.dead[i].kind) (*arty)++; else (*air)++; }
}
static void sup_log(uint8_t *ses)
{
    char line[2][400];
    if (!cfg_log || !sup_update(ses)) return;
    for (int kind = 0; kind < 2; kind++) {
        line[kind][0] = 0;
        for (int a = 0; a < g_sup_n[kind]; a++) {
            const MsString *pn = pt_name(g_pt[g_sup_at[kind][a]].p);
            size_t k = strlen(line[kind]);
            if (k + pn->size + 4 < sizeof line[kind]) snprintf(line[kind] + k, sizeof line[kind] - k, "%s%.*s", a ? ", " : "", (int)pn->size, ms_cstr(pn));
        }
    }
    int act[2] = { 0, 0 };
    for (int kind = 0; kind < 2; kind++) for (int a = 0; a < g_sup_n[kind]; a++) act[kind] += g_sup_def && g_sup_act[g_sup_at[kind][a]];
    logf_("support assets: turn %d | air on %s | artillery on %s | reach %d link(s), move chance %d%% | destroyed: air %d, artillery %d | %s: air %d, artillery %d",
          *(int32_t *)(ses + S_GAMES), line[0][0] ? line[0] : "nothing", line[1][0] ? line[1] : "nothing", cfg_suprange, cfg_supmove, g_sup_dead[0], g_sup_dead[1],
          g_sup_def ? "the user defends, in reach of the attacked world (their bases are marked)" : "the user attacks, in the enemy's attack", act[0], act[1]);
}

/* the link function's call of the availability function (campaign load, new campaign) */
static void hk_avail(uint8_t *ses)
{
    if (cfg_enabled && !g_relinking && ses) {
        int changed = 0;
        if (cfg_lanes) changed += lanes_apply(ses);
        if (cfg_links) changed += links_apply(ses);
        if (changed > 0) {
            /* other neighbour names: the link function runs again from the top (pointers, availability through this
               hook, risk / reward); the caller then only repeats the risk / reward roll */
            g_relinking = 1; f_relink(ses); g_relinking = 0;
            return;
        }
    }
    char own[MAX_PTS];
    int n = cfg_enabled && ses ? own_snapshot(ses, own) : 0;
    if (g_gs.locked) g_gs.loaded = 0;                           /* 0.35 */
    orig_avail(ses);
    if (n) cut_note(ses, own, n);
    if (cfg_enabled && ses) sup_reap(ses, "a world handed over");       /* 0.18: before the map is changed further */
    if (cfg_enabled && cfg_free && ses) free_map(ses);
    if (cfg_enabled && ses) defend_fix(ses);
    if (cfg_enabled && ses) storm_apply(ses);
    if (cfg_enabled && ses) inv_plan(ses);                      /* 0.20: on an attack turn */
}

/* the link function's tail jump to the risk / reward function */
static void hk_risk(uint8_t *ses)
{
    orig_risk(ses);
    if (cfg_enabled && ses && !g_relinking) rw_apply(ses, 0);
    if (cfg_enabled && cfg_gar && g_gar_on && ses && !g_relinking) { gar_apply_risk(ses, 0); sup_log(ses); }
}

/* 0.28: the session remembered at battle start, NULL when it is gone: after leaving a campaign the pointer stayed, and a match
   started next (its first Lua GetVar) or another dll would have read freed memory. Alive = the same point list as at the start. */
static uint8_t *live_ses(void)
{
    if (!g_ses) return NULL;
    if (!IsBadReadPtr(g_ses, S_POINTS + 16) && g_sesPt[0] && PTRV(g_ses, S_POINTS) == g_sesPt[0] && PTRV(g_ses, S_POINTS + 8) == g_sesPt[1]
        && !IsBadReadPtr(g_sesPt[0], P_SIZE)) return g_ses;
    logf_("the last battle's campaign session is gone: no campaign values outside a campaign battle");
    g_ses = NULL; g_pending = 0;
    return NULL;
}

/* 0.39: what the last battle won, for the result screen; kind is written last */
static struct { volatile LONG kind; int pay; char e[RL_NAME]; ULONGLONG at; } g_prize;
static void prize_note(int cond, int pay, int relic, const char *e)
{
    InterlockedExchange(&g_prize.kind, CD_NONE);
    g_prize.pay = pay; g_prize.at = GetTickCount64();
    snprintf(g_prize.e, sizeof g_prize.e, "%s", relic && e ? e : "");
    if (relic || pay > 0) InterlockedExchange(&g_prize.kind, relic ? CD_RELIC : cond);
}

static void *hk_load(uint8_t *research, uint8_t *army, uint8_t *list)
{
    InterlockedExchange(&g_prize.kind, CD_NONE);
    void *r = orig_load(research, army, list);
    if (!cfg_enabled || !army) return r;
    uint8_t *ses = army - S_ARMY;
    if (list != ses + S_UNLOCK) { logf_("battle start: unexpected loader arguments, session not taken"); return r; }
    if (g_garRo || g_gs.locked) g_gs.loaded = 0;                /* 0.35: the store is read again */
    g_ses = ses; g_pending = 1; g_battles++;
    g_sesPt[0] = PTRV(ses, S_POINTS); g_sesPt[1] = PTRV(ses, S_POINTS + 8);
    if (cfg_early) { g_inhook = 1; do_sync(ses, "battle start, EarlySync"); g_inhook = 0; }
    return r;
}

#ifdef CL_GW
/* galactic war test build (-DCL_GW, _tools\gem_galacticwar\build.bat cl): hand the result to gem_galacticwar.dll */
static void gw_report(const char *army, int won, int diff, int attack, int games, uint64_t key)
{
    typedef int (*GwFn)(const char *, int, int, int, int, unsigned long long);
    HMODULE m = GetModuleHandleA("gem_galacticwar.dll");
    GwFn fn = m ? (GwFn)(void *)GetProcAddress(m, "gw_battle_end") : NULL;
    if (!fn) { logf_("galactic war: gem_galacticwar.dll is not loaded, nothing reported"); return; }
    int r = fn(army, won, diff, attack, games, (unsigned long long)key);
    logf_("galactic war: battle handed to gem_galacticwar.dll (%s, %s, a%s, difficulty %d, game %d): %s", army, won ? "won" : "lost",
          attack ? "n attack" : " defence", diff, games, r ? "being sent" : "not sent, see gem_galacticwar.log");
}
#endif

static void *hk_finish(uint8_t *ses, int won)
{
    /* the fought point as it stood in the battle: the engine's function counts the game and may hand the point over */
    int games = 0, reward = -1, cond = CD_NONE; char pt[64] = "", rle[RL_NAME] = "";
#ifdef CL_GW
    char gw_army[12] = ""; int gw_att = 0, gw_diff = -1; uint64_t gw_key = 0;
    if (cfg_enabled && ses) {
        const MsString *ga = (const MsString *)(ses + S_ARMY + NAME_STR);
        if (ms_ok(ga) && ga->size && ga->size < sizeof gw_army) { memcpy(gw_army, ms_cstr(ga), ga->size); gw_army[ga->size] = 0; }
        gw_att = ses[S_ATTACK] != 0; gw_diff = ses_difficulty(ses);
        if (gar_ensure(ses)) gw_key = g_gs.key;
    }
#endif
    if (cfg_enabled && ses) {
        const MsString *sel = (const MsString *)(ses + S_POINT);
        games = *(int32_t *)(ses + S_GAMES);
        later_drop(ses, games);                                 /* 0.28 */
        if (ms_ok(sel) && sel->size && sel->size < sizeof pt) {
            const uint8_t *p = point_of(ses, sel);
            memcpy(pt, ms_cstr(sel), sel->size); pt[sel->size] = 0;
            if (p) reward = *(const int32_t *)(p + P_REWARD);
            if (p && gar_ensure(ses)) cond = cd_of(pt, sel->size);     /* 0.19 */
            if (cond == CD_RELIC) {                             /* 0.27: the unit is drawn from the entries open by the played games, and
                                                                   the engine's function below counts this battle: looked up before it */
                const char *e = rl_raw(pt, sel->size);
                if (e) snprintf(rle, sizeof rle, "%s", e);
            }
        }
        sup_pre(ses, games);                                    /* 0.18: where the enemy's assets sit as the battle ends */
    }
    int fought = cfg_enabled && ses && ses[S_ATTACK] && pt[0];  /* 0.41 */
    void *r = orig_finish(ses, won);
    if (fought && cfg_gar && g_gar_on && gar_ensure(ses) && !gar_scouted(pt, strlen(pt)) && gar_mark(pt, strlen(pt))) {
        gar_save();
        if (cfg_log) logf_("battle %d: %s was fought over to the end: known from now on", g_battles, pt);
    }
    if (cfg_enabled && ses) sup_reap(ses, "the battle");
    if (cfg_enabled && cfg_apply && ses) { g_inhook = 1; do_apply(ses, won & 0xFF); g_inhook = 0; }
    if (cfg_enabled && cfg_gar && g_gar_on && ses) gar_award(ses, won & 0xFF, games, reward, pt);
    int pay = 0, claimed = 0;                                   /* 0.39 */
    if (cfg_enabled && ses) pay = cd_award(ses, won & 0xFF, cond, pt, games);                /* 0.19: a supply cache pays once */
    if (cfg_enabled && ses) { g_inhook = 1; claimed = rl_award(ses, won & 0xFF, cond, pt, *(int32_t *)(ses + S_GAMES), rle); g_inhook = 0; }   /* 0.24 */
    prize_note(cond, pay, claimed, rle);
    if (cfg_enabled && ses) fo_note(ses, games, won & 0xFF, pt);
#ifdef CL_GW
    if (cfg_enabled && ses && gw_army[0]) gw_report(gw_army, won & 0xFF, gw_diff, gw_att, games, gw_key);
#endif
    g_pending = 0;
    return r;
}

/* every Lua GetVar comes through here: the first one after a battle start writes the vars */
static int hk_getvar(void *self, const MsString *name)
{
    if (!cfg_enabled || g_inhook || !name) return orig_getvar(self, name);
    if (g_pending) { g_pending = 0; uint8_t *ls = live_ses(); if (ls) { g_inhook = 1; do_sync(ls, "first Lua GetVar of the battle"); g_inhook = 0; } }
    if (name->size >= 4 && name->size < 240 && name->cap >= name->size && !memcmp(ms_cstr(name), "@cl:", 4)) {
        const char *c = ms_cstr(name) + 4; size_t n = name->size - 4;
        if (n == 3 && !memcmp(c, "ver", 3)) return CL_VERNUM;
        if (n == 4 && !memcmp(c, "sync", 4)) { uint8_t *ls = live_ses(); g_inhook = 1; int u = do_sync(ls, "asked by the Lua"); g_inhook = 0; return u; }
        if (n > 4 && !memcmp(c, "has:", 4)) {
            collect_research();
            const uint8_t *nd = res_node(c + 4, n - 4);
            return nd && nd[RN_UNLOCK] ? 1 : 0;
        }
        return 0;
    }
    return orig_getvar(self, name);
}

/* ---------------------------------------------------------------- map screen */
#define VT(o)        (*(void ***)(o))
#define PTR(o, off)  (*(uint8_t **)((uint8_t *)(o) + (off)))
#define U32(o, off)  (*(uint32_t *)((uint8_t *)(o) + (off)))
enum { SL_VISCHANGED = 5, SL_SHOW = 19, SL_SETTEXT = 25, SL_NOTIFY = 34, SL_FINDCHILD = 60, SL_VUPDATE = 20, SL_VBIND = 69 };
enum { O_DLG_FLAGS = 0x48, EV_ID = 0x08, NOTIFY_ON_CLICK = 7, EV_POINT_CLICK = 7, EV_REFRESH = 9 };
#define CL_CODE_SCOUT 0x474C0001u                       /* our notification code: 'GL' 1 (engine codes are small) */
#define CL_LOC "main_menu2/dynamic_campaign/gem_cl_"

typedef void *(*AnyFn)(void *, void *, void *, void *);
typedef void *(*FindChildFn)(void *dlg, const MsString *name);
typedef void  (*NotifyMapFn)(void *src, void *dst, int cmd, int code);
typedef void  (*ThisFn)(void *self);
typedef void  (*SetTextFn)(void *dlg, const MsString *s);
typedef void *(*LocEntryFn)(const char *key);
typedef const MsString *(*LocTextFn)(void *entry);

static void **V_INSPECT;
static void **V_MAP, **V_PT, **V_PTL, **V_STEXT, **V_MBTN;
static uint32_t O_MAP_OWNER, O_VIEW_SES, O_MAP_WID, O_MAP_SEL, O_W_POINT, O_W_HOVER, O_DLG_NOTIFY, O_DLG_TEXT;
static uint8_t *g_w_setup;                                      /* the point widget's set-up function */
static FindChildFn g_findChild;
static NotifyMapFn g_notifyMap;
static SetTextFn   g_setText;
static LocEntryFn  g_locEntry;
static LocTextFn   g_locText;

static const char SIG_MAP_SHOW[]   = "40 57 48 81 EC A0 00 00 00 48 8B F9 E8 ?? ?? ?? ?? 48 8B CF E8 ?? ?? ?? ?? 48 8B CF E8 ?? ?? ?? ??";
static const char SIG_MAP_BUILD[]  = "40 56 41 54 41 55 41 56 48 83 EC 28 4C 8B A9 ?? ?? ?? ?? 48 8B F1 49 81 C5 ?? ?? ?? ?? 49 8B CD E8";
static const char SIG_MAP_NOTIFY[] =    /* event id 7 a point was clicked, 8 confirm, 9 refresh the point widgets */
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 8B F9 48 8B DA 8B 4A 08 83 E9 07 0F 84 ?? ?? ?? ?? 83 E9 01 0F 84 ?? ?? ?? ?? "
    "83 F9 01 0F 85 ?? ?? ?? ?? 48 8B B7 ?? ?? ?? ?? 48 8B 9F ?? ?? ?? ??";
static const char SIG_MAP_CLICK[]  = "48 8B 9F ?? ?? ?? ?? 48 8B F0 48 3B D8 0F 84 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 33 D2 38 90 ?? ?? ?? ??";
static const char SIG_W_SETUP[]    =    /* (widget, point, session): session+0x248, widget+0x1F8 = the point */
    "40 55 53 56 57 41 55 41 56 41 57 48 8D 6C 24 80 48 81 EC 80 01 00 00 41 0F B6 80 48 02 00 00 48 8B F9 48 89 91 ?? ?? ?? ?? 4D 8B E8";
static const char SIG_W_NEW[]      = "B9 ?? ?? 00 00 E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8B C8 E8 ?? ?? ?? ??";      /* new(size) ; ctor */
static const char SIG_W_STORE[]    = "48 89 8F ?? ?? ?? ?? 48 8B 01 FF 90 98 00 00 00";                          /* widget+x = it ; it->vt[19]() */
static const char SIG_SETTEXT[]    = "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 48 83 7A 18 0F 48 8D 79";
static const char SIG_NOTIFYMAP[]  =
    "48 89 5C 24 10 44 89 4C 24 20 44 89 44 24 18 55 56 57 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 4C 8B 91 ?? ?? ?? ?? "
    "48 8B FA 4C 8B F9 49 8B 02 49 3B C2";
static const char SIG_NOTIFYLIST[] = "48 8B 50 20 48 8D 58 20 48 85 D2 74 ?? 48 3B D7 75 ?? 49 63 C8 48 39 48 10 75 ?? 44 3B 48 18";
static const char SIG_VISIBLE[]    = "8B 43 48 A8 02 75 ?? 83 C8 02 48 8B CB 89 43 48 48 8B 03 FF 50 28";
static const char SIG_LOC_USE[]    = "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 48 8B D0";
static const char SIG_LOC_ENTRY[]  = "40 53 48 81 EC A0 00 00 00";
static const char SIG_LOC_TEXT[]   = "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B 43 50 48 83 C4 20 5B C3";

static int fn_is(const void *fn, const char *sig)
{
    Pat p; pat_parse(&p, sig);
    return in_text(fn) && (size_t)(g_text.p + g_text.n - (const uint8_t *)fn) >= p.n && pat_at(&p, fn);
}

/* after find_all; NULL = found. Nothing here is needed by the garrisons themselves. */
static const char *find_ui(void)
{
    static const struct { void ***vt; const char *name; } classes[] = {
        { &V_MAP, ".?AVeCampaignMap@GUI2@@" }, { &V_PT, ".?AVeGUI_CampaignMapPoint@GUI2@@" },
        { &V_PTL, ".?AVeGUI_CampaignMapPointLarge@GUI2@@" }, { &V_STEXT, ".?AVeStaticText@@" }, { &V_MBTN, ".?AVeMenuButton@GUI2@@" },
    };
    uint8_t *p = NULL;
    g_findChild = NULL; g_notifyMap = NULL; g_setText = NULL; g_locEntry = NULL; g_locText = NULL; g_w_setup = NULL;
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++)
        if (!(*classes[i].vt = find_vtable_rtti(classes[i].name))) return i ? "a map screen class is missing" : "no campaign map screen in this exe";
    V_INSPECT = find_vtable_rtti(".?AVeClickablePictureDialog@@");
    if (V_INSPECT && (!in_text(V_INSPECT[46]) || memcmp(V_INSPECT[46], "\xBA\x07\x00\x00\x00\xE9", 6))) V_INSPECT = NULL;
    uint8_t *show = (uint8_t *)V_MAP[SL_SHOW], *nt = (uint8_t *)V_MAP[SL_NOTIFY];
    if (!fn_is(show, SIG_MAP_SHOW)) return "the map's show function is not recognised (swapped by another dll?)";
    uint8_t *build = rel32(show + 20, 5);
    if (!fn_is(build, SIG_MAP_BUILD)) return "the map's widget builder is not recognised";
    O_MAP_OWNER = rd32(build + 15); O_VIEW_SES = rd32(build + 25);
    if (!fn_is(nt, SIG_MAP_NOTIFY)) return "the map's Notify is not recognised (swapped by another dll?)";
    O_MAP_WID = rd32(nt + 61);
    if (rd32(nt + 54) != O_MAP_WID + 8) return "the map's widget list is not recognised";
    if (pat_find(SIG_MAP_CLICK, nt, 0x300, &p) != 1) return "the map's click handler is not recognised";
    O_MAP_SEL = rd32(p + 3);
    uint8_t *getter = rel32(p + 22, 5);
    if (rd32(p + 31) != P_AVAIL) return "the map's click handler reads another point field";
    if (!in_text(getter) || getter[0] != 0x48 || getter[1] != 0x8B || getter[2] != 0x81 || getter[7] != 0xC3) return "the widget's point getter is not recognised";
    O_W_POINT = rd32(getter + 3);
    uint8_t *setup = NULL;
    if (pat_find(SIG_W_SETUP, g_text.p, g_text.n, &setup) != 1 || rd32(setup + 37) != O_W_POINT) return "the point widget's set-up is not recognised";
    g_w_setup = setup;
    /* the hover panel: new ; eGUI_CampaignMapPointLarge ctor ; mov [widget+x],it ; call it->vt[19] */
    Pat np, sp; pat_parse(&np, SIG_W_NEW); pat_parse(&sp, SIG_W_STORE);
    O_W_HOVER = 0;
    for (uint8_t *q = setup; q < setup + 0x900 && q + np.n < g_text.p + g_text.n && !O_W_HOVER; q++) {
        if (q[0] != 0xB9 || !pat_at(&np, q)) continue;
        uint8_t *ctor = rel32(q + 18, 5); int mine = 0;
        if (!in_text(ctor) || (size_t)(g_text.p + g_text.n - ctor) < 0x300) continue;
        for (uint8_t *c = ctor; c < ctor + 0x2F0 && !mine; c++)
            if (c[0] == 0x48 && c[1] == 0x8D && c[2] == 0x05 && rel32(c, 7) == (uint8_t *)V_PTL) mine = 1;
        if (!mine) continue;
        for (uint8_t *c = q + 23; c < q + 23 + 0x40; c++)
            if (pat_at(&sp, c)) { O_W_HOVER = rd32(c + 3); break; }
    }
    if (!O_W_HOVER) return "the point widget's hover panel is not recognised";
    if (O_MAP_OWNER > 0x1000 || O_VIEW_SES > 0x1000 || O_MAP_WID > 0x1000 || O_MAP_SEL > 0x1000 || O_W_POINT > 0x1000 || O_W_HOVER > 0x1000)
        return "map screen offsets out of range";
    /* dialog basics */
    if (!fn_is(V_MAP[SL_FINDCHILD], "41 B8 FF FF FF FF E9")) return "FindChild not recognised";
    if (pat_find(SIG_VISIBLE, g_text.p, g_text.n, NULL) < 1) return "visibility convention not seen";
    uint8_t *nm = NULL;
    if (pat_find(SIG_NOTIFYMAP, g_text.p, g_text.n, &nm) != 1) return "AddNotifyMapping not found";
    if (pat_find(SIG_NOTIFYLIST, nm, 0x70, NULL) < 1) return "notify mapping list not recognised";
    O_DLG_NOTIFY = rd32(nm + 37);
    uint8_t *stx = (uint8_t *)V_STEXT[SL_SETTEXT];
    if (!fn_is(stx, SIG_SETTEXT)) return "SetText not recognised";
    O_DLG_TEXT = stx[29];
    g_findChild = (FindChildFn)V_MAP[SL_FINDCHILD]; g_notifyMap = (NotifyMapFn)nm; g_setText = (SetTextFn)stx;
    /* localized texts (optional): lea rcx,[key] ; call Entry ; mov rcx,rax ; call Text ; mov rdx,rax */
    uint8_t *cr = find_cstr("main_menu2/dynamic_campaign/clearResearch");
    Pat lp; pat_parse(&lp, SIG_LOC_USE);
    for (size_t i = 0; cr && i + lp.n <= g_text.n; i++) {
        uint8_t *q = g_text.p + i;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x0D || !pat_at(&lp, q) || rel32(q, 7) != cr) continue;
        uint8_t *le = rel32(q + 7, 5), *lt = rel32(q + 15, 5);
        if (fn_is(le, SIG_LOC_ENTRY) && fn_is(lt, SIG_LOC_TEXT)) { g_locEntry = (LocEntryFn)le; g_locText = (LocTextFn)lt; }
        break;
    }
    return NULL;
}

/* ---------------------------------------------------------------- 0.5: map layout by window size, garrison symbols */
#define LAY_DEFAULT "/interface/layout/views/DynamicCampaignMap.xml"
#define SYM_DIR     "/interface/pages/main/dynamic_campaign/sector/"
#define SYM_MARK    SYM_DIR "nato/p_unknown_r"                  /* the mod has the sector map's second pass */
#define SYM_LEN     24

typedef void  (*SetImageFn)(void *layers, int layer, const void *path, int flags);
typedef void *(*PathAssignFn)(void *path, const char *text, size_t len);
typedef void  (*PathFn)(void *path);
typedef unsigned char (*TexExistsFn)(const void *path, void *a, void *b);
typedef struct { MsString s; void *wide; } GPath;               /* engine path: std::string + a cached wide copy */

static void       **V_PIC;
static uint32_t     O_PIC_IMG;
static SetImageFn   g_setImage;
static PathAssignFn g_pathAssign, o_layAssign;
static PathFn       g_pathNorm, g_pathDtor;
static TexExistsFn  g_texExists;
static uint8_t     *g_site_lay;                                 /* E8: the map popup assigns its layout path */
static int          g_okPics;

static const char SIG_LAY_SITE[]    =   /* lea rcx,[path] ; mov r15,rdx ; call Path() ; mov r8d,2E ; lea rdx,[name] ; lea rcx ; call assign ; lea rcx ; call normalise */
    "48 8D 4C 24 40 4C 8B FA E8 ?? ?? ?? ?? 41 B8 2E 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 40 E8 ?? ?? ?? ?? 48 8D 4C 24 40 E8 ?? ?? ?? ??";
static const char SIG_PATH_CTOR[]   = "33 C0 0F 57 C0 0F 11 01 48 89 41 10 48 C7 41 18 0F 00 00 00 88 01 48 89 41 20 48 8B C1 C3";
static const char SIG_PATH_ASSIGN[] = "48 89 5C 24 10 48 89 6C 24 18 56 57 41 57 48 83 EC 20 48 8B 69 18 49 8B F0 4C 8B FA 48 8B D9 4C 3B C5 77";
static const char SIG_PATH_NORM[]   = "40 53 48 81 EC 20 04 00 00 48 8B 41 18 48 8B D9 48 83 F8 0F";
static const char SIG_PATH_DTOR[]   = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 79 20 33 F6 48 8B D9 48 85 FF 74";
static const char SIG_TEX_EXISTS[]  =
    "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 55 48 8D 6C 24 90 48 81 EC 70 01 00 00 48 8B D9 49 8B F0 48 8D 4C 24 30 48 8B FA E8";
static const char SIG_SETIMAGE[]    =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 50 41 8B F9 49 8B E8 44 8B F2 48 8B F1 41 0F BA E1 17";

/* the map popup's layout load and the path functions it uses; NULL = found */
static const char *find_lay(void)
{
    uint8_t *s = NULL, *str = find_cstr(LAY_DEFAULT);
    g_site_lay = NULL; g_pathAssign = NULL; g_pathNorm = NULL;
    if (!str) return "the map layout's name is not in this exe";
    if (pat_find(SIG_LAY_SITE, g_text.p, g_text.n, &s) != 1) return "the map popup's layout load is not recognised";
    if (rel32(s + 19, 7) != str) return "the map popup loads another layout";
    uint8_t *ct = rel32(s + 8, 5), *as = rel32(s + 31, 5), *nr = rel32(s + 41, 5);
    if (!fn_is(ct, SIG_PATH_CTOR) || !fn_is(as, SIG_PATH_ASSIGN) || !fn_is(nr, SIG_PATH_NORM)) return "the path functions are not recognised";
    g_site_lay = s + 31; g_pathAssign = (PathAssignFn)as; g_pathNorm = (PathFn)nr;
    return NULL;
}

/* pictures: SetImage, the member it works on, the path destructor, the picture check; after find_lay; NULL = found */
/* 0.21: the engine's 2D interface sound (what a button's click and the matchmaking chime use):
   play(handle out, name) with a sound-name object (std::string + a wide copy at +0x20, 0x28 bytes) made the engine's
   way: ctor, assign(text, len), finish, play, dtor. All five from the call sites that build a name and play it. */
typedef void *(*SndObjFn)(void *obj);
typedef void *(*SndAssignFn)(void *obj, const char *text, size_t len);
typedef void *(*SndPlayFn)(void *out, void *name);
static SndObjFn    g_sndCtor, g_sndFin, g_sndDtor;
static SndAssignFn g_sndAssign;
static SndPlayFn   g_sndPlay;
static int g_snd_plays, g_snd_missing;
static const char SIG_SND_PLAY[] =     /* category 5 (2D interface) passed on the stack */
    "40 53 48 83 EC ?? F3 0F 10 05 ?? ?? ?? ?? 48 8D 44 24 ?? F3 0F 10 0D ?? ?? ?? ?? 4C 8B C2 F3 0F 11 44 24 ?? 48 8B D9 "
    "F3 0F 10 05 ?? ?? ?? ?? 48 8B D1 48 C7 44 24 30 00 00 00 00 48 8D 0D ?? ?? ?? ?? 48 89 44 24 28 45 33 C9 F3 0F 11 44 24 ?? "
    "F3 0F 11 4C 24 ?? C7 44 24 20 05 00 00 00 E8";
static const char SIG_SND_CTOR[] = "33 C0 0F 57 C0 0F 11 01 48 89 41 10 48 C7 41 18 0F 00 00 00 88 01 48 89 41 20 48 8B C1 C3";
static const char *const SIG_SND_SITE[2] = {   /* ctor ; mov r8d,len ; lea rdx,text ; assign ; finish ; play ; dtor (game / editor) */
    "E8 ?? ?? ?? ?? 41 B8 ?? 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? "
    "48 8D 54 24 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 4C 24 ?? E8",
    "E8 ?? ?? ?? ?? 90 41 B8 ?? 00 00 00 48 8D 15 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 "
    "48 8D 54 24 ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 48 8D 4C 24 ?? E8" };
static int g_snd_sites;
static const char *find_snd(void)
{
    uint8_t *pl = NULL, *f[5] = { 0 };
    g_sndCtor = g_sndFin = g_sndDtor = NULL; g_sndAssign = NULL; g_sndPlay = NULL; g_snd_sites = 0;
    if (!g_text.p) return "no .text section";
    if (pat_find(SIG_SND_PLAY, g_text.p, g_text.n, &pl) != 1) return "the interface sound call is not recognised";
    for (int v = 0; v < 2; v++) {
        Pat p; pat_parse(&p, SIG_SND_SITE[v]);
        int at[5], k = 0;
        for (size_t i = 0; i < p.n && k < 5; i++) if (p.m[i] && p.b[i] == 0xE8 && (i + 1 == p.n || !p.m[i + 1])) at[k++] = (int)i;
        if (k != 5) return "bad site pattern";
        for (size_t i = 0; i + p.n + 4 <= g_text.n; i++) {
            if (g_text.p[i] != 0xE8 || !pat_at(&p, g_text.p + i)) continue;
            uint8_t *t[5];
            for (int j = 0; j < 5; j++) t[j] = rel32(g_text.p + i + at[j], 5);
            if (t[3] != pl) continue;
            if (!g_snd_sites) memcpy(f, t, sizeof f);
            else for (int j = 0; j < 5; j++) if (t[j] != f[j]) return "the sound name helpers differ between call sites";
            g_snd_sites++;
        }
    }
    if (g_snd_sites < 2) return "fewer than two call sites build a sound name";
    Pat c; pat_parse(&c, SIG_SND_CTOR);
    if (f[0] < g_text.p || f[0] + c.n > g_text.p + g_text.n || !pat_at(&c, f[0])) return "the sound name constructor is not recognised";
    for (int j = 1; j < 5; j++) if (f[j] < g_text.p || f[j] >= g_text.p + g_text.n || f[j] == f[0]) return "a sound name helper is outside the code";
    g_sndCtor = (SndObjFn)f[0]; g_sndAssign = (SndAssignFn)f[1]; g_sndFin = (SndObjFn)f[2]; g_sndPlay = (SndPlayFn)pl; g_sndDtor = (SndObjFn)f[4];
    return NULL;
}
/* plays "gui/cl/..." once; the engine's handle (-1 = no such sound: the file is missing or the game was not restarted) */
static int snd_play(const char *name)
{
    if (!g_sndPlay || !name || !*name) return -2;
    __attribute__((aligned(16))) uint8_t nm[0x40], out[0x40];
    memset(nm, 0, sizeof nm); memset(out, 0xFF, sizeof out);
    g_sndCtor(nm); g_sndAssign(nm, name, strlen(name)); g_sndFin(nm);
    g_sndPlay(out, nm);
    g_sndDtor(nm);
    int h; memcpy(&h, out, 4);
    g_snd_plays++; if (h == -1) g_snd_missing++;
    return h;
}
static uint32_t g_snd_rng = 0x9E3779B9u;
static int snd_rand(int n)
{
    g_snd_rng ^= GetTickCount(); g_snd_rng ^= g_snd_rng << 13; g_snd_rng ^= g_snd_rng >> 17; g_snd_rng ^= g_snd_rng << 5;
    return n > 0 ? (int)(g_snd_rng % (uint32_t)n) : 0;
}
static const char *const map_armies[] = { "ig", "sm", "tg", "csm" };
static int map_army(const uint8_t *ses, int enemy)
{
    const MsString *a = ses ? (const MsString *)(ses + (enemy ? S_ENEMY : S_ARMY) + NAME_STR) : NULL;
    if (!a || !ms_ok(a)) return -1;
    for (int i = 0; i < (int)ARRAYSIZE(map_armies); i++)
        if (a->size == strlen(map_armies[i]) && !_strnicmp(ms_cstr(a), map_armies[i], a->size)) return i;
    return -1;
}
static const char *snd_who(const uint8_t *ses)
{
    int i = map_army(ses, 0);
    return i < 0 ? NULL : map_armies[i];
}
/* 0.34: the voice lines' <who> = the user's army id as the save names it (ig, tyr, ork ...), lower case; any army.
   NULL = no army id, or one with a character that is no letter, digit, '_' or '-' (never put in a sound name) */
static const char *snd_voice(const uint8_t *ses, char *out, size_t cap)
{
    const MsString *a = ses ? (const MsString *)(ses + S_ARMY + NAME_STR) : NULL;
    if (!a || !ms_ok(a) || !a->size || a->size >= cap) return NULL;
    const char *s = ms_cstr(a);
    for (size_t i = 0; i < a->size; i++) {
        char c = (char)tolower((unsigned char)s[i]);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return NULL;
        out[i] = c;
    }
    out[a->size] = 0;
    return out;
}
static int snd_name(int ev, const char *who, char *out, size_t cap)        /* who NULL = effect; 0 = none configured */
{
    int n = cfg_snd_n[ev][who ? 0 : 1];
    if (!n) return 0;
    char lo[16]; size_t i = 0;
    for (const char *e = SE_NAME[ev]; *e && i + 1 < sizeof lo; e++) lo[i++] = (char)tolower((unsigned char)*e);
    lo[i] = 0;
    snprintf(out, cap, "gui/cl/%s_%s_%d", lo, who ? who : "fx", 1 + snd_rand(n));
    return 1;
}
/* one map event: its effect and the user's voice line */
static void snd_event(int ev, const uint8_t *ses)
{
    if (!cfg_snd || !g_sndPlay || ev < 0 || ev >= SE_N) return;
    char a[48] = "", b[48] = "", army[16];
    const char *who = snd_voice(ses, army, sizeof army);       /* 0.34: any army (was ig / sm / tg / csm only) */
    int ha = -2, hb = -2;
    if (snd_name(ev, NULL, a, sizeof a)) ha = snd_play(a);
    if (who && snd_name(ev, who, b, sizeof b)) hb = snd_play(b);
    if (cfg_log && (ha == -1 || hb == -1 || g_snd_plays <= 12))
        logf_("map sound: %s | %s -> %d | %s -> %d%s", SE_NAME[ev], a[0] ? a : "(no effect)", ha, b[0] ? b : who ? "(no voice)" : "(no army id in the save)", hb,
              ha == -1 || hb == -1 ? " | -1 = the engine has no such sound: file missing, or the game was not restarted after it was added" : "");
}
/* the map opens on a new turn: once per campaign and turn */
static uint64_t g_snd_turn = ~0ull;
static void snd_turn(uint8_t *ses)
{
    if (!cfg_snd || !g_sndPlay || !ses || !gar_ensure(ses)) return;
    int games = *(int32_t *)(ses + S_GAMES);
    uint64_t t = g_gs.key ^ ((uint64_t)(uint32_t)games << 1) ^ (ses[S_ATTACK] ? 1 : 0);
    if (t == g_snd_turn) return;
    g_snd_turn = t;
    int inv = cfg_inv && cfg_alerts && ses[S_ATTACK] && g_gs.inv_t[0] && g_gs.inv_games == games + 1;
    int storm = cfg_storm && g_storm.on && g_storm.pt[0] && g_storm.key == g_gs.key && g_storm.games == games;
    snd_event(!ses[S_ATTACK] ? SE_DEFEND : inv ? SE_INVASION : SE_ATTACK, ses);
    if (storm) snd_event(SE_STORM, ses);
}

static const char *find_pics(void)
{
    uint8_t *si = NULL, *dt = NULL, *ex = NULL;
    g_setImage = NULL; g_pathDtor = NULL; g_texExists = NULL; O_PIC_IMG = 0;
    if (!g_pathAssign || !g_pathNorm) return "the path functions are not known";
    if (!(V_PIC = find_vtable_rtti(".?AVePictureDialog@@"))) return "picture class not found";
    if (pat_find(SIG_SETIMAGE, g_text.p, g_text.n, &si) != 1) return "SetImage not found";
    if (pat_find(SIG_PATH_DTOR, g_text.p, g_text.n, &dt) != 1) return "path destructor not found";
    if (pat_find(SIG_TEX_EXISTS, g_text.p, g_text.n, &ex) != 1) return "picture check not found";
    /* callers: add rcx,IMG | lea rcx,[rbx+IMG] ; xor r9d,r9d ; xor edx,edx ; call SetImage */
    static const char *const forms[2] = { "48 81 C1 ?? ?? ?? ?? 45 33 C9 33 D2 E8", "48 8D 8B ?? ?? ?? ?? 45 33 C9 33 D2 E8" };
    uint32_t off[8]; int cnt[8], k = 0;
    for (int f = 0; f < 2; f++) {
        Pat p; pat_parse(&p, forms[f]);
        for (uint8_t *q = g_text.p; q + p.n + 4 <= g_text.p + g_text.n; q++) {
            if (q[0] != p.b[0] || !pat_at(&p, q) || rel32(q + 12, 5) != si) continue;
            uint32_t v = rd32(q + 3); int j;
            for (j = 0; j < k && off[j] != v; j++) ;
            if (j == k) { if (k == 8) return "picture image member ambiguous"; off[k] = v; cnt[k++] = 0; }
            cnt[j]++;
        }
    }
    int best = -1, second = 0;
    for (int j = 0; j < k; j++) if (best < 0 || cnt[j] > cnt[best]) best = j;
    for (int j = 0; j < k; j++) if (j != best && cnt[j] > second) second = cnt[j];
    if (best < 0 || cnt[best] < 10 || second * 5 > cnt[best] || off[best] < 0x40 || off[best] > 0x800) return "picture image member not found";
    O_PIC_IMG = off[best];
    g_setImage = (SetImageFn)si; g_pathDtor = (PathFn)dt; g_texExists = (TexExistsFn)ex;
    return NULL;
}

/* ---- 0.8: a dialog's location, size, parent and hint, read from the engine's own property code ---- */
#define I32(o, off)  (*(int32_t *)((uint8_t *)(o) + (off)))
static uint32_t O_DLG_LOC, O_DLG_PARENT, O_DLG_HINT;            /* location x, y ; size w, h follow at +8 */
static int      SL_MOVED, SL_HINTED, g_okLoc, g_okHint;
static const char SIG_LOC_SET[]  =      /* the Location property: cmp both ints ; mov [dlg+loc],new ; jmp vt[moved] */
    "48 8B 0A 8B 81 ?? ?? 00 00 41 39 00 75 0C 8B 81 ?? ?? 00 00 41 39 40 04 74 11 49 8B 00 48 89 81 ?? ?? 00 00 48 8B 01 48 FF 60 ??";
static const char SIG_LOC_RES[]  =      /* a "center" / "end" location against the parent's size */
    "40 53 48 83 EC 20 4C 8B 81 ?? ?? 00 00 48 8B D9 8B 89 ?? ?? 00 00 4D 85 C0 74 ?? 81 E9 00 00 00 10 74 ?? 83 F9 01 75 ?? "
    "41 8B 80 ?? ?? 00 00 2B 83 ?? ?? 00 00";
static const char SIG_HINT_SET[] =      /* the Hint property: compare the new text with the string at dlg+hint */
    "48 8B D8 49 8D BE ?? ?? 00 00 48 8B D0 48 83 78 18 0F 76 03 48 8B 10 48 83 7F 18 0F 48 8B CF 76 03 48 8B 0F 4C 8B 47 10 48 8B 70 10";
static const char SIG_HINT_CB[]  = "49 8B 06 49 8B CE FF 90 ?? ?? 00 00";                  /* dlg->vt[hint changed]() */

/* NULL = found */
static const char *find_loc(void)
{
    uint8_t *s = NULL, *r = NULL;
    O_DLG_LOC = 0; O_DLG_PARENT = 0; SL_MOVED = 0; g_okLoc = 0;
    if (!g_text.p) return "no .text section";
    if (pat_find(SIG_LOC_SET, g_text.p, g_text.n, &s) != 1) return "the location setter is not recognised";
    uint32_t x = rd32(s + 5), y = rd32(s + 16), st = rd32(s + 32);
    if (y != x + 4 || st != x || x <= O_DLG_FLAGS || x > 0x400 || (s[42] & 7) || s[42] >= 0x80) return "the location setter reads other fields";
    if (pat_find(SIG_LOC_RES, g_text.p, g_text.n, &r) != 1) return "the location resolver is not recognised";
    uint32_t par = rd32(r + 9);
    if (rd32(r + 18) != x || rd32(r + 43) != x + 8 || rd32(r + 49) != x + 8 || par <= x + 0x10 || par > 0x400) return "the location resolver reads other fields";
    O_DLG_LOC = x; O_DLG_PARENT = par; SL_MOVED = s[42] / 8; g_okLoc = 1;
    return NULL;
}
/* after find_loc: the hint is the string right behind a dialog's location and size; NULL = found */
static const char *find_hint(void)
{
    Pat p;
    int n = 0, slot = 0; uint32_t off = 0;
    O_DLG_HINT = 0; SL_HINTED = 0; g_okHint = 0;
    if (!g_okLoc) return "the dialog's location is not known";
    if (!g_pathAssign) return "the string assign is not known";
    pat_parse(&p, SIG_HINT_SET);
    for (uint8_t *q = g_text.p; q + p.n + 0x90 <= g_text.p + g_text.n; q++) {
        if (q[0] != p.b[0] || !pat_at(&p, q)) continue;
        uint32_t o = rd32(q + 6);
        uint8_t *c = NULL;
        if (o < O_DLG_LOC + 0x10 || o > O_DLG_LOC + 0x30) continue;
        if (pat_find(SIG_HINT_CB, q, 0x90, &c) != 1) continue;
        uint32_t d = rd32(c + 8);
        if ((d & 7) || d > 0x200) continue;
        n++; off = o; slot = (int)(d / 8);
    }
    if (n != 1) return n ? "the hint setter is ambiguous" : "the hint setter is not recognised";
    O_DLG_HINT = off; SL_HINTED = slot; g_okHint = 1;
    return NULL;
}

/* is this vtable ePictureDialog's or that of a class built on it (single inheritance, the picture at offset 0)?
   Read from the class's RTTI base list; the last answer is remembered. */
static int vt_is_picture(void **vt)
{
    static void **last; static int lastOk;
    if (!V_PIC || !vt) return 0;
    if (vt == V_PIC) return 1;
    if (vt == last) return lastOk;
    int ok = 0;
    if (in_rdata(vt - 1)) {
        const uint8_t *col = (const uint8_t *)vt[-1], *pcol = (const uint8_t *)V_PIC[-1];
        if (in_rdata(col) && in_rdata(col + 20) && rd32(col) == 1 && rd32(col + 4) == 0) {
            uint32_t want = rd32(pcol + 12);
            const uint8_t *chd = g_base + rd32(col + 16);
            if (in_rdata(chd) && in_rdata(chd + 12)) {
                uint32_t n = rd32(chd + 8);
                const uint8_t *arr = g_base + rd32(chd + 12);
                if (n <= 64 && in_rdata(arr) && in_rdata(arr + 4 * n))
                    for (uint32_t i = 0; i < n && !ok; i++) {
                        const uint8_t *bcd = g_base + rd32(arr + 4 * i);
                        if (!in_rdata(bcd) || !in_rdata(bcd + 16)) break;
                        ok = rd32(bcd) == want && rd32(bcd + 8) == 0 && rd32(bcd + 12) == 0xFFFFFFFFu;
                    }
            }
        }
    }
    last = vt; lastOk = ok;
    return ok;
}

/* 0 small (the game's own file name), 1 medium, 2 large: the biggest the game window has room for */
static int lay_pick(int w, int h)
{
    if (cfg_layout >= 1 && cfg_layout <= 3) return cfg_layout - 1;
    if (w >= cfg_lay_l[0] && h >= cfg_lay_l[1]) return 2;
    if (w >= cfg_lay_m[0] && h >= cfg_lay_m[1]) return 1;
    return 0;
}

/* 0.22: the dotted link of a support symbol: 1 = to the regiment's symbol (j), 2 = to its world (k), 0 = none */
static int link_kind(const char *prim, const char *sup) { return !sup[0] ? 0 : prim[0] ? 1 : 2; }
/* the four slots of a map point: primary, secondary, air support, artillery support ("" = nothing shown).
   side: 'r' / 'g' = the enemy's colour on the map. An enemy point the user can attack and has not scouted gets "?".
   0.18: ab / rb = an air / artillery asset sits on the point itself: its base mark, scouted or not. */
static void sym_pick(const Gar *g, int enemy, int scouted, int avail, int air, int arty, int ab, int rb, char side, char out[4][SYM_LEN])
{
    static const char *const PRIM[] = { "", "inf", "arm", "mech", "airaslt" }, *const SEC[] = { "", "arm", "at", "art", "aa", "airaslt", "lveh" };
    for (int i = 0; i < 4; i++) out[i][0] = 0;
    if (!enemy) return;
    if (ab) strcpy(out[2], "a_air_base");
    if (rb) strcpy(out[3], "a_offmap_base");
    if (!scouted) { if (avail) snprintf(out[0], SYM_LEN, "p_unknown_%c", side); return; }
    if (g->prim >= 1 && g->prim <= 4) snprintf(out[0], SYM_LEN, "p_%s_%c_%d", PRIM[g->prim], side, g->str < 1 ? 1 : g->str > 3 ? 3 : g->str);
    if (g->sec >= 1 && g->sec <= 6) snprintf(out[1], SYM_LEN, "s_%s_%c", SEC[g->sec], side);
    if (air && !ab) strcpy(out[2], "a_air");
    if (arty && !rb) strcpy(out[3], "a_offmap");
}

static BOOL CALLBACK lay_enum_win(HWND w, LPARAM lp)
{
    DWORD pid = 0; RECT r; int *best = (int *)lp;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(w) || !GetClientRect(w, &r)) return TRUE;
    int cw = r.right - r.left, ch = r.bottom - r.top;
    if ((long long)cw * ch > (long long)best[0] * best[1]) { best[0] = cw; best[1] = ch; }
    return TRUE;
}
/* does the game have this picture (a path without the extension)? */
static int tex_exists(const char *path)
{
    if (!g_texExists || !g_pathDtor || !g_pathAssign || !g_pathNorm) return 0;
    GPath p; memset(&p, 0, sizeof p); p.s.cap = 15;
    g_pathAssign(&p, path, strlen(path)); g_pathNorm(&p);
    int r = g_texExists(&p, NULL, NULL) != 0;
    g_pathDtor(&p);
    return r;
}

static char g_lay_path[64];
static int  g_lay_now = -1, g_lay_logs;
/* the map popup asks for its layout: the file made for this window */
static void *hk_lay_assign(void *path, const char *text, size_t len)
{
    static const size_t n = sizeof LAY_DEFAULT - 1;
    if (!cfg_enabled || !cfg_mapui || !text || len != n || memcmp(text, LAY_DEFAULT, n)) return o_layAssign(path, text, len);
    int sz[2] = { 0, 0 };
    EnumWindows(lay_enum_win, (LPARAM)sz);
    int want = lay_pick(sz[0], sz[1]), v = want;
    if (v > 0 && !cfg_layout && !tex_exists(SYM_MARK)) v = 0;              /* an older mod has no bigger layout */
    memcpy(g_lay_path, LAY_DEFAULT, n + 1);
    g_lay_path[n - 5] = "pML"[v];
    if (cfg_log && (v != g_lay_now || g_lay_logs < 2) && g_lay_logs < 12) {
        g_lay_logs++;
        logf_("map layout: game window %d x %d -> %s%s (MapLayout=%d, medium from %d x %d, large from %d x %d)", sz[0], sz[1], g_lay_path + 24,
              want != v ? " - the mod has no sector map art, so the bigger layout is not used" : "", cfg_layout,
              cfg_lay_m[0], cfg_lay_m[1], cfg_lay_l[0], cfg_lay_l[1]);
    }
    g_lay_now = v;
    return o_layAssign(path, g_lay_path, n);
}

/* ---------------------------------------------------------------- 0.7: the chart's planet by world type, the shuffle's finder */
#define PT_PRE "/interface/pages/main/dynamic_campaign/map_point_"
#define PT_DIR SYM_DIR "world/"

static uint8_t     *g_site_pt;                                  /* E8 in the point widget's set-up: its picture path */
static PathAssignFn o_ptAssign;
static int        (*g_artCheck)(const char *path) = tex_exists;
static struct { char type[16]; int has; } g_wart[8];
static int          g_nwart, g_pt_logs, g_ptpic_on;             /* g_ptpic_on: the planet pictures' patch is written */

static const char SIG_PT_PIC[] =        /* Path() ; assign(path, text, len) ; normalise ; widget->vt[0x250](widget, &path) ; rdi = the widget */
    "48 8D 4C 24 20 48 8B D8 E8 ?? ?? ?? ?? 48 83 7B 20 0F 48 8D 53 08 76 04 48 8B 53 08 4C 8B 43 18 48 8D 4C 24 20 E8 ?? ?? ?? ?? "
    "48 8D 4C 24 20 E8 ?? ?? ?? ?? 48 8B 07 48 8D 54 24 20 48 8B CF FF 90 50 02 00 00";
static const char SIG_GEN_LAND[]    =   /* lea rdx,[record+20h] ; ctor(tmp) ; lea rcx,[point+28h] ; assign ; dtor(tmp) */
    "48 8D 53 20 48 8D 4C 24 78 E8 ?? ?? ?? ?? 48 8D 4F 28 48 8D 54 24 78 E8 ?? ?? ?? ?? 48 8D 4C 24 78 E8 ?? ?? ?? ??";
static const char SIG_DEAL_SITE[]   = "48 BE AB AA AA AA AA AA AA 2A 49 8B CD E8 ?? ?? ?? ?? 48 8B 5C 24 20 48 85 DB 74";
static const char SIG_DEAL_FN[]     = "48 89 4C 24 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 ?? ?? ?? ?? 48 81 EC ?? ?? ?? ?? 4C 8B F1 E8";
static const char SIG_DEAL_KEY[]    = "4D 8D 67 28";                                              /* lea r12,[point+28h]: the dealer's key */
static const char SIG_NAME_CTOR[]   = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 33 ED 48 8D 41 08 48 89 29";
static const char SIG_NAME_ASSIGN[] = "48 89 5C 24 08 57 48 83 EC 20 48 8B FA 48 8B D9 48 3B CA 74";
static const char SIG_NAME_DTOR[]   = "48 83 C1 38 E9";

/* the campaign generator's world type code and its call of the map dealer; after find_all; NULL = found */
static const char *find_worlds(void)
{
    uint8_t *s = NULL, *c = NULL;
    f_nameCtor = NULL; f_nameAssign = NULL; f_nameDtor = NULL; g_site_deal = NULL; f_deal = NULL;
    if (!g_text.p) return "no .text section";
    int n = pat_find(SIG_GEN_LAND, g_text.p, g_text.n, &s);
    if (n != 1) return n ? "the generator's world type code is ambiguous" : "the generator's world type code is not found";
    uint8_t *ct = rel32(s + 9, 5), *as = rel32(s + 23, 5), *dt = rel32(s + 33, 5);
    if (!fn_is(ct, SIG_NAME_CTOR) || !fn_is(as, SIG_NAME_ASSIGN) || !fn_is(dt, SIG_NAME_DTOR)) return "the name functions are not recognised";
    size_t span = (size_t)(g_text.p + g_text.n - s);
    if (pat_find(SIG_DEAL_SITE, s, span < 0x1000 ? span : 0x1000, &c) != 1) return "the generator's map deal call is not found";
    uint8_t *site = c + 13, *deal = rel32(site, 5);
    if (!fn_is(deal, SIG_DEAL_FN)) return "the map dealer is not recognised";
    span = (size_t)(g_text.p + g_text.n - deal);
    if (pat_find(SIG_DEAL_KEY, deal, span < 0x600 ? span : 0x600, NULL) < 1) return "the map dealer reads another point field";
    f_nameCtor = (NameCtorFn)ct; f_nameAssign = (NameAssignFn)as; f_nameDtor = (NameDtorFn)dt;
    g_site_deal = site; f_deal = (MapFn)deal;
    return NULL;
}
/* the point widget's picture path; after find_lay and find_ui; NULL = found */
static const char *find_ptpic(void)
{
    uint8_t *s = NULL;
    g_site_pt = NULL;
    if (!g_pathAssign || !g_pathNorm) return "the path functions are not known";
    if (!g_w_setup || !O_W_POINT) return "the point widget's set-up is not known";
    size_t span = (size_t)(g_text.p + g_text.n - g_w_setup);
    if (pat_find(SIG_PT_PIC, g_w_setup, span < 0x400 ? span : 0x400, &s) != 1) return "the point picture's path code is not recognised";
    if (rel32(s + 37, 5) != (uint8_t *)g_pathAssign || rel32(s + 47, 5) != (uint8_t *)g_pathNorm) return "the point picture's path code calls other functions";
    g_site_pt = s + 37;
    return NULL;
}
/* does the mod have chart pictures for this world type? asked once a type */
static int world_art(const char *type)
{
    for (int i = 0; i < g_nwart; i++) if (!strcmp(g_wart[i].type, type)) return g_wart[i].has;
    char path[160];
    snprintf(path, sizeof path, PT_DIR "%s/map_point_none_ig", type);
    int has = g_artCheck(path);
    if (g_nwart < 8) { strcpy(g_wart[g_nwart].type, type); g_wart[g_nwart++].has = has; }
    if (cfg_log) logf_("planet pictures: world type '%s': %s", type, has ? "the mod has its pictures (sector/world/<type>/map_point_*)" : "no pictures in the mod: the game's own reward pictures stay");
    return has;
}
/* 0.8: "<reward>_<army>" of the picture each point widget asked for: the badge under the world's name */
#define BDG_MAX 512
static struct { const uint8_t *w; char sfx[24]; } g_bdg[BDG_MAX];
static int g_nbdg, g_bdgNext;
static void bdg_note(const uint8_t *w, const char *sfx, size_t len)
{
    int i;
    for (i = 0; i < g_nbdg && g_bdg[i].w != w; i++) ;
    if (i == g_nbdg) { if (g_nbdg < BDG_MAX) g_nbdg++; else i = g_bdgNext++ % BDG_MAX; }
    g_bdg[i].w = w; g_bdg[i].sfx[0] = 0;
    if (!len || len >= sizeof g_bdg[i].sfx) return;
    for (size_t k = 0; k < len; k++) if (!(islower((unsigned char)sfx[k]) || isdigit((unsigned char)sfx[k]) || sfx[k] == '_')) return;
    memcpy(g_bdg[i].sfx, sfx, len); g_bdg[i].sfx[len] = 0;
}
/* "" = none: a headquarters, the user's own world, a picture of the game's own */
static const char *bdg_of(const uint8_t *w)
{
    for (int i = 0; i < g_nbdg; i++) if (g_bdg[i].w == w) return strncmp(g_bdg[i].sfx, "none_", 5) ? g_bdg[i].sfx : "";
    return "";
}
/* the point widget asks for its picture: the planet of the world's type. w = the widget (handed on by the stub). */
static void *hk_pt_assign(void *path, const char *text, size_t len, uint8_t *w)
{
    static char buf[200];
    static const size_t n = sizeof PT_PRE - 1;
    if (w) bdg_note(w, "", 0);
    if (cfg_enabled && cfg_planets && text && w && O_W_POINT && len > n && len < 100 && !memcmp(text, PT_PRE, n)) {
        const uint8_t *p = PTR(w, O_W_POINT);
        char type[16];
        if (p && land_of(p, type, sizeof type) && world_art(type)) {
            int k = snprintf(buf, sizeof buf, PT_DIR "%s/map_point_%.*s", type, (int)(len - n), text + n);
            if (k > 0 && k < (int)sizeof buf) {
                if (cfg_log && g_pt_logs < 3) { g_pt_logs++; logf_("planet pictures: %.*s -> %s", (int)len, text, buf); }
                bdg_note(w, text + n, len - n);
                return o_ptAssign(path, buf, (size_t)k);
            }
        }
    }
    return o_ptAssign(path, text, len);
}

#ifndef CL_TEST
static void ui_visible(uint8_t *d, int v)
{
    if (((U32(d, O_DLG_FLAGS) >> 1) & 1u) == (uint32_t)(v != 0)) return;
    U32(d, O_DLG_FLAGS) = (U32(d, O_DLG_FLAGS) & ~2u) | (v ? 2u : 0u);
    ((ThisFn)VT(d)[SL_VISCHANGED])(d);
}
static uint8_t *ui_child(void *dlg, const char *name) { MsString s; ms_set(&s, name); return g_findChild(dlg, &s); }
/* 1 = the text child is there */
static int ui_text(void *dlg, const char *child, const char *text)
{
    uint8_t *d = ui_child(dlg, child);
    if (!d || VT(d) != V_STEXT) return 0;
    const MsString *cur = (const MsString *)(d + O_DLG_TEXT);
    if (ms_any(cur, 4096) && cur->size == strlen(text) && !memcmp(ms_cstr(cur), text, cur->size)) return 1;   /* unchanged: no relayout */
    MsString s; ms_set(&s, text);
    g_setText(d, &s);
    return 1;
}
/* MSVC std::list node: next, prev, value ; notify mapping value: command (int64), code, destination dialog */
static int ui_mapped(uint8_t *btn, void *view, uint32_t code)
{
    uint8_t *head = PTR(btn, O_DLG_NOTIFY);
    if (!head) return 0;
    int n = 0;
    for (uint8_t *node = PTR(head, 0); node && node != head && n < 256; node = PTR(node, 0), n++) {
        void *dst = PTR(node, 0x20);
        if ((!dst || dst == view) && *(int64_t *)(node + 0x10) == NOTIFY_ON_CLICK && U32(node, 0x18) == code) return 1;
    }
    return 0;
}
/* localized text of gem_cl_<key>, else the English one given */
static void L(const char *key, const char *fallback, char *out, size_t cap)
{
    char k[96];
    const char *t = fallback;
    snprintf(k, sizeof k, CL_LOC "%s", key);
    if (g_locEntry) {
        void *e = g_locEntry(k);
        const MsString *s = e ? g_locText(e) : NULL;
        if (s && ms_any(s, 200) && s->size && strcmp(ms_cstr(s), k)) t = ms_cstr(s);
    }
    snprintf(out, cap, "%s", t);
}
/* 0.24: a unit set entry's display name: desc/squad/<entry>, desc/entity/<entry> (also without a "(side)" suffix), else the entry */
static void unit_label(const char *e, char *out, size_t cap)
{
    char base[RL_NAME], k[96];
    snprintf(base, sizeof base, "%s", e);
    char *par = strchr(base, '(');
    snprintf(out, cap, "%s", e);
    if (!g_locEntry) return;
    static const char *const PRE[] = { "desc/squad/", "desc/entity/" };
    for (int v = 0; v < 2; v++)
        for (int i = 0; i < 2; i++) {
            if (v && !par) break;
            if (v) *par = 0;
            snprintf(k, sizeof k, "%s%s", PRE[i], base);
            void *en = g_locEntry(k);
            const MsString *t = en ? g_locText(en) : NULL;
            if (t && ms_any(t, 200) && t->size && strcmp(ms_cstr(t), k)) { snprintf(out, cap, "%s", ms_cstr(t)); return; }
        }
}
#else
static const char *const *t_loc;                               /* test: key (without gem_cl_), text, ..., NULL */
static void L(const char *key, const char *fallback, char *out, size_t cap)
{
    for (const char *const *p = t_loc; p && *p; p += 2) if (!strcmp(p[0], key)) { snprintf(out, cap, "%s", p[1]); return; }
    snprintf(out, cap, "%s", fallback);
}
static const char *t_label;                                     /* test: the display name of every unit */
static void unit_label(const char *e, char *out, size_t cap) { snprintf(out, cap, "%s", t_label ? t_label : e); }
#endif
/* 0.26: the names a world type is SHOWN by: text key gem_cl_world_names_<type>, one name per line in the order of the
   ini's Names_<type>, the way the soldier name lists are kept (names/<voice>/first). Line i is the text of the type's
   i-th name; a line left empty, or missing, shows the English name. Lines end at a real line break or a written "\n".
   (0.25 had one key per name, gem_cl_world_<slug>.) Read once per type, once the game has the list. */
#define WN_SHOW 96
#define WN_LIST 8192
static struct { int done, n; char *nm[MAX_WNAME]; char buf[WN_LIST]; } g_wnl[MAX_WTYPE];
static void wn_lists_reset(void) { for (int i = 0; i < MAX_WTYPE; i++) g_wnl[i].done = 0; }
#ifndef CL_TEST
static int L_list(const char *key, char *out, size_t cap)      /* 1 = the game has the text */
{
    char k[96];
    snprintf(k, sizeof k, CL_LOC "%s", key);
    if (!g_locEntry) return 0;
    void *e = g_locEntry(k);
    const MsString *s = e ? g_locText(e) : NULL;
    if (!s || !ms_any(s, cap - 1) || !s->size || !strcmp(ms_cstr(s), k)) return 0;
    snprintf(out, cap, "%s", ms_cstr(s));
    return 1;
}
#else
static int L_list(const char *key, char *out, size_t cap)
{
    for (const char *const *p = t_loc; p && *p; p += 2) if (!strcmp(p[0], key)) { snprintf(out, cap, "%s", p[1]); return 1; }
    return 0;
}
#endif
static const char *wn_list_get(int t, int idx)
{
    if (t < 0 || t >= MAX_WTYPE || idx < 0) return NULL;
    if (!g_wnl[t].done) {
        char key[48];
        snprintf(key, sizeof key, "world_names_%s", cfg_wt[t].type);
        g_wnl[t].n = 0;
        if (!L_list(key, g_wnl[t].buf, sizeof g_wnl[t].buf)) return NULL;          /* not (yet) there: asked again */
        g_wnl[t].done = 1;
        char *p = g_wnl[t].buf;
        while (*p && g_wnl[t].n < MAX_WNAME) {
            char *b = p, *e;
            while (*p && *p != '\n' && *p != '\r' && !(p[0] == '\\' && p[1] == 'n')) p++;
            e = p;
            if (*p == '\r' && p[1] == '\n') { *p = 0; p += 2; } else if (*p == '\\') { *p = 0; p += 2; } else if (*p) *p++ = 0;
            while (*b == ' ' || *b == '\t') b++;
            while (e > b && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
            *e = 0;
            g_wnl[t].nm[g_wnl[t].n++] = b;
        }
        logf_("names: %d shown name(s) for world type %s", g_wnl[t].n, cfg_wt[t].type);
    }
    return idx < g_wnl[t].n && g_wnl[t].nm[idx][0] ? g_wnl[t].nm[idx] : NULL;
}
/* 0.26: the name a world is SHOWN by: its line in its type's list, else the stored (English) name. The store, the
   logs and cl_world_name / cl_battle_world keep the English name. */
static const char *wn_show(const char *name)
{
    if (!name || !name[0]) return name;
#ifndef CL_TEST
    if (!g_locEntry) return name;
#endif
    for (int t = 0; t < cfg_nwt; t++)
        for (int i = 0; i < cfg_wt[t].nname; i++)
            if (!strcmp(cfg_wt[t].name[i], name)) { const char *s = wn_list_get(t, i); return s ? s : name; }
    return name;
}
/* 0.26: the shown name for other dlls (GEM UnitHistory 0.33: THEATRE box, battle log); returns its length */
__declspec(dllexport) int cl_world_shown(const char *name, char *out, int cap)
{
    if (!out || cap <= 0) return 0;
    const char *s = name ? wn_show(name) : NULL;
    snprintf(out, (size_t)cap, "%s", s ? s : "");
    return (int)strlen(out);
}
/* 0.23: the counter beside the Scout button ("" = not shown) */
static void scouts_text(int show, int left, char *out, size_t cap)
{
    char lab[64];
    out[0] = 0;
    if (!show) return;
    L("scouts_left", "Scouts left", lab, sizeof lab);
    snprintf(out, cap, "%s: %d", lab, left < 0 ? 0 : left);
}
/* 0.19: a battle condition's line ("" = none); "{n}" in the text = cache_mp(). At most about 195 px of techno_narrow 18:
   the popup row ends at the world picture's type label */
static void cd_text(int cd, char *out, size_t cap)
{
    char t[120];
    out[0] = 0;
    if (cd == CD_RELIC) return;                                 /* 0.24: rl_text() */
    if (cd == CD_FORT) L("cond_fort", "Fortified: defender +1 per wave", t, sizeof t);
    else if (cd == CD_CACHE) L("cond_cache", "Supply cache: +{n} MP on a win", t, sizeof t);
    else if (cd == CD_AMMO) L("cond_ammo", "Ammo cache: +{n} AP on a win", t, sizeof t);
    else return;
    const char *n = strstr(t, "{n}");
    if (n) snprintf(out, cap, "%.*s%d%s", (int)(n - t), t, cd == CD_AMMO ? cache_ap(g_gs_games) : cache_mp(g_gs_games), n + 3);
    else snprintf(out, cap, "%s", t);
}
/* 0.39: the result screen's line ("" = nothing won) */
static void prize_text(int kind, char *out, size_t cap)
{
    char t[200], v[200];
    out[0] = 0;
    if (kind == CD_CACHE) L("won_cache", "Supply Cache Captured: +{n} MP", t, sizeof t);
    else if (kind == CD_AMMO) L("won_ammo", "Ammo Cache Captured: +{n} AP", t, sizeof t);
    else if (kind == CD_RELIC) L("won_relic", "STC Recovered: {u}", t, sizeof t);
    else return;
    if (kind == CD_RELIC) unit_label(g_prize.e, v, sizeof v); else snprintf(v, sizeof v, "%d", g_prize.pay);
    const char *m = strstr(t, kind == CD_RELIC ? "{u}" : "{n}");
    if (m) snprintf(out, cap, "%.*s%s%s", (int)(m - t), t, v, m + 3);
    else snprintf(out, cap, "%s", t);
}
/* 0.24: the condition line of a shown world, relics included ("STC PRESENT: {u}" since 0.24c, {u} = the unit's display name) */
static void cd_line(const uint8_t *p, char *out, size_t cap)
{
    int cd = cd_shown(p);
    out[0] = 0;
    if (cd != CD_RELIC) { cd_text(cd, out, cap); return; }
    const MsString *pn = (const MsString *)(p + P_NAME);
    const char *e = rl_raw(ms_cstr(pn), pn->size);
    if (!e) return;
    char t[120], u[160];                                        /* 0.35: ru / ua names with their weapon tags reach 116 bytes */
    L("cond_relic", "STC PRESENT: {u}", t, sizeof t);              /* 0.24c: relic = STC */
    unit_label(e, u, sizeof u);
    const char *at = strstr(t, "{u}");
    if (at) snprintf(out, cap, "%.*s%s%s", (int)(at - t), t, u, at + 3);
    else snprintf(out, cap, "%s %s", t, u);
}
/* "Death Korps of Krieg" and "Infantry, Artillery" */
static void gar_parts(const Gar *g, char *doc, size_t dcap, char *force, size_t fcap)
{
    static const char *const DOC[]  = { "", "Blood Pact", "Moebian 6th", "Cadian Shock Troops", "Elysian Drop Troops", "Death Korps of Krieg", "Steel Legion" };
    static const char *const PRIM[] = { "", "Infantry", "Armour", "Mechanized", "Air Assault" };
    static const char *const SEC[]  = { "", "Armour", "Anti-tank guns", "Artillery", "Anti-air", "Air assault", "Light vehicles" };
    char key[24], prim[64] = "", sec[64] = "";
    doc[0] = 0;
    if (g->doc > 0) { snprintf(key, sizeof key, "doc_%d", g->doc); L(key, g->doc < 7 ? DOC[g->doc] : "", doc, dcap); }
    if (g->prim >= 1 && g->prim <= 4) { snprintf(key, sizeof key, "prim_%d", g->prim); L(key, PRIM[g->prim], prim, sizeof prim); }
    if (g->sec >= 1 && g->sec <= 6) { snprintf(key, sizeof key, "sec_%d", g->sec); L(key, SEC[g->sec], sec, sizeof sec); }
    snprintf(force, fcap, "%s%s%s", prim, sec[0] ? ", " : "", sec);
}
/* 0.11: "Infantry Battalion with Artillery Support": the unit by the size mark over its symbol (strength 1 / 2 / 3 =
   I company, II battalion, III regiment), the secondary force as its support */
static void gar_unit(const Gar *g, char *out, size_t cap)
{
    static const char *const UNIT[5][4] = { { "", "", "", "" },
                                            { "", "Infantry Company", "Infantry Battalion", "Infantry Regiment" },
                                            { "", "Armoured Company", "Armoured Battalion", "Armoured Regiment" },
                                            { "", "Mechanized Company", "Mechanized Battalion", "Mechanized Regiment" },
                                            { "", "Air Assault Company", "Air Assault Battalion", "Air Assault Regiment" } };
    static const char *const WITH[] = { "", "with Armour Support", "with Anti-Tank Support", "with Artillery Support", "with Anti-Air Support",
                                        "with Air Assault Support", "with Light Vehicle Support" };
    char key[24], u[96] = "", w[96] = "";
    out[0] = 0;
    if (g->prim < 1 || g->prim > 4) return;
    int st = g->str < 1 ? 1 : g->str > 3 ? 3 : g->str;
    snprintf(key, sizeof key, "unit_%d_%d", g->prim, st); L(key, UNIT[g->prim][st], u, sizeof u);
    if (g->sec >= 1 && g->sec <= 6) { snprintf(key, sizeof key, "with_%d", g->sec); L(key, WITH[g->sec], w, sizeof w); }
    snprintf(out, cap, "%s%s%s", u, w[0] ? " " : "", w);
}
/* "Death Korps of Krieg: Infantry Battalion with Artillery Support" */
static void gar_text(const Gar *g, char *out, size_t cap)
{
    char doc[96], unit[200];
    gar_parts(g, doc, sizeof doc, unit, sizeof unit);
    gar_unit(g, unit, sizeof unit);
    snprintf(out, cap, "%s%s%s", doc, doc[0] && unit[0] ? ": " : "", unit);
}
#define TIP_AIR  "Warning: AIR ASSETS operating in this AO"
#define TIP_ARTY "Warning: FIRES active in this AO"
#define TIP_AIR_BASE  "AIR ASSETS based here: capture to destroy"      /* 0.18 */
#define TIP_ARTY_BASE "FIRES based here: capture to destroy"
/* 0.13: the map's alerts */
#define HEAD_DEF   "++ ENEMY OFFENSIVE DETECTED ++"
#define HEAD_DEF2  "UNDER ASSAULT  //  ALL FORCES TO DEFENSIVE STATIONS"
#define WARN_INC   "WARNING: ENEMY INCURSION"
#define WARN_STORM "WARP STORM DETECTED: WARP ROUTES SEVERED"
/* 0.20: invasion warnings (the attack turn before the enemy's) */
#define WARN_INV_T "INVASION EXPECTED NEXT TURN"
#define WARN_INV_S "INVASION FORCES MASSING"
#define HEAD_INV   "++ ENEMY INVASION FORCES MASSING ++"
#define HEAD_INV2  "THREATENED  //  TAKE {s} TO DISRUPT THE ASSAULT"
#define INV_DISR   "Invasion disrupted: the enemy attacks with one unit fewer per wave"
/* "{s}" in a text -> `with` */
static void tok_rep(const char *in, const char *with, char *out, size_t cap)
{
    const char *n = strstr(in, "{s}");
    if (n) snprintf(out, cap, "%.*s%s%s", (int)(n - in), in, with, n + 3);
    else snprintf(out, cap, "%s", in);
}
/* 0.25: UTF-8 safe; Cyrillic (ru / ua) letters too; never cuts a character */
static void upcase(const char *in, char *out, size_t cap)
{
    const unsigned char *s = (const unsigned char *)(in ? in : "");
    size_t i = 0, o = 0;
    if (!cap) return;
    while (s[i]) {
        unsigned char a = s[i], b = s[i + 1];
        if (a < 0x80) { if (o + 1 >= cap) break; out[o++] = (char)toupper(a); i++; continue; }
        size_t len = a >= 0xF0 ? 4 : a >= 0xE0 ? 3 : a >= 0xC0 ? 2 : 1;
        for (size_t k = 1; k < len; k++) if (!s[i + k]) { len = k; break; }
        if (o + len >= cap) break;
        if (len == 2) {
            if (a == 0xD0 && b >= 0xB0 && b <= 0xBF) b -= 0x20;                         /* a..p */
            else if (a == 0xD1 && b >= 0x80 && b <= 0x8F) { a = 0xD0; b += 0x20; }      /* r..ya */
            else if (a == 0xD1 && b >= 0x90 && b <= 0x9F) { a = 0xD0; b -= 0x10; }      /* yo, ua i / yi / ye */
            else if (a == 0xD2 && b == 0x91) b = 0x90;                                  /* ua g */
            out[o++] = (char)a; out[o++] = (char)b; i += 2; continue;
        }
        memcpy(out + o, s + i, len); o += len; i += len;
    }
    out[o] = 0;
}
/* the headline's second row: "SOWEN REACH UNDER ASSAULT  //  ALL FORCES TO DEFENSIVE STATIONS" */
static void alert_head2(const char *world, char *out, size_t cap)
{
    char a[160], w[WN_SHOW] = "";
    L("head_def2", HEAD_DEF2, a, sizeof a);
    if (world && world[0]) upcase(world, w, sizeof w);
    else L("head_world", "A WORLD", w, sizeof w);
    snprintf(out, cap, "%s %s", w, a);
}
/* a lane glows when one end is the world under attack and the other a world of the enemy that no storm shuts */
static int alert_lane(int defence, int aAttacked, int aEnemy, int aStorm, int bAttacked, int bEnemy, int bStorm)
{
    return defence && ((aAttacked && bEnemy && !bStorm) || (bAttacked && aEnemy && !aStorm));
}
/* Flight IDs always name the departure world first, including reverse timers. */
static void convoy_id(char *id, size_t cap, int n, const MsString *src, const MsString *dst, int army)
{
    snprintf(id, cap, "cv%d_%.*s__%.*s_%s", n, (int)src->size, ms_cstr(src), (int)dst->size, ms_cstr(dst), map_armies[army]);
}
static int convoy_army(const uint8_t *ses, const uint8_t *src, int storm)
{
    const MsString *o = (const MsString *)(src + P_OWNER + NAME_STR);
    if (storm || !ms_ok(o) || o->size != 1) return -1;
    char side = ms_cstr(o)[0];
    return side == 'a' || side == 'b' ? map_army(ses, side == 'b') : -1;
}
#ifndef CL_TEST
/* "air support, off-map artillery"; empty when the campaign has no support assets at all; after sup_update */
static int g_baseArt;                                           /* 0.18: the mod has the base marks */
/* 0.18: scouted 0 = only what an unscouted world shows: the assets based on it. An enemy world on a defence shows
   its bases only, scouted or not. */
static void sup_text(const uint8_t *p, int scouted, char *out, size_t cap)
{
    char a[64] = "", b[64] = "";
    int air = 0, arty = 0, ab, rb, full = scouted && !(g_sup_def && pt_enemy(p));
    out[0] = 0;
    if (!g_sup_n[0] && !g_sup_n[1]) return;
    sup_base(p, scouted, &ab, &rb);
    if (!full && !ab && !rb) return;
    if (full) sup_of(p, &air, &arty);
    if (ab) L("sup_air_base", "air support based here", a, sizeof a);
    else if (air) L("sup_air", "air support", a, sizeof a);
    if (rb) L("sup_arty_base", "off-map artillery based here", b, sizeof b);
    else if (arty) L("sup_arty", "off-map artillery", b, sizeof b);
    if (!a[0] && !b[0]) L("sup_none", "no air or artillery support", a, sizeof a);
    snprintf(out, cap, "%s%s%s", a, a[0] && b[0] ? ", " : "", b);
}
/* 0.9: the support assets as warnings, one per row (the popup's rows, the symbols' hints); after sup_update */
static void sup_warn(const uint8_t *p, int scouted, char *a, size_t acap, char *b, size_t bcap)
{
    int air = 0, arty = 0, ab, rb;
    a[0] = 0; b[0] = 0;
    if (!g_sup_n[0] && !g_sup_n[1]) return;
    sup_base(p, scouted, &ab, &rb);
    if (scouted && !(g_sup_def && pt_enemy(p))) sup_of(p, &air, &arty);
    if (ab) L("tip_air_base", TIP_AIR_BASE, a, acap);
    else if (air) L("tip_air", TIP_AIR, a, acap);
    if (rb) L("tip_arty_base", TIP_ARTY_BASE, a[0] ? b : a, a[0] ? bcap : acap);
    else if (arty) L("tip_arty", TIP_ARTY, a[0] ? b : a, a[0] ? bcap : acap);
}

static uint8_t *ui_session(uint8_t *view)
{
    uint8_t *owner = PTR(view, O_MAP_OWNER);
    return owner ? owner + O_VIEW_SES : NULL;
}
/* the widget's map point, checked against the session's points */
static uint8_t *ui_point(const uint8_t *ses, uint8_t *w)
{
    uint8_t *b, *e;
    if (!w || VT(w) != V_PT || !ses_points(ses, &b, &e)) return NULL;
    uint8_t *p = PTR(w, O_W_POINT);
    return p >= b && p < e && (size_t)(p - b) % P_SIZE == 0 ? p : NULL;
}
/* the selected widget's point; the pointer is only followed when it is one of the view's widgets */
static uint8_t *ui_selected(const uint8_t *ses, uint8_t *view)
{
    uint8_t **wb = *(uint8_t ***)(view + O_MAP_WID), **we = *(uint8_t ***)(view + O_MAP_WID + 8), *sel = PTR(view, O_MAP_SEL);
    if (!sel || !wb || we <= wb || ((uintptr_t)we - (uintptr_t)wb) % 8 || we - wb > MAX_PTS) return NULL;
    for (; wb < we; wb++) if (*wb == sel) return ui_point(ses, sel);
    return NULL;
}

/* ---- 0.5: garrison symbols: the layout's slots "gs<points>_<point>_p / _s / _a / _r" ---- */
#define SYM_CACHE 480
static struct { uint8_t *d; char name[SYM_LEN]; } g_symc[SYM_CACHE];
static int g_nsymc, g_symArt, g_symOdd, g_bdgArt, g_cdArt, g_cdAmmo, g_tipOdd, g_popOdd, g_popMoved, g_popLogs;
/* 1 = the slot is in the layout. A slot's picture (sector/<dir><name>) is only set when it changes; "" clears it. */
static int sym_set(void *view, const char *id, const char *dir, const char *name)
{
    uint8_t *d = ui_child(view, id);
    if (d && !vt_is_picture(VT(d))) g_symOdd++;                 /* the id is there, as something that is no picture */
    if (!d || !vt_is_picture(VT(d))) return 0;
    int i;
    for (i = 0; i < g_nsymc && g_symc[i].d != d; i++) ;
    if (i < g_nsymc && !strcmp(g_symc[i].name, name)) return 1;
    GPath p; memset(&p, 0, sizeof p); p.s.cap = 15;
    if (name[0]) {
        char path[160];
        snprintf(path, sizeof path, SYM_DIR "%s%s", dir, name);
        g_pathAssign(&p, path, strlen(path)); g_pathNorm(&p);
    }
    g_setImage(d + O_PIC_IMG, 0, &p, 0);
    g_pathDtor(&p);
    if (i == g_nsymc && g_nsymc < SYM_CACHE) g_symc[g_nsymc++].d = d;
    if (i < g_nsymc) snprintf(g_symc[i].name, sizeof g_symc[i].name, "%s", name);
    return 1;
}
/* 0.8: the hint of a hit area of the layout ("gs<points>_<point>_t<slot>": an unseen picture over a symbol, hidden
   until it has a hint). 1 = the area is in the layout */
static int tip_set(void *view, const char *id, const char *text)
{
    uint8_t *d = ui_child(view, id);
    if (!d || !vt_is_picture(VT(d))) return 0;
    if (!g_okHint || !cfg_hints) { ui_visible(d, 0); return 1; }
    MsString *cur = (MsString *)(d + O_DLG_HINT);
    if (!ms_any(cur, 4096)) { g_tipOdd++; return 0; }
    size_t n = strlen(text);
    if (cur->size != n || memcmp(ms_cstr(cur), text, n)) {
        g_pathAssign(cur, text, n);
        ((ThisFn)VT(d)[SL_HINTED])(d);
    }
    ui_visible(d, n != 0);
    return 1;
}
#endif
/* the hints of a world's four symbols, as sym_pick shows them. 0.11: the primary symbol's hint is the garrison in
   full: "Moebian 6th: Infantry Battalion with Artillery Support" */
#define TIP_LEN 240
static void tip_pick(const Gar *g, int enemy, int scouted, int avail, int air, int arty, int ab, int rb, char out[4][TIP_LEN])
{
    static const char *const SEC[] = { "", "Armour", "Anti-tank guns", "Artillery", "Anti-air", "Air assault", "Light vehicles" };
    char a[136], b[96], key[24];
    for (int i = 0; i < 4; i++) out[i][0] = 0;
    if (!enemy) return;
    if (ab) { L("tip_air_base", TIP_AIR_BASE, out[2], TIP_LEN); air = 0; }
    if (rb) { L("tip_arty_base", TIP_ARTY_BASE, out[3], TIP_LEN); arty = 0; }
    if (!scouted) { if (avail) L("tip_unknown", "Garrison not scouted: select the world and send a scout, or attack it", out[0], TIP_LEN); return; }
    if (g->prim >= 1 && g->prim <= 4) gar_text(g, out[0], TIP_LEN);
    if (g->sec >= 1 && g->sec <= 6) {
        L("tip_sec", "Secondary force", a, sizeof a);
        snprintf(key, sizeof key, "sec_%d", g->sec); L(key, SEC[g->sec], b, sizeof b);
        snprintf(out[1], TIP_LEN, "%s: %s", a, b);
    }
    if (air) L("tip_air", TIP_AIR, out[2], TIP_LEN);
    if (arty) L("tip_arty", TIP_ARTY, out[3], TIP_LEN);
}
/* the hint of a reward badge: sfx = "<reward>_<army>" */
/* 0.24c: the reward's word of a badge suffix ("factory_ig" -> rw_factory: "Manufactorum"); "" = none */
static void rw_name(const char *sfx, char *out, size_t cap)
{
    static const char *const RW[5][2] = { { "airfield", "Dropfield" }, { "ammodepot", "Forge" }, { "bonus", "Blessing" },
                                          { "factory", "Manufactorum" }, { "research", "Research" } };
    char word[24], key[32];
    const char *us = strrchr(sfx, '_');
    size_t n = us ? (size_t)(us - sfx) : strlen(sfx);
    out[0] = 0;
    if (!n || n >= sizeof word) return;
    memcpy(word, sfx, n); word[n] = 0;
    const char *fb = word;
    for (int i = 0; i < 5; i++) if (!strcmp(word, RW[i][0])) fb = RW[i][1];
    snprintf(key, sizeof key, "rw_%s", word);
    L(key, fb, out, cap);
}
/* 0.29: the selected point uses the same localized strings as its hover panel.
   Nothing from a widget survives this refresh. The engine owns the cash breakdown. */
typedef struct {
    char world[WN_SHOW], planet[24], risk[12], badge[24], prize[96];
    char unit[256], force[256], support[192], support2[192], cond[192];
} Brief;

static void brief_set(Brief *b, const uint8_t *p, const char *name, const char *badge,
                      const char *unit, const char *force, const char *air, const char *fires, const char *cond)
{
    char land[32];
    int risk = *(const int32_t *)(p + P_RISK);
    memset(b, 0, sizeof *b);
    if (land_of(p, land, sizeof land) && (!strcmp(land,"agri") || !strcmp(land,"forge") || !strcmp(land,"hive")))
        strcpy(b->planet, land);
    if (risk >= 0 && risk <= 2) snprintf(b->risk, sizeof b->risk, "skulls%d", risk);
    if (badge[0] && strlen(badge) < sizeof b->badge) {
        strcpy(b->badge, badge);
        rw_name(badge, b->prize, sizeof b->prize);
    }
    snprintf(b->world, sizeof b->world, "%s", name ? name : "");
    snprintf(b->unit, sizeof b->unit, "%s", unit);
    snprintf(b->force, sizeof b->force, "%s", force);
    snprintf(b->support, sizeof b->support, "%s", air);
    snprintf(b->support2, sizeof b->support2, "%s", fires);
    snprintf(b->cond, sizeof b->cond, "%s", cond);
}


/* 0.34: read-only inspection uses the point name, never a saved widget or a battle selection. */
#define CL_CODE_RETURN  0x474C0002u
#define CL_CODE_INSPECT 0x474C0100u
static char g_inspect[SC_NAME];
static int inspect_allowed(const uint8_t *p)
{
    const MsString *o = (const MsString *)(p + P_OWNER + NAME_STR), *nm = pt_name(p);
    return !p[P_AVAIL] && ms_ok(o) && o->size == 1 && ms_cstr(o)[0] == 'a'
           && ms_ok(nm) && nm->size && nm->size < SC_NAME;
}
static uint8_t *inspect_at(const uint8_t *ses, unsigned i)
{
    uint8_t *b, *end;
    if (!ses || !ses_points(ses,&b,&end) || i >= (size_t)(end-b)/P_SIZE) return NULL;
    b += i*P_SIZE;
    return inspect_allowed(b) ? b : NULL;
}
static void inspect_toggle(const uint8_t *p)
{
    if (!p || !inspect_allowed(p)) return;
    const MsString *nm=pt_name(p);
    if (!strcmp(g_inspect,ms_cstr(nm))) g_inspect[0]=0;
    else snprintf(g_inspect,sizeof g_inspect,"%.*s",(int)nm->size,ms_cstr(nm));
}
static void inspect_brief(Brief *b, const uint8_t *ses, uint8_t *p, char *kind, size_t cap, int storm, int invasion)
{
    const MsString *nm=pt_name(p);
    const char *id=ms_cstr(nm), *world=cfg_names ? wn_show(wn_get(id,nm->size)) : NULL;
    brief_set(b,p,world && *world ? world : id,"","","","","","");
    b->risk[0]=0;
    if (!strcmp(b->planet,"agri")) L("kind_agri","Agri-world",kind,cap);
    else if (!strcmp(b->planet,"forge")) L("kind_forge","Forge world",kind,cap);
    else if (!strcmp(b->planet,"hive")) L("kind_hive","Hive world",kind,cap);
    else if (!land_of(p,kind,cap)) kind[0]=0;
    int lanes=0, hostile=0;
    uint8_t *q,*end;
    if (ses_points(ses,&q,&end)) for (;q<end;q+=P_SIZE) {
        const MsString *other=pt_name(q);
        if (q!=p && ms_ok(other) && adj_has(p,ms_cstr(other),other->size)==1) {
            lanes++; hostile+=pt_enemy(q);
        }
    }
    char label[72],links[56],enemy[56];
    if (!strcmp(id,"hq_a")) L("home","Headquarters",label,sizeof label);
    else if (hostile) L("front","Front line",label,sizeof label);
    else L("rear","Rear area",label,sizeof label);
    L("lanes","Routes",links,sizeof links);
    L("adj_enemy","Enemy",enemy,sizeof enemy);
    snprintf(b->unit,sizeof b->unit,"%s   /   %s %d   /   %s %d",label,links,lanes,enemy,hostile);
    int k=rl_find(id,nm->size);
    if (k>=0) {
        char unit[128];
        unit_label(g_gs.rl[k].e,unit,sizeof unit);
        switch(g_gs.rl[k].given) {
            case 0: L("stc_wait","STC pending",label,sizeof label); break;
            case 1: L("stc_given","STC awarded",label,sizeof label); break;
            case 3: L("stc_fail","STC grant failed",label,sizeof label); break;
            case 4: L("stc_sold","STC sold",label,sizeof label); break;
            default: L("stc_claim","STC claimed",label,sizeof label); break;
        }
        snprintf(b->force,sizeof b->force,"%s: %s",label,unit);
    } else if (cd_shown(p)==CD_RELIC) {
        const char *e=rl_raw(id,nm->size);
        char unit[128];
        unit_label(e ? e : "",unit,sizeof unit);
        L("stc_open","Unclaimed STC",label,sizeof label);
        snprintf(b->force,sizeof b->force,"%s: %s",label,unit);
    } else {
        cd_line(p,b->force,sizeof b->force);
        if (!b->force[0]) L("no_cond","No special conditions",b->force,sizeof b->force);
    }
    if (invasion) L("warn_inv_target",WARN_INV_T,b->support,sizeof b->support);
    if (storm) L("inspect_storm","Warp storm",invasion ? b->support2 : b->support,sizeof b->support);
}

#ifndef CL_TEST
/* The native button is disabled and has no hover panel. Keep it that way. */
static uint8_t *inspect_hit(void *view,int n,const MsString *nm)
{
    char id[64];
    snprintf(id,sizeof id,"ci%d_%.*s",n,(int)nm->size,ms_cstr(nm));
    uint8_t *hit=ui_child(view,id);
    return hit && V_INSPECT && VT(hit)==V_INSPECT ? hit : NULL;
}
static uint8_t *inspect_bind(void *view,uint8_t *ses,int ready,const char *why)
{
    uint8_t *p,*end,*active=NULL,*back=ui_child(view,"btn_cl_return");
    int count=0,own=0;
    if (!V_INSPECT || !back || VT(back)!=V_MBTN || !ses || !ses_points(ses,&p,&end)) { g_inspect[0]=0; return NULL; }
    int n=(int)((end-p)/P_SIZE);
    for (int i=0;p<end;p+=P_SIZE,i++) {
        const MsString *nm=pt_name(p);
        if (!ms_ok(nm) || !nm->size || nm->size>=SC_NAME) continue;
        int on=ready && inspect_allowed(p);
        own+=on;
        uint8_t *hit=inspect_hit(view,n,nm);
        if (!hit) continue;
        if (on) {
            uint32_t code=CL_CODE_INSPECT+(unsigned)i;
            if (!ui_mapped(hit,view,code)) g_notifyMap(hit,view,NOTIFY_ON_CLICK,(int)code);
            if (!strcmp(g_inspect,ms_cstr(nm))) active=p;
            count++;
        }
        ui_visible(hit,on);
    }
    if (!active) g_inspect[0]=0;
    if (!ui_mapped(back,view,CL_CODE_RETURN)) g_notifyMap(back,view,NOTIFY_ON_CLICK,CL_CODE_RETURN);
    ui_visible(back,active!=NULL);
    if (cfg_log && why) logf_("map inspection: %d/%d friendly worlds clickable",count,own);
    return active;
}
static void tip_reward(const char *sfx, int scouts, char *out, size_t cap)
{
    static const char *const RW[5][2] = { { "airfield", "Dropfield" }, { "ammodepot", "Forge" }, { "bonus", "Blessing" },
                                          { "factory", "Manufactorum" }, { "research", "Research" } };
    char word[24], key[32], a[64], b[96];
    const char *us = strrchr(sfx, '_');
    size_t n = us ? (size_t)(us - sfx) : strlen(sfx);
    out[0] = 0;
    if (!n || n >= sizeof word) return;
    memcpy(word, sfx, n); word[n] = 0;
    if (scouts > 0 && !strcmp(word, "airfield")) { L("airfield", "Airfield: scouts for a win", b, sizeof b); snprintf(out, cap, "%s +%d", b, scouts); return; }
    const char *fb = word;
    for (int i = 0; i < 5; i++) if (!strcmp(word, RW[i][0])) fb = RW[i][1];
    snprintf(key, sizeof key, "rw_%s", word);
    L("tip_reward", "Reward", a, sizeof a); L(key, fb, b, sizeof b);
    snprintf(out, cap, "%s: %s", a, b);
}
/* 0.8: the hover panel beside its world. The layout's marker "gs<points>_<point>_h" holds where the panel's top left
   corner goes on the map; the panel is a child of the point widget. 1 = it is there (moved now or before). */
static int ui_popup(uint8_t *view, uint8_t *w, uint8_t *hv, const char *id)
{
    if (!g_okLoc || !cfg_popup) return 0;
    uint8_t *m = ui_child(view, id);
    if (!m) return 0;
    uint8_t *mp = PTR(m, O_DLG_PARENT), *wp = PTR(w, O_DLG_PARENT);
    int32_t v[8] = { I32(m, O_DLG_LOC), I32(m, O_DLG_LOC + 4), I32(w, O_DLG_LOC), I32(w, O_DLG_LOC + 4),
                     mp ? I32(mp, O_DLG_LOC) : 0, mp ? I32(mp, O_DLG_LOC + 4) : 0, wp ? I32(wp, O_DLG_LOC) : 0, wp ? I32(wp, O_DLG_LOC + 4) : 0 };
    int32_t ox = I32(hv, O_DLG_LOC), oy = I32(hv, O_DLG_LOC + 4);
    int bad = 0;
    for (int i = 0; i < 8; i++) bad |= v[i] < -4096 || v[i] > 16384;
    int32_t x = v[0] + v[4] - v[2] - v[6], y = v[1] + v[5] - v[3] - v[7];
    if (cfg_log && g_popLogs < 3 && (bad || ox != x || oy != y)) {
        g_popLogs++;
        logf_("popup %s: marker %d,%d in a panel at %d,%d | point widget %d,%d size %d x %d in a panel at %d,%d | hover panel at %d,%d size %d x %d -> %s %d,%d",
              id, v[0], v[1], v[4], v[5], v[2], v[3], I32(w, O_DLG_LOC + 8), I32(w, O_DLG_LOC + 12), v[6], v[7], ox, oy,
              I32(hv, O_DLG_LOC + 8), I32(hv, O_DLG_LOC + 12), bad ? "NOT moved (a place that is no number), wanted" : "moved to", x, y);
    }
    if (bad) { g_popOdd++; return 0; }
    if (ox == x && oy == y) return 1;
    I32(hv, O_DLG_LOC) = x; I32(hv, O_DLG_LOC + 4) = y;
    ((ThisFn)VT(hv)[SL_MOVED])(hv);
    g_popMoved++;
    return 1;
}
static int g_links;                                             /* links shown on the last fill */
/* after sup_update; returns the symbols shown, *slots = the slots found in the layout */
static int ui_symbols(uint8_t *view, const uint8_t *ses, int on, int *slots, int *tips)
{
    static const char SUF[4] = { 'p', 's', 'a', 'r' };
    uint8_t *b, *e;
    int shown = 0;
    *slots = 0; *tips = 0; g_links = 0;
    if (!g_okPics || !cfg_symbols || !g_symArt || !ses || !ses_points(ses, &b, &e)) return 0;
    int n = (int)((size_t)(e - b) / P_SIZE);
    char side = on && (!_stricmp(g_gs.army, "ig") || !_stricmp(g_gs.army, "sm")) ? 'g' : 'r';
    int aon = atk_on(ses) && gar_ensure(ses);
    char eside = !_stricmp(g_gs.army, "ig") || !_stricmp(g_gs.army, "sm") ? 'g' : 'r';
    for (uint8_t *p = b; p < e; p += P_SIZE) {
        const MsString *pn = (const MsString *)(p + P_NAME);
        if (!ms_ok(pn) || !pn->size || pn->size > 32) continue;
        char out[4][SYM_LEN], id[64];
        static char tip[4][TIP_LEN];
        Gar g = { 0, 0, 0, 0 };
        int air = 0, arty = 0, ab = 0, rb = 0, enemy = on && pt_enemy(p), sc = 0;
        if (enemy && (sc = gar_scouted(ms_cstr(pn), pn->size))) {
            gar_of(p, &g);
            if (g_sup_n[0] || g_sup_n[1]) sup_of(p, &air, &arty);
        }
        if (enemy && g_baseArt && (g_sup_n[0] || g_sup_n[1])) sup_base(p, sc, &ab, &rb);       /* 0.18 */
        int defb = 0;                                           /* 0.18: a defence: the bases of the assets in the attack, nothing else */
        if (!on && g_sup_def && g_baseArt && cfg_supdef && pt_enemy(p) && (g_sup_n[0] || g_sup_n[1])) {
            sup_base(p, gar_scouted(ms_cstr(pn), pn->size), &ab, &rb);
            if (ab || rb) { enemy = 1; sc = 0; defb = 1; }
        }
        int atk = aon && p[P_AVAIL] && !pt_enemy(p);            /* 0.14: the user's world under attack shows the attacking force */
        if (atk) {
            atk_of(ses, p, &g);
            if (g_sup_n[0] || g_sup_n[1]) sup_of(p, &air, &arty);
            enemy = 1; sc = 1;
        }
        sym_pick(&g, enemy, sc, !defb && p[P_AVAIL], air, arty, ab, rb, atk ? eside : side, out);
        tip_pick(&g, enemy, sc, !defb && p[P_AVAIL], air, arty, ab, rb, tip);
        if (atk && tip[0][0]) {
            char lb[64], tmp[TIP_LEN];
            L("tip_atk", "Attacking force", lb, sizeof lb);
            snprintf(tmp, sizeof tmp, "%s: %.*s", lb, (int)(TIP_LEN - 70), tip[0]);
            memcpy(tip[0], tmp, TIP_LEN);
        }
        for (int k = 0; k < 4; k++) {
            snprintf(id, sizeof id, "gs%d_%.*s_%c", n, (int)pn->size, ms_cstr(pn), SUF[k]);
            int has = sym_set(view, id, "nato/", out[k]);
            if (has) { (*slots)++; shown += out[k][0] != 0; }
            snprintf(id, sizeof id, "gs%d_%.*s_t%c", n, (int)pn->size, ms_cstr(pn), SUF[k]);
            *tips += tip_set(view, id, has && out[k][0] ? tip[k] : "");
        }
        for (int k = 2; k < 4; k++) {                           /* 0.22: the dotted links under the symbols */
            int lk = link_kind(out[0], out[k]);
            for (int j = 0; j < 2; j++) {
                snprintf(id, sizeof id, "gs%d_%.*s_%c%c", n, (int)pn->size, ms_cstr(pn), "jk"[j], SUF[k]);
                uint8_t *d = ui_child(view, id);
                if (d && vt_is_picture(VT(d))) { ui_visible(d, lk == j + 1); g_links += lk == j + 1; }
            }
        }
    }
    return shown;
}

/* ---- 0.12: the campaign's own sky: the backdrop "banner" and the cloud pictures "sky_neb_<slot>_<s|m|l>" ---- */
#define SKY_MAX 32                                              /* 12 up to 0.14 */
static int g_skyN[6] = { -1, -1, -1, -1, -1, -1 };              /* the mod's other pictures: [0] backdrops, [1-5] per cloud slot */
static void sky_image(uint8_t *d, const char *path)
{
    GPath p; memset(&p, 0, sizeof p); p.s.cap = 15;
    g_pathAssign(&p, path, strlen(path)); g_pathNorm(&p);
    g_setImage(d + O_PIC_IMG, 0, &p, 0);
    g_pathDtor(&p);
}
static void sky_fill(uint8_t *view, const uint8_t *ses)
{
    if (!cfg_sky || !g_okPics || !ses || !gar_ensure(ses)) return;
    char id[48], path[160], var = 0;
    for (int v = 0; v < 3 && !var; v++) {
        snprintf(id, sizeof id, "sky_neb_1_%c", "sml"[v]);
        uint8_t *d = ui_child(view, id);
        if (d && vt_is_picture(VT(d))) var = "sml"[v];
    }
    if (g_skyN[0] < 0)                                          /* counted once */
        for (int s = 0; s < 6; s++) {
            int n = 0;
            for (; n < SKY_MAX; n++) {
                if (s) snprintf(path, sizeof path, SYM_DIR "sky/neb_%d_%d_l", s, n + 1);
                else snprintf(path, sizeof path, SYM_DIR "sky/bg_%d", n + 1);
                if (!tex_exists(path)) break;
            }
            g_skyN[s] = n;
        }
    int pick[6] = { 0, 0, 0, 0, 0, 0 };
    uint8_t *d = ui_child(view, "banner");
    if (d && vt_is_picture(VT(d)) && (pick[0] = sky_pick(g_gs.key, 0, g_skyN[0])) > 0) {
        snprintf(path, sizeof path, SYM_DIR "sky/bg_%d", pick[0]);
        sky_image(d, path);
    }
    for (int s = 1; s <= 5 && var; s++) {
        int k = sky_pick(g_gs.key, s, g_skyN[s]);
        if (!k) continue;
        snprintf(id, sizeof id, "sky_neb_%d_%c", s, var);
        d = ui_child(view, id);
        snprintf(path, sizeof path, SYM_DIR "sky/neb_%d_%d_%c", s, k, var);
        if (!d || !vt_is_picture(VT(d)) || !tex_exists(path)) continue;
        sky_image(d, path);
        pick[s] = k;
    }
    if (cfg_log)
        logf_("map sky: backdrop %d of %d, clouds %d %d %d %d %d of %d %d %d %d %d (0 = the layout's own)%s", pick[0], g_skyN[0],
              pick[1], pick[2], pick[3], pick[4], pick[5], g_skyN[1], g_skyN[2], g_skyN[3], g_skyN[4], g_skyN[5],
              var ? "" : " | the layout has no cloud slots (sky_neb_1_<size>): clouds left alone");
}

static int g_ui_shows;
static void brief_show(uint8_t *view, const uint8_t *ses, Brief *b, int selected, const char *order, const char *kind, const char *why)
{
    char day[96] = "", army[128] = "", word[64], number[32];
    static const char *const res[] = {"cl_mp","cl_sp","cl_ap","cl_rp"};
    if (ses) {
        int32_t games = *(const int32_t *)(ses + S_GAMES);
        const char *who = snd_who(ses);
        L("day","Day",word,sizeof word);
        if (games >= 0 && games < 1000000) snprintf(day,sizeof day,"%s %d",word,games+1);
        if (who) {
            snprintf(army,sizeof army,"%s",who);
            if (g_locEntry) {
                char key[80];
                snprintf(key,sizeof key,"main_menu2/dynamic_campaign/gem_cm_army_%s",who);
                void *e = g_locEntry(key);
                const MsString *s = e ? g_locText(e) : NULL;
                if (s && ms_any(s,120) && s->size && strcmp(ms_cstr(s),key)) snprintf(army,sizeof army,"%s",ms_cstr(s));
            }
        }
    }
    if (!selected && ses) L("select","Select a sector",b->world,sizeof b->world);
    for (int i=0; i<4; i++) {
        number[0]=0;
        if (ses) snprintf(number,sizeof number,"%d",f2i(((const float *)(ses+S_RES))[i]));
        ui_text(view,res[i],number);
    }
    ui_text(view,"cl_day",day);
    ui_text(view,"cl_army",army);
    int count = ui_text(view,"cl_world",b->world);
    count += ui_text(view,"cl_prize",b->prize);
    count += ui_text(view,"cl_unit",b->unit);
    count += ui_text(view,"cl_force",b->force);
    count += ui_text(view,"cl_cond",b->cond);
    count += ui_text(view,"cl_support",b->support);
    count += ui_text(view,"cl_support2",b->support2);
    int inspecting = g_inspect[0]!=0;
    char owned[80]="";
    if (inspecting) L("controlled","Under your control",owned,sizeof owned);
    ui_text(view,"cl_kind",kind);
    ui_text(view,"cl_owned",owned);
    uint8_t *risk=ui_child(view,"cl_risk_label"), *reward=ui_child(view,"cl_rw_label");
    if (risk && VT(risk)==V_STEXT) ui_visible(risk,!inspecting);
    if (reward && VT(reward)==V_STEXT) ui_visible(reward,!inspecting);
    ui_text(view,"cl_order",order);
    ui_text(view,"cl_order_s",inspecting ? order : "");
    if (g_okPics) {
        sym_set(view,"cl_planet","brief/",b->planet);
        sym_set(view,"cl_skulls","brief/",b->risk);
        sym_set(view,"cl_badge","badge/",b->badge);
    }
    if (why && cfg_log && g_ui_shows < 40)
        logf_("map briefing: %d/7 fields | %s | %s | target %s",count,day,army,b->world);
}
/* hover panels, the line under the map, the scout button, the garrison symbols */
static void ui_fill(uint8_t *view, const char *why)
{
    uint8_t *ses = ui_session(view);
    int gon = ses && cfg_gar && g_gar_on && gar_ensure(ses);
    int on = gon && ses[S_ATTACK];
    int aon = gon && atk_on(ses);                               /* 0.14: a defence with an attacking force to show */
    char unknown[96], t[256], t2[160], t3[160];
    int nw = 0, nh = 0, nt = 0, ns = 0, npts = 0, nbdg = 0, nbshown = 0, npop = 0, tips = 0;
    L("unknown", "Garrison not scouted", unknown, sizeof unknown);
    int defb = gon && !ses[S_ATTACK] && cfg_supdef;             /* 0.18: a defence shows the bases of the assets in the attack */
    if (on || aon || defb) sup_update(ses);
    if (why) {                                                  /* the map was built anew: every slot is set once */
        g_nsymc = 0; g_symOdd = 0; g_tipOdd = 0; g_popOdd = 0; g_popMoved = 0;
        g_symArt = g_okPics && cfg_symbols && tex_exists(SYM_MARK);
        g_baseArt = g_symArt && (cfg_supbase || cfg_supdef) && tex_exists(SYM_DIR "nato/a_air_base");
        g_bdgArt = g_okPics && tex_exists(SYM_DIR "badge/airfield_ig");
        g_cdArt = g_okPics && tex_exists(SYM_DIR "badge/cond_fort");
        g_cdAmmo = g_cdArt && tex_exists(SYM_DIR "badge/cond_ammo");
        sky_fill(view, ses);
    }
    int slots = 0, syms = ui_symbols(view, ses, on, &slots, &tips);
    { uint8_t *b, *e; if (ses && ses_points(ses, &b, &e)) npts = (int)((size_t)(e - b) / P_SIZE); }
    /* 0.7: the worlds' names under them, the storm's pictures on its world */
    int key = ses && gar_ensure(ses), nnames = 0, nhn = 0, nstorm = 0, stormOn = 0, ncd = 0, ncdm = 0, ncdshown = 0;
    char stName[WN_SHOW] = "";
    /* 0.13: the alerts */
    int nconvoy = 0, sailing = 0;
    int defend = cfg_alerts && ses && !ses[S_ATTACK], nwarn = 0, nlane = 0, nglow = 0, nhead = 0, attacked = 0;
    char attName[WN_SHOW] = "", tInc[96], tSt[160];
    L("warn_incursion", WARN_INC, tInc, sizeof tInc); L("warn_storm", WARN_STORM, tSt, sizeof tSt);
    char tRl[128], tRw[96];                                     /* 0.24c: over a relic world, amber */
    L("warn_relic", "RARE STC PRESENT ON THIS PLANET", tRw, sizeof tRw);
    snprintf(tRl, sizeof tRl, "<c(F0B85A)>%s</c>", tRw);
    /* 0.20: the warned invasion on the attack turn before it */
    int invShow = key && cfg_inv && cfg_alerts && ses[S_ATTACK] && g_gs.inv_t[0] && g_gs.inv_games == *(int32_t *)(ses + S_GAMES) + 1, ninv = 0;
    char tInvT[96], tInvS[96], invTName[WN_SHOW] = "", invSName[WN_SHOW] = "";
    L("warn_inv_target", WARN_INV_T, tInvT, sizeof tInvT); L("warn_inv_staging", WARN_INV_S, tInvS, sizeof tInvS);
    if (key) {
        uint8_t *b, *e;
        if (cfg_names) wn_ensure(ses);
        stormOn = cfg_storm && g_storm.on && g_storm.pt[0] && g_storm.key == g_gs.key && g_storm.games == *(int32_t *)(ses + S_GAMES);
        if (ses_points(ses, &b, &e)) {
            int n = (int)((size_t)(e - b) / P_SIZE);
            for (uint8_t *p = b; p < e; p += P_SIZE) {
                const MsString *pn = (const MsString *)(p + P_NAME);
                if (!ms_ok(pn) || !pn->size || pn->size > 32) continue;
                char id[64], up[WN_SHOW] = "";
                const char *w = cfg_names ? wn_show(wn_get(ms_cstr(pn), pn->size)) : NULL;      /* 0.25: shown name */
                if (w) upcase(w, up, sizeof up);
                /* _n = where the game's pictures carry their reward label (the planet pictures have none), _m = under
                   that label, for a world that still shows the game's picture; a headquarters has _n only */
                char ty[16];
                int plain = (pn->size >= 3 && !memcmp(ms_cstr(pn), "hq_", 3))
                            || (g_ptpic_on && cfg_planets && land_of(p, ty, sizeof ty) && world_art(ty));
                snprintf(id, sizeof id, "gs%d_%.*s_n", n, (int)pn->size, ms_cstr(pn));
                int sn = ui_text(view, id, plain ? up : "");
                snprintf(id, sizeof id, "gs%d_%.*s_m", n, (int)pn->size, ms_cstr(pn));
                int sm = ui_text(view, id, plain ? "" : up);
                nnames += plain ? sn : sm;
                int st = stormOn && strlen(g_storm.pt) == pn->size && !memcmp(g_storm.pt, ms_cstr(pn), pn->size);
                for (int k = 0; k < 2; k++) {
                    snprintf(id, sizeof id, "gs%d_%.*s_%c", n, (int)pn->size, ms_cstr(pn), "wx"[k]);
                    uint8_t *d = ui_child(view, id);
                    if (d && vt_is_picture(VT(d))) { ui_visible(d, st); nstorm += !k; }
                }
                if (st) snprintf(stName, sizeof stName, "%s", w ? w : g_storm.pt);
                /* 0.13: the warning over the attacked world and its ring, the warning over the stormed world */
                int att = defend && p[P_AVAIL];
                int iT = invShow && strlen(g_gs.inv_t) == pn->size && !memcmp(g_gs.inv_t, ms_cstr(pn), pn->size);
                int iS = invShow && strlen(g_gs.inv_s) == pn->size && !memcmp(g_gs.inv_s, ms_cstr(pn), pn->size);
                if (iT) { snprintf(invTName, sizeof invTName, "%s", w ? w : g_gs.inv_t); ninv++; }
                if (iS) { snprintf(invSName, sizeof invSName, "%s", w ? w : g_gs.inv_s); ninv++; }
                snprintf(id, sizeof id, "gs%d_%.*s_e", n, (int)pn->size, ms_cstr(pn));
                int rl = !att && !iT && !iS && key && cd_shown(p) == CD_RELIC;   /* 0.24c */
                nwarn += ui_text(view, id, att ? tInc : iT ? tInvT : iS ? tInvS : rl ? tRl : "");
                snprintf(id, sizeof id, "gs%d_%.*s_v", n, (int)pn->size, ms_cstr(pn));
                ui_text(view, id, cfg_alerts && st ? tSt : "");
                snprintf(id, sizeof id, "gs%d_%.*s_f", n, (int)pn->size, ms_cstr(pn));
                uint8_t *ring = ui_child(view, id);
                if (ring && vt_is_picture(VT(ring))) ui_visible(ring, att || iT);
                if (att && !attacked++) snprintf(attName, sizeof attName, "%s", w ? w : "");
            }
            /* 0.13: the glow of the lanes from the enemy's worlds to the attacked one */
            for (uint8_t *p = b; p < e; p += P_SIZE) {
                const MsString *pn = (const MsString *)(p + P_NAME);
                uint8_t **nb = *(uint8_t ***)(p + P_ADJ), **ne = *(uint8_t ***)(p + P_ADJ + 8);
                if (!ms_ok(pn) || !pn->size || pn->size > 32 || !nb || ne < nb || ne - nb > MAX_PTS) continue;
                int ps = stormOn && strlen(g_storm.pt) == pn->size && !memcmp(g_storm.pt, ms_cstr(pn), pn->size);
                for (; nb < ne; nb++) {
                    uint8_t *q = *nb;
                    if (q <= p || q >= e || (size_t)(q - b) % P_SIZE) continue;      /* each lane once */
                    const MsString *qn = (const MsString *)(q + P_NAME);
                    if (!ms_ok(qn) || !qn->size || qn->size > 32) continue;
                    char lid[96];
                    snprintf(lid, sizeof lid, "gl%d_%.*s__%.*s", n, (int)pn->size, ms_cstr(pn), (int)qn->size, ms_cstr(qn));
                    uint8_t *d = ui_child(view, lid);
                    if (!d) {
                        snprintf(lid, sizeof lid, "gl%d_%.*s__%.*s", n, (int)qn->size, ms_cstr(qn), (int)pn->size, ms_cstr(pn));
                        d = ui_child(view, lid);
                    }
                    if (!d || !vt_is_picture(VT(d))) continue;
                    int qs = stormOn && strlen(g_storm.pt) == qn->size && !memcmp(g_storm.pt, ms_cstr(qn), qn->size);
                    int show = alert_lane(defend, p[P_AVAIL] != 0, pt_enemy(p), ps, q[P_AVAIL] != 0, pt_enemy(q), qs);
                    if (invShow) {                              /* 0.20: the lane of the warned invasion */
                        size_t lt = strlen(g_gs.inv_t), ls = strlen(g_gs.inv_s);
                        int pT = lt == pn->size && !memcmp(g_gs.inv_t, ms_cstr(pn), lt), pS = ls == pn->size && !memcmp(g_gs.inv_s, ms_cstr(pn), ls);
                        int qT = lt == qn->size && !memcmp(g_gs.inv_t, ms_cstr(qn), lt), qS = ls == qn->size && !memcmp(g_gs.inv_s, ms_cstr(qn), ls);
                        show |= (pT && qS) || (pS && qT);
                    }
                    ui_visible(d, show);
                    nlane++; nglow += show;
                    const MsString *src = pn, *dst = qn;
                    convoy_id(lid, sizeof lid, n, src, dst, 0);
                    uint8_t *fleet = ui_child(view, lid);
                    if (!fleet) {
                        src = qn; dst = pn;
                        convoy_id(lid, sizeof lid, n, src, dst, 0);
                        fleet = ui_child(view, lid);
                    }
                    if (!fleet) continue;
                    int active = convoy_army(ses, src == pn ? p : q, ps || qs);
                    nconvoy++;
                    for (int f = 0; f < (int)ARRAYSIZE(map_armies); f++) {
                        if (f) {
                            convoy_id(lid, sizeof lid, n, src, dst, f);
                            fleet = ui_child(view, lid);
                        }
                        if (!fleet || !vt_is_picture(VT(fleet))) continue;
                        ui_visible(fleet, f == active);
                        sailing += f == active;
                    }
                }
            }
        }
    }
    {   /* 0.13: the defence headline */
        char h1[96] = "", h2[360] = "";
        if (defend && attacked) { L("head_def", HEAD_DEF, h1, sizeof h1); alert_head2(attName, h2, sizeof h2); }
        else if (invShow && invTName[0]) {                      /* 0.20: "SOWEN REACH THREATENED  //  TAKE HALCYRA TO DISRUPT ..." */
            char a[160], b2[WN_SHOW], c2[WN_SHOW], d[240];
            L("head_inv", HEAD_INV, h1, sizeof h1); L("head_inv2", HEAD_INV2, a, sizeof a);
            upcase(invTName, b2, sizeof b2); upcase(invSName[0] ? invSName : "?", c2, sizeof c2);
            tok_rep(a, c2, d, sizeof d); snprintf(h2, sizeof h2, "%s %s", b2, d);
        }
        nhead = ui_text(view, "cl_headline", h1) + ui_text(view, "cl_headline2", h2);
    }
    uint8_t *sp = gon || key ? ui_selected(ses, view) : NULL;
    if ((gon || key) && !sp && !ses[S_ATTACK]) {                         /* a defence: the point the enemy attacks */
        const MsString *sel = (const MsString *)(ses + S_POINT);
        if (ms_ok(sel) && sel->size) sp = point_of(ses, sel);
    }
    Brief brief = {0};
    int have_brief = 0;
    if (sp && !sp[P_AVAIL]) sp = NULL;
    uint8_t **wb = *(uint8_t ***)(view + O_MAP_WID), **we = *(uint8_t ***)(view + O_MAP_WID + 8);
    if (ses && wb && we > wb && ((uintptr_t)we - (uintptr_t)wb) % 8 == 0 && we - wb <= MAX_PTS)
        for (; wb < we; wb++) {
            uint8_t *p = ui_point(ses, *wb);
            if (!p) continue;
            nw++;
            const MsString *wn = (const MsString *)(p + P_NAME);
            char id[64];
            int named = ms_ok(wn) && wn->size && wn->size <= 32;
            if (named) {                                        /* 0.8: the reward badge under the world's name, its hint */
                const char *sf = g_okPics && g_bdgArt && g_ptpic_on && cfg_planets ? bdg_of(*wb) : "";
                snprintf(id, sizeof id, "gs%d_%.*s_b", npts, (int)wn->size, ms_cstr(wn));
                if (sym_set(view, id, "badge/", sf)) { nbdg++; nbshown += sf[0] != 0; }
                t[0] = 0;
                if (sf[0]) tip_reward(sf, gon && cfg_scouts >= 0 ? cfg_airscouts : 0, t, sizeof t);
                snprintf(id, sizeof id, "gs%d_%.*s_tb", npts, (int)wn->size, ms_cstr(wn));
                tips += tip_set(view, id, t);
                /* 0.19: the battle condition mark right of the badge (own or scouted worlds) */
                int cd = key && g_cdArt ? cd_shown(p) : CD_NONE;
                snprintf(id, sizeof id, "gs%d_%.*s_c", npts, (int)wn->size, ms_cstr(wn));
                if (sym_set(view, id, "badge/", cd == CD_FORT ? "cond_fort" : cd == CD_CACHE ? "cond_cache" : cd == CD_AMMO ? (g_cdAmmo ? "cond_ammo" : "cond_cache") : cd == CD_RELIC ? "cond_relic" : "")) { ncdm++; ncdshown += cd != CD_NONE; }
            }
            uint8_t *hv = PTR(*wb, O_W_HOVER);
            if (!hv || VT(hv) != V_PTL) continue;
            nh++; t[0] = 0; t2[0] = 0; t3[0] = 0;
            if (named) {
                snprintf(id, sizeof id, "gs%d_%.*s_h", npts, (int)wn->size, ms_cstr(wn));
                npop += ui_popup(view, *wb, hv, id);
            }
            {                                                   /* 0.24c: the reward type in the popup (no badge on the map) */
                const char *rs = named && g_okPics && g_bdgArt && g_ptpic_on && cfg_planets ? bdg_of(*wb) : "";
                char rn[64] = "";
                if (rs[0]) rw_name(rs, rn, sizeof rn);
                sym_set(hv, "reward_badge", "badge/", rs);
                ui_text(hv, "reward_name", rn);
            }
            uint8_t *gf = ui_child(hv, "garrison_force");       /* 0.8: a layout with the forces on a row of their own */
            int split = gf && VT(gf) == V_STEXT;
            uint8_t *gw = ui_child(hv, "garrison_support2");    /* 0.9: a layout with a row per support warning */
            int warn = gw && VT(gw) == V_STEXT;
            char t4[160] = "";
            if (on && pt_enemy(p)) {
                const MsString *pn = (const MsString *)(p + P_NAME);
                if (gar_scouted(ms_cstr(pn), pn->size)) {
                    Gar g; gar_of(p, &g);
                    if (split) {                                /* "Garrison: Moebian 6th", "Forces: Infantry Battalion with Artillery Support" */
                        char d0[96], f0[200], lb[48];
                        gar_parts(&g, d0, sizeof d0, f0, sizeof f0);
                        gar_unit(&g, f0, sizeof f0);
                        L("lbl_gar", "Garrison", lb, sizeof lb);
                        if (d0[0]) snprintf(t, sizeof t, "%s: %s", lb, d0);
                        L("lbl_force", "Forces", lb, sizeof lb);
                        if (f0[0]) snprintf(t3, sizeof t3, "%s: %s", lb, f0);
                    }
                    else gar_text(&g, t, sizeof t);
                    if (warn) sup_warn(p, 1, t2, sizeof t2, t4, sizeof t4);
                    else {
                        sup_text(p, 1, t2, sizeof t2);
                        if (split) t2[0] = (char)toupper((unsigned char)t2[0]);
                    }
                }
                else {                                          /* 0.18: not scouted: still the assets based on it */
                    strcpy(t, unknown);
                    if (warn) sup_warn(p, 0, t2, sizeof t2, t4, sizeof t4);
                    else {
                        sup_text(p, 0, t2, sizeof t2);
                        if (split) t2[0] = (char)toupper((unsigned char)t2[0]);
                    }
                }
            }
            else if (aon && p[P_AVAIL] && !pt_enemy(p)) {       /* 0.14: the user's world under attack: who attacks it */
                Gar g; atk_of(ses, p, &g);
                if (split) {                                    /* "Attacker: Moebian 6th", "Forces: Infantry Battalion with Artillery Support" */
                    char d0[96], f0[200], lb[48];
                    gar_parts(&g, d0, sizeof d0, f0, sizeof f0);
                    gar_unit(&g, f0, sizeof f0);
                    L("lbl_atk", "Attacker", lb, sizeof lb);
                    if (d0[0]) snprintf(t, sizeof t, "%s: %s", lb, d0);
                    L("lbl_force", "Forces", lb, sizeof lb);
                    if (f0[0]) snprintf(t3, sizeof t3, "%s: %s", lb, f0);
                }
                else gar_text(&g, t, sizeof t);
                if (warn) sup_warn(p, 1, t2, sizeof t2, t4, sizeof t4);
                else {
                    sup_text(p, 1, t2, sizeof t2);
                    if (split) t2[0] = (char)toupper((unsigned char)t2[0]);
                }
            }
            else if (defb && pt_enemy(p) && named) {            /* 0.18: a defence: an enemy world with assets in the attack */
                int sc = gar_scouted(ms_cstr(wn), wn->size);
                if (warn) sup_warn(p, sc, t2, sizeof t2, t4, sizeof t4);
                else {
                    sup_text(p, sc, t2, sizeof t2);
                    if (split) t2[0] = (char)toupper((unsigned char)t2[0]);
                }
            }
            nt += ui_text(hv, "garrison", t);
            if (split) ui_text(hv, "garrison_force", t3);
            ns += ui_text(hv, "garrison_support", t2);
            if (warn) ui_text(hv, "garrison_support2", t4);
            {
                const MsString *pn = (const MsString *)(p + P_NAME);
                const char *w = key && cfg_names && ms_ok(pn) ? wn_show(wn_get(ms_cstr(pn), pn->size)) : NULL;
                nhn += ui_text(hv, "world_name", w ? w : "");
                char ct[160];                                           /* 0.19: the row under the name (a hover layout with "world_cond") */
                if (key) cd_line(p, ct, sizeof ct); else ct[0] = 0;
                ncd += ui_text(hv, "world_cond", ct) && ct[0];
                if (p[P_AVAIL] && (p == sp || (!sp && !ses[S_ATTACK] && !have_brief))) {
                    const char *badge = named && g_okPics && g_bdgArt && g_ptpic_on && cfg_planets ? bdg_of(*wb) : "";
                    brief_set(&brief, p, w, badge, t, t3, t2, t4, ct);
                    have_brief = 1;
                }
            }
        }
    char order[WN_SHOW]="",kind[80]="";
    if (have_brief) snprintf(order,sizeof order,"%s",brief.world);
    if (!*order && sp && ms_ok(pt_name(sp))) snprintf(order,sizeof order,"%.*s",(int)pt_name(sp)->size,ms_cstr(pt_name(sp)));
    uint8_t *inspected=inspect_bind(view,ses,key,why);
    if (inspected) {
        inspect_brief(&brief,ses,inspected,kind,sizeof kind,stormOn && !strcmp(g_inspect,g_storm.pt),
                      invShow && !strcmp(g_inspect,g_gs.inv_t));
        if (cfg_log) logf_("map inspection: %s | battle target %s",g_inspect,order);
    }
    brief_show(view,ses,&brief,have_brief || inspected,order,kind,why);
    /* the line beside the buttons: scouts | the selected point's garrison | its support | what an airfield pays */
    char info[640] = "";
    int left = on ? gar_scouts_left(ses) : 0;
    {                                                           /* 0.23: the counter beside the Scout button */
        char sc[96] = "";
        if (inspected) L("target","Battle target",sc,sizeof sc);
        else scouts_text(on && cfg_scouts >= 0, left, sc, sizeof sc);
        ui_text(view, "cl_scouts", sc);
    }
#define INFO_ADD(...) do { size_t k_ = strlen(info); snprintf(info + k_, sizeof info - k_, "%s", k_ ? " | " : ""); \
                           k_ = strlen(info); snprintf(info + k_, sizeof info - k_, __VA_ARGS__); } while (0)
    {
        int cw = 0, cl = 0;
        if (ses && cut_shown(ses, &cw, &cl)) {
            if (cw) { L("cut_won", "Cut off, taken without a battle", t, sizeof t); INFO_ADD("%s: %d", t, cw); }
            if (cl) { L("cut_lost", "Cut off, lost without a battle", t, sizeof t); INFO_ADD("%s: %d", t, cl); }
        }
        if (gon) {                                              /* 0.18: what the last battle destroyed */
            int ka = 0, kr = 0;
            sup_killed_now(*(int32_t *)(ses + S_GAMES), &ka, &kr);
            if (ka) { L("kill_air", "Enemy AIR ASSETS destroyed", t, sizeof t); INFO_ADD("%s: %d", t, ka); }
            if (kr) { L("kill_arty", "Enemy FIRES destroyed", t, sizeof t); INFO_ADD("%s: %d", t, kr); }
        }
    }
    if (stormOn) {
        char a[96], b2[64];
        L("storm", "Warp storm over", a, sizeof a); L("storm_left", "battles left", b2, sizeof b2);
        INFO_ADD("%s %s, %s: %d", a, stName, b2, g_storm.left);
    }
    const char *spn = NULL;
    if (sp && key && cfg_names) { const MsString *pn = (const MsString *)(sp + P_NAME); if (ms_ok(pn)) spn = wn_show(wn_get(ms_cstr(pn), pn->size)); }
    if (on) {
        char lab[64]; L("scouts", "Scouts", lab, sizeof lab);
        if (cfg_scouts > 0 && g_gs.bank > 0) INFO_ADD("%s %d/%d +%d", lab, gar_turn_left(ses), cfg_scouts, g_gs.bank);
        else if (cfg_scouts > 0) INFO_ADD("%s %d/%d", lab, gar_turn_left(ses), cfg_scouts);
        else if (cfg_scouts == 0 && (g_gs.bank > 0 || cfg_airscouts > 0)) INFO_ADD("%s %d", lab, g_gs.bank);
        t2[0] = 0;
        if (sp && pt_enemy(sp)) {
            const MsString *pn = (const MsString *)(sp + P_NAME);
            if (gar_scouted(ms_cstr(pn), pn->size)) { Gar g; gar_of(sp, &g); gar_text(&g, t, sizeof t); sup_text(sp, 1, t2, sizeof t2); }
            else { strcpy(t, unknown); sup_text(sp, 0, t2, sizeof t2); }
        } else L("select", "select a sector", t, sizeof t);
        if (spn) INFO_ADD("%s: %s", spn, t); else INFO_ADD("%s", t);
        if (t2[0]) INFO_ADD("%s", t2);
    } else if (aon && sp && sp[P_AVAIL] && !pt_enemy(sp)) {     /* 0.14: a defence: who attacks the world */
        Gar g; char by[64];
        atk_of(ses, sp, &g); gar_text(&g, t, sizeof t); L("atk_by", "attacked by", by, sizeof by);
        t2[0] = 0; sup_text(sp, 1, t2, sizeof t2);
        if (spn) INFO_ADD("%s %s %s", spn, by, t); else INFO_ADD("%s %s", by, t);
        if (t2[0]) INFO_ADD("%s", t2);
    } else if (spn) INFO_ADD("%s", spn);
    if (key && cfg_inv && !ses[S_ATTACK] && inv_pick(*(int32_t *)(ses + S_GAMES))) {     /* 0.20 */
        uint8_t *b, *e, *ap = NULL;
        if (ses_points(ses, &b, &e)) for (uint8_t *q = b; q < e; q += P_SIZE) if (q[P_AVAIL]) { ap = q; break; }
        const MsString *an = ap ? pt_name(ap) : NULL;
        if (an && ms_ok(an) && inv_state(ses, ms_cstr(an), an->size) == 2) { L("inv_disrupted", INV_DISR, t, sizeof t); INFO_ADD("%s", t); }
    }
    if (sp && key) {                                            /* 0.19: the selected world's battle condition */
        cd_line(sp, t, sizeof t);
        if (t[0]) INFO_ADD("%s", t);
    }
    if (gon && sp && cfg_airscouts > 0 && cfg_scouts >= 0 && *(int32_t *)(sp + P_REWARD) == 0) {
        L("airfield", "Airfield: scouts for a win", t, sizeof t);
        INFO_ADD("%s +%d", t, cfg_airscouts);
    }
#undef INFO_ADD
    int line = ui_text(view, "garrison_info", info), button = 0;
    uint8_t *btn = ui_child(view, "btn_scout");
    if (btn && VT(btn) == V_MBTN) {
        button = 1;
        if (!ui_mapped(btn, view, CL_CODE_SCOUT)) g_notifyMap(btn, view, NOTIFY_ON_CLICK, (int)CL_CODE_SCOUT);
        ui_visible(btn, !inspected && on && left > 0);
    }
    if (cfg_log && why && g_ui_shows++ < 40) {
        logf_("map screen (%s): garrisons %s | %d point widgets, %d hover panels, %d garrison texts set, %d support texts set | garrison_info %s, "
              "btn_scout %s | scouts left %d (%d of them banked) | symbols: %d slots of this map in the layout, %d shown, %d dotted link(s)%s",
              why, on ? "shown" : "not shown (the user defends, or Garrisons=0)", nw, nh, nt, ns, line ? "set" : "MISSING in the layout",
              button ? "bound" : "MISSING in the layout", left, on ? g_gs.bank : 0, slots, syms, g_links,
              !g_okPics ? " (pictures not found in this exe)" : !cfg_symbols ? " (MapSymbols=0)" : !g_symArt ? " (the mod has no symbol pictures)"
              : g_symOdd ? " (slot ids found that are no pictures: the layout or the picture class changed)" : !slots ? " (the layout has no slots: an older mod)" : "");
        if (gon) sup_log(ses);
        logf_("map screen (%s): worlds: %d name slot(s) of this map in the layout, %d hover panel name(s), %d battle condition row(s), %d condition mark slot(s), %d shown%s, invasion warning on %d world(s) | warp storm: %s%s, %d storm slot(s) in the layout",
              why, nnames, nhn, ncd, ncdm, ncdshown, !g_cdArt ? " (the mod has no cond_fort picture)" : "", ninv, stormOn ? "over " : g_storm.pt[0] && g_storm.key == g_gs.key ? "not applied this turn" : "none", stormOn ? stName : "", nstorm);
        logf_("map screen (%s): popups: %d of %d hover panel(s) placed by the layout's markers, %d moved now%s | hints: %d hit area(s) in the layout%s | "
              "reward badges: %d slot(s), %d shown%s",
              why, npop, nh, g_popMoved, !g_okLoc ? " (location not found in this exe)" : !cfg_popup ? " (MapPopup=0)" : g_popOdd ? " (a marker or widget with no plain place)" : "",
              tips, !g_okHint ? " (hint not found in this exe: none shown)" : !cfg_hints ? " (MapHints=0)" : g_tipOdd ? " (a hint that is no string: left alone)" : "",
              nbdg, nbshown, !g_bdgArt ? " (the mod has no badge pictures)" : !g_ptpic_on ? " (planet pictures off)" : "");
        logf_("map screen (%s): warp traffic: %d formations on %d of %d charted routes", why, sailing, nconvoy, nlane);
        logf_("map screen (%s): alerts: %s | headline rows in the layout: %d of 2 | warning slots of this map: %d | lane glows: %d slot(s) of this map, %d shown%s",
              why, !cfg_alerts ? "MapAlerts=0" : !ses || ses[S_ATTACK] ? "the user attacks: none" : attacked ? "the user defends, headline and warning set"
              : "the user defends, but no attacked world was found", nhead, nwarn, nlane, nglow,
              !nhead && !nwarn && !nlane ? " (the layout has no alert slots: an older mod)" : "");
        if (aon) {
            uint8_t *b, *e;
            if (ses_points(ses, &b, &e))
                for (uint8_t *p = b; p < e; p += P_SIZE) {
                    const MsString *pn = (const MsString *)(p + P_NAME);
                    if (!p[P_AVAIL] || pt_enemy(p) || !ms_ok(pn) || pn->size > 32) continue;
                    Gar g; int air = 0, arty = 0;
                    atk_of(ses, p, &g);
                    if (g_sup_n[0] || g_sup_n[1]) sup_of(p, &air, &arty);
                    logf_("map screen (%s): the enemy's attack on %.*s | doctrine %d | primary %d | secondary %d | strength %d | air %d, artillery %d in reach",
                          why, (int)pn->size, ms_cstr(pn), g.doc, g.prim, g.sec, g.str, air, arty);
                }
        }
    }
}

static AnyFn o_mapShow, o_mapNotify;
/* 0.24d (Alex, Dec 15 2026: "it doesnt appear if im just looking at the main screen after returning from battle"):
   the campaign page (eGUI_DynamicCampaignView) gives the free squad as well, so it is in the army (and in a save) without
   opening the map. Its Bind (vt[69], the page built again after a battle) arms it; its Update (vt[20]) then runs
   rl_grant at most every 250 ms until nothing waits. The engine's buy refreshes the page itself (exe+0x1125B0 stage 0:
   veterans list exe+0x113D40, then the page's vt[20], then notify 0x12): g_rl_in keeps that inner vt[20] out. */
static void **V_VIEW;
static AnyFn o_viewBind, o_viewUpdate;
static void *hk_view_bind(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_viewBind(view, a2, a3, a4);
    if (cfg_enabled && view && VT(view) == V_VIEW) { g_rl_armed = 1; g_rl_at = 0; }
    return r;
}
static void *hk_view_update(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_viewUpdate(view, a2, a3, a4);
    if (g_rl_in || !cfg_enabled || !view || VT(view) != V_VIEW || g_buy_ses != O_VIEW_SES) return r;
    g_rl_in = 1;
    int n = rl_tick((uint8_t *)view, GetTickCount64());
    g_rl_in = 0;
    if (n && cfg_log) logf_("relics: %d free squad(s) given on the campaign page", n);
    return r;
}

static void *hk_map_show(void *view, void *a2, void *a3, void *a4)
{
    int mine = cfg_enabled && cfg_mapui && view && VT(view) == V_MAP;
    if (mine) g_inspect[0]=0;
    if (mine) {                                                 /* the widgets read risk and reward while they are built */
        uint8_t *ses = ui_session(view);
        if (ses && g_gar_on) rw_apply(ses, 1);
        if (ses && cfg_gar && g_gar_on) gar_apply_risk(ses, 1);
    }
    void *r = o_mapShow(view, a2, a3, a4);
    if (mine && PTR(view, O_MAP_OWNER) && g_buy_ses == O_VIEW_SES && !g_rl_in) {     /* 0.24: before the texts */
        g_rl_in = 1; rl_grant(PTR(view, O_MAP_OWNER)); g_rl_in = 0;
    }
    if (mine) ui_fill(view, "shown");
    if (mine) snd_turn(ui_session(view));                       /* 0.21 */
    return r;
}
static void *hk_map_notify(void *view, void *ev, void *a3, void *a4)
{
    if (!cfg_enabled || !cfg_mapui || !view || !ev || VT(view) != V_MAP) return o_mapNotify(view, ev, a3, a4);
    uint32_t id = U32(ev, EV_ID);
    if (id>=CL_CODE_INSPECT && id<CL_CODE_INSPECT+MAX_PTS) {
        uint8_t *ses=ui_session(view),*p=inspect_at(ses,id-CL_CODE_INSPECT),*b,*end;
        if (p && ses_points(ses,&b,&end)) {
            uint8_t *hit=inspect_hit(view,(int)((end-b)/P_SIZE),pt_name(p));
            if (hit && hit==PTR(ev,0x10)) { inspect_toggle(p); ui_fill(view,NULL); }
        }
        return (void *)1;
    }
    if (id==CL_CODE_RETURN) { g_inspect[0]=0; ui_fill(view,NULL); return (void *)1; }
    if (id==EV_POINT_CLICK || id==8) g_inspect[0]=0;
    if (id == CL_CODE_SCOUT) {
        if (g_inspect[0]) return (void *)1;
        uint8_t *ses = ui_session(view), *p = ses && cfg_gar && g_gar_on && gar_ensure(ses) && ses[S_ATTACK] ? ui_selected(ses, view) : NULL;
        if (p && pt_enemy(p)) {
            const MsString *pn = (const MsString *)(p + P_NAME);
            int r = gar_scout(ses, p);
            if (r == 1) snd_event(SE_SCOUT, ses);                  /* 0.21 */
            if (cfg_log) logf_("map screen: scout sent to %.*s: %s | scouts left %d", (int)pn->size, ms_cstr(pn),
                               r == 1 ? "scouted" : r == 2 ? "was scouted already (no scout used)" : r == 0 ? "no scout left this turn" : "not possible",
                               gar_scouts_left(ses));
        } else if (cfg_log) logf_("map screen: scout button with no enemy point selected");
        ui_fill(view, NULL);
        return (void *)1;
    }
    if (id == 8) snd_event(SE_CONFIRM, ui_session(view));      /* 0.21: 8 = the page closes (Start or leaving); a btn_confirm sender check did not fire on Start (Dec 12 2026) */
    void *r = o_mapNotify(view, ev, a3, a4);
    if (id == EV_POINT_CLICK || id == EV_REFRESH) ui_fill(view, NULL);      /* never after 8 (confirm): the screen is on its way out */
    return r;
}

static int vt_set(void **vt, int slot, void *fn)
{
    DWORD old;
    if (!VirtualProtect(vt + slot, 8, PAGE_READWRITE, &old)) return 0;
    InterlockedExchangePointer(vt + slot, fn);
    VirtualProtect(vt + slot, 8, old, &old);
    return 1;
}
/* 0.24e (Alex, Dec 15 2026: "my show locked button broke in conquest"): GEM ConquestUI checks the code behind the
   campaign page's Bind / Update slots when it loads and switches its SHOW LOCKED button off if the slot points
   anywhere else; 0.24d swapped those slots first ("DynamicCampaignView::Bind: code ... not recognised" in
   gem_conquestui.log). So the swap waits until gem_conquestui.dll has loaded and set up (or 20 s without it): ours
   then wraps its hooks. The campaign page cannot open that early. */
static DWORD WINAPI view_hook_later(LPVOID unused)
{
    (void)unused;
    int waited = 0;
    while (!GetModuleHandleA("gem_conquestui.dll") && waited < 20000) { Sleep(100); waited += 100; }
    Sleep(3000);
    o_viewBind = (AnyFn)V_VIEW[SL_VBIND]; o_viewUpdate = (AnyFn)V_VIEW[SL_VUPDATE];
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!vt_set(V_VIEW, SL_VUPDATE, (void *)hk_view_update) || !vt_set(V_VIEW, SL_VBIND, (void *)hk_view_bind)) {
        vt_set(V_VIEW, SL_VUPDATE, (void *)o_viewUpdate); V_VIEW = NULL;
        logf_("relics: the campaign page's slots are not writable: free squads come on the map screen only");
    } else logf_("relics: campaign page hooked after %s", GetModuleHandleA("gem_conquestui.dll") ? "GEM ConquestUI" : "20 s (no GEM ConquestUI)");
    return 0;
}
/* 0.39: the result screen (eGUI_GameResult, views/GameResult.xml) */
#define PRIZE_MS 600000u                                        /* older = that screen was never opened */
static void **V_RESULT;
static AnyFn o_resUpdate;
static void *hk_res_update(void *view, void *a2, void *a3, void *a4)
{
    void *r = o_resUpdate(view, a2, a3, a4);
    int k = (int)g_prize.kind;
    if (k == CD_NONE || !cfg_enabled || !view || VT(view) != V_RESULT) return r;
    if (GetTickCount64() - g_prize.at > PRIZE_MS) { InterlockedExchange(&g_prize.kind, CD_NONE); return r; }
    char t[400];
    prize_text(k, t, sizeof t);
    int ok = t[0] && ui_text(view, "cl_battle_prize", t);
    if (ok) ui_visible(ui_child(view, "cl_battle_prize"), 1);
    InterlockedExchange(&g_prize.kind, CD_NONE);
    if (cfg_log) logf_("result screen: \"%s\" %s", t, ok ? "shown" : "NOT shown: no text cl_battle_prize in the layout");
    return r;
}
/* both slots or none; each original is stored before its slot is swapped */
static const char *patch_ui(void)
{
    o_mapShow = (AnyFn)V_MAP[SL_SHOW]; o_mapNotify = (AnyFn)V_MAP[SL_NOTIFY];
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!vt_set(V_MAP, SL_SHOW, (void *)hk_map_show)) return "the map's show slot is not writable";
    if (!vt_set(V_MAP, SL_NOTIFY, (void *)hk_map_notify)) { vt_set(V_MAP, SL_SHOW, (void *)o_mapShow); return "the map's Notify slot is not writable"; }
    /* 0.39: optional */
    V_RESULT = find_vtable_rtti(".?AVeGUI_GameResult@GUI2@@");
    if (V_RESULT && (V_RESULT[SL_FINDCHILD] != V_MAP[SL_FINDCHILD] || !in_text(V_RESULT[SL_VUPDATE]))) V_RESULT = NULL;
    if (V_RESULT) {
        o_resUpdate = (AnyFn)V_RESULT[SL_VUPDATE];
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (!vt_set(V_RESULT, SL_VUPDATE, (void *)hk_res_update)) V_RESULT = NULL;
    }
    logf_("result screen: %s", V_RESULT ? "hooked (cache / STC won)" : "class not recognised: no line for a cache or STC won");
    /* 0.24d: the campaign page; optional (without it the free squad still comes on the map screen) */
    if (!(V_VIEW = find_vtable_rtti(".?AVeGUI_DynamicCampaignView@GUI2@@")) || !V_VIEW[SL_VBIND] || !V_VIEW[SL_VUPDATE])
        logf_("relics: the campaign page class is not found: free squads come on the map screen only");
    else {
        HANDLE th = CreateThread(NULL, 0, view_hook_later, NULL, 0, NULL);
        if (th) CloseHandle(th); else view_hook_later(NULL);
    }
    return NULL;
}
#endif

/* ---------------------------------------------------------------- install */
static uint8_t *alloc_near(uint8_t *lo, uint8_t *hi)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t g = si.dwAllocationGranularity, reach = 0x70000000;
    uintptr_t from = (uintptr_t)hi > reach ? ((uintptr_t)hi - reach + g) & ~(g - 1) : g;
    uintptr_t to = (uintptr_t)lo + reach;
    for (uintptr_t a = (uintptr_t)lo & ~(g - 1); a >= from && a >= g; a -= g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    for (uintptr_t a = ((uintptr_t)hi + g) & ~(g - 1); a < to; a += g) {
        void *p = VirtualAlloc((void *)a, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

/* repoints the 4-byte displacement that ends at `end` to `to` */
static int set_disp(uint8_t *end, uint8_t *to)
{
    int64_t d = (int64_t)(to - end);
    if (d > 0x7FFFFFF0LL || d < -0x7FFFFFF0LL) return 0;
    int32_t d32 = (int32_t)d; DWORD old;
    if (!VirtualProtect(end - 4, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(end - 4, &d32, 4);
    VirtualProtect(end - 4, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), end - 8, 8);
    return 1;
}

static uint8_t *g_page;                                         /* the thunk page: 16 bytes per hook */

static const char *patch_sites(void)
{
    if (g_site_load[0] != 0xE8 || rel32(g_site_load, 5) != (uint8_t *)f_load) return "research load call changed (patched by another dll?)";
    if (g_site_finish[0] != 0xE8 || rel32(g_site_finish, 5) != (uint8_t *)f_finish) return "battle end call changed (patched by another dll?)";
    if (rel32(g_site_lua, 7) != (uint8_t *)f_getvar) return "Lua GetVar registration changed (patched by another dll?)";
    uint8_t *page = alloc_near(g_text.p, g_text.p + g_text.n);
    if (!page) return "no memory near the exe";
    static const uint8_t jmp[6] = { 0xFF, 0x25, 0, 0, 0, 0 };               /* jmp [rip+0] */
    void *target[7] = { (void *)hk_load, (void *)hk_finish, (void *)hk_getvar, (void *)hk_avail, (void *)hk_risk,
                        (void *)hk_lay_assign, (void *)hk_deal };          /* 4th: patch_map, 5th: patch_gar, 6th: patch_lay, 7th: patch_worlds */
    for (int i = 0; i < 7; i++) { memcpy(page + 16 * i, jmp, 6); memcpy(page + 16 * i + 6, &target[i], 8); }
    /* 8th (page + 112, 17 bytes; patch_ptpic): the point picture's path call hands its widget on as a fourth argument */
    static const uint8_t stub[9] = { 0x4C, 0x8B, 0xCF, 0xFF, 0x25, 0, 0, 0, 0 };  /* mov r9,rdi ; jmp [rip+0] */
    void *t8 = (void *)hk_pt_assign;
    memcpy(page + 112, stub, 9); memcpy(page + 121, &t8, 8);
    DWORD old;
    VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    orig_load = f_load; orig_finish = f_finish; orig_getvar = f_getvar;
    if (!set_disp(g_site_load + 5, page)) return "research load call not patchable";
    if (!set_disp(g_site_finish + 5, page + 16)) { set_disp(g_site_load + 5, (uint8_t *)f_load); return "battle end call not patchable"; }
    if (!set_disp(g_site_lua + 7, page + 32)) {
        set_disp(g_site_load + 5, (uint8_t *)f_load); set_disp(g_site_finish + 5, (uint8_t *)f_finish);
        return "Lua GetVar registration not patchable";
    }
    g_page = page;
    return NULL;
}

/* the free map's own patch: after patch_sites, only when find_map found everything; NULL = written */
static const char *patch_map(void)
{
    if (!g_page) return "the base hooks are not installed";
    if (!g_site_avail || !f_avail) return "not found";
    if (g_site_avail[0] != 0xE8 || rel32(g_site_avail, 5) != (uint8_t *)f_avail) return "availability call changed (patched by another dll?)";
    orig_avail = f_avail;                                       /* its thunk (page + 48) was written by patch_sites */
    if (!set_disp(g_site_avail + 5, g_page + 48)) return "availability call not patchable";
    return NULL;
}

/* the garrisons' own patch: after patch_sites, only when find_gar found everything; NULL = written */
static const char *patch_gar(void)
{
    if (!g_page) return "the base hooks are not installed";
    if (!g_site_risk || !f_risk) return "not found";
    if (g_site_risk[0] != 0xE9 || rel32(g_site_risk, 5) != (uint8_t *)f_risk) return "risk / reward jump changed (patched by another dll?)";
    orig_risk = f_risk;                                         /* its thunk (page + 64) was written by patch_sites */
    if (!set_disp(g_site_risk + 5, g_page + 64)) return "risk / reward jump not patchable";
    g_gar_on = 1;
    return NULL;
}

/* the map layout's own patch: after patch_sites, only when find_lay found everything; NULL = written */
static const char *patch_lay(void)
{
    if (!g_page) return "the base hooks are not installed";
    if (!g_site_lay || !g_pathAssign) return "not found";
    if (g_site_lay[0] != 0xE8 || rel32(g_site_lay, 5) != (uint8_t *)g_pathAssign) return "layout path call changed (patched by another dll?)";
    o_layAssign = g_pathAssign;                                 /* its thunk (page + 80) was written by patch_sites */
    if (!set_disp(g_site_lay + 5, g_page + 80)) return "layout path call not patchable";
    return NULL;
}

/* 0.7, the world shuffle's own patch: after patch_sites, only when find_worlds found everything; NULL = written */
static const char *patch_worlds(void)
{
    if (!g_page) return "the base hooks are not installed";
    if (!g_site_deal || !f_deal) return "not found";
    if (g_site_deal[0] != 0xE8 || rel32(g_site_deal, 5) != (uint8_t *)f_deal) return "map deal call changed (patched by another dll?)";
    orig_deal = f_deal;                                         /* its thunk (page + 96) was written by patch_sites */
    if (!set_disp(g_site_deal + 5, g_page + 96)) return "map deal call not patchable";
    return NULL;
}

/* 0.7, the planet pictures' own patch: after patch_sites, only when find_ptpic found everything; NULL = written */
static const char *patch_ptpic(void)
{
    if (!g_page) return "the base hooks are not installed";
    if (!g_site_pt || !g_pathAssign) return "not found";
    if (g_site_pt[0] != 0xE8 || rel32(g_site_pt, 5) != (uint8_t *)g_pathAssign) return "point picture path call changed (patched by another dll?)";
    o_ptAssign = g_pathAssign;                                  /* its stub (page + 112) was written by patch_sites */
    if (!set_disp(g_site_pt + 5, g_page + 112)) return "point picture path call not patchable";
    return NULL;
}

#ifndef CL_TEST
/* 0.7: the worlds' parts, each one of its own; ui = the map screen is installed */
static void install_worlds(int ui)
{
    const char *err;
    char types[300]; size_t n = 0; types[0] = 0;
    for (int i = 0; i < cfg_nwt && n < sizeof types - 60; i++)
        n += (size_t)snprintf(types + n, sizeof types - n, "%s%s %d maps / %d names", i ? ", " : "", cfg_wt[i].type, cfg_wt[i].supply, cfg_wt[i].nname);
    if (!cfg_shuffle) logf_("world shuffle: Shuffle=0: a new campaign's world types are those of map_points.set");
    else if ((err = find_worlds()) || (err = patch_worlds())) logf_("world shuffle: NOT installed: %s (a new campaign's world types are those of map_points.set)", err);
    else
        logf_("world shuffle: installed | map deal call exe+0x%llX -> dealer exe+0x%llX | name object: ctor exe+0x%llX assign exe+0x%llX dtor exe+0x%llX | "
              "types: %s | systems: short %d, normal %d, long %d, verylong %d, unlimited %d",
              OFF(g_site_deal), OFF(f_deal), OFF(f_nameCtor), OFF(f_nameAssign), OFF(f_nameDtor),
              types[0] ? types : "none (no Types= in the ini: nothing is shuffled)", cfg_ngrp[0], cfg_ngrp[1], cfg_ngrp[2], cfg_ngrp[3], cfg_ngrp[4]);
    if (!cfg_planets) logf_("planet pictures: Planets=0: the chart shows the game's own reward pictures");
    else if (!ui) logf_("planet pictures: NOT installed: the map screen is not installed (the chart shows the game's own reward pictures)");
    else if ((err = find_ptpic()) || (err = patch_ptpic())) logf_("planet pictures: NOT installed: %s (the chart shows the game's own reward pictures)", err);
    else {
        g_ptpic_on = 1;
        logf_("planet pictures: installed | picture path call exe+0x%llX -> assign exe+0x%llX (the widget handed on in r9) | pictures " PT_DIR
              "<type>/map_point_<reward>_<army>", OFF(g_site_pt), OFF(g_pathAssign));
    }
    logf_("world names: Names=%d%s | shown on the map: %s | exports cl_world_name, cl_battle_world | mission var %sworld", cfg_names,
          cfg_names ? "" : " (no names, no battle record)", ui ? "yes" : "no (no map screen)", cfg_prefix);
    logf_("warp storms: Storms=%d | Chance=%d%% a battle, %d-%d battles, none before battle %d, %d battle(s) between two%s", cfg_storm, cfg_st_chance,
          cfg_st_min, cfg_st_max, cfg_st_first + 1, cfg_st_gap,
          !cfg_storm || !cfg_st_chance ? " (off)" : orig_avail ? "" : " | NOT working: the free map's hook is not installed");
    logf_("invasion warnings: Invasions=%d | mission var %sinv (1 the warned invasion, 2 disrupted)%s", cfg_inv, cfg_prefix,
          !cfg_inv ? " (off)" : !cfg_fixdef ? " | NOT working: FixedDefence=0" : "");
    logf_("battle conditions: Conditions=%d | Chance=%d%% of the worlds, weights Fortified %d SupplyCache %d, CacheMP %d to %d at game %d, AmmoChance=%d%% AmmoAP %d, %d, %d | mission var %scond%s",
          cfg_cond, cfg_cd_chance, cfg_cdw[0], cfg_cdw[1], cfg_cachemp, cfg_cachelate, cfg_cachegame, cfg_ammoch, cfg_ammoap, cfg_ammomid, cfg_ammolate, cfg_prefix, !cfg_cond || !cfg_cd_chance ? " (off)" : "");
}

static void install(void)
{
    const char *err = find_all((uint8_t *)GetModuleHandleW(NULL));
    if (err) { logf_("[GEM CampaignLink %s] NOT installed: %s", CL_VERSION, err); return; }
    if (!cfg_enabled) { logf_("[GEM CampaignLink %s] Enabled=0: not installed", CL_VERSION); return; }
    if ((err = patch_sites())) { logf_("[GEM CampaignLink %s] NOT installed: %s", CL_VERSION, err); return; }
    char exp[400]; size_t n = 0; exp[0] = 0;
    for (int i = 0; i < cfg_nexp && n < sizeof exp - 50; i++) n += (size_t)snprintf(exp + n, sizeof exp - n, "%s%s", i ? "," : "", cfg_exp[i]);
    logf_("[GEM CampaignLink %s] installed | battle start: call exe+0x%llX -> research loader exe+0x%llX | battle end: call "
          "exe+0x%llX -> session.finish exe+0x%llX | Lua GetVar registration exe+0x%llX | GetVar exe+0x%llX SetVar exe+0x%llX | "
          "research getter exe+0x%llX addUnlocked exe+0x%llX | Prefix=%s Export=%s EarlySync=%d Apply=%d Log=%d",
          CL_VERSION, OFF(g_site_load), OFF(f_load), OFF(g_site_finish), OFF(f_finish), OFF(g_site_lua), OFF(f_getvar), OFF(f_setvar),
          OFF(f_research), OFF(f_add), cfg_prefix, exp, cfg_early, cfg_apply, cfg_log);
    /* the free map is a part of its own: without it everything above still works */
    int nl = 0;
    for (int d = 0; d < N_DUR; d++) nl += cfg_nlink[d];
    if (!cfg_free && !(cfg_links && nl) && !cfg_lanes && !(cfg_storm && cfg_st_chance > 0))
        logf_("free map: FreeMap=0, no links, no lanes, no storms: the campaign map is the engine's own; with it go FixedDefence, the invasion warnings and the "
              "support assets lost with a handed-over world");
    else if ((err = find_map()) || (err = patch_map())) logf_("free map: NOT installed: %s (the campaign map is the engine's own)", err);
    else
        logf_("free map: installed | availability call exe+0x%llX -> exe+0x%llX | link function exe+0x%llX | new exe+0x%llX delete exe+0x%llX | "
              "FreeMap=%d AttackDepth=%d AIFree=%d DefendDepth=%d FreeHQ=%d Links=%d | links: short %d, normal %d, long %d, verylong %d, unlimited %d",
              OFF(g_site_avail), OFF(f_avail), OFF(f_relink), OFF(f_alloc), OFF(f_free),
              cfg_free, cfg_adepth, cfg_aifree, cfg_ddepth, cfg_freehq, cfg_links,
              cfg_nlink[0], cfg_nlink[1], cfg_nlink[2], cfg_nlink[3], cfg_nlink[4]);
    /* 0.5: the map's size and the pictures for the garrison symbols: parts of their own */
    if (!cfg_mapui) logf_("map layout: MapUI=0: the campaign map keeps the game's own layout, no garrison symbols");
    else if ((err = find_lay())) logf_("map layout: NOT installed: %s (the campaign map keeps the game's own layout, no garrison symbols)", err);
    else {
        const char *pe = find_pics();
        g_okPics = !pe;
        if (pe) logf_("garrison symbols: NOT installed: %s (no symbols; the map's size follows MapLayout only when it is set to 2 or 3)", pe);
        if ((err = patch_lay())) logf_("map layout: NOT installed: %s (the campaign map keeps the game's own layout)", err);
        else
            logf_("map layout: installed | layout path call exe+0x%llX -> assign exe+0x%llX, normalise exe+0x%llX | MapLayout=%d (0 by the game window: "
                  "medium from %d x %d, large from %d x %d) | pictures: %s, image +0x%X, SetImage exe+0x%llX, path destructor exe+0x%llX, picture check "
                  "exe+0x%llX | MapSymbols=%d",
                  OFF(g_site_lay), OFF(g_pathAssign), OFF(g_pathNorm), cfg_layout, cfg_lay_m[0], cfg_lay_m[1], cfg_lay_l[0], cfg_lay_l[1],
                  g_okPics ? "found" : "NOT found", O_PIC_IMG, g_okPics ? OFF(g_setImage) : 0ULL, g_okPics ? OFF(g_pathDtor) : 0ULL,
                  g_okPics ? OFF(g_texExists) : 0ULL, cfg_symbols);
    }
    /* garrisons: a part of their own too */
    if (!cfg_gar) logf_("garrisons: Garrisons=0: no garrisons (risk is the engine's own roll, cl_gar reads 0); with them go scouting, the enemy's support assets and "
                          "the attacker's force shown on a defence");
    else if ((err = find_gar()) || (err = patch_gar())) logf_("garrisons: NOT installed: %s (risk is the engine's own roll, cl_gar reads 0)", err);
    else {
    char arm[300]; size_t an = 0; arm[0] = 0;
    for (int i = 0; i < cfg_ngarmy && an < sizeof arm - 60; i++) {
        an += (size_t)snprintf(arm + an, sizeof arm - an, "%s%s", i ? " " : "", cfg_garmy[i].army);
        for (int k = 0; k < cfg_garmy[i].n && an < sizeof arm - 30; k++)
            an += (size_t)snprintf(arm + an, sizeof arm - an, "%c%d:%d", k ? ',' : '=', cfg_garmy[i].id[k], cfg_garmy[i].w[k]);
    }
    logf_("garrisons: installed | risk / reward jump exe+0x%llX -> exe+0x%llX | Strength=%d,%d,%d HQStrength=%d ScoutsPerTurn=%d AirfieldScouts=%d | "
          "support assets: AirAssets=%d ArtilleryAssets=%d (-1 = one for every %d map points) SupportRange=%d SupportMove=%d AssetCapture=%d AssetBases=%d AssetBasesDefence=%d | doctrines: %s | store %s",
          OFF(g_site_risk), OFF(f_risk), cfg_str[0], cfg_str[1], cfg_str[2], cfg_hqstr, cfg_scouts, cfg_airscouts,
          cfg_nair, cfg_narty, cfg_suppts, cfg_suprange, cfg_supmove, cfg_supkill, cfg_supbase, cfg_supdef, arm, g_garDir[0] ? g_garDir : "none");
    }
    {   /* 0.42 */
        char ft[300]; mf_table(ft, sizeof ft);
        logf_("map forces: tanks/artillery/anti-air/mechanised/air assault from played games: %s | %s: %s%d file(s)%s%s",
              ft, "set\\dynamic_campaign\\" MF_FILE, cfg_modforces ? "" : "ModForces=0, ", g_mf_files, g_mf_files ? ": " : "", g_mf_log);
        logf_("mods switched on: %d (%s)", g_non, g_on_from[0] ? g_on_from : "no options.set found: mod files go by folder name only");    /* 0.42-g1 */
    }
    /* the map screen: since 0.7 also without garrisons (world names, storms) */
    int ui = 0;
    if (!cfg_mapui) logf_("map screen: MapUI=0: nothing of the dll is shown on the campaign map; garrisons cannot be scouted there");
    else if ((err = find_ui()) || (err = patch_ui())) logf_("map screen: NOT installed: %s (nothing of the dll is shown on the campaign map; garrisons cannot be scouted)", err);
    else { ui = 1;
    logf_("map screen: installed | eCampaignMap vtable exe+0x%llX: show [19] exe+0x%llX, Notify [34] exe+0x%llX | view +0x%X -> campaign view, session at "
          "+0x%X, widgets +0x%X, selected +0x%X | point widget: point +0x%X, hover panel +0x%X | dialog: notify list +0x%X, text +0x%X | "
          "FindChild exe+0x%llX AddNotifyMapping exe+0x%llX SetText exe+0x%llX | localized texts %s",
          OFF(V_MAP), OFF(o_mapShow), OFF(o_mapNotify), O_MAP_OWNER, O_VIEW_SES, O_MAP_WID, O_MAP_SEL, O_W_POINT, O_W_HOVER, O_DLG_NOTIFY, O_DLG_TEXT,
          OFF(g_findChild), OFF(g_notifyMap), OFF(g_setText), g_locEntry ? "found" : "NOT found: English texts");
    {   /* 0.8: parts of their own: without one the popup stays over its world / the symbols have no hints */
        const char *le = find_loc(), *he = le ? "no location" : find_hint();
        logf_("map popup and hints: location %s%s | hint %s%s | dialog: location +0x%X (size +0x%X), parent +0x%X, moved slot %d, hint +0x%X, hint slot %d | "
              "MapPopup=%d MapHints=%d", le ? "NOT found: " : "found", le ? le : "", he ? "NOT found: " : "found", he ? he : "",
              O_DLG_LOC, O_DLG_LOC ? O_DLG_LOC + 8 : 0, O_DLG_PARENT, SL_MOVED, O_DLG_HINT, SL_HINTED, cfg_popup, cfg_hints);
    }
    {   /* 0.24 */
        int np = 0; char pools[400]; size_t pn = 0; pools[0] = 0;
        for (int i = 0; i < cfg_nrpool && pn < sizeof pools - 28; i++) { np += cfg_rpool[i].n; pn += (size_t)snprintf(pools + pn, sizeof pools - pn, "%s%s %d%s", i ? ", " : "", cfg_rpool[i].army, cfg_rpool[i].n, cfg_rpool[i].mod ? " (mod)" : ""); }
        const char *re = !cfg_relic ? "Relics=0" : !cfg_rl_grant ? "Grant=0" : find_relic();
        if (!re && g_buy_ses != O_VIEW_SES) { re = "the buy's session offset differs from the map's"; f_buy = NULL; }
        logf_("relics: Relics=%d Chance=%d Unlock=%d | pools: %s | free squad: %s%s | buy exe+0x%llX (resources +0x%X, session +0x%X) cost exe+0x%llX squads exe+0x%llX lookup exe+0x%llX",
              cfg_relic, cfg_rl_chance, cfg_rl_unlock, np ? pools : "none (no relic worlds)", re ? "NOT installed: " : "installed", re ? re : "",
              OFF(f_buy), g_buy_res, g_buy_ses, OFF(f_cost), OFF(f_squads), OFF(f_lookup));
        /* 0.41-g1 */
        if (!cfg_rl_modpools) logf_("relics: mod pools: ModPools=0, the ini's Pool_ lines only");
        else logf_("relics: mod pools (set\\dynamic_campaign\\" MP_FILE ": a faction group replaces Pool_<army>, a doctrine group Pool_<tag>): %d file(s)%s%s | mod folders under %s",
                   g_mp_files, g_mp_files ? ": " : "", g_mp_log, g_mp_root[0] ? g_mp_root : "(the game's folder was not found)");
    }
    {   /* 0.21 */
        const char *se = cfg_snd ? find_snd() : "MapSounds=0";
        logf_("map sounds: %s%s | play exe+0x%llX (name ctor exe+0x%llX assign exe+0x%llX finish exe+0x%llX dtor exe+0x%llX, %d call sites agree) | "
              "variants Attack %d,%d Defend %d,%d Invasion %d,%d Storm %d,%d Scout %d,%d Confirm %d,%d", se ? "NOT installed: " : "installed",
              se ? se : "", OFF(g_sndPlay), OFF(g_sndCtor), OFF(g_sndAssign), OFF(g_sndFin), OFF(g_sndDtor), g_snd_sites,
              cfg_snd_n[0][0], cfg_snd_n[0][1], cfg_snd_n[1][0], cfg_snd_n[1][1], cfg_snd_n[2][0], cfg_snd_n[2][1],
              cfg_snd_n[3][0], cfg_snd_n[3][1], cfg_snd_n[4][0], cfg_snd_n[4][1], cfg_snd_n[5][0], cfg_snd_n[5][1]);
    }
    }
    install_worlds(ui);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        char path[MAX_PATH], ini[MAX_PATH], exe[MAX_PATH], *nm;
        DWORD n = GetModuleFileNameA(inst, path, MAX_PATH);
        if (n == 0 || n >= MAX_PATH - 16) return TRUE;
        char *dot = strrchr(path, '.');
        if (dot) *dot = 0;
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        nm = strrchr(exe, '\\'); nm = nm ? nm + 1 : exe;
        if (strstr(nm, "_ed")) return TRUE;                                 /* no conquest in the editor */
        snprintf(ini, sizeof ini, "%s.ini", path);
        snprintf(g_logpath, sizeof g_logpath, "%s%s.log", path, strstr(nm, "_server") ? "_server" : "");
        load_ini(ini);
        gar_dir_from(path, g_garDir, sizeof g_garDir, &g_garRo);
        install();
    }
    return TRUE;
}
#else
/* ---------------------------------------------------------------- offline test */
/* cl_test.exe                 the rules on a fake session, research map and mission vars
   cl_test.exe <exe> [none | noui]   the finders + patches on that mapped exe ("none" = must find nothing,
                                     "noui" = everything but the map screen: the server exe) */
#define NR 16
#define NV 200
static __attribute__((aligned(16))) uint8_t t_rhead[0x78], t_rnode[NR][0x78], t_robj[0x40], t_pts[3][P_SIZE];
static __attribute__((aligned(16))) struct { uint8_t head[0x1D8], session[0x400]; } t_page;
#define t_ses t_page.session
static char t_keys[NR][64];
static int t_nr;
static MsString t_list[16];
static char t_lstore[16][64];
static struct { char name[96]; int v; } t_var[NV];
static int t_nvar, t_adds, t_loads, t_finishes, t_bad;

static uint8_t *t_research(void) { return t_robj; }
static void t_ms(MsString *s, char *store, const char *text)
{
    memset(s, 0, sizeof *s); s->size = strlen(text);
    if (s->size < 16) { memcpy(s->u.buf, text, s->size + 1); s->cap = 15; } else { strcpy(store, text); s->u.ptr = store; s->cap = 63; }
}
static void t_res_reset(void)
{
    t_nr = 0; memset(t_rhead, 0, sizeof t_rhead); t_rhead[0x19] = 1;
    *(uint8_t **)t_rhead = *(uint8_t **)(t_rhead + 8) = *(uint8_t **)(t_rhead + 0x10) = t_rhead;
    *(uint8_t **)(t_robj + R_HEAD) = t_rhead;
}
static void t_res_add(const char *name, int unlocked)
{
    uint8_t *nd = t_rnode[t_nr]; memset(nd, 0, 0x78);
    *(uint8_t **)nd = t_rhead; *(uint8_t **)(nd + 0x10) = t_rhead;
    *(uint8_t **)(nd + 8) = t_nr ? t_rnode[t_nr - 1] : t_rhead;
    if (t_nr) *(uint8_t **)(t_rnode[t_nr - 1] + 0x10) = nd; else *(uint8_t **)(t_rhead + 8) = nd;
    t_ms((MsString *)(nd + RN_KEY), t_keys[t_nr], name);
    nd[RN_UNLOCK] = (uint8_t)unlocked;
    t_nr++;
}
static int t_getvar(void *self, const MsString *n)
{
    (void)self;
    for (int i = 0; i < t_nvar; i++) if (!strcmp(t_var[i].name, ms_cstr(n))) return t_var[i].v;
    return 0;
}
static void t_setvar(void *self, const MsString *n, int v)
{
    (void)self;
    for (int i = 0; i < t_nvar; i++) if (!strcmp(t_var[i].name, ms_cstr(n))) { t_var[i].v = v; return; }
    if (t_nvar >= NV) { printf("  too many test vars\n"); exit(1); }
    strcpy(t_var[t_nvar].name, ms_cstr(n)); t_var[t_nvar++].v = v;
}
static int t_has_var(const char *name) { for (int i = 0; i < t_nvar; i++) if (!strcmp(t_var[i].name, name)) return 1; return 0; }
/* the engine's addUnlocked: copies the string to the end of the session list */
static void t_add(uint8_t *ses, const MsString *name)
{
    MsString *e = *(MsString **)(ses + S_UNLOCK + 8);
    int k = (int)(e - t_list);
    t_ms(e, t_lstore[k], ms_cstr(name));
    *(MsString **)(ses + S_UNLOCK + 8) = e + 1;
    t_adds++;
}
static void *t_load(uint8_t *r, uint8_t *a, uint8_t *l) { (void)r; (void)a; (void)l; t_loads++; return (void *)0x1234; }
static int t_countgames;
static void *t_finish(uint8_t *s, int won) { (void)won; t_finishes++; *(int32_t *)(s + S_GAMES) += t_countgames; ((float *)(s + S_RES))[0] += 100; return (void *)0x5678; }
static int t_listed(const char *name) { return list_find(t_ses, name, strlen(name)) >= 0; }
static void t_list_set(const char **names, int n)
{
    for (int i = 0; i < n; i++) t_ms(&t_list[i], t_lstore[i], names[i]);
    *(MsString **)(t_ses + S_UNLOCK) = t_list; *(MsString **)(t_ses + S_UNLOCK + 8) = t_list + n;
    *(MsString **)(t_ses + S_UNLOCK + 16) = t_list + 16;
}
static void t_point(int k, const char *name, const char *owner, int risk, int reward)
{
    static char st[3][2][64];
    memset(t_pts[k], 0, P_SIZE);
    t_ms((MsString *)(t_pts[k] + P_NAME), st[k][0], name);
    t_ms((MsString *)(t_pts[k] + P_OWNER + NAME_STR), st[k][1], owner);
    *(int32_t *)(t_pts[k] + P_RISK) = risk; *(int32_t *)(t_pts[k] + P_REWARD) = reward;
}
static int gv(const char *name) { MsString s; ms_set(&s, name); return hk_getvar(NULL, &s); }
static void ok(int cond, const char *what) { printf("  %-78s %s\n", what, cond ? "OK" : "FAIL"); if (!cond) t_bad = 1; }

/* ---- a fake campaign map: points, the engine's link function and its availability rule */
#define TM 24
static __attribute__((aligned(16))) uint8_t t_map[TM][P_SIZE];
static uint8_t *t_pv[TM][40];
static char t_mst[TM][2][64];
static int t_nmap, t_relinks, t_avails, t_rolls, t_nalloc, t_nfree;

static void *t_alloc(size_t n) { size_t *h = malloc(n + 16); h[0] = n; t_nalloc++; return h + 2; }
static void t_freefn(void *p, size_t n)
{
    size_t *h = (size_t *)p - 2;
    if (h[0] != n) { printf("  freed with the wrong size (%u, allocated %u)\n", (unsigned)n, (unsigned)h[0]); t_bad = 1; }
    t_nfree++; free(h);
}
static void t_map_reset(void)
{
    t_nmap = 0; memset(t_map, 0, sizeof t_map);
    *(uint8_t **)(t_ses + S_POINTS) = t_map[0]; *(uint8_t **)(t_ses + S_POINTS + 8) = t_map[0];
}
static uint8_t *t_mp(const char *name, char owner, int col)
{
    uint8_t *p = t_map[t_nmap]; char o[2] = { owner, 0 };
    t_ms((MsString *)(p + P_NAME), t_mst[t_nmap][0], name);
    t_ms((MsString *)(p + P_OWNER + NAME_STR), t_mst[t_nmap][1], o);
    *(int32_t *)(p + P_COL) = col;
    t_nmap++;
    *(uint8_t **)(t_ses + S_POINTS + 8) = (uint8_t *)(t_map + t_nmap);
    return p;
}
static uint8_t *t_find(const char *name)
{
    for (int i = 0; i < t_nmap; i++) if (!strcmp(ms_cstr(pt_name(t_map[i])), name)) return t_map[i];
    printf("  no test point %s\n", name); exit(1);
}
static void t_own(const char *names, char owner)        /* blank-separated point names */
{
    char buf[400], o[2] = { owner, 0 }; strcpy(buf, names);
    for (char *w = strtok(buf, " "); w; w = strtok(NULL, " ")) {
        uint8_t *p = t_find(w);
        t_ms((MsString *)(p + P_OWNER + NAME_STR), t_mst[(p - t_map[0]) / P_SIZE][1], o);
    }
}
/* 0.18: as the engine: counts the game, a won attack hands the fought world over */
static void *t_finish_take(uint8_t *s, int won)
{
    char nm[40];
    snprintf(nm, sizeof nm, "%s", ms_cstr((const MsString *)(s + S_POINT)));
    if ((won & 0xFF) && s[S_ATTACK]) t_own(nm, 'a');
    (*(int32_t *)(s + S_GAMES))++;
    return (void *)0x5678;
}
static void t_link(const char *a, const char *b)        /* as a save holds it: a name on both points, vectors exactly full */
{
    uint8_t *pa = t_find(a), *pb = t_find(b);
    if (!adj_push(pa, b, strlen(b)) || !adj_push(pb, a, strlen(a))) { printf("  test link failed\n"); exit(1); }
}
/* a battle's session: the engine's link pointers are not there */
static void t_nolinks(void) { for (int i = 0; i < t_nmap; i++) for (int k = 0; k < 3; k++) *(uint8_t ***)(t_map[i] + P_ADJ + 8 * k) = NULL; }
static int t_adj_count(const char *name) { uint8_t *p = t_find(name); return (int)(*(MsString **)(p + P_ADJN + 8) - *(MsString **)(p + P_ADJN)); }
static int t_av(const char *name) { return t_find(name)[P_AVAIL]; }
static int t_av_count(void) { int n = 0; for (int i = 0; i < t_nmap; i++) n += t_map[i][P_AVAIL] != 0; return n; }
static int t_av_is(const char *names)                   /* exactly these points can be fought over */
{
    char buf[400]; int n = 0; strcpy(buf, names);
    for (char *w = strtok(buf, " "); w; w = strtok(NULL, " ")) { if (!t_av(w)) return 0; n++; }
    return n == t_av_count();
}
#define T_OWN(p) (ms_cstr((const MsString *)((p) + P_OWNER + NAME_STR))[0])
#define T_COL(p) (*(int32_t *)((p) + P_COL))
static int t_nb(uint8_t *p, char own)
{
    for (uint8_t **nb = *(uint8_t ***)(p + P_ADJ), **ne = *(uint8_t ***)(p + P_ADJ + 8); nb < ne; nb++) if (T_OWN(*nb) == own) return 1;
    return 0;
}
/* the engine's hand-over of cut off points, as read from exe+0xFA560 / +0xFBEF0: one set a side, flooded from its
   headquarters through that side's points; then every other point not in its own side's set changes sides */
static int t_cutoff;
static void t_flood(uint8_t *p, char side, uint8_t *in)
{
    for (uint8_t **nb = *(uint8_t ***)(p + P_ADJ), **ne = *(uint8_t ***)(p + P_ADJ + 8); nb < ne; nb++) {
        int k = (int)((*nb - t_map[0]) / P_SIZE);
        if (T_OWN(*nb) != side || in[k]) continue;
        in[k] = 1; t_flood(*nb, side, in);
    }
}
static void t_engine_handover(void)
{
    uint8_t ina[TM] = { 0 }, inb[TM] = { 0 }, *hqa = t_find("hq_a"), *hqb = t_find("hq_b");
    t_flood(hqa, 'a', ina); t_flood(hqb, 'b', inb);
    for (int i = 0; i < t_nmap; i++) {
        uint8_t *p = t_map[i];
        if (p == hqa || p == hqb) continue;
        char o = T_OWN(p);
        if ((o == 'a' && !ina[i]) || (o == 'b' && !inb[i])) {
            char n[2] = { o == 'a' ? 'b' : 'a', 0 };
            t_ms((MsString *)(p + P_OWNER + NAME_STR), t_mst[i][1], n);
        }
    }
}
/* the engine's rule, as read from exe+0xFA560 (the cut-off hand-over only with t_cutoff) */
static void t_engine_avail(uint8_t *ses)
{
    uint8_t *hqa = t_find("hq_a"), *hqb = t_find("hq_b");
    t_avails++;
    if (t_cutoff) t_engine_handover();
    if (ses[S_ATTACK]) {
        int r14 = T_COL(hqb);
        for (int i = 0; i < t_nmap; i++) if (T_OWN(t_map[i]) != 'a' && T_COL(t_map[i]) - 1 < r14) r14 = T_COL(t_map[i]) - 1;
        for (int i = 0; i < t_nmap; i++) {
            uint8_t *p = t_map[i];
            int r15 = (p != hqb) + 1;
            p[P_AVAIL] = T_OWN(p) == 'b' && t_nb(p, 'a') && T_COL(p) <= r15 + r14;
        }
        return;
    }
    int r13 = T_COL(hqa), nc = 0; uint8_t *cand[TM];
    for (int i = 0; i < t_nmap; i++) if (T_OWN(t_map[i]) != 'b' && T_COL(t_map[i]) + 1 > r13) r13 = T_COL(t_map[i]) + 1;
    for (int i = 0; i < t_nmap; i++) {
        uint8_t *p = t_map[i];
        p[P_AVAIL] = T_OWN(p) == 'a' && t_nb(p, 'b') && T_COL(p) >= (p == hqa) - 2 + r13;
        if (p[P_AVAIL]) cand[nc++] = p;
    }
    if (nc) {
        uint32_t s = *(uint32_t *)(ses + S_RNG) * 0x7FF8A3EDu + 0x2AA01D31u;
        *(uint32_t *)(ses + S_RNG) = s; ++*(int32_t *)(ses + S_RNG + 4);
        int k = (int)((s >> 8) % (uint32_t)nc);
        for (int i = 0; i < nc; i++) if (i != k) cand[i][P_AVAIL] = 0;
    }
}
/* the engine's link function: pointers from the names, then the (patched) availability call, then risk / reward */
static void t_relink(uint8_t *ses)
{
    t_relinks++;
    for (int i = 0; i < t_nmap; i++) {
        uint8_t *p = t_map[i]; int k = 0;
        for (MsString *b = *(MsString **)(p + P_ADJN), *e = *(MsString **)(p + P_ADJN + 8); b < e; b++) t_pv[i][k++] = t_find(ms_cstr(b));
        *(uint8_t ***)(p + P_ADJ) = t_pv[i]; *(uint8_t ***)(p + P_ADJ + 8) = t_pv[i] + k; *(uint8_t ***)(p + P_ADJ + 16) = t_pv[i] + 40;
    }
    hk_avail(ses);
    hk_risk(ses);
}
/* the engine's risk / reward roll: the points that can be fought over get low, standard, high by order; the others none */
static void t_engine_risk(uint8_t *ses)
{
    int k = 0;
    (void)ses;
    t_rolls++;
    for (int i = 0; i < t_nmap; i++) {
        *(int32_t *)(t_map[i] + P_RISK) = t_map[i][P_AVAIL] ? (k < 2 ? k : 2) : 3;
        *(int32_t *)(t_map[i] + P_REWARD) = t_map[i][P_AVAIL] ? 1 : 5;
        k += t_map[i][P_AVAIL] != 0;
    }
}
static int t_risk(const char *name) { return *(int32_t *)(t_find(name) + P_RISK); }
static void t_gar(const char *name, Gar *g) { gar_of(t_find(name), g); }
static int t_gar_ok(const Gar *g, int lo, int hi)        /* doctrine in lo..hi, forces in range, never armour behind armour */
{
    return g->doc >= lo && g->doc <= hi && g->prim >= 1 && g->prim <= 3 && g->sec >= 0 && g->sec <= 4 && g->str >= 1 && g->str <= 3
           && !(g->prim == 2 && g->sec == 1);
}
/* 0.24: the relic grant's engine functions */
static __attribute__((aligned(16))) uint8_t t_sqobj[0x40], t_sqs[MAX_RL + 4][SQ_REC], t_unitA[0x60], t_unitB[0x60];
static int t_nsq, t_buys, t_buy_refuse;
static uint32_t t_sqid = 100;
static void t_sq_sync(void) { *(uint8_t **)(t_sqobj + SQ_VEC) = t_sqs[0]; *(uint8_t **)(t_sqobj + SQ_VEC + 8) = t_sqs[t_nsq]; }
static void t_sq_add(uint32_t id, void *unit) { memset(t_sqs[t_nsq], 0, SQ_REC); *(uint32_t *)t_sqs[t_nsq] = id; *(void **)(t_sqs[t_nsq] + SQ_UNIT) = unit; t_nsq++; t_sq_sync(); }
static void t_sq_drop(uint32_t id)
{
    for (int i = 0; i < t_nsq; i++) if (*(uint32_t *)t_sqs[i] == id) { memmove(t_sqs[i], t_sqs[i + 1], (size_t)(t_nsq - i - 1) * SQ_REC); t_nsq--; break; }
    t_sq_sync();
}
static uint8_t *t_squads(void) { return t_sqobj; }
static float t_costmp = 500;
static void *t_cost(float *out, void *unit, void *sq) { (void)unit; (void)sq; out[0] = t_costmp; out[1] = 2; out[2] = 0; out[3] = 0; return out; }
static uint8_t t_buy(void *view, void *unit, int stage)
{
    float *r = (float *)((uint8_t *)view + g_buy_res), c[4];
    t_cost(c, unit, NULL);
    t_buys++;
    if (t_buy_refuse || stage || r[0] < c[0] || r[1] < c[1]) return 0;
    for (int j = 0; j < 4; j++) r[j] -= c[j];
    t_sq_add(++t_sqid, unit);
    return 1;
}
static void *t_lookup(const void *tag)
{
    const MsString *s = (const MsString *)((const uint8_t *)tag + NAME_STR);
    char alt[32]; snprintf(alt, sizeof alt, "relic_b(%s)", g_gs.uarmy);
    if (!strcmp(ms_cstr(s), "relic_a")) return t_unitA;
    if (!strcmp(ms_cstr(s), alt)) return t_unitB;
    return NULL;
}
static volatile int t_held;
static DWORD WINAPI t_hold(void *ms)                            /* holds the store file for that long */
{
    HANDLE h = ms ? CreateFileA(g_gs.file, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    t_held = 1;
    if (h != INVALID_HANDLE_VALUE) { Sleep((DWORD)(intptr_t)ms); CloseHandle(h); }
    return 0;
}
static void t_gar_fresh(void) { memset(&g_gs, 0, sizeof g_gs); }
static void t_take(uint8_t *ses) { g_ses = ses; g_sesPt[0] = PTRV(ses, S_POINTS); g_sesPt[1] = PTRV(ses, S_POINTS + 8); }   /* as hk_load */
/* the Normal map of the save "MAPTEST 2 Defend" (17 points), everything the enemy's but hq_a and point_1_1 */
static void t_normal_map(void)
{
    static const char *pts[] = { "hq_a", "point_1_1", "point_2_1", "point_2_2", "point_3_1", "point_3_3", "point_3_2", "point_4_3", "point_4_2",
                                 "point_4_1", "point_5_3", "point_5_1", "point_5_2", "point_6_2", "point_6_1", "point_7_1", "hq_b" };
    static const char *lk[][2] = { { "hq_a", "point_1_1" }, { "point_1_1", "point_2_1" }, { "point_1_1", "point_2_2" }, { "point_2_1", "point_3_1" },
        { "point_2_2", "point_3_1" }, { "point_2_2", "point_3_3" }, { "point_2_2", "point_3_2" }, { "point_3_1", "point_4_2" }, { "point_3_1", "point_4_1" },
        { "point_3_3", "point_4_3" }, { "point_3_2", "point_4_3" }, { "point_3_2", "point_4_2" }, { "point_4_3", "point_5_3" }, { "point_4_3", "point_5_2" },
        { "point_4_2", "point_5_1" }, { "point_4_2", "point_5_2" }, { "point_4_1", "point_5_1" }, { "point_5_3", "point_6_2" }, { "point_5_1", "point_6_1" },
        { "point_5_2", "point_6_2" }, { "point_5_2", "point_6_1" }, { "point_6_2", "point_7_1" }, { "point_6_1", "point_7_1" }, { "point_7_1", "hq_b" } };
    t_map_reset();
    for (size_t i = 0; i < sizeof pts / sizeof *pts; i++) {
        int col = 0;
        if (sscanf(pts[i], "point_%d_", &col) != 1) col = !strcmp(pts[i], "hq_a") ? 0 : 8;
        t_mp(pts[i], i < 2 ? 'a' : 'b', col);
    }
    for (size_t i = 0; i < sizeof lk / sizeof *lk; i++) t_link(lk[i][0], lk[i][1]);
}
static void t_cfg_map(int freemap, int adepth, int aifree, int ddepth, int freehq)
{
    cfg_free = freemap; cfg_adepth = adepth; cfg_aifree = aifree; cfg_ddepth = ddepth; cfg_freehq = freehq;
}

/* 0.5: the layout hook on a stub "assign" */
static char t_lay_got[96];
static int  t_lay_calls;
static void *t_assign(void *path, const char *text, size_t len)
{
    (void)path; t_lay_calls++;
    snprintf(t_lay_got, sizeof t_lay_got, "%.*s", (int)(len < 90 ? len : 90), text);
    return (void *)0x77;
}
static int t_sym(const char *want, int prim, int sec, int str, int enemy, int scouted, int avail, int air, int arty, char side)
{
    Gar g = { 1, prim, sec, str };
    char out[4][SYM_LEN], got[4 * SYM_LEN + 8];
    sym_pick(&g, enemy, scouted, avail, air, arty, 0, 0, side, out);
    snprintf(got, sizeof got, "%s|%s|%s|%s", out[0], out[1], out[2], out[3]);
    return !strcmp(got, want);
}
/* 0.18: with the assets based on the point itself */
static int t_symb(const char *want, int enemy, int scouted, int avail, int air, int arty, int ab, int rb)
{
    Gar g = { 1, 1, 0, 2 };
    char out[4][SYM_LEN], got[4 * SYM_LEN + 8];
    sym_pick(&g, enemy, scouted, avail, air, arty, ab, rb, 'r', out);
    snprintf(got, sizeof got, "%s|%s|%s|%s", out[0], out[1], out[2], out[3]);
    return !strcmp(got, want);
}

/* 0.7: stand-ins for the engine's name object functions, the map dealer and the picture path call */
#define T_SYS "hq_a | point_1_1 point_2_1 point_2_2 | point_3_1 point_3_2 point_3_3 | point_4_1 point_4_2 point_4_3 | " \
              "point_5_1 point_5_2 point_5_3 | point_6_1 point_6_2 point_7_1 | hq_b"
static int t_nctor, t_ndtor, t_nassign, t_deals, t_deal_other;
static void t_nameCtor(void *self, const MsString *text)
{
    MsString *s = (MsString *)((uint8_t *)self + NAME_STR);
    size_t n = text->size < 15 ? text->size : 15;
    t_nctor++;
    memset(self, 0, 0x60);
    memcpy(s->u.buf, ms_cstr(text), n); s->size = n; s->cap = 15;
}
static void t_nameAssign(void *dst, const void *src) { t_nassign++; memcpy((uint8_t *)dst + NAME_STR, (const uint8_t *)src + NAME_STR, sizeof(MsString)); }
static void t_nameDtor(void *self) { (void)self; t_ndtor++; }
static void t_land(const char *type) { for (int i = 0; i < t_nmap; i++) ms_set((MsString *)(t_map[i] + P_LAND + NAME_STR), type); }
static const char *t_land_of(const char *name) { static char b[16]; land_of(t_find(name), b, sizeof b); return b; }
static void t_deal(uint8_t *ses)        /* the dealer: counts the worlds that are no agri world when it runs */
{
    (void)ses; t_deals++; t_deal_other = 0;
    for (int i = 0; i < t_nmap; i++) { char ty[16]; land_of(t_map[i], ty, sizeof ty); t_deal_other += strcmp(ty, "agri") != 0; }
}
/* the shuffled 17-point map: every system one type, no type over its maps, every type there; sig = a letter a system */
static int t_shuffle_ok(char *sig)
{
    static const char *const first[7] = { "hq_a", "point_1_1", "point_3_1", "point_4_1", "point_5_1", "point_6_1", "hq_b" };
    int cnt[MAX_WTYPE] = { 0 }, good = 1;
    for (int i = 0; i < t_nmap; i++) {
        char ty[16]; int grp = -1;
        const MsString *pn = pt_name(t_map[i]);
        for (int j = 0; j < cfg_nwm[1]; j++) if (!strcmp(cfg_wm[1][j].pt, ms_cstr(pn))) grp = cfg_wm[1][j].g;
        if (grp < 0 || grp > 6 || !land_of(t_map[i], ty, sizeof ty) || !wt_id(ty)) return 0;
        cnt[wt_id(ty) - 1]++;
        good &= !strcmp(ty, t_land_of(first[grp]));
    }
    for (int k = 0; k < cfg_nwt; k++) good &= cnt[k] <= cfg_wt[k].supply && cnt[k] > 0;
    for (int g = 0; g < 7; g++) sig[g] = t_land_of(first[g])[0];
    sig[7] = 0;
    return good;
}
static char t_pt_got[200];
static void *t_pt_assign(void *path, const char *text, size_t len)
{
    (void)path;
    snprintf(t_pt_got, sizeof t_pt_got, "%.*s", (int)(len < 190 ? len : 190), text);
    return (void *)0x99;
}
static int t_art_has;
static int t_art(const char *path) { (void)path; return t_art_has; }
static const char *t_wn(const char *pt) { const char *w = wn_get(pt, strlen(pt)); return w ? w : ""; }

/* "ini <file>", second line: [Worlds] and [Storms] as the dll reads them */
static int t_ini_worlds(void)
{
    int bad = 0;
    printf("  Worlds: Shuffle=%d Planets=%d Names=%d | types:", cfg_shuffle, cfg_planets, cfg_names);
    for (int i = 0; i < cfg_nwt; i++) {
        int good = cfg_wt[i].supply > 0 && cfg_wt[i].nname >= cfg_wt[i].supply;
        printf(" %s %d maps / %d names%s", cfg_wt[i].type, cfg_wt[i].supply, cfg_wt[i].nname, good ? "" : " FAIL (no maps, or fewer names than maps)");
        bad += !good;
    }
    if (cfg_nwt < 1) { printf(" none FAIL"); bad++; }
    printf(" |");
    for (int d = 0; d < N_DUR; d++) {
        /* the system list names exactly the points of the lane list, and a layout is found for it */
        int good = cfg_nwm[d] > 0, size[MAX_WGRP] = { 0 }, type[MAX_WGRP], fits = 0;
        for (int i = 0; i < cfg_nlane[d] && good; i++)
            for (int e = 0; e < 2 && good; e++) {
                const char *nm = e ? cfg_lane[d][i].b : cfg_lane[d][i].a;
                int k = 0;
                while (k < cfg_nwm[d] && strcmp(cfg_wm[d][k].pt, nm)) k++;
                good = k < cfg_nwm[d];
            }
        for (int k = 0; k < cfg_nwm[d] && good; k++) {
            int in = 0;
            for (int i = 0; i < cfg_nlane[d] && !in; i++) in = !strcmp(cfg_lane[d][i].a, cfg_wm[d][k].pt) || !strcmp(cfg_lane[d][i].b, cfg_wm[d][k].pt);
            good = in; size[cfg_wm[d][k].g]++;
        }
        for (uint64_t sd = 1; sd <= 20 && good; sd++) fits += wg_roll(size, cfg_ngrp[d], sd * 104729, type) > 0;
        good = good && fits == 20;
        printf(" %s %d points in %d systems%s", DUR_NAME[d], cfg_nwm[d], cfg_ngrp[d], good ? "" : " FAIL");
        bad += !good;
    }
    int sgood = cfg_st_min >= 1 && cfg_st_max >= cfg_st_min && cfg_st_chance >= 0 && cfg_st_chance <= 100
             && cfg_cd_chance >= 0 && cfg_cd_chance <= 100 && cfg_cdw[0] + cfg_cdw[1] > 0 && cfg_cachemp >= 0;
    printf(" | Storms=%d Chance=%d %d-%d battles FirstBattle=%d Gap=%d | Conditions=%d Chance=%d Fortified=%d SupplyCache=%d CacheMP=%d CacheMPLate=%d CacheLateGame=%d AmmoChance=%d AmmoAP=%d AmmoAPMid=%d AmmoAPLate=%d%s%s\n",
           cfg_storm, cfg_st_chance, cfg_st_min, cfg_st_max, cfg_st_first, cfg_st_gap, cfg_cond, cfg_cd_chance, cfg_cdw[0], cfg_cdw[1], cfg_cachemp, cfg_cachelate, cfg_cachegame, cfg_ammoch, cfg_ammoap, cfg_ammomid, cfg_ammolate,
           sgood ? "" : " FAIL", bad || !sgood ? "" : "  OK");
    return bad + !sgood;
}

/* "ini <file>": the shipped ini's lane lists as the dll reads them (five lists, each one piece, both headquarters in it) */
static int t_ini(const char *file)
{
    static char full[MAX_PATH], names[MAX_PTS][28];
    if (!GetFullPathNameA(file, sizeof full, full, NULL) || GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES) { printf("%s: not found: FAIL\n", file); return 1; }
    load_ini(full);
    int bad = 0;
    printf("%s: Lanes=%d |", file, cfg_lanes);
    for (int d = 0; d < N_DUR; d++) {
        int nn = 0, hq = 0, grew = 1, reached = 1;
        uint8_t seen[MAX_PTS] = { 0 };
        int ia[MAX_LANES], ib[MAX_LANES];
        for (int i = 0; i < cfg_nlane[d]; i++)
            for (int e = 0; e < 2; e++) {
                const char *nm = e ? cfg_lane[d][i].b : cfg_lane[d][i].a;
                int k = 0;
                while (k < nn && strcmp(names[k], nm)) k++;
                if (k == nn && nn < MAX_PTS) { strncpy(names[nn], nm, 27); names[nn++][27] = 0; }
                if (e) ib[i] = k; else ia[i] = k;
            }
        for (int k = 0; k < nn; k++) hq += !strcmp(names[k], "hq_a") || !strcmp(names[k], "hq_b");
        seen[0] = 1;
        while (grew) {
            grew = 0;
            for (int i = 0; i < cfg_nlane[d]; i++)
                if (ia[i] < MAX_PTS && ib[i] < MAX_PTS && seen[ia[i]] != seen[ib[i]]) { seen[ia[i]] = seen[ib[i]] = 1; grew = 1; reached++; }
        }
        int good = cfg_nlane[d] > 0 && cfg_nlane[d] < MAX_LANES && nn < MAX_PTS && hq == 2 && reached == nn;
        printf(" %s %d lanes / %d points%s", DUR_NAME[d], cfg_nlane[d], nn, good ? "" : " FAIL");
        bad += !good;
    }
    printf("%s\n", bad ? "" : "  OK");
    bad += t_ini_worlds();
    {   /* 0.41-g1: the STC pools as the dll reads them (ini lines, then the mod files found from this exe's folder) */
        printf("  Relics: Relics=%d Chance=%d Unlock=%d Grant=%d ModPools=%d | pools:", cfg_relic, cfg_rl_chance, cfg_rl_unlock, cfg_rl_grant, cfg_rl_modpools);
        for (int i = 0; i < cfg_nrpool; i++) printf(" %s %d%s", cfg_rpool[i].army, cfg_rpool[i].n, cfg_rpool[i].mod ? " (mod)" : "");
        printf(" | mod pool files: %d%s%s\n", g_mp_files, g_mp_files ? ": " : "", g_mp_log);
        char ft[300]; mf_table(ft, sizeof ft);                  /* 0.42 */
        printf("  Map forces from played games: %s | map_forces.set: %d%s%s\n", ft, g_mf_files, g_mf_files ? ": " : "", g_mf_log);
    }
    return bad != 0;
}

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "ini")) return t_ini(argv[2]);
    if (argc > 1) {
        HMODULE m = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
        if (!m) { printf("%s: load failed %lu\n", argv[1], GetLastError()); return 1; }
        const char *err = find_all((uint8_t *)m);
        if (argc > 2 && !strcmp(argv[2], "none")) {
            printf("%s: %s\n", argv[1], err ? err : "FOUND, but nothing was expected: FAIL");
            return err ? 0 : 1;
        }
        if (err) { printf("%s: FAIL %s\n", argv[1], err); return 1; }
        printf("%s:\n  battle start call exe+0x%llX -> loader exe+0x%llX | research getter exe+0x%llX\n"
               "  battle end call exe+0x%llX -> session.finish exe+0x%llX | addUnlocked exe+0x%llX\n"
               "  Lua GetVar registration exe+0x%llX | GetVar exe+0x%llX SetVar exe+0x%llX\n",
               argv[1], OFF(g_site_load), OFF(f_load), OFF(f_research), OFF(g_site_finish), OFF(f_finish), OFF(f_add),
               OFF(g_site_lua), OFF(f_getvar), OFF(f_setvar));
        uint8_t b1[5], b2[5], b3[7];
        memcpy(b1, g_site_load, 5); memcpy(b2, g_site_finish, 5); memcpy(b3, g_site_lua, 7);
        err = patch_sites();
        uint8_t *t1 = rel32(g_site_load, 5), *t2 = rel32(g_site_finish, 5), *t3 = rel32(g_site_lua, 7);
        void *to[3] = { 0 };
        int good = !err && memcmp(b1, g_site_load, 5) && memcmp(b2, g_site_finish, 5) && memcmp(b3, g_site_lua, 7)
                   && !memcmp(b1, g_site_load, 1) && !memcmp(b3, g_site_lua, 3) && t2 == t1 + 16 && t3 == t1 + 32;
        if (good) {
            for (int i = 0; i < 3; i++) { good &= t1[16 * i] == 0xFF && t1[16 * i + 1] == 0x25; memcpy(&to[i], t1 + 16 * i + 6, 8); }
            good &= to[0] == (void *)hk_load && to[1] == (void *)hk_finish && to[2] == (void *)hk_getvar;
            good &= orig_load == f_load && orig_finish == f_finish && orig_getvar == f_getvar;
        }
        /* GEM DefDoctrine's finder must still match after the patches: its signatures mask the displacements */
        uint8_t *p = NULL;
        int dd = pat_find(SIG_LOAD, g_text.p, g_text.n, &p) == 1 && pat_find(SIG_GETVAR, g_text.p, g_text.n, NULL) == 1
                 && pat_find(SIG_SETVAR, g_text.p, g_text.n, NULL) == 1 && rel32(p + 11, 5) == (uint8_t *)f_research;
        const char *again = patch_sites();
        printf("  patches: %s | thunks %lld bytes away | DefDoctrine's signatures still match: %s | second patch refused: %s  %s\n",
               err ? err : "written", (long long)(t1 - g_site_load), dd ? "yes" : "NO", again ? again : "NO", good && dd && again ? "OK" : "FAIL");
        /* the free map's patch */
        const char *me = find_map();
        uint8_t m1[5] = { 0 };
        if (!me) memcpy(m1, g_site_avail, 5);
        const char *mp = me ? me : patch_map();
        int mgood = 0;
        if (!mp) {
            uint8_t *t4 = rel32(g_site_avail, 5); void *to4 = NULL;
            memcpy(&to4, t4 + 6, 8);
            mgood = t4 == t1 + 48 && t4[0] == 0xFF && t4[1] == 0x25 && to4 == (void *)hk_avail && orig_avail == f_avail
                    && g_site_avail[0] == 0xE8 && memcmp(m1, g_site_avail, 5) && pat_find(SIG_AVAIL_SITE, g_text.p, g_text.n, NULL) == 1
                    && (uint8_t *)f_relink + 0x162 == g_site_avail && patch_map() != NULL;
            printf("  free map: availability call exe+0x%llX -> exe+0x%llX | link function exe+0x%llX | new exe+0x%llX delete exe+0x%llX\n",
                   OFF(g_site_avail), OFF(f_avail), OFF(f_relink), OFF(f_alloc), OFF(f_free));
        }
        printf("  free map patch: %s | second patch refused  %s\n", mp ? mp : "written", mgood ? "OK" : "FAIL");
        /* the garrisons' patch */
        const char *ge = find_gar();
        uint8_t g1[5] = { 0 };
        if (!ge) memcpy(g1, g_site_risk, 5);
        const char *gp = ge ? ge : patch_gar();
        int ggood = 0;
        if (!gp) {
            uint8_t *t5 = rel32(g_site_risk, 5); void *to5 = NULL;
            memcpy(&to5, t5 + 6, 8);
            ggood = t5 == t1 + 64 && t5[0] == 0xFF && t5[1] == 0x25 && to5 == (void *)hk_risk && orig_risk == f_risk && g_gar_on == 1
                    && g_site_risk[0] == 0xE9 && memcmp(g1, g_site_risk, 5) && g_site_risk == g_site_avail + 18
                    && pat_find(SIG_AVAIL_SITE, g_text.p, g_text.n, NULL) == 1 && patch_gar() != NULL;
            printf("  garrisons: risk / reward jump exe+0x%llX -> exe+0x%llX | session name +0x%X army +0x%X enemy army +0x%X\n",
                   OFF(g_site_risk), OFF(f_risk), S_NAME, S_ARMY, S_ENEMY);
        }
        printf("  garrisons patch: %s | second patch refused  %s\n", gp ? gp : "written", ggood ? "OK" : "FAIL");
        /* 0.24d: the campaign page (free squads there): class, Bind / Update slots in .text, and the buy calls the page's
           vt[20] (FF 90 A0 00 00 00) so the grant's reentry guard is needed */
        if (!(argc > 2 && !strcmp(argv[2], "noui"))) {
            void **vv = find_vtable_rtti(".?AVeGUI_DynamicCampaignView@GUI2@@");
            int vbuy = 0;
            if (f_buy) for (int i = 0; i < 0xC0; i++) if (!memcmp((uint8_t *)f_buy + i, "\xFF\x90\xA0\x00\x00\x00", 6)) vbuy = 1;
            int vg = vv && in_text(vv[SL_VBIND]) && in_text(vv[SL_VUPDATE]) && (vbuy || !f_buy);
            printf("  campaign page: vtable exe+0x%llX Bind exe+0x%llX Update exe+0x%llX | the buy calls the page's vt[20]: %s  %s\n",
                   vv ? OFF(vv) : 0, vv ? OFF(vv[SL_VBIND]) : 0, vv ? OFF(vv[SL_VUPDATE]) : 0, vbuy ? "yes" : f_buy ? "NO" : "(buy not found yet: exe+0x112627 by hand, Dec 15 2026)", vg ? "OK" : "FAIL");
            if (!vg) t_bad = 1;
        }
        /* the map screen */
        const char *ue = find_ui();
        int noui = argc > 2 && !strcmp(argv[2], "noui"), ugood;
        if (noui) { ugood = ue != NULL; printf("  map screen: %s  %s\n", ue ? ue : "FOUND, but none was expected", ugood ? "OK" : "FAIL"); }
        else {
            ugood = !ue && V_INSPECT && O_MAP_OWNER && O_VIEW_SES && O_MAP_WID && O_MAP_SEL && O_W_POINT && O_W_HOVER && O_W_HOVER != O_W_POINT && O_DLG_NOTIFY && O_DLG_TEXT
                    && in_text(V_MAP[SL_SHOW]) && in_text(V_MAP[SL_NOTIFY]) && in_rdata(V_MAP) && V_PT != V_PTL && g_locEntry && g_locText;
            if (!ue)
                printf("  map screen: eCampaignMap vtable exe+0x%llX show exe+0x%llX Notify exe+0x%llX | point widget vtable exe+0x%llX hover panel exe+0x%llX "
                       "text exe+0x%llX menu button exe+0x%llX\n  view: campaign view +0x%X, session in it +0x%X, widgets +0x%X, selected +0x%X | widget: point +0x%X, "
                       "hover +0x%X | dialog: notify list +0x%X, text +0x%X | FindChild exe+0x%llX AddNotifyMapping exe+0x%llX SetText exe+0x%llX | "
                       "localization exe+0x%llX / exe+0x%llX\n",
                       OFF(V_MAP), OFF(V_MAP[SL_SHOW]), OFF(V_MAP[SL_NOTIFY]), OFF(V_PT), OFF(V_PTL), OFF(V_STEXT), OFF(V_MBTN),
                       O_MAP_OWNER, O_VIEW_SES, O_MAP_WID, O_MAP_SEL, O_W_POINT, O_W_HOVER, O_DLG_NOTIFY, O_DLG_TEXT,
                       OFF(g_findChild), OFF(g_notifyMap), OFF(g_setText), OFF(g_locEntry), OFF(g_locText));
            printf("  map screen finder: %s  %s\n", ue ? ue : "everything found", ugood ? "OK" : "FAIL");
        }
        /* 0.5: the map popup's layout load and the pictures */
        const char *le = find_lay(), *pe = le ? "no path functions" : find_pics();
        int lgood;
        if (noui) { lgood = le != NULL; printf("  map layout: %s  %s\n", le ? le : "FOUND, but none was expected", lgood ? "OK" : "FAIL"); }
        else {
            uint8_t l1[5] = { 0 };
            if (!le) memcpy(l1, g_site_lay, 5);
            const char *lp = le ? le : patch_lay();
            lgood = 0;
            if (!lp && !pe) {
                uint8_t *t6 = rel32(g_site_lay, 5), *sg = NULL; void *to6 = NULL;
                memcpy(&to6, t6 + 6, 8);
                lgood = t6 == t1 + 80 && t6[0] == 0xFF && t6[1] == 0x25 && to6 == (void *)hk_lay_assign && o_layAssign == g_pathAssign
                        && g_site_lay[0] == 0xE8 && memcmp(l1, g_site_lay, 5) && pat_find(SIG_LAY_SITE, g_text.p, g_text.n, &sg) == 1 && sg + 31 == g_site_lay
                        && patch_lay() != NULL && in_text(g_setImage) && in_text(g_pathDtor) && in_text(g_texExists) && in_rdata(V_PIC)
                        && O_PIC_IMG >= 0x40 && vt_is_picture(V_PIC) && !vt_is_picture(V_STEXT) && !vt_is_picture(V_MAP) && !vt_is_picture(V_MBTN)
                        && strlen(LAY_DEFAULT) == 0x2E && strlen(SYM_MARK) < 100;
                printf("  map layout: path call exe+0x%llX -> assign exe+0x%llX normalise exe+0x%llX | pictures: class exe+0x%llX image +0x%X SetImage exe+0x%llX "
                       "path destructor exe+0x%llX picture check exe+0x%llX\n",
                       OFF(g_site_lay), OFF(g_pathAssign), OFF(g_pathNorm), OFF(V_PIC), O_PIC_IMG, OFF(g_setImage), OFF(g_pathDtor), OFF(g_texExists));
            }
            printf("  map layout patch: %s | pictures: %s | second patch refused  %s\n", lp ? lp : "written", pe ? pe : "found", lgood ? "OK" : "FAIL");
        }
        /* 0.7: the world shuffle's patch (the server may or may not have a campaign generator) */
        const char *we = find_worlds();
        uint8_t w1[5] = { 0 };
        if (!we) memcpy(w1, g_site_deal, 5);
        const char *wp = we ? we : patch_worlds();
        int wgood = wp && noui;
        if (!wp) {
            uint8_t *t7 = rel32(g_site_deal, 5); void *to7 = NULL;
            memcpy(&to7, t7 + 6, 8);
            wgood = t7 == t1 + 96 && t7[0] == 0xFF && t7[1] == 0x25 && to7 == (void *)hk_deal && orig_deal == f_deal && g_site_deal[0] == 0xE8
                    && memcmp(w1, g_site_deal, 5) && in_text(f_nameCtor) && in_text(f_nameAssign) && in_text(f_nameDtor)
                    && f_nameCtor != (NameCtorFn)f_nameAssign && pat_find(SIG_GEN_LAND, g_text.p, g_text.n, NULL) == 1 && patch_worlds() != NULL;
            printf("  world shuffle: map deal call exe+0x%llX -> dealer exe+0x%llX | name object: ctor exe+0x%llX assign exe+0x%llX dtor exe+0x%llX\n",
                   OFF(g_site_deal), OFF(f_deal), OFF(f_nameCtor), OFF(f_nameAssign), OFF(f_nameDtor));
        }
        printf("  world shuffle patch: %s | second patch refused  %s\n", wp ? wp : "written", wgood ? "OK" : "FAIL");
        /* 0.7: the planet pictures' patch */
        const char *qe = find_ptpic();
        int pgood;
        if (noui) { pgood = qe != NULL; printf("  planet pictures: %s  %s\n", qe ? qe : "FOUND, but none was expected", pgood ? "OK" : "FAIL"); }
        else {
            uint8_t q1[5] = { 0 };
            if (!qe) memcpy(q1, g_site_pt, 5);
            const char *qp = qe ? qe : patch_ptpic();
            pgood = 0;
            if (!qp) {
                uint8_t *t8 = rel32(g_site_pt, 5); void *to8 = NULL;
                memcpy(&to8, t8 + 9, 8);
                pgood = t8 == t1 + 112 && t8[0] == 0x4C && t8[1] == 0x8B && t8[2] == 0xCF && t8[3] == 0xFF && t8[4] == 0x25 && rd32(t8 + 5) == 0
                        && to8 == (void *)hk_pt_assign && o_ptAssign == g_pathAssign && g_site_pt[0] == 0xE8 && memcmp(q1, g_site_pt, 5)
                        && g_site_pt > g_w_setup && g_site_pt < g_w_setup + 0x400 && g_site_pt != g_site_lay && patch_ptpic() != NULL
                        && strlen(PT_DIR "forge/map_point_ammodepot_csm_00") < 150;
                printf("  planet pictures: picture path call exe+0x%llX (widget set-up exe+0x%llX) -> assign exe+0x%llX, stub mov r9,rdi ; jmp\n",
                       OFF(g_site_pt), OFF(g_w_setup), OFF(g_pathAssign));
            }
            printf("  planet pictures patch: %s | second patch refused  %s\n", qp ? qp : "written", pgood ? "OK" : "FAIL");
        }
        /* 0.8: a dialog's location, parent and hint */
        const char *oe = find_loc(), *he = oe ? "no location" : find_hint();
        int hgood = noui ? 1 : !oe && !he && O_DLG_LOC > O_DLG_FLAGS && O_DLG_HINT == O_DLG_LOC + 0x10 && O_DLG_PARENT > O_DLG_HINT && O_DLG_LOC + 0x10 < O_PIC_IMG
                                && SL_MOVED > SL_VISCHANGED && SL_MOVED < SL_SHOW && SL_HINTED > SL_MOVED && SL_HINTED < SL_SETTEXT && sizeof(MsString) == 0x20;
        printf("  popup and hints: location %s, hint %s | location +0x%X size +0x%X parent +0x%X moved slot %d | hint +0x%X slot %d  %s\n",
               oe ? oe : "found", he ? he : "found", O_DLG_LOC, O_DLG_LOC ? O_DLG_LOC + 8 : 0, O_DLG_PARENT, SL_MOVED, O_DLG_HINT, SL_HINTED, hgood ? "OK" : "FAIL");
        /* 0.21: the interface sound */
        const char *se = find_snd();
        int sgood = noui ? 1 : !se && g_snd_sites >= 2 && (uint8_t *)g_sndPlay > g_text.p && (uint8_t *)g_sndDtor != (uint8_t *)g_sndCtor
                    && (uint8_t *)g_sndAssign != (uint8_t *)g_sndFin;
        printf("  map sounds: %s | play exe+0x%llX ctor exe+0x%llX assign exe+0x%llX finish exe+0x%llX dtor exe+0x%llX, %d sites  %s\n", se ? se : "found",
               OFF(g_sndPlay), OFF(g_sndCtor), OFF(g_sndAssign), OFF(g_sndFin), OFF(g_sndDtor), g_snd_sites, sgood ? "OK" : "FAIL");
        /* 0.24: the army page's buy */
        const char *rle = find_relic();
        int rgood = noui ? rle != NULL : !rle && g_buy_ses == O_VIEW_SES && g_buy_res == O_VIEW_SES + S_RES && in_text((void *)f_cost) && in_text((void *)f_squads)
                                       && in_text((void *)f_lookup) && (uint8_t *)f_cost != (uint8_t *)f_buy;
        printf("  relics: %s | buy exe+0x%llX resources +0x%X session +0x%X | cost exe+0x%llX squads exe+0x%llX lookup exe+0x%llX  %s\n", rle ? rle : "found",
               OFF(f_buy), g_buy_res, g_buy_ses, OFF(f_cost), OFF(f_squads), OFF(f_lookup), rgood ? "OK" : "FAIL");
        return good && dd && again && mgood && ggood && ugood && lgood && wgood && pgood && hgood && sgood && rgood ? 0 : 1;
    }

    load_ini(NULL);
    cfg_log = 0;
    cfg_storm = 0; cfg_names = 0;                               /* 0.7: their own tests switch them on */
    cfg_fixrw = 0; cfg_fixdef = 0;                              /* 0.12: the same */
    orig_load = t_load; orig_finish = t_finish; orig_getvar = t_getvar;
    f_getvar = t_getvar; f_setvar = t_setvar; f_add = t_add; f_research = t_research;

    /* research: three unlocked, three locked */
    t_res_reset();
    t_res_add("prog_hq_dk_doctrine", 1);
    t_res_add("squad_pdf_officer(ig)", 1);
    t_res_add("prog_hotshot", 1);
    t_res_add("prog_stc_cache", 0);
    t_res_add("defense_level_1", 0);
    t_res_add("a_very_long_research_entry_name_for_the_heap", 0);
    const char *l0[] = { "prog_hq_dk_doctrine", "squad_pdf_officer(ig)", "prog_hotshot" };
    memset(t_ses, 0, sizeof t_ses);
    t_list_set(l0, 3);
    float *res = (float *)(t_ses + S_RES);
    res[0] = 426; res[1] = 4; res[2] = 3000; res[3] = 119.4f;
    *(int32_t *)(t_ses + S_GAMES) = 7; *(int32_t *)(t_ses + S_WON) = 5; t_ses[S_ATTACK] = 1;
    ms_set((MsString *)(t_ses + S_DIFFN + NAME_STR), "hard"); *(int32_t *)(t_ses + S_DUR) = 3;
    static char selst[64]; t_ms((MsString *)(t_ses + S_POINT), selst, "point_3_2");
    t_point(0, "hq_a", "a", 7, 5); t_point(1, "point_3_2", "b", 1, 3); t_point(2, "a_long_map_point_name_1_1", "a", 0, 0);
    *(uint8_t **)(t_ses + S_POINTS) = t_pts[0]; *(uint8_t **)(t_ses + S_POINTS + 8) = (uint8_t *)(t_pts + 3);

    printf("campaign -> battle\n");
    /* a stale var from an earlier battle, and a locked entry that never had one */
    t_nvar = 0; var_set("cl_has_prog_stc_cache", 1);
    void *r = hk_load(t_robj, t_ses + S_ARMY, t_ses + S_UNLOCK);
    ok(r == (void *)0x1234 && t_loads == 1 && g_ses == t_ses && g_pending == 1, "battle start: loader called, its result returned, session taken");
    ok(!t_has_var("cl_ready"), "EarlySync=0: nothing written at battle start");
    ok(gv("enemyid") == 0 && var_get("cl_ready") == 1 && g_pending == 0, "first Lua GetVar writes the vars, cl_ready = 1");
    ok(var_get("cl_has_prog_hq_dk_doctrine") == 1 && var_get("cl_has_squad_pdf_officer(ig)") == 1 && var_get("cl_has_prog_hotshot") == 1,
       "unlocked entries read 1 (short, long and bracketed names)");
    ok(var_get("cl_has_prog_stc_cache") == 0, "a stale 1 of a locked entry is set back to 0");
    ok(!t_has_var("cl_has_defense_level_1"), "a locked entry gets no var");
    ok(var_get("cl_mp") == 426 && var_get("cl_sp") == 4 && var_get("cl_ap") == 3000 && var_get("cl_rp") == 119, "resources");
    ok(var_get("cl_games") == 7 && var_get("cl_wins") == 5 && var_get("cl_user_attacks") == 1 && var_get("cl_difficulty") == 2 && var_get("cl_research") == 3,
       "games, wins, user attacks, difficulty (from its name), research count");
    ok(var_get("cl_duration") == 3, "cl_duration = the session's duration number (+0x218)");
    {
        ms_set((MsString *)(t_ses + S_DIFFN + NAME_STR), "normal"); int a = ses_difficulty(t_ses);
        ms_set((MsString *)(t_ses + S_DIFFN + NAME_STR), "nightmare"); int b = ses_difficulty(t_ses);
        ok(a == 1 && b == -1, "difficulty: normal = 1, a name the dll does not know = -1");
    }
    ok(var_get("cl_point_col") == 3 && var_get("cl_point_row") == 2 && var_get("cl_risk") == 2 && var_get("cl_reward") == 4,
       "map point: column 3 row 2, risk standard (2), reward factory (4)");
    ok(var_get("cl_points_user") == 2 && var_get("cl_points_total") == 3, "points owned by the user 2 of 3");
    int nv = t_nvar; gv("enemyid");
    ok(t_nvar == nv, "a second GetVar writes nothing more");
    ok(gv("cl_mp") == 426 && gv("no_such_var") == 0, "ordinary names pass through to the engine");
    ok(gv("@cl:ver") == CL_VERNUM && gv("@cl:has:prog_hotshot") == 1 && gv("@cl:has:prog_stc_cache") == 0 && gv("@cl:has:nothing") == 0 && gv("@cl:what") == 0,
       "Lua names @cl:ver, @cl:has:<entry>");
    t_rnode[3][RN_UNLOCK] = 1;
    ok(gv("@cl:sync") == 4 && var_get("cl_has_prog_stc_cache") == 1, "@cl:sync writes again and returns the unlocked count");
    t_rnode[3][RN_UNLOCK] = 0;
    /* headquarters, a point without risk, an export list */
    t_ms((MsString *)(t_ses + S_POINT), selst, "hq_a"); gv("@cl:sync");
    ok(var_get("cl_point_col") == 0 && var_get("cl_point_row") == 0 && var_get("cl_risk") == 0 && var_get("cl_reward") == 0, "hq_a: column 0, no risk, no reward");
    t_ms((MsString *)(t_ses + S_POINT), selst, "hq_b"); gv("@cl:sync");
    ok(var_get("cl_point_col") == 99, "hq_b: column 99");
    t_ms((MsString *)(t_ses + S_POINT), selst, "point_3_2");
    t_nvar = 0; parse_export("prog_*_doctrine, defense_level_*"); gv("@cl:sync");
    ok(var_get("cl_has_prog_hq_dk_doctrine") == 1 && !t_has_var("cl_has_prog_hotshot") && !t_has_var("cl_has_squad_pdf_officer(ig)") && var_get("cl_research") == 3,
       "Export=prog_*_doctrine,defense_level_*: only matching entries get a var");
    parse_export("*");
    /* EarlySync=1 writes at battle start; no session = research vars only */
    t_nvar = 0; cfg_early = 1; hk_load(t_robj, t_ses + S_ARMY, t_ses + S_UNLOCK); cfg_early = 0;
    ok(var_get("cl_ready") == 1 && var_get("cl_mp") == 426 && g_pending == 1, "EarlySync=1: written at battle start, and again at the first GetVar");
    uint8_t *keep = g_ses; g_ses = NULL; t_nvar = 0; gv("@cl:sync");
    ok(var_get("cl_ready") == 1 && var_get("cl_has_prog_hotshot") == 1 && !t_has_var("cl_mp"), "no session yet: research vars only, no crash");
    t_take(keep);
    t_loads = 0; r = hk_load(t_robj, t_ses + S_ARMY, t_ses + 0x10);
    ok(r == (void *)0x1234 && t_loads == 1, "unexpected loader arguments: loader still called");
    cfg_enabled = 0; t_nvar = 0; g_pending = 1;
    ok(gv("@cl:ver") == 0 && !t_has_var("cl_ready") , "Enabled=0: GetVar untouched");
    cfg_enabled = 1; g_pending = 0;

    printf("battle -> campaign\n");
    /* lost battle: plain and lose_ requests apply, win_ ones do not; every request var goes back to 0 */
    t_nvar = 0; t_adds = 0; res[0] = 426; res[1] = 4; res[2] = 3000; res[3] = 119.4f;
    var_set("cl_unlock_prog_stc_cache", 1); var_set("cl_win_unlock_defense_level_1", 1);
    var_set("cl_lose_lock_prog_hotshot", 1); var_set("cl_unlock_no_such_entry", 1);
    var_set("cl_add_rp", 5); var_set("cl_win_add_mp", 300); var_set("cl_lose_add_sp", -10); var_set("cl_add_ap", -500);
    r = hk_finish(t_ses, 0);
    ok(r == (void *)0x5678 && t_finishes == 1, "battle end: the engine's function called first, its result returned");
    ok(t_listed("prog_stc_cache") && t_rnode[3][RN_UNLOCK] == 1 && t_adds == 1, "lost: cl_unlock_ applied (list + research map)");
    ok(!t_listed("defense_level_1") && t_rnode[4][RN_UNLOCK] == 0, "lost: cl_win_unlock_ not applied");
    ok(!t_listed("prog_hotshot") && t_rnode[2][RN_UNLOCK] == 0, "lost: cl_lose_lock_ applied (entry taken out of the list)");
    ok(t_listed("prog_hq_dk_doctrine") && t_listed("squad_pdf_officer(ig)") && (*(MsString **)(t_ses + S_UNLOCK + 8) - t_list) == 3, "the other entries are still listed, 3 in all");
    ok(f2i(res[0]) == 526 && f2i(res[1]) == 0 && f2i(res[2]) == 2500 && f2i(res[3]) == 124, "resources: engine +100 mp, rp +5, sp -10 stops at 0, ap -500, win mp not added");
    ok(!var_get("cl_unlock_prog_stc_cache") && !var_get("cl_win_unlock_defense_level_1") && !var_get("cl_lose_lock_prog_hotshot") && !var_get("cl_add_rp")
       && !var_get("cl_win_add_mp") && !var_get("cl_lose_add_sp") && !var_get("cl_add_ap"), "every request var is back to 0");
    ok(var_get("cl_unlock_no_such_entry") == 1, "a request for an unknown entry is left alone");
    /* won battle */
    t_nvar = 0; t_adds = 0; res[0] = 0;
    var_set("cl_win_unlock_defense_level_1", 1); var_set("cl_win_unlock_a_very_long_research_entry_name_for_the_heap", 1);
    var_set("cl_lose_unlock_prog_hotshot", 1); var_set("cl_unlock_prog_stc_cache", 1);
    var_set("cl_unlock_prog_hq_dk_doctrine", 1); var_set("cl_lock_prog_hq_dk_doctrine", 1);
    var_set("cl_win_add_mp", 300); var_set("cl_lose_add_mp", 999);
    hk_finish(t_ses, 1);
    ok(t_listed("defense_level_1") && t_listed("a_very_long_research_entry_name_for_the_heap") && t_adds == 2, "won: cl_win_unlock_ applied, long name too");
    ok(!t_listed("prog_hotshot"), "won: cl_lose_unlock_ not applied");
    ok(t_listed("prog_stc_cache") && t_adds == 2, "unlocking an entry that is unlocked adds nothing");
    ok(!t_listed("prog_hq_dk_doctrine") && t_rnode[0][RN_UNLOCK] == 0, "lock and unlock asked together: locked");
    ok(f2i(res[0]) == 400, "won: engine +100 mp, cl_win_add_mp +300, cl_lose_add_mp ignored");
    cfg_apply = 0; t_nvar = 0; var_set("cl_unlock_prog_hotshot", 1); hk_finish(t_ses, 1);
    ok(!t_listed("prog_hotshot") && var_get("cl_unlock_prog_hotshot") == 1, "Apply=0: nothing applied");
    cfg_apply = 1;
    /* a broken list is never written to */
    *(MsString **)(t_ses + S_UNLOCK + 8) = (MsString *)((uint8_t *)t_list + 7); t_adds = 0;
    hk_finish(t_ses, 1);
    ok(t_adds == 0 && t_rnode[2][RN_UNLOCK] == 0, "a research list that looks wrong is not changed");
    {
        MsString a, b; ms_set(&a, "cl_ready"); ms_set(&b, "cl_has_prog_hq_dk_doctrine");
        ok(a.cap == 15 && a.size == 8 && !strcmp(a.u.buf, "cl_ready") && b.cap > 15 && b.size == 26 && !strcmp(b.u.ptr, "cl_has_prog_hq_dk_doctrine"), "std::string layouts");
        ok(glob("*", "abc", 3) && glob("prog_*_doctrine", "prog_hq_dk_doctrine", 19) && !glob("prog_*_doctrine", "prog_hotshot", 12)
           && glob("PROG_*", "prog_x", 6) && !glob("a", "ab", 2) && glob("*b", "ab", 2), "export patterns");
    }
    printf("free map\n");
    f_alloc = t_alloc; f_free = t_freefn; f_relink = t_relink; orig_avail = t_engine_avail; orig_risk = t_engine_risk;
    cfg_enabled = 1; cfg_links = 1;
    for (int d = 0; d < N_DUR; d++) cfg_nlink[d] = 0;
    *(int32_t *)(t_ses + S_DUR) = 1; *(uint32_t *)(t_ses + S_RNG) = 12345; *(int32_t *)(t_ses + S_RNG + 4) = 0;
    /* the user attacks */
    t_normal_map(); t_ses[S_ATTACK] = 1; t_cfg_map(1, 0, 1, 0, 0);
    t_relink(t_ses);
    ok(t_av_is("point_2_1 point_2_2"), "attack, an ordinary front: the engine's two points, nothing added");
    t_own("point_2_1 point_3_1", 'a');
    cfg_free = 0; t_relink(t_ses);
    ok(t_av_is("point_2_2"), "FreeMap=0: the engine's rule alone (column 4 is out of reach)");
    cfg_free = 1; t_relink(t_ses);
    ok(t_av_is("point_2_2 point_4_1 point_4_2"), "free map: every enemy point next to a user point, column 4 too");
    t_cfg_map(1, 1, 1, 0, 0); t_relink(t_ses);
    ok(t_av_is("point_2_2"), "AttackDepth=1: the engine's own limit");
    t_cfg_map(1, 2, 1, 0, 0); t_relink(t_ses);
    ok(t_av_is("point_2_2 point_4_1 point_4_2"), "AttackDepth=2: two columns past the lowest enemy column");
    t_cfg_map(1, 0, 1, 0, 0); t_own("point_4_1 point_5_1 point_6_1 point_7_1", 'a'); t_relink(t_ses);
    ok(t_av_is("point_2_2 point_4_2 point_5_2 point_6_2"), "a lane up to the enemy headquarters: its flanks open, the headquarters stays shut");
    t_cfg_map(1, 0, 1, 0, 1); t_relink(t_ses);
    ok(t_av_is("point_2_2 point_4_2 point_5_2 point_6_2 hq_b"), "FreeHQ=1: the headquarters too");
    cfg_enabled = 0; t_relink(t_ses);
    ok(t_av_is("point_2_2"), "Enabled=0: the engine's rule alone");
    cfg_enabled = 1;
    t_map_reset(); t_mp("hq_a", 'a', 0); t_mp("point_1_1", 'a', 1); t_mp("point_1_2", 'b', 1); t_mp("hq_b", 'b', 2);
    t_link("hq_a", "point_1_1"); t_link("point_1_1", "hq_b"); t_link("point_1_2", "hq_b");
    t_cfg_map(1, 0, 1, 0, 0); t_relink(t_ses);
    ok(t_av_is("hq_b"), "an enemy point out of reach and nothing else to attack: the headquarters is opened");
    /* the user defends */
    {
        int seen[TM] = { 0 }, one = 1, draws = 1, kinds = 0;
        t_normal_map(); t_own("point_2_1 point_3_1 point_4_1", 'a'); t_ses[S_ATTACK] = 0; t_cfg_map(1, 0, 1, 0, 0);
        for (int s = 0; s < 300; s++) {
            *(uint32_t *)(t_ses + S_RNG) = (uint32_t)s * 7919u + 1; *(int32_t *)(t_ses + S_RNG + 4) = 0;
            t_relink(t_ses);
            one &= t_av_count() == 1; draws &= *(int32_t *)(t_ses + S_RNG + 4) == 2;
            for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) seen[i]++;
        }
        for (int i = 0; i < t_nmap; i++) kinds += seen[i] != 0;
        ok(one && draws && kinds == 3 && seen[1] && seen[4] && seen[9],
           "defence, a lane: one point, drawn from point_1_1 / point_3_1 / point_4_1 (the engine: not point_1_1)");
        memset(seen, 0, sizeof seen); one = 1; draws = 1; kinds = 0;
        t_cfg_map(1, 0, 1, 1, 0);
        for (int s = 0; s < 300; s++) {
            *(uint32_t *)(t_ses + S_RNG) = (uint32_t)s * 7919u + 1; *(int32_t *)(t_ses + S_RNG + 4) = 0;
            t_relink(t_ses);
            one &= t_av_count() == 1; draws &= *(int32_t *)(t_ses + S_RNG + 4) == 1;
            for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) seen[i]++;
        }
        for (int i = 0; i < t_nmap; i++) kinds += seen[i] != 0;
        ok(one && draws && kinds == 2 && seen[4] && seen[9], "DefendDepth=1: the engine's own pick, no second draw");
        t_cfg_map(1, 0, 0, 0, 0); *(int32_t *)(t_ses + S_RNG + 4) = 0; t_relink(t_ses);
        ok(t_av_count() == 1 && !t_av("point_1_1") && *(int32_t *)(t_ses + S_RNG + 4) == 1, "AIFree=0: the engine's own pick");
        t_normal_map(); t_own("point_2_1 point_2_2", 'a'); t_cfg_map(1, 0, 1, 0, 0); *(int32_t *)(t_ses + S_RNG + 4) = 0; t_relink(t_ses);
        ok(t_av_count() == 1 && (t_av("point_2_1") || t_av("point_2_2")) && *(int32_t *)(t_ses + S_RNG + 4) == 1,
           "defence, an ordinary front: the engine's own pick, no second draw");
        /* the user's headquarters next to an enemy point */
        memset(seen, 0, sizeof seen); kinds = 0;
        t_normal_map(); t_own("point_1_1", 'b'); t_own("point_2_1", 'a'); *(int32_t *)(t_ses + S_RNG + 4) = 0; t_relink(t_ses);
        ok(t_av_is("point_2_1") && *(int32_t *)(t_ses + S_RNG + 4) == 1, "FreeHQ=0: the user's headquarters keeps the engine's rule");
        t_cfg_map(1, 0, 1, 0, 1);
        for (int s = 0; s < 100; s++) {
            *(uint32_t *)(t_ses + S_RNG) = (uint32_t)s * 7919u + 1;
            t_relink(t_ses);
            for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) seen[i]++;
        }
        ok(seen[0] && seen[2] && seen[0] + seen[2] == 100, "FreeHQ=1: the user's headquarters can be the attacked point");
    }
    /* links from the ini */
    t_cfg_map(1, 0, 1, 0, 0); t_ses[S_ATTACK] = 1;
    t_normal_map(); t_mp("a_long_map_point_name_9_1", 'b', 3);
    parse_links(1, "point_1_1-point_3_1, point_1_1-point_4_1,point_2_1-point_2_2 point_9_9-point_1_1, a_long_map_point_name_9_1-point_1_1, "
                   "bad, x-, point_1_1-point_1_1, a-b-c, hq_a-point_1_1");
    ok(cfg_nlink[1] == 6 && !strcmp(cfg_link[1][2].a, "point_2_1") && !strcmp(cfg_link[1][2].b, "point_2_2"), "link list: six pairs read, four bad words dropped");
    t_relinks = t_avails = t_rolls = 0;
    t_relink(t_ses);
    ok(t_relinks == 2 && t_avails == 1 && t_rolls == 2, "new links: the link function runs once more, the engine's rule once");
    ok(t_adj_count("point_1_1") == 6 && t_adj_count("point_4_1") == 3 && t_adj_count("point_2_1") == 3 && t_adj_count("point_2_2") == 5
       && t_adj_count("a_long_map_point_name_9_1") == 1 && t_adj_count("point_3_1") == 5, "names added on both points, a link that exists and a missing point left out");
    {
        uint8_t *p = t_find("point_1_1");
        const MsString *last = *(MsString **)(p + P_ADJN + 8) - 1;
        int np = (int)(*(uint8_t ***)(p + P_ADJ + 8) - *(uint8_t ***)(p + P_ADJ)), has = 0;
        for (int i = 0; i < np; i++) has |= (*(uint8_t ***)(p + P_ADJ))[i] == t_find("point_4_1");
        ok(np == 6 && has && last->cap > 15 && last->size == 25 && !strcmp(last->u.ptr, "a_long_map_point_name_9_1"), "neighbour pointers rebuilt; a long name is a heap string");
    }
    ok(t_av_is("point_2_1 point_2_2 point_3_1 point_4_1 a_long_map_point_name_9_1"), "linked points can be attacked (column 4 through the free map)");
    t_relinks = t_avails = t_rolls = 0; t_relink(t_ses);
    ok(t_relinks == 1 && t_avails == 1 && t_rolls == 1 && t_adj_count("point_1_1") == 6, "a second load adds nothing");
    t_normal_map(); *(int32_t *)(t_ses + S_DUR) = 2; t_relink(t_ses);
    ok(t_adj_count("point_1_1") == 3, "another duration: its own list (empty), nothing added");
    *(int32_t *)(t_ses + S_DUR) = 1; cfg_links = 0; t_relink(t_ses);
    ok(t_adj_count("point_1_1") == 3, "Links=0: nothing added");
    cfg_links = 1; cfg_free = 0; t_relinks = 0; t_relink(t_ses);
    ok(t_adj_count("point_1_1") == 5 && t_relinks == 2 && t_av_is("point_2_1 point_2_2 point_3_1"), "FreeMap=0 with links: links added, the engine's rule decides");
    /* damaged data is never written to */
    cfg_free = 1; parse_links(1, "point_6_1-point_6_2");
    t_normal_map(); t_own("point_2_1 point_3_1", 'a'); t_relink(t_ses);
    ok(t_adj_count("point_6_2") == 4, "(a link between two points of one column is added like any other)");
    t_normal_map(); t_own("point_2_1 point_3_1", 'a');
    cfg_links = 0; t_relink(t_ses); cfg_links = 1;
    *(uint8_t **)(t_find("point_6_1") + P_ADJN + 8) += 7;
    t_relinks = 0; hk_avail(t_ses);
    ok(t_relinks == 0 && t_adj_count("point_6_2") == 3, "neighbour names that look wrong: no link added");
    *(uint8_t **)(t_find("point_6_1") + P_ADJN + 8) -= 7;
    cfg_nlink[1] = 0; t_relink(t_ses);
    t_pv[9][0] = t_ses;                                         /* point_4_1's first neighbour pointer leaves the points */
    hk_avail(t_ses);
    ok(t_av_is("point_2_2") && g_map_bad == 1, "a neighbour pointer outside the points: the engine's result is left alone");
    ok(t_nalloc > 0 && t_nfree > 0, "the engine's allocator was used for every vector that grew");

    printf("lanes (the star cluster)\n");
    {
        static const char NORMAL[] = "hq_a-point_1_1,hq_a-point_2_2,point_1_1-point_2_2,hq_a-point_2_1,point_1_1-point_2_1,point_2_1-point_3_1,"
            "point_3_1-point_5_1,point_5_1-point_4_1,point_1_1-point_3_2,point_2_2-point_3_2,point_3_2-point_5_2,point_3_2-point_4_2,"
            "point_5_2-point_4_2,point_2_2-point_3_3,point_3_3-point_4_3,point_3_3-point_4_2,point_4_1-point_5_2,point_4_1-point_6_1,"
            "point_5_2-point_6_1,point_4_2-point_5_3,point_4_3-point_5_3,point_5_3-point_6_2,point_6_2-point_7_1,point_5_2-point_7_1,"
            "point_6_1-point_7_1,hq_b-point_6_1,hq_b-point_7_1";
        for (int d = 0; d < N_DUR; d++) cfg_nlink[d] = cfg_nlane[d] = 0;
        g_lane_said = -2; g_lane_bad = 0; g_map_bad = 0; cfg_lanes = 1; cfg_links = 1; t_cfg_map(1, 0, 1, 0, 0); t_ses[S_ATTACK] = 1;
        parse_lanes(2, "hq_a-point_1_1, point_1_1-hq_a, hq_a-point_1_1 point_1_1-hq_b");
        ok(cfg_nlane[2] == 2, "lane list: the same lane twice (either way round) is kept once");
        parse_lanes(2, "hq_a-point_1_1,point_1_1-point_9_9,point_9_9-hq_b");          /* another map's list */
        parse_lanes(3, NORMAL);                                                       /* under another length's key on purpose */
        ok(cfg_nlane[3] == 27, "the Normal star cluster: 27 lanes read");
        t_normal_map(); *(int32_t *)(t_ses + S_DUR) = 1;
        t_relinks = t_avails = t_rolls = 0; t_relink(t_ses);
        ok(pts_collect(t_ses) && lanes_pick() == 3, "the list is found by the campaign's points, not by its duration number");
        ok(t_relinks == 2 && t_avails == 1, "links changed: the link function runs once more, the engine's rule once");
        {
            int total = 0, sym = 1, exact = 1;
            for (int i = 0; i < t_nmap; i++) {
                uint8_t *p = t_map[i];
                const MsString *nm = pt_name(p);
                total += t_adj_count(ms_cstr(nm));
                for (MsString *b = *(MsString **)(p + P_ADJN), *e = *(MsString **)(p + P_ADJN + 8); b < e; b++) {
                    int in = 0;
                    for (int k = 0; k < cfg_nlane[3]; k++) in |= lane_is(&cfg_lane[3][k], ms_cstr(nm), nm->size, ms_cstr(b), b->size);
                    exact &= in;
                    sym &= adj_has(t_find(ms_cstr(b)), ms_cstr(nm), nm->size) == 1;
                }
                exact &= (int)(*(uint8_t ***)(p + P_ADJ + 8) - *(uint8_t ***)(p + P_ADJ)) == t_adj_count(ms_cstr(nm));
            }
            ok(total == 54 && sym && exact, "the campaign's links are exactly the 27 lanes, on both points, pointers rebuilt");
        }
        ok(adj_has(t_find("point_1_1"), "point_3_2", 9) == 1 && adj_has(t_find("hq_a"), "point_2_1", 9) == 1
           && adj_has(t_find("point_2_1"), "point_3_1", 9) == 1 && adj_has(t_find("point_2_2"), "point_3_1", 9) == 0
           && adj_has(t_find("point_7_1"), "point_6_2", 9) == 1 && t_adj_count("hq_b") == 2,
           "lanes across columns are there, the generator's links that are no lane are gone");
        ok(t_av_is("point_2_1 point_2_2 point_3_2"), "attack: the three enemy worlds next to the user's two");
        t_relinks = t_avails = 0; t_relink(t_ses);
        ok(t_relinks == 1 && t_avails == 1, "a second load changes nothing");
        /* a [Links] pair stays on top of the lanes */
        parse_links(1, "point_1_1-point_4_1");
        t_relinks = 0; t_relink(t_ses);
        ok(t_relinks == 2 && t_adj_count("point_1_1") == 5 && adj_has(t_find("point_4_1"), "point_1_1", 9) == 1, "a [Links] pair of the campaign's length is added on top");
        t_relinks = 0; t_relink(t_ses);
        ok(t_relinks == 1 && t_adj_count("point_1_1") == 5, "and is kept at the next load");
        cfg_nlink[1] = 0; t_relinks = 0; t_relink(t_ses);
        ok(t_relinks == 2 && t_adj_count("point_1_1") == 4, "taken out of the ini: the link goes at the next load");
        /* a neighbour name of a point the campaign does not have (the engine would store a NULL pointer for it) */
        t_normal_map();
        ok(adj_push(t_find("point_3_1"), "a_point_that_is_not_there", 25) == 1, "(a stale long name in a save)");
        { int fr = t_nfree; hk_avail(t_ses);                      /* (the test's link function cannot look a missing point up) */
          ok(adj_has(t_find("point_3_1"), "a_point_that_is_not_there", 25) == 0 && t_nfree > fr && t_adj_count("point_3_1") == 2, "a stale name is taken out, its heap text given back"); }
        /* no list for these points */
        t_normal_map(); t_mp("point_8_1", 'b', 8); t_link("point_8_1", "hq_b");
        t_relinks = 0; t_relink(t_ses);
        ok(lanes_pick() == -1 && t_relinks == 1 && t_adj_count("point_1_1") == 3, "one point more than the list names: no list, the links stay");
        t_normal_map(); parse_lanes(3, "hq_a-point_1_1,point_1_1-point_2_1,point_2_1-point_2_2,point_3_1-point_3_2,point_3_2-point_3_3,point_3_3-point_4_1,"
            "point_4_1-point_4_2,point_4_2-point_4_3,point_4_3-point_5_1,point_5_1-point_5_2,point_5_2-point_5_3,point_5_3-point_6_1,point_6_1-point_6_2,"
            "point_6_2-point_7_1,point_7_1-hq_b");
        t_relinks = 0; t_relink(t_ses);
        ok(lanes_pick() == -1 && t_relinks == 1, "a list in two pieces (nothing joins point_2_2 and point_3_1): not used");
        parse_lanes(3, NORMAL);
        t_normal_map(); cfg_lanes = 0; t_relinks = 0; t_relink(t_ses);
        ok(t_relinks == 1 && t_adj_count("point_1_1") == 3, "Lanes=0: the links stay");
        cfg_lanes = 1; t_normal_map();
        *(uint8_t **)(t_find("point_6_1") + P_ADJN + 8) += 7;
        t_relinks = 0; hk_avail(t_ses);
        ok(t_relinks == 0 && g_lane_bad == 1 && t_adj_count("point_1_1") == 3, "neighbour names that look wrong: nothing is written");
        *(uint8_t **)(t_find("point_6_1") + P_ADJN + 8) -= 7;

        printf("cut off points\n");
        t_cutoff = 1; g_cut.games = -1;
        ms_set((MsString *)(t_ses + S_NAME), "Cluster"); *(int32_t *)(t_ses + S_GAMES) = 9;
        t_normal_map(); t_relink(t_ses);
        { int w = 0, l = 0; ok(!cut_shown(t_ses, &w, &l), "a fresh campaign on the cluster: nobody is cut off"); }
        /* the user holds the core lane and takes point_4_1: the three worlds of the north arm lose their way home */
        t_own("point_3_2 point_5_2 point_4_1", 'a'); t_relink(t_ses);
        {
            int w = 0, l = 0, shown = cut_shown(t_ses, &w, &l);
            ok(shown && w == 3 && l == 0 && T_OWN(t_find("point_2_1")) == 'a' && T_OWN(t_find("point_3_1")) == 'a' && T_OWN(t_find("point_5_1")) == 'a',
               "a taken choke point: the three enemy worlds behind it are the user's, counted as cut off");
            ok(t_av_is("point_2_2 point_4_2 point_6_1 point_7_1"), "and the attack goes on from the user's own worlds only");
            *(int32_t *)(t_ses + S_GAMES) = 10;
            ok(!cut_shown(t_ses, &w, &l), "after the next battle the note is gone");
            *(int32_t *)(t_ses + S_GAMES) = 9; ms_set((MsString *)(t_ses + S_NAME), "Other");
            ok(!cut_shown(t_ses, &w, &l), "another campaign does not show it");
            ms_set((MsString *)(t_ses + S_NAME), "Cluster");
        }
        /* the enemy takes the user's only way to a world */
        t_normal_map(); t_own("point_3_2 point_5_2", 'a'); t_relink(t_ses);
        t_own("point_3_2", 'b'); t_ses[S_ATTACK] = 0; t_relink(t_ses);
        { int w = 0, l = 0, shown = cut_shown(t_ses, &w, &l);
          ok(shown && w == 0 && l == 1 && T_OWN(t_find("point_5_2")) == 'b', "a lost link: the user's world beyond it goes to the enemy"); }
        /* a world taken with no way home changes back, the world it cut off changes over */
        t_normal_map(); t_ses[S_ATTACK] = 1; t_own("point_5_1", 'a'); t_relink(t_ses);
        { int w = 0, l = 0, shown = cut_shown(t_ses, &w, &l);
          ok(shown && l == 1 && T_OWN(t_find("point_5_1")) == 'b', "a world held with no chain to the capital is handed back"); }
        cfg_enabled = 0; g_cut.games = -1; t_normal_map(); t_own("point_3_2 point_5_2 point_4_1", 'a'); t_relink(t_ses);
        { int w = 0, l = 0; ok(!cut_shown(t_ses, &w, &l) && T_OWN(t_find("point_2_1")) == 'b', "Enabled=0: the dll notes nothing (and applies no lanes: nothing is cut off on the old links)"); }
        cfg_enabled = 1; t_cutoff = 0; g_cut.games = -1;
        for (int d = 0; d < N_DUR; d++) cfg_nlane[d] = 0;
        *(int32_t *)(t_ses + S_GAMES) = 7; ms_set((MsString *)(t_ses + S_NAME), "");
    }

    printf("garrisons\n");
    {
        static char gst[4][64];
        char tmp[MAX_PATH], file1[MAX_PATH];
        Gar g, g2, all[TM];
        t_ms((MsString *)(t_ses + S_NAME), gst[0], "Mid Arty Defend");
        t_ms((MsString *)(t_ses + S_ARMY + NAME_STR), gst[1], "ig");
        t_ms((MsString *)(t_ses + S_ENEMY + NAME_STR), gst[2], "tg");
        GetTempPathA(MAX_PATH, tmp); snprintf(g_garDir, sizeof g_garDir, "%.200scl_test_garrisons", tmp);
        gar_defaults(); cfg_gar = 1; g_gar_on = 1; g_map_bad = 0;
        for (int d = 0; d < N_DUR; d++) cfg_nlink[d] = 0;
        t_normal_map(); t_ses[S_ATTACK] = 1; t_cfg_map(1, 0, 1, 0, 0); *(int32_t *)(t_ses + S_GAMES) = 7;
        t_gar_fresh();
        ok(gar_ensure(t_ses) && g_gs.key && strstr(g_gs.file, "Mid_Arty_Defend_") && !strcmp(g_gs.army, "tg"), "the campaign is recognised: key, enemy army, store file name");
        strcpy(file1, g_gs.file); DeleteFileA(file1); t_gar_fresh(); gar_ensure(t_ses);
        uint64_t key = g_gs.key; uint32_t fid = g_gs.fid;
        /* every point: in the lists, and the same again from nothing */
        int inlist = 1, same = 1;
        for (int i = 0; i < t_nmap; i++) { gar_of(t_map[i], &all[i]); inlist &= t_gar_ok(&all[i], 1, 2); }
        t_gar_fresh(); gar_ensure(t_ses);
        for (int i = 0; i < t_nmap; i++) { gar_of(t_map[i], &g); same &= !memcmp(&g, &all[i], sizeof g); }
        ok(inlist && same && g_gs.key == key, "17 garrisons: regiment from the enemy army's list, forces in range, the same when worked out again");
        t_gar("hq_b", &g); ok(g.str == 3, "the enemy headquarters: HQStrength (heavy)");
        cfg_hqstr = 1; t_gar("hq_b", &g2); ok(g2.str == 1 && g2.doc == g.doc && g2.prim == g.prim && g2.sec == g.sec, "HQStrength=1: light, the rest unchanged");
        cfg_hqstr = 3;
        /* the key: campaign name, armies, the points' maps; not the order of the points */
        {
            uint64_t k2; uint32_t f2; char a2[12], n2[64]; uint8_t row[P_SIZE]; static char mst[2][64];
            memcpy(row, t_map[3], P_SIZE); memcpy(t_map[3], t_map[9], P_SIZE); memcpy(t_map[9], row, P_SIZE);
            ok(gar_ident(t_ses, &k2, &f2, a2, n2, sizeof n2) && k2 == key && f2 == fid, "the order of the points does not change the campaign key");
            memcpy(row, t_map[3], P_SIZE); memcpy(t_map[3], t_map[9], P_SIZE); memcpy(t_map[9], row, P_SIZE);
            t_ms((MsString *)(t_find("point_4_1") + P_MAP), mst[0], "multi/0_dcg/dcg_some_long_map_name");
            ok(gar_ident(t_ses, &k2, &f2, a2, n2, sizeof n2) && k2 != key && f2 == fid, "another map on a point: another campaign key, the same store file");
            memset(t_find("point_4_1") + P_MAP, 0, sizeof(MsString));
            t_ms((MsString *)(t_ses + S_NAME), gst[0], "Mid Arty Defend 2");
            ok(gar_ident(t_ses, &k2, &f2, a2, n2, sizeof n2) && k2 != key && f2 != fid && !strcmp(n2, "Mid_Arty_Defend_2"), "another campaign name: another key, another file");
            t_ms((MsString *)(t_ses + S_NAME), gst[0], "Mid Arty Defend");
            t_ms((MsString *)(t_ses + S_ENEMY + NAME_STR), gst[2], "ig");
            ok(gar_ident(t_ses, &k2, &f2, a2, n2, sizeof n2) && k2 != key && f2 != fid && !strcmp(a2, "ig"), "another enemy army: another key");
            t_ms((MsString *)(t_ses + S_ENEMY + NAME_STR), gst[2], "tg");
            memset(t_ses + S_ENEMY + NAME_STR, 0, sizeof(MsString));
            ok(!gar_ident(t_ses, &k2, &f2, a2, n2, sizeof n2), "a session without an enemy army is not taken for a campaign");
            t_ms((MsString *)(t_ses + S_ENEMY + NAME_STR), gst[2], "tg");
        }
        /* the weights, over many campaigns */
        {
            int nd[MAX_DOCID] = { 0 }, np[3] = { 0 }, ns[5] = { 0 }, nstr[4] = { 0 }, bad = 0, N = 6000;
            int ely = 0, ely_inf = 0, krieg = 0, krieg_art = 0, other = 0, other_art = 0, cad = 0, cad_inf = 0;
            const uint8_t *pt = t_find("point_4_2");
            for (int i = 0; i < N; i++) {
                g_gs.key = mix64((uint64_t)i + 77); strcpy(g_gs.army, "tg"); gar_of(pt, &g);
                bad |= !t_gar_ok(&g, 1, 2); nd[g.doc]++; np[g.prim]++; ns[g.sec]++; nstr[g.str]++;
            }
            ok(!bad && nd[1] > N * 44 / 100 && nd[2] > N * 44 / 100, "tg: Blood Pact (1) and Moebian 6th (2) in equal shares, never armour behind armour");
            ok(nstr[1] > N * 26 / 100 && nstr[1] < N * 34 / 100 && nstr[2] > N * 41 / 100 && nstr[2] < N * 49 / 100 && nstr[3] > N * 21 / 100 && nstr[3] < N * 29 / 100,
               "Strength=30,45,25: light / standard / heavy in those shares");
            ok(np[1] > N * 45 / 100 && np[2] > N * 45 / 100 && ns[0] > ns[3] && ns[1] && !ns[2] && ns[3] && ns[4] && ns[1] < ns[3],
               "primary infantry / armoured in equal shares; every secondary but anti-tank seen, armoured secondary only behind infantry");
            bad = 0; memset(nd, 0, sizeof nd);
            for (int i = 0; i < N; i++) {
                g_gs.key = mix64((uint64_t)i + 9000); strcpy(g_gs.army, "ig"); gar_of(pt, &g);
                bad |= !t_gar_ok(&g, 3, 6); nd[g.doc]++;
                if (g.doc == 4) { ely++; ely_inf += g.prim == 1; }
                if (g.doc == 3) { cad++; cad_inf += g.prim == 1; }
                if (g.doc == 5) { krieg++; krieg_art += g.sec == 3; } else { other++; other_art += g.sec == 3; }
            }
            ok(!bad && nd[3] > N / 5 && nd[4] > N / 5 && nd[5] > N / 5 && nd[6] > N / 5, "ig: Cadian, Elysian, Krieg, Steel Legion (3-6) in equal shares");
            ok(ely_inf * 100 > ely * 61 && ely_inf * 100 < ely * 72 && cad_inf * 100 > cad * 44 && cad_inf * 100 < cad * 56, "Elysians: infantry two times in three (Primary_4=2,1), Cadians one in two");
            ok(krieg_art * 100 > krieg * 28 && krieg_art * 100 < krieg * 39 && other_art * 100 < other * 22, "Krieg: artillery behind one garrison in three (Secondary_5), the others about one in six");
            strcpy(g_gs.army, "sm"); bad = 0;
            for (int i = 0; i < 200; i++) { g_gs.key = mix64((uint64_t)i); gar_of(pt, &g); bad |= !t_gar_ok(&g, 0, 0); }
            ok(!bad, "an enemy army without a list: no regiment (0), forces and strength still rolled");
            gar_key("army_tg", "2:3, 1, 0:5, 99, x"); strcpy(g_gs.army, "tg"); memset(nd, 0, sizeof nd);
            for (int i = 0; i < N; i++) { g_gs.key = mix64((uint64_t)i + 5); gar_of(pt, &g); nd[g.doc]++; }
            ok(cfg_garmy[0].n == 2 && nd[2] > N * 70 / 100 && nd[2] < N * 80 / 100 && nd[1] > N * 20 / 100 && nd[0] == 0, "ini army_tg=2:3, 1: Moebian 6th three times in four, bad entries dropped");
            gar_key("Secondary", "0,0,0,1,0"); gar_key("Secondary_2", "0,1,0,0,0"); gar_key("Primary_2", "0,1"); gar_key("Primary", "5"); gar_key("Strength", "1,2");
            bad = 0;
            for (int i = 0; i < 400; i++) {
                g_gs.key = mix64((uint64_t)i + 31); gar_of(pt, &g);
                bad |= g.doc == 1 ? g.sec != 3 : (g.prim != 2 || g.sec != 0);
            }
            ok(!bad && cfg_prim[0][0] == 1 && cfg_prim[0][1] == 1, "ini Secondary / Secondary_<id> / Primary_<id> rows; a row with too few numbers is not taken; armour + armour only = none");
            gar_defaults(); cfg_gar = 1;
            t_gar_fresh(); gar_ensure(t_ses);
        }
        /* risk = the garrison's strength */
        t_relink(t_ses);
        t_gar("point_2_1", &g); t_gar("point_2_2", &g2);
        ok(t_av_is("point_2_1 point_2_2") && t_risk("point_2_1") == g.str - 1 && t_risk("point_2_2") == g2.str - 1 && t_risk("point_3_1") == 3 && t_risk("hq_a") == 3,
           "attack: the risk of the two points that can be attacked is their garrison's strength, the others keep the engine's");
        cfg_gar = 0; t_relink(t_ses);
        ok(t_risk("point_2_1") == 0 && t_risk("point_2_2") == 1, "Garrisons=0: the engine's own roll");
        cfg_gar = 1; g_gar_on = 0; t_relink(t_ses);
        ok(t_risk("point_2_1") == 0 && t_risk("point_2_2") == 1, "the garrison patch not written: the engine's own roll");
        g_gar_on = 1;
        t_own("point_2_1 point_3_1", 'a'); t_relink(t_ses);
        {
            int good = t_av_is("point_2_2 point_4_1 point_4_2");
            const char *nm3[3] = { "point_2_2", "point_4_1", "point_4_2" };
            for (int i = 0; i < 3; i++) { t_gar(nm3[i], &g); good &= t_risk(nm3[i]) == g.str - 1; }
            ok(good && t_risk("point_2_1") == 3, "free map points get their garrison's strength too; a point the user took has none");
        }
        parse_links(1, "point_1_1-point_4_3"); t_rolls = 0; t_relink(t_ses);
        t_gar("point_4_3", &g);
        ok(t_rolls == 2 && t_av("point_4_3") && t_risk("point_4_3") == g.str - 1, "a new link: the strength is written after the engine's last roll");
        cfg_nlink[1] = 0;
        t_ses[S_ATTACK] = 0; t_relink(t_ses);
        {
            int good = t_av_count() == 1;
            for (int i = 0; i < t_nmap; i++) good &= *(int32_t *)(t_map[i] + P_RISK) == (t_map[i][P_AVAIL] ? 0 : 3);
            ok(good, "the user defends: the engine's risk is left alone");
        }
        {   /* 0.12: nothing is rolled again at a load */
            int games0 = *(int32_t *)(t_ses + S_GAMES);
            cfg_fixrw = 1; t_normal_map(); t_ses[S_ATTACK] = 1; t_cfg_map(1, 0, 1, 0, 0); t_relink(t_ses);
            int r1 = *(int32_t *)(t_find("point_2_1") + P_REWARD), r2 = *(int32_t *)(t_find("point_2_2") + P_REWARD), same = 1;
            for (int s = 0; s < 50; s++) {
                *(uint32_t *)(t_ses + S_RNG) = (uint32_t)s * 7919u + 1; t_relink(t_ses);
                same &= *(int32_t *)(t_find("point_2_1") + P_REWARD) == r1 && *(int32_t *)(t_find("point_2_2") + P_REWARD) == r2;
            }
            ok(same && r1 >= 0 && r1 <= 4 && r2 >= 0 && r2 <= 4 && r1 == rw_of(t_find("point_2_1")) && *(int32_t *)(t_find("point_3_1") + P_REWARD) == 5,
               "FixedRewards: the reward of a point that can be attacked is the same at every load; the others keep none");
            {
                uint64_t key = g_gs.key; int seen[5] = { 0 }, all = 1, only = 1;
                for (int i = 0; i < 400; i++) { g_gs.key = mix64((uint64_t)i + 3); seen[rw_of(t_find("point_2_1"))]++; }
                for (int i = 0; i < 5; i++) all &= seen[i] > 40;
                { int w[5] = { 0, 0, 0, 0, 1 }; memcpy(cfg_rww, w, sizeof w); }
                for (int i = 0; i < 50; i++) { g_gs.key = mix64((uint64_t)i + 3); only &= rw_of(t_find("point_2_1")) == 4; }
                for (int i = 0; i < 5; i++) cfg_rww[i] = 1;
                g_gs.key = key;
                ok(all && only, "rewards over many campaigns: all five kinds in even shares; RewardWeights=0,0,0,0,1: research only");
            }
            cfg_fixrw = 0; t_relink(t_ses);
            ok(*(int32_t *)(t_find("point_2_1") + P_REWARD) == 1, "FixedRewards=0: the engine's own roll");
            /* the enemy's attack */
            cfg_fixdef = 1; t_normal_map(); t_own("point_2_1 point_3_1 point_4_1", 'a'); t_ses[S_ATTACK] = 0; t_cfg_map(1, 0, 1, 0, 0);
            int first = -1, one = 1, kinds = 0, seen[TM] = { 0 };
            same = 1;
            for (int s = 0; s < 60; s++) {
                *(uint32_t *)(t_ses + S_RNG) = (uint32_t)s * 7919u + 1; t_relink(t_ses);
                one &= t_av_count() == 1;
                int at = -1;
                for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) at = i;
                if (first < 0) first = at;
                same &= at == first;
            }
            ok(one && same && (first == 1 || first == 4 || first == 9), "FixedDefence: the attacked point is the same at every load, one of the candidates");
            for (int g = 0; g < 60; g++) {
                *(int32_t *)(t_ses + S_GAMES) = g; t_relink(t_ses);
                one &= t_av_count() == 1;
                for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) seen[i]++;
            }
            for (int i = 0; i < t_nmap; i++) kinds += seen[i] != 0;
            ok(one && kinds == 3 && seen[1] && seen[4] && seen[9], "FixedDefence: another turn, another draw among point_1_1 / point_3_1 / point_4_1");
            /* 0.20: invasion warnings */
            {
                int ok1 = 1, ok2 = 1, ok3 = 1, ok4 = 1, ok5 = 1, okn = 1, plans = 0, kinds = 0, seenT[TM] = { 0 };
                cfg_inv = 1;
                for (int g = 10; g < 50; g += 2) {
                    t_normal_map(); t_own("point_2_1 point_3_1 point_4_1", 'a'); t_ses[S_ATTACK] = 1; t_cfg_map(1, 0, 1, 0, 0);
                    g_gs.inv_games = -1; g_gs.inv_t[0] = 0; g_gs.inv_s[0] = 0;
                    *(int32_t *)(t_ses + S_GAMES) = g; t_relink(t_ses);
                    t_nolinks();                                                    /* 0.27: planned by a battle's session: the same draw */
                    { g_gs.nih = 0; int ig = g_gs.inv_games; char it[SC_NAME], is[SC_NAME]; strcpy(it, g_gs.inv_t); strcpy(is, g_gs.inv_s);
                      g_gs.inv_games = -1; g_gs.inv_t[0] = 0; g_gs.inv_s[0] = 0; inv_plan(t_ses);
                      ok5 &= g_gs.inv_games == ig && !strcmp(it, g_gs.inv_t) && !strcmp(is, g_gs.inv_s); t_relink(t_ses); }
                    if (g_gs.inv_games != g + 1) { ok1 = 0; continue; }
                    plans++;
                    pts_collect(t_ses);
                    int ti = pt_ix(g_gs.inv_t), si = pt_ix(g_gs.inv_s);
                    ok1 &= ti >= 0 && si >= 0 && g_pt[ti].own == 'a' && g_pt[si].own == 'b' && pt_adjacent(ti, si);
                    seenT[ti < 0 ? 0 : ti]++;
                    char t0[SC_NAME], s0[SC_NAME];
                    strcpy(t0, g_gs.inv_t); strcpy(s0, g_gs.inv_s);
                    *(uint32_t *)(t_ses + S_RNG) = (uint32_t)g * 31u + 7u; t_relink(t_ses);          /* a reload */
                    ok2 &= g_gs.inv_games == g + 1 && !strcmp(t0, g_gs.inv_t) && !strcmp(s0, g_gs.inv_s);
                    /* the defence turn as warned */
                    t_ses[S_ATTACK] = 0; *(int32_t *)(t_ses + S_GAMES) = g + 1; t_relink(t_ses);
                    ok3 &= t_av_count() == 1 && t_find(t0)[P_AVAIL] && inv_state(t_ses, t0, strlen(t0)) == 1;
                    t_nolinks(); ok5 &= inv_state(t_ses, t0, strlen(t0)) == 1 && g_nb_names == 0;   /* 0.27: in the battle itself */
                    t_own(s0, 'a'); ok5 &= inv_state(t_ses, t0, strlen(t0)) == 2; t_own(s0, 'b'); t_relink(t_ses);
                    /* the user took the staging world: disrupted, the usual draw */
                    t_own(s0, 'a'); t_relink(t_ses);
                    int at = -1;
                    for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) at = i;
                    const MsString *an = at >= 0 ? pt_name(t_map[at]) : NULL;
                    ok4 &= t_av_count() == 1 && an && inv_state(t_ses, ms_cstr(an), an->size) == 2;
                    /* the turn after: no warning for it */
                    *(int32_t *)(t_ses + S_GAMES) = g + 3; t_relink(t_ses);
                    for (int i = 0; i < t_nmap; i++) if (t_map[i][P_AVAIL]) at = i;
                    an = pt_name(t_map[at]);
                    okn &= inv_state(t_ses, ms_cstr(an), an->size) == 0;
                }
                for (int i = 0; i < t_nmap; i++) kinds += seenT[i] != 0;
                ok(ok1 && plans == 20 && kinds >= 2, "invasion: the attack turn warns of the next turn's attack: a world of the user beside the enemy's staging world, drawn per turn");
                ok(ok2, "invasion: a reload keeps the warning (kept in the store, never drawn again)");
                ok(ok3, "invasion: on the defence turn the enemy attacks the warned world (cl_inv 1)");
                ok(ok5, "invasion: the same in the battle, whose session has neighbour names but no resolved links");
                ok(ok4 && okn, "invasion: staging world taken -> disrupted (cl_inv 2), the usual draw; no warning -> cl_inv 0");
                char ft[SC_NAME], fs[SC_NAME]; int fg = g_gs.inv_games;
                strcpy(ft, g_gs.inv_t); strcpy(fs, g_gs.inv_s);
                int saved = gar_save();
                g_gs.inv_games = -1; g_gs.inv_t[0] = 0; gar_load();
                ok(saved && (g_gs.inv_games == fg && !strcmp(g_gs.inv_t, ft) && !strcmp(g_gs.inv_s, fs)), "invasion: the store keeps invasion=<games>=<world>=<staging world>");
                cfg_inv = 0; g_gs.inv_games = -1; g_gs.inv_t[0] = 0;
                t_normal_map(); t_own("point_2_1 point_3_1 point_4_1", 'a'); t_ses[S_ATTACK] = 1; *(int32_t *)(t_ses + S_GAMES) = 30; t_relink(t_ses);
                ok(g_gs.inv_games == -1, "Invasions=0: no warning");
                cfg_inv = 1; g_gs.inv_games = -1; g_gs.inv_t[0] = 0; g_gs.inv_s[0] = 0;
                if (saved && g_gs.file[0]) gar_save();
                {   /* 0.35: the warned invasion of the newest save survives a look into an older one; a plan from another course of the campaign does not */
                    char a[SC_NAME], b[SC_NAME]; int32_t *pg = (int32_t *)(t_ses + S_GAMES);
                    #define T_TURN(g_, att_) do { *pg = (g_); t_ses[S_ATTACK] = (att_); t_relink(t_ses); } while (0)
                    g_gs.nih = 0; t_normal_map(); t_own("point_2_1 point_3_1 point_4_1", 'a'); t_cfg_map(1, 0, 1, 0, 0);
                    T_TURN(12, 1); strcpy(a, g_gs.inv_t); strcpy(b, g_gs.inv_s); int p1 = g_gs.inv_games == 13;
                    for (int g = 2; g < 30; g += 2) if (g < 12) T_TURN(g, 1);
                    int p2 = g_gs.inv_games == 11;
                    T_TURN(13, 0); p2 &= inv_state(t_ses, a, strlen(a)) == 1 && t_find(a)[P_AVAIL] && !strcmp(g_gs.inv_s, b);
                    T_TURN(4, 1); p2 &= g_gs.inv_games == 5; t_gar_fresh(); T_TURN(4, 1); p2 &= g_gs.inv_games == 5;
                    T_TURN(13, 0); p2 &= inv_state(t_ses, a, strlen(a)) == 1 && t_find(a)[P_AVAIL] && !strcmp(g_gs.inv_s, b);
                    ok(p1 && p2, "0.35: older saves opened in between (and a restart): the newest save's invasion is still the warned one");
                    t_own(b, 'a'); T_TURN(13, 0); int p3 = inv_state(t_ses, a, strlen(a)) == 2; t_own(b, 'b');
                    ok(p3, "0.35: the same when it was disrupted: still disrupted");
                    /* played on from an older save, another front */
                    T_TURN(12, 1); strcpy(a, g_gs.inv_t);
                    *pg = 11; later_drop(t_ses, 11); int q1 = g_gs.inv_games != 13 && !hist_get(g_gs.ih, g_gs.nih, 13);
                    T_TURN(12, 1); *pg = 12; later_drop(t_ses, 12); int q2 = g_gs.inv_games == 13 && hist_get(g_gs.ih, g_gs.nih, 13) != NULL;
                    ok(q1 && q2, "0.35: a battle fought from an older save drops the later plans; a normal attack turn keeps the plan of the next one");
                    strcpy(a, g_gs.inv_t); t_own(a, 'b'); T_TURN(12, 1); pts_collect(t_ses);
                    int ti = pt_ix(g_gs.inv_t), si = pt_ix(g_gs.inv_s);
                    ok(g_gs.inv_games == 13 && strcmp(a, g_gs.inv_t) && ti >= 0 && si >= 0 && g_pt[ti].own == 'a' && g_pt[si].own == 'b', "0.35: a stored plan whose world is no longer the user's is drawn again");
                    /* a look into a save of another course, at the same attack turn */
                    t_own(a, 'a'); t_gar_fresh(); T_TURN(12, 1); strcpy(a, g_gs.inv_t); strcpy(b, g_gs.inv_s); t_own(a, 'b'); T_TURN(12, 1);
                    int v1 = g_gs.inv_games == 13 && strcmp(a, g_gs.inv_t); gar_save(); t_own(a, 'a'); T_TURN(13, 0); v1 &= inv_state(t_ses, a, strlen(a)) == 1 && !strcmp(b, g_gs.inv_s);
                    t_gar_fresh(); T_TURN(13, 0); v1 &= inv_state(t_ses, a, strlen(a)) == 1;
                    t_own(a, 'b'); T_TURN(12, 1); strcpy(b, g_gs.inv_t); later_drop(t_ses, 12); t_gar_fresh(); T_TURN(13, 0); int v2 = !strcmp(b, g_gs.inv_t) && inv_state(t_ses, b, strlen(b)) == 1; t_own(a, 'a');
                    ok(v1 && v2, "0.35: a look into another course of the campaign keeps the newest save's warning; a battle fought from it stores the new plan");
                    Hist h[MAX_HIST]; int nh = 0; for (int g = 33; g <= 40; g++) hist_put(h, &nh, g, "x", "y");
                    hist_put(h, &nh, 6, "x", "y"); hist_put(h, &nh, 7, "x", "z"); hist_put(h, &nh, 40, "n", "y");
                    ok(nh == MAX_HIST && h[0].games == 7 && hist_get(h, nh, 40) && !strcmp(hist_get(h, nh, 40)->a, "n") && !hist_get(h, nh, 6) && h[7].games == 40, "0.35: the list keeps the newest turns");
                    #undef T_TURN
                    g_gs.nih = 0; g_gs.inv_games = -1; g_gs.inv_t[0] = 0; g_gs.inv_s[0] = 0; gar_save();
                }
            }
            cfg_fixdef = 0; *(int32_t *)(t_ses + S_GAMES) = games0;
            /* the sky */
            int in = 1, det = 1, hist[4] = { 0 };
            for (int i = 0; i < 600; i++) {
                int a = sky_pick(mix64((uint64_t)i), i % 6, 3);
                in &= a >= 0 && a <= 3; det &= a == sky_pick(mix64((uint64_t)i), i % 6, 3); hist[a & 3]++;
            }
            ok(in && det && hist[0] > 90 && hist[1] > 90 && hist[2] > 90 && hist[3] > 90 && sky_pick(77, 1, 0) == 0 && sky_pick(77, 1, 3) != sky_pick(77, 2, 3) + 9,
               "sky: a slot's picture is drawn by the campaign key, 0 (the layout's own) .. count, evenly; no other pictures = 0");
            {   /* 0.13: the alerts' wording and the lane rule (the map screen itself is not in the offline test) */
                char h[240];
                alert_head2("Sowen Reach", h, sizeof h);
                int named = !strcmp(h, "SOWEN REACH UNDER ASSAULT  //  ALL FORCES TO DEFENSIVE STATIONS");
                alert_head2("", h, sizeof h);
                ok(named && !strcmp(h, "A WORLD UNDER ASSAULT  //  ALL FORCES TO DEFENSIVE STATIONS"), "alerts: the headline names the attacked world in capitals");
                {
                    char route[96], tmpStr[64];
                    MsString start, end;
                    uint8_t session[S_ENEMY + NAME_STR + sizeof(MsString)] = {0}, source[P_SIZE] = {0};
                    MsString *owner = (MsString *)(source + P_OWNER + NAME_STR);
                    t_ms(&start, tmpStr, "point_3_1"); t_ms(&end, tmpStr, "point_2_2");
                    convoy_id(route, sizeof route, 14, &start, &end, 3);
                    ok(!strcmp(route, "cv14_point_3_1__point_2_2_csm"), "warp traffic: departure first even on reversed link");
                    int good = 1;
                    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
                        t_ms((MsString *)(session + S_ARMY + NAME_STR), tmpStr, map_armies[i]);
                        t_ms((MsString *)(session + S_ENEMY + NAME_STR), tmpStr, map_armies[j]);
                        t_ms(owner, tmpStr, "a");
                        good &= convoy_army(session, source, 0) == i && convoy_army(session, source, 1) == -1;
                        t_ms(owner, tmpStr, "b");
                        good &= convoy_army(session, source, 0) == j && convoy_army(session, source, 1) == -1;
                    }
                    t_ms(owner, tmpStr, "?");
                    ok(good && convoy_army(session, source, 0) == -1, "warp traffic: all army pairs, capture, storm and unknown owner");
                    /* 0.34: map sound voices follow the save's army id, any army */
                    {
                        char army[16], snd[48];
                        int sv = 1, keep = cfg_snd_n[SE_CONFIRM][0];
                        cfg_snd_n[SE_CONFIRM][0] = 3;
                        const char *const ids[] = { "ig", "tyr", "ork", "eld", "TYR" }, *const want[] = { "ig", "tyr", "ork", "eld", "tyr" };
                        for (int k = 0; k < 5; k++) {
                            t_ms((MsString *)(session + S_ARMY + NAME_STR), tmpStr, ids[k]);
                            const char *w = snd_voice(session, army, sizeof army);
                            char stem[40];
                            snprintf(stem, sizeof stem, "gui/cl/confirm_%s_", want[k]);
                            size_t sl = strlen(stem);
                            int seen = 0;                                        /* bit n-1: variant n came up; bit 7: a wrong name */
                            for (int r = 0; r < 64 && w; r++) {
                                snd[0] = 0;
                                sv &= snd_name(SE_CONFIRM, w, snd, sizeof snd) == 1;
                                int n = !strncmp(snd, stem, sl) && snd[sl] >= '1' && snd[sl] <= '9' && !snd[sl + 1] ? snd[sl] - '0' : 0;
                                seen |= n >= 1 && n <= 3 ? 1 << (n - 1) : 0x80;
                            }
                            sv &= w && !strcmp(w, want[k]) && seen == 7;
                        }
                        t_ms((MsString *)(session + S_ARMY + NAME_STR), tmpStr, "ig/x");
                        sv &= !snd_voice(session, army, sizeof army);
                        t_ms((MsString *)(session + S_ARMY + NAME_STR), tmpStr, "");
                        sv &= !snd_voice(session, army, sizeof army) && !snd_voice(NULL, army, sizeof army);
                        t_ms((MsString *)(session + S_ARMY + NAME_STR), tmpStr, "a_very_long_army_id");
                        sv &= !snd_voice(session, army, sizeof army);
                        cfg_snd_n[SE_CONFIRM][0] = keep;
                        ok(sv, "map sounds: voice confirm_<army>_1..3 for any army id (ig tyr ork eld TYR), bad ids none");
                    }
                }
                ok(alert_lane(1, 1, 0, 0, 0, 1, 0) && alert_lane(1, 0, 1, 0, 1, 0, 0) && !alert_lane(0, 1, 0, 0, 0, 1, 0) && !alert_lane(1, 1, 0, 0, 0, 0, 0)
                   && !alert_lane(1, 1, 0, 0, 0, 1, 1) && !alert_lane(1, 0, 1, 0, 0, 1, 0),
                   "alerts: a lane glows between the attacked world and an enemy world, not out of a storm, not on an attack turn");
            }
            t_normal_map(); t_ses[S_ATTACK] = 0; t_relink(t_ses);
        }
        /* battle vars, the export */
        t_normal_map(); t_ses[S_ATTACK] = 1; t_relink(t_ses); t_gar_fresh(); gar_ensure(t_ses);
        t_ms((MsString *)(t_ses + S_POINT), selst, "point_2_2"); t_gar("point_2_2", &g);
        t_nvar = 0; hk_load(t_robj, t_ses + S_ARMY, t_ses + S_UNLOCK); gv("def_doctrine_id");
        ok(var_get("cl_gar") == 1 && var_get("cl_gar_doctrine") == g.doc && var_get("cl_gar_primary") == g.prim && var_get("cl_gar_secondary") == g.sec
           && var_get("cl_gar_strength") == g.str && var_get("cl_risk") == g.str && var_get("cl_gar_scouted") == 0, "battle vars: cl_gar, _doctrine, _primary, _secondary, _strength (= cl_risk), _scouted 0");
        ok(cl_garrison_doctrine(t_ses) == g.doc && cl_garrison_doctrine(NULL) == g.doc, "export cl_garrison_doctrine: the attacked garrison's regiment (given session, and the running battle's)");
        ok(!gar_scouted("point_2_2", 9) && g_gs.nsc == 0, "0.41: starting an attack does not scout the world");
        t_nvar = 0; hk_load(t_robj, t_ses + S_ARMY, t_ses + S_UNLOCK); gv("def_doctrine_id");
        ok(var_get("cl_gar_scouted") == 0 && g_gs.nsc == 0, "0.41: restarting the mission does not scout it either");
        t_gar_fresh(); gar_ensure(t_ses);
        ok(!gar_scouted("point_2_2", 9), "0.41: nor is it in the store after leaving the mission");
        {   int sg = *(int32_t *)(t_ses + S_GAMES); t_nvar = 0;
            t_ses[S_ATTACK] = 0; hk_finish(t_ses, 0); int df = g_gs.nsc == 0; t_ses[S_ATTACK] = 1;
            hk_finish(t_ses, 0); *(int32_t *)(t_ses + S_GAMES) = sg;
            t_gar_fresh(); gar_ensure(t_ses);
            ok(df && gar_scouted("point_2_2", 9) && !gar_scouted("point_2_1", 9) && g_gs.nsc == 1, "0.41: an attack fought to its end makes the world known, kept in the store; a defence does not"); }
        t_nvar = 0; hk_load(t_robj, t_ses + S_ARMY, t_ses + S_UNLOCK); gv("def_doctrine_id");
        ok(var_get("cl_gar_scouted") == 1 && g_gs.nsc == 1, "a second battle there: cl_gar_scouted 1, the point is kept once");
        ok(var_get("cl_atk") == 0 && var_get("cl_atk_primary") == 0, "an attack: no attacking force (cl_atk 0)");
        {   /* 0.14: a defence carries the attacking force */
            Gar a = { 0, 0, 0, 0 }, a2;
            int same = 1, prims[3] = { 0, 0, 0 }, secs = 0, g0 = *(int32_t *)(t_ses + S_GAMES);
            uint8_t *dp = point_of(t_ses, (const MsString *)(t_ses + S_POINT));
            t_ses[S_ATTACK] = 0; t_nvar = 0; gv("@cl:sync");
            if (dp) { *(int32_t *)(dp + P_RISK) = 2; t_nvar = 0; gv("@cl:sync"); atk_of(t_ses, dp, &a); }
            ok(dp && var_get("cl_atk") == 1 && var_get("cl_atk_doctrine") == a.doc && var_get("cl_atk_primary") == a.prim && var_get("cl_atk_secondary") == a.sec
               && var_get("cl_atk_strength") == 3 && a.str == 3 && var_get("cl_gar") == 0, "a defence: cl_atk, _doctrine, _primary, _secondary, _strength (= the point's risk)");
            for (int g = 0; dp && g < 120; g++) {
                *(int32_t *)(t_ses + S_GAMES) = g;
                atk_of(t_ses, dp, &a); atk_of(t_ses, dp, &a2);
                same &= !memcmp(&a, &a2, sizeof a) && a.prim >= 1 && a.prim <= 2 && a.sec >= 0 && a.sec <= 4 && !(a.prim == 2 && a.sec == 1) && a.str == 3;
                prims[a.prim]++; secs |= 1 << a.sec;
            }
            *(int32_t *)(t_ses + S_GAMES) = g0;
            ok(dp && same && prims[1] && prims[2] && (secs & ~1), "the attacking force: one per turn, the same whenever it is asked, both primaries and a secondary over 120 turns");
            cfg_atk = 0; t_nvar = 0; var_set("cl_atk", 1); gv("@cl:sync");
            ok(var_get("cl_atk") == 0 && var_get("cl_atk_doctrine") == 0, "AttackForce=0: cl_atk 0");
            cfg_atk = 1;
        }
        {   /* 0.15: a force names only what the roster can buy by the played games */
            uint8_t *dp = point_of(t_ses, (const MsString *)(t_ses + S_POINT));
            int g0 = *(int32_t *)(t_ses + S_GAMES), gg0 = g_gs_games;
            int early = 1, mid = 1, midart = 0, late2 = 0, late3 = 0, late4 = 0, dgaa = 0, elyarm = 0, off = 0, own = 0;
            uint64_t k0 = g_gs.key; char army0[12]; strcpy(army0, g_gs.army);
            Gar g;
            cfg_unlock = 1;
            for (int i = 0; dp && i < 600; i++) {
                g_gs.key = mix64((uint64_t)i + 4100); strcpy(g_gs.army, i & 1 ? "tg" : "ig");
                g_gs_games = 0; gar_of(dp, &g); early &= g.prim == 1 && g.sec == 0;
                g_gs_games = 12; gar_of(dp, &g); mid &= g.prim == 1 && g.sec != 1; midart |= g.sec == 3;
                g_gs_games = 15; gar_of(dp, &g);
                late2 |= g.prim == 2; late3 |= g.sec == 3; late4 |= g.sec == 4;
                dgaa |= g.doc == 2 && g.sec == 4; elyarm |= g.doc == 4 && (g.prim == 2 || g.sec == 1);
                *(int32_t *)(t_ses + S_GAMES) = 0; atk_of(t_ses, dp, &g); early &= g.prim == 1 && g.sec == 0;
                *(int32_t *)(t_ses + S_GAMES) = 40; atk_of(t_ses, dp, &g);
                late2 |= g.prim == 2; dgaa |= g.doc == 2 && g.sec == 4; elyarm |= g.doc == 4 && (g.prim == 2 || g.sec == 1);
                cfg_unlock = 0; g_gs_games = 0; gar_of(dp, &g); off |= g.prim == 2 || g.sec != 0; cfg_unlock = 1;
                gar_key("TanksFromGame_3", "2"); g_gs_games = 2; gar_of(dp, &g); own |= g.doc == 3 && g.prim == 2;
                cfg_from[0][3] = FROM_UNSET;
            }
            ok(dp && early, "UnlockGate: no games played -> every garrison and attack is infantry without support");
            ok(dp && mid && midart, "12 games: artillery support is there, tanks are not");
            ok(late2 && late3 && late4 && !dgaa && !elyarm, "15 games: armour, artillery, anti-air; never anti-air for the Moebian 6th, never armour for Elysians");
            ok(off && own, "UnlockGate=0: forces as drawn; TanksFromGame_<id>: a regiment's own row");
            {   /* 0.16: mechanised */
                int nm = 0, nia = 0, steel = 0, steelm = 0, same = 1, early3 = 0, mid3 = 0, cad6 = 0, cad5 = 0, atk3 = 0, two = 0;
                Gar h;
                gar_key("Primary", "2,2,1"); gar_key("Primary_6", "1,1,2");
                for (int i = 0; dp && i < 6000; i++) {
                    g_gs.key = mix64((uint64_t)i + 77000); strcpy(g_gs.army, i & 1 ? "tg" : "ig");
                    cfg_unlock = 0; gar_of(dp, &g);
                    if (g.doc == 6) { steel++; steelm += g.prim == 3; } else if (g.doc != 4) { nm += g.prim == 3; nia += g.prim != 3; }
                    gar_key("Primary", "2,2"); gar_of(dp, &h); two |= h.doc != 6 && h.prim == 3; gar_key("Primary", "2,2,1");
                    same &= g.prim == 3 || !memcmp(&g, &h, sizeof g);
                    cfg_unlock = 1;
                    g_gs_games = 0; gar_of(dp, &h); early3 |= h.prim == 3;
                    g_gs_games = 5; gar_of(dp, &h); cad5 |= h.doc != 2 && h.prim == 3;
                    g_gs_games = 6; gar_of(dp, &h); cad6 |= h.doc == 3 && h.prim == 3; mid3 |= h.doc >= 5 && h.prim == 3;
                    *(int32_t *)(t_ses + S_GAMES) = 40; atk_of(t_ses, dp, &h); atk3 |= h.prim == 3;
                }
                ok(dp && nm * 100 > (nm + nia) * 16 && nm * 100 < (nm + nia) * 24 && steelm * 100 > steel * 44 && steelm * 100 < steel * 56,
                   "0.16 Primary=2,2,1: one force in five is mechanised; Primary_6=1,1,2: one Steel Legion force in two");
                ok(dp && same && !two, "the other forces are drawn as before 0.16; a row of two weights has no mechanised force");
                ok(dp && !early3 && !cad5 && cad6 && !mid3 && atk3,
                   "MechanisedFromGame: none before the regiment's mounted squads (Cadians 6 games, Krieg 8, Steel Legion 10); attacks can be mechanised");
                gar_key("Primary", "1,1"); memset(cfg_prim[6], 0xFF, sizeof cfg_prim[6]);
            }
            {   /* 0.17: air assault */
                int ely = 0, ely4 = 0, e6 = 0, e3 = 0, ebad = 0, other4 = 0, cad = 0, cad5 = 0, same = 1, kr = 0;
                int ely9 = 0, ely10 = 0, cad19 = 0, cad20 = 0, lv5 = 0, lv6 = 0, atk4 = 0;
                Gar h;
                gar_key("Primary_4", "0,0,0,1"); gar_key("Secondary_4", "6,0,0,1,0,0,1"); gar_key("Secondary_3", "3,1,0,1,1,1");
                for (int i = 0; dp && i < 6000; i++) {
                    g_gs.key = mix64((uint64_t)i + 99000); strcpy(g_gs.army, "ig");
                    cfg_unlock = 0; gar_of(dp, &g);
                    if (g.doc == 4) { ely++; ely4 += g.prim == 4; e6 += g.sec == 6; e3 += g.sec == 3; ebad |= g.sec != 0 && g.sec != 3 && g.sec != 6; }
                    else other4 |= g.prim == 4;
                    if (g.doc == 3) { cad++; cad5 += g.sec == 5; }
                    if (g.doc >= 5) kr |= g.sec >= 5;
                    memset(cfg_sec[3], 0xFF, sizeof cfg_sec[3]); gar_of(dp, &h); gar_key("Secondary_3", "3,1,0,1,1,1");
                    if (g.doc == 3) same &= g.sec == 5 || !memcmp(&g, &h, sizeof g);
                    cfg_unlock = 1;
                    g_gs_games = 5; gar_of(dp, &h); lv5 |= h.sec == 6;
                    g_gs_games = 6; gar_of(dp, &h); lv6 |= h.doc == 4 && h.sec == 6;
                    g_gs_games = 9; gar_of(dp, &h); ely9 |= h.prim == 4 || h.sec == 5;
                    g_gs_games = 10; gar_of(dp, &h); ely10 |= h.doc == 4 && h.prim == 4;
                    g_gs_games = 19; gar_of(dp, &h); cad19 |= h.sec == 5;
                    g_gs_games = 20; gar_of(dp, &h); cad20 |= h.doc == 3 && h.sec == 5;
                    *(int32_t *)(t_ses + S_GAMES) = 40; atk_of(t_ses, dp, &h); atk4 |= h.prim == 4;
                }
                ok(dp && ely > 0 && ely4 == ely && !other4 && e6 * 100 > ely * 8 && e6 * 100 < ely * 17 && e3 > 0 && !ebad,
                   "0.17 Primary_4=0,0,0,1: every Elysian force is air assault and no other; Secondary_4: rare artillery or light vehicles only");
                ok(dp && cad > 0 && cad5 * 100 > cad * 10 && cad5 * 100 < cad * 19 && same && !kr,
                   "Secondary_3 sixth weight: one Cadian force in seven brings air assault support; the others are drawn as before 0.17; Krieg / Steel Legion never");
                ok(dp && !ely9 && ely10 && !cad19 && cad20 && !lv5 && lv6 && atk4,
                   "AirAssaultFromGame: none before the regiment's Valkyrie squads (Elysians 10 games, Cadians 20); light vehicles follow MechanisedFromGame; attacks can be air assault");
                gar_key("Primary_4", "2,1"); memset(cfg_sec[3], 0xFF, sizeof cfg_sec[3]); memset(cfg_sec[4], 0xFF, sizeof cfg_sec[4]);
            }
            cfg_unlock = 0; g_gs.key = k0; strcpy(g_gs.army, army0); g_gs_games = gg0; *(int32_t *)(t_ses + S_GAMES) = g0;
        }
        t_ses[S_ATTACK] = 0; t_nvar = 0; var_set("cl_gar", 1); var_set("cl_gar_doctrine", 2); gv("@cl:sync");
        ok(var_get("cl_gar") == 0 && var_get("cl_gar_doctrine") == 0 && var_get("cl_gar_primary") == 0 && var_get("cl_gar_strength") == 0 && cl_garrison_doctrine(t_ses) == 0,
           "the user defends: cl_gar and its vars read 0, the export answers 0");
        t_ses[S_ATTACK] = 1; cfg_gar = 0; t_nvar = 0; gv("@cl:sync");
        ok(var_get("cl_gar") == 0 && cl_garrison_doctrine(t_ses) == 0 && var_get("cl_ready") == 1, "Garrisons=0: cl_gar 0, export 0, the other vars as before");
        cfg_gar = 1;
        t_ms((MsString *)(t_ses + S_POINT), selst, "point_9_9"); t_nvar = 0; gv("@cl:sync");
        ok(var_get("cl_gar") == 0 && cl_garrison_doctrine(t_ses) == 0, "a selected point the campaign does not have: no garrison");
        t_ms((MsString *)(t_ses + S_POINT), selst, "point_2_2");
        /* scouts */
        ok(gar_scouts_left(t_ses) == 1, "ScoutsPerTurn=1: one scout (the free one of the battle did not use it)");
        ok(gar_scout(t_ses, t_find("point_2_2")) == 2 && gar_scouts_left(t_ses) == 1, "scouting a known point uses no scout");
        ok(gar_scout(t_ses, t_find("point_2_1")) == 1 && gar_scouted("point_2_1", 9) && gar_scouts_left(t_ses) == 0, "a scout reveals the point and is used up");
        ok(gar_scout(t_ses, t_find("point_3_1")) == 0 && !gar_scouted("point_3_1", 9), "no scout left this turn: nothing revealed");
        /* the store */
        t_gar_fresh(); gar_ensure(t_ses);
        ok(g_gs.nsc == 2 && gar_scouted("point_2_1", 9) && gar_scouted("point_2_2", 9) && g_gs.turn == 7 && gar_scouts_left(t_ses) == 0, "store: read back after a restart (two points, the scout used this turn)");
        *(int32_t *)(t_ses + S_GAMES) = 8;
        ok(gar_scouts_left(t_ses) == 1 && gar_scout(t_ses, t_find("point_3_1")) == 1 && gar_scouts_left(t_ses) == 0, "after a battle: a new scout");
        cfg_scouts = 2; ok(gar_scouts_left(t_ses) == 1, "ScoutsPerTurn=2: one more this turn");
        cfg_scouts = 0; ok(gar_scouts_left(t_ses) == 0 && gar_scout(t_ses, t_find("point_4_1")) == 0 && gar_scouted("point_3_1", 9), "ScoutsPerTurn=0: no scouts, what is known stays known");
        cfg_scouts = -1; ok(gar_scouted("point_7_1", 9) && gar_scouted("hq_b", 4), "ScoutsPerTurn=-1: every garrison is known");
        cfg_scouts = 1;
        /* banked scouts: airfields, mission requests (turn 8: the turn's own scout is used) */
        {
            uint8_t *af = t_find("point_4_1");
            *(int32_t *)(af + P_REWARD) = 0;                    /* airfield */
            t_ms((MsString *)(t_ses + S_POINT), selst, "point_4_1");
            t_nvar = 0; hk_finish(t_ses, 0);
            ok(g_gs.bank == 0 && g_gs.nearn == 0, "an airfield battle lost: no scout");
            hk_finish(t_ses, 1);
            ok(g_gs.bank == 1 && gar_scouts_left(t_ses) == 1 && gar_turn_left(t_ses) == 0, "an airfield battle won: one scout banked (AirfieldScouts=1)");
            hk_finish(t_ses, 1);
            ok(g_gs.bank == 1, "the same turn's battle won again (an older save): nothing more");
            hk_finish(t_ses, 0); int un = g_gs.bank == 0 && g_gs.nearn == 0;
            t_gar_fresh(); gar_ensure(t_ses); un &= g_gs.bank == 0 && g_gs.nearn == 0;
            hk_finish(t_ses, 1);
            ok(un && g_gs.bank == 1 && g_gs.nearn == 1, "0.35: that turn's battle fought again and lost: the scout is taken back; won again: banked again");
            g_gs.bank = 0; hk_finish(t_ses, 0); int spent = g_gs.bank == 0 && g_gs.nearn == 1; hk_finish(t_ses, 1);
            ok(spent && g_gs.bank == 0 && g_gs.nearn == 1, "0.35: a scout spent already stays paid: lost and won again gives no new one");
            g_gs.bank = 1; gar_save();
            *(int32_t *)(t_ses + S_GAMES) = 9;
            *(int32_t *)(af + P_REWARD) = 1; hk_finish(t_ses, 1);
            ok(g_gs.bank == 1 && g_gs.nearn == 1, "a won battle on another reward (ammodepot): no scout");
            *(int32_t *)(af + P_REWARD) = 0; cfg_airscouts = 2; t_ses[S_ATTACK] = 0; hk_finish(t_ses, 1); t_ses[S_ATTACK] = 1;
            ok(g_gs.bank == 3 && g_gs.nearn == 2, "a won defence of an airfield counts too; AirfieldScouts=2: two scouts");
            cfg_airscouts = 1;
            ok(gar_turn_left(t_ses) == 1 && gar_scouts_left(t_ses) == 4, "a new turn: its own scout and the three banked ones");
            ok(gar_scout(t_ses, t_find("point_4_2")) == 1 && g_gs.bank == 3 && gar_turn_left(t_ses) == 0, "the turn's own scout is spent first");
            ok(gar_scout(t_ses, t_find("point_4_3")) == 1 && g_gs.bank == 2 && gar_scouts_left(t_ses) == 2, "then a banked one");
            t_gar_fresh(); gar_ensure(t_ses);
            ok(g_gs.bank == 2 && g_gs.nearn == 2 && g_gs.earn[0] == 8 && g_gs.earn[1] == 9 && gar_scouted("point_4_3", 9), "store: the bank and the paid turns are read back after a restart");
            *(int32_t *)(af + P_REWARD) = 5; *(int32_t *)(t_ses + S_GAMES) = 10;
            t_nvar = 0; var_set("cl_add_scouts", 2); var_set("cl_win_add_scouts", 1); var_set("cl_lose_add_scouts", 5); hk_finish(t_ses, 1);
            ok(g_gs.bank == 5 && var_get("cl_add_scouts") == 0 && var_get("cl_win_add_scouts") == 0 && var_get("cl_lose_add_scouts") == 0,
               "mission requests: cl_add_scouts 2 + cl_win_add_scouts 1 on a win, the lose one dropped, all three set back to 0");
            var_set("cl_add_scouts", -50); hk_finish(t_ses, 0);
            ok(g_gs.bank == 0, "a negative request empties the bank, never below 0");
            var_set("cl_add_scouts", 500); hk_finish(t_ses, 0);
            ok(g_gs.bank == MAX_BANK, "the bank is capped");
            var_set("cl_add_scouts", -MAX_BANK); hk_finish(t_ses, 0);
            cfg_scouts = 0; var_set("cl_add_scouts", 1); hk_finish(t_ses, 0);
            ok(g_gs.bank == 1 && gar_scouts_left(t_ses) == 1 && gar_scout(t_ses, t_find("point_5_1")) == 1 && g_gs.bank == 0 && gar_scouts_left(t_ses) == 0,
               "ScoutsPerTurn=0: banked scouts are the only ones");
            cfg_scouts = -1; *(int32_t *)(af + P_REWARD) = 0; *(int32_t *)(t_ses + S_GAMES) = 11; hk_finish(t_ses, 1);
            ok(g_gs.bank == 0, "ScoutsPerTurn=-1 (everything known): an airfield banks nothing");
            cfg_scouts = 1; cfg_airscouts = 0; hk_finish(t_ses, 1);
            ok(g_gs.bank == 0, "AirfieldScouts=0: off");
            cfg_airscouts = 1; g_gar_on = 0; hk_finish(t_ses, 1);
            ok(g_gs.bank == 0, "the garrison patch not written: no scouts either");
            g_gar_on = 1;
            *(int32_t *)(af + P_REWARD) = 5; *(int32_t *)(t_ses + S_GAMES) = 8;
            t_ms((MsString *)(t_ses + S_POINT), selst, "point_2_2");
        }
        /* support assets */
        {
            int prev[2][MAX_ASSET], dist[MAX_PTS], good, air, arty, moved = 0, stayed = 0, jumped = 0;
            char nm0[2][MAX_ASSET][40];
            *(int32_t *)(t_ses + S_GAMES) = 0;
            good = sup_update(t_ses) && g_sup_n[0] == 2 && g_sup_n[1] == 2;
            for (int k = 0; k < 2; k++) for (int a = 0; a < g_sup_n[k]; a++) good &= g_pt[g_sup_at[k][a]].own == 'b' && g_pt[g_sup_at[k][a]].col >= 5;
            ok(good, "17 points: two air and two artillery assets, at the start in the enemy's half of the columns");
            /* the walk itself: everything the enemy's */
            for (int i = 0; i < t_nmap; i++) { char nm[40]; snprintf(nm, sizeof nm, "%s", ms_cstr(pt_name(t_map[i]))); t_own(nm, 'b'); }
            for (int t = 0; t <= 80; t++) {
                *(int32_t *)(t_ses + S_GAMES) = t; sup_update(t_ses);
                for (int k = 0; k < 2; k++) for (int a = 0; a < 2; a++) {
                    if (t) { sup_dist(prev[k][a], dist); int d = dist[g_sup_at[k][a]]; jumped |= d < 0 || d > 1; moved += d == 1; stayed += d == 0; }
                    prev[k][a] = g_sup_at[k][a];
                }
            }
            ok(!jumped && moved > 100 && stayed > 100, "the walk: an asset stays or moves one link a turn (80 turns, 4 assets: both seen often)");
            cfg_supmove = 0; *(int32_t *)(t_ses + S_GAMES) = 0; sup_update(t_ses); memcpy(prev, g_sup_at, sizeof prev);
            *(int32_t *)(t_ses + S_GAMES) = 60; sup_update(t_ses);
            ok(!memcmp(prev, g_sup_at, sizeof prev), "SupportMove=0: the assets never leave their start points");
            cfg_supmove = 50;
            /* the user's ground: assets are only ever on enemy points */
            t_normal_map(); t_ses[S_ATTACK] = 1; t_relink(t_ses);
            good = 1;
            for (int t = 0; t <= 200; t++) {
                *(int32_t *)(t_ses + S_GAMES) = t; good &= sup_update(t_ses) && g_sup_n[0] == 2 && g_sup_n[1] == 2;
                for (int k = 0; k < 2; k++) for (int a = 0; a < g_sup_n[k]; a++) good &= g_pt[g_sup_at[k][a]].own == 'b';
            }
            t_own("point_2_1 point_2_2 point_3_1 point_3_2 point_3_3 point_4_1 point_4_2 point_4_3 point_5_1 point_5_2 point_5_3", 'a');
            for (int t = 0; t <= 200; t++) {
                *(int32_t *)(t_ses + S_GAMES) = t; good &= sup_update(t_ses) && g_sup_n[0] == 2;
                for (int k = 0; k < 2; k++) for (int a = 0; a < g_sup_n[k]; a++) good &= g_pt[g_sup_at[k][a]].own == 'b';
            }
            ok(good, "200 turns, the front at column 1 and at column 5: every asset is on an enemy point");
            t_own("point_6_1 point_6_2 point_7_1", 'a'); *(int32_t *)(t_ses + S_GAMES) = 44; sup_update(t_ses);
            good = g_sup_n[0] == 2 && g_sup_n[1] == 2;
            for (int k = 0; k < 2; k++) for (int a = 0; a < g_sup_n[k]; a++) good &= g_pt[g_sup_at[k][a]].p == t_find("hq_b");
            ok(good, "the enemy holds only his headquarters: every asset is there");
            t_own("hq_b", 'a'); sup_update(t_ses);
            ok(g_sup_n[0] == 0 && g_sup_n[1] == 0, "the enemy holds nothing: no assets");
            /* the same turn gives the same places: after a restart, and with the points in another order */
            t_normal_map(); t_ses[S_ATTACK] = 1; t_relink(t_ses);
            *(int32_t *)(t_ses + S_GAMES) = 33; sup_update(t_ses);
            for (int k = 0; k < 2; k++) for (int a = 0; a < 2; a++) snprintf(nm0[k][a], 40, "%s", ms_cstr(pt_name(g_pt[g_sup_at[k][a]].p)));
            t_gar_fresh(); gar_ensure(t_ses); sup_update(t_ses);
            good = 1;
            for (int k = 0; k < 2; k++) for (int a = 0; a < 2; a++) good &= !strcmp(nm0[k][a], ms_cstr(pt_name(g_pt[g_sup_at[k][a]].p)));
            ok(good, "same campaign, same turn: the same places after a restart");
            {
                uint8_t row[P_SIZE];
                memcpy(row, t_map[3], P_SIZE); memcpy(t_map[3], t_map[9], P_SIZE); memcpy(t_map[9], row, P_SIZE);
                t_relink(t_ses); sup_update(t_ses);
                good = 1;
                for (int k = 0; k < 2; k++) for (int a = 0; a < 2; a++) good &= !strcmp(nm0[k][a], ms_cstr(pt_name(g_pt[g_sup_at[k][a]].p)));
                ok(good, "the order of the points in the session does not move the assets");
                memcpy(row, t_map[3], P_SIZE); memcpy(t_map[3], t_map[9], P_SIZE); memcpy(t_map[9], row, P_SIZE);
                t_relink(t_ses); sup_update(t_ses);
            }
            *(int32_t *)(t_ses + S_GAMES) = 34; sup_update(t_ses);
            good = 0;
            for (int t = 34; t < 60 && !good; t++) {
                *(int32_t *)(t_ses + S_GAMES) = t; sup_update(t_ses);
                for (int k = 0; k < 2; k++) for (int a = 0; a < 2; a++) good |= strcmp(nm0[k][a], ms_cstr(pt_name(g_pt[g_sup_at[k][a]].p))) != 0;
            }
            ok(good, "later turns: the assets have moved");
            /* reach */
            *(int32_t *)(t_ses + S_GAMES) = 33; sup_update(t_ses);
            {
                int at = g_sup_at[0][0], n_at = 0, nb_ok = 1, far_ok = 1;
                for (int a = 0; a < g_sup_n[0]; a++) n_at += g_sup_at[0][a] == at;
                cfg_suprange = 0; sup_of(g_pt[at].p, &air, &arty);
                good = air == n_at;
                for (int i = 0; i < g_npt; i++) {
                    int here = 0, a0, r0, a1, r1;
                    for (int a = 0; a < g_sup_n[0]; a++) here += g_sup_at[0][a] == i;
                    cfg_suprange = 0; sup_of(g_pt[i].p, &a0, &r0);
                    cfg_suprange = 1; sup_of(g_pt[i].p, &a1, &r1);
                    nb_ok &= a0 == here && a1 >= a0;
                    sup_dist(i, dist);
                    int within = 0;
                    for (int a = 0; a < g_sup_n[0]; a++) within += dist[g_sup_at[0][a]] >= 0 && dist[g_sup_at[0][a]] <= 1;
                    far_ok &= a1 == within;
                }
                ok(good && nb_ok && far_ok, "SupportRange 0: only the point an asset sits on; 1: that point and its neighbours, for every point of the map");
                cfg_suprange = 1;
            }
            /* how many */
            cfg_nair = 0; cfg_narty = 5; sup_update(t_ses);
            ok(g_sup_n[0] == 0 && g_sup_n[1] == 5, "AirAssets=0, ArtilleryAssets=5");
            cfg_nair = 400; sup_update(t_ses);
            ok(g_sup_n[0] == MAX_ASSET, "a silly number is capped");
            cfg_nair = -1; cfg_narty = -1; cfg_suppts = 5; sup_update(t_ses);
            ok(g_sup_n[0] == ((g_npt + 2) / 5 < 1 ? 1 : (g_npt + 2) / 5 > MAX_ASSET ? MAX_ASSET : (g_npt + 2) / 5) && g_sup_n[1] == g_sup_n[0],
               "AssetPoints=5: -1 = one asset of each kind per five map points");
            cfg_suppts = 10; sup_update(t_ses);
            ok(g_sup_n[0] == ((g_npt + 5) / 10 < 1 ? 1 : (g_npt + 5) / 10 > MAX_ASSET ? MAX_ASSET : (g_npt + 5) / 10), "AssetPoints=10: one per ten map points, as before 0.32");
            /* 0.18: an asset's own world, and what taking it does */
            {
                char pn[40];
                int at, nA = 0, nR = 0, here_ok = 1, ab, rb;
                cfg_supmove = 0; *(int32_t *)(t_ses + S_GAMES) = 33; sup_update(t_ses);
                at = g_sup_at[0][0];
                for (int i = 0; i < g_npt; i++) {
                    int ca = 0, cr = 0;
                    for (int a = 0; a < g_sup_n[0]; a++) ca += g_sup_at[0][a] == i;
                    for (int a = 0; a < g_sup_n[1]; a++) cr += g_sup_at[1][a] == i;
                    sup_here(g_pt[i].p, &ab, &rb);
                    here_ok &= ab == ca && rb == cr;
                    if (i == at) { nA = ca; nR = cr; }
                }
                ok(here_ok && nA >= 1 && g_sup_ix[0][0] == 0 && g_sup_ix[0][1] == 1, "sup_here: only the point an asset sits on, for every point of the map");
                snprintf(pn, sizeof pn, "%s", ms_cstr(pt_name(g_pt[at].p)));
                t_ms((MsString *)(t_ses + S_POINT), selst, pn); t_ses[S_ATTACK] = 1; t_nvar = 0; gv("@cl:sync");
                ok(var_get("cl_sup_air_base") == nA && var_get("cl_sup_arty_base") == nR, "battle vars: cl_sup_air_base / cl_sup_arty_base = the assets based on the fought world");
                orig_finish = t_finish_take; g_gs.ndead = 0;
                hk_finish(t_ses, 0); sup_update(t_ses);
                ok(*(int32_t *)(t_ses + S_GAMES) == 34 && g_gs.ndead == 0 && g_sup_n[0] == 2 && g_sup_n[1] == 2, "a lost attack on an asset's world destroys nothing");
                *(int32_t *)(t_ses + S_GAMES) = 33;
                hk_finish(t_ses, 1); sup_update(t_ses);
                ok(g_gs.ndead == nA + nR && g_sup_n[0] == 2 - nA && g_sup_n[1] == 2 - nR && g_sup_dead[0] == nA && g_sup_dead[1] == nR && g_gs.dead[0].games == 33,
                   "a won attack on an asset's world: every asset based there is destroyed, the others are not");
                { int ka, kr; sup_killed_now(34, &ka, &kr); int k2, r2; sup_killed_now(35, &k2, &r2);
                  ok(ka == nA && kr == nR && !k2 && !r2, "the map's bottom line names them for the turn after the battle only"); }
                ok(sup_reap(t_ses, "again") == 0 && g_gs.ndead == nA + nR, "asked again: nothing is destroyed twice");
                t_gar_fresh(); gar_ensure(t_ses); sup_update(t_ses);
                ok(g_gs.ndead == nA + nR && g_sup_n[0] == 2 - nA, "kept in the store (dead=<games>=<kind>=<asset>)");
                *(int32_t *)(t_ses + S_GAMES) = 60; sup_update(t_ses);
                ok(g_sup_n[0] == 2 - nA && g_sup_n[1] == 2 - nR, "destroyed for the rest of the campaign");
                *(int32_t *)(t_ses + S_GAMES) = 33; sup_update(t_ses);
                ok(g_sup_n[0] == 2 && g_sup_n[1] == 2, "an older save (the played-games count of that battle or lower): the assets are back");
                t_own(pn, 'b'); hk_finish(t_ses, 0); sup_update(t_ses);
                ok(g_gs.ndead == 0 && g_sup_n[0] == 2 && g_sup_n[1] == 2, "played on from the older save: what was destroyed after it is forgotten");
                t_gar_fresh(); gar_ensure(t_ses);
                ok(g_gs.ndead == 0, "(in the store too)");
                /* cut off: handed over by the engine after a lost battle elsewhere */
                *(int32_t *)(t_ses + S_GAMES) = 33; hk_finish(t_ses, 0);
                t_own(pn, 'a');
                ok(sup_reap(t_ses, "test") == nA + nR && g_gs.ndead == nA + nR, "a cut off world handed over after the battle: its assets are destroyed as well");
                *(int32_t *)(t_ses + S_GAMES) = 36;
                ok(sup_reap(t_ses, "test") == 0, "(only at the played-games count after the battle)");
                t_own(pn, 'b'); g_gs.ndead = 0; gar_save();
                cfg_supkill = 0; *(int32_t *)(t_ses + S_GAMES) = 33; hk_finish(t_ses, 1); sup_update(t_ses);
                ok(g_gs.ndead == 0 && g_sup_n[0] == 2 && g_sup_n[1] == 2 && g_pt[g_sup_at[0][0]].own == 'b', "AssetCapture=0: a taken world pushes its assets back as before");
                cfg_supkill = 1; t_own(pn, 'b'); memset(&g_supPre, 0, sizeof g_supPre);
                orig_finish = t_finish; cfg_supmove = 50; *(int32_t *)(t_ses + S_GAMES) = 33; sup_update(t_ses);
            }
            /* battle vars: attack and defence */
            {
                char pn[40]; snprintf(pn, sizeof pn, "%s", ms_cstr(pt_name(g_pt[g_sup_at[0][0]].p)));
                t_ms((MsString *)(t_ses + S_POINT), selst, pn); t_ses[S_ATTACK] = 1; t_nvar = 0; gv("@cl:sync");
                sup_update(t_ses); sup_of(t_find(pn), &air, &arty);
                ok(air >= 1 && var_get("cl_sup_air") == air && var_get("cl_sup_arty") == arty, "battle vars on an attack: cl_sup_air / cl_sup_arty = the assets in reach of the attacked point");
                cfg_supmove = 0; *(int32_t *)(t_ses + S_GAMES) = 0; sup_update(t_ses);
                {   /* a neighbour of an air asset's point becomes the user's: a defence there reads the asset */
                    int da = 0, dr = 0, at = g_sup_at[0][0];
                    snprintf(pn, sizeof pn, "%s", ms_cstr(pt_name(g_pt[g_sup_nb[at][0]].p)));
                    t_own(pn, 'a'); sup_update(t_ses); sup_of(t_find(pn), &da, &dr);
                    t_ms((MsString *)(t_ses + S_POINT), selst, pn); t_ses[S_ATTACK] = 0; t_nvar = 0; gv("@cl:sync");
                    ok(da >= 1 && var_get("cl_sup_air") == da && var_get("cl_sup_arty") == dr && var_get("cl_gar") == 0,
                       "battle vars on a defence: the enemy assets beside the attacked point, cl_gar still 0");
                    cfg_gar = 0; t_nvar = 0; var_set("cl_sup_air", 3); gv("@cl:sync");
                    ok(var_get("cl_sup_air") == 0 && var_get("cl_sup_arty") == 0, "Garrisons=0: cl_sup_air / cl_sup_arty read 0");
                    cfg_gar = 1;
                    {   /* 0.18: the base marks: the assets in the attack on a defence, scouted worlds on an attack */
                        int ab, rb, ha, hr, u, away = -1, d2[MAX_PTS];
                        uint8_t *up = t_find(pn);
                        for (int i = 0; i < g_npt; i++) g_pt[i].p[P_AVAIL] = 0;
                        up[P_AVAIL] = 1; sup_update(t_ses);
                        sup_here(g_pt[at].p, &ha, &hr);
                        cfg_supdef = 1; sup_base(g_pt[at].p, 0, &ab, &rb);
                        ok(g_sup_def && ha >= 1 && ab == ha && rb == hr, "a defence: the base of an asset in reach of the attacked world is marked, scouted or not");
                        cfg_supdef = 2; sup_base(g_pt[at].p, 0, &ab, &rb); u = ab + rb; sup_base(g_pt[at].p, 1, &ab, &rb);
                        ok(!u && ab == ha && rb == hr, "AssetBasesDefence=2: only when that world is scouted");
                        cfg_supdef = 0; sup_base(g_pt[at].p, 1, &ab, &rb);
                        ok(!ab && !rb, "AssetBasesDefence=0: no base marks on a defence");
                        cfg_supdef = 1;
                        sup_dist((int)((size_t)(up - g_pt[0].p) / P_SIZE), d2);
                        for (int k = 0; k < 2; k++) for (int a = 0; a < g_sup_n[k]; a++) if (d2[g_sup_at[k][a]] > cfg_suprange) away = g_sup_at[k][a];
                        if (away >= 0) sup_base(g_pt[away].p, 1, &ab, &rb);
                        ok(away >= 0 && !ab && !rb, "a defence: an asset out of reach of the attacked world is not marked, scouted or not");
                        up[P_AVAIL] = 0; sup_update(t_ses); sup_base(g_pt[at].p, 1, &ab, &rb);
                        ok(!ab && !rb, "a defence with no attacked world found: no base marks");
                        t_ses[S_ATTACK] = 1; sup_update(t_ses);
                        cfg_supbase = 2; sup_base(g_pt[at].p, 0, &ab, &rb); u = ab + rb; sup_base(g_pt[at].p, 1, &ab, &rb);
                        ok(!g_sup_def && !u && ab == ha && rb == hr, "an attack, AssetBases=2: the base mark on scouted worlds only");
                        cfg_supbase = 1; sup_base(g_pt[at].p, 0, &ab, &rb);
                        ok(ab == ha && rb == hr, "AssetBases=1: on every enemy world");
                        cfg_supbase = 0; sup_base(g_pt[at].p, 1, &ab, &rb);
                        ok(!ab && !rb, "AssetBases=0: never");
                        cfg_supbase = 2;
                    }
                }
                cfg_supmove = 50;
            }
            t_normal_map(); t_ses[S_ATTACK] = 1; t_relink(t_ses); t_gar_fresh(); gar_ensure(t_ses);
            *(int32_t *)(t_ses + S_GAMES) = 8;
            t_ms((MsString *)(t_ses + S_POINT), selst, "point_2_2");
            {   /* a battle's session: no resolved links, no columns -> the same places from the neighbour names / lane list */
                int was[2][MAX_ASSET], wn[2], cols[MAX_PTS], same = 1, same2 = 1, src1, named1, src2;
                MsString *ends[MAX_PTS];
                sup_update(t_ses);
                for (int k = 0; k < 2; k++) { wn[k] = g_sup_n[k]; for (int a = 0; a < wn[k]; a++) was[k][a] = g_sup_at[k][a]; }
                ok(g_sup_src == 0 && !g_pt_named && wn[0] >= 1 && wn[1] >= 1, "support assets on the map: the session's own links and columns");
                for (int i = 0; i < t_nmap; i++) {
                    cols[i] = *(int32_t *)(t_map[i] + P_COL); *(int32_t *)(t_map[i] + P_COL) = 0;
                    *(uint8_t ***)(t_map[i] + P_ADJ) = NULL; *(uint8_t ***)(t_map[i] + P_ADJ + 8) = NULL; *(uint8_t ***)(t_map[i] + P_ADJ + 16) = NULL;
                }
                sup_update(t_ses); src1 = g_sup_src; named1 = g_pt_named;
                for (int k = 0; k < 2; k++) { same &= wn[k] == g_sup_n[k]; for (int a = 0; a < wn[k] && same; a++) same &= was[k][a] == g_sup_at[k][a]; }
                ok(same && src1 == 1 && named1, "a battle's session (no links, no columns): the assets sit where the map showed them, by the neighbour names");
                int nl0 = cfg_nlane[1], nl = 0;             /* a lane list of exactly these links */
                for (int i = 0; i < g_npt; i++)
                    for (int k = 0; k < g_sup_nn[i]; k++) {
                        int j = g_sup_nb[i][k];
                        if (j <= i || nl >= MAX_LANES) continue;
                        snprintf(cfg_lane[1][nl].a, sizeof cfg_lane[1][nl].a, "%s", ms_cstr(pt_name(g_pt[i].p)));
                        snprintf(cfg_lane[1][nl].b, sizeof cfg_lane[1][nl].b, "%s", ms_cstr(pt_name(g_pt[j].p))); nl++;
                    }
                cfg_nlane[1] = nl;
                for (int i = 0; i < t_nmap; i++) { MsString **v = (MsString **)(t_map[i] + P_ADJN); ends[i] = v[1]; v[1] = v[0]; }
                sup_update(t_ses); src2 = g_sup_src; cfg_nlane[1] = nl0;
                for (int k = 0; k < 2; k++) { same2 &= wn[k] == g_sup_n[k]; for (int a = 0; a < wn[k] && same2; a++) same2 &= was[k][a] == g_sup_at[k][a]; }
                ok(same2 && src2 == 2, "the same with no neighbour names either: by the campaign's lane list");
                for (int i = 0; i < t_nmap; i++) { MsString **v = (MsString **)(t_map[i] + P_ADJN); v[1] = ends[i]; *(int32_t *)(t_map[i] + P_COL) = cols[i]; }
                t_relink(t_ses); sup_update(t_ses);
                ok(g_sup_src == 0 && !g_pt_named, "links and columns back: the session's own are used again");
            }
        }
        {
            static char mst2[64];
            t_ms((MsString *)(t_find("point_5_1") + P_MAP), mst2, "another_map"); t_gar_fresh(); gar_ensure(t_ses);
            memset(t_find("point_5_1") + P_MAP, 0, sizeof(MsString)); t_gar_fresh(); gar_ensure(t_ses);
            g_gs.nrl = 1; memset(&g_gs.rl[0], 0, sizeof g_gs.rl[0]); strcpy(g_gs.rl[0].pt, "point_3_1"); strcpy(g_gs.rl[0].e, "relic_a"); g_gs.rl[0].games = 1; g_gs.rl[0].given = 1;
            g_gs.bank = 2; int nsc1 = g_gs.nsc, s1 = gar_save();
            t_ms((MsString *)(t_find("point_5_1") + P_MAP), mst2, "another_map"); t_gar_fresh(); gar_ensure(t_ses);
            char file2[MAX_PATH]; strcpy(file2, g_gs.file); if (strcmp(file2, file1)) DeleteFileA(file2);      /* left by a run that failed */
            t_gar_fresh(); gar_ensure(t_ses);
            ok(s1 && nsc1 > 0 && strcmp(file2, file1) && g_gs.key != key && !g_gs.nsc && !g_gs.nrl && !g_gs.bank && g_gs.turn == -1, "0.35: another campaign of the same name and armies starts empty, in a file of its own");
            int sc2 = gar_scout(t_ses, t_find("point_2_1")) == 1;
            t_gar_fresh(); gar_ensure(t_ses); sc2 &= !strcmp(g_gs.file, file2) && g_gs.nsc == 1;
            memset(t_find("point_5_1") + P_MAP, 0, sizeof(MsString)); t_gar_fresh(); gar_ensure(t_ses);
            ok(sc2 && g_gs.key == key && !strcmp(g_gs.file, file1) && g_gs.nsc == nsc1 && g_gs.nrl == 1 && g_gs.bank == 2, "0.35: the first campaign still has its scouted worlds, relic and bank after the other one was played");
            DeleteFileA(file1); t_ms((MsString *)(t_find("point_5_1") + P_MAP), mst2, "another_map"); t_gar_fresh(); gar_ensure(t_ses);
            ok(!strcmp(g_gs.file, file2) && g_gs.nsc == 1, "0.35: a campaign with a file of its own keeps it when the plain one is gone");
            DeleteFileA(file2); memset(t_find("point_5_1") + P_MAP, 0, sizeof(MsString)); t_gar_fresh(); gar_ensure(t_ses);
            {   /* a store that cannot be read is not taken for an empty one */
                g_gs.bank = 3; g_gs.nrl = 0; int w = gar_save();
                HANDLE h = CreateFileA(g_gs.file, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
                t_gar_fresh(); gar_ensure(t_ses);
                int l1 = h != INVALID_HANDLE_VALUE && g_gs.locked && !g_gs.bank;
                CloseHandle(h);
                int l2 = !gar_save();
                hk_avail(t_ses); gar_ensure(t_ses);
                ok(w && l1 && l2 && !g_gs.locked && g_gs.bank == 3, "0.35: a store file that is locked for a moment is not written over; read at the next campaign load");
            }
            {   /* the plain file is another campaign's and locked while its key is asked for */
                int good = 1, moved = 0, lg = cfg_log; cfg_log = 0;     /* which line is logged depends on the timing */
                for (int ms = 0; ms <= 420; ms += 60) {
                    t_gar_fresh(); gar_ensure(t_ses); g_gs.bank = 7; good &= gar_save();
                    t_ms((MsString *)(t_find("point_5_1") + P_MAP), mst2, "another_map");
                    HANDLE th = CreateThread(NULL, 0, t_hold, (void *)(intptr_t)ms, 0, NULL); while (ms && !t_held) Sleep(1);
                    t_gar_fresh(); gar_ensure(t_ses); int other = strcmp(g_gs.file, file1) != 0; g_gs.bank = 1; gar_save();
                    WaitForSingleObject(th, 5000); CloseHandle(th); t_held = 0;
                    if (other) { moved++; DeleteFileA(g_gs.file); }
                    memset(t_find("point_5_1") + P_MAP, 0, sizeof(MsString)); t_gar_fresh(); gar_ensure(t_ses); good &= g_gs.bank == 7;
                }
                cfg_log = lg;
                ok(good && moved >= 4, "0.35: the same while something else holds that file for 0 to 420 ms: the first campaign's file is never written over");
                g_gs.bank = 3; gar_save();
            }
            {   /* the host server's copy reads the game's store and never writes it */
                char d[MAX_PATH]; int ro = 9, ro2 = 9, ro3 = 9, ro4 = 9, g1, g2, g3, g4;
                gar_dir_from("C:\\L D\\payload\\abcd1234\\gem_campaignlink", d, sizeof d, &ro); g1 = !strcmp(d, "C:\\L D\\garrisons") && !ro;
                gar_dir_from("C:\\L D\\payload\\abcd1234\\server\\gem_campaignlink", d, sizeof d, &ro2); g2 = !strcmp(d, "C:\\L D\\garrisons") && ro2 == 1;
                gar_dir_from("D:\\x\\y\\gem_campaignlink", d, sizeof d, &ro3); g3 = !strcmp(d, "D:\\x\\y\\garrisons") && !ro3;
                gar_dir_from("D:\\x\\server\\gem_campaignlink", d, sizeof d, &ro4); g4 = !strcmp(d, "D:\\x\\server\\garrisons") && !ro4;
                ok(g1 && g2 && g3 && g4, "0.35: the store folder: beside payload, the same for the host server's copy (read only), else beside the dll");
                g_garRo = 1; t_gar_fresh(); gar_ensure(t_ses); int r1 = g_gs.bank == 3; g_gs.bank = 50; int r2 = gar_save();
                g_garRo = 0; t_gar_fresh(); gar_ensure(t_ses);
                ok(r1 && r2 && g_gs.bank == 3, "0.35: read only: the store is read, a save leaves the file as it is");
            }
        }
        g_garDir[0] = 0; t_gar_fresh(); gar_ensure(t_ses);
        ok(!g_gs.file[0] && gar_scout(t_ses, t_find("point_2_1")) == 1 && gar_scouted("point_2_1", 9), "no store folder: scouting still works for this run");
        DeleteFileA(file1); snprintf(tmp, sizeof tmp, "%s.tmp", file1); DeleteFileA(tmp);
        { char *sl = strrchr(file1, '\\'); if (sl) { *sl = 0; RemoveDirectoryA(file1); } }
        /* ini numbers */
        {
            int w[5] = { -1, -1, -1, -1, -1 };
            ok(parse_ints(" 30, 45,25 ", w, 3) == 3 && w[0] == 30 && w[1] == 45 && w[2] == 25 && parse_ints("1,x", w, 3) == 1 && parse_ints("", w, 3) == 0 && parse_ints("-4", w, 1) == 1 && w[0] == 0,
               "ini number lists");
        }
    }
    /* 0.5: the map layout by the game window, the garrison symbols */
    {
        cfg_layout = 0; cfg_lay_m[0] = 1890; cfg_lay_m[1] = 1060; cfg_lay_l[0] = 2500; cfg_lay_l[1] = 1390;
        ok(lay_pick(2560, 1440) == 2 && lay_pick(1920, 1080) == 1 && lay_pick(1920, 1040) == 0 && lay_pick(1600, 900) == 0 && lay_pick(0, 0) == 0
           && lay_pick(1889,1080) == 0 && lay_pick(1890,1060) == 1 && lay_pick(2499,1440) == 1 && lay_pick(2500,1390) == 2
           && lay_pick(3440, 1440) == 2 && lay_pick(2560, 1380) == 1 && lay_pick(3840, 2160) == 2,
           "map layout: large from 2500 x 1390, medium from 1890 x 1060, else the game's own (no window = the game's own)");
        cfg_layout = 1; int f1 = lay_pick(3840, 2160); cfg_layout = 3; int f3 = lay_pick(800, 600); cfg_layout = 2; int f2 = lay_pick(0, 0);
        ok(f1 == 0 && f2 == 1 && f3 == 2, "MapLayout=1 / 2 / 3: that layout whatever the window");
        /* the hook: only the map's own layout name is touched; the test process has no window and no picture check */
        o_layAssign = t_assign; cfg_enabled = 1; cfg_mapui = 1; g_texExists = NULL; g_lay_logs = 99;
        cfg_layout = 0; t_lay_calls = 0;
        void *r0 = hk_lay_assign(NULL, LAY_DEFAULT, strlen(LAY_DEFAULT));
        ok(r0 == (void *)0x77 && t_lay_calls == 1 && !strcmp(t_lay_got, LAY_DEFAULT), "layout hook, no window: the game's own DynamicCampaignMap.xml");
        cfg_layout = 3; hk_lay_assign(NULL, LAY_DEFAULT, strlen(LAY_DEFAULT));
        int l3 = !strcmp(t_lay_got, "/interface/layout/views/DynamicCampaignMaL.xml");
        cfg_layout = 2; hk_lay_assign(NULL, LAY_DEFAULT, strlen(LAY_DEFAULT));
        int l2 = !strcmp(t_lay_got, "/interface/layout/views/DynamicCampaignMaM.xml");
        ok(l3 && l2 && strlen(t_lay_got) == 0x2E, "layout hook, MapLayout=3 / 2: DynamicCampaignMaL.xml / DynamicCampaignMaM.xml, the same length");
        hk_lay_assign(NULL, "/interface/layout/views/DynamicCampaignMapPoint.xml", 51);
        int other = !strcmp(t_lay_got, "/interface/layout/views/DynamicCampaignMapPoint.xml");
        hk_lay_assign(NULL, "/interface/layout/views/DynamicCampaignMap.xmlx", 46);
        ok(other && !strcmp(t_lay_got, "/interface/layout/views/DynamicCampaignMaM.xml"), "layout hook: any other path is handed on untouched");
        cfg_mapui = 0; hk_lay_assign(NULL, LAY_DEFAULT, strlen(LAY_DEFAULT));
        int off1 = !strcmp(t_lay_got, LAY_DEFAULT);
        cfg_mapui = 1; cfg_enabled = 0; hk_lay_assign(NULL, LAY_DEFAULT, strlen(LAY_DEFAULT));
        ok(off1 && !strcmp(t_lay_got, LAY_DEFAULT), "layout hook: MapUI=0 or Enabled=0 = the game's own layout");
        cfg_enabled = 1; cfg_layout = 0; g_lay_logs = 0; g_lay_now = -1;
        /* symbols */
        ok(t_sym("p_inf_r_2|s_at_r||", 1, 2, 2, 1, 1, 1, 0, 0, 'r') && t_sym("p_arm_g_3||a_air|a_offmap", 2, 0, 3, 1, 1, 0, 1, 1, 'g')
           && t_sym("p_inf_r_1|s_arm_r|a_air|", 1, 1, 1, 1, 1, 1, 2, 0, 'r') && t_sym("p_arm_r_1|s_art_r||a_offmap", 2, 3, 1, 1, 1, 1, 0, 1, 'r')
           && t_sym("p_inf_g_3|s_aa_g||", 1, 4, 3, 1, 1, 1, 0, 0, 'g'),
           "symbols of a scouted garrison: primary with its strength, secondary, air / artillery in reach, the enemy's colour");
        ok(t_sym("p_unknown_r|||", 1, 2, 2, 1, 0, 1, 1, 1, 'r') && t_sym("|||", 1, 2, 2, 1, 0, 0, 1, 1, 'r'),
           "not scouted: \"?\" on a point that can be attacked, nothing on the others (and never its support)");
        ok(t_sym("|||", 1, 2, 2, 0, 1, 1, 1, 1, 'r') && t_sym("p_inf_r_1|||", 1, 0, 0, 1, 1, 1, 0, 0, 'r') && t_sym("p_arm_r_3|||", 2, 9, 7, 1, 1, 1, 0, 0, 'r')
           && t_sym("|||", 0, 0, 2, 1, 1, 1, 0, 0, 'r'),
           "the user's own points get nothing; out-of-range forces and strengths are clamped or left out");
        {   /* every symbol name the rule can give fits its buffer and the picture path */
            int fits = 1;
            for (int pr = 1; pr <= 3; pr++) for (int se = 0; se <= 4; se++) for (int st = 1; st <= 3; st++) {
                Gar g = { 1, pr, se, st }; char out[4][SYM_LEN];
                sym_pick(&g, 1, 1, 1, 1, 1, 0, 0, 'r', out);
                for (int k = 0; k < 4; k++) fits &= strlen(out[k]) < SYM_LEN - 1 && strlen(SYM_DIR "nato/") + strlen(out[k]) < 150;
                sym_pick(&g, 1, 1, 1, 1, 1, 1, 1, 'r', out);
                for (int k = 0; k < 4; k++) fits &= strlen(out[k]) < SYM_LEN - 1 && strlen(SYM_DIR "nato/") + strlen(out[k]) < 150;
            }
            ok(fits && sizeof(GPath) == 0x28, "symbol names fit; an engine path is 0x28 bytes");
        }
        {   /* 0.11: hints */
            static char tp[3][4][TIP_LEN];
            Gar g1 = { 2, 1, 3, 3 }, g2 = { 5, 2, 0, 1 }, g3 = { 0, 1, 0, 2 };
            tip_pick(&g1, 1, 0, 0, 0, 0, 1, 1, tp[0]); tip_pick(&g1, 1, 1, 1, 1, 1, 1, 0, tp[1]);
            ok(!tp[0][0][0] && !strcmp(tp[0][2], TIP_AIR_BASE) && !strcmp(tp[0][3], TIP_ARTY_BASE) && !strcmp(tp[1][2], TIP_AIR_BASE) && !strcmp(tp[1][3], TIP_ARTY),
               "0.18 hints: an asset's own world says how to destroy it, scouted or not; a world only in reach keeps the warning");
            ok(t_symb("||a_air_base|a_offmap_base", 1, 0, 0, 0, 0, 1, 1) && t_symb("p_unknown_r||a_air_base|", 1, 0, 1, 0, 0, 1, 0)
               && t_symb("p_inf_r_2||a_air_base|a_offmap", 1, 1, 1, 1, 1, 1, 0) && t_symb("p_inf_r_2||a_air|a_offmap_base", 1, 1, 1, 1, 1, 0, 1)
               && t_symb("|||", 0, 1, 1, 1, 1, 1, 1) && t_symb("|||", 1, 0, 0, 1, 1, 0, 0),
               "0.18 symbols: the base mark on an asset's own world, scouted or not; in reach only: the old mark, on scouted worlds");
            ok(link_kind("p_inf_r_2", "a_air") == 1 && link_kind("p_unknown_r", "a_offmap_base") == 1 && link_kind("", "a_air_base") == 2
               && link_kind("p_inf_r_2", "") == 0 && link_kind("", "") == 0,
               "0.22 links: a support symbol to the regiment's symbol, to its world when no regiment symbol shows, none without it");
            {
                char sc[3][96];
                scouts_text(1, 3, sc[0], sizeof sc[0]); scouts_text(1, 0, sc[1], sizeof sc[1]); scouts_text(0, 3, sc[2], sizeof sc[2]);
                ok(!strcmp(sc[0], "Scouts left: 3") && !strcmp(sc[1], "Scouts left: 0") && !sc[2][0],
                   "0.23 scout counter: the scouts left on an attack turn, 0 shown too, nothing on a defence or with scouting off");
            }
            tip_pick(&g1, 1, 1, 1, 1, 1, 0, 0, tp[0]); tip_pick(&g2, 1, 1, 1, 0, 0, 0, 0, tp[1]); tip_pick(&g3, 1, 1, 1, 0, 0, 0, 0, tp[2]);
            ok(!strcmp(tp[0][0], "Moebian 6th: Infantry Regiment with Artillery Support") && !strcmp(tp[0][1], "Secondary force: Artillery") && tp[0][2][0] && tp[0][3][0]
               && !strcmp(tp[1][0], "Death Korps of Krieg: Armoured Company") && !tp[1][1][0] && !tp[1][2][0] && !strcmp(tp[2][0], "Infantry Battalion"),
               "hints: the unit by its size mark (I company, II battalion, III regiment) with its support, no regiment = the unit alone");
            char d0[96], f0[200], u0[200], gt[TIP_LEN];
            Gar g4 = { 1, 2, 4, 2 }, g5 = { 3, 1, 1, 9 };
            gar_parts(&g1, d0, sizeof d0, f0, sizeof f0); gar_unit(&g4, u0, sizeof u0); gar_text(&g5, gt, sizeof gt);
            ok(!strcmp(d0, "Moebian 6th") && !strcmp(f0, "Infantry, Artillery") && !strcmp(u0, "Armoured Battalion with Anti-Air Support")
               && !strcmp(gt, "Cadian Shock Troops: Infantry Regiment with Armour Support"), "garrison text: unit, support, every word with a capital");
            Gar gm = { 6, 3, 3, 2 }, gn = { 1, 3, 1, 1 }; char um[200], fm[200], un[200];
            gar_unit(&gm, um, sizeof um); gar_parts(&gm, d0, sizeof d0, fm, sizeof fm); gar_unit(&gn, un, sizeof un);
            ok(t_sym("p_mech_r_2|s_art_r||", 3, 3, 2, 1, 1, 1, 0, 0, 'r') && t_sym("p_mech_g_3|s_arm_g||", 3, 1, 3, 1, 1, 1, 0, 0, 'g')
               && !strcmp(um, "Mechanized Battalion with Artillery Support") && !strcmp(fm, "Mechanized, Artillery")
               && !strcmp(un, "Mechanized Company with Armour Support"), "0.16: a mechanised force has its own symbol and names");
            Gar ga = { 4, 4, 6, 2 }, gb = { 3, 1, 5, 3 }; char ua[200], ub[200], fa[200];
            gar_unit(&ga, ua, sizeof ua); gar_unit(&gb, ub, sizeof ub); gar_parts(&ga, d0, sizeof d0, fa, sizeof fa);
            ok(t_sym("p_airaslt_r_2|s_lveh_r||", 4, 6, 2, 1, 1, 1, 0, 0, 'r') && t_sym("p_inf_g_3|s_airaslt_g||", 1, 5, 3, 1, 1, 1, 0, 0, 'g')
               && !strcmp(ua, "Air Assault Battalion with Light Vehicle Support") && !strcmp(ub, "Infantry Regiment with Air Assault Support")
               && !strcmp(fa, "Air Assault, Light vehicles"), "0.17: air assault and light vehicles have their own symbols and names");
        }
    }
    /* 0.7: world types, names, planet pictures, warp storms */
    printf("worlds\n");
    {
        static char wst[4][64];
        char tmp[MAX_PATH], file1[MAX_PATH], sig[8], sig2[8];
        world_defaults(); cfg_storm = 0; cfg_enabled = 1; cfg_log = 0;
        parse_wtypes(" agri:8, forge:6 ,hive:5, nocolon, :3, x-y:4, big:9999, neg:-2");
        ok(cfg_nwt == 5 && !strcmp(cfg_wt[0].type, "agri") && cfg_wt[0].supply == 8 && !strcmp(cfg_wt[2].type, "hive") && cfg_wt[2].supply == 5
           && cfg_wt[3].supply == MAX_PTS && !strcmp(cfg_wt[4].type, "neg") && cfg_wt[4].supply == 0, "Types=: type:maps pairs, odd entries left out, numbers clamped");
        world_defaults(); cfg_storm = 0; parse_wtypes("agri:8, forge:6, hive:5");
        parse_wnames("agri", " Verdance, Saint Orla ,Tessaly,, verdance, A name far too long for any world, Bad=Name");
        parse_wnames("moon", "Luna");
        ok(cfg_wt[0].nname == 3 && !strcmp(cfg_wt[0].name[1], "Saint Orla") && !strcmp(cfg_wt[0].name[2], "Tessaly") && cfg_nwt == 3,
           "Names_<type>=: split at commas, blanks inside a name kept; doubles, long names, '=', unknown types left out");
        parse_wgroups(1, T_SYS);
        parse_wgroups(2, "hq_a, point_1_1 | | point_1_1 point_2_1|hq_b |");
        ok(cfg_nwm[1] == 17 && cfg_ngrp[1] == 7 && cfg_wm[1][0].g == 0 && cfg_wm[1][3].g == 1 && cfg_wm[1][16].g == 6
           && cfg_nwm[2] == 4 && cfg_ngrp[2] == 3 && cfg_wm[2][2].g == 1 && !strcmp(cfg_wm[2][2].pt, "point_2_1") && cfg_wm[2][3].g == 2,
           "system lists: split at '|'; empty systems and doubled points left out");
        parse_wgroups(2, "");
        {
            int size[7] = { 1, 3, 3, 3, 3, 3, 1 }, type[MAX_WGRP], good = 1, ns = 0;
            static char seen[64][8];
            for (uint64_t sd = 1; sd <= 60; sd++) {
                int cnt[MAX_WTYPE] = { 0 }; char sg[8];
                good &= wg_roll(size, 7, sd * 7919, type) > 0;
                for (int g = 0; g < 7; g++) { cnt[type[g]] += size[g]; sg[g] = (char)('0' + type[g]); }
                sg[7] = 0;
                good &= cnt[0] <= 8 && cnt[1] <= 6 && cnt[2] <= 5 && cnt[0] && cnt[1] && cnt[2];
                int k = 0;
                while (k < ns && strcmp(seen[k], sg)) k++;
                if (k == ns) strcpy(seen[ns++], sg);
            }
            ok(good && ns >= 10, "a type per system: never more worlds than maps, every type on the map, many layouts from 60 seeds");
            cfg_wt[0].supply = 3; cfg_wt[1].supply = 3; cfg_wt[2].supply = 3;
            int none = wg_roll(size, 7, 5, type);
            cfg_wt[0].supply = 17; cfg_wt[1].supply = 0; cfg_wt[2].supply = 0;
            int one = wg_roll(size, 7, 5, type), allagri = 1;
            for (int g = 0; g < 7; g++) allagri &= type[g] == 0;
            cfg_wt[0].supply = 8; cfg_wt[1].supply = 6; cfg_wt[2].supply = 5;
            ok(!none && one && allagri, "too few maps for the worlds: no layout; one type with maps: every world that type");
        }
        /* the shuffle at the generator's deal call */
        t_ms((MsString *)(t_ses + S_NAME), wst[0], "Worlds Test");
        t_ms((MsString *)(t_ses + S_ARMY + NAME_STR), wst[1], "sm");
        t_ms((MsString *)(t_ses + S_ENEMY + NAME_STR), wst[2], "tg");
        t_normal_map(); t_land("agri"); t_ses[S_ATTACK] = 1; *(int32_t *)(t_ses + S_GAMES) = 0;
        f_nameCtor = t_nameCtor; f_nameAssign = t_nameAssign; f_nameDtor = t_nameDtor; orig_deal = t_deal;
        g_seed_fix = 12345; cfg_shuffle = 1; t_nctor = t_ndtor = t_nassign = t_deals = 0;
        hk_deal(t_ses);
        int sok = t_shuffle_ok(sig);
        ok(sok && t_deals == 1 && t_deal_other > 0 && t_nctor == t_deal_other && t_nassign == t_nctor && t_ndtor == t_nctor,
           "new campaign: one world type per system, written with the engine's name functions before the maps are dealt");
        {
            int kinds = 0;
            for (uint64_t sd = 2; sd < 12; sd++) { t_land("agri"); g_seed_fix = sd * 1000003; hk_deal(t_ses); sok &= t_shuffle_ok(sig2); kinds += strcmp(sig, sig2) != 0; }
            ok(sok && kinds > 0, "other seeds: other layouts, each of them valid");
            t_land("agri"); cfg_shuffle = 0; t_deals = 0; hk_deal(t_ses);
            int off = t_deals == 1 && t_deal_other == 0;
            cfg_shuffle = 1; cfg_enabled = 0; hk_deal(t_ses); off &= t_deals == 2 && t_deal_other == 0; cfg_enabled = 1;
            ok(off, "Shuffle=0 or Enabled=0: the dealer runs on the types as they are");
            parse_wgroups(1, "hq_a | point_1_1 point_2_1 | hq_b"); t_deals = 0; hk_deal(t_ses);
            ok(t_deals == 1 && t_deal_other == 0, "no system list with exactly the campaign's points: nothing is changed");
            parse_wgroups(1, T_SYS); g_seed_fix = 12345; hk_deal(t_ses); t_shuffle_ok(sig2);
            ok(!strcmp(sig, sig2), "(the same seed gives the same layout)");
        }
        /* the chart's planet picture */
        {
            static __attribute__((aligned(16))) uint8_t wdg[0x400];
            const char *tx = PT_PRE "ammodepot_ig", *hq = "/interface/pages/main/dynamic_campaign/hq_ig";
            char want[200], keep[16];
            uint8_t *p31 = t_find("point_3_1");
            strcpy(keep, t_land_of("point_3_1"));
            o_ptAssign = t_pt_assign; O_W_POINT = 0x1F8; g_artCheck = t_art; g_nwart = 0; t_art_has = 1; cfg_planets = 1;
            *(uint8_t **)(wdg + 0x1F8) = p31;
            snprintf(want, sizeof want, "/interface/pages/main/dynamic_campaign/sector/world/%s/map_point_ammodepot_ig", keep);
            void *r = hk_pt_assign(NULL, tx, strlen(tx), wdg);
            ok(r == (void *)0x99 && !strcmp(t_pt_got, want) && keep[0], "planet picture: sector/world/<the world's type>/map_point_<reward>_<army>");
            {
                Brief b;
                int old = *(int32_t *)(p31+P_RISK);
                *(int32_t *)(p31+P_RISK) = 2;
                brief_set(&b,p31,"Lucane Gate",bdg_of(wdg),"Moebian 6th","Regiment","Air","Arty","Fortified");
                ok(!strcmp(b.planet,keep) && !strcmp(b.risk,"skulls2") && !strcmp(b.prize,"Forge") &&
                   !strcmp(b.world,"Lucane Gate") && !strcmp(b.force,"Regiment") && !strcmp(b.support2,"Arty"),
                   "map briefing: selected world, risk, reward, force and support rows");
                *(int32_t *)(p31+P_RISK) = 3;
                brief_set(&b,p31,NULL,"","Unknown","","","","");
                ok(!*b.world && !*b.risk && !*b.badge && !*b.prize && !*b.force && !*b.cond &&
                   !*b.support && !*b.support2 && !strcmp(b.unit,"Unknown"), "map briefing: no stale scouting or reward data");
                *(int32_t *)(p31+P_RISK) = old;
            }
            int b1 = !strcmp(bdg_of(wdg), "ammodepot_ig") && !bdg_of(wdg + 8)[0];
            hk_pt_assign(NULL, hq, strlen(hq), wdg); int hqsame = !strcmp(t_pt_got, hq);
            int b2 = !bdg_of(wdg)[0];
            { const char *no = PT_PRE "none_ig", *odd = PT_PRE "Ammo depot"; hk_pt_assign(NULL, no, strlen(no), wdg); b2 &= !bdg_of(wdg)[0] && g_nbdg == 1;
              hk_pt_assign(NULL, odd, strlen(odd), wdg); b2 &= !bdg_of(wdg)[0]; }
            ok(b1 && b2, "0.8 reward badge: <reward>_<army> of the widget's picture; none for a headquarters, the user's own world, an odd name");
            hk_pt_assign(NULL, tx, strlen(tx), NULL); int now = !strcmp(t_pt_got, tx);
            cfg_planets = 0; hk_pt_assign(NULL, tx, strlen(tx), wdg); int offp = !strcmp(t_pt_got, tx); cfg_planets = 1;
            ms_set((MsString *)(p31 + P_LAND + NAME_STR), "de sert"); hk_pt_assign(NULL, tx, strlen(tx), wdg); int odd = !strcmp(t_pt_got, tx);
            ok(hqsame && now && offp && odd, "a headquarters picture, no widget, Planets=0, an odd type word: the game's own path");
            g_nwart = 0; t_art_has = 0; ms_set((MsString *)(p31 + P_LAND + NAME_STR), "moon");
            hk_pt_assign(NULL, tx, strlen(tx), wdg); hk_pt_assign(NULL, tx, strlen(tx), wdg);
            ok(!strcmp(t_pt_got, tx) && g_nwart == 1, "a world type the mod has no pictures for: the game's own path (the mod is asked once)");
            ms_set((MsString *)(p31 + P_LAND + NAME_STR), keep); g_nwart = 0; t_art_has = 1;
        }
        /* names */
        {
            char first[TM][WN_LEN], nb[64], bw[64];
            int distinct = 1, bytype = 1, same = 1, nfall = 0, w = -1;
            cfg_names = 1;
            parse_wnames("agri", "Aa, Ab, Ac, Ad, Ae, Af, Ag, Ah"); parse_wnames("forge", "Fa, Fb, Fc, Fd, Fe, Ff"); parse_wnames("hive", "Ha, Hb, Hc, Hd, He");
            GetTempPathA(MAX_PATH, tmp); snprintf(g_garDir, sizeof g_garDir, "%.200scl_test_worlds", tmp);
            t_gar_fresh(); gar_ensure(t_ses); strcpy(file1, g_gs.file); DeleteFileA(file1); t_gar_fresh(); gar_ensure(t_ses);
            int made = wn_ensure(t_ses);
            for (int i = 0; i < t_nmap; i++) {
                const char *pn = ms_cstr(pt_name(t_map[i]));
                strcpy(first[i], t_wn(pn));
                bytype &= first[i][0] && toupper((unsigned char)t_land_of(pn)[0]) == first[i][0];
                for (int j = 0; j < i; j++) distinct &= strcmp(first[i], first[j]) != 0;
            }
            ok(made == 17 && g_gs.nwn == 17 && distinct && bytype && wn_ensure(t_ses) == 0, "17 world names: each from the pool of its world's type, no name twice, drawn once");
            t_gar_fresh(); gar_ensure(t_ses);
            int loaded = g_gs.nwn == 17;
            parse_wnames("agri", "Xa, Xb, Xc, Xd, Xe, Xf, Xg, Xh"); parse_wnames("forge", "Ya, Yb, Yc, Yd, Ye, Yf"); parse_wnames("hive", "Za, Zb, Zc, Zd, Ze");
            int again = wn_ensure(t_ses);
            for (int i = 0; i < t_nmap; i++) same &= !strcmp(first[i], t_wn(ms_cstr(pt_name(t_map[i]))));
            ok(loaded && !again && same, "the names come back from the store file and stay when the ini's pools change");
            DeleteFileA(file1);
            parse_wnames("agri", "Aa, Ab, Ac, Ad, Ae, Af, Ag, Ah"); parse_wnames("forge", "Fa, Fb, Fc, Fd, Fe, Ff"); parse_wnames("hive", "Ha, Hb, Hc, Hd, He");
            t_gar_fresh(); gar_ensure(t_ses); wn_ensure(t_ses); same = 1;
            for (int i = 0; i < t_nmap; i++) same &= !strcmp(first[i], t_wn(ms_cstr(pt_name(t_map[i]))));
            ok(same, "without the store file the same names are drawn again (campaign key + point name)");
            DeleteFileA(file1); parse_wnames("agri", "Aa, Ab"); parse_wnames("forge", "Fa"); parse_wnames("hive", "Ha");
            t_gar_fresh(); gar_ensure(t_ses); made = wn_ensure(t_ses); distinct = 1;
            for (int i = 0; i < t_nmap; i++) {
                const char *a = t_wn(ms_cstr(pt_name(t_map[i])));
                nfall += !strncmp(a, "World ", 6) || !strncmp(a, "hq_", 3);
                distinct &= a[0] != 0;
                for (int j = 0; j < i; j++) distinct &= strcmp(a, t_wn(ms_cstr(pt_name(t_map[j])))) != 0;
            }
            ok(made == 17 && distinct && nfall == 13, "pools used up: names of the other pools, then the point's own number; never a name twice");
            DeleteFileA(file1);
            parse_wnames("agri", "Aa, Ab, Ac, Ad, Ae, Af, Ag, Ah"); parse_wnames("forge", "Fa, Fb, Fc, Fd, Fe, Ff"); parse_wnames("hive", "Ha, Hb, Hc, Hd, He");
            t_gar_fresh(); gar_ensure(t_ses); wn_ensure(t_ses);
            t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_3_1");
            int l1 = cl_world_name(t_ses, "point_3_1", nb, sizeof nb), e1 = l1 > 0 && !strcmp(nb, t_wn("point_3_1"));
            e1 &= cl_world_name(t_ses, NULL, nb, sizeof nb) == l1 && !strcmp(nb, t_wn("point_3_1"));
            e1 &= cl_world_name(t_ses, "point_9_9", nb, sizeof nb) == 0 && !nb[0];
            e1 &= cl_world_name(t_ses, "point_3_1", nb, 2) == 1 && nb[0] == t_wn("point_3_1")[0];
            cfg_names = 0; e1 &= cl_world_name(t_ses, "point_3_1", nb, sizeof nb) == 0; cfg_names = 1;
            ok(e1, "cl_world_name: a point's name, the selected point's; nothing for an unknown point or with Names=0");
            {   /* 0.26: shown names from one list per world type (line i = name i of the ini pool), else English */
                static const char *const tl[] = { "world_names_agri", "Verdance\n \xD0\xA1\xD0\xB2\xD1\x8F\xD1\x82\xD0\xB0\xD1\x8F \xD0\x9E\xD1\x80\xD0\xBB\xD0\xB0 \r\n\nX4\n",
                                                  "world_names_forge", "Ferrox Nine\\nCarrow\\n", NULL };
                char u1[64], u2[8], u3[16], sh[40];
                int k1 = !strcmp(cfg_wt[0].type, "agri") && !strcmp(cfg_wt[0].name[1], "Ab") && !strcmp(cfg_wt[1].name[0], "Fa");   /* the test pools */
                t_loc = tl; wn_lists_reset();
                const char *a1 = wn_show("Ab"), *a2 = wn_show("Fa"), *a3 = wn_show("Hb"), *a4 = wn_show("Ab");
                k1 &= !strcmp(a1, "\xD0\xA1\xD0\xB2\xD1\x8F\xD1\x82\xD0\xB0\xD1\x8F \xD0\x9E\xD1\x80\xD0\xBB\xD0\xB0") && a4 == a1;   /* trimmed, CRLF */
                k1 &= !strcmp(a2, "Ferrox Nine") && !strcmp(wn_show("Fb"), "Carrow") && !strcmp(wn_show("Fc"), "Fc");  /* written \n; past the list */
                k1 &= !strcmp(wn_show("Ac"), "Ac") && !strcmp(wn_show("Ad"), "X4");             /* empty line = English */
                k1 &= !strcmp(a3, "Hb") && !strcmp(wn_show("Not A Pool Name"), "Not A Pool Name") && wn_show(NULL) == NULL && !strcmp(wn_show(""), "");
                k1 &= cl_world_shown("Fa", sh, sizeof sh) == 11 && !strcmp(sh, "Ferrox Nine") && cl_world_shown(NULL, sh, sizeof sh) == 0 && !sh[0];
                k1 &= cl_world_shown("Fa", sh, 4) == 3 && !strcmp(sh, "Fer");
                k1 &= cl_world_name(t_ses, "point_3_1", nb, sizeof nb) > 0 && !strcmp(nb, t_wn("point_3_1"));       /* export: English */
                upcase(a1, u1, sizeof u1); upcase("Ferrox ix", u2, sizeof u2); upcase(a1, u3, 5);
                k1 &= !strcmp(u1, "\xD0\xA1\xD0\x92\xD0\xAF\xD0\xA2\xD0\x90\xD0\xAF \xD0\x9E\xD0\xA0\xD0\x9B\xD0\x90") && !strcmp(u2, "FERROX ") &&
                      !strcmp(u3, "\xD0\xA1\xD0\x92");                                                          /* never half a letter */
                upcase("\xD1\x91\xD1\x96\xD1\x97\xD1\x94\xD2\x91", u1, sizeof u1);
                k1 &= !strcmp(u1, "\xD0\x81\xD0\x86\xD0\x87\xD0\x84\xD2\x90");
                if (!k1) printf("    pools: %s %s %s %s %s | %s | %s | %s | %s | %s | %s\n", cfg_wt[0].type, cfg_wt[0].name[1], cfg_wt[0].name[3], cfg_wt[1].name[0],
                                cfg_wt[2].name[1], a2, wn_show("Fb"), wn_show("Ac"), wn_show("Ad"), a3, sh);
                t_loc = NULL; wn_lists_reset();
                ok(k1, "world names shown from gem_cl_world_names_<type> lists (by position; CRLF, written \\n, empty line, short list), else English; exports English; Cyrillic upcase");
            }
            /* the battle record */
            *(int32_t *)(t_ses + S_GAMES) = 3; hk_finish(t_ses, 1);
            t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_2_2"); *(int32_t *)(t_ses + S_GAMES) = 4; hk_finish(t_ses, 0);
            int b1 = cl_battle_world(t_ses, 3, bw, sizeof bw, &w) > 0 && !strcmp(bw, t_wn("point_3_1")) && w == 1;
            b1 &= cl_battle_world(t_ses, -1, bw, sizeof bw, &w) > 0 && !strcmp(bw, t_wn("point_2_2")) && w == 0;
            b1 &= cl_battle_world(t_ses, 7, bw, sizeof bw, NULL) == 0 && !bw[0];
            t_gar_fresh(); gar_ensure(t_ses); b1 &= g_gs.nfo == 2 && g_gs.nwn == 17;
            t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_4_1"); *(int32_t *)(t_ses + S_GAMES) = 3; hk_finish(t_ses, 1);
            b1 &= g_gs.nfo == 1 && cl_battle_world(t_ses, -1, bw, sizeof bw, NULL) > 0 && !strcmp(bw, t_wn("point_4_1"));
            ok(b1, "the battle record: the world of every fought battle, kept in the store; an older save played on drops the later battles");
            /* the battle's mission var */
            t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_3_1"); t_take(t_ses); t_nvar = 0; gv("@cl:sync");
            ok(var_get("cl_world") == wt_id(t_land_of("point_3_1")) && var_get("cl_world") >= 1 && var_get("cl_world") <= 3, "battle start: cl_world = the fought world's type (1 agri, 2 forge, 3 hive)");
            /* 0.19: battle conditions */
            {
                int nall = 0, nc = 0, nf = 0, hq = 0, stable = 1;
                cfg_cond = 1; cfg_cd_chance = 20; cfg_cdw[0] = 1; cfg_cdw[1] = 1; cfg_cachemp = 300; cfg_cachelate = 300; cfg_cachegame = 20; cfg_ammoch = 0;
                uint64_t key0 = g_gs.key;
                for (uint64_t k = 1; k <= 400; k++) {
                    g_gs.key = k * 0x9E3779B97F4A7C15ull;
                    for (int i = 0; i < t_nmap; i++) {
                        const MsString *pn = pt_name(t_map[i]);
                        int c = cd_raw(ms_cstr(pn), pn->size);
                        stable &= c == cd_raw(ms_cstr(pn), pn->size);
                        if (!strncmp(ms_cstr(pn), "hq_", 3)) { hq += c != 0; continue; }
                        nall++; nc += c != 0; nf += c == CD_FORT;
                    }
                }
                g_gs.key = key0;
                ok(stable && !hq && nc * 100 > nall * 17 && nc * 100 < nall * 23 && nf * 100 > nc * 44 && nf * 100 < nc * 56,
                   "Chance=20, weights 1,1: about one world in five has a condition, half of them fortified; never a headquarters; the same at every call");
                cfg_cd_chance = 0; ok(cd_raw("point_3_1", 9) == 0, "Chance=0: no conditions");
                cfg_cd_chance = 100; cfg_cdw[0] = 0; ok(cd_raw("point_3_1", 9) == CD_CACHE, "Chance=100, Fortified=0: a supply cache");
                cfg_cdw[0] = 1; cfg_cdw[1] = 0; ok(cd_raw("point_3_1", 9) == CD_FORT, "Chance=100, SupplyCache=0: fortified");
                cfg_cond = 0; ok(cd_raw("point_3_1", 9) == 0, "Conditions=0: none"); cfg_cond = 1;
                /* the battle var and the cache */
                t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_3_1"); t_take(t_ses); t_nvar = 0; gv("@cl:sync");
                ok(var_get("cl_cond") == CD_FORT, "battle start: cl_cond 1 on a fortified world");
                cfg_cdw[0] = 0; cfg_cdw[1] = 1;
                t_gar_fresh(); gar_ensure(t_ses); g_gs.ncu = 0;
                t_nvar = 0; gv("@cl:sync");
                ok(var_get("cl_cond") == CD_CACHE, "battle start: cl_cond 2 on a supply cache");
                float *res = (float *)(t_ses + S_RES);
                float m0 = res[0];
                *(int32_t *)(t_ses + S_GAMES) = 5; hk_finish(t_ses, 0);
                int c1 = f2i(res[0] - m0) == 100 && !cd_taken("point_3_1", 9);
                m0 = res[0]; *(int32_t *)(t_ses + S_GAMES) = 6; hk_finish(t_ses, 1);
                c1 &= f2i(res[0] - m0) == 100 + 300 && cd_taken("point_3_1", 9);
                m0 = res[0]; *(int32_t *)(t_ses + S_GAMES) = 7; hk_finish(t_ses, 1);
                c1 &= f2i(res[0] - m0) == 100;
                {   /* 0.39 */
                    char pz[400]; int p1 = g_prize.kind == CD_NONE;                 /* the second win paid nothing */
                    prize_note(CD_CACHE, 650, 0, "x"); prize_text((int)g_prize.kind, pz, sizeof pz); p1 &= !strcmp(pz, "Supply Cache Captured: +650 MP");
                    prize_note(CD_AMMO, 2000, 0, ""); prize_text((int)g_prize.kind, pz, sizeof pz); p1 &= !strcmp(pz, "Ammo Cache Captured: +2000 AP");
                    const char *tl = t_label; t_label = NULL;
                    prize_note(CD_RELIC, 0, 1, "some_unit"); prize_text((int)g_prize.kind, pz, sizeof pz); p1 &= !strcmp(pz, "STC Recovered: some_unit");
                    t_label = tl;
                    prize_note(CD_RELIC, 0, 0, "some_unit"); p1 &= g_prize.kind == CD_NONE;
                    prize_note(CD_FORT, 0, 0, ""); p1 &= g_prize.kind == CD_NONE;
                    g_gs.ncu = 0; *(int32_t *)(t_ses + S_GAMES) = 7; hk_finish(t_ses, 0); p1 &= g_prize.kind == CD_NONE;
                    hk_finish(t_ses, 1); p1 &= g_prize.kind == CD_CACHE && g_prize.pay == 300;
                    hk_finish(t_ses, 1); p1 &= g_prize.kind == CD_NONE;
                    ok(p1, "0.39: the result screen's line: cache, ammo and STC when won, nothing on a loss, a second win or a fortified world");
                }
                ok(c1, "supply cache: a lost battle leaves it, the first won battle pays CacheMP 300 (+ the engine's 100), a second win nothing");
                t_gar_fresh(); gar_ensure(t_ses);
                t_nvar = 0; gv("@cl:sync");
                ok(cd_taken("point_3_1", 9) && var_get("cl_cond") == 0 && cd_raw("point_3_1", 9) == CD_CACHE,
                   "the taken cache is kept in the store: after a reload cl_cond is 0 on that world");
                char ct[160];
                cd_text(CD_FORT, ct, sizeof ct); int tx = !strcmp(ct, "Fortified: defender +1 per wave");
                cd_text(CD_CACHE, ct, sizeof ct); tx &= !strcmp(ct, "Supply cache: +300 MP on a win");
                cd_text(CD_NONE, ct, sizeof ct); tx &= !ct[0];
                ok(tx, "the condition's line on the map");
                {   /* 0.36 */
                    int g0 = g_gs_games, ncu0 = g_gs.ncu, sg = *(int32_t *)(t_ses + S_GAMES), up = 1;
                    cfg_cachelate = 1000;
                    for (int g = 1; g < 40; g++) up &= cache_mp(g) >= cache_mp(g - 1) && cache_mp(g) % 50 == 0;
                    ok(up && cache_mp(0) == 300 && cache_mp(10) == 650 && cache_mp(19) < 1000 && cache_mp(20) == 1000 && cache_mp(99) == 1000,
                       "0.36: the cache grows from 300 to 1000 MP at 20 played games and stays there");
                    int same = 1;
                    for (int g = 0; g <= 24; g += 6) {
                        char wantt[64];
                        g_gs.ncu = 0; *(int32_t *)(t_ses + S_GAMES) = g; gar_ensure(t_ses);
                        snprintf(wantt, sizeof wantt, "Supply cache: +%d MP on a win", cache_mp(g));
                        cd_text(CD_CACHE, ct, sizeof ct); same &= !strcmp(ct, wantt);
                        float mb = res[0]; hk_finish(t_ses, 1); same &= f2i(res[0] - mb) == 100 + cache_mp(g);
                    }
                    ok(same, "0.36: a win pays what the map's line said before the battle");
                    {   /* 0.37 */
                        int na = 0, all = 0, kept = 1, hqa = 0, ch0 = cfg_cd_chance, w0 = cfg_cdw[0], w1 = cfg_cdw[1]; uint64_t kk = g_gs.key;
                        cfg_cd_chance = 20; cfg_cdw[0] = cfg_cdw[1] = 1;
                        for (uint64_t k = 1; k <= 400; k++) for (int i = 0; i < t_nmap; i++) {
                            const MsString *pn = pt_name(t_map[i]); g_gs.key = k * 0x9E3779B97F4A7C15ull;
                            cfg_ammoch = 0; int a = cd_raw(ms_cstr(pn), pn->size); cfg_ammoch = 10; int b = cd_raw(ms_cstr(pn), pn->size);
                            if (!strncmp(ms_cstr(pn), "hq_", 3)) { hqa += b != 0; continue; }
                            all++; na += b == CD_AMMO; kept &= a ? a == b : b == CD_NONE || b == CD_AMMO;
                        }
                        ok(kept && !hqa && na * 100 > all * 8 && na * 100 < all * 12, "0.37: AmmoChance=10: one blank world in ten gets an ammo cache, the old conditions stay, no headquarters");
                        g_gs.key = kk; cfg_cd_chance = 0; cfg_ammoch = 100; g_gs.ncu = 0; *(int32_t *)(t_ses + S_GAMES) = 10;
                        t_gar_fresh(); gar_ensure(t_ses); t_nvar = 0; gv("@cl:sync");
                        int am = var_get("cl_cond") == CD_AMMO; cd_text(CD_AMMO, ct, sizeof ct); am &= !strcmp(ct, "Ammo cache: +2000 AP on a win");
                        float a0 = res[2], p0 = res[0]; hk_finish(t_ses, 0); am &= !cd_taken("point_3_1", 9);
                        float a1 = res[2]; hk_finish(t_ses, 1); float a2 = res[2]; hk_finish(t_ses, 1); float a3 = res[2];
                        am &= f2i((a2 - a1) - (a3 - a2)) == 2000 && f2i((a1 - a0) - (a3 - a2)) == 0 && f2i(res[0] - p0) == 300;
                        t_gar_fresh(); gar_ensure(t_ses); am &= cd_taken("point_3_1", 9) && cd_of("point_3_1", 9) == CD_NONE;
                        ok(am && cache_ap(0) == 1500 && cache_ap(5) == 1750 && cache_ap(15) == 2500 && cache_ap(20) == 3000 && cache_ap(60) == 3000, "0.37: the ammo cache pays its AP once on the first win, nothing on a loss, no MP, kept in the store");
                        cfg_ammoch = 0; cfg_cd_chance = ch0; cfg_cdw[0] = w0; cfg_cdw[1] = w1; g_gs.key = kk;
                    }
                    cfg_cachelate = 300; g_gs_games = g0; g_gs.ncu = ncu0; *(int32_t *)(t_ses + S_GAMES) = sg;
                }
                {
                    int en = -1, own = -1;
                    for (int i = 0; i < t_nmap; i++) {
                        const MsString *pn = pt_name(t_map[i]);
                        if (!strncmp(ms_cstr(pn), "hq_", 3)) continue;
                        if (pt_enemy(t_map[i])) { if (en < 0) en = i; } else if (own < 0) own = i;
                    }
                    cfg_cd_chance = 100; cfg_cdw[0] = 1; cfg_cdw[1] = 0;
                    int nsc0 = g_gs.nsc, vis = en >= 0 && own >= 0;
                    if (vis) {
                        const MsString *en_n = pt_name(t_map[en]);
                        g_gs.nsc = 0;
                        vis &= cd_shown(t_map[en]) == CD_NONE && cd_shown(t_map[own]) == CD_FORT && cd_of_pt(t_map[en]) == CD_FORT;
                        snprintf(g_gs.sc[0], sizeof g_gs.sc[0], "%.*s", (int)en_n->size, ms_cstr(en_n)); g_gs.nsc = 1;
                        vis &= cd_shown(t_map[en]) == CD_FORT;
                    }
                    g_gs.nsc = nsc0;
                    ok(vis, "the map shows a condition on the user's own worlds and on scouted enemy worlds only; the battle uses it either way");
                }
                /* 0.24: relic worlds */
                {
                    t_gar_fresh(); gar_ensure(t_ses);
                    char ua[12]; snprintf(ua, sizeof ua, "%s", g_gs.uarmy);
                    cfg_cond = 1; cfg_cd_chance = 20; cfg_cdw[0] = 1; cfg_cdw[1] = 1;
                    cfg_relic = 1; cfg_rl_chance = 7; cfg_rl_unlock = 1; cfg_rl_grant = 1;
                    cfg_nrpool = 0; parse_rpool("xx", "other_unit"); parse_rpool(ua, " relic_a , relic_b,relic_c ");
                    int pool_ok = cfg_nrpool == 2 && cfg_rpool[1].n == 3 && !strcmp(cfg_rpool[1].e[0], "relic_a") && !strcmp(cfg_rpool[1].e[2], "relic_c");
                    int nall = 0, nr = 0, hq = 0, stable = 1, same = 1, pick[3] = { 0 };
                    uint64_t key0 = g_gs.key;
                    for (uint64_t k = 1; k <= 400; k++) {
                        g_gs.key = k * 0x9E3779B97F4A7C15ull;
                        for (int i = 0; i < t_nmap; i++) {
                            const MsString *pn = pt_name(t_map[i]);
                            const char *e = rl_raw(ms_cstr(pn), pn->size);
                            int c = cd_raw(ms_cstr(pn), pn->size);
                            stable &= e == rl_raw(ms_cstr(pn), pn->size);
                            cfg_relic = 0; int c0 = cd_raw(ms_cstr(pn), pn->size); cfg_relic = 1;
                            same &= e ? c == CD_RELIC : c == c0;
                            if (!strncmp(ms_cstr(pn), "hq_", 3) || !strncmp(ms_cstr(pn), "point_1_", 8)) { hq += e != NULL; continue; }
                            nall++; nr += e != NULL;
                            if (e) pick[e[6] - 'a']++;
                        }
                    }
                    g_gs.key = key0;
                    ok(pool_ok && stable && same && !hq && nr * 1000 > nall * 55 && nr * 1000 < nall * 85 && pick[0] * 5 > nr && pick[1] * 5 > nr && pick[2] * 5 > nr,
                       "relics: Chance=7: about one world in 14 holds a relic of the user's army pool, every pool unit drawn; never HQ or column one; "
                       "the same at every call; every other world keeps its condition");
                    {   /* 0.41-g1: pools from a mod's stc_pool_<tag>.set */
                        int g0 = g_gs_games, sk = 0;
                        cfg_nrpool = 0; parse_rpool(ua, "ini_a, ini_b"); parse_rpool("zz", "zz_a");
                        char t1[] = ";SDL\r\n; STC pool {\"ghost\" 50}\r\n{stc_pool\r\n\t{\"mod_a\" 75}\t; {\"ghost\" 5}\r\n\t{ \" mod_b \"  25 from 6 }\r\n\t{\"none\"}\r\n\t{\"zero\" 0}\r\n\t{\"\" 3}\r\n}\r\n";
                        int k1 = parse_mpool(ua, t1, &sk), pi = 0;
                        while (pi < cfg_nrpool && strcmp(cfg_rpool[pi].army, ua)) pi++;
                        ok(k1 == 2 && sk == 3 && cfg_nrpool == 2 && pi == 0 && cfg_rpool[pi].mod == 1 && cfg_rpool[pi].n == 2 && !strcmp(cfg_rpool[pi].e[0], "mod_a")
                           && cfg_rpool[pi].w[0] == 7500 && cfg_rpool[pi].g[0] == 0 && !strcmp(cfg_rpool[pi].e[1], "mod_b") && cfg_rpool[pi].w[1] == 2500 && cfg_rpool[pi].g[1] == 6
                           && !cfg_rpool[1].mod && !strcmp(cfg_rpool[1].e[0], "zz_a"),
                           "0.41-g1 mod pool: {\"unit\" chance [from N]} lines replace the ini's Pool_<tag>; comments, no chance, chance 0, no name: skipped");
                        int na = 0, nb = 0, nx = 0, early = 1;
                        cfg_rl_chance = 100;
                        for (uint64_t k = 1; k <= 4000; k++) {
                            g_gs.key = k * 0x9E3779B97F4A7C15ull;
                            g_gs_games = 10; const char *e = rl_raw("point_3_1", 9);
                            if (e && !strcmp(e, "mod_a")) na++; else if (e && !strcmp(e, "mod_b")) nb++; else nx++;
                            g_gs_games = 5; e = rl_raw("point_3_1", 9);
                            early &= e && !strcmp(e, "mod_a");
                        }
                        ok(!nx && na > 2850 && na < 3150 && nb > 850 && nb < 1150 && early,
                           "0.41-g1 mod pool: chance 75 / 25 = three draws in four / one in four; an entry \"from 6\" is not drawn before 6 played games");
                        char t2[] = "; no entries\n{stc_pool\n}\n", t3[] = "{stc_pool {\"mod_c\" 0.5} {\"mod_d\" 2,5}}";
                        int k2 = parse_mpool(ua, t2, &sk), gone = cfg_nrpool == 1 && !strcmp(cfg_rpool[0].army, "zz") && !rl_raw("point_3_1", 9);
                        int k3 = parse_mpool("zz", t3, &sk);
                        ok(k2 == 0 && gone && k3 == 2 && cfg_nrpool == 1 && cfg_rpool[0].mod && cfg_rpool[0].w[0] == 50 && cfg_rpool[0].w[1] == 200,
                           "0.41-g1 mod pool: a group without a valid line takes the tag's pool away (no STC for that army); chance 0.5 is taken");
                        {   /* the files on the disk: Workshop first, then mods by name, set before 40k_set; the last one wins a faction */
                            char root[MAX_PATH], tp[MAX_PATH], fn[MAX_PATH + 160];
                            static const char *const D[] = {
                                "game", "game\\mods", "game\\mods\\indomitus_001", "game\\mods\\indomitus_001\\resource", "game\\mods\\indomitus_001\\resource\\set",
                                "game\\mods\\indomitus_001\\resource\\set\\dynamic_campaign", "game\\mods\\Indomitus_002", "game\\mods\\Indomitus_002\\resource",
                                "game\\mods\\Indomitus_002\\resource\\set", "game\\mods\\Indomitus_002\\resource\\set\\dynamic_campaign", "game\\mods\\Indomitus_002\\resource\\40k_set",
                                "game\\mods\\Indomitus_002\\resource\\40k_set\\dynamic_campaign", "game\\mods\\- bckp", "game\\mods\\- bckp\\resource", "game\\mods\\- bckp\\resource\\set",
                                "game\\mods\\- bckp\\resource\\set\\dynamic_campaign", "workshop", "workshop\\content", "workshop\\content\\" CL_APPID, "workshop\\content\\" CL_APPID "\\777",
                                "workshop\\content\\" CL_APPID "\\777\\resource", "workshop\\content\\" CL_APPID "\\777\\resource\\set", "workshop\\content\\" CL_APPID "\\777\\resource\\set\\dynamic_campaign",
                                "common" };
                            /* %s in a text = the user's army */
                            struct { const char *f, *t; } F[] = {
                                { "game\\mods\\indomitus_001\\resource\\set\\dynamic_campaign\\stc_pool.set",
                                  ";SDL\r\n{stc_pool\r\n {faction \"%s\" {\"one_a\" 1} {\"one_b\" 1} {\"one_c\" 1}}\r\n {faction \"cad\" {\"cad_local\" 10}}\r\n {\"stray\" 5}\r\n}" },
                                { "game\\mods\\indomitus_001\\resource\\set\\dynamic_campaign\\stc_pool.set.bak", "{stc_pool {faction \"dk\" {\"bak\" 10}}}" },
                                { "game\\mods\\indomitus_001\\resource\\set\\dynamic_campaign\\stc_pool_dk.set", "{stc_pool {\"old_dk\" 10}}" },
                                { "game\\mods\\Indomitus_002\\resource\\set\\dynamic_campaign\\STC_Pool.set",
                                  "{stc_pool {faction \"%s\" {\"two_a\" 1}\r\n {doctrine \"zzd\" ; {\"ghost\" 9}\r\n  {\"zzd_doc\" 4} {\"zzd_b\" 1 from 3}\r\n }\r\n {\"two_b\" 3} { Doctrine \"ZZE\" } {doctrine {\"lost\" 1}} }\r\n}" },
                                { "game\\mods\\Indomitus_002\\resource\\40k_set\\dynamic_campaign\\stc_pool.set", "{stc_pool { Faction \"ORK\" {\"ork_a\" 100} } {faction {\"nobody\" 1}}}" },
                                { "game\\mods\\- bckp\\resource\\set\\dynamic_campaign\\stc_pool.set", "{stc_pool {faction \"%s\" {\"backup\" 1}}}" },
                                { "workshop\\content\\" CL_APPID "\\777\\resource\\set\\dynamic_campaign\\stc_pool.set",
                                  "{stc_pool {faction \"cad\" {\"cad_ws\" 10} {\"cad_ws2\" 10}} {faction \"sl\" {\"sl_ws\" 10}}}" } };
                            GetTempPathA(sizeof tp, tp);
                            snprintf(root, sizeof root, "%scl_mp_%u", tp, (unsigned)GetCurrentProcessId());
                            CreateDirectoryA(root, NULL);
                            /* <root>\common\game = the game, <root>\workshop\content\<appid> beside "common" as in a Steam library */
                            snprintf(fn, sizeof fn, "%s\\common", root); CreateDirectoryA(fn, NULL);
                            for (int i = 0; i < (int)ARRAYSIZE(D) - 1; i++) {
                                snprintf(fn, sizeof fn, "%s\\%s%s", root, strncmp(D[i], "workshop", 8) ? "common\\" : "", D[i]); CreateDirectoryA(fn, NULL);
                            }
                            for (int i = 0; i < (int)ARRAYSIZE(F); i++) {
                                snprintf(fn, sizeof fn, "%s\\%s%s", root, strncmp(F[i].f, "workshop", 8) ? "common\\" : "", F[i].f);
                                FILE *fp = fopen(fn, "wb"); if (fp) { fprintf(fp, F[i].t, ua); fclose(fp); }
                            }
                            cfg_nrpool = 0; parse_rpool(ua, "ini_a"); parse_rpool("cad", "ini_cad"); parse_rpool("dk", "ini_dk");
                            snprintf(fn, sizeof fn, "%s\\common\\game", root);
                            mod_pools_scan(fn);
                            int iu = -1, ic = -1, id = -1, is = -1, io = -1, iz = -1;
                            for (int i = 0; i < cfg_nrpool; i++) {
                                if (!strcmp(cfg_rpool[i].army, ua)) iu = i;
                                if (!strcmp(cfg_rpool[i].army, "cad")) ic = i;
                                if (!strcmp(cfg_rpool[i].army, "dk")) id = i;
                                if (!strcmp(cfg_rpool[i].army, "sl")) is = i;
                                if (!strcmp(cfg_rpool[i].army, "ork")) io = i;
                                if (!strcmp(cfg_rpool[i].army, "zzd")) iz = i;
                            }
                            int scan = g_mp_files == 4 && cfg_nrpool == 6
                                && iu >= 0 && cfg_rpool[iu].mod && cfg_rpool[iu].n == 2 && !strcmp(cfg_rpool[iu].e[0], "two_a") && cfg_rpool[iu].w[1] == 300
                                && ic >= 0 && cfg_rpool[ic].mod && cfg_rpool[ic].n == 1 && !strcmp(cfg_rpool[ic].e[0], "cad_local")
                                && id >= 0 && !cfg_rpool[id].mod && !strcmp(cfg_rpool[id].e[0], "ini_dk")
                                && is >= 0 && cfg_rpool[is].mod && !strcmp(cfg_rpool[is].e[0], "sl_ws")
                                && io >= 0 && cfg_rpool[io].mod && !strcmp(cfg_rpool[io].e[0], "ork_a");
                            int doc = iz >= 0 && cfg_rpool[iz].mod && cfg_rpool[iz].n == 2 && !strcmp(cfg_rpool[iz].e[0], "zzd_doc") && cfg_rpool[iz].w[0] == 400
                                && !strcmp(cfg_rpool[iz].e[1], "zzd_b") && cfg_rpool[iz].g[1] == 3 && strstr(g_mp_log, "1 line(s) outside a faction group") != NULL;
                            if (!scan || !doc) printf("    files %d pools %d | %s\n", g_mp_files, cfg_nrpool, g_mp_log);
                            ok(doc, "0.41-g1 one stc_pool.set: {faction \"<army>\" ...} = that army's pool, {doctrine \"<tag>\" ...} inside it = the regiment's; "
                                    "a unit line outside a faction group and a group without a tag are not read");
                            ok(scan, "0.41-g1 stc_pool.set of <game>\\mods\\<mod>\\resource\\[40k_]set\\dynamic_campaign and the Workshop folder; the last mod that names a faction "
                                     "wins it, a local mod wins over a Workshop one, a faction no file names keeps the ini's pool; \"- bckp\", .set.bak, stc_pool_<tag>.set: not read");
                            for (int i = 0; i < (int)ARRAYSIZE(F); i++) {
                                snprintf(fn, sizeof fn, "%s\\%s%s", root, strncmp(F[i].f, "workshop", 8) ? "common\\" : "", F[i].f); DeleteFileA(fn);
                            }
                            for (int i = (int)ARRAYSIZE(D) - 2; i >= 0; i--) {
                                snprintf(fn, sizeof fn, "%s\\%s%s", root, strncmp(D[i], "workshop", 8) ? "common\\" : "", D[i]); RemoveDirectoryA(fn);
                            }
                            snprintf(fn, sizeof fn, "%s\\common", root); RemoveDirectoryA(fn); RemoveDirectoryA(root);
                        }
                        {   /* 0.42: map_forces.set */
                            static int keep[5][MAX_DOCID]; memcpy(keep, cfg_from, sizeof keep);
                            gar_key("ArtilleryFromGame", "7"); gar_key("ArtilleryFromGame_4", "4"); gar_key("TanksFromGame_1", "11"); gar_key("AntiAirFromGame_5", "7");
                            char f1[] = ";SDL\r\n; {regiment \"cad\" {tanks 1}}\r\n{map_forces\r\n\t{regiment \"ely\"\t; {artillery 1}\r\n\t\t{tanks never}\r\n\t\t{ Artillery 6 }\r\n\t}\r\n"
                                        "\t{Regiment \"SL\" {air_assault -1} {mechanised\t7} {tanks} {tanks x} {artillery 5 6} {anti_air -4} {boats 3}}\r\n\t{regiment \"xyz\" {tanks 2}}\r\n\t{stray 1}\r\n}\r\n";
                            int bad = 0, took = mf_parse(f1, &bad);
                            int ok1 = took == 4 && bad == 7 && cfg_from[0][4] == -1 && cfg_from[1][4] == 6 && cfg_from[4][6] == -1 && cfg_from[3][6] == 7
                                && cfg_from[1][0] == 7 && cfg_from[0][1] == 11 && cfg_from[2][5] == 7;
                            int gate = !gar_unlocked(1, 4, 5) && gar_unlocked(1, 4, 6) && !gar_unlocked(0, 4, 999);
                            char f2[] = "", f3[] = "{map_forces {regiment \"cad\" {tanks 3", f4[] = "{map_forces}";
                            int t2_ = mf_parse(f2, &bad), t3_ = mf_parse(f3, &bad), t4_ = mf_parse(f4, &bad);
                            if (!ok1 || !gate || t2_ || t4_) printf("    took %d bad %d | %d %d %d %d | gate %d | %d %d %d\n", took, bad, cfg_from[0][4], cfg_from[1][4], cfg_from[4][6], cfg_from[3][6], gate, t2_, t3_, t4_);
                            ok(ok1 && !t2_ && !t4_ && !bad, "0.42 map_forces.set: {regiment \"<tag>\" {<kind> <games>|never}}; comments, unknown regiments, kinds and values are not read; the rest keeps the ini's");
                            ok(gate, "0.42 map_forces.set: the number is the first played game with that force, never = no such force");
                            on_parse("{options\r\n\t{mods\r\n\t\t\"Aa_dev:0\"\r\n\t\t\"mod_777:1\"\r\n\t}\r\n\t\"zz:0\"\r\n}");
                            int on = g_non == 2 && on_has("aa_dev") && on_has("mod_777") && !on_has("aa") && !on_has("zz");
                            on_parse("{options {modsx \"q:0\"}}"); on &= g_non == 0;
                            char root[MAX_PATH], tp[MAX_PATH], fn[MAX_PATH + 160];
                            static const char *const D2[] = { "", "\\mods", "\\mods\\aa", "\\mods\\aa\\resource", "\\mods\\aa\\resource\\set", "\\mods\\aa\\resource\\set\\dynamic_campaign",
                                "\\mods\\aa_dev", "\\mods\\aa_dev\\resource", "\\mods\\aa_dev\\resource\\set", "\\mods\\aa_dev\\resource\\set\\dynamic_campaign" };
                            GetTempPathA(sizeof tp, tp);
                            snprintf(root, sizeof root, "%scl_mf_%u", tp, (unsigned)GetCurrentProcessId());
                            for (int i = 0; i < 10; i++) { snprintf(fn, sizeof fn, "%s%s", root, D2[i]); CreateDirectoryA(fn, NULL); }
                            for (int i = 5; i < 10; i += 4) {
                                snprintf(fn, sizeof fn, "%s%s\\" MF_FILE, root, D2[i]);
                                FILE *fp = fopen(fn, "wb"); if (fp) { fprintf(fp, "{map_forces {regiment \"cad\" {tanks %d}%s}}", i == 5 ? 20 : 30, i == 5 ? " {artillery 21}" : ""); fclose(fp); }
                            }
                            g_non = 0; mod_forces_scan(root); int plain = g_mf_files == 2 && cfg_from[0][3] == 20 && cfg_from[1][3] == 21;
                            on_parse("{mods \"aa_dev:0\"}"); mod_forces_scan(root); int act = cfg_from[0][3] == 30 && cfg_from[1][3] == 21 && strstr(g_mf_log, "aa_dev (on)") != NULL;
                            on_parse("{mods \"aa:0\"}"); mod_forces_scan(root); act &= cfg_from[0][3] == 20;
                            if (!on || !plain || !act) printf("    on %d plain %d act %d | %s\n", on, plain, act, g_mf_log);
                            ok(on && plain && act, "0.42 mod files: the mod switched on in options.set wins over the others, whatever its name; without that list by name as before");
                            for (int i = 5; i < 10; i += 4) { snprintf(fn, sizeof fn, "%s%s\\" MF_FILE, root, D2[i]); DeleteFileA(fn); }
                            for (int i = 9; i >= 0; i--) { snprintf(fn, sizeof fn, "%s%s", root, D2[i]); RemoveDirectoryA(fn); }
                            g_non = 0; memcpy(cfg_from, keep, sizeof keep);
                            {   /* 0.42-g1: both profile places, the newest options.set counts */
                                static const char *const D3[] = { "", "\\a", "\\a\\profiles", "\\a\\profiles\\1", "\\a\\profiles\\2", "\\b", "\\b\\profiles", "\\b\\profiles\\1" };
                                static const int F[3] = { 3, 4, 7 }; char pa[MAX_PATH + 8], pb[MAX_PATH + 8], pn[MAX_PATH + 8], got[3][ON_PATH]; int good = 1;
                                for (int i = 0; i < 8; i++) { snprintf(fn, sizeof fn, "%s%s", root, D3[i]); CreateDirectoryA(fn, NULL); }
                                snprintf(pa, sizeof pa, "%s\\a", root); snprintf(pb, sizeof pb, "%s\\b", root); snprintf(pn, sizeof pn, "%s\\none", root);
                                for (int newest = 0; newest < 3; newest++) {        /* each of the three files is the newest once */
                                    for (int i = 0; i < 3; i++) {
                                        snprintf(fn, sizeof fn, "%s%s\\options.set", root, D3[F[i]]); snprintf(got[i], sizeof got[i], "%s", fn);
                                        HANDLE o = CreateFileA(fn, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                                        ULARGE_INTEGER u; u.QuadPart = 133000000000000000ull + (i == newest ? 9u : (unsigned)i) * 600000000ull; FILETIME ft3 = { u.LowPart, u.HighPart };
                                        if (o == INVALID_HANDLE_VALUE || !SetFileTime(o, NULL, NULL, &ft3)) good = 0;
                                        if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
                                    }
                                    for (int turn = 0; turn < 2; turn++) {          /* whichever place is asked first */
                                        char bst[ON_PATH] = ""; FILETIME t3 = { 0, 0 };
                                        on_scan(pn, bst, &t3); good &= !bst[0];
                                        on_scan(turn ? pb : pa, bst, &t3); on_scan(turn ? pa : pb, bst, &t3);
                                        good &= !strcmp(bst, got[newest]);
                                    }
                                }
                                ok(good, "0.42-g1 options.set: both profile places are looked at (Documents and AppData), the newest file counts, a missing place is no error");
                                for (int i = 0; i < 3; i++) DeleteFileA(got[i]);
                                for (int i = 7; i >= 0; i--) { snprintf(fn, sizeof fn, "%s%s", root, D3[i]); RemoveDirectoryA(fn); }
                            }
                        }
                        g_gs.key = key0; g_gs_games = g0; cfg_rl_chance = 7; g_rl_tagok = 0;
                        cfg_nrpool = 0; parse_rpool("xx", "other_unit"); parse_rpool(ua, " relic_a , relic_b,relic_c ");
                    }
                    cfg_rl_chance = 0; ok(!rl_raw("point_3_1", 9), "relics: Chance=0: none");
                    cfg_rl_chance = 100; cfg_relic = 0; ok(!rl_raw("point_3_1", 9), "relics: Relics=0: none"); cfg_relic = 1;
                    snprintf(g_gs.uarmy, sizeof g_gs.uarmy, "csm"); g_rl_tagok = 0; ok(!rl_raw("point_3_1", 9), "relics: an army without a pool: none"); gar_ensure(t_ses);
                    {   /* 0.40: all starting rows, including fallback rolls outside the seed cache. */
                        int start_ok = !rl_raw("hq_a",4) && !rl_raw("hq_b",4) && rl_raw("point_10_1",10) && rl_raw("point_2_1",9);
                        for (int i = 1; i <= 5; i++) {
                            char nm[20]; snprintf(nm, sizeof nm, "point_1_%d", i);
                            start_ok &= !rl_raw(nm, strlen(nm)) && cd_of(nm, strlen(nm)) != CD_RELIC;
                        }
                        for (int i = 0; i < g_rl_count; i++) start_ok &= strncmp(g_rl_world[i].name, "point_1_", 8) != 0;
                        ok(start_ok, "0.40: even at 100 percent, no HQ or starting rows roll STCs, columns 2 and 10 still can");
                    }
                    {   /* 0.24b: regiment pools */
                        cfg_nrpool = 0; parse_rpool(ua, "army_unit"); parse_rpool("cad", "cad_unit"); parse_rpool("dk", "dk_unit");
                        collect_research();
                        uint8_t *dk[8]; int ndk = 0, dk0[8];
                        for (int i = 0; i < g_nrn && ndk < 8; i++) { const MsString *k = (const MsString *)(g_rn[i] + RN_KEY); if (k->size == 19 && !memcmp(ms_cstr(k), "prog_hq_dk_doctrine", 19)) { dk0[ndk] = g_rn[i][RN_UNLOCK]; dk[ndk++] = g_rn[i]; } }
                        #define T_DK(v) for (int i = 0; i < ndk; i++) dk[i][RN_UNLOCK] = (uint8_t)(v)
                        T_DK(1); gar_ensure(t_ses);
                        char r1[RL_NAME], r2[RL_NAME], r3[RL_NAME], r4[RL_NAME], r5[RL_NAME];
                        #define T_RR(o) snprintf(o, RL_NAME, "%s", rl_raw("point_3_1", 9) ? rl_raw("point_3_1", 9) : "")
                        T_RR(r1);
                        T_DK(0);
                        T_RR(r2);
                        gar_ensure(t_ses); T_RR(r3);
                        cfg_nrpool = 0; parse_rpool("dk", "dk_unit"); gar_ensure(t_ses); T_RR(r4);
                        T_DK(1);
                        gar_ensure(t_ses); T_RR(r5);
                        ok(ndk && !strcmp(r1, "dk_unit") && !strcmp(r2, "dk_unit") && !strcmp(r3, "army_unit") && !r4[0] && !strcmp(r5, "dk_unit"),
                           "relics: the regiment's pool (Pool_<tag> of the researched prog_hq_<tag>_doctrine) before the army's; "
                           "looked up again at the next campaign call; no regiment and no army pool: none");
                        for (int i = 0; i < ndk; i++) dk[i][RN_UNLOCK] = (uint8_t)dk0[i];
                        #undef T_DK
                        {   /* 0.24c: two regiments researched: the one with the most points, as GEM DefDoctrine counts */
                            static uint8_t sh[0x78], sn[NR][0x78]; static char sk[NR][64]; int snr = t_nr;
                            memcpy(sh, t_rhead, sizeof sh); memcpy(sn, t_rnode, sizeof sn); memcpy(sk, t_keys, sizeof sk);
                            static MsString rq[4]; static char rqs[4][64];
                            #define T_COST(i, c) (*(float *)(t_rnode[i] + RN_COST) = (float)(c))
                            #define T_REQ(i, a, n) (*(MsString **)(t_rnode[i] + RN_REQ) = &rq[a], *(MsString **)(t_rnode[i] + RN_REQ + 8) = &rq[(a) + (n)])
                            #define T_TAG(o) (g_rl_tagok = 0, snprintf(o, sizeof o, "%s", rl_tag()))
                            cfg_nrpool = 0; parse_rpool(ua, "army_unit"); parse_rpool("cad", "cad_unit"); parse_rpool("dk", "dk_unit");
                            t_res_reset();
                            t_res_add("prog_hq_cad_doctrine", 1); T_COST(0, 3);     /* 0 */
                            t_res_add("prog_hq_dk_doctrine", 1);  T_COST(1, 3);     /* 1 */
                            t_res_add("cad_lr", 1);               T_COST(2, 4);     /* 2: under cad */
                            t_res_add("dk_row_a", 1);             T_COST(3, 2);     /* 3: under dk */
                            t_res_add("dk_row_b", 0);             T_COST(4, 5);     /* 4: under dk, locked */
                            t_res_add("both_row", 1);             T_COST(5, 9);     /* 5: under both: none */
                            t_ms(&rq[0], rqs[0], "prog_hq_cad_doctrine"); t_ms(&rq[1], rqs[1], "prog_hq_dk_doctrine"); t_ms(&rq[2], rqs[2], "dk_row_a");
                            T_REQ(2, 0, 1); T_REQ(3, 1, 1); T_REQ(4, 2, 1); T_REQ(5, 0, 2);
                            char a1[12], a2[12], a3[12], a4[12], a5[12];
                            T_TAG(a1);                                              /* cad 7 / 2, dk 5 / 2 */
                            t_rnode[4][RN_UNLOCK] = 1; T_TAG(a2);                   /* dk 10 / 3 */
                            T_COST(4, 2); T_TAG(a3);                                /* cad 7 / 2, dk 7 / 3: more rows */
                            T_COST(3, 1); T_COST(4, 1); t_ms(&rq[3], rqs[3], "cad_lr"); T_REQ(3, 3, 1); T_TAG(a4);  /* dk_row_a under cad now; dk_row_b follows it */
                            for (int i = 0; i < 6; i++) t_rnode[i][RN_UNLOCK] = 0; T_TAG(a5);
                            ok(!strcmp(a1, "cad") && !strcmp(a2, "dk") && !strcmp(a3, "dk") && !strcmp(a4, "cad") && !strcmp(a5, ua),
                               "relics: two regiments researched: the most research points under one doctrine (rows reached through requirements, "
                               "rows under two doctrines count for none), then the most rows; none: the army's pool");
                            #undef T_COST
                            #undef T_REQ
                            #undef T_TAG
                            memcpy(t_rhead, sh, sizeof sh); memcpy(t_rnode, sn, sizeof sn); memcpy(t_keys, sk, sizeof sk); t_nr = snr;
                            *(uint8_t **)(t_robj + R_HEAD) = t_rhead; g_rl_tagok = 0;
                        }
                        #undef T_RR
                        cfg_nrpool = 0; gar_ensure(t_ses);
                    }
                    {
                        int good = 1;
                        for (int n = 1; n <= 10; n++) {
                            const int want[10] = {60,46,34,24,16,10,n<=8?6:n==9?5:4,n<=8?4:3,2,1};
                            int sum = 0, counts[10] = {0};
                            for (int i = 0; i < n; i++) sum += want[i];
                            for (int i = 0; i < sum * 2; i++) {
                                int slot = rl_choose((uint64_t)i, n);
                                if (slot < 0 || slot >= n) good = 0;
                                else counts[slot]++;
                            }
                            for (int i = 0; i < n; i++) if (counts[n-1-i] != want[i]*2) good = 0;
                        }
                        ok(good, "relics: exact newest-first shares at all ten unlock counts");
                    }
                    {   /* 0.24b: entry@N opens at N played games */
                        int g0 = g_gs_games; cfg_nrpool = 0;
                        parse_rpool(ua, " early , mid@10, late @ 26 ");
                        int pg = cfg_rpool[0].n == 3 && cfg_rpool[0].g[0] == 0 && cfg_rpool[0].g[1] == 10 && cfg_rpool[0].g[2] == 26 && !strcmp(cfg_rpool[0].e[2], "late");
                        int seen[3][3] = { { 0 } }, bad = 0;
                        const int at[3] = { 0, 10, 30 };
                        for (int t = 0; t < 3; t++) {
                            g_gs_games = at[t];
                            for (int i = 0; i < t_nmap; i++) {
                                const MsString *pn = pt_name(t_map[i]); const char *e = rl_raw(ms_cstr(pn), pn->size);
                                if (!e) continue;
                                int k = !strcmp(e, "early") ? 0 : !strcmp(e, "mid") ? 1 : !strcmp(e, "late") ? 2 : -1;
                                if (k < 0 || (k == 1 && at[t] < 10) || (k == 2 && at[t] < 26)) bad = 1; else seen[t][k]++;
                            }
                        }
                        cfg_nrpool = 0; parse_rpool(ua, "late@26"); g_gs_games = 5;
                        int none = !rl_raw("point_3_1", 9);
                        ok(pg && !bad && seen[0][0] && seen[2][2] && none, "relics: entry@N: drawn only from N played games on; none open: no relic yet");
                        g_gs_games = g0; cfg_nrpool = 0;
                    }
                    /* the battle: every world a relic; the pool holds one research row and one unknown unit */
                    cfg_nrpool = 0; parse_rpool(ua, "prog_stc_cache");
                    t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_3_1"); t_take(t_ses); t_nvar = 0; gv("@cl:sync");
                    int b1 = var_get("cl_cond") == CD_RELIC;
                    { static const char *nl[] = { "prog_hotshot" }; t_list_set(nl, 1); }
                    collect_research(); const uint8_t *rn = res_node("prog_stc_cache", 14); if (rn) ((uint8_t *)rn)[RN_UNLOCK] = 0;
                    int lst = t_listed("prog_stc_cache");
                    *(int32_t *)(t_ses + S_GAMES) = 8; hk_finish(t_ses, 0);
                    b1 &= rl_find("point_3_1", 9) < 0 && cd_of("point_3_1", 9) == CD_RELIC;
                    *(int32_t *)(t_ses + S_GAMES) = 9; hk_finish(t_ses, 1);
                    int k0 = rl_find("point_3_1", 9);
                    b1 &= k0 >= 0 && g_gs.rl[k0].given == 0 && !strcmp(g_gs.rl[k0].e, "prog_stc_cache") && cd_of("point_3_1", 9) == CD_NONE;
                    collect_research(); rn = res_node("prog_stc_cache", 14);
                    b1 &= rn && rn[RN_UNLOCK] == 1 && (lst || t_listed("prog_stc_cache"));
                    ok(b1, "relics: cl_cond 3 on a relic world; a lost battle leaves it; the first won battle claims it and unlocks its research row");
                    t_gar_fresh(); gar_ensure(t_ses); t_nvar = 0; gv("@cl:sync");
                    {   /* 0.28: an older save (8 played games) of the same campaign: the world is a relic world again and nothing waits; the newest save
                           keeps its claim; a battle fought from the older save drops it */
                        int32_t *pg = (int32_t *)(t_ses + S_GAMES); int keep = *pg, n0 = g_gs.nrl, kg = rl_find("point_3_1", 9) >= 0 ? g_gs.rl[rl_find("point_3_1", 9)].games : -1;
                        *pg = 8; gar_ensure(t_ses);
                        int o1 = rl_find("point_3_1", 9) < 0 && cd_of("point_3_1", 9) == CD_RELIC && g_gs.nrl == n0 && kg > 8;
                        *pg = keep; gar_ensure(t_ses);
                        int o2 = rl_find("point_3_1", 9) >= 0 && cd_of("point_3_1", 9) == CD_NONE;
                        char back[8192]; size_t bn = 0; FILE *bf = fopen(g_gs.file, "rb"); if (bf) { bn = fread(back, 1, sizeof back, bf); fclose(bf); }
                        *pg = 8; later_drop(t_ses, 8);
                        int o3 = g_gs.nrl == n0 - 1;
                        *pg = keep; gar_ensure(t_ses);
                        int o4 = rl_find("point_3_1", 9) < 0 && cd_of("point_3_1", 9) == CD_RELIC;
                        bf = fopen(g_gs.file, "wb"); if (bf) { fwrite(back, 1, bn, bf); fclose(bf); }
                        t_gar_fresh(); gar_ensure(t_ses);
                        ok(bn && bn < sizeof back && o1 && o2 && o3 && o4, "relics 0.28: open again in an older save, kept for the newest one, dropped when the older save is played on");
                    }
                    {   /* 0.28: the session is gone (left campaign): nothing is read from it */
                        uint8_t *pb = PTRV(t_ses, S_POINTS); t_take(t_ses);
                        int s1 = live_ses() == t_ses;
                        PTRV(t_ses, S_POINTS) = NULL;
                        int s2 = live_ses() == NULL && g_ses == NULL && cl_garrison_doctrine(NULL) == 0;
                        PTRV(t_ses, S_POINTS) = pb; t_take(t_ses);
                        ok(s1 && s2, "0.28: a session whose point list is gone is not used any more");
                    }
                    k0 = rl_find("point_3_1", 9);
                    ok(k0 >= 0 && g_gs.rl[k0].given == 0 && var_get("cl_cond") == 0 && !strcmp(g_gs.rl[k0].e, "prog_stc_cache"),
                       "relics: the claim is kept in the store: after a reload the world has no condition and the squad still waits");
                    char ct[160];
                    cd_line(t_map[0], ct, sizeof ct);
                    {
                        uint8_t *held = t_find("point_2_2"); char was = T_OWN(held);
                        t_own("point_2_2", 'a');
                        int own = (int)((held - t_map[0]) / P_SIZE);
                        cd_line(held, ct, sizeof ct);
                        ok(own >= 0 && !strcmp(ct, "STC PRESENT: prog_stc_cache"), "relics: the map's line \"STC PRESENT: <unit>\"");
                        char lg[117]; memset(lg, 'x', 111); strcpy(lg + 111, "</c>)"); t_label = lg;
                        if (own >= 0) cd_line(t_map[own], ct, sizeof ct);
                        t_label = NULL;
                        t_own("point_2_2", was);
                        ok(strlen(ct) == 13 + 116 && !strcmp(ct + strlen(ct) - 5, "</c>)"), "0.35: a 116-byte unit name (ru / ua) is not cut");
                    }
                    {   /* 0.27: the unit the map named is the one won: the engine counts the battle before the claim, and that opens more entries */
                        int nrl0 = g_gs.nrl, good = 1, moved = 0; t_countgames = 1;
                        for (int gm = 0; gm < 12; gm++) {
                            char was[RL_NAME], now[RL_NAME], spec[200]; const char *e;
                            int o = 0; for (int q = 0; q < 2 + gm; q++) o += snprintf(spec + o, sizeof spec - o, "%su%d%s", q ? ", " : "", q, "");
                            snprintf(spec + o, sizeof spec - o, ", ux@%d, uy@%d, uz@%d", 20 + gm + 1, 20 + gm + 1, 20 + gm + 1);
                            cfg_nrpool = 0; parse_rpool(ua, spec); g_gs.nrl = 0;
                            *(int32_t *)(t_ses + S_GAMES) = 20 + gm; g_gs_games = 20 + gm;
                            e = rl_raw("point_3_1", 9); snprintf(was, sizeof was, "%s", e ? e : "");
                            hk_finish(t_ses, 1);
                            g_gs_games = 21 + gm; e = rl_raw("point_3_1", 9); snprintf(now, sizeof now, "%s", e ? e : "");
                            moved += strcmp(was, now) != 0;
                            good &= was[0] && g_gs.nrl == 1 && !strcmp(g_gs.rl[0].e, was) && g_gs.rl[0].games == 21 + gm;
                        }
                        t_countgames = 0; g_gs.nrl = nrl0;
                        ok(good && moved, "relics: the unit won is the one the battle was fought for, also when this battle opens more of the pool");
                    }
                    /* the free squad */
                    void *nc0 = (void *)f_nameCtor, *nd0 = (void *)f_nameDtor;
                    f_nameCtor = t_nameCtor; f_nameDtor = t_nameDtor;
                    f_buy = t_buy; f_cost = t_cost; f_lookup = t_lookup; f_squads = t_squads;
                    g_buy_ses = 0x1D8; g_buy_res = g_buy_ses + S_RES;
                    uint8_t *cv = (uint8_t *)&t_page;
                    float *res = (float *)(t_ses + S_RES);
                    res[0] = 50; res[1] = 0; res[2] = 7; res[3] = 3;
                    g_gs.nrl = 0;
                    #define T_RL(pt_, e_) do { int k_ = g_gs.nrl++; memset(&g_gs.rl[k_], 0, sizeof g_gs.rl[k_]); strcpy(g_gs.rl[k_].pt, pt_); strcpy(g_gs.rl[k_].e, e_); g_gs.rl[k_].games = 9; } while (0)
                    T_RL("point_3_1", "relic_a"); T_RL("point_3_2", "relic_b"); T_RL("point_4_1", "nothing_here");
                    t_nsq = 0; t_sq_sync(); t_buys = 0;
                    *(int32_t *)(t_ses + S_GAMES) = 9;
                    int g0 = rl_grant(cv);
                    int gr = g0 == 0 && t_buys == 0 && g_gs.rl[0].given == 0;
                    t_sq_add(11, t_unitB); t_sq_add(12, t_unitB);
                    int g1 = rl_grant(cv);
                    gr &= g1 == 2 && t_buys == 2 && f2i(res[0]) == 50 && f2i(res[1]) == 0 && f2i(res[2]) == 7 && f2i(res[3]) == 3;
                    gr &= g_gs.rl[0].given == 1 && g_gs.rl[0].sq == 101 && g_gs.rl[0].nw == 2 && rl_sq_unit(t_unitA) == 1;
                    gr &= g_gs.rl[1].given == 1 && g_gs.rl[1].sq == 102 && rl_sq_unit(t_unitB) == 3 && g_gs.rl[2].given == 3;
                    ok(gr, "relics: no free squad before the army is loaded; then one squad each, paid back (resources as before, also when they were short); "
                           "the entry also as <entry>(<army>); an unknown entry is given up");
                    int g2 = rl_grant(cv);
                    t_sq_drop(101);
                    int g3 = rl_grant(cv);
                    ok(g2 == 0 && g3 == 0 && t_buys == 2 && g_gs.rl[0].given == 4, "relics: given once; a free squad sold (the rest of the army still there) is not given again");
                    #define T_PID() do { for (int i_ = 0; i_ < g_gs.nrl; i_++) g_gs.rl[i_].pid ^= 1; } while (0)      /* another game process */
                    #define T_ARMY(...) do { static const struct { uint32_t id; int a; } q_[] = { __VA_ARGS__ }; t_nsq = 0; t_sq_sync(); for (size_t i_ = 0; i_ < sizeof q_ / sizeof *q_; i_++) t_sq_add(q_[i_].id, q_[i_].a ? t_unitA : t_unitB); } while (0)
                    {   /* 0.27: the same after a restart of the game, from the store, the sale seen by the page */
                        res[0] += 150;                                                          /* the sale's money */
                        T_RL("point_5_1", "relic_a"); g_gs.rl[3].given = 1; g_gs.rl[3].sq = 777; g_gs.rl[3].pid = (unsigned)GetCurrentProcessId(); g_gs.rl[3].nw = 1; g_gs.rl[3].w[0] = 11;
                        t_sq_add(777, t_unitA); rl_watch(cv); int s0 = g_gs.rl[3].given == 1;
                        t_sq_drop(777); rl_watch(cv); int s1 = g_gs.rl[3].given == 4;
                        t_gar_fresh(); gar_ensure(t_ses); s1 &= g_gs.nrl == 4 && g_gs.rl[3].given == 4 && g_gs.rl[0].given == 4;
                        T_PID();
                        t_nsq = 0; t_sq_add(601, t_unitB); int gz = rl_grant(cv);
                        ok(s0 && s1 && gz == 0 && t_buys == 2 && g_gs.rl[0].given == 4 && g_gs.rl[3].given == 4, "relics: a sold free squad is not given again after the game is started anew");
                        res[0] -= 150;
                    }
                    /* 0.35: relic_a alone; army 11 B, 12 B before the grant */
                    ULONGLONG tk = 100000;
                    #define T_FIRST() do { g_gs.nrl = 0; T_RL("point_3_1", "relic_a"); T_ARMY({ 11, 0 }, { 12, 0 }); t_buys = 0; rl_grant(cv); } while (0)
                    T_FIRST(); int f0 = t_buys == 1 && g_gs.rl[0].given == 1 && g_gs.rl[0].n0 == 2 && g_gs.rl[0].had == 0 && g_gs.rl[0].r0[0] == 50 && g_gs.rl[0].r0[3] == 3;
                    t_gar_fresh(); gar_ensure(t_ses); f0 &= g_gs.nrl == 1 && g_gs.rl[0].n0 == 2 && g_gs.rl[0].r0[0] == 50 && g_gs.rl[0].r0[2] == 7 && g_gs.rl[0].nw == 2;
                    ok(f0, "0.35: the store notes the army and the resources just before the grant");
                    for (int same = 0; same < 2; same++) {                                      /* a restart, or the save loaded again from the menu */
                        T_FIRST(); if (!same) T_PID();
                        t_nsq = 0; t_sq_sync(); rl_tick(cv, tk += 1000); rl_tick(cv, tk += 1000); int e1 = t_buys == 1 && g_gs.rl[0].given == 1 && g_rl_armed;
                        T_ARMY({ 201, 0 }, { 202, 0 }, { 203, 1 }); rl_tick(cv, tk += 1); e1 &= !g_rl_armed;
                        rl_tick(cv, tk += 1000); rl_grant(cv);
                        ok(e1 && t_buys == 1 && rl_sq_unit(t_unitA) == 1 && g_gs.rl[0].given == 1, same ? "0.35 the player's bug: the save loaded again from the menu, the army arriving late: NO second free squad"
                                                                                                        : "0.35 the player's bug: game restarted between two battles, the army arriving late: NO second free squad");
                        t_sq_drop(203); res[0] += 150; rl_tick(cv, tk += 1000); int e2 = g_gs.rl[0].given == 4; rl_grant(cv);
                        T_PID(); T_ARMY({ 301, 0 }, { 302, 0 }); rl_grant(cv);
                        ok(e2 && t_buys == 1 && g_gs.rl[0].given == 4, "0.35: sold after that load: seen as sold, not given again, also after another restart");
                        res[0] -= 150; T_PID(); T_ARMY({ 401, 0 }, { 402, 0 }); rl_grant(cv);
                        ok(t_buys == 2 && g_gs.rl[0].given == 1 && rl_sq_unit(t_unitA) == 1, "0.35: left without saving the sale: the save is from before the grant, the squad is given again");
                    }
                    T_FIRST(); T_PID(); t_nsq = 0; t_sq_sync(); rl_tick(cv, tk += 1000); T_ARMY({ 201, 0 }, { 202, 0 }); int n1 = rl_tick(cv, tk += 1);
                    ok(n1 == 1 && t_buys == 2 && rl_sq_unit(t_unitA) == 1 && !g_rl_armed, "0.35: a save made before the grant: given again on the page, in the Update in which the army arrives");
                    /* the army had a squad of that unit before */
                    g_gs.nrl = 0; T_RL("point_3_1", "relic_a"); T_ARMY({ 11, 1 }, { 12, 0 }); t_buys = 0; rl_grant(cv); int h0 = t_buys == 1 && g_gs.rl[0].had == 1;
                    T_PID(); T_ARMY({ 201, 1 }, { 202, 0 }); rl_grant(cv); h0 &= t_buys == 2 && rl_sq_unit(t_unitA) == 2;
                    T_PID(); T_ARMY({ 211, 1 }, { 212, 0 }, { 213, 1 }); rl_grant(cv);
                    ok(h0 && t_buys == 2, "0.35: an older squad of the same unit does not hide that the free one is missing, nor does it give one too many");
                    t_sq_drop(211); res[0] += 150; rl_grant(cv); T_PID(); T_ARMY({ 221, 1 }, { 222, 0 }); rl_grant(cv); rl_grant(cv); res[0] -= 150;
                    ok(t_buys == 2, "0.35: the older squad of that unit sold and saved: no new free squad");
                    T_FIRST(); T_PID(); T_ARMY({ 201, 0 }, { 203, 1 }); rl_grant(cv);
                    ok(t_buys == 1 && g_gs.rl[0].given == 1 && g_gs.rl[0].sq == 203, "0.35: another squad gone without any money: the free one is there, nothing given");
                    /* every witness sold first, then the free squad */
                    T_FIRST(); t_sq_add(13, t_unitB); t_sq_drop(11); t_sq_drop(12); res[0] += 300; rl_grant(cv); t_sq_drop(g_gs.rl[0].sq); res[0] += 150; rl_grant(cv); rl_grant(cv); res[0] -= 450;
                    ok(t_buys == 1, "0.35: the rest of the old army sold first, then the free squad: not given again");
                    /* records of an older dll: no note */
                    g_gs.nrl = 0; T_RL("point_3_1", "relic_a"); g_gs.rl[0].given = 1; g_gs.rl[0].sq = 5; g_gs.rl[0].nw = 1; g_gs.rl[0].w[0] = 6; g_gs.rl[0].pid = 1; t_buys = 0;
                    gar_save(); t_gar_fresh(); gar_ensure(t_ses); int o1 = g_gs.nrl == 1 && g_gs.rl[0].n0 == 0 && g_gs.rl[0].sq == 5 && g_gs.rl[0].w[0] == 6;
                    t_nsq = 0; t_sq_sync(); rl_grant(cv); T_ARMY({ 501, 1 }, { 503, 0 }); rl_grant(cv); o1 &= t_buys == 0 && g_gs.rl[0].sq == 501;
                    g_gs.rl[0].pid = 1; T_ARMY({ 502, 0 }); rl_grant(cv);
                    ok(o1 && t_buys == 1 && g_gs.rl[0].given == 1 && g_gs.rl[0].n0 == 1, "0.35: a store line of 0.24-0.34: judged by the unit alone, as before, but only with the army loaded");
                    g_gs.nrl = 0; T_RL("point_3_1", "relic_a"); g_gs.rl[0].given = 1; g_gs.rl[0].sq = 5; g_gs.rl[0].nw = 1; g_gs.rl[0].w[0] = 6; g_gs.rl[0].pid = 1; t_buys = 0;
                    T_ARMY({ 501, 1 }, { 503, 0 }, { 504, 0 }); rl_grant(cv); t_sq_drop(503); t_sq_drop(504); t_sq_drop(501); res[0] += 450; t_sq_add(510, t_unitB); rl_grant(cv); T_PID(); T_ARMY({ 601, 0 }); rl_grant(cv); res[0] -= 450;
                    ok(t_buys == 0 && g_gs.rl[0].given == 4, "0.35: such a record is noted at its first load: sold later in that turn, not given again");
                    /* no squad survived the battle: given with the first purchase; the evening is not saved, another unit is bought first */
                    for (int own = 0; own < 3; own++) {                     /* 2: research bought before the first purchase, with and without an Update */
                        float r1[4]; memcpy(r1, res, sizeof r1); res[0] = 3000; res[1] = 50; res[2] = 70;
                        g_gs.nrl = 0; T_RL("point_3_1", "relic_a"); t_buys = 0; t_nsq = 0; t_sq_sync(); rl_tick(cv, tk += 1000);
                        if (own == 2) { res[3] -= 5; rl_tick(cv, tk += 1000); res[3] -= 5; }
                        res[0] -= 500; res[1] -= 2; t_sq_add(701, own == 1 ? t_unitA : t_unitB); rl_tick(cv, tk += 1000); int w1 = t_buys == 1 && g_gs.rl[0].given == 1 && g_gs.rl[0].r0[0] == 3000 && g_gs.rl[0].had == 0;
                        T_PID(); res[0] = 3000; res[1] = 50; res[3] = r1[3]; t_nsq = 0; t_sq_sync(); rl_tick(cv, tk += 1000);
                        t_costmp = 120; res[0] -= 120; res[1] -= 2; t_sq_add(801, own == 1 ? t_unitB : t_unitA); rl_tick(cv, tk += 1000); t_costmp = 500;
                        ok(w1 && t_buys == 2 && g_gs.rl[0].given == 1, own == 2 ? "0.35: the same, research bought first" : own ? "0.35: the same, the first purchase being the relic's own unit" : "0.35: no squad survived, the first evening not saved, another unit bought first: the free squad is still given");
                        memcpy(res, r1, sizeof r1);
                    }
                    /* two relics given at once; a later battle */
                    g_gs.nrl = 0; T_RL("point_3_1", "relic_a"); T_RL("point_3_2", "relic_b"); T_RL("point_4_1", "nothing_here"); T_ARMY({ 11, 0 }, { 12, 0 }); t_buys = 0; rl_grant(cv);
                    T_PID(); T_ARMY({ 301, 0 }, { 302, 0 }); int g4 = rl_grant(cv);
                    ok(g4 == 2 && t_buys == 4 && rl_sq_unit(t_unitA) == 1 && rl_sq_unit(t_unitB) == 3, "relics: the army loaded from a save made before the grant: both squads given again");
                    *(int32_t *)(t_ses + S_GAMES) = 10; T_ARMY({ 401, 0 }); int g5 = rl_grant(cv); *(int32_t *)(t_ses + S_GAMES) = 9;
                    T_PID(); T_ARMY({ 511, 1 }, { 512, 0 }, { 513, 0 }, { 514, 0 }); int g6 = rl_grant(cv);
                    ok(g5 == 0 && g6 == 0 && t_buys == 4, "relics: after a later battle never again; another game process with both squads in the army: nothing");
                    #undef T_FIRST
                    #undef T_ARMY
                    #undef T_PID
                    t_buy_refuse = 1; g_gs.rl[0].given = 0; int g8 = rl_grant(cv); t_buy_refuse = 0;
                    ok(g8 == 0 && g_gs.rl[0].given == 3 && f2i(res[0]) == 50, "relics: a refused buy: resources as before, given up");
                    t_gar_fresh(); gar_ensure(t_ses);
                    int st = g_gs.nrl == 3 && g_gs.rl[1].given == 1 && g_gs.rl[1].nw >= 1 && g_gs.rl[1].pid == (unsigned)GetCurrentProcessId() && !strcmp(g_gs.rl[2].e, "nothing_here");
                    ok(st, "relics: the store keeps world, unit, state, process and squads of every relic");
                    /* Both sides of the first-unlock boundary, then a blind capture in a fresh campaign. */
                    {
                        int savedgames = *(int32_t *)(t_ses + S_GAMES), att = t_ses[S_ATTACK];
                        int savedid = t_sqid;
                        uint8_t *p = t_find("point_3_1");
                        char side = T_OWN(p);
                        void *oldfinish = (void *)orig_finish;
                        orig_finish = t_finish_take; t_ses[S_ATTACK] = 1;
                        t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_3_1");
                        cfg_nrpool = 0; parse_rpool(ua,"relic_a@4");
                        g_gs.nrl = g_gs.nsc = 0;
                        *(int32_t *)(t_ses + S_GAMES) = 3; t_own("point_3_1",'b'); gar_ensure(t_ses);
                        int before = cd_of_pt(p) != CD_RELIC;
                        hk_finish(t_ses,1); gar_ensure(t_ses);
                        ok(before && g_gs.nrl==0 && cd_shown(p)==CD_RELIC,
                           "0.33 reproduction: fourth win opens the first relic AFTER capture without a grant");
                        cfg_nrpool = 0; parse_rpool(ua,"relic_a@0, relic_b@6");
                        *(int32_t *)(t_ses + S_GAMES) = 0; t_own("point_3_1",'b'); g_gs.nsc=0;
                        gar_ensure(t_ses); rl_seed(t_ses,g_gs.key);
                        uint64_t seed = rl_seeded_roll("point_3_1",9);
                        int hidden = !gar_scouted("point_3_1",9) && cd_shown(p)==CD_NONE && cd_of_pt(p)==CD_RELIC;
                        t_nsq=0; t_sq_add(11,t_unitB); t_buys=0;
                        hk_finish(t_ses,1); gar_ensure(t_ses);
                        int claim = g_gs.nrl==1 && g_gs.rl[0].games==1 && !strcmp(g_gs.rl[0].e,"relic_a") && cd_shown(p)==CD_NONE;
                        int first=rl_grant(cv), again=rl_grant(cv);
                        {
                            uint8_t old=p[P_AVAIL]; p[P_AVAIL]=0;
                            unsigned idx=(unsigned)((p-t_map[0])/P_SIZE);
                            int valid=inspect_at(t_ses,idx)==p && !inspect_at(t_ses,MAX_PTS);
                            char kind[80]; Brief info;
                            uint8_t ss[sizeof t_ses], ps[sizeof t_map];
                            memcpy(ss,t_ses,sizeof ss); memcpy(ps,t_map,sizeof ps);
                            inspect_toggle(p); inspect_brief(&info,t_ses,p,kind,sizeof kind,1,1);
                            valid &= !strcmp(g_inspect,"point_3_1") && !strcmp(info.force,"STC awarded: relic_a") &&
                                     *info.support && *info.support2 && !*info.risk && !*info.badge;
                            inspect_toggle(p);
                            valid &= !*g_inspect && !memcmp(ss,t_ses,sizeof ss) && !memcmp(ps,t_map,sizeof ps);
                            p[P_AVAIL]=1; valid &= !inspect_at(t_ses,idx);
                            p[P_AVAIL]=0; t_own("point_3_1",'b'); valid &= !inspect_at(t_ses,idx);
                            t_own("point_3_1",'a'); p[P_AVAIL]=old;
                            ok(valid,"0.34: inspection leaves point and session bytes intact, rejects enemies and active defence");
                        }
                        ok(hidden && claim && first==1 && !again && t_buys==1 && rl_sq_unit(t_unitA)==1,
                           "0.34: unscouted first win on a seeded world awards the starting unit exactly once");
                        t_gar_fresh(); gar_ensure(t_ses);
                        ok(g_rl_count>0 && seed==rl_seeded_roll("point_3_1",9) && rl_find("point_3_1",9)>=0 &&
                           !rl_grant(cv) && cd_shown(p)==CD_NONE, "0.34: reload preserves seed and claim without a duplicate squad");
                        t_sqid=savedid; orig_finish=(void *)oldfinish; t_own("point_3_1",side);
                        t_ses[S_ATTACK]=(uint8_t)att; *(int32_t *)(t_ses + S_GAMES)=savedgames;
                    }
                    {   /* 0.40: the engine hands over two enemy worlds when the route through 5_1 falls.
                           The attack itself and both cut-off worlds have the same STC. */
                        int gm = *(int32_t *)(t_ses + S_GAMES), att = t_ses[S_ATTACK], oldid = t_sqid;
                        int bank = g_gs.bank, caches = g_gs.ncu;
                        float keep[4]; memcpy(keep, res, sizeof keep);
                        void *of = (void *)orig_finish; orig_finish = t_finish_take;
                        cfg_nrpool = 0; parse_rpool(ua, "relic_a@0, relic_b@6");
                        cfg_rl_chance = 100; g_gs.nsc = g_gs.nrl = 0; gar_save();
                        *(int32_t *)(t_ses + S_GAMES) = 5; t_ses[S_ATTACK] = 1;
                        t_own("point_2_1 point_2_2 point_3_2 point_4_2", 'a');
                        t_own("point_3_1 point_4_1 point_5_1", 'b');
                        t_cutoff = 1; t_relink(t_ses);
                        int pre = !g_gs.nrl && T_OWN(t_find("point_3_1")) == 'b';
                        t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_5_1");
                        t_nsq = 0; t_sq_sync(); t_buys = 0;
                        hk_finish(t_ses,1); t_ses[S_ATTACK] = 0;
                        int direct = g_gs.nrl == 1 && rl_find("point_5_1",9) >= 0;
                        t_relink(t_ses);
                        int w=0, l=0;
                        ok(pre && direct && cut_shown(t_ses,&w,&l) && w==2 && !l && !rl_grant(cv) && !t_buys,
                           "0.40: a won attack cuts off two worlds and no squad is bought before the army arrives");
                        t_sq_add(11,t_unitB);
                        int gifts = rl_grant(cv);
                        int claims = g_gs.nrl == 3 && rl_find("point_4_1",9)>=0 && rl_find("point_3_1",9)>=0;
                        for (int i=0;i<g_gs.nrl;i++) claims &= g_gs.rl[i].games==6 && g_gs.rl[i].given==1 && !strcmp(g_gs.rl[i].e,"relic_a");
                        ok(claims && gifts==3 && rl_sq_unit(t_unitA)==3 && t_buys==3 && !memcmp(keep,res,sizeof keep) &&
                           bank==g_gs.bank && caches==g_gs.ncu && g_prize.kind==CD_RELIC && !strcmp(g_prize.e,"relic_a"),
                           "0.40: battle plus two unscouted cutoffs grant three pre-battle STCs, no extra resources, caches or scouts");
                        t_gar_fresh(); gar_ensure(t_ses); t_relink(t_ses);
                        int once = !rl_grant(cv) && t_buys==3;
                        t_own("point_4_1 point_3_1",'b'); t_relink(t_ses);
                        once &= !rl_grant(cv) && t_buys==3 && g_gs.nrl==3;
                        *(int32_t *)(t_ses + S_GAMES)=5;
                        t_own("point_4_1 point_3_1",'b'); t_relink(t_ses);
                        ok(!rl_grant(cv) && t_buys==3 && g_gs.nrl==3 && rl_find("point_3_1",9)<0,
                           "0.40: viewing an older handover keeps newer claims intact and adds no second record");
                        *(int32_t *)(t_ses + S_GAMES)=6;
                        t_ms((MsString *)(t_ses + S_POINT), wst[3], "point_3_1"); hk_finish(t_ses,1);
                        ok(once && !rl_grant(cv) && t_buys==3 && g_gs.nrl==3 && g_prize.kind==CD_NONE,
                           "0.40: reloading, replaying the handover and winning a later defence do not duplicate an STC");
                        bank = g_gs.bank; /* a defence just finished; measure the cutoffs from here */
                        g_gs.nrl = 0; cfg_rl_chance = 0; cfg_cd_chance = 100; cfg_cdw[0]=0;
                        t_own("point_4_1 point_3_1",'b'); t_relink(t_ses);
                        int dry = !rl_grant(cv) && !g_gs.nrl && !memcmp(keep,res,sizeof keep) && g_gs.ncu==caches;
                        cfg_cd_chance=0; cfg_ammoch=100;
                        t_own("point_4_1 point_3_1",'b'); t_relink(t_ses);
                        ok(dry && !rl_grant(cv) && !g_gs.nrl && !memcmp(keep,res,sizeof keep) && g_gs.ncu==caches && g_gs.bank==bank,
                           "0.40: cutoffs with supply or ammunition caches pay nothing");
                        cfg_cd_chance=20; cfg_ammoch=0; cfg_cdw[0]=1; cfg_rl_chance=100;
                        t_own("point_2_1 point_2_2 point_3_1",'b'); t_relink(t_ses);
                        ok(cut_shown(t_ses,&w,&l) && l>0 && !w && !rl_grant(cv) && !g_gs.nrl,
                           "0.40: no STC when the AI cuts the player off");
                        t_own("point_2_1 point_2_2 point_3_2 point_4_2 point_5_1",'a');
                        cfg_nrpool=0; parse_rpool(ua, "prog_stc_cache"); cfg_rl_grant=0;
                        { static const char *nl[] = { "prog_hotshot" }; t_list_set(nl,1); }
                        collect_research(); rn=res_node("prog_stc_cache",14); if (rn) ((uint8_t *)rn)[RN_UNLOCK]=0;
                        t_relink(t_ses);
                        ok(g_gs.nrl==2 && g_gs.rl[0].given==2 && t_listed("prog_stc_cache") && rn && rn[RN_UNLOCK] &&
                           !memcmp(keep,res,sizeof keep), "0.40: cutoff unlocks research even with free squads disabled");
                        cfg_rl_grant=1; t_cutoff=0; g_cut.games=-1; t_sqid=oldid;
                        orig_finish=(void *)of; t_ses[S_ATTACK]=(uint8_t)att; *(int32_t *)(t_ses+S_GAMES)=gm;
                    }
                    #undef T_RL
                    f_buy = NULL; f_cost = NULL; f_lookup = NULL; f_squads = NULL; g_buy_ses = g_buy_res = 0;
                    f_nameCtor = (NameCtorFn)nc0; f_nameDtor = (NameDtorFn)nd0;
                    cfg_nrpool = 0; cfg_rl_chance = 7;
                }
                DeleteFileA(g_gs.file);
                cfg_cond = 1; cfg_cd_chance = 20; cfg_cdw[0] = 1; cfg_cdw[1] = 1;
            }
        }
        /* warp storms */
        {
            int st1 = -1, ln1 = -1, good = 1, turns = 0, starts = 0, lens = 1, early = 0, gaps = 1;
            cfg_storm = 1; cfg_st_chance = 0;
            ok(!storm_span(77, 50, &st1, &ln1), "Chance=0: never a storm");
            cfg_st_chance = 100; cfg_st_min = 2; cfg_st_max = 2; cfg_st_first = 3; cfg_st_gap = 1;
            for (int g = 0; g < 30; g++) {
                int on = storm_span(77, g, &st1, &ln1), want = g >= 3 && (g - 3) % 3 < 2;
                good &= on == want && (!on || (ln1 == 2 && st1 == 3 + (g - 3) / 3 * 3));
            }
            ok(good, "Chance=100, 2 battles, Gap=1, FirstBattle=3: storms over battles 3-4, 6-7, 9-10 ...");
            cfg_st_chance = 12; cfg_st_min = 2; cfg_st_max = 3; cfg_st_first = 2; cfg_st_gap = 2;
            for (uint64_t key = 1; key <= 40; key++) {
                int prev_end = -10;
                for (int g = 0; g < 100; g++) {
                    if (!storm_span(key * 0x9E3779B97F4A7C15ull, g, &st1, &ln1)) continue;
                    turns++; early |= g < 2; lens &= ln1 >= 2 && ln1 <= 3 && g >= st1 && g < st1 + ln1;
                    if (g == st1) { starts++; gaps &= st1 >= prev_end + 2; prev_end = st1 + ln1; }
                }
            }
            ok(!early && lens && gaps && starts > 150 && starts < 500 && turns >= starts * 2 - 40,
               "the ini's default: a few storms a campaign, 2-3 battles each, none in the first two battles, a pause between two");
            /* on the map: the user attacks from hq_a + point_1_1 */
            cfg_st_chance = 100; cfg_st_min = 2; cfg_st_max = 2; cfg_st_first = 0; cfg_st_gap = 1;
            t_normal_map(); t_ses[S_ATTACK] = 1; t_cfg_map(1, 0, 1, 0, 0); *(int32_t *)(t_ses + S_GAMES) = 0;
            t_gar_fresh(); gar_ensure(t_ses); g_gs.st_start = 0; strcpy(g_gs.st_pt, "point_2_1");
            int adj = t_adj_count("point_2_1");
            t_relink(t_ses);
            ok(t_av_is("point_2_2") && g_storm.on && g_storm.left == 2 && !strcmp(g_storm.pt, "point_2_1") && g_storm.shut == 1 && t_adj_count("point_2_1") == adj,
               "a storm on an enemy world: it cannot be attacked; its links are untouched");
            *(int32_t *)(t_ses + S_GAMES) = 1; t_relink(t_ses);
            int second = t_av_is("point_2_2") && g_storm.left == 1;
            *(int32_t *)(t_ses + S_GAMES) = 2; t_relink(t_ses);
            ok(second && t_av_is("point_2_1 point_2_2") && !g_storm.on && !g_storm.pt[0], "it stays for its battles, then the world is open again");
            *(int32_t *)(t_ses + S_GAMES) = 0; t_own("point_2_2", 'a'); strcpy(g_gs.st_pt, "point_2_2"); g_gs.st_start = 0; t_relink(t_ses);
            ok(t_av_is("point_2_1") && g_storm.on && g_storm.shut == 3, "a storm on a user world: nothing can be attacked out of it (worlds with another way in stay open)");
            t_own("point_2_2", 'b'); strcpy(g_gs.st_pt, "point_1_1"); t_relink(t_ses);
            ok(t_av_is("point_2_1 point_2_2") && !g_storm.on && !strcmp(g_storm.pt, "point_1_1") && g_storm.left == 2, "a storm that would leave nothing to attack is not applied that turn");
            {
                char keep[SC_NAME];
                strcpy(g_gs.st_pt, "hq_b"); t_relink(t_ses);
                int drawn = !strcmp(g_gs.st_pt, "point_1_1") || !strcmp(g_gs.st_pt, "point_2_1") || !strcmp(g_gs.st_pt, "point_2_2");
                strcpy(keep, g_gs.st_pt);
                t_own("point_2_1 point_2_2 point_3_1", 'a'); *(int32_t *)(t_ses + S_GAMES) = 1; t_relink(t_ses);
                int stays = !strcmp(g_gs.st_pt, keep);
                t_gar_fresh(); gar_ensure(t_ses); stays &= !strcmp(g_gs.st_pt, keep) && g_gs.st_start == 0;
                *(int32_t *)(t_ses + S_GAMES) = 3; t_relink(t_ses);
                ok(drawn && stays && g_gs.st_start == 3 && strncmp(g_gs.st_pt, "hq_", 3) && g_gs.st_pt[0],
                   "the storm's world: drawn on the front, never a headquarters, the same for the whole storm (kept in the store), drawn anew for the next");
            }
            {   /* 0.35: one entry per storm */
                char w0[SC_NAME], w3[SC_NAME]; int32_t *pg = (int32_t *)(t_ses + S_GAMES);
                t_normal_map(); t_gar_fresh(); gar_ensure(t_ses); g_gs.nsh = 0; g_gs.st_pt[0] = 0;
                *pg = 3; t_relink(t_ses); strcpy(w3, g_gs.st_pt); int z = g_gs.st_start == 3;
                *pg = 0; t_relink(t_ses); strcpy(w0, g_gs.st_pt); z &= g_gs.st_start == 0;
                t_own("point_2_1 point_2_2 point_3_1 point_4_1", 'a'); t_gar_fresh();
                *pg = 4; t_relink(t_ses); z &= g_gs.st_start == 3 && !strcmp(g_gs.st_pt, w3);
                *pg = 1; t_relink(t_ses); z &= g_gs.st_start == 0 && !strcmp(g_gs.st_pt, w0);
                later_drop(t_ses, 1); int y = hist_get(g_gs.sh, g_gs.nsh, 0) && !hist_get(g_gs.sh, g_gs.nsh, 3);
                ok(z && y, "0.35: a storm stays on its world when another save of the campaign is opened; dropped when an older save is played on");
            }
            /* the user defends */
            t_normal_map(); t_own("point_2_1 point_2_2", 'a'); t_ses[S_ATTACK] = 0; *(int32_t *)(t_ses + S_GAMES) = 0;
            t_gar_fresh(); gar_ensure(t_ses); g_gs.st_start = 0; strcpy(g_gs.st_pt, "point_3_1");
            good = 1;
            for (uint32_t sd = 1; sd <= 40; sd++) { *(uint32_t *)(t_ses + S_RNG) = sd * 2654435761u; t_relink(t_ses); good &= t_av_is("point_2_2") && g_storm.on; }
            ok(good, "defence, a storm on the only enemy world beside a user world: the enemy attacks another world (40 draws)");
            strcpy(g_gs.st_pt, "point_2_2"); good = 1;
            for (uint32_t sd = 1; sd <= 40; sd++) { *(uint32_t *)(t_ses + S_RNG) = sd * 2654435761u; t_relink(t_ses); good &= t_av_is("point_2_1") && g_storm.on; }
            ok(good, "defence, a storm on a user world: it is not attacked (40 draws)");
            t_normal_map(); t_ses[S_ATTACK] = 0; t_gar_fresh(); gar_ensure(t_ses); g_gs.st_start = 0; strcpy(g_gs.st_pt, "point_1_1"); t_relink(t_ses);
            ok(t_av_is("point_1_1") && !g_storm.on, "defence, nothing else the enemy could attack: the storm is not applied");
            cfg_storm = 0; t_ses[S_ATTACK] = 1; strcpy(g_gs.st_pt, "point_2_1"); t_relink(t_ses);
            ok(t_av_is("point_2_1 point_2_2") && !g_storm.pt[0], "Storms=0: no storm");
        }
        DeleteFileA(file1); snprintf(tmp, sizeof tmp, "%s.tmp", file1); DeleteFileA(tmp);
        { char *sl = strrchr(file1, '\\'); if (sl) { *sl = 0; RemoveDirectoryA(file1); } }
        g_garDir[0] = 0; g_seed_fix = 0; world_defaults();
    }
    printf(t_bad ? "SOME FAILED\n" : "ALL OK\n");
    return t_bad;
}
#endif
