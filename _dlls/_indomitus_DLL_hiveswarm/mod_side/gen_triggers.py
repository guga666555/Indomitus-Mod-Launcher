#!/usr/bin/env python3
"""Writes dcg_tyr_hfs.inc: the Tyranid Hive Fleet Swarm (HFS) ally horde triggers for conquest battles.
Modelled on Alex's dcg/support/krieg_wave (dcg_indomitus.inc). Indentation: 3 tabs like the other trigger files."""
import os

# level -> (cap of living swarm creatures, seconds between packs, roll table [(share, pack)])
# shares are the spec's percentages; the generator turns them into chained {type rand} cases.
LEVELS = {
    1: (75, 40, [(33, "hormagaunts"), (33, "termagaunts"), (33, "rippers")]),
    2: (150, 35, [(40, "hormagaunts"), (35, "termagaunts"), (20, "warriors"), (5, "lictor")]),
    3: (225, 30, [(25, "hormagaunts"), (30, "termagaunts"), (25, "warriors"), (5, "lictor"), (15, "genestealers")]),
    # level 4 as written sums to 90 (Genestealers listed twice); first 20 taken as Hormagaunts, shares normalised
    4: (300, 25, [(20, "hormagaunts"), (35, "termagaunts"), (15, "warriors"), (5, "lictor"), (10, "genestealers"), (5, "carnifex")]),
}
T = "\t"

def ind(n, s):
    return "\n".join((T * n + l) if l else l for l in s.split("\n"))

def spawn_pack(pack, depth):
    """spawn the pack marker on the user's spawn-side waypoint (6 for user_team 1, 0 for user_team 2) - as the Krieg wave"""
    s = f'''{{"switch"
{T}{{"case"
{T}{T}{{condition
{T}{T}{T}{{type cmp_i}}
{T}{T}{T}{{var "user_team$"}}
{T}{T}{T}{{op "=="}}
{T}{T}{T}{{value 1}}
{T}{T}}}
{T}{T}{{"spawn"
{T}{T}{T}{{entity "hfs_pack_{pack}"}}
{T}{T}{T}{{waypoint "6"}}
{T}{T}}}
{T}}}
{T}{{"default"
{T}{T}{{"spawn"
{T}{T}{T}{{entity "hfs_pack_{pack}"}}
{T}{T}{T}{{waypoint "0"}}
{T}{T}}}
{T}}}
}}'''
    return ind(depth, s)

def roll(table, depth):
    total = float(sum(w for w, _ in table))
    rest = total
    out = ['{"switch"']
    for i, (w, pack) in enumerate(table):
        if i == len(table) - 1:
            out.append(f'{T}{{"default"\t\t;// {pack} {w}/{int(total)}')
            out.append(spawn_pack(pack, 2))
            out.append(f'{T}}}')
        else:
            p = w / rest
            out.append(f'{T}{{"case"\t\t;// {pack} {w}/{int(total)}')
            out.append(f'{T}{T}{{condition')
            out.append(f'{T}{T}{T}{{type rand}}')
            out.append(f'{T}{T}{T}{{value {p:.4f}}}')
            out.append(f'{T}{T}}}')
            out.append(spawn_pack(pack, 2))
            out.append(f'{T}}}')
            rest -= w
    out.append('}')
    return ind(depth, "\n".join(out))

def alive_selector(tag, depth):
    s = f'''{{selector
{T}{{source advanced}}
{T}{{ignore_captured_by_user 0}}
{T}{{group
{T}{T}{{select
{T}{T}{T}{{tag
{T}{T}{T}{T}{{tag {tag}}}
{T}{T}{T}}}
{T}{T}}}
{T}{T}{{include
{T}{T}{T}{{zone
{T}{T}{T}{T}{{zone "gamezone"}}
{T}{T}{T}}}
{T}{T}}}
{T}{T}{{exclude
{T}{T}{T}{{state
{T}{T}{T}{T}{{state dead}}
{T}{T}{T}}}
{T}{T}}}
{T}}}
}}'''
    return ind(depth, s)

