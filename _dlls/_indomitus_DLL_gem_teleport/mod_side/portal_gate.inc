; GEM Teleport 0.3.1 - gate script, mod side (example; the Indomitus one is set/interaction_entity/40k_fauna/40k_races/40k_tyr/40k_tyr_tunnel.inc) (set\interaction_entity\...; include it from entity.set after the fauna blocks)
; Two blocks: the gate itself (ready tag, call fx) and the passengers' 10 s emerge after the unboard click.
; The gate entity: a rooted fauna (Hive Node recipe: {chassis_work 0}, tag wheel_destroyed, chassis_perma_disabled) with
; {boarder} doors and N hidden seats (deep-strike marker recipe: seats linked to every door, {able "crew" 0} off so the
; board cursor works, {able "select" 1}). GEM BoardFilter's crew_only_<tag> keeps the other races out.

{"tyr_gate"              ; <- block name = the gate's .def / prop that marks it
	{on spawn
		{tags remove "tyr_gate_ready"}
		{tags add "portal_gate"}
		; built by a kit button: the build FSM ends with this named event; a map-placed gate goes ready at once
		{if not tagged "gate_building" {call "gate_ready"}}
	}
	{on "gate_ready"               ; end of the build / grow clip
		{tags remove "gate_building"}
		{tags add "tyr_gate_ready"}      ; <- the {portal_call} gate_tag: only READY gates are part of the network
	}
	{on "portal_call_pressed"      ; the button, at once (every peer: it is the engine's {effect})
		{view show "gate_pulse_fx"}
		{delay 1.5 {view hide "gate_pulse_fx"}}
	}
	{on "portal_call_done"  {view show "gate_arrive_fx"} {delay 2 {view hide "gate_arrive_fx"}}}
	{on "portal_call_empty" {tags add "tp_cd_popup"} {delay 0.1 {tags remove "tp_cd_popup"}}}   ; reuse of Alex's popup tag: "nothing to call"
	{on "Die"
		{tags remove "tyr_gate_ready"}
		; passengers: vanilla throws them out at the wreck (not handled by the sketch)
	}
}

; The passengers. "board out" of a gate happens twice: the player's unboard click (-> the 10 s emerge) and the dll taking him
; out for a call (the engine's own {unlink} exit, then "portal_arrive" in the same tick: he is already standing at the called
; gate). The 0.05 s delay tells them apart: a call has set portal_moved by then. One settle tick later the dll fires
; "portal_arrive_outside" on him: THAT starts the 10 s emerge at the called gate (0.3.1 does not re-seat him there).
; The command spellings below (volume enable, able select, Views) are the ones the Tyranid scripts use; check each against
; 40k_human.inc before the first run.
{"human"
	{on "board out" {if tagged "gate_rider"       ; gate_rider: added at "board in" of a gate, see below
		{tags remove "gate_rider"}
		{delay 0.05 {if not tagged "portal_moved" {call "gate_emerge_begin"}}}   ; a transfer sets portal_moved first
		{tags remove "portal_moved"}
	}}
	{on "board in" {if tagged "portal_gate" {tags add "gate_rider"}}}             ; NOTE: condition must test the VEHICLE's tag -> use
	                                                                                ; the engine's board-in context (actor = vehicle) as the
	                                                                                ; deep-strike marker does for tyr_drop_pod; adapt.
	{on "portal_arrive" {tags add "portal_moved"}}                                   ; the dll took him out for a call: not the unboard click
	{on "portal_arrive_outside" {tags remove "portal_moved"} {call "gate_emerge_begin"}}   ; settle tick: he stands at the called gate, dig up there
	; ---- the 10 s emerge: he is already outside at the gate's door, unseen and untouchable until the time is up ----
	{on "gate_emerge_begin"
		{tags add "gate_emerging" "tp_guns_off"}
		{able "select" 0}
		{bone hide "basis"}
		{volume enable "" 0}                      ; hit boxes off (same as the deep-strike Raveners underground)
		{drop_orders} {chassis_work 0}
		{view show "gate_emerge_ring_fx"}         ; the countdown: a ring shrinking over 10 s (TUNE: fx length = the delay)
		{delay 10 {call "gate_emerge_end"}}
	}
	{on "gate_emerge_end" {if tagged "gate_emerging"
		{tags remove "gate_emerging"}
		{view hide "gate_emerge_ring_fx"}
		{bone show "basis"}
		{volume enable "" 1}
		{able "select" 1} {chassis_work 1}
		{anm "lv40k_rvn_call_in_emerge"}          ; per race: Tyranid dig-out clip / Eldar warp shimmer (branch by tag)
		{spawn "fx_tyr_ravener_dig" "basis"}
		{delay 1.6 {tags remove "tp_guns_off"}}
	}}
	; a save in the middle: tags survive, delays do not - finish him on load (run-once pattern of the leap / rokkit scripts)
	{on "Views" {if tagged "gate_emerging" {call "gate_emerge_end"}}}
}
