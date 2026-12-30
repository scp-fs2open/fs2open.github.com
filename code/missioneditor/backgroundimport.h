#pragma once

#include "globalincs/pstypes.h"
#include "mission/missionparse.h"
#include "starfield/starfield.h"

/**
 * @brief The settings of the background editor, as read from a mission file.
 *
 * Each default is the value that the mission parser uses if the file does not contain the setting.
 */
struct mission_background_settings {
	// all backgrounds in the file, always at least one
	SCP_vector<background_t> backgrounds;

	int num_stars = 0;
	int ambient_light_level = DEFAULT_AMBIENT_LIGHT_LEVEL;
	SCP_string lighting_profile_name;
	SCP_string envmap_name;

	SCP_string skybox_model;
	matrix skybox_orientation = vmd_identity_matrix;
	int skybox_flags = DEFAULT_NMODEL_FLAGS;
	SCP_vector<SCP_string> skybox_animations;
	SCP_vector<SCP_string> skybox_moveables;

	bool subspace = false;
	bool fullneb = false;
	bool toggle_ship_trails = false;
	bool fullneb_background_bitmaps = false;

	// full nebula
	float neb2_awacs = -1.0f;
	SCP_string storm_name = "none";
	SCP_string neb2_texture_name;
	bool fog_color_override = false;
	ubyte fog_color[3] = {0, 0, 0};	// valid only if fog_color_override is set
	SCP_vector<bool> poofs;			// one entry for each entry of Poof_info
	bool fog_save_legacy_values = true;
	float fog_legacy_near_mult = 1.0f;
	float fog_legacy_far_mult = 1.0f;
	float fog_near_distance = 0.0f;
	float fog_1000m_visibility = 0.0f;
	float fog_skybox_clip_distance = 0.0f;
	float fog_clip_distance = 0.0f;

	// old nebula
	int nebula_index = -1;
	int nebula_palette = 1;
	int nebula_pitch = 0;
	int nebula_bank = 0;
	int nebula_heading = 0;
};

/**
 * @brief Reads the background settings of a mission file. Does not change the open mission or its parse text.
 *
 * @param[in]  pathname Full path of the mission file
 * @param[out] settings The settings. Not changed if the function fails.
 * @param[out] error    The reason of a failure
 *
 * @returns false if the file cannot be read or has no background section
 */
bool read_mission_background_settings(const char* pathname, mission_background_settings& settings, SCP_string* error = nullptr);

/**
 * @brief Replaces one background and all mission-wide background settings of the open mission, and updates the scene.
 *
 * @param[in] settings     The settings to apply
 * @param[in] source_index Index into settings.backgrounds
 * @param[in] dest_index   Index into Backgrounds
 */
void apply_mission_background_settings(const mission_background_settings& settings, int source_index, int dest_index);