def place_on_player_spawn(depth):
    """moves the just-spawned pack marker (tag hfs_marker, not yet hfs_placed) onto the map-edge spawn point the player's own
    reinforcements use. 1) player_spawn_name$ (1-4 = a1..a4, 5-8 = b1..b4, the numbering vanilla's default_spawns and
    dcg2/userdefend/prep_end use), read at every pack, so a point recorded after the battle start counts too; 2) no name:
    the entity vanilla tagged player_spawn at the start; 3) neither: one of the edge points of the player's side
    (user_team$ 1 = spawn_a, 2 = spawn_b). Never next to his units (Dec 29 - Jan 1 version; Gustavo: wants the edge)."""
    sel = adv("hfs_marker", exclude="hfs_placed")
    def put(target):
        return f'{{"placement"\n{T}{{selector\n{ind(2, sel)}\n{T}}}\n{T}{{target\n{ind(2, target)}\n{T}}}\n}}'
    def var_case(var, val, body, note):
        return (f'{{"case"\t\t;// {note}\n{T}{{condition\n{T}{T}{{type cmp_i}}\n{T}{T}{{var "{var}"}}\n{T}{T}{{op "=="}}\n'
                f'{T}{T}{{value {val}}}\n{T}}}\n{ind(1, body)}\n}}')
    side = lambda x: f'{{ignore_captured_by_user 0}}\n{{amount 1}}\n{{tag spawn_{x}}}'
    cases = [var_case("player_spawn_name$", i + 1, put(adv(f"{x}{n}", include=f"spawn_{x}")), f"{x}{n}")
             for i, (x, n) in enumerate((x, n) for x in "ab" for n in (1, 2, 3, 4))]
    fallback = "\n".join(['{"switch"',
        ind(1, f'{{"case"\t\t;// the point vanilla tagged at the battle start\n{T}{{condition\n{T}{T}{{type entities}}\n{T}{T}{{selector\n'
               f'{ind(3, adv("player_spawn"))}\n{T}{T}}}\n{T}}}\n{ind(1, put(adv("player_spawn")))}\n}}'),
        ind(1, var_case("user_team$", 1, put(side("a")), "no point recorded: an edge point of the player's side")),
        ind(1, f'{{"default"\n{ind(1, put(side("b")))}\n}}'),
        '}'])
    out = ['{"switch"\t\t;// the spawn point of the player\'s own reinforcements (player_spawn_name$)']
    out += [ind(1, c) for c in cases]
    out += [f'{T}{{"default"', ind(2, fallback), f'{T}}}', '}',
            '{"entity_state"', f'{T}{{selector\n{ind(2, sel)}\n{T}}}', f'{T}{{tag_add hfs_placed}}', '}']
    return ind(depth, "\n".join(out))

def adv(tag, include=None, exclude=None):
    """the body of an advanced selector / target: entities with a tag, optionally narrowed by a second one"""
    part = lambda k, t: f'{T}{{{k}\n{T}{T}{{tag\n{T}{T}{T}{{tag {t}}}\n{T}{T}}}\n{T}}}'
    parts = [part("select", tag)] + ([part("include", include)] if include else []) + ([part("exclude", exclude)] if exclude else [])
    return '{source advanced}\n{ignore_captured_by_user 0}\n{group\n' + "\n".join(parts) + '\n}'

def level_case(lvl, depth):
    cap, every, table = LEVELS[lvl]
    s = f'''{{"case"\t\t;// level {lvl}: at most {cap} living swarm creatures, a pack every {every} s
{T}{{condition
{T}{T}{{type cmp_i}}
{T}{T}{{var "hfs_level$"}}
{T}{T}{{op "=="}}
{T}{T}{{value {lvl}}}
{T}}}
{T}{{"if"
{T}{T}{{condition
{T}{T}{T}{{type entities}}
{alive_selector("hfs_unit", 3)}
{T}{T}{T}{{count
{T}{T}{T}{T}{{op "<<"}}
{T}{T}{T}{T}{{value {cap}}}
{T}{T}{T}}}
{T}{T}}}
{roll(table, 2)}
{T}{T}{{"delay"
{T}{T}{T}{{time 0.1}}
{T}{T}}}
{place_on_player_spawn(2)}
{T}}}
{T}{{"delay"
{T}{T}{{time {every}}}
{T}}}
}}'''
    return ind(depth, s)

