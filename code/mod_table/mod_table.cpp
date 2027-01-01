/*
 * Created by Hassan "Karajorma" Kazmi for the FreeSpace2 Source Code Project.
 * You may not sell or otherwise commercially exploit the source or things you
 * create based on the source.
 *
 * This file is in charge of the "game_settings.tbl", colloquially referred to
 * as the "mod table", and contains many misc FSO specific settings.
 */

#include "cmdline/cmdline.h"
#include "gamesnd/eventmusic.h"
#include "def_files/def_files.h"
#include "globalincs/version.h"
#include "graphics/shadows.h"
#include "localization/localize.h"
#include "libs/discord/discord.h"
#include "mission/missioncampaign.h"
#include "mission/missionload.h"
#include "mission/missionmessage.h"
#include "missionui/fictionviewer.h"
#include "nebula/neb.h"
#include "mod_table/mod_table.h"
#include "options/Option.h"
#include "parse/parselo.h"
#include "sound/sound.h"
#include "starfield/supernova.h"
#include "playerman/player.h"
#include "hud/hudsquadmsg.h"

int Directive_wait_time;
bool True_loop_argument_sexps;
bool Skybox_internal_depth_consistency;
bool Fixed_turret_collisions;
bool Fixed_missile_detonation;
bool Damage_impacted_subsystem_first;
bool Cutscene_camera_displays_hud;
bool Alternate_chaining_behavior;
bool Fixed_chaining_to_repeat;
bool Use_host_orientation_for_set_camera_facing;
bool Use_model_eyepoint_for_set_camera_host;
bool Use_model_eyepoint_normals;
bool Always_show_directive_value_count;
bool Use_3d_ship_select;
bool Use_3d_ship_icons;
bool Use_3d_weapon_select;
bool Use_3d_weapon_icons;
bool Use_3d_overhead_ship;
overhead_style Default_overhead_ship_style;
int Default_ship_select_effect;
int Default_weapon_select_effect;
color Default_fs2_effect_grid_color;
color Default_fs2_effect_scanline_color;
color Default_fs2_effect_wireframe_color;
int Default_fs2_effect_grid_density;
int Default_fiction_viewer_ui;
bool Enable_external_shaders;
bool Enable_external_default_scripts;
DefaultDetailPreset Default_detail_preset;
bool Full_color_head_anis;
bool Dont_automatically_select_turret_when_targeting_ship;
bool Automatically_select_subsystem_under_reticle_when_targeting_same_ship;
bool Always_reset_selected_wep_on_loadout_open;
bool Weapons_inherit_parent_collision_group;
bool Flight_controls_follow_eyepoint_orientation;
int FS2NetD_port;
int Default_multi_object_update_level;
float Briefing_window_FOV;
int Briefing_window_resolution[2];
bool Disable_hc_message_ani;
SCP_vector<SCP_string> Custom_head_anis;
SCP_vector<SCP_string> Ignored_music_player_files;
bool Red_alert_applies_to_delayed_ships;
bool Beams_use_damage_factors;
float Generic_pain_flash_factor;
float Shield_pain_flash_factor;
float Emp_pain_flash_factor;
std::tuple<float, float, float> Emp_pain_flash_color;
gameversion::version Targeted_version; // Defaults to retail
SCP_string Window_title;
SCP_string Mod_title;
SCP_string Mod_version;
bool Unicode_text_mode;
SCP_vector<splash_screen> Splash_screens;
int Splash_fade_in_time;
int Splash_fade_out_time;
bool Splash_logo_center;
bool Use_tabled_strings_for_default_language;
bool No_built_in_languages;
bool Dont_preempt_training_voice;
SCP_string Movie_subtitle_font;
std::array<int, 4> Movie_subtitle_rgba;
SCP_string ImGui_font;
bool Enable_scripts_in_fred; // By default FRED does not initialize the scripting system
SCP_string Window_icon_path;
bool Disable_built_in_translations;
bool Weapon_shockwaves_respect_huge;
bool Using_in_game_options;
float Dinky_shockwave_default_multiplier;
bool Dinky_shockwave_default_multiplier_specified;
bool Shockwaves_always_damage_bombs;
bool Shockwaves_damage_all_obj_types_once;
bool Shockwaves_inherit_parent_damage_type;
SCP_string Inherited_shockwave_damage_type_suffix;
SCP_string Inherited_dinky_shockwave_damage_type_suffix;
SCP_string Default_shockwave_damage_type;
SCP_string Default_dinky_shockwave_damage_type;
color Arc_color_damage_p1;
color Arc_color_damage_p2;
color Arc_color_damage_s1;
float Arc_width_default_damage;
float Arc_width_radius_multiplier_damage;
float Arc_width_no_multiply_over_radius_damage;
float Arc_width_minimum_damage;
color Arc_color_emp_p1;
color Arc_color_emp_p2;
color Arc_color_emp_s1;
float Arc_width_default_emp;
float Arc_width_radius_multiplier_emp;
float Arc_width_no_multiply_over_radius_emp;
float Arc_width_minimum_emp;
bool Use_engine_wash_intensity;
bool Apply_shudder_to_chase_view;
bool Framerate_independent_turning; // an in-depth explanation how this flag is supposed to work can be found in #2740 PR description
bool Ai_respect_tabled_turntime_rotdamp;
bool Swarmers_lead_targets;
bool Default_start_chase_view;
SCP_vector<gr_capability> Required_render_ext;
float Weapon_SS_Threshold_Turret_Inaccuracy;
bool Render_player_mflash;
bool Neb_affects_beams;
bool Neb_affects_weapons;
bool Neb_affects_particles;
bool Neb_affects_fireballs;
SCP_vector<float> Shadow_distances;
static SCP_vector<float> Shadow_distances_cockpit;
SCP_vector<float> Shadow_smoothness_factor;
int Num_shadow_cascades = 4;
int Num_cockpit_shadow_cascades = 4;
bool Show_ship_casts_shadow;
bool Cockpit_shares_coordinate_space;
bool Show_ship_only_if_cockpits_enabled;
bool Custom_briefing_icons_always_override_standard_icons;
float Min_pixel_size_thruster;
float Min_pixel_size_beam;
float Min_pizel_size_muzzleflash;
float Min_pixel_size_trail;
float Min_pixel_size_laser;
float Do_not_render_lasers_below_length;
float Do_not_render_lasers_below_radius;
bool Supernova_hits_at_zero;
bool Show_subtitle_uses_pixels;
int Show_subtitle_screen_base_res[2];
int Show_subtitle_screen_adjusted_res[2];
int HUD_set_coords_screen_base_res[2];
bool Always_warn_player_about_unbound_keys;
leadIndicatorBehavior Lead_indicator_behavior;
shadow_disable_overrides Shadow_disable_overrides {false, false, false, false};
float Thruster_easing;
float Primary_thruster_glow_depth_factor;
float Tertiary_thruster_glow_depth_factor;
bool Always_use_distant_firepoints;
bool Discord_presence;
bool Hotkey_always_hide_hidden_ships;
bool Use_weapon_class_sounds_for_hits_to_player;
bool SCPUI_loads_hi_res_animations;
bool Auto_assign_personas;
bool Countermeasures_use_capacity;
bool Play_thruster_sounds_for_player;
bool Unify_minimum_engine_sound;
bool Disabled_or_disrupted_engines_silent;
std::array<std::tuple<float, float>, 6> Fred_spacemouse_nonlinearity;
bool Randomize_particle_rotation;
bool Disable_shield_effects;
bool Disable_all_noncustom_generic_debris;
bool Calculate_subsystem_hitpoints_after_parsing;
bool Disable_internal_loadout_restoration_system;
bool Contrails_use_absolute_speed;
bool Use_new_scanning_behavior;
bool Lua_API_returns_nil_instead_of_invalid_object;
bool Dont_show_callsigns_in_escort_list;
bool Hide_main_rearm_items_in_comms_gauge;
bool Always_show_selected_item_in_comms_gauge;
bool Fix_scripted_velocity;
color Overhead_line_colors[MAX_SHIP_SECONDARY_BANKS];
bool Preload_briefing_icon_models;
EscapeKeyBehaviorInOptions Escape_key_behavior_in_options;
bool Target_bomb_or_bomber_use_distance;
TargetBomborBomberBehaviorOptions Target_bomb_or_bomber_behavior;
bool Fix_asteroid_bounding_box_check;
bool Disable_intro_movie;
bool Show_locked_status_scramble_missions;
bool Disable_expensive_turret_target_check;
float Shield_percent_skips_damage;
float Min_radius_for_persistent_debris;
bool Zero_radius_explosions_skip_fireballs;
bool Render_insignias_as_decals;
bool Link_special_point_subsystems_to_destroyed_submodels;
bool Fix_density_moment_of_inertia;
bool Fix_collision_moment_of_inertia;
bool Fix_gameseq_push_state;


#ifdef WITH_DISCORD
// coverity[GLOBAL_INIT_ORDER] -- safe; OptionBuilder::finish() uses Meyers singleton
static auto DiscordOption __UNUSED = options::OptionBuilder<bool>("Game.Discord",
                     std::pair<const char*, int>{"Discord Presence", 1754},
                     std::pair<const char*, int>{"Toggle Discord Rich Presence", 1755})
                     .category(std::make_pair("Game", 1824))
                     .default_val(Discord_presence)
                     .level(options::ExpertLevel::Advanced)
                     .importance(55)
                     .change_listener([](bool val, bool) {
                          if(Discord_presence){
                               if (!val) {
                                    Discord_presence = false;
                                    libs::discord::shutdown();
                               }
                          } else {
                               if (val) {
                                    Discord_presence = true;
                                    libs::discord::init();
                               }
                          }
                          return true;
                     })
                     .finish();
#endif

void mod_table_set_version_flags();

