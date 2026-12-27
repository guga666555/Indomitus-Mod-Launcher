;//~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~ TYRANID LIMB GORE ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
;// Heads, arms and legs torn off warriors (and primes), lictors, raveners and termagaunts with {bone truncate}.
;// GEM Gore (gem_gore.dll) leaves a ragged stump in the wound; without the dll the same script gives the engine's clean cut.
;//
;// Goes into  resource\set\interaction_entity\40k_human\  and needs ONE line in 40k_human.inc, right under
;//     (include "40k_human_defines.inc")
;// namely
;//     (include "40k_tyr_gore.inc")
;//
;// Nothing else changes: the events at the bottom are added to the ones in 40k_human.inc (no "overload"), whose branches
;// only cover "gore_human" and "fsm_anim_spacemarine".
;// Triggers = the ones the mod has: explosion, blast limb gibs, melee_gib_1..4. Bullets do not take limbs yet: their
;// checks ask for the volumes "head", "hand1r"..., and a Tyranid's are named tyr_wrr_head, tyr_wrr_foot1r...

;// %b bone cut off, %w bone that keeps bleeding, %p flying piece, %t tag "this part is gone"
(define "Tyr_Gore_Cut"
	{tags add "gibbed"} {tags add %t} {call "gib_final"}
	{spawn "tyr_blood_limbs" %b}
	{spawn "tyr_blood_medium_squirt" %b}
	{spawn %p %b {impulse up 0.5 dir 1 rnd_dir 1}}
	{bone truncate %b}
	{delay 0.4	{spawn "tyr_blood_medium_squirt" %w}}
	{delay 1.2	{spawn "tyr_blood_medium_squirt" %w}}
	{delay 2.1	{spawn "tyr_blood_medium_squirt" %w}}
)

{on "tyr_gore_head"
	{if not tagged "tyr_off_head"
		{if tagged "skeleton_unit_warrior"
			("Tyr_Gore_Cut" b("#wrr_rig-bip01_head") w("#wrr_rig-bip01_neck") p("tyr_warrior_head") t("tyr_off_head"))
		else tagged "skeleton_unit_gaunt"		;// at the neck: the throat belongs to the head bone, a cut there leaves a hole
			("Tyr_Gore_Cut" b("#trm_rig-bip01_neck") w("#trm_rig-bip01_neck") p("tyr_hormogaunt_head") t("tyr_off_head"))
		else tagged "skeleton_unit_ravener"		;// no ravener / lictor pieces in the mod yet: meat and warrior / gaunt limbs stand in
			("Tyr_Gore_Cut" b("#rvn_rig-bip01_head") w("#rvn_rig-bip01_neck") p("40k_organic_gib_meat02") t("tyr_off_head"))
		else tagged "skeleton_unit_lictor"
			("Tyr_Gore_Cut" b("#lic_rig-bip01_head") w("#lic_rig-bip01_neck") p("40k_organic_gib_meat02") t("tyr_off_head"))
		}
	}
}

{on "tyr_gore_armr"		;// at the shoulder or at the elbow
	{if not tagged "tyr_off_armr"
		{if tagged "skeleton_unit_warrior"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_ur_upperarm") w("#wrr_rig-bip01_ur_clavicle") p("tyr_warrior_hand1r") t("tyr_off_armr"))
			else
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_ur_lowerarm") w("#wrr_rig-bip01_ur_lowerarm") p("tyr_warrior_hand1r") t("tyr_off_armr"))
			}
		else tagged "skeleton_unit_gaunt"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#trm_rig-bone_upperarm_r") w("#trm_rig-bone_upperarm_r") p("tyr_termogaunt_hand1r") t("tyr_off_armr"))
			else
				("Tyr_Gore_Cut" b("#trm_rig-bone_lower_arm_r") w("#trm_rig-bone_lower_arm_r") p("tyr_termogaunt_hand1r") t("tyr_off_armr"))
			}
		else tagged "skeleton_unit_ravener"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_r_upperarm") w("#rvn_rig-bip01_r_clavicle") p("tyr_warrior_hand1r") t("tyr_off_armr"))
			else
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_r_forearm") w("#rvn_rig-bip01_r_forearm") p("tyr_warrior_hand1r") t("tyr_off_armr"))
			}
		else tagged "skeleton_unit_lictor"		;// scything talon or the small arm under it
			{if rand 0.5
				("Tyr_Gore_Cut" b("#lic_rig-bip01_r_upperarm") w("#lic_rig-bip01_r_clavicle") p("tyr_warrior_hand1r") t("tyr_off_armr"))
			else
				("Tyr_Gore_Cut" b("#lic_rig-bip01_rl_upperarm") w("#lic_rig-bip01_rl_upperarm") p("tyr_hormogaunt_hand2r") t("tyr_off_armr"))
			}
		}
	}
}