ENEMY_TARGET = f'''{{target
{T}{{source advanced}}
{T}{{ignore_captured_by_user 0}}
{T}{{group
{T}{T}{{select
{T}{T}{T}{{zone
{T}{T}{T}{T}{{zone "gamezone"}}
{T}{T}{T}}}
{T}{T}}}
{T}{T}{{include
{T}{T}{T}{{relation
{T}{T}{T}{T}{{relation enemy}}
{T}{T}{T}{T}{{player "%OWNER%"}}
{T}{T}{T}}}
{T}{T}{T}{{state
{T}{T}{T}{T}{{state operatable}}
{T}{T}{T}}}
{T}{T}}}
{T}{T}{{exclude
{T}{T}{T}{{tag
{T}{T}{T}{T}{{tag no_target}}
{T}{T}{T}}}
{T}{T}{T}{{state
{T}{T}{T}{T}{{state inactive}}
{T}{T}{T}}}
{T}{T}}}
{T}}}
}}'''

def set_owner(depth):
    """hands the taken creatures to player hfs_owner$ (GEM HiveSwarm 0.4 ini Owner; 2 = the Krieg wave's allied slot,
    a team-mate player number = shared fog of war). 0 / unset: player 2, as before. Player numbers 1..16."""
    out = ['{"switch"\t\t;// owner = hfs_owner$ (GEM HiveSwarm: the player himself), default player 2']
    for n in range(1, 17):
        out.append(f'{T}{{"case"')
        out.append(f'{T}{T}{{condition')
        out.append(f'{T}{T}{T}{{type cmp_i}}')
        out.append(f'{T}{T}{T}{{var "hfs_owner$"}}')
        out.append(f'{T}{T}{T}{{op "=="}}')
        out.append(f'{T}{T}{T}{{value {n}}}')
        out.append(f'{T}{T}}}')
        out.append(f'{T}{T}{{"player"')
        out.append(alive_selector("hfs_take", 3))
        out.append(f'{T}{T}{T}{{operation set}}')
        out.append(f'{T}{T}{T}{{player "{n}"}}')
        out.append(f'{T}{T}}}')
        out.append(f'{T}}}')
    out.append(f'{T}{{"default"')
    out.append(f'{T}{T}{{"player"')
    out.append(alive_selector("hfs_take", 3))
    out.append(f'{T}{T}{T}{{operation set}}')
    out.append(f'{T}{T}{T}{{player "2"}}')
    out.append(f'{T}{T}}}')
    out.append(f'{T}}}')
    out.append('}')
    return ind(depth, "\n".join(out))

def ai_state(tag, depth, drop=True):
    s = f'''{{"actor_state"
{alive_selector(tag, 1)}
{(T + "{drop orders}" + chr(10)) if drop else ""}{T}{{control AI}}
{T}{{weapon_prepare on}}
{T}{{fire_mode open}}
{T}{{move_mode free}}
{T}{{ai_move
{T}{T}{{mode enable}}
{T}}}
{T}{{movement
{T}{T}{{speed assault}}
{T}}}
{T}{{ai
{T}{T}{{no_retreat on}}
{T}}}
}}'''
    return ind(depth, s)

def advance_one(tag, exclude_combat, owner):
    sel = alive_selector(tag, 1)
    if exclude_combat:
        sel = sel.replace(f"{T}{T}{{exclude\n", f"{T}{T}{{exclude\n{T}{T}{T}{{tag\n{T}{T}{T}{T}{{tag bot_in_combat}}\n{T}{T}{T}}}\n", 1)
    return f'''{{"action"
{sel}
{T}{{drop orders}}
{T}{{action advance}}
{ind(1, ENEMY_TARGET.replace("%OWNER%", str(owner)))}
}}'''

