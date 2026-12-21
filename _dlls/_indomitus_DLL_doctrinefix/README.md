# GEM DoctrineFix 0.1 — every player gets a doctrine of his own army

Indomitus Launcher payload DLL (`gem_doctrinefix.dll` + `gem_doctrinefix.ini`). Game and hosted-game server
(`call_to_arms.exe`, `call_to_arms_server.exe`); not installed in the editor.

## The engine bug (1.069, found Dec 20 2026)

At game start the session client's `game:start` handler (`Multiplayer::eSessionClient`, virtual slot 43,
`mp_service_sessionclient.cpp`) walks the players:

| the slot holds | what the engine does |
|---|---|
| no army | random army of the mode, then a random doctrine of it (`Player #%d %s assigned random army %s`) |
| an army, no doctrine | a random doctrine of that army |
| an army **and** a doctrine | **keeps the doctrine, without checking that it belongs to the army** |

A lobby slot keeps its doctrine when its army is changed, and a Tyranid slot shows no doctrine picker, so a slot that
was Imperial Guard last match and is Tyranid now still says `ig_allaround` — every `d(tyr_leviathan)` unit stays
locked and that player (bot or human) can only buy the doctrine-free lines. Seen as Tyranid bots with 0 of 28 lines
(Dec 16) and, after the teams were swapped, three IG bots with 11 of 305 lines (Dec 20, `OFFERDUMP available=11`:
the two assassins, Banewolf, tarantulas, barrage spawners and Valkyries — the only IG lines without a doctrine).

## What the DLL does

The five vtable slots that hold the handler (`eSessionClient`, `eSteamSessionClient`, `eSessionMMClient`,
`eSessionLobbyClient`, `eReplaySessionClient`) are pointed at `hk_start`. Before the engine's handler it checks every
human and AI player (`type` 1 / 2, the same ones the engine handles):

- army empty, or doctrine empty → left to the engine (it assigns / rolls as before);
- doctrine in the list the engine offers that player (`GetDoctrinesForPlayer`: the army's doctrines of the mode's
  period, DLC-filtered for humans) → kept;
- doctrine **not** in that list → replaced by the engine's own `RandomDoctrine` pick for that player (`Fix=1`), or
  only logged (`Fix=0`);
- the engine offers no doctrine at all for that army → left as is (the engine's own roll would give an empty one too).

Then the engine's handler runs unchanged. The pick is the engine's, from the match seed, so every machine running the
DLL takes the same decision: a hosted game stays in step as long as every player uses the launcher (a client without
the DLL would keep the stale doctrine and see different units for sale).

Nothing is at a fixed address: the two random-doctrine call sites inside the handler are found by byte signature,
the handler's prologue from there, the vtable slots by the handler's address; `RandomDoctrine`'s head yields
`GetDoctrinesForPlayer` and the list destructor; the player offsets (`cfg+0x730/0x738` vector, `player+0x08` type,
`+0x0C` id, `+0x10` name, `+0x90` army Tag, `+0xF0` doctrine Tag) are confirmed by signatures inside the handler.
If anything is missing the log says what and nothing is installed.

## Log — `gem_doctrinefix.log` (next to the DLL in the payload folder; `_server` on a hosted game)

```
[GEM DoctrineFix 0.1] installed | game:start exe+0xC9A940 in 5 vtable slot(s) | GetDoctrinesForPlayer exe+0xC5FDA0 ...
start 1: game:start on session client 000001F2...
start 1: player #1 'Bot' (AI) army tyr doctrine tyr_leviathan: OK (offered: tyr_leviathan)
start 1: player #4 'Bot' (AI) army ig doctrine tyr_leviathan: NOT one of [ig_allaround, ig_defensive, ig_mechanized, ig_airborne] -> ig_mechanized
start 1: player #2 'Gustavo' (human) army tg: no doctrine, the engine rolls one
start 1: final  player #4 'Bot' (AI) army ig doctrine ig_mechanized
start 1: final  player #7 'Bot' (AI) army ork doctrine   <- EMPTY: this player can buy doctrine-free units only
```

With the TEMP PROBE still in `mp_purchase.lua`, the IG bots' `OFFERDUMP` should read `available` in the 70–100
range instead of 11 once the DLL runs.

## Build / test

`build.bat` (zig cc, `-target x86_64-windows-gnu -mcpu=baseline -O2`), `build.bat payload` copies into
`launcher\payload\`. `build.bat test <binaries\x64>` builds `dist\df_test.exe` and runs the rule on fake players
(valid kept, IG slot holding `tyr_leviathan` re-rolled, Tyranid slot holding `ig_allaround` re-rolled, empty / no
army / spectator / army without doctrines left, `Fix=0` leaves everything), then the finder and the vtable patch on
the game and server exes mapped from disk and "nothing found" on the editor exe.

1.069 addresses (Dec 20 2026): game `game:start` exe+0xC9A940, `GetDoctrinesForPlayer` +0xC5FDA0, `RandomDoctrine`
+0xC5FE70, `Tag::operator=` +0x565020, `~Tag` +0x565010, list dtor +0x565A30, slots +0x10DEEE8 / +0x10DF058 /
+0x10DF1C8 / +0x1161AC8 / +0x1161C38; server +0xA20200 / +0x9E46F0 / +0x9E47C0 / +0x37D690 / +0x37D680 / +0x37E0A0,
slots +0xDDDB50 / +0xDDDCC0 / +0xDDDE30 / +0xE45198 / +0xE45308.

`dist\gem_doctrinefix.dll` in this drop was cross-built with zig 0.17.1 (pip `ziglang`); `build.bat` rebuilds it with
the project's zig 0.14.0.
