# Invictus Launcher

Starts *Call to Arms – Gates of Hell* (or its map editor) with the Invictus engine-extension DLLs
loaded into the process before the game runs its first line of code. Nothing in the game folder is
changed: start the game from Steam and it is untouched.

The DLLs are sealed into the exe. Players download one `Invictus.exe`, put it anywhere, and run it.
Every player in a multiplayer match needs the same launcher build (the code is shown in the window).
In a lobby the game says so itself: the launcher passes its version and build code to the game
(`INDOMITUS_LAUNCHER_VERSION`, `INDOMITUS_PAYLOAD`), `gem_lobbycheck` publishes them in the Steam lobby
and shows a message box when the host and a player differ.

## What it does on start

1. Extracts the embedded DLLs and their inis to `%LocalAppData%\Indomitus Launcher\payload\<code>\`,
   verifying every file against its SHA-256. Each DLL writes its own log into that folder.
2. Checks GitHub for a newer launcher and offers it (see *Auto-update*).
3. When you choose **Play** or **Editor**, the launcher starts Steam if needed, checks sign-in (see below), switches the
   marked mods on in the game profile (see `mods_marker=`), adds the mod's ability hotkeys that are
   missing from the profile's `keys.set` (see `hotkeys=`), starts the exe suspended, loads the DLLs,
   verifies they are in, then hides until the game exits. If a DLL fails to load the game is closed
   instead of running half-patched.
4. While the game runs: when you host a multiplayer game the game starts `call_to_arms_server.exe`.
   `gem_hostserver` (in the game) makes it start frozen and tells the launcher, which writes a second
   verified copy of the payload to `...\payload\<code>\server\` and loads the same DLLs into the
   server before its first instruction; then the server is let go. Should that not happen, the launcher
   still finds the server in the process list and loads the DLLs into it while it runs (late: a race
   with the server's script loading). This needs the launcher to stay open, so it does not happen with
   `--no-wait`.
5. When the game exits: gathers that run's logs (launcher, `game.log`, every DLL log, the host server's
   logs, a list of new crash dumps) into one file,
   `%LocalAppData%\Indomitus Launcher\logs\session_<date>_<time>_<exe>.log` (the newest 20 are kept).
   It is the file to ask players for; it contains `game.log`, so paths with the Windows user name.

`gem_launcher.log` next to the exe says what happened. Esc or the X closes the window;
`Invictus.exe --game` / `--editor` skip the window.

### Steam Offline Mode

Open Steam in Offline Mode and choose **Play** or **Editor**. If the launcher cannot confirm
sign-in for three seconds while Steam is running, the selected button changes to **Try Offline**.
Click it to try starting the game or editor with the current Steam session. If you are signing
in normally, wait and the launcher will continue automatically once Steam is ready.

For direct launch with Steam already open, use `Invictus.exe --game --steam-offline` or
`Invictus.exe --editor --steam-offline`. Steam and the game still handle authentication.

## Build

Windows, no Visual Studio needed:

```
build_zig.bat          release build  -> dist\Invictus Launcher.exe + dist\release\
build_zig.bat dev      DEV build: also loads dlls\*.dll next to the exe, reads a gem_launcher.ini next to it
```

The first run downloads the portable zig compiler (about 80 MB) into `zig\`. Everything the build
needs is in this repository:

| Path | What |
|---|---|
| `launcher\main.cpp` | the launcher (Win32, one file) |
| `launcher\payload\` | the DLLs and inis that get sealed in; every `.dll` here is injected, alphabetically |
| `launcher\lang\*.ini` | UI text, one file per language (`key=text`); English is the fallback |
| `launcher\res\` | background, logo, title font, button sounds |
| `gem_launcher.ini` | settings compiled into the exe (mods to enable, update URLs, …) |
| `tools\update_sign.c` | release signing / version stamping, built and run by `build_zig.bat` |
| `_dlls\` | source of each extension DLL, each with its own README |

Generated on every build and not committed: `launcher\payload.rc`, `payload.manifest`, `fonts.rc`,
`version.rc`, `settings.gen.ini`. `launcher\update_pubkey.h` is generated once and committed (public key only).

### The extension DLLs

Each DLL is built on its own and its `.dll` + `.ini` are committed in `launcher\payload\`, so the
launcher builds without rebuilding them. To rebuild one, run `build.bat payload` in its folder (it
compiles, then copies the two files into `launcher\payload\`), then `build_zig.bat`. The build
scripts use the `zig\` folder that `build_zig.bat` downloads. Where a `build.bat` has no `payload`
step, copy the `.dll` and `.ini` from its output folder by hand. `_dlls\_all_dlls_shotcurt\build_all_dlls.bat`
builds every payload DLL and gathers the files in its own folder (it copies nothing into `launcher\payload\`).

| Payload DLL | Folder under `_dlls\` | What it adds |
|---|---|---|
| `gem_audio` | `_indomitus_DLL_audio` | Adds 96 and 128 to Audio > Buffers. Defaults to 96 buffers and up to six copies of each sound. |
| `gem_boardfilter` | `_indomitus_DLL_boarder` | who may crew / board a vehicle, by `board_` / `boarder_` tags |
| `gem_bombbay` | `_indomitus_DLL_new_airstrike` | bomb-bay airstrikes |
| `gem_botlink` | `_indomitus_DLL_botlink` | Conquest bot Lua: squad orders and scene questions through `IsSquadTagged` (work in progress) |
| `gem_breedtags` | `_indomitus_DLL_BreedTags_0.5` | breed tags become unit tags; `breed_applied` event |
| `gem_camera` | `_indomitus_DLL_camera` | Adjust camera shake and unit outline intensity in Options > Game. |
| `gem_campaignlink` | `_indomitus_DLL_campaignlink` | Conquest: named worlds with garrisons, scouting and enemy invasions on the campaign map |
| `gem_cloth` | `_indomitus_DLL_cloth` | cloth capes and skirts: a particle grid drives the model's cloth bone chains every quant (visual, client only; the dedicated server is left alone) |
| `gem_conquestui` | `_indomitus_DLL_conquest_UI_changes` | dynamic campaign: portrait filter, inspector crash guard (the research tree preview and zoom moved to `gem_researchtree`) |
| `gem_contactdamage` | `_indomitus_DLL_contactdamage` | melee contact damage to a vehicle's body |
| `gem_costred` | `_indomitus_DLL_costred\src` | MP buy menu: cost in red when you cannot afford the unit |
| `gem_crewvoice` | `_indomitus_DLL_crewvoice\src` | voice lines for vehicles without a crew |
| `gem_defdoctrine` | `_indomitus_DLL_defdoctrine` | Conquest: the defenders placed on a map come from one regiment (doctrine) |
| `gem_doctrinefix` | `_indomitus_DLL_doctrinefix` | every player and bot starts a match with a doctrine of his own army (a lobby slot kept the doctrine of the army it had before) |
| `gem_fauna` | `_indomitus_DLL_gem_fauna` | creature units behave like infantry squads |
| `gem_flagpick` | `_indomitus_DLL_flagpick` | Conquest: the battle's flags and the attacker's entry side are picked together |
| `gem_flyer` | `_indomitus_DLL_flyer` | chassis types `flyer` (units that never land) and `airframe` (call-in aircraft on baked clips); a mod whose defs use them does not load without this DLL |
| `gem_forcefield` | `_indomitus_DLL_forcefield` | forcefields stop blasts, grenades and flame; the AI shoots them down |
| `gem_grenadeignore` | `_indomitus_DLL_grenadeignore` | units with a rule's tag (`astartes`, `gasmask`) do not run from grenades that cannot hurt them |
| `gem_hiveswarm` | `_indomitus_DLL_hiveswarm` | Conquest: tells the Tyranid swarm triggers the researched Hive Fleet Swarm level, its size and its owner |
| `gem_hmapguard` | `_indomitus_DLL_hmapguard\src` | stops the engine leaving stale heightmap patch records of tiny objects, skips one instead of crashing |
| `gem_hostserver` | `_indomitus_DLL_hostserver` | multiplayer: the host server starts frozen until the launcher has loaded the DLLs into it |
| `gem_itempen` | `_indomitus_DLL_itempierce` | rounds that pierce a worn item carry on into the wearer |
| `gem_killreward` | `_indomitus_DLL_killreward` | Conquest: kills earn points (Requisition, Skulls, Biomass, WAAAGH!, Zeal) and a store on the campaign page trades them for ammo, manpower and research |
| `gem_libdelay` | `_indomitus_DLL_libdelay` | the Units Library preview models run their entity `{delay}` blocks (random pauldrons / gear); game exe only |
| `gem_lobbycheck` | `_indomitus_DLL_lobbycheck` | multiplayer: a message when host and players run different launcher builds (not in `launcher\payload\`, never shipped) |
| `gem_melee` | `_indomitus_DLL_gem_melee` | melee stance, charge and auto-draw; fauna and vehicles chase melee targets; the AI holds armour-piercing fire it cannot get through; AI jump pack jumps |
| `gem_melta` | `_indomitus_DLL_melta` | melta weapons fire a short cone blast instead of a flying round; damage, burning and kill credit by script events per distance band |
| `gem_minesense` | `_indomitus_DLL_minesense` | units with a `mine_sense_<metres>` tag reveal enemy mines around them to their own side |
| `gem_minimapside` | `_indomitus_DLL_minimapside` | `{able "minimap" 0 enemy}`: takes a unit off the minimap of one side only (`enemy`, `ally`, `neutral`) |
| `gem_noprone` | `_indomitus_DLL_gem_noprone\source` | `cannot_lie` units never go prone by AI decision |
| `gem_pathing` | `_indomitus_DLL_pathing` | ground vehicles drive round corners instead of stopping and turning; the route search does fewer checks |
| `gem_repairfilter` | `_indomitus_DLL_repairfilter` | who may repair a vehicle, by `repair_by_` tags |
| `gem_researchtree` | `_indomitus_DLL_researchtree` | conquest research tree: unit preview, zoom, path highlight and "Requires" tooltip, section tabs, doctrine buttons, preview toggle, `;any` prerequisites. Replaces `gem_researchpath` (`_indomitus_DLL_research_path`) and the tree features of `gem_conquestui`: never ship it with `gem_researchpath` |
| `gem_revivefilter` | `_indomitus_DLL_revivefilter` | who may revive a downed soldier, by `revive_by_` tags |
| `gem_scriptext` | `_indomitus_DLL_scriptext` | script conditions, damage options and events |
| `gem_scripttags` | `_indomitus_DLL_scripttags` | script-set tags that drive the engine: `sensor_off` / `no_target` / `visor_off_`, bot recon airstrike, trailer tags, cargo loading, hatch. Replaces `gem_sensortags` (`_indomitus_DLL_sensortags`): never ship both |
| `gem_sessiondump` | `_indomitus_DLL_sessiondump` | diagnostic: a minidump at every exit (shipped switched off) |
| `gem_smokelauncher` | `_indomitus_DLL_smokelauncher` | the vehicle smoke launcher on crewless (`smoke_crewless`) and unarmed (`smoke_unarmed`) vehicles |
| `gem_spawnowner` | `_indomitus_DLL_spawnowner` | the word `owner` in `{spawn "x" "bone" x owner}`: kills by the spawned melee hit or flame count for the unit that made it, not as "world crush" |
| `gem_squadfollow` | `_indomitus_DLL_squadfollow` | squad members follow without restarting their run |
| `gem_stealthevents` | `_indomitus_DLL_stealthevents` | script events `{on "detected_by_enemy"}` and `{on "out_of_enemy_sight"}` on every unit |
| `gem_supplytags` | `_indomitus_DLL_gem_supplytags` | `supply_off` tag: that entity's supply zone resupplies nobody |
| `gem_targetprofile` | `_indomitus_DLL_targetprofile` | per-breed AI target profile: a `target_<name>` breed tag picks that class's ammo lists in `set\target\ammo.set` and its `{class}` selector rules |
| `gem_teamsound` | `_indomitus_DLL_teamsound\src` | per-player sound variants (`@side`, `@army`, `@who`) |
| `gem_teamtags` | `_indomitus_DLL_teamtags` | automatic `team<N>` tags by owning player |
| `gem_teleport` | `_indomitus_DLL_gem_teleport` | the `{teleport}` action (jetpacks), for AI units too through `gem_melee` |
| `gem_unithistory` | `_indomitus_DLL_unithistory` | Conquest: combat log and per-unit history (battles, kills, losses) on the army page |
| `gem_unitname` | `_indomitus_DLL_unitname` | personal names for units that are not soldiers, from `name_` def props |
| `gem_usercontrol` | `_indomitus_DLL_usercontrol\src` | `user_control` tagged units go to their player |
| `gem_weaponscript` | `_indomitus_DLL_new_weaponscript` | convergence, overcharge, guided projectiles |

### The mod list

Mods that carry the marker are looked for in `<game>\mods` and in the Steam Workshop folder. When this PC has more
than one, PLAY and OPEN THE MAP EDITOR first show the mod list (`ChooseMods` in `launcher\main.cpp`): one row per
mod with a tick box, its title from `mod.info`, its entry name and its folder. Ticked mods are enabled in the
profile for that start and unticked ones are taken out of the profile's mod list; at least one stays on. Ticking
"Save as my preset" stops the question: later starts use the saved ticks, until a marked mod turns up that the
preset has no answer for. The CHOOSE THE MODS TO LOAD button, shown when there are two or more marked mods, opens the
same list at any time.

The ticks are kept in `%LocalAppData%\Indomitus Launcher\mod_list.txt` (`ask=`, then `on=` / `off=` per mod). With
no ticks yet the list starts from the marked mods the game profile has enabled, else from one folder (the Workshop
one when both have some: a mod in both folders is usually the same mod twice). A start from the command line shows
no list and follows the same rules. Texts: `btn_mod_list`, `st_mod_list_*`, `mods_pick_*` in `launcher\lang\*.ini`.

## Versioning

`version=` in `gem_launcher.ini` is the one and only version. It appears in the title bar, the exe's file
properties and `update.ini` (and, in a dev build, as a red tag in the window); use it as the GitHub release
tag (`v0.9.4`). The build warns when it is not higher than the newest git tag.

Never edit `update.ini` by hand: it is signed when it is built, and any change (even the version
number) makes every launcher reject it.

## Auto-update (no server needed)

Launchers fetch `update.ini` from the newest GitHub release and offer a newer version. The download
is checked against the SHA-256 and the ECDSA signature in that manifest; only manifests signed with
the project key are accepted, so a hijacked download link cannot push someone else's exe.

Releasing a new version:

1. Commit and push your changes (GitHub Desktop: Commit, then Push origin).
2. Raise `version=` in `gem_launcher.ini` and **save** it.
3. Run `build_zig.bat`. Check that it prints the version you set.
4. On GitHub: **Draft a new release**, create the tag `v<version>` there, attach `Invictus.exe` and
   `update.ini` from `dist\release\`, leave "pre-release" unticked, and **Publish release**.
   Launchers see it on their next start.

Optional `update_min_version=` in `gem_launcher.ini`: launchers older than that cannot start the game
until they update (keeps every multiplayer peer on the same extension). Offline players are never
blocked.

**Signing key.** The first build creates `%USERPROFILE%\.indomitus\update_signing.key`. Back it up
and never share it or commit it. Lose it and launchers already installed can never update again.
Building on another PC: copy the key there, or point `INDOMITUS_SIGN_KEY` at it. The build refuses to
create a second key while `launcher\update_pubkey.h` exists.

### Building your own copy (forks)

`launcher\update_pubkey.h` is the public key of the official Invictus releases. For your own
launcher, delete that file and set your own `update_url=` / `update_exe_url=` (or leave them empty
to disable updates): the first build then creates your own key. Official launchers only accept
updates signed with the official key, so a fork can never update them.

## Settings (`gem_launcher.ini`)

| Key | Meaning |
|---|---|
| `mods_marker=` | words that mark a mod for the launcher (default `INVICTUS MOD LAUNCHER`; case, brackets, underscores and hyphens are ignored, so `[INVICTUS_MOD_LAUNCHER]` matches too): every local or Workshop mod with it in its `mod.info` `{desc "..."}` is switched on before launch, alphabetically by folder name |
| `mods_exclusive=` | 1 = switch every other mod off |
| `hotkeys=` | default keys for the mod's ability buttons, added to the profile's `keys.set` when the slot is missing there (`name=VALUE;name=VALUE`, a slot that exists is never changed; empty = off) |
| `mods_profile=` | profile id to edit; empty = the most recently saved profile, searched in both `Documents\my games\gates of hell\profiles` and `%LocalAppData%\digitalmindsoft\gates of hell\profiles` (the game uses either, depending on the PC) |
| `show_mod_folder_button=`, `show_disable_mods_button=` | hide the two developer buttons for end users |
| `show_features_button=` | 0 = hide the "Show the engine features" button |
| `require_steam=`, `steam_autostart=`, `steam_timeout_ms=` | the Steam check before launching |
| `update_url=`, `update_exe_url=`, `update_min_version=` | auto-update |
| `build_label=`, `subtitle=`, `title_font=`, `title_size=` | window text (`build_label`: title bar, and the red tag of a dev build) |
| `exe=`, `editor_exe=`, `appid=`, `args=` | game location (empty = found through Steam) and extra game arguments |
| `sound_hover=`, `sound_click=` | `embedded`, `none`, or a .wav path |
| `wait_for_exit=` | 1 (default) = the launcher stays open, hidden, until the game exits: needed for the session log and for the host server |
| `console=` | 1 = open a live log window |

## Icon and logo

`python tools\make_icon.py art.png` writes `launcher\icon.ico` (every size Windows uses);
`python tools\make_logo.py logo.png` writes `launcher\res\logo.bmp` (32-bit with alpha). Rebuild after.