def advance(tag, depth, exclude_combat):
    """advance at the enemies OF THE OWNER (hfs_owner$): player numbers are assigned per battle ("enemy of player 2"
    was the human's enemies in one battle and the enemy bot's in the next). Switch on hfs_owner$, default player 2."""
    out = ['{"switch"\t\t;// enemies of hfs_owner$']
    for n in range(1, 17):
        out.append(f'{T}{{"case"')
        out.append(f'{T}{T}{{condition')
        out.append(f'{T}{T}{T}{{type cmp_i}}')
        out.append(f'{T}{T}{T}{{var "hfs_owner$"}}')
        out.append(f'{T}{T}{T}{{op "=="}}')
        out.append(f'{T}{T}{T}{{value {n}}}')
        out.append(f'{T}{T}}}')
        out.append(ind(2, advance_one(tag, exclude_combat, n)))
        out.append(f'{T}}}')
    out.append(f'{T}{{"default"')
    out.append(ind(2, advance_one(tag, exclude_combat, 2)))
    out.append(f'{T}}}')
    out.append('}')
    return ind(depth, "\n".join(out))

header = """;// Indomitus_002 - Tyranid Hive Fleet Swarm (HFS): an allied AI horde for conquest battles (Dec 27 2026)
;// Included from dcg_script.inc next to dcg_indomitus.inc. Modelled on Alex's dcg/support/krieg_wave.
;//
;// GEM HiveSwarm (gem_hiveswarm.dll) writes hfs_level$ (0 = no HFS research in this campaign: nothing happens;
;// 1..4 = the Hive Fleet Swarm level) and hfs_cp$ at the start of every conquest battle. Both are declared in
;// dcg_vars.inc.
;//
;// dcg/hfs/wave    every N s (per level) while fewer than the level's cap of swarm creatures live: rolls a pack
;//                 (the spec's percentages as chained rand cases), spawns its marker hfs_pack_<unit> on the
;//                 Krieg waypoint (6 / 0 by user_team$) and 0.1 s later moves it ("placement") onto the map-edge
;//                 spawn point of the player's own reinforcements: a1..a4 / b1..b4 by player_spawn_name$, else the
;//                 entity vanilla tagged player_spawn, else an edge point of his side (spawn_a / spawn_b). Never next
;//                 to his units. The marker's own script (40k_spawners\\tyranids.inc) spawns the creatures 1 s after
;//                 it appears, for player 2, select able off from birth, tags hfs_unit + hfs_fresh.
;// dcg/hfs/arrive  fresh creatures (tag swapped hfs_fresh -> hfs_take first, so none is missed while a pack is still
;//                 coming out): given to player hfs_owner$ (GEM HiveSwarm ini Owner=human: the player's own number, so
;//                 the packs are his units; unset = player 2), not selectable, tagged no_select_visor (the engine's own
;//                 tag: an allied unit without the select able still reveals the fog of war - without it the fog quant
;//                 skips every unit the local player cannot select), AI control, advance at the owner's enemies;
;//                 hfs_take removed at the end.
;// dcg/hfs/hunt    every 8 s: select removed again, AI control kept on and a new advance order at the nearest enemy of hfs_owner$ for
;//                 every swarm creature that is not fighting (bot_in_combat). The skirmish bot_free triggers are
;//                 not loaded in conquest, so this is their stand-in; it also replaces dcg/betterai/krieg_wave's
;//                 30 s keep-alive.
;// Placeholders: caps 75 / 150 / 225 / 300 creatures, a pack every 40 / 35 / 30 / 25 s, pack sizes in tyranids.inc.
"""

