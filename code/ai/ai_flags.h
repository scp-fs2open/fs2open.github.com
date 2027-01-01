#ifndef AI_FLAGS_H
#define AI_FLAGS_H

#include "globalincs/flagset.h"

namespace AI {
	FLAG_LIST(AI_Flags) {
		Formation_wing,				//	Fly in formation as part of wing. Also used when flying waypoints.
		Awaiting_repair,			//	Awaiting a repair ship.
		Being_repaired,				//	Currently docked with repair ship.
		Repairing,					//	Repairing a ship (or going to repair a ship)
		Seek_lock,					//	set if should focus on gaining aspect lock, not hitting with lasers
		Formation_object,			//	Fly in formation off a specific object.
		Temporary_ignore,			//	Means current ignore_objnum is only temporary, not an order from the player.
		Use_exit_path,				//  Used by path code, to flag path as an exit path
		Use_static_path,			//  Used by path code, use fixed path, don't try to recreate
		Target_collision,			//	Collided with aip->target_objnum last frame.  Avoid that ship for half a second or so.
		Unload_secondaries,			//	Fire secondaries as fast as possible!
		On_subsys_path,				//  Current path leads to a subsystem
		Avoid_shockwave_ship,		//	Avoid an existing shockwave from a ship.
		Avoid_shockwave_weapon,		//	Avoid an expected shockwave from a weapon.  shockwave_object field contains object index.
		Avoid_shockwave_started,	//	Already started avoiding shockwave, don't keep deciding whether to avoid.
		Attack_slowly,				//	Move slowly while attacking.
		Repair_obstructed,			//	Ship wants to be repaired, but path is obstructed.
		Kamikaze,					//	Crash into target
		No_dynamic,					//	Not allowed to get dynamic goals
		Avoiding_small_ship,		//	Avoiding a player ship.
		Avoiding_big_ship,			//	Avoiding a large ship.
		Big_ship_collide_recover_1,	//	Collided into a big ship.  Recovering by flying away.
		Big_ship_collide_recover_2,	//	Collided into a big ship.  Fly towards big ship sphere perimeter.
		Stealth_pursuit,			//  AI is trying to fight stealth ship
		Unload_primaries,			//	Fire primaries as fast as possible!
		Trying_unsuccessfully_to_warp,	// Trying to warp, but can't warp at the moment
		Free_afterburner_use,		// Use afterburners while following waypoints or flying towards objects
		Waypoints_no_formation,		// wont get into formation when running waypoints as part of a wing


		NUM_VALUES
	};

	FLAG_LIST(Goal_Flags) {
		Docker_index_valid,	// when set, index field for docker is valid
		Dockee_index_valid,	// when set, index field for dockee is valid
		Goal_on_hold,		// when set, this goal cannot currently be satisfied, although it could be in the future
		Subsys_needs_fixup,	// when set, the subsystem index (for a destroy subsystem goal) is invalid and must be gotten from the subsys name stored in docker.name field!!
		Goal_override,		// paired with ai_goal_type::DYNAMIC to mean this goal overrides any other goal
		Want_override,		// a goal should set this flag if Goal_override should be assigned when the goal is achievable
		Purge,				// purge this goal next time we process
		Purge_when_new_goal_added,	// this goal is perpetual until any other goal is added, at which time it sets its own Purge flag
		Goals_purged,		// this goal has already caused other goals to get purged (because it is something like ai-disarm that renders other goals invalid)
		Depart_sound_played,// Goober5000 - replacement for AL's hack ;)
		Target_own_team,	// this attack goal is allowed to target friendlies
		Afterburn_hard,		// afterburn as hard as possible to the goal
		Waypoints_in_reverse,	// decrement instead of increment
		Clear_all_goals_first,	// this goal wipes all goals (including itself) before it runs (handled separately, and in a different place, from purging invalid goals)

		NUM_VALUES
	};