void parse_mod_table(const char *filename)
{
	char *saved_Mp = NULL;

	try
	{
		if (filename == NULL)
			read_file_text_from_default(defaults_get_file("game_settings.tbl"));
		else
			read_file_text(filename, CF_TYPE_TABLES);

		reset_parse();

		// allow settings to be in any order, just as in parse_ai_profiles_tbl
		while (!check_for_string("#END"))
		{
			// start parsing
			optional_string("#GAME SETTINGS");

			if (optional_string("$Minimum version:") || optional_string("$Target Version:")) {
				Targeted_version = gameversion::parse_version();

				mprintf(("Game Settings Table: Parsed target version of %s\n", gameversion::format_version(Targeted_version).c_str()));

				if (!gameversion::check_at_least(Targeted_version)) {
					Error(LOCATION, "This modification needs at least version %s of FreeSpace Open. However, the current is only %s!",
						gameversion::format_version(Targeted_version).c_str(),
						gameversion::format_version(gameversion::get_executable_version()).c_str());
				}

				// whenever we specify a version, set the flags for that version
				mod_table_set_version_flags();
			}

			if (optional_string("$Window title:")) {
				stuff_string(Window_title, F_NAME);
			}

			if (optional_string("$Window icon:")) {
				stuff_string(Window_icon_path, F_NAME);
			}

			if (optional_string("$Mod title:")) {
				stuff_string(Mod_title, F_NAME);
			}

			if (optional_string("$Mod version:")) {
				stuff_string(Mod_version, F_NAME);
			}
		
			if (optional_string("$Unicode mode:")) {
				stuff_boolean(&Unicode_text_mode);
			}

			if (optional_string("$Splash screens:")) {
				while (optional_string("+Bitmap:")) {
					splash_screen splash;
					stuff_string(splash.filename, F_NAME);

					// remove extension?
					if (drop_extension(splash.filename)) {
						mprintf(("Game Settings Table: Removed extension on splash screen file name %s\n", splash.filename.c_str()));
					}

					if (optional_string("+Aspect Ratio:")) {
						stuff_float(&splash.aspect_ratio_exact);
					}
					if (optional_string("+Aspect Ratio Min:")) {
						stuff_float(&splash.aspect_ratio_min);
					}
					if (optional_string("+Aspect Ratio Max:")) {
						stuff_float(&splash.aspect_ratio_max);
					}

					if (splash.aspect_ratio_exact != 0.0f && (splash.aspect_ratio_min != 0.0f || splash.aspect_ratio_max != 0.0f)) {
						Warning(LOCATION, "Game Settings Table: An exact aspect ratio and either a min or max aspect ratio were supplied for '%s'.  Only the exact value will be used.", splash.filename.c_str());
						splash.aspect_ratio_min = 0.0f;
						splash.aspect_ratio_max = 0.0f;
					}

					if (splash.aspect_ratio_exact == 0.0f && splash.aspect_ratio_min == 0.0f && splash.aspect_ratio_max == 0.0f) {
						splash.is_default = true;
					}

					Splash_screens.push_back(std::move(splash));
				}
			}

			if (optional_string("$Splash fade in time:")) {
				int val;
				stuff_int(&val);
			
				if (val < 0) {
					mprintf(("Game Settings Table: Got splash fade in time of %i. It must be >= 0! Ignoring!", val));
				} else {
					Splash_fade_in_time = val;
				}
			}

			if (optional_string("$Splash fade out time:")) {
				int val;
				stuff_int(&val);

				if (val < 0) {
					mprintf(("Game Settings Table: Got splash fade out time of %i. It must be >= 0! Ignoring!", val));
				} else {
					Splash_fade_out_time = val;
				}
			}

			if (optional_string("$Center splash logo:")) {
				stuff_boolean(&Splash_logo_center);
			}

			if (optional_string("$Disable FSO Internal Loadout Restoration System:")) {
				stuff_boolean(&Disable_internal_loadout_restoration_system);
			}

			if (optional_string("$Lua API returns nil instead of invalid object:")) {
				stuff_boolean(&Lua_API_returns_nil_instead_of_invalid_object);
			}

			optional_string("#LOCALIZATION SETTINGS");

			if (optional_string("$Use tabled strings for the default language:")) {
				stuff_boolean(&Use_tabled_strings_for_default_language);
			}

			if (optional_string("$Don't initalize built-in languages by default:")) {
				stuff_boolean(&No_built_in_languages);
			}

			if (optional_string("$Don't pre-empt training message voice:")) {
				stuff_boolean(&Dont_preempt_training_voice);
			}

			optional_string("#CAMPAIGN SETTINGS");

			if (optional_string("$Default Campaign File Name:")) {
				char temp[MAX_FILENAME_LEN];
				stuff_string(temp, F_NAME, MAX_FILENAME_LEN);

				// remove extension?
				if (drop_extension(temp)) {
					mprintf(("Game Settings Table: Removed extension on default campaign file name %s\n", temp));
				}

				// check length
				size_t maxlen = (MAX_FILENAME_LEN - 4);
				auto len = strlen(temp);
				if (len > maxlen) {
					error_display(0, "Token too long: [%s].  Length = " SIZE_T_ARG ".  Max is " SIZE_T_ARG ".", temp, len, maxlen);
					temp[maxlen] = 0;
				}

				strcpy_s(Default_campaign_file_name, temp);
			}

			if (optional_string("#Ignored Campaign File Names")) {
				SCP_string campaign_name;

				while (optional_string("$Campaign File Name:")) {
					stuff_string(campaign_name, F_NAME);

					// remove extension?
					if (drop_extension(campaign_name)) {
						mprintf(("Game Settings Table: Removed extension on ignored campaign file name %s\n", campaign_name.c_str()));
					}

					// we want case-insensitive matching, so make this lowercase
					SCP_tolower(campaign_name);

					Ignored_campaigns.push_back(campaign_name);
				}
			}

			// Note: this feature does not ignore missions that are contained in campaigns
			if (optional_string("#Ignored Mission File Names")) {
				SCP_string mission_name;

				while (optional_string("$Mission File Name:")) {
					stuff_string(mission_name, F_NAME);

					// remove extension?
					if (drop_extension(mission_name)) {
						mprintf(("Game Settings Table: Removed extension on ignored mission file name %s\n", mission_name.c_str()));
					}

					// we want case-insensitive matching, so make this lowercase
					SCP_tolower(mission_name);

					Ignored_missions.push_back(mission_name);
				}
			}

			if (optional_string("$Red-alert applies to delayed ships:")) {
				stuff_boolean(&Red_alert_applies_to_delayed_ships);
			}

			optional_string("#HUD SETTINGS");

			// how long should the game wait before displaying a directive?
			if (optional_string("$Directive Wait Time:")) {
				stuff_int(&Directive_wait_time);
			}

			if (optional_string("$Cutscene camera displays HUD:")) {
				stuff_boolean(&Cutscene_camera_displays_hud);
			}
			// compatibility
			if (optional_string("$Cutscene camera disables HUD:")) {
				mprintf(("Game Settings Table: \"$$Cutscene camera disables HUD\" is deprecated in favor of \"$Cutscene camera displays HUD\"\n"));
				bool temp;
				stuff_boolean(&temp);
				Cutscene_camera_displays_hud = !temp;
			}

			if (optional_string("$Full color head animations:") || optional_string("$Full colour head animations:")) {
				stuff_boolean(&Full_color_head_anis);
			}
			// compatibility
			if (optional_string("$Color head animations with hud colors:") || optional_string("$Colour head animations with hud colours:")) {
				mprintf(("Game Settings Table: \"$Color head animations with hud colors\" is deprecated in favor of \"$Full color head animations\"\n"));
				bool temp;
				stuff_boolean(&temp);
				Full_color_head_anis = !temp;
			}

			if (optional_string("$Don't automatically select a turret when targeting a ship:")) {
				stuff_boolean(&Dont_automatically_select_turret_when_targeting_ship);
			}

			if (optional_string("$Auto select subsystem under reticle when targeting same ship:")) {
				stuff_boolean(&Automatically_select_subsystem_under_reticle_when_targeting_same_ship);
			}

			if (optional_string("$Supernova hits at zero:")) {
				stuff_boolean(&Supernova_hits_at_zero);
			}

			if (optional_string("$Always warn player about unbound keys used in Directives Gauge:")) {
				stuff_boolean(&Always_warn_player_about_unbound_keys);
			}

			if (optional_string("$HUD drop shadows enabled by default:")) {
				stuff_boolean(&HUD_shadows_default);
			}

			if (optional_string("$Unify scanning behavior:")) {
				stuff_boolean(&Use_new_scanning_behavior);
			}

			if (optional_string("$Don't show callsigns in the escort list:")) {
				stuff_boolean(&Dont_show_callsigns_in_escort_list);
			}

			if (optional_string("$Hide main Rearm/Repair items in Comms Gauge:")) {
				stuff_boolean(&Hide_main_rearm_items_in_comms_gauge);
			}

			if (optional_string("$Always show selected item in Comms Gauge:")) {
				stuff_boolean(&Always_show_selected_item_in_comms_gauge);
			}

			if (optional_string("$Available squad orders:")) {
				// this list replaces any list from a previously parsed table, rather than adding to it
				Parsed_comm_orders.clear();

				SCP_string order_type;
				SCP_string text;
				char checked_text[MAX_MENU_ITEM_TEXT_SIZE];
				int xstr_id;
				while (optional_string("+Order Type:")) {
					stuff_string(order_type, F_NAME);
					required_string("+Text:");
					stuff_string(text, F_RAW);
					// checked while this table is open, so that a warning names it
					// sized to the comms gauge's buffer, so overlong text is cut here instead of failing in the gauge
					lcl_ext_localize(text.c_str(), checked_text, MAX_MENU_ITEM_TEXT_SIZE - 1, &xstr_id);
					// language files load after this table, so an XSTR waits for hud_init_comm_orders() to translate it
					if (xstr_id < 0) {
						text = checked_text;
					}
					if (!stricmp(order_type.c_str(), "MESSAGE SHIPS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::MSG_SHIPS, text);
					} else if (!stricmp(order_type.c_str(), "MESSAGE WINGS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::MSG_WINGS, text);
					} else if (!stricmp(order_type.c_str(), "MESSAGE ALL FIGHTERS AND BOMBERS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::MSG_ALL_FIGHTERS_AND_BOMBERS, text);
					} else if (!stricmp(order_type.c_str(), "MESSAGE ALL FIGHTERS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::MSG_ALL_FIGHTERS, text);
					} else if (!stricmp(order_type.c_str(), "MESSAGE ALL BOMBERS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::MSG_ALL_BOMBERS, text);
					} else if (!stricmp(order_type.c_str(), "REINFORCEMENTS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::REINFORCEMENTS, text);
					} else if (!stricmp(order_type.c_str(), "REARM/REPAIR SUBSYSTEMS")) {
						Parsed_comm_orders.emplace_back(CommOrderType::REARM_REPAIR, text);
					} else if (!stricmp(order_type.c_str(), "ABORT REARM")) {
						Parsed_comm_orders.emplace_back(CommOrderType::ABORT_REARM, text);
					} else {
						error_display(0, "Game Settings Table: Invalid squad order type %s found!  Skipping this entry.", order_type.c_str());
					}
				}
			}

			optional_string("#SEXP SETTINGS");

			if (optional_string("$Loop SEXPs Then Arguments:")) {
				stuff_boolean(&True_loop_argument_sexps);
			}

			if (optional_string("$Use Alternate Chaining Behavior:")) {
				stuff_boolean(&Alternate_chaining_behavior);
			}

			if (optional_string("$Fixed Chaining To Repeating Events:")) {
				stuff_boolean(&Fixed_chaining_to_repeat);
			}

			if (optional_string("$Use host orientation for set-camera-facing:")) {
				stuff_boolean(&Use_host_orientation_for_set_camera_facing);
			}

			if (optional_string("$Use model eyepoint for set-camera-host:")) 
			{
				stuff_boolean(&Use_model_eyepoint_for_set_camera_host);
			}

			if (optional_string("$Use model eyepoint normals:"))
			{
				stuff_boolean(&Use_model_eyepoint_normals);
			}

			if (optional_string("$Show-subtitle uses pixels:")) {
				stuff_boolean(&Show_subtitle_uses_pixels);
			}

			if (optional_string("$Show-subtitle base resolution:")) {
				int base_res[2];
				if (stuff_int_list(base_res, 2) == 2) {
					if (base_res[0] >= 640 && base_res[1] >= 480) {
						Show_subtitle_screen_base_res[0] = base_res[0];
						Show_subtitle_screen_base_res[1] = base_res[1];
					} else {
						Warning(LOCATION, "$Show-subtitle base resolution: arguments must be at least 640x480!");
					}
				} else {
					Warning(LOCATION, "$Show-subtitle base resolution: must specify two arguments");
				}
			}

			if (optional_string("$HUD-set-coords base resolution:")) {
				int base_res[2];
				if (stuff_int_list(base_res, 2) == 2) {
					if (base_res[0] >= 640 && base_res[1] >= 480) {
						HUD_set_coords_screen_base_res[0] = base_res[0];
						HUD_set_coords_screen_base_res[1] = base_res[1];
					} else {
						Warning(LOCATION, "$HUD-set-coords base resolution: arguments must be at least 640x480!");
					}
				} else {
					Warning(LOCATION, "$HUD-set-coords base resolution: must specify two arguments");
				}
			}

			if (optional_string("$Always Show Directive Value Count:")) {
				stuff_boolean(&Always_show_directive_value_count);
			}

			optional_string("#GRAPHICS SETTINGS");

			if (optional_string("$Enable External Shaders:")) {
				stuff_boolean(&Enable_external_shaders);
			}

			if (optional_string_either("$Default Detail Level:", "$Default Detail Preset:") != -1) {
				int detail_preset;

				stuff_int(&detail_preset);

				if (detail_preset < 0 || detail_preset > static_cast<int>(DefaultDetailPreset::Num_detail_presets) - 1) {
					error_display(0, "Invalid detail preset: %i, setting to %i", detail_preset, static_cast<int>(Default_detail_preset));
				}
				else {
					Default_detail_preset = static_cast<DefaultDetailPreset>(detail_preset);
				}
			}

			if (optional_string("$Briefing Window FOV:")) {
				stuff_float(&Briefing_window_FOV);
			}

			if (optional_string("$Generic Pain Flash Factor:")) {
				float temp;
				stuff_float(&temp);
				if (temp >= 0.0f) {
					Generic_pain_flash_factor = temp;
				}
			}

			if (optional_string("$Shield Pain Flash Factor:")) {
				float temp;
				stuff_float(&temp);
				if (temp >= 0.0f) {
					Shield_pain_flash_factor = temp;
				}
			}

			if (optional_string("$EMP Pain Flash Factor:")) {
				float temp;
				stuff_float(&temp);
				if (temp >= 0.0f) {
					Emp_pain_flash_factor = temp;
				}
			}

			if (optional_string("$EMP Pain Flash Color:") || optional_string("$EMP Pain Flash Colour:")) {
				int rgb[3];
				stuff_int_list(rgb, 3);
				if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
					Emp_pain_flash_color = std::make_tuple(static_cast<float>(rgb[0])/255, static_cast<float>(rgb[1])/255, static_cast<float>(rgb[2])/255);
				} else {
					error_display(0, "$EMP Pain Flash Color is %i, %i, %i. "
						"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
				}
			}

			if (optional_string("$BMPMAN Slot Limit:")) {
				int tmp;
				stuff_int(&tmp);

				mprintf(("Game Settings Table: $BMPMAN Slot Limit is deprecated and should be removed. It is not needed anymore.\n"));
			}

			if (optional_string("$EMP Arc Color:") || optional_string("$EMP Arc Colour:")) {
				if (optional_string("+Primary Color Option 1:") || optional_string("+Primary Colour Option 1:")) {
					int rgb[3];
					stuff_int_list(rgb, 3);
					if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
						gr_init_color(&Arc_color_emp_p1, rgb[0], rgb[1], rgb[2]);
					} else {
						error_display(0, "$EMP Arc Color: +Primary Color Option 1 is %i, %i, %i. "
							"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
					}
				}
				if (optional_string("+Primary Color Option 2:") || optional_string("+Primary Colour Option 2:")) {
					int rgb[3];
					stuff_int_list(rgb, 3);
					if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
						gr_init_color(&Arc_color_emp_p2, rgb[0], rgb[1], rgb[2]);
					} else {
						error_display(0, "$EMP Arc Color: +Primary Color Option 2 is %i, %i, %i. "
							"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
					}
				}
				if (optional_string("+Secondary Color Option 1:") || optional_string("+Secondary Colour Option 1:")) {
					int rgb[3];
					stuff_int_list(rgb, 3);
					if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
						gr_init_color(&Arc_color_emp_s1, rgb[0], rgb[1], rgb[2]);
					} else {
						error_display(0,"$EMP Arc Color: +Secondary Color Option 1 is %i, %i, %i. "
							"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
					}
				}
			}

			if (optional_string("$EMP Arc Width:")) {
				if (optional_string("+Width Default:")) {
					stuff_float(&Arc_width_default_emp);
				}
				if (optional_string("+Width Radius Multiplier:")) {
					stuff_float(&Arc_width_radius_multiplier_emp);
				}
				if (optional_string("+Do Not Use Width Multiplier Over Radius:")) {
					stuff_float(&Arc_width_no_multiply_over_radius_emp);
				}
				if (optional_string("+Width Radius Minimum:")) {
					stuff_float(&Arc_width_minimum_emp);
				}
			}

			if (optional_string("$Damage Arc Color:") || optional_string("$Damage Arc Colour:")) {
				if (optional_string("+Primary Color Option 1:") || optional_string("+Primary Colour Option 1:")) {
					int rgb[3];
					stuff_int_list(rgb, 3);
					if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
						gr_init_color(&Arc_color_damage_p1, rgb[0], rgb[1], rgb[2]);
					} else {
						error_display(0, "Damage Arc Color: +Primary Color Option 1 is %i, %i, %i. "
							"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
					}
				}
				if (optional_string("+Primary Color Option 2:") || optional_string("+Primary Colour Option 2:")) {
					int rgb[3];
					stuff_int_list(rgb, 3);
					if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
						gr_init_color(&Arc_color_damage_p2, rgb[0], rgb[1], rgb[2]);
					} else {
						error_display(0, "$Damage Arc Color: +Primary Color Option 2 is %i, %i, %i. "
							"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
					}
				}
				if (optional_string("+Secondary Color Option 1:") || optional_string("+Secondary Colour Option 1:")) {
					int rgb[3];
					stuff_int_list(rgb, 3);
					if ((rgb[0] >= 0 && rgb[0] <= 255) && (rgb[1] >= 0 && rgb[1] <= 255) && (rgb[2] >= 0 && rgb[2] <= 255)) {
						gr_init_color(&Arc_color_damage_s1, rgb[0], rgb[1], rgb[2]);
					} else {
						error_display(0, "$Damage Arc Color: +Secondary Color Option 1 is %i, %i, %i. "
							"One or more of these values is not within the range of 0-255. Assuming default color.", rgb[0], rgb[1], rgb[2]);
					}
				}
			}

			if (optional_string("$Damage Arc Width:")) {
				if (optional_string("+Width Default:")) {
					stuff_float(&Arc_width_default_damage);
				}
				if (optional_string("+Width Radius Multiplier:")) {
					stuff_float(&Arc_width_radius_multiplier_damage);
				}
				if (optional_string("+Do Not Use Width Multiplier Over Radius:")) {
					stuff_float(&Arc_width_no_multiply_over_radius_damage);
				}
				if (optional_string("+Width Radius Minimum:")) {
					stuff_float(&Arc_width_minimum_damage);
				}
			}

			if (optional_string("$Requires Rendering Feature:")) {
				SCP_vector<SCP_string> ext_strings;
				stuff_string_list(ext_strings);

				for (auto& ext_str : ext_strings) {
					auto ext = std::find_if(&gr_capabilities[0], &gr_capabilities[gr_capabilities_num],
									[ext_str](const gr_capability_def &ext_pair) { return !stricmp(ext_pair.parse_name, ext_str.c_str()); });
					if (ext != &gr_capabilities[gr_capabilities_num]) {
						Required_render_ext.push_back(ext->capability);
					}
				}
			}

			if (optional_string("$Render player muzzle flashes in cockpit:")) {
				stuff_boolean(&Render_player_mflash);
			}

			if (optional_string("$Glowpoint nebula visibility factor:")) {
				stuff_float(&Neb2_fog_visibility_glowpoint);
			}

			if (optional_string("$Shield nebula visibility factor:")) {
				stuff_float(&Neb2_fog_visibility_shield);
			}

			if (optional_string("$Thruster nebula visibility factor:")) {
				stuff_float(&Neb2_fog_visibility_thruster);
			}

			if (optional_string("$Beams affected by nebula visibility:")) {
				stuff_boolean(&Neb_affects_beams);

				if (optional_string("+Constant visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_beam_const);
				}

				if (optional_string("+Scaled visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_beam_scaled_factor);
				}
			}

			if (optional_string("$Weapons affected by nebula visibility:")) {
				stuff_boolean(&Neb_affects_weapons);

				if (optional_string("+Weapon visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_weapon);
				}

				if (optional_string("+Trail visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_trail);
				}

				if (optional_string("+Shockwave visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_shockwave);
				}
			}

			if (optional_string("$Particles affected by nebula visibility:")) {
				stuff_boolean(&Neb_affects_particles);

				if (optional_string("+Constant visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_particle_const);
				}

				if (optional_string("+Scaled visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_particle_scaled_factor);
				}
			}
		
			if (optional_string("$Fireballs affected by nebula visibility:")) {
				stuff_boolean(&Neb_affects_fireballs);

				if (optional_string("+Constant visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_fireball_const);
				}

				if (optional_string("+Scaled visibility factor:")) {
					stuff_float(&Neb2_fog_visibility_fireball_scaled_factor);
				}
			}

			if (optional_string("$Shadow Quality Default:")) {
				int quality;
				stuff_int(&quality);
				// only set values if shadows are enabled and using default quality --wookieejedi
				if (Shadow_quality_uses_mod_option) {
					switch (quality) {
					case 0:
						Shadow_quality = ShadowQuality::Disabled;
						break;
					case 1:
						Shadow_quality = ShadowQuality::Low;
						break;
					case 2:
						Shadow_quality = ShadowQuality::Medium;
						break;
					case 3:
						Shadow_quality = ShadowQuality::High;
						break;
					case 4:
						Shadow_quality = ShadowQuality::Ultra;
						break;
					default:
						// Shadow_quality was already set in cmdline.cpp, so just keep that default --wookieejedi
						mprintf(("Game Settings Table: '$Shadow Quality Default:' value for default shadow quality %d is invalid. Using default quality of %d...\n", quality, static_cast<int>(Shadow_quality)));
						break;
					}
				}
			}

			if (optional_string("$Shadow Cascade Distances:")) {
				SCP_vector<float> dis;
				stuff_float_list(dis);
				bool valid = !dis.empty() && dis[0] >= 0.0f;
				for (size_t i = 1; valid && i < dis.size(); i++) {
					valid = dis[i] > dis[i - 1];
				}
				if (valid) {
					Shadow_distances = std::move(dis);
					Num_shadow_cascades = static_cast<int>(Shadow_distances.size());
				} else {
					error_display(0, "$Shadow Cascade Distances: values must be non-negative and strictly increasing. Assuming default distances.");
				}
			}

			if (optional_string("$Shadow Cascade Distances Cockpit:")) {
				SCP_vector<float> dis;
				stuff_float_list(dis);
				bool valid = !dis.empty() && dis[0] >= 0.0f;
				for (size_t i = 1; valid && i < dis.size(); i++) {
					valid = dis[i] > dis[i - 1];
				}
				if (valid) {
					Shadow_distances_cockpit = std::move(dis);
					Num_cockpit_shadow_cascades = static_cast<int>(Shadow_distances_cockpit.size());
				} else {
					error_display(0, "$Shadow Cascade Distances Cockpit: values must be non-negative and strictly increasing. Assuming default distances.");
				}
			}

			// Per-cascade shadow map filter radius, in shadow map UV units, for a
			// Sol-sized sun. It is no longer the final width: shadow_cascade_params_bind()
			// scales these by the sun's apparent size relative to Sol, so that the same
			// $SunAngularSize: drives both shadow-mapped and raytraced softness. A mod that
			// tuned these against retail/MediaVPs sun art keeps the look it tuned for --
			// see shadow_smoothness_scale() in shadows.cpp for why Sol is the reference.
			if (optional_string("$Shadow Smoothness Factor:")) {
				SCP_vector<float> smoothness;
				stuff_float_list(smoothness);
				bool valid = !smoothness.empty();
				for (size_t i = 0; valid && i < smoothness.size(); i++) {
					valid = smoothness[i] > 0.0f;
				}
				if (valid) {
					Shadow_smoothness_factor = std::move(smoothness);
				} else {
					error_display(0, "$Shadow Smoothness Factor: all values must be > 0. Using defaults.");
				}
			}

			if (optional_string("$Shadow Disable Techroom:")) {
				stuff_boolean(&Shadow_disable_overrides.disable_techroom);
			}

			if (optional_string("$Shadow Disable Cockpit:")) {
				stuff_boolean(&Shadow_disable_overrides.disable_cockpit);
			}

			if (optional_string("$Shadow Disable Mission Brief Weapons:")) {
				stuff_boolean(&Shadow_disable_overrides.disable_mission_select_weapons);
			}

			if (optional_string("$Shadow Disable Mission Brief Ships:")) {
				stuff_boolean(&Shadow_disable_overrides.disable_mission_select_ships);
			}

			if (optional_string("$Show Ship Casts Shadow:")) {
				stuff_boolean(&Show_ship_casts_shadow);
			}

			if (optional_string("$Ship Model And Cockpit Share Coordinate Space:")) {
				stuff_boolean(&Cockpit_shares_coordinate_space);
			}

			if (optional_string("$Show Ship enabled only if Cockpits enabled:")) {
				stuff_boolean(&Show_ship_only_if_cockpits_enabled);
			}

			if (optional_string("$Minimum Pixel Size Thrusters:")) {
				stuff_float(&Min_pixel_size_thruster);
			}
			if (optional_string("$Minimum Pixel Size Beams:")) {
				stuff_float(&Min_pixel_size_beam);
			}
			if (optional_string("$Minimum Pixel Size Muzzle Flashes:")) {
				stuff_float(&Min_pizel_size_muzzleflash);
			}
			if (optional_string("$Minimum Pixel Size Trails:")) {
				stuff_float(&Min_pixel_size_trail);
			}
			if (optional_string("$Minimum Pixel Size Lasers:")) {
				stuff_float(&Min_pixel_size_laser);
			}

			if (optional_string("$Do Not Render Lasers Below Length:")) {
				stuff_float(&Do_not_render_lasers_below_length);
			}

			if (optional_string("$Do Not Render Lasers Below Radius:")) {
				stuff_float(&Do_not_render_lasers_below_radius);
			}

			if (optional_string("$Thruster easing value:")) {
				stuff_float(&Thruster_easing);
				if (Thruster_easing <= 0.0f) {
					Warning(LOCATION, "A \'Thruster easing value\' less than or equal to 0 will not be used.\n");
				}

			}

			if (optional_string("$Primary Thruster Glow Depth Factor:")) {
				stuff_float(&Primary_thruster_glow_depth_factor);
			}

			if (optional_string("$Tertiary Thruster Glow Depth Factor:")) {
				stuff_float(&Tertiary_thruster_glow_depth_factor);
			}

			if (optional_string("$SCPUI attempts to load hires animations:")) {
				stuff_boolean(&SCPUI_loads_hi_res_animations);
			}

			if (optional_string("$Max draw distance:")) {
				stuff_float(&Max_draw_distance);

				if (fl_near_zero(Max_draw_distance) || Max_draw_distance < 0.0f) {
					Warning(LOCATION, "The $Max draw distance must be above 0. Using default value.\n");
					Max_draw_distance = Default_max_draw_distance;
				} 
			}

			if (optional_string("$Min draw distance:")) {
				stuff_float(&Min_draw_distance);

				if (fl_near_zero(Min_draw_distance) || Min_draw_distance < 0.0f) {
					Warning(LOCATION, "The $Min draw distance must be above 0. Using default value.\n");
					Min_draw_distance = Default_min_draw_distance;
				}
			}

			if (Min_draw_distance >= Max_draw_distance) {
				Warning(LOCATION, "The $Min draw distance must be strictly less than the $Max draw distance. Using default values for both.\n");
				Min_draw_distance = Default_min_draw_distance;
				Max_draw_distance = Default_max_draw_distance;
			}

			if (optional_string("$Randomize particle rotation:")) {
				stuff_boolean(&Randomize_particle_rotation);
			}

			if (optional_string("$Disable shield effects:")) {
				stuff_boolean(&Disable_shield_effects);
			}

			if (optional_string("$Disable all non-custom generic debris:")) {
				stuff_boolean(&Disable_all_noncustom_generic_debris);
			}

			if (optional_string("$Render insignias as decals:")) {
				stuff_boolean(&Render_insignias_as_decals);
			}

			optional_string("#NETWORK SETTINGS");

			if (optional_string("$FS2NetD port:")) {
				stuff_int(&FS2NetD_port);
			}

			if (optional_string("$Default object update level for multiplayer:")) {
				int object_update;
				stuff_int(&object_update);
				if ((object_update >= OBJ_UPDATE_LOW) && (object_update <= OBJ_UPDATE_LAN)) {
					Default_multi_object_update_level = object_update;
				} else {
					mprintf(("Game Settings Table: '$Default object update level for multiplayer:' value of %d is not between %d and %d. Using default value of %d.\n", object_update, OBJ_UPDATE_LOW, OBJ_UPDATE_LAN, OBJ_UPDATE_HIGH));
				}
			}

			optional_string("#SOUND SETTINGS");

			if (optional_string("$Default Sound Volume:")) {
				float snd_default;
				stuff_float(&snd_default);
				if ((snd_default >= 0) && (snd_default <= 1.0)) {
					Default_sound_volume = snd_default;
				} else {
					error_display(0, "$Default Sound Volume is %f. It is not within 0-1.0 and will not be used. ", snd_default);
				}
			}

			if (optional_string("$Default Music Volume:")) {
				float music_default;
				stuff_float(&music_default);
				if ((music_default >= 0) && (music_default <= 1.0)) {
					Default_music_volume = music_default;
				} else {
					error_display(0, "$Default Music Volume is %f. It is not within 0-1.0 and will not be used. ", music_default);
				}
			}

			if (optional_string("$Default Voice Volume:")) {
				float voice_default;
				stuff_float(&voice_default);
				if ((voice_default >= 0) && (voice_default <= 1.0)) {
					Default_voice_volume = voice_default;
				} else {
					error_display(0, "$Default Voice Volume is %f. It is not within 0-1.0 and will not be used. ", voice_default);
				}
			}

			if (optional_string("$Use weapon class impact sounds for hits to player:")) {
				stuff_boolean(&Use_weapon_class_sounds_for_hits_to_player);
			}

			if (optional_string("$Play thruster sounds for the player:")) {
				stuff_boolean(&Play_thruster_sounds_for_player);
			}

			if (optional_string("$Unify minimum engine sound:")) {
				stuff_boolean(&Unify_minimum_engine_sound);
			}

			if (optional_string("$Disabled or disrupted engines are silent:")) {
				stuff_boolean(&Disabled_or_disrupted_engines_silent);
			}

			optional_string("#FRED SETTINGS");

			if (optional_string("$Disable Hard Coded Message Head Ani Files:")) {
				stuff_boolean(&Disable_hc_message_ani);
			}

			if (optional_string("$Add Message Head Ani Files:")) {
				SCP_string head_name;
				while (optional_string("+Head:")) {
					stuff_string(head_name, F_NAME);

					// remove extension?
					if (drop_extension(head_name)) {
						mprintf(("Game Settings Table: Removed extension on head ani file name %s\n", head_name.c_str()));
					}

					Custom_head_anis.push_back(head_name);
				}
			}

			if (optional_string("$Enable scripting in FRED:")) {
				stuff_boolean(&Enable_scripts_in_fred);
			}

			if (optional_string("$FRED Briefing window resolution:")) {
				int res[2];
				if (stuff_int_list(res, 2) == 2) {
					Briefing_window_resolution[0] = res[0];
					Briefing_window_resolution[1] = res[1];
				} else {
					Warning(LOCATION, "$FRED Briefing window resolution: must specify two arguments");
				}
			}


			if (optional_string("$Ignore Music Files In Music Player:")) {
				SCP_string music_name;
				while (optional_string("+File:")) {
					stuff_string(music_name, F_NAME);

					drop_extension(music_name);

					Ignored_music_player_files.push_back(music_name);
				}
			}

			if (optional_string("$FRED spacemouse nonlinearities:")) {
	#define SPACEMOUSE_NONLINEARITY(name, id) \
				if (optional_string("+" name " exponent:")) \
					stuff_float(&std::get<0>(Fred_spacemouse_nonlinearity[id])); \
				if (optional_string("+" name " scale:")) \
					stuff_float(&std::get<1>(Fred_spacemouse_nonlinearity[id]));
				SPACEMOUSE_NONLINEARITY("Sideways", 0);
				SPACEMOUSE_NONLINEARITY("Forwards", 1);
				SPACEMOUSE_NONLINEARITY("Upwards", 2);
				SPACEMOUSE_NONLINEARITY("Pitch", 3);
				SPACEMOUSE_NONLINEARITY("Bank", 4);
				SPACEMOUSE_NONLINEARITY("Heading", 5);
	#undef SPACEMOUSE_NONLINEARITY

			}

			if (optional_string("$Skybox internal depth consistency:")) {
				stuff_boolean(&Skybox_internal_depth_consistency);
			}

			optional_string("#OTHER SETTINGS");

			if (optional_string("$Fixed Turret Collisions:")) {
				stuff_boolean(&Fixed_turret_collisions);
			}

			if (optional_string("$Fixed Missile Detonation:")) {
				stuff_boolean(&Fixed_missile_detonation);
			}

			if (optional_string("$Damage Impacted Subsystem First:")) {
				stuff_boolean(&Damage_impacted_subsystem_first);
			}

			if (optional_string("$Use 3d ship select:")) {
				stuff_boolean(&Use_3d_ship_select);
			}

			if (optional_string("$Default ship select effect:")) {
				char effect[NAME_LENGTH];
				stuff_string(effect, F_NAME, NAME_LENGTH);
				if (!stricmp(effect, "FS2"))
					Default_ship_select_effect = 2;
				else if (!stricmp(effect, "FS1"))
					Default_ship_select_effect = 1;
				else if (!stricmp(effect, "off"))
					Default_ship_select_effect = 0;
			}

			if (optional_string("$Use 3d ship icons:")) {
				stuff_boolean(&Use_3d_ship_icons);
			}

			if (optional_string("$Use 3d weapon select:")) {
				stuff_boolean(&Use_3d_weapon_select);
			}

			if (optional_string("$Default weapon select effect:")) {
				char effect[NAME_LENGTH];
				stuff_string(effect, F_NAME, NAME_LENGTH);
				if (!stricmp(effect, "FS2"))
					Default_weapon_select_effect = 2;
				else if (!stricmp(effect, "FS1"))
					Default_weapon_select_effect = 1;
				else if (!stricmp(effect, "off"))
					Default_weapon_select_effect = 0;
			}

			if (optional_string("$Use 3d weapon icons:")) {
				stuff_boolean(&Use_3d_weapon_icons);
			}

			if (optional_string_either("$FS2 effect grid color:", "$FS2 effect grid colour:") >= 0) {
				int rgb[3];
				stuff_int_list(rgb, 3);
				CLAMP(rgb[0], 0, 255);
				CLAMP(rgb[1], 0, 255);
				CLAMP(rgb[2], 0, 255);
				gr_init_color(&Default_fs2_effect_grid_color, rgb[0], rgb[1], rgb[2]);
			}

			if (optional_string_either("$FS2 effect scanline color:", "$FS2 effect scanline colour:") >= 0) {
				int rgb[3];
				stuff_int_list(rgb, 3);
				CLAMP(rgb[0], 0, 255);
				CLAMP(rgb[1], 0, 255);
				CLAMP(rgb[2], 0, 255);
				gr_init_color(&Default_fs2_effect_scanline_color, rgb[0], rgb[1], rgb[2]);
			}

			if (optional_string("$FS2 effect grid density:")) {
				int tmp;
				stuff_int(&tmp);
				// only set value if it is above 0
				if (tmp > 0) {
					Default_fs2_effect_grid_density = tmp;
				} else {
					Warning(LOCATION, "The $FS2 effect grid density must be above 0.\n");
				}
			}

			if (optional_string_either("$FS2 effect wireframe color:", "$FS2 effect wireframe colour:") >= 0) {
				int rgb[3];
				stuff_int_list(rgb, 3);
				CLAMP(rgb[0], 0, 255);
				CLAMP(rgb[1], 0, 255);
				CLAMP(rgb[2], 0, 255);
				gr_init_color(&Default_fs2_effect_wireframe_color, rgb[0], rgb[1], rgb[2]);
			}

			if (optional_string("$Use 3d overhead ship:")) {
				stuff_boolean(&Use_3d_overhead_ship);
			}

			if (optional_string("$Default overhead ship style:")) {
				char effect[NAME_LENGTH];
				stuff_string(effect, F_NAME, NAME_LENGTH);
				if (!stricmp(effect, "ROTATE")) {
					Default_overhead_ship_style = OH_ROTATING;
				} else if (!stricmp(effect, "TOPVIEW")) {
					Default_overhead_ship_style = OH_TOP_VIEW;
				} else {
					error_display(0, "Unknown Select Overhead Ship Style %s, using TOPVIEW instead.", effect);
				}
			}

			if (optional_string_either("+Overhead Line Color 1:", "+Overhead Line Colour 1:") >= 0) {
				int rgba[4] = {0, 0, 0, 0};
				stuff_int_list(rgba, 4, ParseLookupType::RAW_INTEGER_TYPE);
				gr_init_alphacolor(&Overhead_line_colors[0], rgba[0], rgba[1], rgba[2], rgba[3]);
			}

			if (optional_string_either("+Overhead Line Color 2:", "+Overhead Line Colour 2:") >= 0) {
				int rgba[4] = {0, 0, 0, 0};
				stuff_int_list(rgba, 4, ParseLookupType::RAW_INTEGER_TYPE);
				gr_init_alphacolor(&Overhead_line_colors[1], rgba[0], rgba[1], rgba[2], rgba[3]);
			}

			if (optional_string_either("+Overhead Line Color 3:", "+Overhead Line Colour 3:") >= 0) {
				int rgba[4] = {0, 0, 0, 0};
				stuff_int_list(rgba, 4, ParseLookupType::RAW_INTEGER_TYPE);
				gr_init_alphacolor(&Overhead_line_colors[2], rgba[0], rgba[1], rgba[2], rgba[3]);
			}

			if (optional_string_either("+Overhead Line Color 4:", "+Overhead Line Colour 4:") >= 0) {
				int rgba[4] = {0, 0, 0, 0};
				stuff_int_list(rgba, 4, ParseLookupType::RAW_INTEGER_TYPE);
				gr_init_alphacolor(&Overhead_line_colors[3], rgba[0], rgba[1], rgba[2], rgba[3]);
			}

			if (optional_string("$Always refresh selected weapon when viewing loadout:")) {
				stuff_boolean(&Always_reset_selected_wep_on_loadout_open);
			}

			if (optional_string("$Weapons inherit parent collision group:")) {
				stuff_boolean(&Weapons_inherit_parent_collision_group);
			}

			if (optional_string("$Flight controls follow eyepoint orientation:")) {
				stuff_boolean(&Flight_controls_follow_eyepoint_orientation);
			}

			if (optional_string("$Beams Use Damage Factors:")) {
				stuff_boolean(&Beams_use_damage_factors);
			}

			if (optional_string("$Default fiction viewer UI:")) {
				char ui_name[NAME_LENGTH];
				stuff_string(ui_name, F_NAME, NAME_LENGTH);
				if (!stricmp(ui_name, "auto"))
					Default_fiction_viewer_ui = -1;
				else {
					int ui_index = fiction_viewer_ui_name_to_index(ui_name);
					if (ui_index >= 0)
						Default_fiction_viewer_ui = ui_index;
					else
						error_display(0, "Unrecognized fiction viewer UI: %s", ui_name);
				}
			}

			if (optional_string("$Movie subtitle font:")) {
				// Fonts have not been parsed at this point so we can't validate the font name here
				stuff_string(Movie_subtitle_font, F_NAME);
			}
			
			if (optional_string("$Movie subtitle color:") || optional_string("$Movie subtitle colour:")) {
				int rgba[4];
				auto n = stuff_int_list(rgba, 4);
				if (n < 3) {
					Warning(LOCATION, "Movie subtitle color requires 3 or 4 values from 0 to 255");
				} else {
					if (n < 4) {
						rgba[3] = 255;
					}
					for (int i = 0; i < 4; i++) {
						CLAMP(rgba[i], 0, 255);
						Movie_subtitle_rgba[i] = rgba[i];
					}
				}
			}

			if (optional_string("$ImGui font:")) {
				// Fonts have not been parsed yet, so validation must be deferred
				// until the font system has been initialized.
				stuff_string(ImGui_font, F_NAME);
			}

			if (optional_string("$Disable built-in translations:")) {
				stuff_boolean(&Disable_built_in_translations);
			}

			if (optional_string("$Weapon shockwave damage respects huge ship flags:")) {
				stuff_boolean(&Weapon_shockwaves_respect_huge);
			}

			if (optional_string("$Enable external default scripts:")) {
				stuff_boolean(&Enable_external_default_scripts);
			}

			if (optional_string("$Player warpout speed:")) {
				stuff_float(&Player_warpout_speed);
			}
		
			if (optional_string("$Target warpout match percent:")) {
				stuff_float(&Target_warpout_match_percent);
			}

			if (optional_string("$Minimum player warpout time:")) {
				stuff_float(&Minimum_player_warpout_time);
			}

			if (optional_string("$Enable in-game options:")) {
				stuff_boolean(&Using_in_game_options);
			}

			if (optional_string("$Dinky Shockwave Default Multiplier:")) {
				stuff_float(&Dinky_shockwave_default_multiplier);
				Dinky_shockwave_default_multiplier_specified = true;
			}

			if (optional_string("$Shockwaves Always Damage Bombs:")) {
				stuff_boolean(&Shockwaves_always_damage_bombs);
			}

			if (optional_string("$Shockwaves Damage All Object Types Once:")) {
				stuff_boolean(&Shockwaves_damage_all_obj_types_once);
			}

			if (optional_string("$Shockwaves Inherit Parent Weapon Damage Type:")) {
				stuff_boolean(&Shockwaves_inherit_parent_damage_type);
			}

			if (optional_string("$Inherited Shockwave Damage Type Added Suffix:")) {
				stuff_string(Inherited_shockwave_damage_type_suffix, F_NAME);
				Inherited_dinky_shockwave_damage_type_suffix = Inherited_shockwave_damage_type_suffix;
			}

			if (optional_string("$Inherited Dinky Shockwave Damage Type Added Suffix:")) {
				stuff_string(Inherited_dinky_shockwave_damage_type_suffix, F_NAME);
			}

			if (optional_string("$Default Shockwave Damage Type:")) {
				stuff_string(Default_shockwave_damage_type, F_NAME);
				// Should this automatically be copied to dinky shockwaves?
				Default_dinky_shockwave_damage_type = Default_shockwave_damage_type;
			}

			if (optional_string("$Default Dinky Shockwave Damage Type:")) {
				stuff_string(Default_dinky_shockwave_damage_type, F_NAME);
			}

			if (optional_string("$Use Engine Wash Intensity:")) {
				stuff_boolean(&Use_engine_wash_intensity);
			}

			if (optional_string("$Apply HUD shudder to chase view:")) {
				stuff_boolean(&Apply_shudder_to_chase_view);
			}

			if (optional_string("$Swarmers Lead Targets:")) {
				stuff_boolean(&Swarmers_lead_targets);
			}

			if (optional_string("$Damage Threshold for Weapons Subsystems to Trigger Turret Inaccuracy:")) {
				float weapon_ss_threshold;
				stuff_float(&weapon_ss_threshold);
				if ( (weapon_ss_threshold >= 0.0f) && (weapon_ss_threshold <= 1.0f) ) {
					Weapon_SS_Threshold_Turret_Inaccuracy = weapon_ss_threshold;
				} else {
					mprintf(("Game Settings Table: '$Damage Threshold for Weapons Subsystems to Trigger Turret Inaccuracy:' value of %.2f is not between 0 and 1. Using default value of 0.70.\n", weapon_ss_threshold));
				}
			}

			if (optional_string("$AI use framerate independent turning:")) {
				stuff_boolean(&Framerate_independent_turning);
			}
		
			if (optional_string("+AI respect tabled turn time and rotdamp:")) {
				stuff_boolean(&Ai_respect_tabled_turntime_rotdamp);
				if (!Framerate_independent_turning) {
					Warning(LOCATION, "\'AI respect tabled turn time and rotdamp\' requires \'AI use framerate independent turning\' in order to function.\n");
				}
			}
		
			if (optional_string("$Player starts in third person/chase view by default:")) {
				stuff_boolean(&Default_start_chase_view);
			}
		
			if (optional_string("$Custom briefing icons always override standard icons:")) {
				stuff_boolean(&Custom_briefing_icons_always_override_standard_icons);
			}

			if (optional_string("$Lead indicator behavior:")){
				SCP_string temp;
				stuff_string(temp, F_RAW);
				SCP_tolower(temp);

				if (temp == "default")
				{
					Lead_indicator_behavior = leadIndicatorBehavior::DEFAULT;
				}
				else if (temp == "multiple")
				{
					Lead_indicator_behavior = leadIndicatorBehavior::MULTIPLE;
				}
				else if (temp == "average")
				{
					Lead_indicator_behavior = leadIndicatorBehavior::AVERAGE;
				}
				else
				{
					Warning(LOCATION, "$Lead indicator behavior: Invalid selection. Must be default, multiple or average. Reverting to default.");
					Lead_indicator_behavior = leadIndicatorBehavior::DEFAULT;
				}
			}

			if (optional_string("$Use distant firepoint for all turrets:")){
				stuff_boolean(&Always_use_distant_firepoints);
			}

			if (optional_string("$Enable Discord rich presence:")) {
				stuff_boolean(&Discord_presence);
			}

			if (optional_string("$Always hide hidden ships in hotkey list:")) {
				stuff_boolean(&Hotkey_always_hide_hidden_ships);
			}

			if (optional_string("$Allow automatically assigning personas:")) {
				stuff_boolean(&Auto_assign_personas);
			}

			if (optional_string("$Countermeasures use capacity:")) {
				stuff_boolean(&Countermeasures_use_capacity);
			}

			if (optional_string("$Calculate subsystem hitpoints after parsing:")) {
				stuff_boolean(&Calculate_subsystem_hitpoints_after_parsing);
			}

			if (optional_string("$Contrails use absolute speed:")) {
				stuff_boolean(&Contrails_use_absolute_speed);
			}

			if (optional_string("$Fix scripted velocity:")) {
				stuff_boolean(&Fix_scripted_velocity);
			}

			if (optional_string("$Preload briefing icon models:")) {
				stuff_boolean(&Preload_briefing_icon_models);
			}

			if (optional_string("$Behavior for pressing Escape key in options menu:")) {
				SCP_string temp;
				stuff_string(temp, F_RAW);
				SCP_tolower(temp);

				if (temp == "default")
				{
					Escape_key_behavior_in_options = EscapeKeyBehaviorInOptions::DEFAULT;
				}
				else if (temp == "save")
				{
					Escape_key_behavior_in_options = EscapeKeyBehaviorInOptions::SAVE;
				}
				else
				{
					Warning(LOCATION, "$Behavior for pressing Escape key in options menu: Invalid selection. Must be value of 'default' or 'save'. Reverting to 'default' value.");
					Escape_key_behavior_in_options = EscapeKeyBehaviorInOptions::DEFAULT;
				}
			}

			if (optional_string("$Use closest distance method for 'Target Hostile Bomb or Bomber' control:")) {
				stuff_boolean(&Target_bomb_or_bomber_use_distance);
			}

			if (optional_string("$Objects targeted with 'Target Hostile Bomb or Bomber' control:")) {
				SCP_string temp;
				stuff_string(temp, F_RAW);
				SCP_tolower(temp);

				if (temp == "default" || temp == "bombs and bombers")
				{
					Target_bomb_or_bomber_behavior = TargetBomborBomberBehaviorOptions::BOMBS_AND_BOMBERS;
				}
				else if (temp == "only bombs")
				{
					Target_bomb_or_bomber_behavior = TargetBomborBomberBehaviorOptions::ONLY_BOMBS;
				}
				else if (temp == "only bombers")
				{
					Target_bomb_or_bomber_behavior = TargetBomborBomberBehaviorOptions::ONLY_BOMBERS;
				}
				else
				{
					Warning(LOCATION, "$Objects targeted with 'Target Hostile Bomb or Bomber' control: Invalid selection. Must be value of 'default' or 'bombs and bombers' or 'only bombs' or 'only bombers'. Reverting to 'bombs and bombers' value.");
					Target_bomb_or_bomber_behavior = TargetBomborBomberBehaviorOptions::BOMBS_AND_BOMBERS;
				}
			}

			if (optional_string("$Fix asteroid/debris field bounding box checks:")) {
				stuff_boolean(&Fix_asteroid_bounding_box_check);
			}

			if (optional_string("$Disable intro cutscene:")) {
				stuff_boolean(&Disable_intro_movie);
			}

			if (optional_string("$Show locked status for scramble missions:")) {
				stuff_boolean(&Show_locked_status_scramble_missions);
			}

			if (optional_string("$Disable expensive turret target check:")) {
				stuff_boolean(&Disable_expensive_turret_target_check);
			}

			if (optional_string("$Threshold below which shield skips damage:")) {
				float threshold;
				stuff_float(&threshold);
				if ((threshold >= 0.0f) && (threshold <= 1.0f)) {
					Shield_percent_skips_damage = threshold;
				} else {
					mprintf(("Game Settings Table: '$Threshold below which shield skips damage' value of %.2f is not between 0 and 1. Using default value of 0.10.\n", threshold));
					Shield_percent_skips_damage = 0.1f;
				}
			}

			if (optional_string("$Minimum ship radius for persistent debris:")) {
				stuff_float(&Min_radius_for_persistent_debris);
			}

			if (optional_string("$Zero-radius explosions skip fireballs:")) {
				stuff_boolean(&Zero_radius_explosions_skip_fireballs);
			}

			if (optional_string("$Link special-point subsystems to -destroyed submodels:")) {
				stuff_boolean(&Link_special_point_subsystems_to_destroyed_submodels);
			}

			if (optional_string("$Fix density moment of inertia:")) {
				stuff_boolean(&Fix_density_moment_of_inertia);
			}

			if (optional_string("$Fix collision moment of inertia:")) {
				stuff_boolean(&Fix_collision_moment_of_inertia);
			}

			if (optional_string("$Fix game state push order:")) {
				stuff_boolean(&Fix_gameseq_push_state);
			}

			// end of options ----------------------------------------

			// if we've been through once already and are at the same place, force a move
			if (saved_Mp && (saved_Mp == Mp))
			{
				char tmp[60];
				memset(tmp, 0, 60);
				strncpy(tmp, Mp, 59);
				mprintf(("WARNING: Unrecognized parameter in %s: %s\n", filename, tmp));

				Mp++;
			}

			// find next valid option
			if (!skip_to_start_of_string_either("$", "#"))
				break;
			saved_Mp = Mp;
		}

		required_string("#END");
	}
	catch (const parse::ParseException& e)
	{
		mprintf(("TABLES: Unable to parse '%s'!  Error message = %s.\n", (filename) ? filename : "<default game_settings.tbl>", e.what()));
		return;
	}
}

// Settings are logged here, not as they are parsed, so that the log shows the values actually in effect,
// including those set by $Target Version and those overridden by a later table
static void mod_table_log_settings()
{
	mprintf(("Game Settings Table: Unicode mode: %s\n", Unicode_text_mode ? "yes" : "no"));
	mprintf(("Game Settings Table: Lua API returns nil instead of invalid object: %s\n", Lua_API_returns_nil_instead_of_invalid_object ? "yes" : "no"));

	mprintf(("Game Settings Table: Use tabled strings (translations) for the default language: %s\n", Use_tabled_strings_for_default_language ? "yes" : "no"));
	mprintf(("Game Settings Table: Don't initialize built-in languages by default: %s\n", No_built_in_languages ? "yes" : "no"));
	mprintf(("Game Settings Table: %sre-empting training message voice\n", Dont_preempt_training_voice ? "Not p" : "P"));

	if (Red_alert_applies_to_delayed_ships)
		mprintf(("Game Settings Table: Red-alert stats will be loaded for ships that arrive later in missions\n"));
	else
		mprintf(("Game Settings Table: Red-alert stats will NOT be loaded for ships that arrive later in missions (this is retail behavior)\n"));

	if (Supernova_hits_at_zero)
		mprintf(("Game Settings Table: HUD timer will reach 0 when the supernova shockwave hits the player\n"));
	else
		mprintf(("Game Settings Table: HUD timer will reach %.2f when the supernova shockwave hits the player\n", SUPERNOVA_HIT_TIME));

	if (True_loop_argument_sexps)
		mprintf(("Game Settings Table: Using Reversed Loops For SEXP Arguments\n"));
	else
		mprintf(("Game Settings Table: Using Standard Loops For SEXP Arguments\n"));

	if (Alternate_chaining_behavior)
		mprintf(("Game Settings Table: Using alternate event chaining behavior\n"));
	else
		mprintf(("Game Settings Table: Using standard event chaining behavior\n"));

	if (Fixed_chaining_to_repeat)
		mprintf(("Game Settings Table: Using fixed chaining to repeating events\n"));
	else
		mprintf(("Game Settings Table: Using retail chaining to repeating events\n"));

	if (Use_host_orientation_for_set_camera_facing)
		mprintf(("Game Settings Table: Using host orientation for set-camera-facing\n"));
	else
		mprintf(("Game Settings Table: Using identity orientation for set-camera-facing\n"));

	if (Use_model_eyepoint_for_set_camera_host)
		mprintf(("Game Settings Table: Use model eyepoint for set-camera-host\n"));

	if (Use_model_eyepoint_normals)
		mprintf(("Game Settings Table: Model eyepoints will respect eyepoint normals\n"));
	else
		mprintf(("Game Settings Table: Model eyepoints will use the model's orientation\n"));

	if (Show_subtitle_uses_pixels)
		mprintf(("Game Settings Table: Show-subtitle uses pixels\n"));
	else
		mprintf(("Game Settings Table: Show-subtitle uses percentages\n"));

	// a base resolution of -1 means that none was specified
	if (Show_subtitle_screen_base_res[0] > 0)
		mprintf(("Game Settings Table: Show-subtitle base resolution is (%d, %d)\n", Show_subtitle_screen_base_res[0], Show_subtitle_screen_base_res[1]));
	if (HUD_set_coords_screen_base_res[0] > 0)
		mprintf(("Game Settings Table: HUD-set-coords base resolution is (%d, %d)\n", HUD_set_coords_screen_base_res[0], HUD_set_coords_screen_base_res[1]));

	if (Always_show_directive_value_count)
		mprintf(("Game Settings Table: Always Showing Directive Value Count\n"));

	if (Enable_external_shaders)
		mprintf(("Game Settings Table: External shaders are enabled\n"));
	else
		mprintf(("Game Settings Table: External shaders are DISABLED\n"));

	mprintf(("Game Settings Table: Default detail preset is %i of %i-%i\n", static_cast<int>(Default_detail_preset), 0, static_cast<int>(DefaultDetailPreset::Num_detail_presets) - 1));
	mprintf(("Game Settings Table: Briefing window FOV is %f\n", Briefing_window_FOV));
	mprintf(("Game Settings Table: Generic pain flash factor is %.2f\n", Generic_pain_flash_factor));
	mprintf(("Game Settings Table: Shield pain flash factor is %.2f\n", Shield_pain_flash_factor));
	mprintf(("Game Settings Table: EMP pain flash factor is %.2f\n", Emp_pain_flash_factor));

	if (Render_insignias_as_decals)
		mprintf(("Game Settings Table: Insignias will be rendered as decals\n"));
	else
		mprintf(("Game Settings Table: Insignias will be rendered as polygons (retail behavior)\n"));

	// a port of 0 means that the default will be used
	if (FS2NetD_port)
		mprintf(("Game Settings Table: FS2NetD connecting to port %i\n", FS2NetD_port));

	if (Disable_hc_message_ani)
		mprintf(("Game Settings Table: FRED - Disabling Hard Coded Message Ani Files\n"));
	else
		mprintf(("Game Settings Table: FRED - Using Hard Coded Message Ani Files\n"));

	if (Enable_scripts_in_fred)
		mprintf(("Game Settings Table: FRED - Scripts will be executed when running FRED.\n"));
	else
		mprintf(("Game Settings Table: FRED - Scripts will not be executed when running FRED.\n"));

	mprintf(("Game Settings Table: FRED briefing window resolution is (%ix%i)\n", Briefing_window_resolution[0], Briefing_window_resolution[1]));

	if (Skybox_internal_depth_consistency)
		mprintf(("Game Settings Table: Skybox submodels will use internal depth consistency\n"));
	else
		mprintf(("Game Settings Table: Skybox submodels will not use internal depth consistency (retail behavior)\n"));

	if (Fixed_turret_collisions)
		mprintf(("Game Settings Table: Using fixed turret collisions (shooting a turret barrel will always register)\n"));
	else
		mprintf(("Game Settings Table: Using retail turret collisions (shooting a turret barrel will register if it is within the radius of the base)\n"));

	if (Fixed_missile_detonation)
		mprintf(("Game Settings Table: Using fixed missile detonation (missiles will cross an entire subsystem before detonating)\n"));
	else
		mprintf(("Game Settings Table: Using retail missile detonation (missiles will detonate when they reach the center coordinates of a subsystem)\n"));

	if (Damage_impacted_subsystem_first)
		mprintf(("Game Settings Table: Damage Impacted Subsystem First set to TRUE (weapons will damage the subsystem they impact before any others)\n"));
	else
		mprintf(("Game Settings Table: Damage Impacted Subsystem First set to FALSE (weapons will damage the closest subsystem before any others)\n"));

	if (Use_3d_ship_select)
		mprintf(("Game Settings Table: Using 3D ship select\n"));
	if (Use_3d_ship_icons)
		mprintf(("Game Settings Table: Using 3D ship icons\n"));
	if (Use_3d_weapon_select)
		mprintf(("Game Settings Table: Using 3D weapon select\n"));
	if (Use_3d_weapon_icons)
		mprintf(("Game Settings Table: Using 3D weapon icons\n"));
	if (Use_3d_overhead_ship)
		mprintf(("Game Settings Table: Using 3D overhead ship\n"));

	if (Weapons_inherit_parent_collision_group)
		mprintf(("Game Settings Table: Weapons inherit parent collision group\n"));

	if (Flight_controls_follow_eyepoint_orientation)
		mprintf(("Game Settings Table: Flight controls follow eyepoint orientation\n"));

	if (Beams_use_damage_factors)
		mprintf(("Game Settings Table: Beams will use Damage Factors\n"));
	else
		mprintf(("Game Settings Table: Beams will ignore Damage Factors (retail behavior)\n"));

	if (Enable_external_default_scripts)
		mprintf(("Game Settings Table: Enabled external default scripts.\n"));
	else
		mprintf(("Game Settings Table: Disabled external default scripts.\n"));

	if (Using_in_game_options)
		mprintf(("Game Settings Table: Using in-game options system.\n"));
	else
		mprintf(("Game Settings Table: Not using in-game options system.\n"));

	mprintf(("Game Settings Table: Default dinky shockwave multiplier is %.2f (%s)\n", Dinky_shockwave_default_multiplier, Dinky_shockwave_default_multiplier_specified ? "from table" : "engine default"));

	if (Shockwaves_always_damage_bombs)
		mprintf(("Game Settings Table: Shockwaves always damage bombs\n"));
	if (Shockwaves_damage_all_obj_types_once)
		mprintf(("Game Settings Table: Shockwaves damage all object types once\n"));
	if (Shockwaves_inherit_parent_damage_type)
		mprintf(("Game Settings Table: Shockwaves inherit parent damage type\n"));

	if (Swarmers_lead_targets)
		mprintf(("Game Settings Table: Swarmers lead targets\n"));

	if (Framerate_independent_turning)
		mprintf(("Game Settings Table: AI will use framerate independent turning\n"));
	else
		mprintf(("Game Settings Table: AI will use framerate dependent turning (retail behavior)\n"));

	if (Calculate_subsystem_hitpoints_after_parsing)
		mprintf(("Game Settings Table: Subsystem hitpoints will be calculated after parsing\n"));
	else
		mprintf(("Game Settings Table: Subsystem hitpoints will be calculated as they are parsed\n"));

	if (Fix_scripted_velocity)
		mprintf(("Game Settings Table: Using fixed scripted velocity (physics will respect a velocity set by a script)\n"));
	else
		mprintf(("Game Settings Table: Using legacy scripted velocity (physics may override a velocity set by a script)\n"));

	if (Fix_asteroid_bounding_box_check)
		mprintf(("Game Settings Table: Using fixed asteroid/debris field bounding box checks\n"));
	else
		mprintf(("Game Settings Table: Using retail asteroid/debris field bounding box checks\n"));

	if (Disable_expensive_turret_target_check)
		mprintf(("Game Settings Table: Expensive turret target check is disabled\n"));
	else
		mprintf(("Game Settings Table: Expensive turret target check is enabled\n"));

	if (Zero_radius_explosions_skip_fireballs)
		mprintf(("Game Settings Table: Zero-radius explosions will skip fireballs\n"));
	else
		mprintf(("Game Settings Table: Zero-radius explosions will create fireballs\n"));

	if (Fix_density_moment_of_inertia)
		mprintf(("Game Settings Table: Using fixed density moment of inertia (higher density makes a ship harder to rotate)\n"));
	else
		mprintf(("Game Settings Table: Using retail density moment of inertia (higher density makes a ship easier to rotate)\n"));

	if (Fix_collision_moment_of_inertia)
		mprintf(("Game Settings Table: Using fixed collision moment of inertia (collision rotation will use the object's actual orientation)\n"));
	else
		mprintf(("Game Settings Table: Using retail collision moment of inertia (collision rotation will use the inverse of the object's orientation)\n"));

	if (Fix_gameseq_push_state)
		mprintf(("Game Settings Table: Using fixed game state push order (state-ending hooks see the state being left when another state is pushed on top of it)\n"));
	else
		mprintf(("Game Settings Table: Using retail game state push order (state-ending hooks see no current state when another state is pushed on top of it)\n"));
}

void mod_table_init()
{
	mod_table_reset();

	// first parse the default table
	parse_mod_table(NULL);

	// if a mod.tbl exists read it
	if (cf_exists_full("game_settings.tbl", CF_TYPE_TABLES)) {
		parse_mod_table("game_settings.tbl");
	}

	// parse any modular tables
	parse_modular_table("*-mod.tbm", parse_mod_table);

	// HUD_init() does this for each mission, but the HUD config screen can be opened before then
	HUD_shadows = HUD_shadows_default;

	// if we have the troubleshoot commandline flag to override ingame options then disable them right after all
	// parsing so we can be sure it doesn't affect anything past this point during engine init.
	if (Cmdline_no_ingame_options && Using_in_game_options) {
		Using_in_game_options = false;
		mprintf((
			"Game Settings Table: Disabling in-game options system because the commandline override was detected!.\n"));
	}

	//Validate and process shadow settings. This has to happen here rather than in mod_table_post_process as to run before graphics init.
	{
		//Validate that we have the correct number of shadow smoothness factors
		if (Num_shadow_cascades + Num_cockpit_shadow_cascades != static_cast<int>(Shadow_smoothness_factor.size())) {
			Warning(LOCATION, "$Shadow Smoothness Factor: number of values (currently %d) must match number of total cascades (%d cockpit cascades + %d main scene cascades = %d total cascades).", static_cast<int>(Shadow_smoothness_factor.size()), Num_cockpit_shadow_cascades, Num_shadow_cascades, Num_cockpit_shadow_cascades + Num_shadow_cascades);
			int current_last = static_cast<int>(Shadow_smoothness_factor.size());
			Shadow_smoothness_factor.resize(Num_shadow_cascades + Num_cockpit_shadow_cascades);
			for (int i = current_last; i < Num_shadow_cascades + Num_cockpit_shadow_cascades; ++i)
				Shadow_smoothness_factor[i] = 1.f / 300.f;
		}

		//If we guarantee that no cockpit / local show ship shadows are ever rendered, we can remove the cascades and save some VRAM
		if (Shadow_disable_overrides.disable_cockpit) {
			Shadow_smoothness_factor.erase(Shadow_smoothness_factor.begin(), Shadow_smoothness_factor.begin() + Num_cockpit_shadow_cascades);
			Num_cockpit_shadow_cascades = 0;
			Shadow_distances_cockpit.clear();
		}

		if (Num_cockpit_shadow_cascades + Num_shadow_cascades > 16)
			Warning(LOCATION, "Requested number of shadow cascades total is %d. Not all systems may support that, and performance will degrade with many shadow cascades.", Num_cockpit_shadow_cascades + Num_shadow_cascades);

		//Insert the normal distances after the shadow distances as to keep them in ascending order
		Shadow_distances_cockpit.insert(Shadow_distances_cockpit.end(), Shadow_distances.begin(), Shadow_distances.end());
		std::swap(Shadow_distances_cockpit, Shadow_distances);

		//Stale data
		Shadow_distances_cockpit.clear();
	}

	mod_table_log_settings();
}

// game_settings.tbl is parsed before graphics are actually initialized, so we can't calculate the resolution at that time
void mod_table_post_process()
{
	// use the same widescreen code as in adjust_base_res()
	// This calculates an adjusted resolution if the aspect ratio of the base resolution doesn't exactly match that of the current resolution.
	// The base resolution specified in game_settings.tbl does not need to be 1024x768 or even 4:3.
	float aspect_quotient_subtitle = ((float)gr_screen.center_w / (float)gr_screen.center_h) / ((float)Show_subtitle_screen_base_res[0] / (float)Show_subtitle_screen_base_res[1]);
	if (aspect_quotient_subtitle >= 1.0) {
		Show_subtitle_screen_adjusted_res[0] = (int)(Show_subtitle_screen_base_res[0] * aspect_quotient_subtitle);
		Show_subtitle_screen_adjusted_res[1] = Show_subtitle_screen_base_res[1];
	} else {
		Show_subtitle_screen_adjusted_res[0] = Show_subtitle_screen_base_res[0];
		Show_subtitle_screen_adjusted_res[1] = (int)(Show_subtitle_screen_base_res[1] / aspect_quotient_subtitle);
	}
	mprintf(("Game Settings Table: Show-subtitle adjusted resolution is (%d, %d)\n", Show_subtitle_screen_adjusted_res[0], Show_subtitle_screen_adjusted_res[1]));

	// we don't need to calculate adjusted resolution for hud-set-coords because that function doesn't do screen scaling
}

bool mod_supports_version(int major, int minor, int build)
{
	return Targeted_version >= gameversion::version(major, minor, build, 0);
}

bool mod_supports_version(const gameversion::version& version) {
	return Targeted_version >= version;
}

void mod_table_reset()
{
	Directive_wait_time = 3000;
	True_loop_argument_sexps = false;
	Skybox_internal_depth_consistency = false;
	Fixed_turret_collisions = false;
	Fixed_missile_detonation = false;
	Damage_impacted_subsystem_first = false;
	Cutscene_camera_displays_hud = false;
	Alternate_chaining_behavior = false;
	Fixed_chaining_to_repeat = false;
	Use_host_orientation_for_set_camera_facing = false;
	Use_model_eyepoint_for_set_camera_host = false;
	Use_model_eyepoint_normals = false;
	Always_show_directive_value_count = false;
	Default_ship_select_effect = 2;
	Default_weapon_select_effect = 2;
	gr_init_color(&Default_fs2_effect_grid_color, 0, 200, 0);
	gr_init_color(&Default_fs2_effect_scanline_color, 0, 255, 0);
	Default_fs2_effect_grid_density = 7; // Default original value
	gr_init_color(&Default_fs2_effect_wireframe_color, 80, 49, 160);
	Default_overhead_ship_style = OH_TOP_VIEW;
	Default_fiction_viewer_ui = -1;
	Enable_external_shaders = false;
	Enable_external_default_scripts = false;
	Default_detail_preset = DefaultDetailPreset::VeryHigh; // "very high" seems a reasonable default in 2012 -zookeeper
	Full_color_head_anis = false;
	Dont_automatically_select_turret_when_targeting_ship = false;
	Automatically_select_subsystem_under_reticle_when_targeting_same_ship = false;
	Always_reset_selected_wep_on_loadout_open = false;
	Weapons_inherit_parent_collision_group = false;
	Flight_controls_follow_eyepoint_orientation = false;
	FS2NetD_port = 0;
	Default_multi_object_update_level = OBJ_UPDATE_HIGH;
	Briefing_window_FOV = 0.29375f;
	Briefing_window_resolution[0] = 888;
	Briefing_window_resolution[1] = 371;
	Disable_hc_message_ani = false;
	Red_alert_applies_to_delayed_ships = false;
	Beams_use_damage_factors = false;
	Generic_pain_flash_factor = 1.0f;
	Shield_pain_flash_factor = 0.0f;
	Emp_pain_flash_factor = 1.0f;
	Emp_pain_flash_color = std::make_tuple(1.0f, 1.0f, 0.5f);
	Targeted_version = gameversion::version(2, 0, 0, 0); // Defaults to retail
	Window_title = "";
	Mod_title = "";
	Mod_version = "";
	Unicode_text_mode = false;
	Splash_fade_in_time = 0;
	Splash_fade_out_time = 0;
	Splash_logo_center = false;
	Use_tabled_strings_for_default_language = false;
	No_built_in_languages = false;
	Dont_preempt_training_voice = false;
	Movie_subtitle_font = "";
	Movie_subtitle_rgba = std::array<int, 4>{-1, -1, -1, -1};
	ImGui_font = "";
	Enable_scripts_in_fred = false;
	Window_icon_path = "app_icon_sse";
	Disable_built_in_translations = false;
	Weapon_shockwaves_respect_huge = false;
	Using_in_game_options = true;
	Dinky_shockwave_default_multiplier = 0.25f;
	Dinky_shockwave_default_multiplier_specified = false;
	Shockwaves_always_damage_bombs = false;
	Shockwaves_damage_all_obj_types_once = false;
	Shockwaves_inherit_parent_damage_type = false;
	Inherited_shockwave_damage_type_suffix = "";
	Inherited_dinky_shockwave_damage_type_suffix = "";
	Default_shockwave_damage_type = "";
	Default_dinky_shockwave_damage_type = "";
	gr_init_color(&Arc_color_damage_p1, 64, 64, 255);
	gr_init_color(&Arc_color_damage_p2, 128, 128, 255);
	gr_init_color(&Arc_color_damage_s1, 200, 200, 255);
	Arc_width_default_damage = 0.9f;
	Arc_width_radius_multiplier_damage = 0.01f;
	Arc_width_no_multiply_over_radius_damage = 500.0f;
	Arc_width_minimum_damage = 0.2f;
	gr_init_color(&Arc_color_emp_p1, 64, 64, 5);
	gr_init_color(&Arc_color_emp_p2, 128, 128, 10);
	gr_init_color(&Arc_color_emp_s1, 255, 255, 10);
	Arc_width_default_emp = 0.9f;
	Arc_width_radius_multiplier_emp = 0.01f;
	Arc_width_no_multiply_over_radius_emp = 500.0f;
	Arc_width_minimum_emp = 0.2f;
	Use_engine_wash_intensity = false;
	Apply_shudder_to_chase_view = false;
	Framerate_independent_turning = true;
	Ai_respect_tabled_turntime_rotdamp = false;
	Default_start_chase_view = false;
	Swarmers_lead_targets = false;
	Required_render_ext.clear();
	Weapon_SS_Threshold_Turret_Inaccuracy = 0.7f; // Defaults to retail value of 0.7 --wookieejedi
	Render_player_mflash = false;
	Neb_affects_beams = false;
	Neb_affects_weapons = false;
	Neb_affects_particles = false;
	Neb_affects_fireballs = false;
	Shadow_distances = {200.0f, 600.0f, 2500.0f, 8000.0f};
	Shadow_distances_cockpit = {0.25f, 0.75f, 1.5f, 3.0f};
	Shadow_smoothness_factor = {1.0f/300.0f, 1.0f/250.0f, 1.0f/200.0f, 1.0f/200.0f, 1.0f/300.0f, 1.0f/250.0f, 1.0f/200.0f, 1.0f/200.0f};
	Num_shadow_cascades = static_cast<int>(Shadow_distances.size());
	Num_cockpit_shadow_cascades = static_cast<int>(Shadow_distances_cockpit.size());
	Show_ship_casts_shadow = false;
	Cockpit_shares_coordinate_space = false;
	Show_ship_only_if_cockpits_enabled = false;
	Custom_briefing_icons_always_override_standard_icons = false;
	Min_pixel_size_thruster = 0.0f;
	Min_pixel_size_beam = 0.0f;
	Min_pizel_size_muzzleflash = 0.0f;
	Min_pixel_size_trail = 0.0f;
	Min_pixel_size_laser = 0.0f;
	Do_not_render_lasers_below_length = 0.0001f;
	Do_not_render_lasers_below_radius = 0.0001f;
	Supernova_hits_at_zero = false;
	HUD_shadows_default = false;
	Show_subtitle_uses_pixels = false;
	Show_subtitle_screen_base_res[0] = -1;
	Show_subtitle_screen_base_res[1] = -1;
	Show_subtitle_screen_adjusted_res[0] = -1;
	Show_subtitle_screen_adjusted_res[1] = -1;
	HUD_set_coords_screen_base_res[0] = -1;
	HUD_set_coords_screen_base_res[1] = -1;
	Always_warn_player_about_unbound_keys = false;
	Lead_indicator_behavior = leadIndicatorBehavior::DEFAULT;
	Thruster_easing = 0;
	Primary_thruster_glow_depth_factor = 0.325f;
	Tertiary_thruster_glow_depth_factor = -0.5f;
	Always_use_distant_firepoints = false;
	Discord_presence = true;
	Hotkey_always_hide_hidden_ships = false;
	Use_weapon_class_sounds_for_hits_to_player = false;
	SCPUI_loads_hi_res_animations = true;
	Auto_assign_personas = true;
	Countermeasures_use_capacity = false;
	Play_thruster_sounds_for_player = false;
	Unify_minimum_engine_sound = false;
	Disabled_or_disrupted_engines_silent = false;
	Fred_spacemouse_nonlinearity = std::array<std::tuple<float, float>, 6>{{
			std::tuple<float, float>{ 1.0f, 1.0f },
			std::tuple<float, float>{ 1.0f, 1.0f },
			std::tuple<float, float>{ 1.0f, 1.0f },
			std::tuple<float, float>{ 1.0f, 1.0f },
			std::tuple<float, float>{ 1.0f, 1.0f },
			std::tuple<float, float>{ 1.0f, 1.0f }
		}};
	Randomize_particle_rotation = false;
	Disable_all_noncustom_generic_debris = false;
	Disable_shield_effects = false;
	Calculate_subsystem_hitpoints_after_parsing = false;
	Disable_internal_loadout_restoration_system = false;
	Contrails_use_absolute_speed = false;
	Use_new_scanning_behavior = false;
	Lua_API_returns_nil_instead_of_invalid_object = false;
	Dont_show_callsigns_in_escort_list = false;
	Always_show_selected_item_in_comms_gauge = false;
	Hide_main_rearm_items_in_comms_gauge = false;
	Fix_scripted_velocity = false;
	// These colors were taken from missionscreencommon.cpp line 591 which
	// were the original colors used by the overhead ship loadout lines
	gr_init_alphacolor(&Overhead_line_colors[0], 64, 192, 192, 255);
	gr_init_alphacolor(&Overhead_line_colors[1], 192, 128, 64, 255);
	gr_init_alphacolor(&Overhead_line_colors[2], 175, 175, 175, 255);
	gr_init_alphacolor(&Overhead_line_colors[3], 100, 100, 100, 255);
	Preload_briefing_icon_models = false;
	Escape_key_behavior_in_options = EscapeKeyBehaviorInOptions::DEFAULT;
	Target_bomb_or_bomber_use_distance = false;
	Target_bomb_or_bomber_behavior = TargetBomborBomberBehaviorOptions::BOMBS_AND_BOMBERS;
	Fix_asteroid_bounding_box_check = false;
	Disable_intro_movie = false;
	Show_locked_status_scramble_missions = false;
	Disable_expensive_turret_target_check = false;
	Shield_percent_skips_damage = 0.1f;
	Min_radius_for_persistent_debris = 50.0f;
	Zero_radius_explosions_skip_fireballs = false;
	Render_insignias_as_decals = false;
	Link_special_point_subsystems_to_destroyed_submodels = false;
	Fix_density_moment_of_inertia = false;
	Fix_collision_moment_of_inertia = false;
	Parsed_comm_orders.clear();
	Fix_gameseq_push_state = false;
}

void mod_table_set_version_flags()
{
	if (mod_supports_version(21, 0, 0)) {
		Fix_density_moment_of_inertia = true;
	}
	if (mod_supports_version(22, 0, 0)) {
		Fixed_turret_collisions = true;
		Fixed_missile_detonation = true;
		Shockwaves_damage_all_obj_types_once = true;
		Framerate_independent_turning = true;					// this is already true, but let's re-emphasize it
		Use_host_orientation_for_set_camera_facing = true;		// this is essentially a bugfix
	}
	if (mod_supports_version(23, 0, 0)) {
		Shockwaves_inherit_parent_damage_type = true;	// people intuitively expect shockwaves to default to the damage type of the weapon that spawned them
		Fixed_chaining_to_repeat = true;
	}
	if (mod_supports_version(24, 0, 0)) {
		Calculate_subsystem_hitpoints_after_parsing = true;		// this is essentially a bugfix
	}
	if (mod_supports_version(24, 2, 0)) {
		Fix_scripted_velocity = true;		// more sensical behavior
	}
	if (mod_supports_version(25, 0, 0)) {
		Use_model_eyepoint_for_set_camera_host = true;
		Use_model_eyepoint_normals = true;
		Fix_asteroid_bounding_box_check = true;
		Disable_expensive_turret_target_check = true;
		Skybox_internal_depth_consistency = true;
	}
	if (mod_supports_version(26, 0, 0)) {
		Zero_radius_explosions_skip_fireballs = true;
		Render_insignias_as_decals = true;
	}
	if (mod_supports_version(26, 2, 0)) {
		Fix_collision_moment_of_inertia = true;
	}
	if (mod_supports_version(27, 0, 0)) {
		Fix_gameseq_push_state = true;
	}
}