wave = f'''{{"dcg/hfs/wave"
{T}{{condition
{T}{T}{{terms
{T}{T}{T}{{"1.cmp_i"
{T}{T}{T}{T}{{var "hfs_level$"}}
{T}{T}{T}{T}{{op ">"}}
{T}{T}{T}{T}{{value 0}}
{T}{T}{T}}}
{T}{T}{T}{{"2.cmp_i"
{T}{T}{T}{T}{{var "battle_over$"}}
{T}{T}{T}{T}{{op "=="}}
{T}{T}{T}{T}{{value 0}}
{T}{T}{T}}}
{T}{T}{T}{{"3.cmp_i"
{T}{T}{T}{T}{{var "user_team$"}}
{T}{T}{T}{T}{{op ">"}}
{T}{T}{T}{T}{{value 0}}
{T}{T}{T}}}
{T}{T}}}
{T}}}
{T}{{actions
{T}{T}{{"switch"
{level_case(1, 3)}
{level_case(2, 3)}
{level_case(3, 3)}
{level_case(4, 3)}
{T}{T}{T}{{"default"\t\t;// a level above 4: no pack, look again in a while
{T}{T}{T}{T}{{"delay"
{T}{T}{T}{T}{T}{{time 60}}
{T}{T}{T}{T}}}
{T}{T}{T}}}
{T}{T}}}
{T}{T}{{"trigger"
{T}{T}{T}{{name "dcg/hfs/wave"}}
{T}{T}}}
{T}}}
}}'''

arrive = f'''{{"dcg/hfs/arrive"
{T}{{condition
{T}{T}{{terms
{T}{T}{T}{{"1.entities"
{alive_selector("hfs_fresh", 4)}
{T}{T}{T}}}
{T}{T}}}
{T}}}
{T}{{actions
{T}{T}{{"entity_state"\t\t;// snapshot: whoever is fresh now is taken; creatures born during this pass keep hfs_fresh for the next
{alive_selector("hfs_fresh", 3)}
{T}{T}{T}{{tag_add hfs_take}}
{T}{T}{T}{{tag_add no_select_visor}}		;// engine tag: an allied unit without the select able still reveals the fog (fog quant, game exe+0x894F60)
{T}{T}{T}{{tag_remove hfs_fresh}}
{T}{T}}}
{set_owner(2)}
{T}{T}{{"ables"\t\t;// AI-run, not selectable
{alive_selector("hfs_take", 3)}
{T}{T}{T}{{remove select}}
{T}{T}}}
{T}{T}{{"delay"
{T}{T}{T}{{time 0.1}}
{T}{T}}}
{ai_state("hfs_take", 2)}
{T}{T}{{"delay"
{T}{T}{T}{{time 0.1}}
{T}{T}}}
{advance("hfs_take", 2, False)}
{T}{T}{{"ables"\t\t;// once more after the state and the order, should either have put select back
{alive_selector("hfs_take", 3)}
{T}{T}{T}{{remove select}}
{T}{T}}}
{T}{T}{{"entity_state"
{alive_selector("hfs_take", 3)}
{T}{T}{T}{{tag_remove hfs_take}}
{T}{T}}}
{T}{T}{{"delay"
{T}{T}{T}{{time 0.5}}
{T}{T}}}
{T}{T}{{"trigger"
{T}{T}{T}{{name "dcg/hfs/arrive"}}
{T}{T}}}
{T}}}
}}'''

hunt = f'''{{"dcg/hfs/hunt"\t\t;// keeps the swarm on AI and at the enemy (the skirmish bot_free/go + net, in conquest)
{T}{{condition
{T}{T}{{terms
{T}{T}{T}{{"1.entities"
{alive_selector("hfs_unit", 4)}
{T}{T}{T}}}
{T}{T}}}
{T}}}
{T}{{actions
{T}{T}{{"ables"\t\t;// every pass: whatever hands select back to the player's own units, it is taken away again within 8 s
{alive_selector("hfs_unit", 3)}
{T}{T}{T}{{remove select}}
{T}{T}}}
{ai_state("hfs_unit", 2, drop=False)}
{T}{T}{{"delay"
{T}{T}{T}{{time 0.1}}
{T}{T}}}
{advance("hfs_unit", 2, True)}
{T}{T}{{"delay"
{T}{T}{T}{{time 8}}
{T}{T}}}
{T}{T}{{"trigger"
{T}{T}{T}{{name "dcg/hfs/hunt"}}
{T}{T}}}
{T}}}
}}'''

body = header + "\n" + ind(3, wave) + "\n" + ind(3, arrive) + "\n" + ind(3, hunt) + "\n"
out = os.path.join(os.path.dirname(__file__), "dcg_tyr_hfs.inc")
with open(out, "wb") as f:
    f.write(body.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8"))
print(out, len(body.splitlines()), "lines")