	FLAG_LIST(Maneuver_Override_Flags) {
		Full_rot,	//	full sexp control over pitch/bank/heading rotation
		Roll,		//	Sexp forced roll maneuver
		Pitch,		//	Sexp forced pitch change
		Heading,	//	Sexp forced heading change
		Full_lat,	//  full control over up/side/forward movement
		Up,			//	Sexp forced vertical movement
		Sideways,	//	Sexp forced horizontal movement
		Forward,	//	Sexp forced forward movement

		Dont_bank_when_turning,		// maps to CIF_DONT_BANK_WHEN_TURNING
		Dont_clamp_max_velocity,	// maps to CIF_DONT_CLAMP_MAX_VELOCITY
		Instantaneous_acceleration,	// maps to CIF_INSTANTANEOUS_ACCELERATION
		Lateral_never_expire,       // don't clear the lateral maneuver when the timestamp is up
		Rotational_never_expire,    // don't clear the rotational maneuver when the timestamp is up
		Dont_override_old_maneuvers,// doesn't clear any previous maneuvers

		NUM_VALUES
	};

	FLAG_LIST(Profile_Flags) {
        Advanced_turret_fov_edge_checks,
        Ai_aims_from_ship_center,
        Ai_can_slow_down_attacking_big_ships,
        Ai_guards_specific_ship_in_wing,
        All_ships_manage_shields,
        Allow_multi_event_scoring,
        Allow_primary_link_at_start,
        Allow_rapid_secondary_dumbfire,
        Allow_turrets_target_weapons_freely,
        Allow_vertical_dodge,
        Aspect_invulnerability_fix,
        Aspect_lock_countermeasure,
        Assist_scoring_scales_with_damage,
        Beams_damage_weapons,
        Big_ships_can_attack_beam_turrets_on_untargeted_ships,
		Check_comms_for_non_player_ships,
        Disable_linked_fire_penalty,
        Disable_player_secondary_doublefire,
        Disable_ai_secondary_doublefire,
        Disable_weapon_damage_scaling,
        Dont_insert_random_turret_fire_delay,
        Fix_ai_class_bug,
        Fix_ai_path_order_bug,
        Fix_heat_seeker_stealth_bug,
        Fix_linked_primary_bug,
		Fix_ramming_stationary_targets_bug,
		Fix_avoid_shockwave_bugs,   // a) waiting until a homing weapon actually homes before evading;
		                            // b) picking the correct expected impact position for capships;
		                            // c) not clearing shockwave_object for ships;
		                            // d) checking the explosion damage of the correct ship
        Force_beam_turret_fov,
		Free_afterburner_use,
        Glide_decay_requires_thrust,
        Hack_improve_non_homing_swarm_turret_fire_accuracy,
        Huge_turret_weapons_ignore_bombs,
        Include_beams_in_stat_calcs,
        Kill_scoring_scales_with_damage,
        Multi_allow_empty_primaries,
        Multi_allow_empty_secondaries,
        Navigation_subsys_governs_warp,
        No_min_dock_speed_cap,
        No_special_player_avoid,
        No_warp_camera,
        Perform_fewer_scream_checks,
        Player_weapon_scale_fix,
        Prevent_targeting_bombs_beyond_range,
        Require_turret_to_have_target_in_fov,
        Shockwaves_damage_small_ship_subsystems,
        Smart_afterburner_management,
        Smart_primary_weapon_selection,
        Smart_secondary_weapon_selection,
        Smart_shield_management,
        Smart_subsystem_targeting_for_turrets,
        Strict_turret_tagged_only_targeting,
		Ships_intercept_mines,				// all AI-controlled ships autonomously engage hostile mines within mine_targetable_range of themselves
		Support_dont_add_primaries, //Prevents support ship from equipping new primary as requested in https://scp.indiegames.us/mantis/view.php?id=3198
        Turrets_ignore_target_radius,
        Use_actual_primary_range,
        Use_subsystem_path_point_radii,
        Use_additive_weapon_velocity,
        Use_newtonian_dampening,
        Use_only_single_fov_for_turrets,
        No_turning_directional_bias,
		Use_axial_turnrate_differences,
		All_nonshielded_ships_can_manage_ets,
		Fightercraft_nonshielded_ships_can_manage_ets,
		Ships_playing_dead_dont_manage_ets,
		Better_combat_collision_avoidance,
		Better_combat_collision_avoid_includes_target,
		Better_guard_collision_avoidance,
		Require_exact_los,
		Improved_missile_avoidance,
		Unify_usage_countermeasure_firechance,
		Improved_subsystem_attack_pathing,
		Fixed_ship_weapon_collision,
		No_shield_damage_from_ship_collisions,
		Reset_last_hit_target_time_for_player_hits,
		Fighterbay_arrivals_use_carrier_orient, 
		Fighterbay_departures_use_carrier_orient,
		Prevent_negative_turret_ammo,
		Fix_keep_safe_distance,
		Ignore_aspect_when_leading,
		Fix_good_rearm_time_bug,
		No_continuous_turn_on_attack,
		Fixed_removing_play_dead_order,
		Disable_bay_emerge_timeout,
		Adjusted_AI_class_autoscale,
		Carry_shield_difficulty_scaling_bug,
		Whackable_debris,
		Whackable_asteroids,
		Dynamic_goals_afterburn_hard,
		Player_orders_afterburn_hard,
		Hudsquadmsg_tactical_disarm_disable,
		Align_to_target_when_guarding_still,
		Debris_respects_big_damage,
		Dont_limit_change_in_speed_due_to_physics_whack,
		Guards_ignore_protected_attackers,
		Fix_standard_strafe,
		Fix_ai_target_recovery,	// a) strafing ships that lose their target re-process their orders, like chasing ships already do
								// b) ships parked in AIM_NONE while holding a standing chase order (attack-any etc.) re-process their orders;
								// c) target selection for pursuit (chasing, guard reactions, retaliation) skips ships outside the attacker's
								//    actively-pursues list; targets held while not chasing are unaffected, and explicitly ordered targets are
								//    still assigned but not chased or strafed;
								// d) enemy_wing is reset when a new order takes over (shared with Fix_stale_ai_order_state)
		Standard_strafe_used_more,
		Unify_usage_ai_shield_manage_delay,
		Fix_AI_shield_management_bug,
		AI_balances_shields_when_attacked,
		Disable_ai_transferring_energy,
		Freespace_1_missile_behavior,
		ETS_uses_power_output,
		ETS_energy_same_regardless_of_system_presence,
		Dont_form_on_wing_at_mission_start,
		Do_not_clear_goals_when_running_form_on_wing,
		Do_not_clear_goals_when_running_stay_still,
		Do_not_set_override_when_assigning_form_on_wing,
		Purge_player_issued_form_on_wing_after_subsequent_order,
		Cancel_future_waves_of_any_wing_launched_from_an_exited_ship,
		Fix_ignore_if_dead_flag,
		Kamikaze_no_collision_avoidance,
		Fix_big_ship_waypoint_completion,	// a) big ships complete a waypoint within their radius rather than sqrt(radius);
											// b) completion no longer requires moving 0.1m in a single frame (framerate-dependent)
		Fix_shockwave_expire_before_do_damage,	// shockwaves whose lifetime is shorter than one frame apply their area damage at least once before expiring
		Fix_small_ai_recover_after_engines_repaired, // ensure small ship AI can switch back to useful AI modes if engines get repaired
		Fix_model_path_refresh_randomization,	// a subsystem path keeps its randomized point when the path is refreshed because the target moved
		Fix_bay_speed_ramp,		// the fighterbay speed ramp covers only the bay path itself, not points that route a departing ship around the carrier, and never exceeds max speed
		Fix_filtered_chase_achievability, // when checking achievability of filtered chase orders like chase-ship-class and chase-ship-type, treat ships which are protected or not on hostile teams as invalid
		Fix_stale_ai_order_state,	// a) enemy_wing, guard_*, previous_mode, resume_goal_time, and the targeted subsystem (with its path) are reset when a new order takes over (enemy_wing is also reset under Fix_ai_target_recovery);
									// b) a dynamic chase saves previous_mode/previous_submode; it and strafe entry leave them alone during an ongoing dynamic goal (evading a weapon still overwrites them, which is harmless since the evade resume re-processes orders);
									// c) resuming guard duty discards any subsystem target and path left over from the interruption;
									// d) a ship ordered to guard itself, or to guard a wing it leads (including one that becomes leader mid-mission), treats that goal as unachievable instead of holding it forever
		Player_wing_orders_same_priority_as_ship_orders,	// player orders to a wing get the same goal priority as orders to an individual ship, rather than a lower one
		Fix_autoaim,				// a) autoaim and auto convergence compute their lead from the firing ship rather than from the player's ship;
									// b) the player autoaim FOV applies only to player ships, never to AI ones
		Use_expanded_courage_logic,	// fighters and bombers roll against their courage to decide between their orders and an attacker:
									// a) when hit by a fighter/bomber while attacking the ship named by an order, carry on if brave enough, otherwise turn on the attacker;
									// b) for orders that don't name a ship (attack any, wing, class, or type), a) applies only while the target is still locked in by the order;
									// c) when hit by a larger ship, go after it only if brave enough and not already attacking the ship named by an order, otherwise carry on (and stay in formation, if flying in one);
									// d) when the time limit for chasing an attacker runs out, resume orders only if brave enough or the attacker is no longer a threat;
									// e) when hit, or about to be hit, by a big ship's fire while attacking a big ship, enter strafe mode only if brave enough, and keep attacking the ship named by an order even if another ship fired;
									// f) the existing roll to attack a turret that fired on a strafing ship (courage minus 15) uses the same roll as the above;
									// g) when hit while getting a lock with an aspect-seeking bomb, ignore the hit only if brave enough, otherwise respond to it as usual
		Fix_stranded_rearm_queue,	// a ship waiting in a support ship's rearm queue is released when that queue entry is dropped, instead of waiting forever
		Max_attackers_applies_to_ai,	// a) Max Player Attackers also limits attackers on AI ships, except big and huge ones, and implies Fix_max_attackers;
										// b) the limit never evicts a ship whose goal attacks that target by name, since the goal would send it straight back;
										// c) big and huge attackers take no slot, whether in the limiter's count or in the search for a target (nor do their turrets), and are never evicted;
										//    so a big ship searching for a target isn't turned away from a full one, and a big guard neither evicts anyone nor is refused;
										// d) orders that pick their own target (chase any, chase ship class or type, destroy turret type, and a fighter attacking after its engines are blown) honor Max Player Attackers rather than a hardcoded 4; with a low cap such an order can find every candidate full, and is then processed again each frame as in retail
		Fix_max_attackers,	// a) the attacker limit evicts the farthest attacker rather than the closest, and judges whether that ship resumes guarding by its own position and target;
							// b) it holds the cap when no one can be evicted;
							// c) it runs only for a ship that really joins the attack: not one already attacking, one that then declines to chase, or one whose target switch is refused
		Consistent_dinky_shockwaves,	// any shot-down weapon (including area-effect weapons and beam kills) uses its dinky shockwave; huge ships take full damage only if the dinky damage is defaulted

		// internal flags set by mission_apply_era_adjustments(); not parsed from tables, and only consulted when Consistent_dinky_shockwaves is off
		Era_reduce_shot_down_area_effects,	// a shot-down weapon without a shockwave has its area damage multiplied like a shockwave would be
		Era_beam_kills_count_as_shot_down,	// a weapon destroyed by a beam uses its dinky shockwave

		NUM_VALUES
	};
}

#endif