{on "tyr_gore_arml"
	{if not tagged "tyr_off_arml"
		{if tagged "skeleton_unit_warrior"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_ul_upperarm") w("#wrr_rig-bip01_ul_clavicle") p("tyr_warrior_hand1l") t("tyr_off_arml"))
			else
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_ul_lowerarm") w("#wrr_rig-bip01_ul_lowerarm") p("tyr_warrior_hand1l") t("tyr_off_arml"))
			}
		else tagged "skeleton_unit_gaunt"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#trm_rig-bone_upperarm_l") w("#trm_rig-bone_upperarm_l") p("tyr_termogaunt_hand1l") t("tyr_off_arml"))
			else
				("Tyr_Gore_Cut" b("#trm_rig-bone_lowerarm_l") w("#trm_rig-bone_lowerarm_l") p("tyr_termogaunt_hand1l") t("tyr_off_arml"))
			}
		else tagged "skeleton_unit_ravener"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_l_upperarm") w("#rvn_rig-bip01_l_clavicle") p("tyr_warrior_hand1l") t("tyr_off_arml"))
			else
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_l_forearm") w("#rvn_rig-bip01_l_forearm") p("tyr_warrior_hand1l") t("tyr_off_arml"))
			}
		else tagged "skeleton_unit_lictor"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#lic_rig-bip01_l_upperarm") w("#lic_rig-bip01_l_clavicle") p("tyr_warrior_hand1l") t("tyr_off_arml"))
			else
				("Tyr_Gore_Cut" b("#lic_rig-bip01_ll_upperarm") w("#lic_rig-bip01_ll_upperarm") p("tyr_hormogaunt_hand2l") t("tyr_off_arml"))
			}
		}
	}
}

{on "tyr_gore_footr"		;// at the hip or at the knee; a ravener has no legs: the middle arm
	{if not tagged "tyr_off_footr"
		{if tagged "skeleton_unit_warrior"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_r_thigh") w("#wrr_rig-bip01_pelvis") p("tyr_warrior_footr") t("tyr_off_footr"))
			else
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_r_calf") w("#wrr_rig-bip01_r_calf") p("tyr_warrior_footr") t("tyr_off_footr"))
			}
		else tagged "skeleton_unit_gaunt"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#trm_rig-bip01_r_thigh") w("#trm_rig-bip01_pelvis") p("40k_organic_gib_meat03") t("tyr_off_footr"))
			else
				("Tyr_Gore_Cut" b("#trm_rig-bip01_r_calf") w("#trm_rig-bip01_r_calf") p("40k_organic_gib_meat03") t("tyr_off_footr"))
			}
		else tagged "skeleton_unit_ravener"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_r_mid_upperarm") w("#rvn_rig-bip01_r_mid_clavicle") p("tyr_hormogaunt_hand1r") t("tyr_off_footr"))
			else
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_r_mid_forearm") w("#rvn_rig-bip01_r_mid_forearm") p("tyr_hormogaunt_hand1r") t("tyr_off_footr"))
			}
		else tagged "skeleton_unit_lictor"		;// the hoof hangs on a bone of its own, outside the leg
			{if rand 0.5
				("Tyr_Gore_Cut" b("#lic_rig-bip01_r_thigh") w("#lic_rig-bip01_pelvis") p("tyr_warrior_footr") t("tyr_off_footr"))
			else
				("Tyr_Gore_Cut" b("#lic_rig-bip01_r_calf") w("#lic_rig-bip01_r_calf") p("tyr_warrior_footr") t("tyr_off_footr"))
			}
			{bone truncate "#lic_rig-bip01_r_hoof"}
		}
	}
}

{on "tyr_gore_footl"
	{if not tagged "tyr_off_footl"
		{if tagged "skeleton_unit_warrior"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_l_thigh") w("#wrr_rig-bip01_pelvis") p("tyr_warrior_footl") t("tyr_off_footl"))
			else
				("Tyr_Gore_Cut" b("#wrr_rig-bip01_l_calf") w("#wrr_rig-bip01_l_calf") p("tyr_warrior_footl") t("tyr_off_footl"))
			}
		else tagged "skeleton_unit_gaunt"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#trm_rig-bip01_l_thigh") w("#trm_rig-bip01_pelvis") p("40k_organic_gib_meat03") t("tyr_off_footl"))
			else
				("Tyr_Gore_Cut" b("#trm_rig-bip01_l_calf") w("#trm_rig-bip01_l_calf") p("40k_organic_gib_meat03") t("tyr_off_footl"))
			}
		else tagged "skeleton_unit_ravener"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_l_mid_upperarm") w("#rvn_rig-bip01_l_mid_clavicle") p("tyr_hormogaunt_hand1l") t("tyr_off_footl"))
			else
				("Tyr_Gore_Cut" b("#rvn_rig-bip01_l_mid_forearm") w("#rvn_rig-bip01_l_mid_forearm") p("tyr_hormogaunt_hand1l") t("tyr_off_footl"))
			}
		else tagged "skeleton_unit_lictor"
			{if rand 0.5
				("Tyr_Gore_Cut" b("#lic_rig-bip01_l_thigh") w("#lic_rig-bip01_pelvis") p("tyr_warrior_footl") t("tyr_off_footl"))
			else
				("Tyr_Gore_Cut" b("#lic_rig-bip01_l_calf") w("#lic_rig-bip01_l_calf") p("tyr_warrior_footl") t("tyr_off_footl"))
			}
			{bone truncate "#lic_rig-bip01_l_hoof"}
		}
	}
}

;// added to the mod's own gore events (they only run once the unit is dead)
{on "decapitate_fx"				{call "tyr_gore_head"}}
{on "decapitate_plasma_fx"		{call "tyr_gore_head"}}
{on "amputate_armr_fx"			{call "tyr_gore_armr"}}
{on "amputate_armr_plasma_fx"	{call "tyr_gore_armr"}}
{on "amputate_arml_fx"			{call "tyr_gore_arml"}}
{on "amputate_arml_plasma_fx"	{call "tyr_gore_arml"}}
{on "amputate_footr_fx"			{call "tyr_gore_footr"}}
{on "amputate_footr_plasma_fx"	{call "tyr_gore_footr"}}
{on "amputate_footl_fx"			{call "tyr_gore_footl"}}
{on "amputate_footl_plasma_fx"	{call "tyr_gore_footl"}}
